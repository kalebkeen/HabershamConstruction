// Quantities: counts, square feet and linear feet of everything in an apartment, a building or the site.
//
// L (or the Quantities button) opens the list. Each element counts once; its size says how it is measured:
//   flat and level (floors, slabs, roofing, paving, ceilings)    plan area, square feet
//   flat and upright (drywall, siding, sheathing, insulation)    face area, square feet
//   long and thin (baseboard, gutters, pipe, rails, footings)    length, linear feet
//   anything else (fixtures, devices, doors, equipment)          count only
// A category is reported in the measure most of its elements take. The numbers come from the model, not
// from a takeoff checked against the drawings. "Built by this date" counts only what is in place on the
// date shown. Export writes the list to Saved/Takeoffs as a .csv a spreadsheet opens.

#include "Game/Habersham4DGameMode.h"
#include "Habersham4D.h"
#include "View/ElementsActor.h"
#include "Game/HabershamPlayerController.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"

namespace
{
	FString TakeoffStr(const TSharedPtr<FJsonObject>& O, const TCHAR* Key)
	{
		FString S;
		O->TryGetStringField(Key, S);
		return S;
	}

	constexpr double SfPerM2 = 10.7639;
	constexpr double FtPerM = 3.28084;

	/** 0 count, 1 plan area, 2 face area, 3 length; Amount in m2 or m. */
	int32 Measure(const FVector& S, bool bSheet, double& Amount)
	{
		const double W = S.X, H = S.Y, D = S.Z;
		const double Lo = FMath::Min(W, D), Hi = FMath::Max(W, D);
		if (bSheet || (H <= 0.35 * Lo && Lo > 0.25)) { Amount = W * D; return 1; }
		if (Lo <= 0.35 * H && Hi > 0.25 && H > 0.25 && Lo < 0.3) { Amount = Hi * H; return 2; }
		const double Big = FMath::Max3(W, H, D);
		const double Mid = W + H + D - Big - FMath::Min3(W, H, D);
		if (Big >= 4.0 * Mid && Big > 0.3) { Amount = Big; return 3; }
		Amount = 0.0;
		return 0;
	}
}

void AHabersham4DGameMode::ToggleTakeoff()
{
	bTakeoffOpen = !bTakeoffOpen;
	if (!bTakeoffOpen) { return; }
	// Start from where you are: the apartment you stand in, else the selected element's building, else the building filter.
	TakeoffUnit.Empty();
	TakeoffBuilding = Opts.Building;
	if (IsWalkingOrFree() && Here.Apartment >= 0 && Apartments.IsValidIndex(Here.Apartment))
	{
		TakeoffUnit = TakeoffStr(Apartments[Here.Apartment], TEXT("unit"));
		TakeoffBuilding = TakeoffStr(Apartments[Here.Apartment], TEXT("building"));
	}
	else if (IsWalkingOrFree() && !Here.Building.IsEmpty())
	{
		TakeoffBuilding = Here.Building;
	}
	else if (Engine.Selected >= 0)
	{
		TakeoffUnit = TakeoffStr(Reg->Records[Engine.Selected], TEXT("unit"));
		TakeoffBuilding = TakeoffStr(Reg->Records[Engine.Selected], TEXT("building"));
	}
	TakeoffScope = !TakeoffUnit.IsEmpty() ? 0 : !TakeoffBuilding.IsEmpty() ? 1 : 2;
	if (AHabershamPlayerController* PC = Controller())
	{
		if (PC->IsLookCaptured()) { PC->SetLookCaptured(false); }
	}
	ComputeTakeoff();
}

void AHabersham4DGameMode::SetTakeoffScope(int32 Scope)
{
	if (Scope == 0 && TakeoffUnit.IsEmpty()) { return; }
	if (Scope == 1 && TakeoffBuilding.IsEmpty()) { return; }
	TakeoffScope = Scope;
	ComputeTakeoff();
}

void AHabersham4DGameMode::SetTakeoffBuiltOnly(bool bOn)
{
	bTakeoffBuiltOnly = bOn;
	ComputeTakeoff();
}

void AHabersham4DGameMode::ComputeTakeoff()
{
	struct FAcc { int32 Count = 0; int32 Kinds[4] = { 0, 0, 0, 0 }; double Sums[4] = { 0, 0, 0, 0 }; FString Label; };
	TMap<FString, FAcc> Acc;
	for (int32 I = 0; I < Reg->Num(); ++I)
	{
		const TSharedPtr<FJsonObject>& R = Reg->Records[I];
		if (TakeoffScope <= 1 && TakeoffStr(R, TEXT("building")) != TakeoffBuilding) { continue; }
		if (TakeoffScope == 0 && TakeoffStr(R, TEXT("unit")) != TakeoffUnit) { continue; }
		if (Reg->DoorOf.Contains(I)) { continue; }     // the leaf of a patio door is not a door more
		if (Reg->Existing[I]) { continue; }   // streets and ground already there are not part of the job
		if (bTakeoffBuiltOnly && !Engine.IsBuiltAt(I, T, Opts.Mode)) { continue; }
		const FString Cat = TakeoffStr(R, TEXT("category"));
		FAcc& A = Acc.FindOrAdd(Cat);
		if (A.Label.IsEmpty()) { A.Label = Reg->CategoryLabel(I); }
		double Amount = 0.0;
		const int32 K = Measure(Reg->SizeOf(I), Reg->Sheets.Contains(I), Amount);
		A.Count++;
		A.Kinds[K]++;
		for (int32 M = 1; M < 4; ++M)   // every measure, so the category can use the one most of it takes
		{
			double Other = 0.0;
			const FVector S = Reg->SizeOf(I);
			if (M == 1) { Other = S.X * S.Z; }
			else if (M == 2) { Other = FMath::Max(S.X, S.Z) * S.Y; }
			else { Other = FMath::Max3(S.X, S.Y, S.Z); }
			A.Sums[M] += (M == K) ? Amount : Other;
		}
	}
	TakeoffRows.Reset();
	for (const TPair<FString, FAcc>& P : Acc)
	{
		const FAcc& A = P.Value;
		int32 K = 0;
		for (int32 M = 1; M < 4; ++M) { if (A.Kinds[M] > A.Kinds[K]) { K = M; } }
		FTakeoffRow Row;
		Row.Category = P.Key;
		Row.Label = A.Label;
		Row.Count = A.Count;
		if (K == 1 || K == 2) { Row.Amount = A.Sums[K] * SfPerM2; Row.Unit = TEXT("sf"); }
		else if (K == 3) { Row.Amount = A.Sums[K] * FtPerM; Row.Unit = TEXT("lf"); }
		TakeoffRows.Add(Row);
	}
	TakeoffRows.Sort([](const FTakeoffRow& A, const FTakeoffRow& B) { return A.Label < B.Label; });
	FString Scope = TakeoffScope == 0 ? FString::Printf(TEXT("Apartment %s, building %s"), *TakeoffUnit, *TakeoffBuilding)
		: TakeoffScope == 1 ? FString::Printf(TEXT("Building %s"), *TakeoffBuilding) : FString(TEXT("Whole site"));
	TakeoffTitle = Scope + (bTakeoffBuiltOnly ? TEXT(" · built by ") + FScheduleStore::ShortDate(T) : FString(TEXT(" · complete project")));
	++TakeoffSerial;
}

FString AHabersham4DGameMode::ExportTakeoff()
{
	if (TakeoffRows.Num() == 0) { ComputeTakeoff(); }
	const FString Dir = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Takeoffs"));
	IFileManager::Get().MakeDirectory(*Dir, true);
	FString Name = TakeoffScope == 0 ? TEXT("apartment_") + TakeoffUnit + TEXT("_bldg_") + TakeoffBuilding
		: TakeoffScope == 1 ? TEXT("building_") + TakeoffBuilding : FString(TEXT("site"));
	Name += (bTakeoffBuiltOnly ? TEXT("_built_") + FDateTime::FromUnixTimestamp((int64)T).ToString(TEXT("%Y-%m-%d")) : FString(TEXT("_complete")));
	const FString Path = FPaths::Combine(Dir, Name + TEXT(".csv"));
	auto Q = [](const FString& S) { return TEXT("\"") + S.Replace(TEXT("\""), TEXT("\"\"")) + TEXT("\""); };
	TArray<FString> Lines;
	Lines.Add(Q(TEXT("Habersham Row Phase 2 quantities: ") + TakeoffTitle));
	Lines.Add(Q(TEXT("From the 4D model, not a takeoff checked against the drawings. Areas: floors and slabs in plan, walls on one face.")));
	Lines.Add(TEXT("Category,Count,Quantity,Unit"));
	for (const FTakeoffRow& R : TakeoffRows)
	{
		Lines.Add(FString::Printf(TEXT("%s,%d,%s,%s"), *Q(R.Label), R.Count, R.Unit.IsEmpty() ? TEXT("") : *FString::Printf(TEXT("%.1f"), R.Amount), *R.Unit));
	}
	if (!FFileHelper::SaveStringArrayToFile(Lines, *Path))
	{
		ShowToast(TEXT("Could not write ") + Path);
		return FString();
	}
	ShowToast(TEXT("Saved ") + FPaths::ConvertRelativePathToFull(Path));
	if (!IsTesting()) { FPlatformProcess::ExploreFolder(*FPaths::ConvertRelativePathToFull(Path)); }
	return FPaths::ConvertRelativePathToFull(Path);
}
