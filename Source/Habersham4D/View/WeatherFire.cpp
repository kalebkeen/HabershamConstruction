// Fire. It spreads by touch and nearness from element to element, faster upward; drywall shields
// what is behind it until it fails; sprinkler heads open in the heat and put out what they reach.
// Times are rough, round numbers chosen for a believable picture: this is not a fire model.
#include "View/WeatherActor.h"
#include "Habersham4D.h"
#include "Data/HabershamCoords.h"
#include "Sim/SiteGround.h"
#include "View/ElementsActor.h"
#include "Components/PointLightComponent.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"

namespace
{
	constexpr double FireRate = 30.0;      // fire seconds per second on screen
	constexpr double Reach = 1.1;          // meters between elements that fire can cross
	constexpr double GridCell = 2.0;
	constexpr double HeadReach = 3.66;     // 12 ft: light-hazard spacing is at most 15 ft
	constexpr int32 MaxFlames = 26;
	constexpr int32 MaxSmoke = 520;

	struct FFuel { double Ignite; double Burn; };   // seconds of full exposure to catch, seconds alight
	const TMap<FName, FFuel>& Fuels()
	{
		static const TMap<FName, FFuel> F = {
			{ "furniture", { 60, 900 } }, { "carpet", { 100, 500 } }, { "interior_doors", { 260, 1200 } }, { "ext_unit_doors", { 500, 1500 } }, { "riser_door", { 900, 1500 } },
			{ "cabinets", { 200, 1200 } }, { "countertops", { 400, 900 } }, { "wall_framing", { 260, 1800 } }, { "door_frames", { 400, 1200 } },
			{ "floor_framing", { 300, 2000 } }, { "stairs", { 400, 1800 } }, { "roof_trusses", { 240, 1500 } }, { "roof_decking", { 240, 1200 } },
			{ "roof_underlayment", { 120, 300 } }, { "roofing", { 360, 1500 } }, { "wrb", { 90, 240 } }, { "fascia", { 300, 900 } }, { "floor_finish", { 240, 700 } },
			{ "landscape", { 500, 500 } } };
		return F;
	}
	/** Does not feed the fire but fails in it: seconds of exposure. */
	double FailsAfter(FName C)
	{
		static const TMap<FName, double> F = {
			{ "drywall", 1800 }, { "hat_channel", 2000 }, { "windows", 300 }, { "patio_doors", 400 }, { "siding", 1500 }, { "soffit", 900 }, { "wall_insulation", 900 }, { "attic_insulation", 900 },
			{ "hvac_rough", 1100 }, { "hvac_equipment", 1100 }, { "plumbing_rough", 1200 }, { "plumbing_fixtures", 1500 }, { "electrical_rough", 900 }, { "electrical_devices", 700 },
			{ "fire_alarm_devices", 500 }, { "fire_alarm_rough", 900 }, { "appliances", 1500 }, { "backsplash", 1500 }, { "gutters", 900 }, { "downspouts", 900 }, { "unit_signage", 500 }, { "gypcrete", 3600 } };
		const double* V = F.Find(C);
		return V ? *V : 0.0;
	}
	double Gap(const FBox& A, const FBox& B)
	{
		const double X = FMath::Max3(A.Min.X - B.Max.X, B.Min.X - A.Max.X, 0.0), Y = FMath::Max3(A.Min.Y - B.Max.Y, B.Min.Y - A.Max.Y, 0.0), Z = FMath::Max3(A.Min.Z - B.Max.Z, B.Min.Z - A.Max.Z, 0.0);
		return FMath::Sqrt(X * X + Y * Y + Z * Z);
	}
	FVector NearestIn(const FBox& B, const FVector& P) { return FVector(FMath::Clamp(P.X, B.Min.X, B.Max.X), FMath::Clamp(P.Y, B.Min.Y, B.Max.Y), FMath::Clamp(P.Z, B.Min.Z, B.Max.Z)); }
	const FLinearColor Char(0.012f, 0.010f, 0.009f);
}

void AHabershamWeather::BuildFireGrid()
{
	FireState.Init(Cold, Reg->Num());
	Heat.Init(0.0f, Reg->Num());
	FireGrid.Reset();
	Heads.Reset();
	for (int32 I = 0; I < Reg->Num(); ++I)
	{
		if (!Reg->IsVisibleRecord(I)) { continue; }
		if (Cat[I] == "sprinkler_heads") { Heads.Add({ I }); }
		if (!Fuels().Contains(Cat[I]) && FailsAfter(Cat[I]) <= 0.0) { continue; }
		const FBox& B = Reg->Boxes[I];
		for (int32 X = FMath::FloorToInt(B.Min.X / GridCell); X <= FMath::FloorToInt(B.Max.X / GridCell); ++X)
		{
			for (int32 Y = FMath::FloorToInt(B.Min.Y / GridCell); Y <= FMath::FloorToInt(B.Max.Y / GridCell); ++Y)
			{
				for (int32 Z = FMath::FloorToInt(B.Min.Z / GridCell); Z <= FMath::FloorToInt(B.Max.Z / GridCell); ++Z) { FireGrid.FindOrAdd(FIntVector(X, Y, Z)).Add(I); }
			}
		}
	}
}

bool AHabershamWeather::StartFire(int32 Record)
{
	if (Record < 0) { return false; }
	if (FireState.Num() == 0) { BuildFireGrid(); }
	// The nearest thing that burns within 2 m of what was pointed at.
	int32 Best = -1;
	double BestGap = 2.0;
	const FBox& A = Reg->Boxes[Record];
	const FVector Mid = NearestIn(A, A.GetCenter());
	if (Fuels().Contains(Cat[Record]) && FireState[Record] == Cold) { Best = Record; }
	else
	{
		for (int32 I = 0; I < Reg->Num(); ++I)
		{
			if (!Reg->IsVisibleRecord(I) || FireState[I] != Cold || !Fuels().Contains(Cat[I])) { continue; }
			const double G = Gap(A, Reg->Boxes[I]) + 0.02 * FVector::Dist(Mid, Reg->CenterOf(I));
			if (G < BestGap) { BestGap = G; Best = I; }
		}
	}
	if (Best < 0) { return false; }
	if (!bFire) { FireTime = 0.0; }
	bFire = true;
	FireStarted = Reg->CategoryLabel(Best).ToLower();
	Ignite(Best);
	return true;
}

void AHabershamWeather::Ignite(int32 I)
{
	const FFuel* F = Fuels().Find(Cat[I]);
	if (!F || FireState[I] != Cold) { return; }
	FireState[I] = Alight;
	FBurn B;
	B.I = I;
	B.Full = B.Left = F->Burn * (0.8 + 0.4 * Rng.FRand());
	const FBox& A = Reg->Boxes[I];
	const FBox Wide = A.ExpandBy(FVector(Reach), FVector(Reach, Reach * 1.8, Reach));
	TSet<int32> Found;
	TArray<int32> Boards;
	for (int32 X = FMath::FloorToInt(Wide.Min.X / GridCell); X <= FMath::FloorToInt(Wide.Max.X / GridCell); ++X)
	{
		for (int32 Y = FMath::FloorToInt(Wide.Min.Y / GridCell); Y <= FMath::FloorToInt(Wide.Max.Y / GridCell); ++Y)
		{
			for (int32 Z = FMath::FloorToInt(Wide.Min.Z / GridCell); Z <= FMath::FloorToInt(Wide.Max.Z / GridCell); ++Z)
			{
				if (const TArray<int32>* L = FireGrid.Find(FIntVector(X, Y, Z)))
				{
					for (const int32 K : *L) { if (K != I && !Found.Contains(K) && Reg->Boxes[K].Intersect(Wide)) { Found.Add(K); if (Cat[K] == "drywall" || Cat[K] == "gypcrete") { Boards.Add(K); } } }
				}
			}
		}
	}
	for (const int32 K : Found)
	{
		if (FireState[K] != Cold) { continue; }
		const FBox& C = Reg->Boxes[K];
		const double G = Gap(A, C);
		const double Up = C.GetCenter().Y - A.GetCenter().Y;
		const double Near = FMath::Clamp(1.0 - G / (Up > 0.3 ? Reach * 1.8 : Reach), 0.0, 1.0);
		if (Near <= 0.0) { continue; }
		// A big piece (a whole roof, a long wall) needs more fire under it than a small one.
		const double Big = FMath::Max3(C.GetSize().X, C.GetSize().Y, C.GetSize().Z);
		const float Rate = (float)(Near * (Up > 0.3 ? 1.7 : Up < -0.5 ? 0.35 : 0.9) / FMath::Max(1.0, Big / 4.0));
		const FVector To = NearestIn(C, A.GetCenter()), From = NearestIn(A, To);
		int32 Shield = -1;
		for (const int32 D : Boards)
		{
			if (D == K) { continue; }
			const FBox& W = Reg->Boxes[D];
			const FVector A1 = FMath::Lerp(From, A.GetCenter(), 0.3), C1 = FMath::Lerp(To, C.GetCenter(), 0.3);
			if (FMath::LineBoxIntersection(W, A1, C1, C1 - A1)) { Shield = D; break; }
		}
		B.To.Add({ K, Shield, Rate });
	}
	BurningNow.Add(MoveTemp(B));
}

void AHabershamWeather::StepFire(double Dt)
{
	FireTime += Dt;
	TArray<int32> Catch;
	const double RainCool = FMath::Clamp(RainInHr * 0.12, 0.0, 0.8);   // on what is open to the sky
	for (FBurn& B : BurningNow)
	{
		B.Left -= Dt;
		const double Age = B.Full - B.Left;
		const FVector C = Reg->CenterOf(B.I);
		if (FireState[B.I] == Alight && Reg->IsVisibleRecord(B.I))
		{
			Reg->SetTint(B.I, FMath::Lerp(Reg->BaseColors[B.I], Char, (float)FMath::Clamp(Age / (B.Full * 0.45), 0.0, 1.0)));
		}
		const double Strong = FMath::Clamp(Age / 60.0, 0.1, 1.0) * (RainCool > 0.0 && C.Y > CoverAt(C.X, C.Z) ? 1.0 - RainCool : 1.0);
		for (const FSpread& S : B.To)
		{
			if (FireState[S.To] != Cold) { continue; }
			if (S.Barrier >= 0 && !Reg->IsLost(S.Barrier)) { continue; }
			float& H = Heat[S.To];
			const float Was = H;
			H += (float)(S.Rate * Strong * Dt);
			if (const FFuel* F = Fuels().Find(Cat[S.To])) { if (Was < F->Ignite && H >= F->Ignite) { Catch.Add(S.To); } }
			else
			{
				const double Fail = FailsAfter(Cat[S.To]);
				if (H >= Fail) { FireState[S.To] = Gone; Reg->SetLost(S.To); ++Burnt; }
				else if (FMath::Floor(H / 200.0f) != FMath::Floor(Was / 200.0f)) { Reg->SetTint(S.To, FMath::Lerp(Reg->BaseColors[S.To], Char, (float)FMath::Min(H / Fail * 1.3, 0.95))); }
			}
		}
	}
	// Sprinklers: a head opens after a minute of fire within reach below it, then soaks its circle.
	if (Heads.Num() > 0 && BurningNow.Num() > 0)
	{
		for (FHead& H : Heads)
		{
			if (Reg->IsLost(H.I)) { continue; }
			const FVector P = Reg->CenterOf(H.I);
			const FBox Under(P - FVector(HeadReach, 3.2, HeadReach), P + FVector(HeadReach, 0.3, HeadReach));
			for (FBurn& B : BurningNow)
			{
				if (!Reg->Boxes[B.I].Intersect(Under)) { continue; }
				const FVector N = NearestIn(Reg->Boxes[B.I], P);
				const double D = FMath::Sqrt(FMath::Square(N.X - P.X) + FMath::Square(N.Z - P.Z));
				if (D > HeadReach) { continue; }
				if (!H.bOpen) { H.Heat += Dt * (1.3 - D / HeadReach); if (H.Heat > 60.0) { H.bOpen = true; ++HeadsOpen; } break; }
				B.Quench += Dt;
				for (const FSpread& S : B.To) { Heat[S.To] = FMath::Max(0.0f, Heat[S.To] - (float)Dt * 3.0f); }
			}
		}
	}
	for (int32 K = BurningNow.Num() - 1; K >= 0; --K)
	{
		FBurn& B = BurningNow[K];
		if (B.Quench > 200.0) { FireState[B.I] = Quenched; BurningNow.RemoveAtSwap(K); }
		else if (B.Left <= 0.0) { FireState[B.I] = Gone; Reg->SetLost(B.I); ++Burnt; BurningNow.RemoveAtSwap(K); }
	}
	for (const int32 I : Catch) { Ignite(I); }
}

void AHabershamWeather::SkipFire(double Minutes)
{
	for (double S = 0.0; S < Minutes * 60.0 && BurningNow.Num() > 0; S += 5.0) { StepFire(5.0); }
	++DamageSerial;
	FlamesLeft = 0.0;
	Reg->Flush();
}

void AHabershamWeather::PutOut()
{
	for (const FBurn& B : BurningNow) { FireState[B.I] = Quenched; }
	BurningNow.Reset();
	UpdateFlames();
}

void AHabershamWeather::TickFire(float Dt)
{
	if (!bFire && Smoke.Num() == 0) { return; }
	const int32 Was = Burnt;
	FireOwed = FMath::Min(FireOwed + Dt * FireRate, 12.0);
	while (FireOwed >= 4.0 && BurningNow.Num() > 0) { FireOwed -= 4.0; StepFire(4.0); }
	if (Burnt / 40 != Was / 40) { ++DamageSerial; bTerrainDirty = true; }
	FlamesLeft -= Dt;
	if (FlamesLeft <= 0.0) { FlamesLeft = 0.6; UpdateFlames(); }
	if (bFire)
	{
		FireLine = FString::Printf(TEXT("%s   ·   %.0f min (half a minute a second), started in the %s. %d alight, %s burnt away."), BurningNow.Num() > 0 ? TEXT("Burning") : TEXT("Out"),
			FireTime / 60.0, *FireStarted, BurningNow.Num(), *FText::AsNumber(Burnt).ToString());
		FireLine += HeadsOpen > 0 ? FString::Printf(TEXT(" %d sprinkler head%s open."), HeadsOpen, HeadsOpen == 1 ? TEXT("") : TEXT("s")) : Heads.Num() == 0 ? TEXT(" No sprinkler heads in on this date.") : TEXT("");
	}
	// Smoke off the fire, rising and drifting with the wind.
	if (BurningNow.Num() > 0)
	{
		SmokeOwed += Dt * FMath::Min(6.0 + BurningNow.Num() * 0.5, 70.0);
		while (SmokeOwed >= 1.0)
		{
			SmokeOwed -= 1.0;
			const FBox& B = Reg->Boxes[BurningNow[Rng.RandHelper(BurningNow.Num())].I];
			const FVector P(Rng.FRandRange(B.Min.X, B.Max.X), B.Max.Y, Rng.FRandRange(B.Min.Z, B.Max.Z));
			if (Smoke.Num() < MaxSmoke) { Smoke.Add({ P, 0.0, Rng.FRandRange(6.0f, 11.0f), FMath::Min(0.5 + BurningNow.Num() * 0.012, 3.0) }); }
		}
	}
	for (int32 K = Smoke.Num() - 1; K >= 0; --K)
	{
		FSmoke& S = Smoke[K];
		S.Age += Dt;
		if (S.Age > S.Life) { Smoke.RemoveAtSwap(K); continue; }
		const FVector W = WindVector(S.P);
		S.P += FVector(W.X * 0.6 + 0.4, FMath::Max(2.6 - S.Age * 0.12, 1.0) + W.Y, W.Z * 0.6 - 0.3) * Dt;
		const double U = S.Age / S.Life, D = S.Size * (0.7 + 3.2 * U);
		const float G = 0.035f + 0.10f * (float)U;
		Puff(S.P, FVector(D, D, D), FLinearColor(G, G, G), 0.75f * (float)(FMath::Min(U * 8.0, 1.0) * (1.0 - U)));
	}
	// Open heads: spray.
	int32 Sprays = 0;
	for (const FHead& H : Heads)
	{
		if (!H.bOpen || BurningNow.Num() == 0 || Sprays++ > 6) { continue; }
		const FVector P = Reg->CenterOf(H.I);
		for (int32 K = 0; K < 40; ++K)
		{
			const double U = FMath::Frac(Clock * 1.6 + K * 0.618), A = K * 2.39996;
			const double R = 0.15 + 2.4 * U * (0.3 + 0.7 * FMath::Frac(K * 0.37));
			Puff(P + FVector(FMath::Cos(A) * R, -2.5 * U * U - 0.1, FMath::Sin(A) * R), FVector(0.05, 0.14, 0.05), FLinearColor(0.8f, 0.85f, 0.9f), 0.5f);
		}
	}
	if (FireLight->IsVisible()) { FireLight->SetIntensity(FireLightBase * (0.85f + 0.10f * FMath::Sin(Clock * 7.0) + 0.05f * FMath::Sin(Clock * 13.0))); }
}

/** Puts the flame effects on the burning elements nearest the eye, spread out. */
void AHabershamWeather::UpdateFlames()
{
	struct FSpot { FVector P; double Size; double D; };
	TArray<FSpot> Spots;
	FVector Sum = FVector::ZeroVector;
	TMap<FIntVector, int32> Seen;
	for (const FBurn& B : BurningNow)
	{
		const FBox& A = Reg->Boxes[B.I];
		Sum += A.GetCenter();
		const FVector S = A.GetSize();
		// A long or wide piece burns along its length.
		const int32 Nx = FMath::Clamp((int32)(S.X / 2.5), 1, 8), Nz = FMath::Clamp((int32)(S.Z / 2.5), 1, 8);
		for (int32 X = 0; X < Nx; ++X)
		{
			for (int32 Z = 0; Z < Nz; ++Z)
			{
				const FVector P(A.Min.X + S.X * (X + 0.5) / Nx, FMath::Lerp(A.Min.Y, A.Max.Y, 0.25), A.Min.Z + S.Z * (Z + 0.5) / Nz);
				const FIntVector Key(FMath::FloorToInt(P.X / 1.6), FMath::FloorToInt(P.Y / 1.8), FMath::FloorToInt(P.Z / 1.6));
				int32& N = Seen.FindOrAdd(Key);
				if (N++ == 0) { Spots.Add({ P, 1.0, FVector::DistSquared(P, Eye) }); }
			}
		}
	}
	// Far from the fire a few big ones read better than many small ones near its edge.
	Spots.Sort([](const FSpot& A, const FSpot& B) { return A.D < B.D; });
	if (Spots.Num() > MaxFlames * 2) { TArray<FSpot> Few; const double Step = (double)Spots.Num() / MaxFlames; for (int32 K = 0; K < MaxFlames; ++K) { Few.Add(Spots[(int32)(K * Step)]); } Spots = MoveTemp(Few); }
	const double Scale = FMath::Clamp(0.7 + BurningNow.Num() * 0.006, 0.7, 2.2);
	if (Flames.Num() == 0 && Spots.Num() > 0)
	{
		// From the Vefects Free_Fire pack already in the project, used as it is.
		UNiagaraSystem* Sys = LoadObject<UNiagaraSystem>(nullptr, TEXT("/Game/Vefects/Free_Fire/Shared/Particles/NS_Fire_Medium.NS_Fire_Medium"));
		if (!Sys) { UE_LOG(LogHabersham, Warning, TEXT("Flame effect not found (Vefects Free_Fire): the fire shows as smoke and light only")); }
		for (int32 K = 0; Sys && K < MaxFlames; ++K)
		{
			UNiagaraComponent* N = NewObject<UNiagaraComponent>(this);
			N->SetAsset(Sys);
			N->SetAutoActivate(false);
			N->SetupAttachment(GetRootComponent());
			N->RegisterComponent();
			Flames.Add(N);
		}
	}
	for (int32 K = 0; K < Flames.Num(); ++K)
	{
		if (K < Spots.Num())
		{
			const FVector At = HabershamCoords::ToUE(Spots[K].P);
			if (!Flames[K]->IsActive() || FVector::Dist(Flames[K]->GetComponentLocation(), At) > 20.0) { Flames[K]->SetWorldLocation(At); Flames[K]->Activate(true); }
			Flames[K]->SetWorldScale3D(FVector(Scale));
		}
		else if (Flames[K]->IsActive()) { Flames[K]->DeactivateImmediate(); }
	}
	const bool bLit = BurningNow.Num() > 0;
	FireLight->SetVisibility(bLit);
	if (bLit)
	{
		FireLight->SetWorldLocation(HabershamCoords::ToUE(Sum / BurningNow.Num() + FVector(0, 1.2, 0)));
		FireLight->SetIntensityUnits(ELightUnits::Candelas);
		FireLightBase = (float)FMath::Min(25.0 + BurningNow.Num() * 3.0, 500.0);
		FireLight->SetAttenuationRadius((float)FMath::Min(900.0 + BurningNow.Num() * 25.0, 5000.0));
	}
}
