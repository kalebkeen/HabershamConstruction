// Opening and closing doors. The model draws every swing door standing open, as the plans show
// its swing: the leaf's local +x runs from the hinge to the free edge, and its frame (host_id)
// stands in the opening. Closing turns the leaf about the hinge into the frame. Garage doors are
// drawn closed and lift under the ceiling. A leaf with "swing_deg" (the sprinkler riser room doors) is
// drawn closed too, its local -z to the outside, and turns that many degrees to stand open outside. The working leaf of a patio
// door is one of those (below 0: its local +z is outside): a record of its own beside the one with the frame and the fixed leaf
// (Pipeline/patio_leaves.py). FixedGlass stops everyone at the latter.
#include "Game/Habersham4DGameMode.h"
#include "Habersham4D.h"
#include "Data/HabershamCoords.h"
#include "View/ElementsActor.h"
#include "Pawns/WalkPawn.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace
{
	const TSet<FString> Leaves = { TEXT("interior_doors"), TEXT("ext_unit_doors") };
	constexpr double SwingSeconds = 0.8;
	constexpr double LiftSeconds = 3.0;

	FString Field(const TSharedPtr<FJsonObject>& O, const TCHAR* Key)
	{
		FString S;
		const TSharedPtr<FJsonValue> V = O->TryGetField(Key);
		if (V.IsValid() && !V->IsNull()) { V->TryGetString(S); }
		return S;
	}

	/** Local +x of a record turned RotDeg about +y, in the data frame. */
	FVector AxisX(double RotDeg)
	{
		const double R = FMath::DegreesToRadians(RotDeg);
		return FVector(FMath::Cos(R), 0.0, -FMath::Sin(R));
	}
	double AngleOf(const FVector& D) { return FMath::RadiansToDegrees(FMath::Atan2(-D.Z, D.X)); }
}

void AHabersham4DGameMode::BuildDoors()
{
	Doors.Reset();
	DoorsFixed = 0;
	TMap<FString, int32> FrameOf;
	TArray<int32> Frames;
	for (int32 I = 0; I < Reg->Num(); ++I)
	{
		const FString Cat = Field(Reg->Records[I], TEXT("category"));
		if (Cat == TEXT("riser_door") && !Reg->HiddenFlag[I] && !Field(Reg->Records[I], TEXT("host_id")).IsEmpty())
		{
			FrameOf.Add(Field(Reg->Records[I], TEXT("host_id")), I);
		}
		if (Cat != TEXT("door_frames") || Reg->HiddenFlag[I]) { continue; }
		Frames.Add(I);
		FrameOf.Add(Field(Reg->Records[I], TEXT("host_id")), I);
	}
	for (int32 I = 0; I < Reg->Num(); ++I)
	{
		const FString Cat = Field(Reg->Records[I], TEXT("category"));
		const bool bGarage = Cat == TEXT("garage_doors");
		double Swing = 0.0;
		const bool bDrawnClosed = Reg->Records[I]->TryGetNumberField(TEXT("swing_deg"), Swing) && Swing != 0.0;
		if ((!bGarage && !bDrawnClosed && !Leaves.Contains(Cat)) || Reg->HiddenFlag[I]) { continue; }
		FDoor D;
		D.Record = I;
		D.bGarage = bGarage;
		D.OpenAt = Reg->CenterOf(I);
		D.OpenRot = Reg->RotOf(I);
		const FVector Size = Reg->SizeOf(I);
		if (bGarage)
		{
			D.ClosedAt = D.OpenAt;
			D.ClosedRot = D.OpenRot;
			D.Open = D.Target = 0.0;
			// Inward: the side of the door the building is on.
			const FVector N = FVector(FMath::Sin(FMath::DegreesToRadians(D.OpenRot)), 0.0, FMath::Cos(FMath::DegreesToRadians(D.OpenRot)));
			const FVector In = Reg->Bounds(Field(Reg->Records[I], TEXT("building"))).GetCenter() - D.OpenAt;
			D.Inward = FVector::DotProduct(N, In) > 0.0 ? N : -N;
			D.Opening = Reg->Boxes[I];
			Doors.Add(D);
			continue;
		}
		if (bDrawnClosed)
		{
			D.bDrawnClosed = true;
			D.SwingDeg = Swing;
			D.ClosedAt = D.OpenAt;
			D.ClosedRot = D.OpenRot;
			D.OpenRot = D.ClosedRot + Swing;
			D.Open = D.Target = 0.0;
			// The hinge pins are on the outside face, so the open leaf stands clear of the trim.
			const double R = FMath::DegreesToRadians(D.ClosedRot);
			D.Hinge = D.ClosedAt - AxisX(D.ClosedRot) * Size.X * 0.5 - FVector(FMath::Sin(R), 0.0, FMath::Cos(R)) * FMath::Sign(Swing) * Size.Z * 0.5;
			const int32* Around = FrameOf.Find(Field(Reg->Records[I], TEXT("id")));
			D.Opening = Reg->Boxes[Around ? *Around : I];
			if (const int32* Door = Reg->DoorOf.Find(I))
			{
				// Its half of the opening, as deep as the frame.
				D.Frame = *Door;
				const FVector N(FMath::Sin(R), 0.0, FMath::Cos(R)), F = Reg->SizeOf(D.Frame);
				const double Deep = FMath::Abs(FVector::DotProduct(Reg->CenterOf(D.Frame) - D.ClosedAt, N)) + FMath::Min(F.X, F.Z) * 0.5;
				D.Opening = Reg->Boxes[I] + Reg->Boxes[I].ShiftBy(N * Deep) + Reg->Boxes[I].ShiftBy(-N * Deep);
			}
			Doors.Add(D);
			continue;
		}
		D.Hinge = D.OpenAt - AxisX(D.OpenRot) * Size.X * 0.5;
		const int32* F = FrameOf.Find(Field(Reg->Records[I], TEXT("id")));
		int32 Frame = F ? *F : -1;
		if (Frame < 0)   // no frame made from this leaf: one standing at its hinge, if there is one
		{
			double Best = 0.75 * Size.X;
			for (const int32 K : Frames)
			{
				const FVector Df = Reg->CenterOf(K) - D.Hinge;
				const double Dist = FMath::Sqrt(Df.X * Df.X + Df.Z * Df.Z);
				if (FMath::Abs(Df.Y) < 0.6 && Dist < Best) { Best = Dist; Frame = K; }
			}
		}
		if (Frame < 0) { ++DoorsFixed; continue; }
		FVector To = Reg->CenterOf(Frame) - D.Hinge;
		To.Y = 0.0;
		// The closed leaf lies along the frame; a leaf drawn closed already has no swing to read.
		const double Turn = FMath::FindDeltaAngleDegrees(D.OpenRot, AngleOf(To));
		if (FMath::Abs(Turn) < 45.0) { ++DoorsFixed; continue; }
		const double Along = Reg->RotOf(Frame);
		const double Closed = FMath::Abs(FMath::FindDeltaAngleDegrees(AngleOf(To), Along)) < 90.0 ? Along : Along + 180.0;
		D.ClosedRot = D.OpenRot + FMath::FindDeltaAngleDegrees(D.OpenRot, Closed);
		D.ClosedAt = FVector(Reg->CenterOf(Frame).X, D.OpenAt.Y, Reg->CenterOf(Frame).Z);
		D.Opening = Reg->Boxes[Frame];
		Doors.Add(D);
	}
	DoorCollision = NewObject<UInstancedStaticMeshComponent>(Reg, TEXT("DoorCollision"));
	DoorCollision->SetupAttachment(Reg->GetRootComponent());
	DoorCollision->SetMobility(EComponentMobility::Movable);
	DoorCollision->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	DoorCollision->SetHiddenInGame(true);
	DoorCollision->SetCastShadow(false);
	DoorCollision->SetCollisionProfileName(TEXT("BlockAll"));
	DoorCollision->RegisterComponent();
	FString Arg;
	if (FParse::Value(FCommandLine::Get(), TEXT("doors="), Arg) && Arg == TEXT("closed")) { SetAllDoors(false); }
	UE_LOG(LogHabersham, Log, TEXT("Doors: %d can open and close, %d stay as drawn"), Doors.Num(), DoorsFixed);
}

void AHabersham4DGameMode::BuildFixedGlass()
{
	if (!FixedGlass)
	{
		FixedGlass = NewObject<UInstancedStaticMeshComponent>(Reg, TEXT("FixedGlass"));
		FixedGlass->SetupAttachment(Reg->GetRootComponent());
		FixedGlass->SetMobility(EComponentMobility::Movable);
		FixedGlass->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
		FixedGlass->SetHiddenInGame(true);
		FixedGlass->SetCastShadow(false);
		FixedGlass->SetCollisionProfileName(TEXT("BlockAll"));
		FixedGlass->RegisterComponent();
	}
	TArray<FTransform> X;
	GlassRecords.Reset();
	for (const FDoor& D : Doors)
	{
		if (D.Frame < 0 || !Reg->IsVisibleRecord(D.Frame)) { continue; }
		// Along the wall from the middle of the closed leaf: the frame's two ends, less the leaf.
		const FVector Along = AxisX(D.ClosedRot), F = Reg->SizeOf(D.Frame), Leaf = Reg->SizeOf(D.Record);
		const double Mid = FVector::DotProduct(Reg->CenterOf(D.Frame) - D.ClosedAt, Along), Half = FMath::Max(F.X, F.Z) * 0.5;
		const FVector2D Parts[] = { FVector2D(Leaf.X * 0.5, Mid + Half), FVector2D(Mid - Half, -Leaf.X * 0.5) };
		for (const FVector2D& P : Parts)
		{
			if (P.Y - P.X < 0.01) { continue; }
			X.Add(FTransform(FRotator(0.0, HabershamCoords::YawToUE(D.ClosedRot), 0.0), HabershamCoords::ToUE(D.ClosedAt + Along * (P.X + P.Y) * 0.5), HabershamCoords::SizeToScale(FVector(P.Y - P.X, Leaf.Y, Leaf.Z))));
			GlassRecords.Add(D.Frame);
		}
	}
	FixedGlass->ClearInstances();
	FixedGlass->AddInstances(X, false, true);
}

/** Of doors that were broken out it is gone too. */
void AHabersham4DGameMode::DropFixedGlass()
{
	for (int32 K = 0; FixedGlass && K < GlassRecords.Num(); ++K)
	{
		if (GlassRecords[K] < 0 || Reg->IsVisibleRecord(GlassRecords[K])) { continue; }
		GlassRecords[K] = -1;
		FixedGlass->UpdateInstanceTransform(K, FTransform(FQuat::Identity, FVector(0, 0, -60000.0), FVector(0.01)), true, false, true);
	}
}

void AHabersham4DGameMode::PoseDoor(FDoor& D)
{
	const double K = FMath::InterpEaseInOut(0.0, 1.0, D.Open, 2.0);   // 1 = open
	if (D.bGarage)
	{
		// One rigid leaf: the top edge runs back under the ceiling as the bottom edge rises.
		const double H = Reg->SizeOf(D.Record).Y;
		const double A = K * 0.5 * PI;
		const double Top = D.ClosedAt.Y + H * 0.5 - 0.03;
		const FVector At = FVector(D.ClosedAt.X, Top - 0.5 * H * FMath::Cos(A), D.ClosedAt.Z) + D.Inward * (0.5 * H * FMath::Sin(A));
		const FVector N(FMath::Sin(FMath::DegreesToRadians(D.ClosedRot)), 0.0, FMath::Cos(FMath::DegreesToRadians(D.ClosedRot)));
		const double Sign = FVector::DotProduct(N, D.Inward) > 0.0 ? 1.0 : -1.0;
		Reg->SetPose(D.Record, At, D.ClosedRot, Sign * FMath::RadiansToDegrees(A));
		return;
	}
	if (D.bDrawnClosed)
	{
		const FQuat Turn(FVector(0.0, 1.0, 0.0), FMath::DegreesToRadians(D.SwingDeg * K));
		Reg->SetPose(D.Record, D.Hinge + Turn.RotateVector(D.ClosedAt - D.Hinge), D.ClosedRot + D.SwingDeg * K, 0.0);
		return;
	}
	const double Rot = FMath::Lerp(D.ClosedRot, D.OpenRot, K);
	const double W = Reg->SizeOf(D.Record).X;
	// About the hinge; the few centimeters between the hinge edge and the middle of the frame blend in.
	const FVector OnHinge = D.Hinge + AxisX(Rot) * W * 0.5;
	const FVector ClosedOff = D.ClosedAt - (D.Hinge + AxisX(D.ClosedRot) * W * 0.5);
	FVector At = OnHinge + ClosedOff * (1.0 - K);
	At.Y = D.OpenAt.Y;
	Reg->SetPose(D.Record, At, Rot, 0.0);
}

void AHabersham4DGameMode::TickDoors(float DeltaSeconds)
{
	bool bMoved = false;
	for (FDoor& D : Doors)
	{
		if (D.Open == D.Target) { continue; }
		D.Open = FMath::FInterpConstantTo(D.Open, D.Target, DeltaSeconds, 1.0 / (D.bGarage ? LiftSeconds : SwingSeconds));
		PoseDoor(D);
		bMoved = true;
	}
	if (bMoved)
	{
		Reg->Flush();
		bDoorCollisionDirty = true;
	}
	const bool bOnFoot = (Walking >= 0 || bRoaming) && !Walker->bFlying;
	if (bDoorCollisionDirty && bOnFoot)
	{
		// Closed doors stop the walker; open or moving ones do not, so nobody gets pinned by a leaf.
		bDoorCollisionDirty = false;
		TArray<FTransform> X;
		for (const FDoor& D : Doors)
		{
			if (D.Open <= 0.0 && Reg->IsVisibleRecord(D.Record)) { X.Add(Reg->TransformOf(D.Record)); }
		}
		DoorCollision->ClearInstances();
		DoorCollision->AddInstances(X, false, true);
	}
	DoorAimed = (Walking >= 0 || bRoaming) ? AimedDoor() : -1;
	DoorHint = Doors.IsValidIndex(DoorAimed) ? FString::Printf(TEXT("O   %s the door"), Doors[DoorAimed].Target > 0.5 ? TEXT("close") : TEXT("open")) : FString();
}

/** The door in the crosshair (its leaf or its opening) within reach, with nothing solid before it. */
int32 AHabersham4DGameMode::AimedDoor() const
{
	const FVector From = Walker->EyePosition();
	const FVector Dir = Walker->LookVector();
	const double Reach = Walker->bFlying ? 12.0 : 3.5;
	const FVector End = From + Dir * Reach;
	int32 Best = -1;
	double BestD = Reach;
	auto Hit = [&](const FBox& B, double& OutD)
	{
		FVector P, N;
		float Time = 0.f;
		if (B.IsInside(From)) { OutD = 0.0; return true; }
		if (!FMath::LineExtentBoxIntersection(B, From, End, FVector::ZeroVector, P, N, Time)) { return false; }
		OutD = FVector::Dist(From, P);
		return true;
	};
	for (int32 I = 0; I < Doors.Num(); ++I)
	{
		const FDoor& D = Doors[I];
		if (FVector::DistSquared(D.OpenAt, From) > FMath::Square(Reach + 3.0) || !Reg->IsVisibleRecord(D.Record)) { continue; }
		double A = 0.0;
		const FBox Both[] = { D.Opening, Reg->Boxes[D.Record] };
		for (const FBox& B : Both)
		{
			if (Hit(B, A) && A < BestD) { BestD = A; Best = I; }
		}
	}
	if (Best >= 0)
	{
		// Their own turned boxes, not the upright ones around them: a long wall of a turned building fills a wide one.
		if (Reg->IsBlocked(From, Dir, FMath::Max(BestD - 0.15, 0.01), Doors[Best].Record)) { return -1; }
	}
	return Best;
}

void AHabersham4DGameMode::UseDoor(int32 Index)
{
	if (!Doors.IsValidIndex(Index) || IsBoardedUp(Index)) { return; }
	if (const int32 M = LeafMeets(Index); M >= 0) { ShowToast(FString::Printf(TEXT("The %s is in the way of the door"), *Movables[M].Name)); return; }
	Doors[Index].Target = Doors[Index].Target > 0.5 ? 0.0 : 1.0;
	bDoorCollisionDirty = true;
}

void AHabersham4DGameMode::SetAllDoors(bool bOpen)
{
	for (FDoor& D : Doors) { D.Target = bOpen ? 1.0 : 0.0; }
	bDoorCollisionDirty = true;
}
