// Falling through floors in zombie mode. The axe tears up the surface of an upper floor first, then goes through the trusses and the
// ceiling under them, wider with every blow; the shotgun does as much as two blows, close by; a charge opens it at once. Whoever
// steps on the hole falls to the storey below: you are hurt by how fast you land, zombies jump down after you (Sim/ZombieDrops.cpp).
// The ground floor's slab and the site have no floor framing and never open. Holes are cut in View/ElementsBreak.cpp.
#include "Game/Habersham4DGameMode.h"
#include "Habersham4D.h"
#include "Data/HabershamCoords.h"
#include "Pawns/Bodycam.h"
#include "Pawns/WalkPawn.h"
#include "Pawns/Weapons.h"
#include "Pawns/ZombiePawn.h"
#include "Sim/ZombiePaths.h"
#include "View/ElementsActor.h"
#include "View/Rubble.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "InputCoreTypes.h"

namespace
{
	/** How wide the hole is after so many blows. The first two only tear up the surface. */
	const double WideAfter[] = { 0.0, 24.0, 33.0, 36.0, 46.0, 54.0 };
	constexpr int32 OpensAt = 3, WideOpen = 5;
	constexpr double SafeFall = 1.5;            // meters
	constexpr double HurtPerMeter = 17.0;       // beyond that: 30 to 35 from one storey, about 90 from two
	const FCollisionObjectQueryParams Built(ECC_WorldStatic);
}

float AHabersham4DGameMode::FallHurts(double Meters) { return (float)FMath::Max(0.0, (Meters - SafeFall) * HurtPerMeter); }

/** A blow of the axe (1) or a shot (2) at a point of an upper floor or of the ceiling under it. False when it is not one. */
bool AHabersham4DGameMode::HitFloor(const FVector& At, int32 Strength)
{
	double Top = 0.0;
	if (!Reg->UpperFloor(At, Top)) { return false; }
	const FVector P(At.X, At.Y, Top);
	FFloorWound* W = FloorWounds.FindByPredicate([&](const FFloorWound& O) { return O.Blows < WideOpen && FMath::Abs(O.At.Z - Top) < 20.0 && FVector::Dist2D(O.At, P) < FMath::Max(45.0, O.Radius + 14.0); });
	if (!W)
	{
		const bool bRim = FloorWounds.ContainsByPredicate([&](const FFloorWound& O) { return O.Blows >= WideOpen && FMath::Abs(O.At.Z - Top) < 20.0 && FVector::Dist2D(O.At, P) < O.Radius + 34.0; });
		W = &FloorWounds.AddDefaulted_GetRef();
		W->At = P;
		W->Seed = FMath::VRand() * 300.0;
		W->Blows = bRim ? OpensAt - Strength : 0;       // at the rim of an open one it breaks off at once
	}
	W->Blows = FMath::Min(WideOpen, W->Blows + Strength);
	W->Radius = WideAfter[W->Blows];
	FHabershamHole H;
	H.At = W->At;
	H.Normal = FVector::UpVector;
	H.Radius = W->Radius;
	H.Seed = W->Seed;
	H.bSkin = W->Blows < OpensAt;
	H.Depth = H.bSkin ? 9.0 : 30.0;
	return Breach(H, H.bSkin ? 200.0 : 260.0, H.bSkin ? 4 : 8);
}

/** Whether a blow along a line goes at a floor: at its surface, at the edge of a hole in it, or into a hole that is still too small. */
bool AHabersham4DGameMode::AimsAtFloor(const FVector& From, const FVector& Dir, double Reach, const FHitResult* Hit, FVector& OutAt)
{
	double Top = 0.0;
	if (Hit)
	{
		if (FMath::Abs(Hit->ImpactNormal.Z) > 0.7) { OutAt = Hit->ImpactPoint; return Reg->UpperFloor(OutAt, Top); }
		const FVector P = Hit->ImpactPoint;
		if (FloorWounds.ContainsByPredicate([&](const FFloorWound& W) { return P.Z < W.At.Z + 3.0 && P.Z > W.At.Z - AHabershamElements::FloorDeep && FVector::Dist2D(P, W.At) < W.Radius + 20.0; })) { OutAt = P; return true; }
		return false;
	}
	if (Dir.Z > -0.2) { return false; }
	for (const FFloorWound& W : FloorWounds)
	{
		const double Far = (W.At.Z - From.Z) / Dir.Z;
		const FVector P = From + Dir * Far;
		if (W.Blows < WideOpen && Far > 0.0 && Far < Reach && FVector::Dist2D(P, W.At) < W.Radius + 10.0) { OutAt = P; return true; }
	}
	return false;
}

/** Buckshot into a floor or a ceiling: most of it close by. */
bool AHabersham4DGameMode::ShotAtFloor(const FVector& From, const TArray<FHitResult>& Walls)
{
	TArray<const FHitResult*> Near;
	FVector Mid = FVector::ZeroVector;
	for (const FHitResult& W : Walls)
	{
		FVector P;
		if (FVector::Dist(From, W.ImpactPoint) < 300.0 && AimsAtFloor(From, (W.ImpactPoint - From).GetSafeNormal(), 300.0, &W, P)) { Near.Add(&W); Mid += P; }
	}
	if (Near.Num() < 4) { return false; }
	Mid /= Near.Num();
	if (!HitFloor(Mid, 2)) { return false; }
	Arsenal->Say(TEXT("SW_Splinter"), 0.7f, FMath::FRandRange(0.75f, 0.9f));
	return true;
}

/** A hole through a floor, put to where it goes through all of it; false when it is not over an upper floor. */
bool AHabersham4DGameMode::ThroughFloor(FHabershamHole& H, double& OutTop)
{
	if (FMath::Abs(H.Normal.Z) < 0.7 || !Reg->UpperFloor(H.At, OutTop)) { return false; }
	if (H.bSkin) { return true; }
	H.At.Z = OutTop - AHabershamElements::FloorDeep * 0.5;
	H.Normal = FVector::UpVector;
	H.Depth = H.Radius > 90.0 ? 55.0 : 30.0;        // a blast also takes the foot of the walls on it
	H.Under = 180.0;                                 // a wall right below must not catch you between the storeys
	return true;
}

/** After one was knocked through: the ways down, and what lay on it. */
void AHabersham4DGameMode::FloorOpened(const FHabershamHole& H, double Top)
{
	const FVector At(H.At.X, H.At.Y, Top);
	if (!FloorWounds.ContainsByPredicate([&](const FFloorWound& W) { return FVector::Dist(W.At, At) < 5.0; })) { FloorWounds.Add({ At, H.Seed, H.Radius, WideOpen }); }
	ZombiePaths.AddShaft(At, H.Radius);
	for (FCharge& C : Laid) { if (H.Edge(C.At, 1.0) < 0.0) { C.Left = FMath::Min(C.Left, 0.12); } }      // another charge there goes with it
}

/** You came down on something. */
void AHabersham4DGameMode::CameDown(double Speed)
{
	if (!OnFootForZombies() || DeadFor >= 0.0 || Game.Phase == ERound::Over) { return; }
	LastFall = Speed * Speed / (2.0 * 980.0) / 100.0;
	const float Hurts = FallHurts(LastFall);
	if (Hurts <= 0.0f) { return; }
	PlayerHealth = FMath::Max(0.0f, PlayerHealth - Hurts);
	SinceBlow = 0.0;
	ZombieHurt = 1.0f;
	NoiseLeft = FMath::Max(NoiseLeft, 0.8);
	if (Bodycam) { Bodycam->Jolt(); }
	if (Arsenal) { Arsenal->Say(TEXT("SW_Fall"), 1.0f, 0.85f); }
	if (Rubble) { Rubble->Dust(HabershamCoords::ToUE(Walker->FeetPosition()), FVector::UpVector, 5, 40.0, 90.0); }
	if (PlayerHealth <= 0.0f) { DeadFor = 0.0; ++ZombieDeaths; }
}

/** The floors close again and you are between two of them: on the upper one, then. */
bool AHabersham4DGameMode::StandOnMended(const FVector& Feet, FVector& Out) const
{
	for (const FFloorWound& W : FloorWounds)
	{
		if (FVector::Dist2D(W.At, Feet) > W.Radius + 40.0 || Feet.Z > W.At.Z - 2.0 || Feet.Z < W.At.Z - AHabershamElements::FloorDeep - 160.0) { continue; }
		Out = FVector(Feet.X, Feet.Y, W.At.Z + 2.0);
		return true;
	}
	return false;
}

/** For the shot list: "floor": [[x, y, z, blows], ...] in the data frame, meters. */
void AHabersham4DGameMode::PoseFloors(const TSharedPtr<FJsonObject>& Shot)
{
	const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
	if (!Shot->TryGetArrayField(TEXT("floor"), A)) { return; }
	FMath::RandInit(31);
	for (const auto& One : *A)
	{
		const TArray<TSharedPtr<FJsonValue>>& V = One->AsArray();
		if (V.Num() < 4) { continue; }
		for (int32 K = 0, N = (int32)V[3]->AsNumber(); K < N; ++K) { HitFloor(HabershamCoords::ToUE(FVector(V[0]->AsNumber(), V[1]->AsNumber(), V[2]->AsNumber())), 1); }
	}
}

/** For the shot list: "fall": [x, y, z, yaw]: a zombie let go with its feet there (data frame), "after": how many seconds later the picture is taken. */
void AHabersham4DGameMode::PoseFall(const TSharedPtr<FJsonObject>& Shot)
{
	const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
	if (!Shot->TryGetArrayField(TEXT("fall"), A) || A->Num() < 4) { return; }
	Shot->TryGetNumberField(TEXT("after"), ShotAfter);
	ClearCrowd();
	const FVector At = HabershamCoords::ToUE(FVector((*A)[0]->AsNumber(), (*A)[1]->AsNumber(), (*A)[2]->AsNumber()));
	AHabershamZombie* Z = MakeZombie(At, ZombieModel(1));
	if (!Z) { return; }
	Z->SetWay(AHabershamZombie::ArmsOut, false);
	Z->PlaceAt(At, (*A)[3]->AsNumber());
	Z->Mood = AHabershamZombie::EMood::Chase;
	Z->Paths = nullptr;
	Crowd.Add(Z);
}

// ---------------------------------------------------------------- test.bat floors

void AHabersham4DGameMode::TestFloors()
{
	static FVector Spot, Stand, Far;
	static int32 Waited = 0, Blows = 0, Boxes = 0, Seen = 0, Had = 0;
	static double Top = 0.0, Lowest = 0.0;
	static int32 Pipes = 0, PipesFar = 0;
	static bool bFell = false, bLay = false;
	static TArray<FString> Whole;
	const FVector Up(0, 0, 1);
	const FCollisionShape You = FCollisionShape::MakeCapsule(28.0f, 75.0f);
	auto Count = [this]() { int32 N = 0; for (int32 I = 0; I < Reg->Num(); ++I) { N += Reg->IsVisibleRecord(I) ? 1 : 0; } return N; };
	auto AimAt = [this](const FVector& At)
	{
		const FVector D = HabershamCoords::DirFromUE(At - HabershamCoords::ToUE(Walker->EyePosition())).GetSafeNormal();
		Walker->TurnTo(FMath::RadiansToDegrees(FMath::Atan2(-D.X, -D.Z)), FMath::RadiansToDegrees(FMath::Asin(D.Y)));
	};
	auto Feet = [this]() { return HabershamCoords::ToUE(Walker->FeetPosition()); };
	/** How far down a body of yours goes from standing at P, in meters. */
	auto Falls = [&](const FVector& P)
	{
		FHitResult H;
		const FVector From = P + Up * 80.0;
		return GetWorld()->SweepSingleByObjectType(H, From, From - Up * 1200.0, FQuat::Identity, Built, You, FCollisionQueryParams(TEXT("Falls"), false, Walker)) ? H.Distance / 100.0 : 12.0;
	};
	auto Sheets = [&](const FVector& P) { return Reg->StillAt(FVector(P.X, P.Y, Top + 1.0), FVector(P.X, P.Y, Top - AHabershamElements::FloorDeep - 3.0)); };
	auto Ways = [this](const FVector& A, const FVector& B)
	{
		const int32 From = ZombiePaths.Nearest(A), To = ZombiePaths.Nearest(B);
		if (From < 0 || To < 0) { return -1.0; }
		ZombiePaths.Begin(From, To, 20000.0, 60000);
		ZombiePaths.Step(1e6);
		return ZombiePaths.Reached() ? ZombiePaths.CostTo(To) / 100.0 : -1.0;
	};
	auto Away = [this]() { if (Zombie) { Zombie->PlaceAt(FVector(0, 0, -50000), 0.0); Zombie->SetActorTickEnabled(false); } };
	switch (TestStep)
	{
	case 0:
	{
		T = T1;
		int32 Unit = 0;
		for (int32 I = 0; I < Apartments.Num(); ++I) { FString L; Apartments[I]->TryGetStringField(TEXT("level"), L); if (L == TEXT("L2")) { Unit = I; break; } }
		EnterWalk(Unit, false);
		SetAllDoors(false);
		SetZombieMode(true);
		TestWait = 20;
		TestStep = 1;
		break;
	}
	case 1:     // open floor with room round it, up here and below
	{
		if (!Arsenal || !Arsenal->IsLoaded()) { UE_LOG(LogHabersham, Display, TEXT("  no weapons here: nothing to check")); SetZombieMode(false); EndTest(TestFailures == 0); return; }
		Boxes = Reg->NumCollisionBoxes();
		Seen = Count();
		TArray<TPair<int32, double>> F;
		ZombiePaths.Begin(ZombiePaths.Nearest(Feet()), -1, 1500.0, 60000);
		ZombiePaths.Step(1e6);
		ZombiePaths.Found(F);
		const double Home = Feet().Z;
		const FCollisionShape Room = FCollisionShape::MakeBox(FVector(95, 95, 60));
		bool bFound = false;
		for (const auto& P : F)
		{
			const FVector A = ZombiePaths.SpotAt(P.Key);
			if (FMath::Abs(A.Z - Home) > 5.0 || !Reg->UpperFloor(A, Top) || GetWorld()->OverlapAnyTestByObjectType(A + Up * 80.0, FQuat::Identity, Built, Room) || GetWorld()->OverlapAnyTestByObjectType(A - Up * 230.0, FQuat::Identity, Built, Room)) { continue; }
			for (int32 K = 0; K < 8 && !bFound; ++K)
			{
				const int32 S = ZombiePaths.Nearest(A + FRotator(0, K * 45.0, 0).Vector() * 100.0), Z = ZombiePaths.Nearest(A - FRotator(0, K * 45.0, 0).Vector() * 190.0);
				if (S < 0 || Z < 0 || !ZombiePaths.Straight(S, P.Key) || !ZombiePaths.Straight(Z, P.Key)) { continue; }
				Stand = ZombiePaths.SpotAt(S);
				Far = ZombiePaths.SpotAt(Z);
				Spot = FVector(A.X, A.Y, Top);
				bFound = true;
			}
			if (bFound) { break; }
		}
		const FVector O = HabershamCoords::FromUE(Spot), Y = HabershamCoords::FromUE(Stand);
		Check(bFound, FString::Printf(TEXT("open floor at %.2f %.2f %.2f, you at %.2f %.2f"), O.X, O.Y, O.Z, Y.X, Y.Z));
		if (!bFound) { SetZombieMode(false); EndTest(false); return; }
		Whole = Sheets(Spot);
		Check(Whole.Contains(TEXT("gypcrete")) && Whole.Contains(TEXT("floor_framing")) && Whole.Contains(TEXT("drywall")), FString::Printf(TEXT("it is made of: %s"), *FString::Join(Whole, TEXT(", "))));
		Check(Falls(Spot) < 0.1, TEXT("and carries you"));
		Pipes = Reg->PipesIn(Spot - Up * AHabershamElements::FloorDeep * 0.5, 20.0);
		PipesFar = Reg->PipesIn(Spot - Up * AHabershamElements::FloorDeep * 0.5, 400.0);
		Check(Pipes > 0, FString::Printf(TEXT("pipes, wires or ducts run through it (%d triangles, %d within 4 m)"), Pipes, PipesFar));
		Lowest = Ways(Far, Spot - Up * 355.0);
		UE_LOG(LogHabersham, Display, TEXT("    %.1f m of walking from there to the room below"), Lowest);
		Walker->SetFeetPosition(HabershamCoords::FromUE(Stand));
		Arsenal->Give(UHabershamWeapons::Axe);
		Arsenal->Take(UHabershamWeapons::Axe);
		Away();
		Blows = Waited = 0;
		TestWait = 60;
		TestStep = 2;
		break;
	}
	case 2:     // the axe
	{
		PlayerHealth = 100.0f;
		AimAt(Spot);
		Away();
		if (Waited == 2) { TestTap(EKeys::LeftMouseButton); }
		if (++Waited < 85) { return; }
		Waited = 0;
		++Blows;
		const double Deep = Falls(Spot);
		UE_LOG(LogHabersham, Display, TEXT("    blow %d: %.2f m down, %d layers left, %.1f ms"), Blows, Deep, Sheets(Spot).Num(), BreachMs);
		if (Blows == 1) { Check(Reg->IsBroken() && Deep < 0.1, TEXT("the first blow tears up the surface and it still carries you")); }
		if (Deep < 2.0 && Blows < 10) { return; }
		Check(Blows >= 3 && Blows <= 6 && Deep > 2.5, FString::Printf(TEXT("%d blows with the axe and you fit through (%.2f m down)"), Blows, Deep));
		const TArray<FString> Left = Sheets(Spot);
		Check(Left.Num() == 0 || !Left.ContainsByPredicate([&](const FString& L) { return L != TEXT("plumbing_rough") && L != TEXT("hvac_rough") && L != TEXT("electrical_rough") && L != TEXT("sprinkler_piping") && L != TEXT("fire_alarm_rough") && L != TEXT("exterior_trim"); }), FString::Printf(TEXT("open through every layer (left: %s)"), *FString::Join(Left, TEXT(", "))));
		const FVector Mid = Spot - Up * AHabershamElements::FloorDeep * 0.5;
		Check(Reg->PipesIn(Mid, 20.0) == 0 && Reg->PipesIn(Mid, 400.0) > 0, FString::Printf(TEXT("no pipe, wire or duct crosses the hole (%d triangles), round it they are still there"), Reg->PipesIn(Mid, 20.0)));
		TestStep = 3;
		break;
	}
	case 3:     // walk into it, a little faster than you would stroll over it
		PlayerHealth = 100.0f;
		LastFall = 0.0;
		SinceBlow = 100.0;
		Away();
		AimAt(Spot + Up * 160.0);
		TestKey(EKeys::W, true);
		Waited = 0;
		bFell = false;
		TestStep = 4;
		break;
	case 4:
		Away();
		bFell |= Walker->GetCharacterMovement()->IsFalling();
		if (LastFall <= 0.0 && ++Waited < 60 * 6) { return; }
		TestKey(EKeys::W, false);
		Check(bFell && Top - Feet().Z > 250.0, FString::Printf(TEXT("you walk in and fall %.2f m"), (Top - Feet().Z) / 100.0));
		Check(PlayerHealth < 80.0f && PlayerHealth > 45.0f, FString::Printf(TEXT("landing costs %.0f of 100 (%.2f m by the speed)"), 100.0f - PlayerHealth, LastFall));
		Check(DeadFor < 0.0, TEXT("one storey does not kill you"));
		Check(FallHurts(1.2) == 0.0f && FallHurts(3.55) < 50.0f && FallHurts(6.8) > 80.0f && FallHurts(10.0) >= 100.0f, TEXT("a step down costs nothing, two storeys nearly everything"));
		TestWait = 30;
		TestStep = 5;
		break;
	case 5:     // one of them up there comes after you
	{
		if (!Zombie || bZombiePlacing) { if (++Waited > 3000) { Check(false, TEXT("no zombie came")); TestStep = 7; } return; }
		const double Way = Ways(Far, Feet());
		Check(Way > 0.0 && (Lowest < 0.0 || Way < Lowest - 1.0), FString::Printf(TEXT("the way down through the hole counts %.1f m, %.1f m round"), Way, Lowest));
		Check(Ways(Feet(), Far) < 0.0 || Ways(Feet(), Far) > 8.0, TEXT("and nobody gets up through it"));
		Zombie->SetActorTickEnabled(true);
		Zombie->SetWay(AHabershamZombie::ArmsOut, true);
		Zombie->PlaceAt(Far, 0.0);
		Zombie->Mood = AHabershamZombie::EMood::Chase;
		Had = ZombieBlows;
		Lowest = 1e9;
		bLay = false;
		Waited = 0;
		TestStep = 6;
		break;
	}
	case 6:
	{
		PlayerHealth = 100.0f;
		if (Zombie->Mood == AHabershamZombie::EMood::Idle || Zombie->Mood == AHabershamZombie::EMood::Wander) { Zombie->Mood = AHabershamZombie::EMood::Chase; }
		if (Zombie->TimesFallen > 0 && !bLay)
		{
			bLay = true;
			Check(Zombie->Mood == AHabershamZombie::EMood::Stagger && Zombie->Health < 100.0f && Zombie->Health > 50.0f, FString::Printf(TEXT("it jumps after you: down after %.1f s, %.0f of 100 left"), Waited / 60.0, Zombie->Health));
			Check(FVector::Dist2D(Zombie->Feet(), Spot) < 90.0 && Top - Zombie->Feet().Z > 250.0, FString::Printf(TEXT("through the hole (%.0f cm from its middle)"), FVector::Dist2D(Zombie->Feet(), Spot)));
		}
		if (ZombieBlows == Had && ++Waited < 60 * 25) { return; }
		Check(bLay && ZombieBlows > Had, FString::Printf(TEXT("and gets up and strikes after %.1f s (%s)"), Waited / 60.0, AHabershamZombie::MoodName(Zombie->Mood)));
		TestStep = 7;
		break;
	}
	case 7:     // the slab
	{
		Away();
		const FVector P = Feet();
		double Any = 0.0;
		Check(!Reg->UpperFloor(P, Any), TEXT("the ground floor is no floor that opens"));
		const TArray<FString> Slab = Reg->StillAt(P + Up * 5.0, P - Up * 25.0);
		for (int32 K = 0; K < 8; ++K) { Chop(P, Up); }
		Explode(P, Up);
		Check(Falls(P) < 0.2 && Reg->StillAt(P + Up * 5.0, P - Up * 25.0).Contains(TEXT("slab")) && Slab.Contains(TEXT("slab")), TEXT("eight blows and a charge: the slab holds"));
		PlayerHealth = 100.0f;
		DeadFor = -1.0;
		// Reset, and you are caught between the storeys.
		Walker->SetFeetPosition(HabershamCoords::FromUE(Spot - Up * 60.0));
		MendBuildings();
		Check(FMath::Abs(Feet().Z - Top) < 12.0, FString::Printf(TEXT("mended while you are in the hole: you stand on the floor (%.0f cm off)"), Feet().Z - Top));
		Check(!Reg->IsBroken() && Reg->NumLost == 0 && Reg->NumCollisionBoxes() == Boxes && Count() == Seen, FString::Printf(TEXT("%d of %d things to bump into, %d of %d there"), Reg->NumCollisionBoxes(), Boxes, Count(), Seen));
		Check(Falls(Spot) < 0.1 && Sheets(Spot).Num() == Whole.Num() && FloorWounds.Num() == 0, FString::Printf(TEXT("the floor is whole again: %s"), *FString::Join(Sheets(Spot), TEXT(", "))));
		Check(Reg->PipesIn(Spot - Up * AHabershamElements::FloorDeep * 0.5, 20.0) == Pipes && Reg->PipesIn(Spot - Up * AHabershamElements::FloorDeep * 0.5, 400.0) == PipesFar, TEXT("and so are the pipes"));
		const double Way = Ways(Far, Spot - Up * 355.0);
		Check(Way < 0.0 || Way > 8.0, TEXT("and no way leads down through it"));
		// The shotgun.
		Walker->SetFeetPosition(HabershamCoords::FromUE(Stand));
		Arsenal->Give(UHabershamWeapons::Shotgun);
		Arsenal->Take(UHabershamWeapons::Shotgun);
		Blows = Waited = 0;
		TestWait = 60;
		TestStep = 8;
		break;
	}
	case 8:
		PlayerHealth = 100.0f;
		Away();
		AimAt(Spot);
		if (Waited == 2) { TestTap(EKeys::LeftMouseButton); }
		if (++Waited < 90) { return; }
		Waited = 0;
		++Blows;
		UE_LOG(LogHabersham, Display, TEXT("    shot %d: %.2f m down, %d shells left in it"), Blows, Falls(Spot), Arsenal->InMagazine(UHabershamWeapons::Shotgun));
		if (Falls(Spot) < 2.0 && Blows < 6) { return; }
		Check(Blows >= 2 && Blows <= 3, FString::Printf(TEXT("%d shots from the shotgun and you fit through"), Blows));
		{
			TArray<FHitResult> Pellets;
			FHitResult H;
			H.ImpactPoint = Far;
			H.ImpactNormal = Up;
			for (int32 K = 0; K < 9; ++K) { Pellets.Add(H); }
			const int32 Were = FloorWounds.Num();
			Check(!ShotAtFloor(Far + Up * 320.0, Pellets) && FloorWounds.Num() == Were, TEXT("from farther off it does nothing to a floor"));
		}
		MendBuildings();
		Waited = 0;
		TestStep = 9;
		break;
	case 9:     // a charge, and what stood on the floor
	{
		int32 Bowl = -1;
		for (int32 I = 0; I < Reg->Num() && Bowl < 0; ++I)
		{
			FString C, L;
			Reg->Records[I]->TryGetStringField(TEXT("category"), C);
			Reg->Records[I]->TryGetStringField(TEXT("level"), L);
			if (C == TEXT("toilets") && L == TEXT("L2") && Reg->IsVisibleRecord(I)) { Bowl = I; }
		}
		Explode(Spot, Up);
		Check(Falls(Spot) > 2.5 && Falls(Spot + (Stand - Spot).GetSafeNormal2D() * 45.0) > 2.0, FString::Printf(TEXT("a charge opens a wide hole at once: %.2f m down (%.1f ms)"), Falls(Spot), BreachMs));
		Check(FVector::Dist2D(Feet(), Spot) < 420.0 && PlayerHealth < 100.0f, TEXT("and hurts you that close"));
		Check(Reg->PipesIn(Spot - Up * AHabershamElements::FloorDeep * 0.5, 75.0) == 0, TEXT("no pipe crosses that one either"));
		if (Bowl >= 0)
		{
			const FVector P = HabershamCoords::ToUE(Reg->CenterOf(Bowl));
			for (int32 K = 0; K < WideOpen; ++K) { HitFloor(FVector(P.X, P.Y, Top), 1); }
			Check(!Reg->IsVisibleRecord(Bowl), TEXT("a toilet goes down with the floor under it"));
		}
		PlayerHealth = 100.0f;
		DeadFor = -1.0;
		// Lying on the floor over a new hole: down it goes.
		MendBuildings();
		const int32 Were = Pickups.Num();
		AddPickup(UHabershamWeapons::Rifle, true, Spot);
		Explode(Spot, Up);
		const FPickup* Low = Pickups.FindByPredicate([&](const FPickup& P) { return !P.bTaken && FVector::Dist2D(P.At, Spot) < 5.0 && P.At.Z < Top - 100.0; });
		Check(Low != nullptr && Pickups.Num() > Were, FString::Printf(TEXT("ammo on it lies in the room below (%.2f m down)"), Low ? (Top - Low->At.Z) / 100.0 : 0.0));
		PlayerHealth = 100.0f;
		DeadFor = -1.0;
		SetZombieMode(false);
		TestWait = 5;
		TestStep = 10;
		break;
	}
	case 10:
		Check(!Reg->IsBroken() && Reg->NumLost == 0 && Count() == Seen && FloorWounds.Num() == 0 && Falls(Spot) < 0.1 && Reg->PipesIn(Spot - Up * AHabershamElements::FloorDeep * 0.5, 400.0) == PipesFar, FString::Printf(TEXT("zombie mode off: every floor is whole (%d of %d things)"), Count(), Seen));
		StartRounds();
		TestWait = 60;
		TestStep = 11;
		break;
	case 11:     // a crowd round you, and a hole beside you
	{
		ClearCrowd();
		Walker->SetFeetPosition(HabershamCoords::FromUE(Stand));
		for (int32 K = 0; K < WideOpen; ++K) { HitFloor(Spot, 1); }
		Game.Number = 7;
		Game.Phase = ERound::Fight;
		Game.ToCome = 0;
		TArray<TPair<int32, double>> F;
		ZombiePaths.Begin(ZombiePaths.Nearest(Stand), -1, 700.0, 60000);
		ZombiePaths.Step(1e6);
		ZombiePaths.Found(F);
		TArray<FVector> Taken;
		for (const auto& P : F)
		{
			const FVector A = ZombiePaths.SpotAt(P.Key);
			if (Taken.Num() >= 8 || FMath::Abs(A.Z - Top) > 5.0 || P.Value < 150.0 || Taken.ContainsByPredicate([&](const FVector& O) { return FVector::Dist2D(O, A) < 60.0; })) { continue; }
			AHabershamZombie* Z = MakeZombie(A, ZombieModel(Taken.Num()));
			if (!Z) { break; }
			Z->SetWay(Taken.Num() % 2 ? AHabershamZombie::ArmsOut : AHabershamZombie::Stalker, Taken.Num() % 4 == 1);
			Z->PlaceAt(A, 0.0);
			Z->Join(&CrowdField, 230.0f);
			for (AHabershamZombie* O : Crowd)
			{
				Z->GetCapsuleComponent()->IgnoreActorWhenMoving(O, true);
				O->GetCapsuleComponent()->IgnoreActorWhenMoving(Z, true);
			}
			Crowd.Add(Z);
			Taken.Add(A);
		}
		Check(Taken.Num() == 8, FString::Printf(TEXT("%d of them round you, %.0f cm from the rim"), Taken.Num(), FVector::Dist2D(Stand, Spot) - WideAfter[WideOpen]));
		Waited = 0;
		TestStep = 12;
		break;
	}
	case 12:
	{
		PlayerHealth = 100.0f;
		SinceBlow = 100.0;
		if (++Waited < 60 * 20) { return; }
		int32 Fell = 0, Close = 0;
		for (const AHabershamZombie* Z : AllZombies()) { Fell += Z->TimesFallen; Close += FMath::Abs(Z->Feet().Z - Top) < 60.0 && FVector::Dist2D(Z->Feet(), Stand) < 200.0 ? 1 : 0; }
		Check(Top - Feet().Z < 60.0, TEXT("they do not push you in"));
		Check(Fell <= 2, FString::Printf(TEXT("%d falls among them in 20 s, %d of 8 close to you"), Fell, Close));
		SetZombieMode(false);
		EndTest(TestFailures == 0);
		break;
	}
	default:
		break;
	}
}
