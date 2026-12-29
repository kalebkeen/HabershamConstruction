// Moving things (GameModeMove.cpp is the mode, the keys and the rules; this is the model's side of it).
//
// A record is moved whole: its place is a center and a turn about the vertical, and everything drawn for it (its tiles,
// its modeled parts, a sign's lettering, a hydrant) goes along. Where it was drawn first is kept, so it can go back.
//
// Pipes, wires and ducts are drawn as one model for each apartment or floor, so those are taken apart here: Pipeline/mep.py
// makes them from tubes (4 triangles a side) and boxes (12 triangles) and nothing else, which reads back into a list of
// pieces with two ends each. A run that was changed is drawn from its pieces instead of its model.
#include "View/ElementsActor.h"
#include "Habersham4D.h"
#include "Data/HabershamCoords.h"
#include "View/UnitMeshes.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
	const TSet<FString> RunCategories = {
		TEXT("plumbing_rough"), TEXT("hvac_rough"), TEXT("electrical_rough"), TEXT("sprinkler_piping"), TEXT("fire_alarm_rough"), TEXT("under_slab_plumbing"),
		TEXT("under_slab_electrical"), TEXT("sprinkler_loops"), TEXT("data_sleeves"), TEXT("water_services"), TEXT("fire_line"), TEXT("sewer_services"),
		TEXT("storm_drain"), TEXT("sanitary_sewer"), TEXT("water_main"), TEXT("site_electric") };

	const FVector UpY(0.0, 1.0, 0.0);
	FQuat Turn(double Deg) { return FQuat(UpY, FMath::DegreesToRadians(Deg)); }
	FTransform Gone(const FVector& At) { return FTransform(FQuat::Identity, At, FVector::ZeroVector); }

	FString MoveStr(const TSharedPtr<FJsonObject>& O, const TCHAR* Key)
	{
		FString S;
		O->TryGetStringField(Key, S);
		return S;
	}

	float Linear(float C) { return C <= 0.04045f ? C / 12.92f : FMath::Pow((C + 0.055f) / 1.055f, 2.4f); }

	/** The box that 12 triangles make, or the upright one around them when they are something else. */
	FHabershamSeg BoxOf(const FVector* T)
	{
		TArray<FVector, TInlineAllocator<36>> C;
		for (int32 K = 0; K < 36; ++K)
		{
			if (!C.ContainsByPredicate([&](const FVector& X) { return X.Equals(T[K], 4e-4); })) { C.Add(T[K]); }
		}
		FVector E[3] = { FVector::ZeroVector, FVector::ZeroVector, FVector::ZeroVector }, Mid = FVector::ZeroVector;
		bool bFound = false;
		if (C.Num() == 8)
		{
			auto Square = [](const FVector& A, const FVector& B) { return FMath::Abs(FVector::DotProduct(A, B)) < 0.02 * A.Size() * B.Size() + 1e-7; };
			for (int32 a = 1; a < 8 && !bFound; ++a) { for (int32 b = a + 1; b < 8 && !bFound; ++b) { for (int32 c = b + 1; c < 8 && !bFound; ++c)
			{
				const FVector A = C[a] - C[0], B = C[b] - C[0], D = C[c] - C[0];
				if (!Square(A, B) || !Square(A, D) || !Square(B, D)) { continue; }
				bFound = true;
				E[0] = A; E[1] = B; E[2] = D;
				Mid = C[0] + (A + B + D) * 0.5;
			} } }
		}
		if (!bFound)
		{
			FBox B(ForceInit);
			for (const FVector& P : C) { B += P; }
			const FVector S = B.GetSize().ComponentMax(FVector(1e-4));
			E[0] = FVector(S.X, 0, 0); E[1] = FVector(0, S.Y, 0); E[2] = FVector(0, 0, S.Z);
			Mid = B.GetCenter();
		}
		int32 L = 0;
		for (int32 K = 1; K < 3; ++K) { if (E[K].SizeSquared() > E[L].SizeSquared()) { L = K; } }
		int32 U = (L + 1) % 3, W = (L + 2) % 3;
		if (FMath::Abs(E[W].GetSafeNormal().Y) > FMath::Abs(E[U].GetSafeNormal().Y)) { Swap(U, W); }
		FHabershamSeg S;
		S.P = Mid - E[L] * 0.5;
		S.Q = Mid + E[L] * 0.5;
		S.Up = E[U].GetSafeNormal();
		S.H = E[U].Size();
		S.W = E[W].Size();
		// Longer than it is wide: a length of duct, wire or strap. Else a box or a fitting, which has no ends.
		S.Kind = E[L].Size() >= 1.5 * FMath::Max(S.H, S.W) ? 1 : 2;
		return S;
	}
}

FTransform FHabershamSeg::ToUE() const
{
	const FVector A = HabershamCoords::ToUE(P), B = HabershamCoords::ToUE(Q);
	const FVector D = (B - A).GetSafeNormal(UE_DOUBLE_SMALL_NUMBER, FVector::ForwardVector);
	const double L = FMath::Max((B - A).Size() / 100.0 + 2.0 * Ext, 1e-4);
	if (Kind == 0) { return FTransform(FRotationMatrix::MakeFromZ(D).ToQuat(), (A + B) * 0.5, FVector(R * 2.0, R * 2.0, L)); }
	return FTransform(FRotationMatrix::MakeFromXZ(D, HabershamCoords::DirToUE(Up)).ToQuat(), (A + B) * 0.5, FVector(L, W, H));
}

bool FHabershamSeg::Same(const FHabershamSeg& O) const
{
	return Kind == O.Kind && P.Equals(O.P, 1e-5) && Q.Equals(O.Q, 1e-5) && Up.Equals(O.Up, 1e-5) && FMath::IsNearlyEqual(R, O.R, 1e-6) && FMath::IsNearlyEqual(W, O.W, 1e-6) && FMath::IsNearlyEqual(H, O.H, 1e-6) && Ext == O.Ext;
}

bool FHabershamSeg::Holds(const FVector& At, double Slack) const
{
	if (Kind == 0) { return FMath::PointDistToSegment(At, P, Q) <= FMath::Max(0.006, R * 1.05) + Slack; }
	const FVector D = Q - P, X = D.GetSafeNormal(), S = FVector::CrossProduct(X, Up), Rel = At - (P + Q) * 0.5;
	const double E = 0.006 + Slack;
	return FMath::Abs(FVector::DotProduct(Rel, X)) <= D.Size() * 0.5 + E && FMath::Abs(FVector::DotProduct(Rel, Up)) <= H * 0.5 + E && FMath::Abs(FVector::DotProduct(Rel, S)) <= W * 0.5 + E;
}

// ---------------------------------------------------------------- whole records

bool AHabershamElements::IsRun(int32 I) const { return Sheets.Contains(I) && RunCategories.Contains(MoveStr(Records[I], TEXT("category"))); }

bool AHabershamElements::CanPlace(int32 I) const
{
	return DrapeSectionOf[I] < 0 && !Sheets.Contains(I) && !Cover[I] && !Existing[I] && !HiddenFlag[I];
}

FHabershamPlace AHabershamElements::HomeOf(int32 I) const
{
	const FHome* H = Homes.Find(I);
	return H ? H->At : PlaceOf(I);
}

void AHabershamElements::Place(int32 I, const FHabershamPlace& To)
{
	if (DrapeSectionOf[I] >= 0 || Sheets.Contains(I)) { return; }
	FHome* H = Homes.Find(I);
	if (H == nullptr)
	{
		H = &Homes.Add(I);
		H->At = PlaceOf(I);
		H->X = Xforms[I];
		H->Box = Boxes[I];
		if (const TArray<FTransform>* Tiles = TileXforms.Find(I)) { H->Tiles = *Tiles; }
		if (const TObjectPtr<UTextRenderComponent>* S = Signs.Find(I)) { H->Other = (*S)->GetComponentTransform(); }
		if (const TObjectPtr<UStaticMeshComponent>* M = Models.Find(I)) { H->Other = (*M)->GetComponentTransform(); }
	}
	const bool bHome = To.Same(H->At);
	const FHabershamPlace P = bHome ? H->At : To;
	const FTransform D = bHome ? FTransform::Identity : FTransform(-HabershamCoords::ToUE(H->At.Center)) * FTransform(FQuat(FVector::UpVector, -FMath::DegreesToRadians(P.Rot - H->At.Rot))) * FTransform(HabershamCoords::ToUE(P.Center));
	Centers[I] = P.Center;
	RotY[I] = P.Rot;
	Xforms[I] = H->X * D;
	if (TArray<FTransform>* Tiles = TileXforms.Find(I)) { for (int32 K = 0; K < Tiles->Num(); ++K) { (*Tiles)[K] = H->Tiles[K] * D; } }
	if (bHome) { Boxes[I] = H->Box; }
	else
	{
		const FTransform G(Turn(P.Rot), P.Center, Sizes[I]);
		FBox B(ForceInit);
		for (int32 C = 0; C < 8; ++C) { B += G.TransformPosition(FVector((C & 1) ? 0.5 : -0.5, (C & 2) ? 0.5 : -0.5, (C & 4) ? 0.5 : -0.5)); }
		Boxes[I] = B;
	}
	if (TObjectPtr<UTextRenderComponent>* S = Signs.Find(I)) { (*S)->SetWorldTransform(H->Other * D); }
	if (TObjectPtr<UStaticMeshComponent>* M = Models.Find(I)) { (*M)->SetWorldTransform(H->Other * D); }
	if (bHome) { Homes.Remove(I); }
	if (VisibleNow[I]) { ShowRemake(I, true, ColorNow[I]); }
	if (BatchOf[I] < 0) { return; }
	UInstancedStaticMeshComponent* ISM = Batches[BatchOf[I]];
	const TArray<FTransform>* Tiles = TileXforms.Find(I);
	const FLinearColor& C = ColorNow[I];
	for (int32 K = 0; K < SlotCount[I]; ++K)
	{
		if (VisibleNow[I]) { ISM->UpdateInstanceTransform(SlotOf[I] + K, Tiles ? (*Tiles)[K] : Xforms[I], true, false, true); }
		ISM->SetCustomData(SlotOf[I] + K, TArray<float>{ C.R, C.G, C.B, YawOf(I) }, false);      // the pattern turns with it
	}
	BatchDirty[BatchOf[I]] = 1;
}

// ---------------------------------------------------------------- pipes, wires and ducts

const TArray<FHabershamSeg>& AHabershamElements::HomeRun(int32 I)
{
	if (const TArray<FHabershamSeg>* Found = HomeRuns.Find(I)) { return *Found; }
	TArray<FHabershamSeg>& Out = HomeRuns.Add(I);
	TArray<uint8> Glb;
	if (!FFileHelper::LoadFileToArray(Glb, *ModelPath(MoveStr(Records[I], TEXT("fixture")))) || Glb.Num() <= 28) { return Out; }
	const uint32 JsonLen = *reinterpret_cast<const uint32*>(Glb.GetData() + 12);
	const int32 Start = 28 + JsonLen, N = (Glb.Num() - Start) / 40;      // positions, normals, colors; no indices
	const FTransform F(Turn(RotY[I]), Centers[I], Sizes[I]);
	TArray<FVector> V;
	V.SetNumUninitialized(N);
	for (int32 K = 0; K < N; ++K)
	{
		FVector3f P;
		FMemory::Memcpy(&P, Glb.GetData() + Start + K * 12, 12);
		V[K] = F.TransformPosition(FVector(P));
	}
	auto ColorAt = [&](int32 K)
	{
		float C[4];
		FMemory::Memcpy(C, Glb.GetData() + Start + 24 * N + K * 16, 16);
		return FLinearColor(Linear(C[0]), Linear(C[1]), Linear(C[2]));
	};
	const int32 Tris = N / 3;
	auto T = [&](int32 Tri) -> const FVector& { return V[Tri * 3]; };
	auto Eq = [](const FVector& A, const FVector& B) { return A.Equals(B, 2e-4); };
	for (int32 K = 0; K < Tris; )
	{
		int32 Sides = 0;
		if (K + 4 <= Tris)
		{
			const FVector P = T(K + 2), Q = T(K + 3);
			while (K + Sides * 4 + 4 <= Tris && Eq(T(K + Sides * 4 + 2), P) && Eq(T(K + Sides * 4 + 3), Q) && Eq(T(K + Sides * 4), T(K + Sides * 4 + 1))) { ++Sides; }
			if (Sides >= 5)
			{
				FHabershamSeg S;
				S.P = P;
				S.Q = Q;
				S.R = FVector::Dist(T(K), P);
				S.Color = ColorAt(K * 3);
				Out.Add(S);
				K += Sides * 4;
				continue;
			}
		}
		if (K + 12 > Tris) { UE_LOG(LogHabersham, Warning, TEXT("Run %d: %d triangles left over"), I, Tris - K); break; }
		FHabershamSeg S = BoxOf(&V[K * 3]);
		S.Color = ColorAt(K * 3);
		Out.Add(S);
		K += 12;
	}
	return Out;
}

const TArray<FHabershamSeg>& AHabershamElements::RunNow(int32 I)
{
	const TArray<FHabershamSeg>* N = NewRuns.Find(I);
	return N ? *N : HomeRun(I);
}

void AHabershamElements::SetRun(int32 I, const TArray<FHabershamSeg>& Segs)
{
	const TArray<FHabershamSeg>& Home = HomeRun(I);
	bool bHome = Segs.Num() == Home.Num();
	for (int32 K = 0; bHome && K < Segs.Num(); ++K) { bHome = Segs[K].Same(Home[K]); }
	const bool bWas = NewRuns.Contains(I);
	if (bHome && !bWas) { return; }
	UInstancedStaticMeshComponent* ISM = BatchOf[I] >= 0 ? Batches[BatchOf[I]] : nullptr;
	if (bHome)
	{
		NewRuns.Remove(I);
		DropRun(I);
		if (const FRunHome* H = RunHomes.Find(I)) { Sheets[I] = H->Sheet; Boxes[I] = H->Box; }
		RunHomes.Remove(I);
		if (ISM)
		{
			const FLinearColor& C = ColorNow[I];
			if (VisibleNow[I]) { ISM->UpdateInstanceTransform(SlotOf[I], Xforms[I], true, false, true); }
			ISM->SetCustomData(SlotOf[I], TArray<float>{ C.R, C.G, C.B, YawOf(I) }, false);
			BatchDirty[BatchOf[I]] = 1;
		}
		return;
	}
	if (!bWas)
	{
		RunHomes.Add(I, FRunHome{ Sheets[I], Boxes[I] });
		if (ISM) { ISM->UpdateInstanceTransform(SlotOf[I], Gone(Xforms[I].GetLocation()), true, false, true); BatchDirty[BatchOf[I]] = 1; }
	}
	NewRuns.Add(I, Segs);
	// What clicks and the paving test hit: a box around each piece.
	static const int32 Face[36] = { 0,1,3, 0,3,2, 4,7,5, 4,6,7, 0,4,5, 0,5,1, 2,3,7, 2,7,6, 0,2,6, 0,6,4, 1,5,7, 1,7,3 };
	const FQuat Back = Turn(RotY[I]).Inverse();
	TArray<FVector3f>& Sheet = Sheets[I];
	Sheet.Reset(Segs.Num() * 36);
	FBox B(ForceInit);
	for (const FHabershamSeg& S : Segs)
	{
		const FTransform X = S.ToUE();
		FVector3f C[8];
		for (int32 K = 0; K < 8; ++K)
		{
			const FVector P = HabershamCoords::FromUE(X.TransformPosition(FVector((K & 1) ? 50.0 : -50.0, (K & 2) ? 50.0 : -50.0, (K & 4) ? 50.0 : -50.0)));
			B += P;
			C[K] = FVector3f(Back.RotateVector(P - Centers[I]) / Sizes[I]);
		}
		for (const int32 K : Face) { Sheet.Add(C[K]); }
	}
	Boxes[I] = B;
	DrawRun(I);
}

int32 AHabershamElements::RunPoolFor(const FString& Shape, const FString& Category)
{
	const FString Key = Shape + TEXT("|") + Category;
	if (const int32* P = RunPoolOf.Find(Key)) { return *P; }
	UInstancedStaticMeshComponent* C = NewObject<UInstancedStaticMeshComponent>(this);
	C->SetupAttachment(Root);
	C->SetMobility(EComponentMobility::Movable);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetStaticMesh(HabershamUnitMeshes::Get(Shape, this));
	if (UMaterialInterface* M = MaterialFor(Category)) { C->SetMaterial(0, M); }
	C->SetNumCustomDataFloats(4);
	C->RegisterComponent();
	RunFree.AddDefaulted();
	RunPoolDirty.Add(0);
	return RunPoolOf.Add(Key, RunPools.Add(C));
}

void AHabershamElements::DropRun(int32 I)
{
	TArray<TPair<int32, int32>> Mine;
	if (!RunParts.RemoveAndCopyValue(I, Mine)) { return; }
	for (const TPair<int32, int32>& P : Mine)
	{
		RunPools[P.Key]->UpdateInstanceTransform(P.Value, Gone(FVector(0, 0, -100000.0)), true, false, true);
		RunFree[P.Key].Add(P.Value);
		RunPoolDirty[P.Key] = 1;
	}
}

void AHabershamElements::DrawRun(int32 I)
{
	DropRun(I);
	const TArray<FHabershamSeg>* Segs = NewRuns.Find(I);
	if (Segs == nullptr || !VisibleNow[I]) { return; }
	if (const FBroken* B = Broken.Find(I)) { Segs = &B->Left; }      // a hole in a floor goes through it
	const FString Cat = MoveStr(Records[I], TEXT("category"));
	const bool bOwn = ColorNow[I] == BaseColors[I];      // its own colors, unless the schedule or a picked color says otherwise
	TArray<TPair<int32, int32>>& Mine = RunParts.Add(I);
	for (const FHabershamSeg& S : *Segs)
	{
		const int32 Pool = RunPoolFor(S.Kind == 0 ? TEXT("cylinder") : TEXT("box"), Cat);
		UInstancedStaticMeshComponent* P = RunPools[Pool];
		int32 N;
		if (RunFree[Pool].Num() > 0) { N = RunFree[Pool].Pop(EAllowShrinking::No); P->UpdateInstanceTransform(N, S.ToUE(), true, false, true); }
		else { N = P->AddInstance(S.ToUE(), true); }
		const FLinearColor C = bOwn ? S.Color : ColorNow[I];
		P->SetCustomData(N, TArray<float>{ C.R, C.G, C.B, YawOf(I) }, false);
		RunPoolDirty[Pool] = 1;
		Mine.Emplace(Pool, N);
	}
}

void AHabershamElements::FlushRuns()
{
	for (int32 P = 0; P < RunPools.Num(); ++P)
	{
		if (RunPoolDirty[P]) { RunPoolDirty[P] = 0; RunPools[P]->MarkRenderStateDirty(); }
	}
}

// ---------------------------------------------------------------- what the eye is on

FHabershamHit AHabershamElements::PickExact(const FVector& From, const FVector& Dir, double MaxDist, TFunctionRef<bool(int32)> Wanted)
{
	FHabershamHit Best;
	Best.Dist = MaxDist;
	const FVector D = Dir.GetSafeNormal(), End = From + D * MaxDist;
	const FVector FromU = HabershamCoords::ToUE(From), EndU = HabershamCoords::ToUE(End);
	FVector Hit, Normal;
	float Time = 0.f;
	auto Box = [&](const FTransform& X, FVector& Local)      // a unit mesh, wherever it stands; not one the eye is in
	{
		const FVector A = X.InverseTransformPosition(FromU), B = X.InverseTransformPosition(EndU);
		const FBox Unit(FVector(-50.0), FVector(50.0));
		return !Unit.IsInsideOrOn(A) && FMath::LineExtentBoxIntersection(Unit, A, B, FVector::ZeroVector, Local, Normal, Time);
	};
	for (int32 I = 0; I < Records.Num(); ++I)
	{
		if (!VisibleNow[I] || !FMath::LineBoxIntersection(Boxes[I].ExpandBy(0.02), From, End, End - From) || !Wanted(LikeOf(I))) { continue; }
		if (IsRun(I))
		{
			const TArray<FHabershamSeg>& Segs = RunNow(I);
			for (int32 K = 0; K < Segs.Num(); ++K)
			{
				const FHabershamSeg& S = Segs[K];
				double At = 1e18;
				if (S.Kind == 0)
				{
					FVector A, B;
					FMath::SegmentDistToSegmentSafe(From, End, S.P, S.Q, A, B);
					At = FVector::Dist(From, A);
					if (FVector::Dist(A, B) > S.R + 0.004 + At * 0.002) { continue; }      // a thin wire is hard to hit
				}
				else
				{
					const FTransform X = S.ToUE();
					FVector L;
					if (!Box(X, L)) { continue; }
					At = FVector::Dist(FromU, X.TransformPosition(L)) / 100.0;
				}
				if (At < Best.Dist) { Best.Dist = At; Best.Record = I; Best.Seg = K; }
			}
			continue;
		}
		if (const TArray<FVector3f>* V = Sheets.Find(I))
		{
			const FTransform X(Turn(RotY[I]), Centers[I], Sizes[I]);
			for (int32 K = 0; K + 2 < V->Num(); K += 3)
			{
				if (FMath::SegmentTriangleIntersection(From, End, X.TransformPosition(FVector((*V)[K])), X.TransformPosition(FVector((*V)[K + 1])), X.TransformPosition(FVector((*V)[K + 2])), Hit, Normal))
				{
					const double At = FVector::Dist(From, Hit);
					if (At < Best.Dist) { Best.Dist = At; Best.Record = I; Best.Seg = -1; }
				}
			}
			continue;
		}
		FVector L;
		if (!Box(Xforms[I], L)) { continue; }
		const double At = FVector::Dist(FromU, Xforms[I].TransformPosition(L)) / 100.0;
		if (At >= Best.Dist) { continue; }
		if (MoveStr(Records[I], TEXT("category")) == TEXT("door_frames"))
		{
			const FVector S = Xforms[I].GetScale3D();      // through the opening is past it
			if ((50.0 - FMath::Abs(L.X)) * S.X > 12.0 && (50.0 - L.Z) * S.Z > 12.0) { continue; }
		}
		Best.Dist = At;
		Best.Record = I;
		Best.Seg = -1;
	}
	Best.At = From + D * Best.Dist;
	Best.Record = LikeOf(Best.Record);
	return Best;
}
