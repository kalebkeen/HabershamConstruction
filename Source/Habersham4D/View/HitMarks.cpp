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
	Bits.SetNum(MaxBits);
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
	for (FBit& B : Bits) { B.Left = 0.0f; }
	NextBit = NextMark = Marked = 0;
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

void AHabershamHitMarks::Fly(const FVector& At, const FVector& Speed, float Life, float Size, bool bBlood)
{
	FBit& B = Bits[NextBit];
	B.At = At;
	B.Speed = Speed;
	B.Left = Life;
	B.Size = Size;
	B.bBlood = bBlood;
	const FLinearColor& C = bBlood ? Blood : Dust;
	BitMesh->SetCustomData(NextBit, TArray<float>{ C.R, C.G, C.B, 0.0f }, true);
	NextBit = (NextBit + 1) % MaxBits;
}

void AHabershamHitMarks::Bleed(const FVector& At, const FVector& Dir, int32 Drops)
{
	for (int32 K = 0; K < Drops; ++K)
	{
		Fly(At, FMath::VRandCone(Dir + FVector(0, 0, 0.25), 0.7) * FMath::FRandRange(80.0, 330.0), FMath::FRandRange(0.5f, 0.9f), FMath::FRandRange(0.7f, 2.4f), true);
	}
	FCollisionQueryParams Q(TEXT("Blood"), false, this);
	for (int32 K = 0; K < 1 + Drops / 6; ++K)
	{
		const FVector Way = (Dir * FMath::FRandRange(0.0, 90.0) + FVector(FMath::FRandRange(-25.0, 25.0), FMath::FRandRange(-25.0, 25.0), 0.0));
		FHitResult H;
		if (GetWorld()->LineTraceSingleByObjectType(H, At, At + FVector(Way.X, Way.Y, -230.0), FCollisionObjectQueryParams(ECC_WorldStatic), Q)) { Mark(H.ImpactPoint, H.ImpactNormal, FMath::FRandRange(4.0, 14.0), Blood); }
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
	for (int32 K = 0; K < Bits.Num(); ++K)
	{
		FBit& B = Bits[K];
		if (B.Left <= 0.0f) { continue; }
		B.Left -= Dt;
		B.Speed.Z -= 981.0 * Dt;
		B.At += B.Speed * Dt;
		bAny = true;
		BitMesh->UpdateInstanceTransform(K, B.Left > 0.0f ? FTransform(B.Speed.ToOrientationQuat(), B.At, FVector(B.bBlood ? 1.8 : 1.0, 1.0, 1.0) * (B.Size / 100.0)) : Nowhere, true, false, true);
	}
	if (bAny) { BitMesh->MarkRenderStateDirty(); }
}
