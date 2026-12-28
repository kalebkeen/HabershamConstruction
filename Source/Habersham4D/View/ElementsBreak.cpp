// Holes in the buildings, for zombie mode (Game/GameModeBreach.cpp). A record that is hit is not swapped for a broken model:
// studs and siding boards are already drawn one by one, so those in the hole are cut to what is left of them; plain sheets
// (drywall, insulation, gypcrete, flooring) are drawn again from boxes and half boxes that follow a ragged edge; small things
// such as outlets, doors and windows go whole. Each record keeps the list of its holes and is worked out again from all of them.
// Lengths here are Unreal centimeters, in the frame of the record: x and y along its own sides, z up.
#include "View/ElementsActor.h"
#include "Habersham4D.h"
#include "Data/HabershamCoords.h"
#include "View/GlbMeshes.h"
#include "View/UnitMeshes.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "Misc/Paths.h"

namespace
{
	/** Boxes that can lose a part of themselves. */
	const TSet<FString> WallSheets = { TEXT("drywall"), TEXT("baseboard"), TEXT("base_shoe"), TEXT("hat_channel"), TEXT("wrb"), TEXT("wall_insulation"), TEXT("stucco"), TEXT("siding"), TEXT("exterior_trim"),
		TEXT("backsplash"), TEXT("countertops"), TEXT("grab_bar_blocking") };
	const TSet<FString> FloorSheets = { TEXT("floor_finish"), TEXT("carpet"), TEXT("gypcrete"), TEXT("floor_framing"), TEXT("attic_insulation"), TEXT("floor_transitions") };
	/** Not touched: the ground and what is poured on it, stairs and balconies, the roof, and pipes and ducts that are one model for a whole floor. */
	const TSet<FString> Lasting = { TEXT("slab"), TEXT("footing"), TEXT("footing_rebar"), TEXT("footing_trench"), TEXT("slab_forms"), TEXT("termite_treatment"), TEXT("under_slab_plumbing"), TEXT("under_slab_electrical"),
		TEXT("wire_mesh"), TEXT("building_pad"), TEXT("sub_base"), TEXT("vapor_barrier"), TEXT("patio_slab"), TEXT("condenser_pad"), TEXT("stairs"), TEXT("balcony"), TEXT("roofing"), TEXT("roof_decking"), TEXT("roof_underlayment"),
		TEXT("roof_trusses"), TEXT("draftstops"), TEXT("fascia"), TEXT("gutters"), TEXT("plumbing_rough"), TEXT("hvac_rough"), TEXT("electrical_rough"), TEXT("sprinkler_piping"), TEXT("fire_alarm_rough"), TEXT("struct_slab"),
		TEXT("struct_footing"), TEXT("struct_roof"), TEXT("struct_roof_deck"), TEXT("deliveries"), TEXT("landscape"), TEXT("mulch") };
	/** Of those, cut where a hole goes through a floor. */
	const TSet<FString> Pipes = { TEXT("plumbing_rough"), TEXT("hvac_rough"), TEXT("electrical_rough"), TEXT("sprinkler_piping"), TEXT("fire_alarm_rough") };
	const TSet<FString> Glassy = { TEXT("windows"), TEXT("blinds"), TEXT("mirrors"), TEXT("shower_doors"), TEXT("patio_doors") };
	const FLinearColor Lumber(0.52f, 0.36f, 0.19f);
	constexpr double FloorHalf = AHabershamElements::FloorDeep * 0.5;
	const FTransform Hidden(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector);
	const FTransform Below(FQuat::Identity, FVector(0, 0, -60000.0), FVector(0.01));

	/** Lines across a side: its ends, and every Step in the part a hole may touch. */
	TArray<double> LinesOver(double Half, double From, double To, double Step)
	{
		TArray<double> G = { -Half };
		for (double X = FMath::Max(-Half, FMath::FloorToDouble(From / Step) * Step); X < FMath::Min(Half, To + Step); X += Step) { if (X > G.Last() + 2.0 && X < Half - 2.0) { G.Add(X); } }
		G.Add(Half);
		return G;
	}
}

double FHabershamHole::Edge(const FVector& P, double Bigger) const
{
	FVector D = P - At;
	double Deep = FMath::Abs(FVector::DotProduct(D, Normal));
	if (Under > 0.0 && D.Z < 0.0) { Deep = FMath::Max(0.0, Deep - Under); }
	D -= Normal * FVector::DotProduct(D, Normal);
	if (Down > 0.0 && D.Z < 0.0) { D.Z = FMath::Min(0.0, D.Z + Down); }      // a doorway rather than a round hole
	const double R = Radius * Bigger;
	const double Ragged = FMath::PerlinNoise3D((P + Seed) / 24.0) * FMath::Min(16.0, R * 0.30) + FMath::PerlinNoise3D((P - Seed) / 8.0) * FMath::Min(7.0, R * 0.14);
	return FMath::Sqrt(D.SizeSquared() + FMath::Square(FMath::Max(0.0, Deep - Depth) * 1.6)) - R + Ragged;
}

int32 AHabershamElements::PoolFor(UStaticMesh* Mesh, UMaterialInterface* Material, bool bHits)
{
	for (int32 K = 0; K < BreakPools.Num(); ++K) { if (BreakPools[K]->GetStaticMesh() == Mesh && (bHits ? K == HitPool : K != HitPool && BreakPools[K]->GetMaterial(0) == Material)) { return K; } }
	UInstancedStaticMeshComponent* C = NewObject<UInstancedStaticMeshComponent>(this);
	C->SetupAttachment(Root);
	C->SetMobility(EComponentMobility::Movable);
	C->SetStaticMesh(Mesh);
	C->SetAffectDistanceFieldLighting(false);
	if (bHits)
	{
		C->SetHiddenInGame(true);
		C->SetVisibility(false);
		C->SetCastShadow(false);
		C->SetCollisionProfileName(TEXT("BlockAll"));
		HitPool = BreakPools.Num();
	}
	else
	{
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		if (Material) { C->SetMaterial(0, Material); }
		C->SetNumCustomDataFloats(4);
	}
	C->RegisterComponent();
	FreeParts.AddDefaulted();
	PoolDirty.Add(0);
	return BreakPools.Add(C);
}

void AHabershamElements::AddPart(FBroken& B, int32 Pool, const FTransform& X, const FLinearColor& C, float Yaw)
{
	UInstancedStaticMeshComponent* P = BreakPools[Pool];
	int32 N;
	if (FreeParts[Pool].Num() > 0) { N = FreeParts[Pool].Pop(EAllowShrinking::No); P->UpdateInstanceTransform(N, X, true, false, true); }
	else { N = P->AddInstance(X, true); }
	if (Pool != HitPool) { P->SetCustomData(N, TArray<float>{ C.R, C.G, C.B, Yaw }, false); }
	PoolDirty[Pool] = 1;
	B.Parts.Emplace(Pool, N);
}

void AHabershamElements::Unhit(int32 I)
{
	if (!CollisionOf.IsValidIndex(I) || CollisionOf[I] < 0) { return; }
	CollisionBoxes->UpdateInstanceTransform(CollisionOf[I], Below, true, false, true);
	CollisionOf[I] = -1;
}

/** Cuts all its holes into a sheet, or into the box a wall is bumped into; true when anything went. */
bool AHabershamElements::CutSheet(int32 I, FBroken& B, bool bDraw, bool bHits, double Bigger)
{
	const FTransform Rec(Xforms[I].GetRotation(), Xforms[I].GetLocation());
	const FVector Half = Xforms[I].GetScale3D() * 50.0;
	const int32 N = Half.X <= Half.Y && Half.X <= Half.Z ? 0 : Half.Y <= Half.Z ? 1 : 2, U = (N + 1) % 3, V = (N + 2) % 3;
	FBox2D Near(ForceInit);
	for (const FHabershamHole& H : B.Holes)
	{
		const FVector L = Rec.InverseTransformPosition(H.At), D = Rec.InverseTransformVector(FVector(0, 0, -H.Down));
		const double R = H.Radius * Bigger * 1.25;
		// Down through a floor it also runs along the walls it meets.
		const bool bAlong = FMath::Abs(H.Normal.Z) > 0.7;
		const FVector Up = Rec.InverseTransformVector(FVector(0, 0, bAlong ? H.Depth : 0.0)), Low = Rec.InverseTransformVector(FVector(0, 0, bAlong ? -H.Depth - H.Under : 0.0));
		for (const FVector& P : { L, L + D, L + Up, L + Low }) { Near += FVector2D(P[U] - R, P[V] - R); Near += FVector2D(P[U] + R, P[V] + R); }
	}
	const double Step = FMath::Clamp(B.Holes[0].Radius * 0.13, 6.0, 12.0);
	const TArray<double> GU = LinesOver(Half[U], Near.Min.X, Near.Max.X, Step), GV = LinesOver(Half[V], Near.Min.Y, Near.Max.Y, Step);
	const int32 NU = GU.Num(), NV = GV.Num();
	// What only tore up the surface leaves the box you stand on as it is.
	const bool bSkins = B.Holes.ContainsByPredicate([](const FHabershamHole& H) { return H.bSkin; });
	bHits &= B.Holes.ContainsByPredicate([](const FHabershamHole& H) { return !H.bSkin; });
	TArray<float> F, Deep;
	F.SetNumUninitialized(NU * NV);
	if (bHits && bSkins) { Deep.SetNumUninitialized(NU * NV); }
	bool bAny = false;
	for (int32 b = 0; b < NV; ++b)
	{
		for (int32 a = 0; a < NU; ++a)
		{
			FVector L = FVector::ZeroVector;
			L[U] = GU[a];
			L[V] = GV[b];
			const FVector P = Rec.TransformPosition(L);
			double E = 1e9;
			double Through = 1e9;
			for (const FHabershamHole& H : B.Holes) { const double Off = H.Edge(P, Bigger); E = FMath::Min(E, Off); if (!H.bSkin) { Through = FMath::Min(Through, Off); } }
			F[b * NU + a] = (float)E;
			if (Deep.Num() > 0) { Deep[b * NU + a] = (float)Through; }
			bAny |= E < 0.0;
		}
	}
	if (!bAny) { return false; }
	const float Yaw = YawOf(I);
	const FLinearColor Color = ColorNow[I];
	const int32 Boxed = bDraw ? PoolFor(HabershamUnitMeshes::Get(TEXT("box"), this), Batches[BatchOf[I]]->GetMaterial(0), false) : -1;
	const int32 Halved = bDraw ? PoolFor(HabershamUnitMeshes::Get(TEXT("wedge"), this), Batches[BatchOf[I]]->GetMaterial(0), false) : -1;
	const int32 Hits = bHits ? PoolFor(CollisionBoxes->GetStaticMesh(), nullptr, true) : -1;
	auto Box = [&](int32 Pool, double U0, double U1, double V0, double V1)
	{
		if (U1 - U0 < 0.4 || V1 - V0 < 0.4) { return; }
		FVector C = FVector::ZeroVector, S = Half * 2.0;
		C[U] = (U0 + U1) * 0.5; S[U] = U1 - U0;
		C[V] = (V0 + V1) * 0.5; S[V] = V1 - V0;
		AddPart(B, Pool, FTransform(FQuat::Identity, C, S / 100.0) * Rec, Color, Yaw);
	};
	/** Half a box: its square corner at U0, V0, its sides running Du and Dv (signed) from there. */
	auto Wedge = [&](double U0, double V0, double Du, double Dv)
	{
		if (FMath::Abs(Du) < 0.6 || FMath::Abs(Dv) < 0.6) { return; }
		FVector X = FVector::ZeroVector, Y = FVector::ZeroVector, C = FVector::ZeroVector;
		X[U] = FMath::Sign(Du);
		Y[V] = FMath::Sign(Dv);
		C[U] = U0 + Du * 0.5;
		C[V] = V0 + Dv * 0.5;
		const FQuat Q(FMatrix(X, Y, FVector::CrossProduct(X, Y), FVector::ZeroVector));
		AddPart(B, Halved, FTransform(Q, C, FVector(FMath::Abs(Du), FMath::Abs(Dv), Half[N] * 2.0) / 100.0) * Rec, Color, Yaw);
	};
	// Whole squares first, as few boxes as a simple rule finds; then the squares the edge runs through.
	const int32 CU = NU - 1, CV = NV - 1;
	TArray<uint8> Kept;
	auto FillWith = [&](int32 Pool)
	{
		for (int32 b = 0; b < CV; ++b)
		{
			for (int32 a = 0; a < CU; ++a)
			{
				if (Kept[b * CU + a] != 1) { continue; }
				int32 a2 = a, b2 = b + 1;
				while (a2 < CU && Kept[b * CU + a2] == 1) { ++a2; }
				for (; b2 < CV; ++b2)
				{
					bool bAll = true;
					for (int32 K = a; K < a2 && bAll; ++K) { bAll = Kept[b2 * CU + K] == 1; }
					if (!bAll) { break; }
				}
				for (int32 y = b; y < b2; ++y) { for (int32 x = a; x < a2; ++x) { Kept[y * CU + x] = 2; } }
				Box(Pool, GU[a], GU[a2], GV[b], GV[b2]);
			}
		}
	};
	auto At = [&](int32 a, int32 b) { return F[b * NU + a]; };
	if (bHits)
	{
		if (Deep.Num() > 0) { Swap(F, Deep); }
		Kept.Init(0, CU * CV);
		for (int32 b = 0; b < CV; ++b) { for (int32 a = 0; a < CU; ++a) { Kept[b * CU + a] = At(a, b) + At(a + 1, b) + At(a, b + 1) + At(a + 1, b + 1) > 0.0f ? 1 : 0; } }
		FillWith(Hits);
		if (Deep.Num() > 0) { Swap(F, Deep); }
	}
	if (!bDraw) { return true; }
	Kept.Init(0, CU * CV);
	for (int32 b = 0; b < CV; ++b) { for (int32 a = 0; a < CU; ++a) { Kept[b * CU + a] = At(a, b) >= 0.0f && At(a + 1, b) >= 0.0f && At(a, b + 1) >= 0.0f && At(a + 1, b + 1) >= 0.0f ? 1 : 0; } }
	FillWith(Boxed);
	for (int32 b = 0; b < CV; ++b)
	{
		for (int32 a = 0; a < CU; ++a)
		{
			if (Kept[b * CU + a] != 0) { continue; }
			// Corners round the square, and how far along each side from the first of them the edge crosses.
			const double Us[4] = { GU[a], GU[a + 1], GU[a + 1], GU[a] }, Vs[4] = { GV[b], GV[b], GV[b + 1], GV[b + 1] };
			const float E[4] = { At(a, b), At(a + 1, b), At(a + 1, b + 1), At(a, b + 1) };
			int32 In = 0;
			for (int32 K = 0; K < 4; ++K) { In += E[K] >= 0.0f ? 1 : 0; }
			if (In == 0) { continue; }
			auto Cross = [&](int32 From, int32 To) { return FMath::Clamp((double)E[From] / ((double)E[From] - E[To]), 0.0, 1.0); };
			const double Lu = GU[a + 1] - GU[a], Lv = GV[b + 1] - GV[b];
			for (int32 K = 0; K < 4; ++K)
			{
				const int32 Next = (K + 1) % 4, Opp = (K + 2) % 4, Prev = (K + 3) % 4;
				const int32 OnU = Us[Next] != Us[K] ? Next : Prev, OnV = OnU == Next ? Prev : Next;      // its neighbors along U and along V
				const double Du = Us[OnU] - Us[K], Dv = Vs[OnV] - Vs[K];
				if (E[K] >= 0.0f && E[OnU] < 0.0f && E[OnV] < 0.0f) { Wedge(Us[K], Vs[K], Du * Cross(K, OnU), Dv * Cross(K, OnV)); }      // one corner left
				else if (In == 3 && E[K] < 0.0f)      // one corner gone
				{
					const double Cu = 1.0 - Cross(OnU, K), Cv = 1.0 - Cross(OnV, K);      // how much of each side is gone
					const double Um = Us[K] + Du * Cu, Vm = Vs[K] + Dv * Cv;
					Box(Boxed, GU[a], GU[a + 1], FMath::Min(Vm, Vs[Opp]), FMath::Max(Vm, Vs[Opp]));
					Box(Boxed, FMath::Min(Um, Us[Opp]), FMath::Max(Um, Us[Opp]), FMath::Min(Vs[K], Vm), FMath::Max(Vs[K], Vm));
					Wedge(Um, Vm, Us[K] - Um, Vs[K] - Vm);
				}
			}
			if (In != 2) { continue; }
			// A side left: a box as deep as the shallower end and half a box on it.
			for (int32 K = 0; K < 4; ++K)
			{
				const int32 Next = (K + 1) % 4, Prev = (K + 3) % 4, Opp = (K + 2) % 4;
				if (E[K] < 0.0f || E[Next] < 0.0f) { continue; }
				const double A = Cross(K, Prev), C = Cross(Next, Opp), Low = FMath::Min(A, C);
				const bool bAlongU = Us[Next] != Us[K];
				if (bAlongU)
				{
					const double S = FMath::Sign(Vs[Prev] - Vs[K]) * Lv, V1 = Vs[K] + S * Low;
					Box(Boxed, GU[a], GU[a + 1], FMath::Min(Vs[K], V1), FMath::Max(Vs[K], V1));
					if (A > C) { Wedge(Us[K], V1, Us[Next] - Us[K], S * (A - C)); } else { Wedge(Us[Next], V1, Us[K] - Us[Next], S * (C - A)); }
				}
				else
				{
					const double S = FMath::Sign(Us[Prev] - Us[K]) * Lu, U1 = Us[K] + S * Low;
					Box(Boxed, FMath::Min(Us[K], U1), FMath::Max(Us[K], U1), GV[b], GV[b + 1]);
					if (A > C) { Wedge(U1, Vs[K], S * (A - C), Vs[Next] - Vs[K]); } else { Wedge(U1, Vs[Next], S * (C - A), Vs[K] - Vs[Next]); }
				}
			}
		}
	}
	return true;
}

/** Studs, siding boards, balusters, cabinets: what stands in the hole goes, a stud or a board is cut to what is left of it. */
int32 AHabershamElements::CutTiles(int32 I, FBroken& B, const FString& Cat)
{
	const TArray<FTransform>& Tiles = TileXforms[I];
	const bool bStuds = Cat == TEXT("wall_framing"), bBoards = Cat == TEXT("siding");
	const double Bigger = bBoards ? 0.93 : bStuds ? 0.9 : 1.0;
	UInstancedStaticMeshComponent* Whole = Batches[BatchOf[I]];
	if (B.Gone.Num() == 0) { B.Gone.SetNumZeroed(Tiles.Num()); }
	auto Edge = [&](const FVector& P) { double E = 1e9; for (const FHabershamHole& H : B.Holes) { E = FMath::Min(E, H.Edge(P, Bigger)); } return E; };
	int32 Now = 0;
	for (int32 K = 0; K < Tiles.Num(); ++K)
	{
		const FTransform& X = Tiles[K];
		const FVector Size = X.GetScale3D() * 100.0;
		// Along its length: the stud at the near end of its module, the middle of a board.
		const int32 Along = bStuds ? 2 : 0;
		const int32 N = FMath::Clamp(FMath::CeilToInt32(Size[Along] / 5.0), 4, 80);
		TArray<TPair<double, double>, TInlineAllocator<8>> Left;
		bool bHit = false;
		double From = -1.0;
		for (int32 S = 0; S <= N; ++S)
		{
			FVector L = FVector::ZeroVector;
			if (bStuds) { L.X = -45.0; }
			L[Along] = -50.0 + 100.0 * S / N;
			const bool bIn = S < N && Edge(X.TransformPosition(L + (Along == 2 ? FVector(0, 0, 50.0 / N) : FVector(50.0 / N, 0, 0)))) >= 0.0;
			if (S < N && !bIn) { bHit = true; }
			if (bIn && From < 0.0) { From = (double)S / N; }
			if (!bIn && From >= 0.0) { Left.Emplace(From, (double)S / N); From = -1.0; }
		}
		if (!bHit) { continue; }
		if (!B.Gone[K])
		{
			B.Gone[K] = 1;
			++Now;
			Whole->UpdateInstanceTransform(SlotOf[I] + K, FTransform(FQuat::Identity, X.GetLocation(), FVector::ZeroVector), true, false, true);
			BatchDirty[BatchOf[I]] = 1;
		}
		if (bBoards)
		{
			const int32 Pool = PoolFor(Whole->GetStaticMesh(), Whole->GetMaterial(0), false);
			for (const auto& P : Left) { AddPart(B, Pool, FTransform(FQuat::Identity, FVector((P.Key + P.Value) * 50.0 - 50.0, 0, 0), FVector(P.Value - P.Key, 1.0, 1.0)) * X, ColorNow[I], YawOf(I)); }
		}
		else if (bStuds)
		{
			const int32 Pool = PoolFor(HabershamUnitMeshes::Get(TEXT("box"), this), MaterialFor(TEXT("grab_bar_blocking")), false);
			auto Stick = [&](const FVector& C, const FVector& S) { AddPart(B, Pool, FTransform(FQuat::Identity, C, S) * X, Lumber, YawOf(I)); };
			for (const auto& P : Left) { Stick(FVector(-45.3, 0, (P.Key + P.Value) * 50.0 - 50.0), FVector(0.094, 0.98, P.Value - P.Key)); }
			// The plates above and below.
			const double T = 380.0 / FMath::Max(Size.Z, 50.0);
			if (Edge(X.TransformPosition(FVector(0, 0, 48))) >= 0.0) { Stick(FVector(0, 0, 50.0 - T), FVector(1.0, 1.0, T / 50.0)); }
			if (Edge(X.TransformPosition(FVector(0, 0, -48))) >= 0.0) { Stick(FVector(0, 0, -50.0 + T * 0.5), FVector(1.0, 1.0, T / 100.0)); }
		}
	}
	return Now;
}

/** A floor truss: drawn again as its chords and webs, sawn off where the hole is; what is left still carries. */
bool AHabershamElements::CutTruss(int32 I, FBroken& B)
{
	const FTransform Rec(Xforms[I].GetRotation(), Xforms[I].GetLocation());
	const FVector Half = Xforms[I].GetScale3D() * 50.0;
	auto Edge = [&](const FVector& L) { double E = 1e9; for (const FHabershamHole& H : B.Holes) { if (!H.bSkin) { E = FMath::Min(E, H.Edge(Rec.TransformPosition(L), 0.96)); } } return E; };
	/** The parts of a line that are left, 0 to 1. */
	auto Left = [&](const FVector& A, const FVector& Z, double Tall)
	{
		TArray<TPair<double, double>, TInlineAllocator<4>> Out;
		const int32 N = FMath::Clamp(FMath::CeilToInt32(FVector::Dist(A, Z) / 5.0), 4, 240);
		double From = -1.0;
		for (int32 S = 0; S <= N; ++S)
		{
			const FVector P = FMath::Lerp(A, Z, (S + 0.5) / N);
			const bool bIn = S < N && Edge(P) >= 0.0 && (Tall <= 0.0 || (Edge(P + FVector(0, 0, Tall)) >= 0.0 && Edge(P - FVector(0, 0, Tall)) >= 0.0));
			if (bIn && From < 0.0) { From = (double)S / N; }
			if (!bIn && From >= 0.0) { Out.Emplace(From, (double)S / N); From = -1.0; }
		}
		return Out;
	};
	const FVector End(Half.X, 0, 0);
	const auto Solid = Left(-End, End, Half.Z * 0.9);
	if (Solid.Num() == 1 && Solid[0].Key <= 0.0 && Solid[0].Value >= 1.0) { return false; }
	const int32 Pool = PoolFor(HabershamUnitMeshes::Get(TEXT("box"), this), LumberMaterial(), false), Hits = PoolFor(CollisionBoxes->GetStaticMesh(), nullptr, true);
	auto Stick = [&](const FVector& A, const FVector& Z, double Thick, double Wide)
	{
		const FVector D = Z - A;
		const double Long = D.Size();
		const FQuat Q = FRotationMatrix::MakeFromXY(D, FVector::RightVector).ToQuat();
		for (const auto& P : Left(A, Z, 0.0)) { AddPart(B, Pool, FTransform(Q, A + D * (P.Key + P.Value) * 0.5, FVector(Long * (P.Value - P.Key), Wide, Thick) / 100.0) * Rec, Lumber, YawOf(I)); }
	};
	constexpr double Chord = 3.8;
	const double Wide = Half.Y * 2.0, High = Half.Z - Chord * 0.5, In = Half.Z - Chord;
	Stick(FVector(-Half.X, 0, High), FVector(Half.X, 0, High), Chord, Wide);
	Stick(FVector(-Half.X, 0, -High), FVector(Half.X, 0, -High), Chord, Wide);
	for (const double S : { -1.0, 1.0 }) { Stick(FVector(S * (Half.X - 1.9), 0, -In), FVector(S * (Half.X - 1.9), 0, In), Chord, Wide); }
	const int32 Panels = FMath::Max(1, FMath::RoundToInt32((Half.X * 2.0 - 8.0) / 37.0));
	for (int32 K = 0; K < Panels; ++K)
	{
		const double X0 = -Half.X + 4.0 + (Half.X * 2.0 - 8.0) * K / Panels, X1 = -Half.X + 4.0 + (Half.X * 2.0 - 8.0) * (K + 1) / Panels;
		Stick(FVector(X0, 0, K % 2 ? In : -In), FVector(X1, 0, K % 2 ? -In : In), Chord, Wide * 0.96);
	}
	for (const auto& P : Solid) { AddPart(B, Hits, FTransform(FQuat::Identity, FVector((P.Key + P.Value - 1.0) * Half.X, 0, 0), FVector((P.Value - P.Key) * Half.X * 2.0, Wide, Half.Z * 2.0) / 100.0) * Rec, Lumber, 0.0f); }
	return true;
}

/** The file a model was read from (AssetMesh). */
FString AHabershamElements::ModelPath(const FString& Key) const
{
	FString Base = Key, Rest;
	if (!V2Keys.Contains(Key)) { return FPaths::Combine(FixtureDir, Key + TEXT(".glb")); }
	Key.Split(TEXT("__"), &Base, &Rest);
	return FPaths::Combine(FixtureDir, Base + TEXT("_v2") + (Rest.IsEmpty() ? FString() : TEXT("__") + Rest) + TEXT(".glb"));
}

/** Pipes, wires or ducts, one model for a whole floor of an apartment: drawn again without what is in the holes. False when none of it is. */
bool AHabershamElements::CutPipes(int32 I, FBroken& B, const FString& Fixture)
{
	auto Edge = [&](const FVector& P) { double E = 1e9; for (const FHabershamHole& H : B.Holes) { E = FMath::Min(E, H.Edge(P, 0.97)); } return E; };
	bool bCut = false;
	TArray<FVector3f> Shape;
	UStaticMesh* Mesh = HabershamGlb::Cut(ModelPath(Fixture), this, Xforms[I], Edge, Shape, bCut);
	if (!bCut) { return false; }
	B.Shape = MoveTemp(Shape);
	if (!Mesh)      // nothing left of it
	{
		Release(B.Parts);
		B.Parts.Reset();
		return true;
	}
	UMaterialInterface* Material = Batches[BatchOf[I]]->GetMaterial(0);
	if (B.PipePool < 0 && FreePipePools.Num() > 0) { B.PipePool = FreePipePools.Pop(EAllowShrinking::No); }
	if (B.PipePool < 0) { B.PipePool = PoolFor(Mesh, Material, false); }
	else { BreakPools[B.PipePool]->SetStaticMesh(Mesh); BreakPools[B.PipePool]->SetMaterial(0, Material); }
	if (B.Parts.Num() == 0) { AddPart(B, B.PipePool, Xforms[I], ColorNow[I], YawOf(I)); }
	PoolDirty[B.PipePool] = 1;
	return true;
}

/** The same for one that was rerouted (ElementsMove.cpp), which is drawn from its pieces: they end at the holes. */
bool AHabershamElements::CutRun(int32 I, FBroken& B)
{
	B.Left.Reset();
	bool bCut = false;
	for (const FHabershamSeg& S : NewRuns[I])
	{
		const int32 N = FMath::Clamp(FMath::CeilToInt32(FVector::Dist(S.P, S.Q) / 0.05), 1, 400);
		auto IsOut = [&](int32 K)
		{
			const FVector P = HabershamCoords::ToUE(FMath::Lerp(S.P, S.Q, (K + 0.5) / N));
			for (const FHabershamHole& H : B.Holes) { if (H.Edge(P, 0.97) < 0.0) { return false; } }
			return true;
		};
		for (int32 K = 0; K < N; )
		{
			if (!IsOut(K)) { bCut = true; ++K; continue; }
			int32 End = K + 1;
			while (End < N && IsOut(End)) { ++End; }
			FHabershamSeg& L = B.Left.Add_GetRef(S);
			L.P = FMath::Lerp(S.P, S.Q, (double)K / N);
			L.Q = FMath::Lerp(S.P, S.Q, (double)End / N);
			if (K > 0 || End < N) { L.Ext = 0.0; }
			K = End;
		}
	}
	return bCut;
}

void AHabershamElements::ReadPipes()
{
	if (!bPipesListed)
	{
		bPipesListed = true;
		TSet<FString> Keys;
		for (int32 I = 0; I < Records.Num(); ++I)
		{
			FString Cat, Fixture;
			if (!Existing[I] && Records[I]->TryGetStringField(TEXT("category"), Cat) && Pipes.Contains(Cat) && Records[I]->TryGetStringField(TEXT("fixture"), Fixture) && !Fixture.IsEmpty()) { Keys.Add(Fixture); }
		}
		PipesToRead = Keys.Array();
		return;
	}
	if (PipesToRead.Num() > 0) { HabershamGlb::Warm(ModelPath(PipesToRead.Pop(EAllowShrinking::No))); }
}

int32 AHabershamElements::PipesIn(const FVector& At, double R) const
{
	int32 Count = 0;
	const FVector D = HabershamCoords::FromUE(At);
	for (int32 I = 0; I < Records.Num(); ++I)
	{
		if (Boxes[I].ComputeSquaredDistanceToPoint(D) > FMath::Square(R / 100.0)) { continue; }
		FString Cat, Fixture;
		if (!Records[I]->TryGetStringField(TEXT("category"), Cat) || !Pipes.Contains(Cat)) { continue; }
		const FBroken* B = Broken.Find(I);
		if (!VisibleNow[I] && !(B && B->bSheet)) { continue; }
		Records[I]->TryGetStringField(TEXT("fixture"), Fixture);
		TArray<FVector3f> Shape;
		if (B && B->bSheet) { Shape = B->Shape; } else { HabershamGlb::Corners(ModelPath(Fixture), Xforms[I], Shape); }
		for (int32 T = 0; T + 2 < Shape.Num(); T += 3)
		{
			bool bIn = false;
			for (int32 K = 0; K < 3 && !bIn; ++K)
			{
				const FVector P(Shape[T + K]), Q(Shape[T + (K + 1) % 3]);
				const int32 N = FMath::Clamp(FMath::CeilToInt32(FVector::Dist(P, Q) / 4.0), 1, 500);
				for (int32 S = 0; S <= N && !bIn; ++S) { const FVector X = FMath::Lerp(P, Q, (double)S / N); bIn = FVector::Dist2D(X, At) < R && FMath::Abs(X.Z - At.Z) < FloorHalf; }
			}
			Count += bIn ? 1 : 0;
		}
	}
	return Count;
}

bool AHabershamElements::UpperFloor(const FVector& P, double& OutTop)
{
	if (FloorPlates.Num() == 0)
	{
		for (int32 I = 0; I < Records.Num(); ++I)
		{
			FString Cat, Fixture, Shape;
			if (!Records[I]->TryGetStringField(TEXT("category"), Cat) || Cat != TEXT("floor_framing") || Existing[I]) { continue; }
			Records[I]->TryGetStringField(TEXT("fixture"), Fixture);
			Records[I]->TryGetStringField(TEXT("shape"), Shape);
			if (Fixture.IsEmpty() && Shape == TEXT("box") && Xforms[I].GetScale3D().Z < 0.05) { FloorPlates.Add(I); }
		}
	}
	const FVector D = HabershamCoords::FromUE(P);
	for (const int32 I : FloorPlates)
	{
		if (Boxes[I].ComputeSquaredDistanceToPoint(D) > 1.0) { continue; }
		const FBroken* B = Broken.Find(I);
		if (!VisibleNow[I] && !(B && B->bSheet)) { continue; }
		const FVector Half = Xforms[I].GetScale3D() * 50.0, L = FTransform(Xforms[I].GetRotation(), Xforms[I].GetLocation()).InverseTransformPosition(P);
		if (FMath::Abs(L.X) > Half.X + 8.0 || FMath::Abs(L.Y) > Half.Y + 8.0 || L.Z < -58.0 || L.Z > 12.0) { continue; }
		OutTop = Xforms[I].GetLocation().Z + Half.Z + 2.0;      // gypcrete and the finish on it
		return true;
	}
	return false;
}

TArray<FString> AHabershamElements::StillAt(const FVector& A, const FVector& Z) const
{
	TArray<FString> Out;
	const FVector Da = HabershamCoords::FromUE(A), Dz = HabershamCoords::FromUE(Z);
	FBox Line(ForceInit);
	Line += Da;
	Line += Dz;
	for (int32 I = 0; I < Records.Num(); ++I)
	{
		if (!Boxes[I].Intersect(Line) || DrapeSectionOf[I] >= 0) { continue; }
		const FBroken* B = Broken.Find(I);
		if (!VisibleNow[I] && !(B && B->bSheet)) { continue; }
		FString Cat;
		Records[I]->TryGetStringField(TEXT("category"), Cat);
		const FTransform Rec(Xforms[I].GetRotation(), Xforms[I].GetLocation());
		const FVector Half = Xforms[I].GetScale3D() * 50.0, La = Rec.InverseTransformPosition(A), Lz = Rec.InverseTransformPosition(Z);
		if (!FMath::LineBoxIntersection(FBox(-Half, Half), La, Lz, Lz - La)) { continue; }
		FVector P = A;
		P.Z = FMath::Clamp(Rec.GetLocation().Z, FMath::Min(A.Z, Z.Z), FMath::Max(A.Z, Z.Z));
		if (B && B->Holes.ContainsByPredicate([&](const FHabershamHole& H) { return H.Edge(P, 0.92) < 0.0; })) { continue; }
		Out.Add(Cat);
	}
	return Out;
}

FHabershamBreak AHabershamElements::Break(const FHabershamHole& Hole)
{
	FHabershamBreak Out;
	const double T0 = FPlatformTime::Seconds();
	const FVector P = HabershamCoords::FromUE(Hole.At);
	const double Far = (Hole.Radius * 1.25 + FMath::Max(Hole.Depth + Hole.Under, Hole.Down)) / 100.0;
	const bool bFloors = FMath::Abs(Hole.Normal.Z) > 0.7;
	auto Shed = [&](const FVector& At, const FString& Cat, const FLinearColor& C, int32 Count)
	{
		for (int32 K = 0; K < Count && Out.Bits.Num() < 240; ++K) { Out.Bits.Add({ At, C, Cat == TEXT("wall_framing") || Cat == TEXT("floor_framing") ? 1 : Cat == TEXT("wall_insulation") || Cat == TEXT("attic_insulation") ? 2 : Glassy.Contains(Cat) ? 3 : 0 }); }
	};
	TArray<FVector> Panes;
	bool bBase = false;      // a cabinet that carried a countertop
	for (int32 I = 0; I < Records.Num(); ++I)
	{
		if (Boxes[I].ComputeSquaredDistanceToPoint(P) > Far * Far || DrapeSectionOf[I] >= 0 || (BatchOf[I] < 0 && !RemakeSlots.Contains(I))) { continue; }
		FBroken* Had = Broken.Find(I);
		if (!VisibleNow[I] && !(Had && Had->bSheet)) { continue; }
		FString Cat, Fixture, Shape;
		Records[I]->TryGetStringField(TEXT("category"), Cat);
		if (Hole.Under > 0.0 && Pipes.Contains(Cat) && !Existing[I])
		{
			Records[I]->TryGetStringField(TEXT("fixture"), Fixture);
			if (Fixture.IsEmpty() || BatchOf[I] < 0) { continue; }
			FBroken& B = Had ? *Had : Broken.Add(I);
			B.Holes.Add(Hole);
			if (NewRuns.Contains(I))
			{
				if (CutRun(I, B)) { DrawRun(I); ++Out.Studs; }
				else if (Had) { B.Holes.Pop(); }
				else { Broken.Remove(I); }
				continue;
			}
			if (!CutPipes(I, B, Fixture))
			{
				if (Had) { B.Holes.Pop(); } else { Broken.Remove(I); }
				continue;
			}
			B.bSheet = true;
			if (!Had) { Lose(I, true); }
			++Out.Studs;
			continue;
		}
		if (Lasting.Contains(Cat) || Existing[I] || BuildingNames[BuildingId[I]] == TEXT("SITE")) { continue; }
		if (!bFloors && (FloorSheets.Contains(Cat) || Ceiling[I])) { continue; }
		Records[I]->TryGetStringField(TEXT("fixture"), Fixture);
		Records[I]->TryGetStringField(TEXT("shape"), Shape);
		if (Hole.bSkin && (!FloorSheets.Contains(Cat) || Ceiling[I] || !Fixture.IsEmpty() || Cat == TEXT("attic_insulation"))) { continue; }
		if (Hole.bTops && Cat != TEXT("countertops") && Cat != TEXT("plumbing_fixtures") && Cat != TEXT("appliances")) { continue; }
		const FTransform Rec(Xforms[I].GetRotation(), Xforms[I].GetLocation());
		const FVector Half = Xforms[I].GetScale3D() * 50.0;
		// The nearest of it to the hole, and its middle.
		const FVector Closest = Rec.TransformPosition(FBox(-Half, Half).GetClosestPointTo(Rec.InverseTransformPosition(Hole.At)));
		const double Reach = Hole.Edge(Closest, 1.0);
		const bool bTiled = TileXforms.Contains(I);
		const bool bSheet = !bTiled && Fixture.IsEmpty() && Shape == TEXT("box") && (WallSheets.Contains(Cat) || FloorSheets.Contains(Cat));
		const bool bTruss = bFloors && !bTiled && !Fixture.IsEmpty() && Cat == TEXT("floor_framing");
		// Stands on the floor, over the hole: down with it.
		const bool bStood = Hole.Under > 0.0 && !bTiled && !bSheet && !bTruss && FMath::Abs(Rec.GetLocation().Z - Half.Z - Hole.At.Z - FloorHalf) < 12.0 && !Cat.Contains(TEXT("door"))
			&& Hole.Edge(FVector(Rec.GetLocation().X, Rec.GetLocation().Y, Hole.At.Z), 1.0) < 0.0 && Half.GetMax() < 175.0;
		if (Reach > (bTiled || bSheet || bTruss ? Hole.Radius * 0.35 : 0.0) && Hole.Down <= 0.0 && !bStood) { continue; }
		if (bTruss)
		{
			FBroken& B = Had ? *Had : Broken.Add(I);
			const TArray<TPair<int32, int32>> Old = MoveTemp(B.Parts);
			B.Holes.Add(Hole);
			if (!CutTruss(I, B)) { Broken.Remove(I); continue; }
			B.bSheet = B.bOwnHits = true;
			Release(Old);
			if (!Had) { Lose(I); }
			++Out.Studs;
			Out.Box += Boxes[I];
			Shed(Closest, Cat, Lumber, 5);
			continue;
		}
		if (bTiled)
		{
			FBroken& B = Had ? *Had : Broken.Add(I);
			const TArray<TPair<int32, int32>> Old = MoveTemp(B.Parts);
			B.Holes.Add(Hole);
			const int32 Now = CutTiles(I, B, Cat);
			const bool bHits = CollideNow.Contains(Cat);
			const bool bCut = bHits && CutSheet(I, B, false, true, 0.95);
			if (Now == 0 && !bCut && !Had) { Broken.Remove(I); continue; }
			if (bCut) { Unhit(I); B.bOwnHits = true; }
			Release(Old);
			Out.Studs += Now;
			Out.Box += Boxes[I];
			Shed(Closest, Cat, Cat == TEXT("wall_framing") ? Lumber : ColorNow[I], Now * 2);
			continue;
		}
		if (bSheet)
		{
			FBroken& B = Had ? *Had : Broken.Add(I);
			const TArray<TPair<int32, int32>> Old = MoveTemp(B.Parts);
			B.Holes.Add(Hole);
			const uint32 Layer = GetTypeHash(Cat) % 4;      // no two layers tear in the same line
			B.Holes.Last().Seed += FVector(Layer * 61.0, Layer * 17.0, 0);
			if (!CutSheet(I, B, true, CollideNow.Contains(Cat), Cat == TEXT("wall_insulation") ? 0.92 : 1.0 - 0.02 * Layer)) { Broken.Remove(I); continue; }
			B.bSheet = true;
			B.bOwnHits |= !Hole.bSkin;
			Release(Old);
			if (!Had) { Lose(I, !B.bOwnHits); }
			else if (B.bOwnHits) { Unhit(I); }
			++Out.Sheets;
			Shed(Closest, Cat, ColorNow[I], Cat == TEXT("wall_insulation") ? 4 : FMath::Min(Half.X, FMath::Min(Half.Y, Half.Z)) * 2.0 < 4.0 ? 3 : 6);
			continue;
		}
		const double Middle = Hole.Edge(Rec.GetLocation(), 1.0);
		const bool bGlass = Glassy.Contains(Cat);
		const bool bLong = Half.GetMax() > 175.0;
		if (!bStood && Middle >= 0.0 && (bLong || Reach > -Hole.Radius * (bGlass ? 0.25 : 0.5))) { continue; }
		if (Cat == TEXT("floor_framing") && !bFloors) { continue; }
		Broken.Add(I);
		Lose(I);
		if (Cat == TEXT("windows") || Cat == TEXT("patio_doors")) { Panes.Add(Rec.GetLocation()); }
		++Out.Things;
		Out.Lost.Add(I);
		Shed(Rec.GetLocation(), Cat, bGlass ? FLinearColor(0.55f, 0.66f, 0.68f) : ColorNow[I], bGlass ? 14 : bStood ? 8 : 2);
		bBase |= bStood && Cat == TEXT("cabinets");
	}
	if (bBase)
	{
		FHabershamHole Up = Hole;
		Up.At.Z += FloorHalf + 92.0;
		Up.Depth = 16.0;
		Up.Under = 0.0;
		Up.bTops = true;
		const FHabershamBreak More = Break(Up);
		Out.Sheets += More.Sheets;
		Out.Things += More.Things;
		Out.Lost.Append(More.Lost);
		Out.Bits.Append(More.Bits);
	}
	// With a window its blinds.
	if (Panes.Num() > 0)
	{
		for (int32 I = 0; I < Records.Num(); ++I)
		{
			if (!VisibleNow[I] || Boxes[I].ComputeSquaredDistanceToPoint(P) > Far * Far * 4.0) { continue; }
			FString Cat;
			if (!Records[I]->TryGetStringField(TEXT("category"), Cat) || Cat != TEXT("blinds") || !Panes.ContainsByPredicate([&](const FVector& W) { return FVector::Dist(W, Xforms[I].GetLocation()) < 50.0; })) { continue; }
			Broken.Add(I);
			Lose(I);
		}
	}
	const FVector Wide(Hole.Radius * 1.3 + Hole.Depth);
	FBox Around(Hole.At - Wide, Hole.At + Wide);
	Around += Hole.At - FVector(0, 0, Hole.Down + Hole.Radius);
	Out.Box = Around;
	for (int32 K = 0; K < BreakPools.Num(); ++K) { if (PoolDirty[K]) { PoolDirty[K] = 0; if (K != HitPool) { BreakPools[K]->MarkRenderStateDirty(); } } }
	Flush();
	Out.Ms = (FPlatformTime::Seconds() - T0) * 1000.0;
	return Out;
}

void AHabershamElements::Lose(int32 I, bool bKeepHit)
{
	if (IsLost(I)) { return; }
	if (const int32* Leaf = LeafOf.Find(I)) { Lose(*Leaf); }
	SetLost(I);
	BreakLost.Add(I);
	if (!bKeepHit) { Unhit(I); }
}

void AHabershamElements::Release(const TArray<TPair<int32, int32>>& Parts)
{
	for (const auto& P : Parts)
	{
		BreakPools[P.Key]->UpdateInstanceTransform(P.Value, P.Key == HitPool ? Below : Hidden, true, false, true);
		FreeParts[P.Key].Add(P.Value);
		PoolDirty[P.Key] = 1;
	}
}

int32 AHabershamElements::NumParts() const
{
	int32 N = 0;
	for (const auto& B : Broken) { N += B.Value.Parts.Num(); }
	return N;
}

void AHabershamElements::MendBreaks()
{
	if (!IsBroken()) { return; }
	for (const auto& B : Broken)
	{
		if (B.Value.PipePool >= 0) { FreePipePools.Add(B.Value.PipePool); BreakPools[B.Value.PipePool]->SetStaticMesh(nullptr); }
		if (B.Value.Gone.Num() == 0) { continue; }
		const TArray<FTransform>& X = TileXforms[B.Key];
		if (VisibleNow[B.Key]) { for (int32 K = 0; K < X.Num(); ++K) { if (B.Value.Gone[K]) { Batches[BatchOf[B.Key]]->UpdateInstanceTransform(SlotOf[B.Key] + K, X[K], true, false, true); } } }
		BatchDirty[BatchOf[B.Key]] = 1;
	}
	for (UInstancedStaticMeshComponent* C : BreakPools) { C->ClearInstances(); }
	for (TArray<int32>& F : FreeParts) { F.Reset(); }
	for (const int32 I : BreakLost) { if (IsLost(I)) { Lost[I] = 0; --NumLost; } }
	BreakLost.Reset();
	Broken.Reset();
	for (const auto& R : NewRuns) { DrawRun(R.Key); }      // whole again
	Flush();
}
