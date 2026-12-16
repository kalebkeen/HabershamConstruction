#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class AHabersham4DGameMode;
class ISlateStyle;
template <typename OptionType> class SComboBox;

/**
 * The on-screen controls, built in code with Slate. Port of hud.gd: the left panel (title, date,
 * timeline slider, play / speed, dates, level and building filters, check boxes, stats, legend,
 * free cam / overview, the apartment picker and its options), the right panel (what is under way
 * on this date), the bottom panel (help, or what was inspected), the walk label at the top, the
 * crosshair, toasts and the FPS counter (top left, beside the left panel). Everything reads the game mode each frame and calls its actions.
 * Sizes are in Godot's pixels: the panel is scaled against Unreal's DPI curve so it looks the
 * same at any window size Godot's does.
 */
class HABERSHAM4D_API SHabershamPanels : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SHabershamPanels) {}
		SLATE_ARGUMENT(TWeakObjectPtr<AHabersham4DGameMode>, GameMode)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

private:
	TSharedRef<SWidget> LeftPanel();
	TSharedRef<SWidget> ConditionsPanel();
	TSharedRef<SWidget> WeatherControls();
	TSharedRef<SWidget> FcLegend();
	TSharedRef<SWidget> Panel(float Width, TSharedRef<SWidget> Content, TFunction<bool()> Shown);
	TSharedRef<SWidget> Label(TFunction<FString()> Text, float Px, bool bBold, FLinearColor Color = FLinearColor::White);
	TSharedRef<SWidget> Check(const FString& Text, TFunction<bool()> Get, TFunction<void(bool)> Set);
	TSharedRef<SWidget> Button(TFunction<FString()> Text, TFunction<void()> Click, TFunction<bool()> Enabled = nullptr, float MinWidth = 0.f);
	TSharedRef<SWidget> Picker(TArray<TSharedPtr<FString>>& Items, TFunction<int32()> Get, TFunction<void(int32)> Set, float Width = 0.f);
	TSharedRef<SWidget> Legend();
	TSharedRef<SWidget> Rich(TFunction<FString()> Text, float Width);
	float UiScale() const;
	static void Refocus();

	TWeakObjectPtr<AHabersham4DGameMode> GM;
	/** FPS counter: frames since FpsStart (wall clock), averaged every half second. */
	double FpsStart = 0.0;
	int32 FpsFrames = 0;
	FString FpsText = TEXT("-- FPS");
	TArray<TSharedPtr<FString>> SpeedItems;
	TArray<TSharedPtr<FString>> ModeItems;
	TArray<TSharedPtr<FString>> LevelItems;
	TArray<TSharedPtr<FString>> BuildingItems;
	TArray<TSharedPtr<FString>> ApartmentItems;
	TSharedPtr<ISlateStyle> Styles;
};
