// Security cameras: look through each one, and see on the ground what it covers.
//
// The cameras are the struct_cctv records (E2.20: two at each maintenance building). Z looks through the
// next camera and Shift+Z goes back to your own view. There is no camera submittal, so the camera is
// assumed: a 4 MP bullet with a 2.8 mm lens (102 degrees wide, 16:9), aimed the way its E2.20 symbol points
// and tilted 15 degrees down; after dark it switches to black-and-white infrared, good to about 30 m.
// "Show camera coverage" draws each camera's view on the ground out to 40 m, cut short where a wall,
// building or other element in place on the current date blocks it.

#include "Game/Habersham4DGameMode.h"
#include "Habersham4D.h"
#include "Data/HabershamCoords.h"
#include "View/ElementsActor.h"
#include "Sim/SiteGround.h"
#include "Game/HabershamPlayerController.h"
#include "Engine/World.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "ProceduralMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Engine/PostProcessVolume.h"

namespace
{
	FString CamStr(const TSharedPtr<FJsonObject>& O, const TCHAR* Key)
	{
		FString S;
		O->TryGetStringField(Key, S);
		return S;
	}
}

void AHabersham4DGameMode::BuildCameras()
{
	Cams.Reset();
	for (int32 I = 0; I < Reg->Num(); ++I)
	{
		const TSharedPtr<FJsonObject>& R = Reg->Records[I];
		if (CamStr(R, TEXT("category")) != TEXT("struct_cctv")) { continue; }
		FCam C;
		C.Record = I;
		C.Building = CamStr(R, TEXT("building"));
		C.At = Reg->CenterOf(I);
		const double Rot = FMath::DegreesToRadians(Reg->RotOf(I));
		const FVector H(FMath::Sin(Rot), 0.0, FMath::Cos(Rot));   // the record's +z: the way E2.20's symbol points
		const double Tilt = FMath::DegreesToRadians(CamTilt);
		C.Aim = FVector(H.X * FMath::Cos(Tilt), -FMath::Sin(Tilt), H.Z * FMath::Cos(Tilt));
		C.At += H * 0.12;   // the lens, at the front of the housing
		Cams.Add(C);
	}
	Cams.Sort([](const FCam& A, const FCam& B) { return A.Building != B.Building ? A.Building < B.Building : A.Record < B.Record; });
	if (Cams.Num() == 0) { return; }
	FActorSpawnParameters SP;
	SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	CamActor = GetWorld()->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), FVector(0, 0, 10000.0), FRotator::ZeroRotator, SP);
	if (UCameraComponent* C = CamActor ? CamActor->GetCameraComponent() : nullptr)
	{
		C->SetFieldOfView((float)CamHFov);
		C->SetAspectRatio((float)CamAspect);
		C->SetConstraintAspectRatio(true);
	}
	UE_LOG(LogHabersham, Log, TEXT("Security cameras: %d"), Cams.Num());
}

void AHabersham4DGameMode::ViewCamera(int32 Index)
{
	AHabershamPlayerController* PC = Controller();
	if (!PC || !CamActor) { CamViewing = -1; CamLabel.Empty(); return; }
	if (Index < 0 || Index >= Cams.Num())
	{
		CamViewing = -1;
		CamLabel.Empty();
		if (APawn* P = PC->GetPawn()) { PC->SetViewTargetWithBlend(P, 0.f); }
		return;
	}
	const FCam& C = Cams[Index];
	CamActor->SetActorLocationAndRotation(HabershamCoords::ToUE(C.At), HabershamCoords::DirToUE(C.Aim).Rotation());
	PC->SetViewTargetWithBlend(CamActor, 0.f);
	CamViewing = Index;
	const FString Where = C.Building.StartsWith(TEXT("M")) ? TEXT("maintenance building ") + C.Building.Mid(1) : TEXT("building ") + C.Building;
	CamLabel = FString::Printf(TEXT("Camera %d of %d  ·  %s  ·  %.0f° wide, 1080p (assumed)  ·  Z next, Shift+Z back"), Index + 1, Cams.Num(), *Where, CamHFov);
}

void AHabersham4DGameMode::NextCamera()
{
	if (Cams.Num() == 0) { ShowToast(TEXT("No security cameras in the model")); return; }
	ViewCamera(CamViewing + 1 < Cams.Num() ? CamViewing + 1 : -1);
}

void AHabersham4DGameMode::SetCamCoverage(bool bOn)
{
	bCamCoverage = bOn;
	bCamMeshDirty = true;
}

double AHabersham4DGameMode::RayHitDistance(const FVector& From, const FVector& Dir, double MaxDist) const
{
	const int32 I = Reg->Pick(From, Dir, MaxDist);
	if (I < 0) { return MaxDist; }
	FVector Hit, Normal;
	float Time = 0.f;
	if (FMath::LineExtentBoxIntersection(Reg->Boxes[I], From, From + Dir * MaxDist, FVector::ZeroVector, Hit, Normal, Time))
	{
		return FMath::Min(MaxDist, FVector::Dist(From, Hit));
	}
	return MaxDist;
}

void AHabersham4DGameMode::BuildCoverage()
{
	bCamMeshDirty = false;
	CamMeshT = T;
	if (CamMesh) { CamMesh->ClearAllMeshSections(); }
	if (!bCamCoverage || Cams.Num() == 0 || !Ground || !Ground->IsBuilt()) { return; }
	if (!CamMesh)
	{
		CamMesh = NewObject<UProceduralMeshComponent>(LightHolder);
		CamMesh->SetupAttachment(LightHolder->GetRootComponent());
		CamMesh->SetCastShadow(false);
		CamMesh->RegisterComponent();
		if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Habersham4D/Materials/M_Overlay.M_Overlay")))
		{
			CamMat = UMaterialInstanceDynamic::Create(M, this);
			CamMesh->SetMaterial(0, CamMat);
		}
	}
	auto GroundAt = [this](double X, double Z) { return FMath::Max(Ground->HeightAt(X, Z), Ground->DesignAt(X, Z)) + 0.18; };
	constexpr int32 Rays = 48;
	TArray<FVector> Verts, Normals;
	TArray<FVector2D> Uv;
	TArray<FColor> Colors;
	TArray<int32> Tris;
	for (const FCam& C : Cams)
	{
		const FVector H = FVector(C.Aim.X, 0.0, C.Aim.Z).GetSafeNormal();
		const int32 Base = Verts.Num();
		Verts.Add(HabershamCoords::ToUE(FVector(C.At.X, GroundAt(C.At.X, C.At.Z), C.At.Z)));
		Colors.Add(FColor(255, 214, 64, 140));
		for (int32 K = 0; K <= Rays; ++K)
		{
			const double A = FMath::DegreesToRadians(-CamHFov / 2.0 + CamHFov * K / Rays);
			// Turn the level aim about the vertical (data frame, y up).
			const FVector D(H.X * FMath::Cos(A) + H.Z * FMath::Sin(A), 0.0, -H.X * FMath::Sin(A) + H.Z * FMath::Cos(A));
			// Blocked where a wall or building stands in the way, a meter and a half above the ground.
			const FVector From(C.At.X + D.X * 0.4, FMath::Max(GroundAt(C.At.X, C.At.Z) + 1.5, C.At.Y - 1.0), C.At.Z + D.Z * 0.4);
			const double Reach = 0.4 + RayHitDistance(From, D, CamRange - 0.4);
			const FVector P = FVector(C.At.X, 0.0, C.At.Z) + D * Reach;
			Verts.Add(HabershamCoords::ToUE(FVector(P.X, GroundAt(P.X, P.Z), P.Z)));
			const uint8 Alpha = (uint8)FMath::Clamp(140.0 * (1.0 - 0.6 * Reach / CamRange), 40.0, 140.0);
			Colors.Add(FColor(255, 214, 64, Alpha));
			if (K > 0) { Tris.Append({ Base, Base + K, Base + K + 1 }); }
		}
	}
	Normals.Init(FVector::UpVector, Verts.Num());
	Uv.Init(FVector2D::ZeroVector, Verts.Num());
	CamMesh->CreateMeshSection(0, Verts, Tris, Normals, Uv, Colors, TArray<FProcMeshTangent>(), false);
}

void AHabersham4DGameMode::TickCameras(float DeltaSeconds)
{
	if (CamViewing >= 0)
	{
		const AHabershamPlayerController* PC = Controller();
		if (!PC || PC->GetViewTarget() != CamActor)   // a walk or the overview took the view back
		{
			CamViewing = -1;
			CamLabel.Empty();
		}
		else if (UCameraComponent* C = CamActor->GetCameraComponent())
		{
			// After dark: black and white infrared, a little grain, and brighter, as these cameras do.
			const bool bNight = SunNow.Elevation < -4.0;
			FPostProcessSettings& PP = C->PostProcessSettings;
			PP.bOverride_ColorSaturation = bNight;
			PP.ColorSaturation = FVector4(0.0, 0.0, 0.0, 1.0);
			PP.bOverride_FilmGrainIntensity = true;
			PP.FilmGrainIntensity = bNight ? 0.5f : 0.08f;
			PP.bOverride_AutoExposureBias = bNight;
			PP.AutoExposureBias = 2.5f;
			C->PostProcessBlendWeight = 1.0f;
		}
	}
	if (bCamCoverage && (bCamMeshDirty || FMath::Abs(T - CamMeshT) > 7.0 * FScheduleStore::Day)) { BuildCoverage(); }
	else if (!bCamCoverage && bCamMeshDirty) { BuildCoverage(); }
	if (CamMat && Post) { CamMat->SetScalarParameterValue(TEXT("Brightness"), FMath::Pow(2.0f, -Post->Settings.AutoExposureBias)); }
}
