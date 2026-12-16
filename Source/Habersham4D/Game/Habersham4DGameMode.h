#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "Data/ScheduleStore.h"
#include "Sim/FourD.h"
#include "Habersham4DGameMode.generated.h"

class AHabershamElements;
class AHabershamGround;
class AHabershamOrbitPawn;
class AHabershamWalkPawn;
class AHabershamPlayerController;
class ADirectionalLight;
class AHabershamWeather;
class ASkyLight;
class ULocalLightComponent;
class UMaterialInstanceDynamic;
class FJsonObject;

/** Where a point is: an apartment, a floor of a building, over a roof, or the site. */
struct FHabershamWhere
{
	int32 Apartment = -1;
	FString Building;          // the one it is in, or the nearest
	FString Level;             // "L1".. when on a floor
	FString Side;              // outside: which side of the building (plan north)
	double DistanceM = 0.0;    // to the building's outline
	double FloorM = 0.0;
	double GroundFt = 0.0;
	bool bInside = false;
	bool bAbove = false;
};

/** The sun at the site at some date and time. ToSun is in the data frame. */
struct FHabershamSun
{
	FVector ToSun = FVector(0, 1, 0);
	double Elevation = 90.0;   // degrees
	double Azimuth = 180.0;    // degrees clockwise from north
	double Sunrise = 6.0;      // local hours
	double Sunset = 18.0;
	bool bDaylightTime = false;
};

/**
 * Runs the viewer: loads the data, builds the model and the ground, keeps the date, applies the
 * 4D look, and handles keys, picking, free cam, walk mode, fixture lights, bug shots and
 * command-line screenshots. Port of main.gd. Starts in free cam (fly anywhere; V switches
 * between flying and walking). Esc twice, or the Overview button, gives the orbit overview;
 * C or the Free cam button goes back to free cam. Or walk through any apartment with its light
 * fixtures as the RCPs show them. The panels (UI/HabershamPanels) read the state below and call the
 * public actions.
 */
UCLASS()
class HABERSHAM4D_API AHabersham4DGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AHabersham4DGameMode();
	virtual void StartPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	static const TArray<TPair<FString, double>>& Speeds();
	static const TArray<TPair<FString, FString>>& Levels();
	static const TCHAR* OrbitHelp;
	static const TCHAR* FreeHelp;
	static const TCHAR* WalkHelp;

	// ---- read by the panels. Rich text uses <b>, <grey>, <orange>, <cut>, <fill>, <help> tags.
	FString Title;
	FString DateLine;
	FString SubLine;
	FString StatsLine;
	FString ActiveText;
	FString InfoText;
	FString WalkLabel;              // live header: building, floor, apartment
	FString WalkDetail;             // second line: type, elevations, date
	FString WalkWork;               // third line: what is under way on that floor
	FHabershamWhere Here;
	FString ToastText;
	FString LoadError;
	bool bLeftPanel = true;
	bool bRightPanel = true;
	bool bShowFps = true;           // T, or -no-fps; stays on when H hides the panels
	bool bWalkLabel = false;
	bool bCrosshair = false;
	bool bFreeEnabled = true;
	/** Enabled until the first switch of view, as in Godot (its button starts enabled; Overview from
	 * the overview just keeps the orbit view). */
	bool bOverviewEnabled = true;
	bool bPlaying = false;
	int32 SpeedIndex = 0;
	double T = 0.0;
	double T0 = 0.0;
	double T1 = 1.0;
	FHabershamOptions Opts;            // what the panels show; walk mode overrides some when applying
	bool bCutFill = true;
	bool bLightsOn = true;
	bool bEvening = false;
	/** Time of day (site local time, 0 to 24). Until bSunClock is set the standard daylight is used. */
	bool bSunClock = false;
	double Hour = 10.0;
	bool bCycleDay = true;          // day and night pass while the timelapse plays
	double DayLength = 24.0;        // seconds of playing per day and night (-daylength=)
	FString TimeLine;
	FHabershamSun SunNow;
	bool bGrades = false;
	int32 WalkPick = 0;
	TArray<FString> ApartmentLabels;
	TArray<FString> BuildingKeys;   // "" (all), then meta.buildings keys
	TArray<FString> BuildingLabels;
	int32 Walking = -1;             // apartment being walked, or -1
	bool bRoaming = false;          // free cam / free walk, not tied to an apartment
	/** Bumped when the panels' pickers must re-read their selection. */
	int32 PanelSerial = 0;

	// ---- actions (panels, keys and the command line)
	void Scrub(double NewT);
	void SetPlaying(bool bOn);
	void TogglePlay();
	void StepWeek(int32 Sign);
	void SetSpeed(int32 Index) { SpeedIndex = Index; }
	void SetModeIndex(int32 Index);
	int32 LevelIndex() const;
	void SetLevelIndex(int32 Index);
	int32 BuildingIndex() const;
	void SetBuildingIndex(int32 Index);
	void MarkDirty() { bDirty = true; }
	void EnterWalk(int32 Index, bool bCaptureMouse = true);
	void EnterFree(bool bCaptureMouse);
	void LeaveWalk();
	void TogglePanels();
	/** Saves the frame on screen (with a red cross at its center) and a .json of where the camera is. */
	void SaveBugShot();
	void SetHour(double NewHour);
	void UseStandardLight();
	void SetEvening(bool bOn) { bEvening = bOn; if (bOn) { bSunClock = false; } bDirty = true; }
	static FString ClockText(double HourLocal);
	FHabershamSun SunAt(double DateT, double HourLocal) const;
	/** Open or close every door, or the one in the crosshair (O, or E when walking). */
	void SetAllDoors(bool bOpen);
	void UseDoor(int32 Index);
	/** Footcandles on the ground: 0 off, 1 the installed fixtures, 2 the engineer's plan ES1.2. */
	int32 FcMap = 0;
	void SetFcMap(int32 Mode);
	FString LightLine;              // footcandles where you stand or look
	FString FcLine;                 // average and dark share of the drives
	FString DoorHint;               // "O   open the door" when one is in the crosshair
	/** Rain, wind, tornado and fire (GameModeWeather.cpp). */
	UPROPERTY()
	TObjectPtr<AHabershamWeather> Weather;
	int32 TornadoPick = 2;          // EF rating the button sends
	void SendTornado(int32 Ef);
	void LightFire();
	double TimeFraction() const { return T1 > T0 ? (T - T0) / (T1 - T0) : 0.0; }

private:
	FString DataDir() const;
	void MakeEnvironment();
	void ReadCommandLine();
	void StartView();
	void HandleKeys(AHabershamPlayerController* PC);
	void Refresh();
	void ShowActive();
	void PickWith(const FVector& FromUE, const FVector& DirUE, double MaxDist);
	void ShowGround(const FVector& P);
	void SetMode(FScheduleStore::EMode Mode);
	void ShowToast(const FString& Text);
	AHabershamOrbitPawn* OrbitPawn() const;
	AHabershamPlayerController* Controller() const;
	void PossessPawn(APawn* P);
	void OnWalkerMode(bool bFlying);
	void SetRoamingPanels(bool bOn);
	void SetWalkingPanels(bool bOn);

	// time of day (GameModeDay.cpp)
	void ReadDayArgs();
	void TickDay(float DeltaSeconds);
	void UpdateSun();
	FVector StandardSun = FVector(0.379, -0.788, -0.485);   // the way it shines, data frame
	float DayK = 1.0f;
	float SkyK = 1.0f;
	float BaseExposure = -1.5f;
	float NightStops = 2.0f;        // how far the eye adapts outdoors at night (-nightstops=)
	bool bLightDirty = false;

	// doors (GameModeDoors.cpp)
	struct FDoor
	{
		int32 Record = -1;
		bool bGarage = false;
		FVector Hinge = FVector::ZeroVector;
		FVector OpenAt = FVector::ZeroVector;
		FVector ClosedAt = FVector::ZeroVector;
		FVector Inward = FVector::ZeroVector;
		double OpenRot = 0.0;
		double ClosedRot = 0.0;
		double Open = 1.0;          // now, 0 closed to 1 open
		double Target = 1.0;
		FBox Opening = FBox(ForceInit);
	};
	TArray<FDoor> Doors;
	int32 DoorsFixed = 0;
	int32 DoorAimed = -1;
	bool bDoorCollisionDirty = true;
	UPROPERTY()
	TObjectPtr<class UInstancedStaticMeshComponent> DoorCollision;
	void BuildDoors();
	void PoseDoor(FDoor& D);
	void TickDoors(float DeltaSeconds);
	int32 AimedDoor() const;

	// light fixtures (GameModeLights.cpp)
	struct FLightType
	{
		FString Name;
		FString What;
		double Lumens = 0.0;
		double Kelvin = 3500.0;
		double Peak = 0.0;          // candela
		double AsPlotted = 1.0;     // share of the submitted lumens that reproduces sheet ES1.2
		TArray<float> Table;        // candela: 37 vertical angles x 13 horizontal
		double Candela(double Vert, double Horiz) const;
	};
	struct FFixture { int32 Record = -1; int32 Type = 0; FVector At = FVector::ZeroVector; FVector Aim = FVector::ZeroVector; bool bOutside = false; };
	TArray<FLightType> LightTypes;
	TArray<FFixture> Fixtures;
	TArray<FVector> PlanFc;            // ES1.2: x, z (data frame), footcandles
	int32 FansNoLight = 0;
	int32 MaxRoomLights = 40;
	int32 MaxShadowLights = 8;
	int32 LightsLit = 0;
	float BounceLux = 0.0f;            // room light returned by walls and ceilings, engine lux
	FVector LightsAt = FVector(1e9);
	bool bLightsDirty = true;
	bool bOutsideWas = false;
	bool bFcDirty = true;
	int32 FcMapShown = 0;
	double FcAverage = 0.0;
	double LightReadLeft = 0.0;
	void BuildFixtures();
	void TickLights(float DeltaSeconds);
	void UpdateFixtureLights(bool bForce);
	bool OutsideLightsOn() const;
	double FootcandlesAt(const FVector& P, bool bOutsideOnly, bool bShadowed, bool bAsPlotted) const;
	void BuildFcMap();
	UPROPERTY()
	TObjectPtr<class UProceduralMeshComponent> FcMesh;
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> OverlayMat;
	UPROPERTY()
	TArray<TObjectPtr<class UTextureLightProfile>> Profiles;

	// weather (GameModeWeather.cpp)
	float GloomShown = 0.0f;
	int32 DamageSeen = 0;
	double DamageCheck = 0.0;
	void BuildWeather();
	void TickWeather(float DeltaSeconds);
	FVector AimedPoint(int32& OutRecord) const;

	// live header (GameModeWhere.cpp)
	struct FPlace { FString Building; FString Level; double FloorM = 0.0; double CeilingM = 0.0; TArray<FVector2D> Poly; };
	TArray<FPlace> Places;                     // one per apartment, same order
	TMap<FString, TArray<FBox>> Footprints;    // slab pieces per building
	FVector HeaderAt = FVector(1e9);
	uint32 HeaderKey = 0;
	void BuildPlaces();
	FHabershamWhere WhereIs(const FVector& Eye) const;
	void UpdateHeader();

	// walk mode (GameModeWalk.cpp)
	void BuildCollision();
	void MakeFills();
	void ApplyLighting();

	// bug shots (GameModeBugShot.cpp)
	TSharedPtr<FJsonObject> BugShotInfo();
	TSharedPtr<FJsonObject> RecInfo(int32 I, const FVector& Eye) const;
	void CameraView(FVector& Eye, FVector& Look, double& VFov) const;

	// automated tests and shot lists (GameModeTests.cpp): -test=smoke|freecam|grades, -shotlist=<json> -out=<folder>
	void ReadTestArgs();
	void TickTests();
	void Check(bool bOk, const FString& What);
	void EndTest(bool bOk);
	void ExitWithCode(int32 Code);
	void TestKey(const FKey& Key, bool bDown);
	void TestTap(const FKey& Key);
	void TestSmoke();
	void TestFreecam();
	void TestGrades();
	void TestHeader();
	void TestDay();
	void TestDoors();
	void TestWalk();
	void TestLights();
	void TestWeather();
	void TickShotList();
	bool IsTesting() const { return !TestName.IsEmpty() || !ShotListPath.IsEmpty(); }
	FString TestName;
	int32 TestStep = 0;
	int32 TestWait = 0;
	int32 TestFailures = 0;
	int32 TestWeatherCount = 0;
	int32 TestEsc = 0;
	FVector TestP0 = FVector::ZeroVector;
	FVector2D TestBest = FVector2D::ZeroVector;
	TArray<FKey> TestRelease;
	TArray<FKey> TestReleaseNow;
	FString ShotListPath;
	FString ShotListOut;
	TArray<TSharedPtr<FJsonObject>> ShotList;
	int32 ShotIndex = -1;
	int32 ShotPhase = 0;
	int32 ShotFramesWaited = 0;
	int32 ShotListFailures = 0;

	FScheduleStore Store;
	FFourD Engine;
	TArray<TSharedPtr<FJsonObject>> Apartments;

	UPROPERTY()
	TObjectPtr<AHabershamElements> Reg;

	UPROPERTY()
	TObjectPtr<AHabershamGround> Ground;

	UPROPERTY()
	TObjectPtr<AHabershamOrbitPawn> Orbit;

	UPROPERTY()
	TObjectPtr<AHabershamWalkPawn> Walker;

	UPROPERTY()
	TObjectPtr<ADirectionalLight> Sun;

	UPROPERTY()
	TObjectPtr<ASkyLight> Sky;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> SkyDome;

	UPROPERTY()
	TObjectPtr<class APostProcessVolume> Post;
	/** Global illumination indoors: Godot lights a walk with a flat ambient that walls do not block. */
	FString WalkGI = TEXT("flat");
	FString SiteGI = TEXT("flat");   // Godot has no GI; Lumen darkened the ground and lit roofs from above
	float WalkFill = 0.45f;

	UPROPERTY()
	TObjectPtr<AActor> LightHolder;

	UPROPERTY()
	TArray<TObjectPtr<ULocalLightComponent>> Lights;
	TArray<int32> LightFixture;        // the fixture each light stands for, or -1

	UPROPERTY()
	TArray<TObjectPtr<class UDirectionalLightComponent>> Fills;

	float SunLux = 19.0f;
	float SkyIntensity = 1.5f;
	float SkyBright = 3.0f;
	float GroundBright = 3.6f;
	float LightScale = 1.0f;
	/** Shading match with Godot (see MakeEnvironment): tone curve amount, sharpening, sky light shadowing, AA. */
	float ToneCurve = 1.0f;   // filmic: bright walls keep their detail
	float WalkToneCurve = 1.0f;
	float LowerHemi = 2.5f;
	float Sharpen = 0.0f;
	bool bSkyShadow = true;
	FString DefaultAA = TEXT("tsr");
	void ApplyAntiAliasing();

	bool bReady = false;
	bool bDirty = true;
	bool bStarted = false;
	bool bStartOverview = false;
	double CollisionT = TNumericLimits<double>::Lowest();
	double ToastLeft = 0.0;
	FString ShotPath;
	int32 ShotFrames = 0;
	bool bShotRequested = false;
	bool bBugShotHook = false;
	FString FocusBuilding;
	FString OrbitArg;
	FString WalkArg;
	FString AtArg;
	FString FlyArg;
	double YawArg = TNumericLimits<double>::Max();
	double PitchArg = -3.0;
	double StepArg = 0.0;
	FVector2D PressPos = FVector2D::ZeroVector;
	FDelegateHandle ShotHandle;
	FString PendingBugPng;
};
