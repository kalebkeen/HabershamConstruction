#pragma once

#include "CoreMinimal.h"

/** Where the axe is in the view (x ahead, y right, z up, centimeters from the eye). */
struct FAxePose
{
	FVector At = FVector::ZeroVector;       // the handle, at the lower hands
	FVector Head = FVector::UpVector;       // along the handle to its head
	FVector Blade = FVector::ForwardVector;
	double Slide = 0.4;                     // the right hand: 0 beside the left one, 1 up under the head
	FQuat Turn() const;                     // of the axe's model
	static FAxePose Mix(const FAxePose& A, const FAxePose& B, double K);
};

/** The two-handed swings of the axe: drawn back, let go, the blow and what follows it. */
namespace HabershamAxe
{
	enum ESwing : int32 { FromRight, FromLeft, Overhead, Slant, Num };
	enum class EMet : uint8 { Nothing, Flesh, Wall };
	/** Seconds into it: the blow; when it is let go; when the next may start; all of it. */
	double BlowAt(int32 Swing);
	double LetGoAt(int32 Swing);
	double NextAt(int32 Swing);
	double Length(int32 Swing);
	FAxePose Ready();
	FAxePose At(int32 Swing, double T);
	/** Since it bit into a wall: it stops, is wrenched out and comes back. */
	FAxePose Bitten(int32 Swing, double Since);
	constexpr double BittenFor = 0.62;
	/** The body turns with it: added to the view. */
	FRotator Sway(int32 Swing, double T);
}
