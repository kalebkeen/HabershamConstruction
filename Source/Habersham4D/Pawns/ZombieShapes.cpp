#include "Pawns/ZombieShapes.h"
#include "Animation/MorphTarget.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "ReferenceSkeleton.h"
#include "UObject/ObjectKey.h"

namespace
{
	const FName BellyName(TEXT("BellyFlat")), CrotchName(TEXT("CrotchLift"));

	struct FRest { bool bUsable = false; double Bend = 0.0; };

	/** Worked out once for each model. */
	const FRest& RestOf(const USkeletalMesh* Model)
	{
		static TMap<TObjectKey<USkeletalMesh>, FRest> Known;
		if (const FRest* R = Known.Find(Model)) { return *R; }
		FRest R;
		FZombieJoints J;
		R.bUsable = Model->FindMorphTarget(BellyName) != nullptr && FZombieShapes::RestJoints(Model, J);
		if (R.bUsable) { R.Bend = J.Bend(); }
		return Known.Add(Model, R);
	}
}

double FZombieJoints::Bend() const
{
	const FVector L = (ThighL - ThighR).GetSafeNormal(), U = Spine2 - Pelvis, V = Neck - Spine4;
	return FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(FVector::CrossProduct(U, V), L), FVector::DotProduct(U, V)));
}

double FZombieJoints::Spread() const
{
	const FVector L = (ThighL - ThighR).GetSafeNormal();
	auto Out = [&L](const FVector& Thigh, const FVector& Calf) { return FMath::Asin(FMath::Clamp(FVector::DotProduct((Calf - Thigh).GetSafeNormal(), L), -1.0, 1.0)); };
	return FMath::RadiansToDegrees(Out(ThighL, CalfL) - Out(ThighR, CalfR));
}

bool FZombieShapes::Joints(TFunctionRef<bool(FName, FVector&)> At, FZombieJoints& Out)
{
	static const FName Pelvis(TEXT("pelvis")), Spine2(TEXT("spine_02")), Spine4(TEXT("spine_04")), Neck(TEXT("neck_01"));
	static const FName ThighL(TEXT("thigh_l")), ThighR(TEXT("thigh_r")), CalfL(TEXT("calf_l")), CalfR(TEXT("calf_r"));
	return At(Pelvis, Out.Pelvis) && At(Spine2, Out.Spine2) && At(Spine4, Out.Spine4) && At(Neck, Out.Neck)
		&& At(ThighL, Out.ThighL) && At(ThighR, Out.ThighR) && At(CalfL, Out.CalfL) && At(CalfR, Out.CalfR);
}

bool FZombieShapes::RestJoints(const USkeletalMesh* Model, FZombieJoints& Out)
{
	if (!Model) { return false; }
	const FReferenceSkeleton& S = Model->GetRefSkeleton();
	return Joints([&S](FName Bone, FVector& At)
	{
		int32 I = S.FindBoneIndex(Bone);
		if (I == INDEX_NONE) { return false; }
		FTransform T = S.GetRefBonePose()[I];
		while ((I = S.GetParentIndex(I)) != INDEX_NONE) { T = T * S.GetRefBonePose()[I]; }
		At = T.GetTranslation();
		return true;
	}, Out);
}

void FZombieShapes::Update(USkeletalMeshComponent* Mesh)
{
	const USkeletalMesh* Model = Mesh ? Mesh->GetSkeletalMeshAsset() : nullptr;
	if (!Model) { return; }
	if (Of.Get() != Model) { Of = Model; Belly = Crotch = -1.0f; }
	const FRest& Rest = RestOf(Model);
	if (!Rest.bUsable || !Mesh->WasRecentlyRendered()) { return; }
	FZombieJoints J;
	if (!Joints([Mesh](FName Bone, FVector& At) { At = Mesh->GetSocketTransform(Bone, RTS_Component).GetTranslation(); return true; }, J)) { return; }
	auto Set = [Mesh](FName Shape, float To, float& Last)
	{
		if (Last >= 0.0f && FMath::Abs(To - Last) <= 0.01f) { return; }
		Mesh->SetMorphTarget(Shape, To);
		Last = To;
	};
	Set(BellyName, BellyFlat(J.Bend() - Rest.Bend), Belly);
	Set(CrotchName, CrotchLift(J.Spread()), Crotch);
}
