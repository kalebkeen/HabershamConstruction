#include "Pawns/WalkPawn.h"
#include "Data/HabershamCoords.h"
#include "Game/HabershamPlayerController.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SpotLightComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/World.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "InputCoreTypes.h"

namespace
{
	const double Half = AHabershamWalkPawn::Height * 0.5;   // capsule center above the feet (m)
}

AHabershamWalkPawn::AHabershamWalkPawn()
{
	PrimaryActorTick.bCanEverTick = true;
	bUseControllerRotationYaw = false;
	bUseControllerRotationPitch = false;
	bUseControllerRotationRoll = false;
	AutoPossessAI = EAutoPossessAI::Disabled;
	GetCapsuleComponent()->InitCapsuleSize(Radius * 100.0, Half * 100.0);
	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(GetCapsuleComponent());
	Camera->SetRelativeLocation(FVector(0.0, 0.0, (Eye - Half) * 100.0));
	Camera->bUsePawnControlRotation = false;
	Flashlight = CreateDefaultSubobject<USpotLightComponent>(TEXT("Flashlight"));
	Flashlight->SetupAttachment(Camera);
	Flashlight->SetAttenuationRadius(1200.0f);
	Flashlight->SetOuterConeAngle(28.0f);
	Flashlight->SetInnerConeAngle(18.0f);
	Flashlight->SetCastShadows(false);
	Flashlight->SetVisibility(false);
	UCharacterMovementComponent* M = GetCharacterMovement();
	M->GravityScale = 9.8f / 9.81f;
	M->MaxWalkSpeed = WalkSpeed * 100.0;
	M->MaxAcceleration = 100000.0f;              // Godot sets the velocity outright
	M->BrakingDecelerationWalking = 100000.0f;
	M->BrakingDecelerationFalling = 0.0f;
	M->AirControl = 1.0f;
	M->SetWalkableFloorAngle(50.0f);
	M->MaxStepHeight = 40.0f;
	M->bOrientRotationToMovement = false;
	M->bUseControllerDesiredRotation = false;
	M->NavAgentProps.bCanCrouch = false;
	M->NavAgentProps.bCanJump = false;
	M->PerchRadiusThreshold = 5.0f;
	M->bMaintainHorizontalGroundVelocity = true;
	GetCapsuleComponent()->CanCharacterStepUpOn = ECB_No;      // one that jumps down after you does not stand on your head
	SetActorEnableCollision(false);
}

void AHabershamWalkPawn::Landed(const FHitResult& Hit)
{
	Super::Landed(Hit);
	if (OnCameDown) { OnCameDown(-GetCharacterMovement()->Velocity.Z); }
}

void AHabershamWalkPawn::SwitchLight()
{
	Flashlight->SetVisibility(!Flashlight->IsVisible());
	if (OnFlashlight) { OnFlashlight(Flashlight->IsVisible()); }
}

FVector AHabershamWalkPawn::FeetPosition() const
{
	return HabershamCoords::FromUE(GetActorLocation()) - FVector(0.0, Half, 0.0);
}

void AHabershamWalkPawn::SetFeetPosition(const FVector& Feet)
{
	SetActorLocation(HabershamCoords::ToUE(Feet + FVector(0.0, Half, 0.0)), false, nullptr, ETeleportType::TeleportPhysics);
	StrideFrom = Feet;
}

void AHabershamWalkPawn::TickStride(bool bHurry)
{
	// By distance really covered, so a walker held by a wall makes no steps.
	const FVector Feet = FeetPosition();
	const double Moved = FVector::Dist2D(HabershamCoords::ToUE(Feet), HabershamCoords::ToUE(StrideFrom)) / HabershamCoords::CmPerM;
	StrideFrom = Feet;
	if (GetCharacterMovement()->MovementMode != MOVE_Walking) { return; }
	if (Moved < 0.0005) { Stride = 0.0; return; }   // standing: the next step comes after a whole stride
	Stride += Moved;
	const double Length = bHurry ? 1.15 : 0.75;     // 2 steps a second walking, 3 hurrying
	if (Stride >= Length)
	{
		Stride = FMath::Fmod(Stride, Length);
		if (OnStep) { OnStep(bHurry); }
	}
}

void AHabershamWalkPawn::Look(double ByYaw, double ByPitch)
{
	Yaw += ByYaw;
	Pitch = FMath::Clamp(Pitch + ByPitch, -1.4, 1.4);
	ApplyLook();
}

FVector AHabershamWalkPawn::EyePosition() const
{
	return FeetPosition() + FVector(0.0, Eye, 0.0);
}

FVector AHabershamWalkPawn::LookVector() const
{
	return FVector(-FMath::Sin(Yaw) * FMath::Cos(Pitch), FMath::Sin(Pitch), -FMath::Cos(Yaw) * FMath::Cos(Pitch));
}

void AHabershamWalkPawn::Start(const FVector& At, const FVector& LookDir, bool bCaptureMouse)
{
	FParse::Value(FCommandLine::Get(), TEXT("looksens="), LookSensitivity);
	SetFeetPosition(At);
	GetCharacterMovement()->Velocity = FVector::ZeroVector;
	bFlying = false;
	SnapTries = 0;
	Yaw = LookDir.Size() > 0.01 ? FMath::Atan2(-LookDir.X, -LookDir.Z) : 0.0;
	Pitch = -0.05;
	ApplyLook();
	bActive = true;
	SetActorEnableCollision(true);
	GetCharacterMovement()->SetMovementMode(MOVE_Falling);
	if (AHabershamPlayerController* PC = Cast<AHabershamPlayerController>(GetController()))
	{
		PC->SetLookCaptured(bCaptureMouse);
	}
}

void AHabershamWalkPawn::StartFly(const FVector& EyePos, const FVector& LookDir, bool bCaptureMouse)
{
	const FVector D = LookDir.GetSafeNormal();
	Start(EyePos - FVector(0.0, Eye, 0.0), D, bCaptureMouse);
	Pitch = FMath::Asin(FMath::Clamp(D.Y, -0.99, 0.99));
	ApplyLook();
	SetFlying(true);
}

void AHabershamWalkPawn::SetFlying(bool bOn)
{
	bFlying = bOn;
	UCharacterMovementComponent* M = GetCharacterMovement();
	M->Velocity = FVector::ZeroVector;
	SnapTries = bOn ? 0 : 4;   // landing: drop onto whatever is below
	SetActorEnableCollision(!bOn);
	M->SetMovementMode(bOn ? MOVE_None : MOVE_Falling);
	if (OnModeChanged) { OnModeChanged(bOn); }
}

void AHabershamWalkPawn::Stop()
{
	bActive = false;
	GetCharacterMovement()->SetMovementMode(MOVE_None);
	SetActorEnableCollision(false);
	Flashlight->SetVisibility(false);
	if (AHabershamPlayerController* PC = Cast<AHabershamPlayerController>(GetController()))
	{
		PC->SetLookCaptured(false);
	}
}

void AHabershamWalkPawn::TurnTo(double YawDeg, double PitchDeg)
{
	Yaw = FMath::DegreesToRadians(YawDeg);
	Pitch = FMath::DegreesToRadians(PitchDeg);
	ApplyLook();
}

void AHabershamWalkPawn::ApplyLook()
{
	const FVector Flat = HabershamCoords::DirToUE(FVector(-FMath::Sin(Yaw), 0.0, -FMath::Cos(Yaw)));
	SetActorRotation(FRotator(0.0, Flat.Rotation().Yaw, 0.0));
	if (BodycamFov <= 0.0) { Camera->SetRelativeRotation(FRotator(FMath::RadiansToDegrees(Pitch), 0.0, 0.0)); }
}

double AHabershamWalkPawn::EyeAboveCenter() const { return (Eye - Half) * 100.0; }

double AHabershamWalkPawn::VerticalFov() const
{
	return BodycamFov > 0.0 ? FMath::RadiansToDegrees(2.0 * FMath::Atan(FMath::Tan(FMath::DegreesToRadians(BodycamFov * 0.5)) / Aspect)) : 72.0;
}

void AHabershamWalkPawn::ResetCamera()
{
	Camera->SetRelativeLocation(FVector(0.0, 0.0, EyeAboveCenter()));
	ApplyLook();
}

void AHabershamWalkPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	AHabershamPlayerController* PC = Cast<AHabershamPlayerController>(GetController());
	if (PC == nullptr || !bActive)
	{
		return;
	}
	static const bool bLog = FParse::Param(FCommandLine::Get(), TEXT("walklog"));
	if (bLog && (GFrameCounter % 10) == 0)
	{
		FHitResult Floor;
		UE_LOG(LogTemp, Log, TEXT("walk: feet %s mode %d flying %d floor %s"), *FeetPosition().ToString(), (int32)GetCharacterMovement()->MovementMode.GetValue(), bFlying ? 1 : 0,
			GetCharacterMovement()->CurrentFloor.HitResult.GetComponent() ? *GetCharacterMovement()->CurrentFloor.HitResult.GetComponent()->GetPathName() : TEXT("-"));
	}
	// Godot's camera angle is vertical; Unreal's is horizontal.
	int32 Vx = 0, Vy = 0;
	PC->GetViewportSize(Vx, Vy);
	if (Vx > 0 && Vy > 0)
	{
		Aspect = (double)Vx / Vy;
		Camera->SetFieldOfView((float)FMath::RadiansToDegrees(2.0 * FMath::Atan(FMath::Tan(FMath::DegreesToRadians(VerticalFov() * 0.5)) * Vx / Vy)));
	}

	if (bHold) { return; }

	auto Pressed = [PC](const FKey& K) { return PC->WasInputKeyJustPressed(K); };
	auto Down = [PC](const FKey& K) { return PC->IsInputKeyDown(K); };

	if (PC->IsLookCaptured())
	{
		float Dx = 0.f, Dy = 0.f;
		PC->GetInputMouseDelta(Dx, Dy);
		if (Dx != 0.f || Dy != 0.f)
		{
			Yaw -= Dx * LookSensitivity;
			Pitch = FMath::Clamp(Pitch + Dy * LookSensitivity, -1.4, 1.4);
			ApplyLook();
		}
	}
	if (bFlying && (Pressed(EKeys::MouseScrollUp) || Pressed(EKeys::MouseScrollDown)))
	{
		FlySpeed = FMath::Clamp(FlySpeed * (Pressed(EKeys::MouseScrollUp) ? 1.2 : 1.0 / 1.2), 1.0, 150.0);
	}
	if (Pressed(EKeys::LeftMouseButton) && !PC->IsLookCaptured())
	{
		PC->SetLookCaptured(true);
	}
	else if (Pressed(EKeys::Escape) && !bEscTaken)
	{
		if (PC->IsLookCaptured())
		{
			PC->SetLookCaptured(false);
		}
		else
		{
			Stop();
			if (OnExited) { OnExited(); }
			return;
		}
	}
	if (Pressed(EKeys::V))
	{
		SetFlying(!bFlying);
	}
	if (Pressed(EKeys::F) && !bLightWaits) { SwitchLight(); }

	FVector2D In = FVector2D::ZeroVector;
	auto Arrow = [&](const FKey& K) { return !bArrowsTaken && Down(K); };
	if (Down(EKeys::W) || Arrow(EKeys::Up)) { In.Y -= 1.0; }
	if (Down(EKeys::S) || Arrow(EKeys::Down)) { In.Y += 1.0; }
	if (Down(EKeys::A) || Arrow(EKeys::Left)) { In.X -= 1.0; }
	if (Down(EKeys::D) || Arrow(EKeys::Right)) { In.X += 1.0; }
	const bool bShift = Down(EKeys::LeftShift) || Down(EKeys::RightShift);
	// The body's basis in the data frame: right = (cos yaw, 0, -sin yaw), back = (sin yaw, 0, cos yaw).
	const FVector Right(FMath::Cos(Yaw), 0.0, -FMath::Sin(Yaw));
	const FVector Back(FMath::Sin(Yaw), 0.0, FMath::Cos(Yaw));
	if (bFlying)
	{
		double Up = 0.0;
		if (Down(EKeys::E)) { Up += 1.0; }
		if (Down(EKeys::Q)) { Up -= 1.0; }
		const FVector Fly = Right * In.X - LookVector() * In.Y + FVector(0.0, Up, 0.0);
		if (Fly.Size() > 0.001)
		{
			SetFeetPosition(FeetPosition() + Fly.GetSafeNormal() * FlySpeed * (bShift ? 3.0 : 1.0) * DeltaSeconds);
		}
		return;
	}
	if (SnapTries > 0)
	{
		--SnapTries;
		const FVector Feet = FeetPosition();
		FHitResult Hit;
		FCollisionQueryParams Q(TEXT("WalkSnap"), false, this);
		if (GetWorld()->LineTraceSingleByChannel(Hit, HabershamCoords::ToUE(Feet + FVector(0.0, 0.3, 0.0)), HabershamCoords::ToUE(Feet - FVector(0.0, 500.0, 0.0)), ECC_Visibility, Q))
		{
			SetFeetPosition(HabershamCoords::FromUE(Hit.ImpactPoint) + FVector(0.0, 0.02, 0.0));
			GetCharacterMovement()->Velocity = FVector::ZeroVector;
			SnapTries = 0;
		}
	}
	UCharacterMovementComponent* M = GetCharacterMovement();
	const bool bRun = bShift && !bNoRun && SpeedK >= 1.0;
	M->MaxWalkSpeed = (bRun ? RunSpeed : WalkSpeed * SpeedK) * 100.0;
	TickStride(bRun);
	const FVector Dir = Right * In.X + Back * In.Y;
	if (Dir.Size() > 0.001)
	{
		AddMovementInput(HabershamCoords::DirToUE(Dir.GetSafeNormal()), 1.0f);
	}
	if (FeetPosition().Y < -60.0)
	{
		M->Velocity = FVector::ZeroVector;
		SetFeetPosition(FeetPosition() + FVector(0.0, 70.0, 0.0));
	}
}

void AHabershamWalkPawn::CalcCamera(float Dt, FMinimalViewInfo& Out)
{
	Super::CalcCamera(Dt, Out);
	if (NearClip > 0.0f) { Out.PerspectiveNearClipPlane = NearClip; }
}
