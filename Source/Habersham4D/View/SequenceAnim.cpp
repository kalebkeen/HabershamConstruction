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
			return true;
		}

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
}
