#include "Pawns/WeaponWork.h"
#include "Pawns/Weapons.h"

namespace
{
	template <class T> struct TKey { float At; T V; };

	/** Between keys, easing in and out of each. */
	template <class T>
	T Along(std::initializer_list<TKey<T>> Keys, float At)
	{
		const TKey<T>* K = Keys.begin();
		const TKey<T>* Last = Keys.end() - 1;
		if (At <= K->At) { return K->V; }
		while (K != Last && At > (K + 1)->At) { ++K; }
		if (K == Last) { return K->V; }
		return FMath::Lerp(K->V, (K + 1)->V, FMath::SmoothStep(0.0f, 1.0f, (At - K->At) / ((K + 1)->At - K->At)));
	}
	float Num(std::initializer_list<TKey<float>> K, float At) { return Along<float>(K, At); }
	FVector Vec(std::initializer_list<TKey<FVector>> K, float At) { return Along<FVector>(K, At); }

	/** Turned about the gun's length, around a line through (y, z). */
	FTransform About(double Degrees, double Y, double Z)
	{
		const FVector P(0, Y, Z);
		return FTransform(FQuat::Identity, -P) * FTransform(FQuat(FVector::XAxisVector, FMath::DegreesToRadians(Degrees)), P);
	}

	const FVector Low(-30, -40, -115);        // a hand below the picture

	// ------------------------------------------------ revolver
	const FVector DrumAt(20.08, 0, 11.67);

	void Revolver(FGunAct& A, EWork Work, float T)
	{
		A.Left = { Low, FVector(0.8, 0.45, 0.4), FVector(-0.35, 0.35, 0.85), 1.0f };
		if (Work != EWork::Whole) { return; }
		A.Move = Vec({ { 0.0f, FVector::ZeroVector }, { 0.28f, FVector(-5, -6, 6) }, { 0.60f, FVector(-7, -7, 3) }, { 0.90f, FVector(-7, -7, 3) }, { 1.15f, FVector(0, -6, 6) }, { 2.0f, FVector(0, -6, 5) }, { 2.55f, FVector::ZeroVector } }, T);
		const FVector R = Vec({ { 0.0f, FVector::ZeroVector }, { 0.28f, FVector(18, 14, -14) }, { 0.60f, FVector(58, 12, -10) }, { 0.90f, FVector(56, 12, -10) }, { 1.15f, FVector(10, 18, 24) }, { 1.95f, FVector(10, 18, 22) },
			{ 2.08f, FVector(4, 16, 26) }, { 2.22f, FVector(6, 8, -8) }, { 2.55f, FVector::ZeroVector } }, T);
		A.Turn = FRotator(R.X, R.Y, R.Z);
		// The drum swings out to the left on its arm below.
		const float Out = Num({ { 0.18f, 0.0f }, { 0.36f, 1.0f }, { 1.97f, 1.0f }, { 2.08f, 0.0f } }, T);
		A.Part = About(98.0 * Out, 0.0, -6.0) * FTransform(FVector(0, 0, -1.5 * Out));
		const FTransform Drum = A.Part * FTransform(DrumAt);
		// The empties drop out of the back with the muzzle up; the new ones go in all at once.
		if (T < 1.0f)
		{
			A.bCases = T > 0.18f;
			const double Fall = FMath::Max(0.0f, T - 0.56f);
			A.CasesAt = FTransform(FRotator(0, 0, Fall * 160.0), FVector(-520.0 * Fall * Fall - 18.0 * Fall, 0, 0)) * Drum;
		}
		else if (T >= 1.60f && T < 2.10f) { A.bCases = true; A.CasesAt = Drum; }
		const FVector In = Vec({ { 0.95f, FVector(-34, -22, -46) }, { 1.30f, FVector(-15, 0, 0) }, { 1.56f, FVector(0, 0, 0) }, { 1.64f, FVector(0, 0, 0) }, { 1.76f, FVector(-9, -2, -2) }, { 1.98f, FVector(-34, -22, -46) } }, T);
		if (T > 0.92f && T < 1.98f)
		{
			A.Item = EGunItem::Loader;
			A.ItemAt = FTransform(FQuat::Identity, In, FVector(T > 1.62f ? 0.35 : 1.0, 1, 1)) * FTransform(Drum.GetTranslation());
			A.Left.At = A.ItemAt.GetTranslation() + FVector(-10, -6, -7);
			A.Left.Fingers = FVector(0.80, 0.42, 0.42);
			A.Left.Palm = FVector(-0.45, 0.80, 0.40);
		}
	}

	// ------------------------------------------------ shotgun
	const FHandAt OnPump = { FVector(60, 0, 9), FVector(0.62, 0.74, -0.26), FVector(-0.2, 0.42, 0.88), 1.0f };
	const FVector ShellLow(12, -34, -40);
	const FVector ShotgunMove(-3, -4, 5), ShotgunTurn(16, -8, 40);

	void Shotgun(FGunAct& A, EWork Work, float T)
	{
		A.Left = OnPump;
		auto Tipped = [&](float K) { A.Move = ShotgunMove * K; A.Turn = FRotator(ShotgunTurn.X, ShotgunTurn.Y, ShotgunTurn.Z) * K; };
		const FVector F(0.72, 0.25, 0.62), P(-0.55, 0.40, 0.72);
		switch (Work)
		{
		case EWork::Cycle:
		{
			const float Back = Num({ { 0.04f, 0.0f }, { 0.17f, 1.0f }, { 0.25f, 1.0f }, { 0.39f, 0.0f } }, T);
			A.Part = FTransform(FVector(-14.0 * Back, 0, 0));
			A.Left.At.X -= 14.0 * Back;
			A.Move = FVector(-1.6, -0.6, 0.6) * Back;
			A.Turn = FRotator(3.5, -1.5, 5.0) * Back;
			break;
		}
		case EWork::Open:
		{
			const float K = Num({ { 0.0f, 0.0f }, { 0.32f, 1.0f } }, T);
			Tipped(K);
			A.Left.At = Vec({ { 0.02f, OnPump.At }, { 0.34f, ShellLow } }, T);
			A.Left.Fingers = FMath::Lerp(OnPump.Fingers, F, (double)K);
			A.Left.Palm = FMath::Lerp(OnPump.Palm, P, (double)K);
			break;
		}
		case EWork::One:
		{
			// Up to the port underneath, and pushed in forward.
			Tipped(1.0f);
			const float Push = Num({ { 0.24f, 0.0f }, { 0.33f, 1.0f }, { 0.42f, 0.0f } }, T);
			A.Move += FVector(0.8, 0.3, 0.7) * Push;
			A.Turn.Pitch += 1.5 * Push;
			const FVector S = Vec({ { 0.0f, ShellLow }, { 0.20f, FVector(24, -2, 3) }, { 0.33f, FVector(37, 0, 11) }, { 0.50f, ShellLow } }, T);
			A.Left.At = S + FVector(-9, -3, -6);
			A.Left.Fingers = F;
			A.Left.Palm = P;
			if (T < 0.335f) { A.Item = EGunItem::Shell; A.ItemAt = FTransform(FRotator(Num({ { 0.16f, 28.0f }, { 0.32f, 6.0f } }, T), 0, 0), S); }
			break;
		}
		case EWork::Close:
		{
			const float K = Num({ { 0.0f, 1.0f }, { 0.28f, 0.0f } }, T);
			Tipped(K);
			A.Left.At = Vec({ { 0.0f, ShellLow }, { 0.24f, OnPump.At } }, T);
			A.Left.Fingers = FMath::Lerp(OnPump.Fingers, F, (double)K);
			A.Left.Palm = FMath::Lerp(OnPump.Palm, P, (double)K);
			break;
		}
		default: break;
		}
	}

	// ------------------------------------------------ rifle
	const FVector MagGrip(47, -1, -5);

	void Rifle(FGunAct& A, EWork Work, float T, bool bEmpty)
	{
		A.Left = { MagGrip, FVector(0.60, 0.35, 0.70), FVector(-0.40, 0.88, -0.10), 0.0f };
		if (Work != EWork::Whole) { return; }
		const float Tail = bEmpty ? 0.72f : 0.0f;
		A.Move = FVector(-4, -4, 5) * Num({ { 0.0f, 0.0f }, { 0.30f, 1.0f }, { 1.80f + Tail, 1.0f }, { 2.38f + Tail, 0.0f } }, T);
		const FVector Tip(15, -9, 26), Over(8, 6, -16);
		const FVector R = bEmpty ? Vec({ { 0.0f, FVector::ZeroVector }, { 0.30f, Tip }, { 1.52f, Tip }, { 1.85f, Over }, { 2.45f, Over }, { 3.08f, FVector::ZeroVector } }, T)
			: Vec({ { 0.0f, FVector::ZeroVector }, { 0.30f, Tip }, { 1.72f, Tip }, { 2.38f, FVector::ZeroVector } }, T);
		A.Turn = FRotator(R.X, R.Y, R.Z);
		// Knocked home.
		const float Knock = Num({ { 1.38f, 0.0f }, { 1.45f, 1.0f }, { 1.60f, 0.0f } }, T);
		A.Move.Z += 1.3 * Knock;
		A.Turn.Pitch += 2.5 * Knock;
		A.Left.Weight = Num({ { 0.02f, 0.0f }, { 0.30f, 1.0f }, { 1.58f, 1.0f }, { 1.92f, 0.0f } }, T);
		const FVector Off = Vec({ { 0.40f, FVector::ZeroVector }, { 0.54f, FVector(3, -1, -13) }, { 0.78f, FVector(-24, -30, -62) }, { 0.90f, FVector(-24, -30, -62) }, { 1.20f, FVector(3, -1, -15) }, { 1.44f, FVector::ZeroVector } }, T);
		A.Left.At = MagGrip + Off;
		A.Part = FTransform(FRotator(Num({ { 0.36f, 0.0f }, { 0.50f, 14.0f }, { 1.20f, 14.0f }, { 1.42f, 0.0f } }, T), 0, 0), Off);
		if (bEmpty)
		{
			// The handle on the right side, pulled back and let go.
			const float Back = Num({ { 2.02f, 0.0f }, { 2.17f, 1.0f }, { 2.21f, 1.0f }, { 2.26f, 0.0f } }, T), Hand = Num({ { 2.02f, 0.0f }, { 2.17f, 1.0f }, { 2.24f, 1.0f }, { 2.34f, 0.75f } }, T);
			A.Bolt = FTransform(FVector(-13.0 * Back, 0, 0));
			A.Right = { FVector(20.0 - 13.0 * Hand, 8.5, 24.0), FVector(0.55, -0.45, 0.70), FVector(-0.45, -0.85, -0.20), Num({ { 1.70f, 0.0f }, { 1.98f, 1.0f }, { 2.24f, 1.0f }, { 2.52f, 0.0f } }, T) };
		}
	}

	// ------------------------------------------------ sniper rifle
	const FVector Knob(8.5, 12.5, 6.0);
	constexpr double BoltZ = 12.2;
	const FVector RoundLow(10, -36, -34);

	void Bolt(FGunAct& A, float Up, float Back)
	{
		A.Bolt = About(62.0 * Up, 0.0, BoltZ) * FTransform(FVector(-10.0 * Back, 0, 0));
		A.Right.At = A.Bolt.TransformPosition(Knob);
		A.Right.Fingers = FVector(0.60, -0.40, 0.70);
		A.Right.Palm = FVector(-0.20, -0.92, -0.30);
	}

	void Sniper(FGunAct& A, EWork Work, float T)
	{
		Bolt(A, 0.0f, 0.0f);
		A.Left = { RoundLow, FVector(0.62, 0.48, 0.60), FVector(-0.35, 0.85, -0.30), 0.0f };
		auto Tipped = [&](float K) { A.Move = FVector(3, -8, 1) * K; A.Turn = FRotator(5.0, 7.0, -18.0) * K; };
		switch (Work)
		{
		case EWork::Cycle:
		{
			Tipped(0.75f * Num({ { 0.0f, 0.0f }, { 0.22f, 1.0f }, { 0.70f, 1.0f }, { 0.95f, 0.0f } }, T));
			const float Back = Num({ { 0.27f, 0.0f }, { 0.39f, 1.0f }, { 0.46f, 1.0f }, { 0.60f, 0.0f } }, T);
			A.Move += FVector(-1.4, 0, 0.4) * Back;
			A.Turn.Pitch += 2.0 * Back;
			Bolt(A, Num({ { 0.15f, 0.0f }, { 0.27f, 1.0f }, { 0.60f, 1.0f }, { 0.70f, 0.0f } }, T), Back);
			A.Right.Weight = Num({ { 0.0f, 0.0f }, { 0.15f, 1.0f }, { 0.71f, 1.0f }, { 0.92f, 0.0f } }, T);
			break;
		}
		case EWork::Open:
			Tipped(Num({ { 0.0f, 0.0f }, { 0.30f, 1.0f } }, T));
			Bolt(A, Num({ { 0.17f, 0.0f }, { 0.29f, 1.0f } }, T), Num({ { 0.29f, 0.0f }, { 0.42f, 1.0f } }, T));
			A.Right.Weight = Num({ { 0.0f, 0.0f }, { 0.17f, 1.0f } }, T);
			A.Left.Weight = Num({ { 0.05f, 0.0f }, { 0.45f, 1.0f } }, T);
			break;
		case EWork::One:
		{
			Tipped(1.0f);
			Bolt(A, 1.0f, 1.0f);
			A.Right.Weight = A.Left.Weight = 1.0f;
			const FVector R = Vec({ { 0.0f, RoundLow }, { 0.18f, FVector(21, -8, 16) }, { 0.27f, FVector(22, 0, 11.5) }, { 0.42f, RoundLow } }, T);
			A.Left.At = R + FVector(-1, -2, 2.5);
			A.Turn.Roll += 2.5 * Num({ { 0.18f, 0.0f }, { 0.27f, 1.0f }, { 0.38f, 0.0f } }, T);
			if (T < 0.28f) { A.Item = EGunItem::Round; A.ItemAt = FTransform(R); }
			break;
		}
		case EWork::Close:
			Tipped(Num({ { 0.22f, 1.0f }, { 0.60f, 0.0f } }, T));
			Bolt(A, Num({ { 0.18f, 1.0f }, { 0.29f, 0.0f } }, T), Num({ { 0.03f, 1.0f }, { 0.17f, 0.0f } }, T));
			A.Right.Weight = Num({ { 0.30f, 1.0f }, { 0.56f, 0.0f } }, T);
			A.Left.Weight = Num({ { 0.05f, 1.0f }, { 0.45f, 0.0f } }, T);
			break;
		default: break;
		}
	}
}

FGunAct FGunAct::Mix(const FGunAct& A, const FGunAct& B, float K)
{
	if (K <= 0.0f) { return A; }
	if (K >= 1.0f) { return B; }
	FGunAct M = B;
	auto Hand = [K](const FHandAt& X, const FHandAt& Y)
	{
		// From nowhere it does not come sliding over: it is taken from where it goes.
		FHandAt H = Y;
		H.Weight = FMath::Lerp(X.Weight, Y.Weight, K);
		if (X.Weight > 0.0f && Y.Weight > 0.0f) { H.At = FMath::Lerp(X.At, Y.At, (double)K); H.Fingers = FMath::Lerp(X.Fingers, Y.Fingers, (double)K); H.Palm = FMath::Lerp(X.Palm, Y.Palm, (double)K); }
		else if (X.Weight > 0.0f) { H.At = X.At; H.Fingers = X.Fingers; H.Palm = X.Palm; }
		return H;
	};
	M.Move = FMath::Lerp(A.Move, B.Move, (double)K);
	M.Turn = FMath::Lerp(A.Turn, B.Turn, K);
	M.Left = Hand(A.Left, B.Left);
	M.Right = Hand(A.Right, B.Right);
	M.Part.Blend(A.Part, B.Part, K);
	M.Bolt.Blend(A.Bolt, B.Bolt, K);
	return M;
}

bool HabershamGunWork::ByOnes(int32 Kind) { return Kind == UHabershamWeapons::Shotgun || Kind == UHabershamWeapons::Sniper; }

float HabershamGunWork::Length(int32 Kind, EWork Work, bool bEmpty)
{
	const bool bShotgun = Kind == UHabershamWeapons::Shotgun;
	switch (Work)
	{
	case EWork::Cycle: return bShotgun ? 0.44f : 0.95f;
	case EWork::Whole: return Kind == UHabershamWeapons::Rifle ? (bEmpty ? 3.15f : 2.45f) : 2.60f;
	case EWork::Open: return bShotgun ? 0.35f : 0.46f;
	case EWork::One: return bShotgun ? 0.50f : 0.42f;
	case EWork::Close: return bShotgun ? 0.28f : 0.62f;
	default: return 0.0f;
	}
}

FGunAct HabershamGunWork::At(int32 Kind, EWork Work, float T, bool bEmpty)
{
	FGunAct A;
	switch (Kind)
	{
	case UHabershamWeapons::Revolver: Revolver(A, Work, T); break;
	case UHabershamWeapons::Shotgun: Shotgun(A, Work, T); break;
	case UHabershamWeapons::Rifle: Rifle(A, Work, T, bEmpty); break;
	case UHabershamWeapons::Sniper: Sniper(A, Work, T); break;
	default: break;
	}
	return A;
}

TConstArrayView<FGunEvent> HabershamGunWork::Events(int32 Kind, EWork Work, bool bEmpty)
{
	const TCHAR* Out = TEXT("SW_ReloadOut");
	const TCHAR* In = TEXT("SW_ReloadIn");
	const TCHAR* Pump = TEXT("SW_Pump");
	const TCHAR* Click = TEXT("SW_Dry");
	static const TArray<FGunEvent> Rev = { { 0.20f, FGunEvent::Sound, Click, 0.6f, 0.8f }, { 0.64f, FGunEvent::Sound, Out, 0.6f, 1.25f }, { 1.52f, FGunEvent::Sound, In, 0.6f, 1.2f }, { 1.58f, FGunEvent::Load }, { 2.05f, FGunEvent::Sound, In, 0.75f, 0.85f } };
	static const TArray<FGunEvent> Mag = { { 0.40f, FGunEvent::Sound, Out, 0.75f, 1.0f }, { 1.40f, FGunEvent::Sound, In, 0.8f, 1.0f }, { 1.44f, FGunEvent::Load } };
	static const TArray<FGunEvent> MagEmpty = { { 0.40f, FGunEvent::Sound, Out, 0.75f, 1.0f }, { 1.40f, FGunEvent::Sound, In, 0.8f, 1.0f }, { 2.04f, FGunEvent::Sound, Pump, 0.65f, 1.35f }, { 2.24f, FGunEvent::Load } };
	static const TArray<FGunEvent> PumpAct = { { 0.05f, FGunEvent::Sound, Pump, 0.7f, 1.0f }, { 0.17f, FGunEvent::Eject } };
	static const TArray<FGunEvent> BoltAct = { { 0.16f, FGunEvent::Sound, Click, 0.45f, 0.75f }, { 0.28f, FGunEvent::Sound, Pump, 0.65f, 0.95f }, { 0.39f, FGunEvent::Eject } };
	static const TArray<FGunEvent> BoltOpen = { { 0.17f, FGunEvent::Sound, Click, 0.45f, 0.75f }, { 0.30f, FGunEvent::Sound, Out, 0.65f, 0.9f } };
	static const TArray<FGunEvent> Shell = { { 0.27f, FGunEvent::Sound, In, 0.5f, 1.3f }, { 0.33f, FGunEvent::Load } };
	static const TArray<FGunEvent> Cartridge = { { 0.23f, FGunEvent::Sound, In, 0.45f, 1.5f }, { 0.27f, FGunEvent::Load } };
	static const TArray<FGunEvent> BoltShut = { { 0.04f, FGunEvent::Sound, Pump, 0.65f, 1.0f } };
	const bool bShotgun = Kind == UHabershamWeapons::Shotgun;
	switch (Work)
	{
	case EWork::Cycle: return bShotgun ? PumpAct : BoltAct;
	case EWork::Whole: return Kind == UHabershamWeapons::Revolver ? Rev : bEmpty ? MagEmpty : Mag;
	case EWork::Open: return bShotgun ? TConstArrayView<FGunEvent>() : BoltOpen;
	case EWork::One: return bShotgun ? Shell : Cartridge;
	case EWork::Close: return bShotgun ? TConstArrayView<FGunEvent>() : BoltShut;
	default: return {};
	}
}
