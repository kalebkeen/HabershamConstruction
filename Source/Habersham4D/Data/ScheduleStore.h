#pragma once

#include "CoreMinimal.h"
#include <limits>

/** One MS Project activity, with its current (actual) and baseline spans in Unix seconds. */
struct FHabershamActivity
{
	int32 Uid = 0;
	FString Name;
	FString Building;
	FString Zone;
	FString Floor;
	FString TaskType;
	FString Category;
	double Pct = 0.0;
	FVector2D Actual = FVector2D::ZeroVector;
	FVector2D Baseline = FVector2D::ZeroVector;
	bool bHasActualFinish = false;
};

/**
 * Loads schedule.json (exported from MS Project) and answers date questions by UniqueID.
 * "Actual" mode uses actual dates where they exist and the current schedule dates elsewhere;
 * "Baseline" mode uses baseline dates. Port of schedule_store.gd.
 */
class FScheduleStore
{
public:
	enum class EMode : uint8 { Actual = 0, Baseline = 1 };

	static constexpr double Day = 86400.0;

	FString ProjectName;
	TMap<int32, FHabershamActivity> Activities;
	double RangeStart = TNumericLimits<double>::Max();
	double RangeFinish = TNumericLimits<double>::Lowest();
	FVector2D ActualRange;
	FVector2D BaselineRange;
	double DataDate = std::numeric_limits<double>::quiet_NaN();

	bool LoadFile(const FString& Path, FString& OutError);

	/** Timeline range for a mode, padded by a week on each side. */
	FVector2D RangeFor(EMode Mode) const;
	FVector2D Span(int32 Uid, EMode Mode) const;
	bool Has(int32 Uid) const { return Activities.Contains(Uid); }
	/** Activities under way on date T. Zero-length ones count for the day they fall on. */
	TArray<int32> InProgress(double T, EMode Mode) const;

	static double ToUnix(const FString& Value);
	static FString DateText(double T);
	static FString ShortDate(double T);
	static FString IsoDate(double T);
};
