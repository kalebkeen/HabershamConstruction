#include "Pawns/CartPawn.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Camera/CameraComponent.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "CollisionQueryParams.h"

namespace
{
	// Where wheel K stands from the cart's middle: front left, front right, rear left, rear right.
	FVector WheelSpot(int32 K)
	{
		return FVector(K < 2 ? AHabershamCartPawn::FrontAxle : AHabershamCartPawn::RearAxle, (K % 2 == 0 ? -0.5 : 0.5) * AHabershamCartPawn::Track, 0.0);
	}
}

AHabershamCartPawn::AHabershamCartPawn()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;   // only while driving
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
	Body->SetupAttachment(Root);
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->SetCastShadow(true);
	// The model's front is its +Y (the data's +z); turned to face the actor's +X.
	Body->SetRelativeRotation(FRotator(0.0, -90.0, 0.0));
	Body->SetRelativeScale3D(FVector(DrawnWidth, DrawnLength, DrawnHeight) / 100.0);
	// The model is centered on its middle; the actor stands on the ground, at the bottom of the tires.
	Body->SetRelativeLocation(FVector(0.0, 0.0, DrawnHeight / 2.0));
	for (int32 K = 0; K < 4; ++K)
	{
		UStaticMeshComponent* W = CreateDefaultSubobject<UStaticMeshComponent>(*FString::Printf(TEXT("Wheel%d"), K));
		W->SetupAttachment(Root);
		W->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Wheels.Add(W);
	}
	SteerWheel = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("SteerWheel"));
	SteerWheel->SetupAttachment(Root);
	SteerWheel->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(Root);
	Camera->SetUsingAbsoluteLocation(true);
	Camera->SetUsingAbsoluteRotation(true);
	Camera->SetFieldOfView(80.f);
	SetActorEnableCollision(false);
}

void AHabershamCartPawn::Setup(UStaticMesh* Mesh, UMaterialInterface* Material, const FVector& Ground, double YawDeg)
{
	Body->SetStaticMesh(Mesh);
	if (Material) { Body->SetMaterial(0, Material); }
	else
	{
		Body->SetRelativeScale3D(FVector::OneVector);
		Body->SetRelativeLocation(FVector::ZeroVector);
	}
	Yaw = YawDeg;
	SetActorLocationAndRotation(Ground, FRotator(0.0, Yaw, 0.0));
}

void AHabershamCartPawn::SetupWheels(UStaticMesh* Wheel, UStaticMesh* InSteerWheel)
{
	for (UStaticMeshComponent* W : Wheels) { W->SetStaticMesh(Wheel); }
	SteerWheel->SetStaticMesh(InSteerWheel);
	PlaceWheels();
}

void AHabershamCartPawn::PoseWheels(double SteerDeg, double RollDeg)
{
	SteerNow = SteerShown = SteerDeg;
	for (double& R : WheelRoll) { R = RollDeg; }
	MoveWheels(0.0, nullptr, 0.0);
}

void AHabershamCartPawn::MoveWheels(double Dist, const double* Under, double DeltaSeconds)
{
	SteerShown = DeltaSeconds > 0.0 ? FMath::FInterpTo(SteerShown, SteerNow, DeltaSeconds, 14.0) : SteerNow;
	if (FMath::Abs(SteerShown - SteerNow) < 0.02) { SteerShown = SteerNow; }
	const double Tan = FMath::Tan(FMath::DegreesToRadians(SteerShown));
	for (int32 K = 0; K < 4; ++K)
	{
		const FVector Spot = WheelSpot(K);
		// Both front wheels point around the same turning center, so the inner one turns more. That center is on the rear
		// axle's line, Wheelbase / Tan to the right (left when negative); a wheel rolls farther the farther it is from it.
		const double Near = 1.0 - Spot.Y * Tan / Wheelbase;
		WheelYaw[K] = K < 2 ? FMath::RadiansToDegrees(FMath::Atan2(Tan, Near)) : 0.0;
		const double Way = K < 2 ? Dist * FMath::Sqrt(Near * Near + Tan * Tan) : Dist * Near;
		WheelRoll[K] += FMath::RadiansToDegrees(Way / TireRadius);
		if (!Under) { continue; }
		// The body lies on the average of the four spots; each wheel goes the rest of the way down or up on its own.
		const FTransform& X = GetActorTransform();
		const FVector W = X.TransformPosition(Spot);
		const double Off = FMath::Clamp((Under[K] - W.Z) / FMath::Max(0.5, X.GetUnitAxis(EAxis::Z).Z), -WheelDown, WheelUp);
		WheelZ[K] = DeltaSeconds > 0.0 ? FMath::FInterpTo(WheelZ[K], Off, DeltaSeconds, 18.0) : Off;
	}
	PlaceWheels();
}

void AHabershamCartPawn::PlaceWheels()
{
	if (!Wheels[0]->GetStaticMesh()) { return; }
	for (int32 K = 0; K < 4; ++K)
	{
		// The model's outside is its +X: to the left (-Y) or the right (+Y) of the cart. Then the roll about the axle, then the steering.
		const FQuat Q = FQuat(FVector::UpVector, FMath::DegreesToRadians(WheelYaw[K])) * FQuat(FVector::RightVector, FMath::DegreesToRadians(FMath::Fmod(WheelRoll[K], 360.0)))
			* FQuat(FVector::UpVector, K % 2 == 0 ? -UE_DOUBLE_HALF_PI : UE_DOUBLE_HALF_PI);
		Wheels[K]->SetRelativeLocationAndRotation(WheelSpot(K) + FVector(0.0, 0.0, TireRadius + WheelZ[K]), Q);
	}
	// The steering wheel's axis leans back toward the driver, 44 degrees up from level (cart_parts.py).
	const double Lean = FMath::DegreesToRadians(44.0), S = FMath::Sin(Lean), C = FMath::Cos(Lean);
	const FVector Axis(-C, 0.0, S);
	const FMatrix M(FVector(0.0, 1.0, 0.0), FVector(-S, 0.0, -C), Axis, FVector::ZeroVector);
	SteerWheel->SetRelativeLocationAndRotation(FVector(28.02, -29.85, 119.51), FQuat(Axis, FMath::DegreesToRadians(SteerShown * SteerWheelTurns)) * FQuat(M));
}

bool AHabershamCartPawn::GroundAt(const FVector& Loc, double AtYaw, double& Z, double& Pitch, double& Roll, bool bCheckStep, double* Under) const
{
	const FRotator R(0.0, AtYaw, 0.0);
	const FVector F = R.Vector(), Rt = FRotator(0.0, AtYaw + 90.0, 0.0).Vector();
	FCollisionQueryParams Q(SCENE_QUERY_STAT(CartGround), false, this);
	double H[4];
	int32 Hits = 0;
	for (int32 K = 0; K < 4; ++K)
	{
		const FVector Spot = WheelSpot(K), W = Loc + F * Spot.X + Rt * Spot.Y;
		FHitResult Hit;
		// From a little above a curb's height down: a roof or a balcony overhead is never the ground.
		if (bCollisionReady && GetWorld()->LineTraceSingleByChannel(Hit, W + FVector(0, 0, MaxStep + 60.0), W - FVector(0, 0, 400.0), ECC_Pawn, Q))
		{
			H[K] = PavedZ ? FMath::Max(Hit.ImpactPoint.Z, PavedZ(W)) : Hit.ImpactPoint.Z;   // paving has a thickness the collision leaves out
			++Hits;
			if (bCheckStep && H[K] > Loc.Z + MaxStep) { return false; }
		}
		else if (PavedZ)
		{
			H[K] = PavedZ(W);
			++Hits;
		}
		else
		{
			H[K] = Loc.Z;   // nothing below (off the collision): keep the height
		}
	}
	if (Under) { for (int32 K = 0; K < 4; ++K) { Under[K] = H[K]; } }
	if (Hits == 0) { Z = Loc.Z; Pitch = 0.0; Roll = 0.0; return true; }
	const double Fr = (H[0] + H[1]) / 2.0, Re = (H[2] + H[3]) / 2.0;
	Z = Re + (Fr - Re) * (-RearAxle / Wheelbase);   // the height at the cart's middle, which is not quite between the axles
	Pitch = FMath::RadiansToDegrees(FMath::Atan2((H[0] + H[1]) / 2.0 - (H[2] + H[3]) / 2.0, Wheelbase));
	Roll = FMath::RadiansToDegrees(FMath::Atan2((H[1] + H[3]) / 2.0 - (H[0] + H[2]) / 2.0, Track));
	Pitch = FMath::Clamp(Pitch, -25.0, 25.0);
	Roll = FMath::Clamp(Roll, -25.0, 25.0);
	return true;
}

void AHabershamCartPawn::Settle()
{
	FVector L = GetActorLocation();
	double Z = L.Z, P = 0.0, Rl = 0.0, Under[4];
	GroundAt(L, Yaw, Z, P, Rl, false, Under);
	L.Z = Z;
	PitchNow = P;
	RollNow = Rl;
	SetActorLocationAndRotation(L, FRotator(PitchNow, Yaw, -RollNow));
	MoveWheels(0.0, Under, 0.0);
}

void AHabershamCartPawn::SetDriving(bool bOn)
{
	bDriving = bOn;
	Speed = 0.0;
	Throttle = Steering = 0.0;
	bBrake = false;
	SetActorTickEnabled(bOn);   // a parked cart costs nothing per frame; its wheels stay as they were left
	if (bOn) { Settle(); PlaceCamera(0.f, true); }
}

void AHabershamCartPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bDriving) { return; }
	const double Dt = FMath::Min((double)DeltaSeconds, 0.05);
	if (bReadKeys)
	{
		if (const APlayerController* PC = Cast<APlayerController>(GetController()))
		{
			auto Down = [PC](const FKey& K) { return PC->IsInputKeyDown(K); };
			Throttle = (Down(EKeys::W) || Down(EKeys::Up) ? 1.0 : 0.0) - (Down(EKeys::S) || Down(EKeys::Down) ? 1.0 : 0.0);
			Steering = (Down(EKeys::D) || Down(EKeys::Right) ? 1.0 : 0.0) - (Down(EKeys::A) || Down(EKeys::Left) ? 1.0 : 0.0);
			bBrake = Down(EKeys::SpaceBar);
			if (PC->WasInputKeyJustPressed(EKeys::V)) { bDriverView = !bDriverView; PlaceCamera(0.f, true); }
		}
	}
	// Speed: gas toward the top speed, reverse when stopped or rolling back, brake, or coast down.
	if (bBrake) { Speed = FMath::FInterpConstantTo(Speed, 0.0, Dt, BrakeDecel); }
	else if (Throttle > 0.0) { Speed = Speed < 0.0 ? FMath::Min(0.0, Speed + BrakeDecel * Dt) : FMath::Min(TopSpeed, Speed + Accel * Throttle * Dt); }
	else if (Throttle < 0.0) { Speed = Speed > 0.0 ? FMath::Max(0.0, Speed - BrakeDecel * Dt) : FMath::Max(-ReverseSpeed, Speed + Accel * Throttle * Dt); }
	else { Speed = FMath::FInterpConstantTo(Speed, 0.0, Dt, Coast); }
	// Steering eases in, and turns less at speed so it stays drivable.
	const double SteerMax = MaxSteerDeg * FMath::Lerp(1.0, 0.45, FMath::Clamp(FMath::Abs(Speed) / TopSpeed, 0.0, 1.0));
	SteerNow = FMath::FInterpConstantTo(SteerNow, Steering * SteerMax, Dt, 90.0);
	const double Dist = Speed * Dt;
	const double NewYaw = Yaw + FMath::RadiansToDegrees(Dist / Wheelbase * FMath::Tan(FMath::DegreesToRadians(SteerNow)));
	const FVector From = GetActorLocation();
	FVector To = From + FRotator(0.0, (Yaw + NewYaw) / 2.0, 0.0).Vector() * Dist;
	bBumped = false;
	if (FMath::Abs(Dist) > KINDA_SMALL_NUMBER)
	{
		// The body: from just above a curb to the roof, so the ground and steps don't stop it but walls and posts do.
		const double Lift = MaxStep + 5.0, Tall = Height - Lift;
		const FCollisionShape Box = FCollisionShape::MakeBox(FVector(Length / 2.0, Width / 2.0, Tall / 2.0));
		const FVector Up(0, 0, Lift + Tall / 2.0);
		FCollisionQueryParams Q(SCENE_QUERY_STAT(CartMove), false, this);
		FHitResult Hit;
		const FQuat Rot = FRotator(0.0, NewYaw, 0.0).Quaternion();
		if (GetWorld()->SweepSingleByChannel(Hit, From + Up, To + Up, Rot, ECC_Pawn, Box, Q) && !Hit.bStartPenetrating)
		{
			To = From + (To - From) * FMath::Max(0.0, Hit.Time - 0.02);
			Speed = -Speed * 0.15;      // a small bounce back
			bBumped = true;
		}
	}
	double Z = To.Z, P = PitchNow, Rl = RollNow, Under[4] = { From.Z, From.Z, From.Z, From.Z };
	const bool bStep = !GroundAt(To, NewYaw, Z, P, Rl, true, Under);
	if (bStep)
	{
		To = From;                       // a step too high: stopped as if by a wall
		Z = From.Z;
		Speed = 0.0;
		bBumped = true;
	}
	else
	{
		Yaw = NewYaw;
	}
	To.Z = Z;
	PitchNow = FMath::FInterpTo(PitchNow, P, Dt, 10.0);
	RollNow = FMath::FInterpTo(RollNow, Rl, Dt, 10.0);
	SetActorLocationAndRotation(To, FRotator(PitchNow, Yaw, -RollNow));
	// Rolled by what it really moved, so the wheels stop with the cart, also at a wall.
	MoveWheels(FVector::DotProduct(To - From, FRotator(0.0, Yaw, 0.0).Vector()), bStep ? nullptr : Under, Dt);
	PlaceCamera(Dt, false);
}

void AHabershamCartPawn::PlaceCamera(float DeltaSeconds, bool bSnap)
{
	const FVector L = GetActorLocation();
	const FRotator R = GetActorRotation();
	if (bDriverView)
	{
		// The driver's eyes: on the left of the bench, about 5 ft off the ground.
		const FVector Eye = L + R.RotateVector(FVector(-25.0, -24.0, 152.0));
		Camera->SetWorldLocationAndRotation(Eye, FRotator(R.Pitch - 6.0, R.Yaw, 0.0));
		CamAt = Eye;
		return;
	}
	const FRotator Flat(0.0, Yaw, 0.0);
	const FVector Look = L + FVector(0, 0, 120.0);
	FVector Want = L - Flat.Vector() * 560.0 + FVector(0, 0, 250.0);
	// Pulled in when a wall is between the cart and the camera.
	FHitResult Hit;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(CartCamera), false, this);
	if (GetWorld()->SweepSingleByChannel(Hit, Look, Want, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeSphere(15.0), Q))
	{
		Want = Hit.Location;
	}
	CamAt = bSnap ? Want : FMath::VInterpTo(CamAt, Want, DeltaSeconds, 6.0);
	Camera->SetWorldLocationAndRotation(CamAt, (Look - CamAt).Rotation());
}
