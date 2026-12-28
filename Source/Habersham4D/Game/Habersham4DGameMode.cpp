#include "Game/Habersham4DGameMode.h"
#include "Habersham4D.h"
#include "Data/CivilGrades.h"
#include "Data/HabershamCoords.h"
#include "View/ElementsActor.h"
#include "View/WeatherActor.h"
#include "Sim/SiteGround.h"
#include "Pawns/OrbitPawn.h"
#include "Pawns/WalkPawn.h"
#include "Game/HabershamPlayerController.h"
#include "UI/HabershamHUD.h"
#include "Engine/World.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkyLight.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/StaticMesh.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Camera/PlayerCameraManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/ConfigCacheIni.h"
#include "HAL/FileManager.h"
#include "UnrealClient.h"
#include "Engine/Engine.h"
#include "Engine/CollisionProfile.h"
#include "InputCoreTypes.h"
#include "ShaderCompiler.h"
#include "HAL/IConsoleManager.h"

namespace
{
	FString Capitalize(const FString& S)
	{
		TArray<FString> Words;
		S.Replace(TEXT("_"), TEXT(" ")).ToLower().ParseIntoArray(Words, TEXT(" "));
		for (FString& W : Words)
		{
			if (W.Len() > 0) { W[0] = FChar::ToUpper(W[0]); }
		}
		return FString::Join(Words, TEXT(" "));
	}

	FString Where(const FHabershamActivity& A)
	{
		FString W = A.Building;
		if (!A.Floor.IsEmpty() && A.Zone == TEXT("FLOOR"))
		{
			W += FString::Printf(TEXT(" F%s"), *A.Floor);
		}
		else if (!A.Zone.IsEmpty())
		{
			W += TEXT(" ") + Capitalize(A.Zone);
		}
		return W;
	}

	FString JsonStr(const TSharedPtr<FJsonObject>& O, const TCHAR* Key)
	{
		const TSharedPtr<FJsonValue> V = O->TryGetField(Key);
		if (!V.IsValid() || V->IsNull()) { return FString(); }
		if (V->Type == EJson::Number) { return FString::SanitizeFloat(V->AsNumber(), 0); }
		if (V->Type == EJson::Boolean) { return V->AsBool() ? TEXT("true") : TEXT("false"); }
		FString S;
		V->TryGetString(S);
		return S;
	}

	/** Text for the rich text panels: markup characters escaped. */
	FString Esc(const FString& S)
	{
		return S.Replace(TEXT("&"), TEXT("&amp;")).Replace(TEXT("<"), TEXT("&lt;")).Replace(TEXT(">"), TEXT("&gt;")).Replace(TEXT("\""), TEXT("&quot;"));
	}

	/** Godot's sort key for the apartment picker: unit number, then level. */
	FString AptKey(const TSharedPtr<FJsonObject>& A)
	{
		return FString::Printf(TEXT("%06d|%s"), FCString::Atoi(*JsonStr(A, TEXT("unit"))), *JsonStr(A, TEXT("level")));
	}
}

const TCHAR* AHabersham4DGameMode::OrbitHelp = TEXT("<help>Left-click an element to see its schedule links, then Tab for its plan sheets.  N lists your notes on the plans, Shift+N goes to the next building.  Right-drag to orbit, middle-drag to pan, wheel to zoom.  Space plays, arrow keys step a week.  H hides the panels, T the FPS counter, R switches to a faster, softer picture.  Shift+I saves a bug shot and asks for a note for Claude, F5 reloads the scene.  L lists quantities, Z looks through the security cameras.</>");
const TCHAR* AHabersham4DGameMode::FreeHelp = TEXT("<help>Free cam: click the view, then mouse to look, WASD or arrows to move, E / Q up and down, Shift faster, wheel sets speed.  V switches between flying and walking.  O opens or closes the door you look at.  I inspects what is in the crosshair and Tab then shows its plan sheets, N lists your notes on the plans, P changes its color, G moves things (walls, fixtures, pipes), Shift+I saves a bug shot and asks for a note for Claude, F5 reloads.  E beside a golf cart drives it.  L lists quantities, Z looks through the security cameras.  Space plays, [ and ] step a week, comma and period the time of day.  T hides the FPS counter, R switches to a faster, softer picture, M turns the workers' radios off or on.  Esc frees the mouse for the panels; Esc again for the overview.</>");
const TCHAR* AHabersham4DGameMode::ZombieHelp = TEXT("<help>Zombie mode: Enter starts the rounds. WASD or arrows to move, mouse to look, Shift to run, F flashlight. Left button fires or swings, right button aims, R reloads. E takes what you look at; walking over ammo for a gun you have, or a health kit, picks it up. The wheel or 2 to 9 changes weapon: 2 knife, 3 bat, 4 axe, 5 hockey stick, 6 revolver, 7 shotgun, 8 rifle, 9 sniper rifle; 1 is the flashlight. The axe, and the shotgun close by, knock holes in walls and doors, and with a few more blows through an upper floor: mind the fall; G sets a charge that blows a way through a wall or a floor, so get back. Hold F at a door, a window or a hole to nail planks over it, hold E to pull them off again; more planks lie about and come out of walls you chop. Hold Q at a sofa, a bed, a dresser, a refrigerator or the like and walk to push or pull it, against a door for one; the wheel turns it. O opens or closes a door. V flies, and it waits. H shows the panels, where zombie mode is turned off.  Esc frees the mouse.</>");
const TCHAR* AHabersham4DGameMode::WalkHelp = TEXT("<help>Walking: WASD or arrows to move, mouse to look, Shift to hurry, F flashlight, V to fly, O or E opens or closes a door, E beside a golf cart drives it.  I inspects what you are looking at and Tab then shows its plan sheets, N lists your notes on the plans, P changes its color, G moves things (walls, fixtures, pipes).  L lists quantities, Z the security cameras.  [ and ] step a week, comma and period the time of day.  H hides the panels, T the FPS counter, R a faster, softer picture, Y turns the footstep sounds off or on, M the workers' radios.  Shift+I saves a bug shot with a note for Claude, F5 reloads.  Esc frees the mouse; Esc again leaves.</>");

const TArray<TPair<FString, double>>& AHabersham4DGameMode::Speeds()
{
	static const TArray<TPair<FString, double>> S = {
		{ TEXT("1 week / sec"), 7.0 }, { TEXT("2 weeks / sec"), 14.0 }, { TEXT("1 month / sec"), 30.0 }, { TEXT("1 day / sec"), 1.0 } };
	return S;
}

const TArray<TPair<FString, FString>>& AHabersham4DGameMode::Levels()
{
	static const TArray<TPair<FString, FString>> L = {
		{ TEXT("All levels"), TEXT("") }, { TEXT("Foundation"), TEXT("F0") }, { TEXT("Floor 1"), TEXT("L1") },
		{ TEXT("Floor 2"), TEXT("L2") }, { TEXT("Floor 3"), TEXT("L3") }, { TEXT("Exterior and roof"), TEXT("EX") } };
	return L;
}

AHabersham4DGameMode::AHabersham4DGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bTickEvenWhenPaused = true;
	DefaultPawnClass = AHabershamOrbitPawn::StaticClass();
	PlayerControllerClass = AHabershamPlayerController::StaticClass();
	HUDClass = AHabershamHUD::StaticClass();
	InfoText = OrbitHelp;
}

FString AHabersham4DGameMode::DataDir() const
{
	FString Dir;
	if (!FParse::Value(FCommandLine::Get(), TEXT("data="), Dir))
	{
		GConfig->GetString(TEXT("Habersham4D"), TEXT("DataDir"), Dir, GGameIni);
	}
	if (Dir.IsEmpty())
	{
		Dir = TEXT("JobData/data");
	}
	if (FPaths::IsRelative(Dir))
	{
		Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir(), Dir);
	}
	return Dir;
}

void AHabersham4DGameMode::StartPlay()
{
	Super::StartPlay();
	ReadTestArgs();
	// No on-screen engine warnings over the view (the sky dome is kept out of the sky light capture on purpose).
	GAreScreenMessagesEnabled = FParse::Param(FCommandLine::Get(), TEXT("screenmessages"));
	const double Started = FPlatformTime::Seconds();
	const FString Dir = DataDir();
	FString Error;
	if (!Store.LoadFile(FPaths::Combine(Dir, TEXT("schedule.json")), Error))
	{
		LoadError = Error;
		UE_LOG(LogHabersham, Error, TEXT("%s"), *Error);
		return;
	}
	Reg = GetWorld()->SpawnActor<AHabershamElements>();
	if (!Reg->LoadFiles(FPaths::Combine(Dir, TEXT("elements.json")), FPaths::Combine(Dir, TEXT("categories.json")), Error))
	{
		LoadError = Error;
		UE_LOG(LogHabersham, Error, TEXT("%s"), *Error);
		return;
	}
	HabershamCivil::Apply(Reg->Meta, Reg->Records);
	// The fixture models live beside the data: habersham4d/assets/fixtures.
	Reg->FixtureDir = FPaths::ConvertRelativePathToFull(FPaths::Combine(Dir, TEXT(".."), TEXT("assets"), TEXT("fixtures")));
	Reg->bUseV2 = !FParse::Param(FCommandLine::Get(), TEXT("assets-v1"));
	Reg->Build();
	Engine.Setup(&Store, Reg);
	Ground = GetWorld()->SpawnActor<AHabershamGround>();
	const TSharedPtr<FJsonObject>* Terrain = nullptr;
	if (Reg->Meta.IsValid() && Reg->Meta->TryGetObjectField(TEXT("terrain"), Terrain))
	{
		FParse::Value(FCommandLine::Get(), TEXT("cutfill="), Ground->CutFillStrength);
		Ground->TuftModel = FPaths::Combine(Reg->FixtureDir, TEXT("grass_tuft_v2.glb"));
		Ground->Build(*Terrain);
		AHabershamGround* G = Ground;
		Reg->DrapeHeight = [G](double X, double Z) { return G->DesignAt(X, Z); };
	}
	MakeEnvironment();

	FActorSpawnParameters SP;
	SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Walker = GetWorld()->SpawnActor<AHabershamWalkPawn>(AHabershamWalkPawn::StaticClass(), FVector(0, 0, 10000.0), FRotator::ZeroRotator, SP);
	Walker->OnExited = [this]() { LeaveWalk(); };
	Walker->OnModeChanged = [this](bool bFlying) { OnWalkerMode(bFlying); };
	BuildSteps();
	LightHolder = GetWorld()->SpawnActor<AActor>();
	LightHolder->SetRootComponent(NewObject<USceneComponent>(LightHolder, TEXT("Lights")));
	LightHolder->GetRootComponent()->RegisterComponent();
	MakeFills();

	// Panels: building picker and the apartment list, sorted by unit number then level.
	Title = FString::Printf(TEXT("%s · 4D"), Store.ProjectName.IsEmpty() ? TEXT("Project") : *Store.ProjectName);
	BuildingKeys.Add(FString());
	BuildingLabels.Add(TEXT("All buildings"));
	TMap<FString, FString> Labels;
	const TSharedPtr<FJsonObject>* Buildings = nullptr;
	if (Reg->Meta->TryGetObjectField(TEXT("buildings"), Buildings))
	{
		for (const TPair<FString, TSharedPtr<FJsonValue>>& KV : (*Buildings)->Values)
		{
			const FString L = JsonStr(KV.Value->AsObject(), TEXT("label"));
			BuildingKeys.Add(KV.Key);
			BuildingLabels.Add(L.IsEmpty() ? KV.Key : L);
			Labels.Add(KV.Key, L.IsEmpty() ? KV.Key : L);
		}
	}
	const TArray<TSharedPtr<FJsonValue>>* AptArr = nullptr;
	if (Reg->Meta->TryGetArrayField(TEXT("apartments"), AptArr))
	{
		for (const TSharedPtr<FJsonValue>& V : *AptArr) { Apartments.Add(V->AsObject()); }
	}
	Apartments.Sort([](const TSharedPtr<FJsonObject>& A, const TSharedPtr<FJsonObject>& B) { return AptKey(A) < AptKey(B); });
	for (const TSharedPtr<FJsonObject>& A : Apartments)
	{
		const FString B = JsonStr(A, TEXT("building"));
		const FString* L = Labels.Find(B);
		A->SetStringField(TEXT("building_label"), L ? *L : B);
		FString Lv = JsonStr(A, TEXT("level"));
		Lv.RemoveFromStart(TEXT("L"));
		ApartmentLabels.Add(FString::Printf(TEXT("%s · %s floor %s · %s"), *JsonStr(A, TEXT("unit")), L ? **L : *B, *Lv, *JsonStr(A, TEXT("type"))));
	}

	BuildPlaces();
	BuildDoors();
	BuildFixtures();
	BuildWeather();
	BuildRecordIndex();
	BuildPlans();
	if (const int32 Picked = LoadUserColors()) { UE_LOG(LogHabersham, Log, TEXT("Picked colors: %d"), Picked); }
	BuildMirrors();
	BuildCameras();
	BuildCarts();
	BuildRadios();
	BuildMoves();

	const FVector2D R = Store.RangeFor(FScheduleStore::EMode::Actual);
	T0 = R.X;
	T1 = R.Y;
	T = FMath::IsNaN(Store.DataDate) ? Store.RangeStart : Store.DataDate;
	T = FMath::Clamp(T, T0, T1);
	ReadCommandLine();
	bReady = true;
	bDirty = true;
	UE_LOG(LogHabersham, Log, TEXT("Loaded in %.1f s: %d apartments"), FPlatformTime::Seconds() - Started, Apartments.Num());
}

void AHabersham4DGameMode::MakeEnvironment()
{
	UWorld* W = GetWorld();
	float Exposure = -1.5f;
	float SkyLum = 1.5f;   // with LowerHemi: about as much fill from above as from the sides and below, like Godot's flat ambient
	float SkyWarm = 0.3f;
	FParse::Value(FCommandLine::Get(), TEXT("skywarm="), SkyWarm);
	FParse::Value(FCommandLine::Get(), TEXT("skylum="), SkyLum);
	FParse::Value(FCommandLine::Get(), TEXT("exposure="), Exposure);
	FParse::Value(FCommandLine::Get(), TEXT("skylight="), SkyIntensity);
	FParse::Value(FCommandLine::Get(), TEXT("lightscale="), LightScale);
	// Godot's sun: rotation (-52, -38, 0) degrees, YXZ. It shines toward (0.379, -0.788, -0.485) in the data frame.
	FVector SunData = StandardSun;
	FString SunArg;
	if (FParse::Value(FCommandLine::Get(), TEXT("sundir="), SunArg, false))   // data frame x,y,z, for testing
	{
		TArray<FString> P;
		SunArg.ParseIntoArray(P, TEXT(","));
		if (P.Num() == 3) { SunData = FVector(FCString::Atod(*P[0]), FCString::Atod(*P[1]), FCString::Atod(*P[2])); }
	}
	StandardSun = SunData;
	const FVector SunDir = HabershamCoords::DirToUE(SunData).GetSafeNormal();
	const FTransform SunXf(SunDir.Rotation(), FVector(0, 0, 10000.0));
	Sun = W->SpawnActorDeferred<ADirectionalLight>(ADirectionalLight::StaticClass(), SunXf);
	Sun->GetRootComponent()->SetMobility(EComponentMobility::Movable);
	FParse::Value(FCommandLine::Get(), TEXT("sunlux="), SunLux);   // 22.5 puts sunlit ground, brick and siding at Godot's brightness (linear tone curve)
	if (UDirectionalLightComponent* L = Cast<UDirectionalLightComponent>(Sun->GetLightComponent()))
	{
		L->SetIntensity(SunLux);
		L->SetAtmosphereSunLight(false);   // SkySource below lights the atmosphere
		L->SetDynamicShadowDistanceMovableLight(60000.0f);
	}
	Sun->FinishSpawning(SunXf);
	// The light's default component rotation is combined with the spawn rotation, which turned the
	// sun to a different direction (shadows fell the wrong way). Set the final rotation directly.
	Sun->GetLightComponent()->SetWorldRotation(SunDir.Rotation());
	// What lights the atmosphere, and so the color of the sky light's fill: the standard sun at any hour.
	// ApplyLighting dims and tints by the clock itself; an atmosphere that followed the sun as well dimmed
	// dawn and dusk twice. It is a thousandth of the sun (the sky luminance below makes up for it), so it
	// lights nothing on the site.
	constexpr float SkySourceScale = 0.001f;
	ADirectionalLight* SkySource = W->SpawnActorDeferred<ADirectionalLight>(ADirectionalLight::StaticClass(), SunXf);
	SkySource->GetRootComponent()->SetMobility(EComponentMobility::Movable);
	if (UDirectionalLightComponent* L = Cast<UDirectionalLightComponent>(SkySource->GetLightComponent()))
	{
		L->SetIntensity(SunLux * SkySourceScale);
		L->SetAtmosphereSunLight(true);
		L->SetCastShadows(false);
		L->SetLightingChannels(false, false, false);
	}
	SkySource->FinishSpawning(SunXf);
	SkySource->GetLightComponent()->SetWorldRotation(SunDir.Rotation());
	ASkyAtmosphere* Atmos = W->SpawnActor<ASkyAtmosphere>();
	if (USkyAtmosphereComponent* AC = Atmos ? Atmos->GetComponent() : nullptr)
	{
		Atmosphere = AC;
		// The plain atmosphere left the sky, and so the sky light's fill, near black next to the
		// sunlit ground; Godot fills shadows with a flat ambient of about 0.7 x the sun.
		AC->SetSkyLuminanceFactor(FLinearColor(SkyLum, SkyLum, SkyLum) * (1.0f / SkySourceScale));
		// Godot draws no haze. The atmosphere's aerial perspective blended the far buildings, roofs
		// and ground toward the bright sky in the overview (sheathing and framing turned white), so
		// it is off by default. -aerial= (distance scale, 1 = Unreal's default) brings it back.
		float Aerial = 0.0f;
		FParse::Value(FCommandLine::Get(), TEXT("aerial="), Aerial);
		AC->SetAerialPespectiveViewDistanceScale(Aerial);
	}
	Sky = W->SpawnActorDeferred<ASkyLight>(ASkyLight::StaticClass(), FTransform::Identity);
	if (USkyLightComponent* SC = Sky->GetLightComponent())
	{
		SC->SetMobility(EComponentMobility::Movable);
		SC->SetRealTimeCapture(true);
		// bLowerHemisphereIsBlack means "use LowerHemisphereColor below the horizon"; without it the
		// captured ground below the horizon is near black and ceilings and room interiors go dark.
		SC->bLowerHemisphereIsBlack = !FParse::Param(FCommandLine::Get(), TEXT("capturedground"));
		// Godot's ambient is one flat color from every side. Unreal's sky light comes from the bright sky
		// above and this color below, so roofs (facing the sky) got far more fill than walls and came
		// out light grey in shade. A brighter lower half evens it out: -lowerhemi= scales it.
		FParse::Value(FCommandLine::Get(), TEXT("lowerhemi="), LowerHemi);
		// The color is Godot's ambient (#9aa6b2), which gives shade its blue-grey cast (dark roofs
		// most of all); Godot's ground color (#8d8676) here warmed it.
		SC->SetLowerHemisphereColor(FLinearColor(FColor::FromHex(TEXT("9aa6b2"))) * LowerHemi);
		SC->SetIntensity(SkyIntensity);
		SC->SetMinOcclusion(0.45f);   // shade next to a wall keeps about half of the sky's light
		// The boosted atmosphere is deep blue; warm the fill toward Godot's grey-blue ambient
		// (#9aa6b2) so tan framing and drywall do not turn grey-green in shade. -skywarm= tunes it.
		SC->SetLightColor(FLinearColor(1.0f, FMath::Lerp(1.0f, 0.72f, SkyWarm), FMath::Lerp(1.0f, 0.45f, SkyWarm)));
	}
	Sky->FinishSpawning(FTransform::Identity);
	if (USkyLightComponent* SC = Sky->GetLightComponent())
	{
		SC->SetCaptureIsDirty();
		SC->RecaptureSky();
	}

	// Godot's procedural sky as a backdrop: a large sphere with a gradient from the ground colors
	// through the horizon to the zenith (M_Sky). It is only a background: the sky light still
	// captures the atmosphere, so the lighting tuned above does not change. -skybright= tunes it.
	if (UMaterialInterface* SkyMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Habersham4D/Materials/M_Sky.M_Sky")))
	{
		// Unreal's filmic tone curve flattens the backdrop; these put Godot's horizon (#d9e3ea)
		// and ground (#8d8676) back on screen at about their Godot values.
		FParse::Value(FCommandLine::Get(), TEXT("skybright="), SkyBright);
		FParse::Value(FCommandLine::Get(), TEXT("groundbright="), GroundBright);
		AStaticMeshActor* Dome = W->SpawnActor<AStaticMeshActor>(FVector::ZeroVector, FRotator::ZeroRotator);
		UStaticMeshComponent* DC = Dome->GetStaticMeshComponent();
		DC->SetMobility(EComponentMobility::Movable);
		DC->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")));
		DC->SetWorldScale3D(FVector(20000.0));
		SkyDome = UMaterialInstanceDynamic::Create(SkyMat, Dome);
		SkyDome->SetScalarParameterValue(TEXT("Brightness"), SkyBright);
		SkyDome->SetScalarParameterValue(TEXT("GroundBrightness"), GroundBright);
		DC->SetMaterial(0, SkyDome);
		DC->SetCastShadow(false);
		// The dome's collision is a solid sphere around the whole site: walking would stand on it.
		DC->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
		DC->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Dome->SetActorEnableCollision(false);
		DC->SetAffectDistanceFieldLighting(false);
		DC->SetAffectDynamicIndirectLighting(false);
		DC->bVisibleInRayTracing = false;
		DC->bVisibleInReflectionCaptures = false;
		DC->bVisibleInRealTimeSkyCaptures = false;
	}
	else
	{
		UE_LOG(LogHabersham, Warning, TEXT("No M_Sky material yet: run Scripts\\make_assets.bat"));
	}

	// Fixed exposure, like Godot's linear tonemap: auto exposure washed the site out to white
	// and made screenshots depend on how far it had adapted. -exposure= and -skylight= tune it.
	APostProcessVolume* PP = W->SpawnActor<APostProcessVolume>();
	Post = PP;
	FParse::Value(FCommandLine::Get(), TEXT("walkgi="), WalkGI);
	FParse::Value(FCommandLine::Get(), TEXT("sitegi="), SiteGI);
	FParse::Value(FCommandLine::Get(), TEXT("walkfill="), WalkFill);
	PP->bUnbound = true;
	FPostProcessSettings& S = PP->Settings;
	S.bOverride_AutoExposureMethod = true;
	S.AutoExposureMethod = EAutoExposureMethod::AEM_Manual;
	S.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
	S.AutoExposureApplyPhysicalCameraExposure = false;
	S.bOverride_AutoExposureBias = true;
	S.AutoExposureBias = Exposure;
	BaseExposure = Exposure;
	FParse::Value(FCommandLine::Get(), TEXT("nightstops="), NightStops);
	// Godot draws with a linear tonemap (color x light, clipped at white). Unreal's filmic curve lifted
	// dark roofs and flattened lit brick and paving; ToneCurveAmount 0 with ExpandGamut 0 is Unreal's
	// linear mapping. -tonecurve= (0 linear .. 1 filmic) brings the curve back.
	FParse::Value(FCommandLine::Get(), TEXT("tonecurve="), ToneCurve);
	FParse::Value(FCommandLine::Get(), TEXT("walktonecurve="), WalkToneCurve);
	S.bOverride_ToneCurveAmount = true;
	S.ToneCurveAmount = ToneCurve;
	S.bOverride_ExpandGamut = true;
	S.ExpandGamut = ToneCurve;
	S.bOverride_BlueCorrection = true;
	S.BlueCorrection = ToneCurve * 0.6f;
	// Sharpening after anti-aliasing keeps thin scaffold and rail lines crisp at a distance (-sharpen=).
	FParse::Value(FCommandLine::Get(), TEXT("sharpen="), Sharpen);
	S.bOverride_Sharpen = true;
	S.Sharpen = Sharpen;
	// Godot's ambient is flat: nothing shadows it. -skyshadow=1 turns Unreal's sky light shadowing
	// (distance field AO when Lumen is off) back on.
	int32 SkyShadow = bSkyShadow ? 1 : 0;
	FParse::Value(FCommandLine::Get(), TEXT("skyshadow="), SkyShadow);
	bSkyShadow = SkyShadow != 0;
	if (Sky) { Sky->GetLightComponent()->SetCastShadows(bSkyShadow); }
	ApplyAntiAliasing();
	ReadPicture();
}

void AHabersham4DGameMode::ReadPicture()
{
	bool bFast = false;
	GConfig->GetBool(TEXT("Habersham4D"), TEXT("FastPicture"), bFast, GGameUserSettingsIni);
	FString Arg;
	if (FParse::Value(FCommandLine::Get(), TEXT("picture="), Arg)) { bFast = Arg == TEXT("fast"); }
	SetFastPicture(bFast, false);
}

void AHabersham4DGameMode::SetFastPicture(bool bOn, bool bSave)
{
	bFastPicture = bOn;
	if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage")))
	{
		V->Set(bOn ? 67.0f : 100.0f, ECVF_SetByCode);
	}
	if (bSave)
	{
		GConfig->SetBool(TEXT("Habersham4D"), TEXT("FastPicture"), bOn, GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}
}

void AHabersham4DGameMode::ApplyAntiAliasing()
{
	// -aa=none|fxaa|taa|tsr. Godot draws with 2x MSAA: edges smoothed, thin lines kept whole and sharp.
	// Unreal's deferred renderer has no MSAA; FXAA is the closest (no temporal blur of thin lines).
	FString AA = DefaultAA;
	FParse::Value(FCommandLine::Get(), TEXT("aa="), AA);
	AA = AA.ToLower();
	const int32 Method = AA == TEXT("none") ? 0 : AA == TEXT("fxaa") ? 1 : AA == TEXT("taa") ? 2 : AA == TEXT("tsr") ? 4 : -1;
	if (Method < 0)
	{
		UE_LOG(LogHabersham, Warning, TEXT("Unknown -aa=%s (none, fxaa, taa, tsr); keeping the project setting"), *AA);
		return;
	}
	if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(TEXT("r.AntiAliasingMethod")))
	{
		V->Set(Method, ECVF_SetByCode);
	}
	UE_LOG(LogHabersham, Log, TEXT("Anti-aliasing: %s"), *AA);
}

void AHabersham4DGameMode::ReadCommandLine()
{
	const TCHAR* Cmd = FCommandLine::Get();
	FString V;
	FParse::Value(Cmd, TEXT("screenshot="), ShotPath);
	if (!ShotPath.IsEmpty() && FPaths::IsRelative(ShotPath))
	{
		ShotPath = FPaths::ConvertRelativePathToFull(FPaths::LaunchDir(), ShotPath);
	}
	if (FParse::Value(Cmd, TEXT("date="), V))
	{
		const double D = FScheduleStore::ToUnix(V + TEXT("T12:00:00"));
		if (!FMath::IsNaN(D)) { T = D; }
	}
	if (FParse::Param(Cmd, TEXT("baseline"))) { SetMode(FScheduleStore::EMode::Baseline); }
	if (FParse::Param(Cmd, TEXT("no-skin"))) { Opts.bShowSkin = false; }
	if (FParse::Param(Cmd, TEXT("no-ground"))) { Opts.bHideGround = true; }
	if (FParse::Param(Cmd, TEXT("no-walls"))) { Opts.bHideWalls = true; }
	if (FParse::Param(Cmd, TEXT("variance"))) { Opts.bVariance = true; }
	if (FParse::Param(Cmd, TEXT("unlinked"))) { Opts.bShowUnlinked = true; }
	if (FParse::Param(Cmd, TEXT("no-cutfill"))) { bCutFill = false; }
	if (FParse::Param(Cmd, TEXT("evening"))) { bEvening = true; }
	if (FParse::Param(Cmd, TEXT("grades"))) { bGrades = true; }
	if (FParse::Param(Cmd, TEXT("lights-off"))) { bLightsOn = false; }
	if (FParse::Param(Cmd, TEXT("overview"))) { bStartOverview = true; }
	if (FParse::Param(Cmd, TEXT("bug-shot"))) { bBugShotHook = true; }
	if (FParse::Param(Cmd, TEXT("no-fps"))) { bShowFps = false; }
	if (FParse::Param(Cmd, TEXT("no-panels")))
	{
		bLeftPanel = false;
		bRightPanel = false;
	}
	if (FParse::Value(Cmd, TEXT("level="), V)) { Opts.Level = V; }
	if (FParse::Value(Cmd, TEXT("building="), V)) { Opts.Building = V; }
	FParse::Value(Cmd, TEXT("focus="), FocusBuilding);
	if (FParse::Value(Cmd, TEXT("orbit="), OrbitArg, false)) { bStartOverview = true; }
	FParse::Value(Cmd, TEXT("walk="), WalkArg);
	FParse::Value(Cmd, TEXT("at="), AtArg, false);
	FParse::Value(Cmd, TEXT("fly="), FlyArg, false);
	FParse::Value(Cmd, TEXT("yaw="), YawArg);
	FParse::Value(Cmd, TEXT("pitch="), PitchArg);
	FParse::Value(Cmd, TEXT("step="), StepArg);
	ReadDayArgs();
	T = FMath::Clamp(T, T0, T1);
	++PanelSerial;
}

/** First frame with a pawn: frame the orbit camera, then start in free cam, a walk or the overview. */
void AHabersham4DGameMode::StartView()
{
	Orbit = OrbitPawn();
	if (Orbit == nullptr || Controller() == nullptr) { return; }
	bStarted = true;
	const FBox B = Reg->Bounds();
	Orbit->Frame(B.GetCenter(), B.GetSize().Size() * 0.5);
	if (!FocusBuilding.IsEmpty())
	{
		const FBox FB = Reg->Bounds(FocusBuilding);
		if (FB.IsValid) { Orbit->Frame(FB.GetCenter(), FB.GetSize().Size() * 0.6); }
	}
	if (!OrbitArg.IsEmpty())
	{
		// x,y,z,distance[,yaw_deg,pitch_deg]: orbit view for close screenshots
		TArray<FString> O;
		OrbitArg.ParseIntoArray(O, TEXT(","));
		if (O.Num() >= 4)
		{
			Orbit->Target = FVector(FCString::Atod(*O[0]), FCString::Atod(*O[1]), FCString::Atod(*O[2]));
			Orbit->Distance = FCString::Atod(*O[3]);
			if (O.Num() > 5)
			{
				Orbit->Yaw = FMath::DegreesToRadians(FCString::Atod(*O[4]));
				Orbit->Pitch = FMath::DegreesToRadians(FCString::Atod(*O[5]));
			}
		}
	}
	Orbit->UpdateView();
	if (!WalkArg.IsEmpty())
	{
		FString Unit = WalkArg, Level;
		WalkArg.Split(TEXT("@"), &Unit, &Level);
		for (int32 I = 0; I < Apartments.Num(); ++I)
		{
			if (JsonStr(Apartments[I], TEXT("unit")) == Unit && (Level.IsEmpty() || JsonStr(Apartments[I], TEXT("level")) == Level))
			{
				WalkPick = I;
				++PanelSerial;
				EnterWalk(I, ShotPath.IsEmpty());
				if (YawArg != TNumericLimits<double>::Max()) { Walker->TurnTo(YawArg, PitchArg); }
				if (StepArg != 0.0)
				{
					const FVector Fwd(-FMath::Sin(Walker->Yaw), 0.0, -FMath::Cos(Walker->Yaw));
					Walker->SetFeetPosition(Walker->FeetPosition() + Fwd * StepArg * HabershamCoords::Ft);
				}
				if (!AtArg.IsEmpty())
				{
					TArray<FString> P;
					AtArg.ParseIntoArray(P, TEXT(","));
					if (P.Num() == 3) { Walker->SetFeetPosition(FVector(FCString::Atod(*P[0]), FCString::Atod(*P[1]), FCString::Atod(*P[2]))); }
				}
				break;
			}
		}
	}
	if (!FlyArg.IsEmpty() && WalkArg.IsEmpty())
	{
		TArray<FString> F;
		FlyArg.ParseIntoArray(F, TEXT(","));
		EnterFree(false);
		if (F.Num() >= 3)
		{
			Walker->StartFly(FVector(FCString::Atod(*F[0]), FCString::Atod(*F[1]), FCString::Atod(*F[2])), FVector(0, 0, -1), false);
			if (F.Num() > 4) { Walker->TurnTo(FCString::Atod(*F[3]), FCString::Atod(*F[4])); }
		}
	}
	if (Walking < 0 && !bStartOverview && !bRoaming)
	{
		EnterFree(false);
	}
	bDirty = true;
	OpenPlansArg();
	if (FParse::Param(FCommandLine::Get(), TEXT("zombies"))) { SetZombieMode(true); }
}

AHabershamOrbitPawn* AHabersham4DGameMode::OrbitPawn() const
{
	if (Orbit) { return Orbit; }
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	return PC ? Cast<AHabershamOrbitPawn>(PC->GetPawn()) : nullptr;
}

AHabershamPlayerController* AHabersham4DGameMode::Controller() const
{
	return Cast<AHabershamPlayerController>(GetWorld()->GetFirstPlayerController());
}

void AHabersham4DGameMode::PossessPawn(APawn* P)
{
	AHabershamPlayerController* PC = Controller();
	if (PC && P && PC->GetPawn() != P)
	{
		PC->Possess(P);
		PC->SetViewTarget(P);
	}
}

void AHabersham4DGameMode::SetMode(FScheduleStore::EMode Mode)
{
	Opts.Mode = Mode;
	const FVector2D R = Store.RangeFor(Mode);
	T0 = R.X;
	T1 = R.Y;
	T = FMath::Clamp(T, T0, T1);
	bDirty = true;
	++PanelSerial;
}

void AHabersham4DGameMode::SetModeIndex(int32 Index)
{
	SetMode(Index == 1 ? FScheduleStore::EMode::Baseline : FScheduleStore::EMode::Actual);
}

int32 AHabersham4DGameMode::LevelIndex() const
{
	const int32 I = Levels().IndexOfByPredicate([this](const TPair<FString, FString>& L) { return L.Value == Opts.Level; });
	return FMath::Max(I, 0);
}

void AHabersham4DGameMode::SetLevelIndex(int32 Index)
{
	Opts.Level = Levels().IsValidIndex(Index) ? Levels()[Index].Value : FString();
	bDirty = true;
	++PanelSerial;
}

int32 AHabersham4DGameMode::BuildingIndex() const
{
	return FMath::Max(BuildingKeys.IndexOfByKey(Opts.Building), 0);
}

void AHabersham4DGameMode::SetBuildingIndex(int32 Index)
{
	Opts.Building = BuildingKeys.IsValidIndex(Index) ? BuildingKeys[Index] : FString();
	bDirty = true;
	++PanelSerial;
}

void AHabersham4DGameMode::Scrub(double NewT)
{
	if (IsTimeHeld()) { return; }
	T = FMath::Clamp(NewT, T0, T1);
	bDirty = true;
}

void AHabersham4DGameMode::SetPlaying(bool bOn)
{
	bPlaying = bOn;
}

void AHabersham4DGameMode::TogglePlay()
{
	if (IsTimeHeld()) { return; }
	if (!bPlaying && T >= T1) { T = T0; }
	SetPlaying(!bPlaying);
}

void AHabersham4DGameMode::StepWeek(int32 Sign)
{
	if (IsTimeHeld()) { return; }
	T = FMath::Clamp(T + Sign * 7.0 * FScheduleStore::Day, T0, T1);
	bDirty = true;
}

void AHabersham4DGameMode::ShowToast(const FString& Text)
{
	ToastText = Text;
	ToastLeft = 3.0;
}

void AHabersham4DGameMode::TogglePanels()
{
	if (bRoaming)
	{
		const bool bOn = !bLeftPanel;
		bLeftPanel = bOn;
		bRightPanel = bOn;
	}
	else if (Walking < 0)
	{
		const bool bOn = !bRightPanel;
		bLeftPanel = bOn;
		bRightPanel = bOn;
	}
	else
	{
		bWalkLabel = !bWalkLabel;
	}
}

void AHabersham4DGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bReady)
	{
		if (IsTesting() && !LoadError.IsEmpty())   // a test with no data fails instead of waiting
		{
			if (TestName.IsEmpty()) { TestName = TEXT("shotlist"); }
			ShotListPath.Empty();
			Check(false, LoadError);
			EndTest(false);
		}
		return;
	}
	if (!bStarted)
	{
		StartView();
		if (!bStarted) { return; }
	}
	if (AHabershamPlayerController* PC = Controller())
	{
		TickPlans();
		HandleKeys(PC);
	}
	if (bPlaying)
	{
		T += DeltaSeconds * Speeds()[SpeedIndex].Value * FScheduleStore::Day;
		if (T >= T1)
		{
			T = T1;
			SetPlaying(false);
		}
		bDirty = true;
	}
	if (bDirty)
	{
		bDirty = false;
		Refresh();
	}
	TickDay(DeltaSeconds);
	TickDoors(DeltaSeconds);
	TickLights(DeltaSeconds);
	TickWeather(DeltaSeconds);
	TickColors(DeltaSeconds);
	TickZombies(DeltaSeconds);
	TickMirrors(DeltaSeconds);
	TickCameras(DeltaSeconds);
	TickBugStatus(DeltaSeconds);
	TickCarts(DeltaSeconds);
	TickWeapons(DeltaSeconds);      // after the doors and carts: what E offers
	TickRadios(DeltaSeconds);
	TickMoves(DeltaSeconds);        // last: it has the line under the crosshair
	if (bTakeoffOpen && bTakeoffBuiltOnly && T != TakeoffT)
	{
		TakeoffWait -= DeltaSeconds;
		if (TakeoffWait <= 0.0) { TakeoffT = T; TakeoffWait = 0.5; ComputeTakeoff(); }
	}
	UpdateHeader();
	if (IsTesting()) { TickTests(); }
	if (ToastLeft > 0.0)
	{
		ToastLeft -= DeltaSeconds;
		if (ToastLeft <= 0.0) { ToastText.Empty(); }
	}
	if (const AHabershamPlayerController* PC = Controller())
	{
		if (PC->PlayerCameraManager && Ground) { Ground->FaceLabels(PC->PlayerCameraManager->GetCameraLocation(), PC->PlayerCameraManager->GetCameraRotation()); }
	}
	if (!ShotPath.IsEmpty())
	{
		++ShotFrames;
		if (bBugShotHook && ShotFrames == 100)   // test hook: also save a Shift+I bug shot
		{
			SaveBugShot(false);
		}
		// Give Lumen and the sky capture time to settle before the shot, and wait for shaders still
		// compiling (a material used for the first time, such as the labels after make_assets, was
		// missing from the shot).
		const bool bCompiling = GShaderCompilingManager && GShaderCompilingManager->IsCompiling() && ShotFrames < 3000;
		if (ShotFrames >= 120 && !bShotRequested && !bCompiling)
		{
			IFileManager::Get().Delete(*ShotPath, false, true, true);
			FScreenshotRequest::RequestScreenshot(ShotPath, true, false);   // with the panels, as Godot's shots
			bShotRequested = true;
		}
		if (bShotRequested && (IFileManager::Get().FileExists(*ShotPath) || ShotFrames > 3900))
		{
			if (ShotFrames > 3900) { UE_LOG(LogHabersham, Error, TEXT("Screenshot was not written: %s"), *ShotPath); }
			FGenericPlatformMisc::RequestExit(false);
			ShotPath.Empty();
		}
	}
}

void AHabersham4DGameMode::HandleKeys(AHabershamPlayerController* PC)
{
	auto Pressed = [PC](const FKey& K) { return PC->WasInputKeyJustPressed(K); };
	const bool bShift = PC->IsInputKeyDown(EKeys::LeftShift) || PC->IsInputKeyDown(EKeys::RightShift);
	if (bNoteOpen) { return; }   // the note box has the keys: typing must not work the shortcuts
	if (bPlansOpen) { PlanKeys(PC); return; }
	if (MoveKeys(PC)) { return; }
	if (bZombies && Pressed(EKeys::Enter))
	{
		if (Game.Phase == ERound::Break) { Game.Left = FMath::Min(Game.Left, 3.0); }
		else if (Game.Phase != ERound::Fight) { StartRounds(); }
		return;
	}
	if (Game.Phase == ERound::Over && Pressed(EKeys::BackSpace)) { StopRounds(); return; }
	if (Pressed(EKeys::I) && bShift)
	{
		SaveBugShot();
		return;
	}
	if (Pressed(EKeys::F5)) { ReloadScene(); return; }
	if (Pressed(EKeys::H)) { TogglePanels(); }
	if (Pressed(EKeys::L)) { ToggleTakeoff(); }
	if (Pressed(EKeys::Z)) { if (bShift) { ViewCamera(-1); } else { NextCamera(); } }
	if (Pressed(EKeys::T)) { bShowFps = !bShowFps; }
	if (Pressed(EKeys::R) && !OnFootForZombies()) { SetFastPicture(!bFastPicture); ShowToast(bFastPicture ? TEXT("Faster picture (a little softer)") : TEXT("Full sharpness")); }
	if (Pressed(EKeys::Y)) { SetFootsteps(!bFootsteps); ShowToast(bFootsteps ? TEXT("Footstep sounds on") : TEXT("Footstep sounds off")); }
	if (Pressed(EKeys::RightBracket)) { StepWeek(1); }
	if (Pressed(EKeys::LeftBracket)) { StepWeek(-1); }
	if (Pressed(EKeys::Period)) { SetHour(bSunClock ? Hour + 0.5 : Hour); ShowToast(ClockText(Hour)); }
	if (Pressed(EKeys::Comma)) { SetHour(bSunClock ? Hour - 0.5 : Hour); ShowToast(ClockText(Hour)); }
	if (Pressed(EKeys::Tab) && Driving < 0 && !PC->IsInputKeyDown(EKeys::LeftAlt) && !PC->IsInputKeyDown(EKeys::RightAlt)) { OpenPlans(); return; }
	if (Pressed(EKeys::N) && !bShift && Driving < 0) { OpenNoteList(); return; }
	if (Driving >= 0)
	{
		if (Pressed(EKeys::E) || Pressed(EKeys::Escape)) { ExitCart(); }   // the cart reads its own driving keys
		return;
	}
	if (Walking >= 0 || bRoaming)
	{
		if (Pressed(EKeys::M)) { SetRadios(!bRadios); ShowToast(bRadios ? TEXT("Workers' radios on") : TEXT("Workers' radios off")); }
		if (Pressed(EKeys::E) && TakePickup()) { return; }
		if (Pressed(EKeys::E) && !Walker->bFlying && CartNear >= 0) { EnterCart(CartNear); return; }
		if (Pressed(EKeys::O) || (Pressed(EKeys::E) && !Walker->bFlying)) { UseDoor(DoorAimed); }
		if (Pressed(EKeys::P) && PC->PlayerCameraManager)
		{
			// Color what is in the crosshair: 8 m when walking, any distance in free cam.
			const FVector From = HabershamCoords::FromUE(PC->PlayerCameraManager->GetCameraLocation());
			const FVector Dir = HabershamCoords::DirFromUE(PC->PlayerCameraManager->GetCameraRotation().Vector()).GetSafeNormal();
			OpenColorFor(Reg->Pick(From, Dir, Walker->bFlying ? 1e9 : 8.0));
		}
		if (Pressed(EKeys::I) && PC->PlayerCameraManager)
		{
			// What is in the crosshair: 8 m when walking, any distance in free cam.
			PickWith(PC->PlayerCameraManager->GetCameraLocation(), PC->PlayerCameraManager->GetCameraRotation().Vector(),
				Walker->bFlying ? TNumericLimits<double>::Max() : 8.0);
		}
		else if (Pressed(EKeys::SpaceBar) && bRoaming)
		{
			TogglePlay();
		}
		return;
	}
	if (Pressed(EKeys::C))
	{
		EnterFree(true);
		return;
	}
	if (Pressed(EKeys::SpaceBar)) { TogglePlay(); }
	if (Pressed(EKeys::Right)) { StepWeek(1); }
	if (Pressed(EKeys::Left)) { StepWeek(-1); }
	// Orbit-only shortcuts for the check boxes and pickers (not in the Godot viewer).
	if (Pressed(EKeys::P)) { SpeedIndex = (SpeedIndex + 1) % Speeds().Num(); ++PanelSerial; }
	if (Pressed(EKeys::B)) { SetModeIndex(Opts.Mode == FScheduleStore::EMode::Actual ? 1 : 0); }
	if (Pressed(EKeys::K)) { Opts.bShowSkin = !Opts.bShowSkin; bDirty = true; }
	if (Pressed(EKeys::M)) { Opts.bHideWalls = !Opts.bHideWalls; bDirty = true; }
	if (Pressed(EKeys::J)) { Opts.bHideGround = !Opts.bHideGround; bDirty = true; }
	if (Pressed(EKeys::X)) { Opts.bVariance = !Opts.bVariance; bDirty = true; }
	if (Pressed(EKeys::U)) { Opts.bShowUnlinked = !Opts.bShowUnlinked; bDirty = true; }
	if (Pressed(EKeys::G) && !OnFootForZombies()) { bCutFill = !bCutFill; bDirty = true; }
	const FKey LevelKeys[] = { EKeys::Zero, EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five };
	for (int32 K = 0; K < 6; ++K)
	{
		if (Pressed(LevelKeys[K])) { SetLevelIndex(K); }
	}
	if (Pressed(EKeys::N) && bShift) { SetBuildingIndex((BuildingIndex() + 1) % FMath::Max(1, BuildingKeys.Num())); }
	float Mx = 0.f, My = 0.f;
	PC->GetMousePosition(Mx, My);
	if (Pressed(EKeys::LeftMouseButton))
	{
		PressPos = FVector2D(Mx, My);
	}
	if (PC->WasInputKeyJustReleased(EKeys::LeftMouseButton) && FVector2D::Distance(PressPos, FVector2D(Mx, My)) < 5.0)
	{
		FVector WorldPos, WorldDir;
		if (PC->DeprojectMousePositionToWorld(WorldPos, WorldDir))
		{
			PickWith(WorldPos, WorldDir, TNumericLimits<double>::Max());
		}
	}
}

void AHabersham4DGameMode::PickWith(const FVector& FromUE, const FVector& DirUE, double MaxDist)
{
	const bool bUnlimited = MaxDist >= 1e9;
	const FVector From = HabershamCoords::FromUE(FromUE);
	const FVector Dir = HabershamCoords::DirFromUE(DirUE).GetSafeNormal();
	const int32 Best = Reg->Pick(From, Dir, bUnlimited ? 1e9 : MaxDist);
	Engine.Selected = Best;
	bGroundPicked = false;
	bDirty = true;
	TArray<FString> Lines;
	if (Best < 0)
	{
		FVector Hit;
		if (Ground->RayHit(From, Dir, bUnlimited ? 3000.0 : MaxDist, Hit)) { ShowGround(Hit); }
		else { InfoText = TEXT("<help>Nothing selected.</>"); }
		return;
	}
	const TSharedPtr<FJsonObject>& Rec = Reg->Records[Best];
	Lines.Add(FString::Printf(TEXT("<b>%s</>   <grey>%s</>"), *Esc(Reg->CategoryLabel(Best)), *Esc(JsonStr(Rec, TEXT("id")))));
	FString W = FString::Printf(TEXT("Building %s · level %s"), *JsonStr(Rec, TEXT("building")), *JsonStr(Rec, TEXT("level")));
	if (!JsonStr(Rec, TEXT("unit")).IsEmpty()) { W += TEXT(" · apartment ") + JsonStr(Rec, TEXT("unit")); }
	if (!JsonStr(Rec, TEXT("fixture")).IsEmpty()) { W += TEXT(" · ") + JsonStr(Rec, TEXT("fixture")).Replace(TEXT("_"), TEXT(" ")); }
	Lines.Add(Esc(W + FString::Printf(TEXT(" · from the %s (%s)"), *JsonStr(Rec, TEXT("source")), *JsonStr(Rec, TEXT("trust")))));
	if (!JsonStr(Rec, TEXT("product")).IsEmpty()) { Lines.Add(Esc(TEXT("Product: ") + JsonStr(Rec, TEXT("product")))); }
	const TSharedPtr<FJsonObject>* Q = nullptr;
	if (Rec->TryGetObjectField(TEXT("quantities"), Q) && (*Q)->Values.Num() > 0)
	{
		TArray<FString> Parts;
		for (const TPair<FString, TSharedPtr<FJsonValue>>& KV : (*Q)->Values)
		{
			Parts.Add(KV.Key + TEXT(" ") + JsonStr(*Q, *KV.Key));
		}
		Lines.Add(Esc(TEXT("Quantities: ") + FString::Join(Parts, TEXT(", "))));
	}
	const TArray<TSharedPtr<FJsonValue>>* LinkList = nullptr;
	if (!Rec->TryGetArrayField(TEXT("links"), LinkList) || LinkList->Num() == 0)
	{
		Lines.Add(TEXT("<orange>No schedule link.</>"));
	}
	else
	{
		for (const TSharedPtr<FJsonValue>& LV : *LinkList)
		{
			const TSharedPtr<FJsonObject> L = LV->AsObject();
			const int32 Uid = (int32)L->GetNumberField(TEXT("uid"));
			const FHabershamActivity* A = Store.Activities.Find(Uid);
			if (A == nullptr) { continue; }
			const FString Floor = (!A->Floor.IsEmpty() && A->Zone == TEXT("FLOOR")) ? FString::Printf(TEXT(" F%s"), *A->Floor) : FString();
			Lines.Add(FString::Printf(TEXT("%s  <b>%s</>  (UID %d, %s%s)"), *Capitalize(JsonStr(L, TEXT("role"))), *Esc(A->Name), Uid, *Esc(A->Building), *Floor));
			Lines.Add(FString::Printf(TEXT("    baseline %s–%s   actual/forecast %s–%s   %d%% complete"),
				*FScheduleStore::ShortDate(A->Baseline.X), *FScheduleStore::ShortDate(A->Baseline.Y),
				*FScheduleStore::ShortDate(A->Actual.X), *FScheduleStore::ShortDate(A->Actual.Y), (int32)A->Pct));
		}
	}
	InfoText = FString::Join(Lines, TEXT("\n")) + PlansLine();
}

void AHabersham4DGameMode::ShowGround(const FVector& P)
{
	const double Ft = HabershamCoords::Ft;
	const double Design = Ground->DesignAt(P.X, P.Z) / Ft + Ground->DatumFt;
	const double Existing = Ground->ExistingAt(P.X, P.Z) / Ft + Ground->DatumFt;
	const double Now = Ground->HeightAt(P.X, P.Z) / Ft + Ground->DatumFt;
	TArray<FString> Lines;
	Lines.Add(FString::Printf(TEXT("<b>Ground</>   <grey>x %.1f, z %.1f m</>"), P.X, P.Z));
	Lines.Add(FString::Printf(TEXT("Design (finished) grade  <b>%.2f ft</>"), Design));
	Lines.Add(FString::Printf(TEXT("Existing grade  %.2f ft   ·   on this date  %.2f ft"), Existing, Now));
	const double Total = Existing - Design;
	const double Left = Now - Design;
	if (FMath::Abs(Total) < 0.05)
	{
		Lines.Add(TEXT("No cut or fill here."));
	}
	else
	{
		const FString Rest = FMath::Abs(Left) >= 0.05
			? FString::Printf(TEXT("   ·   %.1f ft still to %s"), FMath::Abs(Left), Left > 0 ? TEXT("cut") : TEXT("fill"))
			: FString(TEXT("   ·   at design grade"));
		Lines.Add(FString::Printf(TEXT("<%s>%s %.1f ft</> in all%s"), Total > 0 ? TEXT("cut") : TEXT("fill"), Total > 0 ? TEXT("Cut") : TEXT("Fill"), FMath::Abs(Total), *Rest));
	}
	Lines.Add(TEXT("<grey>Existing ground from the C-9 contours, design grade from the L-1 spot grades.</>"));
	bGroundPicked = true;
	GroundPick = P;
	InfoText = FString::Join(Lines, TEXT("\n")) + PlansLine();
}

void AHabersham4DGameMode::Refresh()
{
	FHabershamOptions O = Opts;
	if (Walking >= 0 && !Walker->bFlying)
	{
		O.Level.Empty();
		O.Building.Empty();
		O.bShowSkin = true;
		O.bKeepCeilings = true;
	}
	else
	{
		O.bKeepCeilings = false;
	}
	const FHabershamStats S = Engine.Apply(T, O);
	if (Ground->IsBuilt())
	{
		Ground->Apply(T, Store, Opts.Mode);
		Ground->SetDisplay(bGrades, bCutFill, Opts.bHideGround);
	}
	ApplyLighting();
	bLightsDirty = true;
	if (Weather) { Weather->OnDate(T, Opts.Mode); }
	const bool bForecast = Opts.Mode == FScheduleStore::EMode::Actual && !FMath::IsNaN(Store.DataDate) && T > Store.DataDate;
	DateLine = FScheduleStore::DateText(T);
	SubLine = FString::Printf(TEXT("%s dates%s   ·   data date %s"),
		Opts.Mode == FScheduleStore::EMode::Baseline ? TEXT("Baseline") : TEXT("Actual"),
		bForecast ? TEXT(" (forecast past the data date)") : TEXT(""),
		*FScheduleStore::DateText(Store.DataDate));
	StatsLine = FString::Printf(TEXT("Elements built %d   in progress %d   not started %d"), S.Built, S.InProgress, S.NotStarted);
	if (S.Behind > 0)
	{
		StatsLine += FString::Printf(TEXT("\nIn progress past baseline finish: %d"), S.Behind);
	}
	if ((Walking >= 0 || bRoaming) && !Walker->bFlying && !bPlaying && T != CollisionT)
	{
		BuildCollision();
	}
	if (T != CartsT) { SettleCarts(); }
	ShowActive();
}

void AHabersham4DGameMode::ShowActive()
{
	static const TSet<FString> Types = { TEXT("construct"), TEXT("finish"), TEXT("inspect"), TEXT("milestone") };
	TArray<int32> Uids = Store.InProgress(T, Opts.Mode);
	Uids.RemoveAll([this](int32 U) { return !Types.Contains(Store.Activities[U].TaskType); });
	Uids.Sort([this](int32 A, int32 B)
	{
		const FHabershamActivity& X = Store.Activities[A];
		const FHabershamActivity& Y = Store.Activities[B];
		return FString::Printf(TEXT("%s|%s|%s"), *X.Building, *X.Floor, *X.Name) < FString::Printf(TEXT("%s|%s|%s"), *Y.Building, *Y.Floor, *Y.Name);
	});
	TArray<FString> Lines;
	Lines.Add(FString::Printf(TEXT("<b>Under way on this date (%d)</>"), Uids.Num()));
	int32 Shown = 0;
	for (const int32 U : Uids)
	{
		const FHabershamActivity& A = Store.Activities[U];
		if (!Opts.Building.IsEmpty() && A.Building != Opts.Building) { continue; }
		const FVector2D Sp = Store.Span(U, Opts.Mode);
		Lines.Add(FString::Printf(TEXT("<grey>%s</>  %s  <grey>%s–%s</>"), *Esc(Where(A)), *Esc(A.Name), *FScheduleStore::ShortDate(Sp.X), *FScheduleStore::ShortDate(Sp.Y)));
		if (++Shown >= 18)
		{
			Lines.Add(FString::Printf(TEXT("<grey>… and %d more</>"), Uids.Num() - Shown));
			break;
		}
	}
	ActiveText = FString::Join(Lines, TEXT("\n"));
}
