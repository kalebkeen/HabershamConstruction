// Moving the furniture in zombie mode: hold Q at a sofa, a bed, a dresser or a loose appliance and walk, and it comes along: pushed
// or pulled over the floor, the heavier the slower, the wheel turns it. Walls, doors, planks and other furniture stop it, and so does a
// zombie in its way. The model has no furniture: finished apartments get some while zombie mode is on (JobData/data/furniture.json, made by
// Pipeline/furniture.py). Refrigerators, ranges, washers and dryers are the model's own and move as well; what is built in does not.
// A piece in a doorway stops zombies until they have shoved it aside or beaten it to pieces. A way through one counts as a longer walk
// (FZombiePaths::FBlock), so they go round where that is near. Everything is back in its place when the mode ends or a game starts.
#include "Game/Habersham4DGameMode.h"
#include "Habersham4D.h"
#include "Data/HabershamCoords.h"
#include "Game/HabershamPlayerController.h"
#include "Pawns/WalkPawn.h"
#include "Pawns/Weapons.h"
#include "Pawns/ZombiePawn.h"
#include "Sim/ZombiePaths.h"
#include "View/ElementsActor.h"
#include "View/HitMarks.h"
#include "View/Rubble.h"
#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "InputCoreTypes.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	constexpr double GrabFrom = 240.0;         // cm from the eye
	constexpr double GrabNear = 80.0;          // and from the feet
	constexpr double OnFloor = 6.0;            // how uneven a floor it goes over
	constexpr double Foot = 4.0;               // the floor is felt with a ball, not a line, which falls through the seam between two panels
	constexpr double YouWide = AHabershamWalkPawn::Radius * 100.0 + 1.0;
	const FCollisionObjectQueryParams Standing(ECC_WorldStatic);
	const FTransform Nowhere(FQuat::Identity, FVector(0, 0, -60000.0), FVector(0.01));
	/** The loose ones among the appliances, and what they weigh (kg). */
	struct FLooseOne { const TCHAR* Name; double Kg; };
	const TMap<FString, FLooseOne> LooseOnes = {
		{ TEXT("refrigerator"), FLooseOne{ TEXT("refrigerator"), 110.0 } }, { TEXT("range"), FLooseOne{ TEXT("range"), 70.0 } }, { TEXT("range_ada"), FLooseOne{ TEXT("range"), 70.0 } },
		{ TEXT("washer"), FLooseOne{ TEXT("washer"), 75.0 } }, { TEXT("washer_ada"), FLooseOne{ TEXT("washer"), 75.0 } }, { TEXT("dryer"), FLooseOne{ TEXT("dryer"), 50.0 } }, { TEXT("dryer_ada"), FLooseOne{ TEXT("dryer"), 50.0 } } };
	const TSet<FString> BuiltIn = { TEXT("cabinets"), TEXT("countertops"), TEXT("plumbing_fixtures"), TEXT("toilets"), TEXT("tubs_showers"), TEXT("appliances"), TEXT("hvac_equipment"), TEXT("water_heaters") };

	/** How far a point is from a box standing on the floor; below 0 inside it. */
	double OffBox(const FVector& At, double Yaw, const FVector2D& Half, const FVector& P)
	{
		const FVector2D L = FVector2D(P - At).GetRotated(-Yaw), D(FMath::Abs(L.X) - Half.X, FMath::Abs(L.Y) - Half.Y);
		return D.X <= 0.0 && D.Y <= 0.0 ? FMath::Max(D.X, D.Y) : FVector2D(FMath::Max(D.X, 0.0), FMath::Max(D.Y, 0.0)).Size();
	}

	FVector2D AxisOf(double Yaw) { return FVector2D(1.0, 0.0).GetRotated(Yaw); }

	/** Two of them on the same spot of the floor. */
	bool Meets(const FVector& A, double YawA, const FVector2D& HalfA, const FVector& B, double YawB, const FVector2D& HalfB)
	{
		const FVector2D Ax = AxisOf(YawA), Ay = AxisOf(YawA + 90.0), Bx = AxisOf(YawB), By = AxisOf(YawB + 90.0), D(B - A);
		for (const FVector2D& N : { Ax, Ay, Bx, By })
		{
			const double R = HalfA.X * FMath::Abs(Ax | N) + HalfA.Y * FMath::Abs(Ay | N) + HalfB.X * FMath::Abs(Bx | N) + HalfB.Y * FMath::Abs(By | N);
			if (FMath::Abs(D | N) >= R) { return false; }
		}
		return true;
	}

	/** The boxes it is bumped into: a seat or a mattress, and the back behind it. */
	bool PartOf(const FString& Model, int32 K, const FVector& At, double Yaw, const FVector2D& Half, double High, FTransform& Out)
	{
		double Low = 1.0, Back = 0.0;
		if (Model == TEXT("sofa")) { Low = 0.62; Back = 0.27; }
		else if (Model == TEXT("armchair")) { Low = 0.56; Back = 0.25; }
		else if (Model == TEXT("queen_bed")) { Low = 0.54; Back = 0.05; }
		else if (Model == TEXT("nightstand")) { Low = 0.55; }
		if (K == 1 && Back <= 0.0) { return false; }
		const double Tall = K == 1 ? High : High * Low, Deep = K == 1 ? Half.Y * Back : Half.Y;
		const FQuat Q = FRotator(0.0, Yaw, 0.0).Quaternion();
		Out = FTransform(Q, At + Q.RotateVector(FVector(0.0, Deep - Half.Y, Tall * 0.5)), FVector(Half.X * 2.0, Deep * 2.0, Tall) / 100.0);
		return true;
	}
}

// ---- what there is

void AHabersham4DGameMode::ReadFurniture()
{
	if (bFurnitureRead) { return; }
	bFurnitureRead = true;
	FString Text;
	TSharedPtr<FJsonObject> J;
	if (!FFileHelper::LoadFileToString(Text, *FPaths::Combine(DataDir(), TEXT("furniture.json"))) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), J) || !J.IsValid())
	{
		UE_LOG(LogHabersham, Warning, TEXT("No furniture.json: only the appliances can be moved"));
		return;
	}
	const TMap<FString, FString> Names = { { TEXT("queen_bed"), TEXT("bed") }, { TEXT("coffee_table"), TEXT("coffee table") } };
	const TSharedPtr<FJsonObject>* Models = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* All = nullptr;
	if (!J->TryGetObjectField(TEXT("models"), Models) || !J->TryGetArrayField(TEXT("pieces"), All)) { return; }
	for (const auto& One : (*Models)->Values)
	{
		const TSharedPtr<FJsonObject> O = One.Value->AsObject();
		const TArray<TSharedPtr<FJsonValue>>& S = O->GetArrayField(TEXT("size"));
		FMovableKind K;
		K.Model = FString(One.Key);
		K.Name = Names.Contains(K.Model) ? Names[K.Model] : K.Model;
		K.Size = FVector(S[0]->AsNumber(), S[1]->AsNumber(), S[2]->AsNumber());
		K.Kg = O->GetNumberField(TEXT("kg"));
		MovableKinds.Add(K);
	}
	for (const auto& One : *All)
	{
		const TSharedPtr<FJsonObject> O = One->AsObject();
		const FString Model = O->GetStringField(TEXT("model"));
		const TArray<TSharedPtr<FJsonValue>>& A = O->GetArrayField(TEXT("at"));
		FMovablePlace P;
		P.Kind = MovableKinds.IndexOfByPredicate([&](const FMovableKind& K) { return K.Model == Model; });
		if (P.Kind < 0) { continue; }
		P.At = FVector(A[0]->AsNumber(), O->GetNumberField(TEXT("floor")), A[1]->AsNumber());
		P.Rot = O->GetNumberField(TEXT("rot"));
		P.Unit = O->GetStringField(TEXT("building")) + TEXT("|") + O->GetStringField(TEXT("unit"));
		MovablePlaces.Add(P);
	}
}

/** A piece that a wall or a fixture was moved into (G, GameModeMove.cpp) stands in the nearest free spot beside it; false when there is none. */
bool AHabersham4DGameMode::ClearOfMoved(FMovable& M, int32 FirstPiece) const
{
	if (Mv.Moved.Num() == 0) { return true; }
	static const TSet<FName> Solid = { "wall_framing", "drywall", "cabinets", "countertops", "plumbing_fixtures", "toilets", "tubs_showers", "appliances", "water_heaters" };
	const double Far = FMath::Min(90.0, M.Half.GetMin() * 2.0 + 8.0);      // not over a wall into the next room
	TArray<int32> Near;
	bool bHit = false;
	auto On = [&](int32 I, const FVector& At)
	{
		const FVector C = HabershamCoords::ToUE(Reg->CenterOf(I)), Size = Reg->SizeOf(I) * 100.0;
		if (C.Z - Size.Y * 0.5 > At.Z + M.High || C.Z + Size.Y * 0.5 < At.Z + 5.0) { return false; }
		return Meets(At, M.Yaw, M.Half - FVector2D(1.0, 1.0), C, HabershamCoords::YawToUE(Reg->RotOf(I)), FVector2D(Size.X, Size.Z) * 0.5);
	};
	const FBox Room = FBox(HabershamCoords::FromUE(M.At), HabershamCoords::FromUE(M.At)).ExpandBy((M.Half.Size() + Far) / 100.0);
	for (int32 I = 0; I < Reg->Num(); ++I)
	{
		if (!Solid.Contains(Mv.Cat[I]) || Reg->Ceiling[I] || !Room.Intersect(Reg->Boxes[I]) || !Reg->IsVisibleRecord(I)) { continue; }
		Near.Add(I);
		bHit |= Mv.Moved.Contains(I) && On(I, M.At);
	}
	for (const int32 I : Reg->Patches())      // the longer end of a wall beside it
	{
		if (Reg->LikeOf(I) < 0 || Mv.Cat[Reg->LikeOf(I)] != "wall_framing" || !Room.Intersect(Reg->Boxes[I])) { continue; }
		Near.Add(I);
		bHit |= On(I, M.At);
	}
	if (!bHit) { return true; }
	const FVector2D Ax = AxisOf(M.Yaw), Ay = AxisOf(M.Yaw + 90.0);
	for (double By = 5.0; By <= Far; By += 5.0)
	{
		for (const FVector2D& Way : { Ay, -Ay, Ax, -Ax })
		{
			const FVector At = M.At + FVector(Way * By, 0.0);
			if (Near.ContainsByPredicate([&](int32 I) { return On(I, At); })) { continue; }
			bool bFree = true;
			for (int32 K = FirstPiece; K < Movables.Num() && bFree; ++K) { bFree = FMath::Abs(Movables[K].At.Z - At.Z) > 100.0 || !Meets(At, M.Yaw, M.Half, Movables[K].At, Movables[K].Yaw, Movables[K].Half); }
			if (!bFree) { continue; }
			M.Home = M.At = At;
			return true;
		}
	}
	return false;
}

/** How many pieces of furniture stand in something that was moved, for the test. */
int32 AHabersham4DGameMode::PiecesInMoved() const
{
	int32 Count = 0;
	for (const FMovable& M : Movables)
	{
		if (M.Record >= 0) { continue; }
		for (const int32 I : Mv.Moved)
		{
			if (Mv.Cat[I] != "wall_framing" && Mv.Cat[I] != "drywall") { continue; }
			const FVector C = HabershamCoords::ToUE(Reg->CenterOf(I)), Size = Reg->SizeOf(I) * 100.0;
			if (FMath::Abs(C.Z - M.At.Z - M.High * 0.5) < (Size.Y + M.High) * 0.5 - 5.0 && Meets(M.At, M.Yaw, M.Half - FVector2D(2.0, 2.0), C, HabershamCoords::YawToUE(Reg->RotOf(I)), FVector2D(Size.X, Size.Z) * 0.5)) { ++Count; break; }
		}
	}
	return Count;
}

/** Furniture in the apartments that are finished on this date, and a note of every loose appliance. */
void AHabersham4DGameMode::SeedFurniture()
{
	if (KeepsFurniture())
	{
		for (const FMovable& M : Movables) { if (M.Record >= 0 && M.bLoose) { Reg->LetLoose(M.Record); } }      // it has its own block
		FurnitureChanged();
		for (int32 I = 0; I < Movables.Num(); ++I) { if (Movables[I].bLoose && I != MovableHeld) { DropMovable(I); } }      // the floor may be what went
		return;
	}
	ClearFurniture();
	if (!bZombies) { return; }
	FurnitureT = T;
	ReadFurniture();
	if (!MovableBlock)
	{
		MovableBlock = NewObject<UInstancedStaticMeshComponent>(Reg, TEXT("FurnitureBlock"));
		MovableBlock->SetupAttachment(Reg->GetRootComponent());
		MovableBlock->SetMobility(EComponentMobility::Movable);
		MovableBlock->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
		MovableBlock->SetHiddenInGame(true);
		MovableBlock->SetCastShadow(false);
		MovableBlock->SetCollisionProfileName(TEXT("BlockAll"));
		MovableBlock->RegisterComponent();
		HeldBlock = NewObject<UBoxComponent>(Reg, TEXT("HeldBlock"));
		HeldBlock->SetupAttachment(Reg->GetRootComponent());
		HeldBlock->SetMobility(EComponentMobility::Movable);
		HeldBlock->SetCollisionProfileName(TEXT("BlockAll"));
		HeldBlock->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		HeldBlock->RegisterComponent();
		Walker->GetCapsuleComponent()->IgnoreComponentWhenMoving(HeldBlock, true);
		ZombiePaths.Ignore(MovableBlock);
		ZombiePaths.Ignore(HeldBlock);
		for (const FMovableKind& K : MovableKinds)
		{
			UMaterialInterface* Mat = nullptr;
			UStaticMesh* Mesh = Reg->ModelMesh(K.Model, Mat);
			UInstancedStaticMeshComponent* C = NewObject<UInstancedStaticMeshComponent>(Reg);
			C->SetupAttachment(Reg->GetRootComponent());
			C->SetMobility(EComponentMobility::Movable);
			C->SetStaticMesh(Mesh);
			C->SetMaterial(0, Reg->MatteMaterial());
			C->SetNumCustomDataFloats(4);
			C->SetCullDistances(5000, 6000);
			C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			C->RegisterComponent();
			MovableMeshes.Add(C);
			if (!Mesh) { UE_LOG(LogHabersham, Warning, TEXT("No model for the %s"), *K.Name); }
		}
	}
	TSet<FString> Floors, Done;
	for (int32 I = 0; I < Reg->Num(); ++I)
	{
		FString C, B, U, F;
		if (!Reg->IsVisibleRecord(I) || !Reg->Records[I]->TryGetStringField(TEXT("category"), C) || (C != TEXT("appliances") && C != TEXT("floor_finish"))) { continue; }
		Reg->Records[I]->TryGetStringField(TEXT("building"), B);
		Reg->Records[I]->TryGetStringField(TEXT("unit"), U);
		const FString Unit = B + TEXT("|") + U;
		if (C == TEXT("floor_finish")) { Floors.Add(Unit); continue; }
		Reg->Records[I]->TryGetStringField(TEXT("fixture"), F);
		const FLooseOne* L = LooseOnes.Find(F);
		if (!L) { continue; }
		if (F == TEXT("refrigerator")) { Done.Add(Unit); }
		const FVector Size = Reg->SizeOf(I);
		FMovable M;
		M.Model = F;
		M.Name = L->Name;
		M.Kg = L->Kg;
		M.Record = I;
		M.HomeCenter = Reg->CenterOf(I);
		M.HomeRot = Reg->RotOf(I);
		M.Home = M.At = HabershamCoords::ToUE(M.HomeCenter - FVector(0.0, Size.Y * 0.5, 0.0));
		M.HomeYaw = M.Yaw = HabershamCoords::YawToUE(M.HomeRot);
		M.Half = FVector2D(Size.X, Size.Z) * 50.0;
		M.High = Size.Y * 100.0;
		Movables.Add(M);
	}
	const int32 Own = Movables.Num();
	int32 Out = 0;
	TArray<TArray<FTransform>> X;
	TArray<FTransform> Blocks;
	X.SetNum(MovableKinds.Num());
	for (const FMovablePlace& P : MovablePlaces)
	{
		if (!Done.Contains(P.Unit) || !Floors.Contains(P.Unit)) { continue; }
		const FMovableKind& K = MovableKinds[P.Kind];
		FMovable M;
		M.Model = K.Model;
		M.Name = K.Name;
		M.Kg = K.Kg;
		M.Home = M.At = HabershamCoords::ToUE(P.At);
		M.HomeYaw = M.Yaw = HabershamCoords::YawToUE(P.Rot);
		M.Half = FVector2D(K.Size.X, K.Size.Z) * 50.0;
		M.High = K.Size.Y * 100.0;
		M.bLoose = true;
		if (!ClearOfMoved(M, Own)) { ++Out; continue; }
		M.Drawn = X[P.Kind].Add(FTransform(FRotator(0.0, M.Yaw, 0.0), M.At + FVector(0, 0, M.High * 0.5), HabershamCoords::SizeToScale(K.Size)));
		for (int32 N = 0; N < 2; ++N) { FTransform B; if (PartOf(M.Model, N, M.At, M.Yaw, M.Half, M.High, B)) { M.Block[N] = Blocks.Add(B); } }
		Movables.Add(M);
	}
	for (int32 I = 0; I < Movables.Num(); ++I) { Movables[I].Id = FirstMovable + I; }
	for (int32 K = 0; K < X.Num(); ++K)
	{
		if (X[K].Num() == 0) { continue; }
		MovableMeshes[K]->AddInstances(X[K], false, true);
		for (int32 N = 0; N < X[K].Num(); ++N) { MovableMeshes[K]->SetCustomData(N, TArray<float>{ 1.0f, 1.0f, 1.0f, 0.0f }, false); }
		MovableMeshes[K]->MarkRenderStateDirty();
	}
	if (Blocks.Num() > 0) { MovableBlock->AddInstances(Blocks, false, true); }
	FurnitureChanged();
	if (Out > 0) { UE_LOG(LogHabersham, Log, TEXT("Furniture: %d pieces left out, something was moved to where they stand (G)"), Out); }
	UE_LOG(LogHabersham, Log, TEXT("Furniture: %d pieces in %d finished apartments, and %d loose appliances"), Movables.Num() - Own, Done.Num(), Own);
}

/** The appliances go back to their places and the furniture goes away. */
void AHabersham4DGameMode::ClearFurniture()
{
	LetGoMovable();
	bool bPut = false;
	for (const FMovable& M : Movables)
	{
		if (M.Record < 0 || !M.bLoose) { continue; }
		Reg->SetPose(M.Record, M.HomeCenter, M.HomeRot, 0.0);
		bPut = true;
	}
	if (bPut) { Reg->Flush(); }
	Movables.Empty();
	MovableAimed = -1;
	bFurnitureMoved = false;
	for (UInstancedStaticMeshComponent* C : MovableMeshes) { if (C) { C->ClearInstances(); } }
	if (MovableBlock) { MovableBlock->ClearInstances(); }
	ZombiePaths.SetBlocks({});
}

/** Where it is drawn and where it is bumped into. */
void AHabersham4DGameMode::DrawMovable(FMovable& M)
{
	const double S = M.Shake > 0.0f ? M.Shake * FMath::Sin(M.Shake * 30.0) : 0.0;
	const FVector Mid = M.At + FVector(0, 0, M.High * 0.5) + FVector(AxisOf(M.Yaw), 0.0) * S * 0.8;
	if (M.Record >= 0)
	{
		Reg->SetPose(M.Record, HabershamCoords::FromUE(Mid), -(M.Yaw + S * 1.2), 0.0);
		Reg->Flush();
	}
	else
	{
		const int32 K = MovableKinds.IndexOfByPredicate([&](const FMovableKind& O) { return O.Model == M.Model; });
		MovableMeshes[K]->UpdateInstanceTransform(M.Drawn, FTransform(FRotator(0.0, M.Yaw + S * 1.2, 0.0), Mid, HabershamCoords::SizeToScale(MovableKinds[K].Size)), true, true, true);
	}
	if (Movables.IsValidIndex(MovableHeld) && &Movables[MovableHeld] == &M) { HeldBlock->SetWorldLocationAndRotation(M.At + FVector(0, 0, M.High * 0.5), FRotator(0.0, M.Yaw, 0.0)); return; }
	for (int32 N = 0; N < 2; ++N) { FTransform B; if (M.Block[N] >= 0 && PartOf(M.Model, N, M.At, M.Yaw, M.Half, M.High, B)) { MovableBlock->UpdateInstanceTransform(M.Block[N], B, true, false, true); } }
}

/** Nothing bumps into it for now. */
void AHabersham4DGameMode::ParkMovable(FMovable& M)
{
	for (const int32 B : M.Block) { if (B >= 0) { MovableBlock->UpdateInstanceTransform(B, Nowhere, true, false, true); } }
}

/** What the ways cost, now that they stand like this. */
void AHabersham4DGameMode::FurnitureChanged()
{
	TArray<FZombiePaths::FBlock> B;
	for (const FMovable& M : Movables)
	{
		if (!M.bLoose || M.bGone || M.bFalling) { continue; }
		FZombiePaths::FBlock& X = B.AddDefaulted_GetRef();
		X.Mid = M.At;
		X.Yaw = M.Yaw;
		X.Half = M.Half;
		X.High = M.High;
		X.Extra = 300.0 + 12.0 * M.Kg * M.Holds;
	}
	ZombiePaths.SetBlocks(MoveTemp(B));
	FieldWait = 0.0;
	BlocksWait = 0.2;
}

// ---- where it may go

double AHabersham4DGameMode::OffMovable(const FMovable& M, const FVector& P) const { return OffBox(M.At, M.Yaw, M.Half, P); }

/** Everything solid it would stand in there, and how far each is from its middle. */
TArray<AHabersham4DGameMode::FTouching> AHabersham4DGameMode::TouchingAt(const FMovable& M, const FVector& At, double Yaw) const
{
	TArray<FTouching> Out;
	FCollisionObjectQueryParams Solid(ECC_WorldStatic);
	Solid.AddObjectTypesToQuery(ECC_WorldDynamic);      // the patio's glass
	Solid.AddObjectTypesToQuery(ECC_Destructible);      // planks
	FCollisionQueryParams Q(TEXT("Furniture"), false, Walker);
	Q.AddIgnoredComponent(HeldBlock.Get());
	const double Low = 6.0, Tall = M.High - Low - 2.0;
	TArray<FOverlapResult> Found;
	GetWorld()->OverlapMultiByObjectType(Found, At + FVector(0, 0, Low + Tall * 0.5), FRotator(0.0, Yaw, 0.0).Quaternion(), Solid, FCollisionShape::MakeBox(FVector(M.Half.X - 1.0, M.Half.Y - 1.0, Tall * 0.5)), Q);
	for (const FOverlapResult& F : Found)
	{
		const UPrimitiveComponent* C = F.GetComponent();
		if (!C || (C == MovableBlock.Get() && (F.GetItemIndex() == M.Block[0] || F.GetItemIndex() == M.Block[1]))) { continue; }
		FTouching Hit;
		Hit.What = C;
		Hit.Item = F.GetItemIndex();
		const UInstancedStaticMeshComponent* I = Cast<UInstancedStaticMeshComponent>(C);
		FTransform X;
		if (I && I->GetStaticMesh() && I->GetInstanceTransform(F.GetItemIndex(), X, true))
		{
			const FBox B = I->GetStaticMesh()->GetBoundingBox();
			const FVector P(At.X, At.Y, FMath::Clamp(X.GetLocation().Z, At.Z, At.Z + M.High));
			Hit.Far = FVector::Dist2D(X.TransformPosition(B.GetClosestPointTo(X.InverseTransformPosition(P))), P);
		}
		Out.Add(Hit);
	}
	for (int32 I = 0; I < Doors.Num(); ++I)      // the leaves that stand open are not collided with otherwise
	{
		const FDoor& D = Doors[I];
		if (D.bGarage || D.Open <= 0.0) { continue; }
		const FVector L = HabershamCoords::ToUE(Reg->CenterOf(D.Record)), Size = Reg->SizeOf(D.Record) * 100.0;
		if (FVector::DistSquared2D(L, At) > FMath::Square(400.0) || L.Z - Size.Y * 0.5 > At.Z + M.High || L.Z + Size.Y * 0.5 < At.Z + 10.0 || !Reg->IsVisibleRecord(D.Record)) { continue; }
		const double LeafYaw = HabershamCoords::YawToUE(Reg->RotOf(D.Record));
		const FVector2D Half(Size.X * 0.5, 2.0);
		if (!Meets(At, Yaw, M.Half - FVector2D(1.0, 1.0), L, LeafYaw, Half)) { continue; }
		FTouching Hit;
		Hit.Item = I;
		Hit.Far = OffBox(L, LeafYaw, Half, At);
		Out.Add(Hit);
	}
	return Out;
}

/** It can go there from where it is. What it stands in already (a refrigerator between its panels) holds it only when it would go deeper. bYou: you are in the way too. */
bool AHabersham4DGameMode::RoomFor(const FMovable& M, const FVector& At, double Yaw, bool bYou) const
{
	const TArray<FTouching> There = TouchingAt(M, At, Yaw);
	if (There.Num() > 0)
	{
		const TArray<FTouching> Now = TouchingAt(M, M.At, M.Yaw);
		for (const FTouching& New : There)
		{
			if (!Now.ContainsByPredicate([&](const FTouching& O) { return O.What == New.What && O.Item == New.Item && New.Far >= O.Far - 0.001; })) { return false; }
		}
	}
	auto InTheWay = [&](const FVector& Feet, double Wide)
	{
		const double D = OffBox(At, Yaw, M.Half, Feet);
		return FMath::Abs(Feet.Z - At.Z) < 140.0 && D < Wide && D < OffMovable(M, Feet) - 0.02;
	};
	for (const AHabershamZombie* Z : AllZombies()) { if (InTheWay(Z->Feet(), 20.0)) { return false; } }
	return !bYou || !InTheWay(HabershamCoords::ToUE(Walker->FeetPosition()), YouWide);
}

/** There is a floor under all of it, near enough level; it is set down on that. */
bool AHabersham4DGameMode::FloorFor(const FMovable& M, FVector& At, double Yaw) const
{
	FCollisionQueryParams Q(TEXT("FurnitureFloor"), false, Walker);
	Q.AddIgnoredComponent(MovableBlock.Get());
	Q.AddIgnoredComponent(HeldBlock.Get());
	const double Was = At.Z - M.Lift;
	double Top = -1e9;
	for (int32 K = 0; K < 5; ++K)
	{
		const FVector2D L = K == 4 ? FVector2D::ZeroVector : FVector2D((K & 1 ? 1.0 : -1.0) * (M.Half.X - 5.0), (K & 2 ? 1.0 : -1.0) * (M.Half.Y - 5.0)).GetRotated(Yaw);
		const FVector P(At.X + L.X, At.Y + L.Y, Was);
		FHitResult H;
		const bool bHit = GetWorld()->SweepSingleByObjectType(H, P + FVector(0, 0, 25), P - FVector(0, 0, 25), FQuat::Identity, Standing, FCollisionShape::MakeSphere(Foot), Q);
		if (bHit && H.bStartPenetrating) { continue; }
		const double Z = H.Location.Z - Foot;
		if (!bHit || FMath::Abs(Z - Was) > OnFloor)
		{
			// Over a hole that was knocked through the floor it may go, and falls (DropMovable); over a stair or an edge not.
			if ((!bHit || Z < Was) && FloorWounds.ContainsByPredicate([&](const FFloorWound& W) { return FMath::Abs(W.At.Z - Was) < 20.0 && FVector::Dist2D(W.At, P) < W.Radius + 15.0; })) { continue; }
			return false;
		}
		Top = FMath::Max(Top, Z);
	}
	if (Top > -1e8) { At.Z = Top + M.Lift; }
	return true;
}

/** Moves it as far that way as there is room, along a wall if it comes to one. Returns how far it went. */
FVector AHabersham4DGameMode::SlideMovable(FMovable& M, const FVector& By, bool bYou)
{
	const FVector From = M.At;
	const FVector2D Way(By);
	const int32 Steps = FMath::Clamp(FMath::CeilToInt32(Way.Size() / 3.0), 1, 24);
	for (int32 K = 0; K < Steps; ++K)
	{
		auto Try = [&](const FVector2D& D)
		{
			if (D.SizeSquared() < 1e-6) { return false; }
			FVector To = M.At + FVector(D, 0.0);
			if (!RoomFor(M, To, M.Yaw, bYou) || !FloorFor(M, To, M.Yaw)) { return false; }
			M.At = To;
			return true;
		};
		const FVector2D D = Way / Steps;
		if (Try(D)) { continue; }
		// The walls run the way it stood at first.
		FVector2D X = AxisOf(M.HomeYaw), Y = AxisOf(M.HomeYaw + 90.0);
		if (FMath::Abs(D | X) < FMath::Abs(D | Y)) { Swap(X, Y); }
		if (!Try(X * (D | X)) && !Try(Y * (D | Y))) { break; }
	}
	if (!M.At.Equals(From, 1e-4)) { bFurnitureMoved = true; }
	return FVector(M.At.X - From.X, M.At.Y - From.Y, 0.0);
}

// ---- what is in the way

/** The one a trace met, or -1. */
int32 AHabersham4DGameMode::MovableHit(const FHitResult& H) const
{
	const UPrimitiveComponent* C = H.GetComponent();
	if (!C || (C != MovableBlock.Get() && C != HeldBlock.Get())) { return -1; }
	if (C == HeldBlock.Get()) { return MovableHeld; }
	return Movables.IndexOfByPredicate([&](const FMovable& M) { return M.Block[0] == H.Item || (M.Block[1] >= 0 && M.Block[1] == H.Item); });
}

/** The loose one that stands over a box on the floor, or -1. */
int32 AHabersham4DGameMode::MovableOver(const FVector& Mid, double Yaw, const FVector2D& Half, double High) const
{
	return Movables.IndexOfByPredicate([&](const FMovable& M)
	{
		return M.bLoose && !M.bGone && M.At.Z < Mid.Z + High && M.At.Z + M.High > Mid.Z + 5.0 && FVector::DistSquared2D(M.At, Mid) < FMath::Square(M.Half.Size() + Half.Size()) && Meets(M.At, M.Yaw, M.Half - FVector2D(2.0, 2.0), Mid, Yaw, Half);
	});
}

/** For a zombie: the Id of the first one between two points at floor level, or -1. */
int32 AHabersham4DGameMode::MovableAhead(const FVector& A, const FVector& B, double& OutFar) const
{
	int32 Best = -1;
	constexpr double Wide = 18.0;      // a zombie is 22; its ways stay 23 off
	const double Long = FVector::Dist2D(A, B);
	OutFar = 1e9;
	for (const FMovable& M : Movables)
	{
		if (!M.bLoose || M.bGone || FVector::DistSquared2D(M.At, A) > FMath::Square(M.Half.Size() + Wide * 1.5 + Long)) { continue; }
		// Nearly as wide as it is itself: a gap beside it that it does not fit through counts as shut, or it would stand there for good.
		if (OffMovable(M, A) < Wide && OffMovable(M, A + (B - A).GetSafeNormal2D() * 3.0) >= OffMovable(M, A) - 0.5) { continue; }      // beside it already, and going along it or away
		const FVector2D H(M.Half.X + Wide, M.Half.Y + Wide), P = FVector2D(A - M.At).GetRotated(-M.Yaw), D = FVector2D(B - A).GetRotated(-M.Yaw);
		double In = 0.0, Out = 1.0;
		for (int32 K = 0; K < 2 && In <= Out; ++K)
		{
			if (FMath::Abs(D[K]) < 1e-6) { if (FMath::Abs(P[K]) > H[K]) { Out = -1.0; } continue; }
			const double One = (-H[K] - P[K]) / D[K], Two = (H[K] - P[K]) / D[K];
			In = FMath::Max(In, FMath::Min(One, Two));
			Out = FMath::Min(Out, FMath::Max(One, Two));
		}
		const double Z = FMath::Lerp(A.Z, B.Z, In);
		if (In > Out || Z < M.At.Z - 60.0 || Z > M.At.Z + M.High - 5.0 || In * Long >= OutFar) { continue; }
		OutFar = In * Long;
		Best = M.Id;
	}
	return Best;
}

/** The one a door's leaf would swing into on its way, or -1. */
int32 AHabersham4DGameMode::LeafMeets(int32 Door) const
{
	if (Movables.Num() == 0 || !Doors.IsValidIndex(Door) || Doors[Door].bGarage) { return -1; }
	const FDoor& D = Doors[Door];
	const FVector Size = Reg->SizeOf(D.Record) * 100.0;
	const FVector Hinge = HabershamCoords::ToUE(D.Hinge), Closed = HabershamCoords::ToUE(D.ClosedAt);
	const bool bOpens = D.Target < 0.5;
	for (double K = 0.0; K < 1.01; K += 0.1)
	{
		if (bOpens ? K < D.Open + 0.05 : K > D.Open - 0.05) { continue; }
		// One drawn closed (the patio's, the riser rooms') turns about pins on its outer face, as in PoseDoor.
		const double Yaw = HabershamCoords::YawToUE(D.bDrawnClosed ? D.ClosedRot + D.SwingDeg * K : FMath::Lerp(D.ClosedRot, D.OpenRot, K));
		const FVector2D On = D.bDrawnClosed ? FVector2D(Closed - Hinge).GetRotated(Yaw - HabershamCoords::YawToUE(D.ClosedRot)) : AxisOf(Yaw) * Size.X * 0.5;
		const FVector Mid(Hinge.X + On.X, Hinge.Y + On.Y, Closed.Z - Size.Y * 0.5);
		// Closed, it lies in the wall.
		const int32 M = MovableOver(Mid, Yaw, FVector2D(Size.X * 0.5 - 3.0, 1.5), Size.Y);
		if (M >= 0) { return M; }
	}
	return -1;
}

// ---- you

int32 AHabersham4DGameMode::AimMovable(const FVector& Eye, const FVector& Dir) const
{
	const FVector Feet = HabershamCoords::ToUE(Walker->FeetPosition());
	int32 Best = -1;
	double Far = GrabFrom;
	for (int32 I = 0; I < Movables.Num(); ++I)
	{
		const FMovable& M = Movables[I];
		if (M.bGone || M.bFalling || FMath::Abs(M.At.Z - Feet.Z) > 15.0 || FVector::DistSquared2D(M.At, Feet) > FMath::Square(400.0) || OffMovable(M, Feet) > GrabNear) { continue; }
		const FQuat Back = FRotator(0.0, M.Yaw, 0.0).Quaternion().Inverse();
		const FVector A = Back.RotateVector(Eye - M.At), B = A + Back.RotateVector(Dir) * GrabFrom;
		const FBox Box(FVector(-M.Half.X - 2.0, -M.Half.Y - 2.0, 0.0), FVector(M.Half.X + 2.0, M.Half.Y + 2.0, M.High));
		FVector P, N;
		float Time = 0.0f;
		if (Box.IsInside(A) || !FMath::LineExtentBoxIntersection(Box, A, B, FVector::ZeroVector, P, N, Time) || Time * GrabFrom >= Far) { continue; }
		Far = Time * GrabFrom;
		Best = I;
	}
	if (Best < 0) { return -1; }
	FCollisionQueryParams Q(TEXT("FurnitureAim"), false, Walker);
	Q.AddIgnoredComponent(MovableBlock.Get());
	FHitResult H;
	return GetWorld()->LineTraceSingleByObjectType(H, Eye, Eye + Dir * FMath::Max(1.0, Far - 4.0), Standing, Q) ? -1 : Best;
}

/** What is built in within reach that you look at (its record), or -1. Not Reg->Pick: its boxes do not turn with the building, and toilets and tubs are not collided with. */
int32 AHabersham4DGameMode::AimBuiltIn(const FVector& Eye, const FVector& Dir) const
{
	int32 Best = -1;
	double Far = GrabFrom;
	for (int32 I = 0; I < Reg->Num(); ++I)
	{
		FString C;
		if (!Reg->IsVisibleRecord(I) || FVector::DistSquared(HabershamCoords::ToUE(Reg->CenterOf(I)), Eye) > FMath::Square(GrabFrom + 200.0) || !Reg->Records[I]->TryGetStringField(TEXT("category"), C) || !BuiltIn.Contains(C)) { continue; }
		const FQuat Back = FRotator(0.0, HabershamCoords::YawToUE(Reg->RotOf(I)), 0.0).Quaternion().Inverse();
		const FVector A = Back.RotateVector(Eye - HabershamCoords::ToUE(Reg->CenterOf(I))), B = A + Back.RotateVector(Dir) * GrabFrom, H = HabershamCoords::SizeToScale(Reg->SizeOf(I)) * 50.0;
		FVector P, N;
		float Time = 0.0f;
		if (!FMath::LineExtentBoxIntersection(FBox(-H, H), A, B, FVector::ZeroVector, P, N, Time) || Time * GrabFrom >= Far) { continue; }
		Far = Time * GrabFrom;
		Best = I;
	}
	FHitResult Wall;
	return Best >= 0 && !GetWorld()->LineTraceSingleByObjectType(Wall, Eye, Eye + Dir * FMath::Max(1.0, Far - 4.0), Standing, FCollisionQueryParams(TEXT("FurnitureAim"), false, Walker)) ? Best : -1;
}

/** From now on it is a thing of its own, no longer a part of the building. */
void AHabersham4DGameMode::Loosen(int32 Index)
{
	FMovable& M = Movables[Index];
	if (M.bLoose) { return; }
	M.bLoose = true;
	bFurnitureMoved = true;
	Reg->LetLoose(M.Record);
	for (int32 N = 0; N < 2; ++N) { FTransform B; if (PartOf(M.Model, N, M.At, M.Yaw, M.Half, M.High, B)) { M.Block[N] = MovableBlock->AddInstance(B, true); } }
	ZombiePaths.Touch(FBox::BuildAABB(M.At + FVector(0, 0, M.High * 0.5), FVector(M.Half.Size(), M.Half.Size(), M.High * 0.5)));
	FurnitureChanged();
}

/** What lies on it or under it goes to your side of it. */
void AHabersham4DGameMode::MoveThingsOff(const FMovable& M)
{
	if (HitMarks) { HitMarks->Wipe([&](const FVector& P) { return P.Z > M.At.Z + 1.0 && P.Z < M.At.Z + M.High + 8.0 && OffMovable(M, P) < 3.0; }); }
	const FVector Dir = (HabershamCoords::ToUE(Walker->FeetPosition()) - M.At).GetSafeNormal2D();
	for (int32 I = 0, N = Pickups.Num(); I < N; ++I)
	{
		const FVector P = Pickups[I].At;
		if (Pickups[I].bTaken || P.Z < M.At.Z - 8.0 || P.Z > M.At.Z + M.High + 15.0 || OffMovable(M, P) > 6.0) { continue; }
		FVector To = M.At;
		while (OffMovable(M, To) < 22.0) { To += Dir * 5.0; if (Dir.IsNearlyZero()) { break; } }
		FHitResult H;
		if (!GetWorld()->LineTraceSingleByObjectType(H, To + FVector(0, 0, 40), To - FVector(0, 0, 200), Standing)) { continue; }
		const int32 Kind = Pickups[I].Kind;
		const bool bAmmo = Pickups[I].bAmmo;
		HidePickup(Pickups[I]);
		Pickups[I].bTaken = true;
		AddPickup(Kind, bAmmo, H.ImpactPoint);
	}
}

void AHabersham4DGameMode::GrabMovable(int32 Index)
{
	LetGoMovable();
	Loosen(Index);
	FMovable& M = Movables[Index];
	MoveThingsOff(M);
	// How high it stands over what it is set down on.
	M.Lift = 0.0;
	FVector Floor = M.At;
	if (FloorFor(M, Floor, M.Yaw)) { M.Lift = FMath::Clamp(M.At.Z - Floor.Z, -3.0, 5.0); }
	ParkMovable(M);
	MovableHeld = Index;
	HeldBlock->SetBoxExtent(FVector(M.Half.X, M.Half.Y, M.High * 0.5), false);
	HeldBlock->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	DrawMovable(M);
	HeldOff = M.At - HabershamCoords::ToUE(Walker->FeetPosition());
	TurnLeft = Scraped = 0.0;
	Walker->SpeedK = 45.0 / (45.0 + M.Kg);
	Arsenal->bLower = true;
	AddTickPrerequisiteComponent(Walker->GetCharacterMovement());      // it goes where you went in the same frame
	Arsenal->Say(TEXT("SW_Take"), 0.5f, 0.6f);
}

void AHabersham4DGameMode::LetGoMovable()
{
	if (MovableHeld < 0) { return; }
	const int32 I = MovableHeld;
	MovableHeld = -1;
	HeldBlock->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	RemoveTickPrerequisiteComponent(Walker->GetCharacterMovement());
	Walker->SpeedK = 1.0;
	Arsenal->bLower = false;
	if (!Movables.IsValidIndex(I) || Movables[I].bGone) { return; }
	DrawMovable(Movables[I]);
	MoveThingsOff(Movables[I]);
	FurnitureChanged();
}

/** It goes where you go, and you no farther than it can. */
void AHabersham4DGameMode::PushMovable(float Dt)
{
	FMovable& M = Movables[MovableHeld];
	const FVector You = HabershamCoords::ToUE(Walker->FeetPosition());
	FVector By = You + HeldOff - M.At;
	const double Drop = FMath::Abs(You.Z + HeldOff.Z - M.At.Z);
	By.Z = 0.0;
	if (By.Size() > 60.0 || Drop > 30.0) { LetGoMovable(); return; }
	const FVector Was = M.At;
	const double WasYaw = M.Yaw;
	if (By.Size() > 0.01)
	{
		const FVector Left = By - SlideMovable(M, By, false);
		if (Left.Size() > 0.05) { Walker->SetActorLocation(Walker->GetActorLocation() - Left, true); }
	}
	if (TurnLeft != 0.0)
	{
		const double Most = 150.0 * Walker->SpeedK * Dt, Step = FMath::Clamp(TurnLeft, -Most, Most), Yaw = M.Yaw + Step;
		// Its corner comes round to you: it gives way, or you do.
		const FVector Feet = HabershamCoords::ToUE(Walker->FeetPosition());
		const double Need = YouWide + 1.0 - OffBox(M.At, Yaw, M.Half, Feet);
		FVector At = M.At;
		bool bRoom = false;
		if (Need <= 0.0) { bRoom = RoomFor(M, At, Yaw, false) && FloorFor(M, At, Yaw); }
		else
		{
			const FVector Away = (M.At - Feet).GetSafeNormal2D();
			for (double K = Need; !bRoom && K < Need * 4.0 + 1.0; K += FMath::Max(0.3, Need)) { At = M.At + Away * K; bRoom = OffBox(At, Yaw, M.Half, Feet) >= YouWide && RoomFor(M, At, Yaw, false) && FloorFor(M, At, Yaw); }
			if (!bRoom && RoomFor(M, M.At, Yaw, false))
			{
				At = M.At;
				const FVector Before = Walker->GetActorLocation();
				Walker->SetActorLocation(Before - Away * (Need * 1.5 + 0.3), true);
				bRoom = OffBox(At, Yaw, M.Half, HabershamCoords::ToUE(Walker->FeetPosition())) >= YouWide - 0.5 && FloorFor(M, At, Yaw);
				if (!bRoom) { Walker->SetActorLocation(Before, false); }
			}
		}
		if (bRoom)
		{
			M.At = At;
			M.Yaw = Yaw;
			TurnLeft = FMath::Abs(TurnLeft - Step) < 1e-4 ? 0.0 : TurnLeft - Step;
			bFurnitureMoved = true;
		}
		else { TurnLeft = 0.0; ShowToast(TEXT("There is no room to turn it")); }
	}
	const FVector Now = HabershamCoords::ToUE(Walker->FeetPosition());
	HeldOff = FVector(M.At.X - Now.X, M.At.Y - Now.Y, HeldOff.Z);
	if (M.At.Equals(Was, 0.001) && M.Yaw == WasYaw) { return; }
	HeldOff.Z = M.At.Z - Now.Z;
	DrawMovable(M);
	if (FloorWounds.Num() > 0 && DropMovable(MovableHeld)) { return; }
	NoiseLeft = FMath::Max(NoiseLeft, 0.3);      // they hear it
	Scraped += FVector::Dist2D(Was, M.At) + FMath::Abs(M.Yaw - WasYaw) * 0.6;
	if (Scraped > 34.0) { Scraped = 0.0; Arsenal->Say(TEXT("SW_HitHard"), 0.22f, FMath::FRandRange(0.45f, 0.55f)); }
	BlocksWait -= Dt;
	if (BlocksWait <= 0.0) { FurnitureChanged(); }
}

void AHabersham4DGameMode::TickFurniture(float Dt, bool bGoes)
{
	bool bLanded = false;
	for (int32 I = 0; I < Movables.Num(); ++I)
	{
		FMovable& M = Movables[I];
		if (M.bGone || (!M.bFalling && M.Shake <= 0.0f)) { continue; }
		M.Shake = FMath::Max(0.0f, M.Shake - Dt * 3.0f);
		if (M.bFalling)
		{
			M.Falls += 980.0 * Dt;
			M.At.Z = FMath::Max(M.FallTo, M.At.Z - M.Falls * Dt);
			if (M.At.Z <= M.FallTo)
			{
				M.bFalling = false;
				M.Holds -= M.Falls > 300.0 ? 0.5f : 0.1f;
				M.Falls = 0.0;
				M.Shake = 1.0f;
				bLanded = true;
				Arsenal->Say(TEXT("SW_Splinter"), 0.8f, 0.6f);
				// Whoever is under it. In a wall down there, or on another piece, it does not stay whole.
				for (AHabershamZombie* Z : AllZombies())
				{
					if (Z->IsDead() || FMath::Abs(Z->Feet().Z - M.At.Z) > 60.0 || OffMovable(M, Z->Feet()) > 10.0) { continue; }
					FZombieBlow B;
					B.How = FZombieBlow::Club;
					B.Amount = 5000.0f;
					B.From = M.At + FVector(0, 0, 300);
					B.At = Z->GetActorLocation();
					B.Dir = FVector::DownVector;
					ZombieHurtBy(Z, B);
				}
				if (M.Holds <= 0.01f || TouchingAt(M, M.At, M.Yaw).Num() > 0) { BreakMovable(I, FVector::UpVector); continue; }
			}
		}
		DrawMovable(M);
	}
	if (bLanded) { FurnitureChanged(); StepClear(); }

	MovableAimed = -1;
	const AHabershamPlayerController* PC = Controller();
	if (!bGoes || !PC || !Arsenal->IsLoaded()) { LetGoMovable(); return; }
	const bool bQ = PC->IsInputKeyDown(EKeys::Q);
	if (MovableHeld < 0)
	{
		if (NailTo >= 0 || PullAt > 0.0) { return; }
		const FVector Eye = Walker->Camera->GetComponentLocation(), Dir = HabershamCoords::DirToUE(Walker->LookVector()).GetSafeNormal();
		MovableAimed = AimMovable(Eye, Dir);
		const bool bPressed = PC->WasInputKeyJustPressed(EKeys::Q);
		if (MovableAimed >= 0)
		{
			const FString F = FString::Printf(TEXT("Hold Q   push or pull the %s"), *Movables[MovableAimed].Name);
			DoorHint = DoorHint.IsEmpty() ? F : DoorHint + TEXT("          ") + F;
			if (bPressed && Walker->GetCharacterMovement()->MovementMode == MOVE_Walking) { GrabMovable(MovableAimed); }
		}
		else if (bPressed)
		{
			const int32 I = AimBuiltIn(Eye, Dir);
			FString C, F;
			if (I >= 0 && Reg->Records[I]->TryGetStringField(TEXT("category"), C) && BuiltIn.Contains(C))
			{
				if (!Reg->Records[I]->TryGetStringField(TEXT("fixture"), F) || F.IsEmpty()) { F = Reg->CategoryLabel(I); }
				F = F.Replace(TEXT("_ada"), TEXT("")).Replace(TEXT("_"), TEXT(" "));
				if (LooseOnes.Contains(F)) { ShowToast(TEXT("Step closer to move it")); }
				else { ShowToast(FString::Printf(TEXT("Built in, it does not move: %s"), *F.ToLower())); }
			}
		}
	}
	if (MovableHeld < 0) { return; }
	if (!bQ) { LetGoMovable(); return; }
	Arsenal->bLower = true;
	if (PC->WasInputKeyJustPressed(EKeys::MouseScrollUp)) { TurnLeft = FMath::Clamp(TurnLeft + 15.0, -90.0, 90.0); }
	if (PC->WasInputKeyJustPressed(EKeys::MouseScrollDown)) { TurnLeft = FMath::Clamp(TurnLeft - 15.0, -90.0, 90.0); }
	PushMovable(Dt);
	if (MovableHeld >= 0) { DoorHint = FString::Printf(TEXT("Walk to move the %s          Wheel   turn it          Let go of Q to leave it"), *Movables[MovableHeld].Name); }
}

// ---- blows

/** A zombie at it: it gives way a little, if there is room and you do not stand against it, and in the end it goes to pieces. */
void AHabersham4DGameMode::HitMovable(int32 Id, const FVector& Dir, float Share)
{
	const int32 I = Id - FirstMovable;
	if (!Movables.IsValidIndex(I) || Movables[I].bGone || Movables[I].bFalling) { return; }
	FMovable& M = Movables[I];
	M.Holds -= 3.0f * Share / (float)(4.0 + M.Kg / 12.0);
	M.Shake = 1.0f;
	Arsenal->Say(TEXT("SW_HitHard"), (float)FMath::GetMappedRangeValueClamped(FVector2D(200.0, 2200.0), FVector2D(0.8, 0.08), FVector::Dist(M.At, Walker->Camera->GetComponentLocation())), FMath::FRandRange(0.5f, 0.65f));
	if (M.Holds < 0.01f) { BreakMovable(I, Dir); return; }
	const FVector Moved = SlideMovable(M, Dir.GetSafeNormal2D() * FMath::Clamp(840.0 / M.Kg, 4.0, 30.0), true);
	if (I == MovableHeld) { HeldOff += Moved; }
	else if (!Moved.IsNearlyZero()) { MoveThingsOff(M); }
	DrawMovable(M);
	if (FloorWounds.Num() > 0 && !Moved.IsNearlyZero() && DropMovable(I)) { return; }
	FurnitureChanged();
}

void AHabersham4DGameMode::BreakMovable(int32 Index, const FVector& Dir)
{
	if (Index == MovableHeld) { LetGoMovable(); }
	FMovable& M = Movables[Index];
	if (M.bGone) { return; }
	MoveThingsOff(M);
	M.bGone = bFurnitureMoved = true;
	M.bFalling = false;
	ParkMovable(M);
	if (!Rubble) { Rubble = GetWorld()->SpawnActor<AHabershamRubble>(); }
	const FLinearColor Wood(0.30f, 0.19f, 0.10f), Cloth(0.33f, 0.31f, 0.28f), Metal(0.45f, 0.45f, 0.45f);
	const bool bSoft = M.Model == TEXT("sofa") || M.Model == TEXT("armchair") || M.Model == TEXT("queen_bed");
	FHabershamBreak B;
	for (int32 K = 0; K < 26; ++K)
	{
		const FVector2D L = FVector2D(FMath::FRandRange(-M.Half.X, M.Half.X), FMath::FRandRange(-M.Half.Y, M.Half.Y)).GetRotated(M.Yaw);
		B.Bits.Add({ M.At + FVector(L, FMath::FRandRange(0.2, 0.8) * M.High), M.Record >= 0 ? Metal : bSoft && K % 2 ? Cloth : Wood, M.Record < 0 && K % 3 ? 1 : 0 });
	}
	Rubble->Throw(B, M.At + FVector(0, 0, M.High * 0.5), Dir, M.Half.Size() * 0.6, 200.0);
	Arsenal->Say(TEXT("SW_Splinter"), (float)FMath::GetMappedRangeValueClamped(FVector2D(200.0, 2500.0), FVector2D(0.9, 0.12), FVector::Dist(M.At, Walker->Camera->GetComponentLocation())), 0.7f);
	if (M.Record >= 0)
	{
		Reg->Lose(M.Record);
		Reg->Flush();
		BrokenT = T;
	}
	else
	{
		const int32 K = MovableKinds.IndexOfByPredicate([&](const FMovableKind& O) { return O.Model == M.Model; });
		MovableMeshes[K]->UpdateInstanceTransform(M.Drawn, FTransform(FQuat::Identity, M.At, FVector::ZeroVector), true, true, true);
	}
	FurnitureChanged();
}

/** The axe takes it apart in a few blows, a club only knocks on it. */
void AHabersham4DGameMode::BlowAtMovable(int32 Index, int32 Kind, const FVector& Dir)
{
	Arsenal->Say(TEXT("SW_HitHard"), 0.7f, FMath::FRandRange(0.7f, 0.85f));
	FMovable& M = Movables[Index];
	M.Shake = Kind == UHabershamWeapons::Axe ? 1.0f : 0.5f;
	if (Kind != UHabershamWeapons::Axe) { return; }
	M.Holds -= M.Kg < 40.0 ? 0.5f : 0.34f;
	if (M.Holds < 0.01f) { BreakMovable(Index, Dir); } else { bFurnitureMoved = true; FurnitureChanged(); }
}

/** Looks under it. With nothing below it falls; on a corner or two it breaks up at the edge; on more it stays, over the hole. True when it is no longer there. */
bool AHabersham4DGameMode::DropMovable(int32 Index)
{
	FMovable& M = Movables[Index];
	if (M.bGone || M.bFalling) { return true; }
	FCollisionQueryParams P(TEXT("FurnitureFall"), false, Walker);
	P.AddIgnoredComponent(MovableBlock.Get());
	P.AddIgnoredComponent(HeldBlock.Get());
	const FQuat Q = FRotator(0.0, M.Yaw, 0.0).Quaternion();
	int32 Held = 0;
	double Below = -1e9;
	for (int32 K = 0; K < 5; ++K)
	{
		const FVector C = M.At + Q.RotateVector(K == 4 ? FVector::ZeroVector : FVector((K & 1 ? 0.8 : -0.8) * M.Half.X, (K & 2 ? 0.8 : -0.8) * M.Half.Y, 0.0));
		FHitResult H;
		if (!GetWorld()->SweepSingleByObjectType(H, C + FVector(0, 0, 20), C - FVector(0, 0, 2500), FQuat::Identity, Standing, FCollisionShape::MakeSphere(Foot), P)) { continue; }
		const double Z = H.bStartPenetrating ? C.Z : H.Location.Z - Foot;
		if (Z > M.At.Z - 12.0) { ++Held; } else { Below = FMath::Max(Below, Z); }
	}
	if (Held > 2) { return false; }
	if (Held > 0 || Below < -1e8) { BreakMovable(Index, FVector::DownVector); return true; }
	if (Index == MovableHeld) { LetGoMovable(); }
	MoveThingsOff(M);
	M.bFalling = bFurnitureMoved = true;
	M.Falls = 0.0;
	M.FallTo = Below;
	FurnitureChanged();
	return true;
}

/** For a zombie that wants in at a window: the Id of what stands close behind or before the sill, or -1. */
int32 AHabersham4DGameMode::MovableInWindow(const FZombiePaths::FHatch& H) const
{
	static_assert(FirstMovable > AHabershamZombie::FirstBoards && FirstMovable < AHabershamZombie::FirstPane);
	if (!H.IsWay()) { return -1; }
	for (const FVector& End : H.Ends)
	{
		const double Far = FVector::Dist2D(End, H.Mid);
		const FVector Out = (End - H.Mid).GetSafeNormal2D();
		const FVector Mid(H.Mid.X + Out.X * Far * 0.5, H.Mid.Y + Out.Y * Far * 0.5, End.Z);
		const int32 M = MovableOver(Mid, FMath::RadiansToDegrees(FMath::Atan2(Out.Y, Out.X)), FVector2D(Far * 0.5 + 16.0, 18.0), 100.0);
		if (M >= 0) { return Movables[M].Id; }
	}
	return -1;
}

/** A hole was knocked: what a charge reaches is gone, and what stands over nothing falls. */
void AHabersham4DGameMode::FurnitureNear(const FHabershamHole& Hole, const FBox& Box)
{
	bool bAny = false;
	for (int32 I = 0; I < Movables.Num(); ++I)
	{
		FMovable& M = Movables[I];
		if (M.bGone || FVector::DistSquared(M.At, Hole.At) > FMath::Square(M.Half.Size() + 500.0)) { continue; }
		if (M.Record >= 0 && !Reg->IsVisibleRecord(M.Record))      // broken with the building
		{
			if (I == MovableHeld) { LetGoMovable(); }
			ParkMovable(M);
			M.bGone = bAny = bFurnitureMoved = true;
			continue;
		}
		// The floor went from under an appliance that nobody had moved yet.
		if (!M.bLoose && !Hole.bSkin && Hole.Normal.Z > 0.7 && FMath::Abs(M.At.Z - Hole.At.Z) < 60.0 && OffMovable(M, Hole.At) < Hole.Radius) { Loosen(I); }
		if (!M.bLoose) { continue; }
		const FQuat Q = FRotator(0.0, M.Yaw, 0.0).Quaternion();
		const FVector L = Q.UnrotateVector(Hole.At - M.At);
		const FVector Near = M.At + Q.RotateVector(FVector(FMath::Clamp(L.X, -M.Half.X, M.Half.X), FMath::Clamp(L.Y, -M.Half.Y, M.Half.Y), FMath::Clamp(L.Z, 0.0, M.High)));
		if (Hole.Radius > 100.0 && FVector::Dist(Near, Hole.At) < Hole.Radius * 0.8) { BreakMovable(I, Hole.Normal); continue; }
		if (Box.ExpandBy(FVector(M.Half.Size(), M.Half.Size(), 40.0)).IsInside(M.At)) { DropMovable(I); }
	}
	if (bAny) { FurnitureChanged(); }
}

/** For the shot list: "furniture": [[model, x, y, z, turn, holds], ...]: the nearest one of that model stands there instead (data frame; y is the floor). */
void AHabersham4DGameMode::PoseFurniture(const TSharedPtr<FJsonObject>& Shot)
{
	const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
	if (!Shot->TryGetArrayField(TEXT("furniture"), A)) { return; }
	if (CollisionT != T) { BuildCollision(); }
	TSet<int32> Used;
	for (const auto& One : *A)
	{
		const TArray<TSharedPtr<FJsonValue>>& V = One->AsArray();
		if (V.Num() < 5) { continue; }
		const FVector To = HabershamCoords::ToUE(FVector(V[1]->AsNumber(), V[2]->AsNumber(), V[3]->AsNumber()));
		int32 Best = -1;
		for (int32 I = 0; I < Movables.Num(); ++I) { if (Movables[I].Model == V[0]->AsString() && !Used.Contains(I) && (Best < 0 || FVector::DistSquared(Movables[I].Home, To) < FVector::DistSquared(Movables[Best].Home, To))) { Best = I; } }
		if (Best < 0) { UE_LOG(LogHabersham, Warning, TEXT("No %s to put there"), *V[0]->AsString()); continue; }
		Used.Add(Best);
		Loosen(Best);
		FMovable& M = Movables[Best];
		M.At = To;
		M.Yaw = HabershamCoords::YawToUE(V[4]->AsNumber());
		if (V.Num() > 5) { M.Holds = (float)V[5]->AsNumber(); }
		bFurnitureMoved = true;
		DrawMovable(M);
		UE_LOG(LogHabersham, Display, TEXT("%s put there, touching %d things"), *M.Name, TouchingAt(M, M.At, M.Yaw).Num());
	}
	FurnitureChanged();
}

// ---------------------------------------------------------------- test.bat furniture

void AHabersham4DGameMode::TestFurniture()
{
	static FVector In, Hall, Low, Out, Was, Stood, Aside;
	static int32 It = -1, Fridge = -1, Door = -1, Waited = 0, Blows0 = 0, Boxes = 0, Frames = 0, Astray = 0, Shoves = 0;
	static double Before = 0.0, Lowest = 1.0;
	static TArray<TPair<FVector, double>> Homes;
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
	auto Feet = [this]() { return HabershamCoords::ToUE(Walker->FeetPosition()); };
	auto Nearest = [this](const TCHAR* Model, const FVector& P)
	{
		int32 Best = -1;
		for (int32 I = 0; I < Movables.Num(); ++I) { if (Movables[I].Model == Model && !Movables[I].bGone && (Best < 0 || FVector::DistSquared(Movables[I].At, P) < FVector::DistSquared(Movables[Best].At, P))) { Best = I; } }
		return Best;
	};
	auto Mid = [this](int32 I) { return Movables[I].At + FVector(0, 0, Movables[I].High * 0.4); };
	auto Put = [this](int32 I, const FVector& At, double Yaw) { Loosen(I); FMovable& M = Movables[I]; M.At = At; M.Yaw = Yaw; M.Holds = 1.0f; bFurnitureMoved = true; DrawMovable(M); FurnitureChanged(); };
	auto Stop = [&](const TCHAR* Why) { Check(false, Why); SetZombieMode(false); EndTest(false); };
	PlayerHealth = 100.0f;
	switch (TestStep)
	{
	case 0:
	{
		T = T1;
		int32 Unit = 0;
		for (int32 I = 0; I < Apartments.Num(); ++I) { FString L; Apartments[I]->TryGetStringField(TEXT("level"), L); if (L == TEXT("L2")) { Unit = I; break; } }
		EnterWalk(Unit, false);
		Check(Movables.Num() == 0 && !MovableBlock, TEXT("no furniture outside zombie mode"));
		Boxes = Reg->NumCollisionBoxes();
		SetZombieMode(true);
		TestWait = 20;
		TestStep = 1;
		break;
	}
	case 1:
	{
		if (!Arsenal || !Arsenal->IsLoaded()) { UE_LOG(LogHabersham, Display, TEXT("  no weapons here: nothing to check")); SetZombieMode(false); EndTest(TestFailures == 0); return; }
		bZombiePlacing = false;
		int32 Placed = 0, In0 = 0, Off = 0;
		Homes.Reset();
		for (const FMovable& M : Movables)
		{
			Homes.Emplace(M.At, M.Yaw);
			if (M.Record >= 0) { continue; }
			++Placed;
			const TArray<FTouching> Touch = TouchingAt(M, M.At, M.Yaw);
			if (Touch.Num() > 0 && ++In0 <= 3) { UE_LOG(LogHabersham, Display, TEXT("    %s at %s stands in %s"), *M.Name, *HabershamCoords::FromUE(M.At).ToCompactString(), Touch[0].What ? *Touch[0].What->GetName() : TEXT("a door leaf")); }
			FVector F = M.At;
			if (!FloorFor(M, F, M.Yaw) || FMath::Abs(F.Z - M.At.Z) > 2.0) { if (++Off <= 3) { UE_LOG(LogHabersham, Display, TEXT("    %s at %s: floor %.1f cm off"), *M.Name, *HabershamCoords::FromUE(M.At).ToCompactString(), F.Z - M.At.Z); } }
		}
		Check(Placed == MovablePlaces.Num() && Placed > 700, FString::Printf(TEXT("%d pieces of furniture in the finished apartments, %d loose appliances"), Placed, Movables.Num() - Placed));
		Check(In0 == 0, FString::Printf(TEXT("%d of them stand in a wall, a door or each other"), In0));
		Check(Off == 0, FString::Printf(TEXT("%d of them float or sink"), Off));
		// A coffee table, from its long side.
		It = Nearest(TEXT("coffee_table"), Feet());
		const FMovable& M = Movables[It];
		const FVector Y(AxisOf(M.Yaw + 90.0), 0.0);
		Was = M.At;
		Stand(M.At + Y * (M.Half.Y + 45.0) + FVector(0, 0, 2), Mid(It));
		Stood = Y;
		TestWait = 20;
		TestStep = 2;
		break;
	}
	case 2:
		AimAt(Mid(It));
		Check(DoorHint.Contains(TEXT("Hold Q")) && DoorHint.Contains(TEXT("coffee table")), FString::Printf(TEXT("it says so: %s"), *DoorHint));
		Was = Feet();
		TestKey(EKeys::Q, true);
		TestKey(EKeys::S, true);
		TestWait = 60;
		TestStep = 3;
		break;
	case 3:
	{
		const double Gone = FVector::DotProduct(Movables[It].At - Movables[It].Home, Stood), You = FVector::DotProduct(Feet() - Was, Stood);
		Check(MovableHeld == It && Arsenal->bLower, TEXT("Q held: it is in your hands and the weapon is down"));
		Check(Gone > 80.0 && Gone < 130.0 && FMath::Abs(Gone - You) < 1.0, FString::Printf(TEXT("a second of walking back pulls the coffee table %.0f cm along (you %.0f)"), Gone, You));
		Arsenal->Give(UHabershamWeapons::Revolver);
		Arsenal->Take(UHabershamWeapons::Revolver);
		TestKey(EKeys::S, false);
		TestKey(EKeys::W, true);
		Blows0 = ShotsFired;
		TestTap(EKeys::LeftMouseButton);
		TestWait = 60 * 5;
		TestStep = 4;
		break;
	}
	case 4:    // on until something stops it: the sofa
	{
		const FMovable& M = Movables[It];
		Check(ShotsFired == Blows0, TEXT("no shot goes off with both hands on it"));
		Check(TouchingAt(M, M.At, M.Yaw).Num() == 0 && FVector::DotProduct(M.At - M.Home, Stood) < -5.0, FString::Printf(TEXT("pushed back it goes %.0f cm past its place and stops at the sofa"), -FVector::DotProduct(M.At - M.Home, Stood)));
		Check(FMath::Abs(OffMovable(M, Feet()) - 45.0) < 4.0, FString::Printf(TEXT("and so do you (%.0f cm from it)"), OffMovable(M, Feet())));
		Was = M.At;
		TestKey(EKeys::W, false);
		TestKey(EKeys::S, true);
		TestWait = 45;
		TestStep = 5;
		break;
	}
	case 5:
		TestKey(EKeys::S, false);
		TestTap(EKeys::MouseScrollUp);
		TestWait = 40;
		TestStep = 6;
		break;
	case 6:
		Check(FMath::Abs(FMath::FindDeltaAngleDegrees(Movables[It].HomeYaw, Movables[It].Yaw) - 15.0) < 0.1 && OffMovable(Movables[It], Feet()) > 27.0, FString::Printf(TEXT("the wheel turns it by %.0f degrees"), FMath::FindDeltaAngleDegrees(Movables[It].HomeYaw, Movables[It].Yaw)));
		TestKey(EKeys::Q, false);
		TestWait = 5;
		TestStep = 7;
		break;
	case 7:
	{
		Check(MovableHeld < 0 && !Arsenal->bLower && Walker->SpeedK == 1.0, TEXT("let go: it stays there"));
		// Asked at its edge, on your side: from its middle no free square is within reach.
		const FVector Edge = Movables[It].At + Stood * (Movables[It].Half.Y + 8.0);
		const int32 Spot = ZombiePaths.Nearest(Edge);
		Check(Spot >= 0 && ZombiePaths.BlockAt(Spot) < 0 && OffMovable(Movables[It], ZombiePaths.SpotAt(Spot)) > 20.0, TEXT("who stands at its edge finds a place beside it, not in it"));
		// Something built in.
		int32 Found = -1;
		for (int32 I = 0; I < Reg->Num() && Found < 0; ++I)
		{
			FString C;
			if (!Reg->IsVisibleRecord(I) || !Reg->Records[I]->TryGetStringField(TEXT("category"), C) || C != TEXT("toilets")) { continue; }      // a sink lies under its countertop
			const FVector At = HabershamCoords::ToUE(Reg->CenterOf(I));
			if (FVector::Dist2D(At, Feet()) > 1200.0 || FMath::Abs(At.Z - Feet().Z - 40.0) > 60.0) { continue; }
			for (int32 K = 0; K < 16 && Found < 0; ++K)
			{
				const int32 S = ZombiePaths.Nearest(FVector(At.X, At.Y, Feet().Z) + FRotator(0, K * 22.5, 0).Vector() * 85.0);
				if (S < 0) { continue; }
				Stand(ZombiePaths.SpotAt(S) + FVector(0, 0, 2), At);
				if (AimBuiltIn(HabershamCoords::ToUE(Walker->EyePosition()), HabershamCoords::DirToUE(Walker->LookVector()).GetSafeNormal()) == I) { Found = I; }
			}
		}
		Check(Found >= 0, TEXT("something built in to try it on"));
		ToastText.Empty();
		TestWait = 10;
		TestStep = 8;
		break;
	}
	case 8:
		TestKey(EKeys::Q, true);
		TestWait = 3;
		TestStep = 9;
		break;
	case 9:
	{
		Check(MovableHeld < 0 && ToastText.Contains(TEXT("does not move")), FString::Printf(TEXT("what is built in stays: \"%s\""), *ToastText));
		TestKey(EKeys::Q, false);
		SetAllDoors(false);      // a leaf that stands open before it stops it, rightly
		// The refrigerator, from the front.
		Fridge = Nearest(TEXT("refrigerator"), Feet());
		const FMovable& M = Movables[Fridge];
		Stood = FVector(AxisOf(M.Yaw + 90.0), 0.0);
		Stand(M.At + Stood * (M.Half.Y + 42.0) + FVector(0, 0, 2), Mid(Fridge));
		TestWait = 90;
		TestStep = 10;
		break;
	}
	case 10:
		AimAt(Mid(Fridge));
		Check(DoorHint.Contains(TEXT("refrigerator")), FString::Printf(TEXT("the refrigerator: %s"), *DoorHint));
		Was = Feet();
		TestKey(EKeys::Q, true);
		TestKey(EKeys::S, true);
		TestWait = 90;
		TestStep = 11;
		break;
	case 11:
	{
		TestKey(EKeys::S, false);
		TestKey(EKeys::Q, false);
		const FMovable& M = Movables[Fridge];
		const double Gone = FVector::DotProduct(M.At - M.Home, Stood);
		if (Gone < 40.0)
		{
			const TArray<FTouching> Now = TouchingAt(M, M.At, M.Yaw);
			for (const FTouching& X : TouchingAt(M, M.At + Stood * 2.0, M.Yaw))
			{
				const FTouching* Was0 = Now.FindByPredicate([&](const FTouching& O) { return O.What == X.What && O.Item == X.Item; });
				UE_LOG(LogHabersham, Display, TEXT("    in its way: %s %d, %.2f from its middle (now %.2f)"), X.What ? *X.What->GetName() : TEXT("the leaf of door"), X.Item, X.Far, Was0 ? Was0->Far : -1.0);
			}
			FVector F = M.At + Stood * 2.0;
			UE_LOG(LogHabersham, Display, TEXT("    floor under it there: %d; you went %.0f cm, %.0f from it"), FloorFor(M, F, M.Yaw) ? 1 : 0, FVector::DotProduct(Feet() - Was, Stood), OffMovable(M, Feet()));
		}
		Check(Gone > 40.0 && Gone < 75.0, FString::Printf(TEXT("it is heavier: %.0f cm in a second and a half"), Gone));
		Check(FVector::Dist(Reg->CenterOf(M.Record), HabershamCoords::FromUE(M.At + FVector(0, 0, M.High * 0.5))) < 0.02, TEXT("and the model's own refrigerator is what moved"));
		FHitResult H;
		const FVector Old = M.Home + FVector(0, 0, 60);
		Check(!GetWorld()->LineTraceSingleByObjectType(H, Old + FVector(0, 0, 40), Old, Standing) || !H.bStartPenetrating, TEXT("nothing is left to bump into where it stood"));
		// A fire or a storm has the walk collision built again: what was moved stays.
		{
			const FVector Here0 = M.At;
			const int32 Touched = TouchingAt(M, M.At, M.Yaw).Num(), All = Movables.Num();
			BuildCollision();
			const FMovable& N = Movables[Fridge];
			Check(Movables.Num() == All && N.bLoose && N.At.Equals(Here0, 0.01) && TouchingAt(N, N.At, N.Yaw).Num() == Touched && !(GetWorld()->LineTraceSingleByObjectType(H, Old + FVector(0, 0, 40), Old, Standing) && H.bStartPenetrating),
				TEXT("the walls are built again (a storm): it stays where you left it"));
		}
		TestWait = 5;
		TestStep = 12;
		break;
	}
	case 12:    // a doorway that is the only way into a room, with space before it
	{
		MendBuildings();
		int32 Back = 0;
		for (int32 I = 0; I < Movables.Num(); ++I) { Back += Homes.IsValidIndex(I) && Movables[I].At.Equals(Homes[I].Key, 0.1) && FMath::Abs(Movables[I].Yaw - Homes[I].Value) < 0.01 ? 1 : 0; }
		Check(Back == Homes.Num() && Movables.Num() == Homes.Num() && !bFurnitureMoved, FString::Printf(TEXT("put back: %d of %d in their places"), Back, Homes.Num()));
		const FVector You = Feet();
		int32 Tried = 0, Tight = 0, NoFeet = 0, Longer = 0, Open = 0;
		Door = -1;
		for (int32 I = 0; I < Doors.Num() && Door < 0; ++I)
		{
			const FDoor& D = Doors[I];
			const FVector At = HabershamCoords::ToUE(D.ClosedAt);
			if (D.bGarage || !Reg->IsVisibleRecord(D.Record) || FMath::Abs(At.Z - You.Z - 100.0) > 40.0 || FVector::Dist2D(At, You) > 4000.0) { continue; }
			const FVector2D S2 = AxisOf(HabershamCoords::YawToUE(D.ClosedRot));
			for (const double Way : { 1.0, -1.0 })
			{
				const FVector O(-S2.Y * Way, S2.X * Way, 0.0), L(At.X, At.Y, At.Z - Reg->SizeOf(D.Record).Y * 50.0);
				++Tried;
				const int32 Dresser = Nearest(TEXT("dresser"), L);
				if (Dresser < 0) { continue; }
				FMovable Test = Movables[Dresser];
				Test.Yaw = FMath::RadiansToDegrees(FMath::Atan2(S2.Y, S2.X));
				// A little to one side if a corner is close; it still covers the whole doorway.
				const double Spare = FMath::Max(0.0, Test.Half.X - Reg->SizeOf(D.Record).X * 50.0);
				FVector Beside = FVector::ZeroVector;
				bool bFits = false;
				for (const double K : { 0.0, 0.5, -0.5, 1.0, -1.0 })
				{
					Beside = FVector(S2 * Spare * K, 0.0);
					Test.At = FVector(L.X, L.Y, Test.At.Z) + O * 75.0 + Beside;
					FVector F = Test.At;
					if (FMath::Abs(Test.At.Z - L.Z) <= 12.0 && TouchingAt(Test, Test.At, Test.Yaw).Num() == 0 && FloorFor(Test, F, Test.Yaw)) { bFits = true; break; }
				}
				if (!bFits) { ++Tight; continue; }
				const FVector A = L + O * 145.0, B = L - O * 105.0;
				const int32 Sa = ZombiePaths.Nearest(A), Sb = ZombiePaths.Nearest(B);
				if (Sa < 0 || Sb < 0 || ZombiePaths.BlockAt(Sa) >= 0 || FVector::Dist2D(ZombiePaths.SpotAt(Sa), A) > 20.0) { ++NoFeet; continue; }
				const double Through = Walk(A, B);
				if (Through < 0.0 || Through > 4.0) { ++Longer; continue; }
				ZombiePaths.SetTolls({ { L, O, Reg->SizeOf(D.Record).X * 50.0, 200.0, 90000.0 } });
				auto Within = [&](const FVector& P)
				{
					double Most = 0.0;
					TArray<TPair<int32, double>> All;
					ZombiePaths.Begin(ZombiePaths.Nearest(P), -1, 4000.0, 60000);
					ZombiePaths.Step(1e6);
					ZombiePaths.Found(All);
					for (const auto& S : All) { if (ZombiePaths.CostTo(S.Key) < 80000.0) { Most = FMath::Max(Most, S.Value); } }
					return Most;
				};
				const double Room = Within(A), Rest = Within(B);
				ZombiePaths.SetTolls({});
				if (Room > 2200.0 || Rest < 3000.0) { ++Open; UE_LOG(LogHabersham, Display, TEXT("    door %d: %.1f m deep this side, %.1f m the other"), I, Room / 100.0, Rest / 100.0); continue; }
				Door = I; It = Dresser; Low = L; Out = O; In = A; Hall = B; Before = Through; Aside = Beside;
				Was = Test.At;
				Put(It, Test.At, Test.Yaw);
				break;
			}
		}
		if (Door < 0) { Stop(*FString::Printf(TEXT("a doorway to shut with a dresser (of %d sides: %d no room for it, %d nowhere to stand, %d no way through, %d not the only way in)"), Tried, Tight, NoFeet, Longer, Open)); return; }
		const FVector D = HabershamCoords::FromUE(Low), O = HabershamCoords::DirFromUE(Out);
		Check(true, FString::Printf(TEXT("a doorway that is the only way in, at %.2f %.2f %.2f, the room toward %.2f %.2f; the dresser before it at %.2f %.2f turned %.1f"), D.X, D.Y, D.Z, O.X, O.Z, HabershamCoords::FromUE(Was).X, HabershamCoords::FromUE(Was).Z, -Movables[It].Yaw));
		Stand(In + FVector(0, 0, 2), Mid(It));
		Doors[Door].Open = Doors[Door].Target = 0.0;
		PoseDoor(Doors[Door]);
		Reg->Flush();
		bDoorCollisionDirty = true;
		TestWait = 20;
		TestStep = 13;
		break;
	}
	case 13:
		AimAt(Mid(It));
		TestKey(EKeys::Q, true);
		TestKey(EKeys::W, true);
		TestWait = 60 * 4;
		TestStep = 14;
		break;
	case 14:
	{
		TestKey(EKeys::W, false);
		TestKey(EKeys::Q, false);
		const FMovable& M = Movables[It];
		if (TouchingAt(M, M.At - Out * 2.5, M.Yaw).Num() == 0)      // not the wall: then who?
		{
			FVector F = M.At - Out * 1.0;
			const bool bFloor = FloorFor(M, F, M.Yaw), bRoom = RoomFor(M, M.At - Out * 1.0, M.Yaw, false);
			FHitResult H;
			const FVector You = Walker->GetActorLocation();
			FCollisionQueryParams Q(TEXT("FurnitureTest"), false, Walker);
			Q.AddIgnoredComponent(HeldBlock.Get());
			const bool bStopped = GetWorld()->SweepSingleByChannel(H, You, You - Out * 6.0, FQuat::Identity, ECC_Pawn, Walker->GetCapsuleComponent()->GetCollisionShape(), Q);
			const FVector Look = HabershamCoords::DirToUE(Walker->LookVector());
			UE_LOG(LogHabersham, Display, TEXT("    held %d (it is %d), room %d, floor %d; you %.1f cm from it and %.1f aside, looking %.2f along; you are stopped by %s %d at %s"), MovableHeld, It, bRoom ? 1 : 0, bFloor ? 1 : 0, OffMovable(M, Feet()),
				FVector::DotProduct(Feet() - Low, FVector(-Out.Y, Out.X, 0.0)), -FVector::DotProduct(Look, Out), bStopped && H.GetComponent() ? *H.GetComponent()->GetName() : TEXT("nothing"), H.Item, *(H.ImpactPoint - Low).ToCompactString());
			for (const FTouching& X : TouchingAt(M, M.At - Out * 6.0, M.Yaw)) { UE_LOG(LogHabersham, Display, TEXT("    6 cm on: %s %d"), X.What ? *X.What->GetName() : TEXT("leaf"), X.Item); }
		}
		const double Face = FVector::DotProduct(M.At - Low, Out) - M.Half.Y;
		// The leaf may hang at the far side of a thick wall; what counts is that it stands against the wall.
		const TArray<FTouching> Against = TouchingAt(M, M.At - Out * 2.5, M.Yaw);
		Check(Face > 0.0 && Face < 25.0 && TouchingAt(M, M.At, M.Yaw).Num() == 0 && Against.Num() > 0, FString::Printf(TEXT("pushed at the closed door it stops against the wall, clear of it, %.1f cm from the middle of the door (%s is 2.5 cm on)"), Face, Against.Num() == 0 ? TEXT("nothing") : Against[0].What ? *Against[0].What->GetName() : TEXT("a leaf")));
		const FVector P = HabershamCoords::FromUE(M.At);
		UE_LOG(LogHabersham, Display, TEXT("    the dresser stands at %.3f %.3f %.3f turned %.2f; the hall side %s"), P.X, P.Y, P.Z, -M.Yaw, *HabershamCoords::FromUE(Hall).ToCompactString());
		const bool bMeets = LeafMeets(Door) >= 0;
		const double Target = Doors[Door].Target;
		UseDoor(Door);
		Check(bMeets ? Doors[Door].Target == Target : Doors[Door].Target != Target, bMeets ? TEXT("the door opens this way and cannot any more") : TEXT("the door opens the other way and still does"));
		Doors[Door].Open = Doors[Door].Target = 0.0;
		PoseDoor(Doors[Door]);
		Reg->Flush();
		bDoorCollisionDirty = true;
		const double Now = Walk(Hall, In);
		Check(Now > Before + 5.0, FString::Printf(TEXT("the way in counts as %.1f m instead of %.1f"), Now, Before));
		if (!Zombie) { Zombie = MakeZombie(Hall, ZombieModel(0)); }
		if (!Zombie) { Stop(TEXT("no zombie models")); return; }
		Zombie->SetWay(AHabershamZombie::Wild, true);
		Zombie->PlaceAt(Hall, 0.0);
		Zombie->Mood = AHabershamZombie::EMood::Chase;
		Stand(In + Out * 25.0 + FVector(0, 0, 2), Mid(It));
		Waited = Shoves = 0;
		Lowest = 1.0;
		Blows0 = ZombieBlows;
		Was = M.At;
		TestStep = 15;
		break;
	}
	case 15:    // it beats the door open, then the dresser out of its way
	{
		if (Zombie->Mood == AHabershamZombie::EMood::Idle || Zombie->Mood == AHabershamZombie::EMood::Wander) { Zombie->Mood = AHabershamZombie::EMood::Chase; }
		const FMovable& M = Movables[It];
		if (M.Holds < Lowest - 0.001) { Lowest = M.Holds; ++Shoves; if (Shoves == 1) { Check(ZombieBlows == Blows0, FString::Printf(TEXT("after %.1f s it is at the dresser"), Waited / 60.0)); } }
		if (ZombieBlows == Blows0 && ++Waited < 60 * 90) { return; }
		Check(ZombieBlows > Blows0, FString::Printf(TEXT("it gets to you after %.1f s and %d blows (%s; %s)"), Waited / 60.0, Shoves, M.bGone ? TEXT("the dresser is in pieces") : *FString::Printf(TEXT("the dresser shoved %.0f cm, %.0f %% left"), FVector::Dist2D(M.At, Was), M.Holds * 100.0), *ZombieLine()));
		Check(Shoves >= 3 && Waited > 60 * 5, TEXT("the dresser held it up"));
		Zombie->Destroy();
		Zombie = nullptr;
		bZombiePlacing = false;
		// The axe on one of them.
		MendBuildings();
		It = Nearest(TEXT("nightstand"), Feet());
		{
			const FMovable& N = Movables[It];
			Stand(N.At + FVector(AxisOf(N.Yaw + 90.0), 0.0) * (N.Half.Y + 45.0) + FVector(0, 0, 2), N.At + FVector(0, 0, 45));
		}
		Arsenal->Take(UHabershamWeapons::Axe);
		Waited = 0;
		TestWait = 60;
		TestStep = 16;
		break;
	}
	case 16:
		AimAt(Movables[It].At + FVector(0, 0, 45));
		if (Movables[It].bGone || Waited >= 5) { Check(Movables[It].bGone, FString::Printf(TEXT("the axe breaks up a nightstand in %d blows"), Waited)); TestStep = 30; return; }
		TestTap(EKeys::LeftMouseButton);
		++Waited;
		TestWait = 80;
		break;
	case 30:    // the floor under one of them
	{
		MendBuildings();
		It = Nearest(TEXT("nightstand"), Feet());
		const FMovable& M = Movables[It];
		Was = M.At;
		Stand(M.At + FVector(AxisOf(M.Yaw + 90.0), 0.0) * (M.Half.Y + 110.0) + FVector(0, 0, 2), Mid(It));
		for (int32 K = 0; K < 5; ++K) { HitFloor(Was - FVector(0, 0, 1), 1); }
		Check(M.bFalling || M.bGone, TEXT("a hole under a nightstand: it does not stay in the air"));
		TestWait = 150;
		TestStep = 31;
		break;
	}
	case 31:
	{
		const FMovable& M = Movables[It];
		FVector F = M.At;
		Check(!M.bFalling && (M.bGone || (Was.Z - M.At.Z > 200.0 && FloorFor(M, F, M.Yaw) && TouchingAt(M, M.At, M.Yaw).Num() == 0)), M.bGone ? TEXT("it went to pieces") : *FString::Printf(TEXT("it lies %.0f cm lower, on a floor and clear of the walls"), Was.Z - M.At.Z));
		// Another one pushed to where it was.
		const int32 Next = Nearest(TEXT("coffee_table"), Was);
		int32 Went = 0;
		// The hole is in the corner by the bed: that goes first, or there is nowhere to push from.
		for (int32 I = 0; I < Movables.Num(); ++I) { if (Movables[I].bLoose && !Movables[I].bGone && I != Next && I != It && FMath::Abs(Movables[I].At.Z - Was.Z) < 50.0 && FVector::Dist2D(Movables[I].At, Was) < 260.0) { BreakMovable(I, FVector::UpVector); } }
		for (int32 K = 0; K < 32 && Went == 0; ++K)
		{
			const FVector D = FRotator(0.0, K * 11.25, 0.0).Vector();
			FMovable Test = Movables[Next];
			Test.At = FVector(Was.X, Was.Y, Was.Z) + D * 130.0;
			Test.Yaw = K * 11.25 + 90.0;
			if (TouchingAt(Test, Test.At, Test.Yaw).Num() > 0 || !FloorFor(Test, Test.At, Test.Yaw)) { continue; }
			Put(Next, Test.At, Test.Yaw);
			for (int32 N = 0; N < 40 && Went == 0; ++N)
			{
				if (SlideMovable(Movables[Next], -D * 5.0, false).IsNearlyZero()) { break; }
				if (DropMovable(Next)) { Went = 1; }
			}
			Went = Went ? Went : 2;
		}
		Check(Went > 0, Went == 0 ? TEXT("no place to push a coffee table from") : Went == 1 ? TEXT("a coffee table pushed over the hole goes down or breaks at its edge") : TEXT("a coffee table pushed at the hole lies over it on both sides"));
		TestWait = 150;
		TestStep = 32;
		break;
	}
	case 32:    // behind a window, and before the leaf of a patio door
	{
		for (const FMovable& M : Movables) { if (M.bFalling) { Check(false, TEXT("something is still falling")); break; } }
		MendBuildings();
		int32 W = -1;
		for (int32 I = 0; I < ZombiePaths.AllHatches().Num() && W < 0; ++I)
		{
			const FVector P = ZombiePaths.AllHatches()[I].Mid;
			if (FVector::Dist2D(P, Feet()) > 2500.0) { continue; }
			ZombiePaths.TryHatches(P);
			if (ZombiePaths.AllHatches()[I].IsWay()) { W = I; }
		}
		Check(W >= 0, TEXT("a window that can be climbed through"));
		if (W >= 0)
		{
			const FZombiePaths::FHatch H = ZombiePaths.AllHatches()[W];
			const int32 Chair = Nearest(TEXT("armchair"), H.Mid);
			SmashWindow(H.Id, H.Ends[0]);
			for (int32 I = 0; I < Movables.Num(); ++I) { if (Movables[I].bLoose && I != Chair && FVector::Dist2D(Movables[I].At, H.Mid) < 260.0) { BreakMovable(I, FVector::UpVector); } }
			Check(InWindow(H.Id, H.Ends[0]) == -1, TEXT("broken and with nothing before it: the way in is free"));
			const FVector Dir = (H.Ends[1] - H.Ends[0]).GetSafeNormal2D();
			Put(Chair, H.Ends[1], FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X)));
			Check(InWindow(H.Id, H.Ends[0]) == Movables[Chair].Id, TEXT("an armchair behind it: they go at that before they climb in"));
			int32 Blows = 0;
			while (Blows < 60 && InWindow(H.Id, H.Ends[0]) >= 0) { HitMovable(Movables[Chair].Id, Dir, BoardBlow(1)); ++Blows; }
			Check(Blows > 0 && Blows < 60, FString::Printf(TEXT("%d blows until there is room to come down"), Blows));
		}
		int32 Leaf = -1;
		for (int32 I = 0; I < Doors.Num(); ++I) { if (Doors[I].Frame >= 0 && Reg->IsVisibleRecord(Doors[I].Record) && (Leaf < 0 || FVector::DistSquared(HabershamCoords::ToUE(Doors[I].ClosedAt), Feet()) < FVector::DistSquared(HabershamCoords::ToUE(Doors[Leaf].ClosedAt), Feet()))) { Leaf = I; } }
		Check(Leaf >= 0, TEXT("a patio door"));
		if (Leaf >= 0)
		{
			FDoor& D = Doors[Leaf];
			D.Open = D.Target = 1.0;
			PoseDoor(D);
			const FVector Opened = HabershamCoords::ToUE(Reg->CenterOf(D.Record)) - FVector(0, 0, Reg->SizeOf(D.Record).Y * 50.0);
			D.Open = D.Target = 0.0;
			PoseDoor(D);
			Reg->Flush();
			bDoorCollisionDirty = true;
			Check(LeafMeets(Leaf) < 0, TEXT("nothing before it: it opens"));
			const int32 Stand2 = Nearest(TEXT("nightstand"), Opened);
			Put(Stand2, Opened, 0.0);
			UseDoor(Leaf);
			Check(LeafMeets(Leaf) == Stand2 && D.Target == 0.0, TEXT("a nightstand where its leaf swings: it stays shut"));
		}
		TestWait = 10;
		TestStep = 17;
		break;
	}
	case 17:    // braced: with you against it, it does not give way, only wears out
	{
		MendBuildings();
		It = Nearest(TEXT("dresser"), Low);
		const double Yaw = FMath::RadiansToDegrees(FMath::Atan2(Out.Y, Out.X)) - 90.0;
		Put(It, FVector(Low.X, Low.Y, Movables[It].At.Z) + Out * (Movables[It].Half.Y + 14.0) + Aside, Yaw);
		Stand(Movables[It].At + Out * (Movables[It].Half.Y + 29.5) + FVector(0, 0, 2), Low + FVector(0, 0, 120));
		Was = Movables[It].At;
		HitMovable(Movables[It].Id, Out, BoardBlow(1));
		Check(FVector::Dist2D(Was, Movables[It].At) < 2.0, FString::Printf(TEXT("with you against it a blow moves it %.1f cm"), FVector::Dist2D(Was, Movables[It].At)));
		Stand(In + Out * 60.0 + FVector(0, 0, 2), Low + FVector(0, 0, 120));
		HitMovable(Movables[It].Id, Out, BoardBlow(1));
		Check(FVector::Dist2D(Was, Movables[It].At) > 8.0, FString::Printf(TEXT("without you %.1f cm"), FVector::Dist2D(Was, Movables[It].At)));
		FOpening O;
		O.Mid = Low; O.Out = Out; O.Half = 45.0; O.High = 200.0;
		Put(It, Was, Yaw);
		FBoards B;
		B.Hole = O;
		B.Hole.Mid += Out * 12.0;
		Check(WhyNotBoard(B).Contains(TEXT("dresser")), FString::Printf(TEXT("no planks behind it: %s"), *WhyNotBoard(B)));
		// Shut in with a round on.
		StartRounds();
		Check(!bFurnitureMoved, TEXT("a new game puts everything back"));
		It = Nearest(TEXT("dresser"), Low);
		Put(It, Was, Yaw);
		Stand(In + Out * 40.0 + FVector(0, 0, 2), Low + FVector(0, 0, 120));
		Waited = 0;
		TestStep = 18;
		break;
	}
	case 18:
		if (SpawnSpots.Num() == 0 && ++Waited < 1800) { return; }
		{
			int32 Inside = 0;
			for (const int32 S : SpawnSpots) { Inside += ZombiePaths.BlockAt(S) >= 0 ? 1 : 0; }
			Check(SpawnSpots.Num() > 0 && Inside == 0, FString::Printf(TEXT("%d places for them to come from, none in a piece of furniture"), SpawnSpots.Num()));
		}
		Game.Number = 2;
		Game.Phase = ERound::Fight;
		Game.ToCome = ZombiesIn(2);
		Blows0 = ZombieBlows;
		Waited = Frames = Astray = 0;
		TestStep = 19;
		break;
	case 19:
	{
		++Waited;
		int32 At = 0;
		for (const AHabershamZombie* Z : AllZombies()) { At += Z->Mood == AHabershamZombie::EMood::Break ? 1 : 0; Astray = FMath::Max(Astray, Z->Lost > 8.0 ? 1 : 0); }
		Frames = FMath::Max(Frames, At);
		if (ZombieBlows == Blows0 && Waited < 60 * 120) { return; }
		Check(ZombieBlows > Blows0 && Frames > 0, FString::Printf(TEXT("a crowd finds you behind the dresser and gets in after %.0f s, up to %d beating at once"), Waited / 60.0, Frames));
		Check(Astray == 0, TEXT("none of them is left without a way"));
		Check(AllZombies().Num() <= MaxAlive, FString::Printf(TEXT("%d of them alive at once, no more than %d"), AllZombies().Num(), MaxAlive));
		Waited = 0;
		TestStep = 20;
		break;
	}
	case 20:    // the round can be finished
		for (AHabershamZombie* Z : AllZombies())
		{
			FZombieBlow B;
			B.Amount = 5000.0f;
			B.From = Z->Feet() + FVector(100, 0, 100);
			B.At = Z->GetActorLocation();
			B.Dir = FVector(-1, 0, 0);
			ZombieHurtBy(Z, B);
		}
		if (Game.Phase == ERound::Fight && ++Waited < 60 * 120) { return; }
		Check(Game.Phase == ERound::Break && Game.Number == 3, FString::Printf(TEXT("the round ends %.0f s later"), Waited / 60.0));
		SetZombieMode(false);
		TestWait = 5;
		TestStep = 21;
		break;
	case 21:
	{
		int32 Shown = 0;
		for (const UInstancedStaticMeshComponent* C : MovableMeshes) { Shown += C->GetInstanceCount(); }
		Check(Movables.Num() == 0 && Shown == 0 && MovableBlock->GetInstanceCount() == 0 && !Reg->IsBroken(), TEXT("zombie mode off: the furniture is gone"));
		Check(Reg->NumCollisionBoxes() == Boxes && Walker->SpeedK == 1.0, FString::Printf(TEXT("and everything to bump into is as before (%d boxes)"), Boxes));
		EndTest(TestFailures == 0);
		break;
	}
	default:
		break;
	}
}
