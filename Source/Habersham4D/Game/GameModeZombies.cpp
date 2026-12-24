// Zombie mode: a check box, off at every start and never remembered. Turning it on puts you on foot with the bodycam
// (Pawns/Bodycam), and one zombie (Pawns/ZombiePawn) comes for you through whatever is built on the current date
// (Sim/ZombiePaths). Nothing of it is loaded before that. The models, animations and the bodycam kit are not in the GitHub
// repository (ASSET_SOURCES.md); without them the parts that are missing are left out.
// The models: ZombieModel= and ZombieOthers= under [Habersham4D] in DefaultGame.ini, or -zombie=<name or /Game path>.
#include "Game/Habersham4DGameMode.h"
#include "Habersham4D.h"
#include "Data/HabershamCoords.h"
#include "Game/HabershamPlayerController.h"
#include "Pawns/Bodycam.h"
#include "Pawns/CartPawn.h"
#include "Pawns/OrbitPawn.h"
#include "Pawns/WalkPawn.h"
#include "Pawns/Weapons.h"
#include "Pawns/ZombiePawn.h"
#include "Sim/SiteGround.h"
#include "Sim/ZombiePaths.h"
#include "View/ElementsActor.h"
#include "View/Rubble.h"
#include "Camera/CameraComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/StreamableManager.h"
#include "Misc/PackageName.h"
#include "Components/AudioComponent.h"
#include "Sound/SoundConcurrency.h"
#include "Misc/Paths.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Parse.h"
#include "Dom/JsonObject.h"

namespace
{
	constexpr double SpawnNear = 1200.0;    // walking distance, cm
	constexpr double SpawnFar = 3000.0;
	constexpr double DeathSeconds = 3.0;
	constexpr double HealAfter = 6.0;       // seconds without a blow
	constexpr double HealPerSecond = 8.0;
}

FString AHabersham4DGameMode::ZombieModel(int32 Turn) const
{
	FString M = TEXT("/Game/Zombies/High/Suit/SK_Zombie_Suit");
	GConfig->GetString(TEXT("Habersham4D"), TEXT("ZombieModel"), M, GGameIni);
	FString Others;
	TArray<FString> Names;
	GConfig->GetString(TEXT("Habersham4D"), TEXT("ZombieOthers"), Others, GGameIni);
	Others.ParseIntoArray(Names, TEXT(","));
	if (const int32 K = Turn % (Names.Num() + 1); K > 0)
	{
		const FString Other = FString::Printf(TEXT("%s/%s/SK_Zombie_%s"), *FPaths::GetPath(FPaths::GetPath(M)), *Names[K - 1], *Names[K - 1]);
		if (FPackageName::DoesPackageExist(Other)) { M = Other; }
	}
	FString Arg;
	if (FParse::Value(FCommandLine::Get(), TEXT("zombie="), Arg) && !Arg.IsEmpty())
	{
		// A name (Worker), a tier and a name (Low/Worker) or a whole path.
		FString Tier = TEXT("High"), Name = Arg;
		Arg.Split(TEXT("/"), &Tier, &Name);
		M = Arg.StartsWith(TEXT("/")) ? Arg : FString::Printf(TEXT("/Game/Zombies/%s/%s/SK_Zombie_%s"), *Tier, *Name, *Name);
	}
	return M;
}

bool AHabersham4DGameMode::OnFootForZombies() const
{
	return bZombies && IsWalkingOrFree() && Walker && Walker->bActive && !Walker->bFlying && Driving < 0 && CamViewing < 0;
}

void AHabersham4DGameMode::SetZombieMode(bool bOn)
{
	if (bOn == bZombies || !bReady) { return; }
	if (!bOn)
	{
		StopRounds();
		bZombies = false;
		PutBack();
		if (NightSound) { NightSound->FadeOut(1.0f, 0.0f); NightSound = nullptr; }
		if (Bodycam) { Bodycam->SetOn(false, Post); }
		if (Zombie) { Zombie->Destroy(); Zombie = nullptr; }
		ClearWeapons();
		MendBuildings();
		ZombieTurn = 0;
		NextZombie.Reset();
		if (InfoText == ZombieHelp) { InfoText = WalkHelp; }
		ZombiePaths.Reset();
		Walker->Flashlight->SetVisibility(false);
		bLightDirty = true;
		Walker->OnFlashlight = nullptr;
		bZombiePlacing = false;
		ZombieHurt = ZombieFade = 0.0f;
		ShowToast(TEXT("Zombie mode off"));
		return;
	}
	bZombies = true;
	PlayerHealth = 100.0f;
	ZombieHurt = ZombieFade = 0.0f;
	DeadFor = -1.0;
	KeepBefore();
	SetPlaying(false);
	MakeNight();
	if (!Bodycam)
	{
		Bodycam = NewObject<UHabershamBodycam>(Walker, TEXT("Bodycam"));
		Bodycam->RegisterComponent();
	}
	ZombiePaths.Setup(GetWorld());
	ZombiePaths.Ignore(DoorCollision);
	BuildZombieGlass();
	Walker->OnFlashlight = [this](bool bLit) { if (Bodycam) { Bodycam->Click(bLit); } };
	Walker->OnCameDown = [this](double Speed) { CameDown(Speed); };
	StandForZombies();
	Zombie = nullptr;
	bZombiePlacing = true;
	bZombieLooking = false;
	ZombieWait = 0.5;
	TickZombies(0.0f);
	SetupWeapons();
	if (InfoText == WalkHelp) { InfoText = ZombieHelp; }
	ShowToast(TEXT("Zombie mode on. You have a knife (2), an axe (4) and explosive charges (G). Enter starts the rounds."));
}

/** On your feet: where you are, or from far above or away, on the ground you look at. */
void AHabersham4DGameMode::StandForZombies()
{
	if (Driving >= 0) { ExitCart(); }
	if (CamViewing >= 0) { ViewCamera(-1); }
	if (!IsWalkingOrFree()) { EnterFree(false); }
	if (Walker->bFlying)
	{
		const FVector Eye = Walker->EyePosition();
		FVector At = Eye;
		const bool bHigh = !Ground->Inside(Eye.X, Eye.Z) || Eye.Y - Ground->HeightAt(Eye.X, Eye.Z) > 15.0;
		if (bHigh && Ground->IsBuilt())
		{
			FVector Hit;
			const FBox Site = Reg->Bounds();
			At = Ground->RayHit(Eye, Walker->LookVector(), 600.0, Hit) ? Hit : FVector(Site.GetCenter().X, 0.0, Site.GetCenter().Z);
			At.X = FMath::Clamp(At.X, Site.Min.X, Site.Max.X);
			At.Z = FMath::Clamp(At.Z, Site.Min.Z, Site.Max.Z);
			At.Y = Ground->HeightAt(At.X, At.Z) + 0.3;
			Walker->Pitch = -0.05;
		}
		Walker->SetFeetPosition(bHigh ? At : Walker->FeetPosition());
		Walker->SetFlying(false);     // builds the walk collision for the date, then drops onto what is below
	}
}

/** The patio's glass doors do not open in the model and do not stop the walker. A zombie goes round them: they are there for its
 * path only (nothing else asks about this kind of object and they block no movement). */
void AHabersham4DGameMode::BuildZombieGlass()
{
	ZombiePaths.Reset();
	if (!bZombies) { return; }
	if (!ZombieGlass)
	{
		ZombieGlass = NewObject<UInstancedStaticMeshComponent>(Reg, TEXT("ZombieGlass"));
		ZombieGlass->SetupAttachment(Reg->GetRootComponent());
		ZombieGlass->SetMobility(EComponentMobility::Movable);
		ZombieGlass->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
		ZombieGlass->SetHiddenInGame(true);
		ZombieGlass->SetCastShadow(false);
		ZombieGlass->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		ZombieGlass->SetCollisionObjectType(ECC_WorldDynamic);
		ZombieGlass->SetCollisionResponseToAllChannels(ECR_Ignore);
		ZombieGlass->RegisterComponent();
	}
	TSet<int32> Open;
	for (const FDoor& D : Doors) { Open.Add(D.Record); }
	TArray<FTransform> X;
	GlassRecords.Reset();
	for (int32 I = 0; I < Reg->Num(); ++I)
	{
		FString C;
		if (Reg->IsVisibleRecord(I) && !Open.Contains(I) && Reg->Records[I]->TryGetStringField(TEXT("category"), C) && C == TEXT("patio_doors")) { X.Add(Reg->TransformOf(I)); GlassRecords.Add(I); }
	}
	ZombieGlass->ClearInstances();
	ZombieGlass->AddInstances(X, false, true);
	FindWindows();
	SeedPickups();
}

/** The closed door between two points (Unreal), or -1. */
int32 AHabersham4DGameMode::ClosedDoorBetween(const FVector& A, const FVector& B) const
{
	const FVector From = HabershamCoords::FromUE(A) + FVector(0, 1.0, 0), To = HabershamCoords::FromUE(B) + FVector(0, 1.0, 0);
	for (int32 I = 0; I < Doors.Num(); ++I)
	{
		const FDoor& D = Doors[I];
		if (D.Open > 0.0 || FVector::DistSquared(D.ClosedAt, From) > 25.0 || !Reg->IsVisibleRecord(D.Record)) { continue; }
		const FBox Box = D.Opening.ExpandBy(0.06);
		FVector P, N;
		float Time = 0.f;
		if (Box.IsInside(From) || Box.IsInside(To) || FMath::LineExtentBoxIntersection(Box, From, To, FVector::ZeroVector, P, N, Time)) { return I; }
	}
	return -1;
}

/** One zombie, dressed and told about the doors, or null without the models. */
AHabershamZombie* AHabersham4DGameMode::MakeZombie(const FVector& At, const FString& Model)
{
	FActorSpawnParameters SP;
	SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AHabershamZombie* Z = GetWorld()->SpawnActor<AHabershamZombie>(AHabershamZombie::StaticClass(), At + FVector(0, 0, 80), FRotator::ZeroRotator, SP);
	if (!Z || !Z->Dress(Model))
	{
		if (Z) { Z->Destroy(); }
		return nullptr;
	}
	Z->Paths = &ZombiePaths;
	if (!ZombieTalk)
	{
		ZombieTalk = NewObject<USoundConcurrency>(this);
		ZombieTalk->Concurrency.MaxCount = 7;
		ZombieTalk->Concurrency.ResolutionRule = EMaxConcurrentResolutionRule::StopFarthestThenPreventNew;
	}
	Z->Together = ZombieTalk;
	Z->StepSounds = StepTakes.Find(TEXT("Dirt"));
	Z->OnHit = [this]() { ZombieBlow(); };
	Z->OnThud = [this](AHabershamZombie* Who)
	{
		if (Arsenal) { Arsenal->Say(TEXT("SW_Fall"), 0.8f * (float)FMath::GetMappedRangeValueClamped(FVector2D(300.0, 2500.0), FVector2D(1.0, 0.1), FVector::Dist(Who->Feet(), HabershamCoords::ToUE(Walker->FeetPosition()))), 0.9f); }
		if (Rubble) { Rubble->Dust(Who->Feet(), FVector::UpVector, 4, 35.0, 80.0); }
	};
	Z->DoorAhead = [this](const FVector& A, const FVector& B) { return AheadOf(A, B); };
	Z->OnDoorBroken = [this](int32 D) { if (IsBoardedUp(D)) { SmashDoor(D); } else if (Doors.IsValidIndex(D)) { Doors[D].Target = 1.0; } };
	Z->InWindow = [this](int32 Record, const FVector& Feet) { return InWindow(Record, Feet); };
	Z->OnPane = [this, Z](int32 Record, bool bBreaks)
	{
		if (bBreaks) { SmashWindow(Record, Z->Feet()); }
		else if (Arsenal && Arsenal->IsLoaded()) { Arsenal->Say(TEXT("SW_HitHard"), (float)FMath::GetMappedRangeValueClamped(FVector2D(200.0, 2200.0), FVector2D(0.7, 0.06), FVector::Dist(Z->GetActorLocation(), Walker->Camera->GetComponentLocation())), FMath::FRandRange(1.35f, 1.55f)); }
	};
	Z->OnClimb = [this]() { ++WindowsUsed; };
	Z->OnBoards = [this](int32 Id) { HitBoards(Id, BoardBlow(Game.Number)); };
	return Z;
}

/** Puts the zombie somewhere it can walk to you from, 12 to 30 m of walking away and out of sight if there is such a place. */
void AHabersham4DGameMode::PlaceZombie(float Dt)
{
	ZombieWait -= Dt;
	if (ZombieWait > 0.0) { return; }
	const FVector You = HabershamCoords::ToUE(Walker->FeetPosition());
	if (!bZombieLooking)
	{
		const int32 From = ZombiePaths.Nearest(You);
		if (From < 0) { ZombieWait = 0.5; return; }
		ZombiePaths.Begin(From, -1, SpawnFar, 14000);
		bZombieLooking = true;
	}
	if (!ZombiePaths.Step(3.0)) { return; }
	bZombieLooking = false;
	TArray<TPair<int32, double>> Spots;
	ZombiePaths.Found(Spots);
	DropNear(Spots);
	const FVector Eye = HabershamCoords::ToUE(Walker->EyePosition());
	int32 Best = -1;
	double BestRank = 0.0;
	for (int32 K = 0; K < 60 && Spots.Num() > 0; ++K)
	{
		const TPair<int32, double>& S = Spots[FMath::RandHelper(Spots.Num())];
		const FVector At = ZombiePaths.SpotAt(S.Key);
		double Rank = FMath::Min(S.Value / SpawnNear, 1.0);
		if (S.Value >= SpawnNear)
		{
			FHitResult H;
			if (GetWorld()->LineTraceSingleByObjectType(H, Eye, At + FVector(0, 0, 140), FCollisionObjectQueryParams(ECC_WorldStatic))) { Rank += 1.0; }
			if (FVector::DotProduct((At - Eye).GetSafeNormal(), HabershamCoords::DirToUE(Walker->LookVector())) < 0.5) { Rank += 0.5; }
		}
		if (Rank > BestRank) { BestRank = Rank; Best = K; ZombieSpot = At; }
	}
	if (Best < 0 || BestRank < 0.25) { ZombieWait = 2.0; return; }   // shut in: try again when a door opens
	if (!Zombie)
	{
		Zombie = MakeZombie(ZombieSpot, ZombieModel(ZombieTurn));
		if (Zombie) { Zombie->SetWay(FMath::RandRange(0, (int32)AHabershamZombie::Wild), true); }
		if (!Zombie)
		{
			bZombiePlacing = false;
			ShowToast(TEXT("No zombie models are installed: bodycam only"));
			return;
		}
		const FString Next = ZombieModel(++ZombieTurn);
		if (FPackageName::DoesPackageExist(Next)) { NextZombie = UAssetManager::GetStreamableManager().RequestAsyncLoad(FSoftObjectPath(Next + TEXT(".") + FPackageName::GetShortName(Next))); }
	}
	Zombie->SetActorHiddenInGame(false);
	Zombie->PlaceAt(ZombieSpot, FMath::FRandRange(0.0, 360.0));
	bZombiePlacing = false;
	const FVector P = HabershamCoords::FromUE(ZombieSpot);
	UE_LOG(LogHabersham, Log, TEXT("Zombie at (%.1f, %.2f, %.1f), %d squares looked at"), P.X, P.Y, P.Z, ZombiePaths.NumSpots());
}

/** For the shot list: the zombie stands where the shot wants it, facing you. */
void AHabersham4DGameMode::PoseZombie(const TSharedPtr<FJsonObject>& Shot)
{
	bZombiePlacing = false;
	PoseWeapon(Shot);
	PoseRounds(Shot);
	const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
	if (!Shot->TryGetArrayField(TEXT("zombie"), A) || A->Num() < 3) { return; }
	const FVector You = HabershamCoords::ToUE(Walker->FeetPosition());
	const FVector Ahead = Walker->GetActorForwardVector(), Right = Walker->GetActorRightVector();
	const FVector At = You + Ahead * (*A)[0]->AsNumber() * 100.0 + Right * (*A)[1]->AsNumber() * 100.0 + FVector(0, 0, 20.0);
	FActorSpawnParameters SP;
	SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Zombie = GetWorld()->SpawnActor<AHabershamZombie>(AHabershamZombie::StaticClass(), At, FRotator::ZeroRotator, SP);
	if (!Zombie || !Zombie->Dress(ZombieModel(0))) { return; }
	Zombie->PlaceAt(At, (You - At).Rotation().Yaw);
	FString Does = TEXT("run");
	Shot->TryGetStringField(TEXT("zombie_does"), Does);
	if (Does == TEXT("climb") && PoseClimb(Shot)) { return; }
	if (Does != TEXT("live")) { Zombie->Pose(Does, (*A)[2]->AsNumber()); return; }
	Zombie->Paths = &ZombiePaths;       // comes at you while the picture settles
	Zombie->Mood = AHabershamZombie::EMood::Chase;
}

FString AHabersham4DGameMode::ZombieLine() const
{
	if (!Zombie) { return TEXT("no zombie"); }
	return FString::Printf(TEXT("zombie %s, %.1f m away, on foot %d, you have %.0f"), AHabershamZombie::MoodName(Zombie->Mood), FVector::Dist(Zombie->Feet(), HabershamCoords::ToUE(Walker->FeetPosition())) / 100.0, OnFootForZombies() ? 1 : 0, PlayerHealth);
}

void AHabersham4DGameMode::ZombieBlow()
{
	if (DeadFor >= 0.0 || Game.Phase == ERound::Over) { return; }
	if (InRounds() && SinceBlow < 0.6) { return; }      // a crowd cannot finish you in one moment
	PlayerHealth = FMath::Max(0.0f, PlayerHealth - AHabershamZombie::Damage);
	SinceBlow = 0.0;
	ZombieHurt = 1.0f;
	++ZombieBlows;
	if (Bodycam) { Bodycam->Jolt(); }
	if (PlayerHealth <= 0.0f) { DeadFor = 0.0; ++ZombieDeaths; }
}

void AHabersham4DGameMode::TickZombies(float Dt)
{
	TickCartHits(Dt);
	if (!bZombies) { return; }
	const bool bOnFoot = OnFootForZombies();
	if (Bodycam && Bodycam->IsOn() != bOnFoot)
	{
		Bodycam->SetOn(bOnFoot, Post);
		Walker->Flashlight->SetVisibility(bOnFoot);
		bLightDirty = true;
	}
	// It waits while you fly, look through a camera, read the plans or write a note.
	if (Here.bInside != bMoonOut) { bMoonOut = Here.bInside; bLightDirty = true; }      // no moonlight indoors
	// White walls close by throw so much back that a room would look lit.
	InsideK = FMath::FInterpTo(InsideK, Here.bInside ? 0.16f : 1.0f, Dt, 2.5f);
	// At the wheel that light is right behind the windshield, which would glow with it; there the headlight does the work.
	if (NightEyes) { NightEyes->SetIntensity(EyesK * InsideK * (DrivingForZombies() && Cart(Driving)->bDriverView ? 0.2f : 1.0f)); }
	if (Bodycam) { Bodycam->RoomK = InsideK; }
	const bool bGoes = (bOnFoot || DrivingForZombies()) && !bPlansOpen && !bNoteOpen && !Walker->bHold;
	if (Zombie) { Zombie->CustomTimeDilation = bGoes ? 1.0f : 0.0f; }
	if (InRounds())
	{
		TickRounds(Dt, bGoes);
		return;
	}
	if (!bGoes) { return; }

	ZombieHurt = FMath::Max(0.0f, ZombieHurt - Dt * 0.8f);
	SinceBlow += Dt;
	TellZombies({ Zombie.Get() });
	if (DeadFor >= 0.0)
	{
		DeadFor += Dt;
		ZombieFade = FMath::Clamp((float)FMath::Min(DeadFor / 0.6, (DeathSeconds - DeadFor) / 0.8), 0.0f, 1.0f);
		if (DeadFor > 1.0 && PlayerHealth <= 0.0f)      // behind the black screen: it goes away and you get up again
		{
			PlayerHealth = 100.0f;
			if (Zombie && Zombie->IsDead()) { Corpses.Add(Zombie); Zombie->Freeze(); Zombie = nullptr; }
			if (Zombie) { Zombie->SetActorHiddenInGame(true); Zombie->PlaceAt(Zombie->Feet() - FVector(0, 0, 50000.0), 0.0); }
			bZombiePlacing = true;
			bZombieLooking = false;
			ZombieWait = 1.5;
		}
		if (DeadFor >= DeathSeconds) { DeadFor = -1.0; ZombieFade = 0.0f; }
	}
	else { Heal(Dt); }

	if (bZombiePlacing)
	{
		if (Zombie) { Zombie->CustomTimeDilation = 0.0f; }
		PlaceZombie(Dt);
	}
	if (Zombie && !bZombiePlacing) { TickBody(); }
}

/** You get better when nothing has struck you for a while. */
void AHabersham4DGameMode::Heal(float Dt)
{
	if (SinceBlow > HealAfter) { PlayerHealth = FMath::Min(100.0f, PlayerHealth + (float)(HealPerSecond * Dt)); }
}

/** Where you are and how loud, for each of them. */
void AHabersham4DGameMode::TellZombies(const TArray<AHabershamZombie*>& Who)
{
	FZombiePrey P;
	P.bThere = DeadFor < 0.0 && Game.Phase != ERound::Over;
	P.Feet = HabershamCoords::ToUE(Walker->FeetPosition());
	P.Eye = HabershamCoords::ToUE(Walker->EyePosition());
	P.Going = DrivingForZombies() ? Cart(Driving)->GetActorForwardVector() * Cart(Driving)->Speed : Walker->GetVelocity();
	P.Speed = P.Going.Size2D();
	P.Loud = NoiseLeft > 0.0 ? 8000.0 : 0.0;
	P.Spot = PreySpot;
	for (AHabershamZombie* Z : Who) { if (Z) { Z->Prey = P; } }
}

// ---------------------------------------------------------------- test.bat bodycam, zombies

void AHabersham4DGameMode::TestBodycam()
{
	switch (TestStep)
	{
	case 0:
		Check(!bZombies && !Bodycam && !Zombie, TEXT("zombie mode is off at the start and nothing of it is loaded"));
		T = T1;
		EnterFree(false);
		Refresh();
		TestP0 = Walker->Camera->GetRelativeLocation();
		SetZombieMode(true);
		TestStep = 1;
		TestWait = 60;
		break;
	case 1:
		Check(bZombies && !Walker->bFlying && Walker->bActive, TEXT("turning it on from the air puts you on your feet"));
		Check(Walker->GetCharacterMovement()->MovementMode == MOVE_Walking, FString::Printf(TEXT("standing on something, feet at %s"), *Walker->FeetPosition().ToString()));
		Check(Bodycam && Bodycam->IsOn(), TEXT("the bodycam is on"));
		Check(Bodycam && (Bodycam->HasArms() == Bodycam->HasLens()) && (Bodycam->NumShakes() == 4 || Bodycam->NumShakes() == 0), TEXT("the whole kit is there, or none of it"));
		Check(FMath::Abs(Walker->BodycamFov - 87.0) < 1.0, FString::Printf(TEXT("the kit's field of view (%.1f)"), Walker->BodycamFov));
		Check(Walker->Flashlight->IsVisible() && Walker->Flashlight->CastShadows, TEXT("the flashlight is on"));
		TestP0 = Walker->FeetPosition();
		Walker->TurnTo(FMath::RadiansToDegrees(Walker->Yaw) + 90.0, 0.0);
		TestStep = 2;
		TestWait = 1;
		break;
	case 2:
	{
		const double Behind = FMath::Abs(FMath::FindDeltaAngleDegrees(Walker->Camera->GetComponentRotation().Yaw, Walker->GetActorRotation().Yaw));
		Check(Behind > 20.0 && Behind < 90.0, FString::Printf(TEXT("the camera trails a quick turn (%.0f degrees behind)"), Behind));
		TestStep = 3;
		TestWait = 60;
		break;
	}
	case 3:
	{
		const double Behind = FMath::Abs(FMath::FindDeltaAngleDegrees(Walker->Camera->GetComponentRotation().Yaw, Walker->GetActorRotation().Yaw));
		Check(Behind < 1.0, FString::Printf(TEXT("and catches up (%.2f degrees)"), Behind));
		TestTap(EKeys::F);
		TestStep = 4;
		TestWait = 4;
		break;
	}
	case 4:
		Check(!Walker->Flashlight->IsVisible(), TEXT("F switches the flashlight off"));
		TestTap(EKeys::V);
		TestStep = 5;
		TestWait = 4;
		break;
	case 5:
		Check(Walker->bFlying && !Bodycam->IsOn() && FMath::Abs(Walker->VerticalFov() - 72.0) < 0.01, TEXT("flying: the plain view"));
		TestTap(EKeys::V);
		TestStep = 6;
		TestWait = 10;
		break;
	case 6:
		Check(Bodycam->IsOn(), TEXT("back on foot: the bodycam again"));
		SetZombieMode(false);
		TestStep = 7;
		TestWait = 4;
		break;
	default:
	{
		const USpotLightComponent* Plain = GetDefault<AHabershamWalkPawn>()->Flashlight;
		const USpotLightComponent* F = Walker->Flashlight;
		Check(!Bodycam->IsOn() && !Zombie && Walker->Camera->GetRelativeLocation().Equals(FVector(0, 0, Walker->EyeAboveCenter()), 0.1) && FMath::Abs(Walker->VerticalFov() - 72.0) < 0.01, TEXT("off: the camera is back on the head"));
		Check(F->OuterConeAngle == Plain->OuterConeAngle && F->AttenuationRadius == Plain->AttenuationRadius && !F->CastShadows && !F->IsVisible() && !F->LightFunctionMaterial, TEXT("off: the plain flashlight is back"));
		Check(Post->Settings.WeightedBlendables.Array.Num() == 0 && !Post->Settings.bOverride_VignetteIntensity, TEXT("off: the lens is gone"));
		EndTest(TestFailures == 0);
		break;
	}
	}
}

void AHabersham4DGameMode::TestZombies()
{
	// The zombie is put in one place and you in another, and it has to get to you and strike: across the site, up the stairs
	// of a finished building, up a framed one, and through a closed door. Without the packs only that nothing breaks is checked.
	struct FCase { const TCHAR* Name; bool bFramed; bool bUpstairs; bool bDoor; };
	static const FCase Cases[] = { { TEXT("across the site"), false, false, false }, { TEXT("up the stairs, finished"), false, true, false },
		{ TEXT("up the stairs, framed"), true, true, false }, { TEXT("through closed doors"), false, false, true } };
	// zombiedoors runs the last two, so the two halves can run side by side.
	static const int32 First = TestName == TEXT("zombies") ? 0 : 2, Last = First + 2;
	static int32 Case = First, Waited = 0, HitsBefore = 0, DoorsShut = 0;
	static double Worst = 0.0, Total = 0.0, Seconds = 0.0, Farthest = 0.0;
	static bool bMovedOn = false;
	auto Str = [](const TSharedPtr<FJsonObject>& O, const TCHAR* K) { FString S; O->TryGetStringField(K, S); return S; };
	auto Spawn = [](const TSharedPtr<FJsonObject>& O) { const TArray<TSharedPtr<FJsonValue>>& A = O->GetArrayField(TEXT("spawn_m")); return FVector(A[0]->AsNumber(), A[1]->AsNumber(), A[2]->AsNumber()); };
	switch (TestStep)
	{
	case 0:
		T = T1;
		EnterWalk(0, false);
		SetZombieMode(true);
		TestStep = 1;
		Waited = 0;
		break;
	case 1:   // it turns up by itself
		if (!Zombie && ++Waited < 1500 && bZombiePlacing) { return; }
		if (!Zombie && !bZombiePlacing)
		{
			UE_LOG(LogHabersham, Display, TEXT("  no zombie models here: only the mode itself is checked"));
			SetZombieMode(false);
			EndTest(TestFailures == 0);
			return;
		}
		Check(Zombie != nullptr, FString::Printf(TEXT("a zombie turns up (%d frames)"), Waited));
		if (!Zombie) { EndTest(false); return; }
		Check(FVector::Dist(Zombie->Feet(), HabershamCoords::ToUE(Walker->FeetPosition())) > 300.0, FString::Printf(TEXT("not on top of you (%.1f m away)"), FVector::Dist(Zombie->Feet(), HabershamCoords::ToUE(Walker->FeetPosition())) / 100.0));
		TestStep = 2;
		break;
	case 2:   // set the next chase up
	{
		if (Case >= Last) { TestStep = 5; return; }
		const FCase& C = Cases[Case];
		SetAllDoors(true);
		// The apartment you are in: on an upper floor for the stairs; the zombie starts outside its building.
		int32 Unit = 0;
		for (int32 I = 0; I < Apartments.Num(); ++I)
		{
			const FString L = Str(Apartments[I], TEXT("level"));
			if (C.bUpstairs ? L == TEXT("L2") : L == TEXT("L1")) { Unit = I; break; }
		}
		T = T1;
		if (C.bFramed)   // the last day the flight is up and the apartment has no topping yet
		{
			for (double D = T0; D < T1; D += 7.0 * FScheduleStore::Day)
			{
				T = D;
				Refresh();
				BuildCollision();
				const FVector S = HabershamCoords::ToUE(Spawn(Apartments[Unit]));
				const int32 Up = ZombiePaths.Nearest(S);
				if (Up < 0) { continue; }
				ZombiePaths.Begin(Up, -1, 6000.0, 60000);
				ZombiePaths.Step(1e6);
				TArray<TPair<int32, double>> F;
				ZombiePaths.Found(F);
				double Low = 1e9;
				for (const auto& P : F) { Low = FMath::Min(Low, ZombiePaths.SpotAt(P.Key).Z); }
				if (Low < S.Z - 200.0) { break; }
			}
			UE_LOG(LogHabersham, Display, TEXT("  framed: %s"), *FScheduleStore::DateText(T));
		}
		Refresh();
		EnterWalk(Unit, false);
		// Somewhere it can come from: about 25 m of walking away, on the ground when you are upstairs.
		const FVector You = HabershamCoords::ToUE(Walker->FeetPosition());
		ZombiePaths.Begin(ZombiePaths.Nearest(You), -1, C.bUpstairs ? 6000.0 : 3000.0, 60000);
		ZombiePaths.Step(1e6);
		TArray<TPair<int32, double>> F;
		ZombiePaths.Found(F);
		int32 From = -1;
		for (const auto& P : F)
		{
			if (C.bUpstairs && ZombiePaths.SpotAt(P.Key).Z > You.Z - 200.0) { continue; }
			if (P.Value < 1200.0) { continue; }
			if (From < 0 || FMath::Abs(P.Value - 2500.0) < FMath::Abs(ZombiePaths.CostTo(From) - 2500.0)) { From = P.Key; }
		}
		Check(From >= 0, FString::Printf(TEXT("%s: a place to come from (%d squares)"), C.Name, F.Num()));
		if (From < 0) { ++Case; return; }
		Farthest = ZombiePaths.CostTo(From) / 100.0;
		DoorsShut = 0;
		if (C.bDoor)
		{
			SetAllDoors(false);
			for (FDoor& D : Doors) { D.Open = 0.0; PoseDoor(D); }
			Reg->Flush();
			bDoorCollisionDirty = true;
			DoorsShut = Doors.Num();
			ZombiePaths.SetHatches({});   // the windows would be the shorter way in: test.bat windows is about those
		}
		const FVector At = ZombiePaths.SpotAt(From);
		ZombiePaths.Reset();       // the search of a real chase starts with nothing known
		Zombie->PlaceAt(At, 0.0);
		Zombie->Mood = AHabershamZombie::EMood::Chase;
		Zombie->Unstuck = 0;
		PlayerHealth = 100.0f;
		HitsBefore = ZombieBlows;
		Waited = 0;
		Worst = Total = 0.0;
		ZombiePaths.LastMs = 0.0;
		TestStep = 3;
		break;
	}
	case 3:   // the chase
	{
		++Waited;
		const double Ms = ZombiePaths.LastMs;
		ZombiePaths.LastMs = 0.0;
		Worst = FMath::Max(Worst, Ms);
		Total += Ms;
		if (Zombie->Mood == AHabershamZombie::EMood::Idle || Zombie->Mood == AHabershamZombie::EMood::Wander) { Zombie->Mood = AHabershamZombie::EMood::Chase; }   // the test is about the way
		if (Waited % 120 == 0)
		{
			const FVector P = HabershamCoords::FromUE(Zombie->Feet());
			UE_LOG(LogHabersham, Display, TEXT("    %4.1f s: %s at (%.1f, %.2f, %.1f)%s"), Waited / 60.0, AHabershamZombie::MoodName(Zombie->Mood), P.X, P.Y, P.Z, Zombie->HasWay() ? TEXT("") : TEXT(", no way"));
		}
		const bool bGot = ZombieBlows > HitsBefore;
		if (!bGot && Waited < 60 * 60) { return; }
		const FVector You = Walker->FeetPosition(), It = HabershamCoords::FromUE(Zombie->Feet());
		Check(bGot, FString::Printf(TEXT("%s: %.0f m of walking, struck you after %.1f s (it is at %.1f %.2f %.1f, you at %.1f %.2f %.1f; freed itself %d times)"), Cases[Case].Name, Farthest, Waited / 60.0,
			It.X, It.Y, It.Z, You.X, You.Y, You.Z, Zombie->Unstuck));
		if (Cases[Case].bDoor)
		{
			int32 Broken = 0;
			for (const FDoor& D : Doors) { Broken += D.Target > 0.5 ? 1 : 0; }
			Check(Broken > 0 && Broken < 6, FString::Printf(TEXT("it broke %d of %d closed doors"), Broken, DoorsShut));
			FindWindows();
		}
		UE_LOG(LogHabersham, Display, TEXT("    path finding: %.2f ms a frame, worst %.1f"), Total / Waited, Worst);
		++Case;
		TestStep = 2;
		break;
	}
	case 5:   // it keeps striking until you are down, then you get up and it is elsewhere
		HitsBefore = ZombieDeaths;
		SetAllDoors(true);
		Zombie->Mood = AHabershamZombie::EMood::Chase;
		Waited = 0;
		TestStep = 6;
		break;
	case 6:
		if (ZombieDeaths == HitsBefore && ++Waited < 60 * 40) { return; }
		Check(ZombieDeaths > HitsBefore, FString::Printf(TEXT("four blows and you are down (%.1f s)"), Waited / 60.0));
		TestStep = 7;
		Waited = 0;
		break;
	case 7:
		if ((bZombiePlacing || DeadFor >= 0.0) && ++Waited < 60 * 30) { return; }
		Check(!bZombiePlacing && DeadFor < 0.0 && PlayerHealth > 99.0f, TEXT("you get up again"));
		Check(FVector::Dist(Zombie->Feet(), HabershamCoords::ToUE(Walker->FeetPosition())) > 300.0, FString::Printf(TEXT("and it is %.0f m away"), FVector::Dist(Zombie->Feet(), HabershamCoords::ToUE(Walker->FeetPosition())) / 100.0));
		SetZombieMode(false);
		Check(!Zombie && !bZombies, TEXT("off: the zombie is gone"));
		EndTest(TestFailures == 0);
		break;
	default:
		break;
	}
}
