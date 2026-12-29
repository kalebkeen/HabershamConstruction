// The game in zombie mode: Start (the button in the panel, or Enter on foot) stops the schedule, turns to night and sends rounds of
// zombies: 10 in the first, 100 from the 30th, one after another from all sides and never more than 24 at a time, with a 30 second
// break between the rounds to look for guns and ammo. When they get you it shows how far you came and your best. It is night as long as zombie mode is on; turning that off puts the time of day,
// the lights and the panels back as they were.
// All of them follow one map of the ways to you (FZombiePaths::FField), worked out again and again a little each frame.
#include "Game/Habersham4DGameMode.h"
#include "Habersham4D.h"
#include "Data/HabershamCoords.h"
#include "Pawns/Bodycam.h"
#include "Pawns/WalkPawn.h"
#include "Pawns/Weapons.h"
#include "Pawns/ZombiePawn.h"
#include "View/ElementsActor.h"
#include "View/SequenceAnim.h"
#include "Components/AudioComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "InputCoreTypes.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/PackageName.h"
#include "RHI.h"
#include "RenderCore.h"
#include "Sound/SoundWave.h"

namespace
{
	constexpr double BreakSeconds = 30.0;
	constexpr double FirstSeconds = 6.0;        // before the first round
	constexpr double NightHour = 22.75;
	constexpr double WideField = 3200.0;        // walking distance, cm: they come from up to this far
	constexpr double SpawnFrom = 1000.0;
	constexpr double LostFor = 5.0;             // without a way to you: it comes from somewhere else instead
	constexpr double Elbow = 105.0;             // they keep this far apart
	const TCHAR* Section = TEXT("Habersham4D");

	/** How fast one of a round comes. You walk at 150 and run at 340. */
	float SpeedIn(const AHabershamZombie* Z, int32 Number)
	{
		const float More = Number - 1;
		if (Z->Runs()) { return FMath::Min(FMath::FRandRange(210.0f, 270.0f) + 8.0f * More, FMath::FRandRange(305.0f, 330.0f)); }
		return (float)Z->WalksAt() * (Z->MovesAs() == AHabershamZombie::Crawler ? FMath::Min(1.8f, 1.0f + 0.05f * More) : FMath::Min(1.4f, 1.0f + 0.03f * More));
	}
}

/** Black Ops' numbers for one player, but 10 to begin with, never fewer than the round before and 100 at the most. */
int32 AHabersham4DGameMode::ZombiesIn(int32 Number)
{
	static const int32 First[] = { 10, 12, 14, 18, 24, 27, 28, 28, 29 };
	if (Number <= 9) { return First[FMath::Max(Number, 1) - 1]; }
	return FMath::Min(100, FMath::RoundToInt32(24.0 + 0.09 * Number * Number));
}

float AHabersham4DGameMode::HealthIn(int32 Number)
{
	return Number <= 10 ? 100.0f + 14.0f * FMath::Max(0, Number - 1) : FMath::Min(500.0f, 226.0f * FMath::Pow(1.04f, (float)(Number - 10)));
}

double AHabersham4DGameMode::SpawnEvery(int32 Number) { return FMath::Max(0.3, 2.0 * FMath::Pow(0.93, (double)FMath::Max(0, Number - 1))); }
float AHabersham4DGameMode::RunShare(int32 Number) { return FMath::Clamp(0.1f * (Number - 1), 0.0f, 0.92f); }
float AHabersham4DGameMode::CrawlShare(int32 Number) { return Number < 3 ? 0.0f : FMath::Min(0.18f, 0.05f + 0.008f * (Number - 3)); }
float AHabersham4DGameMode::DropShare(int32 Number) { return FMath::Clamp(0.10f - 0.002f * (Number - 5), 0.05f, 0.10f); }

/** The next way to move: all of them come up before one does again. */
void AHabersham4DGameMode::GiveWay(AHabershamZombie* Z)
{
	if (FMath::FRand() < CrawlShare(Game.Number)) { Z->SetWay(AHabershamZombie::Crawler, false); return; }
	if (WaysToCome.Num() == 0)
	{
		for (int32 K = 0; K < AHabershamZombie::Crawler; ++K) { WaysToCome.Insert(K, FMath::RandHelper(WaysToCome.Num() + 1)); }
		if (WaysToCome.Last() == LastWay) { WaysToCome.Swap(0, WaysToCome.Num() - 1); }
	}
	LastWay = WaysToCome.Pop();
	Z->SetWay(LastWay, FMath::FRand() < RunShare(Game.Number) * (LastWay == AHabershamZombie::Wild ? 2.0f : 1.0f));
}

void AHabersham4DGameMode::SayGame(const TCHAR* Sound, float Volume)
{
	TObjectPtr<USoundBase>& S = GameSounds.FindOrAdd(Sound);
	const FString Path = FString(TEXT("/Game/Habersham4D/Sounds/")) + Sound;
	if (!S && FPackageName::DoesPackageExist(Path)) { S = LoadObject<USoundBase>(nullptr, *(Path + TEXT(".") + Sound)); }
	if (S) { UGameplayStatics::PlaySound2D(this, S, Volume); }
}

int32 AHabersham4DGameMode::ZombiesLeft() const
{
	int32 N = Game.ToCome;
	for (const AHabershamZombie* Z : Crowd) { N += Z && !Z->IsDead() ? 1 : 0; }
	return N;
}

void AHabersham4DGameMode::KeepBefore()
{
	if (BeforeGame.bKept) { return; }
	BeforeGame = { T, Hour, bSunClock, bEvening, bPlaying, bLightsOn, bLeftPanel, bRightPanel, true };
}

void AHabersham4DGameMode::PutBack()
{
	if (!BeforeGame.bKept) { return; }
	BeforeGame.bKept = false;
	Hour = BeforeGame.Hour;
	bSunClock = BeforeGame.bSunClock;
	bEvening = BeforeGame.bEvening;
	bPlaying = BeforeGame.bPlaying;
	bLightsOn = BeforeGame.bLights;
	bLightsDirty = true;
	bLightDirty = true;
}

/** Night, with the power out: darker, and it leaves the graphics card time for the crowd. */
void AHabersham4DGameMode::MakeNight()
{
	Hour = NightHour;
	bSunClock = true;
	bEvening = false;
	bLightsOn = false;
	bLightDirty = bLightsDirty = true;
	SayGame(TEXT("SW_Night"), 0.0f);      // loads it
	if (USoundWave* W = Cast<USoundWave>(GameSounds.FindRef(TEXT("SW_Night"))))
	{
		W->bLooping = true;
		if (NightSound) { NightSound->Stop(); }
		NightSound = UGameplayStatics::SpawnSound2D(this, W, 0.4f);
	}
}

void AHabersham4DGameMode::StartRounds()
{
	if (!bReady || (InRounds() && Game.Phase != ERound::Over)) { return; }
	const bool bAgain = InRounds();
	MendBuildings();
	SetZombieMode(true);
	if (!bZombies) { return; }
	Game = FRounds();
	HoldPawns();
	StandForZombies();
	SetPlaying(false);
	if (!bAgain) { BeforeGame.bLeft = bLeftPanel; BeforeGame.bRight = bRightPanel; }
	bLeftPanel = bRightPanel = false;

	if (Zombie) { Zombie->Destroy(); Zombie = nullptr; }
	bZombiePlacing = bZombieLooking = false;
	ClearCrowd();
	PlayerHealth = 100.0f;
	ZombieHurt = ZombieFade = 0.0f;
	DeadFor = -1.0;
	SinceBlow = 100.0;
	SetupWeapons();                       // a knife and an axe, and everything lies somewhere else
	Walker->Flashlight->SetVisibility(true);
	if (!IsTesting() && BestGame.Number == 0)
	{
		GConfig->GetInt(Section, TEXT("BestRound"), BestGame.Number, GGameUserSettingsIni);
		GConfig->GetInt(Section, TEXT("BestKills"), BestGame.Kills, GGameUserSettingsIni);
		GConfig->GetDouble(Section, TEXT("BestSeconds"), BestGame.Seconds, GGameUserSettingsIni);
	}
	if (!CrowdModels)
	{
		TArray<FSoftObjectPath> All;
		for (int32 K = 0; K < 12; ++K)
		{
			const FString M = ZombieModel(K);
			if (FPackageName::DoesPackageExist(M)) { All.AddUnique(FSoftObjectPath(M + TEXT(".") + FPackageName::GetShortName(M))); }
		}
		if (All.Num() > 0) { CrowdModels = UAssetManager::GetStreamableManager().RequestAsyncLoad(All); }
	}
	Game.Phase = ERound::Break;
	Game.Number = 1;
	Game.Left = FirstSeconds;
	bRestock = true;
	FieldWait = SpotWait = 0.0;
	ToastText.Empty();
	UE_LOG(LogHabersham, Log, TEXT("Rounds started"));
}

void AHabersham4DGameMode::StopRounds()
{
	if (!InRounds()) { return; }
	Game = FRounds();
	HoldPawns();
	ClearCrowd();
	for (AHabershamZombie* Z : Corpses) { if (Z) { Z->Destroy(); } }
	Corpses.Empty();
	CrowdModels.Reset();
	PlayerHealth = 100.0f;
	ZombieHurt = ZombieFade = 0.0f;
	DeadFor = -1.0;
	bLeftPanel = BeforeGame.bLeft;
	bRightPanel = BeforeGame.bRight;
	bZombiePlacing = true;                // walking about again: one of them turns up
	bZombieLooking = false;
	ZombieWait = 5.0;
}

void AHabersham4DGameMode::ClearCrowd()
{
	for (AHabershamZombie* Z : Crowd) { if (Z) { Z->Destroy(); } }
	Crowd.Empty();
	CrowdField = FZombiePaths::FField();
	SpawnSpots.Empty();
	bFieldAsked = false;
	PreySpot = -1;
}

/** They got you. */
void AHabersham4DGameMode::RoundsOver()
{
	Game.Phase = ERound::Over;
	Game.Lasted = Game.Number;
	Game.Shown = 0.0;
	DeadFor = -1.0;
	Game.bBest = Game.Lasted > BestGame.Number || (Game.Lasted == BestGame.Number && (ZombieKills > BestGame.Kills || (ZombieKills == BestGame.Kills && Game.Seconds > BestGame.Seconds)));
	if (Game.bBest)
	{
		BestGame = { Game.Lasted, ZombieKills, Game.Seconds };
		if (!IsTesting())      // a test must not change your best
		{
			GConfig->SetInt(Section, TEXT("BestRound"), BestGame.Number, GGameUserSettingsIni);
			GConfig->SetInt(Section, TEXT("BestKills"), BestGame.Kills, GGameUserSettingsIni);
			GConfig->SetDouble(Section, TEXT("BestSeconds"), BestGame.Seconds, GGameUserSettingsIni);
			GConfig->Flush(false, GGameUserSettingsIni);
		}
	}
	HoldPawns();
	SayGame(TEXT("SW_GameOver"), 0.9f);
	UE_LOG(LogHabersham, Log, TEXT("Game over: round %d, %d down, %.0f s"), Game.Lasted, ZombieKills, Game.Seconds);
}

/** The map of the ways to you: wide while more are to come or one is lost, else only as far as the farthest of them. */
void AHabersham4DGameMode::TickField(float Dt)
{
	SpotWait -= Dt;
	if (SpotWait <= 0.0)
	{
		SpotWait = 0.12;
		PreySpot = ZombiePaths.Nearest(HabershamCoords::ToUE(Walker->FeetPosition()));
	}
	FieldWait -= Dt;
	if (bFieldAsked && !ZombiePaths.IsSearching() && !ZombiePaths.Reached()) { bFieldAsked = ZombiePaths.NumSpots() > 0; }   // the date changed under it
	if (!bFieldAsked)
	{
		if (FieldWait > 0.0 || PreySpot < 0) { return; }
		bFieldWide = Game.ToCome > 0 || bRestock || Game.Phase == ERound::Break;
		double Far = 1500.0;
		for (const AHabershamZombie* Z : Crowd)
		{
			if (!Z || Z->IsDead()) { continue; }
			bFieldWide |= Z->Lost > 1.0;
			Far = FMath::Max(Far, FVector::Dist2D(Z->Feet(), HabershamCoords::ToUE(Walker->FeetPosition())) * 1.6 + 600.0);
		}
		ZombiePaths.Begin(PreySpot, -1, bFieldWide ? WideField : FMath::Min(Far, WideField), 60000, true);
		bFieldAsked = true;
	}
	if (!ZombiePaths.Step(CrowdField.Goal < 0 ? 6.0 : Game.Phase == ERound::Break ? 2.5 : 1.5)) { return; }
	bFieldAsked = false;
	FieldWait = Game.Phase == ERound::Break ? 1.0 : 0.25;
	ZombiePaths.Keep(CrowdField);
	if (!bFieldWide) { return; }
	SpawnSpots.Reset();
	// Boarded up on all sides: not from inside with you, but from beyond the planks.
	double Reaches = 0.0;
	bool bBeyond = false;
	for (int32 I = 0; I < CrowdField.Walk.Num() && (Boards.Num() > 0 || bFurnitureMoved); ++I)
	{
		if (ZombiePaths.BlockAt(I) >= 0) { continue; }
		if (CrowdField.Cost[I] > CrowdField.Walk[I] + 1.0f) { bBeyond |= CrowdField.Walk[I] >= SpawnFrom; }
		else { Reaches = FMath::Max(Reaches, (double)CrowdField.Walk[I]); }
	}
	const bool bShutIn = bBeyond && Reaches < 0.9 * WideField;
	for (int32 I = 0; I < CrowdField.Walk.Num(); ++I) { if (CrowdField.Walk[I] >= SpawnFrom && ZombiePaths.BlockAt(I) < 0 && (!bShutIn || CrowdField.Cost[I] > CrowdField.Walk[I] + 1.0f)) { SpawnSpots.Add(I); } }
	if (bRestock) { bRestock = false; Restock(); }
}

/** For the break: a few things on the ground round you, and some of what you took lies there again as something else. */
void AHabersham4DGameMode::Restock()
{
	TArray<TPair<int32, double>> Spots;
	ZombiePaths.Found(Spots);
	Spots.RemoveAll([this](const TPair<int32, double>& S) { return ZombiePaths.BlockAt(S.Key) >= 0; });
	const int32 Had = Pickups.Num();
	TArray<FVector> Again;
	for (const FPickup& P : Pickups) { if (P.bTaken && FMath::FRand() < 0.5f) { Again.Add(P.At); } }
	Pickups.RemoveAll([](const FPickup& P) { return P.bTaken; });
	PickupAimed = -1;
	const int32 Kept = Pickups.Num();
	DropNear(Spots, Game.Number == 1 ? 2 : 5);
	for (const FVector& At : Again) { DropSomething(At); }
	UE_LOG(LogHabersham, Log, TEXT("Restocked: %d things, %d of them new (%d before)"), Pickups.Num(), Pickups.Num() - Kept, Had);
}

/** One more of the round, from another side than the last ones, where you do not see it: behind something, in the dark or behind you. */
bool AHabersham4DGameMode::SendOne()
{
	if (SpawnSpots.Num() == 0 || !ZombiePaths.IsCurrent(CrowdField) || (CrowdModels && !CrowdModels->HasLoadCompleted())) { return false; }
	const FVector Eye = HabershamCoords::ToUE(Walker->EyePosition()), Ahead = HabershamCoords::DirToUE(Walker->LookVector());
	FVector At = FVector::ZeroVector;
	double BestRank = -1.0;
	for (int32 K = 0; K < 24; ++K)
	{
		const int32 Spot = SpawnSpots[FMath::RandHelper(SpawnSpots.Num())];
		const FVector P = ZombiePaths.SpotAt(Spot);
		// Not too far to walk, and all round you.
		double Rank = FMath::FRand() * 0.5 - 0.9 * CrowdField.Walk[Spot] / WideField + 1.0;
		const double From = (P - Eye).Rotation().Yaw;
		Rank += 0.8 * FMath::Min(FMath::Abs(FMath::FindDeltaAngleDegrees(From, LastSide[0])), 120.0) / 120.0 + 0.5 * FMath::Min(FMath::Abs(FMath::FindDeltaAngleDegrees(From, LastSide[1])), 90.0) / 90.0;
		FHitResult H;
		if (FVector::Dist(P, Eye) > UHabershamBodycam::TorchReach + 100.0 || GetWorld()->LineTraceSingleByObjectType(H, Eye, P + FVector(0, 0, 140), FCollisionObjectQueryParams(ECC_WorldStatic))) { Rank += 2.0; }
		else if (FVector::DotProduct((P - Eye).GetSafeNormal(), Ahead) < 0.4 && FVector::Dist(P, Eye) > EyesReach) { Rank += 1.5; }
		for (const AHabershamZombie* Z : Crowd) { if (Z && FVector::DistSquared(Z->Feet(), P) < FMath::Square(200.0)) { Rank -= 2.0; } }
		if (Rank > BestRank) { BestRank = Rank; At = P; }
	}
	if (BestRank < 0.0) { return false; }
	// One that lost its way comes from there; otherwise a new one.
	AHabershamZombie* Z = nullptr;
	for (AHabershamZombie* L : Crowd) { if (L && !L->IsDead() && L->Lost > LostFor) { Z = L; break; } }
	const bool bNew = Z == nullptr;
	if (bNew)
	{
		Z = MakeZombie(At, ZombieModel(ZombieTurn++));
		if (!Z)
		{
			ShowToast(TEXT("No zombie models are installed: bodycam only"));
			StopRounds();
			bZombiePlacing = false;
			return false;
		}
		for (AHabershamZombie* O : Crowd)
		{
			if (!O) { continue; }
			Z->GetCapsuleComponent()->IgnoreActorWhenMoving(O, true);     // they squeeze past each other, held apart only softly
			O->GetCapsuleComponent()->IgnoreActorWhenMoving(Z, true);
		}
		Crowd.Add(Z);
		--Game.ToCome;
		GiveWay(Z);
		// One of every two likes windows, in either order: by chance alone there are rounds with hardly any.
		bWindowNext = bWindowDealt ? !bWindowNext : FMath::RandBool();
		bWindowDealt = !bWindowDealt;
		Z->LikeWindows(bWindowNext);
	}
	const float Had = Z->Health;
	Z->PlaceAt(At, (Eye - At).Rotation().Yaw);
	Z->Join(&CrowdField, bNew ? SpeedIn(Z, Game.Number) : (float)Z->RunsAt(), bNew ? HealthIn(Game.Number) : Had);
	LastSide[1] = LastSide[0];
	LastSide[0] = (At - Eye).Rotation().Yaw;
	return true;
}

void AHabersham4DGameMode::TickRounds(float Dt, bool bGoes)
{
	const bool bOver = Game.Phase == ERound::Over;
	for (AHabershamZombie* Z : Crowd) { if (Z) { Z->CustomTimeDilation = bGoes || bOver ? 1.0f : 0.0f; } }
	if (bOver)
	{
		Game.Shown += Dt;
		ZombieHurt = FMath::Max(0.0f, ZombieHurt - Dt * 0.5f);
		ZombieFade = 0.86f * FMath::SmoothStep(0.0f, 1.0f, (float)(Game.Shown / 1.2));
		TellZombies(AllZombies());
		return;
	}
	if (!bGoes) { return; }
	if (DeadFor >= 0.0) { RoundsOver(); return; }
	ZombieHurt = FMath::Max(0.0f, ZombieHurt - Dt * 0.8f);
	SinceBlow += Dt;
	Game.Seconds += Dt;
	Game.Shown += Dt;
	Heal(Dt);
	HeartWait -= Dt;
	if (PlayerHealth < 45.0f && HeartWait <= 0.0) { HeartWait = PlayerHealth < 30.0f ? 0.75 : 1.0; SayGame(TEXT("SW_Heart"), 0.8f); }
	TickField(Dt);
	TellZombies(AllZombies());

	if (Game.Phase == ERound::Break)
	{
		Game.Left -= Dt;
		if (Game.Left <= 0.0)
		{
			Game.Phase = ERound::Fight;
			Game.ToCome = ZombiesIn(Game.Number);
			Game.Shown = 0.0;
			SpawnWait = 0.0;
			SayGame(TEXT("SW_Round"), 0.9f);
			UE_LOG(LogHabersham, Log, TEXT("Round %d: %d zombies"), Game.Number, Game.ToCome);
		}
	}
	// Those that fell.
	for (int32 I = Crowd.Num() - 1; I >= 0; --I) { if (!Crowd[I] || LayDown(Crowd[I])) { Crowd.RemoveAt(I); } }
	const TArray<AHabershamZombie*> Alive = AllZombies();
	// Room between them.
	bool bLost = false;
	for (AHabershamZombie* Z : Alive)
	{
		FVector Off = FVector::ZeroVector;
		for (const AHabershamZombie* O : Alive)
		{
			const FVector D = Z->GetActorLocation() - O->GetActorLocation();
			if (O == Z || FMath::Abs(D.Z) > 120.0) { continue; }
			const double L = D.Size2D();
			if (L >= Elbow) { continue; }
			// Two in one spot part ways by who came first.
			Off += (L > 1.0 ? D.GetSafeNormal2D() : FRotator(0.0, (double)(Z->GetUniqueID() % 360), 0.0).Vector()) * (1.0 - L / Elbow);
		}
		Z->Apart = Off.GetClampedToMaxSize(1.0);
		bLost |= Z->Lost > LostFor;
	}
	GiveSides(Alive);
	if (Game.Phase != ERound::Fight) { return; }
	SpawnWait -= Dt;
	if (SpawnWait <= 0.0 && (bLost || (Game.ToCome > 0 && Alive.Num() < MaxAlive)))
	{
		SpawnWait = SendOne() ? SpawnEvery(Game.Number) : 0.15;
		if (Game.Phase != ERound::Fight) { return; }
	}
	if (ZombiesLeft() == 0)
	{
		Game.Phase = ERound::Break;
		++Game.Number;
		Game.Left = BreakSeconds;
		bRestock = true;
		MoreCharges(2);
		SayGame(TEXT("SW_Break"), 0.8f);
	}
}

/** For the shot list: "crowd": how many come at you ahead; "round": the number shown; "left": seconds of a break; "over": the last screen. */
void AHabersham4DGameMode::PoseRounds(const TSharedPtr<FJsonObject>& Shot)
{
	int32 N = 0;
	double Left = 0.0;
	bool bOver = false;
	if (Shot->HasField(TEXT("crowd")) || Shot->HasField(TEXT("ways"))) { ClearCrowd(); }
	if (Shot->TryGetNumberField(TEXT("crowd"), N))
	{
		const FVector You = HabershamCoords::ToUE(Walker->FeetPosition()), Ahead = Walker->GetActorForwardVector(), Right = Walker->GetActorRightVector();
		FRandomStream R(11);
		TArray<FVector> Taken;
		for (int32 K = 0; K < N; ++K)
		{
			FVector At = You;
			for (int32 Try = 0; Try < 40; ++Try)
			{
				const double Far = R.FRandRange(230.0, 300.0 + 45.0 * N);
				At = You + Ahead * Far + Right * R.FRandRange(-0.6, 0.6) * Far;
				if (!Taken.ContainsByPredicate([&](const FVector& O) { return FVector::Dist2D(O, At) < 95.0; })) { break; }
			}
			const int32 Spot = ZombiePaths.Nearest(At);
			if (Spot < 0) { continue; }
			Taken.Add(At);
			AHabershamZombie* Z = MakeZombie(At, ZombieModel(K));
			if (!Z) { return; }
			Z->PlaceAt(FVector(At.X, At.Y, ZombiePaths.SpotAt(Spot).Z), (You - At).Rotation().Yaw + R.FRandRange(-14.0, 14.0));
			Z->SetWay(K % AHabershamZombie::NumWays, K % 3 == 0);
			Z->Pose(K % 7 == 0 ? TEXT("attack") : TEXT("way"), K % 7 == 0 ? 0.6 : R.FRandRange(0.1, 1.1));
			Crowd.Add(Z);
		}
	}
	bool bTorch = true;
	if (Shot->TryGetBoolField(TEXT("torch"), bTorch)) { Walker->Flashlight->SetVisibility(bTorch); }
	double Lit = 0.0;
	if (Shot->TryGetNumberField(TEXT("eyes"), Lit)) { EyesK = Lit; bLightDirty = true; }
	if (Bodycam && Shot->TryGetNumberField(TEXT("throw"), Lit)) { Bodycam->ThrowK = Lit; }
	// "ways": all ten side by side, this many seconds into their walk; "ways_run": running.
	double Into = 0.0;
	const TArray<TSharedPtr<FJsonValue>>* Line = nullptr;      // with it, a name for AHabershamZombie::Pose for each instead
	Shot->TryGetArrayField(TEXT("line"), Line);
	if (Shot->TryGetNumberField(TEXT("ways"), Into))
	{
		const FVector You = HabershamCoords::ToUE(Walker->FeetPosition()), Ahead = Walker->GetActorForwardVector(), Right = Walker->GetActorRightVector();
		for (int32 K = 0; K < AHabershamZombie::NumWays; ++K)
		{
			const FVector At = You + Ahead * 620.0 + Right * (K - 4.5) * 125.0;
			const int32 Spot = ZombiePaths.Nearest(At);
			AHabershamZombie* Z = Spot >= 0 ? MakeZombie(At, ZombieModel(K)) : nullptr;
			if (!Z) { continue; }
			FMath::RandInit(100 + K);
			Z->PlaceAt(FVector(At.X, At.Y, ZombiePaths.SpotAt(Spot).Z), (-Ahead).Rotation().Yaw + 25.0);
			Z->SetWay(K, Shot->HasField(TEXT("ways_run")));
			Z->Pose(Line && Line->IsValidIndex(K) ? (*Line)[K]->AsString() : TEXT("way"), Into);
			Crowd.Add(Z);
		}
	}
	if (!Shot->TryGetNumberField(TEXT("round"), Game.Number)) { return; }
	BeforeGame.bLeft = bLeftPanel;
	Game.Phase = ERound::Fight;
	Game.Shown = 10.0;
	Game.ToCome = FMath::Max(0, ZombiesIn(Game.Number) - N - 5);
	ZombieKills = ZombiesIn(Game.Number) / 2 + 20;
	if (Shot->TryGetNumberField(TEXT("left"), Left)) { Game.Phase = ERound::Break; Game.Left = Left; Game.Shown = 30.0; }
	Shot->TryGetBoolField(TEXT("over"), bOver);
	if (bOver)
	{
		BestGame = { Game.Number + 2, 96, 791.0 };
		Game.Seconds = 402.0;
		RoundsOver();
	}
	Walker->bHold = true;                 // nothing moves on while the picture settles
}

// ---------------------------------------------------------------- test.bat rounds, crowd

void AHabersham4DGameMode::TestRounds()
{
	static int32 Waited = 0, Had = 0, Most = 0, Turn = 0;
	static double WasT = 0.0, WasHour = 0.0;
	static float Fastest = 0.0f;
	auto DropAll = [this]()
	{
		for (AHabershamZombie* Z : AllZombies()) { FZombieBlow B; B.Amount = 1000.0f; B.From = HabershamCoords::ToUE(Walker->EyePosition()); ZombieHurtBy(Z, B); }
	};
	switch (TestStep)
	{
	case 0:
		T = T1 - 40.0 * FScheduleStore::Day;
		SetHour(9.5);
		EnterFree(false);
		Refresh();
		SetPlaying(true);
		WasHour = Hour;
		Check(!InRounds() && !bZombies, TEXT("nothing of it at the start"));
		StartRounds();
		WasT = T;
		Check(bZombies && InRounds() && !bPlaying && !Walker->bFlying, TEXT("Start: zombie mode, on your feet, the schedule stops"));
		TestWait = 5;
		TestStep = 1;
		Waited = 0;
		break;
	case 1:
		Check(SunNow.Elevation < -12.0 && bSunClock && !bLightsOn, FString::Printf(TEXT("it is night (sun at %.0f degrees)"), SunNow.Elevation));
		Check(Game.Phase == ERound::Break && Game.Number == 1 && Game.Left > FirstSeconds - 2.0, FString::Printf(TEXT("round 1 in %.0f s"), Game.Left));
		if (!FPackageName::DoesPackageExist(ZombieModel(0)))
		{
			UE_LOG(LogHabersham, Display, TEXT("  no zombie models here: only the start and the end are checked"));
			TestStep = 9;
			return;
		}
		SetHour(12.0);
		StepWeek(-1);
		TogglePlay();
		Check(T == WasT && Hour > 20.0 && !bPlaying, TEXT("the date and the time stay put during a game"));
		TestStep = 2;
		break;
	case 2:
		if (Game.Phase == ERound::Break && ++Waited < 60 * 12) { return; }
		Check(Game.Phase == ERound::Fight && ZombiesLeft() == ZombiesIn(1), FString::Printf(TEXT("round 1 has %d"), ZombiesLeft()));
		{
			bool bUp = true;
			for (int32 N = 2; N <= 60; ++N) { bUp &= ZombiesIn(N) >= ZombiesIn(N - 1) && HealthIn(N) >= HealthIn(N - 1) && SpawnEvery(N) <= SpawnEvery(N - 1); }
			Check(bUp && ZombiesIn(1) == 10 && ZombiesIn(10) == 33 && ZombiesIn(20) == 60 && ZombiesIn(28) < 100 && ZombiesIn(30) == 100 && ZombiesIn(60) == 100, TEXT("no round is easier than the one before: 10, 33 in the 10th, 60 in the 20th, 100 from the 30th"));
			Check(RunShare(1) == 0.0f && RunShare(10) > 0.85f && CrawlShare(2) == 0.0f && CrawlShare(20) > CrawlShare(5) && DropShare(1) == 0.10f && DropShare(30) == 0.05f, TEXT("they walk at first and run by the 10th; later there are more crawlers and fewer drops"));
		}
		Had = Pickups.Num();
		Check(!Arsenal->IsLoaded() || Had > 20, FString::Printf(TEXT("%d things to find"), Had));
		Waited = 0;
		TestStep = 3;
		break;
	case 3:   // they turn up and come at you
	{
		static int32 AllAt = 0, Seen = 0;
		static uint32 Sides = 0;
		if (Waited == 0) { AllAt = Seen = 0; Sides = 0; }
		if (Crowd.Num() > Seen)      // which quarter of the way round you the new one is in
		{
			Seen = Crowd.Num();
			Sides |= 1u << (int32)(FMath::UnwindDegrees((Crowd.Last()->Feet() - HabershamCoords::ToUE(Walker->FeetPosition())).Rotation().Yaw) + 180.0) / 90 % 4;
		}
		PlayerHealth = 100.0f;
		if (Game.ToCome > 0) { AllAt = Waited; }
		if ((Game.ToCome > 0 || ZombieBlows == 0) && ++Waited < 60 * 60) { return; }
		Check(Game.ToCome == 0 && AllZombies().Num() == ZombiesIn(1) && !Zombie, FString::Printf(TEXT("all of them are there after %.0f s"), AllAt / 60.0));
		Check(AllAt > 60 * 15 && AllAt < 60 * 26, TEXT("one after another, about 20 s in all"));
		Check(FMath::CountBits(Sides) >= 3, FString::Printf(TEXT("from %d sides"), (int32)FMath::CountBits(Sides)));
		TSet<int32> Ways;
		bool bRunner = false, bPairs = false;
		for (int32 K = 0; K < Crowd.Num(); ++K) { Ways.Add(Crowd[K]->MovesAs()); bRunner |= Crowd[K]->Runs(); bPairs |= K > 0 && Crowd[K]->MovesAs() == Crowd[K - 1]->MovesAs(); }
		Check(Ways.Num() == 9 && !bRunner && !bPairs, FString::Printf(TEXT("%d ways to move among them, no two the same in a row, none runs"), Ways.Num()));
		Check(Waited < 60 * 40, FString::Printf(TEXT("the first blow or the last of them after %.0f s"), Waited / 60.0));
		Check(ZombieBlows > 0, TEXT("and one has struck you"));
		DropAll();
		Check(ZombieKills == ZombiesIn(1) && AllZombies().Num() == 0, FString::Printf(TEXT("%d down"), ZombieKills));
		TestWait = 5;
		TestStep = 4;
		Turn = 2;
		break;
	}
	case 4:   // the break, then the next round is bigger
		Check(Game.Phase == ERound::Break && Game.Number == Turn && Game.Left > BreakSeconds - 1.0, FString::Printf(TEXT("a break of %.0f s before round %d"), Game.Left, Game.Number));
		Waited = 0;
		TestStep = 5;
		break;
	case 5:
		if (bRestock && ++Waited < 60 * 20) { return; }
		Check(!bRestock && (!Arsenal->IsLoaded() || Pickups.Num() >= Had + 5 || Turn > 2), FString::Printf(TEXT("new things lie about: %d, %d before"), Pickups.Num(), Had));
		TestTap(EKeys::Enter);
		TestStep = 6;
		TestWait = 60 * 4;
		break;
	case 6:
		Check(Game.Phase == ERound::Fight && ZombiesIn(Game.Number) == 8 + 2 * Turn, FString::Printf(TEXT("Enter cuts the break short; round %d has %d"), Game.Number, ZombiesIn(Game.Number)));
		if (Turn == 2) { Turn = 3; Game.Number = 9; Game.ToCome = 60; }   // a late one
		Most = 0;
		Fastest = 0.0f;
		Waited = 0;
		TestStep = 7;
		break;
	case 7:
		PlayerHealth = 100.0f;
		Most = FMath::Max(Most, AllZombies().Num());
		for (const AHabershamZombie* Z : Crowd) { Fastest = FMath::Max(Fastest, (float)Z->RunsAt()); }
		if (++Waited < 60 * 40) { return; }
		Check(Most == MaxAlive && Game.ToCome > 0, FString::Printf(TEXT("never more than %d at once (%d still to come)"), Most, Game.ToCome));
		Check(Fastest > 290.0f && Fastest < 340.0f, FString::Printf(TEXT("the fastest runs at %.0f cm/s, you at 340"), Fastest));
		TestStep = 8;
		Waited = 0;
		break;
	case 8:   // and now they may have you
		if (Game.Phase != ERound::Over && ++Waited < 60 * 40) { return; }
		Check(Game.Phase == ERound::Over && Game.Lasted == 9 && Game.bBest && BestGame.Number == 9 && BestGame.Kills == ZombieKills, FString::Printf(TEXT("game over after %.1f s: round %d, %d down, %.0f s"), Waited / 60.0, Game.Lasted, ZombieKills, Game.Seconds));
		Check(Walker->bHold, TEXT("you lie still"));
		TestWait = 120;
		TestStep = 10;
		break;
	case 9:
		StopRounds();
		TestStep = 12;
		break;
	case 10:
		Check(ZombieFade > 0.8f, TEXT("the last screen is up"));
		TestTap(EKeys::Enter);
		TestWait = 10;
		TestStep = 11;
		break;
	case 11:
		Check(Game.Phase == ERound::Break && Game.Number == 1 && ZombieKills == 0 && Crowd.Num() == 0 && Corpses.Num() == 0 && PlayerHealth > 99.0f && !Walker->bHold && !Arsenal->Has(UHabershamWeapons::Revolver), TEXT("Enter plays again from the start"));
		PlayerHealth = 0.0f;
		DeadFor = 0.0;
		TestWait = 30;
		TestStep = 13;
		break;
	case 13:
		Check(Game.Phase == ERound::Over && !Game.bBest && BestGame.Number == 9, TEXT("a worse game leaves your best alone"));
		TestTap(EKeys::BackSpace);
		TestWait = 10;
		TestStep = 12;
		break;
	case 12:
		Check(!InRounds() && bZombies && !Walker->bHold && bLeftPanel && bRightPanel && Hour > 22.0 && !bLightsOn, TEXT("back to walking about, still at night"));
		SetZombieMode(false);
		Check(T >= WasT && T < WasT + FScheduleStore::Day * 30.0 && FMath::Abs(Hour - WasHour) < 2.0 && bLeftPanel && bRightPanel && bLightsOn, FString::Printf(TEXT("the date, the time (%s) and the lights are back"), *ClockText(Hour)));
		StartRounds();
		SetZombieMode(false);
		Check(!InRounds() && !bZombies && Hour < 20.0 && Crowd.Num() == 0 && !Bodycam->IsOn(), TEXT("clearing the box ends a game too"));
		EndTest(TestFailures == 0);
		break;
	default:
		break;
	}
}

/** A full crowd has to find you upstairs in a finished building with every door shut. With a window (no -nullrhi) it also tells what it costs. */
void AHabersham4DGameMode::TestCrowd()
{
	static int32 Waited = 0, Frames = 0, Near = 0;
	static double Clock = 0.0, Paths = 0.0, Worst = 0.0;
	static TSet<uint32> Came;
	switch (TestStep)
	{
	case 0:
	{
		T = T1;
		int32 Unit = 0;
		for (int32 I = 0; I < Apartments.Num(); ++I) { FString L; Apartments[I]->TryGetStringField(TEXT("level"), L); if (L == TEXT("L2")) { Unit = I; break; } }
		EnterWalk(Unit, false);
		SetAllDoors(false);
		if (FParse::Param(FCommandLine::Get(), TEXT("outside"))) { Walker->SetFeetPosition(FVector(-172, 3.4, 1)); Walker->TurnTo(-116.6, -4.0); }
		FParse::Value(FCommandLine::Get(), TEXT("alive="), MaxAlive);
		StartRounds();
		if (!FPackageName::DoesPackageExist(ZombieModel(0)))
		{
			UE_LOG(LogHabersham, Display, TEXT("  no zombie models here: nothing to check"));
			SetZombieMode(false);
			EndTest(TestFailures == 0);
			return;
		}
		Came.Empty();
		Waited = 0;
		TestStep = 1;
		break;
	}
	case 1:
		if (SpawnSpots.Num() == 0 && ++Waited < 60 * 30) { return; }
		Check(SpawnSpots.Num() > 500, FString::Printf(TEXT("%d squares to come from after %.1f s, %d known"), SpawnSpots.Num(), Waited / 60.0, ZombiePaths.NumSpots()));
		Game.Number = 7;
		Game.Phase = ERound::Fight;
		Game.ToCome = ZombiesIn(7) - Crowd.Num();
		Waited = 0;
		Clock = FPlatformTime::Seconds();
		TestStep = 2;
		break;
	case 2:
	{
		PlayerHealth = 100.0f;
		++Waited;
		++Frames;
		Paths += ZombiePaths.LastMs;
		Worst = FMath::Max(Worst, ZombiePaths.LastMs);
		ZombiePaths.LastMs = 0.0;
		const FVector You = HabershamCoords::ToUE(Walker->FeetPosition());
		Near = 0;
		const TArray<AHabershamZombie*> All = AllZombies();
		for (const AHabershamZombie* Z : All) { if (FMath::Abs(Z->Feet().Z - You.Z) < 100.0 && FVector::Dist2D(Z->Feet(), You) < 450.0) { ++Near; Came.Add(Z->GetUniqueID()); } }
		if (Waited % 600 == 0)
		{
			int32 Lost = 0, Breaking = 0;
			for (const AHabershamZombie* Z : All) { Lost += Z->Lost > 1.0 ? 1 : 0; Breaking += Z->Mood == AHabershamZombie::EMood::Break ? 1 : 0; }
			const double Now = FPlatformTime::Seconds();
			UE_LOG(LogHabersham, Display, TEXT("    %3.0f s: %d there, %d close, %d breaking a door, %d without a way; %.1f ms a frame, ways %.2f ms (worst %.1f); game %.1f, draw %.1f, GPU %.1f ms"), Waited / 60.0, All.Num(), Near, Breaking, Lost, (Now - Clock) * 1000.0 / Frames, Paths / Frames, Worst,
				FPlatformTime::ToMilliseconds(GGameThreadTime), FPlatformTime::ToMilliseconds(GRenderThreadTime), FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()));
			int32 Freed = 0, Open = 0;
			for (const AHabershamZombie* Z : All) { Freed += Z->Unstuck; }
			if (PreySpot >= 0) { for (int32 K = 0; K < 8; ++K) { Open += ZombiePaths.Links(PreySpot)[K] >= 0 ? 1 : 0; } }
			UE_LOG(LogHabersham, Display, TEXT("      you: square %d, %d ways off it; freed themselves %d times"), PreySpot, Open, Freed);
			Clock = Now;
			Frames = 0;
			Paths = Worst = 0.0;
		}
		const int32 Want = FMath::Min(MaxAlive, ZombiesIn(7));
		if ((Came.Num() < Want && Waited < 60 * 150) || Waited < 60 * 60) { return; }
		Check(All.Num() == Want, FString::Printf(TEXT("%d of them at once"), All.Num()));
		Check(Came.Num() >= Want * 9 / 10, FString::Printf(TEXT("%d of %d have come to you upstairs through the doors (%.0f s)"), Came.Num(), Want, Waited / 60.0));
		int32 Two = 0;
		for (int32 I = 0; I < All.Num(); ++I) { for (int32 K = I + 1; K < All.Num(); ++K) { Two += FVector::Dist(All[I]->Feet(), All[K]->Feet()) < 20.0 ? 1 : 0; } }
		Check(Two <= 3, FString::Printf(TEXT("they do not stand in each other (%d pairs)"), Two));
		int32 Broken = 0;
		for (const FDoor& D : Doors) { Broken += D.Target > 0.5 ? 1 : 0; }
		Check(Broken > 0, FString::Printf(TEXT("%d doors broken open"), Broken));
		SetZombieMode(false);
		EndTest(TestFailures == 0);
		break;
	}
	default:
		break;
	}
}
