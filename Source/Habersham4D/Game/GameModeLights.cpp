// The light fixtures: every fixture in the model gives off the light sheet E5.1 lists for it.
// Config/photometrics.json holds each type's candela table (Scripts/make_photometrics.py; beam shapes
// are typical ones until the light fixture submittal arrives); the same tables are the IES profiles the
// rendered lights use and the numbers behind the footcandle readout and ground map. Outside fixtures
// follow the photocell shown on E3.1; a fixture works once it is installed on the date shown.
#include "Game/Habersham4DGameMode.h"
#include "Habersham4D.h"
#include "Data/HabershamCoords.h"
#include "View/ElementsActor.h"
#include "Sim/SiteGround.h"
#include "Pawns/WalkPawn.h"
#include "Game/HabershamPlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/PointLightComponent.h"
#include "Engine/TextureLightProfile.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "Async/ParallelFor.h"
#include "Engine/PostProcessVolume.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	constexpr double LuxPerFc = 10.7639;

	/** Engine light per real candela. The sun here is 22.5 for about 100,000 real lux, which would
	 *  leave every lamp black: the eye adapts by a factor of hundreds between noon and night, so
	 *  one factor for all lamps stands in for that. Lamps stay true relative to each other. */
	constexpr float CandelaK = 0.04f;

	FString Str(const TSharedPtr<FJsonObject>& O, const TCHAR* Key)
	{
		FString S;
		O->TryGetStringField(Key, S);
		return S;
	}

	/** Color bands of the ground map, footcandles and color. */
	struct FBand { double Fc; FColor Color; };
	const FBand Bands[] = {
		{ 0.0, FColor(10, 10, 14) }, { 0.2, FColor(60, 20, 90) }, { 0.5, FColor(30, 60, 190) }, { 1.0, FColor(0, 140, 170) },
		{ 2.0, FColor(40, 170, 60) }, { 5.0, FColor(235, 205, 40) }, { 10.0, FColor(225, 60, 30) }, { 20.0, FColor(255, 235, 225) } };

	FColor BandColor(double Fc)
	{
		const int32 N = UE_ARRAY_COUNT(Bands);
		for (int32 I = 1; I < N; ++I)
		{
			if (Fc < Bands[I].Fc)
			{
				const double A = (Fc - Bands[I - 1].Fc) / (Bands[I].Fc - Bands[I - 1].Fc);
				const FColor& C0 = Bands[I - 1].Color; const FColor& C1 = Bands[I].Color;
				return FColor((uint8)FMath::Lerp((double)C0.R, (double)C1.R, A), (uint8)FMath::Lerp((double)C0.G, (double)C1.G, A), (uint8)FMath::Lerp((double)C0.B, (double)C1.B, A));
			}
		}
		return Bands[N - 1].Color;
	}
}

double AHabersham4DGameMode::FLightType::Candela(double Vert, double Horiz) const
{
	// Table rows every 5 degrees from straight down, columns every 15 from straight out.
	const double A = FMath::Clamp(Vert / 5.0, 0.0, 35.9999), B = FMath::Clamp(FMath::Abs(Horiz) / 15.0, 0.0, 11.9999);
	const int32 I = (int32)A, J = (int32)B;
	const double F = A - I, G = B - J;
	const float* P = Table.GetData() + I * 13 + J;
	return (P[0] * (1 - F) + P[13] * F) * (1 - G) + (P[1] * (1 - F) + P[14] * F) * G;
}

void AHabersham4DGameMode::BuildFixtures()
{
	FString Text;
	TSharedPtr<FJsonObject> J;
	const FString Path = FPaths::Combine(FPaths::ProjectConfigDir(), TEXT("photometrics.json"));
	if (!FFileHelper::LoadFileToString(Text, *Path) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), J) || !J.IsValid())
	{
		UE_LOG(LogHabersham, Warning, TEXT("No light data: %s (run Scripts\\make_photometrics.py)"), *Path);
		return;
	}
	const TCHAR* Cmd = FCommandLine::Get();
	FParse::Value(Cmd, TEXT("maxlights="), MaxRoomLights);
	if (FParse::Value(Cmd, TEXT("shadowlights="), MaxShadowLights)) { MaxShadowLightsNight = MaxShadowLights; }
	TMap<FString, int32> ByName;
	for (const TPair<FString, TSharedPtr<FJsonValue>>& KV : J->GetObjectField(TEXT("types"))->Values)
	{
		const TSharedPtr<FJsonObject> O = KV.Value->AsObject();
		FLightType Ty;
		Ty.Name = KV.Key;
		Ty.What = Str(O, TEXT("what"));
		Ty.Lumens = O->GetNumberField(TEXT("lumens"));
		Ty.Kelvin = O->GetNumberField(TEXT("kelvin"));
		Ty.Peak = O->GetNumberField(TEXT("peak"));
		for (const TSharedPtr<FJsonValue>& Row : O->GetArrayField(TEXT("candela")))
		{
			for (const TSharedPtr<FJsonValue>& V : Row->AsArray()) { Ty.Table.Add((float)V->AsNumber()); }
		}
		if (Ty.Table.Num() != 37 * 13) { UE_LOG(LogHabersham, Error, TEXT("Light type %s has a bad table"), *Ty.Name); continue; }
		UTextureLightProfile* Ies = LoadObject<UTextureLightProfile>(nullptr, *FString::Printf(TEXT("/Game/Habersham4D/Lights/IES_%s.IES_%s"), *Ty.Name, *Ty.Name));
		if (!Ies) { UE_LOG(LogHabersham, Warning, TEXT("No light profile for type %s: run Scripts\\make_assets.bat"), *Ty.Name); }
		Profiles.Add(Ies);
		ByName.Add(Ty.Name, LightTypes.Num());
		LightTypes.Add(Ty);
	}
	const TSharedPtr<FJsonObject> Plotted = J->GetObjectField(TEXT("as_plotted"));
	for (FLightType& Ty : LightTypes) { Plotted->TryGetNumberField(Ty.Name, Ty.AsPlotted); }
	const TSharedPtr<FJsonObject> Packs = J->GetObjectField(TEXT("packs"));
	TMap<FString, FVector> Aims;
	for (const TSharedPtr<FJsonValue>& V : J->GetArrayField(TEXT("poles")))
	{
		const TArray<TSharedPtr<FJsonValue>>& A = V->AsObject()->GetArrayField(TEXT("aim"));
		Aims.Add(Str(V->AsObject(), TEXT("id")), FVector(A[0]->AsNumber(), 0.0, A[1]->AsNumber()));
	}
	for (const TSharedPtr<FJsonValue>& V : J->GetArrayField(TEXT("es12")))
	{
		const TArray<TSharedPtr<FJsonValue>>& A = V->AsArray();
		PlanFc.Add(FVector(A[0]->AsNumber(), A[1]->AsNumber(), A[2]->AsNumber()));
	}
	TMap<FString, int32> Count;
	for (int32 I = 0; I < Reg->Records.Num(); ++I)
	{
		const TSharedPtr<FJsonObject>& Rec = Reg->Records[I];
		const TSharedPtr<FJsonObject>* Lt = nullptr;
		if (!Rec->TryGetObjectField(TEXT("light"), Lt)) { continue; }
		const FString Id = Str(Rec, TEXT("id"));
		FFixture F;
		F.Record = I;
		const FString Type = Str(*Lt, TEXT("type"));   // the fixture letter on sheet E5.1
		const int32* Ti = ByName.Find(Type);
		if (!Ti) { ++FansNoLight; continue; }   // type X, emergency heads: dark until the power fails
		F.Type = *Ti;
		F.bOutside = Type == TEXT("A") || Type == TEXT("Q") || Type == TEXT("M") || Type.StartsWith(TEXT("W"));   // M: the cart stalls, on the photocell
		const TArray<TSharedPtr<FJsonValue>>* DA = nullptr;
		if ((*Lt)->TryGetArrayField(TEXT("dir"), DA) && DA->Num() >= 2)
		{
			F.Aim = FQuat(FVector(0, 1, 0), FMath::DegreesToRadians(Reg->RotOf(I))).RotateVector(FVector((*DA)[0]->AsNumber(), 0.0, (*DA)[1]->AsNumber())).GetSafeNormal();
		}
		if (const FVector* A = Aims.Find(Id)) { F.Aim = *A; }
		const double Out = Type == TEXT("S") ? 0.0 : 0.5 * Reg->SizeOf(I).Z + 0.08;
		F.At = Reg->CenterOf(I) + (F.Aim.IsNearlyZero() ? FVector::ZeroVector : F.Aim * Out) - FVector(0.0, 0.5 * Reg->SizeOf(I).Y + (F.Aim.IsNearlyZero() || Type == TEXT("S") ? 0.05 : -0.02), 0.0);
		if (F.Aim.IsNearlyZero()) { F.Aim = FVector(1, 0, 0); }
		Fixtures.Add(F);
		Count.FindOrAdd(Type)++;
	}
	FString Line;
	for (const TPair<FString, int32>& KV : Count) { Line += FString::Printf(TEXT(" %s %d"), *KV.Key, KV.Value); }
	UE_LOG(LogHabersham, Log, TEXT("Light fixtures:%s, fans without a light %d"), *Line, FansNoLight);
	FString Map;
	if (FParse::Value(Cmd, TEXT("footcandles="), Map)) { FcMap = Map == TEXT("plan") ? 2 : 1; }
}

bool AHabersham4DGameMode::OutsideLightsOn() const
{
	// The photocell: on a little before sunset, off a little after sunrise.
	return bSunClock ? SunNow.Elevation < 1.0 : bEvening;
}

/** Footcandles on a level surface at P (data frame), from the fixtures installed on the date shown. */
double AHabersham4DGameMode::FootcandlesAt(const FVector& P, bool bOutsideOnly, bool bShadowed, bool bAsPlotted) const
{
	double Lux = 0.0;
	struct FPart { double E; FVector To; double D; };
	TArray<FPart, TInlineAllocator<32>> Parts;
	for (const FFixture& F : Fixtures)
	{
		if ((bOutsideOnly && !F.bOutside) || (!bAsPlotted && !Reg->IsVisibleRecord(F.Record))) { continue; }
		const FVector V = F.At - P;
		if (V.Y <= 0.05) { continue; }
		const double R2 = V.X * V.X + V.Z * V.Z;
		if (R2 > 3600.0 || (!F.bOutside && R2 > 225.0)) { continue; }
		const FLightType& Ty = LightTypes[F.Type];
		const double D2 = R2 + V.Y * V.Y, D = FMath::Sqrt(D2);
		const double Vert = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(V.Y / D, -1.0, 1.0)));
		const double Dot = -(V.X * F.Aim.X + V.Z * F.Aim.Z), Cross = V.X * F.Aim.Z - V.Z * F.Aim.X;
		const bool bWall = F.bOutside && Ty.Name.StartsWith(TEXT("W"));
		if (bWall && Dot < 0.0) { continue; }   // behind the wall it hangs on
		const double E = Ty.Candela(Vert, FMath::RadiansToDegrees(FMath::Atan2(Cross, Dot))) * (bAsPlotted ? Ty.AsPlotted : 1.0) * V.Y / (D2 * D);
		if (E < 0.02) { continue; }
		if (!bShadowed) { Lux += E; continue; }
		Parts.Add({ E, V / D, D });
	}
	if (bShadowed)
	{
		Parts.Sort([](const FPart& A, const FPart& B) { return A.E > B.E; });
		for (int32 I = 0; I < Parts.Num(); ++I)
		{
			const FPart& Q = Parts[I];
			bool bBlocked = false;
			if (bOutsideOnly)
			{
				// Buildings block; a wall pack's own wall is already handled, so the last 0.6 m is free.
				const FVector A = P + FVector(0, 0.3, 0), B = P + Q.To * FMath::Max(Q.D - 0.6, 0.1);
				for (const TPair<FString, TArray<FBox>>& KV : Footprints)
				{
					if (KV.Key == TEXT("SITE")) { continue; }
					for (const FBox& X : KV.Value)
					{
						FBox Tall = X;
						Tall.Max.Y = X.Max.Y + 2.6;   // each floor slab and the rooms over it
						if (FMath::LineBoxIntersection(Tall, A, B, B - A)) { bBlocked = true; break; }
					}
					if (bBlocked) { break; }
				}
			}
			else if (I < 10)
			{
				bBlocked = Reg->Pick(P + Q.To * 0.1, Q.To, FMath::Max(Q.D - 0.35, 0.1)) >= 0;
			}
			if (!bBlocked) { Lux += Q.E; }
		}
	}
	return Lux / LuxPerFc;
}

void AHabersham4DGameMode::UpdateFixtureLights(bool bForce)
{
	const AHabershamPlayerController* PC = Controller();
	if (Fixtures.Num() == 0 || !PC || !PC->PlayerCameraManager) { return; }
	const FVector Eye = HabershamCoords::FromUE(PC->PlayerCameraManager->GetCameraLocation());
	if (!bForce && FVector::DistSquared(Eye, LightsAt) < 1.0) { return; }
	LightsAt = Eye;
	const bool bOutside = OutsideLightsOn();
	const bool bRooms = bLightsOn && (Walking >= 0 || bRoaming || bOutside);
	struct FPick { int32 I; double D2; double Score; };
	TArray<FPick> Rooms, Want;
	for (int32 I = 0; I < Fixtures.Num(); ++I)
	{
		const FFixture& F = Fixtures[I];
		if (!bLightsOn || (F.bOutside ? !bOutside : !bRooms) || !Reg->IsVisibleRecord(F.Record)) { continue; }
		const double D2 = FVector::DistSquared(F.At, Eye);
		if (F.bOutside && D2 > 4900.0 && LightTypes[F.Type].Peak < 500.0) { continue; }   // a porch lantern lights nothing seen from 70 m
		if (F.bOutside) { Want.Add({ I, D2, LightTypes[F.Type].Peak / FMath::Max(D2, 25.0) }); }
		else if (D2 < 3600.0)
		{
			// Rooms on this floor first: the one above or below matters only through a window.
			const bool bFloor = F.At.Y > Eye.Y - 1.0 && F.At.Y < Eye.Y + 2.0;
			Rooms.Add({ I, D2, LightTypes[F.Type].Peak / FMath::Max(D2, 4.0) * (bFloor ? 1.0 : 0.25) });
		}
	}
	Rooms.Sort([](const FPick& A, const FPick& B) { return A.Score > B.Score; });
	// Only the strongest few are lit (each costs time on the graphics card); the light bounced off the walls
	// below still counts the nearest 40, so a room does not darken with the limit.
	if (Rooms.Num() > 40) { Rooms.SetNum(40); }
	Want.Append(Rooms.GetData(), FMath::Min(Rooms.Num(), MaxRoomLights));
	Want.Sort([](const FPick& A, const FPick& B) { return A.Score > B.Score; });

	TMap<int32, int32> Slot;             // fixture -> the component already lighting it
	TArray<int32> Free;
	TSet<int32> Keep;
	for (const FPick& W : Want) { Keep.Add(W.I); }
	for (int32 S = 0; S < Lights.Num(); ++S)
	{
		if (Keep.Contains(LightFixture[S])) { Slot.Add(LightFixture[S], S); } else { Free.Add(S); }
	}
	const int32 ShadowMax = bOutside && !Here.bInside ? MaxShadowLightsNight : MaxShadowLights;
	for (int32 N = 0; N < Want.Num(); ++N)
	{
		const FFixture& F = Fixtures[Want[N].I];
		const FLightType& Ty = LightTypes[F.Type];
		int32 S = -1;
		if (const int32* Has = Slot.Find(Want[N].I)) { S = *Has; }
		else
		{
			if (Free.Num()) { S = Free.Pop(); }
			else
			{
				UPointLightComponent* L = NewObject<UPointLightComponent>(LightHolder);
				L->SetupAttachment(LightHolder->GetRootComponent());
				L->SetMobility(EComponentMobility::Movable);
				L->SetIntensityUnits(ELightUnits::Candelas);
				L->bUseInverseSquaredFalloff = true;
				L->SetSpecularScale(0.5f);
				L->SetCastShadows(false);
				L->RegisterComponent();
				S = Lights.Add(L);
				LightFixture.Add(-1);
			}
			UPointLightComponent* L = Cast<UPointLightComponent>(Lights[S]);
			LightFixture[S] = Want[N].I;
			UTextureLightProfile* Ies = Profiles[F.Type];
			L->SetIESTexture(Ies);
			const float Mult = Ies && Ies->TextureMultiplier > 0.0f ? Ies->TextureMultiplier : 1.0f;
			L->SetIntensity((float)(Ies ? Ty.Peak : Ty.Lumens / (4.0 * PI)) * CandelaK * LightScale / Mult);
			// Out to about a twentieth of a footcandle; rooms stop at the far wall and the floor.
			L->SetAttenuationRadius(F.bOutside ? (float)FMath::Clamp(FMath::Sqrt(Ty.Peak / 0.5), 9.0, 70.0) * 100.0f : Ty.Name == TEXT("L1") ? 1200.0f : 650.0f);
			L->SetUseTemperature(true);
			L->SetTemperature((float)Ty.Kelvin);
			L->SetLightColor(FLinearColor::White);
			L->SetSourceRadius(Ty.Name == TEXT("S") ? 18.0f : 5.0f);
			// The profile's straight-out direction is the light's -Y, its axis (straight down) +X.
			const FVector AimUE = HabershamCoords::DirToUE(F.Aim).GetSafeNormal();
			L->SetWorldLocationAndRotation(HabershamCoords::ToUE(F.At), FRotationMatrix::MakeFromXY(FVector(0, 0, -1), -AimUE).ToQuat());
		}
		const bool bShadow = N < ShadowMax;
		if (Lights[S]->CastShadows != bShadow) { Lights[S]->SetCastShadows(bShadow); }
		if (!Lights[S]->IsVisible()) { Lights[S]->SetVisibility(true); }
	}
	for (const int32 S : Free)
	{
		if (Lights[S]->IsVisible()) { Lights[S]->SetVisibility(false); }
		LightFixture[S] = -1;
	}
	LightsLit = Want.Num();

	// Light that bounces off the walls, floor and ceiling of the rooms around the camera. The lamps
	// above only light what they shine on, and a recessed can never shines on its own ceiling.
	// Surfaces return about half the light: E = lumens x r / (area x (1 - r)), over a 7 m circle.
	double Lm = 0.0;
	for (const FPick& W : Rooms)
	{
		const FFixture& F = Fixtures[W.I];
		if (F.At.Y > Eye.Y - 1.0 && F.At.Y < Eye.Y + 2.5) { Lm += LightTypes[F.Type].Lumens * FMath::Clamp(1.5 - FMath::Sqrt(W.D2) / 7.0, 0.0, 1.0); }
	}
	BounceLux = (float)(Lm / 420.0) * CandelaK * LightScale;
	bLightDirty = true;
}

void AHabersham4DGameMode::TickLights(float DeltaSeconds)
{
	const bool bOut = OutsideLightsOn();
	UpdateFixtureLights(bLightsDirty || bOut != bOutsideWas);
	if (bLightsDirty) { bFcDirty = true; }
	bLightsDirty = false;
	bOutsideWas = bOut;
	LightReadLeft -= DeltaSeconds;
	if (LightReadLeft <= 0.0)
	{
		LightReadLeft = 0.25;
		LightLine.Empty();
		if (Walking >= 0 || bRoaming)
		{
			const FVector Eye = Walker->EyePosition();
			FVector P = Eye - FVector(0, 1.6, 0);
			bool bOk = true;
			FString At = TEXT("on the floor where you stand");
			if (Walker->bFlying)
			{
				bOk = !Here.bInside && Ground->RayHit(Eye, Walker->LookVector(), 400.0, P);
				At = TEXT("on the ground in the crosshair");
				if (Here.bInside) { P = FVector(Eye.X, Here.FloorM + 0.05, Eye.Z); bOk = true; At = TEXT("on the floor below you"); }
			}
			if (bOk && bLightsOn)
			{
				const double Fc = FootcandlesAt(P, !Here.bInside, true, false);
				LightLine = FString::Printf(TEXT("Fixtures give %.1f fc (%.0f lux) %s"), Fc, Fc * LuxPerFc, *At);
			}
		}
	}
	if (OverlayMat && Post) { OverlayMat->SetScalarParameterValue(TEXT("Brightness"), FMath::Pow(2.0f, -Post->Settings.AutoExposureBias)); }
	if (FcMap != FcMapShown || (FcMap == 1 && bFcDirty && !bPlaying)) { BuildFcMap(); }
}

void AHabersham4DGameMode::SetFcMap(int32 Mode)
{
	FcMap = Mode;
}

/** Paints the ground with footcandles: what the installed fixtures give, or the engineer's ES1.2 values. */
void AHabersham4DGameMode::BuildFcMap()
{
	FcMapShown = FcMap;
	bFcDirty = false;
	FcLine.Empty();
	if (FcMesh) { FcMesh->ClearAllMeshSections(); }
	if (FcMap == 0 || (FcMap == 2 && PlanFc.Num() == 0) || Fixtures.Num() == 0 || !Ground->IsBuilt()) { return; }
	if (!FcMesh)
	{
		FcMesh = NewObject<UProceduralMeshComponent>(LightHolder);
		FcMesh->SetupAttachment(LightHolder->GetRootComponent());
		FcMesh->SetCastShadow(false);
		FcMesh->bUseAsyncCooking = true;
		FcMesh->RegisterComponent();
		if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Habersham4D/Materials/M_Overlay.M_Overlay"))) 
		{
			OverlayMat = UMaterialInstanceDynamic::Create(M, this);
			FcMesh->SetMaterial(0, OverlayMat);
		}
	}
	FBox2D Area(ForceInit);
	for (const FVector& V : PlanFc) { Area += FVector2D(V.X, V.Y); }
	if (PlanFc.Num() == 0)   // no photometric plan in the set: 25 m round the buildings
	{
		for (const TPair<FString, TArray<FBox>>& KV : Footprints)
		{
			if (KV.Key == TEXT("SITE")) { continue; }
			for (const FBox& B : KV.Value) { Area += FVector2D(B.Min.X - 25.0, B.Min.Z - 25.0); Area += FVector2D(B.Max.X + 25.0, B.Max.Z + 25.0); }
		}
	}
	const double Cell = 1.5;
	const int32 Nx = (int32)(Area.GetSize().X / Cell) + 1, Nz = (int32)(Area.GetSize().Y / Cell) + 1;
	TArray<float> Fc;
	Fc.Init(-1.0f, Nx * Nz);
	if (FcMap == 1)
	{
		ParallelFor(Nz, [&](int32 J)
		{
			for (int32 I = 0; I < Nx; ++I)
			{
				const double X = Area.Min.X + I * Cell, Z = Area.Min.Y + J * Cell;
				bool bUnder = false;
				for (const TPair<FString, TArray<FBox>>& KV : Footprints)
				{
					for (const FBox& B : KV.Value) { if (X > B.Min.X && X < B.Max.X && Z > B.Min.Z && Z < B.Max.Z) { bUnder = true; break; } }
					if (bUnder) { break; }
				}
				if (!bUnder && Ground->Inside(X, Z)) { Fc[J * Nx + I] = (float)FootcandlesAt(FVector(X, Ground->HeightAt(X, Z), Z), true, true, false); }
			}
		});
	}
	else
	{
		// The plan's points are ten feet apart: spread each value over its cell, weighted by distance.
		TArray<float> Wt;
		Wt.Init(0.0f, Nx * Nz);
		TArray<float> Sum;
		Sum.Init(0.0f, Nx * Nz);
		for (const FVector& V : PlanFc)
		{
			const int32 Ci = FMath::RoundToInt((V.X - Area.Min.X) / Cell), Cj = FMath::RoundToInt((V.Y - Area.Min.Y) / Cell);
			for (int32 J = FMath::Max(Cj - 2, 0); J <= FMath::Min(Cj + 2, Nz - 1); ++J)
			{
				for (int32 I = FMath::Max(Ci - 2, 0); I <= FMath::Min(Ci + 2, Nx - 1); ++I)
				{
					const double D = FVector2D::Distance(FVector2D(V.X, V.Y), FVector2D(Area.Min.X + I * Cell, Area.Min.Y + J * Cell));
					const float W = (float)FMath::Square(FMath::Max(0.0, 1.0 - D / 3.1));
					Wt[J * Nx + I] += W;
					Sum[J * Nx + I] += W * (float)V.Z;
				}
			}
		}
		for (int32 K = 0; K < Fc.Num(); ++K) { if (Wt[K] > 0.02f) { Fc[K] = Sum[K] / Wt[K]; } }
	}
	TArray<FVector> Verts, Normals;
	TArray<FVector2D> Uv;
	TArray<FColor> Colors;
	TArray<int32> Tris;
	for (int32 J = 0; J < Nz; ++J)
	{
		for (int32 I = 0; I < Nx; ++I)
		{
			const double X = Area.Min.X + I * Cell, Z = Area.Min.Y + J * Cell;
			Verts.Add(HabershamCoords::ToUE(FVector(X, FMath::Max(Ground->HeightAt(X, Z), Ground->DesignAt(X, Z)) + 0.22, Z)));
			Normals.Add(FVector::UpVector);
			FColor C = BandColor(FMath::Max(Fc[J * Nx + I], 0.0f));
			C.A = 190;
			Colors.Add(C);
			if (I + 1 < Nx && J + 1 < Nz)
			{
				const int32 K = J * Nx + I;
				if (Fc[K] >= 0 && Fc[K + 1] >= 0 && Fc[K + Nx] >= 0 && Fc[K + Nx + 1] >= 0) { Tris.Append({ K, K + Nx, K + 1, K + 1, K + Nx, K + Nx + 1 }); }
			}
		}
	}
	FcMesh->CreateMeshSection(0, Verts, Tris, Normals, Uv, Colors, TArray<FProcMeshTangent>(), false);

	// Drives and parking: average, darkest, and how much is dim.
	int32 N = 0, Dim = 0, Dark = 0;
	double Sum = 0.0, Min = 1e9;
	TArray<FBox> Paved;
	for (int32 I = 0; I < Reg->Records.Num(); ++I) { if (Str(Reg->Records[I], TEXT("category")) == TEXT("gravel_parking")) { Paved.Add(Reg->Boxes[I]); } }
	for (int32 J = 0; J < Nz; ++J)
	{
		for (int32 I = 0; I < Nx; ++I)
		{
			const float V = Fc[J * Nx + I];
			const double X = Area.Min.X + I * Cell, Z = Area.Min.Y + J * Cell;
			if (V < 0 || !Paved.ContainsByPredicate([X, Z](const FBox& B) { return X > B.Min.X && X < B.Max.X && Z > B.Min.Z && Z < B.Max.Z; })) { continue; }
			++N; Sum += V; Min = FMath::Min(Min, (double)V);
			if (V < 0.5f) { ++Dim; }
			if (V < 0.2f) { ++Dark; }
		}
	}
	if (N > 0)
	{
		FcAverage = Sum / N;
		FcLine = FString::Printf(TEXT("Drives and parking: average %.1f fc, darkest %.1f; %.0f%% under 0.5 fc, %.0f%% under 0.2 fc"), Sum / N, Min, 100.0 * Dim / N, 100.0 * Dark / N);
		UE_LOG(LogHabersham, Log, TEXT("Footcandle map (%s): %s"), FcMap == 1 ? TEXT("installed fixtures") : TEXT("ES1.2"), *FcLine);
	}
}
