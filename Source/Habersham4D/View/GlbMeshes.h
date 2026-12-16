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
	/** Returns null when the file is missing or not a model this reader understands. */
	UStaticMesh* Load(const FString& Path, UObject* Outer);
}
