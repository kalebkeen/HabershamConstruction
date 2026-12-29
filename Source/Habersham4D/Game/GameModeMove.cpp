// Moving things: walls, doors, fixtures, furniture, pipes, wires and ducts. G turns it on and off, walking or flying,
// outside zombie mode (there G sets a charge). What the crosshair is on is outlined with everything that goes with it;
// a click picks it up, it follows the crosshair in steps, another click puts it down. GameModeMoveWalls.cpp has the
// rules (what is a wall, what goes along, where the pipes join); View/ElementsMove.cpp moves the model.
//
// The layout is kept in Documents\Habersham Simulator\layout.json, beside the plan notes, and saved with every change:
// for each moved thing how far it is from where the plans have it, so a newer model moves it too; for each rerouted run
// the pieces that changed, for as long as the model draws that run the same. -layout=<file> uses another file. Tests and
// shot lists start from the plans and never touch the real one.
#include "Game/Habersham4DGameMode.h"
#include "Habersham4D.h"
#include "Data/HabershamCoords.h"
#include "View/ElementsActor.h"
#include "View/WeatherActor.h"
#include "Pawns/WalkPawn.h"
#include "Game/HabershamPlayerController.h"
#include "Components/LineBatchComponent.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonWriter.h"
#include "Serialization/JsonSerializer.h"

const TCHAR* AHabersham4DGameMode::MoveHelp = TEXT("<help>Moving things: put the crosshair on something and click to pick it up; it is outlined in blue, and what goes with it in orange. It follows the crosshair; click again to put it down, right-click or Esc to put it back. Arrow keys nudge it, Page Up and Page Down raise and lower it, X switches between 3 in. and 1/2 in. steps, R turns it 90 degrees and Shift+R 15. B switches between a whole wall with everything in it and one piece of it. U hides the walls and finishes to reach the pipes, wires and ducts; K puts a bend in one where you aim, so a part of it can go another way. Ctrl+Z undoes, Ctrl+Y does it again. Backspace puts what you aim at back where the plans have it, Shift+Backspace twice puts everything back. It is saved as you go. WASD to move, G or Esc when done.</>");

namespace
{
	using EHow = FHabershamMoves::EHow;
	const FVector Up(0.0, 1.0, 0.0);
	constexpr double Step3In = 0.0762, StepHalfIn = 0.0127;

	FQuat About(double Deg) { return FQuat(Up, FMath::DegreesToRadians(Deg)); }
	FVector Turned(const FVector& V, double Deg) { return About(Deg).RotateVector(V); }

	FString Length(double M)
	{
		const double In = FMath::RoundToDouble(FMath::Abs(M) / 0.0254 * 2.0) / 2.0;
		const int32 Ft = (int32)(In / 12.0);
		const double Rest = In - Ft * 12;
		const FString R = FMath::Frac(Rest) > 0.1 ? FString::Printf(TEXT("%.1f in."), Rest) : FString::Printf(TEXT("%d in."), (int32)Rest);
		return Ft > 0 ? FString::Printf(TEXT("%d ft %s"), Ft, *R) : R;
	}

	FString MoveField(const TSharedPtr<FJsonObject>& O, const TCHAR* Key)
	{
		FString S;
		O->TryGetStringField(Key, S);
		return S;
	}

	bool Triple(const TSharedPtr<FJsonObject>& O, const TCHAR* Key, FVector& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
		if (!O->TryGetArrayField(Key, A) || A->Num() < 3) { return false; }
		Out = FVector((*A)[0]->AsNumber(), (*A)[1]->AsNumber(), (*A)[2]->AsNumber());
		return true;
	}

	TArray<TSharedPtr<FJsonValue>> Numbers(std::initializer_list<double> L)
	{
		TArray<TSharedPtr<FJsonValue>> A;
		for (const double D : L) { A.Add(MakeShared<FJsonValueNumber>(D)); }
		return A;
	}

	TArray<TSharedPtr<FJsonValue>> SegOut(int32 Index, const FHabershamSeg& S)
	{
		return Numbers({ (double)Index, (double)S.Kind, S.P.X, S.P.Y, S.P.Z, S.Q.X, S.Q.Y, S.Q.Z, S.R, S.Up.X, S.Up.Y, S.Up.Z, S.W, S.H, S.Ext, S.Color.R, S.Color.G, S.Color.B });
	}

	bool SegIn(const TSharedPtr<FJsonValue>& V, int32& Index, FHabershamSeg& S)
	{
		const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
		if (!V.IsValid() || !V->TryGetArray(A) || A->Num() < 18) { return false; }
		double N[18];
		for (int32 K = 0; K < 18; ++K) { if (!(*A)[K]->TryGetNumber(N[K]) || !FMath::IsFinite(N[K])) { return false; } }
		Index = (int32)N[0];
		S.Kind = (uint8)FMath::Clamp((int32)N[1], 0, 2);
		S.P = FVector(N[2], N[3], N[4]);
		S.Q = FVector(N[5], N[6], N[7]);
		S.R = N[8];
		S.Up = FVector(N[9], N[10], N[11]);
		S.W = N[12];
		S.H = N[13];
		S.Ext = N[14];
		S.Color = FLinearColor(N[15], N[16], N[17]);
		return true;
	}
}

void AHabersham4DGameMode::BuildMoves()
{
	const int32 N = Reg->Num();
	Mv.Cat.SetNum(N);
	TArray<int32> Panes, Blinds;
	for (int32 I = 0; I < N; ++I)
	{
		const FString C = MoveField(Reg->Records[I], TEXT("category"));
		Mv.Cat[I] = FName(*C);
		if (C == TEXT("windows")) { Panes.Add(I); }
		if (C == TEXT("blinds")) { Blinds.Add(I); }
		if (C != TEXT("door_frames") && C != TEXT("riser_door")) { continue; }
		const FString Host = MoveField(Reg->Records[I], TEXT("host_id"));
		const int32* Leaf = Host.IsEmpty() ? nullptr : RecordById.Find(Host);
		if (Leaf == nullptr || *Leaf == I) { continue; }
		Mv.With.FindOrAdd(I).AddUnique(*Leaf);
		Mv.With.FindOrAdd(*Leaf).AddUnique(I);
	}
	for (const int32 W : Panes)
	{
		for (const int32 B : Blinds) { if (Reg->BuildingId[W] == Reg->BuildingId[B] && FVector::Dist(Reg->CenterOf(W), Reg->CenterOf(B)) < 0.3) { Mv.With.FindOrAdd(W).Add(B); } }
	}
	for (const auto& L : Reg->LeafOf)      // a patio door's working leaf is a record beside the one with its frame
	{
		Mv.With.FindOrAdd(L.Key).AddUnique(L.Value);
		Mv.With.FindOrAdd(L.Value).AddUnique(L.Key);
	}
	DoorHome = Doors;
	LampHome = Fixtures;
	CamHome = Cams;
	for (int32 K = 0; K < Doors.Num(); ++K)
	{
		Mv.DoorOf.Add(Doors[K].Record, K);
		Mv.Leaves.Add(Doors[K].Record, Reg->PlaceOf(Doors[K].Record));
	}
	for (int32 K = 0; K < Fixtures.Num(); ++K) { Mv.LampsOf.FindOrAdd(Fixtures[K].Record).Add(K); }
	for (int32 K = 0; K < Cams.Num(); ++K) { Mv.CamsOf.FindOrAdd(Cams[K].Record).Add(K); }
	LoadLayout();
}

FHabershamPlace AHabersham4DGameMode::ThingAt(int32 I) const
{
	const FHabershamPlace* L = Mv.Leaves.Find(I);
	return L ? *L : Reg->PlaceOf(I);
}

FHabershamPlace AHabersham4DGameMode::ThingHome(int32 I) const
{
	const int32* D = Mv.DoorOf.Find(I);
	if (D == nullptr) { return Reg->HomeOf(I); }
	const FDoor& H = DoorHome[*D];
	return { H.OpenAt, H.bDrawnClosed ? H.ClosedRot : H.OpenRot };
}

/** Puts a record somewhere, with whatever keeps its place besides the model: a door's swing, a lamp's light, a camera's view. */
void AHabersham4DGameMode::PlaceThing(int32 I, const FHabershamPlace& To)
{
	const FHabershamPlace H = ThingHome(I);
	const double By = To.Rot - H.Rot;
	auto Map = [&](const FVector& P) { return To.Center + Turned(P - H.Center, By); };
	if (const int32* K = Mv.DoorOf.Find(I))
	{
		const FDoor& Was = DoorHome[*K];
		FDoor& D = Doors[*K];
		D.Hinge = Map(Was.Hinge);
		D.OpenAt = Map(Was.OpenAt);
		D.ClosedAt = Map(Was.ClosedAt);
		D.Inward = Turned(Was.Inward, By);
		D.OpenRot = Was.OpenRot + By;
		D.ClosedRot = Was.ClosedRot + By;
		D.Opening = FBox(ForceInit);
		for (int32 C = 0; C < 8; ++C) { D.Opening += Map(FVector((C & 1) ? Was.Opening.Min.X : Was.Opening.Max.X, (C & 2) ? Was.Opening.Min.Y : Was.Opening.Max.Y, (C & 4) ? Was.Opening.Min.Z : Was.Opening.Max.Z)); }
		Mv.Leaves[I] = To;
		PoseDoor(D);
		bDoorCollisionDirty = true;
	}
	else { Reg->Place(I, To); }
	if (const TArray<int32>* L = Mv.LampsOf.Find(I))
	{
		for (const int32 K : *L) { Fixtures[K].At = Map(LampHome[K].At); Fixtures[K].Aim = Turned(LampHome[K].Aim, By); }
		bLightsDirty = true;
	}
	if (const TArray<int32>* L = Mv.CamsOf.Find(I))
	{
		for (const int32 K : *L) { Cams[K].At = Map(CamHome[K].At); Cams[K].Aim = Turned(CamHome[K].Aim, By); }
		bCamMeshDirty = true;
	}
	if (I == MirrorActive) { SetReflection(-1); }
	if (Weather) { Weather->Replanted(I); }
	if (To.Same(H)) { Mv.Moved.Remove(I); } else { Mv.Moved.Add(I); }
}

// ---------------------------------------------------------------- on and off

void AHabersham4DGameMode::SetMoving(bool bOn)
{
	if (bOn == Mv.bOn || !bReady) { return; }
	if (bOn)
	{
		if (bZombies) { ShowToast(TEXT("Turn zombie mode off to move things")); return; }
		if (Driving >= 0 || bPlansOpen || bNoteOpen) { return; }
		if (CamViewing >= 0) { ViewCamera(-1); }
		if (Walking < 0 && !bRoaming) { EnterFree(true); }
		Mv.bOn = true;
		Mv.bWhole = true;
		Mv.bMouseWas = false;
		Mv.Aim = FHabershamMoves::FPick();
		Mv.AimSerial = -1;
		InfoText = MoveHelp;
		if (!MoveLines)
		{
			MoveLines = NewObject<ULineBatchComponent>(Reg, TEXT("MoveLines"));
			MoveLines->SetupAttachment(Reg->GetRootComponent());
			MoveLines->RegisterComponent();
		}
		ShowToast(TEXT("Moving things: click something to pick it up, G when done"));
	}
	else
	{
		CancelMove();
		Mv.bOn = false;
		Mv.Aim = FHabershamMoves::FPick();
		if (Mv.bHid) { Mv.bHid = false; Opts.bHideWalls = false; bDirty = true; ++PanelSerial; }
		if (InfoText == MoveHelp) { InfoText = Walking < 0 && !bRoaming ? OrbitHelp : Walker->bFlying ? FreeHelp : FootHelp(); }
		if (MoveLines) { MoveLines->Flush(); }
		DoorHint.Empty();
	}
	Walker->bEscTaken = Mv.bOn;
	Walker->bArrowsTaken = false;
}

/** True when it used the key: the rest of the shortcuts then leave it alone. */
bool AHabersham4DGameMode::MoveKeys(AHabershamPlayerController* PC)
{
	auto Pressed = [PC](const FKey& K) { return PC->WasInputKeyJustPressed(K); };
	const bool bShift = PC->IsInputKeyDown(EKeys::LeftShift) || PC->IsInputKeyDown(EKeys::RightShift);
	if (bZombies)      // on foot it sets a charge (GameModeWeapons.cpp)
	{
		if (Pressed(EKeys::G) && IsWalkingOrFree() && Driving < 0 && !OnFootForZombies()) { ShowToast(TEXT("Turn zombie mode off to move things")); }
		return false;
	}
	if (Driving >= 0 || !IsWalkingOrFree()) { return false; }
	if (Pressed(EKeys::G)) { SetMoving(!Mv.bOn); return true; }
	if (!Mv.bOn) { return false; }
	if (PC->IsInputKeyDown(EKeys::LeftControl) || PC->IsInputKeyDown(EKeys::RightControl))
	{
		if (Pressed(EKeys::Z)) { UndoMove(bShift); }
		else if (Pressed(EKeys::Y)) { UndoMove(true); }
		return true;
	}
	if (Pressed(EKeys::Escape)) { if (Mv.bHeld) { CancelMove(); } else { SetMoving(false); Walker->bEscTaken = true; } return true; }      // TickMoves gives Esc back once this press is over: the walker may only see it now
	// The click that takes hold of the mouse does not pick anything up.
	const bool bMouse = PC->IsLookCaptured() || IsTesting();
	const bool bClick = bMouse && Mv.bMouseWas && Pressed(EKeys::LeftMouseButton);
	Mv.bMouseWas = bMouse;
	if (Pressed(EKeys::RightMouseButton) && Mv.bHeld) { CancelMove(); return true; }
	if (bClick)
	{
		if (Mv.bHeld) { PutDown(); }
		else if (Mv.Aim.IsValid()) { PickUp(Mv.Aim); }
		return true;
	}
	if (Pressed(EKeys::X)) { Mv.bFine = !Mv.bFine; ShowToast(Mv.bFine ? TEXT("Steps of 1/2 in.") : TEXT("Steps of 3 in.")); return true; }
	if (Pressed(EKeys::U)) { Opts.bHideWalls = !Opts.bHideWalls; Mv.bHid = Opts.bHideWalls; bDirty = true; ++PanelSerial; ShowToast(Opts.bHideWalls ? TEXT("Walls and finishes hidden") : TEXT("Walls and finishes shown")); return true; }
	if (Mv.bHeld)
	{
		if (Pressed(EKeys::R)) { Mv.TurnBy = FMath::Fmod(Mv.TurnBy + (bShift ? 15.0 : 90.0), 360.0); ShowMove(); return true; }
		const double S = Mv.bFine ? StepHalfIn : Step3In;
		const FVector Right(FMath::Cos(Walker->Yaw), 0.0, -FMath::Sin(Walker->Yaw)), Ahead(-FMath::Sin(Walker->Yaw), 0.0, -FMath::Cos(Walker->Yaw));
		const TPair<FKey, FVector> Ways[] = { { EKeys::Right, Right }, { EKeys::Left, -Right }, { EKeys::Up, Ahead }, { EKeys::Down, -Ahead }, { EKeys::PageUp, Up }, { EKeys::PageDown, -Up } };
		static double Next = 0.0;      // held down, it repeats
		const double Now = GetWorld()->GetRealTimeSeconds();
		for (const TPair<FKey, FVector>& W : Ways)
		{
			const bool bFirst = Pressed(W.Key);
			if (!bFirst && !(PC->IsInputKeyDown(W.Key) && Now >= Next)) { continue; }
			Next = Now + (bFirst ? 0.4 : 0.07);
			NudgeMove(W.Value * S);
			return true;
		}
		return Pressed(EKeys::K) || Pressed(EKeys::B) || Pressed(EKeys::BackSpace);
	}
	if (Pressed(EKeys::R)) { return true; }      // not the picture quality, by mistake
	if (Pressed(EKeys::B)) { Mv.bWhole = !Mv.bWhole; ShowToast(Mv.bWhole ? TEXT("Whole walls, with everything in them") : TEXT("One piece at a time")); return true; }
	if (Pressed(EKeys::K)) { AddBend(Mv.Aim); return true; }
	if (Pressed(EKeys::BackSpace))
	{
		if (!bShift) { ResetMove(Mv.Aim); return true; }
		const double Now = FPlatformTime::Seconds();
		if (NumMoved() == 0) { ShowToast(TEXT("Everything is where the plans have it")); }
		else if (Now < Mv.SureUntil) { Mv.SureUntil = 0.0; ResetAllMoves(); }
		else { Mv.SureUntil = Now + 4.0; ShowToast(TEXT("Shift+Backspace again puts everything back where the plans have it")); }
		return true;
	}
	return false;
}

void AHabersham4DGameMode::TickMoves(float DeltaSeconds)
{
	if (!Mv.bOn)
	{
		const AHabershamPlayerController* PC = Controller();
		if (Walker && Walker->bEscTaken && PC && !PC->WasInputKeyJustPressed(EKeys::Escape)) { Walker->bEscTaken = false; }
		return;
	}
	if (bZombies || Driving >= 0 || CamViewing >= 0 || !IsWalkingOrFree()) { SetMoving(false); return; }
	if (bPlansOpen || bNoteOpen || Walker->bHold) { return; }
	if (InfoText == FreeHelp || InfoText == WalkHelp) { InfoText = MoveHelp; }      // V, in between
	if (Mv.bHeld)
	{
		if (Mv.bFollow) { FollowAim(); }
		ShowMove();
	}
	else
	{
		const FHabershamHit H = Reg->PickExact(Walker->EyePosition(), Walker->LookVector(), Walker->bFlying ? 40.0 : 8.0, [](int32) { return true; });
		if (H.Record != Mv.Aim.Record || H.Seg != Mv.Aim.Seg || Mv.bAimWhole != Mv.bWhole || Mv.AimSerial != Mv.Serial || FVector::Dist(H.At, Mv.Aim.At) > 0.02)
		{
			Mv.Aim = PickFor(H, Mv.bWhole);
			Mv.bAimWhole = Mv.bWhole;
			Mv.AimSerial = Mv.Serial;
		}
	}
	Walker->bArrowsTaken = Mv.bHeld;
	DoorHint = MoveLine();
	DrawMove();
}

FString AHabersham4DGameMode::MoveLine() const
{
	if (Mv.bHeld)
	{
		FString S = Mv.Held.Name;
		const FVector& D = Mv.Shift;
		TArray<FString> By;
		const double Flat = FMath::Sqrt(D.X * D.X + D.Z * D.Z), Deg = FMath::UnwindDegrees(Mv.Turn + Mv.TurnBy);
		if (Flat > 0.001) { By.Add(Length(Flat)); }
		if (FMath::Abs(D.Y) > 0.001) { By.Add(Length(D.Y) + (D.Y > 0 ? TEXT(" up") : TEXT(" down"))); }
		if (FMath::Abs(Deg) > 0.1) { By.Add(FString::Printf(TEXT("turned %.0f\u00B0"), FMath::Abs(Deg))); }
		S += TEXT("\n") + (By.Num() ? TEXT("Moved ") + FString::Join(By, TEXT(", ")) : FString(TEXT("Not moved yet")));
		return S + FString::Printf(TEXT("\nClick   put it down      Right-click   put it back      Arrows, Page Up, Page Down   nudge %s      X   step      R   turn"), Mv.bFine ? TEXT("1/2 in.") : TEXT("3 in."));
	}
	if (!Mv.Aim.IsValid()) { return TEXT("Aim at something to move it      U   hide the walls      Ctrl+Z   undo      G   done"); }
	FString S = Mv.Aim.Name;
	int32 Things = 0;
	for (const int32 I : Mv.Aim.Carried) { static const TSet<FName> Skin = { "drywall", "wall_insulation", "wrb", "siding", "stucco", "brick_veneer", "baseboard", "base_shoe" }; Things += Skin.Contains(Mv.Cat[I]) ? 0 : 1; }
	if (Mv.Aim.How == EHow::Wall)
	{
		S += FString::Printf(TEXT("\nwith %d thing%s in and on it"), Things, Things == 1 ? TEXT("") : TEXT("s"));
		if (const int32 N = Mv.Aim.NumSegs()) { S += FString::Printf(TEXT(" and %d piece%s of pipe, wire and duct"), N, N == 1 ? TEXT("") : TEXT("s")); }
	}
	S += TEXT("\nClick   pick it up");
	if (Mv.Aim.How == EHow::Run) { S += TEXT("      K   put a bend here"); }
	else { S += Mv.bWhole ? TEXT("      B   one piece only") : TEXT("      B   the whole wall"); }
	bool bMoved = Mv.Aim.Segs.Num() > 0 && Reg->IsRunChanged(Mv.Aim.Segs.CreateConstIterator().Key());
	for (const int32 I : Mv.Aim.Own) { bMoved |= Mv.Moved.Contains(I); }
	return bMoved ? S + TEXT("      Backspace   back to the plans") : S;
}

// ---------------------------------------------------------------- picking up, moving, putting down

void AHabersham4DGameMode::PickUp(const FHabershamMoves::FPick& Pick)
{
	if (!Pick.IsValid() || Mv.bHeld) { return; }
	Mv.Held = Pick;
	Mv.bHeld = true;
	Mv.bFollow = true;
	Mv.Shift = Mv.AppliedShift = FVector::ZeroVector;
	Mv.Turn = Mv.TurnBy = Mv.AppliedTurn = 0.0;
	Mv.Reach = FMath::Max(0.3, FVector::Dist(Walker->EyePosition(), Pick.At));
	Mv.Grip = Pick.At;
	if (Pick.How == EHow::Hung)
	{
		const FHabershamHit H = Reg->PickExact(Walker->EyePosition(), Walker->LookVector(), 15.0, [this, &Pick](int32 J) { return IsWallFace(J) && !Pick.Carried.Contains(J); });
		if (H.Record >= 0 && FMath::Abs(FVector::DotProduct(H.At - Pick.Pivot, Pick.N) + Pick.Off) < 0.02) { Mv.Grip = H.At; }      // on its own wall
	}
	// The gaps are open again while a wall is in hand.
	if (Pick.How == EHow::Wall || Pick.Own.ContainsByPredicate([this](int32 I) { return Mv.Cat[I] == "wall_framing"; })) { PatchWalls(true); }
	FindJoints();
	Mv.Before = FHabershamMoves::FState();
	for (const TArray<int32>* L : { &Mv.Held.Own, &Mv.Held.Carried }) { for (const int32 I : *L) { Mv.Before.Places.Add(I, ThingAt(I)); } }
	TSet<int32> Runs;
	for (const auto& P : Mv.Held.Segs) { Runs.Add(P.Key); }
	for (const FHabershamMoves::FPull& P : Mv.Pulls) { Runs.Add(P.Stays.Record); }
	for (const int32 I : Runs) { Mv.Before.Runs.Add(I, TArray<FHabershamSeg>(Reg->RunNow(I))); }
}

/** Where the crosshair would have it, in whole steps. */
void AHabersham4DGameMode::FollowAim()
{
	const FHabershamMoves::FPick& P = Mv.Held;
	const double Step = Mv.bFine ? StepHalfIn : Step3In;
	auto Snap = [Step](double V) { return FMath::RoundToDouble(V / Step) * Step; };
	const FVector Eye = Walker->EyePosition(), Dir = Walker->LookVector();
	const FVector D = Eye + Dir * Mv.Reach - P.At;
	const double Du = Snap(FVector::DotProduct(D, P.U)), Dn = Snap(FVector::DotProduct(D, P.N)), Dy = Snap(D.Y);
	switch (P.How)
	{
	case EHow::Wall: Mv.Shift = P.N * Dn; break;
	case EHow::InWall: Mv.Shift = P.U * Du + Up * (Mv.Cat[P.Record] == "windows" ? Dy : 0.0); break;
	case EHow::Run:
	{
		const FHabershamSeg& S = Mv.Before.Runs[P.Record][P.Seg];
		if (S.Kind == 2) { Mv.Shift = P.U * Du + P.N * Dn + Up * Dy; }
		else if (FMath::Abs(S.Q.Y - S.P.Y) > 0.9 * FVector::Dist(S.P, S.Q)) { Mv.Shift = P.U * Du + P.N * Dn; }
		else { Mv.Shift = P.N * Dn + Up * Dy; }
		break;
	}
	case EHow::Hung:
	{
		// Onto the wall that is looked at, its back to it.
		auto Face = [&](int32 J) { return IsWallFace(J) && !P.Carried.Contains(J); };
		const FHabershamHit H = Reg->PickExact(Eye, Dir, 15.0, Face);
		if (H.Record < 0) { break; }
		const FVector Size = Reg->SizeOf(H.Record);
		FVector N = Turned(Size.X < Size.Z ? FVector(1, 0, 0) : FVector(0, 0, 1), Reg->RotOf(H.Record));
		if (FVector::DotProduct(N, Dir) > 0.0) { N = -N; }
		const FVector U(N.Z, 0.0, -N.X), C0 = Mv.Before.Places[P.Record].Center;
		const double Half = Size.X < Size.Z ? Size.X * 0.5 : Size.Z * 0.5;
		const FVector OnFace = Reg->CenterOf(H.Record) + N * Half;
		// As far beside the point looked at as when it was picked up, on this wall or another.
		const double Along = FVector::DotProduct(C0, U) + Snap(FVector::DotProduct(H.At - C0, U) + FVector::DotProduct(C0 - Mv.Grip, P.U));
		FVector C = U * Along + N * (FVector::DotProduct(OnFace, N) + P.Off);
		C.Y = C0.Y + Snap(H.At.Y - Mv.Grip.Y);
		Mv.Turn = FMath::RadiansToDegrees(FMath::Atan2(P.N.Z * N.X - P.N.X * N.Z, FVector::DotProduct(P.N, N)));
		if (FMath::Abs(Mv.Turn) < 0.05) { Mv.Turn = 0.0; }
		Mv.Shift = C - C0;
		if (Mv.Shift.Size() < 0.004) { Mv.Shift = FVector::ZeroVector; }      // the same wall: where it was
		break;
	}
	default: Mv.Shift = P.U * Du + P.N * Dn; break;
	}
}

void AHabersham4DGameMode::NudgeMove(const FVector& By)
{
	if (!Mv.bHeld) { return; }
	Mv.bFollow = false;
	if (FMath::Abs(By.Y) > 0.5 * By.Size()) { Mv.Shift += By; ShowMove(); return; }
	// Along the thing's own lines, whichever is nearer to the way asked for.
	const double Deg = Mv.Turn + Mv.TurnBy;
	const FVector U = Turned(Mv.Held.U, Deg), N = Turned(Mv.Held.N, Deg);
	const double A = FVector::DotProduct(By, U), B = FVector::DotProduct(By, N);
	Mv.Shift += FMath::Abs(A) > FMath::Abs(B) ? U * (FMath::Sign(A) * By.Size()) : N * (FMath::Sign(B) * By.Size());
	ShowMove();
}

/** Draws what is held where it is now, always from how it stood when it was picked up. */
void AHabersham4DGameMode::ShowMove(bool bForce)
{
	const double Deg = Mv.Turn + Mv.TurnBy;
	if (!Mv.bHeld || (!bForce && Mv.Shift.Equals(Mv.AppliedShift, 1e-6) && Deg == Mv.AppliedTurn)) { return; }
	Mv.AppliedShift = Mv.Shift;
	Mv.AppliedTurn = Deg;
	const FQuat Q = About(Deg);
	auto Map = [&](const FVector& P) { return Mv.Held.Pivot + Q.RotateVector(P - Mv.Held.Pivot) + Mv.Shift; };
	for (const auto& P : Mv.Before.Places) { PlaceThing(P.Key, { Map(P.Value.Center), P.Value.Rot + Deg }); }
	TMap<int32, TArray<FHabershamSeg>> Runs = Mv.Before.Runs;
	for (const auto& P : Mv.Held.Segs)
	{
		for (const int32 K : P.Value)
		{
			FHabershamSeg& S = Runs[P.Key][K];
			S.P = Map(S.P);
			S.Q = Map(S.Q);
			S.Up = Q.RotateVector(S.Up);
		}
	}
	// A joining piece, up or down first and then across, as thick as what it joins.
	auto Join = [&](int32 Record, const FHabershamSeg& Like, const FVector& From, const FVector& To)
	{
		const FVector Corner(From.X, To.Y, From.Z);
		const FVector Ends[3] = { From, Corner, To };
		for (int32 K = 0; K < 2; ++K)
		{
			if (FVector::Dist(Ends[K], Ends[K + 1]) < 0.001) { continue; }
			FHabershamSeg S = Like;
			S.P = Ends[K];
			S.Q = Ends[K + 1];
			S.Ext = S.Kind == 0 ? S.R : FMath::Min(S.W, S.H) * 0.5;
			if (S.Kind != 0)
			{
				const FVector Way = (Like.Q - Like.P).GetSafeNormal();
				S.Up = K == 0 ? (FMath::Abs(Way.Y) < 0.9 ? FVector(Way.X, 0.0, Way.Z).GetSafeNormal() : Like.Up) : Up;
				S.Kind = 1;
			}
			Runs[Record].Add(S);
		}
	};
	for (const FHabershamMoves::FPull& P : Mv.Pulls)
	{
		FHabershamSeg S = Runs[P.Stays.Record][P.Stays.Seg];
		const FVector At = P.bAtQ ? S.Q : S.P, Far = P.bAtQ ? S.P : S.Q, To = Map(At);
		const FVector X = (At - Far).GetSafeNormal();
		const double L = FMath::Max(FVector::Dist(At, Far) + FVector::DotProduct(To - At, X), FMath::Min(P.Keep, FVector::Dist(At, Far)));
		const FVector End = Far + X * L;
		(P.bAtQ ? S.Q : S.P) = End;
		Runs[P.Stays.Record][P.Stays.Seg] = S;
		Join(P.Stays.Record, S, End, To);
	}
	for (const FHabershamMoves::FTee& E : Mv.Tees)
	{
		const FHabershamSeg S = Runs.Contains(E.Stays.Record) ? Runs[E.Stays.Record][E.Stays.Seg] : Reg->RunNow(E.Stays.Record)[E.Stays.Seg];
		const FHabershamSeg Like = Runs[E.Moves.Record][E.Moves.Seg];
		const FVector To = Map(E.At);
		FVector On = E.At;
		if (S.Kind != 2)      // the branch slides along what it comes off
		{
			const FVector X = (S.Q - S.P).GetSafeNormal();
			const double At = FVector::DotProduct(E.At - S.P, X);
			On += X * (FMath::Clamp(At + FVector::DotProduct(To - E.At, X), 0.0, FVector::Dist(S.P, S.Q)) - At);
		}
		Join(E.Moves.Record, Like, On, To);
	}
	for (const auto& P : Runs)
	{
		Reg->SetRun(P.Key, P.Value);
		if (Reg->IsRunChanged(P.Key)) { Mv.Rerun.Add(P.Key); } else { Mv.Rerun.Remove(P.Key); }
	}
	Reg->Flush();
}

void AHabersham4DGameMode::PutDown(const FString& What)
{
	if (!Mv.bHeld) { return; }
	const FString Name = What.IsEmpty() ? Mv.Held.Name : What;
	const bool bMoved = !Mv.AppliedShift.IsNearlyZero(1e-6) || FMath::Abs(FMath::UnwindDegrees(Mv.AppliedTurn)) > 1e-4;
	if (!bMoved) { CancelMove(); return; }
	Mv.bHeld = false;
	Remember(Mv.Before, Name);
}

void AHabersham4DGameMode::CancelMove()
{
	if (!Mv.bHeld) { return; }
	Mv.bHeld = false;
	SetLayout(Mv.Before);
	++Mv.Serial;
}

void AHabersham4DGameMode::SetLayout(const FHabershamMoves::FState& To)
{
	for (const auto& P : To.Places) { PlaceThing(P.Key, P.Value); }
	for (const auto& P : To.Runs)
	{
		Reg->SetRun(P.Key, P.Value);
		if (Reg->IsRunChanged(P.Key)) { Mv.Rerun.Add(P.Key); } else { Mv.Rerun.Remove(P.Key); }
	}
	PatchWalls();
	Reg->Flush();
}

/** A change was made: Before is how those things stood. */
void AHabersham4DGameMode::Remember(const FHabershamMoves::FState& Before, const FString& What)
{
	FHabershamMoves::FStep S;
	S.Before = Before;
	S.What = What;
	for (const auto& P : Before.Places) { S.After.Places.Add(P.Key, ThingAt(P.Key)); }
	for (const auto& P : Before.Runs) { S.After.Runs.Add(P.Key, TArray<FHabershamSeg>(Reg->RunNow(P.Key))); }
	Mv.Done.Add(MoveTemp(S));
	if (Mv.Done.Num() > 100) { Mv.Done.RemoveAt(0); }
	Mv.Undone.Reset();
	PatchWalls();
	AfterMove();
}

void AHabersham4DGameMode::AfterMove()
{
	++Mv.Serial;
	bLightsDirty = true;
	bDoorCollisionDirty = true;
	SetReflection(-1);
	if ((Walking >= 0 || bRoaming) && !Walker->bFlying) { BuildCollision(); }
	else { CollisionT = -1.0; }      // built when somebody lands
	if (!SaveLayout()) { ShowToast(TEXT("Could not save the layout to ") + LayoutPath()); }
}

void AHabersham4DGameMode::UndoMove(bool bRedo)
{
	if (Mv.bHeld) { CancelMove(); return; }
	TArray<FHabershamMoves::FStep>& From = bRedo ? Mv.Undone : Mv.Done;
	if (From.Num() == 0) { ShowToast(bRedo ? TEXT("Nothing to do again") : TEXT("Nothing to undo")); return; }
	const FHabershamMoves::FStep S = From.Pop();
	SetLayout(bRedo ? S.After : S.Before);
	(bRedo ? Mv.Done : Mv.Undone).Add(S);
	ShowToast((bRedo ? TEXT("Done again: ") : TEXT("Undone: ")) + S.What);
	AfterMove();
}

void AHabersham4DGameMode::AddBend(const FHabershamMoves::FPick& P)
{
	if (P.How != EHow::Run || !P.IsValid()) { ShowToast(TEXT("Aim at a pipe, wire or duct to put a bend in it")); return; }
	TArray<FHabershamSeg> Segs = Reg->RunNow(P.Record);
	FHabershamSeg A = Segs[P.Seg];
	const FVector X = (A.Q - A.P).GetSafeNormal();
	const double L = FVector::Dist(A.P, A.Q), At = FVector::DotProduct(P.At - A.P, X);
	if (A.Kind == 2 || At < 0.05 || At > L - 0.05) { ShowToast(TEXT("Too close to its end for a bend")); return; }
	FHabershamMoves::FState Before;
	Before.Runs.Add(P.Record, Segs);
	FHabershamSeg B = A;
	A.Q = B.P = A.P + X * At;
	Segs[P.Seg] = A;
	Segs.Add(B);
	Reg->SetRun(P.Record, Segs);
	Mv.Rerun.Add(P.Record);
	Reg->Flush();
	Remember(Before, TEXT("a bend"));
	ShowToast(TEXT("A bend: now move either side of it"));
}

/** Whether something moved, but not part of this, touches what was changed on these runs. */
bool AHabersham4DGameMode::OthersOn(const TSet<int32>& Runs, const FHabershamMoves::FPick& P)
{
	TArray<FBox> Changed;
	for (const int32 I : Runs)
	{
		if (!Reg->IsRunChanged(I)) { continue; }
		const TArray<FHabershamSeg> Home = Reg->HomeRun(I), Now = Reg->RunNow(I);
		for (int32 K = 0; K < Now.Num(); ++K) { if (K >= Home.Num() || !Now[K].Same(Home[K])) { Changed.Add(FBox(Now[K].P.ComponentMin(Now[K].Q), Now[K].P.ComponentMax(Now[K].Q)).ExpandBy(0.05)); } }
	}
	if (Changed.Num() == 0) { return false; }
	const TSet<int32> Mine(P.Own), Along(P.Carried);
	for (const int32 I : Mv.Moved)
	{
		if (Mine.Contains(I) || Along.Contains(I)) { continue; }
		for (const FBox& B : Changed) { if (B.Intersect(Reg->Boxes[I])) { return true; } }
	}
	return false;
}

void AHabersham4DGameMode::ResetMove(const FHabershamMoves::FPick& P)
{
	if (!P.IsValid()) { return; }
	FHabershamMoves::FState Before, Home;
	for (const TArray<int32>* L : { &P.Own, &P.Carried }) { for (const int32 I : *L) { if (Mv.Moved.Contains(I)) { Before.Places.Add(I, ThingAt(I)); Home.Places.Add(I, ThingHome(I)); } } }
	// The runs that were pulled along are found as if it were picked up again.
	const FHabershamMoves::FPick Kept = Mv.Held;
	Mv.Held = P;
	FindJoints();
	TSet<int32> Runs;
	for (const auto& R : Mv.Held.Segs) { Runs.Add(R.Key); }
	for (const FHabershamMoves::FPull& L : Mv.Pulls) { Runs.Add(L.Stays.Record); }
	Mv.Held = Kept;
	for (const int32 I : Runs) { if (Reg->IsRunChanged(I)) { Before.Runs.Add(I, TArray<FHabershamSeg>(Reg->RunNow(I))); Home.Runs.Add(I, TArray<FHabershamSeg>(Reg->HomeRun(I))); } }
	if (Before.Places.Num() + Before.Runs.Num() == 0) { ShowToast(TEXT("That is where the plans have it")); return; }
	// One run serves a whole apartment: with something else on it that was moved as well, it cannot simply go home.
	if (OthersOn(Runs, P))
	{
		if (Before.Places.Num() == 0) { ShowToast(TEXT("Something else that was moved is joined to it: put that back first, or use Ctrl+Z")); return; }
		const int32* Mine = P.Own.FindByPredicate([this](int32 I) { return Mv.Moved.Contains(I); });
		if (Mine == nullptr)      // only something on it was moved
		{
			Before.Runs.Reset();
			Home.Runs.Reset();
			SetLayout(Home);
			Remember(Before, P.Name + TEXT(", put back"));
			ShowToast(P.Name + TEXT(": back where the plans have it"));
			return;
		}
		// So this one is moved back like anything else, and its pipes and wires stay joined.
		const int32 First = *Mine;
		const FHabershamPlace Now = ThingAt(First), To = ThingHome(First);
		FHabershamMoves::FPick Back = P;
		Back.Carried.RemoveAll([this](int32 I) { return !Mv.Moved.Contains(I); });
		Back.Own.RemoveAll([this](int32 I) { return !Mv.Moved.Contains(I); });
		PickUp(Back);
		Mv.bFollow = false;
		Mv.TurnBy = FMath::UnwindDegrees(To.Rot - Now.Rot);
		Mv.Shift = To.Center - Back.Pivot - About(Mv.TurnBy).RotateVector(Now.Center - Back.Pivot);
		ShowMove(true);
		for (const auto& H : Home.Places) { PlaceThing(H.Key, H.Value); }      // to the hair, also what was moved by itself since
		Reg->Flush();
		PutDown(P.Name + TEXT(", put back"));
		ShowToast(P.Name + TEXT(": back where the plans have it"));
		return;
	}
	SetLayout(Home);
	Remember(Before, P.Name + TEXT(", put back"));
	ShowToast(P.Name + TEXT(": back where the plans have it"));
}

void AHabersham4DGameMode::ResetAllMoves(bool bRemember)
{
	CancelMove();
	FHabershamMoves::FState Before, Home;
	for (const int32 I : Mv.Moved) { Before.Places.Add(I, ThingAt(I)); Home.Places.Add(I, ThingHome(I)); }
	for (const int32 I : Mv.Rerun) { Before.Runs.Add(I, TArray<FHabershamSeg>(Reg->RunNow(I))); Home.Runs.Add(I, TArray<FHabershamSeg>(Reg->HomeRun(I))); }
	SetLayout(Home);
	if (!bRemember) { return; }
	Remember(Before, TEXT("everything put back"));
	ShowToast(TEXT("Everything is back where the plans have it (Ctrl+Z undoes that)"));
}

// ---------------------------------------------------------------- outlines

void AHabersham4DGameMode::DrawMove()
{
	if (!MoveLines) { return; }
	MoveLines->Flush();
	const FHabershamMoves::FPick& P = Mv.bHeld ? Mv.Held : Mv.Aim;
	if (!P.IsValid()) { return; }
	TArray<FBatchedLine> Lines;
	const FVector Eye = HabershamCoords::ToUE(Walker->EyePosition());
	const FLinearColor Blue(0.05f, 0.6f, 4.0f), Orange(4.0f, 1.0f, 0.05f);
	auto Box = [&](const FTransform& X, const FLinearColor& C)
	{
		FVector V[8];
		for (int32 K = 0; K < 8; ++K) { V[K] = X.TransformPosition(FVector((K & 1) ? 50.0 : -50.0, (K & 2) ? 50.0 : -50.0, (K & 4) ? 50.0 : -50.0)); }
		const float Thick = (float)FMath::Clamp(FVector::Dist(Eye, X.GetLocation()) * 0.002, 0.15, 6.0);
		for (int32 K = 0; K < 8; ++K) { for (const int32 B : { 1, 2, 4 }) { if (!(K & B)) { Lines.Emplace(V[K], V[K | B], C, 0.0f, Thick, (uint8)SDPG_Foreground); } } }
	};
	if (P.How == EHow::Wall)
	{
		const double Deg = Mv.bHeld ? Mv.AppliedTurn : 0.0;
		const FVector C = P.Pivot + (Mv.bHeld ? Mv.AppliedShift : FVector::ZeroVector), U = Turned(P.U, Deg);
		const FQuat Q = FRotationMatrix::MakeFromXZ(HabershamCoords::DirToUE(U), FVector::UpVector).ToQuat();
		Box(FTransform(Q, HabershamCoords::ToUE(C), FVector(P.HalfU * 2.0, P.HalfN * 2.0 + 0.04, P.HalfY * 2.0)), Blue);
	}
	else { for (const int32 I : P.Own) { Box(Reg->TransformOf(I), Blue); } }
	for (const int32 I : P.Carried)
	{
		static const TSet<FName> Skin = { "drywall", "wall_insulation", "wrb", "siding", "stucco", "brick_veneer", "baseboard", "base_shoe" };
		if (!Skin.Contains(Mv.Cat[I]) && Reg->IsVisibleRecord(I)) { Box(Reg->TransformOf(I), Orange); }
	}
	for (const auto& R : P.Segs)
	{
		if (!Reg->IsVisibleRecord(R.Key)) { continue; }
		const TArray<FHabershamSeg>& Segs = Reg->RunNow(R.Key);
		for (const int32 K : R.Value) { if (Segs.IsValidIndex(K)) { FTransform X = Segs[K].ToUE(); if (Segs[K].Kind == 0) { X = FTransform(X.GetRotation(), X.GetLocation(), X.GetScale3D() + FVector(0.01, 0.01, 0.0)); } Box(X, R.Key == P.Record && K == P.Seg ? Blue : Orange); } }
	}
	if (Lines.Num()) { MoveLines->DrawLines(Lines); }
}

// ---------------------------------------------------------------- the file

/** Empty when there is to be none: tests and shot lists start from the plans. */
FString AHabersham4DGameMode::LayoutPath() const
{
	FString Arg;
	const TCHAR* Cmd = FCommandLine::Get();
	if (FParse::Value(Cmd, TEXT("layout="), Arg)) { return FPaths::ConvertRelativePathToFull(FPaths::LaunchDir(), Arg); }
	if (FParse::Value(Cmd, TEXT("test="), Arg))
	{
		return Arg == TEXT("move") ? FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("layout_test.json"))) : FString();
	}
	if (FParse::Value(Cmd, TEXT("shotlist="), Arg)) { return FString(); }
	return FPaths::Combine(FPlatformProcess::UserDir(), TEXT("Habersham Simulator"), TEXT("layout.json"));
}

bool AHabersham4DGameMode::SaveLayout()
{
	const FString Path = LayoutPath();
	if (Path.IsEmpty()) { return true; }
	TArray<TSharedPtr<FJsonValue>> Moved = Mv.KeptMoved, Runs = Mv.KeptRuns;
	for (const int32 I : Mv.Moved)
	{
		const FHabershamPlace H = ThingHome(I), P = ThingAt(I);
		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetStringField(TEXT("id"), MoveField(Reg->Records[I], TEXT("id")));
		O->SetArrayField(TEXT("by"), Numbers({ P.Center.X - H.Center.X, P.Center.Y - H.Center.Y, P.Center.Z - H.Center.Z }));
		O->SetNumberField(TEXT("turn"), FMath::UnwindDegrees(P.Rot - H.Rot));
		Moved.Add(MakeShared<FJsonValueObject>(O));
	}
	for (const int32 I : Mv.Rerun)
	{
		const TArray<FHabershamSeg> Home = Reg->HomeRun(I), Now = Reg->RunNow(I);
		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetStringField(TEXT("id"), MoveField(Reg->Records[I], TEXT("id")));
		O->SetStringField(TEXT("model"), MoveField(Reg->Records[I], TEXT("fixture")));
		TArray<TSharedPtr<FJsonValue>> L;
		for (int32 K = 0; K < Now.Num(); ++K) { if (K >= Home.Num() || !Now[K].Same(Home[K])) { L.Add(MakeShared<FJsonValueArray>(SegOut(K, Now[K]))); } }
		O->SetArrayField(TEXT("pieces"), L);
		Runs.Add(MakeShared<FJsonValueObject>(O));
	}
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("about"), TEXT("What was moved in the Habersham simulator (G). by: meters from where the plans have it, x east, y up, z south; turn: degrees. pieces: number, kind, one end, the other end, radius, up, width, height, overlap, color."));
	Root->SetArrayField(TEXT("moved"), Moved);
	Root->SetArrayField(TEXT("runs"), Runs);
	FString Text;
	FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&Text));
	const FString Tmp = Path + TEXT(".tmp");
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
	return FFileHelper::SaveStringToFile(Text, *Tmp, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM) && IFileManager::Get().Move(*Path, *Tmp, true, true);
}

void AHabersham4DGameMode::LoadLayout()
{
	ResetAllMoves(false);
	Mv.Done.Reset();
	Mv.Undone.Reset();
	Mv.KeptMoved.Reset();
	Mv.KeptRuns.Reset();
	const FString Path = LayoutPath();
	if (Path.IsEmpty() || !FPaths::FileExists(Path)) { return; }
	FString Text;
	TSharedPtr<FJsonObject> Root;
	const TArray<TSharedPtr<FJsonValue>>* Moved = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* Runs = nullptr;
	if (!FFileHelper::LoadFileToString(Text, *Path) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid()
		|| !Root->TryGetArrayField(TEXT("moved"), Moved) || !Root->TryGetArrayField(TEXT("runs"), Runs))
	{
		// Damaged: set aside, never written over.
		const FString Aside = FPaths::GetBaseFilename(Path, false) + TEXT("_unreadable_") + FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S")) + TEXT(".json");
		IFileManager::Get().Move(*Aside, *Path, false);
		UE_LOG(LogHabersham, Warning, TEXT("The layout %s could not be read; kept as %s"), *Path, *Aside);
		ShowToast(TEXT("The saved layout could not be read. It is kept as ") + Aside);
		return;
	}
	FHabershamMoves::FState S;
	for (const TSharedPtr<FJsonValue>& V : *Moved)
	{
		const TSharedPtr<FJsonObject>* O = nullptr;
		if (!V.IsValid() || !V->TryGetObject(O)) { continue; }
		const int32* I = RecordById.Find(MoveField(*O, TEXT("id")));
		FVector By;
		double Deg = 0.0;
		(*O)->TryGetNumberField(TEXT("turn"), Deg);
		if (I == nullptr || !Reg->CanPlace(*I) || !Triple(*O, TEXT("by"), By)) { Mv.KeptMoved.Add(V); continue; }      // not in this version: kept in the file
		const FHabershamPlace H = ThingHome(*I);
		S.Places.Add(*I, FHabershamPlace{ H.Center + By, H.Rot + Deg });
	}
	for (const TSharedPtr<FJsonValue>& V : *Runs)
	{
		const TSharedPtr<FJsonObject>* O = nullptr;
		if (!V.IsValid() || !V->TryGetObject(O)) { continue; }
		const int32* I = RecordById.Find(MoveField(*O, TEXT("id")));
		const TArray<TSharedPtr<FJsonValue>>* L = nullptr;
		if (I == nullptr || !Reg->IsRun(*I) || MoveField(Reg->Records[*I], TEXT("fixture")) != MoveField(*O, TEXT("model")) || !(*O)->TryGetArrayField(TEXT("pieces"), L)) { Mv.KeptRuns.Add(V); continue; }
		TArray<FHabershamSeg> Segs = Reg->HomeRun(*I);
		for (const TSharedPtr<FJsonValue>& P : *L)
		{
			int32 K = -1;
			FHabershamSeg G;
			if (!SegIn(P, K, G)) { continue; }
			if (Segs.IsValidIndex(K)) { Segs[K] = G; } else { Segs.Add(G); }
		}
		S.Runs.Add(*I, Segs);
	}
	SetLayout(S);
	++Mv.Serial;
	CollisionT = -1.0;
	UE_LOG(LogHabersham, Log, TEXT("Layout: %d things moved and %d runs changed (%d not in this version) from %s"), Mv.Moved.Num(), Mv.Rerun.Num(), Mv.KeptMoved.Num() + Mv.KeptRuns.Num(), *Path);
}

// ---------------------------------------------------------------- pictures

/** For shot lists. "moves": [{ "id", "near": [x,y,z], "shift": [x,y,z], "turn", "piece": true, "bend": true, "hold": true }]; "hide_walls"; "open_gaps". */
void AHabersham4DGameMode::PoseMoves(const TSharedPtr<FJsonObject>& Shot)
{
	SetMoving(false);
	if (NumMoved() > 0) { ResetAllMoves(false); }
	Opts.bHideWalls = false;
	Shot->TryGetBoolField(TEXT("hide_walls"), Opts.bHideWalls);
	bDirty = true;
	const TArray<TSharedPtr<FJsonValue>>* L = nullptr;
	if (!Shot->TryGetArrayField(TEXT("moves"), L)) { return; }
	for (const TSharedPtr<FJsonValue>& V : *L)
	{
		const TSharedPtr<FJsonObject> O = V->AsObject();
		const int32* I = RecordById.Find(MoveField(O, TEXT("id")));
		if (I == nullptr) { UE_LOG(LogHabersham, Warning, TEXT("Moves: no %s"), *MoveField(O, TEXT("id"))); continue; }
		FHabershamHit H;
		H.Record = *I;
		H.At = ThingAt(*I).Center;
		if (Reg->IsRun(*I))
		{
			Triple(O, TEXT("near"), H.At);
			double Best = 1e18;
			const TArray<FHabershamSeg>& Segs = Reg->RunNow(*I);
			for (int32 K = 0; K < Segs.Num(); ++K) { const double D = FMath::PointDistToSegment(H.At, Segs[K].P, Segs[K].Q); if (D < Best) { Best = D; H.Seg = K; } }
		}
		bool bPiece = false, bBend = false, bHold = false;
		O->TryGetBoolField(TEXT("piece"), bPiece);
		O->TryGetBoolField(TEXT("bend"), bBend);
		O->TryGetBoolField(TEXT("hold"), bHold);
		const FHabershamMoves::FPick P = PickFor(H, !bPiece);
		if (bBend) { AddBend(P); continue; }
		if (bHold) { SetMoving(true); }
		PickUp(P);
		Mv.bFollow = false;
		Triple(O, TEXT("shift"), Mv.Shift);
		O->TryGetNumberField(TEXT("turn"), Mv.TurnBy);
		ShowMove(true);
		if (!bHold) { PutDown(); }
	}
	bool bOpen = false;      // what it would look like with the gaps left open
	if (Shot->TryGetBoolField(TEXT("open_gaps"), bOpen) && bOpen) { PatchWalls(true); }
}
