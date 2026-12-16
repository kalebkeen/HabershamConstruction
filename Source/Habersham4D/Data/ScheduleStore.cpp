#include "Data/ScheduleStore.h"
#include "Habersham4D.h"
#include "Misc/FileHelper.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	const TCHAR* Months[] = { TEXT("Jan"), TEXT("Feb"), TEXT("Mar"), TEXT("Apr"), TEXT("May"), TEXT("Jun"),
		TEXT("Jul"), TEXT("Aug"), TEXT("Sep"), TEXT("Oct"), TEXT("Nov"), TEXT("Dec") };

	FString Str(const TSharedPtr<FJsonObject>& O, const TCHAR* Key)
	{
		const TSharedPtr<FJsonValue> V = O->TryGetField(Key);
		if (!V.IsValid() || V->IsNull())
		{
			return FString();
		}
		if (V->Type == EJson::Number)
		{
			const double D = V->AsNumber();
			return D == FMath::FloorToDouble(D) ? FString::Printf(TEXT("%lld"), (long long)D) : FString::SanitizeFloat(D);
		}
		return V->AsString();
	}
}

double FScheduleStore::ToUnix(const FString& Value)
{
	if (Value.IsEmpty())
	{
		return std::numeric_limits<double>::quiet_NaN();
	}
	FDateTime DT;
	if (FDateTime::ParseIso8601(*Value, DT) || FDateTime::Parse(Value, DT))
	{
		return (double)DT.ToUnixTimestamp();
	}
	// A bare date (YYYY-MM-DD)
	if (FDateTime::ParseIso8601(*(Value + TEXT("T00:00:00")), DT))
	{
		return (double)DT.ToUnixTimestamp();
	}
	return std::numeric_limits<double>::quiet_NaN();
}

bool FScheduleStore::LoadFile(const FString& Path, FString& OutError)
{
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *Path))
	{
		OutError = FString::Printf(TEXT("Schedule not found: %s"), *Path);
		return false;
	}
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		OutError = FString::Printf(TEXT("Schedule is not valid JSON: %s"), *Path);
		return false;
	}
	const TSharedPtr<FJsonObject>* Project = nullptr;
	if (Root->TryGetObjectField(TEXT("project"), Project))
	{
		ProjectName = Str(*Project, TEXT("name"));
		DataDate = ToUnix(Str(*Project, TEXT("data_date")));
	}
	ActualRange = FVector2D(TNumericLimits<double>::Max(), TNumericLimits<double>::Lowest());
	BaselineRange = ActualRange;
	const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
	if (!Root->TryGetArrayField(TEXT("activities"), List))
	{
		OutError = TEXT("Schedule has no activities");
		return false;
	}
	for (const TSharedPtr<FJsonValue>& V : *List)
	{
		const TSharedPtr<FJsonObject> A = V->AsObject();
		if (!A.IsValid())
		{
			continue;
		}
		FHabershamActivity Act;
		Act.Uid = (int32)A->GetNumberField(TEXT("uid"));
		Act.Name = Str(A, TEXT("name"));
		Act.Building = Str(A, TEXT("building"));
		Act.Zone = Str(A, TEXT("zone"));
		Act.Floor = Str(A, TEXT("floor"));
		Act.TaskType = Str(A, TEXT("task_type"));
		Act.Category = Str(A, TEXT("category"));
		double Pct = 0.0;
		A->TryGetNumberField(TEXT("pct"), Pct);
		Act.Pct = Pct;
		const double S = ToUnix(Str(A, TEXT("start")));
		const double F = ToUnix(Str(A, TEXT("finish")));
		const double BS = ToUnix(Str(A, TEXT("baseline_start")));
		const double BF = ToUnix(Str(A, TEXT("baseline_finish")));
		const double AS = ToUnix(Str(A, TEXT("actual_start")));
		const double AF = ToUnix(Str(A, TEXT("actual_finish")));
		FVector2D Cur(FMath::IsNaN(AS) ? S : AS, FMath::IsNaN(AF) ? F : AF);
		FVector2D Base(FMath::IsNaN(BS) ? S : BS, FMath::IsNaN(BF) ? F : BF);
		if (Cur.Y < Cur.X) { Cur.Y = Cur.X; }
		if (Base.Y < Base.X) { Base.Y = Base.X; }
		Act.Actual = Cur;
		Act.Baseline = Base;
		Act.bHasActualFinish = !FMath::IsNaN(AF);
		for (const double T : { Cur.X, Cur.Y })
		{
			if (!FMath::IsNaN(T)) { ActualRange.X = FMath::Min(ActualRange.X, T); ActualRange.Y = FMath::Max(ActualRange.Y, T); }
		}
		for (const double T : { Base.X, Base.Y })
		{
			if (!FMath::IsNaN(T)) { BaselineRange.X = FMath::Min(BaselineRange.X, T); BaselineRange.Y = FMath::Max(BaselineRange.Y, T); }
		}
		Activities.Add(Act.Uid, MoveTemp(Act));
	}
	RangeStart = FMath::Min(ActualRange.X, BaselineRange.X);
	RangeFinish = FMath::Max(ActualRange.Y, BaselineRange.Y);
	UE_LOG(LogHabersham, Log, TEXT("Schedule: %d activities"), Activities.Num());
	return true;
}

FVector2D FScheduleStore::RangeFor(EMode Mode) const
{
	const FVector2D R = Mode == EMode::Baseline ? BaselineRange : ActualRange;
	return FVector2D(R.X - 7.0 * Day, R.Y + 7.0 * Day);
}

FVector2D FScheduleStore::Span(int32 Uid, EMode Mode) const
{
	const FHabershamActivity& A = Activities.FindChecked(Uid);
	return Mode == EMode::Baseline ? A.Baseline : A.Actual;
}

TArray<int32> FScheduleStore::InProgress(double T, EMode Mode) const
{
	TArray<int32> Out;
	for (const TPair<int32, FHabershamActivity>& P : Activities)
	{
		const FVector2D Sp = Mode == EMode::Baseline ? P.Value.Baseline : P.Value.Actual;
		const double Finish = FMath::Max(Sp.Y, Sp.X + Day * 0.5);
		if (Sp.X <= T && T < Finish)
		{
			Out.Add(P.Key);
		}
	}
	return Out;
}

FString FScheduleStore::DateText(double T)
{
	if (FMath::IsNaN(T)) { return TEXT("-"); }
	const FDateTime D = FDateTime::FromUnixTimestamp((int64)T);
	return FString::Printf(TEXT("%s %d, %d"), Months[D.GetMonth() - 1], D.GetDay(), D.GetYear());
}

FString FScheduleStore::ShortDate(double T)
{
	if (FMath::IsNaN(T)) { return TEXT("-"); }
	const FDateTime D = FDateTime::FromUnixTimestamp((int64)T);
	return FString::Printf(TEXT("%d/%d/%02d"), D.GetMonth(), D.GetDay(), D.GetYear() % 100);
}

FString FScheduleStore::IsoDate(double T)
{
	const FDateTime D = FDateTime::FromUnixTimestamp((int64)T);
	return FString::Printf(TEXT("%04d-%02d-%02d"), D.GetYear(), D.GetMonth(), D.GetDay());
}
