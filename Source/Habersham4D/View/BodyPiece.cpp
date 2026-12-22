#include "View/BodyPiece.h"
#include "View/HitMarks.h"
#include "View/SequenceAnim.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"

AHabershamPiece::AHabershamPiece()
{
	PrimaryActorTick.bCanEverTick = true;
	Hull = CreateDefaultSubobject<UCapsuleComponent>(TEXT("Hull"));
	SetRootComponent(Hull);
	Hull->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Hull->SetCollisionObjectType(ECC_PhysicsBody);
	Hull->SetCollisionResponseToAllChannels(ECR_Ignore);
	Hull->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
	Body = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Body"));
	Body->SetupAttachment(Hull);
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->SetAnimationMode(EAnimationMode::AnimationBlueprint);
	Body->AnimClass = UHabershamSequenceAnim::StaticClass();
	Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	Body->bUseBoundsFromLeaderPoseComponent = false;
}

UStaticMeshComponent* AHabershamPiece::Stump(USceneComponent* To, FName Bone, const FVector& At, const FVector& Along, double Size)
{
	UStaticMesh* M = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Habersham4D/Meshes/SM_Stump.SM_Stump"));
	if (!M || !To) { return nullptr; }
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(To->GetOwner());
	C->SetupAttachment(To, Bone);
	C->SetStaticMesh(M);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetRelativeTransform(FTransform(FRotationMatrix::MakeFromX(Along).ToQuat() * FQuat(FVector::XAxisVector, FMath::FRandRange(0.0, 6.0)), At, FVector(Size)));
	C->RegisterComponent();
	return C;
}

void AHabershamPiece::Make(USkeletalMesh* Mesh, FName Bone, const FTransform& At, const FVector& Speed, const FVector& Spin, double StumpSize, AHabershamHitMarks* InMarks)
{
	Marks = InMarks;
	// How long it is: to its farthest bone.
	const FReferenceSkeleton& R = Mesh->GetRefSkeleton();
	const int32 Root = R.FindBoneIndex(Bone);
	FVector End(12.0, 0.0, 0.0);
	for (int32 K = Root + 1; K < R.GetRawBoneNum(); ++K)
	{
		FTransform X = FTransform::Identity;
		int32 B = K;
		for (; B != INDEX_NONE && B != Root; B = R.GetParentIndex(B)) { X = X * R.GetRefBonePose()[B]; }
		if (B == Root && X.GetLocation().SizeSquared() > End.SizeSquared()) { End = X.GetLocation(); }
	}
	const bool bHead = Bone == TEXT("head");
	if (bHead) { End = End.GetSafeNormal() * 17.0; }
	const double Half = End.Size() * 0.5, Thick = bHead ? 8.5 : 5.0;
	Hull->SetCapsuleSize(Thick, FMath::Max(Half, Thick));
	const FQuat Up = FQuat::FindBetweenVectors(FVector::ZAxisVector, End);
	const FTransform InBone(Up, End * 0.5);
	SetActorTransform(InBone * FTransform(At.GetRotation(), At.GetLocation()), false, nullptr, ETeleportType::TeleportPhysics);
	Body->SetRelativeTransform(FTransform::Identity.GetRelativeTransform(InBone));
	Body->SetSkeletalMeshAsset(Mesh);
	Body->SetBoundsScale(1.5f);
	Body->InitAnim(true);
	if (UHabershamSequenceAnim* A = Cast<UHabershamSequenceAnim>(Body->GetAnimInstance())) { A->Only = Bone; }
	Stump(Body, NAME_None, End.GetSafeNormal() * 1.5, -End, StumpSize);
	Hull->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
	Hull->BodyInstance.bUseCCD = true;
	Hull->BodyInstance.AngularDamping = 1.2f;
	Hull->BodyInstance.LinearDamping = 0.1f;
	Hull->SetSimulatePhysics(true);
	Hull->SetPhysicsLinearVelocity(Speed);
	Hull->SetPhysicsAngularVelocityInDegrees(Spin);
}

void AHabershamPiece::Tick(float Dt)
{
	Super::Tick(Dt);
	Old += Dt;
	if (bLies) { return; }
	const double Speed = Hull->GetPhysicsLinearVelocity().Size();
	Bleeds -= Dt;
	if (Marks && Bleeds <= 0.0f && Old < 1.6f && Speed > 60.0) { Bleeds = 0.05f; Marks->Drip(Body->GetComponentLocation(), Hull->GetPhysicsLinearVelocity() * 0.4, 2); }
	if (Old > 5.0f || (Old > 1.2f && Speed < 4.0))
	{
		bLies = true;
		Hull->SetSimulatePhysics(false);
		Hull->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Body->bPauseAnims = true;
		Body->bNoSkeletonUpdate = true;
		if (Marks) { Marks->Pool(Body->GetComponentLocation(), FMath::FRandRange(22.0, 38.0)); }
		SetActorTickEnabled(false);
	}
}
