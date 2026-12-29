#pragma once

#include "CoreMinimal.h"
#include "View/ElementsActor.h"

/** What moving things keeps (GameModeMove.cpp). Data frame, meters and degrees throughout. */
struct FHabershamMoves
{
	enum class EHow : uint8 { Floor, Hung, InWall, Ceiling, Wall, Run };

	/** What a click would pick up, and everything that goes with it. */
	struct FPick
	{
		int32 Record = -1, Seg = -1;
		EHow How = EHow::Floor;
		FString Name;
		FVector At = FVector::ZeroVector;           // where it was aimed at
		FVector Pivot = FVector::ZeroVector;        // it turns about this
		FVector U = FVector(1, 0, 0), N = FVector(0, 0, 1);   // along it and across it, level; N out of the wall for what hangs on one
		double HalfU = 0.0, HalfN = 0.0, HalfY = 0.0;         // a wall's extents about Pivot
		double Off = 0.0;                           // what hangs: its center out from the face
		TArray<int32> Own, Carried;                 // the thing itself (all the pieces of a wall); what is in and on it
		TMap<int32, TSet<int32>> Segs;              // pieces of pipe, wire and duct
		bool IsValid() const { return Record >= 0; }
		int32 NumSegs() const { int32 C = 0; for (const auto& P : Segs) { C += P.Value.Num(); } return C; }
	};

	/** How some things stand: for undo, and for putting it all back. */
	struct FState
	{
		TMap<int32, FHabershamPlace> Places;
		TMap<int32, TArray<FHabershamSeg>> Runs;
	};
	struct FStep { FState Before, After; FString What; };

	struct FRef { int32 Record = -1, Seg = -1; };
	/** The end of a piece that stays, joined to one that moves. */
	struct FPull { FRef Stays; bool bAtQ = false; double Keep = 0.02; };
	/** The end of a piece that moves, joined to the side of one that stays. */
	struct FTee { FRef Moves, Stays; FVector At = FVector::ZeroVector; };

	bool bOn = false;
	bool bWhole = true;             // a wall with everything in it, or one piece of it
	bool bFine = false;
	bool bHid = false;              // the walls were hidden from here
	bool bMouseWas = false;
	FPick Aim;
	bool bAimWhole = true;
	int32 AimSerial = -1;

	bool bHeld = false;
	FPick Held;
	FState Before;
	TArray<FPull> Pulls;
	TArray<FTee> Tees;
	FVector Shift = FVector::ZeroVector;
	double Turn = 0.0, TurnBy = 0.0;    // to face another wall; with R
	bool bFollow = true;            // the aim; the arrow keys take over
	double Reach = 3.0;
	FVector Grip = FVector::ZeroVector; // what hangs: the point of its wall behind the crosshair when it was picked up
	FVector AppliedShift = FVector::ZeroVector;
	double AppliedTurn = 0.0;

	TArray<FStep> Undone, Done;
	int32 Serial = 0;               // bumped with every change
	double SureUntil = 0.0;         // Shift+Backspace again puts everything back

	TArray<FName> Cat;              // of each record
	TMap<int32, TArray<int32>> With;            // door and frame, window and blind
	TMap<int32, int32> DoorOf;
	TMap<int32, TArray<int32>> LampsOf, CamsOf;
	TMap<int32, FHabershamPlace> Leaves;        // doors stand open or closed; this is the place of the open one
	TArray<TSharedPtr<class FJsonValue>> KeptMoved, KeptRuns;      // saved, but not in this version of the model
	/** The gaps moved walls leave (GameModeMovePatch.cpp): worked out for this layout, never saved. */
	uint32 PatchKey = 0;
	int32 NumLonger = 0, NumShorter = 0, NumCapped = 0, NumStrips = 0, NumLeft = 0;
	/** Spots that have to be closed, for the test: 0 on a wall, 1 on the floor, 2 on the ceiling, and the way out from it. */
	struct FProbe { int32 Kind; FVector At, Out; };
	TArray<FProbe> Probes;
	TSet<int32> Moved, Rerun;       // everything not where the plans have it
};
