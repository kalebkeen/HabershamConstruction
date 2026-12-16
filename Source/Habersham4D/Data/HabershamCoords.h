#pragma once

#include "CoreMinimal.h"

/**
 * The data files use the Godot frame: meters, y up, x east, z south.
 * Unreal uses centimeters, z up. Unreal X = x, Y = z, Z = y (times 100). Swapping y and z
 * also turns the right-handed frame into Unreal's left-handed one, so nothing is mirrored.
 * A rotation of rot_y degrees about +y in the data is a yaw of -rot_y in Unreal.
 */
namespace HabershamCoords
{
	constexpr double CmPerM = 100.0;
	constexpr double Ft = 0.3048;

	inline FVector ToUE(const FVector& G) { return FVector(G.X * CmPerM, G.Z * CmPerM, G.Y * CmPerM); }
	inline FVector ToUE(double X, double Y, double Z) { return FVector(X * CmPerM, Z * CmPerM, Y * CmPerM); }
	inline FVector FromUE(const FVector& U) { return FVector(U.X / CmPerM, U.Z / CmPerM, U.Y / CmPerM); }
	/** A direction (no scaling). */
	inline FVector DirToUE(const FVector& G) { return FVector(G.X, G.Z, G.Y); }
	inline FVector DirFromUE(const FVector& U) { return FVector(U.X, U.Z, U.Y); }
	inline double YawToUE(double RotYDeg) { return -RotYDeg; }
	/** A local size (x, y, z in the data) as an Unreal scale for the 100 cm unit meshes. */
	inline FVector SizeToScale(const FVector& G) { return FVector(G.X, G.Z, G.Y); }
}
