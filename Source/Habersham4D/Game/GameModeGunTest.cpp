// test.bat guns: how the guns handle (Pawns/Weapons.cpp): shots a zombie takes by round, pace, recoil, sights, and clicks that come early.
// Add -FPS=30 to the command to see that nothing depends on the frame rate.
#include "Game/Habersham4DGameMode.h"
#include "Habersham4D.h"
#include "Data/HabershamCoords.h"
#include "Game/HabershamPlayerController.h"
#include "Pawns/Bodycam.h"
#include "Pawns/WalkPawn.h"
#include "Pawns/Weapons.h"
#include "Pawns/ZombiePawn.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/BoxComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "InputCoreTypes.h"

void AHabersham4DGameMode::TestGuns()
{
	using W = UHabershamWeapons;
	static int32 Had = 0, Kind = 0;
	static UBoxComponent* Wall = nullptr;
	static bool bWallUp = false;
	static double At = 0.0, From = 0.0, Most = 0.0, Worst = 0.0, WorstTurn = 0.0;
	static double Hand = 0.0, Shook = 0.0, ShotOff = 0.0, WasAimed = 0.0;
	static int32 ShotsSeen = 0;
	static FVector Stand = FVector::ZeroVector, Ahead = FVector::ForwardVector;
	const double Dt = GetWorld()->GetDeltaSeconds();
	At += Dt;
	PlayerHealth = 100.0f;
	auto Go = [this](int32 Step) { TestStep = Step; At = 0.0; };
	auto Fill = [this](int32 K) { Arsenal->SetLoaded(K, W::Spec(K).Magazine); Arsenal->AddAmmo(K, 100); };
	auto Away = [this]() { const FVector D = HabershamCoords::DirFromUE(-Ahead); Walker->TurnTo(FMath::RadiansToDegrees(FMath::Atan2(-D.X, -D.Z)), 0.0); };
	switch (TestStep)
	{
	case 0:
		T = T1;
		EnterWalk(0, false);
		SetZombieMode(true);
		Go(1);
		break;
	case 1:
		if (!Arsenal || !Arsenal->IsLoaded()) { UE_LOG(LogHabersham, Display, TEXT("  no weapons pack here: nothing to check")); SetZombieMode(false); EndTest(TestFailures == 0); return; }
		if (!Zombie && bZombiePlacing && At < 25.0) { return; }
		Check(Zombie != nullptr, TEXT("a zombie is there"));
		if (!Zombie) { EndTest(false); return; }
		for (int32 K = W::Revolver; K < W::Num; ++K)
		{
			auto Takes = [K](int32 Round, bool bHead) { const FWeaponSpec& S = W::Spec(K); return FMath::CeilToInt32(HealthIn(Round) / (S.Damage * S.Pellets * (bHead ? S.HeadTimes : 1.0f)) - 0.001f); };
			const int32 One = Takes(1, false), Seven = Takes(7, false), Ten = Takes(10, false), Twenty = Takes(20, false), Head = Takes(10, true);
			const bool bFits = K == W::Revolver ? One == 1 && Ten == 2 && Head == 1 : K == W::Shotgun ? Ten == 1 && Twenty == 2 : K == W::Rifle ? One == 3 && Ten == 6 && Head == 2 : Seven == 1 && Takes(8, false) == 2 && Takes(40, true) == 1;
			Check(bFits, FString::Printf(TEXT("%s: %d, %d, %d and %d body shots in rounds 1, 7, 10 and 20, %d to the head in round 10"), W::Spec(K).Name, One, Seven, Ten, Twenty, Head));
		}
		{
			SetAllDoors(true);
			ZombiePaths.Begin(ZombiePaths.Nearest(HabershamCoords::ToUE(Walker->FeetPosition())), -1, 6000.0, 60000);
			ZombiePaths.Step(1e6);
			TArray<TPair<int32, double>> F;
			ZombiePaths.Found(F);
			bool bFound = false;
			for (int32 K = 0; K < 4000 && !bFound && F.Num() > 0; ++K)
			{
				const TPair<int32, double>& S = F[FMath::RandHelper(F.Num())];
				if (S.Value < 1500.0 || ZombiePaths.BlockAt(S.Key) >= 0) { continue; }      // not where a sofa stands
				Stand = ZombiePaths.SpotAt(S.Key);
				Ahead = FRotator(0, FMath::RandHelper(8) * 45.0, 0).Vector();
				const int32 N = ZombiePaths.Nearest(Stand + Ahead * 600.0), B = ZombiePaths.Nearest(Stand - Ahead * 600.0);
				bFound = N >= 0 && B >= 0 && ZombiePaths.Straight(S.Key, N) && ZombiePaths.Straight(S.Key, B) && FMath::Abs(ZombiePaths.SpotAt(N).Z - Stand.Z) < 25.0;
			}
			Check(bFound, TEXT("open ground to stand on"));
			if (!bFound) { EndTest(false); return; }
		}
		Walker->SetFeetPosition(HabershamCoords::FromUE(Stand) + FVector(0, 0.05, 0));
		Zombie->PlaceAt(Stand + Ahead * 400.0, (-Ahead).Rotation().Yaw);
		Zombie->Pose(TEXT("idle"), 0.5);
		bHoldBody = true;
		Away();
		for (int32 K = W::Revolver; K < W::Num; ++K) { Arsenal->Give(K); }
		Arsenal->Take(W::Rifle);
		Go(2);
		break;
	case 2:   // a magazine from the hip: pace, climb, and loading by itself
		// How far the steps and the breathing shake the picture off the camera's own line, standing at the hip.
		if (const APlayerCameraManager* PC = Controller()->PlayerCameraManager; PC && At > 0.7) { Shook = FMath::Max(Shook, FMath::RadiansToDegrees(FMath::Acos(FMath::Min(1.0, FVector::DotProduct(PC->GetCameraRotation().Vector(), Walker->Camera->GetForwardVector()))))); }
		if (At < 4.0) { return; }
		UE_LOG(LogHabersham, Display, TEXT("    standing, the picture shakes up to %.2f degrees off the camera's line"), Shook);
		Fill(W::Rifle);
		From = Walker->Pitch;
		Most = 0.0;
		TestKey(EKeys::LeftMouseButton, true);
		Go(3);
		break;
	case 3:
		Most = FMath::Max(Most, FMath::RadiansToDegrees(Walker->Pitch - From));
		if (Arsenal->InMagazine(W::Rifle) > 0 && At < 6.0) { return; }
		TestKey(EKeys::LeftMouseButton, false);
		Check(FMath::Abs(At - 29 * 0.08) < 0.04 + 2.0 * Dt, FString::Printf(TEXT("30 rounds in %.2f s at %.0f pictures a second: %.0f a minute"), At, 1.0 / Dt, 29 * 60.0 / At));
		Check(Most > 0.5 && Most < 4.0, FString::Printf(TEXT("the view climbs %.1f degrees at the most"), Most));
		Go(4);
		break;
	case 4:
		if (At < 1.0) { return; }
		Check(Arsenal->IsReloading(), TEXT("shot empty, it is loaded again without a key"));
		Most = FMath::RadiansToDegrees(Walker->Pitch - From);
		Check(Most < 2.6, FString::Printf(TEXT("and the view has come back down to %.1f degrees"), Most));
		Go(5);
		break;
	case 5:
		if (Arsenal->Working() != EWork::None && At < 6.0) { return; }
		Check(Arsenal->InMagazine(W::Rifle) == 30 && FMath::Abs(At + 0.8 - 2.55) < 0.25, FString::Printf(TEXT("%d in it about %.2f s after the last shot"), Arsenal->InMagazine(W::Rifle), At + 1.0));
		Kind = W::Revolver;
		Go(6);
		break;
	case 6:   // each gun at the eye, while the hands breathe
		Arsenal->Take(Kind);
		Fill(Kind);
		TestKey(EKeys::RightMouseButton, true);
		Worst = WorstTurn = Hand = ShotOff = WasAimed = 0.0;
		Most = 0.0;
		ShotsSeen = 0;
		Arsenal->OnShot = [this](int32 K, const FVector& Eye, const TArray<FVector>& Dirs)
		{
			// Against the picture you saw when you shot, and where the sights were in it.
			FVector Sum = FVector::ZeroVector, Sight, Barrel;
			for (const FVector& D : Dirs) { Sum += D; }
			Arsenal->SightLine(Sight, Barrel);
			const FVector Seen = Controller()->PlayerCameraManager->GetCameraRotation().Vector(), Points = Bodycam->Drawn.TransformVectorNoScale(Barrel);
			for (const FVector& V : { Points, K == W::Sniper ? Seen : Points }) { ShotOff = FMath::Max(ShotOff, FMath::RadiansToDegrees(FMath::Acos(FMath::Min(1.0, FVector::DotProduct(Sum.GetSafeNormal(), V))))); }
			++ShotsSeen;
			WeaponShot(K, Eye, Dirs);
		};
		Go(7);
		break;
	case 7:
		if (At < 1.6) { return; }
		if (At > 2.8) { Walker->Look(FMath::DegreesToRadians(60.0 * Dt), 0.0); }      // the mouse moves on
		if (WasAimed == 0.0)
		{
			FVector Sight, Dir;
			Arsenal->SightLine(Sight, Dir);
			Worst = FMath::Max3(Worst, FMath::Abs(Sight.Y), FMath::Abs(Sight.Z + 0.4));
			WorstTurn = FMath::Max(WorstTurn, FMath::RadiansToDegrees(FMath::Acos(FMath::Min(1.0, Dir.X))));
			const FQuat Held(0.03724, -0.26213, 0.95959, -0.09531);
			Hand = FMath::Max(Hand, FMath::RadiansToDegrees(Bodycam->ArmsMesh()->GetSocketTransform(TEXT("hand_r"), RTS_Component).GetRotation().AngularDistance(Held)));
			if (const APlayerCameraManager* PC = Controller()->PlayerCameraManager) { Most = FMath::Max(Most, FMath::RadiansToDegrees(FMath::Acos(FMath::Min(1.0, FVector::DotProduct(PC->GetCameraRotation().Vector(), Bodycam->Drawn.GetUnitAxis(EAxis::X)))))); }
		}
		if (At > 3.6 && WasAimed == 0.0) { WasAimed = Arsenal->Aimed(); Arsenal->Trigger(true, false); }     // at once: after the mouse and before the next picture
		if (At < 5.4) { return; }
		Check(ShotsSeen == 1 && ShotOff < (Kind == W::Shotgun ? 1.8 : 0.1), FString::Printf(TEXT("%s: shot while turning 60 degrees a second it goes within %.3f degrees of the sights as you saw them"), W::Spec(Kind).Name, ShotOff));
		UE_LOG(LogHabersham, Display, TEXT("    %s: the hand itself turns up to %.2f degrees in the animation"), W::Spec(Kind).Name, Hand);
		Check(WasAimed >= 1.0 && Worst < 0.12 && WorstTurn < 0.2, FString::Printf(TEXT("%s: the sights stay within %.2f cm and %.2f degrees of the shot"), W::Spec(Kind).Name, Worst, WorstTurn));
		if (Kind == W::Sniper) { Check(IsScoped() && Most < 0.03, FString::Printf(TEXT("the cross in the scope is on the shot (%.3f degrees off at the most)"), Most)); }
		if (++Kind < W::Num) { Go(6); return; }
		TestKey(EKeys::RightMouseButton, false);
		Arsenal->OnShot = [this](int32 K, const FVector& Eye, const TArray<FVector>& Dirs) { WeaponShot(K, Eye, Dirs); };
		Fill(W::Sniper);
		Away();
		TestTap(EKeys::LeftMouseButton);
		Go(8);
		break;
	case 8:   // the sniper rifle was fired: the revolver is not to wait for it
		if (At < 0.1) { return; }
		Check(Arsenal->InMagazine(W::Sniper) == 4 && Arsenal->NeedsCycle(W::Sniper), TEXT("the sniper rifle fired and wants its bolt worked"));
		Arsenal->Take(W::Revolver);
		Go(9);
		break;
	case 9:
		if (Arsenal->Held() != W::Revolver || Arsenal->IsChanging()) { if (At < 3.0) { return; } }
		Had = Arsenal->InMagazine(W::Revolver);
		TestTap(EKeys::LeftMouseButton);
		Go(10);
		break;
	case 10:
		if (At < 0.1) { return; }
		Check(Arsenal->InMagazine(W::Revolver) == Had - 1, TEXT("the revolver shoots as soon as it is up"));
		TestTap(EKeys::LeftMouseButton);      // too early: the hammer is not back yet
		Go(11);
		break;
	case 11:
		if (At < 0.3) { return; }
		Check(Arsenal->InMagazine(W::Revolver) == Had - 2, TEXT("a click a little too early still counts, once"));
		Arsenal->Take(W::Sniper);
		Go(12);
		break;
	case 12:
		if (Arsenal->Held() != W::Sniper || Arsenal->IsChanging()) { if (At < 3.0) { return; } }
		if (Arsenal->Working() != EWork::Cycle && At < 3.0) { return; }
		Check(Arsenal->Working() == EWork::Cycle, TEXT("back with the sniper rifle, the bolt comes first"));
		Go(13);
		break;
	case 13:
		if (At < 1.3) { return; }
		Check(!Arsenal->NeedsCycle(W::Sniper) && Arsenal->Working() == EWork::None, TEXT("and then it is ready"));
		Arsenal->Take(W::Rifle);
		TestKey(EKeys::W, true);
		TestKey(EKeys::LeftShift, true);
		Go(14);
		break;
	case 14:
		if (At < 0.8) { return; }
		Most = Walker->GetVelocity().Size2D();
		Worst = Arsenal->SpreadNow();
		TestKey(EKeys::RightMouseButton, true);
		Go(15);
		break;
	case 15:
		if (At < 0.6) { return; }
		Check(Most > 300.0 && Arsenal->Aimed() >= 1.0f && Walker->GetVelocity().Size2D() < 160.0, FString::Printf(TEXT("aiming ends the run: %.0f, then %.0f cm a second"), Most, Walker->GetVelocity().Size2D()));
		Check(Worst > 3.0 && Arsenal->SpreadNow() < 0.1f, FString::Printf(TEXT("running it may go %.1f degrees off, aiming %.2f"), Worst, Arsenal->SpreadNow()));
		for (const FKey& K : { EKeys::W, EKeys::LeftShift, EKeys::RightMouseButton }) { TestKey(K, false); }
		{
			// Two in a row, and a straight shot through both.
			Walker->SetFeetPosition(HabershamCoords::FromUE(Stand) + FVector(0, 0.05, 0));
			AHabershamZombie* Z = MakeZombie(Stand + Ahead * 520.0, ZombieModel(0));
			Check(Z != nullptr, TEXT("a second one behind the first"));
			if (!Z) { EndTest(false); return; }
			Z->PlaceAt(Stand + Ahead * 520.0, (-Ahead).Rotation().Yaw);
			Z->Pose(TEXT("idle"), 0.5);
			Crowd.Add(Z);
		}
		Go(16);
		break;
	case 16:
		if (At < 0.3) { return; }
		{
			AHabershamZombie* Z = Crowd.Last();
			const FVector A = Zombie->GetMesh()->GetSocketLocation(TEXT("spine_03")), B = Z->GetMesh()->GetSocketLocation(TEXT("spine_03")), D = (B - A).GetSafeNormal(), Eye = A - D * 300.0;
			for (int32 K : { (int32)W::Shotgun, (int32)W::Rifle, (int32)W::Sniper })
			{
				Zombie->Health = Z->Health = 1000.0f;
				WeaponShot(K, Eye, { D });
				const float First = 1000.0f - Zombie->Health, Second = 1000.0f - Z->Health;
				Check(First >= W::Spec(K).Damage - 0.1f && (K == W::Shotgun ? Second == 0.0f : Second > 0.0f && Second < First * 3.1f), FString::Printf(TEXT("%s: %.0f to the first, %.0f to the one behind"), W::Spec(K).Name, First, Second));
			}
		}
		Away();
		Wall = NewObject<UBoxComponent>(this);
		Wall->SetBoxExtent(FVector(5.0, 100.0, 100.0));
		Wall->SetCollisionProfileName(TEXT("BlockAll"));
		Wall->RegisterComponent();
		Kind = W::Revolver;
		Go(17);
		break;
	case 17:   // face to face with a wall
	{
		const FTransform Eye = Walker->Camera->GetComponentTransform();
		if (Had != -Kind) { Had = -Kind; Arsenal->Take(Kind); TestKey(EKeys::RightMouseButton, Kind != W::Sniper); Wall->SetWorldLocation(Stand - FVector(0, 0, 5000)); bWallUp = false; Go(17); return; }
		if (At < 1.5) { return; }
		if (!bWallUp) { bWallUp = true; At = 1.5; Most = Arsenal->DrawnTo(); Worst = Bodycam->HeldScale(); Wall->SetWorldLocationAndRotation(Eye.TransformPosition(FVector(35.0, 0.0, 0.0)), Eye.GetRotation()); return; }
		if (At < 2.3) { return; }
		Check(Worst == UHabershamBodycam::PlainHeld && Arsenal->DrawnTo() < 30.0 && Arsenal->DrawnTo() > 5.0, FString::Printf(TEXT("%s: %.0f cm of it in the open, and with a wall 30 cm off it ends at %.0f"), W::Spec(Kind).Name, Most, Arsenal->DrawnTo()));
		if (++Kind < W::Num) { return; }
		TestKey(EKeys::RightMouseButton, false);
		Wall->DestroyComponent();
		SetZombieMode(false);
		EndTest(TestFailures == 0);
		break;
	}
	default:
		break;
	}
}
