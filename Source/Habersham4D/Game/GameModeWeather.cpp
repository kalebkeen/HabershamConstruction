// Weather and disasters: the game mode's side. The weather itself is in View/WeatherActor.
#include "Game/Habersham4DGameMode.h"
#include "Habersham4D.h"
#include "Data/HabershamCoords.h"
#include "Pawns/WalkPawn.h"
#include "Sim/SiteGround.h"
#include "View/ElementsActor.h"
#include "View/WeatherActor.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/SkyLightComponent.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/World.h"
#include "Game/HabershamPlayerController.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

void AHabersham4DGameMode::BuildWeather()
{
	Weather = GetWorld()->SpawnActor<AHabershamWeather>();
	Weather->Setup(Reg, Ground, &Store, Footprints);
	double V = 0.0;
	if (FParse::Value(FCommandLine::Get(), TEXT("rain="), V)) { Weather->SetRain(V); }
	if (FParse::Value(FCommandLine::Get(), TEXT("wind="), V)) { Weather->SetWind(V); }
}

void AHabersham4DGameMode::TickWeather(float DeltaSeconds)
{
	if (!Weather) { return; }
	FVector Eye = Walker->EyePosition();
	const AHabershamPlayerController* PC = Controller();
	if (PC && PC->PlayerCameraManager) { Eye = HabershamCoords::FromUE(PC->PlayerCameraManager->GetCameraLocation()); }
	Weather->Advance(DeltaSeconds, Eye, Post ? Post->Settings.AutoExposureBias : BaseExposure, bSunClock ? SkyK : bEvening ? 0.12f : 1.0f);
	if (Weather->bNeedApply) { Weather->bNeedApply = false; bDirty = true; }
	if (FMath::Abs(Weather->Gloom() - GloomShown) > 0.01f || (Weather->Gloom() == 0.0f && GloomShown != 0.0f)) { GloomShown = Weather->Gloom(); bLightDirty = true; }
	// What burned or blew away no longer stands in the way of a walk, and its lamps are out.
	DamageCheck -= DeltaSeconds;
	if (Weather->DamageSerial != DamageSeen && DamageCheck <= 0.0)
	{
		DamageCheck = 1.5;
		DamageSeen = Weather->DamageSerial;
		bLightsDirty = true;
		CollisionT = TNumericLimits<double>::Lowest();
		if ((Walking >= 0 || bRoaming) && !Walker->bFlying) { bDirty = true; }
	}
}

/** The point in the crosshair: what it hits, or the ground. */
FVector AHabersham4DGameMode::AimedPoint(int32& OutRecord) const
{
	FVector Eye = Walker->EyePosition(), Dir = Walker->LookVector();
	const AHabershamPlayerController* PC = Controller();
	if (PC && PC->PlayerCameraManager)
	{
		Eye = HabershamCoords::FromUE(PC->PlayerCameraManager->GetCameraLocation());
		Dir = HabershamCoords::DirFromUE(PC->PlayerCameraManager->GetCameraRotation().Vector());
	}
	FVector At = Eye + Dir * 60.0;
	double Best = 1e9;
	FVector G;
	if (Ground->RayHit(Eye, Dir, 1500.0, G)) { At = G; Best = FVector::Dist(Eye, G); }
	OutRecord = Reg->Pick(Eye, Dir, FMath::Min(Best + 0.5, 1500.0));
	if (OutRecord >= 0)
	{
		const FBox& B = Reg->Boxes[OutRecord];
		At = FVector(FMath::Clamp(At.X, B.Min.X, B.Max.X), FMath::Clamp(At.Y, B.Min.Y, B.Max.Y), FMath::Clamp(At.Z, B.Min.Z, B.Max.Z));
	}
	return At;
}

void AHabersham4DGameMode::SendTornado(int32 Ef)
{
	int32 R = -1;
	FVector P = AimedPoint(R);
	if (!Ground->Inside(P.X, P.Z)) { P = Reg->Bounds().GetCenter(); }
	Weather->StartTornado(Ef, P);
	ShowToast(FString::Printf(TEXT("EF%d tornado coming from the southwest"), Ef));
}

void AHabersham4DGameMode::LightFire()
{
	int32 R = -1;
	AimedPoint(R);
	if (!Weather->StartFire(R)) { ShowToast(TEXT("Nothing that burns in the crosshair")); }
}
