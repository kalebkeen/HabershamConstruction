#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Bodycam.generated.h"

class AHabershamWalkPawn;
class APostProcessVolume;
class UAnimSequence;
class UCameraShakeBase;
class UMaterialInterface;
class USkeletalMeshComponent;
class USoundBase;
class UStaticMeshComponent;

/**
 * The bodycam look of zombie mode, put on the walker: a camera that trails and leans, shakes with each step, looks
 * through a curved lens, and shows two arms with a flashlight. The values and the assets are the Zombie Survival Bodycam
 * Kit's (Content/FirstPersonHorrorKit, a Fab pack that is not in the GitHub repository). The walker stays the same body, so
 * doors, stairs, dates and everything else keep working. What is missing from the pack is simply left out.
 */
UCLASS()
class HABERSHAM4D_API UHabershamBodycam : public UActorComponent
{
	GENERATED_BODY()

public:
	UHabershamBodycam();
	/** Loads the pack's assets and makes the arms. Call once; costs nothing until then. */
	void Load();
	void SetOn(bool bInOn, APostProcessVolume* Post);
	bool IsOn() const { return bOn; }
	virtual void TickComponent(float DeltaSeconds, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	/** Struck: the camera is thrown about. */
	void Jolt();
	/** The flashlight was switched. */
	void Click(bool bLit);

	bool HasArms() const;
	bool HasLens() const { return Lens != nullptr; }
	int32 NumShakes() const { return (IdleShake ? 1 : 0) + (WalkShake ? 1 : 0) + (RunShake ? 1 : 0) + (HitShake ? 1 : 0); }
	USkeletalMeshComponent* ArmsMesh() const { return Arms; }
	/** The flashlight in the hand, or the arms left to a weapon (Pawns/Weapons.h); the beam stays either way. */
	void SetTorch(bool bIn);
	/** Where the arms with the flashlight are, from the eye. */
	static FVector ArmsAt() { return FVector(5.0, 0.0, -164.2); }
	static FRotator ArmsTurn() { return FRotator(0.0, -85.0, 0.0); }
	float Dim = 1.0f;                           // of the flashlight: less close to a wall or a counter, as a camera would even it out
	double AimFov = 0.0;                        // while aiming, else 0
	float Steady = 0.0f;                        // aiming: 1 holds the camera still and close on where you look
	FRotator Nudge = FRotator::ZeroRotator;     // the body turning with a swing, on top of where you look
	FTransform Drawn;                           // where the camera was in the last picture: the mouse may have turned the body since
	/** How large what you hold is drawn, toward the eye. It looks the same at any size, but a smaller one ends before a wall close by. */
	void SetHeldScale(double Scale);
	double HeldScale() const { return Held; }
	static constexpr double PlainHeld = 0.45;
	double PlainFov() const { return Fov; }

	static constexpr double StillFov = 87.0;    // degrees, horizontal
	static constexpr double RunFov = 90.0;
	float ThrowK = 20.0f, RoomK = 1.0f;                       // how bright the far end of the beam is
	static constexpr float TorchReach = 3048.0f;    // 100 ft, and nothing beyond
	static constexpr float Brighter = 5.0f;    // than the plain flashlight, whose cone is wider and has no pattern

private:
	AHabershamWalkPawn* Walker() const;
	class UHabershamSequenceAnim* ArmsAnim() const;

	UPROPERTY()
	TObjectPtr<USkeletalMeshComponent> Arms;
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> Torch;
	UPROPERTY()
	TObjectPtr<class UPointLightComponent> Spill;     // what comes back from the beam onto the hands
	UPROPERTY()
	TObjectPtr<class USpotLightComponent> Throw;     // carries the beam to its full reach, evenly
	UPROPERTY()
	TObjectPtr<UMaterialInterface> Lens;
	UPROPERTY()
	TObjectPtr<UMaterialInterface> Beam;
	UPROPERTY()
	TObjectPtr<UAnimSequence> ArmsIdle;
	UPROPERTY()
	TObjectPtr<UAnimSequence> ArmsWalk;
	UPROPERTY()
	TObjectPtr<UAnimSequence> ArmsRun;
	UPROPERTY()
	TSubclassOf<UCameraShakeBase> IdleShake;
	UPROPERTY()
	TSubclassOf<UCameraShakeBase> WalkShake;
	UPROPERTY()
	TSubclassOf<UCameraShakeBase> RunShake;
	UPROPERTY()
	TSubclassOf<UCameraShakeBase> HitShake;
	UPROPERTY()
	TObjectPtr<USoundBase> ClickOn;
	UPROPERTY()
	TObjectPtr<USoundBase> ClickOff;

	bool bLoaded = false;
	bool bOn = false;
	bool bTorch = true;
	double Held = PlainHeld;
	bool bFresh = false;            // just switched on or moved elsewhere: no trailing in from there
	FVector Eye = FVector::ZeroVector;
	FQuat View = FQuat::Identity;
	double Lean = 0.0;
	double Fov = StillFov;
};
