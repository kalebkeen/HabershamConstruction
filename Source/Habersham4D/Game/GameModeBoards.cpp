// Barricades in zombie mode: planks nailed over a doorway, a window or a hole in a wall. F held down puts them up one by one, E
// held down pulls them off again. You carry a limited number; more lie about the buildings and come out of the walls you chop.
// Planks stop bodies and nothing else: sight, shots and a knife go between them. A way through them counts as a longer walk
// (FZombiePaths::FToll), so zombies go round where that is near and tear the planks off where it is not.
#include "Game/Habersham4DGameMode.h"
#include "Habersham4D.h"
#include "Data/HabershamCoords.h"
#include "Pawns/Bodycam.h"
#include "Pawns/WalkPawn.h"
#include "Pawns/Weapons.h"
#include "Pawns/ZombiePawn.h"
#include "Sim/ZombiePaths.h"
#include "Game/HabershamPlayerController.h"
#include "View/ElementsActor.h"
#include "View/HitMarks.h"
#include "View/Rubble.h"
#include "View/UnitMeshes.h"
#include "Camera/CameraComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "InputCoreTypes.h"
#include "Materials/MaterialInterface.h"

namespace
{
	constexpr double BoardReach = 230.0;        // cm from the eye
	constexpr double Widest = 300.0;
	constexpr double Thick = 3.8, Wide = 14.0;
	constexpr double NailSeconds = 1.0, PullSeconds = 0.7, TapSeconds = 0.2;
	constexpr double PlankToll = 250.0;         // cm of walking each plank counts for
	const double HitsAt[] = { 0.40, 0.63, 0.86 };
	const FCollisionObjectQueryParams Walls(ECC_WorldStatic);

	FVector AlongX(double RotDeg)
	{
		const double R = FMath::DegreesToRadians(RotDeg);
		return HabershamCoords::DirToUE(FVector(FMath::Cos(R), 0.0, -FMath::Sin(R))).GetSafeNormal();
	}
}

// ---- openings

/** The crosshair is on it, within reach and with no wall before it. */
bool AHabersham4DGameMode::AimsAt(const FOpening& O, const FVector& Eye, const FVector& Dir, double& OutFar) const
{
	const double Off = FVector::DotProduct(Eye - O.Mid, O.Out), Toward = FVector::DotProduct(Dir, O.Out);
	if (FMath::Abs(Toward) < 0.2) { return false; }
	const double Far = -Off / Toward;
	if (Far <= 0.0 || Far > BoardReach) { return false; }
	const FVector P = Eye + Dir * Far - O.Mid;
	if (P.Z < -5.0 || P.Z > O.High + 8.0 || FMath::Abs(FVector::DotProduct(P, O.Side())) > O.Half + 6.0) { return false; }
	FHitResult H;
	// Up to a closed door or a pane.
	if (Far > 34.0 && GetWorld()->LineTraceSingleByObjectType(H, Eye, Eye + Dir * (Far - 32.0), Walls)) { return false; }
	OutFar = Far;
	return true;
}

/** What could be boarded up where you look: a doorway, a window or a hole, together with the holes beside it. */
bool AHabersham4DGameMode::FindOpening(const FVector& Eye, const FVector& Dir, FOpening& Out)
{
	auto Join = [this](FOpening& O)
	{
		for (int32 Turn = 0; Turn < 2; ++Turn)
		{
			for (const FHabershamHole& H : WallHoles)
			{
				const FVector D = H.At - O.Mid, Side = O.Side();
				if (FMath::Abs(FVector::DotProduct(H.Normal, O.Out)) < 0.9 || FMath::Abs(FVector::DotProduct(D, O.Out)) > 28.0) { continue; }
				const double U = FVector::DotProduct(D, Side), R = H.Radius * 0.9;
				if (FMath::Abs(U) > O.Half + R || D.Z - R - H.Down > O.High || D.Z + R < 0.0) { continue; }
				const double Left = FMath::Min(-O.Half, U - R), Right = FMath::Max(O.Half, U + R), Low = FMath::Min(0.0, D.Z - R - H.Down), Top = FMath::Max(O.High, D.Z + R);
				O.Mid += Side * (Left + Right) * 0.5 + FVector(0, 0, Low);
				O.Half = (Right - Left) * 0.5;
				O.High = Top - Low;
			}
		}
	};
	double Best = 1e9, Far = 0.0;
	auto Try = [&](FOpening O)
	{
		if (FVector::DistSquared(O.Mid, Eye) > FMath::Square(600.0)) { return; }
		Join(O);
		if (!AimsAt(O, Eye, Dir, Far) || Far > Best - 1.0) { return; }
		Best = Far;
		Out = O;
	};
	for (int32 I = 0; I < Doors.Num(); ++I)
	{
		const FDoor& D = Doors[I];
		// Planks over a patio door go over both leaves.
		const FVector At = HabershamCoords::ToUE(D.Frame >= 0 ? Reg->CenterOf(D.Frame) : D.ClosedAt);
		if (FVector::DistSquared(At, Eye) > FMath::Square(600.0) || !(Reg->IsVisibleRecord(D.Record) || Reg->WentWhole(D.Record))) { continue; }
		FVector Size = Reg->SizeOf(D.Record);
		if (D.Frame >= 0) { Size = Reg->SizeOf(D.Frame); Size.X = FMath::Max(Size.X, Size.Z); }
		const FVector Side = AlongX(D.ClosedRot);
		FOpening O;
		O.Mid = At - FVector(0, 0, Size.Y * 50.0);
		O.Out = FVector(Side.Y, -Side.X, 0.0);
		O.Half = Size.X * 50.0;
		O.High = Size.Y * 100.0;
		O.Door = I;
		Try(O);
	}
	for (const int32 I : Windows)
	{
		const FVector At = HabershamCoords::ToUE(Reg->CenterOf(I));
		if (FVector::DistSquared(At, Eye) > FMath::Square(600.0) || !(Reg->IsVisibleRecord(I) || Reg->WentWhole(I))) { continue; }
		const FVector Size = Reg->SizeOf(I), Side = AlongX(Reg->RotOf(I) + (Size.X >= Size.Z ? 0.0 : 90.0));
		FOpening O;
		O.Mid = At - FVector(0, 0, Size.Y * 50.0);
		O.Out = FVector(Side.Y, -Side.X, 0.0);
		O.Half = FMath::Max(Size.X, Size.Z) * 50.0;
		O.High = Size.Y * 100.0;
		Try(O);
	}
	for (const FHabershamHole& H : WallHoles)
	{
		FOpening O;
		O.Out = FVector(H.Normal.X, H.Normal.Y, 0.0).GetSafeNormal();
		O.Mid = H.At - FVector(0, 0, H.Radius * 0.9 + H.Down);
		O.Half = H.Radius * 0.9;
		O.High = H.Radius * 1.8 + H.Down;
		O.bHole = true;
		Try(O);
	}
	if (Best > 1e8) { return false; }
	if (FVector::DotProduct(Eye - Out.Mid, Out.Out) < 0.0) { Out.Out = -Out.Out; }
	if (Out.bHole)
	{
		// Not below the floor, and only one that goes through.
		FHitResult H;
		const FVector High = Out.Mid + Out.Out * 45.0 + FVector(0, 0, Out.High * 0.6);
		if (GetWorld()->LineTraceSingleByObjectType(H, High, High - FVector(0, 0, Out.High), Walls)) { const double Up = H.ImpactPoint.Z - Out.Mid.Z; if (Up > 0.0) { Out.Mid.Z += Up; Out.High -= Up; } }
		int32 Open = 0;
		for (int32 K = 0; K < 15; ++K)
		{
			const FVector P = Out.Mid + Out.Side() * Out.Half * 0.3 * (K % 5 - 2) + FVector(0, 0, Out.High * (0.3 + 0.2 * (K / 5)));
			Open += GetWorld()->LineTraceSingleByObjectType(H, P + Out.Out * 40.0, P - Out.Out * 40.0, Walls) ? 0 : 1;
		}
		return Open >= 2 && Out.High > 40.0;
	}
	return true;
}

/** Works out where the planks lie: flat on the wall on your side, their ends past the edges where there is room. */
AHabersham4DGameMode::FBoards AHabersham4DGameMode::MakeBoards(const FOpening& O, const FVector& Eye)
{
	FBoards B;
	B.Id = AHabershamZombie::FirstBoards + NextBoards++;
	B.Hole = O;
	B.Slots = FMath::Clamp(FMath::RoundToInt32(O.High / 33.0), 2, 6);
	double Face = -100.0;
	FHitResult H;
	for (const double S : { -1.0, 1.0 })
	{
		for (const double Past : { 5.0, 11.0, 17.0 })
		{
			for (const double Up : { 0.3, 0.55, 0.85 })
			{
				const FVector P = O.Mid + O.Side() * S * (O.Half + Past) + FVector(0, 0, O.High * Up);
				if (!GetWorld()->LineTraceSingleByObjectType(H, P + O.Out * 60.0, P - O.Out * 30.0, Walls) || H.bStartPenetrating || FVector::DotProduct(H.ImpactNormal, O.Out) < 0.9) { continue; }
				const double F = FVector::DotProduct(H.ImpactPoint - O.Mid, O.Out);
				if (F < 32.0) { Face = FMath::Max(Face, F); }
			}
		}
	}
	B.Hole.Mid += O.Out * ((Face < -90.0 ? 8.0 : Face) + 1.6);      // the casing round it is not collided with
	return B;
}

FString AHabersham4DGameMode::WhyNotBoard(const FBoards& B) const
{
	const FOpening& O = B.Hole;
	if (O.Half * 2.0 > Widest) { return TEXT("too wide to board up"); }
	const FVector Feet = HabershamCoords::ToUE(Walker->FeetPosition());
	const double Off = FVector::DotProduct(Feet - O.Mid, O.Out);
	if (Off < 0.0 && B.Planks.Num() > 0) { return TEXT("boarded up from the other side"); }
	if (B.Planks.Num() >= B.Slots) { return TEXT("no room for more planks"); }
	if (Planks <= 0) { return TEXT("no planks left to board it up"); }
	if (Off < AHabershamWalkPawn::Radius * 100.0 + 12.0) { return TEXT("step back to board it up"); }
	if (const int32 M = MovableOver(O.Mid + O.Out * 6.0, FMath::RadiansToDegrees(FMath::Atan2(O.Side().Y, O.Side().X)), FVector2D(O.Half + 4.0, 4.0), O.High); M >= 0) { return FString::Printf(TEXT("the %s is in the way"), *Movables[M].Name); }
	if (B.Planks.Num() == 0)
	{
		for (const AHabershamZombie* Z : AllZombies())
		{
			const FVector D = Z->Feet() - O.Mid;
			if (FMath::Abs(FVector::DotProduct(D, O.Out)) < 32.0 && FMath::Abs(FVector::DotProduct(D, O.Side())) < O.Half + 24.0 && D.Z > -150.0 && D.Z < O.High) { return TEXT("a zombie stands in it"); }
		}
	}
	return FString();
}

// ---- planks

/** The next one: in the middle first, then above and below. */
AHabersham4DGameMode::FPlank AHabersham4DGameMode::NewPlank(const FBoards& B) const
{
	FPlank P;
	double Best = 1e9;
	for (int32 K = 0; K < B.Slots; ++K)
	{
		const double Off = FMath::Abs(K - 0.55 * (B.Slots - 1));
		if (Off < Best && !B.Planks.ContainsByPredicate([K](const FPlank& O) { return O.Slot == K; })) { Best = Off; P.Slot = K; }
	}
	const FOpening& O = B.Hole;
	const FVector Side = O.Side();
	const FVector Mid = O.Mid + O.Out * (Thick * 0.5) + FVector(0, 0, O.High * (P.Slot + 0.5) / B.Slots);
	double Ends[2];
	for (int32 K = 0; K < 2; ++K)
	{
		FHitResult H;
		const FVector From = Mid + O.Out * 3.0, D = Side * (K ? 1.0 : -1.0);
		Ends[K] = O.Half + FMath::FRandRange(9.0, 17.0);
		if (GetWorld()->LineTraceSingleByObjectType(H, From, From + D * (Ends[K] + 1.0), Walls)) { Ends[K] = FMath::Max(O.Half, H.Distance - 1.0); }
	}
	const double Long = Ends[0] + Ends[1];
	const double Lean = FMath::FRandRange(-1.0, 1.0) * FMath::Min(5.0, FMath::RadiansToDegrees(FMath::Atan2(O.High / B.Slots * 0.30, Long * 0.5)));
	const FVector X = Side.RotateAngleAxis(Lean, O.Out);
	P.At = FTransform(FRotationMatrix::MakeFromXY(X, O.Out).ToQuat(), Mid + Side * (Ends[1] - Ends[0]) * 0.5, FVector(Long, Thick, Wide) / 100.0);
	P.Yaw = FMath::DegreesToRadians((float)P.At.GetRotation().Rotator().Yaw);
	P.Shade = FMath::FRandRange(0.82f, 1.1f);
	return P;
}

/** Where it is now: shaken by a blow, and hanging looser the more it had. */
FTransform AHabersham4DGameMode::PlankAt(const FBoards& B, const FPlank& P) const
{
	const double Loose = 1.0 - P.Holds;
	FTransform X = P.At;
	const double S = P.Shake > 0.0f ? P.Shake * FMath::Sin(P.Shake * 40.0) : 0.0;
	X.SetRotation(FQuat(B.Hole.Out, FMath::DegreesToRadians((P.Slot % 2 ? 1.0 : -1.0) * (Loose * 9.0 + S * 2.0))) * X.GetRotation());
	X.AddToTranslation(B.Hole.Out * (Loose * 2.5 + FMath::Abs(S) * 2.5));
	return X;
}

void AHabersham4DGameMode::DrawBoards()
{
	auto Make = [this](UStaticMesh* M, UMaterialInterface* Mat)
	{
		UInstancedStaticMeshComponent* C = NewObject<UInstancedStaticMeshComponent>(Reg);
		C->SetupAttachment(Reg->GetRootComponent());
		C->SetMobility(EComponentMobility::Movable);
		C->SetStaticMesh(M);
		if (Mat) { C->SetMaterial(0, Mat); C->SetNumCustomDataFloats(4); }
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		return C;
	};
	if (!PlankMesh)
	{
		PlankMesh = Make(HabershamUnitMeshes::Get(TEXT("box"), Reg), Reg->LumberMaterial());
		PlankMesh->RegisterComponent();
		NailMesh = Make(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")), LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Habersham4D/Materials/M_Element.M_Element")));
		NailMesh->SetCastShadow(false);
		NailMesh->SetCullDistances(900, 1200);
		NailMesh->RegisterComponent();
		// Stops you and them. Of a kind nothing else asks about: sight, shots, charges and the ways do not see it.
		BoardsBlock = Make(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")), nullptr);
		BoardsBlock->SetHiddenInGame(true);
		BoardsBlock->SetCastShadow(false);
		BoardsBlock->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		BoardsBlock->SetCollisionObjectType(ECC_Destructible);
		BoardsBlock->SetCollisionResponseToAllChannels(ECR_Ignore);
		BoardsBlock->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
		BoardsBlock->RegisterComponent();
	}
	PlankMesh->ClearInstances();
	NailMesh->ClearInstances();
	auto Put = [&](const FBoards& B, FPlank& P)
	{
		const FTransform X = PlankAt(B, P);
		P.Drawn = PlankMesh->AddInstance(X, true);
		PlankMesh->SetCustomData(P.Drawn, TArray<float>{ 0.50f * P.Shade, 0.335f * P.Shade, 0.17f * P.Shade, P.Yaw }, true);
		return X;
	};
	for (FBoards& B : Boards)
	{
		for (FPlank& P : B.Planks)
		{
			const FTransform X = Put(B, P);
			const double End = X.GetScale3D().X * 50.0 - 5.5;
			const FQuat Turn = FRotationMatrix::MakeFromZ(B.Hole.Out).ToQuat();
			for (int32 K = 0; K < 4; ++K)
			{
				const FVector At = X.GetLocation() + X.GetRotation().RotateVector(FVector(K < 2 ? End : -End, 0.0, K % 2 ? 3.4 : -3.2)) + B.Hole.Out * (Thick * 0.5);
				const int32 N = NailMesh->AddInstance(FTransform(Turn, At, FVector(0.011, 0.011, 0.004)), true);
				NailMesh->SetCustomData(N, TArray<float>{ 0.16f, 0.16f, 0.17f, 0.0f }, true);
			}
		}
		if (B.Id == NailTo) { Put(B, InHand); }
	}
}

/** The number of planks somewhere is another: what is drawn, what stops a body and what the ways cost. */
void AHabersham4DGameMode::BoardsChanged()
{
	Boards.RemoveAll([this](const FBoards& B) { return B.Planks.Num() == 0 && B.Id != NailTo; });
	BoardsAimed = -1;
	BoardsT = T;
	DrawBoards();
	TArray<FZombiePaths::FToll> Tolls;
	BoardsBlock->ClearInstances();
	for (const FBoards& B : Boards)
	{
		if (B.Planks.Num() == 0) { continue; }
		const FOpening& O = B.Hole;
		Tolls.Add({ O.Mid, O.Out, O.Half, O.High, PlankToll * B.Planks.Num() });
		BoardsBlock->AddInstance(FTransform(FRotationMatrix::MakeFromXY(O.Side(), O.Out).ToQuat(), O.Mid + O.Out * 2.0 + FVector(0, 0, O.High * 0.5), FVector(O.Half * 2.0 + 8.0, 6.0, O.High) / 100.0), true);
	}
	ZombiePaths.SetTolls(Tolls);
	FieldWait = 0.0;
}

void AHabersham4DGameMode::ClearBoards()
{
	NailTo = -1;
	bBoardsPosed = false;
	NailAt = PullAt = 0.0;
	bFBoards = bOpeningAimed = false;
	BoardsAimed = -1;
	if (Arsenal) { Arsenal->bLower = false; }
	if (Walker) { Walker->bLightWaits = false; }
	if (Boards.Num() == 0) { return; }
	Boards.Empty();
	BoardsChanged();
}

/** One comes off and falls to pieces. */
void AHabersham4DGameMode::DropPlank(int32 Index, int32 Which, const FVector& Push, bool bLoud)
{
	const FTransform X = Boards[Index].Planks[Which].At;
	Boards[Index].Planks.RemoveAt(Which);
	if (!Rubble) { Rubble = GetWorld()->SpawnActor<AHabershamRubble>(); }
	FHabershamBreak B;
	for (int32 K = 0; K < 7; ++K) { B.Bits.Add({ X.GetLocation(), FLinearColor(0.52f, 0.36f, 0.19f), 1 }); }
	Rubble->Throw(B, X.GetLocation(), Push, X.GetScale3D().X * 35.0, 210.0);
	if (bLoud) { Arsenal->Say(TEXT("SW_Plank"), (float)FMath::GetMappedRangeValueClamped(FVector2D(200.0, 2500.0), FVector2D(0.9, 0.12), FVector::Dist(X.GetLocation(), Walker->Camera->GetComponentLocation())), FMath::FRandRange(0.88f, 1.12f)); }
	BoardsChanged();
}

/** A zombie's blow at them: the loosest plank takes it. */
void AHabersham4DGameMode::HitBoards(int32 Id, float Share)
{
	const int32 I = Boards.IndexOfByPredicate([Id](const FBoards& B) { return B.Id == Id; });
	if (I < 0 || Boards[I].Planks.Num() == 0) { return; }
	FBoards& B = Boards[I];
	int32 Which = FMath::RandHelper(B.Planks.Num());
	for (int32 K = 0; K < B.Planks.Num(); ++K) { if (B.Planks[K].Holds < B.Planks[Which].Holds - 0.001f) { Which = K; } }
	FPlank& P = B.Planks[Which];
	P.Holds -= Share;
	if (P.Holds < 0.01f) { DropPlank(I, Which, B.Hole.Out, true); return; }
	P.Shake = 1.0f;
	Arsenal->Say(TEXT("SW_HitHard"), (float)FMath::GetMappedRangeValueClamped(FVector2D(200.0, 2200.0), FVector2D(0.8, 0.08), FVector::Dist(P.At.GetLocation(), Walker->Camera->GetComponentLocation())), FMath::FRandRange(0.6f, 0.8f));
}

/** A door with planks on it does not swing any more: it is beaten to pieces. */
void AHabersham4DGameMode::SmashDoor(int32 Door)
{
	if (!Doors.IsValidIndex(Door) || !Reg->IsVisibleRecord(Doors[Door].Record)) { return; }
	const FVector At = HabershamCoords::ToUE(Doors[Door].ClosedAt);
	Reg->Lose(Doors[Door].Record);
	Reg->Flush();
	BrokenT = T;
	bDoorCollisionDirty = true;
	if (!Rubble) { Rubble = GetWorld()->SpawnActor<AHabershamRubble>(); }
	FHabershamBreak B;
	for (int32 K = 0; K < 22; ++K) { B.Bits.Add({ At, FLinearColor(0.62f, 0.60f, 0.56f), K % 2 }); }
	Rubble->Throw(B, At, (HabershamCoords::ToUE(Walker->EyePosition()) - At).GetSafeNormal2D(), 60.0, 260.0);
	Arsenal->Say(TEXT("SW_Splinter"), (float)FMath::GetMappedRangeValueClamped(FVector2D(200.0, 2500.0), FVector2D(0.9, 0.12), FVector::Dist(At, Walker->Camera->GetComponentLocation())), 0.8f);
}

/** The wall their nails are in went away. */
void AHabersham4DGameMode::LoosenBoards(const FHabershamHole& Hole)
{
	for (int32 I = Boards.Num() - 1; I >= 0; --I)
	{
		for (int32 K = Boards.IsValidIndex(I) ? Boards[I].Planks.Num() - 1 : -1; K >= 0; --K)
		{
			const FTransform X = Boards[I].Planks[K].At;
			const FVector Half = X.GetRotation().RotateVector(FVector(X.GetScale3D().X * 50.0 - 4.0, 0, 0));
			if (Hole.Edge(X.GetLocation(), 1.0) > 0.0 && Hole.Edge(X.GetLocation() + Half, 1.0) > 0.0 && Hole.Edge(X.GetLocation() - Half, 1.0) > 0.0) { continue; }
			const bool bLast = Boards[I].Planks.Num() == 1;
			DropPlank(I, K, Hole.Normal, false);
			if (bLast) { break; }
		}
	}
}

// ---- what is in the way

/** The Id of the planks crossed between two points at floor level, or -1. */
int32 AHabersham4DGameMode::BoardsOver(const FVector& A, const FVector& B) const
{
	for (const FBoards& X : Boards)
	{
		if (X.Planks.Num() > 0 && FZombiePaths::FToll{ X.Hole.Mid, X.Hole.Out, X.Hole.Half, X.Hole.High, 0.0 }.Crossed(A, B, 24.0)) { return X.Id; }
	}
	return -1;
}

/** For a zombie: the closed door, the planks or the furniture it comes to first between two points. */
int32 AHabersham4DGameMode::AheadOf(const FVector& A, const FVector& B) const
{
	double Far = 0.0;
	const int32 Other = DoorOrBoards(A, B), M = MovableAhead(A, B, Far);
	if (M < 0 || Other < 0) { return M < 0 ? Other : M; }
	const FBoards* X = Boards.FindByPredicate([Other](const FBoards& O) { return O.Id == Other; });
	const FVector At = X ? X->Hole.Mid : HabershamCoords::ToUE(Doors[Other].ClosedAt), Out = X ? X->Hole.Out : AlongX(Doors[Other].ClosedRot + 90.0), Dir = (B - A).GetSafeNormal2D();
	const double Toward = FVector::DotProduct(Dir, Out);
	return FMath::Abs(Toward) > 0.05 && FVector::DotProduct(At - A, Out) / Toward < Far ? Other : M;
}

int32 AHabersham4DGameMode::DoorOrBoards(const FVector& A, const FVector& B) const
{
	const int32 D = ClosedDoorBetween(A, B), P = Boards.Num() > 0 ? BoardsOver(A, B) : -1;
	if (P < 0) { return D; }
	if (D < 0) { return P; }
	const FBoards* X = Boards.FindByPredicate([P](const FBoards& O) { return O.Id == P; });
	return FVector::DotProduct(A - X->Hole.Mid, X->Hole.Out) > 0.0 ? P : D;
}

bool AHabersham4DGameMode::IsBoardedUp(int32 Door) const
{
	return Boards.ContainsByPredicate([Door](const FBoards& B) { return B.Hole.Door == Door && B.Planks.Num() > 0; });
}

/** The plank a line meets, or -1 where it goes between them. */
int32 AHabersham4DGameMode::PlankOn(const FBoards& B, const FVector& From, const FVector& Dir, double Reach, FVector& OutAt) const
{
	const double Toward = FVector::DotProduct(Dir, B.Hole.Out);
	if (FMath::Abs(Toward) < 0.02) { return -1; }
	const double Far = -FVector::DotProduct(From - B.Hole.Mid, B.Hole.Out) / Toward;
	if (Far <= 0.0 || Far > Reach) { return -1; }
	OutAt = From + Dir * Far;
	for (int32 K = 0; K < B.Planks.Num(); ++K)
	{
		const FVector L = B.Planks[K].At.GetRotation().UnrotateVector(OutAt - B.Planks[K].At.GetLocation());
		if (FMath::Abs(L.X) < B.Planks[K].At.GetScale3D().X * 50.0 && FMath::Abs(L.Z) < Wide * 0.5) { return K; }
	}
	return -1;
}

/** Bullets go through lumber and leave chips; buckshot from close by takes the plank it lands on. */
void AHabersham4DGameMode::ShotAtBoards(int32 Kind, const FVector& From, const TArray<FVector>& Dirs)
{
	for (int32 I = Boards.Num() - 1; I >= 0; --I)
	{
		if (!Boards.IsValidIndex(I) || FVector::DistSquared(Boards[I].Hole.Mid, From) > FMath::Square(2500.0)) { continue; }
		const FBoards& B = Boards[I];
		TMap<int32, int32> On;
		const FVector Toward = B.Hole.Out * (FVector::DotProduct(From - B.Hole.Mid, B.Hole.Out) > 0.0 ? 1.0 : -1.0);
		for (const FVector& D : Dirs)
		{
			FVector At;
			FHitResult H;
			const int32 K = PlankOn(B, From, D, 2500.0, At);
			if (K < 0 || GetWorld()->LineTraceSingleByObjectType(H, From, At - D * 8.0, Walls)) { continue; }
			HitMarks->Chip(At + Toward * Thick, Toward, false);
			if (FVector::Dist(From, At) < 380.0) { ++On.FindOrAdd(K); }
		}
		if (Kind != UHabershamWeapons::Shotgun) { continue; }
		for (const auto& One : On) { if (One.Value >= 4) { DropPlank(I, One.Key, -Toward, true); break; } }
	}
}

/** The axe takes a plank out with every blow, a club only knocks on it. False between the planks. */
bool AHabersham4DGameMode::BlowAtBoards(int32 Kind, const FVector& From, const FVector& Dir, double Reach)
{
	for (int32 I = 0; I < Boards.Num(); ++I)
	{
		FVector At;
		const int32 K = PlankOn(Boards[I], From, Dir, Reach, At);
		if (K < 0) { continue; }
		Arsenal->Met(HabershamAxe::EMet::Wall);
		HitMarks->Chip(At - Dir * Thick, -Dir, false);
		if (Kind == UHabershamWeapons::Axe) { DropPlank(I, K, Dir, true); }
		else { Boards[I].Planks[K].Shake = 1.0f; Arsenal->Say(TEXT("SW_HitHard"), 0.7f, FMath::FRandRange(0.8f, 0.95f)); }
		return true;
	}
	return false;
}

// ---- you

/** Stacks of planks beside some of the doors, on the floor. */
void AHabersham4DGameMode::SeedLumber()
{
	Windows.Reset();
	TSet<int32> Opens;
	for (const FDoor& D : Doors) { Opens.Add(D.Record); if (D.Frame >= 0) { Opens.Add(D.Frame); } }
	for (int32 I = 0; I < Reg->Num(); ++I)
	{
		FString C;
		if (Reg->Records[I]->TryGetStringField(TEXT("category"), C) && (C == TEXT("windows") || (C == TEXT("patio_doors") && !Opens.Contains(I)))) { Windows.Add(I); }
	}
	for (const FDoor& D : Doors)
	{
		if (D.bGarage || !Reg->IsVisibleRecord(D.Record) || FMath::FRand() > 0.08f) { continue; }
		const FVector Side = AlongX(D.ClosedRot), Out = FVector(Side.Y, -Side.X, 0.0) * (FMath::RandBool() ? 1.0 : -1.0);
		const FVector Mid = HabershamCoords::ToUE(D.ClosedAt), At = Mid + Out * FMath::FRandRange(110.0, 170.0) + Side * FMath::FRandRange(-50.0, 50.0);
		FHitResult H;
		if (GetWorld()->LineTraceSingleByObjectType(H, Mid + Out * 12.0, At, Walls) || !GetWorld()->LineTraceSingleByObjectType(H, At, At - FVector(0, 0, 170), Walls) || H.ImpactNormal.Z < 0.9) { continue; }
		AddPickup(LumberKind, false, H.ImpactPoint);
	}
}

/** The plank in your hands at NailAt: up from below, held against the wall, and a jolt with every blow. */
void AHabersham4DGameMode::HoldPlank(const FBoards& B)
{
	double Kick = 0.0;
	for (const double H : HitsAt) { if (NailAt >= H) { Kick = FMath::Max(0.0, 1.0 - (NailAt - H) / 0.12); } }
	if (Bodycam) { Bodycam->Nudge = FRotator(-1.1 * Kick, 0.0, 0.7 * Kick); }
	const double In = FMath::InterpEaseOut(0.0, 1.0, FMath::Clamp(NailAt / 0.3, 0.0, 1.0), 2.5);
	FTransform X = InHand.At;
	X.SetRotation(FQuat(B.Hole.Out, FMath::DegreesToRadians(24.0 * (1.0 - In) + 1.2 * Kick)) * X.GetRotation());
	X.AddToTranslation(B.Hole.Out * (30.0 * (1.0 - In) + 1.4 * (NailAt < HitsAt[2] ? 1.0 : 0.0)) - FVector(0, 0, 55.0 * (1.0 - In)));
	PlankMesh->UpdateInstanceTransform(InHand.Drawn, X, true, true, true);
}

void AHabersham4DGameMode::TickBoards(float Dt, bool bGoes)
{
	if (bBoardsPosed) { return; }
	// What was struck shivers.
	for (const FBoards& B : Boards)
	{
		for (const FPlank& P : B.Planks)
		{
			if (P.Shake <= 0.0f) { continue; }
			const_cast<FPlank&>(P).Shake = FMath::Max(0.0f, P.Shake - Dt * 3.0f);
			if (P.Drawn >= 0) { PlankMesh->UpdateInstanceTransform(P.Drawn, PlankAt(B, P), true, true, true); }
		}
	}
	const AHabershamPlayerController* PC = Controller();
	auto LetGo = [this]()      // the plank in hand goes back
	{
		if (NailTo >= 0) { NailTo = -1; BoardsChanged(); }
		NailAt = 0.0;
	};
	BoardsAimed = -1;
	bOpeningAimed = false;
	if (!bGoes || !PC || !Arsenal->IsLoaded()) { LetGo(); PullAt = 0.0; bFBoards = false; Arsenal->bLower = false; Walker->bLightWaits = false; return; }

	const FVector Eye = Walker->Camera->GetComponentLocation(), Dir = HabershamCoords::DirToUE(Walker->LookVector()).GetSafeNormal();
	double Far = 0.0, Best = 1e9;
	for (int32 I = 0; I < Boards.Num(); ++I) { if (AimsAt(Boards[I].Hole, Eye, Dir, Far) && Far < Best) { Best = Far; BoardsAimed = I; } }
	if (BoardsAimed < 0) { bOpeningAimed = FindOpening(Eye, Dir, OpeningAimed); }
	FString Why;
	if (BoardsAimed >= 0) { Why = WhyNotBoard(Boards[BoardsAimed]); }
	else if (bOpeningAimed) { FBoards B; B.Hole = OpeningAimed; Why = WhyNotBoard(B); }
	const bool bCan = (BoardsAimed >= 0 || bOpeningAimed) && Why.IsEmpty();
	const int32 Up = BoardsAimed >= 0 ? Boards[BoardsAimed].Planks.Num() : 0;
	const FString Gap(TEXT("          "));
	if (Up > 0)
	{
		const FString F = Why.IsEmpty() ? FString::Printf(TEXT("Hold F   nail on another plank   (%d of %d)"), Up, Boards[BoardsAimed].Slots) : FString::Printf(TEXT("%d of %d planks: %s"), Up, Boards[BoardsAimed].Slots, *Why);
		DoorHint = F + Gap + TEXT("Hold E   pull one off");
	}
	else if (bOpeningAimed || BoardsAimed >= 0)
	{
		const FString F = Why.IsEmpty() ? FString(TEXT("Hold F   board it up")) : Why;
		DoorHint = DoorHint.IsEmpty() ? F : DoorHint + Gap + F;
	}

	// F: held it nails, tapped it is the flashlight.
	const bool bF = PC->IsInputKeyDown(EKeys::F);
	if (bF && !bFBoards && Walker->bLightWaits && PC->WasInputKeyJustPressed(EKeys::F)) { bFBoards = true; FHeld = 0.0; }
	if (bFBoards && !bF)
	{
		if (FHeld <= TapSeconds) { Walker->SwitchLight(); }
		bFBoards = false;
	}
	if (bFBoards) { FHeld += Dt; }
	const bool bNails = bFBoards && FHeld > TapSeconds && bCan;
	if (!bNails) { LetGo(); }
	else
	{
		if (NailTo < 0)
		{
			if (BoardsAimed < 0) { BoardsAimed = Boards.Add(MakeBoards(OpeningAimed, Eye)); }
			const int32 I = BoardsAimed;
			InHand = NewPlank(Boards[I]);
			InHand.Holds = 1.0f;
			NailTo = Boards[I].Id;
			NailAt = 0.0;
			BoardsChanged();
			Arsenal->Say(TEXT("SW_Take"), 0.5f, 0.75f);
		}
		const int32 I = Boards.IndexOfByPredicate([this](const FBoards& B) { return B.Id == NailTo; });
		if (I < 0 || (BoardsAimed >= 0 && I != BoardsAimed)) { LetGo(); }
		else
		{
			const double Was = NailAt;
			NailAt += Dt / NailSeconds;
			for (const double H : HitsAt)
			{
				if (Was < H && NailAt >= H)
				{
					Arsenal->Say(TEXT("SW_Hammer"), 0.75f, FMath::FRandRange(0.92f, 1.08f) + (float)(H * 0.12));
					NoiseLeft = FMath::Max(NoiseLeft, 0.5);
				}
			}
			HoldPlank(Boards[I]);
			if (NailAt >= 1.0)
			{
				Boards[I].Planks.Add(InHand);
				NailTo = -1;
				NailAt = 0.0;
				--Planks;
				BoardsChanged();
			}
		}
	}

	// E: your own planks come off whole.
	if (!bNails && Up > 0 && BoardsAimed >= 0 && PickupAimed < 0 && PC->IsInputKeyDown(EKeys::E))
	{
		PullAt += Dt / PullSeconds;
		if (PullAt >= 1.0)
		{
			PullAt = 0.0;
			Boards[BoardsAimed].Planks.Pop();
			Planks = FMath::Min(MaxPlanks, Planks + 1);
			Arsenal->Say(TEXT("SW_Plank"), 0.6f, FMath::FRandRange(1.05f, 1.2f));
			NoiseLeft = FMath::Max(NoiseLeft, 0.5);
			BoardsChanged();
		}
		else { Boards[BoardsAimed].Planks.Last().Shake = 0.35f; }
	}
	else { PullAt = 0.0; }
	Arsenal->bLower = bNails || PullAt > 0.0;
	Walker->bLightWaits = bCan || bFBoards;
}

/** For the shot list: "boards": how many planks on the opening in the crosshair, "boards_loose": how many blows it had, "nail": 0 to 1, the next one going up. */
void AHabersham4DGameMode::PoseBoards(const TSharedPtr<FJsonObject>& Shot)
{
	int32 Count = 0, Had = 0;
	if (!Shot->TryGetNumberField(TEXT("boards"), Count) || !Arsenal || !Arsenal->IsLoaded()) { return; }
	if (CollisionT != T) { BuildCollision(); }
	const FVector Eye = HabershamCoords::ToUE(Walker->EyePosition());
	FOpening O;
	if (!FindOpening(Eye, HabershamCoords::DirToUE(Walker->LookVector()).GetSafeNormal(), O)) { UE_LOG(LogHabersham, Warning, TEXT("Nothing to board up there")); return; }
	FBoards B = MakeBoards(O, Eye);
	while (B.Planks.Num() < FMath::Min(Count, B.Slots)) { B.Planks.Add(NewPlank(B)); }
	Boards.Add(B);
	BoardsChanged();
	Shot->TryGetNumberField(TEXT("boards_loose"), Had);
	while (Had-- > 0) { HitBoards(B.Id, BoardBlow(1)); }
	bBoardsPosed = Shot->TryGetNumberField(TEXT("nail"), NailAt);
	if (bBoardsPosed) { InHand = NewPlank(B); NailTo = B.Id; Arsenal->bLower = true; }
	DrawBoards();
	if (bBoardsPosed) { HoldPlank(Boards.Last()); }
}

// ---- the test

void AHabersham4DGameMode::TestBoards()
{
	static FVector In, Off, Hall, Alt;
	static int32 Waited = 0, Had = 0, Turn = 0, Frames = 0, Grabs = 0;
	static double Before = 0.0, Took = 0.0, Around = 0.0;
	static TArray<int32> Left;
	auto Walk = [this](const FVector& A, const FVector& B)
	{
		const int32 From = ZombiePaths.Nearest(A), To = ZombiePaths.Nearest(B);
		if (From < 0 || To < 0) { return -1.0; }
		ZombiePaths.Begin(From, To, 20000.0, 60000);
		ZombiePaths.Step(1e6);
		return ZombiePaths.Reached() ? ZombiePaths.CostTo(To) / 100.0 : -1.0;
	};
	auto AimAt = [this](const FVector& At)
	{
		const FVector D = HabershamCoords::DirFromUE(At - HabershamCoords::ToUE(Walker->EyePosition())).GetSafeNormal();
		Walker->TurnTo(FMath::RadiansToDegrees(FMath::Atan2(-D.X, -D.Z)), FMath::RadiansToDegrees(FMath::Asin(D.Y)));
	};
	auto Stand = [&](const FVector& At, const FVector& Look) { Walker->SetFeetPosition(HabershamCoords::FromUE(At)); AimAt(Look); };
	auto Up = [this]() { return Boards.Num() > 0 ? Boards[0].Planks.Num() : 0; };
	auto Fill = [this](const FOpening& O, int32 Count) { FBoards B = MakeBoards(O, HabershamCoords::ToUE(Walker->EyePosition())); while (B.Planks.Num() < FMath::Min(Count, B.Slots)) { B.Planks.Add(NewPlank(B)); } Boards.Add(B); BoardsChanged(); return B.Id; };
	static FOpening Way, Other;
	static FHabershamHole Beside;
	PlayerHealth = 100.0f;
	switch (TestStep)
	{
	case 0:
	{
		T = T1;
		int32 Unit = 0;
		for (int32 I = 0; I < Apartments.Num(); ++I) { FString L; Apartments[I]->TryGetStringField(TEXT("level"), L); if (L == TEXT("L2")) { Unit = I; break; } }
		EnterWalk(Unit, false);
		SetZombieMode(true);
		TestWait = 20;
		TestStep = 1;
		break;
	}
	case 1:    // a doorway that is the only way into a room, and one with another way round
	{
		if (!Arsenal || !Arsenal->IsLoaded()) { UE_LOG(LogHabersham, Display, TEXT("  no weapons here: nothing to check")); SetZombieMode(false); EndTest(TestFailures == 0); return; }
		Check(Planks == PlanksAtFirst && Pickups.ContainsByPredicate([](const FPickup& P) { return P.IsLumber(); }), FString::Printf(TEXT("you start with %d planks, and more lie about"), Planks));
		FMath::RandInit(9);
		const FVector You = HabershamCoords::ToUE(Walker->FeetPosition());
		Way.Door = Other.Door = -1;
		Around = 1e9;
		for (int32 I = 0; I < Doors.Num(); ++I)
		{
			const FDoor& D = Doors[I];
			const FVector At = HabershamCoords::ToUE(D.ClosedAt);
			if (D.bGarage || !Reg->IsVisibleRecord(D.Record) || FMath::Abs(At.Z - You.Z - 100.0) > 40.0 || FVector::Dist2D(At, You) > 4000.0) { continue; }
			const FVector Side = AlongX(D.ClosedRot), Out(Side.Y, -Side.X, 0.0), Low(At.X, At.Y, At.Z - Reg->SizeOf(D.Record).Y * 50.0 + 2.0);
			FHitResult H;
			if (GetWorld()->LineTraceSingleByObjectType(H, At + Out * 150.0, At + Out * 12.0, Walls) || GetWorld()->LineTraceSingleByObjectType(H, At - Out * 150.0, At - Out * 12.0, Walls)) { continue; }
			const FVector A = Low + Out * 105.0, B = Low - Out * 105.0;
			const double Through = Walk(A, B);
			if (Through < 0.0 || Through > 3.5) { continue; }
			FOpening O;
			O.Mid = Low; O.Out = Out; O.Half = Reg->SizeOf(D.Record).X * 50.0; O.High = Reg->SizeOf(D.Record).Y * 100.0; O.Door = I;
			ZombiePaths.SetTolls({ { O.Mid, O.Out, O.Half, O.High, 90000.0 } });
			// A: the side that has no other way out.
			auto Within = [&](const FVector& P)
			{
				double Most = 0.0;
				TArray<TPair<int32, double>> F;
				ZombiePaths.Begin(ZombiePaths.Nearest(P), -1, 4000.0, 60000);
				ZombiePaths.Step(1e6);
				ZombiePaths.Found(F);
				for (const auto& S : F) { if (ZombiePaths.CostTo(S.Key) < 80000.0) { Most = FMath::Max(Most, S.Value); } }
				return Most;
			};
			const double Room = Within(A);
			if (Room > 2200.0 || Within(B) < 3000.0) { ZombiePaths.SetTolls({}); continue; }
			// With a wall beside it that a second way can be cut through.
			for (const double S : { 1.0, -1.0 })
			{
				const FVector P = Low + Side * S * (O.Half + 85.0);
				FHabershamHole X;
				if (Other.Door >= 0 || !GetWorld()->LineTraceSingleByObjectType(H, P + Out * 70.0 + FVector(0, 0, 100), P + FVector(0, 0, 100) - Out * 20.0, Walls) || H.Distance < 40.0) { continue; }
				X.At = H.ImpactPoint;
				X.Normal = H.ImpactNormal;
				X.Radius = 60.0;
				X.Depth = 45.0;
				X.Down = 45.0;
				Breach(X, 200.0, 0);
				const double Cut = Walk(A, B);
				if (Cut > 0.0 && Cut < 12.0) { UE_LOG(LogHabersham, Display, TEXT("    the room goes %.1f m deep"), Room / 100.0); Way = Other = O; In = Off = A; Hall = Alt = B; Around = Cut; Beside = X; }
				MendBuildings();
			}
			ZombiePaths.SetTolls({});
			if (Other.Door >= 0) { break; }
		}
		Check(Way.Door >= 0, FString::Printf(TEXT("a doorway that is the only way in (%s, faces %s)"), *HabershamCoords::FromUE(Way.Mid).ToCompactString(), *HabershamCoords::DirFromUE(Way.Out).ToCompactString()));
		Check(Other.Door >= 0 && Around < 15.0, FString::Printf(TEXT("and a wall beside it that a second way can be cut through (%.1f m)"), Around));
		if (Way.Door < 0 || Other.Door < 0) { SetZombieMode(false); EndTest(false); return; }
		// Stacks lie beside doors by chance, and one within reach of where this stands would be picked up while it counts.
		for (FPickup& P : Pickups) { if (P.IsLumber() && !P.bTaken) { P.bTaken = true; HidePickup(P); } }
		Planks = 8;
		bZombiePlacing = false;
		Stand(In, Way.Mid + FVector(0, 0, 105));
		if (Doors[Way.Door].Open <= 0.0) { UseDoor(Way.Door); }
		Doors[Way.Door].Open = Doors[Way.Door].Target = 1.0;
		PoseDoor(Doors[Way.Door]);
		bDoorCollisionDirty = true;
		TestWait = 40;
		TestStep = 2;
		break;
	}
	case 2:
		AimAt(Way.Mid + FVector(0, 0, 105));
		Check(DoorHint.Contains(TEXT("Hold F")), FString::Printf(TEXT("it offers to board it up: %s"), *DoorHint));
		Had = Walker->Flashlight->IsVisible() ? 1 : 0;
		TestKey(EKeys::F, true);
		Waited = 0;
		Left.Reset();
		TestStep = 3;
		break;
	case 3:    // F held down: six planks, one after another
		++Waited;
		if (Up() > Left.Num()) { Left.Add(Waited); }
		if (Up() < 6 && Waited < 60 * 9) { return; }
		if (Left.Num() < 6) { Check(false, FString::Printf(TEXT("only %d planks went up"), Left.Num())); TestKey(EKeys::F, false); SetZombieMode(false); EndTest(false); return; }
		Check(Left[0] > 55 && Left[0] < 90 && Left[5] - Left[0] > 280 && Left[5] - Left[0] < 340, FString::Printf(TEXT("six planks, the first after %.1f s and the last after %.1f s"), Left[0] / 60.0, Left[5] / 60.0));
		TestWait = 40;
		TestStep = 4;
		break;
	case 4:
		Check(Up() == 6 && Planks == 2, FString::Printf(TEXT("no more than six go on, %d left to carry"), Planks));
		TestKey(EKeys::F, false);
		TestWait = 3;
		TestStep = 5;
		break;
	case 5:
	{
		Check((Walker->Flashlight->IsVisible() ? 1 : 0) == Had, TEXT("holding F left the flashlight alone"));
		int32 Flat = 0;
		for (const FPlank& P : Boards[0].Planks) { FHitResult H; const FVector E = P.At.GetLocation() + P.At.GetRotation().GetAxisX() * (P.At.GetScale3D().X * 50.0 - 3.0); Flat += GetWorld()->LineTraceSingleByObjectType(H, E + Way.Out * 30.0, E - Way.Out * 12.0, Walls) && FMath::Abs(FVector::DotProduct(H.ImpactPoint - E, Way.Out) + Thick * 0.5) < 5.0 ? 1 : 0; }
		Check(Flat >= 5, FString::Printf(TEXT("%d of 6 lie flat on the wall"), Flat));
		// Walking at it.
		TestKey(EKeys::W, true);
		Waited = 0;
		TestWait = 90;
		TestStep = 6;
		break;
	}
	case 6:
	{
		TestKey(EKeys::W, false);
		const double Gone = FVector::DotProduct(HabershamCoords::ToUE(Walker->FeetPosition()) - Boards[0].Hole.Mid, Way.Out);
		Check(Gone > 20.0 && Gone < 60.0, FString::Printf(TEXT("you cannot walk through (%.0f cm before it): you are shut in"), Gone));
		UseDoor(Way.Door);
		Check(Doors[Way.Door].Target > 0.5, TEXT("and the door behind it does not move"));
		FHitResult H;
		Check(!GetWorld()->LineTraceSingleByObjectType(H, In + FVector(0, 0, 120), Hall + FVector(0, 0, 120), Walls), TEXT("you can see and shoot between the planks"));
		Stand(In, Way.Mid + FVector(0, 0, 105));
		TestKey(EKeys::E, true);
		TestWait = 48;
		TestStep = 7;
		break;
	}
	case 7:
		TestKey(EKeys::E, false);
		Check(Up() == 5 && Planks == 3, FString::Printf(TEXT("E held down pulls one off again: %d up, %d to carry"), Up(), Planks));
		TestTap(EKeys::F);
		TestWait = 6;
		TestStep = 8;
		break;
	case 8:
		Check((Walker->Flashlight->IsVisible() ? 1 : 0) != Had && Up() == 5, TEXT("a tap on F is still the flashlight"));
		// One on the other side, at the planks.
		if (!Zombie) { Zombie = MakeZombie(Hall, ZombieModel(0)); }
		if (!Zombie) { Check(false, TEXT("no zombie models")); SetZombieMode(false); EndTest(false); return; }
		Zombie->SetWay(AHabershamZombie::Wild, true);
		Zombie->PlaceAt(Way.Mid - Way.Out * 40.0 + FVector(0, 0, 3), 0.0);
		Zombie->Pose(TEXT("idle"), 0.5);
		Arsenal->Give(UHabershamWeapons::Revolver);
		Arsenal->Take(UHabershamWeapons::Revolver);
		TestWait = 60;
		TestStep = 9;
		break;
	case 9:
		AimAt(Zombie->Feet() + FVector(0, 0, 115));
		Zombie->Health = 1000.0f;      // one shot of the revolver would kill it
		Took = Zombie->Health;
		TestTap(EKeys::LeftMouseButton);
		TestWait = 12;
		TestStep = 10;
		break;
	case 10:
		Check(Zombie->Health < Took, FString::Printf(TEXT("a shot through the boards hits it (%.0f to %.0f)"), Took, Zombie->Health));
		Zombie->Health = 1000.0f;
		Arsenal->Take(UHabershamWeapons::Knife);
		Walker->SetFeetPosition(HabershamCoords::FromUE(Way.Mid + Way.Out * 45.0));
		TestWait = 60;
		TestStep = 11;
		break;
	case 11:
		AimAt(Zombie->Feet() + FVector(0, 0, 115));
		Took = Zombie->Health;
		TestTap(EKeys::LeftMouseButton);
		TestWait = 40;
		TestStep = 12;
		break;
	case 12:
		Check(Zombie->Health < Took, FString::Printf(TEXT("the knife reaches it too (%.0f to %.0f)"), Took, Zombie->Health));
		Check(Up() == 5, TEXT("the planks are still up"));
		Zombie->Destroy();
		Zombie = MakeZombie(Hall, ZombieModel(0));
		Zombie->SetWay(AHabershamZombie::Wild, true);
		Zombie->PlaceAt(Hall, 0.0);
		Zombie->Mood = AHabershamZombie::EMood::Chase;
		Turn = Waited = Frames = 0;
		Grabs = ZombieBlows;
		Left.Reset();
		TestStep = 13;
		break;
	case 13:    // it reaches through while you stand against them, and tears them off
	{
		if (Zombie->Mood == AHabershamZombie::EMood::Idle || Zombie->Mood == AHabershamZombie::EMood::Wander) { Zombie->Mood = AHabershamZombie::EMood::Chase; }
		if (ZombieBlows > Grabs && Frames == 0)
		{
			Frames = 1;
			Check(Up() > 0, FString::Printf(TEXT("standing against the boards it gets hold of you, after %.1f s"), Waited / 60.0));
			Stand(In + Way.Out * 60.0, Way.Mid + FVector(0, 0, 105));
			ClearBoards();
			Fill(Way, 6);
			Zombie->PlaceAt(Hall, 0.0);
			Zombie->Mood = AHabershamZombie::EMood::Chase;
			Waited = 0;
			Grabs = ZombieBlows;
			return;
		}
		if (++Waited > 60 * 60) { Check(false, FString::Printf(TEXT("a minute and still %d planks (%s)"), Up(), *ZombieLine())); TestStep = 14; return; }
		if (Frames == 0) { return; }
		if (Up() < 6 - Left.Num()) { Left.Add(Waited); if (Up() > 0) { Check(ZombieBlows == Grabs, FString::Printf(TEXT("%d planks after %.1f s"), Up(), Waited / 60.0)); } }
		if (Up() > 0) { return; }
		Took = Waited / 60.0;
		Check(Took > 8.0 && Took < 45.0, FString::Printf(TEXT("one zombie needs %.1f s for six planks in the first round"), Took));
		Waited = 0;
		TestStep = 14;
		break;
	}
	case 14:    // through it comes
		if (ZombieBlows == Grabs && ++Waited < 60 * 15) { return; }
		Check(ZombieBlows > Grabs, FString::Printf(TEXT("then it comes in and strikes, %.1f s later"), Waited / 60.0));
		Check(BoardBlow(1) < 0.34f && BoardBlow(10) > 1.8f * BoardBlow(1) && BoardBlow(40) <= 1.0f, FString::Printf(TEXT("a plank holds %.1f blows in round 1, %.1f in round 10, %.1f in round 30"), 1.0 / BoardBlow(1), 1.0 / BoardBlow(10), 1.0 / BoardBlow(30)));
		// A closed door with planks behind it.
		ClearBoards();
		Stand(In + Way.Out * 60.0, Way.Mid + FVector(0, 0, 105));
		Doors[Way.Door].Open = Doors[Way.Door].Target = 0.0;
		PoseDoor(Doors[Way.Door]);
		Reg->Flush();
		bDoorCollisionDirty = true;
		Fill(Way, 2);
		Zombie->PlaceAt(Hall, 0.0);
		Zombie->Mood = AHabershamZombie::EMood::Chase;
		Waited = 0;
		TestStep = 15;
		break;
	case 15:
		if (Zombie->Mood == AHabershamZombie::EMood::Idle || Zombie->Mood == AHabershamZombie::EMood::Wander) { Zombie->Mood = AHabershamZombie::EMood::Chase; }
		if (Reg->IsVisibleRecord(Doors[Way.Door].Record) && ++Waited < 60 * 20) { return; }
		Check(!Reg->IsVisibleRecord(Doors[Way.Door].Record) && Up() == 2, FString::Printf(TEXT("a boarded door is beaten to pieces first (%.1f s), then the %d planks"), Waited / 60.0, Up()));
		Zombie->Destroy();
		Zombie = nullptr;
		bZombiePlacing = false;
		// The axe on your own planks.
		Stand(Way.Mid + Way.Out * 85.0, Boards[0].Planks[0].At.GetLocation());
		Arsenal->Take(UHabershamWeapons::Axe);
		TestWait = 60;
		TestStep = 16;
		break;
	case 16:
		AimAt(Boards[0].Planks[0].At.GetLocation());
		TestTap(EKeys::LeftMouseButton);
		TestWait = 70;
		TestStep = 17;
		break;
	case 17:
		Check(Up() == 1, FString::Printf(TEXT("the axe takes one out (%d left)"), Up()));
		Explode(Way.Mid + Way.Out * 2.0 + Way.Side() * (Way.Half + 25.0) + FVector(0, 0, 100), Way.Out);
		Check(Boards.Num() == 0, TEXT("a charge beside it takes the rest"));
		MendBuildings();
		Check(Reg->IsVisibleRecord(Doors[Way.Door].Record) && !Reg->IsBroken(), TEXT("the door stands again afterward"));
		// Another way near by, cut with a tool: they go round.
		Doors[Way.Door].Open = Doors[Way.Door].Target = 1.0;
		Breach(Beside, 200.0, 0);
		Stand(Off, Other.Mid + FVector(0, 0, 105));
		Before = Walk(Alt, Off);
		Fill(Other, 6);
		{
			const double Now = Walk(Alt, Off);
			bool bCrosses = false;
			const TArray<FVector> P = ZombiePaths.Path();
			FVector From = Alt;
			for (const FVector& X : P) { bCrosses |= BoardsOver(From, X) >= 0; From = X; }
			Check(!bCrosses && Now > Before + 1.0 && Now < 17.0, FString::Printf(TEXT("boarded up, the way is %.1f m round instead of %.1f m through"), Now, Before));
			ClearBoards();
			Fill(Other, 1);
			const double One = Walk(Alt, Off);
			Check(One < Now + 0.1, FString::Printf(TEXT("a single plank counts for %.1f m"), One - Before));
			ClearBoards();
			Check(FMath::Abs(Walk(Alt, Off) - Before) < 0.1, TEXT("without them it is as short as before"));
		}
		TestWait = 30;
		TestStep = 18;
		break;
	case 18:    // a hole in a wall
	{
		FHitResult H;
		const FVector Mid = Off + FVector(0, 0, 120);
		bool bFound = false;
		for (int32 K = 0; K < 72 && !bFound; ++K)
		{
			const FVector D = FRotator(0, K * 5.0, 0).Vector();
			if (!GetWorld()->LineTraceSingleByObjectType(H, Mid, Mid + D * 400.0, Walls) || H.Distance < 60.0 || FMath::Abs(H.ImpactNormal.Z) > 0.1 || FVector::DotProduct(-D, H.ImpactNormal) < 0.97) { continue; }
			Stand(H.ImpactPoint + H.ImpactNormal * 110.0 - FVector(0, 0, 118), H.ImpactPoint);
			FOpening O;
			const FVector Eye = HabershamCoords::ToUE(Walker->EyePosition()), Dir = HabershamCoords::DirToUE(Walker->LookVector()).GetSafeNormal();
			if (FindOpening(Eye, Dir, O)) { continue; }
			FHabershamHole X;
			X.At = H.ImpactPoint;
			X.Normal = H.ImpactNormal;
			X.Radius = 60.0;
			X.Depth = 40.0;
			X.Down = 45.0;
			Breach(X, 200.0, 2);
			bFound = FindOpening(Eye, Dir, O) && O.bHole;
			if (!bFound) { MendBuildings(); continue; }
			Check(O.Half > 40.0 && O.Half < 80.0 && O.High > 100.0, FString::Printf(TEXT("a hole can be boarded up as well (%.0f by %.0f cm)"), O.Half * 2.0, O.High));
			const int32 Id = Fill(O, 6);
			Check(Boards.Num() == 1 && Boards[0].Id == Id && Up() >= 3, FString::Printf(TEXT("%d planks over it"), Up()));
		}
		Check(bFound, TEXT("found a wall to try it on"));
		// Planks from the ground, and from walls.
		Planks = 18;
		AddPickup(LumberKind, false, HabershamCoords::ToUE(Walker->FeetPosition()));
		TestWait = 5;
		TestStep = 19;
		break;
	}
	case 19:
		Check(Planks == MaxPlanks, FString::Printf(TEXT("walking over a stack picks it up, to %d at most"), Planks));
		// Shut in, with a round on.
		StartRounds();
		Stand(In + Way.Out * 60.0, Way.Mid + FVector(0, 0, 105));
		Fill(Way, 6);
		Waited = Frames = Turn = 0;
		Left.Reset();
		TestStep = 20;
		break;
	case 20:
		if (SpawnSpots.Num() == 0 && ++Waited < 1800) { return; }
		Game.Number = 4;
		Game.Phase = ERound::Fight;
		Game.ToCome = ZombiesIn(4);
		Waited = 0;
		TestStep = 21;
		break;
	case 21:
	{
		++Waited;
		int32 At = 0, Astray = 0;
		for (const AHabershamZombie* Z : AllZombies()) { At += Z->Mood == AHabershamZombie::EMood::Break ? 1 : 0; Astray += Z->Lost > 4.0 ? 1 : 0; }
		Frames = FMath::Max(Frames, At);
		Turn = FMath::Max(Turn, Astray);
		if (Up() < 6 - Left.Num()) { Left.Add(Waited); }
		if (Up() > 0 && Waited < 60 * 90) { return; }
		Check(Up() == 0, FString::Printf(TEXT("a crowd finds you shut in: %d planks left after %.0f s"), Up(), Waited / 60.0));
		if (Left.Num() == 6) { Check((Left[5] - Left[0]) / 60.0 < 16.0 && Frames > 1, FString::Printf(TEXT("up to %d at the boards at once: the last five planks went in %.1f s"), Frames, (Left[5] - Left[0]) / 60.0)); }
		Check(Turn == 0, FString::Printf(TEXT("at most %d without a way to you"), Turn));
		Waited = 0;
		Grabs = ZombieBlows;
		TestStep = 22;
		break;
	}
	case 22:
		if (ZombieBlows == Grabs && ++Waited < 60 * 15) { return; }
		Check(ZombieBlows > Grabs, FString::Printf(TEXT("and then they are in, %.1f s later"), Waited / 60.0));
		Had = WoodSplit;
		SetZombieMode(false);
		Check(Boards.Num() == 0 && (!BoardsBlock || BoardsBlock->GetInstanceCount() == 0) && !Reg->IsBroken(), FString::Printf(TEXT("zombie mode off: no planks left behind (%d pieces of wood came out of the walls)"), Had));
		EndTest(TestFailures == 0);
		break;
	default:
		break;
	}
}
