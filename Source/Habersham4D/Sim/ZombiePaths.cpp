#include "Sim/ZombiePaths.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"
#include "Algo/Reverse.h"
#include "Misc/ScopeExit.h"

namespace
{
	const FIntPoint Around[8] = { { 1, 0 }, { 0, 1 }, { -1, 0 }, { 0, -1 }, { 1, 1 }, { -1, 1 }, { -1, -1 }, { 1, -1 } };
	FIntPoint SquareOf(const FVector& P) { return FIntPoint(FMath::RoundToInt32(P.X / FZombiePaths::Cell), FMath::RoundToInt32(P.Y / FZombiePaths::Cell)); }
	int32 DirectionOf(const FIntPoint& D)
	{
		for (int32 K = 0; K < 8; ++K) { if (Around[K] == D) { return K; } }
		return -1;
	}
}

bool FZombiePaths::FToll::Crossed(const FVector& A, const FVector& B, double Wider) const
{
	const double Da = FVector::DotProduct(A - Mid, Normal), Db = FVector::DotProduct(B - Mid, Normal);
	if ((Da >= 0.0) == (Db >= 0.0)) { return false; }
	const FVector P = FMath::Lerp(A, B, Da / (Da - Db)) - Mid;
	return P.Z > -HighestSill && P.Z < High && FMath::Abs(FVector::DotProduct(P, FVector(-Normal.Y, Normal.X, 0.0))) < Half + Wider;
}

void FZombiePaths::SetTolls(const TArray<FToll>& In)
{
	Tolls = In;
	TollBox = FBox(ForceInit);
	for (const FToll& X : Tolls) { TollBox += FBox::BuildAABB(X.Mid + FVector(0, 0, X.High * 0.5), FVector(X.Half + 60.0, X.Half + 60.0, X.High * 0.5 + 120.0)); }
}

void FZombiePaths::SetBlocks(TArray<FBlock>&& In)
{
	Blocks = MoveTemp(In);
	BlocksIn.Reset();
	++BlockSerial;
	for (int32 I = 0; I < Blocks.Num(); ++I)
	{
		const double R = Blocks[I].Half.Size() + Radius;
		for (int32 X = FMath::FloorToInt32((Blocks[I].Mid.X - R) / 400.0); X <= FMath::FloorToInt32((Blocks[I].Mid.X + R) / 400.0); ++X)
		{
			for (int32 Y = FMath::FloorToInt32((Blocks[I].Mid.Y - R) / 400.0); Y <= FMath::FloorToInt32((Blocks[I].Mid.Y + R) / 400.0); ++Y) { BlocksIn.FindOrAdd(FIntPoint(X, Y)).Add(I); }
		}
	}
}

/** The costliest one with P in it or no more than Wider from it. */
int32 FZombiePaths::BlockOver(const FVector& P, double Wider) const
{
	const TArray<int32>* Here = BlocksIn.Find(FIntPoint(FMath::FloorToInt32(P.X / 400.0), FMath::FloorToInt32(P.Y / 400.0)));
	int32 Most = -1;
	if (Here && !bPastBlocks)
	{
		for (const int32 I : *Here)
		{
			const FBlock& B = Blocks[I];
			if (P.Z < B.Mid.Z - 60.0 || P.Z > B.Mid.Z + B.High - 5.0) { continue; }
			const FVector2D L = FVector2D(P - B.Mid).GetRotated(-B.Yaw);
			if (FMath::Abs(L.X) < B.Half.X + Wider && FMath::Abs(L.Y) < B.Half.Y + Wider && (Most < 0 || B.Extra > Blocks[Most].Extra)) { Most = I; }
		}
	}
	return Most;
}

int32 FZombiePaths::InBlock(int32 I)
{
	FSpot& S = Spots[I];
	if (S.InSerial != BlockSerial) { S.InSerial = BlockSerial; S.In = BlockOver(S.At, Radius); }
	return S.In;
}

double FZombiePaths::TollBetween(const FVector& A, const FVector& B) const
{
	double Out = 0.0;
	if (Tolls.Num() > 0 && TollBox.IsInside(B)) { for (const FToll& X : Tolls) { if (X.Crossed(A, B, 14.0)) { Out += X.Extra; } } }
	return Out;
}

void FZombiePaths::Reset()
{
	Spots.Reset();
	Columns.Reset();
	Open.Reset();
	bSearching = bReached = false;
	Start = End = Best = -1;
	++Serial;
	ForgetDrops(nullptr);
	HatchWays.Reset();
	HatchAt.Reset();
	for (FHatch& H : Hatches) { H.bTried = false; H.Spot[0] = H.Spot[1] = -1; }
}

// ---- windows

void FZombiePaths::SetHatches(TArray<FHatch>&& In)
{
	Hatches = MoveTemp(In);
	for (FSpot& S : Spots) { S.bLinked = false; }      // they are tried when the squares by them are looked at
	HatchesIn.Reset();
	HatchWays.Reset();
	HatchAt.Reset();
	for (int32 I = 0; I < Hatches.Num(); ++I) { HatchesIn.FindOrAdd(FIntPoint(FMath::FloorToInt32(Hatches[I].Mid.X / 100.0), FMath::FloorToInt32(Hatches[I].Mid.Y / 100.0))).Add(I); }
}

void FZombiePaths::TryHatches(const FVector& Near)
{
	if (HatchesIn.Num() == 0) { return; }
	const FIntPoint C(FMath::FloorToInt32(Near.X / 100.0), FMath::FloorToInt32(Near.Y / 100.0));
	for (int32 Dx = -1; Dx <= 1; ++Dx)
	{
		for (int32 Dy = -1; Dy <= 1; ++Dy)
		{
			const auto* In = HatchesIn.Find(C + FIntPoint(Dx, Dy));
			if (!In) { continue; }
			for (const int32 I : *In) { if (!Hatches[I].bTried && FMath::Abs(Hatches[I].Mid.Z - Near.Z) < 260.0) { TryHatch(I); } }
		}
	}
}

/** A place to stand on both sides, not too far below the sill, with a wall under it and nothing in the opening but the glass. */
void FZombiePaths::TryHatch(int32 I)
{
	FHatch& H = Hatches[I];
	H.bTried = true;
	TGuardValue<bool> Past(bPastBlocks, true);      // furniture before it can be shoved away
	H.Spot[0] = H.Spot[1] = -1;
	H.bShut = IsShut && IsShut(H.Id);
	const FVector Side(-H.Normal.Y, H.Normal.X, 0.0);
	for (int32 K = 0; K < 2; ++K)
	{
		const FVector Out = H.Normal * (K == 0 ? 1.0 : -1.0);
		for (const double Off : { 60.0, 75.0, 90.0, 48.0 })
		{
			const FVector P = H.Mid + Out * Off;
			double Z = 0.0;
			if (!Floor(FVector2D(P), H.Mid.Z + 25.0, H.Mid.Z - HighestSill, Z) || H.Mid.Z - Z < 30.0) { continue; }
			const int32 S = Nearest(FVector(P.X, P.Y, Z));
			if (S < 0) { continue; }
			const FVector D = Spots[S].At - H.Mid;
			const double Far = FVector::DotProduct(D, Out);
			if (Far < 30.0 || Far > 115.0 || FMath::Abs(FVector::DotProduct(D, Side)) > FMath::Min(H.Half - 12.0, 45.0) || -D.Z < 30.0 || -D.Z > HighestSill) { continue; }
			H.Spot[K] = S;
			H.Ends[K] = Spots[S].At;
			break;
		}
		if (H.Spot[K] < 0) { H.Spot[0] = -1; return; }
	}
	FCollisionObjectQueryParams Built(ECC_WorldStatic);
	FHitResult Hit;
	const FVector Low(0, 0, -18.0), High(0, 0, 60.0), Off = H.Normal * 48.0;
	const bool bWall = World->LineTraceSingleByObjectType(Hit, H.Mid + Off + Low, H.Mid - Off + Low, Built, Query());
	const bool bFree = H.bShut || !World->SweepSingleByObjectType(Hit, H.Mid + Off + High, H.Mid - Off + High, FQuat::Identity, Built, FCollisionShape::MakeSphere(22.0f), Query());
	if (!bWall || !bFree) { H.Spot[0] = H.Spot[1] = -1; return; }
	HatchWays.Add(I);
	HatchAt.Add(H.Spot[0], I);
	HatchAt.Add(H.Spot[1], I);
}

void FZombiePaths::Opened(int32 Id) { for (FHatch& H : Hatches) { if (H.Id == Id) { H.bShut = false; } } }

double FZombiePaths::HatchCost(int32 I, bool bWithBoards) const
{
	const FHatch& H = Hatches[I];
	const FVector Off = H.Normal * 45.0, Up(0, 0, 40.0);
	return FVector::Dist(H.Ends[0], H.Ends[1]) + 150.0 + (H.bShut ? GlassCost : 0.0) + (bWithBoards ? TollBetween(H.Mid + Off + Up, H.Mid - Off + Up) : 0.0);
}

int32 FZombiePaths::HatchTo(const FVector& Here, const FVector& To, int32& OutSide) const
{
	for (const int32 I : HatchWays)
	{
		const FHatch& H = Hatches[I];
		for (int32 K = 0; K < 2; ++K)
		{
			if (FVector::DistSquared(H.Ends[1 - K], To) > 25.0 || FVector::DistSquared2D(H.Ends[K], Here) > FMath::Square(170.0) || FMath::Abs(H.Ends[K].Z - Here.Z) > 60.0) { continue; }
			if (FVector::DotProduct(Here - H.Mid, H.Normal) * (K == 0 ? 1.0 : -1.0) < 0.0) { continue; }      // it is through already
			OutSide = K;
			return I;
		}
	}
	return -1;
}

void FZombiePaths::HatchesNear(const FVector& Here, double Far, TArray<TPair<int32, int32>>& Out) const
{
	Out.Reset();
	for (const int32 I : HatchWays)
	{
		const FHatch& H = Hatches[I];
		const int32 K = FVector::DotProduct(Here - H.Mid, H.Normal) > 0.0 ? 0 : 1;
		if (FMath::Abs(H.Ends[K].Z - Here.Z) < 90.0 && FVector::DistSquared2D(H.Ends[K], Here) < FMath::Square(Far)) { Out.Emplace(I, K); }
	}
}

bool FZombiePaths::Hold(int32 I, const UObject* Who, double Now)
{
	FHatch& H = Hatches[I];
	if (H.By.Get() != Who && H.By.IsValid() && Now < H.HeldUntil) { return false; }
	H.By = Who;
	H.HeldUntil = Now + 0.4;
	return true;
}

int32 FZombiePaths::OthersFor(int32 I, const UObject* Who, double Now)
{
	int32 N = 0;
	for (auto It = Hatches[I].Bound.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid() || It.Value() < Now) { It.RemoveCurrent(); }
		else if (It.Key().Get() != Who) { ++N; }
	}
	return N;
}

int32 FZombiePaths::Touch(const FBox& Box)
{
	const FBox B(Box.Min - FVector(70, 70, 260), Box.Max + FVector(70, 70, 120));
	ForgetDrops(&B);
	int32 N = 0;
	for (FSpot& S : Spots) { if (S.bLinked && B.IsInside(S.At)) { S.bLinked = false; ++N; } }
	for (int32 I = 0; I < Hatches.Num(); ++I)
	{
		FHatch& H = Hatches[I];
		if (!H.bTried || !B.ExpandBy(FVector(80, 80, 0)).IsInside(H.Mid)) { continue; }
		HatchWays.Remove(I);
		for (const int32 S : H.Spot) { if (S >= 0) { HatchAt.Remove(S, I); } }
		TryHatch(I);
	}
	return N;
}

FCollisionQueryParams FZombiePaths::Query() const
{
	FCollisionQueryParams Q(TEXT("ZombiePaths"), false);
	for (const auto& C : Ignored) { if (C.IsValid()) { Q.AddIgnoredComponent(C.Get()); } }
	return Q;
}

/** The highest floor between Top and Bottom that is flat enough to stand on. */
bool FZombiePaths::Floor(const FVector2D& At, double Top, double Bottom, double& OutZ) const
{
	const UWorld* W = World.Get();
	if (!W) { return false; }
	FHitResult H;
	// A ball, so the gap between two boards or treads is not a hole. Things that are not built (people, carts) are not asked about.
	constexpr double Ball = 8.0;
	FCollisionObjectQueryParams Built(ECC_WorldStatic);
	Built.AddObjectTypesToQuery(ECC_WorldDynamic);
	if (!W->SweepSingleByObjectType(H, FVector(At, Top + Ball), FVector(At, Bottom + Ball), FQuat::Identity, Built, FCollisionShape::MakeSphere(Ball), Query()) || H.bStartPenetrating) { return false; }
	OutZ = H.Location.Z - Ball;
	// The edge of a board gives a slanted normal to a ball; the face it belongs to tells the slope.
	return H.ImpactNormal.Z > 0.64 || H.Normal.Z > 0.5;
}

bool FZombiePaths::Clear(const FVector& A, const FVector& B) const
{
	const UWorld* W = World.Get();
	if (!W) { return false; }
	// From above what it can step over up to its head.
	const double Half = (Tall - StepUp) * 0.5;
	const double Z = FMath::Max(A.Z, B.Z) + StepUp + Half;
	FCollisionObjectQueryParams Built(ECC_WorldStatic);
	Built.AddObjectTypesToQuery(ECC_WorldDynamic);
	FHitResult H;
	return !W->SweepSingleByObjectType(H, FVector(A.X, A.Y, Z), FVector(B.X, B.Y, Z + 0.1), FQuat::Identity, Built, FCollisionShape::MakeCapsule(Radius, Half), Query());
}

int32 FZombiePaths::SpotFor(const FIntPoint& Square, double Z)
{
	auto& Column = Columns.FindOrAdd(Square);
	for (const int32 I : Column) { if (FMath::Abs(Spots[I].At.Z - Z) < 12.0) { return I; } }
	const int32 I = Spots.AddDefaulted();
	Spots[I].At = FVector(Square.X * Cell, Square.Y * Cell, Z);
	Spots[I].Square = Square;
	Column.Add(I);
	return I;
}

int32 FZombiePaths::Nearest(const FVector& Feet)
{
	for (const FBlock& B : Blocks)      // on top of something high, a refrigerator: the floor it stands on
	{
		const double Over = Feet.Z - B.Mid.Z - B.High;
		if (B.High < 100.0 || FMath::Abs(Over) > 30.0) { continue; }
		const FVector2D L = FVector2D(Feet - B.Mid).GetRotated(-B.Yaw);
		if (FMath::Abs(L.X) < B.Half.X + Radius && FMath::Abs(L.Y) < B.Half.Y + Radius) { return Nearest(FVector(Feet.X, Feet.Y, B.Mid.Z + 2.0)); }
	}
	const FIntPoint C = SquareOf(Feet);
	FCollisionObjectQueryParams Built(ECC_WorldStatic);
	Built.AddObjectTypesToQuery(ECC_WorldDynamic);
	int32 Found = -1;
	double BestD = 1e9;
	for (int32 Dx = -2; Dx <= 2; ++Dx)
	{
		for (int32 Dy = -2; Dy <= 2; ++Dy)
		{
			const FIntPoint S = C + FIntPoint(Dx, Dy);
			const FVector2D At(S.X * Cell, S.Y * Cell);
			double D = FVector2D::Distance(At, FVector2D(Feet));
			double Z = 0.0;
			if (D >= BestD || !Floor(At, Feet.Z + StepUp, Feet.Z - 120.0, Z)) { continue; }
			const FVector P(At, Z);
			if (!Clear(P, P)) { continue; }
			if (Blocks.Num() > 0)      // beside furniture, not in it and not on its other side
			{
				if (BlockOver(P, Radius) >= 0) { D += 1000.0; }
				else { for (const double K : { 0.35, 0.65 }) { if (BlockOver(FMath::Lerp(Feet, P, K), -3.0) >= 0) { D += 1000.0; break; } } }
				if (D >= BestD) { continue; }
			}
			// Not one on the other side of a wall.
			FHitResult H;
			if (World->LineTraceSingleByObjectType(H, Feet + FVector(0, 0, 70), P + FVector(0, 0, 70), Built, Query())) { continue; }
			BestD = D;
			Found = SpotFor(S, Z);
		}
	}
	return Found;
}

const int32* FZombiePaths::Links(int32 I)
{
	if (!Spots[I].bLinked)
	{
		if (HatchesIn.Num() > 0) { const FVector Here = Spots[I].At; TryHatches(Here); }
		int32 L[8];
		const FVector A = Spots[I].At;
		const FIntPoint S = Spots[I].Square;
		for (int32 K = 0; K < 8; ++K)
		{
			L[K] = -1;
			// A corner is cut only where both squares beside it are free.
			if (K >= 4 && (L[K - 4] < 0 || L[(K - 3) % 4] < 0)) { continue; }
			const FIntPoint N = S + Around[K];
			double Z = 0.0;
			if (!Floor(FVector2D(N.X * Cell, N.Y * Cell), A.Z + StepUp + 5.0, A.Z - StepDown, Z) || Z > A.Z + StepUp) { continue; }
			if (Clear(A, FVector(N.X * Cell, N.Y * Cell, Z))) { L[K] = SpotFor(N, Z); }
		}
		FMemory::Memcpy(Spots[I].Link, L, sizeof(L));
		Spots[I].bLinked = true;
	}
	return Spots[I].Link;
}

double FZombiePaths::Guess(int32 I) const
{
	if (End < 0) { return 0.0; }
	const FVector D = Spots[End].At - Spots[I].At;
	const double X = FMath::Abs(D.X), Y = FMath::Abs(D.Y);
	return 1.1 * (FMath::Max(X, Y) + 0.4142 * FMath::Min(X, Y)) + 1.5 * FMath::Abs(D.Z);
}

void FZombiePaths::Begin(int32 From, int32 Goal, double MaxCost, int32 MaxSpots, bool bBack)
{
	LookDown();
	bBackward = bBack;
	Open.Reset();
	bReached = false;
	bSearching = Spots.IsValidIndex(From);
	Start = Best = From;
	End = Goal;
	Farthest = MaxCost;
	Limit = MaxSpots;
	Looked = 0;
	++Mark;
	if (!bSearching) { return; }
	FSpot& S = Spots[From];
	S.Mark = Mark;
	S.Cost = S.Walk = 0.0;
	S.From = -1;
	S.bClosed = false;
	Open.HeapPush(FOpen{ Guess(From), From });
}

bool FZombiePaths::Step(double BudgetMs)
{
	if (!bSearching) { return true; }
	const double From = FPlatformTime::Seconds(), Until = From + BudgetMs * 0.001;
	ON_SCOPE_EXIT { LastMs = (FPlatformTime::Seconds() - From) * 1000.0; };
	int32 Count = 0;
	while (Open.Num() > 0)
	{
		if ((++Count & 7) == 0 && FPlatformTime::Seconds() > Until) { return false; }
		FOpen O;
		Open.HeapPop(O, EAllowShrinking::No);
		if (Spots[O.Spot].bClosed) { continue; }
		Spots[O.Spot].bClosed = true;
		if (End >= 0 && Guess(O.Spot) < Guess(Best)) { Best = O.Spot; }
		if (O.Spot == End) { Best = End; bReached = true; break; }
		if (++Looked > Limit) { break; }
		if (DropFrom.Num() > 0) { StepDrops(O.Spot); }
		const int32* Link = Links(O.Spot);   // may add spots: no references across this
		int32 To[8];
		FMemory::Memcpy(To, Link, sizeof(To));
		const double Here = Spots[O.Spot].Cost, Walked = Spots[O.Spot].Walk;
		const FVector A = Spots[O.Spot].At;
		for (const int32 N : To)
		{
			if (N < 0) { continue; }
			FSpot& S = Spots[N];
			if (bBackward && A.Z - S.At.Z > StepUp) { continue; }
			const double Far = FVector::Dist(A, S.At), Cost = Here + Far + TollBetween(A, S.At) + TollInto(O.Spot, N);
			if (Walked + Far > Farthest || (S.Mark == Mark && Cost >= S.Cost - 0.01)) { continue; }
			S.Mark = Mark;
			S.Walk = Walked + Far;
			S.Cost = Cost;
			S.From = O.Spot;
			S.bClosed = false;
			Open.HeapPush(FOpen{ Cost + Guess(N), N });
		}
		if (HatchAt.Num() == 0) { continue; }
		for (auto It = HatchAt.CreateConstKeyIterator(O.Spot); It; ++It)      // over a sill
		{
			const FHatch& H = Hatches[It.Value()];
			const int32 N = H.Spot[0] == O.Spot ? H.Spot[1] : H.Spot[0];
			FSpot& S = Spots[N];
			const double Far = HatchCost(It.Value(), false), Cost = Here + HatchCost(It.Value(), true) + TollInto(O.Spot, N);
			if (Walked + Far > Farthest || (S.Mark == Mark && Cost >= S.Cost - 0.01)) { continue; }
			S.Mark = Mark;
			S.Walk = Walked + Far;
			S.Cost = Cost;
			S.From = O.Spot;
			S.bClosed = false;
			Open.HeapPush(FOpen{ Cost + Guess(N), N });
		}
	}
	bSearching = false;
	return true;
}

double FZombiePaths::CostTo(int32 I) const
{
	return Spots.IsValidIndex(I) && Spots[I].Mark == Mark ? Spots[I].Cost : TNumericLimits<double>::Max();
}

void FZombiePaths::Found(TArray<TPair<int32, double>>& Out) const
{
	Out.Reset();
	for (int32 I = 0; I < Spots.Num(); ++I) { if (Spots[I].Mark == Mark && Spots[I].bClosed) { Out.Emplace(I, Spots[I].Walk); } }
}

bool FZombiePaths::Straight(int32 A, int32 B)
{
	if (!Spots.IsValidIndex(A) || !Spots.IsValidIndex(B)) { return false; }
	int32 At = A;
	const FIntPoint Goal = Spots[B].Square, From = Spots[A].Square;
	const int32 N = FMath::Max(FMath::Abs(Goal.X - From.X), FMath::Abs(Goal.Y - From.Y));
	for (int32 K = 1; K <= N; ++K)
	{
		const FIntPoint Next(FMath::RoundToInt32(FMath::Lerp((double)From.X, (double)Goal.X, (double)K / N)), FMath::RoundToInt32(FMath::Lerp((double)From.Y, (double)Goal.Y, (double)K / N)));
		const int32 D = DirectionOf(Next - Spots[At].Square);
		const int32 To = D < 0 ? -1 : Links(At)[D];
		if (To < 0 || TollBetween(Spots[At].At, Spots[To].At) > 0.0 || TollInto(At, To) > 0.0) { return false; }
		At = To;
	}
	return At == B;
}

TArray<FVector> FZombiePaths::Path()
{
	TArray<int32> Way;
	for (int32 I = Best; Spots.IsValidIndex(I) && Way.Num() < 20000; I = Spots[I].From) { Way.Add(I); if (I == Start) { break; } }
	Algo::Reverse(Way);
	return Straighten(Way);
}

void FZombiePaths::Keep(FField& Out) const
{
	Out.Serial = Serial;
	Out.Goal = Start;
	Out.Next.SetNumUninitialized(Spots.Num());
	Out.Cost.SetNumUninitialized(Spots.Num());
	Out.Walk.SetNumUninitialized(Spots.Num());
	for (int32 I = 0; I < Spots.Num(); ++I)
	{
		const bool bIn = Spots[I].Mark == Mark && Spots[I].bClosed;
		Out.Next[I] = bIn ? Spots[I].From : -1;
		Out.Cost[I] = bIn ? (float)Spots[I].Cost : -1.0f;
		Out.Walk[I] = bIn ? (float)Spots[I].Walk : -1.0f;
	}
}

TArray<FVector> FZombiePaths::WayIn(const FField& Field, int32 From, int32 MaxSquares)
{
	TArray<int32> Way;
	if (IsCurrent(Field) && Field.Has(From))
	{
		for (int32 I = From; I >= 0 && Way.Num() <= MaxSquares; I = Field.Next[I]) { Way.Add(I); }
	}
	return Straighten(Way);
}

/** The corners of a way, leaving out what can be walked in a straight line. */
TArray<FVector> FZombiePaths::Straighten(const TArray<int32>& Way)
{
	TArray<FVector> Out;
	for (int32 I = 0; I + 1 < Way.Num();)
	{
		int32 J = I + 1;
		// Far ahead first, then nearer; a wall in between is found out quickly.
		for (int32 Leap = FMath::Min(48, Way.Num() - 1 - I); Leap > 1; Leap = Leap * 2 / 3)
		{
			if (Straight(Way[I], Way[I + Leap])) { J = I + Leap; break; }
		}
		FVector Through;
		if (DropBetween(Way[I], Way[J], Through)) { if (Out.Num() == 0) { Out.Add(Spots[Way[I]].At); } Out.Add(Through); }
		Out.Add(Spots[Way[J]].At);
		I = J;
	}
	return Out;
}

void FZombiePaths::Block(const FVector& Feet, const FVector& Toward)
{
	const int32 I = Nearest(Feet);
	if (I < 0) { return; }
	const FVector D = (Toward - Spots[I].At).GetSafeNormal2D();
	Links(I);
	for (int32 K = 0; K < 8; ++K)
	{
		if (FVector::DotProduct(D, FVector(Around[K].X, Around[K].Y, 0.0).GetSafeNormal()) <= 0.6) { continue; }
		const int32 N = Spots[I].Link[K];
		Spots[I].Link[K] = -1;
		if (N < 0) { continue; }
		const int32 Opposite = K < 4 ? (K + 2) % 4 : 4 + (K - 2) % 4;      // and the way back
		Links(N);
		if (Spots[N].Link[Opposite] == I) { Spots[N].Link[Opposite] = -1; }
	}
}
