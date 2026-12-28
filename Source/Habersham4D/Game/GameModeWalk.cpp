// Free cam, walk mode, walk collision and the daylight (the fixtures are in GameModeLights.cpp). Port of main.gd's walk-mode part.
#include "Game/Habersham4DGameMode.h"
#include "Habersham4D.h"
#include "Data/HabershamCoords.h"
#include "View/ElementsActor.h"
#include "Sim/SiteGround.h"
#include "Pawns/OrbitPawn.h"
#include "Pawns/WalkPawn.h"
#include "Pawns/Bodycam.h"
#include "Game/HabershamPlayerController.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkyLight.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Camera/CameraComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/PostProcessVolume.h"

namespace
{
	/** What walk mode collides with (Godot's COLLIDE). */
	const TSet<FString> Collide = {
		TEXT("wall_framing"), TEXT("windows"), TEXT("slab"), TEXT("floor_framing"), TEXT("gypcrete"), TEXT("patio_slab"), TEXT("stairs"), TEXT("cabinets"),
		TEXT("countertops"), TEXT("plumbing_fixtures"), TEXT("appliances"), TEXT("paving"), TEXT("sidewalks"), TEXT("rails"), TEXT("site_grade") };

	constexpr float FlashCandela = 120.0f;

	FString Str(const TSharedPtr<FJsonObject>& O, const TCHAR* Key)
	{
		const TSharedPtr<FJsonValue> V = O->TryGetField(Key);
		if (!V.IsValid() || V->IsNull()) { return FString(); }
		if (V->Type == EJson::Number) { return FString::SanitizeFloat(V->AsNumber(), 0); }
		FString S;
		V->TryGetString(S);
		return S;
	}

	FVector Vec(const TSharedPtr<FJsonObject>& O, const TCHAR* Key)
	{
		const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
		if (O->TryGetArrayField(Key, A) && A->Num() >= 3)
		{
			return FVector((*A)[0]->AsNumber(), (*A)[1]->AsNumber(), (*A)[2]->AsNumber());
		}
		return FVector::ZeroVector;
	}
}

void AHabersham4DGameMode::EnterWalk(int32 Index, bool bCaptureMouse)
{
	if (!Apartments.IsValidIndex(Index)) { return; }
	Walking = Index;
	WalkPick = Index;
	const TSharedPtr<FJsonObject>& A = Apartments[Index];
	SetPlaying(false);
	bRoaming = false;
	PossessPawn(Walker);
	Walker->Start(Vec(A, TEXT("spawn_m")), FVector::ZeroVector, false);   // walking, so the walk options apply below
	bDirty = false;
	Refresh();      // walk options first, so collision sees what is built
	BuildCollision();
	const FVector S = Vec(A, TEXT("spawn_m"));
	const FVector L = Vec(A, TEXT("look_m"));
	Walker->Start(S, FVector(L.X, 0.0, L.Z), bCaptureMouse);
	SetWalkingPanels(true);
	HeaderAt = FVector(1e9);
	++PanelSerial;
	bDirty = true;
}

/** Free cam from wherever the orbit camera is, looking the same way. */
void AHabersham4DGameMode::EnterFree(bool bCaptureMouse)
{
	Walking = -1;
	bRoaming = true;
	AHabershamOrbitPawn* O = OrbitPawn();
	FVector Eye = FVector::ZeroVector, Look(0, 0, -1);
	if (O && Controller() && Controller()->GetPawn() == O)
	{
		Eye = HabershamCoords::FromUE(O->GetActorLocation());
		Look = HabershamCoords::DirFromUE(O->GetActorForwardVector());
	}
	else if (O)
	{
		O->UpdateView();
		Eye = HabershamCoords::FromUE(O->GetActorLocation());
		Look = HabershamCoords::DirFromUE(O->GetActorForwardVector());
	}
	PossessPawn(Walker);
	Walker->StartFly(Eye, Look, bCaptureMouse);
	SetRoamingPanels(true);
	bDirty = true;
}

void AHabersham4DGameMode::OnWalkerMode(bool bFlying)
{
	if (!bFlying && T != CollisionT)
	{
		BuildCollision();   // land on what is built today
	}
	if (bLeftPanel)
	{
		InfoText = bFlying ? FreeHelp : FootHelp();
	}
	bDirty = true;
}

/** Back to the orbit overview, looking at what the walker was looking at. */
void AHabersham4DGameMode::LeaveWalk()
{
	if (Walker->bActive) { Walker->Stop(); }
	AHabershamOrbitPawn* O = OrbitPawn();
	if ((Walking >= 0 || bRoaming) && O)
	{
		const FVector Eye = Walker->EyePosition();
		FVector Dir = Walker->LookVector();
		Dir.Y = FMath::Min(Dir.Y, -0.25);
		Dir.Normalize();
		O->Distance = 40.0;
		O->Target = Eye + Dir * O->Distance;
		O->Pitch = FMath::Clamp(-FMath::Asin(-Dir.Y), -1.5, -0.05);
		O->Yaw = FMath::Atan2(-Dir.X, -Dir.Z);
		O->UpdateView();
	}
	Walking = -1;
	bRoaming = false;
	PossessPawn(O);
	if (AHabershamPlayerController* PC = Controller()) { PC->SetLookCaptured(false); }
	SetWalkingPanels(false);
	bDirty = true;
}

void AHabersham4DGameMode::SetWalkingPanels(bool bOn)
{
	bRightPanel = !bOn;
	bLeftPanel = !bOn;
	bWalkLabel = bOn;
	bCrosshair = bOn;
	InfoText = bOn ? FootHelp() : OrbitHelp;
	bFreeEnabled = true;
	bOverviewEnabled = bOn;
}

void AHabersham4DGameMode::SetRoamingPanels(bool bOn)
{
	bRightPanel = true;
	bLeftPanel = true;
	bWalkLabel = bOn;
	bCrosshair = bOn;
	bFreeEnabled = !bOn;
	bOverviewEnabled = bOn;
	InfoText = bOn ? FreeHelp : OrbitHelp;
}

void AHabersham4DGameMode::BuildCollision()
{
	// Walk mode is fully explorable: collide every building and the site, not just the
	// apartment's own building, so you can walk out of it and into the next one.
	if (Reg->IsBroken() && T != BrokenT) { CollisionT = T; MendBuildings(); return; }      // another day: nothing was broken then
	if (Boards.Num() > 0 && T != BoardsT) { ClearBoards(); }
	CollisionT = T;
	if (!KeepsFurniture()) { ClearFurniture(); }
	Reg->BuildCollision(Collide);
	Ground->BuildCollision();
	bDoorCollisionDirty = true;
	BuildFixedGlass();
	ResetZombieWays();
	SettleCarts();   // parked carts sit on what is built today
}

void AHabersham4DGameMode::MakeFills()
{
	// Shining up (onto ceilings) and level from four sides (onto walls); no shadows, so they reach
	// inside closed rooms the way Godot's ambient does.
	const FVector Dirs[] = { FVector(0, 0, 1), FVector(1, 0, -0.15), FVector(-1, 0, -0.15), FVector(0, 1, -0.15), FVector(0, -1, -0.15) };
	for (const FVector& D : Dirs)
	{
		UDirectionalLightComponent* F = NewObject<UDirectionalLightComponent>(LightHolder);
		F->SetupAttachment(LightHolder->GetRootComponent());
		F->SetMobility(EComponentMobility::Movable);
		F->SetCastShadows(false);
		F->SetAtmosphereSunLight(false);
		F->SetLightColor(FLinearColor(FColor::FromHex(TEXT("9aa6b2"))));
		F->SetIntensity(0.0f);
		F->SetVisibility(false);
		F->bAffectTranslucentLighting = true;
		F->RegisterComponent();
		F->SetWorldRotation(D.GetSafeNormal().Rotation());
		Fills.Add(F);
	}
}

bool AHabersham4DGameMode::IsDark() const
{
	static const bool bLit = FParse::Param(FCommandLine::Get(), TEXT("nodark"));      // for pictures of the zombies
	return bZombies && !bLit && (Walking >= 0 || (bRoaming && !Walker->bFlying));
}

void AHabersham4DGameMode::ApplyLighting()
{
	// Godot: sun 0.8 -> 0.06, ambient 0.55 -> 0.06, sky 1 -> 0.12. Unreal's sky light is a capture of
	// the atmosphere, which the sun already dims, so it gets the rest of Godot's ambient drop.
	bLightDirty = false;
	UpdateSun();
	const bool bInside = Walking >= 0 || (bRoaming && !Walker->bFlying);
	const float SunK = bSunClock ? DayK : bEvening ? 0.06f / 0.8f : 1.0f;
	// By the clock the atmosphere dims itself as the sun goes down; below that a little starlight
	// and town glow stay, so night is dark but not a black screen.
	const float AmbientK = bSunClock ? FMath::Max(SkyK, 0.012f) : bEvening ? (0.06f / 0.55f) / SunK : 1.0f;
	if (Sun)
	{
		Sun->GetLightComponent()->SetIntensity(SunLux * SunK * (1.0f - 0.96f * GloomShown));
		const FVector Shine = HabershamCoords::DirToUE(-SunNow.ToSun).GetSafeNormal();
		if (!Shine.Equals(Sun->GetLightComponent()->GetForwardVector(), 1e-5)) { Sun->GetLightComponent()->SetWorldRotation(Shine.Rotation()); }
		// The air's tint on sunlight (orange when low). The engine only does this for the atmosphere's own light.
		if (Atmosphere) { Sun->GetLightComponent()->SetLightColor(Atmosphere->GetAtmosphereTransmitanceOnGroundAtPlanetTop(Cast<UDirectionalLightComponent>(Sun->GetLightComponent()))); }
	}
	if (Sun) { Sun->GetLightComponent()->SetCastShadows(!IsNight()); }
	if (Sun && IsNight())
	{
		// Zombie mode from above: the power is out and the moon is up, wherever it really is. On foot there is no light at all but
		// your own: a faint one that ends 50 ft from you, so that you can make out what is close, and the flashlight.
		// Without shadows, which would cost a third of the frame rate; so none of it indoors.
		static const float MoonK = []() { float K = 0.09f; FParse::Value(FCommandLine::Get(), TEXT("moon="), K); return K; }();
		Sun->GetLightComponent()->SetIntensity(Here.bInside || IsDark() ? 0.0f : SunLux * MoonK);
		Sun->GetLightComponent()->SetWorldRotation(FRotator(-38.0, 62.0, 0.0));
		Sun->GetLightComponent()->SetLightColor(FLinearColor(0.55f, 0.72f, 1.0f));
	}
	const float Dark = IsDark() ? 0.0f : 1.0f;
	if (!NightEyes && IsDark())
	{
		NightEyes = NewObject<UPointLightComponent>(Walker, TEXT("NightEyes"));
		NightEyes->SetupAttachment(Walker->Camera);
		NightEyes->SetRelativeLocation(FVector(-20.0, 0.0, 45.0));
		NightEyes->SetCastShadows(false);
		NightEyes->bUseInverseSquaredFalloff = false;      // even, and over at the end of its reach
		NightEyes->LightFalloffExponent = 1.6f;
		NightEyes->SetAttenuationRadius(EyesReach);
		NightEyes->SetLightColor(FLinearColor(0.55f, 0.72f, 1.0f));
		NightEyes->SetSpecularScale(0.25f);
		NightEyes->RegisterComponent();
	}
	if (NightEyes)
	{
		NightEyes->SetIntensity(EyesK * InsideK);
		NightEyes->SetVisibility(IsDark());
	}
	if (Sky) { Sky->GetLightComponent()->SetIntensity(Dark * SkyIntensity * AmbientK * (IsNight() ? 1.8f : 1.0f) * (1.0f - 0.35f * GloomShown)); }
	if (SkyDome)
	{
		const float DomeK = bSunClock ? FMath::Max(SkyK, 0.004f) : bEvening ? 0.12f : 1.0f;
		SkyDome->SetScalarParameterValue(TEXT("Brightness"), Dark * SkyBright * DomeK);
		SkyDome->SetScalarParameterValue(TEXT("GroundBrightness"), Dark * GroundBright * DomeK);
		SkyDome->SetScalarParameterValue(TEXT("Overcast"), GloomShown);
		const FVector To = HabershamCoords::DirToUE(SunNow.ToSun);
		SkyDome->SetVectorParameterValue(TEXT("SunDir"), FLinearColor(To.X, To.Y, To.Z, 0.0f));
		// Sunset color: strongest with the sun on the horizon, none above 12 degrees or below -12.
		const float Warm = bSunClock ? FMath::Clamp(1.0f - FMath::Abs((float)SunNow.Elevation) / 12.0f, 0.0f, 1.0f) : 0.0f;
		SkyDome->SetScalarParameterValue(TEXT("Sunset"), Warm);
		SkyDome->SetScalarParameterValue(TEXT("SunDisk"), bSunClock && Dark > 0.0f ? 1.0f : 0.0f);
		SkyDome->SetScalarParameterValue(TEXT("Stars"), bSunClock && Dark > 0.0f ? FMath::Clamp((float)(-SunNow.Elevation - 6.0) / 6.0f, 0.0f, 1.0f) : 0.0f);
	}
	// Godot has no global illumination: a flat ambient lights every room as if the walls were not
	// there. Lumen shuts that light out of a closed room, so walking switches to a flat sky light
	// (no GI, screen-space reflections). -walkgi=lumen keeps Lumen indoors; the site is flat too by default (-sitegi=lumen for Lumen).
	// Godot lights every room with a flat ambient (0.55 x #9aa6b2) that walls do not block. Unreal's
	// sky light comes from above and Lumen shuts it out of a closed room, so walking adds shadowless
	// fill lights from below and the four sides at Godot's ambient level (-walkfill= scales them).
	// The fill was tuned against the 14 lux sun and the filmic curve the walk still uses (below).
	const float FillLux = Dark * (Here.bInside ? BounceLux : 0.0f) + 14.0f * (0.55f / 0.8f) * WalkFill * (bSunClock ? FMath::Max(SkyK, 0.012f) : bEvening ? 0.06f / 0.55f : 1.0f) * Dark;
	for (UDirectionalLightComponent* F : Fills)
	{
		F->SetIntensity(FillLux);
		// Daylight fill is Godot's grey-blue; lamp light bounced off the walls is warm.
		F->SetLightColor(FMath::Lerp(Here.bInside && bLightsOn ? FLinearColor(0.40f, 0.36f, 0.31f) : FLinearColor(0.40f, 0.405f, 0.41f), FLinearColor(0.50f, 0.40f, 0.30f), Here.bInside && FillLux > 0.0f ? BounceLux / FillLux : 0.0f));
		F->SetVisibility(bInside && WalkFill > 0.0f);
	}
	if (Post)
	{
		const bool bFlat = (bInside ? WalkGI : SiteGI) == TEXT("flat");
		FPostProcessSettings& PS = Post->Settings;
		PS.bOverride_DynamicGlobalIlluminationMethod = true;
		PS.DynamicGlobalIlluminationMethod = bFlat ? EDynamicGlobalIlluminationMethod::None : EDynamicGlobalIlluminationMethod::Lumen;
		PS.bOverride_ReflectionMethod = true;
		PS.ReflectionMethod = bFlat ? EReflectionMethod::ScreenSpace : EReflectionMethod::Lumen;
		// The site uses the linear tone curve (Godot's look outside). Rooms were matched to Godot with
		// the fixture lights under the filmic curve, and the linear one blew the lamp-lit walls out
		// to white, so walking keeps the filmic curve: -walktonecurve= (default 1).
		const float Curve = bInside ? WalkToneCurve : ToneCurve;
		// Indoors in the evening the lamps and fill lights stand in for Godot's ambient; the sky light
		// keeps its shadowing there (distance field AO) so it does not light the rooms a second time.
		// By day it stays unshadowed: open framing read 40 % darker than Godot with it.
		if (Sky) { Sky->GetLightComponent()->SetCastShadows((bInside && bEvening) || bSkyShadow); }
		// Outdoors at night the eye opens up; indoors the lamps set the level.
		PS.AutoExposureBias = BaseExposure + (bInside ? 0.0f : NightStops * (1.0f - FMath::SmoothStep(0.0f, 0.5f, SkyK)));
		// The eye gets used to warm lamps: indoors part of their color is taken out, as a camera does.
		static const float Warm = []() { float W = 5000.0f; FParse::Value(FCommandLine::Get(), TEXT("roomwhite="), W); return W; }();
		PS.bOverride_WhiteTemp = true;
		PS.WhiteTemp = Here.bInside && bLightsOn ? Warm : 6500.0f;
		PS.ToneCurveAmount = Curve;
		PS.ExpandGamut = Curve;
		PS.BlueCorrection = Curve * 0.6f;
	}
	Walker->Flashlight->SetIntensityUnits(ELightUnits::Candelas);
	Walker->Flashlight->SetIntensity(1.2f * FlashCandela * LightScale * (Bodycam && Bodycam->IsOn() ? UHabershamBodycam::Brighter * Bodycam->Dim : 1.0f));
	Reg->SetFixturesLit((Walking >= 0 || bRoaming || OutsideLightsOn()) && bLightsOn);
}
