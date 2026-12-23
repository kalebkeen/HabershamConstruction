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
			if (Folds != A->Folds) { Folds = A->Folds; bFoldsFound = false; }
			FoldWeight = A->FoldWeight;
			HipsAt = A->HipsAt;
			HipsWeight = A->HipsWeight;
			Arms[0] = A->Arms[0];
			Arms[1] = A->Arms[1];
			Only = A->Only;
			bFists = A->bFists;
			Clock = A->Clock;
			Weight = A->Fade > 0.0f ? FMath::SmoothStep(0.0f, 1.0f, 1.0f - A->FadeLeft / A->Fade) : 1.0f;
		}

		virtual bool Evaluate(FPoseContext& Output) override
		{
			if (!Only.IsNone()) { Output.ResetToRefPose(); Alone(Output.Pose); return true; }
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
			if (Bends.IsValid()) { Bend(Output.Pose, Bends, Found, bFound, BendWeight); }
			if (Folds.IsValid() && FoldWeight > 0.0f) { Bend(Output.Pose, Folds, FoldsFound, bFoldsFound, FoldWeight); }
			if (HipsWeight > 0.0f) { Lower(Output.Pose); }
			for (int32 K = 0; K < 2; ++K) { if (Arms[K].Weight > 0.0f) { Reach(Output.Pose, K); } }
			if (bFists) { Fists(Output.Pose); }
			return true;
		}

		static FCompactPoseBoneIndex Index(const FCompactPose& Pose, FName Bone)
		{
			const int32 I = Pose.GetBoneContainer().GetPoseBoneIndexForBoneName(Bone);
			return I == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : Pose.GetBoneContainer().MakeCompactPoseIndex(FMeshPoseBoneIndex(I));
		}

		/** Where a bone is in the space of the mesh. */
		static FTransform Whole(const FCompactPose& Pose, FCompactPoseBoneIndex I)
		{
			FTransform X = FTransform::Identity;
			for (; I.IsValid(); I = Pose.GetBoneContainer().GetParentBoneIndex(I)) { X = X * Pose[I]; }
			return X;
		}

		/** Everything shrunk to a point but one bone and its children. */
		void Alone(FCompactPose& Pose)
		{
			const FCompactPoseBoneIndex I = Index(Pose, Only);
			if (!I.IsValid() || I.GetInt() == 0) { return; }
			Pose[FCompactPoseBoneIndex(0)] = FTransform(FQuat::Identity, FVector::ZeroVector, FVector(0.001));
			Pose[I] = FTransform::Identity.GetRelativeTransform(Whole(Pose, Pose.GetBoneContainer().GetParentBoneIndex(I)));
		}

		/** Every finger bent as the right hand's middle finger is, and the left thumb as the right: both hands round a handle. The two sides' bones are mirrored, so the same turn fits. */
		void Fists(FCompactPose& Pose)
		{
			static const TCHAR* Fingers[] = { TEXT("index"), TEXT("middle"), TEXT("ring"), TEXT("pinky") };
			auto Copy = [&](const FString& From, const FString& To)
			{
				const FCompactPoseBoneIndex A = Index(Pose, *From), B = Index(Pose, *To);
				if (A.IsValid() && B.IsValid()) { Pose[B].SetRotation(Pose[A].GetRotation()); }
			};
			for (int32 K = 1; K <= 3; ++K)
			{
				Copy(FString::Printf(TEXT("middle_0%d_r"), K), FString::Printf(TEXT("index_0%d_r"), K));
				for (const TCHAR* F : Fingers) { Copy(FString::Printf(TEXT("%s_0%d_r"), F, K), FString::Printf(TEXT("%s_0%d_l"), F, K)); }
				Copy(FString::Printf(TEXT("thumb_0%d_r"), K), FString::Printf(TEXT("thumb_0%d_l"), K));
			}
			for (const TCHAR* F : Fingers) { Copy(FString::Printf(TEXT("%s_metacarpal_r"), F), FString::Printf(TEXT("%s_metacarpal_l"), F)); }
		}

		void Lower(FCompactPose& Pose)
		{
			const FCompactPoseBoneIndex I = Index(Pose, TEXT("pelvis"));
			if (!I.IsValid()) { return; }
			const FTransform Up = Whole(Pose, Pose.GetBoneContainer().GetParentBoneIndex(I));
			FVector Hips = Up.TransformPosition(Pose[I].GetTranslation());
			Hips.Z = FMath::Lerp(Hips.Z, FMath::Min(Hips.Z, (double)HipsAt), (double)HipsWeight);
			Pose[I].SetTranslation(Up.InverseTransformPosition(Hips));
		}

		/** Shoulder, elbow and hand to where the hand is wanted. A shoulder too far off comes along: it is out of the picture. */
		void Reach(FCompactPose& Pose, int32 Side)
		{
			static const FName Names[2][4] = { { TEXT("upperarm_l"), TEXT("lowerarm_l"), TEXT("hand_l"), TEXT("middle_01_l") }, { TEXT("upperarm_r"), TEXT("lowerarm_r"), TEXT("hand_r"), TEXT("middle_01_r") } };
			const FCompactPoseBoneIndex Up = Index(Pose, Names[Side][0]), Low = Index(Pose, Names[Side][1]), Hand = Index(Pose, Names[Side][2]);
			if (!Up.IsValid() || !Low.IsValid() || !Hand.IsValid()) { return; }
			const FArmReach& R = Arms[Side];
			const FTransform Body = Whole(Pose, Pose.GetBoneContainer().GetParentBoneIndex(Up));
			const FTransform UpWas = Pose[Up] * Body, LowWas = Pose[Low] * UpWas, HandWas = Pose[Hand] * LowWas;
			const FVector To = FMath::Lerp(HandWas.GetTranslation(), R.At, (double)R.Weight);
			const FQuat Turn = FQuat::Slerp(HandWas.GetRotation(), R.Turn, R.Weight);
			const double A = FVector::Dist(UpWas.GetTranslation(), LowWas.GetTranslation()), B = FVector::Dist(LowWas.GetTranslation(), HandWas.GetTranslation());
			FVector From = R.Shoulder.IsZero() ? UpWas.GetTranslation() : FMath::Lerp(UpWas.GetTranslation(), R.Shoulder, (double)R.Weight);
			const double Far = FVector::Dist(From, To), Most = (A + B) * 0.97;
			if (Far > Most) { From = To + (From - To) / Far * Most; }
			const FVector Along = (To - From).GetSafeNormal();
			const double D = FMath::Clamp(FVector::Dist(From, To), FMath::Abs(A - B) + 0.5, Most);
			const double X = (A * A - B * B + D * D) / (2.0 * D), Y = FMath::Sqrt(FMath::Max(0.0, A * A - X * X));
			const FVector Was = LowWas.GetTranslation() - UpWas.GetTranslation();
			const FVector Pole = FMath::Lerp(Was - Along * FVector::DotProduct(Was, Along), R.Elbow * 20.0, (double)R.Weight);
			const FVector Out = (Pole - Along * FVector::DotProduct(Pole, Along)).GetSafeNormal();
			const FVector Joint = From + Along * X + Out * Y;
			const FQuat UpTurn = FQuat::FindBetweenVectors(Was, Joint - From) * UpWas.GetRotation();
			const FQuat LowStill = UpTurn * Pose[Low].GetRotation();
			FQuat LowTurn = FQuat::FindBetweenVectors(LowStill.RotateVector(Pose[Hand].GetTranslation()), To - Joint) * LowStill;
			// The forearm takes half of the hand's roll, so that the wrist is not wrung.
			const FQuat Rest = LowTurn * Pose[Hand].GetRotation();
			FQuat Swing, Roll;
			(Turn * Rest.Inverse()).ToSwingTwist((To - Joint).GetSafeNormal(), Swing, Roll);
			Roll.EnforceShortestArcWith(FQuat::Identity);
			LowTurn = FQuat::Slerp(FQuat::Identity, Roll, 0.6) * LowTurn;
			const FTransform UpNow(UpTurn, From, UpWas.GetScale3D()), LowNow(LowTurn, Joint, LowWas.GetScale3D());
			Pose[Up] = UpNow.GetRelativeTransform(Body);
			Pose[Low] = LowNow.GetRelativeTransform(UpNow);
			Pose[Hand] = FTransform(Turn, To, HandWas.GetScale3D()).GetRelativeTransform(LowNow);
		}

		void Bend(FCompactPose& Pose, const TSharedPtr<const TArray<FBoneBend>, ESPMode::ThreadSafe>& List, TArray<TPair<int32, int32>>& Places, bool& bPlaced, float ListWeight)
		{
			const FBoneContainer& Bones = Pose.GetBoneContainer();
			if (!bPlaced)
			{
				bPlaced = true;
				Places.Reset();
				for (const FBoneBend& B : *List) { Places.Emplace(Bones.GetPoseBoneIndexForBoneName(B.Bone), B.Child.IsNone() ? INDEX_NONE : Bones.GetPoseBoneIndexForBoneName(B.Child)); }
			}
			auto At3 = [&](int32 I) { return I == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(I)); };
			const float Fit = UHabershamSequenceAnim::FitAt(Clock);
			for (int32 K = 0; K < List->Num(); ++K)
			{
				const FBoneBend& B = (*List)[K];
				const float W = B.Weight * (B.bAlways ? 1.0f : ListWeight);
				const FCompactPoseBoneIndex I = At3(Places[K].Key), Child = At3(Places[K].Value);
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
		TSharedPtr<const TArray<FBoneBend>, ESPMode::ThreadSafe> Folds;
		TArray<TPair<int32, int32>> Found, FoldsFound;
		bool bFound = false, bFoldsFound = false;
		float FoldWeight = 0.0f, HipsAt = 50.0f, HipsWeight = 0.0f;
		FArmReach Arms[2];
		FName Only;
		bool bFists = false;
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
