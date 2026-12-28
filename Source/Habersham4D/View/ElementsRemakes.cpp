#include "View/ElementsActor.h"
#include "Habersham4D.h"
#include "Data/HabershamCoords.h"
#include "Sim/FourD.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

// The modeled products in /Game/Remakes. JobData/assets/remakes.json says which records they stand in for: a "kit" is
// what is left of the drawn model ("base": "none", "" to keep it, or another model file) and the parts that go with it,
// each placed from the record's center in the data frame (meters, y up). "add" holds records of things that had no model.
// A kit with no parts and another base only swaps the drawn model (the balcony railings). Doors, windows, cabinets, blinds
// and shelves have newer models under their own names: AssetMesh takes "<name>_rm_v2" before "<name>_v2".

void AHabershamElements::LoadRemakes()
{
	const FString Path = FPaths::Combine(FPaths::GetPath(FixtureDir), TEXT("remakes.json"));
	FString Text;
	TSharedPtr<FJsonObject> J;
	if (!bUseV2 || FParse::Param(FCommandLine::Get(), TEXT("oldmodels"))
		|| !FPackageName::DoesPackageExist(TEXT("/Game/Remakes/Mesh/SM_range"))
		|| !FFileHelper::LoadFileToString(Text, *Path)
		|| !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), J) || !J.IsValid())
	{
		UE_LOG(LogHabersham, Log, TEXT("Remakes: off, the drawn models are used"));
		return;
	}
	bRemakes = true;
	const auto Num3 = [](const TSharedPtr<FJsonObject>& O, const TCHAR* Key, const FVector& Default)
	{
		const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
		return O->TryGetArrayField(Key, A) && A->Num() >= 3 ? FVector((*A)[0]->AsNumber(), (*A)[1]->AsNumber(), (*A)[2]->AsNumber()) : Default;
	};
	for (const TSharedPtr<FJsonValue>& V : J->GetArrayField(TEXT("add"))) { Records.Add(V->AsObject()); }
	TMap<FString, int32> KitIndex;
	for (const auto& P : J->GetObjectField(TEXT("kits"))->Values)
	{
		const TSharedPtr<FJsonObject> K = P.Value->AsObject();
		FRemakeKit Kit;
		K->TryGetStringField(TEXT("base"), Kit.Base);
		K->TryGetStringField(TEXT("product"), Kit.Product);
		K->TryGetNumberField(TEXT("lift"), Kit.Lift);
		for (const TSharedPtr<FJsonValue>& V : K->GetArrayField(TEXT("parts")))
		{
			const TSharedPtr<FJsonObject> O = V->AsObject();
			FRemakePart Part;
			Part.Mesh = O->GetStringField(TEXT("mesh"));
			O->TryGetStringField(TEXT("mat"), Part.Material);
			FString Hex;
			if (O->TryGetStringField(TEXT("color"), Hex)) { Part.Color = FFourD::GodotColor(Hex); }
			double Rot = 0.0;
			bool bFlip = false;
			O->TryGetNumberField(TEXT("rot"), Rot);
			O->TryGetBoolField(TEXT("flip"), bFlip);
			const FQuat Q = FQuat(FVector::UpVector, FMath::DegreesToRadians(HabershamCoords::YawToUE(Rot))) * (bFlip ? FQuat(FVector::ForwardVector, UE_DOUBLE_PI) : FQuat::Identity);
			const FVector Scale = Num3(O, TEXT("scale"), FVector::OneVector);
			Part.Rel = FTransform(Q, HabershamCoords::ToUE(Num3(O, TEXT("at"), FVector::ZeroVector)), FVector(Scale.X, Scale.Z, Scale.Y));
			Kit.Parts.Add(Part);
		}
		KitIndex.Add(P.Key, RemakeKits.Add(Kit));
	}
	for (const auto& P : J->GetObjectField(TEXT("meshes"))->Values)
	{
		const TSharedPtr<FJsonObject> O = P.Value->AsObject();
		RemakeLook.Add(P.Key, FVector2f((float)O->GetNumberField(TEXT("cull")), O->GetBoolField(TEXT("shadow")) ? 1.0f : 0.0f));
	}
	const TSharedPtr<FJsonObject> Use = J->GetObjectField(TEXT("records"));
	for (int32 I = 0; I < Records.Num(); ++I)
	{
		FString Id, Kit;
		if (!Records[I]->TryGetStringField(TEXT("id"), Id) || !Use->TryGetStringField(Id, Kit)) { continue; }
		if (const int32* K = KitIndex.Find(Kit))
		{
			RemakeOf.Add(I, *K);
			if (!RemakeKits[*K].Product.IsEmpty()) { Records[I]->SetStringField(TEXT("product"), RemakeKits[*K].Product); }
		}
	}
	UE_LOG(LogHabersham, Log, TEXT("Remakes: %d kits on %d records"), RemakeKits.Num(), RemakeOf.Num());
}

/** Makes the instanced meshes of the parts, one for each model in each building and level, all hidden. */
void AHabershamElements::BuildRemakes()
{
	struct FPool { FString Mesh, Material; TArray<int32> Owners; };
	TMap<FString, int32> Find;
	TArray<FPool> Pools;
	TArray<int32> Order;
	RemakeOf.GenerateKeyArray(Order);
	Order.Sort();
	for (const int32 I : Order)
	{
		const FRemakeKit& Kit = RemakeKits[RemakeOf[I]];
		TArray<TPair<int32, int32>>& Mine = RemakeSlots.Add(I);
		for (const FRemakePart& Part : Kit.Parts)
		{
			const FString Key = FString::Printf(TEXT("%s|%d|%d"), *Part.Mesh, BuildingId[I], LevelId[I]);
			int32* P = Find.Find(Key);
			if (P == nullptr) { P = &Find.Add(Key, Pools.Add({ Part.Mesh, Part.Material, {} })); }
			Mine.Add({ *P, Pools[*P].Owners.Add(I) });
		}
	}
	TMap<UMaterialInterface*, UMaterialInstanceDynamic*> Lit;
	int32 Missing = 0, Made = 0;
	for (int32 P = 0; P < Pools.Num(); ++P)
	{
		const FPool& Pool = Pools[P];
		UInstancedStaticMeshComponent* C = NewObject<UInstancedStaticMeshComponent>(this, *FString::Printf(TEXT("R%03d_%s"), P, *Pool.Mesh));
		UStaticMesh* SM = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Remakes/Mesh/%s.%s"), *Pool.Mesh, *Pool.Mesh));
		if (SM == nullptr) { ++Missing; UE_LOG(LogHabersham, Error, TEXT("Remakes: no model %s"), *Pool.Mesh); }
		C->SetupAttachment(Root);
		C->SetMobility(EComponentMobility::Movable);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetStaticMesh(SM);
		const FVector2f* Look = RemakeLook.Find(Pool.Mesh);
		C->SetCastShadow(Look == nullptr || Look->Y > 0.0f);
		if (Look && Look->X > 0.0f) { C->SetCullDistances(FMath::RoundToInt(Look->X * 80.0f), FMath::RoundToInt(Look->X * 100.0f)); }
		for (int32 S = 0; SM && S < SM->GetStaticMaterials().Num(); ++S)
		{
			if (!Pool.Material.IsEmpty()) { C->SetMaterial(S, MaterialFor(Pool.Material)); continue; }
			UMaterialInterface* M = SM->GetMaterial(S);
			float Glow = 0.0f;
			if (M == nullptr || !M->GetScalarParameterValue(FHashedMaterialParameterInfo(TEXT("Glow")), Glow)) { continue; }
			UMaterialInstanceDynamic*& D = Lit.FindOrAdd(M);
			if (D == nullptr) { D = UMaterialInstanceDynamic::Create(M, this); RemakeGlow.Add(D); }
			C->SetMaterial(S, D);
		}
		C->SetNumCustomDataFloats(4);
		C->RegisterComponent();
		TArray<FTransform> Hidden;
		for (const int32 I : Pool.Owners) { Hidden.Add(FTransform(FQuat::Identity, Xforms[I].GetLocation(), FVector::ZeroVector)); }
		C->AddInstances(Hidden, false, true);
		for (int32 S = 0; S < Pool.Owners.Num(); ++S) { C->SetCustomData(S, TArray<float>{ 1.0f, 1.0f, 1.0f, YawOf(Pool.Owners[S]) }, false); }
		Made += Pool.Owners.Num();
		RemakePools.Add(C);
	}
	RemakeDirty.Init(1, RemakePools.Num());
	UE_LOG(LogHabersham, Log, TEXT("Remakes: %d parts in %d pools, %d lit materials, %d models missing"), Made, RemakePools.Num(), RemakeGlow.Num(), Missing);
}

void AHabershamElements::ShowRemake(int32 I, bool bShow, const FLinearColor& C)
{
	const TArray<TPair<int32, int32>>* Mine = RemakeSlots.Find(I);
	if (Mine == nullptr) { return; }
	const FRemakeKit& Kit = RemakeKits[RemakeOf[I]];
	const FTransform At(Xforms[I].GetRotation(), HabershamCoords::ToUE(Centers[I]));
	for (int32 K = 0; K < Mine->Num(); ++K)
	{
		const int32 P = (*Mine)[K].Key, S = (*Mine)[K].Value;
		RemakePools[P]->UpdateInstanceTransform(S, bShow ? Kit.Parts[K].Rel * At : FTransform(FQuat::Identity, At.GetLocation(), FVector::ZeroVector), true, false, true);
		if (bShow)
		{
			// its own colors, unless the schedule or a picked color says otherwise
			const FLinearColor T = C != BaseColors[I] ? C : Kit.Parts[K].Material.IsEmpty() ? FLinearColor::White : Kit.Parts[K].Color;
			RemakePools[P]->SetCustomData(S, TArray<float>{ T.R, T.G, T.B, YawOf(I) }, false);
		}
		RemakeDirty[P] = 1;
	}
}
