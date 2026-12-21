// Footstep sounds while walking. The sounds are a Fab pack that is not in the GitHub repository
// (Content/Essential_Foosteps_SK, see ASSET_SOURCES.md): without it walking is silent and nothing else changes.
#include "Game/Habersham4DGameMode.h"
#include "Habersham4D.h"
#include "Data/HabershamCoords.h"
#include "View/ElementsActor.h"
#include "Pawns/WalkPawn.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Sound/SoundBase.h"

namespace
{
	/** What each kind of floor sounds like. Anything else underfoot is the ground itself: dirt, with or without sod. */
	const TMap<FString, FString> StepSurfaces = {
		{ TEXT("gravel_parking"), TEXT("Gravel") }, { TEXT("yard_gravel"), TEXT("Gravel") }, { TEXT("sub_base"), TEXT("Gravel") },
		{ TEXT("slab"), TEXT("Concrete") }, { TEXT("patio_slab"), TEXT("Concrete") }, { TEXT("struct_slab"), TEXT("Concrete") }, { TEXT("sidewalks"), TEXT("Concrete") },
		{ TEXT("condenser_pad"), TEXT("Concrete") }, { TEXT("paving"), TEXT("Concrete") }, { TEXT("existing_paving"), TEXT("Concrete") }, { TEXT("gypcrete"), TEXT("Concrete") },
		{ TEXT("floor_framing"), TEXT("Wood") }, { TEXT("balcony"), TEXT("Wood") }, { TEXT("floor_finish"), TEXT("Wood") },
		{ TEXT("carpet"), TEXT("Carpet") },       // the pack has no carpet: the wood steps, much quieter
		{ TEXT("stairs"), TEXT("Metal") },        // steel treads (A5.7)
		{ TEXT("mulch"), TEXT("Leaves") },        // pine straw
		{ TEXT("building_pad"), TEXT("Dirt") } };

	FString CategoryOf(const TSharedPtr<FJsonObject>& R)
	{
		FString S;
		R->TryGetStringField(TEXT("category"), S);
		return S;
	}
}

void AHabersham4DGameMode::BuildSteps()
{
	for (int32 I = 0; I < Reg->Num(); ++I)
	{
		if (StepSurfaces.Contains(CategoryOf(Reg->Records[I]))) { StepFloors.Add(I); }
	}
	GConfig->GetBool(TEXT("Habersham4D"), TEXT("Footsteps"), bFootsteps, GGameUserSettingsIni);
	// Pack folder and file names, 8 boots-walking takes each.
	const TPair<FString, FString> Packs[] = { { TEXT("Gravel"), TEXT("Gravel") }, { TEXT("Concrete"), TEXT("Concrete") }, { TEXT("Wood"), TEXT("Wood") },
		{ TEXT("Metal"), TEXT("Metal") }, { TEXT("Dirt"), TEXT("Dirt") }, { TEXT("Leaves"), TEXT("FootstepLeaves") } };
	for (const auto& P : Packs)
	{
		for (int32 K = 1; K <= 8; ++K)
		{
			const FString Name = FString::Printf(TEXT("Footstep_%s_Boots_Walk_%d"), *P.Value, K);
			const FString Package = FString::Printf(TEXT("/Game/Essential_Foosteps_SK/WAV/%s/%s"), *P.Key, *Name);
			if (!FPackageName::DoesPackageExist(Package)) { continue; }
			if (USoundBase* S = LoadObject<USoundBase>(nullptr, *(Package + TEXT(".") + Name)))
			{
				StepSounds.Add(S);
				StepTakes.FindOrAdd(P.Key).Add(S);
			}
		}
	}
	if (StepSounds.Num() > 0) { UE_LOG(LogHabersham, Log, TEXT("Footsteps: %d sounds"), StepSounds.Num()); }
	else { UE_LOG(LogHabersham, Log, TEXT("Footsteps: the sound pack is not installed, walking is silent")); }
	Walker->OnStep = [this](bool bRunning) { FootStep(bRunning); };
}

void AHabersham4DGameMode::SetFootsteps(bool bOn)
{
	bFootsteps = bOn;
	GConfig->SetBool(TEXT("Habersham4D"), TEXT("Footsteps"), bOn, GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
}

FString AHabersham4DGameMode::SurfaceUnder(const FVector& Feet, FString* OutCategory) const
{
	const int32 I = Reg->FloorUnder(Feet, StepFloors);
	const FString Cat = I >= 0 ? CategoryOf(Reg->Records[I]) : FString(TEXT("ground"));
	if (OutCategory) { *OutCategory = Cat; }
	const FString* S = StepSurfaces.Find(Cat);
	return S ? *S : FString(TEXT("Dirt"));
}

void AHabersham4DGameMode::FootStep(bool bRunning)
{
	if (!bFootsteps) { return; }
	const FVector Feet = Walker->FeetPosition();
	StepSurface = SurfaceUnder(Feet, &StepCategory);
	++StepCount;
	const bool bCarpet = StepSurface == TEXT("Carpet");
	UAudioComponent* Playing = nullptr;
	if (const TArray<USoundBase*>* Takes = StepTakes.Find(bCarpet ? FString(TEXT("Wood")) : StepSurface))
	{
		// Never the same take twice in a row.
		int32 K = FMath::RandHelper(Takes->Num());
		if (Takes->Num() > 1 && (*Takes)[K] == LastStep) { K = (K + 1) % Takes->Num(); }
		LastStep = (*Takes)[K];
		const float Volume = (bRunning ? 0.65f : 0.45f) * (bCarpet ? 0.3f : 1.0f) * FMath::FRandRange(0.85f, 1.15f);
		Playing = UGameplayStatics::SpawnSound2D(this, LastStep, Volume, FMath::FRandRange(0.94f, 1.06f));
	}
	static const bool bLog = FParse::Param(FCommandLine::Get(), TEXT("walklog")) || IsTesting();
	if (bLog)
	{
		UE_LOG(LogHabersham, Display, TEXT("  step %d: %s on %s at (%.1f, %.2f, %.1f)%s, %s"), StepCount, *StepSurface, *StepCategory, Feet.X, Feet.Y, Feet.Z,
			bRunning ? TEXT(" hurrying") : TEXT(""), Playing ? *LastStep->GetName() : TEXT("no sound"));
	}
}

// ---------------------------------------------------------------- test.bat steps

void AHabersham4DGameMode::TestSteps()
{
	// Stands the walker on one floor of each kind and walks: the step heard must fit the floor. Then no steps
	// when muted, flying or pushing nothing. Passes without the sound pack too (the floors are still told apart).
	struct FCase { const TCHAR* Category; const TCHAR* Surface; bool bFraming; };
	static const FCase Cases[] = {
		{ TEXT("floor_framing"), TEXT("Wood"), true }, { TEXT("gravel_parking"), TEXT("Gravel"), false }, { TEXT("sidewalks"), TEXT("Concrete"), false },
		{ TEXT("patio_slab"), TEXT("Concrete"), false }, { TEXT("existing_paving"), TEXT("Concrete"), false }, { TEXT("floor_finish"), TEXT("Wood"), false },
		{ TEXT("carpet"), TEXT("Carpet"), false }, { TEXT("stairs"), TEXT("Metal"), false }, { TEXT("mulch"), TEXT("Leaves"), false } };
	static int32 Case = 0, Before = 0;
	static bool bWasOn = true;
	switch (TestStep)
	{
	case 0:
	{
		bWasOn = bFootsteps;
		bFootsteps = true;
		UE_LOG(LogHabersham, Display, TEXT("  %d footstep sounds loaded"), StepSounds.Num());
		Check(StepSounds.Num() == 48 || StepSounds.Num() == 0, TEXT("the whole sound pack is there, or none of it"));
		// A day with the upper decks down and no topping on them yet.
		auto Shown = [this](const TCHAR* C) { for (const int32 I : StepFloors) { if (Reg->IsVisibleRecord(I) && CategoryOf(Reg->Records[I]) == C) { return true; } } return false; };
		for (T = T0; T < T1; T += 7.0 * FScheduleStore::Day)
		{
			Refresh();
			if (Shown(TEXT("floor_framing"))) { break; }
		}
		TestStep = 1;
		break;
	}
	case 1:
	{
		if (Case >= UE_ARRAY_COUNT(Cases)) { TestStep = 3; return; }
		if (!Cases[Case].bFraming && T != T1) { T = T1; Refresh(); }
		// The biggest floor of that kind that is on top where its middle is.
		FVector Best = FVector::ZeroVector;
		double Area = 0.0;
		for (const int32 I : StepFloors)
		{
			if (!Reg->IsVisibleRecord(I) || CategoryOf(Reg->Records[I]) != Cases[Case].Category) { continue; }
			FVector P;
			const double A = Reg->TopSpot(I, P);
			FString Cat;
			if (A > Area && SurfaceUnder(P, &Cat) == Cases[Case].Surface && Cat == Cases[Case].Category) { Area = A; Best = P; }
		}
		if (Area <= 0.0) { Check(false, FString::Printf(TEXT("a %s to walk on"), Cases[Case].Category)); ++Case; return; }
		if (Case == 0 || Case == 1) { EnterWalk(0, false); }   // builds the collision for the date
		if (FString(Cases[Case].Category) == TEXT("stairs"))   // from the lowest tread, up the flight
		{
			auto Tread = [this](int32 I) { return Reg->IsVisibleRecord(I) && CategoryOf(Reg->Records[I]) == TEXT("stairs") && Reg->SizeOf(I).Y < 0.06; };
			int32 Low = -1, Next = -1;
			for (const int32 I : StepFloors) { if (Tread(I) && (Low < 0 || Reg->CenterOf(I).Y < Reg->CenterOf(Low).Y)) { Low = I; } }
			for (const int32 I : StepFloors)
			{
				if (Tread(I) && Reg->CenterOf(I).Y > Reg->CenterOf(Low).Y + 0.05 && FVector::Dist(Reg->CenterOf(I), Reg->CenterOf(Low)) < 0.5) { Next = I; }
			}
			if (Next < 0) { Check(false, TEXT("a flight of stairs to climb")); ++Case; return; }
			Reg->TopSpot(Low, Best);
			const FVector D = Reg->CenterOf(Next) - Reg->CenterOf(Low);
			Walker->TurnTo(FMath::RadiansToDegrees(FMath::Atan2(-D.X, -D.Z)), 0.0);
		}
		Walker->SetFeetPosition(Best + FVector(0.0, 0.05, 0.0));
		Before = StepCount;
		StepSurface.Empty();
		TestKey(EKeys::W, true);
		TestStep = 2;
		TestWait = 50;
		break;
	}
	case 2:
		TestKey(EKeys::W, false);
		Check(StepCount > Before && StepSurface == Cases[Case].Surface, FString::Printf(TEXT("%s sounds like %s (heard: %s on %s, %d steps)"), Cases[Case].Category, Cases[Case].Surface, *StepSurface, *StepCategory, StepCount - Before));
		++Case;
		TestStep = 1;
		break;
	case 3:
		EnterWalk(0, false);
		bFootsteps = false;
		Before = StepCount;
		TestKey(EKeys::W, true);
		TestStep = 4;
		TestWait = 60;
		break;
	case 4:
		Check(StepCount == Before, TEXT("muted: no steps"));
		bFootsteps = true;
		TestKey(EKeys::W, false);
		TestTap(EKeys::V);
		TestStep = 5;
		TestWait = 5;
		break;
	case 5:
		Before = StepCount;
		TestKey(EKeys::W, true);
		TestStep = 6;
		TestWait = 60;
		break;
	default:
		TestKey(EKeys::W, false);
		Check(Walker->bFlying && StepCount == Before, TEXT("flying: no steps"));
		bFootsteps = bWasOn;
		EndTest(TestFailures == 0);
		break;
	}
}
