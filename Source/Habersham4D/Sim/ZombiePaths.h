#pragma once

#include "CoreMinimal.h"

/**
 * Where a zombie can walk, and the way there. Works on whatever walk mode collides with on the current
 * date (HabershamCoords: Unreal centimeters here, not the data frame), so a framed building, a finished one and the
 * bare site need no preparation. Squares of 25 cm are looked at only as a search reaches them and are kept
 * until the collision changes (Reset). Doors are left out: a zombie walks up to a closed one and breaks it open.
 * A search is spread over frames: Begin, then Step with a time limit until it returns true.
 */
class HABERSHAM4D_API FZombiePaths
{
public:
	static constexpr double Cell = 25.0;
	static constexpr double Radius = 23.0;      // a little more than the zombie's own capsule
	static constexpr double Tall = 150.0;       // same as the walker: a taller one caught the floor over the stairs
	static constexpr double StepUp = 40.0;
	static constexpr double StepDown = 60.0;

	void Setup(UWorld* InWorld) { World = InWorld; }
	/** Components a path goes through (the closed doors). */
	void Ignore(const class UPrimitiveComponent* C) { if (C) { Ignored.AddUnique(C); } }
	void Reset();
	/** Something in here was broken: look again at the squares it touches. */
	int32 Touch(const FBox& Box);
	double LastMs = 0.0;             // what the last Step took
	/** An opening that is boarded up: a way through it counts as this much longer, and no straight line crosses it. */
	struct FToll
	{
		FVector Mid = FVector::ZeroVector, Normal = FVector::ForwardVector;      // on its lower edge
		double Half = 45.0, High = 200.0, Extra = 0.0;
		bool Crossed(const FVector& A, const FVector& B, double Wider = 0.0) const;
	};
	void SetTolls(const TArray<FToll>& In);
	/** Something that can be moved stands here (furniture): a way may go through it, for as much longer as it takes to get it out
	 * of the way, but nobody stands in it. */
	struct FBlock
	{
		FVector Mid = FVector::ZeroVector;      // of its base
		double Yaw = 0.0, Extra = 0.0;
		FVector2D Half = FVector2D(50.0, 50.0);
		double High = 80.0;
	};
	void SetBlocks(TArray<FBlock>&& In);
	/** The one a square is in, or -1. */
	int32 BlockAt(int32 Spot) { return Blocks.Num() > 0 ? InBlock(Spot) : -1; }
	int32 NumSpots() const { return Spots.Num(); }
	FVector SpotAt(int32 I) const { return Spots[I].At; }

	/** A finished outward search, kept: from every square it reached, the next one toward where it began. A whole crowd
	 * follows one of these while the next is being worked out. */
	struct FField
	{
		uint32 Serial = 0;
		int32 Goal = -1;
		TArray<int32> Next;
		TArray<float> Cost;         // distance to Goal with the tolls on the way, or -1
		TArray<float> Walk;         // without them
		bool Has(int32 Spot) const { return Cost.IsValidIndex(Spot) && Cost[Spot] >= 0.0f; }
	};
	void Keep(FField& Out) const;
	/** The squares it was made of are still the ones in use. */
	bool IsCurrent(const FField& Field) const { return Field.Serial == Serial && Field.Goal >= 0; }
	/** The first part of the way from a spot to the field's goal, in straight lines. */
	TArray<FVector> WayIn(const FField& Field, int32 From, int32 MaxSquares = 60);

	/** The nearest place to stand at Feet, or -1. */
	int32 Nearest(const FVector& Feet);

	/** Looks for a way From to Goal (Goal -1: walks outward from From in every direction, up to MaxCost cm).
	 * bBack: the ways will be walked toward From, so a step too high to climb that way is left out. */
	void Begin(int32 From, int32 Goal, double MaxCost = 20000.0, int32 MaxSpots = 14000, bool bBack = false);
	/** True when the search is over. */
	bool Step(double BudgetMs);
	bool IsSearching() const { return bSearching; }
	bool Reached() const { return bReached; }
	/** The way found, as points to walk to in straight lines. If the goal was not reached: to the closest spot found. */
	TArray<FVector> Path();
	/** Everything the last outward search reached, with its walking distance (cm). */
	void Found(TArray<TPair<int32, double>>& Out) const;
	double CostTo(int32 Spot) const;
	/** A straight walk from one spot to another crosses only connected squares. */
	bool Straight(int32 A, int32 B);
	/** The squares one step away (-1 where there is no way). */
	const int32* Links(int32 Spot);
	/** Something the squares do not show stands between these two: leave that step out from now on. */
	void Block(const FVector& Feet, const FVector& Toward);

private:
	struct FSpot
	{
		FVector At;
		FIntPoint Square;
		int32 Link[8];
		bool bLinked = false;
		int32 In = -1;              // a block
		uint32 InSerial = 0;
		// the search under way
		uint32 Mark = 0;
		double Cost = 0.0, Walk = 0.0;
		int32 From = -1;
		bool bClosed = false;
	};
	struct FOpen
	{
		double Rank;
		int32 Spot;
		bool operator<(const FOpen& O) const { return Rank < O.Rank; }
	};
	FCollisionQueryParams Query() const;
	bool Floor(const FVector2D& At, double Top, double Bottom, double& OutZ) const;
	bool Clear(const FVector& A, const FVector& B) const;
	int32 SpotFor(const FIntPoint& Square, double Z);
	TArray<FVector> Straighten(const TArray<int32>& Squares);
	double Guess(int32 Spot) const;

	TWeakObjectPtr<UWorld> World;
	TArray<TWeakObjectPtr<const UPrimitiveComponent>> Ignored;
	TArray<FToll> Tolls;
	FBox TollBox = FBox(ForceInit);
	double TollBetween(const FVector& A, const FVector& B) const;
	TArray<FBlock> Blocks;
	TMap<FIntPoint, TArray<int32>> BlocksIn;      // by squares of 4 m
	uint32 BlockSerial = 1;
	int32 InBlock(int32 Spot);
	int32 BlockOver(const FVector& P, double Wider) const;
	/** What it costs to step into one. */
	double TollInto(int32 A, int32 B) { if (Blocks.Num() == 0) { return 0.0; } const int32 K = InBlock(B); return K < 0 || K == InBlock(A) ? 0.0 : Blocks[K].Extra; }
	TArray<FSpot> Spots;
	TMap<FIntPoint, TArray<int32, TInlineAllocator<2>>> Columns;
	TArray<FOpen> Open;
	uint32 Mark = 0;
	uint32 Serial = 1;
	bool bBackward = false;
	int32 Start = -1, End = -1, Best = -1;
	int32 Looked = 0, Limit = 0;
	double Farthest = 0.0;
	bool bSearching = false, bReached = false;
};
