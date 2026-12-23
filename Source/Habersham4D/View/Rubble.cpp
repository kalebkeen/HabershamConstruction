#include "View/Rubble.h"
#include "View/ElementsActor.h"
#include "View/UnitMeshes.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
	const FTransform Nowhere(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector);
	const FLinearColor Plaster(0.34f, 0.32f, 0.29f);
}

AHabershamRubble::AHabershamRubble()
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
	Boxes = Make(TEXT("Boxes"));
	Wedges = Make(TEXT("Wedges"));
	Puffs = Make(TEXT("Puffs"));
	Pieces.SetNum(MaxPieces);
	Clouds.SetNum(MaxPuffs);
}

void AHabershamRubble::Load()
{
	if (bLoaded) { return; }
	bLoaded = true;
	Boxes->SetStaticMesh(HabershamUnitMeshes::Get(TEXT("box"), this));
	Wedges->SetStaticMesh(HabershamUnitMeshes::Get(TEXT("wedge"), this));
	Puffs->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")));
	if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Habersham4D/Materials/M_Element.M_Element"))) { Boxes->SetMaterial(0, M); Wedges->SetMaterial(0, M); }
	if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Habersham4D/Materials/M_Puff.M_Puff"))) { Puffs->SetMaterial(0, M); }
	TArray<FTransform> X;
	X.Init(Nowhere, MaxPieces);
	Boxes->AddInstances(X, false, true);
	Wedges->AddInstances(X, false, true);
	X.Init(Nowhere, MaxPuffs);
	Puffs->AddInstances(X, false, true);
}

void AHabershamRubble::Clear()
{
	if (!bLoaded) { return; }
	for (int32 K = 0; K < MaxPieces; ++K) { Pieces[K] = FPiece(); Boxes->UpdateInstanceTransform(K, Nowhere, true, false, true); Wedges->UpdateInstanceTransform(K, Nowhere, true, false, true); }
	for (int32 K = 0; K < MaxPuffs; ++K) { Clouds[K] = FPuff(); Puffs->UpdateInstanceTransform(K, Nowhere, true, false, true); }
	Boxes->MarkRenderStateDirty();
	Wedges->MarkRenderStateDirty();
	Puffs->MarkRenderStateDirty();
	NextPiece = NextPuff = 0;
}

int32 AHabershamRubble::NumLying() const
{
	int32 N = 0;
	for (const FPiece& P : Pieces) { N += P.bUsed ? 1 : 0; }
	return N;
}

void AHabershamRubble::Throw(const FHabershamBreak& B, const FVector& At, const FVector& Out, double Spread, double Speed)
{
	Load();
	const FVector Side = FVector::CrossProduct(Out, FMath::Abs(Out.Z) > 0.8 ? FVector::ForwardVector : FVector::UpVector).GetSafeNormal(), Up = FVector::CrossProduct(Side, Out);
	for (const FHabershamBreak::FBit& Bit : B.Bits)
	{
		const int32 K = NextPiece;
		NextPiece = (NextPiece + 1) % MaxPieces;
		FPiece& P = Pieces[K];
		(P.bWedge ? Wedges : Boxes)->UpdateInstanceTransform(K, Nowhere, true, false, true);
		P.bUsed = true;
		P.bWedge = Bit.Kind != 1 && FMath::FRand() < 0.65f;
		const double S = 0.35 + 0.65 * FMath::Square(FMath::FRand());
		switch (Bit.Kind)
		{
		case 1: P.Size = FVector(12.0 + 34.0 * S, 1.5 + 2.4 * FMath::FRand(), 1.5 + 2.2 * FMath::FRand()); break;      // splintered wood
		case 2: P.Size = FVector(20.0 * S, 16.0 * S, 8.0 * S); break;
		case 3: P.Size = FVector(13.0 * S, 9.0 * S, 0.4); break;
		default: P.Size = FVector(28.0 * S, 20.0 * S, 1.4); break;
		}
		const double Off = Spread * FMath::Sqrt(FMath::FRand()), Turn = FMath::FRandRange(0.0, 2.0 * PI);
		P.At = At + (Side * FMath::Cos(Turn) + Up * FMath::Sin(Turn)) * Off + Out * FMath::FRandRange(2.0, 12.0);
		P.Speed = (FMath::VRandCone(Out * (FMath::FRand() < 0.25f ? -1.0 : 1.0) + FVector(0, 0, 0.25), 0.75)) * Speed * FMath::FRandRange(0.3, 1.0) * (Bit.Kind == 2 ? 0.5 : 1.0);
		P.Axis = FMath::VRand();
		P.Turn = FMath::FRandRange(0.0, 6.0);
		P.Spin = FMath::FRandRange(4.0, 15.0);
		P.Left = 5.0f;
		(P.bWedge ? Wedges : Boxes)->SetCustomData(K, TArray<float>{ Bit.Color.R, Bit.Color.G, Bit.Color.B, 0.0f }, true);
	}
}

void AHabershamRubble::Puff(const FVector& At, const FVector& Speed, double Size, double Grows, float Over, float Alpha, const FLinearColor& C)
{
	Load();
	FPuff& P = Clouds[NextPuff];
	NextPuff = (NextPuff + 1) % MaxPuffs;
	P.At = At;
	P.Speed = Speed;
	P.Size = Size;
	P.Grows = Grows;
	P.Age = 0.0f;
	P.Over = Over;
	P.Alpha = Alpha;
	P.Color = C;
}

void AHabershamRubble::Dust(const FVector& At, const FVector& Out, int32 Count, double Size, double Speed)
{
	for (int32 K = 0; K < Count; ++K)
	{
		Puff(At + FMath::VRand() * Size * 0.5, FMath::VRandCone(Out + FVector(0, 0, 0.2), 1.1) * Speed * FMath::FRandRange(0.3, 1.0), Size * FMath::FRandRange(0.5, 1.1), Size * FMath::FRandRange(0.6, 1.3), FMath::FRandRange(1.4f, 3.6f), FMath::FRandRange(0.16f, 0.32f), Plaster * FMath::FRandRange(0.30f, 0.55f));
	}
}

void AHabershamRubble::Fireball(const FVector& At)
{
	for (int32 K = 0; K < 14; ++K) { Puff(At + FMath::VRand() * 25.0, FMath::VRand() * FMath::FRandRange(100.0, 420.0), FMath::FRandRange(40.0, 95.0), 420.0, FMath::FRandRange(0.12f, 0.30f), 0.8f, FLinearColor(9.0f, 3.4f, 0.7f) * FMath::FRandRange(0.5f, 1.4f)); }
	for (int32 K = 0; K < 16; ++K) { Puff(At + FMath::VRand() * 50.0, FMath::VRand() * 130.0 + FVector(0, 0, 60), FMath::FRandRange(60.0, 120.0), 70.0, FMath::FRandRange(2.0f, 4.5f), FMath::FRandRange(0.30f, 0.50f), FLinearColor(0.075f, 0.068f, 0.060f)); }
}

void AHabershamRubble::Tick(float Dt)
{
	Super::Tick(Dt);
	if (!bLoaded) { return; }
	const FCollisionQueryParams Q(TEXT("Rubble"), false, this);
	bool bAny = false;
	for (int32 K = 0; K < MaxPieces; ++K)
	{
		FPiece& P = Pieces[K];
		if (P.Left <= 0.0f) { continue; }
		P.Left -= Dt;
		bAny = true;
		P.Speed.Z -= 981.0 * Dt;
		P.Speed *= FMath::Max(0.0, 1.0 - 0.5 * Dt);
		const FVector To = P.At + P.Speed * Dt;
		FQuat Lies = FQuat(P.Axis, P.Turn);
		FHitResult H;
		if (GetWorld()->LineTraceSingleByObjectType(H, P.At, To, FCollisionObjectQueryParams(ECC_WorldStatic), Q))
		{
			P.At = H.ImpactPoint + H.ImpactNormal * (P.Size.Z * 0.5 + 0.6);
			P.Speed = P.Speed.MirrorByVector(H.ImpactNormal) * 0.3;
			P.Spin *= 0.5;
			if (H.ImpactNormal.Z > 0.6 && P.Speed.Size() < 70.0)      // lies flat, or nearly
			{
				P.Left = 0.0f;
				Lies = FQuat::FindBetweenNormals(FVector::UpVector, (H.ImpactNormal + FMath::VRand() * 0.12).GetSafeNormal()) * FQuat(FVector::UpVector, P.Turn);
				P.At = H.ImpactPoint + H.ImpactNormal * (P.Size.Z * 0.5 + FMath::FRandRange(0.4, 3.0));
			}
		}
		else { P.At = To; P.Turn += Dt * P.Spin; }
		(P.bWedge ? Wedges : Boxes)->UpdateInstanceTransform(K, FTransform(Lies, P.At, P.Size / 100.0), true, false, true);
	}
	if (bAny) { Boxes->MarkRenderStateDirty(); Wedges->MarkRenderStateDirty(); }
	bAny = false;
	for (int32 K = 0; K < MaxPuffs; ++K)
	{
		FPuff& P = Clouds[K];
		if (P.Over <= 0.0f) { continue; }
		P.Age += Dt;
		bAny = true;
		const float A = P.Age / P.Over;
		if (A >= 1.0f) { P.Over = 0.0f; Puffs->UpdateInstanceTransform(K, Nowhere, true, false, true); continue; }
		P.At += P.Speed * Dt;
		P.Speed *= FMath::Max(0.0, 1.0 - 2.6 * Dt);
		P.Size += P.Grows * Dt * (1.0 - A);
		Puffs->UpdateInstanceTransform(K, FTransform(FQuat::Identity, P.At, FVector(P.Size / 100.0)), true, false, true);
		Puffs->SetCustomData(K, TArray<float>{ P.Color.R, P.Color.G, P.Color.B, P.Alpha * (1.0f - A) * FMath::Min(1.0f, P.Age / 0.05f) }, false);
	}
	if (bAny) { Puffs->MarkRenderStateDirty(); }
}
