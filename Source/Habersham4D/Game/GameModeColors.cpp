// Color picker: aim at any wall, floor, cabinet or fixture and give it a color.
//
// P (walking or free cam) picks what is in the crosshair; in the overview, click an element and press
// Change color. The color applies to the chosen scope: just that element, or every element like it (same
// category, same model and same planned color) in its apartment, its building or the whole site. Colors
// show once the element is built or finished, in place of the plans' color, and are kept in
// JobData/data/user_colors.json by record id, so they come back the next time the viewer starts.

#include "Game/Habersham4DGameMode.h"
#include "Habersham4D.h"
#include "View/ElementsActor.h"
#include "Pawns/WalkPawn.h"
#include "Game/HabershamPlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonWriter.h"
#include "Serialization/JsonSerializer.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"

namespace
{
	FString ColorStr(const TSharedPtr<FJsonObject>& O, const TCHAR* Key)
	{
		FString S;
		O->TryGetStringField(Key, S);
		return S;
	}
}

void AHabersham4DGameMode::BuildRecordIndex()
{
	RecordById.Reset();
	RecordById.Reserve(Reg->Num());
	for (int32 I = 0; I < Reg->Num(); ++I)
	{
		const FString Id = ColorStr(Reg->Records[I], TEXT("id"));
		if (!Id.IsEmpty()) { RecordById.Add(Id, I); }
	}
}

FString AHabersham4DGameMode::UserColorsPath() const
{
	return FPaths::Combine(DataDir(), TEXT("user_colors.json"));
}

int32 AHabersham4DGameMode::LoadUserColors()
{
	Engine.UserColors.Reset();
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *UserColorsPath())) { return 0; }
	TSharedPtr<FJsonObject> J;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), J) || !J.IsValid())
	{
		UE_LOG(LogHabersham, Warning, TEXT("user_colors.json could not be read; picked colors are not shown"));
		return 0;
	}
	const TSharedPtr<FJsonObject>* Colors = nullptr;
	if (!J->TryGetObjectField(TEXT("colors"), Colors)) { return 0; }
	int32 Missing = 0;
	for (const TPair<FString, TSharedPtr<FJsonValue>>& KV : (*Colors)->Values)
	{
		const int32* I = RecordById.Find(KV.Key);
		FString Hex;
		if (I && KV.Value->TryGetString(Hex)) { Engine.UserColors.Add(*I, FLinearColor(FColor::FromHex(Hex))); }
		else { ++Missing; }
	}
	if (Missing > 0)
	{
		UE_LOG(LogHabersham, Warning, TEXT("user_colors.json: %d colors are for elements no longer in the data"), Missing);
	}
	return Engine.UserColors.Num();
}

bool AHabersham4DGameMode::SaveUserColors() const
{
	TSharedRef<FJsonObject> Colors = MakeShared<FJsonObject>();
	TArray<int32> Keys;
	Engine.UserColors.GetKeys(Keys);
	Keys.Sort();
	for (int32 I : Keys)
	{
		Colors->SetStringField(ColorStr(Reg->Records[I], TEXT("id")), TEXT("#") + Engine.UserColors[I].ToFColor(true).ToHex().Left(6));
	}
	TSharedRef<FJsonObject> J = MakeShared<FJsonObject>();
	J->SetStringField(TEXT("note"), TEXT("Colors picked in the viewer (P / Change color), by element id. Delete this file to go back to the plans' colors."));
	J->SetObjectField(TEXT("colors"), Colors);
	FString Text;
	const TSharedRef<TJsonWriter<>> W = TJsonWriterFactory<>::Create(&Text);
	FJsonSerializer::Serialize(J, W);
	if (Engine.UserColors.Num() == 0)
	{
		IFileManager::Get().Delete(*UserColorsPath(), false, true, true);
		return true;
	}
	return FFileHelper::SaveStringToFile(Text, *UserColorsPath(), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

bool AHabersham4DGameMode::ColorScopeAvailable(int32 Scope) const
{
	if (ColorRecord < 0) { return false; }
	if (Scope == 1) { return !ColorStr(Reg->Records[ColorRecord], TEXT("unit")).IsEmpty(); }
	if (Scope == 2) { return !ColorStr(Reg->Records[ColorRecord], TEXT("building")).IsEmpty(); }
	return true;
}

FString AHabersham4DGameMode::ColorScopeLabel(int32 Scope) const
{
	if (ColorRecord < 0) { return FString(); }
	const TSharedPtr<FJsonObject>& R = Reg->Records[ColorRecord];
	switch (Scope)
	{
	case 0: return TEXT("Just this one");
	case 1: return FString::Printf(TEXT("All like it in apartment %s"), *ColorStr(R, TEXT("unit")));
	case 2: return FString::Printf(TEXT("All like it in building %s"), *ColorStr(R, TEXT("building")));
	default: return TEXT("All like it on the site");
	}
}

void AHabersham4DGameMode::FindColorTargets()
{
	ColorTargetList.Reset();
	if (ColorRecord < 0) { ColorTargets = 0; return; }
	if (ColorScope == 0 || !ColorScopeAvailable(ColorScope))
	{
		ColorTargetList.Add(ColorRecord);
		ColorTargets = 1;
		if (const int32* Leaf = Reg->LeafOf.Find(ColorRecord)) { ColorTargetList.Add(*Leaf); }
		return;
	}
	// Patio doors that open left and right are alike.
	auto Model = [](const TSharedPtr<FJsonObject>& R) { return ColorStr(R, TEXT("fixture")).Replace(TEXT("__openl"), TEXT("__openr")); };
	const TSharedPtr<FJsonObject>& R0 = Reg->Records[ColorRecord];
	const FString Cat = ColorStr(R0, TEXT("category")), Fix = Model(R0);
	const FString Unit = ColorStr(R0, TEXT("unit")), Bld = ColorStr(R0, TEXT("building"));
	const FLinearColor Base = Reg->BaseColors[ColorRecord];
	for (int32 I = 0; I < Reg->Num(); ++I)
	{
		const TSharedPtr<FJsonObject>& R = Reg->Records[I];
		if (ColorStr(R, TEXT("category")) != Cat || Model(R) != Fix) { continue; }
		if (!Reg->BaseColors[I].Equals(Base, 0.002f)) { continue; }
		if (ColorScope == 1 && (ColorStr(R, TEXT("unit")) != Unit || ColorStr(R, TEXT("building")) != Bld)) { continue; }
		if (ColorScope == 2 && ColorStr(R, TEXT("building")) != Bld) { continue; }
		ColorTargetList.Add(I);
	}
	ColorTargets = ColorTargetList.Num();
	for (int32 K = 0; K < ColorTargets; ++K) { if (const int32* Leaf = Reg->LeafOf.Find(ColorTargetList[K])) { ColorTargetList.Add(*Leaf); } }
}

void AHabersham4DGameMode::OpenColorFor(int32 Record)
{
	if (Record < 0 || Record >= Reg->Num())
	{
		ShowToast(TEXT("Nothing to color: aim at a wall, floor or fixture"));
		return;
	}
	if (const int32* Door = Reg->DoorOf.Find(Record)) { Record = *Door; }      // its leaf is colored with it
	ColorRecord = Record;
	Engine.Selected = -1;   // the selection blue would hide the color being picked
	const FLinearColor* U = Engine.UserColors.Find(Record);
	ColorHsv = (U ? *U : Reg->BaseColors[Record]).LinearRGBToHSV();
	ColorHsv.A = 1.f;
	const TSharedPtr<FJsonObject>& R = Reg->Records[Record];
	FString Where = FString::Printf(TEXT("building %s"), *ColorStr(R, TEXT("building")));
	if (!ColorStr(R, TEXT("unit")).IsEmpty()) { Where = FString::Printf(TEXT("apartment %s, "), *ColorStr(R, TEXT("unit"))) + Where; }
	ColorTitle = FString::Printf(TEXT("%s  (%s)"), *Reg->CategoryLabel(Record), *Where);
	if (!ColorScopeAvailable(ColorScope)) { ColorScope = 0; }
	FindColorTargets();
	bColorOpen = true;
	if (AHabershamPlayerController* PC = Controller())
	{
		if (PC->IsLookCaptured()) { PC->SetLookCaptured(false); }   // the mouse is needed for the wheel
	}
	bDirty = true;
}

void AHabersham4DGameMode::CloseColor()
{
	bColorOpen = false;
	ColorRecord = -1;
	ColorTargetList.Reset();
	ColorTargets = 0;
	if (bColorsUnsaved)
	{
		bColorsUnsaved = !SaveUserColors();
	}
}

void AHabersham4DGameMode::SetColorScope(int32 Scope)
{
	if (!ColorScopeAvailable(Scope)) { return; }
	ColorScope = Scope;
	FindColorTargets();
}

void AHabersham4DGameMode::ApplyColor(const FLinearColor& Linear, const FLinearColor& Hsv)
{
	if (ColorRecord < 0) { return; }
	ColorHsv = Hsv;
	FLinearColor C = Linear;
	C.A = 1.f;
	for (int32 I : ColorTargetList) { Engine.UserColors.Add(I, C); }
	bColorsUnsaved = true;
	ColorSaveLeft = 2.0;
	bDirty = true;
}

void AHabersham4DGameMode::ResetColor()
{
	if (ColorRecord < 0) { return; }
	for (int32 I : ColorTargetList) { Engine.UserColors.Remove(I); }
	ColorHsv = Reg->BaseColors[ColorRecord].LinearRGBToHSV();
	ColorHsv.A = 1.f;
	bColorsUnsaved = true;
	ColorSaveLeft = 0.5;
	bDirty = true;
}

void AHabersham4DGameMode::TickColors(float DeltaSeconds)
{
	if (bColorsUnsaved)
	{
		ColorSaveLeft -= DeltaSeconds;
		if (ColorSaveLeft <= 0.0) { bColorsUnsaved = !SaveUserColors(); ColorSaveLeft = 5.0; }
	}
}
