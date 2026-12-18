#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Dom/JsonObject.h"
#include "Data/ScheduleStore.h"
#include "SiteGround.generated.h"

class UProceduralMeshComponent;
class ULineBatchComponent;
class UTextRenderComponent;

/**
 * The ground: a height grid interpolated from the L-1 spot grades (meta.terrain), drawn as bare
 * graded earth, with the sod laid over it once the landscaping activities finish. The ground
 * moves from existing to finished grade over the grading activities. Cut and fill can be tinted
 * (red = still to cut, blue = still to fill). The design overlay ("Design grades") draws the
 * finished-grade contours (1 ft, every 5th brighter), the plan's spot grades with a stake down or
 * up to the current ground, and each building's finished floor. Port of site_ground.gd.
 * Heights are in the data frame (meters above the datum).
 */
UCLASS()
class HABERSHAM4D_API AHabershamGround : public AActor
{
	GENERATED_BODY()

public:
	AHabershamGround();

	void Build(const TSharedPtr<FJsonObject>& Terrain);
	void Apply(double T, const FScheduleStore& Store, FScheduleStore::EMode Mode);
	void SetCutFill(bool bOn);
	/** The design overlay on or off, and the cut/fill colors. */
	void SetDisplay(bool bGrades, bool bInCutFill, bool bHide = false);
	/** Turns the labels to face the camera (Unreal position) and hides far spot labels. */
	void FaceLabels(const FVector& CameraUE, const FRotator& CameraRot);
	/** Collision for walking: the current ground. */
	void BuildCollision();
	void ClearCollision();

	double HeightAt(double X, double Z) const { return Sample(Heights, X, Z); }
	double DesignAt(double X, double Z) const { return Sample(Finished, X, Z); }
	double ExistingAt(double X, double Z) const { return Sample(Existing, X, Z); }
	bool Inside(double X, double Z) const;
	bool IsBuilt() const { return Nx > 1 && Nz > 1; }
	/** First point where a ray (data frame) meets the current ground. */
	bool RayHit(const FVector& From, const FVector& Dir, double MaxDist, FVector& OutHit) const;

	double DatumFt = 310.0;
	double Blend = 1.0;
	bool bCutFill = true;
	/** How far the red / blue tint goes toward full color (Godot 0.8; Unreal's lighting needs more). -cutfill= tunes it. */
	float CutFillStrength = 0.95f;
	bool bShowGrades = false;
	/** The zoysia tuft model (grass_tuft_v2.glb in the fixtures); set before Build. Empty or -no-grass: no blades. */
	FString TuftModel;

private:
	struct FSection
	{
		TArray<int32> Grid;          // grid point of each vertex
		TArray<int32> Triangles;
		FLinearColor Color;
		double Lift = 0.0;
		TArray<float> Jitter;
	};

	double Sample(const TArray<float>& H, double X, double Z) const;
	FVector Normal(const TArray<float>& H, int32 I, int32 J) const;
	void MakeSection(int32 Index, FSection& S, TFunctionRef<bool(int32, int32)> On);
	void UpdateSection(int32 Index, const FSection& S, bool bCreate);
	void SetBlend(double B, bool bForce = false);
	void BuildOverlay(const TArray<TSharedPtr<FJsonValue>>* Floors);
	/** Grass blades on the sod: tufts scattered over the lawn, drawn near the camera only. */
	void BuildGrass(const TArray<uint8>& Lawn, const TSharedPtr<class FJsonObject>& TerrainData);
	void UpdateStakes();
	void DrawContours();
	FVector Pt(int32 I, int32 J, double Lift) const;
	/** A billboard label; FontM is Godot's font size x pixel size (meters). */
	UTextRenderComponent* MakeLabel(const FString& Text, float FontM, const FColor& Color, bool bOnTop);

	int32 Nx = 0;
	int32 Nz = 0;
	double Cell = 1.0;
	FVector2D Origin = FVector2D::ZeroVector;
	TArray<float> Finished;
	TArray<float> Existing;
	TArray<float> Heights;
	TArray<int32> LawnUids;
	struct FGrading { int32 Uid; double From; double To; };
	TArray<FGrading> Grading;
	FSection GroundSection;
	FSection LawnSection;
	bool bLawnShown = false;
	bool bGroundHidden = false;

	struct FSpot { double X; double Z; double Ft; FString Label; };   // Ft is the ground there: a top of curb's label is 0.5 higher
	/** Contour segments (data frame, 6 cm over the finished grade) and whether each is a 5 ft line. */
	TArray<FVector> ContourPts;
	TArray<uint8> ContourMajor;
	float ContourThickness = 0.0f;
	float LabelEdge = 0.38f;
	float LabelThin = 0.0f;
	float LabelBlur = 0.03f;
	bool bContoursDrawn = false;
	TArray<FSpot> Spots;

	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> Mesh;

	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> CollisionMesh;

	UPROPERTY()
	TObjectPtr<class UHierarchicalInstancedStaticMeshComponent> Grass;

	UPROPERTY()
	TObjectPtr<ULineBatchComponent> Contours;

	UPROPERTY()
	TObjectPtr<ULineBatchComponent> Stakes;

	UPROPERTY()
	TArray<TObjectPtr<UTextRenderComponent>> SpotLabels;

	UPROPERTY()
	TObjectPtr<class UMaterialInstanceDynamic> LabelMat;

	UPROPERTY()
	TObjectPtr<class UMaterialInstanceDynamic> LabelOnTopMat;

	UPROPERTY()
	TArray<TObjectPtr<UTextRenderComponent>> FloorLabels;
};
