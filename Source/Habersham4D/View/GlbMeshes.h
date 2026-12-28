#pragma once

#include "CoreMinimal.h"

class UStaticMesh;

/**
 * Reads the fixture models (.glb from Blender or a supplier IFC, normalized to a unit box,
 * front +Z) at run time, as the Godot viewer does, so a new or updated model needs no import
 * step. Each model is one mesh with POSITION, NORMAL and COLOR_0; the vertex color is the
 * albedo and its alpha is the glow (fixtures) or the glass opacity (windows).
 * Positions go into the Unreal frame (x, z, y) x 100 cm, like the records.
 */
namespace HabershamGlb
{
	/** Returns null when the file is missing or not a model this reader understands. A "<model>_far.glb" beside it
	 *  becomes LOD 1, drawn once the model is smaller on screen than FarScreenSize. */
	UStaticMesh* Load(const FString& Path, UObject* Outer);

	/** The same model with holes cut through it, for one record placed at X (pipes and ducts over a hole in a floor).
	 *  Edge: how far a point (world, cm) is outside the holes, below 0 inside. OutCorners: what is left, three world points a
	 *  triangle. bOutCut: whether anything went; without that, or with nothing left, it returns null. */
	UStaticMesh* Cut(const FString& Path, UObject* Outer, const FTransform& X, TFunctionRef<double(const FVector&)> Edge, TArray<FVector3f>& OutCorners, bool& bOutCut);
	/** Reads the triangles that Cut needs ahead of time. */
	void Warm(const FString& Path);
	/** The whole model of a record placed at X, three world points a triangle. */
	void Corners(const FString& Path, const FTransform& X, TArray<FVector3f>& Out);

	/** Screen size (share of the view) below which the far version is drawn: about 15 m for a shrub, 80 m for a tree. */
	constexpr float FarScreenSize = 0.02f;
}
