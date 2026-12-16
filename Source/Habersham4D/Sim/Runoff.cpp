#include "Sim/Runoff.h"
#include "Async/ParallelFor.h"
#include <cmath>

namespace
{
	constexpr double G = 9.81;
	constexpr double PavedN = 0.015;    // Manning's n, asphalt and concrete
	constexpr double GrassN = 0.05;     // short grass and bare graded soil at shallow depth
}

void FRunoff::Setup(int32 InNx, int32 InNz, double InCell, const FVector2D& InOrigin)
{
	Nx = InNx; Nz = InNz; Cell = InCell; Origin = InOrigin;
	const int32 N = Nx * Nz;
	Ground.SetNumZeroed(N);
	Blocked.SetNumZeroed(N);
	Paved.SetNumZeroed(N);
	SillX.Init(-1e9f, N);
	SillZ.Init(-1e9f, N);
	Clear();
}

void FRunoff::Clear()
{
	const int32 N = Nx * Nz;
	Depth.Init(0.0f, N);
	Qx.Init(0.0f, N);
	Qz.Init(0.0f, N);
	RainM3 = SoakedM3 = DrainedM3 = LeftM3 = StormSeconds = 0.0;
	for (FInlet& I : Inlets) { I.TakenM3 = I.FullSeconds = 0.0; }
}

int32 FRunoff::CellAt(double X, double Z) const
{
	const int32 I = FMath::RoundToInt((X - Origin.X) / Cell), J = FMath::RoundToInt((Z - Origin.Y) / Cell);
	return I < 0 || J < 0 || I >= Nx || J >= Nz ? -1 : J * Nx + I;
}

int32 FRunoff::LowCellNear(double X, double Z, int32 Reach) const
{
	const int32 C = CellAt(X, Z);
	if (C < 0) { return -1; }
	int32 Best = -1;
	for (int32 J = FMath::Max(C / Nx - Reach, 0); J <= FMath::Min(C / Nx + Reach, Nz - 1); ++J)
	{
		for (int32 I = FMath::Max(C % Nx - Reach, 0); I <= FMath::Min(C % Nx + Reach, Nx - 1); ++I)
		{
			const int32 K = J * Nx + I;
			if (!Blocked[K] && (Best < 0 || Ground[K] < Ground[Best])) { Best = K; }
		}
	}
	return Best;
}

double FRunoff::StoredM3() const
{
	double S = 0.0;
	for (const float D : Depth) { S += D; }
	return S * Cell * Cell;
}

void FRunoff::Run(double Seconds, double RainMps, bool bInletsOpen)
{
	double Left = Seconds;
	for (int32 Guard = 0; Left > 1e-6 && Guard < 200000; ++Guard)
	{
		float Deep = 0.02f;
		for (const float D : Depth) { Deep = FMath::Max(Deep, D); }
		const double Dt = FMath::Min3(Left, 0.6 * Cell / FMath::Sqrt(G * Deep), 2.0);
		Step(Dt, RainMps, bInletsOpen);
		Left -= Dt;
		StormSeconds += Dt;
	}
}

void FRunoff::Step(double Dt, double RainMps, bool bInletsOpen)
{
	const int32 N = Nx * Nz;
	const double Area = Cell * Cell;
	// Rain in, soil out.
	const float In = (float)(RainMps * Dt), Soak = (float)(SoilMps * Dt);
	double Wet = 0.0, Soaked = 0.0;
	TArray<double, TInlineAllocator<1024>> RowWet, RowSoaked;
	RowWet.SetNumZeroed(Nz);
	RowSoaked.SetNumZeroed(Nz);
	ParallelFor(TEXT("RunoffRain"), Nz, 48, [&](int32 J)
	{
		double W = 0.0, So = 0.0;
		for (int32 I = J * Nx; I < (J + 1) * Nx; ++I)
		{
			if (Blocked[I]) { continue; }
			Depth[I] += In;
			W += In;
			if (!Paved[I]) { const float S = FMath::Min(Soak, Depth[I]); Depth[I] -= S; So += S; }
		}
		RowWet[J] = W;
		RowSoaked[J] = So;
	});
	for (int32 J = 0; J < Nz; ++J) { Wet += RowWet[J]; Soaked += RowSoaked[J]; }
	for (const FSpout& S : Spouts)
	{
		if (S.Cell >= 0) { Depth[S.Cell] += (float)(S.AreaM2 * RainMps * Dt / Area); Wet += S.AreaM2 * RainMps * Dt / Area; }
	}
	RainM3 += Wet * Area;
	SoakedM3 += Soaked * Area;

	// Flow through each face.
	auto Face = [&](TArray<float>& Q, const TArray<float>& Sill, int32 A, int32 B)
	{
		if (Blocked[A] || Blocked[B]) { Q[A] = 0.0f; return; }
		const double Sa = Ground[A] + Depth[A], Sb = Ground[B] + Depth[B];
		// A curb holds water on the paving; from the lawn side (the top of the curb) it runs over.
		const bool bCurb = Sa > Sb ? Paved[A] == 1 && Paved[B] != 1 : Paved[B] == 1 && Paved[A] != 1;
		const double Hf = FMath::Max(Sa, Sb) - FMath::Max3(Ground[A], Ground[B], bCurb ? Sill[A] : -1e9f);
		if (Hf < 1e-4) { Q[A] = 0.0f; return; }
		const double Mn = Paved[A] && Paved[B] ? PavedN : GrassN;
		const double H73 = Hf * Hf * std::cbrt(Hf);
		double V = (Q[A] - G * Hf * Dt * (Sb - Sa) / Cell) / (1.0 + G * Dt * Mn * Mn * FMath::Abs(Q[A]) / H73);
		const double Crit = Hf * FMath::Sqrt(G * Hf);   // not past critical flow
		Q[A] = (float)FMath::Clamp(V, -Crit, Crit);
	};
	ParallelFor(TEXT("Runoff"), Nz, 24, [&](int32 J)
	{
		for (int32 I = 0; I < Nx; ++I)
		{
			const int32 K = J * Nx + I;
			if (I + 1 < Nx) { Face(Qx, SillX, K, K + 1); }
			if (J + 1 < Nz) { Face(Qz, SillZ, K, K + Nx); }
		}
	});
	// A cell cannot give more water than it holds.
	const double F = Dt / Cell;
	Share.SetNumUninitialized(N);
	ParallelFor(TEXT("RunoffShare"), Nz, 48, [&](int32 J)
	{
		for (int32 K = J * Nx; K < (J + 1) * Nx; ++K)
		{
			double Out = FMath::Max(Qx[K], 0.0f) + FMath::Max(Qz[K], 0.0f);
			if (K > J * Nx) { Out += FMath::Max(-Qx[K - 1], 0.0f); }
			if (J > 0) { Out += FMath::Max(-Qz[K - Nx], 0.0f); }
			Out *= F;
			Share[K] = Out > Depth[K] ? (float)(Depth[K] / Out) : 1.0f;
		}
	});
	ParallelFor(TEXT("RunoffLimit"), Nz, 48, [&](int32 J)
	{
		for (int32 K = J * Nx; K < (J + 1) * Nx; ++K)
		{
			if (Qx[K] != 0.0f) { Qx[K] *= Qx[K] > 0.0f ? Share[K] : Share[K + 1]; }
			if (Qz[K] != 0.0f) { Qz[K] *= Qz[K] > 0.0f ? Share[K] : Share[K + Nx]; }
		}
	});
	ParallelFor(TEXT("RunoffMove"), Nz, 48, [&](int32 J)
	{
		for (int32 K = J * Nx; K < (J + 1) * Nx; ++K)
		{
			const float Net = (K > J * Nx ? Qx[K - 1] : 0.0f) - Qx[K] + (J > 0 ? Qz[K - Nx] : 0.0f) - Qz[K];
			Depth[K] += (float)(Net * F);
		}
	});
	// Off the edge of the grid.
	double Gone = 0.0;
	auto Edge = [&](int32 K) { if (Depth[K] > 0.0f) { Gone += Depth[K]; Depth[K] = 0.0f; } };
	for (int32 I = 0; I < Nx; ++I) { Edge(I); Edge(N - Nx + I); }
	for (int32 J = 0; J < Nz; ++J) { Edge(J * Nx); Edge(J * Nx + Nx - 1); }
	LeftM3 += Gone * Area;

	// Inlets: a weir over the lip (1.6 L d^1.5) until the slot is drowned, then an orifice
	// (0.67 h L sqrt(2g(d - h/2))), the forms FHWA HEC-22 uses; no more than the pipes downstream carry.
	if (bInletsOpen)
	{
		for (FInlet& In2 : Inlets) { In2.Budget = In2.CapM3s > 0.0 ? In2.CapM3s * Dt : 1e9; }
		for (FInlet& In2 : Inlets)
		{
			double Room = In2.Budget;
			int32 End = In2.Outfall;
			for (int32 K = In2.To, Guard = 0; Inlets.IsValidIndex(K) && Guard < 32; K = Inlets[K].To, ++Guard)
			{
				Room = FMath::Min(Room, Inlets[K].Budget);
				End = Inlets[K].Outfall;
			}
			double Took = 0.0;
			for (const FOpening& O : In2.Openings)
			{
				for (const int32 C : O.Cells)
				{
					const double D = Ground[C] + Depth[C] - FMath::Max(O.Sill, (double)Ground[C]);
					if (D <= 0.0) { continue; }
					const double L = O.Width / O.Cells.Num();
					const double Weir = 1.6 * L * D * FMath::Sqrt(D);
					const double Slot = D > O.Height ? 0.67 * O.Height * L * FMath::Sqrt(2.0 * G * (D - O.Height * 0.5)) : 1e9;
					const double Take = FMath::Min3(FMath::Min(Weir, Slot) * Dt, D * Area, Room - Took);
					if (Take <= 0.0) { continue; }
					Depth[C] -= (float)(Take / Area);
					Took += Take;
				}
			}
			if (Took <= 0.0) { continue; }
			In2.Budget -= Took;
			for (int32 K = In2.To, Guard = 0; Inlets.IsValidIndex(K) && Guard < 32; K = Inlets[K].To, ++Guard) { Inlets[K].Budget -= Took; }
			In2.TakenM3 += Took;
			if (Outfalls.IsValidIndex(End)) { Depth[Outfalls[End].Cell] += (float)(Took / Area); }   // to the pond, still on the site
			else { DrainedM3 += Took; }
		}
		for (FInlet& In2 : Inlets) { if (In2.CapM3s > 0.0 && In2.Budget < 1e-9) { In2.FullSeconds += Dt; } }
	}
	for (float& D : Depth) { if (D < 0.0f) { D = 0.0f; } }
}
