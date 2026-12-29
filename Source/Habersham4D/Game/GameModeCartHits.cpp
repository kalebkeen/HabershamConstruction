// Golf carts in zombie mode: running them over. A cart at speed kills and throws, a slow one only shoves, a standing one does nothing;
// every body costs speed, so a crowd bogs it down, and they still get at the driver. The cart's own code (Pawns/CartPawn) knows nothing
// of this: the game mode looks each frame at where the cart was and is, and at who stood in between. Outside zombie mode none of it runs.
#include "Game/Habersham4DGameMode.h"
#include "Habersham4D.h"
#include "Data/HabershamCoords.h"
#include "Game/HabershamPlayerController.h"
#include "Pawns/CartPawn.h"
#include "Pawns/WalkPawn.h"
#include "Pawns/Weapons.h"
#include "Pawns/ZombiePawn.h"
#include "View/ElementsActor.h"
#include "View/HitMarks.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SpotLightComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

// All the numbers to tune. Speeds in cm/s: 100 is 2.2 mph; you walk at 150, the cart does 670 forward and 300 in reverse.
namespace CartHits
{
	constexpr double KillFrom = 240.0;      // this fast or faster kills, whatever its health
	constexpr double NudgeFrom = 40.0;      // slower than this does nothing at all
	constexpr float NudgeLeast = 6.0f;      // damage of a slow hit, from NudgeFrom ...
	constexpr float NudgeMost = 30.0f;      // ... up to just under KillFrom; it never takes the last of its health
	constexpr double NudgeAgain = 0.8;      // seconds before the same one can be shoved again
	constexpr double KeepOnKill = 0.78;     // share of its speed the cart keeps for each one it kills
	constexpr double KeepOnNudge = 0.60;    // and for each it shoves
	constexpr double Drag = 70.0;           // slowed by this (cm/s each second) for each one in the way of a slow cart; the gas gives 220
	constexpr double Throw = 1.25;          // the body flies off at this share of the cart's speed ...
	constexpr double ThrowMore = 60.0;      // ... plus this
	constexpr double Aside = 0.35;          // how much one hit by a corner goes off to that side
	constexpr float LimbShare = 0.25f;      // how often an arm or a leg comes off, at top speed
	constexpr double NoseDepth = 45.0;      // this far behind the leading end still counts as run into; farther back they are only pushed aside
	constexpr double PushSpeed = 250.0;     // how fast one is pushed out of the cart
	constexpr double SlideSpeed = 110.0;    // and along the bumper, round to the driver
	constexpr double Jump = 300.0;          // the cart moved farther than this in a frame: it was put there, not driven
	constexpr double ClimbOut = 80.0;       // getting out, you shove them this far from where you step down
}

bool AHabersham4DGameMode::DrivingForZombies() const
{
	const AHabershamPlayerController* PC = Controller();
	return bZombies && Cart(Driving) && PC && PC->GetPawn() == Cart(Driving);
}

/** Before the zombies are told where you are. */
void AHabersham4DGameMode::TickCartHits(float Dt)
{
	if (DrivingForZombies() && DeadFor >= 0.0) { ExitCart(); }      // they got you: the rest happens on foot
	AHabershamCartPawn* C = DrivingForZombies() ? Cart(Driving) : nullptr;
	if (!C)
	{
		if (!bCartHits) { return; }
		bCartHits = false;
		CartNudged.Empty();
		if (CartLamp) { CartLamp->SetVisibility(false); }
		for (AHabershamZombie* Z : AllZombies()) { Z->GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block); }
		return;
	}
	const FTransform Is(FRotator(0.0, C->Yaw, 0.0), C->GetActorLocation());
	const FTransform Was = bCartHits && FVector::Dist(CartWas.GetLocation(), Is.GetLocation()) < CartHits::Jump ? CartWas : Is;
	CartWas = Is;
	if (!bCartHits)
	{
		bCartHits = true;
		if (!CartLamp)
		{
			CartLamp = NewObject<USpotLightComponent>(Reg, TEXT("CartLamp"));
			CartLamp->SetMobility(EComponentMobility::Movable);
			CartLamp->SetIntensityUnits(ELightUnits::Candelas);
			CartLamp->SetIntensity(700.0f);
			CartLamp->SetAttenuationRadius(3000.0f);
			CartLamp->SetOuterConeAngle(42.0f);
			CartLamp->SetInnerConeAngle(16.0f);
			CartLamp->SetLightColor(FLinearColor(1.0f, 0.93f, 0.80f));
			CartLamp->SetCastShadows(true);
			CartLamp->RegisterComponent();
		}
		CartLamp->AttachToComponent(C->Root, FAttachmentTransformRules::KeepRelativeTransform);
		CartLamp->SetRelativeLocationAndRotation(FVector(AHabershamCartPawn::Length / 2.0 + 6.0, 0.0, 75.0), FRotator(-4.0, 0.0, 0.0));
		CartLamp->SetVisibility(true);
	}
	// The walker rides along in the driver's place, without collision: the zombies, their ways to you and the light all go by where it is.
	const FVector Ahead = HabershamCoords::DirFromUE(Is.GetUnitAxis(EAxis::X));
	Walker->SetFeetPosition(HabershamCoords::FromUE(Is.TransformPosition(FVector(-25.0, -0.2 * AHabershamCartPawn::Width, 0.0))));
	Walker->TurnTo(FMath::RadiansToDegrees(FMath::Atan2(-Ahead.X, -Ahead.Z)));

	const TArray<AHabershamZombie*> All = AllZombies();
	// To the cart's own moves they are air: it would stop at them as at a post.
	for (AHabershamZombie* Z : All) { Z->GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore); }
	if (bPlansOpen || bNoteOpen || Walker->bHold) { return; }
	const double Now = GetWorld()->GetTimeSeconds();
	int32 InTheWay = 0;
	// Which end leads: by what it really moved, for at a wall its speed turns round before it does.
	const double Moved = FVector::DotProduct(Is.GetLocation() - Was.GetLocation(), Is.GetUnitAxis(EAxis::X));
	const double Way = (FMath::Abs(Moved) > 0.05 ? Moved : C->Speed) < 0.0 ? -1.0 : 1.0;
	for (AHabershamZombie* Z : All)
	{
		// Seen from the cart it is the zombie that moves: from P0 to P1 in this frame.
		const double R = Z->GetCapsuleComponent()->GetScaledCapsuleRadius();
		const double X = AHabershamCartPawn::Length / 2.0 + R, Y = AHabershamCartPawn::Width / 2.0 + R;
		const FVector P0 = Was.InverseTransformPosition(Z->Feet()), P1 = Is.InverseTransformPosition(Z->Feet());
		if (P1.Z < -80.0 || P1.Z > AHabershamCartPawn::Height) { continue; }      // on another floor
		const FBox Box(FVector(-X, -Y, -1000.0), FVector(X, Y, 1000.0));
		const bool bIn = Box.IsInside(P1);
		if (!bIn && (Box.IsInside(P0) || !FMath::LineBoxIntersection(Box, P0, P1, P1 - P0))) { continue; }
		const double Fast = FMath::Abs(C->Speed);
		const bool bNose = P0.X * Way > X - CartHits::NoseDepth;
		if (bNose && Fast >= CartHits::NudgeFrom && HitWithCart(C, Z, Is.TransformVectorNoScale(FVector(Way, CartHits::Aside * FMath::Clamp(P1.Y / Y, -1.0, 1.0), 0.0)).GetSafeNormal(), Now)) { continue; }
		if (!bIn || Z->IsClimbing()) { continue; }      // one in a window goes its own way over the sill
		// Alive and in the cart's place: out of it, the short way (before a moving cart: forward); from the bumper also along it, round to you.
		FVector Off = FVector::ZeroVector;
		if ((bNose && Fast >= CartHits::NudgeFrom) || X - FMath::Abs(P1.X) < Y - FMath::Abs(P1.Y)) { Off.X = (P1.X < 0.0 ? -X : X) - P1.X; }
		else { Off.Y = (P1.Y < 0.0 ? -Y : Y) - P1.Y; }
		Off = Off.GetClampedToMaxSize((Fast + CartHits::PushSpeed) * Dt);
		if (Off.X != 0.0)
		{
			// Its own steps go straight at you, so back across the bumper: without making up for them a fast one hangs there for good.
			const double Round = P1.Y > 10.0 ? 1.0 : -1.0, Back = FMath::Max(0.0, -Round * FVector::DotProduct(Z->GetVelocity(), Is.GetUnitAxis(EAxis::Y)));
			Off.Y += Round * (CartHits::SlideSpeed + Back) * Dt;
		}
		InTheWay += bNose ? 1 : 0;
		Z->SetActorLocation(Z->GetActorLocation() + Is.TransformVectorNoScale(Off), true);
	}
	if (InTheWay > 0 && FMath::Abs(C->Speed) < CartHits::KillFrom) { C->Speed = FMath::FInterpConstantTo(C->Speed, 0.0, (double)Dt, CartHits::Drag * InTheWay); }
}

/** The leading end of the cart meets one. True when that killed it. */
bool AHabersham4DGameMode::HitWithCart(AHabershamCartPawn* C, AHabershamZombie* Z, const FVector& Dir, double Now)
{
	const double Fast = FMath::Abs(C->Speed);
	const bool bKills = Fast >= CartHits::KillFrom;
	if (!bKills && Z->IsClimbing()) { return false; }      // too slow to get at one that is over a sill
	if (const double* Last = CartNudged.Find(Z); !bKills && Last && Now - *Last < CartHits::NudgeAgain) { return false; }
	FZombieBlow B;
	B.From = C->GetActorLocation() + FVector(0, 0, 80);
	B.At = Z->GetActorLocation() - Dir * 15.0;
	B.Dir = Dir;
	B.Limb = AHabershamZombie::Belly;
	const float Hard = (float)FMath::Clamp(Fast / AHabershamCartPawn::TopSpeed, 0.0, 1.0);
	if (Arsenal && Arsenal->IsLoaded())
	{
		Arsenal->Say(TEXT("SW_HitBody"), 0.5f + 0.5f * Hard, FMath::FRandRange(0.55f, 0.68f));
		if (bKills) { Arsenal->Say(TEXT("SW_HitHard"), 0.35f + 0.4f * Hard, FMath::FRandRange(0.5f, 0.6f)); }      // the bumper
	}
	else { SayGame(TEXT("SW_HitBody"), 0.5f + 0.5f * Hard); }
	if (HitMarks) { HitMarks->Bleed(B.At, Dir, bKills ? 12 + FMath::RoundToInt32(18.0f * Hard) : 4); }
	if (!bKills)
	{
		CartNudged.Add(Z, Now);
		C->Speed *= CartHits::KeepOnNudge;
		B.How = FZombieBlow::Club;
		B.bHeavy = true;
		const float Share = (float)((Fast - CartHits::NudgeFrom) / (CartHits::KillFrom - CartHits::NudgeFrom));
		B.Amount = FMath::Clamp(FMath::Lerp(CartHits::NudgeLeast, CartHits::NudgeMost, Share), 0.0f, FMath::Max(0.0f, Z->Health - 1.0f));
		ZombieHurtBy(Z, B);
		Z->GetCharacterMovement()->Velocity = Dir * (Fast * 1.3 + 60.0);
		return false;
	}
	C->Speed *= CartHits::KeepOnKill;
	B.How = FZombieBlow::Cart;
	B.Amount = Z->Health + 1.0f;
	B.Throw = Fast * CartHits::Throw + CartHits::ThrowMore;
	if (FMath::FRand() < CartHits::LimbShare * Hard)
	{
		static const int32 Limbs[] = { AHabershamZombie::ForearmL, AHabershamZombie::UpperArmR, AHabershamZombie::ShinL, AHabershamZombie::ShinR };
		Z->Marks = HitMarks;
		if (!Z->OnPiece) { Z->OnPiece = [this](AHabershamPiece* P) { KeepPiece(P); }; }
		Z->Sever(Limbs[FMath::RandHelper(UE_ARRAY_COUNT(Limbs))], Dir, false);
	}
	ZombieHurtBy(Z, B);
	return Z->IsDead();
}

/** Where you step down in zombie mode: the first place round the cart with room and none of them on it; else where there is room,
 * and those who stand there are shoved off. */
FVector AHabersham4DGameMode::CartExit(const AHabershamCartPawn* C, const FVector& Usual)
{
	const FTransform X(FRotator(0.0, C->Yaw, 0.0), C->GetActorLocation());
	const double Side = AHabershamCartPawn::Width / 2.0 + 55.0, End = AHabershamCartPawn::Length / 2.0 + 50.0;
	const TArray<AHabershamZombie*> All = AllZombies();
	const FCollisionQueryParams Q(TEXT("CartExit"), false, C);      // whatever stops a walker, planks too; the zombies are still air to it
	FVector Best = Usual;
	bool bRoom = false;
	for (const FVector2D& O : { FVector2D(-20, -Side), FVector2D(70, -Side), FVector2D(-90, -Side), FVector2D(-20, Side), FVector2D(70, Side), FVector2D(-90, Side), FVector2D(-End, 0), FVector2D(End, 0) })
	{
		const FVector P = X.TransformPosition(FVector(O.X, O.Y, 0.0));
		FHitResult H;
		if (GetWorld()->SweepTestByChannel(X.GetLocation() + FVector(0, 0, 105), P + FVector(0, 0, 105), FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(27.0f, 55.0f), Q)) { continue; }
		if (!GetWorld()->LineTraceSingleByChannel(H, P + FVector(0, 0, 100), P - FVector(0, 0, 150), ECC_Pawn, Q)) { continue; }
		const FVector At = H.ImpactPoint + FVector(0, 0, 10);
		const bool bTaken = All.ContainsByPredicate([&](const AHabershamZombie* Z) { return FMath::Abs(Z->Feet().Z - At.Z) < 150.0 && FVector::Dist2D(Z->Feet(), At) < 60.0; });
		if (!bRoom || !bTaken) { Best = At; }
		bRoom = true;
		if (!bTaken) { break; }
	}
	for (AHabershamZombie* Z : All)
	{
		const FVector D = Z->Feet() - Best;
		const double Far = D.Size2D();
		if (FMath::Abs(D.Z) > 150.0 || Far >= CartHits::ClimbOut || Z->IsClimbing()) { continue; }
		// Away from you; one in your very place on past you, away from the cart.
		const FVector Off = Far > 5.0 ? D.GetSafeNormal2D() : (Best - X.GetLocation()).GetSafeNormal2D();
		FZombieBlow B;
		B.From = Best;
		B.Dir = Off;
		B.bHeavy = true;
		Z->Hurt(B);
		Z->SetActorLocation(Z->GetActorLocation() + Off * (CartHits::ClimbOut - Far), true);
	}
	return Best;
}

// ---------------------------------------------------------------- test.bat carthits; -test=cartshots makes pictures of it

namespace
{
	/** Level ground to drive on, Far cm one way from the spot found; also a little behind it. */
	bool FindRun(UWorld* W, FZombiePaths& Paths, const FVector& You, double Far, FVector& OutAt, double& OutYaw)
	{
		Paths.Begin(Paths.Nearest(You), -1, 7000.0, 60000);
		Paths.Step(1e6);
		TArray<TPair<int32, double>> F;
		Paths.Found(F);
		const FCollisionObjectQueryParams Built(ECC_WorldStatic);
		for (int32 K = 0; K < 20000 && F.Num() > 0; ++K)
		{
			const TPair<int32, double>& S = F[FMath::RandHelper(F.Num())];
			if (S.Value < 1200.0) { continue; }
			const FVector A = Paths.SpotAt(S.Key), D = FRotator(0, FMath::RandHelper(16) * 22.5, 0).Vector();
			bool bLevel = true;
			for (double L = -500.0; L <= Far && bLevel; L += 100.0)
			{
				FHitResult H;
				const FVector P = A + D * L;
				bLevel = W->LineTraceSingleByObjectType(H, P + FVector(0, 0, 150), P - FVector(0, 0, 150), Built) && FMath::Abs(H.ImpactPoint.Z - A.Z) < 35.0;
			}
			if (!bLevel || W->SweepTestByObjectType(A - D * 500.0 + FVector(0, 0, 130), A + D * Far + FVector(0, 0, 130), D.ToOrientationQuat(), Built, FCollisionShape::MakeBox(FVector(150, 170, 80)))) { continue; }
			OutAt = A;
			OutYaw = D.Rotation().Yaw;
			return true;
		}
		return false;
	}
}

AHabershamZombie* AHabersham4DGameMode::PutBeforeCart(AHabershamCartPawn* C, double Ahead, double Right, int32 Model, bool bHunts)
{
	const FTransform X(FRotator(0.0, C->Yaw, 0.0), C->GetActorLocation());
	const FVector At = X.TransformPosition(FVector(Ahead, Right, 0.0));
	AHabershamZombie* Z = MakeZombie(At, ZombieModel(Model));
	if (!Z) { return nullptr; }
	FHitResult H;
	const bool bFloor = GetWorld()->LineTraceSingleByObjectType(H, At + FVector(0, 0, 150), At - FVector(0, 0, 250), FCollisionObjectQueryParams(ECC_WorldStatic));
	Z->SetWay(AHabershamZombie::Stalker, false);
	Z->PlaceAt(bFloor ? H.ImpactPoint : At, (X.GetLocation() - At).Rotation().Yaw);
	if (bHunts) { Z->Join(&CrowdField, 230.0f); }
	else { Z->Paths = nullptr; }       // looks round, sees you, screams: about a second in one place
	for (AHabershamZombie* O : Crowd)
	{
		if (!O) { continue; }
		Z->GetCapsuleComponent()->IgnoreActorWhenMoving(O, true);
		O->GetCapsuleComponent()->IgnoreActorWhenMoving(Z, true);
	}
	Crowd.Add(Z);
	return Z;
}

void AHabersham4DGameMode::TestCartHits()
{
	static FVector Stand = FVector::ZeroVector, Hit = FVector::ZeroVector;
	static double Yaw = 0.0, Least = 0.0, LowZ = 0.0, HighZ = 0.0;
	static int32 Waited = 0, Had = 0;
	static bool bBump = false;
	static TWeakObjectPtr<AHabershamZombie> Z;
	AHabershamCartPawn* C = Cart(6);
	const double Nose = AHabershamCartPawn::Length / 2.0 + 22.0;       // and half a zombie
	if (InRounds() && Game.Phase == ERound::Break) { Game.Left = 1000.0; }      // no others come
	auto Again = [&](double Speed, double Gas)
	{
		for (AHabershamZombie* O : Crowd) { if (O) { O->Destroy(); } }
		Crowd.Empty();
		C->SetActorLocation(Stand);
		C->Yaw = Yaw;
		if (Driving < 0) { EnterCart(6); }
		C->bReadKeys = false;
		C->SetDriving(true);
		C->Speed = Speed;
		C->Throttle = Gas;
		bCartHits = false;
		Game.Phase = ERound::Fight;
		Game.Number = 1;
		Game.ToCome = 0;
		PlayerHealth = 100.0f;
		Had = ZombieKills;
		Waited = 0;
		Least = 1e9;
		LowZ = HighZ = Stand.Z;
		bBump = false;
	};
	auto Watch = [&](int32 Frames)
	{
		Least = FMath::Min(Least, FMath::Abs(C->Speed));
		LowZ = FMath::Min(LowZ, C->GetActorLocation().Z);
		HighZ = FMath::Max(HighZ, C->GetActorLocation().Z);
		bBump |= C->bBumped;
		return ++Waited < Frames;
	};
	const FVector Ahead = FRotator(0.0, Yaw, 0.0).Vector();
	auto Climber = [&]()      // held halfway over a sill just ahead of the cart, coming its way
	{
		Z = PutBeforeCart(C, Nose + 70.0, 0.0, 0, false);
		FZombiePaths::FHatch H;
		H.Mid = Stand + Ahead * (Nose + 15.0) + FVector(0, 0, 80);
		H.Normal = Ahead;
		H.Ends[0] = Stand + Ahead * (Nose + 75.0);
		H.Ends[1] = Stand + Ahead * (Nose - 45.0);
		Z->PoseClimb(H, 0, 0.5);
		Hit = Z->Feet();
	};
	switch (TestStep)
	{
	case 0:
		if (!C) { Check(false, TEXT("a cart")); EndTest(false); return; }
		if (!FPackageName::DoesPackageExist(ZombieModel(0)))
		{
			UE_LOG(LogHabersham, Display, TEXT("  no zombie models here: nothing to check"));
			EndTest(true);
			return;
		}
		T = T1;
		EnterWalk(0, false);
		StartRounds();
		SetAllDoors(true);
		TestWait = 30;
		TestStep = 1;
		break;
	case 1:   // getting in
	{
		const bool bRun = FindRun(GetWorld(), ZombiePaths, HabershamCoords::ToUE(Walker->FeetPosition()), 1500.0, Stand, Yaw);
		Check(bRun, TEXT("level ground to drive on"));
		if (!bRun) { EndTest(false); return; }
		C->SetActorLocation(Stand);
		C->Yaw = Yaw;
		C->Settle();
		Walker->SetFeetPosition(HabershamCoords::FromUE(Stand - FRotator(0, Yaw + 90.0, 0).Vector() * 130.0) + FVector(0, 0.05, 0));
		TestWait = 10;
		TestStep = 2;
		break;
	}
	case 2:
		Check(CartNear == 6 && Game.Phase == ERound::Break, TEXT("in a game the cart is offered"));
		EnterCart(6);
		Check(DrivingForZombies() && !OnFootForZombies(), TEXT("and you get in"));
		Again(600.0, 0.0);
		Z = PutBeforeCart(C, 330.0, 0.0, 0, false);
		Hit = Z->Feet();
		TestStep = 3;
		break;
	case 3:   // fast
		if (Watch(120)) { return; }
		Check(Z.IsValid() && Z->IsDead() && Z->DiedOf() == AHabershamZombie::Thrown, TEXT("at 13 mph it is run over"));
		Check(ZombieKills == Had + 1, FString::Printf(TEXT("counted once (%d)"), ZombieKills - Had));
		Check(Game.Phase == ERound::Break && Game.Number == 2, TEXT("the last one of a round run over ends the round"));
		Check(Z.IsValid() && FVector::DotProduct(Z->Lies() - Hit, Ahead) > 200.0, FString::Printf(TEXT("thrown %.0f cm the way the cart went"), Z.IsValid() ? FVector::DotProduct(Z->Lies() - Hit, Ahead) : 0.0));
		Check(Least < 600.0 * 0.8, FString::Printf(TEXT("the cart lost speed: down to %.0f"), Least));
		Check(FVector::DotProduct(C->GetActorLocation() - Stand, Ahead) > 400.0 && !bBump, TEXT("and drove on"));
		// Over the body, which is lying there now.
		Waited = 0;
		LowZ = HighZ = C->GetActorLocation().Z;
		C->SetActorLocation(Z->Lies() - Ahead * 350.0 + FVector(0, 0, Stand.Z - Z->Lies().Z));
		C->Settle();
		LowZ = HighZ = C->GetActorLocation().Z;
		C->Speed = 400.0;
		TestStep = 4;
		break;
	case 4:
		if (Watch(75)) { return; }
		Check(!bBump && HighZ - LowZ < 40.0 && ZombieKills == Had + 1, FString::Printf(TEXT("a dead one neither stops nor lifts it (%.0f cm) and does not count again"), HighZ - LowZ));
		Again(130.0, 0.0);
		Z = PutBeforeCart(C, Nose + 30.0, 0.0, 0, false);
		TestStep = 5;
		break;
	case 5:   // slow
		if (Watch(50)) { return; }
		Check(Z.IsValid() && !Z->IsDead() && ZombieKills == Had, TEXT("at walking pace it lives"));
		Check(Z.IsValid() && Z->Health < AHabershamZombie::FullHealth && Z->Staggers > 0, FString::Printf(TEXT("but staggers and is hurt (%.0f left)"), Z.IsValid() ? Z->Health : 0.0f));
		Again(130.0, 0.0);
		Z = PutBeforeCart(C, Nose + 30.0, 0.0, 0, false);
		Z->Health = 3.0f;
		TestStep = 6;
		break;
	case 6:
		if (Watch(50)) { return; }
		Check(Z.IsValid() && !Z->IsDead() && Z->Health > 0.0f, TEXT("even one that is nearly dead"));
		Again(0.0, 0.0);
		Z = PutBeforeCart(C, Nose + 5.0, 0.0, 0, true);
		TestStep = 7;
		break;
	case 7:   // standing
		if (Watch(120)) { return; }
		Check(Z.IsValid() && !Z->IsDead() && Z->Health >= AHabershamZombie::FullHealth && Z->Staggers == 0, TEXT("a standing cart does it no harm"));
		Again(-290.0, -1.0);
		Z = PutBeforeCart(C, -Nose - 90.0, 0.0, 1, false);
		Hit = Z->Feet();
		TestStep = 8;
		break;
	case 8:   // backwards
		if (Watch(90)) { return; }
		Check(Z.IsValid() && Z->IsDead() && ZombieKills == Had + 1, TEXT("backing into one kills it, once"));
		Check(Z.IsValid() && FVector::DotProduct(Z->Lies() - Hit, Ahead) < -60.0, FString::Printf(TEXT("thrown %.0f cm backwards"), Z.IsValid() ? -FVector::DotProduct(Z->Lies() - Hit, Ahead) : 0.0));
		Again(0.0, 0.0);
		Z = PutBeforeCart(C, Nose + 2.0, 0.0, 0, false);
		TestStep = 9;
		break;
	case 9:   // a very long frame
		TickCartHits(0.016f);
		C->SetActorLocation(Stand + Ahead * 298.0);       // from this side of it to the other, for a cart up to 2.5 m long
		C->Speed = 670.0;
		TickCartHits(0.016f);
		Check(Z.IsValid() && Z->IsDead() && ZombieKills == Had + 1, TEXT("it cannot skip past one between two frames"));
		Again(130.0, 0.0);
		Climber();
		TestStep = 17;
		break;
	case 17:   // one halfway through a window
		if (Watch(50)) { return; }
		Check(Z.IsValid() && !Z->IsDead() && Z->IsClimbing() && Z->Health >= AHabershamZombie::FullHealth && FVector::Dist(Z->Feet(), Hit) < 1.0, FString::Printf(TEXT("a slow cart leaves one that is climbing through a window where it is (%.1f cm)"), Z.IsValid() ? FVector::Dist(Z->Feet(), Hit) : -1.0));
		Check(FVector::DotProduct(C->GetActorLocation() - Stand, Ahead) > 40.0, TEXT("though it reached it"));
		Again(600.0, 0.0);
		Climber();
		TestStep = 18;
		break;
	case 18:
		if (Watch(50)) { return; }
		Check(Z.IsValid() && Z->IsDead() && Z->DiedOf() == AHabershamZombie::Thrown && ZombieKills == Had + 1, TEXT("a fast one kills it there, once"));
		Again(670.0, 1.0);
		for (int32 K = 0; K < 10; ++K) { PutBeforeCart(C, 300.0 + 55.0 * K, K % 2 ? 35.0 : -35.0, K, false); }
		TestStep = 10;
		break;
	case 10:   // a crowd
		if (Watch(75)) { return; }
		Check(ZombieKills - Had >= 3 && ZombieKills - Had < 10, FString::Printf(TEXT("full speed into ten of them: %d down"), ZombieKills - Had));
		Check(Least < CartHits::KillFrom, FString::Printf(TEXT("and it is bogged down (%.0f cm/s)"), Least));
		Again(0.0, 0.0);
		Z = PutBeforeCart(C, 260.0, 0.0, 2, true);
		TestStep = 11;
		break;
	case 11:   // the driver
		if (PlayerHealth > 99.0f && ++Waited < 60 * 15) { return; }
		Check(PlayerHealth < 99.0f && DrivingForZombies(), FString::Printf(TEXT("one that came from the front struck the driver after %.1f s"), Waited / 60.0));
		Again(0.0, 0.0);
		Z = PutBeforeCart(C, 260.0, 90.0, 2, true);
		TestStep = 19;
		break;
	case 19:   // round the other end of the bumper, away from the driver
		if (PlayerHealth > 99.0f && ++Waited < 60 * 15) { return; }
		Check(PlayerHealth < 99.0f && DrivingForZombies(), FString::Printf(TEXT("and one from the front on the far side after %.1f s"), Waited / 60.0));
		Again(0.0, 0.0);
		for (int32 K = 0; K < 12; ++K) { const double A = K * UE_DOUBLE_TWO_PI / 12.0; PutBeforeCart(C, FMath::Cos(A) * 175.0, FMath::Sin(A) * 118.0, K, true); }
		TestWait = 20;
		TestStep = 12;
		break;
	case 12:   // out, with them all round
	{
		ExitCart();
		const FVector You = HabershamCoords::ToUE(Walker->FeetPosition());
		double Near = 1e9;
		for (const AHabershamZombie* O : AllZombies()) { Near = FMath::Min(Near, FVector::Dist2D(O->Feet(), You)); }
		Check(Near > 50.0, FString::Printf(TEXT("surrounded, you get out with %.0f cm to the nearest"), Near));
		Hit = You;
		TestKey(EKeys::W, true);
		TestWait = 25;
		TestStep = 13;
		break;
	}
	case 13:
	{
		TestKey(EKeys::W, false);
		const FVector You = HabershamCoords::ToUE(Walker->FeetPosition());
		Check(OnFootForZombies() && FVector::Dist2D(You, Hit) > 20.0 && FMath::Abs(You.Z - Stand.Z) < 60.0, FString::Printf(TEXT("on your feet and able to walk (%.0f cm)"), FVector::Dist2D(You, Hit)));
		bool bBlock = true;
		for (const AHabershamZombie* O : AllZombies()) { bBlock &= O->GetCapsuleComponent()->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block; }
		Check(bBlock && !CartLamp->IsVisible(), TEXT("they are in your way again and the lamp is out"));
		Again(300.0, 0.0);
		PlayerHealth = 0.0f;
		DeadFor = 0.0;
		TestWait = 5;
		TestStep = 14;
		break;
	}
	case 14:
		Check(Driving < 0 && Game.Phase == ERound::Over && C->Speed == 0.0, TEXT("killed at the wheel: the cart stops and the game is over"));
		EnterCart(6);
		Check(Driving < 0, TEXT("and you cannot get back in"));
		SetZombieMode(false);
		TestWait = 5;
		TestStep = 15;
		break;
	case 15:   // the plain simulator
	{
		Check(!bZombies && Crowd.Num() == 0, TEXT("zombie mode off"));
		C->SetActorLocation(Stand);
		C->Yaw = Yaw;
		EnterCart(6);
		C->bReadKeys = false;
		C->Speed = 600.0;
		Z = PutBeforeCart(C, 330.0, 0.0, 0, false);
		Had = ZombieKills;
		Waited = 0;
		TestStep = 16;
		break;
	}
	case 16:
		if (Watch(60)) { return; }
		Check(Z.IsValid() && !Z->IsDead() && Z->Health >= AHabershamZombie::FullHealth && ZombieKills == Had && !bCartHits, TEXT("outside zombie mode a cart runs nobody over"));
		ClearCrowd();
		ExitCart();
		C->bReadKeys = true;
		EndTest(TestFailures == 0);
		break;
	default:
		break;
	}
}

/** Pictures of one being run over: -test=cartshots -out=<folder>, with a window. For daylight add -nodark -moon=1. */
void AHabersham4DGameMode::TestCartShots()
{
	static FVector Stand = FVector::ZeroVector;
	static double Yaw = 0.0;
	static int32 Run = 0, Frame = 0, Dead = -1;
	static FString Out;
	static TWeakObjectPtr<ACameraActor> Side;
	AHabershamCartPawn* C = Cart(6);
	if (InRounds() && Game.Phase == ERound::Break) { Game.Left = 1000.0; }
	auto Shoot = [&](const TCHAR* What) { FScreenshotRequest::RequestScreenshot(FPaths::Combine(Out, FString::Printf(TEXT("%d_%s.png"), Run + 1, What)), true, false); };
	switch (TestStep)
	{
	case 0:
		FParse::Value(FCommandLine::Get(), TEXT("out="), Out);
		IFileManager::Get().MakeDirectory(*Out, true);
		FMath::RandInit(5);
		T = T1;
		EnterWalk(0, false);
		StartRounds();
		TestWait = 30;
		TestStep = 1;
		break;
	case 1:
		if (!C || !FindRun(GetWorld(), ZombiePaths, HabershamCoords::ToUE(Walker->FeetPosition()), 1500.0, Stand, Yaw)) { EndTest(false); return; }
		TestStep = 2;
		break;
	case 2:   // run 0 and 1: one of them, seen from behind the cart and from the side; 2: a crowd; 3: backwards; 4: standing among them; 5: from the driver's seat
	{
		for (AHabershamZombie* O : Crowd) { if (O) { O->Destroy(); } }
		Crowd.Empty();
		C->SetActorLocation(Stand);
		C->Yaw = Yaw;
		if (Driving < 0) { EnterCart(6); }
		C->bReadKeys = false;
		C->bDriverView = Run == 5;
		C->SetDriving(true);
		bCartHits = false;
		PlayerHealth = 100.0f;
		Game.Phase = ERound::Fight;
		Game.Number = 1;
		Game.ToCome = 0;
		APlayerController* PC = Controller();
		PC->SetViewTarget(C);
		if (Run == 1 || Run == 3 || Run == 4)
		{
			const FTransform X(FRotator(0, Yaw, 0), Stand);
			const FVector From = X.TransformPosition(Run == 1 ? FVector(420, -620, 190) : Run == 3 ? FVector(-250, -560, 190) : FVector(330, -330, 240)), To = X.TransformPosition(Run == 1 ? FVector(480, 0, 80) : Run == 3 ? FVector(-250, 0, 80) : FVector(0, 0, 90));
			if (!Side.IsValid()) { Side = GetWorld()->SpawnActor<ACameraActor>(); Side->GetCameraComponent()->SetFieldOfView(75.0f); Side->GetCameraComponent()->SetConstraintAspectRatio(false); }
			Side->SetActorLocationAndRotation(From, (To - From).Rotation());
			PC->SetViewTarget(Side.Get());
		}
		TestWait = 90;       // the picture settles
		TestStep = 3;
		break;
	}
	case 3:
		if (Run == 2) { for (int32 K = 0; K < 10; ++K) { PutBeforeCart(C, 480.0 + 60.0 * K, (K % 3 - 1) * 60.0, K, false); } }
		else if (Run == 3) { PutBeforeCart(C, -300.0, 10.0, 3, false); }
		else if (Run == 4) { for (int32 K = 0; K < 6; ++K) { PutBeforeCart(C, 250.0 - 70.0 * K, K % 2 ? 260.0 : -260.0, K, true); } }
		else { PutBeforeCart(C, 520.0, 15.0, Run, false); }
		TestWait = 12;
		TestStep = 4;
		Frame = 0;
		Dead = -1;
		break;
	case 4:
	{
		++Frame;
		PlayerHealth = FMath::Max(PlayerHealth, 50.0f);
		if (Frame == 1 && Run != 4) { C->Speed = Run == 3 ? -290.0 : 640.0; C->Throttle = Run == 3 ? -1.0 : 1.0; }
		int32 Down = 0;
		for (const AHabershamZombie* O : Crowd) { Down += O && O->IsDead() ? 1 : 0; }
		if (Run == 4) { if (Frame == 150) { Shoot(TEXT("standing_among_them")); } if (Frame > 170) { TestStep = 5; } return; }
		if (Dead < 0 && Down > 0) { Dead = Frame; }
		if (Dead < 0) { if (Frame == (Run == 3 ? 8 : 10)) { Shoot(TEXT("a_before")); } if (Frame > 240) { EndTest(false); } return; }
		const int32 F = Frame - Dead;
		if (F == 2) { Shoot(TEXT("b_impact")); }
		if (F == 10) { Shoot(TEXT("c_thrown")); }
		if (F == 22) { Shoot(TEXT("d_thrown")); }
		if (F == 30) { C->Throttle = 0.0; C->bBrake = true; }
		if (F == 150) { Shoot(TEXT("e_after")); }
		if (F > 170) { TestStep = 5; }
		break;
	}
	case 5:
		if (++Run < 6) { TestStep = 2; return; }
		EndTest(true);
		break;
	default:
		break;
	}
}
