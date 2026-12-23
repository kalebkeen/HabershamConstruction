#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class AHabersham4DGameMode;
class SWrapBox;
class SVerticalBox;
class SMultiLineEditableTextBox;

/**
 * The clipboard with the plan sheets of the element inspected (Tab; Game/GameModePlans.cpp). Covers the view
 * while it is up, so the mouse works the sheet: wheel zooms, drag moves, double-click zooms in and back out.
 * Notes on the sheets and the list of them (N) are drawn here too (Game/GameModePlanNotes.cpp).
 */
class HABERSHAM4D_API SHabershamClipboard : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SHabershamClipboard) {}
		SLATE_ARGUMENT(TWeakObjectPtr<AHabersham4DGameMode>, GameMode)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;
	// The view behind gets none of the mouse.
	virtual FReply OnMouseButtonDown(const FGeometry&, const FPointerEvent&) override { return FReply::Handled(); }
	virtual FReply OnMouseButtonUp(const FGeometry&, const FPointerEvent&) override { return FReply::Handled(); }
	virtual FReply OnMouseButtonDoubleClick(const FGeometry&, const FPointerEvent&) override { return FReply::Handled(); }
	virtual FReply OnMouseWheel(const FGeometry&, const FPointerEvent&) override { return FReply::Handled(); }

private:
	TSharedRef<SWidget> PageButton(const TCHAR* Text, TFunction<void()> Click);
	void RebuildTabs();
	TSharedRef<SWidget> NoteEditor();
	TSharedRef<SWidget> NoteList();
	void RebuildNotes();

	TWeakObjectPtr<AHabersham4DGameMode> GM;
	TSharedPtr<SWidget> Board;
	TSharedPtr<SWrapBox> Tabs;
	TSharedPtr<SMultiLineEditableTextBox> NoteBox;
	TSharedPtr<SVerticalBox> NoteRows;
	FVector2D ListSize = FVector2D(900, 600);
	int32 DraftSeen = 0;
	int32 NotesSeen = -1;
	bool bDeleteAsked = false;
	FVector2D PaperSize = FVector2D(1200, 800);
	int32 OpenSeen = 0;
	float Raise = 0.f;                     // 0 below the screen, 1 held up
};
