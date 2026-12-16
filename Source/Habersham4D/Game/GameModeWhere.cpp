// The live header: which building, floor and apartment the camera is in, updated as it moves.
// Apartment outlines, floor and ceiling heights come from meta.apartments (read from the unit
// plans); building outlines from the slab pieces; finished floors from meta.buildings (L-1).
#include "Game/Habersham4DGameMode.h"
#include "Data/HabershamCoords.h"
#include "View/ElementsActor.h"
#include "Sim/SiteGround.h"
#include "Pawns/OrbitPawn.h"
#include "Pawns/WalkPawn.h"

namespace
{
	FString FieldStr(const TSharedPtr<FJsonObject>& O, const TCHAR* Key)
	{
		const TSharedPtr<FJsonValue> V = O->TryGetField(Key);
		if (!V.IsValid() || V->IsNull()) { return FString(); }
		if (V->Type == EJson::Number) { return FString::SanitizeFloat(V->AsNumber(), 0); }
		FString S;
		V->TryGetString(S);
		return S;
	}

	bool InPoly(const TArray<FVector2D>& Poly, const FVector2D& P)
	{
		bool bIn = false;
		for (int32 I = 0, J = Poly.Num() - 1; I < Poly.Num(); J = I++)
		{
			if (((Poly[I].Y > P.Y) != (Poly[J].Y > P.Y))
				&& (P.X < (Poly[J].X - Poly[I].X) * (P.Y - Poly[I].Y) / (Poly[J].Y - Poly[I].Y) + Poly[I].X))
			{
				bIn = !bIn;
			}
		}
		return bIn;
	}

	FString FloorNo(const FString& Level)
	{
		FString N = Level;
		N.RemoveFromStart(TEXT("L"));
		return N;
	}
}

void AHabersham4DGameMode::BuildPlaces()
{
	Places.Reset();
	Footprints.Reset();
	for (int32 I = 0; I < Apartments.Num(); ++I)
	{
		const TSharedPtr<FJsonObject>& A = Apartments[I];
		FPlace P;
		P.Building = FieldStr(A, TEXT("building"));
		P.Level = FieldStr(A, TEXT("level"));
		P.FloorM = A->GetNumberField(TEXT("floor_m"));
		P.CeilingM = A->GetNumberField(TEXT("ceiling_m"));
		const TArray<TSharedPtr<FJsonValue>>* Corners = nullptr;
		if (A->TryGetArrayField(TEXT("corners_m"), Corners))
		{
			for (const TSharedPtr<FJsonValue>& C : *Corners) { P.Poly.Add(FVector2D(C->AsArray()[0]->AsNumber(), C->AsArray()[1]->AsNumber())); }
		}
		Places.Add(P);
	}
	for (int32 I = 0; I < Reg->Num(); ++I)
	{
		if (FieldStr(Reg->Records[I], TEXT("category")) == TEXT("slab"))
		{
			Footprints.FindOrAdd(FieldStr(Reg->Records[I], TEXT("building"))).Add(Reg->Boxes[I]);
		}
	}
}

FHabershamWhere AHabersham4DGameMode::WhereIs(const FVector& Eye) const
{
	FHabershamWhere W;
	W.GroundFt = Ground->HeightAt(Eye.X, Eye.Z) / HabershamCoords::Ft + Ground->DatumFt;
	const FVector2D P(Eye.X, Eye.Z);
	double Best = TNumericLimits<double>::Max();
	for (const TPair<FString, TArray<FBox>>& KV : Footprints)
	{
		for (const FBox& B : KV.Value)
		{
			const double Dx = FMath::Max3(B.Min.X - P.X, 0.0, P.X - B.Max.X);
			const double Dz = FMath::Max3(B.Min.Z - P.Y, 0.0, P.Y - B.Max.Z);
			const double D = FMath::Sqrt(Dx * Dx + Dz * Dz);
			if (D < Best)
			{
				Best = D;
				W.Building = KV.Key;
				// Which side of that building the camera is on (plan north is up, -z).
				W.Side = D < 0.01 ? FString() : Dz > Dx ? (P.Y < B.Min.Z ? TEXT("north") : TEXT("south")) : (P.X < B.Min.X ? TEXT("west") : TEXT("east"));
			}
		}
	}
	W.DistanceM = Best;
	// Floor heights of that building, lowest first.
	TMap<FString, TPair<double, double>> Floors;
	for (int32 I = 0; I < Places.Num(); ++I)
	{
		const FPlace& A = Places[I];
		if (A.Building == W.Building) { Floors.Add(A.Level, TPair<double, double>(A.FloorM, A.CeilingM)); }
		// 0.45 m over the ceiling takes in the joists, so a floor reaches up to the next one.
		if (Eye.Y > A.FloorM - 0.1 && Eye.Y < A.CeilingM + 0.45 && InPoly(A.Poly, P))
		{
			W.Apartment = I;
			W.Building = A.Building;
			W.Level = A.Level;
			W.FloorM = A.FloorM;
			W.DistanceM = 0.0;
			W.Side.Empty();
		}
	}
	W.bInside = W.DistanceM < 0.5;
	if (W.Apartment < 0 && W.bInside)
	{
		double Top = TNumericLimits<double>::Lowest();
		for (const TPair<FString, TPair<double, double>>& F : Floors)
		{
			Top = FMath::Max(Top, F.Value.Value);
			if (Eye.Y > F.Value.Key - 0.1 && Eye.Y < F.Value.Value + 0.45)
			{
				W.Level = F.Key;
				W.FloorM = F.Value.Key;
			}
		}
		if (Floors.Num() > 0 && W.Level.IsEmpty())
		{
			W.bAbove = Eye.Y > Top;
			W.bInside = false;
		}
		else if (Floors.Num() == 0)
		{
			const FBox B = Reg->Bounds(W.Building);
			W.bAbove = Eye.Y > B.Max.Y;
			W.bInside = !W.bAbove;
			double Ff = 0.0;
			const TSharedPtr<FJsonObject>* Bs = nullptr;
			const TSharedPtr<FJsonObject>* Bo = nullptr;
			if (Reg->Meta->TryGetObjectField(TEXT("buildings"), Bs) && (*Bs)->TryGetObjectField(W.Building, Bo) && (*Bo)->TryGetNumberField(TEXT("ff"), Ff))
			{
				W.FloorM = (Ff - Ground->DatumFt) * HabershamCoords::Ft;
			}
		}
	}
	return W;
}

void AHabersham4DGameMode::UpdateHeader()
{
	if (Walking < 0 && !bRoaming) { return; }
	const FVector Eye = Walker->EyePosition();
	const uint32 Key = HashCombine(GetTypeHash(T), HashCombine(GetTypeHash(Walker->bFlying), GetTypeHash((int32)Opts.Mode)));
	if (FVector::DistSquared(Eye, HeaderAt) < 0.01 && Key == HeaderKey) { return; }
	HeaderAt = Eye;
	HeaderKey = Key;
	Here = WhereIs(Eye);
	const int32 BI = BuildingKeys.IndexOfByKey(Here.Building);
	const FString Label = BuildingLabels.IsValidIndex(BI) ? BuildingLabels[BI] : Here.Building;
	TArray<FString> Detail;
	if (Here.Apartment >= 0)
	{
		const TSharedPtr<FJsonObject>& A = Apartments[Here.Apartment];
		WalkLabel = FString::Printf(TEXT("%s   ·   Floor %s   ·   Apartment %s"), *Label, *FloorNo(Here.Level), *FieldStr(A, TEXT("unit")));
		Detail.Add(FieldStr(A, TEXT("type")));
	}
	else if (Here.bInside)
	{
		WalkLabel = Here.Level.IsEmpty() ? Label : FString::Printf(TEXT("%s   ·   Floor %s   ·   Outside the apartments"), *Label, *FloorNo(Here.Level));
	}
	else if (Here.bAbove)
	{
		WalkLabel = FString::Printf(TEXT("Over %s"), *Label);
	}
	else if (Here.DistanceM < 60.0)
	{
		WalkLabel = FString::Printf(TEXT("Site   ·   %.0f ft %s of %s"), Here.DistanceM / HabershamCoords::Ft, *Here.Side, *Label);
	}
	else
	{
		WalkLabel = TEXT("Site");
	}
	if (Here.bInside || Here.Apartment >= 0)
	{
		Detail.Add(FString::Printf(TEXT("finished floor %.2f ft"), Here.FloorM / HabershamCoords::Ft + Ground->DatumFt));
	}
	else
	{
		Detail.Add(FString::Printf(TEXT("ground %.1f ft"), Here.GroundFt));
	}
	if (Walker->bFlying) { Detail.Add(FString::Printf(TEXT("eye %.0f ft"), Eye.Y / HabershamCoords::Ft + Ground->DatumFt)); }
	Detail.Add(FScheduleStore::DateText(T));
	Detail.Add(Walker->bFlying ? TEXT("free cam") : TEXT("walking"));
	WalkDetail = FString::Join(Detail, TEXT("   ·   "));
	// What the schedule has under way on this floor today.
	WalkWork.Empty();
	if (!Here.Level.IsEmpty())
	{
		static const TSet<FString> Types = { TEXT("construct"), TEXT("finish"), TEXT("inspect") };
		TArray<FString> Names;
		for (const int32 U : Store.InProgress(T, Opts.Mode))
		{
			const FHabershamActivity& A = Store.Activities[U];
			if (A.Building == Here.Building && A.Floor == FloorNo(Here.Level) && Types.Contains(A.TaskType)) { Names.AddUnique(A.Name); }
		}
		Names.Sort();
		if (Names.Num() > 0)
		{
			const int32 More = Names.Num() - 3;
			if (More > 0) { Names.SetNum(3); }
			WalkWork = TEXT("Under way on this floor: ") + FString::Join(Names, TEXT(", ")) + (More > 0 ? FString::Printf(TEXT(" and %d more"), More) : FString());
		}
	}
}
