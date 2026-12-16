#include "Game/HabershamPlayerController.h"
#include "Framework/Application/SlateApplication.h"

AHabershamPlayerController::AHabershamPlayerController()
{
	bShowMouseCursor = true;
	bEnableClickEvents = false;
}

void AHabershamPlayerController::BeginPlay()
{
	Super::BeginPlay();
	SetLookCaptured(false);
}

void AHabershamPlayerController::SetLookCaptured(bool bOn)
{
	bLookCaptured = bOn;
	if (bOn)
	{
		FInputModeGameOnly Mode;
		Mode.SetConsumeCaptureMouseDown(true);
		SetInputMode(Mode);
		bShowMouseCursor = false;
	}
	else
	{
		FInputModeGameAndUI Mode;
		Mode.SetHideCursorDuringCapture(false);
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		SetInputMode(Mode);
		bShowMouseCursor = true;
	}
}
