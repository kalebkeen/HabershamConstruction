#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "HabershamPlayerController.generated.h"

/**
 * Keeps the mouse cursor visible and free for the panels (orbit, or Esc in free cam), or hides
 * and captures it for mouse look (free cam and walk). The pawns and the game mode read keys from here.
 */
UCLASS()
class HABERSHAM4D_API AHabershamPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	AHabershamPlayerController();
	virtual void BeginPlay() override;

	void SetLookCaptured(bool bOn);
	bool IsLookCaptured() const { return bLookCaptured; }

private:
	bool bLookCaptured = false;
};
