#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "WalkPawn.generated.h"

class UCameraComponent;
class USpotLightComponent;

/**
 * First-person camera with two modes, switched with V. Port of walk_controller.gd.
 *   free cam (flying): WASD or arrows move where you look, E / Q rise and sink, Shift for speed,
 *                      the mouse wheel sets the speed; passes through everything.
 *   walking:           eye-height walk with gravity and steps; collides with whatever is built on
 *                      the current date (the game mode rebuilds the collision when needed).
 * Esc frees the mouse (click the view to look again); Esc with the mouse free leaves.
 * Positions, yaw and pitch are kept in the data frame (meters, radians, Godot's conventions):
 * yaw 0 looks along -z, the feet are the bottom of the capsule.
 */
UCLASS()
class HABERSHAM4D_API AHabershamWalkPawn : public ACharacter
{
	GENERATED_BODY()

public:
	static constexpr double Eye = 1.62;
	static constexpr double WalkSpeed = 1.5;
	static constexpr double RunSpeed = 3.4;
	static constexpr double Radius = 0.28;
	// Lower than a person: a capsule rides above the treads, so at 1.75 its head caught the floor over the stairs.
	static constexpr double Height = 1.5;

	AHabershamWalkPawn();
	virtual void Tick(float DeltaSeconds) override;
	virtual void Landed(const FHitResult& Hit) override;

	/** Walking with the feet at At (data frame), looking along LookDir. */
	void Start(const FVector& At, const FVector& LookDir, bool bCaptureMouse);
	/** Free cam: the eye goes exactly to EyePos, looking along LookDir (pitch included). */
	void StartFly(const FVector& EyePos, const FVector& LookDir, bool bCaptureMouse);
	void SetFlying(bool bOn);
	void Stop();
	void TurnTo(double YawDeg, double PitchDeg = -3.0);
	/** Turns the head by this much (radians). */
	void Look(double ByYaw, double ByPitch);

	FVector FeetPosition() const;
	void SetFeetPosition(const FVector& Feet);
	FVector EyePosition() const;
	FVector LookVector() const;
	double VerticalFov() const;
	/** Zombie mode's bodycam (Pawns/Bodycam.h): moves the camera itself while it is on. Horizontal field of view, or 0. */
	double BodycamFov = 0.0;
	float NearClip = 0.0f;          // cm, 0: the engine's own
	virtual void CalcCamera(float Dt, struct FMinimalViewInfo& Out) override;
	double EyeAboveCenter() const;          // cm
	/** Puts the camera back on the head, looking where the walker looks. */
	void ResetCamera();

	double Yaw = 0.0;
	double Pitch = 0.0;
	bool bActive = false;
	bool bFlying = false;
	bool bHold = false;             // the plans clipboard is up: stand still and take no keys
	bool bEscTaken = false;         // moving things: Esc is for that
	bool bArrowsTaken = false;      // and the arrow keys nudge what is held
	bool bNoRun = false;            // aiming a gun: Shift does nothing
	double FlySpeed = 12.0;
	double SpeedK = 1.0;            // below 1: something heavy in the hands, and no running
	/** Mouse look sensitivity in radians per unit of Unreal's mouse axis (-looksens=). */
	double LookSensitivity = 0.043;

	TFunction<void()> OnExited;
	TFunction<void(bool)> OnModeChanged;
	/** A foot comes down while walking on something (true when hurrying). */
	TFunction<void(bool)> OnStep;
	/** Came down on something at this speed (cm/s). */
	TFunction<void(double)> OnCameDown;
	/** F switched the flashlight. */
	TFunction<void(bool)> OnFlashlight;
	bool bLightWaits = false;       // F may be held for something else: the light is switched when it is let go
	void SwitchLight();

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UCameraComponent> Camera;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USpotLightComponent> Flashlight;

private:
	void ApplyLook();
	void TickStride(bool bHurry);
	double Aspect = 16.0 / 9.0;
	int32 SnapTries = 0;
	FVector StrideFrom = FVector::ZeroVector;   // feet at the last tick
	double Stride = 0.0;                        // meters walked since the last step
};
