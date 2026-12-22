#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "HabershamHUD.generated.h"

class SHabershamPanels;
class SHabershamTools;

/** Puts the Slate panels (SHabershamPanels, the port of hud.gd) over the game viewport. */
UCLASS()
class HABERSHAM4D_API AHabershamHUD : public AHUD
{
	GENERATED_BODY()

public:
	AHabershamHUD();
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	TSharedPtr<SHabershamPanels> Panels;
	TSharedPtr<SHabershamTools> Tools;
	TSharedPtr<class SHabershamClipboard> Clipboard;
	TSharedPtr<class SHabershamZombieOverlay> Zombies;
};
