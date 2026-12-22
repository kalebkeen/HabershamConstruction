// Bug notes after Shift+I: the corner list of this session's notes and what Claude is doing with each,
// read from bug_reports/shot_<stamp>.status.json (written by Scripts/bugwatch), and F5, which loads the
// job data again so a fix shows without closing the simulator.
// Design: docs/superpowers/specs/2026-12-17-bug-notes-design.md
#include "Game/Habersham4DGameMode.h"
#include "Habersham4D.h"
#include "Game/HabershamPlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"

FString AHabersham4DGameMode::BugStateLabel(const FString& State)
{
	if (State == TEXT("waiting")) { return TEXT("Waiting for Claude"); }
	if (State == TEXT("working")) { return TEXT("Claude is working on it"); }
	if (State == TEXT("fixed")) { return TEXT("Fixed: press F5 to see it"); }
	if (State == TEXT("fixed_restart")) { return TEXT("Fixed: run build.bat, then start again"); }
	if (State == TEXT("needs_you")) { return TEXT("Needs you"); }
	return TEXT("Sent: start Scripts\\bugwatch.bat if nothing happens");
}

void AHabersham4DGameMode::PollBugStatus()
{
	bool bChanged = false;
	for (FBugRow& R : BugRows)
	{
		if (R.State == TEXT("fixed") || R.State == TEXT("fixed_restart") || R.State == TEXT("needs_you")) { continue; }   // done
		FString Json;
		TSharedPtr<FJsonObject> S;
		if (!FFileHelper::LoadFileToString(Json, *(R.Base + TEXT(".status.json")))
			|| !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), S) || !S.IsValid())
		{
			continue;   // not started yet, or being written
		}
		FString State, Summary;
		S->TryGetStringField(TEXT("state"), State);
		S->TryGetStringField(TEXT("summary"), Summary);
		if (State == R.State && Summary == R.Summary) { continue; }
		R.State = State;
		R.Summary = Summary;
		bChanged = true;
		if (State == TEXT("fixed") || State == TEXT("fixed_restart") || State == TEXT("needs_you"))
		{
			ShowToast(FString::Printf(TEXT("Claude: %s"), *(Summary.IsEmpty() ? BugStateLabel(State) : Summary)));
		}
	}
	if (bChanged) { ++BugSerial; }
}

void AHabersham4DGameMode::TickBugStatus(float DeltaSeconds)
{
	if (BugRows.Num() == 0) { return; }
	BugPollLeft -= DeltaSeconds;
	if (BugPollLeft > 0.0) { return; }
	BugPollLeft = 2.0;
	PollBugStatus();
}

FString AHabersham4DGameMode::ReloadCommandLine(const FString& Original, const FString& Repro)
{
	// Split on spaces outside quotes, so a quoted project path stays one piece.
	TArray<FString> Parts;
	FString Cur;
	bool bQuoted = false;
	for (const TCHAR C : Original)
	{
		if (C == TEXT('"')) { bQuoted = !bQuoted; }
		if (C == TEXT(' ') && !bQuoted)
		{
			if (!Cur.IsEmpty()) { Parts.Add(Cur); Cur.Reset(); }
			continue;
		}
		Cur.AppendChar(C);
	}
	if (!Cur.IsEmpty()) { Parts.Add(Cur); }
	// The view and the date come from Repro; a test or screenshot run must not start again.
	static const TCHAR* Drop[] = { TEXT("date="), TEXT("fly="), TEXT("orbit="), TEXT("walk="), TEXT("at="), TEXT("yaw="), TEXT("pitch="),
		TEXT("level="), TEXT("building="), TEXT("test="), TEXT("screenshot="), TEXT("shotlist="), TEXT("out="), TEXT("step=") };
	static const TCHAR* DropFlags[] = { TEXT("overview"), TEXT("bug-shot"), TEXT("baseline") };
	TArray<FString> Kept;
	for (const FString& P : Parts)
	{
		FString Key = P;
		while (Key.StartsWith(TEXT("-"))) { Key.RightChopInline(1); }
		bool bDrop = false;
		for (const TCHAR* D : Drop) { bDrop |= P.StartsWith(TEXT("-")) && Key.StartsWith(D, ESearchCase::IgnoreCase); }
		for (const TCHAR* D : DropFlags) { bDrop |= P.StartsWith(TEXT("-")) && Key.Equals(D, ESearchCase::IgnoreCase); }
		if (!bDrop) { Kept.Add(P); }
	}
	const FString Extra = Repro.TrimStartAndEnd();
	if (!Extra.IsEmpty()) { Kept.Add(Extra); }
	return FString::Join(Kept, TEXT(" "));
}

void AHabersham4DGameMode::ReloadScene()
{
	if (bNoteOpen || !bReady) { return; }
	StopRounds();
	if (bColorOpen) { CloseColor(); }   // saves picked colors, which load again with the data
	// Same date, same view: the repro arguments a bug shot writes.
	const TSharedPtr<FJsonObject> Info = BugShotInfo();
	FString Repro;
	if (!Info->TryGetStringField(TEXT("repro_args_walk"), Repro)) { Info->TryGetStringField(TEXT("repro_args"), Repro); }
	if (Repro.Contains(TEXT("-walk=")) && !Opts.Level.IsEmpty()) { Repro += TEXT(" -level=") + Opts.Level; }
	if (!Opts.Building.IsEmpty()) { Repro += TEXT(" -building=") + Opts.Building; }
	if (Opts.Mode == FScheduleStore::EMode::Baseline) { Repro += TEXT(" -baseline"); }
	static const FString Original = FCommandLine::Get();   // the first reload keeps the launch arguments
	const FString Cmd = ReloadCommandLine(Original, Repro);
	UE_LOG(LogHabersham, Log, TEXT("Reloading the scene: %s"), *Repro);
	FCommandLine::Set(*Cmd);
	ShowToast(TEXT("Reloading the job data..."));
	UGameplayStatics::OpenLevel(this, FName(*UGameplayStatics::GetCurrentLevelName(this)));
}
