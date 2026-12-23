// test.bat patio: the French doors to the patios and balconies. One leaf works and swings outward, the other is fixed; which one
// it is comes from the floor plans (Pipeline/patio_doors.csv). How they open is in GameModeDoors.cpp.
#include "Game/Habersham4DGameMode.h"
#include "Habersham4D.h"
#include "Data/HabershamCoords.h"
#include "Pawns/WalkPawn.h"
#include "Pawns/ZombiePawn.h"
#include "View/ElementsActor.h"
#include "Sim/ZombiePaths.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/World.h"
#include "InputCoreTypes.h"

void AHabersham4DGameMode::TestPatioDoors()
{
	static TArray<int32> Patio;
	static int32 Case = 0, Waited = 0, Blows = 0;
	static int32 Pair[2];      // one that opens on the right and one on the left, seen from outside
	static double Built = 0.0;
	auto Along = [this](const FDoor& D) { const double R = FMath::DegreesToRadians(D.ClosedRot); return FVector(FMath::Cos(R), 0.0, -FMath::Sin(R)); };
	auto Outside = [this](const FDoor& D) { const double R = FMath::DegreesToRadians(D.ClosedRot); return FVector(FMath::Sin(R), 0.0, FMath::Cos(R)) * -FMath::Sign(D.SwingDeg); };
	/** A walker's body through the door, Off meters along the wall from the middle of its working leaf: does one of the two things that make a door solid stop it? */
	auto Stopped = [this, &Outside, &Along](const FDoor& D, double Off, double Way)
	{
		const FVector Mid = D.ClosedAt + Along(D) * Off + FVector(0, 1.05 - Reg->SizeOf(D.Record).Y * 0.5, 0), Out = Outside(D) * Way;
		TArray<FHitResult> Hits;
		GetWorld()->SweepMultiByObjectType(Hits, HabershamCoords::ToUE(Mid + Out * 0.8), HabershamCoords::ToUE(Mid - Out * 0.8), FQuat::Identity, FCollisionObjectQueryParams(ECC_WorldStatic),
			FCollisionShape::MakeCapsule((float)AHabershamWalkPawn::Radius * 100.0f, 80.0f));
		return Hits.ContainsByPredicate([this](const FHitResult& H) { return H.GetComponent() == FixedGlass || H.GetComponent() == DoorCollision; });
	};
	/** Anything at all in the way of it. */
	auto Free = [this, &Outside](const FDoor& D)
	{
		const FVector Mid = D.ClosedAt + FVector(0, 1.05 - Reg->SizeOf(D.Record).Y * 0.5, 0), Out = Outside(D);
		return !GetWorld()->SweepTestByObjectType(HabershamCoords::ToUE(Mid + Out * 0.6), HabershamCoords::ToUE(Mid - Out * 0.6), FQuat::Identity, FCollisionObjectQueryParams(ECC_WorldStatic),
			FCollisionShape::MakeCapsule((float)AHabershamWalkPawn::Radius * 100.0f, 80.0f));
	};
	auto Count = [&](TFunctionRef<bool(const FDoor&)> Is) { int32 N = 0; for (const int32 I : Patio) { N += Is(Doors[I]) ? 1 : 0; } return N; };
	auto Stand = [&](const FDoor& D, double Out, double Off)
	{
		Walker->SetFeetPosition(D.ClosedAt + Outside(D) * Out + Along(D) * Off - FVector(0, Reg->SizeOf(D.Record).Y * 0.5 - 0.1, 0));
		const FVector Look = Outside(D) * (Out > 0.0 ? -1.0 : 1.0);
		Walker->TurnTo(FMath::RadiansToDegrees(FMath::Atan2(-Look.X, -Look.Z)), 0.0);
	};
	auto Side = [&](const FDoor& D) { return FVector::DotProduct(Walker->FeetPosition() - D.ClosedAt, Outside(D)); };
	const int32 N = Patio.Num();
	switch (TestStep)
	{
	case 0:
	{
		Patio.Reset();
		Pair[0] = Pair[1] = -1;
		int32 Right = 0;
		for (int32 I = 0; I < Doors.Num(); ++I)
		{
			if (Doors[I].Frame < 0) { continue; }
			Patio.Add(I);
			const bool bRight = Doors[I].SwingDeg > 0.0;
			Right += bRight ? 1 : 0;
			FString L;
			Reg->Records[Doors[I].Record]->TryGetStringField(TEXT("level"), L);
			if (L == TEXT("L1") && Pair[bRight ? 0 : 1] < 0) { Pair[bRight ? 0 : 1] = I; }
		}
		Check(Patio.Num() == 108 && Right == 54, FString::Printf(TEXT("patio doors with a leaf that opens: %d, the right one on %d of them"), Patio.Num(), Right));
		if (Pair[0] < 0 || Pair[1] < 0) { Check(false, TEXT("one of each hand on the first floor")); EndTest(false); return; }
		T = T1;
		EnterFree(false);
		Refresh();
		Walker->SetFeetPosition(Doors[Pair[0]].ClosedAt + Outside(Doors[Pair[0]]) * 1.2);
		Walker->SetFlying(false);
		SetAllDoors(false);
		TestWait = 90;
		Case = 0;
		TestStep = 1;
		break;
	}
	case 1:
	{
		const int32 Shut = Count([&](const FDoor& D) { return Stopped(D, 0.0, 1.0) && Stopped(D, 0.0, -1.0); });
		const int32 Fixed = Count([&](const FDoor& D) { return Stopped(D, Reg->SizeOf(D.Record).X, 1.0) && Stopped(D, Reg->SizeOf(D.Record).X, -1.0); });
		Check(Shut == N, FString::Printf(TEXT("closed, the working leaf stops you from both sides: %d of %d"), Shut, N));
		Check(Fixed == N, FString::Printf(TEXT("and so does the fixed one: %d of %d"), Fixed, N));
		SetAllDoors(true);
		TestWait = 90;
		TestStep = 2;
		break;
	}
	case 2:
	{
		const int32 Clear = Count([&](const FDoor& D) { return Free(D); });
		const int32 Fixed = Count([&](const FDoor& D) { return Stopped(D, Reg->SizeOf(D.Record).X, 1.0) && Stopped(D, Reg->SizeOf(D.Record).X, -1.0); });
		const int32 Out = Count([&](const FDoor& D) { return FVector::DotProduct(Reg->CenterOf(D.Record) - D.ClosedAt, Outside(D)) > 0.35; });
		Check(Clear == N, FString::Printf(TEXT("open, a body goes through the gap: %d of %d"), Clear, N));
		Check(Fixed == N, FString::Printf(TEXT("the fixed leaf still stops you: %d of %d"), Fixed, N));
		Check(Out == N, FString::Printf(TEXT("the open leaf stands outside: %d of %d"), Out, N));
		SetAllDoors(false);
		TestWait = 90;
		TestStep = 3;
		break;
	}
	case 3:    // on foot at one of each hand: in front of it, closed
		if (Case == 2) { TestStep = 10; return; }
		Stand(Doors[Pair[Case]], 1.2, 0.0);
		TestWait = 20;
		TestStep = 4;
		break;
	case 4:
		Check(DoorAimed == Pair[Case] && DoorHint.Contains(TEXT("open the door")), FString::Printf(TEXT("%s: the crosshair offers to open it (%s)"), Case ? TEXT("left leaf") : TEXT("right leaf"), *DoorHint));
		TestKey(EKeys::W, true);
		TestWait = 90;
		TestStep = 5;
		break;
	case 5:
		TestKey(EKeys::W, false);
		Check(Side(Doors[Pair[Case]]) > 0.1, FString::Printf(TEXT("closed, it stops the walker (%.2f m in front)"), Side(Doors[Pair[Case]])));
		TestTap(EKeys::O);
		TestWait = 60;
		TestStep = 6;
		break;
	case 6:
		Check(Doors[Pair[Case]].Open == 1.0, TEXT("O opens it"));
		TestKey(EKeys::W, true);
		TestWait = 90;
		TestStep = 7;
		break;
	case 7:
		TestKey(EKeys::W, false);
		Check(Side(Doors[Pair[Case]]) < -0.3, FString::Printf(TEXT("and the walker goes in (%.2f m past)"), -Side(Doors[Pair[Case]])));
		Stand(Doors[Pair[Case]], -1.2, 0.0);
		TestKey(EKeys::W, true);
		TestWait = 90;
		TestStep = 8;
		break;
	case 8:
		TestKey(EKeys::W, false);
		Check(Side(Doors[Pair[Case]]) > 0.3, FString::Printf(TEXT("and out again (%.2f m past)"), Side(Doors[Pair[Case]])));
		Stand(Doors[Pair[Case]], 0.05, 0.0);      // in the doorway while it closes
		UseDoor(Pair[Case]);
		TestWait = 90;
		TestStep = 9;
		break;
	case 9:    // not held by it: a walk away from it gets clear
		if (Waited == 0)
		{
			UE_LOG(LogHabersham, Display, TEXT("    closed on the walker: %.2f m from the leaf, open %.2f"), Side(Doors[Pair[Case]]), Doors[Pair[Case]].Open);
			const FVector Look = Outside(Doors[Pair[Case]]) * (Side(Doors[Pair[Case]]) < 0.0 ? -1.0 : 1.0);
			Walker->TurnTo(FMath::RadiansToDegrees(FMath::Atan2(-Look.X, -Look.Z)), 0.0);
			TestKey(EKeys::W, true);
			Waited = 1;
			TestWait = 60;
			return;
		}
		TestKey(EKeys::W, false);
		Waited = 0;
		Check(FMath::Abs(Side(Doors[Pair[Case]])) > 0.6, FString::Printf(TEXT("a leaf that closes on you does not hold you (%.2f m away)"), Side(Doors[Pair[Case]])));
		SetAllDoors(false);
		++Case;
		TestWait = 60;
		TestStep = 3;
		break;
	case 10:    // the day before it is hung there is nothing to bump into or to open
	{
		const FDoor& D = Doors[Pair[0]];
		Built = T1;
		while (Built > T0 && Engine.IsBuiltAt(D.Frame, Built, Opts.Mode)) { Built -= FScheduleStore::Day; }
		Check(Built > T0 && !Engine.IsBuiltAt(D.Record, Built, Opts.Mode) && Engine.IsBuiltAt(D.Record, Built + FScheduleStore::Day, Opts.Mode), FString::Printf(TEXT("frame and leaf are hung on the same day, after %s"), *FScheduleStore::DateText(Built)));
		T = Built;
		Refresh();
		BuildCollision();
		Stand(D, 1.2, 0.0);
		TestWait = 20;
		TestStep = 11;
		break;
	}
	case 11:
	{
		const FDoor& D = Doors[Pair[0]];
		Check(!Reg->IsVisibleRecord(D.Frame) && !Reg->IsVisibleRecord(D.Record) && !Stopped(D, 0.0, 1.0) && !Stopped(D, Reg->SizeOf(D.Record).X, 1.0), TEXT("the day before, nothing is there and nothing stops you"));
		Check(DoorAimed != Pair[0], TEXT("and no door is offered"));
		T = T1;
		Refresh();
		BuildCollision();
		TestWait = 10;
		TestStep = 12;
		break;
	}
	case 12:    // planks go over both leaves; a blast takes both
	{
		const FDoor& D = Doors[Pair[1]];
		SetZombieMode(true);
		bZombiePlacing = false;
		Stand(D, -1.5, 0.0);
		const FVector Eye = HabershamCoords::ToUE(Walker->EyePosition()), Middle = HabershamCoords::ToUE(Reg->CenterOf(D.Frame));
		FOpening O;
		const bool bFound = FindOpening(Eye, (Middle - Eye).GetSafeNormal(), O);
		Check(bFound && O.Door == Pair[1] && O.Half > 90.0, FString::Printf(TEXT("a barricade spans both leaves (%.0f cm wide)"), O.Half * 2.0));
		FHabershamHole H;
		H.At = Middle;
		H.Normal = HabershamCoords::DirToUE(Outside(D));
		H.Radius = 125.0;
		H.Depth = 45.0;
		Breach(H, 200.0, 0);
		TestWait = 10;
		TestStep = 13;
		break;
	}
	case 13:
	{
		const FDoor& D = Doors[Pair[1]];
		Check(!Reg->IsVisibleRecord(D.Frame) && !Reg->IsVisibleRecord(D.Record) && !Stopped(D, 0.0, 1.0) && !Stopped(D, Reg->SizeOf(D.Record).X, 1.0), TEXT("blown out, both leaves are gone and the way is open"));
		MendBuildings();
		TestWait = 10;
		TestStep = 14;
		break;
	}
	case 14:
	{
		const FDoor& D = Doors[Pair[1]];
		Check(Reg->IsVisibleRecord(D.Frame) && Reg->IsVisibleRecord(D.Record) && Stopped(D, 0.0, 1.0) && Stopped(D, Reg->SizeOf(D.Record).X, 1.0), TEXT("mended, both stand and stop you again"));
		// A zombie on the patio, you inside, everything shut.
		Stand(D, -2.0, 0.0);
		Zombie = MakeZombie(HabershamCoords::ToUE(D.ClosedAt), ZombieModel(0));
		if (!Zombie)
		{
			UE_LOG(LogHabersham, Display, TEXT("  no zombie models here: not checked how they get through"));
			SetZombieMode(false);
			EndTest(TestFailures == 0);
			return;
		}
		Zombie->SetWay(0, true);
		Zombie->PlaceAt(HabershamCoords::ToUE(D.ClosedAt + Outside(D) * 1.5 - FVector(0, Reg->SizeOf(D.Record).Y * 0.5 - 0.1, 0)), 0.0);
		Zombie->Mood = AHabershamZombie::EMood::Chase;
		PlayerHealth = 100.0f;
		Blows = ZombieBlows;
		Waited = 0;
		TestStep = 15;
		break;
	}
	case 15:
	{
		const FDoor& D = Doors[Pair[1]];
		PlayerHealth = 100.0f;
		if (Zombie->Mood == AHabershamZombie::EMood::Idle || Zombie->Mood == AHabershamZombie::EMood::Wander) { Zombie->Mood = AHabershamZombie::EMood::Chase; }
		if (ZombieBlows == Blows && ++Waited < 60 * 40) { return; }
		int32 Opened = 0;
		for (const FDoor& X : Doors) { Opened += X.Target > 0.5 ? 1 : 0; }
		const FVector It = HabershamCoords::FromUE(Zombie->Feet());
		Check(D.Target > 0.5 && Opened == 1, FString::Printf(TEXT("a zombie breaks the patio door open like any other (%d doors open)"), Opened));
		Check(ZombieBlows > Blows && FVector::DotProduct(It - D.ClosedAt, Outside(D)) < 0.0, FString::Printf(TEXT("and comes in to you through it (%.1f s, freed itself %d times)"), Waited / 60.0, Zombie->Unstuck));
		SetZombieMode(false);
		EndTest(TestFailures == 0);
		break;
	}
	default:
		break;
	}
}
