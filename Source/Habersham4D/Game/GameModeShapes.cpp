// The test of the zombies' two corrective shapes (Pawns/ZombieShapes.h): the bending of the back and the spread of the legs, first
// on made-up joints, then on the models' rest pose and the pack animations where they are installed.
#include "Game/Habersham4DGameMode.h"
#include "Habersham4D.h"
#include "Pawns/ZombieShapes.h"
#include "Animation/AnimSequence.h"
#include "Animation/MorphTarget.h"
#include "Animation/Skeleton.h"
#include "Engine/SkeletalMesh.h"
#include "Materials/Material.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Misc/PackageName.h"

namespace
{
	/** The joints Seconds into an animation, without a character. */
	bool AnimJoints(const UAnimSequence* Seq, double Seconds, FZombieJoints& Out)
	{
		const FReferenceSkeleton& S = Seq->GetSkeleton()->GetReferenceSkeleton();
		return FZombieShapes::Joints([&](FName Bone, FVector& At)
		{
			FTransform All = FTransform::Identity;
			int32 I = S.FindBoneIndex(Bone);
			if (I == INDEX_NONE) { return false; }
			for (; I != INDEX_NONE; I = S.GetParentIndex(I))
			{
				FTransform T = S.GetRefBonePose()[I];
				Seq->GetBoneTransform(T, FSkeletonPoseBoneIndex(I), Seconds, false);
				All = All * T;
			}
			At = All.GetTranslation();
			return true;
		}, Out);
	}
}

void AHabersham4DGameMode::TestShapes()
{
	// Standing, as the mannequin does (cm; x left, y ahead, z up).
	FZombieJoints Still;
	Still.Pelvis = FVector(0, -2.3, 95.9);
	Still.Spine2 = FVector(0, -3.3, 106.2);
	Still.Spine4 = FVector(0, -3.7, 121.9);
	Still.Neck = FVector(0, 1.6, 152.8);
	Still.ThighL = FVector(10, -2.5, 93.5);
	Still.ThighR = FVector(-10, -2.5, 93.5);
	Still.CalfL = FVector(12.3, -2.6, 50.3);
	Still.CalfR = FVector(-12.3, -2.6, 50.3);
	const double Rest = Still.Bend();
	auto Arched = [&Still](double Back) { FZombieJoints J = Still; const double A = FMath::DegreesToRadians(Back); const FVector V = J.Neck - J.Spine4; J.Neck = J.Spine4 + FVector(V.X, V.Y * FMath::Cos(A) - V.Z * FMath::Sin(A), V.Y * FMath::Sin(A) + V.Z * FMath::Cos(A)); return J; };
	auto Apart = [&Still](double Each) { FZombieJoints J = Still; const double A = FMath::DegreesToRadians(Each); J.CalfL = J.ThighL + 43.0 * FVector(FMath::Sin(A), 0, -FMath::Cos(A)); J.CalfR = J.ThighR + 43.0 * FVector(-FMath::Sin(A), 0, -FMath::Cos(A)); return J; };
	const double Back = Arched(40).Bend() - Rest, Ahead = Arched(-40).Bend() - Rest;
	Check(Arched(40).Neck.Y < Still.Neck.Y && FMath::IsNearlyEqual(Back, 40.0, 0.1) && FMath::IsNearlyEqual(Ahead, -40.0, 0.1), FString::Printf(TEXT("the back bent backward 40 degrees is %.1f, forward %.1f"), Back, Ahead));
	Check(FZombieShapes::BellyFlat(0) == 0.0f && FZombieShapes::BellyFlat(Ahead) == 0.0f && FMath::IsNearlyEqual(FZombieShapes::BellyFlat(22.5), 0.5f, 0.001f) && FMath::IsNearlyEqual(FZombieShapes::BellyFlat(90), 0.65f, 0.001f), TEXT("the belly is drawn in only when it arches backward"));
	FZombieJoints Stride = Still;
	Stride.CalfL = Stride.ThighL + FVector(0, 30, -30);
	Stride.CalfR = Stride.ThighR + FVector(0, -30, -30);
	Check(FMath::IsNearlyEqual(Apart(30).Spread(), 60.0, 0.1) && FMath::IsNearlyZero(Stride.Spread(), 0.1), FString::Printf(TEXT("legs 30 degrees out each are %.1f apart, a long stride %.1f"), Apart(30).Spread(), Stride.Spread()));
	Check(FZombieShapes::CrotchLift(Still.Spread(), Still.Lunge()) == 0.0f && FMath::IsNearlyEqual(FZombieShapes::CrotchLift(47, 0), 0.5f, 0.001f) && FZombieShapes::CrotchLift(90, 0) == 1.0f, TEXT("the crotch is raised only with the legs apart"));
	// One leg ahead: 30 degrees out each, and swung 30 degrees forward and back.
	auto Lunged = [&Apart](double Out, double Swing)
	{
		FZombieJoints J = Apart(Out);
		const double C = FMath::Cos(FMath::DegreesToRadians(Swing)), S = FMath::Sin(FMath::DegreesToRadians(Swing));
		const FVector A = J.CalfL - J.ThighL, B = J.CalfR - J.ThighR;
		J.CalfL = J.ThighL + FVector(A.X, -A.Z * S, A.Z * C);
		J.CalfR = J.ThighR + FVector(B.X, B.Z * S, B.Z * C);
		return J;
	};
	const FZombieJoints Wide = Lunged(30, 30);
	const double Even = Apart(30).Lunge(), OneAhead = Wide.Lunge();
	// Twice the forward part of a leg: cos 30 (what is left after going out) times sin 30, seen square to the spine, which leans back 5.5 degrees.
	Check(FMath::IsNearlyZero(Even, 0.01) && FMath::IsNearlyEqual(OneAhead, 0.862, 0.01) && FMath::IsNearlyEqual(Wide.Spread(), 60.0, 0.1), FString::Printf(TEXT("legs level are %.2f ahead of each other, in a lunge %.2f"), Even, OneAhead));
	Check(FMath::IsNearlyEqual(FZombieShapes::CrotchLift(60, 0), 0.76f, 0.001f) && FMath::IsNearlyEqual(FZombieShapes::CrotchLift(90, 0.5), 0.315f, 0.001f) && FZombieShapes::CrotchLift(90, 0.9) == 0.0f
		&& FZombieShapes::CrotchLift(Wide.Spread(), OneAhead) < 0.05f, TEXT("in a lunge the crotch is left alone"));
	// Lying down or turned round it is the same.
	const FQuat Turn = FQuat(FVector(0.36, 0.48, 0.8), 2.1);
	FZombieJoints Lying, LyingLunge;
	auto Turned = [&Turn](const FZombieJoints& A, FZombieJoints& Out) { FZombieShapes::Joints([&, N = 0](FName, FVector& At) mutable { const FVector P[] = { A.Pelvis, A.Spine2, A.Spine4, A.Neck, A.ThighL, A.ThighR, A.CalfL, A.CalfR }; At = Turn.RotateVector(P[N++]) + FVector(50, -20, 7); return true; }, Out); };
	Turned(Arched(40), Lying);
	Turned(Wide, LyingLunge);
	Check(FMath::IsNearlyEqual(Lying.Bend() - Rest, Back, 0.1) && FMath::IsNearlyEqual(Lying.Spread(), Still.Spread(), 0.1) && FMath::IsNearlyEqual(LyingLunge.Lunge(), OneAhead, 0.01), TEXT("it does not matter which way it lies"));

	auto There = [](const FString& Path) { return FPackageName::DoesPackageExist(Path); };
	const FString Pack = TEXT("/Game/ZombieAnimationPack/Animations/Mannequin_UE5/");
	for (int32 K = 0; K < 6; ++K)
	{
		const FString Path = ZombieModel(K);
		const USkeletalMesh* M = There(Path) ? LoadObject<USkeletalMesh>(nullptr, *Path) : nullptr;
		FZombieJoints J;
		if (!M) { UE_LOG(LogHabersham, Display, TEXT("  no model at %s"), *Path); continue; }
		const bool bBones = FZombieShapes::RestJoints(M, J), bShapes = M->FindMorphTarget(TEXT("BellyFlat")) && M->FindMorphTarget(TEXT("CrotchLift"));
		Check(bBones && FMath::Abs(J.Bend() - Rest) < 5.0 && FZombieShapes::CrotchLift(J.Spread(), J.Lunge()) == 0.0f, FString::Printf(TEXT("%s at rest: back %.1f, legs %.1f apart, %s"), *M->GetName(), J.Bend(), J.Spread(), bShapes ? TEXT("has both shapes") : TEXT("has no shapes")));
		if (!bShapes) { continue; }
		// Near enough to be seen (detail levels 0 and 1) the shapes are there, on 8 bones a vertex, and the materials can draw them.
		bool bNear = true;
		for (const TCHAR* Shape : { TEXT("BellyFlat"), TEXT("CrotchLift") })
		{
			const UMorphTarget* Morph = M->FindMorphTarget(Shape);
			bNear = bNear && Morph->HasDataForLOD(0) && Morph->HasDataForLOD(1);
		}
		FString Bones;
		if (const FSkeletalMeshRenderData* R = M->GetResourceForRendering())
		{
			for (const FSkeletalMeshLODRenderData& L : R->LODRenderData) { Bones += FString::Printf(TEXT(" %u"), L.GetVertexBufferMaxBoneInfluences()); }
		}
		bool bDraws = true;
		for (const FSkeletalMaterial& S : M->GetMaterials())
		{
			const UMaterial* Base = S.MaterialInterface ? S.MaterialInterface->GetBaseMaterial() : nullptr;
			bDraws = bDraws && Base && Base->GetUsageByFlag(MATUSAGE_MorphTargets);
		}
		Check(bNear && bDraws, FString::Printf(TEXT("%s: shapes near by %s, materials %s, most bones a vertex per level%s"), *M->GetName(), bNear ? TEXT("yes") : TEXT("NO"), bDraws ? TEXT("draw them") : TEXT("DO NOT draw them"), *Bones));
	}
	double AtBite = 0.0;
	for (const TCHAR* N : { TEXT("anim_Attack_A"), TEXT("anim_Attack_B"), TEXT("anim_Attack_C"), TEXT("anim_Attack_D"), TEXT("anim_Walk_A"), TEXT("anim_Run_A"), TEXT("anim_Belly_Crawling_A"), TEXT("anim_Belly_Crawling_B") })
	{
		const UAnimSequence* Seq = There(Pack + N) ? LoadObject<UAnimSequence>(nullptr, *(Pack + N)) : nullptr;
		FZombieJoints J;
		if (!Seq || !AnimJoints(Seq, 0.0, J)) { continue; }
		double Least = 1000.0, Most = -1000.0, Widest = 0.0, WidestAt = 0.0;
		for (double At = 0.0; At < Seq->GetPlayLength(); At += 0.05)
		{
			AnimJoints(Seq, At, J);
			Least = FMath::Min(Least, J.Bend() - Rest);
			Most = FMath::Max(Most, J.Bend() - Rest);
			if (J.Spread() > Widest) { Widest = J.Spread(); WidestAt = At; }
		}
		UE_LOG(LogHabersham, Display, TEXT("  %s: back %.0f to %.0f, legs up to %.0f apart (at %.2f s)"), N, Least, Most, Widest, WidestAt);
		if (FCString::Strcmp(N, TEXT("anim_Attack_D")) == 0)
		{
			AnimJoints(Seq, 0.5, J);
			Check(J.Spread() > 70.0 && J.Lunge() > 0.5 && FZombieShapes::CrotchLift(J.Spread(), J.Lunge()) < 0.25f, FString::Printf(TEXT("its widest lunge: legs %.1f apart, one %.2f ahead, crotch raised %.2f"), J.Spread(), J.Lunge(), FZombieShapes::CrotchLift(J.Spread(), J.Lunge())));
		}
		if (FCString::Strcmp(N, TEXT("anim_Attack_C")) == 0)
		{
			AnimJoints(Seq, 1.85, J);
			AtBite = J.Bend() - Rest;
			Check(FZombieShapes::BellyFlat(AtBite) > 0.3f, FString::Printf(TEXT("biting from the ground its back is arched backward: %.1f, belly %.2f"), AtBite, FZombieShapes::BellyFlat(AtBite)));
		}
	}
	EndTest(TestFailures == 0);
}
