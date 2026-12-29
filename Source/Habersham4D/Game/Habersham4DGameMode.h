#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "Data/ScheduleStore.h"
#include "Sim/FourD.h"
#include "Sim/ZombiePaths.h"
#include "View/ElementsActor.h"
#include "Game/MoveState.h"
#include "Async/Future.h"
#include "Habersham4DGameMode.generated.h"

class AHabershamElements;
class AHabershamGround;
class AHabershamOrbitPawn;
class AHabershamWalkPawn;
class AHabershamHitMarks;
class AHabershamZombie;
class UHabershamWeapons;
class UHabershamBodycam;
class AHabershamCartPawn;
class AHabershamPlayerController;
class ADirectionalLight;
class AHabershamWeather;
class ASkyLight;
class ULocalLightComponent;
class UMaterialInstanceDynamic;
class FJsonObject;
class UTexture2D;
struct FPlanPicture;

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
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	static const TArray<TPair<FString, double>>& Speeds();
	static const TArray<TPair<FString, FString>>& Levels();
	static const TCHAR* OrbitHelp;
	static const TCHAR* FreeHelp;
	static const TCHAR* WalkHelp;
	static const TCHAR* ZombieHelp;
	const TCHAR* FootHelp() const { return bZombies ? ZombieHelp : WalkHelp; }
	static const TCHAR* CartHelp;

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
	bool bFastPicture = false;
	void SetFastPicture(bool bOn, bool bSave = true);
	/** Footstep sounds while walking (GameModeSteps.cpp): Y, or the check box. */
	bool bFootsteps = true;
	void SetFootsteps(bool bOn);
	/** Workers' radios in the apartments under construction (GameModeRadios.cpp): M, or the check box. */
	bool bRadios = true;
	void SetRadios(bool bOn);
	/** Saves the frame on screen (with a red cross at its center) and a .json of where the camera is,
	 * then opens the bug note box (bAskNote false: the shot only, as the screenshot hook does). */
	void SaveBugShot(bool bAskNote = true);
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

	// ---- tools (UI/HabershamTools reads these and calls the actions)
	int32 SelectedRecord() const { return Engine.Selected; }
	bool IsWalkingOrFree() const { return Walking >= 0 || bRoaming; }

	/** Color picker (GameModeColors.cpp): P on what is in the crosshair, or Change color on a clicked element. */
	bool bColorOpen = false;
	int32 ColorRecord = -1;
	int32 ColorScope = 0;                 // 0 this one, 1 all like it in the apartment, 2 in the building, 3 on the site
	FLinearColor ColorHsv = FLinearColor(0.f, 0.f, 1.f, 1.f);   // hue (0-360), saturation, value
	int32 ColorTargets = 0;               // records the current scope covers
	FString ColorTitle;
	FString ColorScopeLabel(int32 Scope) const;
	bool ColorScopeAvailable(int32 Scope) const;
	void OpenColorFor(int32 Record);
	void CloseColor();
	void SetColorScope(int32 Scope);
	/** Paints the scope with this color (linear); Hsv keeps the wheel where the user put it. */
	void ApplyColor(const FLinearColor& Linear, const FLinearColor& Hsv);
	void ResetColor();                    // back to the plans' color, for the whole scope
	int32 NumUserColors() const { return Engine.UserColors.Num(); }
	FString UserColorsPath() const;
	bool SaveUserColors() const;
	int32 LoadUserColors();

	/** Quantities (GameModeTakeoff.cpp): L, or the Quantities button. */
	struct FTakeoffRow { FString Category; FString Label; int32 Count = 0; double Amount = 0.0; FString Unit; };
	bool bTakeoffOpen = false;
	int32 TakeoffScope = 1;               // 0 apartment, 1 building, 2 site
	bool bTakeoffBuiltOnly = false;       // only what is in place on the current date
	TArray<FTakeoffRow> TakeoffRows;
	FString TakeoffTitle;
	int32 TakeoffSerial = 0;              // bumped when the rows change
	FString TakeoffUnit;                  // the apartment and building the scope uses
	FString TakeoffBuilding;
	void ToggleTakeoff();
	void SetTakeoffScope(int32 Scope);
	void SetTakeoffBuiltOnly(bool bOn);
	void ComputeTakeoff();
	/** Writes the rows to Saved/Takeoffs/<name>.csv; returns the path, or empty. */
	FString ExportTakeoff();

	/** Security cameras (GameModeCameras.cpp): Z looks through the next one, Shift+Z goes back. */
	int32 NumCameras() const { return Cams.Num(); }
	int32 CamViewing = -1;
	bool bCamCoverage = false;
	FString CamLabel;
	void ViewCamera(int32 Index);         // -1: back to your own view
	void NextCamera();
	void SetCamCoverage(bool bOn);
	/** Assumed camera (no submittal): a 4 MP bullet with a 2.8 mm lens. */
	static constexpr double CamHFov = 102.0;      // degrees, horizontal
	static constexpr double CamAspect = 16.0 / 9.0;
	static constexpr double CamTilt = 15.0;       // degrees below level
	static constexpr double CamIrRange = 30.0;    // meters of night vision
	static constexpr double CamRange = 40.0;      // meters the coverage cone is drawn to

	/** Bug notes (GameModeBugStatus.cpp): after Shift+I a box asks what is wrong. The note goes into the
	 * shot's .json, and Scripts/bugwatch.bat hands it to Claude Code, which writes shot_<stamp>.status.json
	 * as it works. The corner list shows this session's notes; F5 reloads the scene to see a fix. */
	bool bNoteOpen = false;
	FString NoteBase;                     // bug_reports/shot_<stamp>, without .json
	TSharedPtr<FJsonObject> NoteInfo;     // what that .json holds, to write it again with the note
	int32 NoteSerial = 0;                 // bumped each time the box opens (the box clears and takes the keys)
	void SubmitBugNote(const FString& Note);   // empty: same as Cancel
	void CancelBugNote();                 // the shot stays saved, without a note, and Claude leaves it alone
	struct FBugRow { FString Base; FString Note; FString State; FString Summary; };
	TArray<FBugRow> BugRows;              // newest first
	int32 BugSerial = 0;                  // bumped when the rows change
	void ClearBugRows() { BugRows.Reset(); ++BugSerial; }
	static FString BugStateLabel(const FString& State);
	/** Reads each row's status file again (every 2 s while there are rows). */
	void PollBugStatus();
	/** F5: loads the job data again by reopening the level, with the same date, view and level filter. */
	void ReloadScene();
	/** The command line for the reload: Original without its view and test arguments, then Repro. */
	static FString ReloadCommandLine(const FString& Original, const FString& Repro);

	/** Golf carts (GameModeCarts.cpp): one in each cart stall (under each type M light), shown once the stall
	 * is built. E beside one while walking drives it; E or Esc gets out beside it. */
	int32 NumCarts() const { return Carts.Num(); }
	int32 Driving = -1;                   // the cart being driven
	int32 CartNear = -1;                  // the cart close enough to get in
	void EnterCart(int32 Index);
	void ExitCart();
	AHabershamCartPawn* Cart(int32 Index) const;
	/** Zombie mode is on and you are at the wheel (GameModeCartHits.cpp). */
	bool DrivingForZombies() const;

	/** Plans on the clipboard (GameModePlans.cpp): Tab shows the plan sheets of what was inspected. */
	struct FPlanSheet { FString Number; FString Printed; FString Set; FString Title; FString File; };   // Set: building, ANC or SITE
	TArray<FPlanSheet> PlanSheets;        // empty without the PlanSheets folder
	bool bPlansOpen = false;
	TArray<int32> PlanList;               // the sheets on the clipboard
	int32 PlanAt = 0;                     // the one on top
	FString PlanSubject;                  // what they are of
	FString PlanNote;
	int32 PlanSerial = 0;                 // bumped when another sheet comes on top
	int32 PlanOpenSerial = 0;             // bumped each time the clipboard comes up
	void OpenPlans();
	void ClosePlans();
	void StepPlan(int32 By);
	void ShowPlan(int32 Index);
	const FPlanSheet* PlanShown() const;
	FString PlanCaption() const;
	UTexture2D* PlanTexture() const;      // null while it is being read
	bool PlanFailed() const;
	FVector PlanView = FVector(1, 0, 0);  // the clipboard tells how it shows the sheet: zoom, and where its corner is
	bool HasInspected() const { return Engine.Selected >= 0 || bGroundPicked; }
	/** Notes on the plan sheets (GameModePlanNotes.cpp): typed on a sheet, listed with N, kept in Documents. */
	struct FPlanNote { FString Id; FString Sheet; FString Set; FString Title; FString Text; FString Subject; FString Written; FString Changed; FVector2D At = FVector2D(0.5, 0.5); };   // At: part of the sheet's width and height
	TArray<FPlanNote> PlanNotes;          // in the order of the plan set
	int32 PlanNotesSerial = 0;            // bumped when they change
	bool bNoteListOpen = false;           // the list of all of them; bPlansOpen is on too
	bool bPlanPlacing = false;            // the next click on the sheet starts a note
	bool bPlanNoteOpen = false;           // one is being typed
	FString PlanNoteId;                   // which; empty for a new one
	FVector2D PlanNoteAt = FVector2D::ZeroVector;
	FString PlanDraft;                    // what is in the box
	int32 PlanDraftSerial = 0;            // bumped each time the box opens
	bool bPlanGoTo = false;               // the sheet shown is to have PlanGoTo in the middle
	FVector2D PlanGoTo = FVector2D::ZeroVector;
	void BeginPlanNote(const FVector2D& At);
	void EditPlanNote(const FString& Id);
	bool CommitPlanNote();
	void CancelPlanNote();
	void DeletePlanNote();
	void OpenNoteList();
	void CloseNoteList();
	void GoToPlanNote(const FString& Id);
	TArray<int32> NotesOnSheet() const;   // of the sheet on top
	int32 SheetOfNote(const FPlanNote& Note) const;   // -1 when this version does not have it
	FString PlanNotePlace(const FPlanNote& Note) const;
	/** The sheets for an element, or for the ground at a point (Record -1), most useful first. */
	TArray<int32> PlansFor(int32 Record, const FVector& At, FString* OutNote = nullptr) const;

	/** Zombie mode (GameModeZombies.cpp): the bodycam view and a zombie that hunts you. Off at every start, not remembered. */
	bool bZombies = false;
	void SetZombieMode(bool bOn);
	bool OnFootForZombies() const;        // the mode is on and you are walking, not flying, driving or at a camera
	float PlayerHealth = 100.0f;
	float ZombieHurt = 0.0f;              // 1 when just struck, fading
	float ZombieFade = 0.0f;              // black screen after it got you
	int32 ZombieKills = 0;
	/** The game itself (GameModeRounds.cpp): rounds of zombies with a break between them, until they get you. */
	enum class ERound : uint8 { None, Break, Fight, Over };
	struct FRounds
	{
		ERound Phase = ERound::None;
		int32 Number = 0;                 // the round under way, or the next one in a break
		int32 ToCome = 0;                 // of this round, not here yet
		double Left = 0.0;                // of the break, seconds
		double Shown = 0.0;               // since the round began
		double Seconds = 0.0;             // you have lasted
		int32 Lasted = 0;                 // the round it ended in
		bool bBest = false;
	};
	FRounds Game;
	struct FBest { int32 Number = 0, Kills = 0; double Seconds = 0.0; };
	FBest BestGame;                           // kept between runs
	bool InRounds() const { return Game.Phase != ERound::None; }
	/** It is always night in zombie mode, with the power out. In a game the date stays put too. */
	bool IsNight() const { return bZombies; }
	bool IsTimeHeld() const { return Game.Phase != ERound::None; }
	void StartRounds();                   // the Start button, or Enter on foot in zombie mode; again after a game is over
	void StopRounds();                    // back to walking about in the night
	// How hard a round is (GameModeRounds.cpp).
	static int32 ZombiesIn(int32 Number);     // in all: 10 in the first, 100 from the 30th
	static float HealthIn(int32 Number);      // of each
	static double SpawnEvery(int32 Number);   // seconds from one to the next
	static float RunShare(int32 Number);      // how many of them run, 0 to 1
	static float CrawlShare(int32 Number);
	static float DropShare(int32 Number);     // how many leave something behind
	/** Zombie mode on foot: you see 50 ft round you, 100 ft with the flashlight and nothing at all past that. */
	bool IsDark() const;
	int32 ZombiesLeft() const;
	int32 MaxAlive = 24;                  // the others wait until some of these are down
	float HitShown = 0.0f;                // 1 when a shot or a blow just hit, fading
	bool bHitHead = false;
	FString WeaponText() const;           // what is in your hand, and its ammo
	FString AmmoText() const;
	FString ChargeText() const;
	bool IsScoped() const;
	double CrossGap() const;
	bool IsAiming() const;
	float ScopeShade() const;

	/** Moving things (GameModeMove.cpp): G, outside zombie mode. */
	bool IsMoving() const { return Mv.bOn; }
	void SetMoving(bool bOn);
	int32 NumMoved() const { return Mv.Moved.Num() + Mv.Rerun.Num(); }

	/** Mirrors (GameModeMirrors.cpp): the one in front of you reflects for real. */
	int32 MirrorActive = -1;
	bool bMirrors = true;                 // -nomirrors turns them off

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

	// moving things (GameModeMove.cpp, GameModeMoveWalls.cpp)
	FHabershamMoves Mv;
	UPROPERTY()
	TObjectPtr<class ULineBatchComponent> MoveLines;
	static const TCHAR* MoveHelp;
	void BuildMoves();
	bool MoveKeys(AHabershamPlayerController* PC);
	void TickMoves(float DeltaSeconds);
	void PickUp(const FHabershamMoves::FPick& Pick);
	void PutDown(const FString& What = FString());
	void CancelMove();
	void FollowAim();
	void ShowMove(bool bForce = false);
	void NudgeMove(const FVector& By);
	void AddBend(const FHabershamMoves::FPick& Pick);
	void UndoMove(bool bRedo);
	void ResetMove(const FHabershamMoves::FPick& Pick);
	void ResetAllMoves(bool bRemember = true);
	void Remember(const FHabershamMoves::FState& Before, const FString& What);
	void SetLayout(const FHabershamMoves::FState& To);
	void AfterMove();
	void PatchWalls(bool bHeld = false);
	void DrawMove();
	FString MoveLine() const;
	FString LayoutPath() const;
	bool SaveLayout();
	void LoadLayout();
	FHabershamPlace ThingAt(int32 I) const;
	FHabershamPlace ThingHome(int32 I) const;
	void PlaceThing(int32 I, const FHabershamPlace& To);
	bool CanMove(int32 I) const;
	bool IsWallFace(int32 I) const;
	bool OthersOn(const TSet<int32>& Runs, const FHabershamMoves::FPick& Pick);
	FHabershamMoves::FPick PickFor(const FHabershamHit& Hit, bool bWhole);
	void WallOf(int32 Framing, FHabershamMoves::FPick& Out) const;
	int32 FramingBehind(int32 Piece, const FVector& At) const;
	void CarryWith(FHabershamMoves::FPick& Pick);
	void FindJoints();
	/** How many separate pieces the pipes, wires and ducts of these records make: more than before means a run came apart. */
	int32 RunIslands(const TArray<int32>& Runs);
	void PoseMoves(const TSharedPtr<FJsonObject>& Shot);
	void TestMoves();
	void TestPatches();
	TArray<FHabershamPlace> TestPlaces;

	// doors (GameModeDoors.cpp)
	struct FDoor
	{
		int32 Record = -1;
		bool bGarage = false;
		bool bDrawnClosed = false;  // swings open about Hinge by SwingDeg from where it is drawn
		double SwingDeg = 0.0;
		FVector Hinge = FVector::ZeroVector;
		FVector OpenAt = FVector::ZeroVector;
		FVector ClosedAt = FVector::ZeroVector;
		FVector Inward = FVector::ZeroVector;
		double OpenRot = 0.0;
		double ClosedRot = 0.0;
		double Open = 1.0;          // now, 0 closed to 1 open
		double Target = 1.0;
		FBox Opening = FBox(ForceInit);
		int32 Frame = -1;           // of a patio door: the record with the frame and the fixed leaf
	};
	TArray<FDoor> Doors, DoorHome;      // DoorHome: where the plans have them (moving things)
	int32 DoorsFixed = 0;
	int32 DoorAimed = -1;
	bool bDoorCollisionDirty = true;
	UPROPERTY()
	TObjectPtr<class UInstancedStaticMeshComponent> DoorCollision;
	void BuildDoors();
	/** Patio doors: their fixed leaf and jambs stop everyone, whether the other leaf is open or not. */
	UPROPERTY()
	TObjectPtr<class UInstancedStaticMeshComponent> FixedGlass;
	TArray<int32> GlassRecords;           // of FixedGlass: the door each box belongs to
	void BuildFixedGlass();
	void DropFixedGlass();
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
	TArray<FFixture> Fixtures, LampHome;
	TArray<FVector> PlanFc;            // ES1.2: x, z (data frame), footcandles
	int32 FansNoLight = 0;
	int32 MaxRoomLights = 20;          // lamps lit at once (-maxlights=); 40 and 8 shadows took 22 ms more at 4K
	int32 MaxShadowLights = 2;         // strongest lamps that cast shadows (-shadowlights=)
	int32 MaxShadowLightsNight = 8;    // outside at night: with 2 the breezeway lights shine through walls onto the lawn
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

	// footsteps (GameModeSteps.cpp)
	UPROPERTY()
	TArray<TObjectPtr<class USoundBase>> StepSounds;   // keeps them loaded; empty without the sound pack
	TMap<FString, TArray<USoundBase*>> StepTakes;      // by surface
	TArray<int32> StepFloors;                          // the records a walker can stand on
	USoundBase* LastStep = nullptr;
	int32 StepCount = 0;
	FString StepSurface;
	FString StepCategory;
	void BuildSteps();
	void FootStep(bool bRunning);
	/** What the floor at the feet sounds like; the ground when nothing is built there. */
	FString SurfaceUnder(const FVector& Feet, FString* OutCategory = nullptr) const;

	// workers' radios (GameModeRadios.cpp)
	struct FRadio
	{
		FString Building, Level, Floor;
		TArray<int32> Units;                // the floor's apartments
		FVector2D Work[2];                  // the floor's first task to its last: actual, baseline
		int32 Station = 0;                  // the building's
		int32 Unit = -1;                    // where it is now, or -1
		FVector At = FVector::ZeroVector;
		float Heard = 0.0f, HeardHz = 16000.0f;   // volume and treble at the ear, last measured
		float Gain = 0.0f, Hz = 16000.0f;         // the same, eased
		int32 Song = -1;                    // the one playing, or -1
		double Wait = 0.0;
	};
	UPROPERTY()
	TArray<TObjectPtr<class USoundWave>> Songs;        // empty without the song files
	UPROPERTY()
	TArray<TObjectPtr<class UAudioComponent>> RadioVoices;
	TArray<FRadio> Radios;
	TArray<FString> RadioStations;
	TMap<FString, TArray<int32>> RadioSlabs;                  // building outline
	TMap<FString, double> RadioTops;                          // highest ceiling
	TMap<FString, TArray<TPair<int32, float>>> RadioWalls;    // what muffles, and how much
	TMap<int32, FVector> RadioSpots;
	double RadioClock = 0.0;
	double RadioRealTime = 0.0;
	double RadioLength = 0.0;               // all songs, seconds
	void BuildRadios();
	void TickRadios(float DeltaSeconds);
	void TickRadioVoice(int32 I);
	int32 RadioUnit(const FRadio& R) const;
	FVector RadioSpot(int32 Unit);
	float HearRadio(const FRadio& R, const FVector& At, const FVector& Ear, float& OutHz) const;
	int32 SongAt(int32 Station, double Clock, double& OutFrom) const;

	// walk mode (GameModeWalk.cpp)
	void BuildCollision();
	void MakeFills();
	void ApplyLighting();

	// bug shots (GameModeBugShot.cpp)
	TSharedPtr<FJsonObject> BugShotInfo();
	TSharedPtr<FJsonObject> RecInfo(int32 I, const FVector& Eye) const;
	void CameraView(FVector& Eye, FVector& Look, double& VFov) const;

	// colors (GameModeColors.cpp)
	TMap<FString, int32> RecordById;
	TArray<int32> ColorTargetList;
	double TakeoffT = -1.0;
	double TakeoffWait = 0.0;
	bool bColorsUnsaved = false;
	double ColorSaveLeft = 0.0;
	void BuildRecordIndex();
	void FindColorTargets();
	void TickColors(float DeltaSeconds);

	// cameras (GameModeCameras.cpp)
	struct FCam { int32 Record = -1; FVector At = FVector::ZeroVector; FVector Aim = FVector::ZeroVector; FString Building; };
	TArray<FCam> Cams, CamHome;
	UPROPERTY()
	TObjectPtr<class ACameraActor> CamActor;
	UPROPERTY()
	TObjectPtr<class UProceduralMeshComponent> CamMesh;
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> CamMat;
	bool bCamMeshDirty = true;
	double CamMeshT = -1.0;
	void BuildCameras();
	void TickCameras(float DeltaSeconds);
	void TickBugStatus(float DeltaSeconds);
	void BuildCarts();
	void TickCarts(float DeltaSeconds);
	void SettleCarts();
	// running zombies over (GameModeCartHits.cpp; its numbers are at the top)
	void TickCartHits(float DeltaSeconds);
	bool HitWithCart(AHabershamCartPawn* C, AHabershamZombie* Z, const FVector& Dir, double Now);
	FVector CartExit(const AHabershamCartPawn* C, const FVector& Usual);
	AHabershamZombie* PutBeforeCart(AHabershamCartPawn* C, double Ahead, double Right, int32 Model, bool bHunts);
	void TestCartHits();
	void TestCartShots();
	bool bCartHits = false;               // it was driven in zombie mode in the last frame, from CartWas
	FTransform CartWas;
	TMap<TWeakObjectPtr<AHabershamZombie>, double> CartNudged;      // when each was last shoved
	UPROPERTY()
	TObjectPtr<class USpotLightComponent> CartLamp;      // the cart's headlight: the power is out
	double CartsT = TNumericLimits<double>::Lowest();   // the date the carts were last set on the ground
	UPROPERTY()
	TArray<TObjectPtr<AHabershamCartPawn>> Carts;
	TArray<int32> CartLight;              // the type M light record over each cart's stall
	double BugPollLeft = 0.0;
	void BuildCoverage();
	double RayHitDistance(const FVector& From, const FVector& Dir, double MaxDist) const;

	// mirrors (GameModeMirrors.cpp)
	TArray<int32> MirrorRecords;
	UPROPERTY()
	TObjectPtr<class APlanarReflection> Reflection;
	void BuildMirrors();
	void TickMirrors(float DeltaSeconds);
	void SetReflection(int32 Record);

	// plans (GameModePlans.cpp)
	struct FPlanRule { TArray<FString> Sheets; FString Note; };
	FString PlanDir;
	TMap<FString, int32> PlanLookup;      // "A5.4|8"
	TMap<FString, FPlanRule> PlanRules;   // by category; _ground
	TMap<FString, double> PlanBuildingX;
	TSet<FString> PlanTypeA;              // "8|812"
	TSet<int32> PlanBroken;
	TMap<int32, TFuture<TSharedPtr<FPlanPicture>>> PlanPictures;   // being read
	UPROPERTY()
	TMap<int32, TObjectPtr<UTexture2D>> PlanTextures;
	bool bPlansRecapture = false;
	bool bGroundPicked = false;           // the last thing inspected was the ground, at GroundPick
	FVector GroundPick = FVector::ZeroVector;
	void BuildPlans();
	FString PlanNotesPath() const;
	bool LoadPlanNotes();
	bool SavePlanNotes() const;
	void SortPlanNotes();
	bool ChangePlanNotes(TFunctionRef<void()> Change);
	void LoadPlans();
	void TickPlans();
	void HoldPawns();
	void PlanKeys(AHabershamPlayerController* PC);
	void OpenPlansArg();
	FString PlansLine() const;            // for the info panel

	// zombie mode (GameModeZombies.cpp)
	UPROPERTY()
	TObjectPtr<UHabershamBodycam> Bodycam;
	UPROPERTY()
	TObjectPtr<AHabershamZombie> Zombie;
	FZombiePaths ZombiePaths;
	void ResetZombieWays();
	bool bZombiePlacing = false;          // looking for a place to put it
	bool bZombieLooking = false;
	double ZombieWait = 0.0;
	FVector ZombieSpot = FVector::ZeroVector;
	double SinceBlow = 0.0;
	double DeadFor = -1.0;
	int32 ZombieBlows = 0;
	int32 ZombieDeaths = 0;
	FString ZombieModel(int32 Turn) const;     // the first, then the others in turn
	int32 ZombieTurn = 0;
	TSharedPtr<struct FStreamableHandle> NextZombie;   // loads while you deal with this one
	void TickZombies(float DeltaSeconds);
	void PlaceZombie(float DeltaSeconds);
	void ZombieBlow();
	FString ZombieLine() const;
	int32 ClosedDoorBetween(const FVector& A, const FVector& B) const;
	void PoseZombie(const TSharedPtr<FJsonObject>& Shot);
	void TestBodycam();
	void TestZombies();
	void TestShapes();

	// through the windows (GameModeWindows.cpp)
	void FindWindows();                   // for the ways: every window there is or will be
	int32 InWindow(int32 Record, const FVector& Feet) const;
	void SmashWindow(int32 Record, const FVector& From);
	int32 WindowsUsed = 0, PanesBroken = 0;
	bool PoseClimb(const TSharedPtr<FJsonObject>& Shot);
	void GiveSides(const TArray<AHabershamZombie*>& Alive);
	void TestWindows();

	// the rounds (GameModeRounds.cpp)
	UPROPERTY()
	TArray<TObjectPtr<AHabershamZombie>> Crowd;
	UPROPERTY()
	TMap<FName, TObjectPtr<class USoundBase>> GameSounds;
	UPROPERTY()
	TObjectPtr<class UAudioComponent> NightSound;
	UPROPERTY()
	TObjectPtr<class USoundConcurrency> ZombieTalk;
	void TestVoices();
	FZombiePaths::FField CrowdField;
	UPROPERTY()
	TObjectPtr<class UPointLightComponent> NightEyes;    // what you can make out in the dark without a flashlight
	static constexpr float EyesReach = 1524.0f;     // 50 ft
	float EyesK = 14.0f, InsideK = 1.0f;
	TArray<int32> WaysToCome;             // ways to move for the next ones, shuffled so that neighbors differ
	int32 LastWay = -1;
	bool bWindowNext = false, bWindowDealt = false;      // of every two one likes windows
	double LastSide[2] = { 0.0, 180.0 };  // which way from you the last two came from
	void GiveWay(AHabershamZombie* Z);
	TArray<int32> SpawnSpots;             // of the last wide field, far enough off
	bool bFieldWide = false, bFieldAsked = false, bRestock = false, bMoonOut = false;
	double FieldWait = 0.0, SpawnWait = 0.0, SpotWait = 0.0, HeartWait = 0.0;
	int32 PreySpot = -1;
	TSharedPtr<struct FStreamableHandle> CrowdModels;
	struct FBefore { double T = 0.0, Hour = 10.0; bool bSunClock = false, bEvening = false, bPlaying = false, bLights = true, bLeft = true, bRight = true, bKept = false; };
	FBefore BeforeGame;
	void KeepBefore();
	void PutBack();
	void MakeNight();
	void ClearCrowd();
	void TickRounds(float DeltaSeconds, bool bGoes);
	void TickField(float DeltaSeconds);
	bool SendOne();
	void Restock();
	void RoundsOver();
	void SayGame(const TCHAR* Sound, float Volume = 1.0f);
	void PoseRounds(const TSharedPtr<FJsonObject>& Shot);
	void TestRounds();
	void TestCrowd();
	TArray<AHabershamZombie*> AllZombies() const;
	AHabershamZombie* FirstHit(const TArray<AHabershamZombie*>& All, const FVector& From, const FVector& Dir, double Far, double Fat, FVector& OutAt, int32& OutLimb) const;
	bool LayDown(AHabershamZombie* Z);
	void StandForZombies();
	void Heal(float DeltaSeconds);
	void TellZombies(const TArray<AHabershamZombie*>& Who);
	AHabershamZombie* MakeZombie(const FVector& At, const FString& Model);

	// its weapons (GameModeWeapons.cpp)
	// breaking the buildings (GameModeBreach.cpp)
	struct FCharge { FVector At = FVector::ZeroVector, Normal = FVector::UpVector; double Left = 0.0, Beep = 0.0, Lit = 0.0; TArray<int32> Parts; TWeakObjectPtr<class UPointLightComponent> Light; };
	TArray<FCharge> Laid;
	int32 Charges = 3;
	double BreachMs = 0.0, BrokenT = 0.0;
	float BlastLeft = 0.0f;
	UPROPERTY()
	TObjectPtr<class AHabershamRubble> Rubble;
	UPROPERTY()
	TObjectPtr<class UInstancedStaticMeshComponent> ChargeMesh;
	UPROPERTY()
	TObjectPtr<class UPointLightComponent> BlastLight;
	bool Breach(const struct FHabershamHole& Hole, double Speed, int32 Dust);
	bool Chop(const FVector& At, const FVector& Normal);
	bool BlowIn(const FVector& From, const TArray<FHitResult>& Walls);
	void LayCharge();
	void TickCharges(float DeltaSeconds);
	void Explode(const FVector& At, const FVector& Normal);
	void Flash(const FVector& At, const FVector& Normal);
	void MoreCharges(int32 Count);
	void MendBuildings();
	void PoseHoles(const TSharedPtr<FJsonObject>& Shot);
	void PoseBoom(const TSharedPtr<FJsonObject>& Shot);
	void TestBreach();

	// falling through floors (GameModeFloors.cpp)
	struct FFloorWound { FVector At = FVector::ZeroVector, Seed = FVector::ZeroVector; double Radius = 0.0; int32 Blows = 0; };      // At: on top of the floor
	TArray<FFloorWound> FloorWounds;
	void StepClear(const TArray<FFloorWound>* Were = nullptr);
	double LastFall = 0.0;                // meters
	static float FallHurts(double Meters);
	bool HitFloor(const FVector& At, int32 Strength);
	bool AimsAtFloor(const FVector& From, const FVector& Dir, double Reach, const FHitResult* Hit, FVector& OutAt);
	bool ShotAtFloor(const FVector& From, const TArray<FHitResult>& Walls);
	bool ThroughFloor(FHabershamHole& Hole, double& OutTop);
	void FloorOpened(const FHabershamHole& Hole, double Top);
	void CameDown(double Speed);
	bool StandOnMended(const FVector& Feet, FVector& Out) const;
	void PoseFloors(const TSharedPtr<FJsonObject>& Shot);
	void PoseFall(const TSharedPtr<FJsonObject>& Shot);
	void TestFloors();

	// boarding up (GameModeBoards.cpp). All in Unreal's centimeters
	/** A doorway, a window or a hole in a wall: Mid is on its lower edge, Out one of its two sides. */
	struct FOpening { FVector Mid = FVector::ZeroVector, Out = FVector::ForwardVector; double Half = 0.0, High = 0.0; int32 Door = -1; bool bHole = false; FVector Side() const { return FVector(-Out.Y, Out.X, 0.0); } };
	struct FPlank { int32 Slot = 0; FTransform At; float Holds = 1.0f, Shake = 0.0f, Yaw = 0.0f, Shade = 1.0f; int32 Drawn = -1; };
	/** Planks over one, on the side Hole.Out points to; Hole.Mid is on their back. */
	struct FBoards { int32 Id = 0; FOpening Hole; int32 Slots = 6; TArray<FPlank> Planks; };
	static constexpr int32 MaxPlanks = 20;
	static constexpr int32 PlanksAtFirst = 6;
	static constexpr int32 LumberPack = 4;
	int32 Planks = PlanksAtFirst;
	TArray<FBoards> Boards;
	int32 NextBoards = 0, WoodSplit = 0;
	double BoardsT = 0.0;
	TArray<FHabershamHole> WallHoles;
	TArray<int32> Windows;                 // records
	int32 BoardsAimed = -1;                // index of Boards
	FOpening OpeningAimed;                 // or an opening without any
	bool bOpeningAimed = false;
	double NailAt = 0.0, PullAt = 0.0, FHeld = 0.0;
	int32 NailTo = -1;                     // Id of what is being nailed
	FPlank InHand;
	bool bFBoards = false, bBoardsPosed = false;
	void HoldPlank(const FBoards& B);
	UPROPERTY()
	TObjectPtr<class UInstancedStaticMeshComponent> PlankMesh;
	UPROPERTY()
	TObjectPtr<class UInstancedStaticMeshComponent> NailMesh;
	UPROPERTY()
	TObjectPtr<class UInstancedStaticMeshComponent> BoardsBlock;      // what stops a body, and only a body
	static float BoardBlow(int32 Round) { return FMath::Min(3.0f, 1.0f + 0.1f * (float)FMath::Max(0, Round - 1)) / 3.0f; }      // of a plank; three blows at first
	bool FindOpening(const FVector& Eye, const FVector& Dir, FOpening& Out);
	bool AimsAt(const FOpening& O, const FVector& Eye, const FVector& Dir, double& OutFar) const;
	int32 BoardsOver(const FVector& A, const FVector& B) const;
	int32 AheadOf(const FVector& A, const FVector& B) const;
	int32 DoorOrBoards(const FVector& A, const FVector& B) const;
	bool IsBoardedUp(int32 Door) const;
	FBoards MakeBoards(const FOpening& O, const FVector& Eye);
	FPlank NewPlank(const FBoards& B) const;
	FTransform PlankAt(const FBoards& B, const FPlank& P) const;
	FString WhyNotBoard(const FBoards& B) const;
	void DropPlank(int32 Index, int32 Which, const FVector& Push, bool bLoud);
	void HitBoards(int32 Id, float Share);
	void SmashDoor(int32 Door);
	void LoosenBoards(const struct FHabershamHole& Hole);
	void ShotAtBoards(int32 Kind, const FVector& From, const TArray<FVector>& Dirs);
	bool BlowAtBoards(int32 Kind, const FVector& From, const FVector& Dir, double Reach);
	int32 PlankOn(const FBoards& B, const FVector& From, const FVector& Dir, double Reach, FVector& OutAt) const;
	void ClearBoards();
	void DrawBoards();
	void BoardsChanged();
	void SeedLumber();
	void TickBoards(float DeltaSeconds, bool bGoes);
	void PoseBoards(const TSharedPtr<FJsonObject>& Shot);
	void TestBoards();

	// moving the furniture (GameModeFurniture.cpp). All in Unreal's centimeters
	/** Something on a floor that can be pushed: furniture put into the finished apartments (JobData/data/furniture.json), or a loose appliance of the model (Record). */
	struct FMovable
	{
		int32 Id = 0;
		FString Model, Name;
		int32 Record = -1;
		FVector At = FVector::ZeroVector;      // the middle of its base
		double Yaw = 0.0, HomeYaw = 0.0;
		FVector Home = FVector::ZeroVector;
		FVector HomeCenter = FVector::ZeroVector;      // of the record, as it was
		double HomeRot = 0.0;
		FVector2D Half = FVector2D(50.0, 50.0);
		double High = 80.0, Kg = 50.0, Lift = 0.0, Falls = 0.0, FallTo = 0.0;
		float Holds = 1.0f, Shake = 0.0f;
		int32 Drawn = -1;
		int32 Block[2] = { -1, -1 };
		bool bLoose = false;                   // no longer (or never) part of the walk collision
		bool bGone = false, bFalling = false;
	};
	struct FMovableKind { FString Model, Name; FVector Size = FVector::OneVector; double Kg = 50.0; };
	struct FMovablePlace { int32 Kind = 0; FVector At = FVector::ZeroVector; double Rot = 0.0; FString Unit; };
	struct FTouching { const UPrimitiveComponent* What = nullptr; int32 Item = -1; double Far = 0.0; };
	static constexpr int32 FirstMovable = 150000;      // above the ids of the boards, below those of the panes (AHabershamZombie::FirstPane)
	TArray<FMovableKind> MovableKinds;
	TArray<FMovablePlace> MovablePlaces;
	TArray<FMovable> Movables;
	bool bFurnitureRead = false, bFurnitureMoved = false;
	int32 MovableHeld = -1, MovableAimed = -1;
	FVector HeldOff = FVector::ZeroVector;
	double TurnLeft = 0.0, BlocksWait = 0.0, Scraped = 0.0;
	UPROPERTY()
	TArray<TObjectPtr<class UInstancedStaticMeshComponent>> MovableMeshes;      // by kind
	UPROPERTY()
	TObjectPtr<class UInstancedStaticMeshComponent> MovableBlock;               // what is bumped into
	UPROPERTY()
	TObjectPtr<class UBoxComponent> HeldBlock;                                  // the same of the one you hold: you do not bump into it
	void ReadFurniture();
	void SeedFurniture();
	bool ClearOfMoved(FMovable& M, int32 FirstPiece) const;
	int32 PiecesInMoved() const;
	double FurnitureT = 0.0;
	/** The walk collision is only built again (a fire or a storm took something), it is not another day: what was moved stays where it is. */
	bool KeepsFurniture() const { return bZombies && Movables.Num() > 0 && FurnitureT == T; }
	void ClearFurniture();
	void DrawMovable(FMovable& M);
	void ParkMovable(FMovable& M);
	void FurnitureChanged();
	double OffMovable(const FMovable& M, const FVector& P) const;
	TArray<FTouching> TouchingAt(const FMovable& M, const FVector& At, double Yaw) const;
	bool RoomFor(const FMovable& M, const FVector& At, double Yaw, bool bYou) const;
	bool FloorFor(const FMovable& M, FVector& At, double Yaw) const;
	FVector SlideMovable(FMovable& M, const FVector& By, bool bYou);
	int32 AimMovable(const FVector& Eye, const FVector& Dir) const;
	int32 AimBuiltIn(const FVector& Eye, const FVector& Dir) const;
	int32 MovableHit(const FHitResult& H) const;
	int32 MovableOver(const FVector& Mid, double Yaw, const FVector2D& Half, double High) const;
	int32 MovableAhead(const FVector& A, const FVector& B, double& OutFar) const;
	int32 LeafMeets(int32 Door) const;
	void Loosen(int32 Index);
	void GrabMovable(int32 Index);
	void LetGoMovable();
	void PushMovable(float DeltaSeconds);
	void HitMovable(int32 Id, const FVector& Dir, float Share);
	void BreakMovable(int32 Index, const FVector& Dir);
	void BlowAtMovable(int32 Index, int32 Kind, const FVector& Dir);
	void FurnitureNear(const struct FHabershamHole& Hole, const FBox& Box);
	bool DropMovable(int32 Index);
	int32 MovableInWindow(const FZombiePaths::FHatch& H) const;
	void MoveThingsOff(const FMovable& M);
	void TickFurniture(float DeltaSeconds, bool bGoes);
	void PoseFurniture(const TSharedPtr<FJsonObject>& Shot);
	void TestFurniture();

	struct FPickup { int32 Kind = 0; bool bAmmo = false; bool bTaken = false; FVector At = FVector::ZeroVector; TArray<TWeakObjectPtr<class UStaticMeshComponent>, TInlineAllocator<2>> Meshes; TArray<int32, TInlineAllocator<3>> Boxes; bool IsHealth() const { return Kind == HealthKind; } bool IsLumber() const { return Kind == LumberKind; } };
	static constexpr int32 HealthKind = 100;
	static constexpr int32 LumberKind = 101;
	UPROPERTY()
	TObjectPtr<UHabershamWeapons> Arsenal;
	UPROPERTY()
	TObjectPtr<AHabershamHitMarks> HitMarks;
	UPROPERTY()
	TArray<TObjectPtr<AHabershamZombie>> Corpses;
	UPROPERTY()
	TObjectPtr<class UInstancedStaticMeshComponent> AmmoBoxes;
	UPROPERTY()
	TObjectPtr<class UPointLightComponent> Glint;
	TArray<FPickup> Pickups;
	int32 PickupAimed = -1;
	double PickupT = TNumericLimits<double>::Lowest();   // the date they were laid out for
	bool bNearSeeded = false;
	bool bFireHeld = false, bLookWas = false;
	double NoiseLeft = 0.0;               // a shot is still in the air
	int32 ShotsFired = 0;
	void SetupWeapons();
	void ClearWeapons();
	void ClearPickups();
	void HidePickup(FPickup& P);
	double DrawnZ(const FVector& W) const;
	void AddPickup(int32 Kind, bool bAmmo, const FVector& At);
	void DropSomething(const FVector& At);
	bool DropFrom(const FVector& At);
	void WalkOver();
	bool TakeUp(FPickup& P, bool bAsked);
	void SeedPickups();
	void DropNear(const TArray<TPair<int32, double>>& Spots, int32 Extra = 0);
	int32 FindPickup() const;
	bool TakePickup();
	void WeaponShot(int32 Kind, const FVector& From, const TArray<FVector>& Dirs);
	void WeaponBlow(int32 Kind);
	void ZombieHurtBy(AHabershamZombie* Z, const struct FZombieBlow& B);
	/** For the shot list: "die": each of a row of ten dies its own way, "after" seconds before the picture. */
	void PoseDeaths(const TSharedPtr<FJsonObject>& Shot);
	bool bHoldBody = false;               // a test looks at it
	double ShotAfter = -1.0;
	int32 ShotDied = -1;
	void KeepPiece(class AHabershamPiece* P);
	UPROPERTY()
	TArray<TObjectPtr<class AHabershamPiece>> Pieces;
	void TickBody();
	void TickWeapons(float DeltaSeconds);
	void PoseWeapon(const TSharedPtr<FJsonObject>& Shot);
	void TestWeapons();
	void TestGuns();

	void TestPlans();
	void TestPlanNotes();
	void TestMirrors();
	void TestColors();
	void TestTakeoff();
	void TestCameras();
	void TestBugNote();
	void TestBugStatus();
	void TestReload();
	void TestCarts();
	void TestCartRoom();
	void TestSteps();
	void TestRadios();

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
	void TestPatioDoors();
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
	TObjectPtr<class USkyAtmosphereComponent> Atmosphere;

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
	/** Fast picture: draws at 67 % of the window and upscales. R or the check box; remembered; -picture=fast|full. */
	void ReadPicture();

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
