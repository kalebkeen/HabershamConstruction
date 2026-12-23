// Notes on the plan sheets. With the clipboard up (Tab, GameModePlans.cpp) a right click on the sheet, or "Add a
// note" and then a click, starts a note at that spot. Enter saves it, Shift+Enter starts a new line, Esc drops it.
// A click on a note opens it to change or delete. N lists every note with its sheet, anywhere but in a cart; a click
// in the list opens the sheet there. UI/HabershamClipboard draws all of it.
//
// They are kept in Documents\Habersham Simulator\plan_notes.json: outside the program's own folder, which a new
// version replaces. The place on the sheet is kept as a part of its width and height, with the sheet's number and
// set, so a note stays put when a newer plan set has the same sheet. A note whose sheet is gone stays in the list.
// Every change reads the file again first, so two simulators open at once do not lose each other's notes.
// -plannotes=<file> uses another file. A test (-test=) never touches the real one.

#include "Game/Habersham4DGameMode.h"
#include "Habersham4D.h"
#include "Game/HabershamPlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/CommandLine.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonWriter.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	const TCHAR* const NotesSubject = TEXT("Sheets with notes");

	FString NoteStr(const TSharedPtr<FJsonObject>& O, const TCHAR* Key)
	{
		FString S;
		O->TryGetStringField(Key, S);
		return S;
	}

	FString NoteNow() { return FDateTime::Now().ToString(TEXT("%Y-%m-%d %H:%M")); }
}

FString AHabersham4DGameMode::PlanNotesPath() const
{
	FString Arg;
	if (FParse::Value(FCommandLine::Get(), TEXT("plannotes="), Arg)) { return FPaths::ConvertRelativePathToFull(FPaths::LaunchDir(), Arg); }
	if (FParse::Value(FCommandLine::Get(), TEXT("test="), Arg))
	{
		return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("plan_notes_test.json")));
	}
	return FPaths::Combine(FPlatformProcess::UserDir(), TEXT("Habersham Simulator"), TEXT("plan_notes.json"));
}

/** False when the file is there but cannot be read: then nothing may be written over it. */
bool AHabersham4DGameMode::LoadPlanNotes()
{
	const FString Path = PlanNotesPath();
	if (!FPaths::FileExists(Path))
	{
		PlanNotes.Reset();
		++PlanNotesSerial;
		return true;
	}
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *Path))
	{
		UE_LOG(LogHabersham, Warning, TEXT("Could not open the plan notes %s"), *Path);
		return false;
	}
	TSharedPtr<FJsonObject> Root;
	const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid() || !Root->TryGetArrayField(TEXT("notes"), List))
	{
		// Damaged: set aside, never written over.
		const FString Aside = FPaths::GetBaseFilename(Path, false) + TEXT("_unreadable_") + FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S")) + TEXT(".json");
		UE_LOG(LogHabersham, Warning, TEXT("The plan notes %s are damaged; kept as %s"), *Path, *Aside);
		if (!IFileManager::Get().Move(*Aside, *Path, false)) { return false; }
		ShowToast(TEXT("The plan notes file was damaged. It is kept as ") + Aside);
		PlanNotes.Reset();
		++PlanNotesSerial;
		return true;
	}
	PlanNotes.Reset();
	for (const TSharedPtr<FJsonValue>& V : *List)
	{
		const TSharedPtr<FJsonObject>* O = nullptr;
		if (!V.IsValid() || !V->TryGetObject(O)) { continue; }
		FPlanNote N;
		N.Id = NoteStr(*O, TEXT("id"));
		N.Sheet = NoteStr(*O, TEXT("sheet"));
		N.Set = NoteStr(*O, TEXT("set"));
		N.Title = NoteStr(*O, TEXT("title"));
		N.Text = NoteStr(*O, TEXT("text"));
		N.Subject = NoteStr(*O, TEXT("looking_at"));
		N.Written = NoteStr(*O, TEXT("written"));
		N.Changed = NoteStr(*O, TEXT("changed"));
		double X = 0.5, Y = 0.5;
		(*O)->TryGetNumberField(TEXT("x"), X);
		(*O)->TryGetNumberField(TEXT("y"), Y);
		N.At = FVector2D(FMath::Clamp(X, 0.0, 1.0), FMath::Clamp(Y, 0.0, 1.0));
		if (N.Id.IsEmpty()) { N.Id = FGuid::NewGuid().ToString(); }
		PlanNotes.Add(N);
	}
	SortPlanNotes();
	++PlanNotesSerial;
	return true;
}

/** In the order of the plan set, and on a sheet in the order written. Notes without a sheet come last. */
void AHabersham4DGameMode::SortPlanNotes()
{
	PlanNotes.StableSort([this](const FPlanNote& A, const FPlanNote& B)
	{
		const int32 Ia = SheetOfNote(A), Ib = SheetOfNote(B);
		if (Ia != Ib) { return (uint32)Ia < (uint32)Ib; }   // -1 is the largest
		return A.Written < B.Written;
	});
}

bool AHabersham4DGameMode::SavePlanNotes() const
{
	TArray<TSharedPtr<FJsonValue>> List;
	for (const FPlanNote& N : PlanNotes)
	{
		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetStringField(TEXT("id"), N.Id);
		O->SetStringField(TEXT("sheet"), N.Sheet);
		O->SetStringField(TEXT("set"), N.Set);
		O->SetStringField(TEXT("title"), N.Title);
		O->SetNumberField(TEXT("x"), N.At.X);
		O->SetNumberField(TEXT("y"), N.At.Y);
		O->SetStringField(TEXT("text"), N.Text);
		O->SetStringField(TEXT("looking_at"), N.Subject);
		O->SetStringField(TEXT("written"), N.Written);
		O->SetStringField(TEXT("changed"), N.Changed);
		List.Add(MakeShared<FJsonValueObject>(O));
	}
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("about"), TEXT("Notes typed on the plan sheets in the Habersham simulator. x and y are parts of the sheet's width and height from its top left corner."));
	Root->SetArrayField(TEXT("notes"), List);
	FString Text;
	FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&Text));
	const FString Path = PlanNotesPath(), Tmp = Path + TEXT(".tmp");
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
	// Written beside it and moved over: a crash halfway never leaves half a file.
	return FFileHelper::SaveStringToFile(Text, *Tmp, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)
		&& IFileManager::Get().Move(*Path, *Tmp, true, true);
}

/** Reads the file, makes the change and writes it. When any of it fails the notes are as they were. */
bool AHabersham4DGameMode::ChangePlanNotes(TFunctionRef<void()> Change)
{
	const TArray<FPlanNote> Before = PlanNotes;
	if (LoadPlanNotes())
	{
		Change();
		SortPlanNotes();
		++PlanNotesSerial;
		if (SavePlanNotes()) { return true; }
	}
	PlanNotes = Before;
	++PlanNotesSerial;
	UE_LOG(LogHabersham, Warning, TEXT("Could not save the plan notes to %s"), *PlanNotesPath());
	ShowToast(TEXT("Could not save the note to ") + PlanNotesPath());
	return false;
}

int32 AHabersham4DGameMode::SheetOfNote(const FPlanNote& Note) const
{
	const int32* I = PlanLookup.Find(Note.Sheet + TEXT("|") + Note.Set);
	return I ? *I : INDEX_NONE;
}

TArray<int32> AHabersham4DGameMode::NotesOnSheet() const
{
	TArray<int32> Out;
	if (!PlanList.IsValidIndex(PlanAt)) { return Out; }
	for (int32 I = 0; I < PlanNotes.Num(); ++I) { if (SheetOfNote(PlanNotes[I]) == PlanList[PlanAt]) { Out.Add(I); } }
	return Out;
}

void AHabersham4DGameMode::BeginPlanNote(const FVector2D& At)
{
	if (!CommitPlanNote() || PlanShown() == nullptr) { return; }
	PlanNoteId.Empty();
	PlanNoteAt = FVector2D(FMath::Clamp(At.X, 0.0, 1.0), FMath::Clamp(At.Y, 0.0, 1.0));
	PlanDraft.Empty();
	bPlanNoteOpen = true;
	bPlanPlacing = false;
	++PlanDraftSerial;
}

void AHabersham4DGameMode::EditPlanNote(const FString& Id)
{
	if (!CommitPlanNote()) { return; }
	const FPlanNote* N = PlanNotes.FindByPredicate([&Id](const FPlanNote& X) { return X.Id == Id; });
	if (N == nullptr) { return; }
	PlanNoteId = Id;
	PlanNoteAt = N->At;
	PlanDraft = N->Text;
	bPlanNoteOpen = true;
	bPlanPlacing = false;
	++PlanDraftSerial;
}

/** Keeps what is in the box and closes it. Also run when the sheet is turned or put away, so typing is not lost.
 * False when it could not be saved: the box stays open with the text in it. */
bool AHabersham4DGameMode::CommitPlanNote()
{
	if (!bPlanNoteOpen) { return true; }
	const FString Text = PlanDraft.TrimStartAndEnd();
	const FPlanSheet* S = PlanShown();
	const FPlanNote* Old = PlanNotes.FindByPredicate([this](const FPlanNote& X) { return X.Id == PlanNoteId; });
	if (Text.IsEmpty() || S == nullptr || (Old && Old->Text == Text))
	{
		CancelPlanNote();   // nothing typed, or nothing changed
		return true;
	}
	FPlanNote N;
	if (Old) { N = *Old; N.Changed = NoteNow(); }
	else
	{
		N.Id = FGuid::NewGuid().ToString();
		N.Sheet = S->Number;
		N.Set = S->Set;
		N.Title = S->Title;
		N.At = PlanNoteAt;
		N.Subject = PlanSubject == NotesSubject ? FString() : PlanSubject;
		N.Written = NoteNow();
	}
	N.Text = Text;
	const bool bSaved = ChangePlanNotes([this, &N]()
	{
		if (FPlanNote* Now = PlanNotes.FindByPredicate([&N](const FPlanNote& X) { return X.Id == N.Id; })) { *Now = N; }
		else { PlanNotes.Add(N); }
	});
	if (bSaved) { CancelPlanNote(); }
	return bSaved;
}

void AHabersham4DGameMode::CancelPlanNote()
{
	bPlanNoteOpen = false;
	PlanNoteId.Empty();
	PlanDraft.Empty();
}

void AHabersham4DGameMode::DeletePlanNote()
{
	if (!bPlanNoteOpen) { return; }
	const FString Id = PlanNoteId;
	if (Id.IsEmpty() || ChangePlanNotes([this, &Id]() { PlanNotes.RemoveAll([&Id](const FPlanNote& X) { return X.Id == Id; }); })) { CancelPlanNote(); }
}

/** N: the list of all notes, over the clipboard or by itself. */
void AHabersham4DGameMode::OpenNoteList()
{
	AHabershamPlayerController* PC = Controller();
	if (bNoteListOpen || PC == nullptr || Driving >= 0 || !CommitPlanNote()) { return; }
	if (!LoadPlanNotes()) { ShowToast(TEXT("Could not open the plan notes in ") + PlanNotesPath()); }
	if (!bPlansOpen)
	{
		if (bColorOpen) { CloseColor(); }
		if (bTakeoffOpen) { ToggleTakeoff(); }
		PlanList.Reset();   // no sheet behind the list: closing it goes back to the simulator
		PlanAt = 0;
		PlanNote.Empty();
		bPlansOpen = true;
		bPlansRecapture = PC->IsLookCaptured();
		PC->SetLookCaptured(false);
		HoldPawns();
	}
	bPlanPlacing = false;
	bNoteListOpen = true;
}

void AHabersham4DGameMode::CloseNoteList()
{
	if (!bNoteListOpen) { return; }
	bNoteListOpen = false;
	if (PlanList.Num() == 0) { ClosePlans(); }
}

/** The sheet of a note with the note in the middle; Left and Right then go through the sheets that have notes. */
void AHabersham4DGameMode::GoToPlanNote(const FString& Id)
{
	const FPlanNote* N = PlanNotes.FindByPredicate([&Id](const FPlanNote& X) { return X.Id == Id; });
	if (!bPlansOpen || N == nullptr) { return; }
	const int32 Sheet = SheetOfNote(*N);
	if (Sheet == INDEX_NONE) { ShowToast(TEXT("This version of the simulator does not have sheet ") + N->Sheet); return; }
	TArray<int32> Sheets;
	for (const FPlanNote& X : PlanNotes) { const int32 I = SheetOfNote(X); if (I != INDEX_NONE) { Sheets.AddUnique(I); } }
	PlanList = Sheets;
	PlanSubject = NotesSubject;
	PlanNote.Empty();
	bNoteListOpen = false;
	++PlanOpenSerial;
	ShowPlan(PlanList.Find(Sheet));
	PlanGoTo = N->At;
	bPlanGoTo = true;
}

FString AHabersham4DGameMode::PlanNotePlace(const FPlanNote& Note) const
{
	FString P = Note.Set == TEXT("SITE") ? FString(TEXT("Site")) : Note.Set == TEXT("ANC") ? FString(TEXT("Small structures")) : TEXT("Building ") + Note.Set;
	P = Note.Sheet + TEXT("  ") + Note.Title + TEXT("  \u00B7  ") + P;
	const TCHAR* Down = Note.At.Y < 1.0 / 3.0 ? TEXT("top") : Note.At.Y > 2.0 / 3.0 ? TEXT("bottom") : TEXT("middle");
	const TCHAR* Across = Note.At.X < 1.0 / 3.0 ? TEXT("left") : Note.At.X > 2.0 / 3.0 ? TEXT("right") : TEXT("center");
	P += FString::Printf(TEXT("  \u00B7  %s %s of the sheet"), Down, Across);
	if (SheetOfNote(Note) == INDEX_NONE) { P += TEXT("  \u00B7  this sheet is not in this version"); }
	return P;
}

void AHabersham4DGameMode::EndPlay(const EEndPlayReason::Type Reason)
{
	CommitPlanNote();   // closed while typing: keep it
	Super::EndPlay(Reason);
}
