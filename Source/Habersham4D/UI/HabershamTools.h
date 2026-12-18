#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class AHabersham4DGameMode;
class SVerticalBox;
class SEditableTextBox;

/**
 * The tool windows over the view, beside the main panels (SHabershamPanels): the color picker (P, or
 * Change color on a clicked element), the quantities list (L) and the security camera label (Z), plus a
 * bug note box (after Shift+I) with the list of this session's notes, and a small toolbar at the bottom of the screen with buttons for the same. Reads the game mode each frame and
 * calls its actions. Sizes are in Godot's pixels, scaled like the main panels.
 */
class HABERSHAM4D_API SHabershamTools : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SHabershamTools) {}
		SLATE_ARGUMENT(TWeakObjectPtr<AHabersham4DGameMode>, GameMode)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

private:
	TSharedRef<SWidget> ColorWindow();
	TSharedRef<SWidget> TakeoffWindow();
	TSharedRef<SWidget> CameraBar();
	TSharedRef<SWidget> NoteWindow();
	TSharedRef<SWidget> BugList();
	void RebuildBugs();
	TSharedRef<SWidget> Toolbar();
	TSharedRef<SWidget> Window(float Width, TSharedRef<SWidget> Content, TFunction<bool()> Shown);
	TSharedRef<SWidget> Button(TFunction<FString()> Text, TFunction<void()> Click, TFunction<bool()> Enabled = nullptr, TFunction<bool()> Lit = nullptr);
	TSharedRef<SWidget> HsvSlider(int32 Channel);
	void SetHsv(const FLinearColor& Hsv);
	void RebuildRows();
	float UiScale() const;
	static void Refocus();

	TWeakObjectPtr<AHabersham4DGameMode> GM;
	TSharedPtr<SVerticalBox> Rows;
	int32 RowsSerial = -1;
	TSharedPtr<SEditableTextBox> NoteBox;
	int32 NoteSerialSeen = 0;
	bool bNoteWantsFocus = false;          // the box takes the keys once it is on screen
	TSharedPtr<SVerticalBox> Bugs;
	int32 BugsSerial = -1;
};
