#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "SequenceAnim.generated.h"

class UAnimSequence;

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
