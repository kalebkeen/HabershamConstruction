// The pieces that close the gaps a moved wall leaves (Game/GameModeMovePatch.cpp works out which). They are spare records
// kept at the end of the list, past Num(), so nothing that goes through the plans' records ever meets one: they are not
// counted, colored, saved or moved. Each one in use stands in for a piece beside it, the one it is like: it shows when that
// one shows, in the same color, and whoever clicks it gets that one. A record that has to be shortened is hidden (masked)
// and what is left of it drawn with these.
#include "View/ElementsActor.h"
#include "Habersham4D.h"
#include "Data/HabershamCoords.h"

namespace
{
	/** How many of each: a wall that is moved takes 5 to 30 of them in all. */
	const TPair<const TCHAR*, int32> Kinds[] = {
		{ TEXT("drywall"), 500 }, { TEXT("wall_framing"), 260 }, { TEXT("baseboard"), 240 }, { TEXT("base_shoe"), 240 },
		{ TEXT("floor_finish"), 120 }, { TEXT("carpet"), 120 }, { TEXT("wall_insulation"), 60 } };

	FString PatchStr(const TSharedPtr<FJsonObject>& O, const TCHAR* Key)
	{
		FString S;
		O->TryGetStringField(Key, S);
		return S;
	}
}

void AHabershamElements::AddSpares()
{
	PatchFrom = Records.Num();
	if (PatchFrom == 0) { return; }
	const TArray<TSharedPtr<FJsonValue>>* Center = nullptr;
	Records[0]->TryGetArrayField(TEXT("center"), Center);
	for (const auto& K : Kinds)
	{
		for (int32 C = 0; C < K.Value; ++C)
		{
			TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
			O->SetStringField(TEXT("category"), K.Key);
			O->SetStringField(TEXT("shape"), TEXT("box"));
			O->SetStringField(TEXT("building"), PatchStr(Records[0], TEXT("building")));
			O->SetStringField(TEXT("level"), PatchStr(Records[0], TEXT("level")));
			if (Center) { O->SetArrayField(TEXT("center"), *Center); }
			// Shorter than two studs apart: one tile of the framing model.
			TArray<TSharedPtr<FJsonValue>> Size;
			for (const double S : { 0.4, 2.4, 0.1 }) { Size.Add(MakeShared<FJsonValueNumber>(S)); }
			O->SetArrayField(TEXT("size"), Size);
			Records.Add(O);
		}
	}
	PatchLike.Init(-1, Records.Num() - PatchFrom);
	Patched.Init(0, Records.Num());
}

void AHabershamElements::Show(int32 I, bool bShow, const FLinearColor& C)
{
	SetState(I, bShow, C);
	if (PatchesNow.Num() == 0 || !Patched[I]) { return; }
	for (const int32 P : PatchesOf[I]) { SetState(P, bShow, C); }
}

int32 AHabershamElements::SetPatches(const TArray<FHabershamPatch>& New, const TSet<int32>& Masks)
{
	if (New.Num() == 0 && Masks.Num() == 0 && PatchesNow.Num() == 0 && Masked.Num() == 0) { return 0; }
	// As the plans have it first.
	const TMap<int32, TPair<bool, FLinearColor>> Was = MoveTemp(Masked);
	Masked.Reset();
	for (const auto& M : Was) { SetState(M.Key, M.Value.Key, M.Value.Value); }
	for (const int32 P : PatchesNow) { SetState(P, false, ColorNow[P]); PatchLike[P - PatchFrom] = -1; }
	for (const auto& P : PatchesOf) { Patched[P.Key] = 0; }
	PatchesOf.Reset();
	PatchesNow.Reset();

	TMap<FString, TPair<int32, int32>> Free;      // the next of each kind, and the end of them
	int32 At = PatchFrom;
	for (const auto& K : Kinds) { Free.Add(K.Key, { At, At + K.Value }); At += K.Value; }
	int32 Short = 0;
	for (const FHabershamPatch& N : New)
	{
		TPair<int32, int32>* F = Free.Find(PatchStr(Records[N.Like], TEXT("category")));
		if (F == nullptr || F->Key >= F->Value) { ++Short; continue; }
		const int32 P = F->Key++;
		PatchLike[P - PatchFrom] = N.Like;
		PatchesOf.FindOrAdd(N.Like).Add(P);
		Patched[N.Like] = 1;
		PatchesNow.Add(P);
		for (const TCHAR* Key : { TEXT("building"), TEXT("level"), TEXT("unit") }) { Records[P]->SetStringField(Key, PatchStr(Records[N.Like], Key)); }
		BuildingId[P] = BuildingId[N.Like];
		LevelId[P] = LevelId[N.Like];
		Ceiling[P] = Ceiling[N.Like];
		BaseColors[P] = BaseColors[N.Like];
		Sizes[P] = N.Size;
		Centers[P] = N.At.Center;
		RotY[P] = N.At.Rot;
		Xforms[P] = FTransform(FRotator(0.0, HabershamCoords::YawToUE(N.At.Rot), 0.0), HabershamCoords::ToUE(N.At.Center), HabershamCoords::SizeToScale(N.Size));
		const FTransform G(FQuat(FVector(0.0, 1.0, 0.0), FMath::DegreesToRadians(N.At.Rot)), N.At.Center, N.Size);
		FBox B(ForceInit);
		for (int32 C = 0; C < 8; ++C) { B += G.TransformPosition(FVector((C & 1) ? 0.5 : -0.5, (C & 2) ? 0.5 : -0.5, (C & 4) ? 0.5 : -0.5)); }
		Boxes[P] = B;
		ColorNow[P] = FLinearColor(0, 0, 0, 0);      // sent again, with the new turn
		SetState(P, VisibleNow[N.Like] != 0, ColorNow[N.Like]);
	}
	for (const int32 I : Masks)
	{
		const TPair<bool, FLinearColor> Now(VisibleNow[I] != 0, ColorNow[I]);
		SetState(I, false, ColorNow[I]);
		Masked.Add(I, Now);
	}
	if (Short > 0) { UE_LOG(LogHabersham, Warning, TEXT("Moved walls: %d pieces too few to close every gap"), Short); }
	return Short;
}
