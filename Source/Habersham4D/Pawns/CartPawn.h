#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "CartPawn.generated.h"

class UStaticMeshComponent;
class UStaticMesh;
class UMaterialInterface;
class UCameraComponent;
class USceneComponent;

/**
 * A drivable golf cart (for fun, not a vehicle simulation). Parked in the cart stalls; E beside one while
 * walking gets in. W / S or the arrows for gas and reverse, A / D to steer, Space to brake, V switches the
 * chase camera and the driver's seat. It rolls over the ground and the slabs (four wheel traces), and stops
 * against anything the walker collides with (the same collision, built for the current date).
 * Works in Unreal centimeters; the cart's origin is the ground under its middle.
 */
UCLASS()
class HABERSHAM4D_API AHabershamCartPawn : public APawn
{
	GENERATED_BODY()

public:
	// A generic two-seat cart (Pipeline/blender/golf_cart.py): 47.5 x 92.5 in., 69 in. high, 65.5 in. wheelbase.
	static constexpr double Width = 120.65;
	static constexpr double Length = 234.95;
	static constexpr double Height = 175.26;
	static constexpr double Wheelbase = 166.4;
	static constexpr double Track = 91.4;
	static constexpr double TopSpeed = 670.0;        // cm/s: 15 mph
	static constexpr double ReverseSpeed = 300.0;
	static constexpr double Accel = 220.0;
	static constexpr double BrakeDecel = 700.0;
	static constexpr double Coast = 90.0;
	static constexpr double MaxSteerDeg = 32.0;
	static constexpr double MaxStep = 30.0;          // cm the wheels climb (a curb); higher stops the cart

	AHabershamCartPawn();
	virtual void Tick(float DeltaSeconds) override;

	/** The model, its size and the spot it starts in (ground point, yaw in Unreal degrees). */
	void Setup(UStaticMesh* Mesh, UMaterialInterface* Material, const FVector& Ground, double YawDeg);
	/** Drops the cart onto what is below it now (after the collision is rebuilt). */
	void Settle();
	/** Height (Unreal cm) of the ground or paving drawn at a point; set by the game mode. */
	TFunction<double(const FVector&)> PavedZ;
	/** False while the walking collision is not built for the date shown: only PavedZ is used. */
	bool bCollisionReady = false;
	void SetDriving(bool bOn);
	bool IsDriving() const { return bDriving; }
	/** Gas, reverse and steering from the keys (or a test): -1..1. */
	double Throttle = 0.0, Steering = 0.0;
	bool bBrake = false;
	bool bReadKeys = true;     // tests set the controls themselves
	bool bDriverView = false;
	double Speed = 0.0;        // cm/s along the heading, negative in reverse
	double Yaw = 0.0;          // degrees, Unreal
	bool bBumped = false;      // hit something on the last move

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> Body;
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UCameraComponent> Camera;

private:
	/** Ground height and tilt under the cart at Loc facing Yaw; false when a wheel would climb more than MaxStep. */
	bool GroundAt(const FVector& Loc, double AtYaw, double& Z, double& Pitch, double& Roll, bool bCheckStep) const;
	void PlaceCamera(float DeltaSeconds, bool bSnap);
	bool bDriving = false;
	double SteerNow = 0.0;     // degrees
	double PitchNow = 0.0, RollNow = 0.0;
	FVector CamAt = FVector::ZeroVector;
};
