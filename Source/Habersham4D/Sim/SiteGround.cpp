#include "Sim/SiteGround.h"
#include "Habersham4D.h"
#include "Data/HabershamCoords.h"
#include "ProceduralMeshComponent.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Components/LineBatchComponent.h"
#include "Components/TextRenderComponent.h"
#include "SceneManagement.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "View/GlbMeshes.h"

namespace
{
	const TCHAR* GroundMaterialPath = TEXT("/Game/Habersham4D/Materials/M_GroundV2.M_GroundV2");
	const TCHAR* PlantMaterialPath = TEXT("/Game/Habersham4D/Materials/M_PlantV2.M_PlantV2");
	const FLinearColor CutTint(0.62f, 0.11f, 0.07f);
	const FLinearColor FillTint(0.08f, 0.2f, 0.68f);
	const FLinearColor CutLine = FLinearColor(FColor::FromHex(TEXT("d0442f")));
	const FLinearColor FillLine = FLinearColor(FColor::FromHex(TEXT("3a6fd8")));
	constexpr double FtM = 0.3048;

	void ReadFloats(const TSharedPtr<FJsonObject>& O, const TCHAR* Key, TArray<float>& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
		if (O->TryGetArrayField(Key, A))
		{
			Out.Reserve(A->Num());
			for (const TSharedPtr<FJsonValue>& V : *A) { Out.Add((float)V->AsNumber()); }
		}
	}
}

AHabershamGround::AHabershamGround()
{
	PrimaryActorTick.bCanEverTick = false;
	Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Ground"));
	RootComponent = Mesh;
	Mesh->bUseAsyncCooking = true;
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void AHabershamGround::Build(const TSharedPtr<FJsonObject>& Terrain)
{
	Nx = (int32)Terrain->GetNumberField(TEXT("nx"));
	Nz = (int32)Terrain->GetNumberField(TEXT("nz"));
	Cell = Terrain->GetNumberField(TEXT("cell_m"));
	const TArray<TSharedPtr<FJsonValue>>& O = Terrain->GetArrayField(TEXT("origin_m"));
	Origin = FVector2D(O[0]->AsNumber(), O[1]->AsNumber());
	Terrain->TryGetNumberField(TEXT("datum_ft"), DatumFt);
	ReadFloats(Terrain, TEXT("heights_m"), Finished);
	ReadFloats(Terrain, TEXT("existing_m"), Existing);
	if (Existing.Num() != Finished.Num()) { Existing = Finished; }
	Heights = Finished;
	const TArray<TSharedPtr<FJsonValue>>* G = nullptr;
	if (Terrain->TryGetArrayField(TEXT("grading"), G))
	{
		for (const TSharedPtr<FJsonValue>& V : *G)
		{
			const TArray<TSharedPtr<FJsonValue>>& A = V->AsArray();
			Grading.Add({ (int32)A[0]->AsNumber(), A[1]->AsNumber(), A[2]->AsNumber() });
		}
	}
	const TArray<TSharedPtr<FJsonValue>>* LU = nullptr;
	if (Terrain->TryGetArrayField(TEXT("lawn_activities"), LU))
	{
		for (const TSharedPtr<FJsonValue>& V : *LU) { LawnUids.Add((int32)V->AsNumber()); }
	}
	// The lawn mask is packed 8 grid points to a byte, high bit first.
	TArray<uint8> Lawn;
	Lawn.SetNumZeroed(Nx * Nz);
	const TArray<TSharedPtr<FJsonValue>>* LB = nullptr;
	if (Terrain->TryGetArrayField(TEXT("lawn"), LB))
	{
		for (int32 K = 0; K < Nx * Nz; ++K)
		{
			const int32 Byte = (K >> 3) < LB->Num() ? (int32)(*LB)[K >> 3]->AsNumber() : 0;
			Lawn[K] = (Byte >> (7 - (K & 7))) & 1;
		}
	}
	GroundSection.Color = FLinearColor(FColor::FromHex(TEXT("9a8566")));
	GroundSection.Lift = 0.0;
	MakeSection(0, GroundSection, [](int32, int32) { return true; });
	LawnSection.Color = FLinearColor(FColor::FromHex(TEXT("677f45")));
	LawnSection.Lift = 0.04;
	MakeSection(1, LawnSection, [&Lawn, this](int32 I, int32 J) { return Lawn[I * Nx + J] == 1; });
	if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, GroundMaterialPath))
	{
		Mesh->SetMaterial(0, M);
		Mesh->SetMaterial(1, M);
	}
	else
	{
		UE_LOG(LogHabersham, Error, TEXT("Missing material %s: run Scripts\\make_materials_v2.bat once"), GroundMaterialPath);
	}
	Mesh->SetMeshSectionVisible(1, false);
	BuildGrass(Lawn, Terrain);
	SetBlend(Grading.Num() > 0 ? 0.0 : 1.0, true);
	const TArray<TSharedPtr<FJsonValue>>* SpotArr = nullptr;
	if (Terrain->TryGetArrayField(TEXT("spots"), SpotArr))
	{
		for (const TSharedPtr<FJsonValue>& V : *SpotArr)
		{
			const TArray<TSharedPtr<FJsonValue>>& A = V->AsArray();
			const double Ft = A.Num() > 4 ? A[4]->AsNumber() : A[2]->AsNumber();
			Spots.Add({ A[0]->AsNumber(), A[1]->AsNumber(), Ft, A.Num() > 4 ? A[3]->AsString() : FString::Printf(TEXT("%.2f"), Ft) });
		}
	}
	const TArray<TSharedPtr<FJsonValue>>* Floors = nullptr;
	Terrain->TryGetArrayField(TEXT("floor_levels"), Floors);
	BuildOverlay(Floors);
}

void AHabershamGround::BuildGrass(const TArray<uint8>& Lawn, const TSharedPtr<FJsonObject>& TerrainData)
{
	if (TuftModel.IsEmpty() || FParse::Param(FCommandLine::Get(), TEXT("no-grass"))) { return; }
	UStaticMesh* Tuft = HabershamGlb::Load(TuftModel, this);
	if (Tuft == nullptr) { return; }
	Grass = NewObject<UHierarchicalInstancedStaticMeshComponent>(this, TEXT("GrassTufts"));
	Grass->SetupAttachment(RootComponent);
	Grass->SetMobility(EComponentMobility::Movable);
	Grass->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Grass->SetCastShadow(false);
	Grass->SetStaticMesh(Tuft);
	if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, PlantMaterialPath)) { Grass->SetMaterial(0, M); }
	Grass->SetCullDistances(3000, 4000);      // blades fade out by 40 m; the lawn texture carries on beyond
	Grass->RegisterComponent();
	// The finer mask of where no blades stand: planting beds, paving, walks and slabs inside the sod's 1.2 m cells.
	TArray<uint8> Bare;
	int32 Bx = 0, Bz = 0;
	double BCell = 0.0;
	const TSharedPtr<FJsonObject>* NG = nullptr;
	if (TerrainData.IsValid() && TerrainData->TryGetObjectField(TEXT("no_grass"), NG))
	{
		const TArray<TSharedPtr<FJsonValue>>* Bits = nullptr;
		if ((*NG)->TryGetNumberField(TEXT("cell_m"), BCell) && (*NG)->TryGetNumberField(TEXT("nx"), Bx) && (*NG)->TryGetNumberField(TEXT("nz"), Bz)
			&& (*NG)->TryGetArrayField(TEXT("bits"), Bits) && BCell > 0.0 && Bits->Num() * 8 >= Bx * Bz)
		{
			Bare.SetNumZeroed(Bx * Bz);
			for (int32 K = 0; K < Bx * Bz; ++K) { Bare[K] = ((int32)(*Bits)[K >> 3]->AsNumber() >> (7 - (K & 7))) & 1; }
		}
	}
	// A tuft about every 35 cm in each cell whose four corners are sod, on the finished grade.
	FRandomStream R(1084);
	TArray<FTransform> Xf;
	const double Step = 0.35;
	for (int32 I = 0; I + 1 < Nz; ++I)
	{
		for (int32 J = 0; J + 1 < Nx; ++J)
		{
			if (!Lawn[I * Nx + J] || !Lawn[I * Nx + J + 1] || !Lawn[(I + 1) * Nx + J] || !Lawn[(I + 1) * Nx + J + 1]) { continue; }
			for (double A = 0.0; A < Cell - 1e-6; A += Step)
			{
				for (double B = 0.0; B < Cell - 1e-6; B += Step)
				{
					const double X = Origin.X + J * Cell + A + R.FRand() * Step;
					const double Z = Origin.Y + I * Cell + B + R.FRand() * Step;
					const float S = R.FRandRange(0.8f, 1.25f);
					const float Spin = R.FRandRange(0.f, 360.f);
					if (Bare.Num() > 0)
					{
						const int32 Cx = FMath::FloorToInt32((X - Origin.X) / BCell), Cz = FMath::FloorToInt32((Z - Origin.Y) / BCell);
						if (Cx >= 0 && Cx < Bx && Cz >= 0 && Cz < Bz && Bare[Cz * Bx + Cx]) { continue; }
					}
					const double Y = Sample(Finished, X, Z) + LawnSection.Lift - 0.01 + 0.0375 * S;   // the model is centered in its box
					Xf.Add(FTransform(FRotator(0.0, Spin, 0.0), HabershamCoords::ToUE(FVector(X, Y, Z)), FVector(0.40 * S, 0.40 * S, 0.075 * S)));
				}
			}
		}
	}
	Grass->AddInstances(Xf, false, true);
	Grass->SetVisibility(false);
	UE_LOG(LogHabersham, Log, TEXT("Grass: %d tufts on the sod"), Xf.Num());
}

FVector AHabershamGround::Pt(int32 I, int32 J, double Lift) const
{
	return FVector(Origin.X + J * Cell, Finished[I * Nx + J] + Lift, Origin.Y + I * Cell);
}

UTextRenderComponent* AHabershamGround::MakeLabel(const FString& Text, float FontM, const FColor& Color, bool bOnTop)
{
	UTextRenderComponent* T = NewObject<UTextRenderComponent>(this);
	T->SetupAttachment(RootComponent);
	T->SetText(FText::FromString(Text));
	T->SetHorizontalAlignment(EHTA_Center);
	T->SetVerticalAlignment(EVRTA_TextCenter);
	// Godot's Label3D font size is the em; Unreal's world size is the whole line height
	// (ascent + descent), so the same number came out smaller; 1.15 matches Godot's text width.
	T->SetWorldSize(FontM * 100.0f * 1.15f);
	T->SetTextRenderColor(Color);
	// Unlit with a black outline like Godot's labels (the default text material is lit and was dim);
	// the floor labels are drawn over everything (Godot's no_depth_test).
	TObjectPtr<UMaterialInstanceDynamic>& Mid = bOnTop ? LabelOnTopMat : LabelMat;
	if (Mid == nullptr)
	{
		if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, bOnTop ? TEXT("/Game/Habersham4D/Materials/M_LabelOnTop.M_LabelOnTop") : TEXT("/Game/Habersham4D/Materials/M_Label.M_Label")))
		{
			// The text is emissive, so its on-screen color depends on the exposure and tone curve:
			// -labelbright= sets the lift that puts Godot's label colors on screen.
			float Bright = 12.0f;
			FParse::Value(FCommandLine::Get(), TEXT("labelbright="), Bright);
			Mid = UMaterialInstanceDynamic::Create(M, this);
			Mid->SetScalarParameterValue(TEXT("Brightness"), Bright);
			// Outline edge (lower = wider dark outline), fill thinning and the most edge softening,
			// tuned so small spot grades read like Godot's: -labeledge= -labelthin= -labelblur=.
			float Edge = LabelEdge, Thin = LabelThin, Blur = LabelBlur;
			FParse::Value(FCommandLine::Get(), TEXT("labeledge="), Edge);
			FParse::Value(FCommandLine::Get(), TEXT("labelthin="), Thin);
			FParse::Value(FCommandLine::Get(), TEXT("labelblur="), Blur);
			Mid->SetScalarParameterValue(TEXT("Edge"), Edge);
			Mid->SetScalarParameterValue(TEXT("Thin"), Thin);
			Mid->SetScalarParameterValue(TEXT("MaxBlur"), Blur);
		}
	}
	if (Mid) { T->SetTextMaterial(Mid); }
	T->SetCastShadow(false);
	T->SetVisibility(false);
	T->RegisterComponent();
	return T;
}

void AHabershamGround::BuildOverlay(const TArray<TSharedPtr<FJsonValue>>* Floors)
{
	Contours = NewObject<ULineBatchComponent>(this, TEXT("Contours"));
	Contours->SetupAttachment(RootComponent);
	Contours->RegisterComponent();
	Contours->SetVisibility(false);
	Stakes = NewObject<ULineBatchComponent>(this, TEXT("Stakes"));
	Stakes->SetupAttachment(RootComponent);
	Stakes->RegisterComponent();
	Stakes->SetVisibility(false);
	// Finished-grade contours, 1 ft apart, every 5th brighter, 6 cm over the finished grade as in
	// Godot. They are traced per triangle of the ground mesh (marching triangles on the same
	// diagonal), so each segment lies exactly on the drawn surface: no dashes where the ground is at
	// design grade, and the lines are depth tested at their real height, so ground that is still
	// above design grade (cut not yet done) hides them as in Godot.
	FParse::Value(FCommandLine::Get(), TEXT("contourwidth="), ContourThickness);
	constexpr double ContourLift = 0.06;
	for (int32 I = 0; I + 1 < Nz; ++I)
	{
		for (int32 J = 0; J + 1 < Nx; ++J)
		{
			const double Hs[4] = { Finished[I * Nx + J], Finished[I * Nx + J + 1], Finished[(I + 1) * Nx + J + 1], Finished[(I + 1) * Nx + J] };
			const FVector Ps[4] = { Pt(I, J, 0.0), Pt(I, J + 1, 0.0), Pt(I + 1, J + 1, 0.0), Pt(I + 1, J, 0.0) };
			static const int32 Tris[2][3] = { { 0, 1, 2 }, { 0, 2, 3 } };   // MakeSection's diagonal
			for (const int32* Tri : Tris)
			{
				const double A0 = Hs[Tri[0]], A1 = Hs[Tri[1]], A2 = Hs[Tri[2]];
				const int32 LvLo = FMath::CeilToInt(FMath::Min3(A0, A1, A2) / FtM + DatumFt);
				const int32 LvHi = FMath::FloorToInt(FMath::Max3(A0, A1, A2) / FtM + DatumFt);
				for (int32 Lv = LvLo; Lv <= LvHi; ++Lv)
				{
					const double H = (Lv - DatumFt) * FtM;
					TArray<FVector, TInlineAllocator<3>> Cross;
					for (int32 E = 0; E < 3; ++E)
					{
						const int32 Ka = Tri[E], Kb = Tri[(E + 1) % 3];
						const double A = Hs[Ka], B = Hs[Kb];
						if ((A < H) != (B < H))
						{
							FVector P = FMath::Lerp(Ps[Ka], Ps[Kb], (H - A) / (B - A));
							P.Y = H + ContourLift;
							Cross.Add(P);
						}
					}
					if (Cross.Num() == 2)
					{
						ContourPts.Add(Cross[0]);
						ContourPts.Add(Cross[1]);
						ContourMajor.Add(Lv % 5 == 0 ? 1 : 0);
					}
				}
			}
		}
	}
	for (const FSpot& S : Spots)
	{
		UTextRenderComponent* L = MakeLabel(S.Label, 34 * 0.012f, FColor::FromHex(TEXT("fff6d8")), false);
		L->SetWorldLocation(HabershamCoords::ToUE(S.X, (S.Ft - DatumFt) * FtM + 0.45, S.Z));
		SpotLabels.Add(L);
	}
	if (Floors)
	{
		for (const TSharedPtr<FJsonValue>& V : *Floors)
		{
			const TArray<TSharedPtr<FJsonValue>>& F = V->AsArray();
			FString Name;
			if (!F[3]->TryGetString(Name)) { Name = FString::SanitizeFloat(F[3]->AsNumber(), 0); }
			UTextRenderComponent* L = MakeLabel(FString::Printf(TEXT("Bldg %s<br>FF %.2f"), *Name, F[2]->AsNumber()), 64 * 0.02f, FColor::FromHex(TEXT("ffd75e")), true);
			L->SetWorldLocation(HabershamCoords::ToUE(F[0]->AsNumber(), (F[2]->AsNumber() - DatumFt) * FtM + 1.0, F[1]->AsNumber()));
			FloorLabels.Add(L);
		}
	}
	UE_LOG(LogHabersham, Log, TEXT("Grading overlay: %d contour segments, %d spot grades, %d floor levels"), ContourMajor.Num(), Spots.Num(), FloorLabels.Num());
}

void AHabershamGround::DrawContours()
{
	// Drawn once: the lines stay at the finished grade whatever the date; the ground covers them
	// where it is still higher.
	if (Contours == nullptr || bContoursDrawn) { return; }
	bContoursDrawn = true;
	// Godot draws the 1 ft lines at 55 % alpha; the line batcher draws opaque, so the color is
	// that blend over the tan ground, worked out ahead.
	const FLinearColor Minor(0.8f, 0.74f, 0.6f);
	const FLinearColor Major(1.0f, 0.85f, 0.3f);
	TArray<FBatchedLine> Lines;
	Lines.Reserve(ContourMajor.Num());
	for (int32 K = 0; K < ContourMajor.Num(); ++K)
	{
		const FVector& A = ContourPts[2 * K];
		const FVector& B = ContourPts[2 * K + 1];
		Lines.Add(FBatchedLine(HabershamCoords::ToUE(A.X, A.Y, A.Z), HabershamCoords::ToUE(B.X, B.Y, B.Z), ContourMajor[K] ? Major : Minor, 0.0f, ContourThickness, SDPG_World));
	}
	Contours->DrawLines(Lines);
}

void AHabershamGround::UpdateStakes()
{
	if (Stakes == nullptr) { return; }
	Stakes->Flush();
	TArray<FBatchedLine> Lines;
	for (int32 K = 0; K < Spots.Num(); ++K)
	{
		const FSpot& S = Spots[K];
		const double Dy = (S.Ft - DatumFt) * FtM;
		const double Gy = HeightAt(S.X, S.Z);
		const double Diff = (Gy - Dy) / FtM;
		UTextRenderComponent* L = SpotLabels[K];
		if (FMath::Abs(Diff) >= 0.1)
		{
			Lines.Add(FBatchedLine(HabershamCoords::ToUE(S.X, Gy, S.Z), HabershamCoords::ToUE(S.X, Dy, S.Z), Diff > 0 ? CutLine : FillLine, 0.0f, 2.0f, SDPG_World));
			L->SetText(FText::FromString(FString::Printf(TEXT("%s<br>%s %.1f'"), *S.Label, Diff > 0 ? TEXT("cut") : TEXT("fill"), FMath::Abs(Diff))));
			L->SetTextRenderColor(FColor::FromHex(Diff > 0 ? TEXT("ffb3a6") : TEXT("b3c8ff")));
		}
		else
		{
			L->SetText(FText::FromString(S.Label));
			L->SetTextRenderColor(FColor::FromHex(TEXT("fff6d8")));
		}
		const FVector P = L->GetComponentLocation();
		L->SetWorldLocation(FVector(P.X, P.Y, FMath::Max(Dy, Gy) * 100.0 + 45.0));
	}
	if (Lines.Num() > 0) { Stakes->DrawLines(Lines); }
}

void AHabershamGround::SetDisplay(bool bGrades, bool bInCutFill, bool bHide)
{
	if (Mesh) { Mesh->SetVisibility(!bHide); }
	bGroundHidden = bHide;
	if (Grass) { Grass->SetVisibility(bLawnShown && !bHide); }
	SetCutFill(bInCutFill);
	if (bGrades == bShowGrades) { return; }
	bShowGrades = bGrades;
	if (Contours) { Contours->SetVisibility(bGrades); }
	if (Stakes) { Stakes->SetVisibility(bGrades); }
	for (UTextRenderComponent* L : FloorLabels) { L->SetVisibility(bGrades); }
	for (UTextRenderComponent* L : SpotLabels) { L->SetVisibility(bGrades); }
	if (bGrades)
	{
		DrawContours();
		UpdateStakes();
	}
}

void AHabershamGround::FaceLabels(const FVector& CameraUE, const FRotator& CameraRot)
{
	if (!bShowGrades) { return; }
	// Godot's BILLBOARD_ENABLED: every label lies in the screen plane, upright on screen. Turning each
	// one toward the camera position instead tilted labels away from the screen center.
	const FQuat Q = CameraRot.Quaternion();
	const FRotator Face = FRotationMatrix::MakeFromXZ(-Q.GetForwardVector(), Q.GetUpVector()).Rotator();
	for (UTextRenderComponent* L : SpotLabels)
	{
		const double D = FVector::Dist(L->GetComponentLocation(), CameraUE);
		L->SetVisibility(D < 16000.0);   // Godot's visibility_range_end, 160 m
		if (D < 16000.0) { L->SetWorldRotation(Face); }
	}
	for (UTextRenderComponent* L : FloorLabels)
	{
		L->SetWorldRotation(Face);
	}
}

void AHabershamGround::BuildCollision()
{
	if (!IsBuilt()) { return; }
	if (CollisionMesh == nullptr)
	{
		CollisionMesh = NewObject<UProceduralMeshComponent>(this, TEXT("GroundCollision"));
		CollisionMesh->SetupAttachment(RootComponent);
		CollisionMesh->bUseAsyncCooking = false;   // ready for the landing trace on the next frame
		CollisionMesh->SetHiddenInGame(true);
		CollisionMesh->SetVisibility(false);
		CollisionMesh->SetCastShadow(false);
		CollisionMesh->RegisterComponent();
	}
	TArray<FVector> Verts;
	Verts.SetNum(Nx * Nz);
	for (int32 I = 0; I < Nz; ++I)
	{
		for (int32 J = 0; J < Nx; ++J)
		{
			Verts[I * Nx + J] = HabershamCoords::ToUE(Origin.X + J * Cell, Heights[I * Nx + J], Origin.Y + I * Cell);
		}
	}
	TArray<int32> Tris;
	Tris.Reserve((Nx - 1) * (Nz - 1) * 6);
	for (int32 I = 0; I + 1 < Nz; ++I)
	{
		for (int32 J = 0; J + 1 < Nx; ++J)
		{
			const int32 A = I * Nx + J, B = A + 1, C = A + Nx + 1, D = A + Nx;
			for (const FIntVector& T : { FIntVector(A, B, C), FIntVector(A, C, D) })
			{
				// Face up, as the drawn ground does (Unreal's front face: the standard cross product points down).
				const bool bSwap = FVector::CrossProduct(Verts[T.Y] - Verts[T.X], Verts[T.Z] - Verts[T.X]).Z > 0.0;
				Tris.Append({ T.X, bSwap ? T.Z : T.Y, bSwap ? T.Y : T.Z });
			}
		}
	}
	CollisionMesh->CreateMeshSection_LinearColor(0, Verts, Tris, {}, {}, {}, {}, true, false);
	CollisionMesh->SetCollisionProfileName(TEXT("BlockAll"));
	CollisionMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
}

void AHabershamGround::ClearCollision()
{
	if (CollisionMesh)
	{
		CollisionMesh->ClearAllMeshSections();
		CollisionMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
}

void AHabershamGround::MakeSection(int32 Index, FSection& S, TFunctionRef<bool(int32, int32)> On)
{
	// Cells whose four corners pass On get two triangles; cells with three get the one triangle
	// between those three, so lawn edges run diagonally instead of in stair steps.
	TMap<int32, int32> VertOf;
	auto V = [&](int32 I, int32 J) -> int32
	{
		const int32 Gi = I * Nx + J;
		if (const int32* Found = VertOf.Find(Gi)) { return *Found; }
		const int32 Idx = S.Grid.Add(Gi);
		VertOf.Add(Gi, Idx);
		return Idx;
	};
	for (int32 I = 0; I + 1 < Nz; ++I)
	{
		for (int32 J = 0; J + 1 < Nx; ++J)
		{
			const int32 C[4][2] = { { I, J }, { I, J + 1 }, { I + 1, J + 1 }, { I + 1, J } };
			bool Ok[4];
			int32 Count = 0;
			for (int32 K = 0; K < 4; ++K) { Ok[K] = On(C[K][0], C[K][1]); Count += Ok[K] ? 1 : 0; }
			TArray<int32, TInlineAllocator<6>> Tri;
			if (Count == 4)
			{
				for (const int32 K : { 0, 1, 2, 0, 2, 3 }) { Tri.Add(V(C[K][0], C[K][1])); }
			}
			else if (Count == 3)
			{
				for (int32 K = 0; K < 4; ++K) { if (Ok[K]) { Tri.Add(V(C[K][0], C[K][1])); } }
			}
			S.Triangles.Append(Tri);
		}
	}
	S.Jitter.SetNum(S.Grid.Num());
	const double Amount = Index == 0 ? 0.025 : 0.035;
	for (int32 K = 0; K < S.Grid.Num(); ++K)
	{
		const int32 I = S.Grid[K] / Nx, J = S.Grid[K] % Nx;
		const uint32 H = ((uint32)I * 73856093u) ^ ((uint32)J * 19349663u);
		S.Jitter[K] = 1.0f + (float)Amount * (FMath::Fmod((float)(H % 2000u) / 1000.0f, 2.0f) - 1.0f);
	}
	// Wind every triangle to face up (Unreal's front face: the standard cross product points down).
	for (int32 T = 0; T + 2 < S.Triangles.Num(); T += 3)
	{
		auto P = [&](int32 Idx) { const int32 Gi = S.Grid[S.Triangles[Idx]]; return FVector((Gi % Nx) * Cell, (Gi / Nx) * Cell, 0.0); };
		const FVector A = HabershamCoords::DirToUE(FVector(P(T).X, 0, P(T).Y));
		const FVector B = HabershamCoords::DirToUE(FVector(P(T + 1).X, 0, P(T + 1).Y));
		const FVector D = HabershamCoords::DirToUE(FVector(P(T + 2).X, 0, P(T + 2).Y));
		if (FVector::CrossProduct(B - A, D - A).Z > 0.0) { Swap(S.Triangles[T + 1], S.Triangles[T + 2]); }
	}
	UpdateSection(Index, S, true);
}

FVector AHabershamGround::Normal(const TArray<float>& H, int32 I, int32 J) const
{
	const double Hl = H[I * Nx + FMath::Max(J - 1, 0)];
	const double Hr = H[I * Nx + FMath::Min(J + 1, Nx - 1)];
	const double Hu = H[FMath::Max(I - 1, 0) * Nx + J];
	const double Hd = H[FMath::Min(I + 1, Nz - 1) * Nx + J];
	return HabershamCoords::DirToUE(FVector(Hl - Hr, 2.0 * Cell, Hu - Hd)).GetSafeNormal();
}

void AHabershamGround::UpdateSection(int32 Index, const FSection& S, bool bCreate)
{
	const int32 N = S.Grid.Num();
	TArray<FVector> Verts;
	TArray<FVector> Normals;
	TArray<FLinearColor> Colors;
	TArray<FVector2D> UV;
	TArray<FProcMeshTangent> Tangents;
	Verts.SetNum(N);
	Normals.SetNum(N);
	Colors.SetNum(N);
	UV.SetNum(N);
	const float K = bCutFill ? 1.0f : 0.0f;
	for (int32 V = 0; V < N; ++V)
	{
		const int32 Gi = S.Grid[V];
		const int32 I = Gi / Nx, J = Gi % Nx;
		const double Yf = Finished[Gi], Ye = Existing[Gi];
		const double Y = FMath::Lerp(Ye, Yf, Blend) + S.Lift;
		Verts[V] = HabershamCoords::ToUE(Origin.X + J * Cell, Y, Origin.Y + I * Cell);
		Normals[V] = FMath::Lerp(Normal(Existing, I, J), Normal(Finished, I, J), Blend).GetSafeNormal();
		const double Dd = (Ye - Yf) * (1.0 - Blend);
		const FLinearColor Base = S.Color * S.Jitter[V];
		const float Amt = K * FMath::SmoothStep(0.03f, 0.6f, (float)FMath::Abs(Dd)) * CutFillStrength;
		FLinearColor C = Base + ((Dd > 0.0 ? CutTint : FillTint) - Base) * Amt;
		C.A = 1.0f;
		Colors[V] = C;
		UV[V] = FVector2D(J, I);
	}
	if (bCreate)
	{
		Mesh->CreateMeshSection_LinearColor(Index, Verts, S.Triangles, Normals, UV, Colors, Tangents, false);
	}
	else
	{
		Mesh->UpdateMeshSection_LinearColor(Index, Verts, Normals, UV, Colors, Tangents, false);   // same as create: its default is sRGB
	}
}

void AHabershamGround::SetBlend(double B, bool bForce)
{
	if (!bForce && FMath::Abs(B - Blend) < 0.0005) { return; }
	Blend = B;
	for (int32 K = 0; K < Heights.Num(); ++K)
	{
		Heights[K] = FMath::Lerp(Existing[K], Finished[K], (float)B);
	}
	UpdateSection(0, GroundSection, false);
	UpdateSection(1, LawnSection, false);
	if (bShowGrades)
	{
		DrawContours();
		UpdateStakes();
	}
}

void AHabershamGround::SetCutFill(bool bOn)
{
	if (bOn == bCutFill) { return; }
	bCutFill = bOn;
	SetBlend(Blend, true);
}

void AHabershamGround::Apply(double T, const FScheduleStore& Store, FScheduleStore::EMode Mode)
{
	if (!IsBuilt()) { return; }
	bool bDone = false;
	for (const int32 Uid : LawnUids)
	{
		if (Store.Has(Uid) && T >= Store.Span(Uid, Mode).Y) { bDone = true; }
	}
	Mesh->SetMeshSectionVisible(1, bDone);
	bLawnShown = bDone;
	if (Grass) { Grass->SetVisibility(bLawnShown && !bGroundHidden); }
	double B = Grading.Num() == 0 ? 1.0 : 0.0;
	for (const FGrading& G : Grading)
	{
		if (!Store.Has(G.Uid)) { continue; }
		const FVector2D S = Store.Span(G.Uid, Mode);
		if (T >= S.Y)
		{
			B = G.To;
		}
		else if (T > S.X)
		{
			B = FMath::Lerp(G.From, G.To, (T - S.X) / FMath::Max(S.Y - S.X, 1e-6));
			break;
		}
		else
		{
			break;
		}
	}
	SetBlend(B);
}

bool AHabershamGround::Inside(double X, double Z) const
{
	return X >= Origin.X && Z >= Origin.Y && X <= Origin.X + (Nx - 1) * Cell && Z <= Origin.Y + (Nz - 1) * Cell;
}

double AHabershamGround::Sample(const TArray<float>& H, double X, double Z) const
{
	if (!IsBuilt()) { return 0.0; }
	const double Fx = FMath::Clamp((X - Origin.X) / Cell, 0.0, Nx - 1.001);
	const double Fz = FMath::Clamp((Z - Origin.Y) / Cell, 0.0, Nz - 1.001);
	const int32 J = (int32)Fx, I = (int32)Fz;
	const double Tx = Fx - J, Tz = Fz - I;
	const double H00 = H[I * Nx + J], H01 = H[I * Nx + J + 1];
	const double H10 = H[(I + 1) * Nx + J], H11 = H[(I + 1) * Nx + J + 1];
	return FMath::Lerp(FMath::Lerp(H00, H01, Tx), FMath::Lerp(H10, H11, Tx), Tz);
}

bool AHabershamGround::RayHit(const FVector& From, const FVector& Dir, double MaxDist, FVector& OutHit) const
{
	if (!IsBuilt()) { return false; }
	const FVector D = Dir.GetSafeNormal();
	double Step = 0.5;
	double Dist = 0.0;
	FVector Prev = From;
	while (Dist < MaxDist)
	{
		Dist += Step;
		const FVector P = From + D * Dist;
		if (Inside(P.X, P.Z) && P.Y <= HeightAt(P.X, P.Z))
		{
			FVector A = Prev, B = P;
			for (int32 K = 0; K < 20; ++K)
			{
				const FVector M = (A + B) * 0.5;
				if (M.Y <= HeightAt(M.X, M.Z)) { B = M; } else { A = M; }
			}
			OutHit = B;
			return true;
		}
		Prev = P;
		Step = FMath::Clamp(Dist * 0.01, 0.25, 4.0);
	}
	return false;
}
