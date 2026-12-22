#pragma once

#include "CoreMinimal.h"

/** What the hands do with a gun: a pump or a bolt after a shot, and the reloads. Whole: in one go; or it is opened, given one round at a time, and closed. */
enum class EWork : uint8 { None, Cycle, Whole, Open, One, Close };
enum class EGunItem : uint8 { None, Shell, Round, Loader };

/** Where a hand is: the middle of its grip in the space of the gun, the way its fingers and its palm point, and how much it is there instead of where the animation has it. */
struct FHandAt
{
	FVector At = FVector::ZeroVector;
	FVector Fingers = FVector(1, 0, 0);
	FVector Palm = FVector(0, 1, 0);
	float Weight = 0.0f;
};

/** One moment of it. Lengths in the gun model's own units but Move, which is centimeters in the view. */
struct FGunAct
{
	FVector Move = FVector::ZeroVector;
	FRotator Turn = FRotator::ZeroRotator;
	FHandAt Left, Right;
	FTransform Part;                // the drum, pump or magazine, from its place
	FTransform Bolt;                // the bolt or the charging handle
	EGunItem Item = EGunItem::None; // in the left hand
	FTransform ItemAt;
	bool bCases = false;            // rounds in the drum
	FTransform CasesAt;

	static FGunAct Mix(const FGunAct& A, const FGunAct& B, float K);
};

struct FGunEvent
{
	enum EDo : uint8 { Sound, Load, Eject };
	float At;
	EDo Do;
	const TCHAR* Name = nullptr;
	float Volume = 1.0f, Pitch = 1.0f;
};

namespace HabershamGunWork
{
	/** Seconds. bEmpty: nothing was left in it. */
	float Length(int32 Kind, EWork Work, bool bEmpty);
	/** Kind as in UHabershamWeapons::EKind. */
	FGunAct At(int32 Kind, EWork Work, float T, bool bEmpty);
	TConstArrayView<FGunEvent> Events(int32 Kind, EWork Work, bool bEmpty);
	/** Loaded one round at a time. */
	bool ByOnes(int32 Kind);
}
