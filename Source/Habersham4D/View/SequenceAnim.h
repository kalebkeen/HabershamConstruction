#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "SequenceAnim.generated.h"

class UAnimSequence;

/** One bone turned away from what the animation does, for a way of moving of its own. In the space of the mesh: x left, y ahead, z up. */
struct FBoneBend
{
	FName Bone;
	FName Child;                            // set: the bone points along Turn; not set: it is turned by Turn (degrees about x, y and z)
	FVector Turn = FVector::ZeroVector;
	FVector Swing = FVector::ZeroVector;    // to and fro, on top of Turn
	float Every = 2.0f, Phase = 0.0f;       // seconds; 0 to 1
	float Weight = 1.0f;
	bool bJerk = false;                     // Swing comes in sudden fits
	bool bAlways = false;                   // also while it strikes, reels or falls
};

/** One arm put where it is wanted, on top of the animation: the hand at At, turned as Turn, the elbow toward Elbow. In the space of the mesh. */
struct FArmReach
{
	FVector At = FVector::ZeroVector;
	FQuat Turn = FQuat::Identity;
	FVector Elbow = FVector(0, 0, -1);
	FVector Shoulder = FVector::ZeroVector;     // where the arm comes from; zero: where the animation has it
	float Weight = 0.0f;
};

/**
 * Plays one animation after another on a skeletal mesh, each fading into the next, with no Animation Blueprint:
 * any mesh on the right skeleton can be put in without touching an asset. Used by the zombie and the bodycam's arms.
 */
UCLASS(Transient, NotBlueprintable)
class HABERSHAM4D_API UHabershamSequenceAnim : public UAnimInstance
{
	GENERATED_BODY()

public:
	/** Playing the one already on only changes its speed, unless it is over or bRestart. */
	void Play(UAnimSequence* Seq, bool bInLoop, float InRate = 1.0f, float Blend = 0.25f, bool bRestart = false);
	void SetRate(float InRate) { Rate = InRate; }
	UAnimSequence* Playing() const { return Now; }
	float Time() const { return At; }
	bool IsDone() const;
	/** The animation moves the character over the floor: keep it in place (the character is moved by the code). */
	bool bHoldRoot = false;
	/** Bones turned on top of the animation, parents before children. BendWeight fades them in and out. */
	TSharedPtr<const TArray<FBoneBend>, ESPMode::ThreadSafe> Bends;
	float BendWeight = 0.0f, BendTo = 1.0f;
	double Clock = 0.0;
	bool bClockHeld = false;
	/** 0 to 1, now and then: how far into a fit a jerking one is. */
	static float FitAt(double Time);
	/** A second set of these, for falling: as much as the owner sets, on top of the first. And the hips brought down to this height. */
	TSharedPtr<const TArray<FBoneBend>, ESPMode::ThreadSafe> Folds;
	float FoldWeight = 0.0f, HipsAt = 50.0f, HipsWeight = 0.0f;
	/** Left and right. */
	FArmReach Arms[2];
	/** Both hands closed, for a handle. */
	bool bFists = false;
	/** Set: only this bone and what hangs on it is there, at the middle of the mesh and turned as the mesh is. For a part that came off. */
	FName Only;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequence> Now;
	UPROPERTY(Transient)
	TObjectPtr<UAnimSequence> Before;
	float At = 0.0f, BeforeAt = 0.0f;
	float Rate = 1.0f, BeforeRate = 1.0f;
	bool bLoop = true, bBeforeLoop = true;
	float Fade = 0.0f, FadeLeft = 0.0f;

protected:
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
};
