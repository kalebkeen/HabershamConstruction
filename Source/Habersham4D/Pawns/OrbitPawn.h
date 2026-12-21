#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "OrbitPawn.generated.h"

class UCameraComponent;

/**
 * Orbit overview: right-drag to orbit, middle-drag or Shift + right-drag to pan, wheel to zoom.
 * Port of orbit_camera.gd. Target, yaw and pitch are kept in the data frame (meters, radians,
 * Godot's conventions) so --orbit=x,y,z,distance,yaw,pitch from a Godot bug shot gives the same view.
 */
UCLASS()
class HABERSHAM4D_API AHabershamOrbitPawn : public APawn
{
	GENERATED_BODY()

public:
	AHabershamOrbitPawn();
	virtual void Tick(float DeltaSeconds) override;

	void Frame(const FVector& Center, double Radius);
	void UpdateView();

	FVector Target = FVector::ZeroVector;   // data frame
	double Distance = 200.0;
	double Yaw = -0.7;
	double Pitch = -0.55;
	bool bInputEnabled = true;
	bool bHold = false;             // the plans clipboard is up: the mouse works that
	double VerticalFov = 75.0;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UCameraComponent> Camera;

private:
	FVector2D LastMouse = FVector2D::ZeroVector;
	bool bHadMouse = false;
};
