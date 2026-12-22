// Mirrors: the bath mirror you stand in front of reflects the room for real.
//
// One planar reflection (a second view of the scene, mirrored in the glass) is laid on the mirror nearest
// the eye when walking or in free cam: within 3.5 m, in front of the glass, and built on the current date.
// Only surfaces within a few centimeters of that plane and facing the same way take the reflection, so the
// wall around the mirror is untouched. Everywhere else, and in the overview, the mirror keeps its plain
// shine. Planar reflections need r.AllowGlobalClipPlane (Config/DefaultEngine.ini). -nomirrors turns it off.
// The mirror records are turned so their local +z faces the room (finishout.py unit_devices()).

#include "Game/Habersham4DGameMode.h"
#include "Data/HabershamCoords.h"
#include "View/ElementsActor.h"
#include "Pawns/WalkPawn.h"
#include "Game/HabershamPlayerController.h"
#include "Engine/World.h"
#include "Engine/PlanarReflection.h"
#include "Components/PlanarReflectionComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace
{
	FString MirrorStr(const TSharedPtr<FJsonObject>& O, const TCHAR* Key)
	{
		FString S;
		O->TryGetStringField(Key, S);
		return S;
	}

	/** The way the glass faces, in the data frame: the record's local +z. */
	FVector Facing(double RotYDeg)
	{
		const double R = FMath::DegreesToRadians(RotYDeg);
		return FVector(FMath::Sin(R), 0.0, FMath::Cos(R));
	}
}

void AHabersham4DGameMode::BuildMirrors()
{
	MirrorRecords.Reset();
	bMirrors = !FParse::Param(FCommandLine::Get(), TEXT("nomirrors"));
	for (int32 I = 0; I < Reg->Num(); ++I)
	{
		if (MirrorStr(Reg->Records[I], TEXT("category")) == TEXT("mirrors")) { MirrorRecords.Add(I); }
	}
	if (!bMirrors || MirrorRecords.Num() == 0) { return; }
	FActorSpawnParameters SP;
	SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Reflection = GetWorld()->SpawnActor<APlanarReflection>(APlanarReflection::StaticClass(), FVector(0, 0, -100000.0), FRotator::ZeroRotator, SP);
	if (UPlanarReflectionComponent* C = Reflection ? Reflection->GetPlanarReflectionComponent() : nullptr)
	{
		C->ScreenPercentage = 75;
		C->PrefilterRoughness = 0.0f;
		C->NormalDistortionStrength = 0.0f;
		C->DistanceFromPlaneFadeoutStart = 1.0f;   // cm: only the glass itself, not the wall behind it
		C->DistanceFromPlaneFadeoutEnd = 3.0f;
		C->bRenderSceneTwoSided = false;
		C->UnregisterComponent();                   // off until a mirror is near
	}
	MirrorActive = -1;
}

void AHabersham4DGameMode::SetReflection(int32 Record)
{
	if (Record == MirrorActive) { return; }
	MirrorActive = Record;
	UPlanarReflectionComponent* C = Reflection ? Reflection->GetPlanarReflectionComponent() : nullptr;
	if (!C) { return; }
	if (Record < 0)
	{
		if (C->IsRegistered()) { C->UnregisterComponent(); }
		return;
	}
	// The plane through the glass face, its normal (the component's z axis) toward the room.
	const FVector N = Facing(Reg->RotOf(Record));
	const FVector Face = Reg->CenterOf(Record) + N * (Reg->SizeOf(Record).Z * 0.25);
	const FVector NUE = HabershamCoords::DirToUE(N).GetSafeNormal();
	Reflection->SetActorLocationAndRotation(HabershamCoords::ToUE(Face), FRotationMatrix::MakeFromZ(NUE).Rotator());
	if (!C->IsRegistered()) { C->RegisterComponent(); }
}

void AHabersham4DGameMode::TickMirrors(float DeltaSeconds)
{
	if (!Reflection || !IsWalkingOrFree() || CamViewing >= 0 || bZombies)
	{
		SetReflection(-1);
		return;
	}
	const AHabershamPlayerController* PC = Controller();
	if (!PC || !PC->PlayerCameraManager) { return; }
	const FVector Eye = HabershamCoords::FromUE(PC->PlayerCameraManager->GetCameraLocation());
	int32 Best = -1;
	double BestD = 3.5;
	for (int32 I : MirrorRecords)
	{
		if (!Reg->IsVisibleRecord(I)) { continue; }
		const FVector C = Reg->CenterOf(I);
		const FVector D = Eye - C;
		if (FMath::Abs(D.Y) > 2.0) { continue; }                          // another floor
		if (FVector::DotProduct(D, Facing(Reg->RotOf(I))) < 0.05) { continue; }   // behind the glass
		const double Dist = D.Size();
		if (Dist < BestD) { BestD = Dist; Best = I; }
	}
	SetReflection(Best);
}
