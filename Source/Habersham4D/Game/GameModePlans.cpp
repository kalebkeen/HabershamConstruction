// Plans on the clipboard: inspect something (I, or a click in the overview), then Tab holds up the sheets of
// the plan set that show it. Left and Right turn the sheets, the wheel zooms, dragging moves the sheet,
// Tab or Esc puts the clipboard down. UI/HabershamClipboard draws it. Notes on the sheets: GameModePlanNotes.cpp.
//
// The sheets are pictures in PlanSheets/, made from the PDF by Pipeline/make_plan_sheets.py, and are not in the
// repository; package.bat puts them in the exe. Without them the simulator runs as
// before and Tab says they are missing. PlanSheets/index.json lists the sheets and, for each element
// category, which to show (written in Pipeline/plan_rules.csv, most useful first):
//   A5.4          the sheet in the set of the element's building; one that building does not have is skipped
//   ANC/E2.20     the sheet in the set of the small structures
//   C200|C201     west half | east half of the site: the half the element is in comes first
//   {floor}       floor plan of its level        {unit}    unit plans of its level
//   {interior}    interior elevations            {power}   unit power plans      {hvac}  unit HVAC plans
//   {struct}      plan of the small structure    {structs} its structural sheet
//   typeA:A6.0    only in a Type A (accessible) apartment
// The packaged program also looks for PlanSheets/ in its top folder (the one with Habersham4D.exe) and then in
// the folder above it, beside HabershamSimulator.exe. When HabershamSimulator.exe could not unpack beside itself
// and used the local app data, that last one is not beside it and the sheets are not found: use -plans=.
// -plans=<folder> reads the sheets from another folder and looks nowhere else. -plan=<element id>[,<n>] opens the clipboard at the
// start on the n-th sheet of that element (for screenshots).

#include "Game/Habersham4DGameMode.h"
#include "Habersham4D.h"
#include "Data/HabershamCoords.h"
#include "View/ElementsActor.h"
#include "Pawns/OrbitPawn.h"
#include "Pawns/WalkPawn.h"
#include "Game/HabershamPlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/Texture2D.h"
#include "TextureResource.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Modules/ModuleManager.h"
#include "Async/Async.h"
#include "InputCoreTypes.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

struct FPlanPicture
{
	int32 W = 0, H = 0;
	TArray<TArray64<uint8>> Mips;   // BGRA
};

namespace
{
	FString PlanStr(const TSharedPtr<FJsonObject>& O, const TCHAR* Key)
	{
		const TSharedPtr<FJsonValue> V = O->TryGetField(Key);
		if (!V.IsValid() || V->IsNull()) { return FString(); }
		if (V->Type == EJson::Number) { return FString::SanitizeFloat(V->AsNumber(), 0); }
		FString S;
		V->TryGetString(S);
		return S;
	}

	/** The site is drawn in halves that meet in the green between buildings 11 and 12. */
	constexpr double PlanWestEast = 10.0;

	/** Reads the picture and makes the smaller copies a far-out view uses. Runs on a worker thread. */
	TSharedPtr<FPlanPicture> ReadPlanPicture(IImageWrapperModule* Module, const FString& Path)
	{
		TArray64<uint8> File;
		if (!FFileHelper::LoadFileToArray(File, *Path)) { return nullptr; }
		const TSharedPtr<IImageWrapper> Png = Module->CreateImageWrapper(EImageFormat::PNG);
		TSharedPtr<FPlanPicture> P = MakeShared<FPlanPicture>();
		P->Mips.AddDefaulted();
		if (!Png.IsValid() || !Png->SetCompressed(File.GetData(), File.Num()) || !Png->GetRaw(ERGBFormat::BGRA, 8, P->Mips[0])) { return nullptr; }
		P->W = Png->GetWidth();
		P->H = Png->GetHeight();
		if (P->Mips[0].Num() != (int64)P->W * P->H * 4) { return nullptr; }
		int32 W = P->W, H = P->H;
		while (W > 600 && H > 2)
		{
			const int32 W2 = W / 2, H2 = H / 2;
			TArray64<uint8> Out;
			Out.SetNumUninitialized((int64)W2 * H2 * 4);
			const uint8* In = P->Mips.Last().GetData();
			for (int32 Y = 0; Y < H2; ++Y)
			{
				const uint8* A = In + (int64)(Y * 2) * W * 4;
				const uint8* B = A + (int64)W * 4;
				uint8* O = Out.GetData() + (int64)Y * W2 * 4;
				for (int32 X = 0; X < W2; ++X, A += 8, B += 8, O += 4)
				{
					// The stored (not the linear) values are averaged: thin black lines stay dark when small.
					O[0] = (uint8)((A[0] + A[4] + B[0] + B[4] + 2) >> 2);
					O[1] = (uint8)((A[1] + A[5] + B[1] + B[5] + 2) >> 2);
					O[2] = (uint8)((A[2] + A[6] + B[2] + B[6] + 2) >> 2);
					O[3] = 255;
				}
			}
			P->Mips.Add(MoveTemp(Out));
			W = W2;
			H = H2;
		}
		return P;
	}
}

void AHabersham4DGameMode::BuildPlans()
{
	PlanSheets.Reset();
	PlanLookup.Reset();
	PlanRules.Reset();
	const FString Project = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
	PlanDir = FPaths::Combine(Project, TEXT("PlanSheets"));
	FString Arg;
	if (FParse::Value(FCommandLine::Get(), TEXT("plans="), Arg)) { PlanDir = FPaths::ConvertRelativePathToFull(FPaths::LaunchDir(), Arg); }
	else if (FPlatformProperties::RequiresCookedData() && !FPaths::FileExists(FPaths::Combine(PlanDir, TEXT("index.json"))))
	{
		for (const TCHAR* Up : { TEXT(".."), TEXT("../..") })
		{
			const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::Combine(Project, Up, TEXT("PlanSheets")));
			if (FPaths::FileExists(FPaths::Combine(Dir, TEXT("index.json")))) { PlanDir = Dir; break; }
		}
	}
	FString Json;
	TSharedPtr<FJsonObject> Root;
	if (!FFileHelper::LoadFileToString(Json, *FPaths::Combine(PlanDir, TEXT("index.json")))
		|| !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
	{
		UE_LOG(LogHabersham, Log, TEXT("No plan sheets in %s: Tab has nothing to show"), *PlanDir);
		LoadPlanNotes();   // N still lists them
		return;
	}
	for (const TSharedPtr<FJsonValue>& V : Root->GetArrayField(TEXT("sheets")))
	{
		const TSharedPtr<FJsonObject> O = V->AsObject();
		FPlanSheet S;
		S.Number = PlanStr(O, TEXT("sheet"));
		S.Printed = PlanStr(O, TEXT("printed"));
		S.Set = PlanStr(O, TEXT("set"));
		S.Title = PlanStr(O, TEXT("title"));
		S.File = PlanStr(O, TEXT("file"));
		PlanLookup.Add(S.Number + TEXT("|") + S.Set, PlanSheets.Add(S));
	}
	for (const auto& KV : Root->GetObjectField(TEXT("rules"))->Values)
	{
		FPlanRule R;
		KV.Value->AsObject()->TryGetStringArrayField(TEXT("sheets"), R.Sheets);
		R.Note = PlanStr(KV.Value->AsObject(), TEXT("note"));
		PlanRules.Add(FString(KV.Key), R);
	}
	PlanBuildingX.Reset();
	TMap<FString, FVector2D> Sum;
	for (int32 I = 0; I < Reg->Num(); ++I)
	{
		const FString B = PlanStr(Reg->Records[I], TEXT("building"));
		if (!B.IsNumeric()) { continue; }
		Sum.FindOrAdd(B, FVector2D::ZeroVector) += FVector2D(Reg->CenterOf(I).X, 1.0);
	}
	for (const TPair<FString, FVector2D>& KV : Sum) { PlanBuildingX.Add(KV.Key, KV.Value.X / KV.Value.Y); }
	PlanTypeA.Reset();
	for (const TSharedPtr<FJsonObject>& A : Apartments)
	{
		if (PlanStr(A, TEXT("type")).Contains(TEXT("Type A"))) { PlanTypeA.Add(PlanStr(A, TEXT("building")) + TEXT("|") + PlanStr(A, TEXT("unit"))); }
	}
	UE_LOG(LogHabersham, Log, TEXT("Plan sheets: %d, for %d kinds of element, from %s"), PlanSheets.Num(), PlanRules.Num(), *PlanDir);
	LoadPlanNotes();
}

TArray<int32> AHabersham4DGameMode::PlansFor(int32 Record, const FVector& At, FString* OutNote) const
{
	TArray<int32> Out;
	const TSharedPtr<FJsonObject> Rec = Record >= 0 ? Reg->Records[Record] : nullptr;
	const FPlanRule* Rule = PlanRules.Find(Rec.IsValid() ? PlanStr(Rec, TEXT("category")) : FString(TEXT("_ground")));
	if (Rule == nullptr) { return Out; }
	if (OutNote) { *OutNote = Rule->Note; }
	const FString Building = Rec.IsValid() ? PlanStr(Rec, TEXT("building")) : FString();
	const FString Level = Rec.IsValid() ? PlanStr(Rec, TEXT("level")) : FString();
	// The building whose set is used: its own, the one a structure stands at (M14, A12), or the nearest.
	FString Home = Building;
	if (!Home.IsNumeric()) { Home = Home.RightChop(1); }
	if (!PlanBuildingX.Contains(Home))
	{
		double Best = 1e18;
		for (const TPair<FString, double>& KV : PlanBuildingX)
		{
			if (FMath::Abs(KV.Value - At.X) < Best) { Best = FMath::Abs(KV.Value - At.X); Home = KV.Key; }
		}
	}
	const TCHAR Kind = Building.IsNumeric() || Building.IsEmpty() || Building == TEXT("SITE") ? TEXT('-') : Building[0];   // A, B, C, D or M
	const bool bL1 = Level == TEXT("L1");
	const bool bUpper = Level == TEXT("L2") || Level == TEXT("L3");
	const bool bTypeA = Rec.IsValid() && PlanTypeA.Contains(Building + TEXT("|") + PlanStr(Rec, TEXT("unit")));

	auto Add = [this, &Out, &Home](const FString& Name)
	{
		FString Set, Sheet;
		if (!Name.Split(TEXT("/"), &Set, &Sheet)) { Set = Home; Sheet = Name; }
		const int32* I = PlanLookup.Find(Sheet + TEXT("|") + Set);
		if (I == nullptr) { I = PlanLookup.Find(Sheet + TEXT("|SITE")); }
		if (I) { Out.AddUnique(*I); }
	};
	for (const FString& Token : Rule->Sheets)
	{
		FString Left, Right;
		if (Token == TEXT("{floor}")) { Add(Level == TEXT("L2") ? TEXT("A1.2") : Level == TEXT("L3") ? TEXT("A1.3") : TEXT("A1.1")); }
		else if (Token == TEXT("{unit}")) { if (bL1) { Add(TEXT("A2.0")); } else if (bUpper) { Add(TEXT("A2.1")); } }
		else if (Token == TEXT("{interior}")) { if (bL1) { Add(TEXT("A6.1")); } else if (bUpper) { Add(TEXT("A6.2")); } }
		else if (Token == TEXT("{power}")) { if (bL1) { Add(TEXT("E2.2")); } else if (bUpper) { Add(TEXT("E2.3")); } }
		else if (Token == TEXT("{hvac}")) { Add(TEXT("M2.2")); }
		else if (Token == TEXT("{struct}"))
		{
			if (Kind == TEXT('M')) { Add(TEXT("A5.3A")); Add(TEXT("A1.1")); }
			else { Add(Kind == TEXT('C') ? TEXT("ANC/A2.1") : Kind == TEXT('D') ? TEXT("ANC/A2.2") : TEXT("ANC/A2.0")); }
		}
		else if (Token == TEXT("{structs}"))
		{
			if (Kind == TEXT('M')) { Add(TEXT("S1.2")); Add(TEXT("S1.3")); }
			else { Add(Kind == TEXT('A') ? TEXT("ANC/S1.1") : Kind == TEXT('D') ? TEXT("ANC/S1.3") : TEXT("ANC/S1.2")); }
		}
		else if (Token.StartsWith(TEXT("typeA:"))) { if (bTypeA) { Add(Token.RightChop(6)); } }
		else if (Token.Split(TEXT("|"), &Left, &Right))
		{
			const bool bWest = At.X < PlanWestEast;
			Add(bWest ? Left : Right);
			Add(bWest ? Right : Left);
		}
		else { Add(Token); }
	}
	return Out;
}

FString AHabersham4DGameMode::PlansLine() const
{
	if (PlanSheets.Num() == 0) { return FString(); }
	const TArray<int32> Found = Engine.Selected >= 0 ? PlansFor(Engine.Selected, Reg->CenterOf(Engine.Selected))
		: bGroundPicked ? PlansFor(-1, GroundPick) : TArray<int32>();
	if (Found.Num() == 0) { return FString(); }
	TArray<FString> Names;
	for (int32 K = 0; K < FMath::Min(4, Found.Num()); ++K) { Names.Add(PlanSheets[Found[K]].Number); }
	const FString More = Found.Num() > 4 ? FString::Printf(TEXT(" and %d more"), Found.Num() - 4) : FString();
	return FString::Printf(TEXT("\n<b>Tab</>  shows its plan sheets: %s%s"), *FString::Join(Names, TEXT(", ")), *More);
}

void AHabersham4DGameMode::OpenPlans()
{
	AHabershamPlayerController* PC = Controller();
	if (bPlansOpen || PC == nullptr || Driving >= 0) { return; }
	if (PlanSheets.Num() == 0)
	{
		ShowToast(TEXT("The plan sheets are not on this computer. Put the PlanSheets folder beside HabershamSimulator.exe and start again"));
		return;
	}
	if (!HasInspected() && IsWalkingOrFree() && PC->PlayerCameraManager)
	{
		PickWith(PC->PlayerCameraManager->GetCameraLocation(), PC->PlayerCameraManager->GetCameraRotation().Vector(),
			Walker->bFlying ? TNumericLimits<double>::Max() : 8.0);   // nothing inspected yet: what is in the crosshair
	}
	if (!HasInspected())
	{
		ShowToast(IsWalkingOrFree() ? TEXT("Look at something first, then press Tab for its plans") : TEXT("Click something first, then press Tab for its plans"));
		return;
	}
	const int32 R = Engine.Selected;
	const TArray<int32> Found = R >= 0 ? PlansFor(R, Reg->CenterOf(R), &PlanNote) : PlansFor(-1, GroundPick, &PlanNote);
	if (Found.Num() == 0)
	{
		ShowToast(TEXT("No plan sheet is listed for this"));
		return;
	}
	if (bColorOpen) { CloseColor(); }
	if (bTakeoffOpen) { ToggleTakeoff(); }
	PlanSubject = TEXT("Ground");
	if (R >= 0)
	{
		const TSharedPtr<FJsonObject>& Rec = Reg->Records[R];
		const FString B = PlanStr(Rec, TEXT("building")), U = PlanStr(Rec, TEXT("unit")), L = PlanStr(Rec, TEXT("level"));
		PlanSubject = Reg->CategoryLabel(R);
		const int32 K = BuildingKeys.Find(B);
		if (K > 0 && BuildingLabels.IsValidIndex(K)) { PlanSubject += TEXT("  \u00B7  ") + BuildingLabels[K]; }
		if (!U.IsEmpty()) { PlanSubject += TEXT("  \u00B7  Apartment ") + U; }
		else if (L.StartsWith(TEXT("L"))) { PlanSubject += TEXT("  \u00B7  Floor ") + L.RightChop(1); }
	}
	PlanList = Found;
	bPlansOpen = true;
	bPlansRecapture = PC->IsLookCaptured();
	PC->SetLookCaptured(false);
	HoldPawns();
	++PlanOpenSerial;
	ShowPlan(0);
}

void AHabersham4DGameMode::ClosePlans()
{
	if (!bPlansOpen || !CommitPlanNote()) { return; }
	bNoteListOpen = false;
	bPlanPlacing = false;
	bPlansOpen = false;   // the pawns take keys again from the next frame (TickPlans): not the Esc that closed this
	PlanPictures.Reset();
	PlanTextures.Reset();
	AHabershamPlayerController* PC = Controller();
	if (PC && bPlansRecapture) { PC->SetLookCaptured(true); }
}

void AHabersham4DGameMode::StepPlan(int32 By)
{
	if (PlanList.Num() > 0) { ShowPlan((PlanAt + By + PlanList.Num()) % PlanList.Num()); }
}

void AHabersham4DGameMode::ShowPlan(int32 Index)
{
	if (!bPlansOpen || !PlanList.IsValidIndex(Index) || !CommitPlanNote()) { return; }
	bPlanGoTo = false;
	PlanAt = Index;
	++PlanSerial;
	UE_LOG(LogHabersham, Verbose, TEXT("Clipboard: %s - %s"), *PlanSubject, *PlanCaption());
	LoadPlans();
}

const AHabersham4DGameMode::FPlanSheet* AHabersham4DGameMode::PlanShown() const
{
	return PlanList.IsValidIndex(PlanAt) ? &PlanSheets[PlanList[PlanAt]] : nullptr;
}

FString AHabersham4DGameMode::PlanCaption() const
{
	const FPlanSheet* S = PlanShown();
	if (S == nullptr) { return FString(); }
	FString C = S->Number + TEXT("  ") + S->Title;
	if (S->Set == TEXT("SITE")) { C += TEXT("  \u00B7  Site"); }
	else if (S->Set == TEXT("ANC")) { C += TEXT("  \u00B7  Small structures"); }
	else { C += TEXT("  \u00B7  Building ") + S->Set; }
	if (!S->Printed.IsEmpty()) { C += FString::Printf(TEXT("  (marked %s on the sheet)"), *S->Printed); }
	return C;
}

UTexture2D* AHabersham4DGameMode::PlanTexture() const
{
	if (!bPlansOpen || !PlanList.IsValidIndex(PlanAt)) { return nullptr; }
	const TObjectPtr<UTexture2D>* Tex = PlanTextures.Find(PlanList[PlanAt]);
	return Tex ? Tex->Get() : nullptr;
}

bool AHabersham4DGameMode::PlanFailed() const
{
	return PlanList.IsValidIndex(PlanAt) && PlanBroken.Contains(PlanList[PlanAt]);
}

void AHabersham4DGameMode::HoldPawns()
{
	if (Walker) { Walker->bHold = bPlansOpen || Game.Phase == ERound::Over; }
	if (Orbit) { Orbit->bHold = bPlansOpen; }
}

/** The sheet shown and the ones either side of it, read ahead so turning the page is quick. */
void AHabersham4DGameMode::LoadPlans()
{
	TArray<int32> Want;
	for (const int32 By : { 0, 1, -1 }) { Want.AddUnique(PlanList[(PlanAt + By + PlanList.Num()) % PlanList.Num()]); }
	for (auto It = PlanPictures.CreateIterator(); It; ++It) { if (!Want.Contains(It->Key)) { It.RemoveCurrent(); } }
	IImageWrapperModule* Module = &FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	for (const int32 I : Want)
	{
		if (PlanTextures.Contains(I) || PlanPictures.Contains(I) || PlanBroken.Contains(I)) { continue; }
		const FString Path = FPaths::Combine(PlanDir, PlanSheets[I].File);
		PlanPictures.Add(I, Async(EAsyncExecution::ThreadPool, [Module, Path]() { return ReadPlanPicture(Module, Path); }));
	}
}

void AHabersham4DGameMode::TickPlans()
{
	HoldPawns();
	if (!bPlansOpen) { return; }
	// One a frame, the sheet on show first: handing a sheet to the graphics card takes a moment.
	int32 Ready = -1;
	for (const auto& KV : PlanPictures)
	{
		if (KV.Value.IsReady() && (Ready < 0 || KV.Key == PlanList[PlanAt])) { Ready = KV.Key; }
	}
	if (Ready < 0) { return; }
	const TSharedPtr<FPlanPicture> P = PlanPictures[Ready].Get();
	PlanPictures.Remove(Ready);
	if (!P.IsValid())
	{
		PlanBroken.Add(Ready);
		UE_LOG(LogHabersham, Warning, TEXT("Could not read the plan sheet %s"), *PlanSheets[Ready].File);
		return;
	}
	// Use again the texture of a sheet no longer near: a sheet is 100 MB, so only the near ones are kept.
	UTexture2D* Tex = nullptr;
	const int32 N = PlanList.Num();
	for (auto It = PlanTextures.CreateIterator(); It; ++It)
	{
		const int32 K = PlanList.Find(It->Key);
		const int32 Away = K < 0 ? N : FMath::Min((K - PlanAt + N) % N, (PlanAt - K + N) % N);
		if (K >= 0 && Away <= 1) { continue; }
		UTexture2D* Old = It->Value;
		It.RemoveCurrent();
		if (Tex == nullptr && Old && Old->GetSizeX() == P->W && Old->GetSizeY() == P->H) { Tex = Old; }
	}
	if (Tex == nullptr)
	{
		Tex = UTexture2D::CreateTransient(P->W, P->H, PF_B8G8R8A8);
		if (Tex == nullptr) { PlanBroken.Add(Ready); return; }
		Tex->SRGB = true;
		Tex->NeverStream = true;
		Tex->LODGroup = TEXTUREGROUP_UI;
		Tex->Filter = TF_Trilinear;
		Tex->AddressX = TA_Clamp;
		Tex->AddressY = TA_Clamp;
	}
	TIndirectArray<FTexture2DMipMap>& Mips = Tex->GetPlatformData()->Mips;
	for (int32 M = 0; M < P->Mips.Num(); ++M)
	{
		if (!Mips.IsValidIndex(M)) { Mips.Add(new FTexture2DMipMap(P->W >> M, P->H >> M, 1)); }
		Mips[M].BulkData.Lock(LOCK_READ_WRITE);
		FMemory::Memcpy(Mips[M].BulkData.Realloc(P->Mips[M].Num()), P->Mips[M].GetData(), P->Mips[M].Num());
		Mips[M].BulkData.Unlock();
	}
	Tex->UpdateResource();
	PlanTextures.Add(Ready, Tex);
}

/** The keys while the clipboard is up; nothing else hears them. */
void AHabersham4DGameMode::PlanKeys(AHabershamPlayerController* PC)
{
	auto Pressed = [PC](const FKey& K) { return PC->WasInputKeyJustPressed(K); };
	if (bPlanNoteOpen) { return; }   // the note's box has the keys
	if (bNoteListOpen)
	{
		if (Pressed(EKeys::N) || Pressed(EKeys::Tab) || Pressed(EKeys::Escape)) { CloseNoteList(); }
		return;
	}
	if (bPlanPlacing && Pressed(EKeys::Escape)) { bPlanPlacing = false; }
	else if (Pressed(EKeys::Tab) || Pressed(EKeys::Escape)) { ClosePlans(); }
	else if (Pressed(EKeys::N)) { OpenNoteList(); }
	else if (Pressed(EKeys::Right) || Pressed(EKeys::D)) { StepPlan(1); }
	else if (Pressed(EKeys::Left) || Pressed(EKeys::A)) { StepPlan(-1); }
}

/** -plan=<element id>[,<n>]: the clipboard open at the start. */
void AHabersham4DGameMode::OpenPlansArg()
{
	FString Arg, Id, Num;
	if (!FParse::Value(FCommandLine::Get(), TEXT("plan="), Arg, false)) { return; }
	if (!Arg.Split(TEXT(","), &Id, &Num)) { Id = Arg; }
	const int32* I = RecordById.Find(Id);
	if (I == nullptr) { UE_LOG(LogHabersham, Warning, TEXT("-plan: no element %s"), *Id); return; }
	Engine.Selected = *I;
	bDirty = true;
	OpenPlans();
	if (!Num.IsEmpty()) { ShowPlan(FMath::Clamp(FCString::Atoi(*Num) - 1, 0, PlanList.Num() - 1)); }
}
