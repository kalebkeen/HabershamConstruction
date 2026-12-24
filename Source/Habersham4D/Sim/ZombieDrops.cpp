// Holes in upper floors as ways down for the zombies: from the rim to a place to stand on below, never back up. They are looked at
// when a search begins, and again after something near them changed.
#include "Sim/ZombiePaths.h"
#include "Engine/World.h"

namespace
{
	constexpr double DropToll = 220.0;          // cm of walking a jump counts for, on top of the way to the hole
	constexpr double Deepest = 1100.0;
	constexpr double LeastDrop = 120.0;
}

void FZombiePaths::AddShaft(const FVector& Top, double Wide)
{
	for (FShaft& S : Shafts)
	{
		if (FMath::Abs(S.Top.Z - Top.Z) < 20.0 && FVector::Dist2D(S.Top, Top) < 20.0) { S.Radius = FMath::Max(S.Radius, Wide); S.bLooked = false; return; }
	}
	FShaft& S = Shafts.AddDefaulted_GetRef();
	S.Top = Top;
	S.Radius = Wide;
}

void FZombiePaths::ClearShafts()
{
	Shafts.Reset();
	DropFrom.Reset();
	DropTo.Reset();
}

bool FZombiePaths::OverShaft(const FVector& Here, const FVector& Step) const
{
	for (const FShaft& S : Shafts)
	{
		if (FMath::Abs(S.Top.Z - Here.Z) > 40.0 || FVector::DistSquared2D(S.Top, Here) > FMath::Square(S.Radius + 80.0)) { continue; }
		const FVector To = Here + Step;
		if (FVector::Dist2D(S.Top, To) < S.Radius + 12.0 && FVector::DotProduct(S.Top - Here, Step) > 0.0) { return true; }
	}
	return false;
}

void FZombiePaths::ForgetDrops(const FBox* Near)
{
	for (FShaft& S : Shafts) { if (!Near || Near->ComputeSquaredDistanceToPoint(FVector(S.Top.X, S.Top.Y, FMath::Clamp(S.Top.Z, Near->Min.Z, Near->Max.Z))) < FMath::Square(S.Radius + 120.0)) { S.bLooked = false; } }
	if (!Near) { DropFrom.Reset(); DropTo.Reset(); }
}

void FZombiePaths::LookDown()
{
	for (int32 I = 0; I < Shafts.Num(); ++I)
	{
		if (Shafts[I].bLooked) { continue; }
		Shafts[I].bLooked = true;
		for (auto It = DropFrom.CreateIterator(); It; ++It) { if (It.Value().Shaft == I) { DropTo.RemoveSingle(It.Value().Low, It.Key()); It.RemoveCurrent(); } }
		LookDown(I);
	}
}

void FZombiePaths::LookDown(int32 Index)
{
	const UWorld* W = World.Get();
	if (!W) { return; }
	const FVector Top = Shafts[Index].Top;
	const double R = Shafts[Index].Radius;
	FCollisionObjectQueryParams Built(ECC_WorldStatic);
	Built.AddObjectTypesToQuery(ECC_WorldDynamic);
	const double Half = Tall * 0.5;
	const FCollisionShape Body = FCollisionShape::MakeCapsule(Radius, Half);
	// Where a body goes all the way through: in the middle, or else as near to it as may be.
	FHitResult H;
	int32 Low = -1;
	FVector Through = Top;
	for (int32 K = 0; K < 17 && Low < 0; ++K)
	{
		const FVector P = Top + (K == 0 ? FVector::ZeroVector : FRotator(0.0, K * 45.0, 0.0).Vector() * R * (K <= 8 ? 0.3 : 0.55));
		const FVector From = P + FVector(0, 0, Half + 4.0);
		if (!W->SweepSingleByObjectType(H, From, From - FVector(0, 0, Deepest), FQuat::Identity, Built, Body, Query()) || H.bStartPenetrating) { continue; }
		const FVector Lands(P.X, P.Y, H.Location.Z - Half);
		if (Top.Z - Lands.Z < LeastDrop) { continue; }
		const int32 S = Nearest(Lands + FVector(0, 0, 2.0));
		if (S < 0 || Top.Z - Spots[S].At.Z < LeastDrop) { continue; }
		Low = S;
		Through = P;
	}
	if (Low < 0) { return; }
	Shafts[Index].Through = Through;
	// The rim: every square beside it from where a step leads over the edge.
	const int32 N = FMath::CeilToInt32((R + 70.0) / Cell);
	const FIntPoint C(FMath::RoundToInt32(Through.X / Cell), FMath::RoundToInt32(Through.Y / Cell));
	for (int32 Dx = -N; Dx <= N; ++Dx)
	{
		for (int32 Dy = -N; Dy <= N; ++Dy)
		{
			const FIntPoint Q = C + FIntPoint(Dx, Dy);
			const FVector2D At(Q.X * Cell, Q.Y * Cell);
			double Z = 0.0;
			if (FVector2D::Distance(At, FVector2D(Top)) > R + 70.0 || !Floor(At, Top.Z + 25.0, Top.Z - 25.0, Z)) { continue; }
			const FVector P(At, Z);
			if (!Clear(P, P) || !Clear(P, FVector(Through.X, Through.Y, Z))) { continue; }
			const int32 S = SpotFor(Q, Z);
			if (DropFrom.Contains(S)) { continue; }
			DropFrom.Add(S, { Low, Index, FVector::Dist2D(P, Through) + DropToll });
			DropTo.Add(Low, S);
		}
	}
}

bool FZombiePaths::DropBetween(int32 A, int32 B, FVector& OutThrough) const
{
	const FDrop* D = DropFrom.Find(A);
	if (!D || D->Low != B || !Shafts.IsValidIndex(D->Shaft)) { return false; }
	OutThrough = Shafts[D->Shaft].Through;
	OutThrough.Z = Spots[A].At.Z;
	return true;
}

/** The steps through a hole for the search under way: down it, or, searched from you outward, back up to where one jumps from. */
void FZombiePaths::StepDrops(int32 Spot)
{
	auto Reach = [&](int32 To, double Far)
	{
		const FSpot& From = Spots[Spot];
		const double Cost = From.Cost + Far, Walk = From.Walk + Far;
		FSpot& S = Spots[To];
		if (Walk > Farthest || (S.Mark == Mark && Cost >= S.Cost - 0.01)) { return; }
		S.Mark = Mark;
		S.Walk = Walk;
		S.Cost = Cost;
		S.From = Spot;
		S.bClosed = false;
		Open.HeapPush(FOpen{ Cost + Guess(To), To });
	};
	if (!bBackward) { if (const FDrop* D = DropFrom.Find(Spot)) { Reach(D->Low, D->Cost); } return; }
	for (auto It = DropTo.CreateConstKeyIterator(Spot); It; ++It) { if (const FDrop* D = DropFrom.Find(It.Value())) { Reach(It.Value(), D->Cost); } }
}
