#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

/**
 * The finished grades of the civil sheets (Config/grading.json, made by Scripts/make_drainage.py), laid
 * over the terrain of elements.json when it loads: a grid twice as fine, fitted to the proposed
 * contours, gutters and rims of C-7 and C-8. What stands on the site ground (paving, curbs, walks,
 * markings, poles, trees, carports) moves up or down with it; the buildings stay at their floors.
 */
namespace HabershamCivil
{
	/** False, changing nothing, when the file is missing. -old-grades skips it. */
	bool Apply(const TSharedPtr<FJsonObject>& Meta, const TArray<TSharedPtr<FJsonObject>>& Records);
}
