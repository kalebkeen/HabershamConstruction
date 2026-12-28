// Zombies come in through the windows: a window whose sill they can reach on both sides is a way for them (FZombiePaths::FHatch),
// a little longer than an open door. They beat the glass out, tear off what is nailed over it and climb in, one at a time.
// Those upstairs count only where there is something to stand on outside. The panes are back when zombie mode goes off.
// Here too: how the crowd spreads out round you, so that they do not all stand on one side.
#include "Game/Habersham4DGameMode.h"
#include "Habersham4D.h"
#include "Data/HabershamCoords.h"
#include "Pawns/WalkPawn.h"
#include "Pawns/Weapons.h"
#include "Pawns/ZombiePawn.h"
#include "Sim/ZombiePaths.h"
#include "View/ElementsActor.h"
#include "View/Rubble.h"
#include "Camera/CameraComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/World.h"

void AHabersham4DGameMode::FindWindows()
{
	TArray<FZombiePaths::FHatch> All;
	for (int32 I = 0; I < Reg->Num(); ++I)
	{
		FString C;
		if (!Reg->Records[I]->TryGetStringField(TEXT("category"), C) || C != TEXT("windows")) { continue; }
		const FVector Size = Reg->SizeOf(I);
		const double R = FMath::DegreesToRadians(Reg->RotOf(I) + (Size.X >= Size.Z ? 0.0 : 90.0));
		const FVector Side = HabershamCoords::DirToUE(FVector(FMath::Cos(R), 0.0, -FMath::Sin(R))).GetSafeNormal();
		FZombiePaths::FHatch H;
		H.Id = I;
		H.Mid = HabershamCoords::ToUE(Reg->CenterOf(I)) - FVector(0, 0, Size.Y * 50.0);
		H.Normal = FVector(Side.Y, -Side.X, 0.0);
		H.Half = FMath::Max(Size.X, Size.Z) * 50.0;
		H.High = Size.Y * 100.0;
		if (H.Half < 36.0 || H.High < 95.0) { continue; }
		All.Add(H);
	}
	ZombiePaths.IsShut = [this](int32 I) { return Reg->IsVisibleRecord(I); };
	ZombiePaths.SetHatches(MoveTemp(All));
}

/** For a zombie at these feet: the planks or the glass it meets first, or -1. */
int32 AHabersham4DGameMode::InWindow(int32 Record, const FVector& Feet) const
{
	const int32 Pane = Reg->IsVisibleRecord(Record) ? AHabershamZombie::FirstPane + Record : -1;
	if (Boards.Num() == 0 && (Pane >= 0 || Movables.Num() == 0)) { return Pane; }
	const FZombiePaths::FHatch* H = ZombiePaths.AllHatches().FindByPredicate([Record](const FZombiePaths::FHatch& X) { return X.Id == Record; });
	if (!H) { return Pane; }
	const FVector Off = H->Normal * 45.0, Up(0, 0, 40.0);
	const int32 P = BoardsOver(H->Mid + Off + Up, H->Mid - Off + Up);
	if (P < 0 && Pane < 0) { return MovableInWindow(*H); }
	if (P < 0 || Pane < 0) { return P < 0 ? Pane : P; }
	const FBoards* X = Boards.FindByPredicate([P](const FBoards& O) { return O.Id == P; });
	return FVector::DotProduct(Feet - X->Hole.Mid, X->Hole.Out) > 0.0 ? P : Pane;
}

/** The glass and its blinds are gone, the pieces fly away from whoever struck it. */
void AHabersham4DGameMode::SmashWindow(int32 Record, const FVector& From)
{
	if (!Reg->IsVisibleRecord(Record)) { return; }
	const FVector Center = Reg->CenterOf(Record), At = HabershamCoords::ToUE(Center);
	Reg->Lose(Record);
	for (int32 I = 0; I < Reg->Num(); ++I)
	{
		FString C;
		if (Reg->IsVisibleRecord(I) && FVector::DistSquared(Reg->CenterOf(I), Center) < 0.25 && Reg->Records[I]->TryGetStringField(TEXT("category"), C) && C == TEXT("blinds")) { Reg->Lose(I); }
	}
	Reg->Flush();
	BrokenT = T;
	++PanesBroken;
	ZombiePaths.Opened(Record);
	FieldWait = 0.0;
	if (!Rubble) { Rubble = GetWorld()->SpawnActor<AHabershamRubble>(); }
	FHabershamBreak B;
	for (int32 K = 0; K < 34; ++K) { B.Bits.Add({ At, K % 9 == 0 ? FLinearColor(0.75f, 0.74f, 0.71f) : FLinearColor(0.55f, 0.66f, 0.68f), K % 9 == 0 ? 1 : 3 }); }
	Rubble->Throw(B, At, (At - From).GetSafeNormal2D(), 60.0, 300.0);
	const FVector Ear = Walker->Camera->GetComponentLocation();
	if (Arsenal && Arsenal->IsLoaded()) { Arsenal->Say(TEXT("SW_Glass"), (float)FMath::GetMappedRangeValueClamped(FVector2D(200.0, 3000.0), FVector2D(1.0, 0.14), FVector::Dist(At, Ear)), FMath::FRandRange(0.9f, 1.1f)); }
}

/** The nearest keep the side they come from; one that finds another there is given the nearest free side of you. */
void AHabersham4DGameMode::GiveSides(const TArray<AHabershamZombie*>& Alive)
{
	const FVector You = HabershamCoords::ToUE(Walker->FeetPosition());
	TArray<TPair<double, AHabershamZombie*>> Near;
	for (AHabershamZombie* Z : Alive)
	{
		const FVector D = Z->Feet() - You;
		if (FMath::Abs(D.Z) > 110.0 || D.Size2D() > 600.0 || Z->IsClimbing()) { Z->bRound = false; continue; }
		// The one that has a side keeps it: no changing places over a few centimeters.
		Near.Emplace(D.Size2D() - (Z->bRound ? 40.0 : 0.0), Z);
	}
	Near.Sort([](const TPair<double, AHabershamZombie*>& A, const TPair<double, AHabershamZombie*>& B) { return A.Key < B.Key; });
	TArray<double> Taken;
	auto Free = [&Taken](double Yaw) { return !Taken.ContainsByPredicate([Yaw](double Other) { return FMath::Abs(FMath::FindDeltaAngleDegrees(Other, Yaw)) < 48.0; }); };
	for (const auto& N : Near)
	{
		AHabershamZombie* Z = N.Value;
		const double Own = (Z->Feet() - You).Rotation().Yaw;
		if (Z->bRound && Free(Z->Round)) { Taken.Add(Z->Round); continue; }
		Z->bRound = false;
		if (Taken.Num() >= 7) { continue; }
		if (Free(Own)) { Taken.Add(Own); continue; }
		for (const double Off : { 50.0, -50.0, 75.0, -75.0, 100.0, -100.0, 130.0, -130.0, 160.0, 180.0 })
		{
			const double Yaw = FRotator::NormalizeAxis(Own + (Z->GetUniqueID() % 2 ? Off : -Off));
			if (!Free(Yaw)) { continue; }
			Z->bRound = true;
			Z->Round = Yaw;
			Taken.Add(Yaw);
			break;
		}
	}
}

/** For the shot list: "zombie_does": "climb": the zombie is in the window nearest to what you look at, coming your way; the third number of "zombie" is how far through, 0 to 1. */
bool AHabersham4DGameMode::PoseClimb(const TSharedPtr<FJsonObject>& Shot)
{
	if (CollisionT != T) { BuildCollision(); }
	const FVector You = HabershamCoords::ToUE(Walker->FeetPosition()), Ahead = Walker->GetActorForwardVector();
	ZombiePaths.Setup(GetWorld());
	int32 Best = -1;
	double Least = 1e9;
	for (int32 I = 0; I < ZombiePaths.AllHatches().Num(); ++I)
	{
		const FVector D = ZombiePaths.AllHatches()[I].Mid - You;
		if (D.Size() > 900.0 || FMath::Abs(D.Z) > 200.0 || FVector::DotProduct(D.GetSafeNormal2D(), Ahead) < 0.5) { continue; }
		ZombiePaths.TryHatches(ZombiePaths.AllHatches()[I].Mid);
		if (ZombiePaths.AllHatches()[I].IsWay() && D.Size() < Least) { Least = D.Size(); Best = I; }
	}
	if (Best < 0) { UE_LOG(LogHabersham, Warning, TEXT("No window to climb through there")); return false; }
	const FZombiePaths::FHatch H = ZombiePaths.AllHatches()[Best];
	const int32 Side = FVector::DotProduct(You - H.Mid, H.Normal) > 0.0 ? 1 : 0;
	SmashWindow(H.Id, H.Ends[Side]);
	FMath::RandInit(3);
	Zombie->SetWay(AHabershamZombie::Shuffle, false);
	Zombie->PoseClimb(H, Side, Shot->GetArrayField(TEXT("zombie"))[2]->AsNumber());
	return true;
}

// ---------------------------------------------------------------- test.bat windows

void AHabersham4DGameMode::TestWindows()
{
	static FZombiePaths::FHatch W;
	static int32 In = 0, Waited = 0, Had = 0, Stage = 0, Most = 0, Sides = 0, Lost = 0, Held = 0;
	static double Direct = 0.0, Around = 0.0, Top = 0.0, Clock = 0.0;
	static FVector You, Out;
	auto Walk = [this](const FVector& A, const FVector& B)
	{
		const int32 From = ZombiePaths.Nearest(A), To = ZombiePaths.Nearest(B);
		if (From < 0 || To < 0) { return -1.0; }
		ZombiePaths.Begin(From, To, 20000.0, 90000);
		ZombiePaths.Step(1e6);
		return ZombiePaths.Reached() ? ZombiePaths.CostTo(To) / 100.0 : -1.0;
	};
	auto Look = [this](const FVector& At)
	{
		const FVector D = HabershamCoords::DirFromUE(At - HabershamCoords::ToUE(Walker->EyePosition())).GetSafeNormal();
		Walker->TurnTo(FMath::RadiansToDegrees(FMath::Atan2(-D.X, -D.Z)), FMath::RadiansToDegrees(FMath::Asin(D.Y)));
	};
	auto Send = [this](const FVector& At)
	{
		if (Zombie) { Zombie->Destroy(); }
		Zombie = MakeZombie(At, ZombieModel(0));
		if (!Zombie) { return; }
		Zombie->SetWay(AHabershamZombie::ArmsOut, true);
		Zombie->PlaceAt(At, 0.0);
		Zombie->Mood = AHabershamZombie::EMood::Chase;
	};
	auto Awake = [this]() { if (Zombie && (Zombie->Mood == AHabershamZombie::EMood::Idle || Zombie->Mood == AHabershamZombie::EMood::Wander)) { Zombie->Mood = AHabershamZombie::EMood::Chase; } };
	PlayerHealth = 100.0f;
	switch (TestStep)
	{
	case 0:
	{
		T = T1;
		int32 Unit = 0;
		for (int32 I = 0; I < Apartments.Num(); ++I) { FString L; Apartments[I]->TryGetStringField(TEXT("level"), L); if (L == TEXT("L1")) { Unit = I; break; } }
		EnterWalk(Unit, false);
		SetZombieMode(true);
		SetAllDoors(false);
		for (FDoor& D : Doors) { D.Open = 0.0; PoseDoor(D); }
		Reg->Flush();
		bDoorCollisionDirty = true;
		TestWait = 20;
		TestStep = 1;
		break;
	}
	case 1:     // a window of the apartment with a long way round it
	{
		bZombiePlacing = false;
		if (!Arsenal || !Arsenal->IsLoaded()) { UE_LOG(LogHabersham, Display, TEXT("  no weapons here: nothing to check")); SetZombieMode(false); EndTest(TestFailures == 0); return; }
		You = HabershamCoords::ToUE(Walker->FeetPosition());
		ZombiePaths.Begin(ZombiePaths.Nearest(You), -1, 4000.0, 90000);
		ZombiePaths.Step(1e6);
		TArray<FZombiePaths::FHatch> Ways;
		int32 High = 0;
		for (const auto& H : ZombiePaths.AllHatches()) { if (H.IsWay()) { Ways.Add(H); High += H.Mid.Z - You.Z > 150.0 ? 1 : 0; } }
		UE_LOG(LogHabersham, Display, TEXT("    %d windows in all, %d of those near you can be climbed through, %d of them upstairs"), ZombiePaths.AllHatches().Num(), Ways.Num(), High);
		Check(Ways.Num() >= 4, TEXT("there are windows to come in by"));
		ZombiePaths.SetHatches({});
		Around = 0.0;
		for (const auto& H : Ways)
		{
			if (FVector::Dist2D(H.Mid, You) > 1500.0 || FMath::Abs(H.Mid.Z - You.Z) > 150.0) { continue; }
			FHitResult Hit;
			bool bRoof[2];
			for (int32 K = 0; K < 2; ++K) { const FVector P = H.Ends[K] + FVector(0, 0, 150); bRoof[K] = GetWorld()->LineTraceSingleByObjectType(Hit, P, P + FVector(0, 0, 900), FCollisionObjectQueryParams(ECC_WorldStatic)); }
			if (bRoof[0] == bRoof[1]) { continue; }
			const int32 I = bRoof[0] ? 0 : 1;
			const double Far = Walk(H.Ends[1 - I], H.Ends[I]);
			const FVector Dir = H.Normal * (I == 0 ? 1.0 : -1.0);
			const int32 A = ZombiePaths.Nearest(H.Ends[I] + Dir * 110.0), B = ZombiePaths.Nearest(H.Ends[1 - I] - Dir * 230.0);
			if (A < 0 || B < 0 || !ZombiePaths.Straight(A, ZombiePaths.Nearest(H.Ends[I])) || Far < Around) { continue; }
			if (ZombiePaths.BlockAt(A) >= 0 || ZombiePaths.BlockAt(B) >= 0 || MovableInWindow(H) >= 0) { continue; }      // no furniture before it: that is test.bat furniture
			Around = Far;
			W = H;
			In = I;
			You = ZombiePaths.SpotAt(A);
			Out = ZombiePaths.SpotAt(B);
		}
		FindWindows();
		Check(Around > 6.0, FString::Printf(TEXT("a window at %s: %.0f cm sill inside, %.0f outside, %.1f m of walking round"), *HabershamCoords::FromUE(W.Mid).ToCompactString(), W.Mid.Z - W.Ends[In].Z, W.Mid.Z - W.Ends[1 - In].Z, Around));
		if (Around <= 6.0) { SetZombieMode(false); EndTest(false); return; }
		Walker->SetFeetPosition(HabershamCoords::FromUE(You));
		Look(W.Mid + FVector(0, 0, 90));
		Direct = Walk(Out, You);
		Check(Direct > 0.0 && Direct < Around, FString::Printf(TEXT("through it the way is %.1f m"), Direct));
		Check(InWindow(W.Id, Out) >= AHabershamZombie::FirstPane, TEXT("there is glass in it"));
		Had = Reg->NumLost;
		Send(Out);
		Waited = Stage = 0;
		Top = -1e9;
		Clock = 0.0;
		TestStep = 2;
		break;
	}
	case 2:     // breaks the glass, climbs in, strikes
	{
		Awake();
		++Waited;
		if (Stage == 0 && !Reg->IsVisibleRecord(W.Id)) { Stage = 1; Check(true, FString::Printf(TEXT("the glass is out after %.1f s"), Waited / 60.0)); }
		if (Zombie->IsClimbing())
		{
			if (Stage == 1) { Stage = 2; Clock = Waited; Had = ZombieBlows; }
			Top = FMath::Max(Top, Zombie->Feet().Z - W.Mid.Z);
		}
		if (Stage == 2 && !Zombie->IsClimbing())
		{
			Stage = 3;
			Check(true, FString::Printf(TEXT("and it is through %.1f s later, feet at most %.0f cm above the sill"), (Waited - Clock) / 60.0, Top));
			Check(FVector::DotProduct(Zombie->Feet() - W.Mid, W.Normal) * (In == 0 ? 1.0 : -1.0) > 20.0 && FMath::Abs(Zombie->Feet().Z - W.Ends[In].Z) < 12.0, FString::Printf(TEXT("standing on the floor inside (%.0f cm off it)"), Zombie->Feet().Z - W.Ends[In].Z));
		}
		if ((Stage < 3 || ZombieBlows == Had) && Waited < 60 * 40) { return; }
		Check(Stage == 3 && ZombieBlows > Had, FString::Printf(TEXT("then it strikes you, %.1f s after it set out (%s, stage %d)"), Waited / 60.0, *ZombieLine(), Stage));
		Check(Zombie->Climbs == 1, FString::Printf(TEXT("it climbed %d time"), Zombie->Climbs));
		// A single plank from inside.
		Zombie->Destroy();
		Zombie = nullptr;
		Look(W.Mid + FVector(0, 0, 80));
		FOpening O;
		const bool bFound = FindOpening(HabershamCoords::ToUE(Walker->EyePosition()), HabershamCoords::DirToUE(Walker->LookVector()).GetSafeNormal(), O);
		Check(bFound, TEXT("the window without its glass can be boarded up"));
		if (!bFound) { SetZombieMode(false); EndTest(false); return; }
		FBoards B = MakeBoards(O, HabershamCoords::ToUE(Walker->EyePosition()));
		while (B.Planks.Num() < B.Slots) { B.Planks.Add(NewPlank(B)); }
		Boards.Add(B);
		BoardsChanged();
		const double Six = Walk(Out, You);
		bool bCrosses = false;
		FVector From = Out;
		int32 Side = 0;
		for (const FVector& P : ZombiePaths.Path()) { const int32 I = ZombiePaths.HatchTo(From, P, Side); bCrosses |= I >= 0 && ZombiePaths.AllHatches()[I].Id == W.Id; From = P; }
		Check(!bCrosses && Six > Direct, FString::Printf(TEXT("with %d planks over it they go another way, %.1f m"), B.Slots, Six));
		Boards[0].Planks.SetNum(1);
		BoardsChanged();
		Check(InWindow(W.Id, Out) == Boards[0].Id, TEXT("one plank left in the way"));
		Send(Out);
		Waited = Stage = 0;
		TestStep = 3;
		break;
	}
	case 3:     // tears the plank off and is shot on the sill
		Awake();
		++Waited;
		if (Stage == 0 && Boards.Num() == 0) { Stage = 1; Check(true, FString::Printf(TEXT("the plank is off after %.1f s"), Waited / 60.0)); }
		if (!(Zombie->IsClimbing() && Zombie->Feet().Z > W.Ends[In].Z + 8.0 && FMath::Abs(FVector::DotProduct(Zombie->Feet() - W.Mid, W.Normal)) < 12.0) && Waited < 60 * 40) { return; }
		Check(Stage == 1 && Zombie->IsClimbing(), FString::Printf(TEXT("and it is in the window (%s)"), *ZombieLine()));
		{
			FZombieBlow B;
			B.Amount = 1000.0f;
			B.From = HabershamCoords::ToUE(Walker->EyePosition());
			B.Limb = AHabershamZombie::Chest;
			bHoldBody = true;
			ZombieHurtBy(Zombie, B);
		}
		Check(Zombie->IsDead() && Zombie->IsLimp(), TEXT("shot there it goes limp at once"));
		TestWait = 60 * 3;
		TestStep = 4;
		break;
	case 4:
	{
		const FVector L = Zombie->Lies();
		Check(FVector::Dist2D(L, W.Mid) < 260.0 && L.Z > W.Ends[1 - In].Z - 20.0 && L.Z < W.Mid.Z + 90.0, FString::Printf(TEXT("it lies %.0f cm from the window, %.0f cm above the floor"), FVector::Dist2D(L, W.Mid), L.Z - W.Ends[In].Z));
		bHoldBody = false;
		Zombie->Destroy();
		Zombie = nullptr;
		MendBuildings();
		Check(Reg->IsVisibleRecord(W.Id), TEXT("a new game puts the glass back"));
		SetAllDoors(false);
		for (FDoor& D : Doors) { D.Open = 0.0; PoseDoor(D); }
		Reg->Flush();
		bDoorCollisionDirty = true;
		// A round, with you in the middle of the apartment.
		StartRounds();
		EnterWalk(Walking >= 0 ? Walking : WalkPick, false);
		You = HabershamCoords::ToUE(Walker->FeetPosition());
		WindowsUsed = PanesBroken = Most = Sides = Lost = Held = 0;
		Waited = 0;
		TestStep = 5;
		break;
	}
	case 5:
		if (SpawnSpots.Num() == 0 && ++Waited < 1800) { return; }
		Game.Number = 6;
		Game.Phase = ERound::Fight;
		Game.ToCome = ZombiesIn(6);
		Waited = 0;
		Clock = FPlatformTime::Seconds();
		TestStep = 6;
		break;
	case 6:
	{
		++Waited;
		int32 Close = 0, Astray = 0;
		uint32 Quarters = 0;
		TMap<FIntVector, int32> At;
		const FVector Now = HabershamCoords::ToUE(Walker->FeetPosition());
		for (const AHabershamZombie* Z : AllZombies())
		{
			const FVector D = Z->Feet() - Now;
			if (FMath::Abs(D.Z) < 100.0 && D.Size2D() < 230.0) { ++Close; Quarters |= 1u << (int32)(FMath::UnwindDegrees(D.Rotation().Yaw) + 180.0) / 90 % 4; }
			if (Z->IsClimbing())
			{
				for (const auto& H : ZombiePaths.AllHatches()) { if (FVector::DistSquared2D(H.Mid, Z->Feet()) < FMath::Square(75.0) && FMath::Abs(H.Mid.Z - Z->Feet().Z) < 150.0) { Most = FMath::Max(Most, ++At.FindOrAdd(FIntVector(H.Mid))); break; } }
			}
			Astray += Z->Lost > 4.0 ? 1 : 0;
		}
		Lost = FMath::Max(Lost, Astray);
		if (Close >= 5) { ++Held; Sides += FMath::CountBits(Quarters) >= 3 ? 1 : 0; }
		if (Waited % 600 == 0)
		{
			int32 Broken = 0;
			for (const FDoor& D : Doors) { Broken += D.Target > 0.5 ? 1 : 0; }
			UE_LOG(LogHabersham, Display, TEXT("    %2.0f s: %d there, %d close, %d windows broken, %d climbed in, %d doors broken, %d without a way, %.1f ms a frame"), Waited / 60.0, AllZombies().Num(), Close, PanesBroken, WindowsUsed, Broken, Astray, (FPlatformTime::Seconds() - Clock) * 1000.0 / 600.0);
			Clock = FPlatformTime::Seconds();
		}
		if (Waited < 60 * 70) { return; }
		int32 Broken = 0;
		for (const FDoor& D : Doors) { Broken += D.Target > 0.5 ? 1 : 0; }
		Check(PanesBroken >= 2 && WindowsUsed >= 4, FString::Printf(TEXT("a crowd comes through %d windows, %d times"), PanesBroken, WindowsUsed));
		Check(Broken >= 1, FString::Printf(TEXT("and through %d doors"), Broken));
		Check(Most <= 1, FString::Printf(TEXT("never more than %d in one window"), Most));
		Check(Lost <= 2, FString::Printf(TEXT("at most %d without a way to you at a time"), Lost));
		Check(Held > 0 && Sides > Held / 2, FString::Printf(TEXT("with five or more close by they stand on three sides of you or more %d %% of the time"), Held > 0 ? 100 * Sides / Held : 0));
		SetZombieMode(false);
		Check(Reg->IsVisibleRecord(W.Id) && !Reg->IsBroken(), TEXT("zombie mode off: every pane is back"));
		EndTest(TestFailures == 0);
		break;
	}
	default:
		break;
	}
}
