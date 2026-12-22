#include "View/Ragdoll.h"
#include "Animation/Skeleton.h"
#include "Engine/SkeletalMesh.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/PhysicsConstraintTemplate.h"
#include "PhysicsEngine/SkeletalBodySetup.h"
#include "ReferenceSkeleton.h"
#include "UObject/StrongObjectPtr.h"

namespace
{
	struct FPart { FName Bone, To; double Thick, Beyond; float Kilos; };      // from the bone to To and this much farther
	const TArray<FPart>& PartList()
	{
		static const TArray<FPart> P = {
			{ TEXT("pelvis"), NAME_None, 10.0, 0.0, 14.0f }, { TEXT("spine_03"), TEXT("neck_01"), 12.5, -4.0, 22.0f }, { TEXT("head"), NAME_None, 8.5, 0.0, 5.0f },
			{ TEXT("upperarm_l"), TEXT("lowerarm_l"), 4.6, 0.0, 2.6f }, { TEXT("lowerarm_l"), TEXT("hand_l"), 4.0, 9.0, 2.2f }, { TEXT("upperarm_r"), TEXT("lowerarm_r"), 4.6, 0.0, 2.6f }, { TEXT("lowerarm_r"), TEXT("hand_r"), 4.0, 9.0, 2.2f },
			{ TEXT("thigh_l"), TEXT("calf_l"), 7.0, 0.0, 8.0f }, { TEXT("calf_l"), TEXT("foot_l"), 5.2, -3.0, 4.0f }, { TEXT("foot_l"), TEXT("ball_l"), 4.0, 2.0, 1.4f },
			{ TEXT("thigh_r"), TEXT("calf_r"), 7.0, 0.0, 8.0f }, { TEXT("calf_r"), TEXT("foot_r"), 5.2, -3.0, 4.0f }, { TEXT("foot_r"), TEXT("ball_r"), 4.0, 2.0, 1.4f } };
		return P;
	}

	/** Child to parent. Flex: how far the joint's middle is bent from how the model stands; Swing: either side of that. */
	struct FJoint { FName Child, Parent; double Flex, Swing, Side, Twist; bool bBack; };
	const FJoint Joints[] = {
		{ TEXT("spine_03"), TEXT("pelvis"), 12, 30, 22, 22, false }, { TEXT("head"), TEXT("spine_03"), 0, 42, 35, 40, false },
		{ TEXT("upperarm_l"), TEXT("spine_03"), 25, 75, 65, 40, false }, { TEXT("lowerarm_l"), TEXT("upperarm_l"), 58, 60, 4, 25, false },
		{ TEXT("upperarm_r"), TEXT("spine_03"), 25, 75, 65, 40, false }, { TEXT("lowerarm_r"), TEXT("upperarm_r"), 58, 60, 4, 25, false },
		{ TEXT("thigh_l"), TEXT("pelvis"), 38, 58, 26, 16, false }, { TEXT("calf_l"), TEXT("thigh_l"), 62, 63, 3, 5, true }, { TEXT("foot_l"), TEXT("calf_l"), -8, 24, 10, 8, false },
		{ TEXT("thigh_r"), TEXT("pelvis"), 38, 58, 26, 16, false }, { TEXT("calf_r"), TEXT("thigh_r"), 62, 63, 3, 5, true }, { TEXT("foot_r"), TEXT("calf_r"), -8, 24, 10, 8, false } };

	FTransform Standing(const FReferenceSkeleton& R, int32 Bone)
	{
		FTransform X = FTransform::Identity;
		for (int32 B = Bone; B != INDEX_NONE; B = R.GetParentIndex(B)) { X = X * R.GetRefBonePose()[B]; }
		return X;
	}
}

TConstArrayView<FName> HabershamRagdoll::Bones()
{
	static const TArray<FName> N = []() { TArray<FName> O; for (const FPart& P : PartList()) { O.Add(P.Bone); } return O; }();
	return N;
}

UPhysicsAsset* HabershamRagdoll::For(USkeletalMesh* Mesh)
{
	static TMap<TWeakObjectPtr<USkeletalMesh>, TStrongObjectPtr<UPhysicsAsset>> Made;
	if (!Mesh) { return nullptr; }
	if (const TStrongObjectPtr<UPhysicsAsset>* Had = Made.Find(Mesh)) { return Had->Get(); }
	const FReferenceSkeleton& R = Mesh->GetRefSkeleton();
	auto At = [&](FName Bone) { return Standing(R, R.FindBoneIndex(Bone)); };
	for (const FPart& P : PartList()) { if (R.FindBoneIndex(P.Bone) == INDEX_NONE || (!P.To.IsNone() && R.FindBoneIndex(P.To) == INDEX_NONE)) { return nullptr; } }

	UPhysicsAsset* A = NewObject<UPhysicsAsset>(GetTransientPackage());
	for (const FPart& P : PartList())
	{
		const FTransform X = At(P.Bone);
		FVector From = X.GetLocation(), To = From;
		if (P.Bone == TEXT("pelvis")) { From = At(TEXT("thigh_l")).GetLocation() + FVector(0, 0, 4); To = At(TEXT("thigh_r")).GetLocation() + FVector(0, 0, 4); }
		else if (P.Bone == TEXT("head")) { From += FVector(0, 2, 3); To = From + FVector(0, 1.5, 9); }
		else { To = At(P.To).GetLocation(); To += (To - From).GetSafeNormal() * P.Beyond; }
		USkeletalBodySetup* B = NewObject<USkeletalBodySetup>(A);
		B->BoneName = P.Bone;
		B->CollisionTraceFlag = CTF_UseSimpleAsComplex;
		B->PhysicsType = PhysType_Default;
		B->bConsiderForBounds = true;
		FKSphylElem E(P.Thick, FMath::Max(0.0, FVector::Dist(From, To) - 2.0 * (P.Bone == TEXT("pelvis") || P.Bone == TEXT("head") ? 0.0 : P.Thick * 0.7)));
		E.Center = X.InverseTransformPosition((From + To) * 0.5);
		E.Rotation = FQuat::FindBetweenVectors(FVector::ZAxisVector, X.InverseTransformVectorNoScale(To - From)).Rotator();
		B->AggGeom.SphylElems.Add(E);
		B->DefaultInstance.SetMassOverride(P.Kilos);
		B->DefaultInstance.LinearDamping = 0.05f;
		B->DefaultInstance.AngularDamping = 0.6f;
		B->DefaultInstance.bUseCCD = true;
		B->DefaultInstance.SetMaxDepenetrationVelocity(150.0f);
		B->CreatePhysicsMeshes();
		A->SkeletalBodySetups.Add(B);
	}
	A->UpdateBodySetupIndexMap();
	A->UpdateBoundsBodiesArray();
	for (const FJoint& J : Joints)
	{
		const FTransform C = At(J.Child), P = At(J.Parent);
		const FPart* Part = PartList().FindByPredicate([&](const FPart& O) { return O.Bone == J.Child; });
		const FVector Along = J.Child == TEXT("head") ? FVector(0, 0, 1) : (At(Part->To).GetLocation() - C.GetLocation()).GetSafeNormal();
		// It bends about this: ahead of the body, or behind it for the knees. The model faces +y.
		const FVector Toward = FVector(0, J.bBack ? -1 : 1, 0);
		const FVector Hinge = FVector::CrossProduct(Along, Toward).GetSafeNormal();
		const FQuat F(FRotationMatrix::MakeFromXZ(Along, Hinge).ToQuat());
		const FQuat Mid = FQuat(Hinge, FMath::DegreesToRadians(J.Flex)) * F;
		UPhysicsConstraintTemplate* T = NewObject<UPhysicsConstraintTemplate>(A);
		FConstraintInstance& K = T->DefaultInstance;
		K.JointName = J.Child;
		K.ConstraintBone1 = J.Child;
		K.ConstraintBone2 = J.Parent;
		K.SetRefFrame(EConstraintFrame::Frame1, FTransform(F, C.GetLocation()).GetRelativeTransform(C));
		K.SetRefFrame(EConstraintFrame::Frame2, FTransform(Mid, C.GetLocation()).GetRelativeTransform(P));
		K.SetLinearXLimit(LCM_Locked, 0.0f);
		K.SetLinearYLimit(LCM_Locked, 0.0f);
		K.SetLinearZLimit(LCM_Locked, 0.0f);
		K.SetAngularSwing1Limit(ACM_Limited, J.Swing);
		K.SetAngularSwing2Limit(ACM_Limited, J.Side);
		K.SetAngularTwistLimit(ACM_Limited, J.Twist);
		K.ProfileInstance.ConeLimit.bSoftConstraint = false;
		K.ProfileInstance.TwistLimit.bSoftConstraint = false;
		K.ProfileInstance.bEnableProjection = true;
		K.ProfileInstance.bDisableCollision = true;
		// Dead, but not made of string: the joints turn a little stiffly.
		K.SetAngularDriveMode(EAngularDriveMode::SLERP);
		K.SetAngularVelocityDriveSLERP(true);
		K.SetAngularDriveParams(0.0f, 6.0f, 0.0f);
#if WITH_EDITOR
		T->SetDefaultProfile(K);
#endif
		A->ConstraintSetup.Add(T);
	}
	// Only against the site: the limbs of one body do not push each other about.
	for (int32 I = 0; I < A->SkeletalBodySetups.Num(); ++I) { for (int32 K = I + 1; K < A->SkeletalBodySetups.Num(); ++K) { A->DisableCollision(I, K); } }
	Made.Add(Mesh, TStrongObjectPtr<UPhysicsAsset>(A));
	return A;
}
