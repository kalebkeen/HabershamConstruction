#include "Pawns/OrbitPawn.h"
#include "Data/HabershamCoords.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"

AHabershamOrbitPawn::AHabershamOrbitPawn()
{
	PrimaryActorTick.bCanEverTick = true;
	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	RootComponent = Camera;
	Camera->SetFieldOfView(75.0f);
	bUseControllerRotationYaw = false;
	bUseControllerRotationPitch = false;
}

void AHabershamOrbitPawn::Frame(const FVector& Center, double Radius)
{
	Target = Center;
	Distance = Radius * 1.6;
	UpdateView();
}

void AHabershamOrbitPawn::UpdateView()
{
	const FVector Offset = FVector(FMath::Cos(Pitch) * FMath::Sin(Yaw), -FMath::Sin(Pitch), FMath::Cos(Pitch) * FMath::Cos(Yaw)) * Distance;
	const FVector Eye = HabershamCoords::ToUE(Target + Offset);
	const FVector Look = HabershamCoords::ToUE(Target) - Eye;
	SetActorLocationAndRotation(Eye, Look.Rotation());
}

void AHabershamOrbitPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	APlayerController* PC = Cast<APlayerController>(GetController());
	// Godot's camera has a 75 degree vertical field of view; Unreal's is horizontal.
	if (PC)
	{
		int32 Vx = 0, Vy = 0;
		PC->GetViewportSize(Vx, Vy);
		if (Vx > 0 && Vy > 0)
		{
			const double Aspect = (double)Vx / Vy;
			Camera->SetFieldOfView((float)FMath::RadiansToDegrees(2.0 * FMath::Atan(FMath::Tan(FMath::DegreesToRadians(VerticalFov * 0.5)) * Aspect)));
		}
	}
	if (PC == nullptr || !bInputEnabled || bHold)
	{
		bHadMouse = false;
		return;
	}
	if (PC->WasInputKeyJustPressed(EKeys::MouseScrollUp))
	{
		Distance = FMath::Max(5.0, Distance * 0.9);
		UpdateView();
	}
	if (PC->WasInputKeyJustPressed(EKeys::MouseScrollDown))
	{
		Distance = FMath::Min(4000.0, Distance * 1.1);
		UpdateView();
	}
	float Mx = 0.f, My = 0.f;
	const bool bHasMouse = PC->GetMousePosition(Mx, My);
	const FVector2D Mouse(Mx, My);
	const FVector2D Rel = (bHasMouse && bHadMouse) ? Mouse - LastMouse : FVector2D::ZeroVector;
	LastMouse = Mouse;
	bHadMouse = bHasMouse;
	if (Rel.IsNearlyZero())
	{
		return;
	}
	const bool bRight = PC->IsInputKeyDown(EKeys::RightMouseButton);
	const bool bMiddle = PC->IsInputKeyDown(EKeys::MiddleMouseButton);
	const bool bShift = PC->IsInputKeyDown(EKeys::LeftShift) || PC->IsInputKeyDown(EKeys::RightShift);
	if (bMiddle || (bRight && bShift))
	{
		// Camera basis in the data frame: right = (cos yaw, 0, -sin yaw), back = (sin yaw, 0, cos yaw).
		const FVector Right(FMath::Cos(Yaw), 0.0, -FMath::Sin(Yaw));
		const FVector Back(FMath::Sin(Yaw), 0.0, FMath::Cos(Yaw));
		Target += (-Right * Rel.X - Back * Rel.Y) * Distance * 0.0015;
		UpdateView();
	}
	else if (bRight)
	{
		Yaw -= Rel.X * 0.005;
		Pitch = FMath::Clamp(Pitch - Rel.Y * 0.005, -1.5, -0.05);
		UpdateView();
	}
}
