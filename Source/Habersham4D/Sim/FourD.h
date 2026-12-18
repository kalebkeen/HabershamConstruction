#pragma once

#include "CoreMinimal.h"
#include "Data/ScheduleStore.h"

class AHabershamElements;

/** View options the panels and the command line set. */
struct FHabershamOptions
{
	FScheduleStore::EMode Mode = FScheduleStore::EMode::Actual;
	bool bShowSkin = true;
	bool bHideWalls = false;      // walls and finishes off so the MEP systems show
	bool bHideGround = false;     // ground, paving and slabs off so the buried utilities show
	bool bVariance = false;
	bool bShowUnlinked = false;
	FString Level;
	FString Building;
	bool bKeepCeilings = false;   // walk mode keeps ceilings even with a level isolated
};

struct FHabershamStats
{
	int32 Built = 0;
	int32 InProgress = 0;
	int32 Behind = 0;
	int32 NotStarted = 0;
	int32 Unlinked = 0;
};

/**
 * Decides what each element looks like on a given date: hidden, in progress, built or finished.
 * Port of four_d.gd. Build links reveal an element; when one activity covers many elements, each
 * element appears at its own point in the activity ("seq", 0 to 1) so the work sweeps across the
 * building. Finish links recolor an element once that activity is done. Ceilings are cut away
 * whenever the skin is hidden or one level is isolated. Temporary records (scaffolding, cranes,
 * equipment) show only while their activities run. Dates are worked out once in Setup().
 */
class FFourD
{
public:
	/** A hex color (sRGB) as a linear color, as Godot decodes its element colors. */
	static FLinearColor GodotColor(const FString& Hex);
	static const FLinearColor InProgressColor;
	static const FLinearColor BehindColor;
	static const FLinearColor OnTimeColor;
	static const FLinearColor GhostColor;
	static const FLinearColor SelectedColor;
	static constexpr double LateTolerance = 86400.0;

	int32 Selected = -1;
	/** Colors picked in the viewer (P / Change color), by record: they replace the planned color once
	 *  the record is built or finished. Saved in user_colors.json beside the data. */
	TMap<int32, FLinearColor> UserColors;
	/** True when record I is in place on date T (existing work, or a build link that has started). */
	bool IsBuiltAt(int32 I, double T, FScheduleStore::EMode Mode) const;

	void Setup(const FScheduleStore* InStore, AHabershamElements* InReg);
	bool IsLinked(int32 I) const { return Linked[I] != 0; }
	FHabershamStats Apply(double T, const FHabershamOptions& O);

private:
	struct FPaint { double FinishActual; double FinishBaseline; FLinearColor Color; };

	const FScheduleStore* Store = nullptr;
	AHabershamElements* Reg = nullptr;
	TArray<uint8> Linked;
	TArray<double> Reveal[2];
	TArray<double> Finish[2];
	TArray<double> BaseFinish;
	TMap<int32, TArray<FPaint>> Paint;
};
