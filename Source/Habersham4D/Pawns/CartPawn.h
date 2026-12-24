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
	// The product model (Scripts/remakes): 48 x 96 in., 76 in. high. This is also what stops at walls and beams.
	static constexpr double Width = 122.7;
	static constexpr double Length = 243.8;
	static constexpr double Height = 193.0;
	// The drawn cart before it (Pipeline/blender/golf_cart.py): 47.5 x 92.5 in., 69 in. high.
	static constexpr double DrawnWidth = 120.65;
	static constexpr double DrawnLength = 234.95;
	static constexpr double DrawnHeight = 175.26;
	// The axles and tires of the product model (Scripts/remakes/cart_parts.py measures them): from the cart's middle, cm.
	static constexpr double FrontAxle = 95.25;
	static constexpr double RearAxle = -88.01;
	static constexpr double Wheelbase = FrontAxle - RearAxle;
	static constexpr double Track = 96.52;
	static constexpr double TireRadius = 26.8;
	static constexpr double WheelUp = 5.0;            // how far a wheel follows the ground on its own
	static constexpr double WheelDown = 8.0;
	static constexpr double SteerWheelTurns = 4.0;   // degrees of the steering wheel per degree of the front wheels
	static constexpr double TopSpeed = 670.0;        // cm/s: 15 mph
	static constexpr double ReverseSpeed = 300.0;
	static constexpr double Accel = 220.0;
	static constexpr double BrakeDecel = 700.0;
	static constexpr double Coast = 90.0;
	static constexpr double MaxSteerDeg = 32.0;
	static constexpr double MaxStep = 30.0;          // cm the wheels climb (a curb); higher stops the cart

	AHabershamCartPawn();
	virtual void Tick(float DeltaSeconds) override;

	/** The model and the spot it starts in (ground point, yaw in Unreal degrees). Without a material it is a real-size model that
	 * stands on its own origin and brings its own materials; with one, a unit model stretched to the cart's size. */
	void Setup(UStaticMesh* Mesh, UMaterialInterface* Material, const FVector& Ground, double YawDeg);
	/** The wheel (its origin the axle's center, its outside +X) and the steering wheel, for the model without them. */
	void SetupWheels(UStaticMesh* Wheel, UStaticMesh* SteerWheel);
	/** Turns the front wheels to an angle at once, for pictures and tests: degrees, right is positive; and all wheels by RollDeg. */
	void PoseWheels(double SteerDeg, double RollDeg);
	double WheelTurn(int32 K) const { return WheelRoll[K]; }     // degrees rolled since the start, forward is positive
	double WheelSteer(int32 K) const { return WheelYaw[K]; }     // degrees, right is positive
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
	/** Front left, front right, rear left, rear right (the order of the ground traces). */
	UPROPERTY(VisibleAnywhere)
	TArray<TObjectPtr<UStaticMeshComponent>> Wheels;
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> SteerWheel;
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UCameraComponent> Camera;

private:
	/** Ground height and tilt under the cart at Loc facing Yaw; false when a wheel would climb more than MaxStep. */
	bool GroundAt(const FVector& Loc, double AtYaw, double& Z, double& Pitch, double& Roll, bool bCheckStep, double* Under = nullptr) const;
	/** Rolls, steers and drops the wheels; Dist is what the cart moved (cm), Under the ground at each. */
	void MoveWheels(double Dist, const double* Under, double DeltaSeconds);
	void PlaceWheels();
	void PlaceCamera(float DeltaSeconds, bool bSnap);
	bool bDriving = false;
	double SteerNow = 0.0;     // degrees
	double SteerShown = 0.0;   // what the wheels show: follows SteerNow softly
	double WheelRoll[4] = { 0.0, 0.0, 0.0, 0.0 };
	double WheelYaw[4] = { 0.0, 0.0, 0.0, 0.0 };
	double WheelZ[4] = { 0.0, 0.0, 0.0, 0.0 };
	double PitchNow = 0.0, RollNow = 0.0;
	FVector CamAt = FVector::ZeroVector;
};
