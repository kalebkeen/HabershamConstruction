// -test=move: picking up and moving one thing with the keys, a wall with what is in it, pipes that stay joined, undo,
// the saved layout, the timeline, walking into a moved wall, and G in and out of zombie mode.
#include "Game/Habersham4DGameMode.h"
#include "Habersham4D.h"
#include "Data/HabershamCoords.h"
#include "View/ElementsActor.h"
#include "View/WeatherActor.h"
#include "Pawns/WalkPawn.h"
#include "Game/HabershamPlayerController.h"
#include "Engine/World.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"

namespace
{
	using EHow = FHabershamMoves::EHow;
	double AngleTo(const FVector& D) { return FMath::RadiansToDegrees(FMath::Atan2(-D.X, -D.Z)); }
}

void AHabersham4DGameMode::TestMoves()
{
	auto AimAt = [this](const FVector& P, const FVector& From)
	{
		Walker->SetFeetPosition(From - FVector(0.0, AHabershamWalkPawn::Eye, 0.0));
		const FVector D = (P - From).GetSafeNormal();
		Walker->TurnTo(AngleTo(D), FMath::RadiansToDegrees(FMath::Asin(D.Y)));
	};
	auto Remember = [this]() { TestPlaces.Reset(); for (int32 I = 0; I < Reg->Num(); ++I) { TestPlaces.Add(ThingAt(I)); } };
	auto Changed = [this]() { TArray<int32> L; for (int32 I = 0; I < Reg->Num(); ++I) { if (!ThingAt(I).Same(TestPlaces[I])) { L.Add(I); } } return L; };
	auto First = [this](const TCHAR* Cat, const TCHAR* Building)
	{
		for (int32 I = 0; I < Reg->Num(); ++I) { if (Mv.Cat[I] == Cat && Reg->BuildingNames[Reg->BuildingId[I]] == Building && Reg->IsVisibleRecord(I)) { return I; } }
		return -1;
	};
	auto Of = [this](int32 I) { FHabershamHit H; H.Record = I; H.At = ThingAt(I).Center; return H; };
	/** Moves something as the keys would, without them. */
	auto Move = [this](const FHabershamMoves::FPick& P, const FVector& By, double Turn) { PickUp(P); Mv.bFollow = false; Mv.Shift = By; Mv.TurnBy = Turn; ShowMove(true); PutDown(); };
	static int32 Mirror = -1, Wall = -1;
	static FVector Start, By, Spot;
	static FHabershamMoves::FPick P;
	const FVector Up(0, 1, 0);
	switch (TestStep++)
	{
	case 0:
		IFileManager::Get().Delete(*LayoutPath(), false, true, true);
		LoadLayout();
		T = T1;
		bDirty = true;
		TestWait = 10;
		break;
	case 1:
	{
		Check(FString(FreeHelp).Contains(TEXT("G moves things")) && FString(WalkHelp).Contains(TEXT("G moves things")), TEXT("the help says G moves things"));
		Check(FString(ZombieHelp).Contains(TEXT("G sets a charge")) && !FString(ZombieHelp).Contains(TEXT("G moves")), TEXT("in zombie mode it says G sets a charge"));
		Mirror = First(TEXT("mirrors"), TEXT("8"));
		Check(Mirror >= 0, TEXT("there is a mirror"));
		if (Mirror < 0) { EndTest(false); return; }
		const double R = FMath::DegreesToRadians(Reg->RotOf(Mirror));
		Start = Reg->CenterOf(Mirror);
		AimAt(Start, Start + FVector(FMath::Sin(R), 0.0, FMath::Cos(R)) * 1.2);
		TestTap(EKeys::G);
		TestWait = 5;
		break;
	}
	case 2:
		Check(Mv.bOn && InfoText == MoveHelp, TEXT("G turns moving on, with its help"));
		Check(Mv.Aim.Record == Mirror && Mv.Aim.How == EHow::Hung, FString::Printf(TEXT("the mirror is what is aimed at (%s): %s"), Mv.Aim.IsValid() ? *Mv.Cat[Mv.Aim.Record].ToString() : TEXT("nothing"), *DoorHint.Replace(TEXT("\n"), TEXT(" / "))));
		Remember();
		TestTap(EKeys::LeftMouseButton);
		TestWait = 4;
		break;
	case 3:
		Check(Mv.bHeld, TEXT("a click picks it up"));
		Check(Changed().Num() == 0, TEXT("and it stays put until the aim moves"));
		TestTap(EKeys::Right);
		TestWait = 4;
		break;
	case 4: TestTap(EKeys::Right); TestWait = 4; break;
	case 5: TestTap(EKeys::PageUp); TestWait = 4; break;
	case 6:
	{
		const FVector D = Reg->CenterOf(Mirror) - Start;
		Check(FMath::Abs(D.Y - 0.0762) < 1e-4 && FMath::Abs(FMath::Sqrt(D.X * D.X + D.Z * D.Z) - 0.1524) < 1e-4, FString::Printf(TEXT("arrow keys move it 6 in. along and Page Up 3 in. up (%.4f, %.4f, %.4f)"), D.X, D.Y, D.Z));
		TestTap(EKeys::Escape);
		TestWait = 4;
		break;
	}
	case 7:
		Check(!Mv.bHeld && Mv.bOn && Changed().Num() == 0 && NumMoved() == 0, TEXT("Esc puts it back, still in the mode"));
		TestTap(EKeys::LeftMouseButton);
		TestWait = 4;
		break;
	case 8:
		Walker->TurnTo(FMath::RadiansToDegrees(Walker->Yaw) - 10.0, FMath::RadiansToDegrees(Walker->Pitch));
		TestWait = 4;
		break;
	case 9: TestTap(EKeys::LeftMouseButton); TestWait = 4; break;
	case 10:
	{
		const TArray<int32> L = Changed();
		const double R = FMath::DegreesToRadians(TestPlaces[Mirror].Rot);
		const FVector D = Reg->CenterOf(Mirror) - Start;
		Check(!Mv.bHeld && L.Num() == 1 && L[0] == Mirror, FString::Printf(TEXT("following the aim and put down: %d of %d records moved"), L.Num(), Reg->Num()));
		Check(D.Size() > 0.07 && FMath::Abs(D.X * FMath::Sin(R) + D.Z * FMath::Cos(R)) < 0.004, FString::Printf(TEXT("it slid %.3f m along its wall, %.4f m off it"), D.Size(), D.X * FMath::Sin(R) + D.Z * FMath::Cos(R)));
		const FVector N(FMath::Sin(R), 0.0, FMath::Cos(R));
		Check(Reg->Pick(Reg->CenterOf(Mirror) + N, -N, 3.0) == Mirror, TEXT("I inspects it where it is now"));
		By = Reg->CenterOf(Mirror);
		TestKey(EKeys::LeftControl, true);
		TestTap(EKeys::Z);
		TestWait = 4;
		break;
	}
	case 11:
		Check(Changed().Num() == 0 && NumMoved() == 0 && CamViewing < 0, TEXT("Ctrl+Z undoes it (and Z does not open the cameras)"));
		TestTap(EKeys::Y);
		TestWait = 4;
		break;
	case 12:
		TestKey(EKeys::LeftControl, false);
		Check(Reg->CenterOf(Mirror).Equals(By, 1e-6) && Changed().Num() == 1, TEXT("Ctrl+Y does it again"));
		ResetMove(PickFor(Of(Mirror), true));
		Check(Changed().Num() == 0, TEXT("one thing put back where the plans have it"));
		{
			// A deep cabinet looked at from the side: it does not jump when it is picked up.
			int32 Cab = -1;
			FHabershamMoves::FPick C;
			for (int32 I = 0; I < Reg->Num() && Cab < 0; ++I)
			{
				if (Mv.Cat[I] != "cabinets" || !Reg->IsVisibleRecord(I) || Reg->SizeOf(I).Z < 0.28) { continue; }
				C = PickFor(Of(I), true);
				if (C.How != EHow::Hung) { continue; }
				const FVector From = C.Pivot + C.N * 1.2 + C.U * 1.0;
				AimAt(C.Pivot, From);
				const FHabershamHit H = Reg->PickExact(Walker->EyePosition(), Walker->LookVector(), 8.0, [](int32) { return true; });
				if (H.Record == I) { Cab = I; C = PickFor(H, true); }
			}
			Check(Cab >= 0, TEXT("there is a wall cabinet to look at from the side"));
			if (Cab >= 0)
			{
				PickUp(C);
				FollowAim();
				Check(Mv.Shift.IsNearlyZero(1e-6), FString::Printf(TEXT("a cabinet picked up at an angle does not jump (%.3f m)"), Mv.Shift.Size()));
				Walker->TurnTo(FMath::RadiansToDegrees(Walker->Yaw) + 6.0, FMath::RadiansToDegrees(Walker->Pitch));
				FollowAim();
				ShowMove(true);
				Check(Mv.Shift.Size() > 0.07 && FMath::Abs(FVector::DotProduct(Mv.Shift, C.N)) < 0.004, FString::Printf(TEXT("and slides along its wall with the aim (%.3f m, %.4f m off it)"), Mv.Shift.Size(), FVector::DotProduct(Mv.Shift, C.N)));
				CancelMove();
			}
		}
		{
			// A lamp takes its light along.
			int32 Can = -1;
			for (const FFixture& F : Fixtures) { if (Mv.Cat[F.Record] == "electrical_devices" && Reg->SizeOf(F.Record).Y < 0.03) { Can = F.Record; break; } }
			const FHabershamMoves::FPick C = PickFor(Of(Can), true);
			const int32 K = Mv.LampsOf[Can][0];
			const FVector Was = Fixtures[K].At, D(0.3048, 0.0, 0.1524);
			PickUp(C);
			TArray<int32> Runs;
			Mv.Before.Runs.GenerateKeyArray(Runs);
			const int32 Joined = Mv.Pulls.Num(), Islands = RunIslands(Runs);
			Mv.bFollow = false;
			Mv.Shift = D;
			ShowMove(true);
			PutDown();
			Check(C.How == EHow::Ceiling && (Fixtures[K].At - Was).Equals(D, 1e-6), TEXT("a ceiling light takes its light along"));
			Check(Joined > 0 && RunIslands(Runs) == Islands, FString::Printf(TEXT("and stays on its wire: %d ends pulled, %d pieces before and %d after"), Joined, Islands, RunIslands(Runs)));
			UndoMove(false);
		}
		break;
	case 13:
	{
		// The wall with the most different things in it, on a floor of a turned building.
		Remember();
		double Best = -1.0;
		TSet<int32> Seen;
		for (int32 I = 0; I < Reg->Num(); ++I)
		{
			if (Mv.Cat[I] != "wall_framing" || Seen.Contains(I) || Reg->BuildingNames[Reg->BuildingId[I]] != TEXT("8") || Reg->LevelNames[Reg->LevelId[I]] != TEXT("L2")) { continue; }
			const FHabershamMoves::FPick W = PickFor(Of(I), true);
			Seen.Append(W.Own);
			TSet<FName> Kinds;
			for (const int32 J : W.Carried) { Kinds.Add(Mv.Cat[J]); }
			TSet<FName> Pipes;
			for (const auto& R : W.Segs) { Pipes.Add(Mv.Cat[R.Key]); }
			const double Score = Kinds.Num() + 3.0 * Pipes.Num() + (W.HalfU < 4.0 ? 2.0 : 0.0) + (Kinds.Contains("interior_doors") && Kinds.Contains("electrical_trim") && W.NumSegs() > 0 ? 100.0 : 0.0);
			if (Score > Best) { Best = Score; Wall = I; P = W; }
		}
		TMap<FName, int32> Count;
		for (const int32 J : P.Carried) { Count.FindOrAdd(Mv.Cat[J])++; }
		FString Line;
		for (const auto& C : Count) { Line += FString::Printf(TEXT(" %s %d,"), *C.Key.ToString(), C.Value); }
		for (const auto& R : P.Segs) { Line += FString::Printf(TEXT(" %s %d pieces,"), *Mv.Cat[R.Key].ToString(), R.Value.Num()); }
		UE_LOG(LogHabersham, Display, TEXT("  %s %s at %s, across %s: framing %d,%s"), *Reg->Records[Wall]->GetStringField(TEXT("id")), *P.Name, *P.Pivot.ToString(), *P.N.ToString(), P.Own.Num(), *Line);
		Check(Count.Contains("drywall") && Count.Contains("electrical_trim") && Count.Contains("door_frames") && Count.Contains("interior_doors") && P.NumSegs() > 0, TEXT("a wall has its drywall, outlets, a door and the wires or pipes in it"));
		By = P.N * 0.6096;
		PickUp(P);
		TArray<int32> Runs;
		Mv.Before.Runs.GenerateKeyArray(Runs);
		const int32 Islands = RunIslands(Runs), Ends = Mv.Pulls.Num() + Mv.Tees.Num();
		Mv.bFollow = false;
		Mv.Shift = By;
		const double Clock = FPlatformTime::Seconds();
		ShowMove(true);
		const double Ms = (FPlatformTime::Seconds() - Clock) * 1000.0;
		PutDown();
		const TSet<int32> Now(Changed());
		int32 Right = 0;
		for (const TArray<int32>* L : { &P.Own, &P.Carried }) { for (const int32 J : *L) { Right += (ThingAt(J).Center - TestPlaces[J].Center).Equals(By, 1e-6) ? 1 : 0; } }
		int32 Sideways = 0;      // a wall cabinet or a grille on the next wall only touches this one with its end
		for (const int32 J : P.Carried)
		{
			const double R = FMath::DegreesToRadians(ThingAt(J).Rot);
			if ((Mv.Cat[J] == "cabinets" || Mv.Cat[J] == "hvac_equipment") && Reg->SizeOf(J).Z < Reg->SizeOf(J).X * 0.7 && FMath::Abs(FVector::DotProduct(FVector(FMath::Sin(R), 0.0, FMath::Cos(R)), P.N)) < 0.7) { ++Sideways; }
		}
		Check(Sideways == 0, FString::Printf(TEXT("cabinets and grilles on the next wall stay there (%d came along)"), Sideways));
		Check(Right == P.Own.Num() + P.Carried.Num() && Now.Num() == Right, FString::Printf(TEXT("all %d of them moved 2 ft together and nothing else did (%d)"), Right, Now.Num()));
		Check(Ends > 0 && RunIslands(Runs) == Islands, FString::Printf(TEXT("%d places where its runs go on outside it are still joined: %d pieces before, %d after (%.1f ms a step)"), Ends, Islands, RunIslands(Runs), Ms));
		TestStep = 14;
		break;
	}
	case 14:
	{
		// Its door still opens, in the new place.
		int32 Leaf = -1;
		for (const int32 J : P.Carried) { if (Mv.DoorOf.Contains(J)) { Leaf = Mv.DoorOf[J]; } }
		Check(Leaf >= 0, TEXT("its door can open and close"));
		if (Leaf >= 0)
		{
			const double WasOpen = Doors[Leaf].Open;
			Doors[Leaf].Open = 0.0;
			PoseDoor(Doors[Leaf]);
			const FVector C = Reg->CenterOf(Doors[Leaf].Record);
			Doors[Leaf].Open = WasOpen;
			PoseDoor(Doors[Leaf]);
			Check(C.Equals(DoorHome[Leaf].ClosedAt + By, 1e-4), TEXT("closed, it stands in the moved frame"));
		}
		// The timeline.
		T = T0;
		bDirty = true;
		TestWait = 4;
		break;
	}
	case 15:
	{
		int32 Shown = 0;
		for (const int32 J : P.Own) { Shown += Reg->IsVisibleRecord(J) ? 1 : 0; }
		Check(Shown == 0, TEXT("on the first day the moved wall is not built"));
		T = T1;
		bDirty = true;
		TestWait = 4;
		break;
	}
	case 16:
	{
		int32 Shown = 0;
		for (const int32 J : P.Own) { Shown += Reg->IsVisibleRecord(J) && (ThingAt(J).Center - TestPlaces[J].Center).Equals(By, 1e-6) ? 1 : 0; }
		Check(Shown == P.Own.Num(), TEXT("on the last day it is, where it was moved to"));
		// Saved, forgotten, read again.
		const int32 Things = Mv.Moved.Num(), Runs = Mv.Rerun.Num();
		TArray<FHabershamPlace> Then;
		for (int32 I = 0; I < Reg->Num(); ++I) { Then.Add(ThingAt(I)); }
		TMap<int32, TArray<FHabershamSeg>> Segs;
		for (const int32 I : Mv.Rerun) { Segs.Add(I, TArray<FHabershamSeg>(Reg->RunNow(I))); }
		ResetAllMoves(false);
		Check(NumMoved() == 0 && Changed().Num() == 0, TEXT("everything can be put back"));
		LoadLayout();
		int32 Off = 0;
		for (int32 I = 0; I < Reg->Num(); ++I) { Off += ThingAt(I).Same(Then[I]) ? 0 : 1; }
		for (const auto& S : Segs)
		{
			const TArray<FHabershamSeg>& Now = Reg->RunNow(S.Key);
			if (Now.Num() != S.Value.Num()) { ++Off; continue; }
			for (int32 K = 0; K < Now.Num(); ++K) { Off += Now[K].Same(S.Value[K]) ? 0 : 1; }
		}
		Check(Things > 0 && Runs > 0 && Mv.Moved.Num() == Things && Mv.Rerun.Num() == Runs && Off == 0, FString::Printf(TEXT("the layout file brings it all back: %d things and %d runs, %d wrong"), Things, Runs, Off));
		// Walking: the wall is where it was moved to and no longer where it was.
		BuildCollision();
		auto Hits = [&](const FVector& At)
		{
			int32 N = 0;
			for (const int32 J : P.Own)
			{
				FHitResult H;
				const FVector C = TestPlaces[J].Center + At, D = P.N * (P.HalfN + 0.15);
				N += GetWorld()->LineTraceSingleByChannel(H, HabershamCoords::ToUE(C - D), HabershamCoords::ToUE(C + D), ECC_Visibility) ? 1 : 0;
			}
			return N;
		};
		const int32 There = Hits(By), Here2 = Hits(FVector::ZeroVector);
		Check(There == P.Own.Num() && Here2 < P.Own.Num() / 2 + 1, FString::Printf(TEXT("you bump into it there (%d of %d) and not here (%d)"), There, P.Own.Num(), Here2));
		{
			// A second wall on the same pipes or wires: the first goes home alone, and nothing comes apart.
			FHabershamMoves::FPick W;
			for (int32 I = 0; I < Reg->Num() && !W.IsValid(); ++I)
			{
				if (Mv.Cat[I] != "wall_framing" || P.Own.Contains(I) || Reg->BuildingId[I] != Reg->BuildingId[Wall] || Reg->LevelId[I] != Reg->LevelId[Wall]) { continue; }
				const FHabershamMoves::FPick C = PickFor(Of(I), true);
				bool bShares = false;
				for (const auto& R : C.Segs) { bShares |= P.Segs.Contains(R.Key); }
				if (bShares && !C.Carried.ContainsByPredicate([&](int32 J) { return P.Carried.Contains(J); })) { W = C; }
			}
			Check(W.IsValid(), TEXT("there is a second wall on the same runs"));
			if (W.IsValid())
			{
				Move(W, W.N * 0.3048, 0.0);
				const TArray<int32> Both = Mv.Rerun.Array();
				const int32 Joined = RunIslands(Both);
				ResetMove(PickFor(Of(Wall), true));
				int32 Home = 0, Kept = 0;
				for (const int32 J : P.Own) { Home += ThingAt(J).Same(TestPlaces[J]) ? 1 : 0; }
				for (const int32 J : W.Own) { Kept += (ThingAt(J).Center - TestPlaces[J].Center).Equals(W.N * 0.3048, 1e-6) ? 1 : 0; }
				Check(Home == P.Own.Num() && Kept == W.Own.Num() && RunIslands(Both) <= Joined, FString::Printf(TEXT("one of two moved walls put back: %d of %d home, %d of %d of the other stayed, %d pieces of run before and %d after"), Home, P.Own.Num(), Kept, W.Own.Num(), Joined, RunIslands(Both)));
			}
			ResetAllMoves();
			// A tree stays where it was moved to when the weather is put back.
			int32 Tree = -1;
			for (int32 I = 0; I < Reg->Num() && Tree < 0; ++I) { if (Mv.Cat[I] == "landscape" && Reg->CanPlace(I) && Reg->SizeOf(I).Y > 1.5 && Reg->SizeOf(I).Y >= 2.0 * Reg->SizeOf(I).X) { Tree = I; } }
			if (Tree >= 0)
			{
				Move(PickFor(Of(Tree), true), FVector(3.0, 0.0, 0.0), 0.0);
				Weather->Reset();
				Check(FMath::Abs(Reg->CenterOf(Tree).X - TestPlaces[Tree].Center.X - 3.0) < 1e-4, TEXT("a moved tree stays there when the weather clears"));
				ResetAllMoves();
			}
		}
		// Turned a quarter and back again.
		Move(PickFor(Of(Wall), true), FVector::ZeroVector, 90.0);
		Check(FMath::Abs(FMath::FindDeltaAngleDegrees(TestPlaces[Wall].Rot, Reg->RotOf(Wall)) - 90.0) < 1e-3, TEXT("R turns the wall 90 degrees"));
		UndoMove(false);
		ResetAllMoves();
		Check(NumMoved() == 0 && Changed().Num() == 0, TEXT("and all of it goes back"));
		TestPatches();
		Remember();
		break;
	}
	case 17:
	{
		// Each kind of run: two bends, the part between them moved, and nothing comes apart.
		for (const TCHAR* Cat : { TEXT("plumbing_rough"), TEXT("hvac_rough"), TEXT("electrical_rough"), TEXT("sprinkler_piping"), TEXT("under_slab_plumbing") })
		{
			int32 I = -1, Seg = -1;
			double Long = 0.0;
			for (int32 J = 0; J < Reg->Num(); ++J)
			{
				if (Mv.Cat[J] != Cat || Reg->BuildingNames[Reg->BuildingId[J]] != TEXT("8")) { continue; }
				const TArray<FHabershamSeg>& Segs = Reg->RunNow(J);
				for (int32 K = 0; K < Segs.Num(); ++K) { const double L = FVector::Dist(Segs[K].P, Segs[K].Q); if (Segs[K].Kind != 2 && L > Long && FMath::Abs(Segs[K].P.Y - Segs[K].Q.Y) < 0.1 * L) { Long = L; I = J; Seg = K; } }
			}
			if (I < 0) { Check(false, FString::Printf(TEXT("%s: no level piece"), Cat)); continue; }
			const int32 Before = RunIslands({ I });
			FHabershamHit H;
			H.Record = I;
			H.Seg = Seg;
			const FHabershamSeg S = Reg->RunNow(I)[Seg];
			H.At = FMath::Lerp(S.P, S.Q, 2.0 / 3.0);
			AddBend(PickFor(H, true));
			H.At = FMath::Lerp(S.P, S.Q, 1.0 / 3.0);
			AddBend(PickFor(H, true));
			H.Seg = Reg->RunNow(I).Num() - 1;      // the middle
			H.At = (S.P + S.Q) * 0.5;
			const FHabershamMoves::FPick M = PickFor(H, true);
			Move(M, M.N * 0.3048 + Up * -0.1524, 0.0);
			const FHabershamSeg Now = Reg->RunNow(I)[H.Seg];
			const int32 After = RunIslands({ I });
			Check(((Now.P + Now.Q) * 0.5 - H.At).Equals(M.N * 0.3048 + Up * -0.1524, 1e-3) && After <= Before && Mv.Pulls.Num() >= 2,
				FString::Printf(TEXT("%s, %.1f m: the middle third moved, %d ends pulled along, %d pieces before and %d after"), Cat, Long, Mv.Pulls.Num(), Before, After));
			for (int32 K = 0; K < 3; ++K) { UndoMove(false); }
			Check(!Reg->IsRunChanged(I), FString::Printf(TEXT("%s: undone"), Cat));
		}
		{
			// A patio door: its working leaf is a record of its own, and the fixed one has its own collision.
			int32 Leaf = -1;
			for (const auto& L : Reg->LeafOf) { if (Reg->IsVisibleRecord(L.Key) && Mv.DoorOf.Contains(L.Value)) { Leaf = L.Value; break; } }
			Check(Leaf >= 0, TEXT("there is a patio door that opens"));
			if (Leaf >= 0)
			{
				const int32 Frame = Reg->DoorOf[Leaf], D = Mv.DoorOf[Leaf];
				const FHabershamMoves::FPick M = PickFor(Of(Leaf), true);
				const FVector To = M.U * 0.3048;
				BuildCollision();
				const int32 K = GlassRecords.Find(Frame);
				FTransform Was, Now;
				const bool bGlass = K >= 0 && FixedGlass->GetInstanceTransform(K, Was, true);
				Move(M, To, 0.0);
				BuildCollision();
				const TArray<int32> L = Changed();
				Check(L.Num() == 2 && L.Contains(Leaf) && L.Contains(Frame) && Doors[D].ClosedAt.Equals(DoorHome[D].ClosedAt + To, 1e-6), FString::Printf(TEXT("a patio door moves with both its leaves and nothing else (%d)"), L.Num()));
				Check(bGlass && FixedGlass->GetInstanceTransform(K, Now, true) && (Now.GetLocation() - Was.GetLocation()).Equals(HabershamCoords::ToUE(To), 0.1), TEXT("and you bump into its glass in the new place"));
				UndoMove(false);
				Check(Changed().Num() == 0, TEXT("undone"));
			}
		}
		SetMoving(false);
		// On foot in front of the mirror, holding it, when zombie mode starts.
		const double R = FMath::DegreesToRadians(Reg->RotOf(Mirror));
		Spot = Reg->CenterOf(Mirror) + FVector(FMath::Sin(R), 0.0, FMath::Cos(R)) * 1.0;
		Walker->SetFeetPosition(FVector(Spot.X, Reg->CenterOf(Mirror).Y - 1.4, Spot.Z));
		Walker->SetFlying(false);
		TestWait = 30;
		break;
	}
	case 18:
		AimAt(Reg->CenterOf(Mirror), Walker->EyePosition());
		TestTap(EKeys::G);
		TestWait = 5;
		break;
	case 19:
		Check(Mv.bOn && !Walker->bFlying && Mv.Aim.Record == Mirror, TEXT("G works on foot too"));
		TestTap(EKeys::LeftMouseButton);
		TestWait = 4;
		break;
	case 20: TestTap(EKeys::Right); TestWait = 4; break;
	case 21:
	{
		const bool bAway = Mv.bHeld && Changed().Num() == 1;
		SetZombieMode(true);
		Check(bAway && !Mv.bOn && !Mv.bHeld && Changed().Num() == 0 && NumMoved() == 0 && !Walker->bEscTaken && !Walker->bArrowsTaken, TEXT("starting zombie mode puts back what is held and ends moving"));
		TestWait = 60;
		break;
	}
	case 22:
		Check(bZombies && Laid.Num() == 0 && InfoText != MoveHelp, TEXT("zombie mode is on"));
		TestTap(EKeys::G);
		TestWait = 6;
		break;
	case 23:
		Check(Laid.Num() == 1 && !Mv.bOn, FString::Printf(TEXT("there G sets a charge (%d) and moves nothing"), Laid.Num()));
		SetZombieMode(false);
		TestWait = 10;
		break;
	case 24:
		Check(Changed().Num() == 0, TEXT("zombie mode off: everything is where it was"));
		TestTap(EKeys::G);
		TestWait = 5;
		break;
	case 25:
	{
		Check(Mv.bOn && Laid.Num() == 0, TEXT("and G moves things again"));
		TestTap(EKeys::Escape);
		TestWait = 5;
		break;
	}
	case 26:
	{
		Check(!Mv.bOn && IsWalkingOrFree() && Walker->bActive && !Walker->bEscTaken, TEXT("Esc ends moving and nothing else"));
		// Zombie mode with a moved layout: the holes and the mending use the new places.
		const FHabershamMoves::FPick W = PickFor(Of(Wall), true);
		Move(W, W.N * 0.6096, 0.0);
		// And one into where a piece of furniture stands.
		ReadFurniture();
		double Least = 1e9;
		FHabershamMoves::FPick Over;
		FVector Into = FVector::ZeroVector;
		for (const FMovablePlace& F : MovablePlaces)
		{
			if (!F.Unit.StartsWith(TEXT("8|")) || MovableKinds[F.Kind].Model != TEXT("dresser")) { continue; }
			for (int32 I = 0; I < Reg->Num(); ++I)
			{
				if (Mv.Cat[I] != "wall_framing" || W.Own.Contains(I) || FMath::Abs(Reg->CenterOf(I).Y - F.At.Y - 1.3) > 0.6 || FVector::Dist2D(HabershamCoords::ToUE(Reg->CenterOf(I)), HabershamCoords::ToUE(F.At)) > 300.0) { continue; }
				const FHabershamMoves::FPick C = PickFor(Of(I), true);
				const FVector D = F.At - C.Pivot;
				const double Off = FVector::DotProduct(D, C.N);
				if (FMath::Abs(FVector::DotProduct(D, C.U)) < C.HalfU && FMath::Abs(Off) < Least) { Least = FMath::Abs(Off); Over = C; Into = C.N * Off; }
			}
		}
		Check(Over.IsValid(), TEXT("there is a wall beside a dresser"));
		if (Over.IsValid()) { Move(Over, Into, 0.0); }
		SetZombieMode(true);
		TestWait = 60;
		break;
	}
	case 27:
	{
		int32 Stands = 0, Aside = 0;
		for (const FMovable& M : Movables)
		{
			if (M.Record >= 0) { continue; }
			++Stands;
			Aside += MovablePlaces.ContainsByPredicate([&](const FMovablePlace& F) { return HabershamCoords::ToUE(F.At).Equals(M.Home, 0.1); }) ? 0 : 1;
		}
		Check(Stands > 0 && (Aside > 0 || Stands < MovablePlaces.Num()) && PiecesInMoved() == 0, FString::Printf(TEXT("furniture makes way for a moved wall: %d of %d pieces there, %d moved aside, %d in a wall"), Stands, MovablePlaces.Num(), Aside, PiecesInMoved()));
		FHabershamHole H;
		H.At = HabershamCoords::ToUE(Reg->CenterOf(Wall));
		H.Normal = HabershamCoords::DirToUE(P.N);
		const FHabershamBreak B = Reg->Break(H);
		Check(B.Any(), FString::Printf(TEXT("a hole in the moved wall: %d studs, %d sheets"), B.Studs, B.Sheets));
		{
			// A hole in a floor cuts a rerouted run in it, and mending joins it again.
			int32 I = -1, Seg = -1;
			double Top = 0.0;
			for (int32 J = 0; J < Reg->Num() && I < 0; ++J)
			{
				if (Mv.Cat[J] != "hvac_rough" && Mv.Cat[J] != "plumbing_rough" && Mv.Cat[J] != "electrical_rough") { continue; }
				const TArray<FHabershamSeg>& S = Reg->RunNow(J);
				for (int32 K = 0; K < S.Num(); ++K)
				{
					if (S[K].Kind != 2 && FVector::Dist(S[K].P, S[K].Q) > 2.5 && FMath::Abs(S[K].P.Y - S[K].Q.Y) < 0.05 && Reg->UpperFloor(HabershamCoords::ToUE((S[K].P + S[K].Q) * 0.5), Top)) { I = J; Seg = K; break; }
				}
			}
			Check(I >= 0, TEXT("there is a run inside an upper floor"));
			if (I >= 0)
			{
				TArray<FHabershamSeg> S = Reg->RunNow(I);
				const FVector D = (S[Seg].Q - S[Seg].P).GetSafeNormal(), Side = FVector(-D.Z, 0.0, D.X) * 0.05;
				S[Seg].P += Side;
				S[Seg].Q += Side;
				const FVector Mid = (S[Seg].P + S[Seg].Q) * 0.5;
				Reg->SetRun(I, S);
				Mv.Rerun.Add(I);
				const int32 Whole = Reg->NumRunParts(I);
				FHabershamHole F;
				F.At = HabershamCoords::ToUE(Mid);
				F.Normal = FVector::UpVector;
				F.Radius = 50.0;
				const bool bFloor = ThroughFloor(F, Top);
				Reg->Break(F);
				const int32 Cut = Reg->NumRunParts(I);
				Check(bFloor && Whole == S.Num() && Cut != Whole && Reg->IsVisibleRecord(I), FString::Printf(TEXT("a hole through a floor cuts a rerouted %s: %d pieces drawn, %d before"), *Mv.Cat[I].ToString(), Cut, Whole));
				Reg->MendBreaks();
				Check(Reg->NumRunParts(I) == Whole, TEXT("mended, it is whole and still rerouted"));
			}
		}
		SetZombieMode(false);
		Check(!Reg->IsBroken() && FMath::Abs((Reg->CenterOf(Wall) - TestPlaces[Wall].Center).Size() - 0.6096) < 1e-6, TEXT("mended, it stands where it was moved to"));
		ResetAllMoves();
		IFileManager::Get().Delete(*LayoutPath(), false, true, true);
		EndTest(TestFailures == 0);
		break;
	}
	default:
		break;
	}
}

/** The gaps a moved wall leaves: closed, in step with the timeline, and gone or back again with undo, putting back and loading. */
void AHabersham4DGameMode::TestPatches()
{
	auto Move = [this](const FHabershamMoves::FPick& W, const FVector& Way) { PickUp(W); Mv.bFollow = false; Mv.Shift = Way; Mv.TurnBy = 0.0; ShowMove(true); PutDown(); };
	auto WallAt = [this](int32 I) { FHabershamHit H; H.Record = I; H.At = ThingAt(I).Center; return PickFor(H, true); };
	/** Looks at every spot that has to be closed from 25 cm in front of it; how many are open. */
	auto Open = [this](bool bLog)
	{
		int32 N = 0;
		for (const FHabershamMoves::FProbe& P : Mv.Probes)
		{
			auto Wanted = [&](int32 J)
			{
				const FName& C = Mv.Cat[J];
				return P.Kind == 0 ? IsWallFace(J) : P.Kind == 1 ? C == "floor_finish" || C == "carpet" : C == "drywall" && Reg->Ceiling[J];
			};
			const FHabershamHit H = Reg->PickExact(P.At + P.Out * 0.25, -P.Out, 0.4, Wanted);
			if (H.Record >= 0 && H.Dist < 0.26) { continue; }
			++N;
			if (bLog && N <= 4) { UE_LOG(LogHabersham, Display, TEXT("    open: kind %d at %s, out %s"), P.Kind, *P.At.ToString(), *P.Out.ToString()); }
		}
		return N;
	};
	auto Spots = [this]() { TArray<FHabershamPlace> L; for (const int32 P : Reg->Patches()) { L.Add(Reg->PlaceOf(P)); } return L; };
	auto SameAs = [&](const TArray<FHabershamPlace>& Was)
	{
		const TArray<FHabershamPlace> L = Spots();
		if (L.Num() != Was.Num()) { return false; }
		for (const FHabershamPlace& A : Was) { if (!L.ContainsByPredicate([&](const FHabershamPlace& B) { return A.Same(B); })) { return false; } }
		return true;
	};

	const int32* Kitchen = RecordById.Find(TEXT("8.L2.wall_framing.0129"));
	const int32* Bedroom = RecordById.Find(TEXT("8.L2.wall_framing.0098"));
	Check(Kitchen && Bedroom && Reg->Patches().Num() == 0, TEXT("no gaps are closed while nothing is moved"));
	if (!Kitchen || !Bedroom) { return; }
	const FHabershamMoves::FPick W = WallAt(*Kitchen);
	Move(W, W.N * 0.4572);
	int32 Kinds[3] = { 0, 0, 0 };
	for (const FHabershamMoves::FProbe& P : Mv.Probes) { ++Kinds[P.Kind]; }
	const TArray<FHabershamPlace> Closed = Spots();
	Check(Closed.Num() > 0 && Kinds[0] >= 9 && Kinds[1] > 0 && Kinds[2] > 0, FString::Printf(TEXT("a kitchen wall moved 18 in.: %d pieces, %d spots to close on walls, %d on the floor, %d on the ceiling"), Closed.Num(), Kinds[0], Kinds[1], Kinds[2]));
	const int32 Left = Open(true);
	Reg->SetPatches({}, {});
	const int32 Without = Open(false);
	Mv.PatchKey = 0;
	PatchWalls();
	Check(Left == 0 && Without > 0 && SameAs(Closed), FString::Printf(TEXT("none of them is open (%d); without the pieces %d are"), Left, Without));
	int32 Far = 0;
	for (const int32 P : Reg->Patches()) { Far += Reg->BuildingId[P] != Reg->BuildingId[*Kitchen] || Reg->LevelId[P] != Reg->LevelId[*Kitchen] || FVector::Dist(Reg->CenterOf(P), W.Pivot) > W.HalfU + 3.0 ? 1 : 0; }
	Check(Far == 0, TEXT("all of them on that floor, beside that wall"));

	// In step with what they are like, day by day.
	int32 Off = 0, Early = 0, Part = 0;
	for (int32 K = 0; K <= 40; ++K)
	{
		Engine.Apply(FMath::Lerp(T0, T1, K / 40.0), Opts);
		int32 Shown = 0;
		for (const int32 P : Reg->Patches()) { const bool bShown = Reg->IsVisibleRecord(P); Shown += bShown ? 1 : 0; Off += bShown != Reg->IsVisibleRecord(Reg->LikeOf(P)) ? 1 : 0; }
		if (K == 0) { Early = Shown; }
		if (Shown > 0 && Shown < Reg->Patches().Num()) { ++Part; }
	}
	Check(Off == 0 && Early == 0, FString::Printf(TEXT("each piece shows on the same days as the one it is like (%d wrong), none on the first day (%d)"), Off, Early));
	Check(Part > 0, FString::Printf(TEXT("they come trade by trade: on %d of 41 days only some are there"), Part));
	Engine.Apply(T, Opts);

	{
		const FHabershamMoves::FProbe* P = Mv.Probes.FindByPredicate([](const FHabershamMoves::FProbe& X) { return X.Kind == 0; });
		const int32 Seen = P ? Reg->Pick(P->At + P->Out * 0.1, -P->Out, 0.3) : -1;
		Check(Seen >= 0 && Seen < Reg->Num() && Mv.Cat[Seen] == "drywall", FString::Printf(TEXT("I on a closed strip says %s"), Seen >= 0 ? *Reg->CategoryLabel(Seen) : TEXT("nothing")));
		if (P)
		{
			// A hole through one, and mended.
			FHabershamHole H;
			H.At = HabershamCoords::ToUE(P->At);
			H.Normal = HabershamCoords::DirToUE(P->Out);
			const FHabershamBreak B = Reg->Break(H);
			int32 Gone = 0, Lost = 0;
			for (const int32 J : Reg->Patches()) { Gone += Reg->IsVisibleRecord(J) ? 0 : 1; }
			for (const int32 J : B.Lost) { Lost += J >= Reg->Num() ? 1 : 0; }
			Reg->MendBreaks();
			Engine.Apply(T, Opts);
			int32 Still = 0;
			for (const int32 J : Reg->Patches()) { Still += Reg->IsVisibleRecord(J) ? 0 : 1; }
			Check(B.Sheets > 0 && Gone > 0 && Lost == 0 && Still == 0, FString::Printf(TEXT("a hole tears a closed strip like any drywall (%d torn), and it is mended with the rest (%d not)"), Gone, Still));
		}
	}

	UndoMove(false);
	Check(Reg->Patches().Num() == 0 && Reg->NumMasked() == 0, TEXT("undo takes them away"));
	UndoMove(true);
	Check(SameAs(Closed), TEXT("doing it again brings them back"));
	ResetAllMoves(false);
	Check(Reg->Patches().Num() == 0 && Reg->NumMasked() == 0, TEXT("so does putting everything back"));
	LoadLayout();
	Check(SameAs(Closed) && Open(false) == 0, TEXT("and the saved layout brings them back"));
	ResetMove(WallAt(*Kitchen));
	Check(Reg->Patches().Num() == 0 && Reg->NumMasked() == 0 && NumMoved() == 0, TEXT("Backspace on the wall takes them away too"));
	Move(W, W.N * 0.4572);
	PickUp(WallAt(*Kitchen));
	const int32 WhileHeld = Reg->Patches().Num();
	CancelMove();
	Check(WhileHeld == 0 && SameAs(Closed), TEXT("in hand the gaps are open; let go, they are closed again"));
	// A second wall of the same apartment as well.
	Move(WallAt(*Bedroom), WallAt(*Bedroom).N * -0.4572);
	Check(Reg->Patches().Num() > Closed.Num() && Open(true) == 0, FString::Printf(TEXT("with a bedroom wall moved as well: %d pieces, none open"), Reg->Patches().Num()));
	ResetAllMoves();

	// Every wall inside this floor of the building, both ways.
	TSet<int32> Seen;
	int32 Tried = 0, Bad = 0, Longer = 0, Shorter = 0, Capped = 0, Kept = 0, Most = 0, NoWall = 0, Stops = 0;
	double Slowest = 0.0;
	for (int32 I = 0; I < Reg->Num(); ++I)
	{
		if (Mv.Cat[I] != "wall_framing" || Seen.Contains(I) || Reg->BuildingId[I] != Reg->BuildingId[*Kitchen] || Reg->LevelId[I] != Reg->LevelId[*Kitchen]) { continue; }
		const FHabershamMoves::FPick A = WallAt(I);
		Seen.Append(A.Own);
		const bool bOutside = A.Carried.ContainsByPredicate([this](int32 J) { return Mv.Cat[J] == "siding" || Mv.Cat[J] == "stucco" || Mv.Cat[J] == "brick_veneer" || Mv.Cat[J] == "wrb"; });
		if (A.How != EHow::Wall || bOutside || A.HalfU < 0.4) { continue; }
		for (const double Way : { 0.4572, -0.4572 })
		{
			Move(A, A.N * Way);
			++Tried;
			Longer += Mv.NumLonger;
			Shorter += Mv.NumShorter;
			Capped += Mv.NumCapped;
			Kept += Mv.NumLeft;
			Most = FMath::Max(Most, Reg->Patches().Num());
			const int32 N = Open(true);
			if (N > 0) { ++Bad; UE_LOG(LogHabersham, Display, TEXT("    %s moved %.2f: %d of %d open"), *Reg->Records[I]->GetStringField(TEXT("id")), Way, N, Mv.Probes.Num()); }
			// You bump into the longer ends.
			if (Mv.NumLonger > 0 && Stops + NoWall < 6)
			{
				BuildCollision();
				for (const int32 P : Reg->Patches())
				{
					if (Mv.Cat[Reg->LikeOf(P)] != "wall_framing" || Reg->SizeOf(P).Y < 2.0) { continue; }
					const double R = FMath::DegreesToRadians(Reg->RotOf(P));
					const FVector D = FVector(FMath::Sin(R), 0.0, FMath::Cos(R)) * 0.3, C = Reg->CenterOf(P);
					FHitResult H;
					(GetWorld()->LineTraceSingleByChannel(H, HabershamCoords::ToUE(C - D), HabershamCoords::ToUE(C + D), ECC_Visibility) ? Stops : NoWall)++;
				}
			}
			const double Clock = FPlatformTime::Seconds();
			Mv.PatchKey = 0;
			PatchWalls();
			Slowest = FMath::Max(Slowest, (FPlatformTime::Seconds() - Clock) * 1000.0);
			ResetAllMoves(false);
		}
	}
	Mv.Done.Reset();
	Check(Tried > 20 && Bad == 0, FString::Printf(TEXT("%d moves of the walls inside this floor, 18 in. each way: %d leave something open"), Tried, Bad));
	UE_LOG(LogHabersham, Display, TEXT("  ends made longer %d, shorter %d, closed off %d, left as they are %d; at most %d pieces, %.1f ms at most"), Longer, Shorter, Capped, Kept, Most, Slowest);
	Check(Longer > 0 && Shorter > 0, TEXT("walls that ran into the moved one reach it again, or are cut off at it"));
	Check(Stops > 0 && NoWall == 0, FString::Printf(TEXT("you bump into the longer ends (%d of %d)"), Stops, Stops + NoWall));
	Check(Slowest < 60.0, FString::Printf(TEXT("working it out takes %.1f ms at most, once for each change"), Slowest));
	Check(Reg->Patches().Num() == 0 && Reg->NumMasked() == 0 && NumMoved() == 0, TEXT("and all of it goes again"));
}
