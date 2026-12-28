#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Dom/JsonObject.h"
#include "ElementsActor.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UProceduralMeshComponent;
class UStaticMesh;
class UTextRenderComponent;

/** A schedule link on an element: role is "build" or "finish". */
struct FElementLink
{
	int32 Uid = 0;
	bool bBuild = true;
	double Seq = 0.0;
	bool bHasColor = false;
	FLinearColor Color = FLinearColor::White;
};

/** A hole knocked into a building (Unreal centimeters). */
struct FHabershamHole
{
	FVector At = FVector::ZeroVector;
	FVector Normal = FVector::ForwardVector;      // of the face it was knocked into
	double Radius = 40.0;
	double Depth = 25.0;                          // it is as wide as this far in, then closes
	double Down = 0.0;                            // drawn out downward by this much, to the floor
	FVector Seed = FVector::ZeroVector;
	// through a floor (GameModeFloors.cpp)
	double Under = 0.0;                           // as wide as at Depth for this much farther down
	bool bSkin = false;                           // only the top layers are torn up, it still carries you
	bool bTops = false;                           // only what lay on cabinets that went
	/** How far a point is outside the ragged edge; below 0 it is in the hole. */
	double Edge(const FVector& P, double Bigger) const;
};

/** What one hole did. */
struct FHabershamBreak
{
	struct FBit { FVector At; FLinearColor Color; int32 Kind; };      // 0 board, 1 wood, 2 insulation, 3 glass
	int32 Studs = 0, Sheets = 0, Things = 0;
	TArray<int32> Lost;             // the records that went whole
	TArray<FBit> Bits;              // for the rubble
	FBox Box = FBox(ForceInit);     // Unreal: where the ways may have changed
	double Ms = 0.0;
	bool Any() const { return Studs + Sheets + Things > 0; }
};

/** Where a record stands: its center (data frame) and its turn about the vertical, degrees. */
struct FHabershamPlace
{
	FVector Center = FVector::ZeroVector;
	double Rot = 0.0;
	bool Same(const FHabershamPlace& O) const { return Center.Equals(O.Center, 1e-6) && FMath::Abs(FMath::FindDeltaAngleDegrees(Rot, O.Rot)) < 1e-5; }
};

/** One piece of a pipe, wire or duct (data frame, meters). */
struct FHabershamSeg
{
	uint8 Kind = 0;                 // 0 round, 1 flat (duct, wire, strap), 2 a box or fitting, which has no ends
	FVector P = FVector::ZeroVector, Q = FVector::ZeroVector;
	double R = 0.0;                 // round: its radius
	FVector Up = FVector(0, 1, 0);  // the others: H along Up, W across
	double W = 0.0, H = 0.0;
	double Ext = 0.0;               // drawn past both ends by this much, to fill a corner
	FLinearColor Color = FLinearColor::White;
	FTransform ToUE() const;        // of the unit box or cylinder
	bool Same(const FHabershamSeg& O) const;
	/** The point is on it, or on its end: they are joined there. */
	bool Holds(const FVector& At, double Slack = 0.0) const;
};

/** A piece that closes a gap beside a moved wall: a box, and the record whose dates, color and name it has. */
struct FHabershamPatch
{
	int32 Like = -1;
	FHabershamPlace At;
	FVector Size = FVector::OneVector;
};

struct FHabershamHit { int32 Record = -1, Seg = -1; double Dist = 0.0; FVector At = FVector::ZeroVector; };

/**
 * Holds the element records from elements.json and draws them. Port of element_registry.gd.
 * The records are the source of truth; the meshes are a view built from them. Elements are
 * drawn in batches (one instanced mesh per building, level, category and shape or fixture
 * model). Each record owns one or more instance slots (cabinet runs, trusses, studs, siding and
 * scaffold bays repeat their model along the record): hiding a record collapses its slots to
 * zero scale, coloring it sets the slots' custom data (red, green, blue), which the material
 * reads. Flat site surfaces (paving, walks, curbs, subgrade, markings) are drawn draped over the
 * finished grade instead, so they follow the ground with no seam or flicker.
 * Positions in the records are in the data frame (meters, y up); see HabershamCoords.h.
 */
UCLASS()
class HABERSHAM4D_API AHabershamElements : public AActor
{
	GENERATED_BODY()

public:
	AHabershamElements();

	bool LoadFiles(const FString& ElementsPath, const FString& CategoriesPath, FString& OutError);
	/** Folder of the fixture models (<name>.glb and <name>_v2.glb). Set before Build. */
	FString FixtureDir;
	/** Use the version 2 models where they exist (false with -assets-v1). */
	bool bUseV2 = true;
	void Build();

	/** Ground height (data frame, meters) under x, z for the draped surfaces. Set before the first Flush. */
	TFunction<double(double, double)> DrapeHeight;

	/** Shows or hides record I with color C; queues the GPU update only when something changed. */
	void SetState(int32 I, bool bShow, const FLinearColor& C);
	/** Sends the queued instance changes to the renderer. Call once after a round of SetState. */
	void Flush();

	/** The records of the plans. The spare ones for SetPatches come after them. */
	int32 Num() const { return PatchFrom >= 0 ? PatchFrom : Records.Num(); }
	int32 LevelIdOf(const FString& Level) const { return LevelNames.IndexOfByKey(Level); }
	int32 BuildingIdOf(const FString& B) const { return BuildingNames.IndexOfByKey(B); }
	bool IsVisibleRecord(int32 I) const { return VisibleNow[I] != 0 || (Masked.Num() > 0 && Masked.Contains(I) && Masked[I].Key); }
	FString CategoryLabel(int32 I) const;

	/** Bounds in the data frame of one building, or of everything but the site work. */
	FBox Bounds(const FString& Building = FString()) const;
	/** Index of the nearest visible record hit by a ray (data frame), or -1. */
	int32 Pick(const FVector& From, const FVector& Dir, double MaxDist = 1e9) const;
	/** Top of the paving or gravel standing at a point today (data frame), if it lies within 0.4 m over the ground; else GroundY. */
	double PavedTop(double X, double Z, double GroundY) const;
	/** Of the Floors records shown at the feet (data frame), the one on top: within a step of the feet, or -1 for bare ground. */
	int32 FloorUnder(const FVector& Feet, const TArray<int32>& Floors) const;
	/** A point on top of a record (the middle of its largest level piece); returns that piece's area. */
	double TopSpot(int32 I, FVector& Out) const;
	/** Anything shown, but Except, in the way within MaxDist; boxes turned as their records are. */
	bool IsBlocked(const FVector& From, const FVector& Dir, double MaxDist, int32 Except) const;

	void SetFixturesLit(bool bOn);
	/** 0 dry to 1 wet: darker, shinier paving, walks, roofs and siding. */
	void SetWet(float K);

	/** Storm and fire damage: a lost record stays hidden and a tinted one keeps its color whatever
	 *  the date says, until ClearDamage (call the 4D Apply after that). */
	void SetLost(int32 I, bool bPatches = true);      // bPatches: with the pieces that stand in for it beside a moved wall
	void SetTint(int32 I, const FLinearColor& C);
	void ClearDamage();
	bool IsLost(int32 I) const { return Lost.Num() > 0 && Lost[I] != 0; }
	int32 NumLost = 0;
	/** A patio door's working leaf is a record of its own ("leaf_of"): door -> leaf and leaf -> door. They are lost together. */
	TMap<int32, int32> LeafOf, DoorOf;

	/** Moves a record that is not draped or tiled (a door leaf): center, turn about +y and, for a
	 *  lifting door, tilt about its own x axis, degrees. Queued like SetState; call Flush after. */
	void SetPose(int32 I, const FVector& Center, double RotDeg, double TiltDeg);
	const FVector& CenterOf(int32 I) const { return Centers[I]; }
	const FVector& SizeOf(int32 I) const { return Sizes[I]; }
	double RotOf(int32 I) const { return RotY[I]; }
	const FTransform& TransformOf(int32 I) const { return Xforms[I]; }

	/**
	 * Collision for walking: one box per visible record in the given categories (Godot's COLLIDE
	 * list), the record's full box as Godot's walk mode uses, not the drawn model (a stud wall's
	 * tiles would leave gaps). Rebuilt when the date changes while walking.
	 */
	void BuildCollision(const TSet<FString>& CollideCategories);
	/** A model from the fixture folder for an actor of the game's own (the golf carts), with the material the
	 *  fixtures without glow use. Null when the file is missing. */
	UStaticMesh* ModelMesh(const FString& Name, UMaterialInterface*& Material);
	void ClearCollision();
	int32 NumCollisionBoxes() const;

	TSharedPtr<FJsonObject> Meta;
	TSharedPtr<FJsonObject> Categories;
	TArray<TSharedPtr<FJsonObject>> Records;

	// Per record, as in the Godot registry.
	TArray<FLinearColor> BaseColors;
	TArray<uint8> Skin;
	TArray<uint8> Quiet;
	TArray<uint8> Ceiling;
	TArray<uint8> Wall;
	TArray<uint8> Cover;          // ground covers and slabs, hidden to see underground
	TArray<uint8> Temporary;
	TMap<int32, TArray<FVector3f>> Sheets;   // paving and beds: their triangles in the unit cube, for clicks
	TArray<uint8> Existing;   // there before the job starts: always drawn
	TArray<uint8> HiddenFlag;
	TArray<int32> LevelId;
	TArray<int32> BuildingId;
	TArray<TArray<FElementLink>> Links;
	TArray<FBox> Boxes;
	TArray<FString> LevelNames;
	TArray<FString> BuildingNames;
	int32 ModelsLoaded = 0;
	int32 ModelsV2 = 0;

	/** Zombie mode: knocks a hole into whatever is built there (ElementsBreak.cpp), and puts everything back again.
	 *  After MendBreaks call the 4D Apply and build the walk collision. */
	FHabershamBreak Break(const FHabershamHole& Hole);
	void MendBreaks();
	bool IsBroken() const { return Broken.Num() > 0 || BreakLost.Num() > 0; }
	/** It went whole when something was broken. */
	bool WentWhole(int32 I) const { return IsLost(I) && BreakLost.Contains(I); }
	UMaterialInterface* LumberMaterial() { return MaterialFor(TEXT("floor_framing")); }
	int32 NumParts() const;
	/** Furniture: nothing bumps into it where it stands any more, until the walk collision is built again. */
	void LetLoose(int32 I) { Unhit(I); }
	UMaterialInterface* MatteMaterial() { return MaterialFor(TEXT("matte")); }
	/** The upper floor a point (Unreal) lies on or in, broken or not, and the height of its top. Never the ground floor's slab. */
	bool UpperFloor(const FVector& P, double& OutTop);
	/** The categories still drawn on a line from A down to B, for the test. */
	TArray<FString> StillAt(const FVector& A, const FVector& B) const;
	/** Gone until MendBreaks. bKeepHit: only its picture. */
	void Lose(int32 I, bool bKeepHit = false);
	/** How many triangles of pipes, wires and ducts are drawn inside an upper floor within R cm of At (its middle). */
	int32 PipesIn(const FVector& At, double R) const;
	/** Reads the next pipe or duct model ahead, one a call, so the first hole does not wait for the disk. */
	void ReadPipes();
	/** From the top of an upper floor to the underside of the ceiling below it (cm). */
	static constexpr double FloorDeep = 52.0;

	/** Moving things (ElementsMove.cpp). Queued like SetState; call Flush after. */
	bool CanPlace(int32 I) const;              // not the ground, slabs and paving, nor a run
	FHabershamPlace PlaceOf(int32 I) const { return { Centers[I], RotY[I] }; }
	FHabershamPlace HomeOf(int32 I) const;     // as the plans have it
	void Place(int32 I, const FHabershamPlace& To);
	/** The gaps moved walls leave (ElementsPatches.cpp): all the pieces that close them and the records drawn as such pieces
	 *  instead of whole, in place of the ones before. How many did not fit. Call Flush after. */
	int32 SetPatches(const TArray<FHabershamPatch>& New, const TSet<int32>& Masks);
	/** The pieces in use now: records past Num(). */
	const TArray<int32>& Patches() const { return PatchesNow; }
	int32 NumMasked() const { return Masked.Num(); }
	/** The record of the plans a piece stands in for; any other record itself. */
	int32 LikeOf(int32 I) const { return PatchFrom >= 0 && I >= PatchFrom ? PatchLike[I - PatchFrom] : I; }
	/** SetState, for it and for the pieces like it. */
	void Show(int32 I, bool bShow, const FLinearColor& C);
	/** Pipes, wires and ducts: each record is many pieces. */
	bool IsRun(int32 I) const;
	const TArray<FHabershamSeg>& HomeRun(int32 I);
	const TArray<FHabershamSeg>& RunNow(int32 I);
	/** How many pieces a rerouted run is drawn with now, for the test. */
	int32 NumRunParts(int32 I) const { const auto* P = RunParts.Find(I); return P ? P->Num() : 0; }
	void SetRun(int32 I, const TArray<FHabershamSeg>& Segs);
	bool IsRunChanged(int32 I) const { return NewRuns.Contains(I); }
	/** The nearest shown thing on a ray (data frame) by its own turned box or its pieces, not the upright box round it. */
	FHabershamHit PickExact(const FVector& From, const FVector& Dir, double MaxDist, TFunctionRef<bool(int32)> Wanted);

private:
	struct FBroken
	{
		TArray<FHabershamHole> Holes;
		TArray<TPair<int32, int32>> Parts;      // pool, instance: what is drawn and bumped into in its place
		TArray<uint8> Gone;                     // tiles
		bool bSheet = false;                    // drawn from its parts
		bool bOwnHits = false;
		int32 PipePool = -1;                    // a pipe model with holes in it has a pool to itself
		TArray<FVector3f> Shape;                // and this is what is left of it: three points a triangle
		TArray<FHabershamSeg> Left;             // of a rerouted run: the pieces outside the holes
	};
	TMap<int32, FBroken> Broken;
	TArray<int32> BreakLost;
	TArray<TArray<int32>> FreeParts;
	TArray<uint8> PoolDirty;
	int32 HitPool = -1;
	TArray<int32> CollisionOf;                  // the walk collision's box of each record, or -1
	TSet<FString> CollideNow;
	UPROPERTY()
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> BreakPools;
	int32 PoolFor(UStaticMesh* Mesh, UMaterialInterface* Material, bool bHits);
	void AddPart(FBroken& B, int32 Pool, const FTransform& X, const FLinearColor& C, float Yaw);
	void Release(const TArray<TPair<int32, int32>>& Parts);
	bool CutSheet(int32 I, FBroken& B, bool bDraw, bool bHits, double Bigger);
	int32 CutTiles(int32 I, FBroken& B, const FString& Cat);
	bool CutTruss(int32 I, FBroken& B);
	bool CutPipes(int32 I, FBroken& B, const FString& Fixture);
	bool CutRun(int32 I, FBroken& B);
	FString ModelPath(const FString& Key) const;
	TArray<int32> FreePipePools;
	TArray<FString> PipesToRead;
	bool bPipesListed = false;
	TArray<int32> FloorPlates;                  // the subfloor sheets of every upper floor
	void Unhit(int32 I);

	int32 PatchFrom = -1;                       // the first spare record
	TArray<int32> PatchLike, PatchesNow;        // of each spare one, what it is like; the ones in use
	TArray<uint8> Patched;                      // has pieces like it
	TMap<int32, TArray<int32>> PatchesOf;
	TMap<int32, TPair<bool, FLinearColor>> Masked;      // hidden behind its pieces: shown or not, and its color
	void AddSpares();

	struct FHome { FHabershamPlace At; FTransform X, Other; TArray<FTransform> Tiles; FBox Box = FBox(ForceInit); };
	struct FRunHome { TArray<FVector3f> Sheet; FBox Box = FBox(ForceInit); };
	TMap<int32, FHome> Homes;                                // of the moved ones
	TMap<int32, TArray<FHabershamSeg>> HomeRuns, NewRuns;    // as drawn (read when first needed); as changed
	TMap<int32, FRunHome> RunHomes;
	TMap<int32, TArray<TPair<int32, int32>>> RunParts;       // pool, instance
	TMap<FString, int32> RunPoolOf;
	TArray<TArray<int32>> RunFree;
	TArray<uint8> RunPoolDirty;
	UPROPERTY()
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> RunPools;
	int32 RunPoolFor(const FString& Shape, const FString& Category);
	void DrawRun(int32 I);
	void DropRun(int32 I);
	void FlushRuns();

	/** The texture of a category and how it lies (JobData/assets/surfaces.json). */
	struct FSurface
	{
		UTexture* Texture = nullptr;   // held by the material instances that use it, and by SurfaceRefs
		FLinearColor Mean = FLinearColor::Gray;
		TMap<FName, float> Values;
		float Rough = 0.85f, Spec = 0.5f;
	};
	TMap<FString, FSurface> Surfaces;
	void LoadSurfaces(const FString& Path);
	UMaterialInterface* MaterialFor(const FString& Kind, const FString& Category = FString());
	/** The record's turn about the vertical axis (radians): the patterns follow the building. */
	float YawOf(int32 I) const { return FMath::DegreesToRadians((float)Xforms[I].GetRotation().Rotator().Yaw); }
	FString AssetKey(const TSharedPtr<FJsonObject>& Rec, const FString& Cat, const FVector& Size) const;
	UStaticMesh* AssetMesh(const FString& Key);
	void MakeSign(int32 I);
	void RebuildDrape(int32 Section);

	TArray<FTransform> Xforms;
	TArray<int32> BatchOf;
	TArray<int32> SlotOf;
	TArray<int32> SlotCount;
	TMap<int32, TArray<FTransform>> TileXforms;
	TArray<uint8> VisibleNow;
	TArray<uint8> Lost;
	TMap<int32, FLinearColor> Tints;
	float WetNow = 0.0f;
	TArray<FLinearColor> ColorNow;
	TArray<uint8> BatchDirty;

	/** Records drawn with a model of their own instead of a batch (the hydrants, when their asset pack is there). */
	UPROPERTY()
	TMap<int32, TObjectPtr<class UStaticMeshComponent>> Models;

	/** The modeled products (ElementsRemakes.cpp): what stands in for a record's drawn model, and the parts of it. */
	struct FRemakePart { FString Mesh, Material; FLinearColor Color = FLinearColor::White; FTransform Rel; };
	struct FRemakeKit { FString Base, Product; double Lift = 0.0; TArray<FRemakePart> Parts; };
	TArray<FRemakeKit> RemakeKits;
	TMap<int32, int32> RemakeOf;                            // record -> kit
	TMap<int32, TArray<TPair<int32, int32>>> RemakeSlots;   // record -> pool and instance of each part
	TMap<FString, FVector2f> RemakeLook;                    // model -> how far it is drawn (m), casts a shadow
	TArray<uint8> RemakeDirty;
	UPROPERTY()
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> RemakePools;
	UPROPERTY()
	TArray<TObjectPtr<UMaterialInstanceDynamic>> RemakeGlow;
	void LoadRemakes();
	void BuildRemakes();
	void ShowRemake(int32 I, bool bShow, const FLinearColor& C);

	// Draped site surfaces: one mesh section per category.
	TArray<int32> DrapeSectionOf;     // per record, -1 when not draped
	TArray<FString> DrapeCategories;
	TArray<double> DrapeTopOffset;
	TArray<TArray<int32>> DrapeMembers;
	TArray<uint8> DrapeDirty;
	TArray<FVector> Sizes;
	TArray<double> RotY;
	TArray<FVector> Centers;

	TMap<FString, UStaticMesh*> AssetMeshes;   // also held by AssetRefs
	TSet<FString> V2Keys;
	TMap<FString, FString> AssetFiles;                      // model -> the file it was read from
	bool bRemakes = false;                                  // the newer product models are here and wanted (LoadRemakes)

	UPROPERTY()
	TArray<TObjectPtr<UStaticMesh>> AssetRefs;

	UPROPERTY()
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Batches;

	UPROPERTY()
	TMap<int32, TObjectPtr<UTextRenderComponent>> Signs;

	UPROPERTY()
	TMap<FString, TObjectPtr<UMaterialInstanceDynamic>> Materials;

	UPROPERTY()
	TArray<TObjectPtr<UTexture>> SurfaceRefs;

	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> DrapeMesh;

	UPROPERTY()
	TObjectPtr<USceneComponent> Root;

	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> CollisionBoxes;
};
