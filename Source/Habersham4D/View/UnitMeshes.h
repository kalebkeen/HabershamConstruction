#pragma once

#include "CoreMinimal.h"

class UStaticMesh;

/**
 * The unit shapes the records are drawn with, each 100 cm across and centered on its pivot,
 * so a record's size in meters is its scale. Box, cylinder and sphere are the engine's basic
 * shapes; prism (gable roof, ridge along local Y) and wedge (half a box, sloped side from +X-Y
 * to -X+Y) are built here.
 */
namespace HabershamUnitMeshes
{
	UStaticMesh* Get(const FString& Shape, UObject* Outer);
}
