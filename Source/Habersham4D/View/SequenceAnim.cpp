#include "View/SequenceAnim.h"
#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimNodeBase.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimationPoseData.h"
#include "AnimationRuntime.h"

namespace
{
	/** What the animation thread reads: a copy, taken on the game thread. */
	struct FSequenceProxy : public FAnimInstanceProxy
	{
		FSequenceProxy(UAnimInstance* I) : FAnimInstanceProxy(I) {}

		virtual void PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds) override
		{
			FAnimInstanceProxy::PreUpdate(InAnimInstance, DeltaSeconds);
			const UHabershamSequenceAnim* A = CastChecked<UHabershamSequenceAnim>(InAnimInstance);
			Now = A->Now;
			Before = A->FadeLeft > 0.0f ? A->Before : nullptr;
			At = A->At;
			BeforeAt = A->BeforeAt;
			bLoop = A->bLoop;
			bBeforeLoop = A->bBeforeLoop;
			bHoldRoot = A->bHoldRoot;
			if (Bends != A->Bends) { Bends = A->Bends; bFound = false; }
			BendWeight = A->BendWeight;
			Clock = A->Clock;
			Weight = A->Fade > 0.0f ? FMath::SmoothStep(0.0f, 1.0f, 1.0f - A->FadeLeft / A->Fade) : 1.0f;
		}

		virtual bool Evaluate(FPoseContext& Output) override
		{
			if (!Now) { Output.ResetToRefPose(); return true; }
			FAnimationPoseData Out(Output);
			Now->GetAnimationPose(Out, FAnimExtractContext((double)At, false, FDeltaTimeRecord(), bLoop));
			if (Before && Weight < 1.0f)
			{
				FPoseContext Old(Output), Mixed(Output);
				FAnimationPoseData OldData(Old), MixedData(Mixed);
				Before->GetAnimationPose(OldData, FAnimExtractContext((double)BeforeAt, false, FDeltaTimeRecord(), bBeforeLoop));
				FAnimationRuntime::BlendTwoPosesTogether(Out, OldData, Weight, MixedData);
				Output = Mixed;
			}
			if (bHoldRoot && Output.Pose.GetNumBones() > 0)
			{
				FTransform& Root = Output.Pose[FCompactPoseBoneIndex(0)];
				Root.SetTranslation(FVector(0.0, 0.0, Root.GetTranslation().Z));
			}
			if (Bends.IsValid()) { Bend(Output.Pose); }
			return true;
		}

		void Bend(FCompactPose& Pose)
		{
			const FBoneContainer& Bones = Pose.GetBoneContainer();
			if (!bFound)
			{
				bFound = true;
				Found.Reset();
				for (const FBoneBend& B : *Bends) { Found.Emplace(Bones.GetPoseBoneIndexForBoneName(B.Bone), B.Child.IsNone() ? INDEX_NONE : Bones.GetPoseBoneIndexForBoneName(B.Child)); }
			}
			auto At3 = [&](int32 I) { return I == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(I)); };
			const float Fit = UHabershamSequenceAnim::FitAt(Clock);
			for (int32 K = 0; K < Bends->Num(); ++K)
			{
				const FBoneBend& B = (*Bends)[K];
				const float W = B.Weight * (B.bAlways ? 1.0f : BendWeight);
				const FCompactPoseBoneIndex I = At3(Found[K].Key), Child = At3(Found[K].Value);
				if (W < 0.01f || !I.IsValid() || (!B.Child.IsNone() && !Child.IsValid())) { continue; }
				FQuat Above = FQuat::Identity;
				for (FCompactPoseBoneIndex P = Bones.GetParentBoneIndex(I); P.IsValid(); P = Bones.GetParentBoneIndex(P)) { Above = Pose[P].GetRotation() * Above; }
				const FQuat Was = Above * Pose[I].GetRotation();
				double S = FMath::Sin(UE_DOUBLE_TWO_PI * (Clock / FMath::Max(B.Every, 0.05f) + B.Phase));
				if (B.bJerk)
				{
					// A new place every eleventh of a second or so, hardly any between the fits.
					const uint32 Step = (uint32)FMath::FloorToInt64(Clock * 11.0 + B.Phase * 97.0);
					S = ((double)(HashCombineFast(GetTypeHash(Step), GetTypeHash(K)) % 2001) / 1000.0 - 1.0) * (0.06 + 0.94 * Fit);
				}
				const FVector V = B.Turn + B.Swing * S;
				FQuat Q;
				if (B.Child.IsNone()) { Q = FQuat(FVector::XAxisVector, FMath::DegreesToRadians(V.X * W)) * FQuat(FVector::YAxisVector, FMath::DegreesToRadians(V.Y * W)) * FQuat(FVector::ZAxisVector, FMath::DegreesToRadians(V.Z * W)); }
				else { Q = FQuat::Slerp(FQuat::Identity, FQuat::FindBetweenVectors(Was.RotateVector(Pose[Child].GetTranslation()), V), FMath::Min(W, 1.0f)); }
				Pose[I].SetRotation((Above.Inverse() * Q * Was).GetNormalized());
			}
		}

		TSharedPtr<const TArray<FBoneBend>, ESPMode::ThreadSafe> Bends;
		TArray<TPair<int32, int32>> Found;
		bool bFound = false;
		float BendWeight = 0.0f;
		double Clock = 0.0;

		const UAnimSequence* Now = nullptr;
		const UAnimSequence* Before = nullptr;
		float At = 0.0f, BeforeAt = 0.0f, Weight = 1.0f;
		bool bLoop = true, bBeforeLoop = true, bHoldRoot = false;
	};

	void Advance(const UAnimSequence* Seq, float& At, float By, bool bLoop)
	{
		if (!Seq) { return; }
		const float L = FMath::Max(Seq->GetPlayLength(), 0.01f);
		At = bLoop ? FMath::Fmod(At + By, L) : FMath::Min(At + By, L);
		if (At < 0.0f) { At += L; }
	}
}

float UHabershamSequenceAnim::FitAt(double Time)
{
	const double In = FMath::Fmod(Time, 2.6);
	return In < 0.6 ? 1.0f : In < 0.75 ? (float)((0.75 - In) / 0.15) : 0.0f;
}

FAnimInstanceProxy* UHabershamSequenceAnim::CreateAnimInstanceProxy()
{
	return new FSequenceProxy(this);
}

bool UHabershamSequenceAnim::IsDone() const
{
	return !Now || (!bLoop && At >= Now->GetPlayLength() - 0.001f);
}

void UHabershamSequenceAnim::Play(UAnimSequence* Seq, bool bInLoop, float InRate, float Blend, bool bRestart)
{
	const float OldRate = Rate;
	Rate = InRate;
	if (Seq == Now && !bRestart && !IsDone()) { return; }
	Before = Now;
	BeforeAt = At;
	BeforeRate = OldRate;
	bBeforeLoop = bLoop;
	Now = Seq;
	At = 0.0f;
	bLoop = bInLoop;
	Fade = FadeLeft = Before ? Blend : 0.0f;
}

void UHabershamSequenceAnim::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);
	Advance(Now, At, DeltaSeconds * Rate, bLoop);
	Advance(Before, BeforeAt, DeltaSeconds * BeforeRate, bBeforeLoop);
	FadeLeft = FMath::Max(0.0f, FadeLeft - DeltaSeconds);
	BendWeight = FMath::FInterpTo(BendWeight, BendTo, DeltaSeconds, 7.0f);
	if (!bClockHeld) { Clock += DeltaSeconds; }
}
