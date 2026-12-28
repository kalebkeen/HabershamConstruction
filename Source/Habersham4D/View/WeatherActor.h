#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Async/Future.h"
#include "Data/ScheduleStore.h"
#include "Sim/Runoff.h"
#include "WeatherActor.generated.h"

class AHabershamElements;
class AHabershamGround;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UNiagaraComponent;
class UPointLightComponent;
class UProceduralMeshComponent;

/**
 * Rain, wind, a tornado and fire on the site as it stands on the date shown.
 * Rain runs off over the grades, ponds behind curbs and drains through the storm inlets of C-2 and
 * C-8. Wind and tornado damage follow the Enhanced Fujita scale's wind speeds for apartments,
 * hardwood trees and poles. Fire spreads between touching or nearby combustible elements; drywall
 * and sprinklers hold it back. Wind and fire are illustrations, not engineering models. Nothing is
 * changed for good: Reset puts the site back.
 * Positions are in the data frame (meters, y up).
 */
UCLASS()
class HABERSHAM4D_API AHabershamWeather : public AActor
{
	GENERATED_BODY()

public:
	AHabershamWeather();
	void Setup(AHabershamElements* InReg, AHabershamGround* InGround, const FScheduleStore* InStore, const TMap<FString, TArray<FBox>>& InFootprints);
	/** The date, or what is on show, changed. */
	void OnDate(double InT, FScheduleStore::EMode InMode);
	/** Eye in the data frame; ExposureBias and SkyK set how bright rain and smoke are drawn. */
	void Advance(float Dt, const FVector& InEye, float ExposureBias, float SkyK);

	// ---- controls
	double RainInHr = 0.0;
	double WindMph = 0.0;
	void SetRain(double InPerHr) { RainInHr = FMath::Clamp(InPerHr, 0.0, 12.0); }
	void SetWind(double Mph) { WindMph = FMath::Clamp(Mph, 0.0, 200.0); }
	void StartTornado(int32 Ef, const FVector& Through);
	bool StartFire(int32 Record);
	void PutOut();
	void Reset();
	/** A tree or pole was moved by hand: it sways, and is stood up again, where it is now. */
	void Replanted(int32 Record);
	// Jump ahead (shot lists and tests); minutes of storm, seconds of tornado, minutes of fire.
	void SkipRain(double Minutes);
	void SkipWind();
	void SkipTornado(double Seconds);
	void SkipFire(double Minutes);

	// ---- for the panels
	FString RainLine;
	FString DrainLine;
	FString WindLine;
	FString TornadoLine;
	FString FireLine;
	bool bDepthMap = false;         // color the water by depth
	void SetDepthMap(bool bOn) { bDepthMap = bOn; DrawWater(); }
	bool bSetBack = false;          // the panels: something to reset
	float Gloom() const { return GloomNow; }
	bool bTornado = false;
	int32 TornadoEf = 2;
	bool bNeedApply = false;        // Reset asks the game mode to apply the date again
	int32 DamageSerial = 0;

	// ---- for tests
	const FRunoff& Water() const { return Shown; }
	double DepthAt(double X, double Z) const { return Shown.DepthAt(X, Z); }
	double ThresholdOf(int32 I) const { return Limit[I]; }
	int32 Burning() const { return BurningNow.Num(); }
	int32 Burnt = 0;
	int32 HeadsOpen = 0;
	int32 WindLost = 0;
	int32 TreesDown = 0;
	double GustAt(const FVector& P) const;   // mph
	static double EfSpeed(int32 Ef);
	double MaxDriveDepth = 0.0;     // meters, deepest water on paving
	double MaxPondDepth = 0.0;
	double DriveWetShare = 0.0;     // share of paving under an inch or more
	FVector MaxDriveAt = FVector::ZeroVector;

private:
	// rain
	void RebuildTerrain();
	void TickRain(float Dt);
	void FinishRunoff(bool bWait);
	void ReadWater();
	void DrawWater();
	double CoverAt(double X, double Z) const;
	// wind
	void SetLimits();
	void TickWind(float Dt);
	void WindDamage();
	void Topple(int32 Group);
	void SwayTrees(float Dt);
	void Throw(int32 I, const FVector& Wind);
	void TickBits(float Dt);
	FVector WindVector(const FVector& P) const;   // m/s
	// fire
	void BuildFireGrid();
	void Ignite(int32 I);
	void StepFire(double Dt);
	void TickFire(float Dt);
	void UpdateFlames();
	// drawing
	void BeginPuffs();
	void Puff(const FVector& At, const FVector& Size, const FLinearColor& C, float Alpha);
	void EndPuffs();
	UInstancedStaticMeshComponent* MakeInstances(const TCHAR* Mesh, UMaterialInterface* Mat, int32 Floats);

	UPROPERTY() TObjectPtr<AHabershamElements> Reg;
	UPROPERTY() TObjectPtr<AHabershamGround> Ground;
	const FScheduleStore* Store = nullptr;
	TMap<FString, TArray<FBox>> Footprints;
	TMap<FString, TArray<int32>> ByCat;
	TArray<FName> Cat;
	double T = 0.0;
	FScheduleStore::EMode Mode = FScheduleStore::EMode::Actual;
	FVector Eye = FVector::ZeroVector;
	float Bright = 1.0f;
	float GloomNow = 0.0f;
	double Clock = 0.0;
	FRandomStream Rng = FRandomStream(17);

	// rain: Flow is worked on in the background, Shown is the last finished step
	FRunoff Flow;
	FRunoff Shown;
	TFuture<void> Job;
	double Owed = 0.0;              // storm seconds not yet worked
	double SinceRain = 1e9;         // storm seconds since it last rained
	bool bTerrainDirty = true;
	bool bInlets = false;
	float WetNow = 0.0f;
	TArray<float> Offset;           // how far the drawn surface stands over the grade
	/** An opening as the sheets give it: lip (ft), width and height (m), and the side it faces. */
	struct FSlotData { double SillFt; double Width; double Height; FString On; };
	struct FInletData { FString Name; double X = 0.0; double Z = 0.0; FString To; double CapM3s = 0.0; TArray<FSlotData> Slots; };
	TArray<FInletData> InletData;
	TArray<FVector2D> OutfallData;
	TArray<FVector> CurbOpenings;   // x, width, z
	TArray<TTuple<FVector2D, FVector2D, double>> Flumes;   // from, to, width
	TArray<FString> OutfallNames;
	FInletData PondOutlet;
	TArray<int32> InletUids;
	TArray<float> Cover;            // top of whatever keeps rain off, 1 m cells
	FVector2D CoverAt0 = FVector2D::ZeroVector;
	int32 CoverNx = 0;
	int32 CoverNz = 0;
	bool bWaterDrawn = false;

	// wind
	TArray<float> Limit;            // mph at which each record goes, or huge
	TArray<int32> Windy;
	struct FTreeGroup { TArray<int32> Records; TArray<FVector> Rest; TArray<double> Rot; FVector Base; double Height = 0.0; float LimitMph = 1e9f; double Lean = 0.0; double LeanTo = 0.0; FVector Dir = FVector(1, 0, 0); bool bPole = false; bool bDown = false; };
	TArray<FTreeGroup> Trees;
	double WindNow = 0.0;
	double DamageLeft = 0.0;
	bool bSwayed = false;
	struct FBit { FVector P; FVector V; FVector Size; FLinearColor C; FVector Axis; double Angle = 0.0; double Spin = 0.0; bool bRest = false; };
	TArray<FBit> Bits;
	int32 NextBit = 0;
	bool bBitsDirty = false;

	// tornado
	FVector TornadoFrom = FVector::ZeroVector;
	FVector TornadoDir = FVector(1, 0, 0);
	FVector TornadoAt = FVector::ZeroVector;
	double TornadoRun = 0.0;
	double TornadoTime = 0.0;
	double TornadoMph = 0.0;

	// fire
	enum : uint8 { Cold = 0, Alight = 1, Gone = 2, Quenched = 3 };
	struct FSpread { int32 To; int32 Barrier; float Rate; };
	struct FBurn { int32 I; double Left; double Full; double Quench = 0.0; TArray<FSpread> To; };
	TArray<uint8> FireState;
	TArray<float> Heat;
	TMap<FIntVector, TArray<int32>> FireGrid;
	TArray<FBurn> BurningNow;
	struct FHead { int32 I; double Heat = 0.0; bool bOpen = false; };
	TArray<FHead> Heads;
	double FireTime = 0.0;
	double FireOwed = 0.0;
	double FlamesLeft = 0.0;
	bool bFire = false;
	FString FireStarted;
	struct FSmoke { FVector P; double Age; double Life; double Size; };
	TArray<FSmoke> Smoke;
	double SmokeOwed = 0.0;

	// drawing
	int32 PuffCount = 0;
	int32 PuffShown = 0;
	TArray<FTransform> PuffXf;
	TArray<float> PuffData;
	TArray<FTransform> DropXf;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Puffs;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Drops;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> BitMesh;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> PuffMat;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> DropMat;
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> WaterMesh;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> WaterMat;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> DepthMat;
	float GloomTarget() const;
	UPROPERTY() TArray<TObjectPtr<UNiagaraComponent>> Flames;
	UPROPERTY() TObjectPtr<UPointLightComponent> FireLight;
	float FireLightBase = 0.0f;
};
