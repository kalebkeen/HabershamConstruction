#include "View/HitMarks.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"

namespace
{
	const FLinearColor Blood(0.12f, 0.004f, 0.004f);
	const FLinearColor Dust(0.42f, 0.38f, 0.33f);
	const FLinearColor Hole(0.012f, 0.011f, 0.010f);
	const FTransform Nowhere(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector);
}

AHabershamHitMarks::AHabershamHitMarks()
{
	PrimaryActorTick.bCanEverTick = true;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
	auto Make = [this](const TCHAR* Name)
	{
		UInstancedStaticMeshComponent* C = CreateDefaultSubobject<UInstancedStaticMeshComponent>(Name);
		C->SetupAttachment(GetRootComponent());
		C->SetMobility(EComponentMobility::Movable);
		C->SetNumCustomDataFloats(4);
		C->SetCastShadow(false);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetAffectDistanceFieldLighting(false);
		return C;
	};
	BitMesh = Make(TEXT("Bits"));
	MarkMesh = Make(TEXT("Marks"));
	StainMesh = Make(TEXT("Stains"));
	ChunkMesh = Make(TEXT("Chunks"));
	Bits.SetNum(MaxBits);
	Chunks.SetNum(MaxChunks);
}

void AHabershamHitMarks::Clear()
{
	UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Habersham4D/Materials/M_Element.M_Element"));
	BitMesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")));
	MarkMesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")));
	if (M) { BitMesh->SetMaterial(0, M); MarkMesh->SetMaterial(0, M); }
	BitMesh->ClearInstances();
	MarkMesh->ClearInstances();
	TArray<FTransform> X;
	X.Init(Nowhere, MaxBits);
	BitMesh->AddInstances(X, false, true);
	X.Init(Nowhere, MaxMarks);
	MarkMesh->AddInstances(X, false, true);
	StainMesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane")));
	ChunkMesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Habersham4D/Meshes/SM_Chunk.SM_Chunk")));
	if (UMaterialInterface* W = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Habersham4D/Materials/M_Blood.M_Blood"))) { StainMesh->SetMaterial(0, W); }
	StainMesh->ClearInstances();
	ChunkMesh->ClearInstances();
	X.Init(Nowhere, MaxStains);
	StainMesh->AddInstances(X, false, true);
	X.Init(Nowhere, MaxChunks);
	ChunkMesh->AddInstances(X, false, true);
	for (FBit& B : Bits) { B.Left = 0.0f; }
	for (FChunk& C : Chunks) { C.Left = 0.0f; }
	Spreads.Reset();
	NextBit = NextMark = Marked = NextStain = Stained = NextChunk = 0;
}

void AHabershamHitMarks::Wipe(TFunctionRef<bool(const FVector&)> Gone)
{
	for (UInstancedStaticMeshComponent* C : { MarkMesh.Get(), StainMesh.Get(), ChunkMesh.Get() })
	{
		bool bAny = false;
		for (int32 K = 0; K < C->GetInstanceCount(); ++K)
		{
			FTransform X;
			if (!C->GetInstanceTransform(K, X, true) || X.GetScale3D().IsNearlyZero() || !Gone(X.GetLocation())) { continue; }
			C->UpdateInstanceTransform(K, Nowhere, true, false, true);
			bAny = true;
		}
		if (bAny) { C->MarkRenderStateDirty(); }
	}
}

void AHabershamHitMarks::Mark(const FVector& Where, const FVector& Normal, double Size, const FLinearColor& C)
{
	FVector At = Where;
	if (Normal.Z > 0.8 && DrawnZ) { At.Z = DrawnZ(At); }
	const FQuat Q = FQuat::FindBetweenNormals(FVector::UpVector, Normal);
	MarkMesh->UpdateInstanceTransform(NextMark, FTransform(Q, At + Normal * 0.15, FVector(Size / 100.0 * FMath::FRandRange(0.75, 1.25), Size / 100.0, 0.002)), true, true, true);
	MarkMesh->SetCustomData(NextMark, TArray<float>{ C.R, C.G, C.B, 0.0f }, true);
	NextMark = (NextMark + 1) % MaxMarks;
	++Marked;
}

void AHabershamHitMarks::Fly(const FVector& At, const FVector& Speed, float Life, float Size, bool bBlood, bool bLands)
{
	FBit& B = Bits[NextBit];
	B.At = At;
	B.Speed = Speed;
	B.Left = Life;
	B.Size = Size;
	B.bBlood = bBlood;
	B.bLands = bLands;
	const FLinearColor& C = bBlood ? Blood : Dust;
	BitMesh->SetCustomData(NextBit, TArray<float>{ C.R, C.G, C.B, 0.0f }, true);
	NextBit = (NextBit + 1) % MaxBits;
}

/** One splat lying on a surface, its picture's right along Along (its down, for one that runs). The oldest goes. */
void AHabershamHitMarks::Stain(ESplat What, const FVector& Where, const FVector& Normal, const FVector& Along, double Size, float Spread)
{
	FVector At = Where;
	if (Normal.Z > 0.8 && DrawnZ) { At.Z = DrawnZ(At); }
	const FQuat Q = What == Runs ? FRotationMatrix::MakeFromZY(Normal, Along).ToQuat() : FRotationMatrix::MakeFromZX(Normal, Along).ToQuat();
	// Each a hair higher than the last, so that two never fight for the same place.
	StainMesh->UpdateInstanceTransform(NextStain, FTransform(Q, At + Normal * (0.18 + 0.0022 * (NextStain % 100)), FVector(Size / 100.0)), true, true, true);
	StainMesh->SetCustomData(NextStain, TArray<float>{ (float)What, Spread, FMath::FRandRange(0.0f, 0.6f), 0.0f }, true);
	for (int32 K = Spreads.Num() - 1; K >= 0; --K) { if (Spreads[K].Stain == NextStain) { Spreads.RemoveAtSwap(K); } }
	NextStain = (NextStain + 1) % MaxStains;
	++Stained;
}

void AHabershamHitMarks::Bleed(const FVector& At, const FVector& Dir, int32 Drops)
{
	for (int32 K = 0; K < Drops * 2; ++K)
	{
		Fly(At, FMath::VRandCone(Dir + FVector(0, 0, 0.25), 0.6) * FMath::FRandRange(80.0, 420.0), FMath::FRandRange(0.5f, 1.1f), FMath::FRandRange(0.5f, 2.2f), true, K % 5 == 0);
	}
	const FCollisionObjectQueryParams Walls(ECC_WorldStatic);
	const FCollisionQueryParams Q(TEXT("Blood"), false, this);
	FHitResult H;
	// On what is behind it.
	if (GetWorld()->LineTraceSingleByObjectType(H, At, At + Dir * 260.0, Walls, Q) && H.ImpactNormal.Z < 0.7)
	{
		const double Size = FMath::Clamp(18.0 + Drops * 2.6, 20.0, 95.0) * FMath::FRandRange(0.8, 1.2);
		if (FMath::Abs(H.ImpactNormal.Z) < 0.5 && Drops >= 14 && FMath::RandBool()) { Stain(Runs, H.ImpactPoint, H.ImpactNormal, -FVector::UpVector, Size * 1.2); }
		else { Stain(Splat, H.ImpactPoint, H.ImpactNormal, FMath::VRand(), Size); }
	}
	// And under and behind it on the floor.
	for (int32 K = 0; K < 1 + Drops / 9; ++K)
	{
		const FVector Way = Dir.GetSafeNormal2D() * FMath::FRandRange(0.0, 60.0 + Drops * 5.0) + FVector(FMath::FRandRange(-25.0, 25.0), FMath::FRandRange(-25.0, 25.0), -260.0);
		if (GetWorld()->LineTraceSingleByObjectType(H, At, At + Way, Walls, Q) && H.ImpactNormal.Z > 0.7)
		{
			const bool bSpray = K == 0 && Drops >= 12;
			Stain(bSpray ? Spray : Splat, H.ImpactPoint, H.ImpactNormal, bSpray ? Dir.GetSafeNormal2D() : FMath::VRand(), bSpray ? FMath::FRandRange(45.0, 60.0 + Drops * 2.0) : FMath::FRandRange(12.0, 20.0 + Drops));
		}
	}
}

void AHabershamHitMarks::Drip(const FVector& At, const FVector& Speed, int32 Drops)
{
	for (int32 K = 0; K < Drops; ++K) { Fly(At, Speed * FMath::FRandRange(0.7, 1.15) + FMath::VRand() * Speed.Size() * 0.16, 1.4f, FMath::FRandRange(0.7f, 2.0f), true, K == 0); }
}

void AHabershamHitMarks::Pool(const FVector& At, double Size)
{
	FHitResult H;
	const FCollisionQueryParams Q(TEXT("Blood"), false, this);
	if (!GetWorld()->LineTraceSingleByObjectType(H, At + FVector(0, 0, 20), At - FVector(0, 0, 200), FCollisionObjectQueryParams(ECC_WorldStatic), Q) || H.ImpactNormal.Z < 0.9) { return; }
	// No wider than the floor or the stair it lies on.
	for (int32 K = 0; K < 8; ++K)
	{
		const FVector Out = FRotator(0, K * 45.0, 0).Vector() * Size * 0.42;
		FHitResult E;
		if (GetWorld()->LineTraceSingleByObjectType(E, H.ImpactPoint + FVector(0, 0, 6), H.ImpactPoint + Out + FVector(0, 0, 6), FCollisionObjectQueryParams(ECC_WorldStatic), Q) || !GetWorld()->LineTraceSingleByObjectType(E, H.ImpactPoint + Out + FVector(0, 0, 6), H.ImpactPoint + Out - FVector(0, 0, 7), FCollisionObjectQueryParams(ECC_WorldStatic), Q)) { Size *= 0.72; }
	}
	Spreads.RemoveAll([this](const FSpread& S) { return S.Stain == NextStain; });
	const int32 Mine = NextStain;
	Stain(Round, H.ImpactPoint, H.ImpactNormal, FMath::VRand(), FMath::Max(Size, 14.0), 0.02f);
	Spreads.Add({ Mine, 0.0f, FMath::FRandRange(5.0f, 8.0f), FMath::FRandRange(0.2f, 0.7f) });
}

void AHabershamHitMarks::Burst(const FVector& At, const FVector& Dir, int32 Pieces, double Speed)
{
	for (int32 K = 0; K < Pieces; ++K)
	{
		FChunk& C = Chunks[NextChunk];
		C.At = At + FMath::VRand() * 4.0;
		C.Speed = FMath::VRandCone(Dir + FVector(0, 0, 0.45), 1.0) * Speed * FMath::FRandRange(0.35, 1.0);
		C.Axis = FMath::VRand();
		C.Turn = FMath::FRandRange(0.0, 6.0);
		C.Size = FMath::Pow(FMath::FRand(), 2.0) * 3.2 + 0.9;
		C.Left = 6.0f;
		NextChunk = (NextChunk + 1) % MaxChunks;
	}
}

void AHabershamHitMarks::Chip(const FVector& At, const FVector& Normal, bool bHole)
{
	for (int32 K = 0; K < 7; ++K) { Fly(At + Normal, FMath::VRandCone(Normal, 0.9) * FMath::FRandRange(60.0, 240.0), FMath::FRandRange(0.35f, 0.7f), FMath::FRandRange(0.4f, 1.3f), false); }
	if (bHole) { Mark(At, Normal, FMath::FRandRange(1.6, 2.4), Hole); }
}

void AHabershamHitMarks::Tick(float Dt)
{
	Super::Tick(Dt);
	bool bAny = false;
	const FCollisionQueryParams Q(TEXT("Drop"), false, this);
	for (int32 K = 0; K < Bits.Num(); ++K)
	{
		FBit& B = Bits[K];
		if (B.Left <= 0.0f) { continue; }
		B.Left -= Dt;
		B.Speed.Z -= 981.0 * Dt;
		const FVector From = B.At;
		B.At += B.Speed * Dt;
		bAny = true;
		FHitResult H;
		if (B.bLands && GetWorld()->LineTraceSingleByObjectType(H, From, B.At, FCollisionObjectQueryParams(ECC_WorldStatic), Q))
		{
			B.Left = 0.0f;
			Stain(Splat, H.ImpactPoint, H.ImpactNormal, FMath::VRand(), FMath::FRandRange(5.0, 9.0) * FMath::Sqrt(B.Size) * 1.6);
		}
		BitMesh->UpdateInstanceTransform(K, B.Left > 0.0f ? FTransform(B.Speed.ToOrientationQuat(), B.At, FVector(B.bBlood ? 1.8 : 1.0, 1.0, 1.0) * (B.Size / 100.0)) : Nowhere, true, false, true);
	}
	if (bAny) { BitMesh->MarkRenderStateDirty(); }
	bAny = false;
	for (int32 K = 0; K < Chunks.Num(); ++K)
	{
		FChunk& C = Chunks[K];
		if (C.Left <= 0.0f) { continue; }
		C.Left -= Dt;
		bAny = true;
		C.Speed.Z -= 981.0 * Dt;
		FHitResult H;
		const FVector To = C.At + C.Speed * Dt;
		if (GetWorld()->LineTraceSingleByObjectType(H, C.At, To, FCollisionObjectQueryParams(ECC_WorldStatic), Q))
		{
			if (C.Speed.Size() > 160.0 && C.Size > 2.0) { Stain(Splat, H.ImpactPoint, H.ImpactNormal, FMath::VRand(), C.Size * FMath::FRandRange(4.0, 7.0)); }
			C.At = H.ImpactPoint + H.ImpactNormal * C.Size * 0.35;
			C.Speed = C.Speed.MirrorByVector(H.ImpactNormal) * 0.28;
			C.Speed -= H.ImpactNormal * FVector::DotProduct(C.Speed, H.ImpactNormal) * 0.3;
			if (H.ImpactNormal.Z > 0.6 && C.Speed.Size() < 60.0) { C.Left = 0.0f; }
		}
		else { C.At = To; C.Turn += Dt * 11.0; }
		ChunkMesh->UpdateInstanceTransform(K, FTransform(FQuat(C.Axis, C.Turn), C.At, FVector(C.Size)), true, false, true);
	}
	if (bAny) { ChunkMesh->MarkRenderStateDirty(); }
	bAny = false;
	for (int32 K = Spreads.Num() - 1; K >= 0; --K)
	{
		FSpread& S = Spreads[K];
		S.Age += Dt;
		bAny = true;
		StainMesh->SetCustomDataValue(S.Stain, 1, FMath::Clamp(FMath::Pow(S.Age / S.Over, 0.6f), 0.02f, 1.0f), false);
		if (S.Age >= S.Over) { Spreads.RemoveAtSwap(K); }
	}
	if (bAny) { StainMesh->MarkRenderStateDirty(); }
}
