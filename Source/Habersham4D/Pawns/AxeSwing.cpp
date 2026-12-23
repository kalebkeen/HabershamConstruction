#include "Pawns/AxeSwing.h"

namespace
{
	struct FAxeKey { double T; FVector At, Head, Blade; double Slide; FRotator Sway; };

	const FVector RestAt(41, 4, -31), RestHead(0.25, 0.42, 0.87), RestBlade(0.93, -0.30, -0.12);
	const FRotator Still(0, 0, 0);

	// Each goes back slowly, waits a moment at the top, and is at its fastest at the blow. FRotator is pitch, yaw, roll.
	const FAxeKey Right[] = {
		{ 0.00, RestAt, RestHead, RestBlade, 0.45, Still },
		{ 0.16, FVector(41, 12, -21), FVector(0.18, 0.58, 0.78), FVector(0.95, 0.05, -0.15), 0.58, FRotator(0.3, 1.8, 0.8) },
		{ 0.36, FVector(39, 20, -13), FVector(-0.06, 0.80, 0.60), FVector(0.95, 0.20, 0.05), 0.62, FRotator(0.6, 4.2, 2.2) },
		{ 0.45, FVector(38, 22, -12), FVector(-0.20, 0.82, 0.54), FVector(0.92, 0.30, 0.05), 0.55, FRotator(0.6, 4.6, 2.5) },
		{ 0.54, FVector(45, 17, -12), FVector(0.55, 0.78, 0.30), FVector(0.82, -0.55, -0.05), 0.20, FRotator(0.2, 2.2, 1.0) },
		{ 0.60, FVector(51, 3, -13), FVector(0.95, -0.06, 0.25), FVector(-0.05, -1.0, -0.05), 0.06, FRotator(0.0, 0.0, 0.0) },
		{ 0.67, FVector(47, -12, -15), FVector(0.45, -0.88, 0.12), FVector(-0.88, -0.45, 0.0), 0.04, FRotator(-1.0, -4.5, -2.6) },
		{ 0.80, FVector(41, -18, -18), FVector(0.05, -0.98, 0.18), FVector(-0.98, -0.05, 0.1), 0.08, FRotator(-1.2, -6.0, -3.2) },
		{ 1.02, FVector(40, -7, -28), FVector(0.25, -0.35, 0.88), FVector(0.70, -0.65, -0.35), 0.30, FRotator(-0.5, -2.0, -1.2) },
		{ 1.28, RestAt, RestHead, RestBlade, 0.45, Still } };
	const FAxeKey Left[] = {
		{ 0.00, RestAt, RestHead, RestBlade, 0.45, Still },
		{ 0.16, FVector(41, -5, -21), FVector(0.18, -0.25, 0.95), FVector(0.95, 0.05, -0.10), 0.52, FRotator(0.3, -1.8, -0.8) },
		{ 0.36, FVector(40, -16, -13), FVector(-0.05, -0.80, 0.60), FVector(0.95, -0.20, 0.05), 0.50, FRotator(0.6, -4.2, -2.2) },
		{ 0.45, FVector(39, -18, -12), FVector(-0.18, -0.83, 0.53), FVector(0.92, -0.30, 0.05), 0.45, FRotator(0.6, -4.6, -2.5) },
		{ 0.54, FVector(45, -13, -12), FVector(0.55, -0.78, 0.30), FVector(0.82, 0.55, -0.05), 0.20, FRotator(0.2, -2.2, -1.0) },
		{ 0.60, FVector(51, 1, -13), FVector(0.95, 0.04, 0.25), FVector(-0.05, 1.0, -0.05), 0.06, FRotator(0.0, 0.0, 0.0) },
		{ 0.67, FVector(47, 15, -14), FVector(0.45, 0.88, 0.14), FVector(-0.88, 0.45, 0.0), 0.04, FRotator(-1.0, 4.5, 2.6) },
		{ 0.80, FVector(41, 21, -17), FVector(0.05, 0.97, 0.22), FVector(-0.90, 0.05, 0.30), 0.10, FRotator(-1.2, 6.0, 3.2) },
		{ 1.02, FVector(40, 12, -27), FVector(0.15, 0.62, 0.78), FVector(0.55, 0.45, 0.45), 0.35, FRotator(-0.5, 2.0, 1.2) },
		{ 1.28, RestAt, RestHead, RestBlade, 0.45, Still } };
	const FAxeKey Over[] = {
		{ 0.00, RestAt, RestHead, RestBlade, 0.45, Still },
		{ 0.18, FVector(43, 6, -10), FVector(0.10, 0.22, 0.97), FVector(0.98, -0.05, 0.0), 0.62, FRotator(1.8, 0.3, 0.4) },
		{ 0.40, FVector(44, 5, 8), FVector(-0.36, 0.14, 0.92), FVector(0.92, 0.0, 0.36), 0.20, FRotator(5.0, 0.6, 0.8) },
		{ 0.51, FVector(43, 5, 11), FVector(-0.52, 0.12, 0.84), FVector(0.84, 0.0, 0.52), 0.10, FRotator(5.6, 0.6, 0.8) },
		{ 0.60, FVector(48, 3, 6), FVector(0.45, 0.04, 0.89), FVector(0.89, 0.0, -0.45), 0.08, FRotator(2.5, 0.2, 0.3) },
		{ 0.66, FVector(52, 1, -10), FVector(0.96, -0.01, 0.20), FVector(0.20, 0.0, -0.96), 0.06, FRotator(0.0, 0.0, 0.0) },
		{ 0.74, FVector(49, -1, -24), FVector(0.78, -0.08, -0.62), FVector(-0.62, 0.0, -0.78), 0.04, FRotator(-5.5, -0.8, -0.8) },
		{ 0.90, FVector(46, -2, -28), FVector(0.62, -0.16, -0.76), FVector(-0.76, 0.0, -0.62), 0.08, FRotator(-6.5, -1.0, -1.0) },
		{ 1.12, FVector(43, 1, -30), FVector(0.85, 0.20, 0.35), FVector(0.35, -0.2, -0.85), 0.25, FRotator(-2.0, -0.3, -0.3) },
		{ 1.36, RestAt, RestHead, RestBlade, 0.45, Still } };
	const FAxeKey Down[] = {       // from over the right shoulder down to the left
		{ 0.00, RestAt, RestHead, RestBlade, 0.45, Still },
		{ 0.17, FVector(42, 11, -15), FVector(0.12, 0.46, 0.88), FVector(0.98, 0.0, 0.0), 0.60, FRotator(1.2, 1.4, 0.8) },
		{ 0.38, FVector(42, 17, 1), FVector(-0.28, 0.50, 0.82), FVector(0.85, 0.10, 0.45), 0.30, FRotator(3.2, 3.2, 2.2) },
		{ 0.48, FVector(41, 19, 3), FVector(-0.42, 0.52, 0.74), FVector(0.78, 0.15, 0.58), 0.20, FRotator(3.6, 3.5, 2.5) },
		{ 0.57, FVector(46, 14, 1), FVector(0.48, 0.52, 0.70), FVector(0.72, -0.42, -0.55), 0.16, FRotator(1.4, 1.6, 1.0) },
		{ 0.63, FVector(52, 2, -12), FVector(0.95, -0.03, 0.23), FVector(0.14, -0.70, -0.70), 0.06, FRotator(0.0, 0.0, 0.0) },
		{ 0.70, FVector(48, -10, -21), FVector(0.60, -0.66, -0.45), FVector(-0.60, -0.60, -0.50), 0.04, FRotator(-3.6, -3.4, -2.6) },
		{ 0.85, FVector(43, -15, -24), FVector(0.25, -0.80, -0.55), FVector(-0.90, -0.20, -0.20), 0.08, FRotator(-4.4, -4.4, -3.2) },
		{ 1.07, FVector(41, -6, -29), FVector(0.50, -0.42, 0.70), FVector(0.55, -0.60, -0.55), 0.28, FRotator(-1.5, -1.5, -1.1) },
		{ 1.33, RestAt, RestHead, RestBlade, 0.45, Still } };

	TConstArrayView<FAxeKey> Keys(int32 S)
	{
		switch (S)
		{
		case HabershamAxe::FromLeft: return Left;
		case HabershamAxe::Overhead: return Over;
		case HabershamAxe::Slant: return Down;
		default: return Right;
		}
	}
	constexpr int32 LetGo = 3, Blow = 5;

	/** Through the keys without stopping at each: a smooth curve, its slope at a key taken from the keys beside it. */
	template <class T, class F>
	T Along(TConstArrayView<FAxeKey> K, double At, F Get)
	{
		At = FMath::Clamp(At, 0.0, K.Last().T);
		int32 I = 0;
		while (I + 2 < K.Num() && At > K[I + 1].T) { ++I; }
		const double L = K[I + 1].T - K[I].T, A = (At - K[I].T) / L;
		auto Slope = [&](int32 J) { return J == 0 || J == K.Num() - 1 ? (Get(K[0]) - Get(K[0])) : (Get(K[J + 1]) - Get(K[J - 1])) * (1.0 / (K[J + 1].T - K[J - 1].T)); };
		const double A2 = A * A, A3 = A2 * A;
		return Get(K[I]) * (2 * A3 - 3 * A2 + 1) + Slope(I) * (L * (A3 - 2 * A2 + A)) + Get(K[I + 1]) * (3 * A2 - 2 * A3) + Slope(I + 1) * (L * (A3 - A2));
	}

	FAxePose Tidy(FAxePose P)
	{
		P.Head = P.Head.GetSafeNormal(1e-6, FVector::UpVector);
		P.Blade = (P.Blade - P.Head * FVector::DotProduct(P.Blade, P.Head)).GetSafeNormal(1e-6, FVector::ForwardVector);
		return P;
	}
}

FQuat FAxePose::Turn() const { return FRotationMatrix::MakeFromZX(Head, -Blade).ToQuat(); }      // the model's blade is on its -x side

FAxePose FAxePose::Mix(const FAxePose& A, const FAxePose& B, double K)
{
	if (K >= 1.0) { return B; }
	FAxePose P;
	P.At = FMath::Lerp(A.At, B.At, K);
	const FQuat Q = FQuat::Slerp(A.Turn(), B.Turn(), K);
	P.Head = Q.GetAxisZ();
	P.Blade = -Q.GetAxisX();
	P.Slide = FMath::Lerp(A.Slide, B.Slide, K);
	return P;
}

double HabershamAxe::BlowAt(int32 S) { return Keys(S)[Blow].T; }
double HabershamAxe::LetGoAt(int32 S) { return Keys(S)[LetGo].T; }
double HabershamAxe::NextAt(int32 S) { return Keys(S)[Blow].T + 0.40; }
double HabershamAxe::Length(int32 S) { return Keys(S).Last().T; }
FAxePose HabershamAxe::Ready() { return At(FromRight, 0.0); }

FAxePose HabershamAxe::At(int32 S, double T)
{
	const TConstArrayView<FAxeKey> K = Keys(S);
	FAxePose P;
	P.At = Along<FVector>(K, T, [](const FAxeKey& X) { return X.At; });
	P.Head = Along<FVector>(K, T, [](const FAxeKey& X) { return X.Head; });
	P.Blade = Along<FVector>(K, T, [](const FAxeKey& X) { return X.Blade; });
	P.Slide = FMath::Clamp(Along<double>(K, T, [](const FAxeKey& X) { return X.Slide; }), 0.0, 1.0);
	return Tidy(P);
}

FAxePose HabershamAxe::Bitten(int32 S, double Since)
{
	FAxePose In = At(S, BlowAt(S));
	In.At += In.Blade * 5.0;                     // it goes in a little further than the point of the blow
	FAxePose Out = In;                           // worked loose: the handle is levered up and back
	Out.At += FVector(-13, 3, 4) - In.Blade * 7.0;
	Out.Head = (In.Head + FVector(-0.25, 0.05, 0.30)).GetSafeNormal();
	Out.Slide = 0.30;
	Out = Tidy(Out);
	constexpr double Held = 0.13, Loose = 0.30;
	if (Since < Held)
	{
		const double Rings = FMath::Exp(-Since * 26.0) * FMath::Sin(Since * 150.0);
		In.At += FVector(-1.2, 0.0, 1.6) * Rings;
		In.Head = (In.Head + FVector(0, 0, 0.05) * Rings).GetSafeNormal();
		return Tidy(In);
	}
	if (Since < Loose) { return FAxePose::Mix(In, Out, FMath::SmoothStep(0.0, 1.0, (Since - Held) / (Loose - Held))); }
	return FAxePose::Mix(Out, Ready(), FMath::SmoothStep(0.0, 1.0, FMath::Min(1.0, (Since - Loose) / (BittenFor - Loose))));
}

FRotator HabershamAxe::Sway(int32 S, double T)
{
	const FVector V = Along<FVector>(Keys(S), T, [](const FAxeKey& X) { return FVector(X.Sway.Pitch, X.Sway.Yaw, X.Sway.Roll); });
	return FRotator(V.X, V.Y, V.Z);
}
