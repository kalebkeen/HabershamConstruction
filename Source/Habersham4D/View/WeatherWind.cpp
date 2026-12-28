// Wind and the tornado. What goes at what speed comes from the Enhanced Fujita scale (NOAA Storm
// Prediction Center, damage indicators 5 apartments, 26 poles, 27 hardwood trees): each piece gets
// its own speed between the published lower and upper bound, around the expected one.
#include "View/WeatherActor.h"
#include "Habersham4D.h"
#include "Data/HabershamCoords.h"
#include "Sim/SiteGround.h"
#include "View/ElementsActor.h"
#include "Components/InstancedStaticMeshComponent.h"

namespace
{
	constexpr double MpsPerMph = 0.44704;
	constexpr double DesignMph = 120.0;       // S1.0: basic wind speed, ASCE 7-16, exposure B
	constexpr double CoreRadius = 32.0;       // of the strongest wind, meters (an assumption)
	constexpr double Travel = 14.0;           // m/s, about 30 mph
	constexpr double Approach = 260.0;        // starts and ends this far from the point aimed at
	constexpr double CloudBase = 230.0;
	constexpr float Never = 1e9f;
	constexpr int32 MaxBits = 700;

	struct FRange { double Lb, Exp, Ub; };
	const FRange Trim = { 63, 76, 95 };         // apartments, degree 1: threshold of visible damage
	const FRange Cladding = { 82, 124, 160 };   // degrees 2 to 4: a fifth gone by about 100 mph, half at 124
	const FRange Covering = { 107, 124, 146 };  // degree 3: roof decking lifts, over 20 % of covering lost
	const FRange RoofFrame = { 120, 138, 158 }; // degree 4: roof structure
	const FRange TopStory = { 138, 158, 184 };  // degree 5: most top story walls
	const FRange NextStory = { 155, 180, 205 }; // degree 6: top two stories
	const FRange LastStory = { 205, 218, 235 }; // degree 7, total destruction: the scale gives no speed, so past degree 6
	const FRange Uproot = { 76, 91, 118 };      // hardwood trees, degree 3
	const FRange PoleDown = { 99, 118, 138 };   // free-standing poles, degree 3
	const FRange Scaffold = { 60, 75, 90 };     // not in the scale: an assumption
	const FRange Carport = { 115, 120, 130 };   // submittal 02-180400: 115 mph ultimate design

	float Pick(const FRange& R, double U) { return (float)(U < 0.5 ? FMath::Lerp(R.Lb, R.Exp, U * 2.0) : FMath::Lerp(R.Exp, R.Ub, U * 2.0 - 1.0)); }
	double Hash01(uint32 N) { return (HashCombineFast(GetTypeHash(N), 0x9e3779b9u) * 2654435761u >> 8) / (double)(1 << 24); }
}

double AHabershamWeather::EfSpeed(int32 Ef)
{
	// The middle of each rating's three-second gust (EF5 is anything over 200).
	static const double S[] = { 75.0, 98.0, 123.0, 150.0, 183.0, 215.0 };
	return S[FMath::Clamp(Ef, 0, 5)];
}

void AHabershamWeather::SetLimits()
{
	Limit.Init(Never, Reg->Num());
	// The top story of each building.
	TMap<int32, int32> Top;
	auto Story = [this](int32 I) { const FString& L = Reg->LevelNames[Reg->LevelId[I]]; return L.Len() == 2 && L[0] == 'L' ? L[1] - '0' : 0; };
	for (int32 I = 0; I < Reg->Num(); ++I) { int32& V = Top.FindOrAdd(Reg->BuildingId[I]); V = FMath::Max(V, Story(I)); }
	const TMap<FName, FRange> Parts = {
		{ "gutters", Trim }, { "downspouts", Trim }, { "fascia", Trim }, { "soffit", Trim },
		{ "siding", Cladding }, { "wrb", Covering }, { "brick_veneer", Covering }, { "windows", Covering }, { "garage_doors", Covering },
		{ "roofing", Covering }, { "roof_underlayment", Covering }, { "roof_decking", Covering }, { "roof_trusses", RoofFrame }, { "attic_insulation", RoofFrame }, { "pavilion_structure", RoofFrame },
		{ "scaffolding", Scaffold }, { "carports", Carport } };
	const TSet<FName> OfSlab = { "floor_finish", "carpet", "slab", "under_slab_plumbing", "stairs" };
	for (int32 I = 0; I < Reg->Num(); ++I)
	{
		const FName C = Cat[I];
		if (C == "landscape" || C == "light_poles") { continue; }
		const FRange* R = Parts.Find(C);
		const int32 S = Story(I);
		if (R)
		{
			const bool bRoof = C == "roofing" || C == "roof_underlayment" || C == "roof_decking" || C == "roof_trusses" || C == "attic_insulation";
			// One roof per building in the model, so it goes layer by layer at one building's speed.
			const double U = bRoof ? Hash01(7000 + Reg->BuildingId[I]) : Hash01(I);
			Limit[I] = Pick(*R, U) + (C == "roof_underlayment" ? 2.0f : C == "roof_decking" ? 5.0f : 0.0f);
		}
		else if (S > 0 && !(S == 1 && OfSlab.Contains(C)))
		{
			const int32 Down = Top[Reg->BuildingId[I]] - S;
			Limit[I] = Pick(Down == 0 ? TopStory : Down == 1 ? NextStory : LastStory, Hash01(I));
		}
		else { continue; }
		Windy.Add(I);
	}
	// Siding, barrier and veneer are filed under the exterior: none outlasts the wall behind it by much.

	// Trees: a trunk and the crown over it; poles with their heads.
	for (const TCHAR* C : { TEXT("landscape"), TEXT("light_poles") })
	{
		const TArray<int32>* L = ByCat.Find(C);
		if (!L) { continue; }
		const bool bPole = FCString::Strcmp(C, TEXT("light_poles")) == 0;
		for (const int32 I : *L)
		{
			const FVector S = Reg->SizeOf(I);
			if (S.Y < 1.5 || S.Y < 2.0 * S.X) { continue; }   // a trunk or pole: tall and thin
			FTreeGroup G;
			G.bPole = bPole;
			G.Base = Reg->CenterOf(I) - FVector(0, S.Y * 0.5, 0);
			G.Records.Add(I);
			for (const int32 K : *L)
			{
				const FVector D = Reg->CenterOf(K) - Reg->CenterOf(I);
				if (K != I && D.Y > 0.0 && D.Y < S.Y * 2.0 && FMath::Sqrt(D.X * D.X + D.Z * D.Z) < (bPole ? 1.2 : 0.3)) { G.Records.Add(K); }
			}
			for (const int32 K : G.Records)
			{
				G.Rest.Add(Reg->CenterOf(K));
				G.Rot.Add(Reg->RotOf(K));
				G.Height = FMath::Max(G.Height, Reg->Boxes[K].Max.Y - G.Base.Y);
			}
			G.LimitMph = Pick(bPole ? PoleDown : Uproot, Hash01(I));
			Trees.Add(G);
		}
	}
}

FVector AHabershamWeather::WindVector(const FVector& P) const
{
	// Straight wind from the southwest (a direction chosen here; the plans name none).
	FVector W = FVector(0.7071, 0.0, -0.7071) * WindNow * MpsPerMph;
	if (bTornado)
	{
		const FVector D(P.X - TornadoAt.X, 0.0, P.Z - TornadoAt.Z);
		const double R = FMath::Max(D.Size(), 0.5);
		const double Vm = FMath::Max(TornadoMph * MpsPerMph - Travel, 5.0);
		const double Vt = R < CoreRadius ? Vm * R / CoreRadius : Vm * FMath::Pow(CoreRadius / R, 0.8);
		const FVector Out = D / R;
		// Counterclockwise seen from above (north is -z), drawn in, and up in the core.
		const FVector Round(Out.Z, 0.0, -Out.X);
		W += Round * Vt - Out * Vt * (R > CoreRadius * 0.5 ? 0.35 : 0.0) + TornadoDir * Travel * FMath::Min(1.0, CoreRadius * 2.0 / R);
		W.Y += R < CoreRadius * 1.6 ? Vt * 0.45 : 0.0;
	}
	return W;
}

double AHabershamWeather::GustAt(const FVector& P) const
{
	const FVector W = WindVector(P);
	return FMath::Sqrt(W.X * W.X + W.Z * W.Z) / MpsPerMph;
}

void AHabershamWeather::StartTornado(int32 Ef, const FVector& Through)
{
	TornadoEf = FMath::Clamp(Ef, 0, 5);
	TornadoMph = EfSpeed(TornadoEf);
	TornadoDir = FVector(0.7660, 0.0, -0.6428);   // toward the northeast, the usual track
	TornadoFrom = FVector(Through.X, 0.0, Through.Z) - TornadoDir * Approach;
	TornadoRun = 0.0;
	TornadoTime = 0.0;
	TornadoAt = TornadoFrom;
	bTornado = true;
}

void AHabershamWeather::SkipWind()
{
	WindNow = WindMph;
	GloomNow = GloomTarget();
	WindDamage();
	for (FTreeGroup& G : Trees) { G.Lean = G.LeanTo; }
	bSwayed = false;
	SwayTrees(0.0f);
	for (int32 K = 0; K < 80; ++K) { TickBits(0.05f); }
	Reg->Flush();
}

void AHabershamWeather::SkipTornado(double Seconds)
{
	GloomNow = GloomTarget();
	for (double S = 0.0; S < Seconds && bTornado; S += 0.1)
	{
		TornadoTime += 0.1;
		TornadoRun += Travel * 0.1;
		TornadoAt = TornadoFrom + TornadoDir * TornadoRun;
		WindDamage();
		SwayTrees(0.1f);
		TickBits(0.1f);
	}
	Reg->Flush();
}

void AHabershamWeather::TickWind(float Dt)
{
	WindNow = FMath::FInterpConstantTo(WindNow, WindMph, Dt, 12.0f);
	const bool bWind = WindNow > 0.5;
	if (bTornado)
	{
		TornadoTime += Dt;
		TornadoRun += Travel * Dt;
		TornadoAt = TornadoFrom + TornadoDir * TornadoRun;
		TornadoAt += FVector(FMath::Sin(TornadoTime * 0.7), 0.0, FMath::Cos(TornadoTime * 0.5)) * 4.0;
		const double Gy = Ground->Inside(TornadoAt.X, TornadoAt.Z) ? Ground->HeightAt(TornadoAt.X, TornadoAt.Z) : Ground->HeightAt(FMath::Clamp(TornadoAt.X, -100.0, 85.0), FMath::Clamp(TornadoAt.Z, -175.0, 190.0));
		const float In = (float)FMath::Clamp(FMath::Min(TornadoTime / 4.0, (Approach * 2.0 - TornadoRun) / 50.0), 0.0, 1.0);
		// The funnel: rings of dark puffs, widening and trailing toward the cloud, turning faster low down.
		for (int32 K = 0; K < 620; ++K)
		{
			const double U = FMath::Pow((K + 0.5) / 620.0, 1.25);
			const double H = U * CloudBase;
			const double R = 5.0 + 4.0 * U + 46.0 * FMath::Pow(U, 3.0);
			const double A = K * 2.39996 - TornadoTime * (2.8 - 1.9 * U);
			const FVector Lean = -TornadoDir * 45.0 * U * U + FVector(FMath::Sin(U * 5.0 + TornadoTime * 0.5), 0.0, FMath::Cos(U * 4.0 + TornadoTime * 0.4)) * 7.0 * U;
			const FVector P = TornadoAt + Lean + FVector(FMath::Cos(A) * R * 0.6, Gy + H, FMath::Sin(A) * R * 0.6);
			const double S = R * (0.9 + 0.35 * Hash01(K)) + 3.0;
			const float G = 0.085f + 0.07f * (float)Hash01(K + 900);
			Puff(P, FVector(S, S * 1.25, S), FLinearColor(G * 1.04f, G, G * 0.95f), 0.5f * In);
		}
		// The cloud it hangs from.
		for (int32 K = 0; K < 90; ++K)
		{
			const double A = K * 2.39996 - TornadoTime * 0.25, R = 22.0 * FMath::Sqrt((double)K);
			Puff(TornadoAt - TornadoDir * 45.0 + FVector(FMath::Cos(A) * R, Gy + CloudBase + 16.0 + 14.0 * Hash01(K), FMath::Sin(A) * R), FVector(85.0, 34.0, 85.0), FLinearColor(0.12f, 0.125f, 0.135f), 0.7f * In);
		}
		// Dust and dirt round its foot.
		for (int32 K = 0; K < 240; ++K)
		{
			const double Life = FMath::Frac(TornadoTime * 0.35 + Hash01(K + 40));
			const double R = 6.0 + (CoreRadius * 0.95) * FMath::Sqrt(Hash01(K + 333)) * (0.5 + 0.5 * Life);
			const double A = Hash01(K + 77) * 6.283 - TornadoTime * 2.6 * FMath::Min(1.0, 14.0 / R + 0.3);
			const double S = 4.0 + 9.0 * Life;
			Puff(TornadoAt + FVector(FMath::Cos(A) * R, Gy + 1.0 + 17.0 * Life * Hash01(K + 5), FMath::Sin(A) * R), FVector(S, S * 0.8, S), FLinearColor(0.22f, 0.17f, 0.125f), 0.55f * In * (1.0f - (float)Life * 0.7f));
		}
		TornadoLine = FString::Printf(TEXT("EF%d, gusts to %.0f mph, %s the point aimed at. %.0f mph where you are."), TornadoEf, TornadoMph,
			TornadoRun < Approach ? *FString::Printf(TEXT("%.0f ft from"), (Approach - TornadoRun) / HabershamCoords::Ft) : TEXT("past"), GustAt(Eye));
		if (TornadoRun > Approach * 2.0)
		{
			bTornado = false;
			TornadoLine = FString::Printf(TEXT("EF%d went through (gusts to %.0f mph; the buildings are designed for %.0f)."), TornadoEf, TornadoMph, DesignMph);
		}
	}
	if (bWind || bTornado)
	{
		DamageLeft -= Dt;
		if (DamageLeft <= 0.0) { DamageLeft = 0.15; WindDamage(); }
		// Dust on the wind, once there is enough to lift it.
		if (WindNow > 30.0)
		{
			const FVector W = WindVector(Eye);
			for (int32 K = 0; K < 60; ++K)
			{
				const double Sx = Hash01(K) * 90.0, Sz = Hash01(K + 100) * 90.0;
				const FVector P(Eye.X + FMath::Fmod(Sx + W.X * Clock, 90.0) - 45.0, 0.0, Eye.Z - 45.0 + FMath::Fmod(FMath::Fmod(Sz + W.Z * Clock, 90.0) + 90.0, 90.0));
				const double S = 3.0 + 4.0 * Hash01(K + 200);
				Puff(FVector(P.X, Ground->HeightAt(P.X, P.Z) + 0.6 + Hash01(K + 300) * 2.0, P.Z), FVector(S, S * 0.4, S), FLinearColor(0.5f, 0.43f, 0.34f), (RainInHr > 0.0 ? 0.04f : 0.12f) * (float)FMath::Clamp((WindNow - 30.0) / 50.0, 0.0, 1.0));
			}
		}
	}
	if (bWind || WindMph > 0.0)
	{
		WindLine = FString::Printf(TEXT("%.0f mph gusts from the southwest. Design wind on S1.0 is %.0f mph; the carports are rated 115."), WindNow, DesignMph);
	}
	if (WindLost + TreesDown > 0)
	{
		const FString Lost = FString::Printf(TEXT(" Lost: %s pieces, %d trees and poles down."), *FText::AsNumber(WindLost).ToString(), TreesDown);
		if (bWind || WindMph > 0.0) { WindLine += Lost; }
		else if (!TornadoLine.IsEmpty() && !TornadoLine.Contains(TEXT("Lost:"))) { TornadoLine += Lost; }
	}
	if (bWind || bTornado || bSwayed) { SwayTrees(Dt); }
}

void AHabershamWeather::WindDamage()
{
	const double Most = WindNow + (bTornado ? TornadoMph + 5.0 : 0.0);
	if (Most < 55.0) { return; }
	int32 Throws = 0;
	const int32 Was = WindLost;
	for (const int32 I : Windy)
	{
		if (Limit[I] > Most || !Reg->IsVisibleRecord(I)) { continue; }
		const FVector C = Reg->CenterOf(I);
		if (bTornado)
		{
			// A long or building-sized piece goes when the wind over any part of it is enough.
			const FBox& B = Reg->Boxes[I];
			const FVector Near(FMath::Clamp(TornadoAt.X, B.Min.X, B.Max.X), C.Y, FMath::Clamp(TornadoAt.Z, B.Min.Z, B.Max.Z));
			const FVector Mid = FMath::Lerp(C, Near, 0.6);
			if (GustAt(Mid) < Limit[I]) { continue; }
		}
		else if (WindNow < Limit[I]) { continue; }
		// One piece at a time: a sudden gust still takes a few seconds to strip a wall.
		if (Rng.FRand() > 0.35f && Throws > 0) { continue; }
		Reg->SetLost(I);
		++WindLost;
		if (Throws < 45) { Throw(I, WindVector(C)); ++Throws; }
	}
	for (int32 K = 0; K < Trees.Num(); ++K)
	{
		if (!Trees[K].bDown && Reg->IsVisibleRecord(Trees[K].Records[0]) && GustAt(Trees[K].Base) > Trees[K].LimitMph) { Topple(K); }
	}
	if (WindLost != Was) { ++DamageSerial; bTerrainDirty = true; }
}

void AHabershamWeather::Topple(int32 Group)
{
	FTreeGroup& G = Trees[Group];
	G.bDown = true;
	G.Dir = WindVector(G.Base).GetSafeNormal2D();
	FVector W = WindVector(G.Base);
	W.Y = 0.0;
	G.Dir = W.GetSafeNormal();
	G.LeanTo = G.bPole ? 88.0 : 80.0;
	++TreesDown;
}

void AHabershamWeather::Replanted(int32 Record)
{
	for (FTreeGroup& G : Trees)
	{
		const int32 K = G.Records.Find(Record);
		if (K < 0) { continue; }
		G.Rest[K] = Reg->CenterOf(Record);
		G.Rot[K] = Reg->RotOf(Record);
		if (K == 0) { G.Base = G.Rest[0] - FVector(0, Reg->SizeOf(Record).Y * 0.5, 0); }
	}
}

void AHabershamWeather::SwayTrees(float Dt)
{
	const bool bBlow = WindNow > 0.5 || bTornado;
	bSwayed = bBlow;
	for (int32 K = 0; K < Trees.Num(); ++K)
	{
		FTreeGroup& G = Trees[K];
		if (G.bDown) { if (G.Lean >= G.LeanTo && Dt > 0.0f && G.Lean > 1.0) { continue; } G.Lean = FMath::Min(G.Lean + FMath::Max(Dt, 0.02f) * (20.0 + G.Lean * 2.0), G.LeanTo); }
		else
		{
			if (G.bPole || !Reg->IsVisibleRecord(G.Records[0])) { continue; }
			FVector W = WindVector(G.Base);
			W.Y = 0.0;
			const double Mph = W.Size() / MpsPerMph;
			if (Mph > 0.5) { G.Dir = W.GetSafeNormal(); }
			const double Bend = FMath::Min(Mph * Mph / 420.0, 24.0);   // degrees, an easy curve for the eye
			G.Lean = Bend * (1.0 + 0.35 * FMath::Sin(Clock * 2.1 + K * 1.7) + 0.2 * FMath::Sin(Clock * 5.3 + K));
			if (G.Lean > 0.0) { bSwayed = true; }
		}
		const double Rot = FMath::RadiansToDegrees(FMath::Atan2(G.Dir.X, G.Dir.Z));
		const double A = FMath::DegreesToRadians(G.Lean);
		for (int32 N = 0; N < G.Records.Num(); ++N)
		{
			const FVector D = G.Rest[N] - G.Base;
			const FVector P = G.Base + FVector(D.X, 0.0, D.Z) + FVector(0, 1, 0) * D.Y * FMath::Cos(A) + G.Dir * D.Y * FMath::Sin(A);
			Reg->SetPose(G.Records[N], P, G.Lean > 0.0 ? Rot : G.Rot[N], G.Lean);
		}
	}
}

void AHabershamWeather::Throw(int32 I, const FVector& Wind)
{
	const FVector S = Reg->SizeOf(I);
	const int32 N = FMath::Clamp((int32)(FMath::Max3(S.X, S.Y, S.Z) / 1.6), 1, 8);
	for (int32 K = 0; K < N; ++K)
	{
		FBit B;
		const FVector Half = S * 0.5;
		B.P = Reg->CenterOf(I) + FVector(Rng.FRandRange(-Half.X, Half.X), Rng.FRandRange(-Half.Y, Half.Y), Rng.FRandRange(-Half.Z, Half.Z)) * 0.8;
		B.Size = FVector(FMath::Clamp(S.X, 0.03, 1.2 + Rng.FRand()), FMath::Clamp(S.Y, 0.03, 1.2), FMath::Clamp(S.Z, 0.03, 1.2 + Rng.FRand()));
		if (B.Size.GetMin() > 0.2) { B.Size.Y = 0.06; }   // boards and sheets, not blocks
		B.V = Wind * Rng.FRandRange(0.15f, 0.5f) + FVector(0, Rng.FRandRange(0.0f, 5.0f), 0);
		B.C = Reg->BaseColors[I];
		B.Axis = Rng.VRand();
		B.Spin = Rng.FRandRange(-9.0f, 9.0f);
		if (Bits.Num() < MaxBits) { Bits.Add(B); }
		else { Bits[NextBit] = B; NextBit = (NextBit + 1) % MaxBits; }
	}
	bBitsDirty = true;
}

void AHabershamWeather::TickBits(float Dt)
{
	bool bMoving = bBitsDirty;
	for (FBit& B : Bits)
	{
		const FVector W = WindVector(B.P);
		if (B.bRest) { if (W.Size() < 45.0 || Rng.FRand() > 0.01f) { continue; } B.bRest = false; B.V = FVector(0, 4, 0); }
		bMoving = true;
		// Light sheets follow the wind; gravity brings them down.
		const double Light = FMath::Clamp(0.06 / FMath::Max(B.Size.X * B.Size.Y * B.Size.Z, 0.002), 0.3, 2.0);
		B.V += ((W - B.V) * Light * 0.8 + FVector(0, -9.81, 0)) * Dt;
		B.P += B.V * Dt;
		B.Angle += B.Spin * Dt;
		const double Gy = Ground->HeightAt(B.P.X, B.P.Z) + 0.12;
		if (B.P.Y < Gy)
		{
			B.P.Y = Gy;
			if (B.V.Size2D() < 5.0 || W.Size() < 18.0) { B.bRest = true; B.V = FVector::ZeroVector; B.Axis = FVector(0, 0, 1); }
			else { B.V.Y = -B.V.Y * 0.35; B.V *= FVector(0.7, 1.0, 0.7); }
		}
	}
	if (!bMoving) { return; }
	bBitsDirty = false;
	while (BitMesh->GetInstanceCount() < Bits.Num()) { BitMesh->AddInstance(FTransform(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector), true); }
	const int32 N = BitMesh->GetInstanceCount();
	if (N == 0) { return; }
	TArray<FTransform> X;
	X.Init(FTransform(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector), N);
	for (int32 K = 0; K < Bits.Num(); ++K)
	{
		const FBit& B = Bits[K];
		FVector S = HabershamCoords::SizeToScale(B.Size);
		if (B.bRest && S.Z > S.X) { Swap(S.X, S.Z); }
		X[K] = FTransform(FQuat(B.Axis, B.Angle), HabershamCoords::ToUE(B.P), S);
		BitMesh->SetCustomData(K, TArray<float>{ B.C.R, B.C.G, B.C.B, 0.0f }, false);
	}
	BitMesh->BatchUpdateInstancesTransforms(0, X, true, true, true);
}
