#include "UI/HabershamHUD.h"
#include "UI/HabershamPanels.h"
#include "UI/HabershamTools.h"
#include "UI/HabershamClipboard.h"
#include "UI/HabershamZombieOverlay.h"
#include "Game/Habersham4DGameMode.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"

AHabershamHUD::AHabershamHUD()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bTickEvenWhenPaused = true;
}

void AHabershamHUD::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (Panels.IsValid()) { return; }
	// Made once the game mode has loaded the data, so the pickers have their lists.
	AHabersham4DGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AHabersham4DGameMode>() : nullptr;
	if (GM && (!GM->Title.IsEmpty() || !GM->LoadError.IsEmpty()) && GEngine && GEngine->GameViewport)
	{
		Panels = SNew(SHabershamPanels).GameMode(GM);
		GEngine->GameViewport->AddViewportWidgetContent(Panels.ToSharedRef(), 10);
		Zombies = SNew(SHabershamZombieOverlay).GameMode(GM);
		GEngine->GameViewport->AddViewportWidgetContent(Zombies.ToSharedRef(), 5);   // under the panels
		Tools = SNew(SHabershamTools).GameMode(GM);
		Tools->SetVisibility(EVisibility::SelfHitTestInvisible);   // clicks pass through to the panels and the view
		GEngine->GameViewport->AddViewportWidgetContent(Tools.ToSharedRef(), 11);
		Clipboard = SNew(SHabershamClipboard).GameMode(GM);
		GEngine->GameViewport->AddViewportWidgetContent(Clipboard.ToSharedRef(), 12);
	}
}

void AHabershamHUD::EndPlay(const EEndPlayReason::Type Reason)
{
	if (Panels.IsValid() && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(Panels.ToSharedRef());
		if (Tools.IsValid()) { GEngine->GameViewport->RemoveViewportWidgetContent(Tools.ToSharedRef()); }
		if (Zombies.IsValid()) { GEngine->GameViewport->RemoveViewportWidgetContent(Zombies.ToSharedRef()); }
		if (Clipboard.IsValid()) { GEngine->GameViewport->RemoveViewportWidgetContent(Clipboard.ToSharedRef()); }
	}
	Panels.Reset();
	Tools.Reset();
	Clipboard.Reset();
	Zombies.Reset();
	Super::EndPlay(Reason);
}
