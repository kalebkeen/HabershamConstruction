// Moving walls, the gaps: a wall that is moved away leaves a strip without drywall and base on the walls it ran into, a strip
// without a finish on the floor and the ceiling, and an open end on every wall that ran into it; where it goes, walls run
// through it or stop short of it. All of that is closed here with pieces like the ones beside each gap, worked out from
// where the walls stand now after every change. Nothing of it is saved, so it is right after undo, putting back and loading.
//
// Joints are found in the plans' places: the end of one wall on the side of another. Where one of the two has moved:
//   - the end goes on to the wall it met, or to the next one on its way, if that is no more than 4 ft and nothing is in
//     between; where a wall now stands across it, it is cut off there; an end that meets nothing gets a face of drywall,
//   - the strip on the side of the other wall is filled in.
// View/ElementsPatches.cpp draws the pieces.
#include "Game/Habersham4DGameMode.h"
#include "Habersham4D.h"
#include "Data/HabershamCoords.h"
#include "View/ElementsActor.h"

namespace
{
	const FName Framing("wall_framing"), Drywall("drywall"), Base("baseboard"), Shoe("base_shoe"), Insulation("wall_insulation");
	constexpr double Sheet = 0.016;             // the thickness of the drywall
	constexpr double Farthest = 1.25;           // an end goes no farther than this to meet a wall
	constexpr double Module = 0.4064;           // of the framing model
	constexpr double Least = 0.004;             // no piece narrower than this

	/** What an end does not go through on its way to a wall. */
	const TSet<FName> InTheWay = {
		"windows", "door_frames", "interior_doors", "ext_unit_doors", "patio_doors", "riser_door", "garage_doors", "cabinets", "countertops", "plumbing_fixtures", "toilets", "tubs_showers",
		"appliances", "water_heaters", "shower_doors", "closet_shelving", "hvac_equipment", "electrical_gear", "stairs" };
	/** With one of these in or on the part a wall would lose, it stays as it is. */
	const TSet<FName> OnWalls = {
		"windows", "door_frames", "interior_doors", "ext_unit_doors", "patio_doors", "riser_door", "garage_doors", "cabinets", "closet_shelving", "mirrors", "towel_bars", "paper_holders",
		"grab_bars", "electrical_trim", "electrical_devices", "electrical_gear", "fire_alarm_devices", "hvac_equipment", "backsplash", "unit_signage", "siding", "stucco", "brick_veneer", "wrb" };

	/** Nor is a wall cut through one of these: its frame would stand there with no wall round it. */
	const TSet<FName> Openings = { "windows", "door_frames", "ext_unit_doors", "patio_doors", "riser_door", "garage_doors" };

	FVector AlongX(double Deg) { const double R = FMath::DegreesToRadians(Deg); return FVector(FMath::Cos(R), 0.0, -FMath::Sin(R)); }
	FVector AlongZ(double Deg) { const double R = FMath::DegreesToRadians(Deg); return FVector(FMath::Sin(R), 0.0, FMath::Cos(R)); }
	double Reach(const FVector& Size, double Rot, const FVector& Way) { return 0.5 * (FMath::Abs(FVector::DotProduct(AlongX(Rot), Way)) * Size.X + FMath::Abs(FVector::DotProduct(AlongZ(Rot), Way)) * Size.Z); }

	/** Where a wall is: its middle, along it, across it. */
	struct FFrame
	{
		FVector C = FVector::ZeroVector, U = FVector(1, 0, 0), N = FVector(0, 0, 1);
		double Rot() const { return FMath::RadiansToDegrees(FMath::Atan2(-U.Z, U.X)); }
		double AtU(const FVector& P) const { return FVector::DotProduct(P - C, U); }
		double AtN(const FVector& P) const { return FVector::DotProduct(P - C, N); }
		/** A point by its place along and across, at a height. */
		FVector Point(double Au, double An, double Y) const { FVector P = C + U * Au + N * An; P.Y = Y; return P; }
	};

	struct FWall
	{
		TArray<int32> Own;
		FFrame Home, Now;
		double HalfU = 0.0, HalfN = 0.0, Y0 = 0.0, Y1 = 0.0;      // heights where it stands now
		bool bMoved = false;
		// What becomes of its two ends: longer or shorter by this much, or closed with a face of drywall.
		double By[2] = { 0.0, 0.0 };
		bool bSet[2] = { false, false }, bCap[2] = { false, false };
	};

	/** The end End (0 or 1) of wall A stands on the side of wall W, in the plans. */
	struct FJoint { int32 A, End, W; double Side, At; };

	/** A record in the frame of a wall. */
	struct FBit
	{
		int32 I;
		double U0, U1, N0, N1, Y0, Y1;
	};

	struct FRect { double U0, U1, V0, V1; };

	/** How far the back of a sheet, a baseboard or a shoe is out from the framing: baseboards are drawn sunk into the drywall. */
	bool OnFace(const FName& Kind, double Off) { return Kind == Drywall ? FMath::Abs(Off) < 0.006 : Kind == Base ? Off > -0.03 && Off < 0.03 : Off > 0.02 && Off < 0.05; }

	/** What is left of some rectangles without another. */
	void Subtract(TArray<FRect>& From, const FRect& R)
	{
		TArray<FRect> Out;
		for (const FRect& F : From)
		{
			if (R.U1 <= F.U0 + Least || R.U0 >= F.U1 - Least || R.V1 <= F.V0 + Least || R.V0 >= F.V1 - Least) { Out.Add(F); continue; }
			if (R.U0 > F.U0 + Least) { Out.Add({ F.U0, R.U0, F.V0, F.V1 }); }
			if (R.U1 < F.U1 - Least) { Out.Add({ R.U1, F.U1, F.V0, F.V1 }); }
			const double A = FMath::Max(F.U0, R.U0), B = FMath::Min(F.U1, R.U1);
			if (R.V0 > F.V0 + Least) { Out.Add({ A, B, F.V0, R.V0 }); }
			if (R.V1 < F.V1 - Least) { Out.Add({ A, B, R.V1, F.V1 }); }
		}
		From = MoveTemp(Out);
	}

	/** Everything for one floor of one building. */
	struct FCloser
	{
		AHabershamElements* Reg = nullptr;
		const TArray<FName>* Cat = nullptr;
		FHabershamMoves* Mv = nullptr;
		TFunction<FHabershamPlace(int32)> Now, HomeAt;
		TArray<int32> Frames, Skins, Things, Lids, Floors;      // framing; drywall and base; what is in the way; ceilings; floor finishes
		TArray<FWall> Walls;
		TArray<FJoint> Joints;
		TArray<FHabershamPatch> Out;
		TSet<int32> Masks;

		bool Lies(int32 I, const FFrame& F) const { const double D = FMath::Abs(FVector::DotProduct(AlongX(Now(I).Rot), F.U)); return D > 0.9995 || D < 0.0316; }

		FBit BitOf(int32 I, const FFrame& F) const
		{
			const FHabershamPlace P = Now(I);
			const FVector S = Reg->SizeOf(I);
			const double U = F.AtU(P.Center), N = F.AtN(P.Center), Hu = Reach(S, P.Rot, F.U), Hn = Reach(S, P.Rot, F.N);
			return { I, U - Hu, U + Hu, N - Hn, N + Hn, P.Center.Y - S.Y * 0.5, P.Center.Y + S.Y * 0.5 };
		}

		/** A box along a wall, like another record. Framing comes in pieces two studs apart. */
		void Emit(int32 Like, const FFrame& F, double U0, double U1, double N0, double N1, double Y0, double Y1)
		{
			if (U1 - U0 < Least || Y1 - Y0 < Least || N1 - N0 < 0.001) { return; }
			const int32 K = (*Cat)[Like] == Framing ? FMath::Max(1, FMath::RoundToInt32((U1 - U0) / Module)) : 1;
			const double L = (U1 - U0) / K;
			for (int32 J = 0; J < K; ++J) { Out.Add({ Like, { F.Point(U0 + L * (J + 0.5), (N0 + N1) * 0.5, (Y0 + Y1) * 0.5), F.Rot() }, FVector(L, Y1 - Y0, N1 - N0) }); }
		}

		// ---- the walls, as GameModeMoveWalls.cpp finds them, but from the plans' places

		void FindWalls()
		{
			TSet<int32> Seen;
			for (const int32 First : Frames)
			{
				if (Seen.Contains(First)) { continue; }
				const FHabershamPlace H0 = HomeAt(First), P0 = Now(First);
				const double Turn = P0.Rot - H0.Rot;
				const FQuat Q(FVector(0.0, 1.0, 0.0), FMath::DegreesToRadians(Turn));
				FWall Best;
				for (const FVector& U : { AlongX(H0.Rot), AlongZ(H0.Rot) })
				{
					const FVector N(-U.Z, 0.0, U.X);
					const double Hn = Reach(Reg->SizeOf(First), H0.Rot, N);
					if (Hn >= 0.2) { continue; }
					struct FPart { int32 I; double A, B; };
					TArray<FPart> Line;
					for (const int32 I : Frames)
					{
						const FHabershamPlace H = HomeAt(I);
						const FVector D = H.Center - H0.Center, S = Reg->SizeOf(I);
						if (Seen.Contains(I) || FMath::Abs(FVector::DotProduct(D, N)) > 0.03 || FMath::Abs(Reach(S, H.Rot, N) - Hn) > 0.02) { continue; }
						// Only what still stands together.
						if (!Now(I).Center.Equals(P0.Center + Q.RotateVector(D), 1e-3)) { continue; }
						const double At = FVector::DotProduct(D, U), Hu = Reach(S, H.Rot, U);
						Line.Add({ I, At - Hu, At + Hu });
					}
					Line.Sort([](const FPart& X, const FPart& Y) { return X.A < Y.A; });
					for (int32 K = 0; K < Line.Num(); )
					{
						double End = Line[K].B;
						int32 L = K + 1;
						bool bMine = Line[K].I == First;
						for (; L < Line.Num() && Line[L].A <= End + 0.05; ++L) { End = FMath::Max(End, Line[L].B); bMine |= Line[L].I == First; }
						if (bMine && (End - Line[K].A) * 0.5 > Best.HalfU)
						{
							Best.Own.Reset();
							for (int32 M = K; M < L; ++M) { Best.Own.Add(Line[M].I); }
							Best.HalfU = (End - Line[K].A) * 0.5;
							Best.HalfN = Hn;
							Best.Home = { H0.Center + U * ((Line[K].A + End) * 0.5), U, N };
						}
						K = L;
					}
				}
				Seen.Add(First);
				if (Best.Own.Num() == 0) { continue; }
				for (const int32 I : Best.Own) { Seen.Add(I); }
				Best.Now = { P0.Center + Q.RotateVector(Best.Home.C - H0.Center), Q.RotateVector(Best.Home.U), Q.RotateVector(Best.Home.N) };
				Best.bMoved = !P0.Same(H0);
				Best.Y0 = 1e9;
				Best.Y1 = -1e9;
				for (const int32 I : Best.Own)
				{
					const double Y = Now(I).Center.Y, Hy = Reg->SizeOf(I).Y * 0.5;
					Best.Y0 = FMath::Min(Best.Y0, Y - Hy);
					Best.Y1 = FMath::Max(Best.Y1, Y + Hy);
				}
				Walls.Add(MoveTemp(Best));
			}
		}

		static double SignOf(int32 End) { return End ? 1.0 : -1.0; }
		static bool Square(const FFrame& A, const FFrame& B) { return FMath::Abs(FVector::DotProduct(A.U, B.U)) < 0.035; }

		void FindJoints()
		{
			for (int32 A = 0; A < Walls.Num(); ++A)
			{
				for (int32 W = 0; W < Walls.Num(); ++W)
				{
					const FWall& Wa = Walls[A];
					const FWall& Ww = Walls[W];
					if (A == W || (!Wa.bMoved && !Ww.bMoved) || !Square(Wa.Home, Ww.Home)) { continue; }
					for (int32 End = 0; End < 2; ++End)
					{
						const FVector P = Wa.Home.C + Wa.Home.U * (SignOf(End) * Wa.HalfU);
						const double N = Ww.Home.AtN(P), At = Ww.Home.AtU(P), Off = FMath::Abs(N) - Ww.HalfN;
						const double Side = FMath::Sign(Ww.Home.AtN(Wa.Home.C));
						if (Off < -0.03 || Off > 0.06 || FMath::Sign(N) != Side || FMath::Abs(Ww.Home.AtN(Wa.Home.C)) < FMath::Abs(N) || FMath::Abs(At) > Ww.HalfU + 0.02) { continue; }
						Joints.Add({ A, End, W, Side, At });
					}
				}
			}
		}

		// ---- the ends

		/** How far the end is from the near side of wall K, along its own way: below 0 it stands in it or beyond. False when K is not across its way. */
		bool Gap(const FWall& A, int32 End, const FWall& K, double& D) const
		{
			if (!Square(A.Now, K.Now) || FMath::Min(A.Y1, K.Y1) - FMath::Max(A.Y0, K.Y0) < 1.0) { return false; }
			const double S = SignOf(End);
			if (FMath::Abs(K.Now.AtU(A.Now.C)) > K.HalfU + 0.02) { return false; }
			D = S * A.Now.AtU(K.Now.C) - K.HalfN - A.HalfU;
			return true;
		}

		bool IsFree(const FWall& A, double U0, double U1, const TSet<FName>& Of, bool bOnIt) const
		{
			for (const int32 I : Things)
			{
				if (!Of.Contains((*Cat)[I])) { continue; }
				const FBit B = BitOf(I, A.Now);
				if (B.Y1 < A.Y0 + 0.05 || B.Y0 > A.Y1 - 0.05) { continue; }
				const double Near = FMath::Max3(B.N0, -B.N1, 0.0);      // from the middle of the wall
				if (bOnIt && Openings.Contains((*Cat)[I])) { if (Near < A.HalfN && B.U1 > U0 + 0.03 && B.U0 < U1 - 0.03) { return false; } }
				else if (bOnIt)      // in the wall or with its back to it, its middle in that stretch
				{
					const double Mid = (B.U0 + B.U1) * 0.5;
					if (Mid > U0 && Mid < U1 && Near < A.HalfN + 0.05 && B.U1 - B.U0 > (B.N1 - B.N0) * 0.5) { return false; }
				}
				else if (B.U1 > U0 + 0.03 && B.U0 < U1 - 0.03 && Near < A.HalfN + Sheet - 0.005) { return false; }
			}
			return true;
		}

		/** Decides what an end does. True when it is joined to wall W again. */
		bool SettleEnd(int32 Index, int32 End, int32 W, double MostGap)
		{
			FWall& A = Walls[Index];
			const double S = SignOf(End);
			double D = 0.0;
			int32 To = -1;
			if (W >= 0 && Gap(A, End, Walls[W], D) && D <= MostGap && D > 0.2 - 2.0 * A.HalfU) { To = W; }
			else
			{
				double Best = 1e9;
				for (int32 K = 0; K < Walls.Num(); ++K)
				{
					double Dk = 0.0;
					// A wall that ends on this one makes way for it, not the other way round: else a corner would lose both.
					if (K == Index || K == W || Joints.ContainsByPredicate([&](const FJoint& J) { return J.A == K && J.W == Index; }) || !Gap(A, End, Walls[K], Dk) || Dk > MostGap || Dk < -Walls[K].HalfN * 2.0 - 0.3 || Dk < 0.2 - 2.0 * A.HalfU) { continue; }
					if (FMath::Abs(Dk) < Best) { Best = FMath::Abs(Dk); D = Dk; To = K; }
				}
			}
			const bool bWanted = W >= 0;      // it met something in the plans
			A.bSet[End] = true;
			if (To < 0) { A.bCap[End] = bWanted; Mv->NumCapped += bWanted ? 1 : 0; return false; }
			if (FMath::Abs(D) < 0.002) { return To == W; }
			const double E = A.HalfU;
			if (D > 0.0)
			{
				if (!IsFree(A, S > 0 ? E : -E - D, S > 0 ? E + D : -E, InTheWay, false)) { A.bCap[End] = bWanted; Mv->NumCapped += bWanted ? 1 : 0; return false; }
				A.By[End] = D;
				++Mv->NumLonger;
				return To == W;
			}
			// Beyond the wall it now runs into; what is in that wall itself does not count.
			const double Past = E + D + Walls[To].HalfN * 2.0 + 0.05;
			const double Cut = E + D;
			if ((Past < E && !IsFree(A, S > 0 ? Past : -E, S > 0 ? E : -Past, OnWalls, true)) || !IsFree(A, S > 0 ? Cut : -E, S > 0 ? E : -Cut, Openings, true)) { ++Mv->NumLeft; return false; }
			A.By[End] = D;
			++Mv->NumShorter;
			return To == W;
		}

		/** The pieces of a wall: its framing, and what lies on it on either side. */
		TArray<FBit> PiecesOf(const FWall& A) const
		{
			TArray<FBit> L;
			for (const int32 I : A.Own) { L.Add(BitOf(I, A.Now)); }
			for (const int32 I : Skins)
			{
				if (!Lies(I, A.Now)) { continue; }
				const FBit B = BitOf(I, A.Now);
				if (B.U1 < -A.HalfU - 0.1 || B.U0 > A.HalfU + 0.1 || B.Y1 < A.Y0 - 0.1 || B.Y0 > A.Y1 + 0.1 || (B.N1 - B.N0) > (B.U1 - B.U0) + 0.05) { continue; }
				const bool bInside = (*Cat)[I] == Insulation;
				const double Off = FMath::Max(B.N0, -B.N1);      // of its back, from the middle
				if (bInside ? FMath::Max(B.N1, -B.N0) > A.HalfN + 0.01 : !OnFace((*Cat)[I], Off - A.HalfN)) { continue; }
				L.Add(B);
			}
			return L;
		}

		/** Another wall ends on it there. */
		bool InWall(const FVector& P) const { return Walls.ContainsByPredicate([&](const FWall& W) { return FMath::Abs(W.Now.AtU(P)) < W.HalfU && FMath::Abs(W.Now.AtN(P)) < W.HalfN + 0.02; }); }

		/** A longer end over an opening: the wall comes down to the floor there, so that the opening stays as wide as it was. */
		void CloseBelow(const FWall& A, const TArray<FBit>& L, int32 End)
		{
			const double S = SignOf(End);
			double Head = 1e9, Stub = 0.0;      // the underside of the framing there; a narrow post on the floor at the very end
			for (const FBit& B : L)
			{
				if ((*Cat)[B.I] != Framing || S * (End ? B.U1 : B.U0) < A.HalfU - 0.02) { continue; }
				Head = FMath::Min(Head, B.Y0);
				if (B.Y0 < A.Y0 + 0.3 && B.U1 - B.U0 < 0.3) { Stub = B.U1 - B.U0; }
			}
			if (Head > A.Y1) { return; }
			const bool bOpen = Head > A.Y0 + 0.3;
			if (!bOpen && Stub == 0.0) { return; }
			auto Strip = [&](const FBit* Like, double From, double Till, double Y0, double Y1) { if (Like) { Emit(Like->I, A.Now, FMath::Min(S * From, S * Till), FMath::Max(S * From, S * Till), Like->N0, Like->N1, Y0, Y1); } };
			// The nearest one of a kind, on that side; one that stands on the floor if there is one.
			auto Nearest = [&](const FName& Kind, double Side)
			{
				const FBit* Like = nullptr;
				double Best = 1e9;
				for (const FBit& B : L)
				{
					if ((*Cat)[B.I] != Kind || (Side != 0.0 && (B.N0 + B.N1) * Side <= 0.0)) { continue; }
					const double D = A.HalfU - S * (End ? B.U1 : B.U0) + (B.Y0 > A.Y0 + 0.3 ? 100.0 : 0.0);
					if (D < Best) { Best = D; Like = &B; }
				}
				return Like;
			};
			const double U0 = A.HalfU, U1 = A.HalfU + A.By[End];
			if (bOpen) { Strip(Nearest(Framing, 0.0), U0 + Sheet, U1, A.Y0, Head); }
			for (const double Side : { -1.0, 1.0 })
			{
				const FBit* Board = Nearest(Drywall, Side);
				if (Board == nullptr) { continue; }
				double Low = 1e9;      // the sheet over the opening; a post beside it was covered by the wall that left
				for (const FBit& B : L) { if ((*Cat)[B.I] == Drywall && (B.N0 + B.N1) * Side > 0.0 && S * (End ? B.U1 : B.U0) > A.HalfU - Stub - 0.1) { Low = FMath::Min(Low, B.Y0); } }
				if (Low > A.Y1 || Low < A.Y0 + 0.3) { continue; }
				Strip(Board, U0 - Stub, U1 - Sheet, A.Y0, Low);
				if (const FBit* B = Nearest(Base, Side)) { Strip(B, U0 - Stub, U1 - Sheet, B->Y0, B->Y1); }
				if (const FBit* B = Nearest(Shoe, Side)) { Strip(B, U0 - Stub, U1 - Sheet, B->Y0, B->Y1); }
				const FVector Mid = A.Now.Point(S * (U0 + U1) * 0.5, Side * (A.HalfN + Sheet), (A.Y0 + Low) * 0.5);
				if (!InWall(A.Now.Point(S * (U0 + U1) * 0.5, Side * (A.HalfN + 0.1), A.Now.C.Y))) { Mv->Probes.Add({ 0, Mid, A.Now.N * Side }); }
			}
			// The edge toward the opening.
			const FBit* Board = Nearest(Drywall, 0.0);
			if (Board && bOpen)
			{
				FFrame F = A.Now;
				F.C = A.Now.Point(S * (U0 + Sheet * 0.5), 0.0, A.Now.C.Y);
				F.U = A.Now.N;
				F.N = -A.Now.U;
				Emit(Board->I, F, -A.HalfN, A.HalfN, -Sheet * 0.5, Sheet * 0.5, A.Y0, Head);
			}
		}

		void DrawEnds(const FWall& A)
		{
			if (A.By[0] == 0.0 && A.By[1] == 0.0 && !A.bCap[0] && !A.bCap[1]) { return; }
			const TArray<FBit> L = PiecesOf(A);
			for (const FBit& B : L)
			{
				double To[2] = { B.U0, B.U1 };
				for (int32 End = 0; End < 2; ++End)
				{
					if (A.By[End] == 0.0) { continue; }
					const double S = SignOf(End), Lim = A.HalfU + A.By[End] - ((*Cat)[B.I] == Framing || (*Cat)[B.I] == Insulation ? 0.0 : Sheet), Mine = S * To[End];
					if (Mine > Lim + 0.001 || (A.By[End] > 0.0 && Mine > A.HalfU - 0.1)) { To[End] = S * Lim; }
				}
				if (To[0] == B.U0 && To[1] == B.U1) { continue; }
				if (To[0] <= B.U0 && To[1] >= B.U1)
				{
					Emit(B.I, A.Now, To[0], B.U0, B.N0, B.N1, B.Y0, B.Y1);
					Emit(B.I, A.Now, B.U1, To[1], B.N0, B.N1, B.Y0, B.Y1);
					continue;
				}
				Masks.Add(B.I);
				Emit(B.I, A.Now, To[0], To[1], B.N0, B.N1, B.Y0, B.Y1);
			}
			for (int32 End = 0; End < 2; ++End)
			{
				const double S = SignOf(End);
				if (A.By[End] != 0.0)
				{
					// For the test: the wall goes on to just before where it ends now.
					for (const FBit& B : L) { if ((*Cat)[B.I] == Drywall && B.Y1 - B.Y0 > 1.5 && S * (End ? B.U1 : B.U0) > A.HalfU - 0.1) { const double Way = B.N0 > 0.0 ? 1.0 : -1.0; if (!InWall(A.Now.Point(S * (A.HalfU + A.By[End] - 0.05), Way * (A.HalfN + 0.1), A.Now.C.Y))) { Mv->Probes.Add({ 0, A.Now.Point(S * (A.HalfU + A.By[End] - 0.05), Way * (A.HalfN + Sheet), (B.Y0 + B.Y1) * 0.5), A.Now.N * Way }); } } }
				}
				if (A.By[End] > 0.05) { CloseBelow(A, L, End); }
				if (!A.bCap[End]) { continue; }
				// Around the end, as it is along the side: one of each, as high as they are there.
				for (const FName& Kind : { Drywall, Base, Shoe })
				{
					const FBit* Like = nullptr;
					double Y0 = 1e9, Y1 = -1e9;
					for (const FBit& B : L)
					{
						if ((*Cat)[B.I] != Kind || S * (End ? B.U1 : B.U0) < A.HalfU - 0.1) { continue; }
						if (Like == nullptr || B.Y1 - B.Y0 > Like->Y1 - Like->Y0) { Like = &B; }
						Y0 = FMath::Min(Y0, B.Y0);
						Y1 = FMath::Max(Y1, B.Y1);
					}
					if (Like == nullptr) { continue; }
					const double Off = FMath::Max(Like->N0, -Like->N1) - A.HalfN, Thick = Like->N1 - Like->N0, Wide = A.HalfN + Off + Thick;
					const double Ua = A.HalfU + Off, Ub = Ua + Thick;
					FFrame F = A.Now;      // turned a quarter: it lies across the end
					F.C = A.Now.Point(S * (Ua + Ub) * 0.5, 0.0, A.Now.C.Y);
					F.U = A.Now.N;
					F.N = -A.Now.U;
					Emit(Like->I, F, -Wide, Wide, -Thick * 0.5, Thick * 0.5, Y0, Y1);
					if (Kind == Drywall) { Mv->Probes.Add({ 0, A.Now.Point(S * Ub, 0.0, (Y0 + Y1) * 0.5), A.Now.U * S }); }
				}
			}
		}

		// ---- the strips

		/** The strip on the side of W where the end of another wall was. */
		void FillSide(const FWall& W, double Side, double At, double Half)
		{
			for (const FName& Kind : { Drywall, Base, Shoe })
			{
				const bool bSheet = Kind == Drywall;
				const double Beside = bSheet ? 3.0 : 0.15, Wide = Half + (bSheet ? 0.03 : 0.08);      // a baseboard stops at the one it meets in the corner
				TArray<FBit> L;
				double Y0 = 1e9, Y1 = -1e9;
				bool bThere[2] = { false, false };
				FRect R = { FMath::Max(At - Wide, -W.HalfU), FMath::Min(At + Wide, W.HalfU), 0.0, 0.0 };
				for (const int32 I : Skins)
				{
					if ((*Cat)[I] != Kind || !Lies(I, W.Now)) { continue; }
					const FBit B = BitOf(I, W.Now);
					const double Off = (Side > 0 ? B.N0 : -B.N1) - W.HalfN;      // of its back
					if (!OnFace(Kind, Off) || B.N1 - B.N0 > B.U1 - B.U0 + 0.05 || B.U1 < R.U0 - Beside || B.U0 > R.U1 + Beside || B.Y1 < W.Y0 - 0.1 || B.Y0 > W.Y1 + 0.1) { continue; }
					L.Add(B);
					bThere[(B.U0 + B.U1) * 0.5 > At ? 1 : 0] = true;
					Y0 = FMath::Min(Y0, B.Y0);
					Y1 = FMath::Max(Y1, B.Y1);
				}
				if (L.Num() == 0) { continue; }
				// Where there is no base beside it, a door is: no farther than the strip that was covered.
				if (!bSheet && !bThere[0]) { R.U0 = FMath::Max(R.U0, At - Half - Sheet); }
				if (!bSheet && !bThere[1]) { R.U1 = FMath::Min(R.U1, At + Half + Sheet); }
				R.V0 = Y0;
				R.V1 = Y1;
				if (bSheet)
				{
					for (const double K : { -0.8, 0.0, 0.8 })
					{
						const double U = At + K * Half;
						if (U > R.U0 + 0.01 && U < R.U1 - 0.01) { for (const double V : { 0.2, 0.5, 0.8 }) { Mv->Probes.Add({ 0, W.Now.Point(U, Side * (W.HalfN + Sheet), FMath::Lerp(Y0, Y1, V)), W.Now.N * Side }); } }
					}
				}
				TArray<FRect> Open = { R };
				for (const FBit& B : L) { Subtract(Open, { B.U0, B.U1, B.Y0, B.Y1 }); }
				for (const FRect& O : Open)
				{
					// Like the nearest one beside it, at the same height if there is one.
					const FBit* Like = nullptr;
					double Best = 1e9;
					for (const FBit& B : L)
					{
						const double D = FMath::Max3(B.U0 - O.U1, O.U0 - B.U1, 0.0) + 2.0 * FMath::Max3(B.Y0 - O.V1, O.V0 - B.Y1, 0.0);
						if (D < Best) { Best = D; Like = &B; }
					}
					Emit(Like->I, W.Now, O.U0, O.U1, Like->N0, Like->N1, O.V0, O.V1);
					++Mv->NumStrips;
				}
			}
		}

		/** The strip on the floor and the ceiling where a wall stood. */
		void FillUnder(const FWall& W, double From, double Till)
		{
			const double Went = FVector::DotProduct(W.Now.C - W.Home.C, W.Home.N);
			const double First = Went > 0.0 ? -1.0 : 1.0;      // the room that is larger now
			for (int32 Kind = 0; Kind < 2; ++Kind)
			{
				const double Wall0 = W.Y0 - (W.Now.C.Y - W.Home.C.Y), Wall1 = W.Y1 - (W.Now.C.Y - W.Home.C.Y);
				TArray<FBit> L;
				for (const int32 I : Kind ? Lids : Floors)
				{
					if (!Lies(I, W.Home)) { continue; }
					const FBit B = BitOf(I, W.Home);
					if (B.U1 < From - 0.05 || B.U0 > Till + 0.05 || B.N1 < -W.HalfN - 0.4 || B.N0 > W.HalfN + 0.4) { continue; }
					if (Kind ? (B.Y0 < Wall1 - 0.6 || B.Y1 > Wall1 + 0.2) : FMath::Abs(B.Y1 - Wall0) > 0.15) { continue; }
					L.Add(B);
				}
				TArray<FRect> Open = { { From, Till, -W.HalfN - 0.03, W.HalfN + 0.03 } };
				for (const FBit& B : L) { Subtract(Open, { B.U0, B.U1, B.N0, B.N1 }); }
				// Which pieces lie beside the strip, on that side.
				auto Beside = [&](const FBit& B, double S) { const double Edge = S > 0 ? B.N0 : -B.N1, Far = S > 0 ? B.N1 : -B.N0; return Edge < W.HalfN + 0.06 && Far > W.HalfN + 0.06; };
				bool bRoom = FMath::Abs(Went) < 0.01 || W.HalfU < 0.3;      // or a stub beside an opening
				for (const FBit& B : L) { bRoom |= Beside(B, First); }
				if (!bRoom) { continue; }      // it was the outside of the building, or another apartment
				for (const double S : { First, -First })
				{
					for (const FBit& B : L)
					{
						if (!Beside(B, S)) { continue; }
						TArray<FRect> Still;
						for (const FRect& O : Open)
						{
							const double A = FMath::Max(O.U0, B.U0), Z = FMath::Min(O.U1, B.U1);
							if (Z - A < Least) { Still.Add(O); continue; }
							Emit(B.I, W.Home, A, Z, O.V0, O.V1, B.Y0, B.Y1);
							++Mv->NumStrips;
							Mv->Probes.Add({ Kind + 1, W.Home.Point((A + Z) * 0.5, (O.V0 + O.V1) * 0.5, Kind ? B.Y0 : B.Y1), FVector(0.0, Kind ? -1.0 : 1.0, 0.0) });
							if (A - O.U0 >= Least) { Still.Add({ O.U0, A, O.V0, O.V1 }); }
							if (O.U1 - Z >= Least) { Still.Add({ Z, O.U1, O.V0, O.V1 }); }
						}
						Open = MoveTemp(Still);
					}
				}
				// What no piece lies beside: the ends, between the walls it met.
				for (const FRect& O : Open)
				{
					const FBit* Like = nullptr;
					double Best = 0.4;
					for (const FBit& B : L)
					{
						const double D = FMath::Max3(B.U0 - O.U1, O.U0 - B.U1, 0.0) + FMath::Max3(B.N0 - O.V1, O.V0 - B.N1, 0.0);
						if (D < Best) { Best = D; Like = &B; }
					}
					if (Like == nullptr) { continue; }
					Emit(Like->I, W.Home, O.U0, O.U1, O.V0, O.V1, Like->Y0, Like->Y1);
					if (O.U1 - O.U0 > 0.04 && O.V1 - O.V0 > 0.04) { Mv->Probes.Add({ Kind + 1, W.Home.Point((O.U0 + O.U1) * 0.5, (O.V0 + O.V1) * 0.5, Kind ? Like->Y0 : Like->Y1), FVector(0.0, Kind ? -1.0 : 1.0, 0.0) }); }
				}
			}
		}

		void Close()
		{
			FindWalls();
			FindJoints();
			// An end that still meets one of its walls as in the plans stays as it is, whatever the others did.
			TArray<bool> Same;
			for (const FJoint& J : Joints)
			{
				const FVector End = Walls[J.A].Now.C + Walls[J.A].Now.U * (SignOf(J.End) * Walls[J.A].HalfU);
				const FFrame& W = Walls[J.W].Now;
				const double Off = FMath::Abs(W.AtN(End)) - Walls[J.W].HalfN;
				const bool bMeets = Square(Walls[J.A].Now, W) && Off > -0.03 && Off < 0.06 && FMath::Abs(W.AtU(End)) < Walls[J.W].HalfU + 0.02 && FMath::Min(Walls[J.A].Y1, Walls[J.W].Y1) - FMath::Max(Walls[J.A].Y0, Walls[J.W].Y0) > 1.0;
				Same.Add(bMeets && FMath::Abs(W.AtU(End) - J.At) < 0.002);
				if (bMeets) { Walls[J.A].bSet[J.End] = true; }
			}
			for (int32 K = 0; K < Joints.Num(); ++K)
			{
				if (Same[K]) { continue; }
				const FJoint& J = Joints[K];
				const FVector End = Walls[J.A].Now.C + Walls[J.A].Now.U * (SignOf(J.End) * Walls[J.A].HalfU);
				const bool bSame = FMath::Abs(Walls[J.W].Now.AtU(End) - J.At) < 0.002;      // still over that spot of it, near or far
				const bool bJoined = Walls[J.A].bSet[J.End] ? false : SettleEnd(J.A, J.End, J.W, Farthest);
				if (!bJoined || !bSame) { FillSide(Walls[J.W], J.Side, J.At, Walls[J.A].HalfN); }
			}
			for (int32 K = 0; K < Walls.Num(); ++K)
			{
				if (!Walls[K].bMoved) { continue; }
				for (int32 End = 0; End < 2; ++End) { if (!Walls[K].bSet[End]) { SettleEnd(K, End, -1, 0.15); } }      // ended free
				FillUnder(Walls[K], -Walls[K].HalfU, Walls[K].HalfU);
			}
			for (const FWall& W : Walls)
			{
				DrawEnds(W);
				if (W.bMoved) { continue; }
				// Where a wall that stayed was cut back.
				if (W.By[0] < 0.0) { FillUnder(W, -W.HalfU, -W.HalfU - W.By[0]); }
				if (W.By[1] < 0.0) { FillUnder(W, W.HalfU + W.By[1], W.HalfU); }
			}
		}
	};
}

/** Closes the gaps for how the walls stand now, or opens them all again while one is held. */
void AHabersham4DGameMode::PatchWalls(bool bHeld)
{
	// The walls that moved, and the floors they are on.
	TSet<uint64> Where;
	uint32 Key = bHeld ? 1u : 0u;
	auto Spot = [this](int32 I) { return ((uint64)(uint32)Reg->BuildingId[I] << 32) | (uint32)Reg->LevelId[I]; };
	TArray<int32> Moved = Mv.Moved.Array();
	Moved.Sort();
	for (const int32 I : Moved)
	{
		const FName& C = Mv.Cat[I];
		if (C == Framing) { Where.Add(Spot(I)); }
		const FHabershamPlace P = ThingAt(I);
		Key = HashCombine(HashCombine(Key, GetTypeHash(I)), HashCombine(GetTypeHash(P.Center), GetTypeHash(P.Rot)));
	}
	if (Where.Num() == 0 || bHeld) { Key = 0; }
	if (Key == Mv.PatchKey) { return; }
	Mv.PatchKey = Key;
	Mv.Probes.Reset();
	Mv.NumLonger = Mv.NumShorter = Mv.NumCapped = Mv.NumStrips = Mv.NumLeft = 0;
	if (Key == 0)
	{
		Reg->SetPatches({}, {});
		Reg->Flush();
		return;
	}
	const double Clock = FPlatformTime::Seconds();
	TMap<uint64, FCloser> Closers;
	for (const uint64 W : Where)
	{
		FCloser& C = Closers.Add(W);
		C.Reg = Reg;
		C.Cat = &Mv.Cat;
		C.Mv = &Mv;
		C.Now = [this](int32 I) { return ThingAt(I); };
		C.HomeAt = [this](int32 I) { return ThingHome(I); };
	}
	for (int32 I = 0; I < Reg->Num(); ++I)
	{
		FCloser* C = Closers.Find(Spot(I));
		if (C == nullptr || Reg->HiddenFlag[I]) { continue; }
		const FName& K = Mv.Cat[I];
		if (K == Framing) { C->Frames.Add(I); }
		else if (K == Drywall && Reg->Ceiling[I]) { C->Lids.Add(I); }
		else if (K == Drywall || K == Base || K == Shoe || K == Insulation) { C->Skins.Add(I); }
		else if (K == "floor_finish" || K == "carpet") { C->Floors.Add(I); }
		else if (InTheWay.Contains(K) || OnWalls.Contains(K)) { C->Things.Add(I); }
	}
	TArray<FHabershamPatch> All;
	TSet<int32> Masks;
	for (auto& C : Closers)
	{
		C.Value.Close();
		All.Append(C.Value.Out);
		Masks.Append(C.Value.Masks);
	}
	const int32 Short = Reg->SetPatches(All, Masks);
	Reg->Flush();
	UE_LOG(LogHabersham, Log, TEXT("Moved walls: %d pieces close the gaps (%d strips, %d ends longer, %d shorter, %d closed off, %d left as they are, %d records drawn anew, %d too few) in %.1f ms"),
		All.Num() - Short, Mv.NumStrips, Mv.NumLonger, Mv.NumShorter, Mv.NumCapped, Mv.NumLeft, Masks.Num(), Short, (FPlatformTime::Seconds() - Clock) * 1000.0);
}
