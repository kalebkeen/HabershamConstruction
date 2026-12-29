// Moving things, the rules: what a click picks up, what a wall takes with it, and where the pipes, wires and ducts that
// stay are joined to the ones that go. The keys, undo and the file are in GameModeMove.cpp.
#include "Game/Habersham4DGameMode.h"
#include "Habersham4D.h"
#include "Data/HabershamCoords.h"
#include "View/ElementsActor.h"

namespace
{
	using FPick = FHabershamMoves::FPick;
	using EHow = FHabershamMoves::EHow;

	const FName Framing("wall_framing");
	/** The skin of a wall: a click on it means the wall. */
	const TSet<FName> Skins = { "drywall", "wall_insulation", "wrb", "siding", "stucco", "brick_veneer", "baseboard", "base_shoe" };
	/** What stands across the whole house or belongs to the floor or the ceiling: never part of a wall. */
	const TSet<FName> NotInWalls = {
		"floor_framing", "gypcrete", "carpet", "floor_finish", "slab", "sub_base", "vapor_barrier", "building_pad", "footing", "footing_rebar", "footing_trench", "termite_treatment", "wire_mesh",
		"slab_forms", "soffit", "fascia", "gutters", "roofing", "roof_decking", "roof_underlayment", "roof_trusses", "attic_insulation", "attic_access", "draftstops", "stairs", "rails", "balcony",
		"hat_channel", "patio_slab", "scaffolding", "silt_fence", "temp_fence", "landscape", "inspections", "punch_lists", "cleaning", "deliveries", "condensers", "furniture",
		"plumbing_fixtures", "toilets", "tubs_showers", "appliances", "countertops", "water_heaters", "shower_doors", "shower_rods" };
	/** What hangs on a wall. */
	const TSet<FName> Hangs = {
		"mirrors", "towel_bars", "paper_holders", "grab_bars", "electrical_trim", "electrical_devices", "fire_alarm_devices", "blinds", "closet_shelving", "backsplash", "cabinets", "unit_signage",
		"hvac_equipment", "sprinkler_heads", "electrical_gear", "downspouts", "exterior_trim", "struct_electric", "struct_lights", "struct_cctv" };
	const TSet<FName> InWalls = { "windows", "door_frames", "interior_doors", "ext_unit_doors", "patio_doors", "riser_door", "garage_doors", "struct_doors" };
	const TSet<FName> Devices = { "electrical_trim", "electrical_devices", "fire_alarm_devices", "hvac_equipment", "sprinkler_heads", "struct_lights" };
	const TSet<FName> Plumbed = { "plumbing_fixtures", "toilets", "tubs_showers", "appliances", "water_heaters", "struct_plumbing" };

	FVector AlongX(double Deg) { const double R = FMath::DegreesToRadians(Deg); return FVector(FMath::Cos(R), 0.0, -FMath::Sin(R)); }
	FVector AlongZ(double Deg) { const double R = FMath::DegreesToRadians(Deg); return FVector(FMath::Sin(R), 0.0, FMath::Cos(R)); }

	/** A box turned about the vertical: how far it reaches each way from its center. */
	double Reach(const FVector& Size, double Rot, const FVector& Way)
	{
		return 0.5 * (FMath::Abs(FVector::DotProduct(AlongX(Rot), Way)) * Size.X + FMath::Abs(FVector::DotProduct(AlongZ(Rot), Way)) * Size.Z);
	}

	FString FeetAndInches(double M)
	{
		const int32 In = FMath::RoundToInt(M / 0.0254);
		return In < 12 ? FString::Printf(TEXT("%d in."), In) : FString::Printf(TEXT("%d ft %d in."), In / 12, In % 12);
	}

	/** Pipes only join pipes, wires only wires. */
	int32 SystemOf(const FName& Cat)
	{
		static const TMap<FName, int32> S = {
			{ "plumbing_rough", 1 }, { "under_slab_plumbing", 1 }, { "hvac_rough", 2 }, { "electrical_rough", 3 }, { "under_slab_electrical", 3 }, { "sprinkler_piping", 4 }, { "sprinkler_loops", 4 },
			{ "fire_line", 4 }, { "fire_alarm_rough", 5 }, { "data_sleeves", 6 }, { "water_services", 7 }, { "water_main", 7 }, { "sewer_services", 8 }, { "sanitary_sewer", 8 }, { "storm_drain", 9 }, { "site_electric", 10 } };
		return S.FindRef(Cat);
	}
}

bool AHabersham4DGameMode::CanMove(int32 I) const { return Reg->IsRun(I) || Reg->CanPlace(I); }

/** What things hang on. */
bool AHabersham4DGameMode::IsWallFace(int32 I) const
{
	const FName& C = Mv.Cat[I];
	return (C == "drywall" && !Reg->Ceiling[I]) || C == "siding" || C == "stucco" || C == "brick_veneer";
}

/** The wall framing of the wall a sheet of drywall, siding or a baseboard belongs to, at a point on it; or -1. */
int32 AHabersham4DGameMode::FramingBehind(int32 Piece, const FVector& At) const
{
	const FVector Size = Reg->SizeOf(Piece);
	const double Rot = Reg->RotOf(Piece);
	const FVector N = Size.X < Size.Z ? AlongX(Rot) : AlongZ(Rot), U(N.Z, 0.0, -N.X);
	const FVector C = Reg->CenterOf(Piece);
	int32 Best = -1;
	double BestD = 0.14;
	for (int32 I = 0; I < Reg->Num(); ++I)
	{
		if (Mv.Cat[I] != Framing || Reg->BuildingId[I] != Reg->BuildingId[Piece]) { continue; }
		const FVector D = Reg->CenterOf(I) - FVector(C.X, At.Y, C.Z), ToAt = Reg->CenterOf(I) - At;
		if (FMath::Abs(ToAt.Y) > Reg->SizeOf(I).Y * 0.5 + 0.3) { continue; }
		const double Hu = Reach(Reg->SizeOf(I), Reg->RotOf(I), U), Hn = Reach(Reg->SizeOf(I), Reg->RotOf(I), N);
		if (Hn > 0.16 || FMath::Abs(FVector::DotProduct(ToAt, U)) > Hu + 0.1) { continue; }
		const double Gap = FMath::Abs(FVector::DotProduct(D, N)) - Hn;
		if (Gap < BestD) { BestD = Gap; Best = I; }
	}
	return Best;
}

/** All the framing of the same wall: in line with it on its floor, without a gap. */
void AHabersham4DGameMode::WallOf(int32 First, FPick& Out) const
{
	struct FBit { int32 I; double A, B; };
	auto Along = [&](const FVector& U, TArray<int32>& Found, double& A0, double& A1, double& Hn)
	{
		const FVector N(-U.Z, 0.0, U.X), C = Reg->CenterOf(First);
		Hn = Reach(Reg->SizeOf(First), Reg->RotOf(First), N);
		TArray<FBit> Line;
		for (int32 I = 0; I < Reg->Num(); ++I)
		{
			if (Mv.Cat[I] != Framing || Reg->BuildingId[I] != Reg->BuildingId[First] || Reg->LevelId[I] != Reg->LevelId[First]) { continue; }
			const FVector D = Reg->CenterOf(I) - C;
			if (FMath::Abs(FVector::DotProduct(D, N)) > 0.03 || FMath::Abs(Reach(Reg->SizeOf(I), Reg->RotOf(I), N) - Hn) > 0.02) { continue; }
			const double At = FVector::DotProduct(D, U), H = Reach(Reg->SizeOf(I), Reg->RotOf(I), U);
			Line.Add({ I, At - H, At + H });
		}
		Line.Sort([](const FBit& X, const FBit& Y) { return X.A < Y.A; });
		// Stretches without a gap; the one with First in it.
		for (int32 K = 0; K < Line.Num(); )
		{
			double End = Line[K].B;
			int32 L = K + 1;
			bool bMine = Line[K].I == First;
			for (; L < Line.Num() && Line[L].A <= End + 0.05; ++L) { End = FMath::Max(End, Line[L].B); bMine |= Line[L].I == First; }
			if (bMine)
			{
				A0 = Line[K].A;
				A1 = End;
				for (int32 M = K; M < L; ++M) { Found.Add(Line[M].I); }
				return;
			}
			K = L;
		}
	};
	// A stub no longer than it is thick does not say which way its wall runs: the longer wall has it.
	const double Rot = Reg->RotOf(First);
	const FVector Ways[2] = { AlongX(Rot), AlongZ(Rot) };
	TArray<int32> Found[2];
	double A0[2] = { 0, 0 }, A1[2] = { 0, 0 }, Hn[2] = { 1, 1 };
	for (int32 K = 0; K < 2; ++K) { if (Reach(Reg->SizeOf(First), Rot, FVector(-Ways[K].Z, 0.0, Ways[K].X)) < 0.2) { Along(Ways[K], Found[K], A0[K], A1[K], Hn[K]); } }
	const int32 W = A1[1] - A0[1] > A1[0] - A0[0] ? 1 : 0;
	if (Found[W].Num() == 0) { Out.Own = { First }; return; }
	double Y0 = 1e9, Y1 = -1e9;
	for (const int32 I : Found[W])
	{
		Y0 = FMath::Min(Y0, Reg->CenterOf(I).Y - Reg->SizeOf(I).Y * 0.5);
		Y1 = FMath::Max(Y1, Reg->CenterOf(I).Y + Reg->SizeOf(I).Y * 0.5);
	}
	Out.How = EHow::Wall;
	Out.Own = Found[W];
	Out.U = Ways[W];
	Out.N = FVector(-Out.U.Z, 0.0, Out.U.X);
	Out.HalfU = (A1[W] - A0[W]) * 0.5;
	Out.HalfN = Hn[W];
	Out.HalfY = (Y1 - Y0) * 0.5;
	Out.Pivot = Reg->CenterOf(First) + Out.U * ((A0[W] + A1[W]) * 0.5);
	Out.Pivot.Y = (Y0 + Y1) * 0.5;
	Out.Name = FString::Printf(TEXT("Wall, %s long"), *FeetAndInches(A1[W] - A0[W]));
}

/** What goes along: everything in and on a wall; the other half of a door or window; a device's box and a pipe's straps. */
void AHabersham4DGameMode::CarryWith(FPick& P)
{
	TSet<int32> Mine(P.Own);
	auto Add = [&](int32 I) { if (!Mine.Contains(I) && CanMove(I) && !Reg->IsRun(I)) { Mine.Add(I); P.Carried.Add(I); } };
	const int32 B = Reg->BuildingId[P.Record];
	if (P.How == EHow::Wall)
	{
		const double Face = P.HalfN + 0.016;      // of the drywall
		for (int32 I = 0; I < Reg->Num(); ++I)
		{
			if (Reg->BuildingId[I] != B || Mine.Contains(I)) { continue; }
			if (Reg->IsRun(I))
			{
				if (!Reg->Boxes[I].ExpandBy(P.HalfU + P.HalfY).IsInside(P.Pivot)) { continue; }
				const TArray<FHabershamSeg>& Segs = Reg->RunNow(I);
				for (int32 K = 0; K < Segs.Num(); ++K)
				{
					const FVector D0 = Segs[K].P - P.Pivot, D1 = Segs[K].Q - P.Pivot;
					const bool bIn = FMath::Max(FMath::Abs(FVector::DotProduct(D0, P.N)), FMath::Abs(FVector::DotProduct(D1, P.N))) <= P.HalfN + 0.03
						&& FMath::Max(FMath::Abs(FVector::DotProduct(D0, P.U)), FMath::Abs(FVector::DotProduct(D1, P.U))) <= P.HalfU + 0.05;
					// A drop from the ceiling goes along with the wall it runs down in.
					const double In = FMath::Min(FMath::Max(D0.Y, D1.Y), P.HalfY) - FMath::Max(FMath::Min(D0.Y, D1.Y), -P.HalfY), Tall = FMath::Abs(D0.Y - D1.Y);
					if (bIn && In >= Tall * 0.3 && In > -0.02) { P.Segs.FindOrAdd(I).Add(K); }
				}
				continue;
			}
			const FName Cat = Mv.Cat[I];
			if (Cat == Framing || NotInWalls.Contains(Cat) || Reg->Ceiling[I] || !Reg->CanPlace(I)) { continue; }
			const FVector Size = Reg->SizeOf(I), D = ThingAt(I).Center - P.Pivot;
			const double Rot = ThingAt(I).Rot;
			const double Dn = FMath::Abs(FVector::DotProduct(D, P.N)), Du = FMath::Abs(FVector::DotProduct(D, P.U));
			if (Dn > P.HalfN + 1.0 || Du > P.HalfU + 0.05 || FMath::Abs(D.Y) > P.HalfY + 0.35) { continue; }
			const double Hn = Reach(Size, Rot, P.N), Hu = Reach(Size, Rot, P.U);
			// Mostly along this wall, not round the corner on the next one.
			const double Over = FMath::Min(Du + Hu, P.HalfU + 0.05) + FMath::Min(Hu - Du, P.HalfU + 0.05);
			if (Over < 1.5 * Hu) { continue; }
			if (Dn + Hn <= P.HalfN + 0.09) { Add(I); continue; }
			if (InWalls.Contains(Cat) && Dn < P.HalfN + 0.03 && Hn < 0.2) { Add(I); continue; }
			if (!Hangs.Contains(Cat)) { continue; }
			if (Devices.Contains(Cat) && Size.Y < 0.06 && Size.Y < Hn) { continue; }                            // on the ceiling, beside the wall
			if (Cat == "cabinets" && D.Y - Size.Y * 0.5 < 0.9 - P.HalfY) { continue; }                          // it stands on the floor
			// The end of a cabinet, a shelf or a grille that hangs on the next wall touches this one: its back is not to it.
			const bool bBackKnown = Cat == "cabinets" || Cat == "closet_shelving" || (Size.Z < Size.X * 0.7 && !InWalls.Contains(Cat));
			if (bBackKnown && FMath::Abs(FVector::DotProduct(AlongZ(Rot), P.N)) < 0.7) { continue; }
			if (Dn - Hn > Face - 0.03 && Dn - Hn < Face + 0.045) { Add(I); }
		}
	}
	for (int32 K = 0; K < P.Own.Num() + P.Carried.Num(); ++K)
	{
		const int32 I = K < P.Own.Num() ? P.Own[K] : P.Carried[K - P.Own.Num()];
		if (const TArray<int32>* W = Mv.With.Find(I)) { for (const int32 J : *W) { Add(J); } }
	}
	// A device's box in the wall or over the ceiling, and a pipe's straps, copper beside its line set and the like.
	if (P.How == EHow::Run)
	{
		const TArray<FHabershamSeg>& Segs = Reg->RunNow(P.Record);
		const FHabershamSeg& M = Segs[P.Seg];
		const FVector X = (M.Q - M.P).GetSafeNormal();
		const double L = FVector::Dist(M.P, M.Q), Thick = FMath::Max(M.R, 0.5 * FMath::Max(M.W, M.H));
		for (int32 K = 0; K < Segs.Num(); ++K)
		{
			const FHabershamSeg& S = Segs[K];
			if (K == P.Seg) { continue; }
			const FVector C = (S.P + S.Q) * 0.5;
			if (S.Kind == 2 || FVector::Dist(S.P, S.Q) < 0.12)
			{
				if (S.Kind == 0 || FMath::PointDistToSegment(C, M.P, M.Q) > Thick + 0.06) { continue; }
				bool bShared = false;      // a box other runs end in stays where it is
				for (int32 J = 0; J < Segs.Num() && !bShared; ++J) { bShared = J != K && J != P.Seg && Segs[J].Kind != 2 && FVector::Dist(Segs[J].P, Segs[J].Q) >= 0.12 && (S.Holds(Segs[J].P) || S.Holds(Segs[J].Q)); }
				if (!bShared) { P.Segs.FindOrAdd(P.Record).Add(K); }
				continue;
			}
			const FVector Y = (S.Q - S.P).GetSafeNormal();
			if (FMath::Abs(FVector::DotProduct(X, Y)) < 0.999) { continue; }
			const double A = FVector::DotProduct(S.P - M.P, X), E = FVector::DotProduct(S.Q - M.P, X);
			const double Over = FMath::Min(FMath::Max(A, E), L) - FMath::Max(FMath::Min(A, E), 0.0), Len = FVector::Dist(S.P, S.Q);
			const double Side = (S.P - M.P - X * A).Size(), Mine2 = Thick + FMath::Max(S.R, 0.5 * FMath::Max(S.W, S.H));
			if (Over > 0.8 * Len && Over > 0.6 * L && Side < Mine2 + 0.006 && Side > 0.0) { P.Segs.FindOrAdd(P.Record).Add(K); }
		}
	}
}

FPick AHabersham4DGameMode::PickFor(const FHabershamHit& Hit, bool bWhole)
{
	FPick P;
	const int32 I = Hit.Record;
	if (I < 0 || !CanMove(I)) { return P; }
	P.Record = I;
	P.Seg = Hit.Seg;
	P.At = Hit.At;
	const FName Cat = Mv.Cat[I];
	P.Name = Reg->CategoryLabel(I);
	if (Hit.Seg >= 0)
	{
		const TArray<FHabershamSeg>& Segs = Reg->RunNow(I);
		if (!Segs.IsValidIndex(Hit.Seg)) { return FPick(); }
		const FHabershamSeg& S = Segs[Hit.Seg];
		P.How = EHow::Run;
		P.Segs.Add(I, TSet<int32>{ Hit.Seg });
		P.Pivot = (S.P + S.Q) * 0.5;
		FVector Flat(S.Q.X - S.P.X, 0.0, S.Q.Z - S.P.Z);
		if (Flat.Size() < 0.01 || S.Kind == 2) { Flat = AlongX(Reg->RotOf(I)); }
		P.U = Flat.GetSafeNormal();
		P.N = FVector(-P.U.Z, 0.0, P.U.X);
		P.Name += S.Kind == 0 ? FString::Printf(TEXT(": %.1f in. round, %s long"), S.R * 2.0 / 0.0254, *FeetAndInches(FVector::Dist(S.P, S.Q)))
			: S.Kind == 1 ? FString::Printf(TEXT(": %.1f x %.1f in., %s long"), S.W / 0.0254, S.H / 0.0254, *FeetAndInches(FVector::Dist(S.P, S.Q))) : FString(TEXT(": box or fitting"));
		CarryWith(P);
		return P;
	}
	const FHabershamPlace At = ThingAt(I);
	P.Own = { I };
	P.Pivot = At.Center;
	P.U = Reg->SizeOf(I).X >= Reg->SizeOf(I).Z ? AlongX(At.Rot) : AlongZ(At.Rot);
	P.N = FVector(-P.U.Z, 0.0, P.U.X);
	if (bWhole && (Cat == Framing || (Skins.Contains(Cat) && !Reg->Ceiling[I])))
	{
		// On a piece that closes a gap the click is beside the sheet it is like (ElementsPatches.cpp): the nearest of that.
		const FVector X = AlongX(Reg->RotOf(I)), Z = AlongZ(Reg->RotOf(I)), Half = Reg->SizeOf(I) * 0.5, D = Hit.At - Reg->CenterOf(I);
		const FVector On = Reg->CenterOf(I) + X * FMath::Clamp(FVector::DotProduct(D, X), -Half.X, Half.X) + FVector(0.0, FMath::Clamp(D.Y, -Half.Y, Half.Y), 0.0) + Z * FMath::Clamp(FVector::DotProduct(D, Z), -Half.Z, Half.Z);
		const int32 F = Cat == Framing ? I : FramingBehind(I, On);
		if (F >= 0)
		{
			WallOf(F, P);
			CarryWith(P);
			return P;
		}
	}
	CarryWith(P);
	const FVector Size = Reg->SizeOf(I);
	if (InWalls.Contains(Cat))
	{
		P.How = EHow::InWall;
		if (const TArray<int32>* W = Mv.With.Find(I))      // an open door does not lie along its wall; its frame does
		{
			for (const int32 J : *W) { if (Mv.Cat[J] == "door_frames") { P.U = AlongX(Reg->RotOf(J)); P.N = FVector(-P.U.Z, 0.0, P.U.X); P.Pivot = Reg->CenterOf(J); } }
		}
		if (const int32* Door = Reg->DoorOf.Find(I))      // the working leaf of a patio door: along the whole of it
		{
			const FVector F = Reg->SizeOf(*Door);
			P.U = F.X >= F.Z ? AlongX(Reg->RotOf(*Door)) : AlongZ(Reg->RotOf(*Door));
			P.N = FVector(-P.U.Z, 0.0, P.U.X);
			P.Pivot = Reg->CenterOf(*Door);
		}
		return P;
	}
	// On which wall? The nearest face behind it, looking back from in front of it, each way.
	auto IsFace = [this](int32 J) { return IsWallFace(J); };
	auto IsLid = [this](int32 J) { return (Mv.Cat[J] == "drywall" && Reg->Ceiling[J]) || Mv.Cat[J] == "floor_framing" || Mv.Cat[J] == "soffit" || Mv.Cat[J] == "struct_trim"; };
	const bool bFlatUp = Devices.Contains(Cat) && Size.Y < 0.06 && Size.Y < FMath::Min(Size.X, Size.Z);
	if (Hangs.Contains(Cat) && !bFlatUp && !Reg->Ceiling[I])
	{
		double Best = 0.12;
		for (int32 K = 0; K < 4; ++K)
		{
			const FVector Out = AlongX(At.Rot + 90.0 * K);
			const double Half = Reach(Size, At.Rot, Out);
			const FHabershamHit F = Reg->PickExact(At.Center + Out * 0.3, -Out, Half + 0.6, IsFace);
			if (F.Record < 0) { continue; }
			const double Off = F.Dist - 0.3;      // its center, out from the face
			if (FMath::Abs(Off - Half) < Best) { Best = FMath::Abs(Off - Half); P.How = EHow::Hung; P.N = Out; P.U = FVector(Out.Z, 0.0, -Out.X); P.Off = Off; }
		}
		if (P.How == EHow::Hung) { return P; }
	}
	if (bFlatUp || Reg->Ceiling[I] || Reg->PickExact(At.Center, FVector(0, 1, 0), Size.Y * 0.5 + 0.12, IsLid).Record >= 0) { P.How = EHow::Ceiling; }
	return P;
}

/** Where the runs that stay are joined to what was picked up. */
void AHabersham4DGameMode::FindJoints()
{
	using FRef = FHabershamMoves::FRef;
	FPick& P = Mv.Held;
	Mv.Pulls.Reset();
	Mv.Tees.Reset();
	const int32 B = Reg->BuildingId[P.Record];
	// The things a run may end in, a little larger than they are drawn: the box is behind the plate.
	struct FHolder { FHabershamPlace At; FVector Half, Mid; };
	TArray<FHolder> Holders;
	FBox Near(ForceInit);
	if (P.How != EHow::Wall)
	{
		for (const int32 I : P.Own)
		{
			const bool bPlumbed = Plumbed.Contains(Mv.Cat[I]);
			if (!Devices.Contains(Mv.Cat[I]) && !bPlumbed) { continue; }
			const FVector Size = Reg->SizeOf(I);
			FVector Grow(bPlumbed ? 0.12 : 0.05), Mid = FVector::ZeroVector;
			if (bPlumbed) { Grow.Y = 0.15; Mid.Y = -0.1; }
			else { Grow[Size.X <= Size.Y && Size.X <= Size.Z ? 0 : Size.Y <= Size.Z ? 1 : 2] = 0.15; }
			Holders.Add({ ThingAt(I), Size * 0.5 + Grow, Mid });
			Near += Reg->Boxes[I].ExpandBy(0.3);
		}
	}
	auto InHolder = [&](const FVector& X)
	{
		for (const FHolder& H : Holders)
		{
			const FVector L = FQuat(FVector(0, 1, 0), -FMath::DegreesToRadians(H.At.Rot)).RotateVector(X - H.At.Center) - H.Mid;
			if (FMath::Abs(L.X) <= H.Half.X && FMath::Abs(L.Y) <= H.Half.Y && FMath::Abs(L.Z) <= H.Half.Z) { return true; }
		}
		return false;
	};
	for (const auto& R : P.Segs) { for (const int32 K : R.Value) { const FHabershamSeg S = Reg->RunNow(R.Key)[K]; Near += FBox(S.P.ComponentMin(S.Q), S.P.ComponentMax(S.Q)).ExpandBy(0.3); } }
	if (!Near.IsValid) { return; }
	struct FOne { FRef R; FHabershamSeg S; int32 System; };
	TArray<FOne> Go, Stay;
	for (int32 I = 0; I < Reg->Num(); ++I)
	{
		if (Reg->BuildingId[I] != B || !Reg->Boxes[I].Intersect(Near) || !Reg->IsRun(I)) { continue; }
		const TArray<FHabershamSeg>& Segs = Reg->RunNow(I);
		const TSet<int32>* Mine = P.Segs.Find(I);
		for (int32 K = 0; K < Segs.Num(); ++K)
		{
			const FHabershamSeg& S = Segs[K];
			if (Mine && Mine->Contains(K)) { Go.Add({ { I, K }, S, SystemOf(Mv.Cat[I]) }); continue; }
			if (Near.Intersect(FBox(S.P.ComponentMin(S.Q), S.P.ComponentMax(S.Q)))) { Stay.Add({ { I, K }, S, SystemOf(Mv.Cat[I]) }); }
		}
	}
	// What is held at both ends goes along whole, and so does a box behind a device.
	for (bool bMore = true; bMore; )
	{
		bMore = false;
		for (int32 K = Stay.Num() - 1; K >= 0; --K)
		{
			const FOne& S = Stay[K];
			bool bP = false, bQ = false;
			if (S.S.Kind == 2) { bP = bQ = InHolder((S.S.P + S.S.Q) * 0.5); }
			else
			{
				bP = InHolder(S.S.P);
				bQ = InHolder(S.S.Q);
				for (const FOne& G : Go)
				{
					if (G.System != S.System || (bP && bQ)) { continue; }
					bP |= G.S.Holds(S.S.P);
					bQ |= G.S.Holds(S.S.Q);
				}
			}
			if (!bP || !bQ) { continue; }
			P.Segs.FindOrAdd(S.R.Record).Add(S.R.Seg);
			Go.Add(FOne(S));
			Stay.RemoveAtSwap(K);
			bMore = true;
		}
	}
	for (const FOne& S : Stay)
	{
		if (S.S.Kind == 2) { continue; }
		for (int32 End = 0; End < 2; ++End)
		{
			const FVector At = End ? S.S.Q : S.S.P;
			bool bHeld = InHolder(At);
			for (int32 K = 0; K < Go.Num() && !bHeld; ++K) { bHeld = Go[K].System == S.System && Go[K].S.Holds(At); }
			if (!bHeld) { continue; }
			FHabershamMoves::FPull Pull;
			Pull.Stays = S.R;
			Pull.bAtQ = End == 1;
			// It may shrink, but not past the next branch on it.
			const FVector Far = End ? S.S.P : S.S.Q, X = (At - Far).GetSafeNormal();
			const double L = FVector::Dist(At, Far);
			for (const FOne& O : Stay)
			{
				if (O.System != S.System || &O == &S) { continue; }
				for (const FVector& E : { O.S.P, O.S.Q })
				{
					const double Branch = FVector::DotProduct(E - Far, X);
					if (Branch > 0.0 && Branch < L - 0.02 && S.S.Holds(E)) { Pull.Keep = FMath::Max(Pull.Keep, Branch); }
				}
			}
			Mv.Pulls.Add(Pull);
		}
	}
	for (const FOne& G : Go)
	{
		if (G.S.Kind == 2) { continue; }
		for (const FVector& E : { G.S.P, G.S.Q })
		{
			// Somebody that goes, or an end that is pulled along, already holds this one.
			for (const FOne& S : Stay)
			{
				if (S.System != G.System || !S.S.Holds(E) || (S.S.Kind != 2 && (FVector::Dist(E, S.S.P) < 0.01 || FVector::Dist(E, S.S.Q) < 0.01))) { continue; }
				if (S.S.Kind != 2 && (G.S.Holds(S.S.P) || G.S.Holds(S.S.Q))) { continue; }
				if (Mv.Tees.ContainsByPredicate([&](const FHabershamMoves::FTee& Tee) { return Tee.Stays.Record == S.R.Record && Tee.Stays.Seg == S.R.Seg && FVector::Dist(Tee.At, E) < 0.01; })) { continue; }
				Mv.Tees.Add({ G.R, S.R, E });
			}
		}
	}
}

int32 AHabersham4DGameMode::RunIslands(const TArray<int32>& Runs)
{
	struct FOne { FHabershamSeg S; int32 System; FBox B; };
	TArray<FOne> All;
	for (const int32 I : Runs) { for (const FHabershamSeg& S : Reg->RunNow(I)) { All.Add({ S, SystemOf(Mv.Cat[I]), FBox(S.P.ComponentMin(S.Q), S.P.ComponentMax(S.Q)).ExpandBy(FMath::Max3(S.R, S.W, S.H) + 0.02) }); } }
	TArray<int32> Root;
	for (int32 K = 0; K < All.Num(); ++K) { Root.Add(K); }
	auto Find = [&](int32 K) { while (Root[K] != K) { K = Root[K] = Root[Root[K]]; } return K; };
	for (int32 A = 0; A < All.Num(); ++A)
	{
		for (int32 B = A + 1; B < All.Num(); ++B)
		{
			if (All[A].System != All[B].System || !All[A].B.Intersect(All[B].B)) { continue; }
			const FHabershamSeg& X = All[A].S;
			const FHabershamSeg& Y = All[B].S;
			if ((X.Kind != 2 && (Y.Holds(X.P) || Y.Holds(X.Q))) || (Y.Kind != 2 && (X.Holds(Y.P) || X.Holds(Y.Q)))) { Root[Find(A)] = Find(B); }
		}
	}
	int32 N = 0;
	for (int32 K = 0; K < All.Num(); ++K) { N += Root[K] == K ? 1 : 0; }
	return N;
}
