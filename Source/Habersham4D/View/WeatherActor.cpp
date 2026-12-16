// Setup, drawing and rain. Wind and the tornado are in WeatherWind.cpp, fire in WeatherFire.cpp.
#include "View/WeatherActor.h"
#include "Habersham4D.h"
#include "Data/HabershamCoords.h"
#include "Sim/SiteGround.h"
#include "View/ElementsActor.h"
#include "Async/Async.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	constexpr double MpsPerInHr = 0.0254 / 3600.0;
	constexpr double InPerM = 39.3701;
	constexpr double GalPerM3 = 264.172;
	constexpr double StormRate = 60.0;        // storm seconds per second on screen
	constexpr int32 MaxPuffs = 1600;
	constexpr int32 MaxDrops = 2600;
	constexpr double DropBox = 22.0;          // rain is drawn this far around the eye, meters
	constexpr double DropTall = 14.0;
	const TCHAR* MatDir = TEXT("/Game/Habersham4D/Materials/");

	FString Str(const TSharedPtr<FJsonObject>& O, const TCHAR* Key)
	{
		FString S;
		const TSharedPtr<FJsonValue> V = O->TryGetField(Key);
		if (V.IsValid() && !V->IsNull()) { V->TryGetString(S); }
		return S;
	}
}

AHabershamWeather::AHabershamWeather()
{
	PrimaryActorTick.bCanEverTick = false;   // the game mode calls Advance
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

UInstancedStaticMeshComponent* AHabershamWeather::MakeInstances(const TCHAR* Mesh, UMaterialInterface* Mat, int32 Floats)
{
	UInstancedStaticMeshComponent* C = NewObject<UInstancedStaticMeshComponent>(this);
	C->SetupAttachment(GetRootComponent());
	C->SetMobility(EComponentMobility::Movable);
	C->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, Mesh));
	if (Mat) { C->SetMaterial(0, Mat); }
	C->SetNumCustomDataFloats(Floats);
	C->SetCastShadow(false);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetAffectDistanceFieldLighting(false);
	C->bVisibleInRayTracing = false;
	C->RegisterComponent();
	return C;
}

void AHabershamWeather::Setup(AHabershamElements* InReg, AHabershamGround* InGround, const FScheduleStore* InStore, const TMap<FString, TArray<FBox>>& InFootprints)
{
	Reg = InReg;
	Ground = InGround;
	Store = InStore;
	Footprints = InFootprints;
	Cat.SetNum(Reg->Num());
	for (int32 I = 0; I < Reg->Num(); ++I)
	{
		const FString C = Str(Reg->Records[I], TEXT("category"));
		Cat[I] = FName(*C);
		ByCat.FindOrAdd(C).Add(I);
	}

	auto Mat = [this](const TCHAR* Name) -> UMaterialInstanceDynamic*
	{
		UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, *(FString(MatDir) + Name + TEXT(".") + Name));
		return M ? UMaterialInstanceDynamic::Create(M, this) : nullptr;
	};
	PuffMat = Mat(TEXT("M_Puff"));
	DropMat = Mat(TEXT("M_Puff"));
	if (DropMat) { DropMat->SetScalarParameterValue(TEXT("Soft"), 0.0f); }
	Puffs = MakeInstances(TEXT("/Engine/BasicShapes/Sphere.Sphere"), PuffMat, 4);
	Drops = MakeInstances(TEXT("/Engine/BasicShapes/Cube.Cube"), DropMat, 4);
	BitMesh = MakeInstances(TEXT("/Engine/BasicShapes/Cube.Cube"), LoadObject<UMaterialInterface>(nullptr, *(FString(MatDir) + TEXT("M_Element.M_Element"))), 4);
	WaterMesh = NewObject<UProceduralMeshComponent>(this);
	WaterMesh->SetupAttachment(GetRootComponent());
	WaterMesh->SetCastShadow(false);
	WaterMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	WaterMesh->RegisterComponent();
	WaterMat = Mat(TEXT("M_Water"));
	DepthMat = Mat(TEXT("M_Overlay"));
	FireLight = NewObject<UPointLightComponent>(this);
	FireLight->SetupAttachment(GetRootComponent());
	FireLight->SetMobility(EComponentMobility::Movable);
	FireLight->SetLightColor(FLinearColor(1.0f, 0.45f, 0.14f));
	FireLight->SetAttenuationRadius(4000.0f);
	FireLight->SetCastShadows(false);
	FireLight->SetVisibility(false);
	FireLight->RegisterComponent();

	// The storm drain, read off the civil sheets.
	FString Text;
	TSharedPtr<FJsonObject> J;
	if (FFileHelper::LoadFileToString(Text, *FPaths::Combine(FPaths::ProjectConfigDir(), TEXT("drainage.json"))) && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), J) && J.IsValid())
	{
		constexpr double Ft = HabershamCoords::Ft;
		auto Slots = [](const TSharedPtr<FJsonObject>& O, FInletData& D)
		{
			D.X = O->GetNumberField(TEXT("x"));
			D.Z = O->GetNumberField(TEXT("z"));
			for (const TSharedPtr<FJsonValue>& V : O->GetArrayField(TEXT("openings")))
			{
				const TSharedPtr<FJsonObject> S = V->AsObject();
				D.Slots.Add({ S->GetNumberField(TEXT("sill_ft")), S->GetNumberField(TEXT("width_ft")) * Ft, S->GetNumberField(TEXT("height_ft")) * Ft, Str(S, TEXT("on")) });
			}
		};
		for (const TSharedPtr<FJsonValue>& V : J->GetArrayField(TEXT("inlets")))
		{
			const TSharedPtr<FJsonObject> O = V->AsObject();
			FInletData D;
			Slots(O, D);
			D.Name = O->GetStringField(TEXT("name"));
			D.To = Str(O, TEXT("to"));
			D.CapM3s = O->GetNumberField(TEXT("pipe_cfs")) * 0.0283168;
			InletData.Add(D);
		}
		for (const TSharedPtr<FJsonValue>& V : J->GetArrayField(TEXT("outfalls")))
		{
			const TSharedPtr<FJsonObject> O = V->AsObject();
			OutfallData.Add(FVector2D(O->GetNumberField(TEXT("x")), O->GetNumberField(TEXT("z"))));
			OutfallNames.Add(O->GetStringField(TEXT("name")));
		}
		for (const TSharedPtr<FJsonValue>& V : J->GetArrayField(TEXT("curb_openings")))
		{
			const TSharedPtr<FJsonObject> O = V->AsObject();
			CurbOpenings.Add(FVector(O->GetNumberField(TEXT("x")), O->GetNumberField(TEXT("width_ft")) * Ft, O->GetNumberField(TEXT("z"))));
		}
		for (const TSharedPtr<FJsonValue>& V : J->GetArrayField(TEXT("flumes")))
		{
			const TSharedPtr<FJsonObject> O = V->AsObject();
			const TArray<TSharedPtr<FJsonValue>>& A = O->GetArrayField(TEXT("from"));
			const TArray<TSharedPtr<FJsonValue>>& B = O->GetArrayField(TEXT("to"));
			Flumes.Add(MakeTuple(FVector2D(A[0]->AsNumber(), A[1]->AsNumber()), FVector2D(B[0]->AsNumber(), B[1]->AsNumber()), O->GetNumberField(TEXT("width_ft")) * Ft));
		}
		PondOutlet.Name = TEXT("Pond outlet");
		Slots(J->GetObjectField(TEXT("pond_outlet")), PondOutlet);
		for (const TSharedPtr<FJsonValue>& V : J->GetArrayField(TEXT("installed_by"))) { InletUids.Add((int32)V->AsNumber()); }
	}
	else
	{
		UE_LOG(LogHabersham, Warning, TEXT("Config/drainage.json not read: the rain has no storm drain"));
	}
	SetLimits();
}

void AHabershamWeather::OnDate(double InT, FScheduleStore::EMode InMode)
{
	T = InT;
	Mode = InMode;
	bTerrainDirty = true;
}

void AHabershamWeather::Advance(float Dt, const FVector& InEye, float ExposureBias, float SkyK)
{
	Eye = InEye;
	Clock += Dt;
	// Unlit puffs and drops are drawn at their own color whatever the exposure, and dim with the sky.
	Bright = FMath::Pow(2.0f, -ExposureBias) * FMath::Clamp(SkyK, 0.04f, 1.0f);
	if (PuffMat) { PuffMat->SetScalarParameterValue(TEXT("Brightness"), Bright); }
	if (DropMat) { DropMat->SetScalarParameterValue(TEXT("Brightness"), Bright); }
	if (DepthMat) { DepthMat->SetScalarParameterValue(TEXT("Brightness"), FMath::Pow(2.0f, -ExposureBias)); }
	if (WaterMat)   // what the water mirrors: the gray or blue sky
	{
		const FLinearColor SkyC = FMath::Lerp(FLinearColor(0.42f, 0.55f, 0.72f), FLinearColor(0.46f, 0.49f, 0.52f), GloomNow) * Bright;
		WaterMat->SetVectorParameterValue(TEXT("SkyColor"), SkyC);
		WaterMat->SetScalarParameterValue(TEXT("Ripple"), RainInHr > 0.0 ? 0.10f : 0.035f);
	}
	const float GloomTo = GloomTarget();
	GloomNow = FMath::Abs(GloomTo - GloomNow) < 0.005f ? GloomTo : FMath::Lerp(GloomNow, GloomTo, FMath::Min(Dt * 1.5f, 1.0f));
	BeginPuffs();
	TickRain(Dt);
	TickWind(Dt);
	TickFire(Dt);
	EndPuffs();
	TickBits(Dt);
	bSetBack = RainInHr > 0.0 || WindMph > 0.0 || bTornado || bFire || WindLost > 0 || Burnt > 0 || TreesDown > 0 || bWaterDrawn;
	if (bSetBack) { Reg->Flush(); }
}

float AHabershamWeather::GloomTarget() const
{
	return FMath::Max3(FMath::Clamp((float)RainInHr * 0.45f, 0.0f, 1.0f) * 0.95f, bTornado ? 0.97f : 0.0f, FMath::Clamp((float)(WindMph - 25.0) / 60.0f, 0.0f, 0.7f));
}

void AHabershamWeather::Reset()
{
	RainInHr = 0.0;
	WindMph = WindNow = 0.0;
	bTornado = false;
	FinishRunoff(true);
	Flow.Clear();
	Shown.Clear();
	SinceRain = 1e9;
	Owed = 0.0;
	DrawWater();
	RainLine.Empty();
	DrainLine.Empty();
	WindLine.Empty();
	TornadoLine.Empty();
	FireLine.Empty();
	WindLost = TreesDown = Burnt = HeadsOpen = 0;
	MaxDriveDepth = MaxPondDepth = DriveWetShare = 0.0;
	for (FTreeGroup& G : Trees)
	{
		G.Lean = G.LeanTo = 0.0;
		G.bDown = false;
		for (int32 K = 0; K < G.Records.Num(); ++K) { Reg->SetPose(G.Records[K], G.Rest[K], G.Rot[K], 0.0); }
	}
	Bits.Reset();
	bBitsDirty = true;
	BurningNow.Reset();
	FireState.Reset();
	Heat.Reset();
	FireGrid.Reset();
	Heads.Reset();
	Smoke.Reset();
	bFire = false;
	FireTime = FireOwed = 0.0;
	UpdateFlames();
	Reg->ClearDamage();
	++DamageSerial;
	bNeedApply = true;
}

// ---- puffs: smoke, dust, the funnel -----------------------------------------------------------

void AHabershamWeather::BeginPuffs()
{
	PuffCount = 0;
	PuffXf.SetNum(MaxPuffs, EAllowShrinking::No);
	PuffData.SetNum(MaxPuffs * 4, EAllowShrinking::No);
}

void AHabershamWeather::Puff(const FVector& At, const FVector& Size, const FLinearColor& C, float Alpha)
{
	if (PuffCount >= MaxPuffs || Alpha < 0.01f) { return; }
	PuffXf[PuffCount] = FTransform(FQuat::Identity, HabershamCoords::ToUE(At), HabershamCoords::SizeToScale(Size));
	float* D = &PuffData[PuffCount * 4];
	D[0] = C.R; D[1] = C.G; D[2] = C.B; D[3] = Alpha;
	++PuffCount;
}

void AHabershamWeather::EndPuffs()
{
	if (PuffCount == 0 && PuffShown == 0) { return; }
	// Instances are added once and kept; the spare ones are shrunk to nothing.
	while (Puffs->GetInstanceCount() < PuffCount) { Puffs->AddInstance(FTransform(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector), true); }
	const int32 N = FMath::Min(FMath::Max(PuffCount, PuffShown), Puffs->GetInstanceCount());
	for (int32 K = PuffCount; K < N; ++K) { PuffXf[K] = FTransform(FQuat::Identity, HabershamCoords::ToUE(Eye), FVector::ZeroVector); }
	TArray<FTransform> X(PuffXf.GetData(), N);
	Puffs->BatchUpdateInstancesTransforms(0, X, true, false, true);
	for (int32 K = 0; K < PuffCount; ++K) { Puffs->SetCustomData(K, TArrayView<const float>(&PuffData[K * 4], 4), false); }
	Puffs->MarkRenderStateDirty();
	PuffShown = PuffCount;
}

// ---- rain ---------------------------------------------------------------------------------------

/** The ground the water runs on: today's grade, the buildings, paving, curbs, drains and downspouts in place. */
void AHabershamWeather::RebuildTerrain()
{
	bTerrainDirty = false;
	const TSharedPtr<FJsonObject>* Ter = nullptr;
	if (!Reg->Meta->TryGetObjectField(TEXT("terrain"), Ter)) { return; }
	const int32 Nx = (int32)(*Ter)->GetNumberField(TEXT("nx")), Nz = (int32)(*Ter)->GetNumberField(TEXT("nz"));
	const TArray<TSharedPtr<FJsonValue>>& O = (*Ter)->GetArrayField(TEXT("origin_m"));
	if (Flow.Nx != Nx) { Flow.Setup(Nx, Nz, (*Ter)->GetNumberField(TEXT("cell_m")), FVector2D(O[0]->AsNumber(), O[1]->AsNumber())); }
	const int32 N = Nx * Nz;
	Offset.Init(0.02f, N);
	for (int32 I = 0; I < N; ++I)
	{
		const FVector2D P = Flow.PosOf(I);
		Flow.Ground[I] = (float)Ground->HeightAt(P.X, P.Y);
		Flow.Blocked[I] = 0;
		Flow.Paved[I] = 0;
	}
	auto Cells = [this](const FBox& B, double Grow, TFunctionRef<void(int32)> Fn)
	{
		const int32 I0 = FMath::Max(FMath::CeilToInt((B.Min.X - Grow - Flow.Origin.X) / Flow.Cell), 0), I1 = FMath::Min(FMath::FloorToInt((B.Max.X + Grow - Flow.Origin.X) / Flow.Cell), Flow.Nx - 1);
		const int32 J0 = FMath::Max(FMath::CeilToInt((B.Min.Z - Grow - Flow.Origin.Y) / Flow.Cell), 0), J1 = FMath::Min(FMath::FloorToInt((B.Max.Z + Grow - Flow.Origin.Y) / Flow.Cell), Flow.Nz - 1);
		for (int32 J = J0; J <= J1; ++J) { for (int32 I = I0; I <= I1; ++I) { Fn(J * Flow.Nx + I); } }
	};
	auto Shown1 = [this](const TCHAR* C, TFunctionRef<void(int32)> Fn)
	{
		if (const TArray<int32>* L = ByCat.Find(C)) { for (const int32 I : *L) { if (Reg->IsVisibleRecord(I)) { Fn(I); } } }
	};
	// Paving is tiled in pieces about a cell wide: the half-tile margin leaves no gaps.
	for (const TCHAR* C : { TEXT("paving"), TEXT("gravel_parking") })
	Shown1(C, [&](int32 R) { Cells(Reg->Boxes[R], 0.2, [&](int32 K) { Flow.Paved[K] = 1; Offset[K] = 0.0914f; }); });
	for (const TCHAR* C : { TEXT("sidewalks"), TEXT("existing_paving") })   // the streets drain to their own inlets, which are not in the set
	Shown1(C, [&](int32 R) { Cells(Reg->Boxes[R], 0.0, [&](int32 K) { if (!Flow.Paved[K]) { Flow.Paved[K] = 2; Offset[K] = 0.1067f; } }); });

	// Curbs: 6 inches (0.1524) over the paving, on the faces between cells they cross.
	Flow.SillX.Init(-1e9f, N);
	Flow.SillZ.Init(-1e9f, N);
	Shown1(TEXT("curbs"), [&](int32 R)
	{
		const FBox& B = Reg->Boxes[R];
		const int32 I0 = FMath::Max(FMath::FloorToInt((B.Min.X - Flow.Origin.X) / Flow.Cell), 0), I1 = FMath::Min(FMath::CeilToInt((B.Max.X - Flow.Origin.X) / Flow.Cell), Nx - 2);
		const int32 J0 = FMath::Max(FMath::FloorToInt((B.Min.Z - Flow.Origin.Y) / Flow.Cell), 0), J1 = FMath::Min(FMath::CeilToInt((B.Max.Z - Flow.Origin.Y) / Flow.Cell), Nz - 2);
		for (int32 J = J0; J <= J1; ++J)
		{
			for (int32 I = I0; I <= I1; ++I)
			{
				const int32 K = J * Nx + I;
				const FVector2D P = Flow.PosOf(K);
				const double Half = Flow.Cell * 0.5;
				if (P.Y > B.Min.Z - Half && P.Y < B.Max.Z + Half && P.X < B.Max.X && P.X + Flow.Cell > B.Min.X) { Flow.SillX[K] = FMath::Max(Flow.Ground[K], Flow.Ground[K + 1]) + 0.1524f; }
				if (P.X > B.Min.X - Half && P.X < B.Max.X + Half && P.Y < B.Max.Z && P.Y + Flow.Cell > B.Min.Z) { Flow.SillZ[K] = FMath::Max(Flow.Ground[K], Flow.Ground[K + Nx]) + 0.1524f; }
			}
		}
	});

	// Where the sheets break the curb: curb openings, and flumes that carry the gutter through an island.
	for (const FVector& Gap : CurbOpenings)
	{
		const double Reach = FMath::Max(Gap.Y, Flow.Cell) * 0.5 + Flow.Cell;
		Cells(FBox(FVector(Gap.X, 0, Gap.Z), FVector(Gap.X, 0, Gap.Z)), Reach, [&](int32 K) { Flow.SillX[K] = Flow.SillZ[K] = -1e9f; });
	}
	for (const TTuple<FVector2D, FVector2D, double>& Fl : Flumes)
	{
		const FVector2D A = Fl.Get<0>(), B = Fl.Get<1>();
		const double Ya = Ground->HeightAt(A.X, A.Y), Yb = Ground->HeightAt(B.X, B.Y);
		TArray<int32> In;
		Cells(FBox(FVector(FMath::Min(A.X, B.X), 0, FMath::Min(A.Y, B.Y)), FVector(FMath::Max(A.X, B.X), 0, FMath::Max(A.Y, B.Y))), Fl.Get<2>() * 0.5, [&](int32 K) { In.Add(K); });
		for (const int32 K : In)
		{
			const double S = FMath::Clamp(FVector2D::DotProduct(Flow.PosOf(K) - A, B - A) / (B - A).SizeSquared(), 0.0, 1.0);
			Flow.Ground[K] = FMath::Min(Flow.Ground[K], (float)FMath::Lerp(Ya, Yb, S));
			Flow.Paved[K] = 1;
			if (In.Contains(K + 1)) { Flow.SillX[K] = -1e9f; }
			if (In.Contains(K + Nx)) { Flow.SillZ[K] = -1e9f; }
		}
	}

	// Buildings, once their slabs are in: no water runs through them, and their roof water comes down
	// at the downspouts, or all round the walls before those are up.
	Flow.Spouts.Reset();
	TSet<int32> BuildingsIn;
	Shown1(TEXT("slab"), [&](int32 R) { BuildingsIn.Add(Reg->BuildingId[R]); });
	for (const TPair<FString, TArray<FBox>>& KV : Footprints)
	{
		const int32 Id = Reg->BuildingIdOf(KV.Key);
		if (!BuildingsIn.Contains(Id)) { continue; }
		double Roof = 0.0;
		TArray<int32> Own;
		for (const FBox& B : KV.Value)
		{
			Roof += B.GetSize().X * B.GetSize().Z;
			Cells(B, 0.0, [&](int32 K) { if (!Flow.Blocked[K]) { Flow.Blocked[K] = 1; Flow.Depth[K] = 0.0f; Own.Add(K); } });
		}
		TSet<int32> Under;   // the roof seen from above: its pieces overlap
		Shown1(TEXT("roofing"), [&](int32 R) { if (Reg->BuildingId[R] == Id) { Cells(Reg->Boxes[R], 0.0, [&](int32 K) { Under.Add(K); }); } });
		Roof = FMath::Max(Own.Num(), FMath::Min(Under.Num(), FMath::RoundToInt(Own.Num() * 1.15))) * Flow.Cell * Flow.Cell;
		TArray<int32> At;
		Shown1(TEXT("downspouts"), [&](int32 R)
		{
			if (Reg->BuildingId[R] != Id) { return; }
			const int32 K = Flow.LowCellNear(Reg->CenterOf(R).X, Reg->CenterOf(R).Z, 2);
			if (K >= 0) { At.Add(K); }
		});
		if (At.Num() == 0)
		{
			for (const int32 K : Own)
			{
				for (const int32 D : { -1, 1, -Nx, Nx }) { if (K + D >= 0 && K + D < N && !Flow.Blocked[K + D]) { At.Add(K + D); } }
			}
		}
		for (const int32 K : At) { Flow.Spouts.Add({ K, Roof / At.Num() }); }
	}

	// The storm drain, once its pipe and boxes are in.
	bInlets = InletUids.Num() > 0;
	for (const int32 U : InletUids) { const FVector2D S = Store->Span(U, Mode); if (FMath::IsNaN(S.Y) || S.Y > T) { bInlets = false; } }
	TArray<double> Taken;
	for (const FRunoff::FInlet& I : Flow.Inlets) { Taken.Add(I.TakenM3); }
	TArray<double> Full;
	for (const FRunoff::FInlet& I : Flow.Inlets) { Full.Add(I.FullSeconds); }
	Flow.Inlets.Reset();
	Flow.Outfalls.Reset();
	for (int32 K = 0; K < OutfallData.Num(); ++K)
	{
		FRunoff::FOutfall F;
		F.Cell = Flow.LowCellNear(OutfallData[K].X, OutfallData[K].Y, 2);
		F.Name = OutfallNames[K];
		Flow.Outfalls.Add(F);
	}
	auto AddInlet = [&](const FInletData& D)
	{
		FRunoff::FInlet I;
		I.Name = D.Name;
		I.CapM3s = D.CapM3s;
		I.To = InletData.IndexOfByPredicate([&D](const FInletData& Q) { return Q.Name == D.To; });
		I.Outfall = OutfallNames.Find(D.To);
		const int32 C = Flow.CellAt(D.X, D.Z);
		for (const FSlotData& S : D.Slots)
		{
			FRunoff::FOpening Op;
			Op.Sill = (S.SillFt - Ground->DatumFt) * HabershamCoords::Ft;
			Op.Width = S.Width;
			Op.Height = S.Height;
			const bool bGutter = S.On == TEXT("gutter"), bBack = S.On == TEXT("back");
			// The two cells in front of the opening: on the paving for the gutter side, off it for the back.
			TArray<TPair<double, int32>> Near;
			for (int32 Dj = -3; Dj <= 3 && C >= 0; ++Dj)
			{
				for (int32 Di = -3; Di <= 3; ++Di)
				{
					const int32 K = C + Dj * Nx + Di;
					if (K < 0 || K >= N || Flow.Blocked[K]) { continue; }
					const double Off = FVector2D::Distance(Flow.PosOf(K), FVector2D(D.X, D.Z));
					if ((bGutter && Flow.Paved[K] != 1) || (bBack && Flow.Paved[K] == 1)) { continue; }
					if (Off < (bGutter || bBack ? 2.4 : 0.8)) { Near.Add({ Off + (bGutter || bBack ? 4.0 * Flow.Ground[K] : 0.0), K }); }
				}
			}
			Near.Sort([](const TPair<double, int32>& A, const TPair<double, int32>& B) { return A.Key < B.Key; });
			for (int32 K = 0; K < FMath::Min(Near.Num(), 2); ++K) { Op.Cells.Add(Near[K].Value); }
			// The gutter is depressed to the lip (D-1), and the yard graded to it.
			if (bInlets) { for (const int32 K : Op.Cells) { Flow.Ground[K] = FMath::Min(Flow.Ground[K], (float)Op.Sill); } }
			I.Openings.Add(Op);
		}
		Flow.Inlets.Add(I);
	};
	for (const FInletData& D : InletData) { AddInlet(D); }
	if (PondOutlet.Slots.Num() > 0) { AddInlet(PondOutlet); }
	for (int32 K = 0; K < Full.Num() && K < Flow.Inlets.Num(); ++K) { Flow.Inlets[K].FullSeconds = Full[K]; }
	for (int32 K = 0; K < Taken.Num() && K < Flow.Inlets.Num(); ++K) { Flow.Inlets[K].TakenM3 = Taken[K]; }

	// What keeps the rain off, for drawing it: roofs, floors, decks and carports.
	CoverAt0 = Flow.Origin;
	CoverNx = (int32)(Nx * Flow.Cell);
	CoverNz = (int32)(Nz * Flow.Cell);
	Cover.Init(-1e9f, CoverNx * CoverNz);
	for (const TCHAR* C : { TEXT("roofing"), TEXT("roof_decking"), TEXT("gypcrete"), TEXT("floor_framing"), TEXT("carports"), TEXT("soffit") })
	{
		Shown1(C, [&](int32 R)
		{
			const FBox& B = Reg->Boxes[R];
			const int32 I0 = FMath::Max(FMath::RoundToInt(B.Min.X - CoverAt0.X), 0), I1 = FMath::Min(FMath::RoundToInt(B.Max.X - CoverAt0.X), CoverNx - 1);
			const int32 J0 = FMath::Max(FMath::RoundToInt(B.Min.Z - CoverAt0.Y), 0), J1 = FMath::Min(FMath::RoundToInt(B.Max.Z - CoverAt0.Y), CoverNz - 1);
			for (int32 J = J0; J < J1; ++J) { for (int32 I = I0; I < I1; ++I) { float& V = Cover[J * CoverNx + I]; V = FMath::Max(V, (float)B.Max.Y); } }
		});
	}
}

double AHabershamWeather::CoverAt(double X, double Z) const
{
	const int32 I = FMath::FloorToInt(X - CoverAt0.X), J = FMath::FloorToInt(Z - CoverAt0.Y);
	return I < 0 || J < 0 || I >= CoverNx || J >= CoverNz ? -1e9 : Cover[J * CoverNx + I];
}

void AHabershamWeather::FinishRunoff(bool bWait)
{
	if (!Job.IsValid()) { return; }
	if (!bWait && !Job.IsReady()) { return; }
	Job.Wait();
	Job = TFuture<void>();
	Shown = Flow;
	ReadWater();
	DrawWater();
}

void AHabershamWeather::ReadWater()
{
	MaxDriveDepth = MaxPondDepth = 0.0;
	int32 Pave = 0, Under = 0;
	for (int32 K = 0; K < Shown.Depth.Num(); ++K)
	{
		if (Shown.Blocked[K]) { continue; }
		if (Shown.Paved[K] != 1) { MaxPondDepth = FMath::Max(MaxPondDepth, (double)Shown.Depth[K]); continue; }
		++Pave;
		Under += Shown.Depth[K] > 0.0254f ? 1 : 0;
		if (Shown.Depth[K] > MaxDriveDepth) { MaxDriveDepth = Shown.Depth[K]; const FVector2D P = Shown.PosOf(K); MaxDriveAt = FVector(P.X, Shown.Ground[K] + Offset[K], P.Y); }
	}
	DriveWetShare = Pave > 0 ? (double)Under / Pave : 0.0;
}

void AHabershamWeather::SkipRain(double Minutes)
{
	FinishRunoff(true);
	if (bTerrainDirty) { RebuildTerrain(); }
	Flow.Run(Minutes * 60.0, RainInHr * MpsPerInHr, bInlets);
	SinceRain = RainInHr > 0.0 ? 0.0 : SinceRain + Minutes * 60.0;
	Shown = Flow;
	WetNow = RainInHr > 0.0 ? 1.0f : WetNow;
	GloomNow = GloomTarget();
	ReadWater();
	DrawWater();
}

void AHabershamWeather::TickRain(float Dt)
{
	const bool bRain = RainInHr > 0.01;
	if (bRain) { SinceRain = 0.0; }
	// Water keeps running off for two hours of storm time after the rain stops, then stands where it is.
	const bool bRun = bRain || (SinceRain < 7200.0 && Shown.IsReady());
	FinishRunoff(false);
	if (bRun)
	{
		Owed = FMath::Min(Owed + Dt * StormRate, 120.0);
		if (!Job.IsValid())
		{
			if (bTerrainDirty) { RebuildTerrain(); }
			const double Sec = Owed, Rain = RainInHr * MpsPerInHr;
			const bool bOpen = bInlets;
			Owed = 0.0;
			if (!bRain) { SinceRain += Sec; }
			FRunoff* F = &Flow;
			if (Flow.IsReady()) { Job = Async(EAsyncExecution::ThreadPool, [F, Sec, Rain, bOpen]() { F->Run(Sec, Rain, bOpen); }); }
		}
	}
	const float WetTo = bRain ? 1.0f : SinceRain < 7200.0 ? 1.0f - (float)(SinceRain / 7200.0) : 0.0f;
	WetNow = FMath::Lerp(WetNow, WetTo, FMath::Min(Dt * 1.2f, 1.0f));
	Reg->SetWet(WetNow < 0.02f ? 0.0f : WetNow);

	if (bRun && Shown.IsReady())
	{
		const double AreaM2 = FMath::Max(Shown.RainM3, 1e-9);
		RainLine = FString::Printf(TEXT("%.1f in/hr for %.0f min of storm (a minute a second)   ·   %s gal fell"), RainInHr, Shown.StormSeconds / 60.0, *FText::AsNumber((int64)(Shown.RainM3 * GalPerM3)).ToString());
		const FRunoff::FInlet* Out = Shown.Inlets.Num() > 0 ? &Shown.Inlets.Last() : nullptr;
		double Inlets = 0.0;
		for (const FRunoff::FInlet& I : Shown.Inlets) { if (&I != Out) { Inlets += I.TakenM3; } }
		DrainLine = FString::Printf(TEXT("Drives: deepest %.1f in, %.0f%% under an inch or more. Detention pond and low ground: deepest %.1f ft. %s"),
			MaxDriveDepth * InPerM, DriveWetShare * 100.0, MaxPondDepth / HabershamCoords::Ft,
			bInlets ? *FString::Printf(TEXT("Storm inlets took %.0f%%."), 100.0 * Inlets / AreaM2) : TEXT("Storm drain not in yet."));
		const double Here = Shown.DepthAt(Eye.X, Eye.Z);
		if (Here > 0.005) { DrainLine += FString::Printf(TEXT(" Water under you: %.1f in."), Here * InPerM); }
	}

	// The drops: a box of them round the eye, each wrapping round inside it.
	const int32 Want = bRain ? FMath::Clamp((int32)(350 + RainInHr * 420), 0, MaxDrops) : 0;
	if (Want == 0 && DropXf.Num() == 0) { return; }
	const FVector W = WindVector(Eye) * 0.75;
	const FVector V(W.X, -8.0, W.Z);
	const FQuat Q = FQuat::FindBetweenNormals(FVector::UpVector, HabershamCoords::DirToUE(V).GetSafeNormal());
	if (Drops->GetInstanceCount() == 0)
	{
		TArray<FTransform> Zero;
		Zero.Init(FTransform(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector), MaxDrops);
		Drops->AddInstances(Zero, false, true);
		for (int32 K = 0; K < MaxDrops; ++K) { Drops->SetCustomData(K, TArray<float>{ 0.72f, 0.76f, 0.80f, 0.34f }, false); }
	}
	const int32 N = FMath::Max(Want, DropXf.Num());
	DropXf.SetNum(N, EAllowShrinking::No);
	FRandomStream R(91);
	auto Wrap = [](double A, double Center, double Span) { return Center + FMath::Fmod(FMath::Fmod(A - Center, Span) + Span * 1.5, Span) - Span * 0.5; };
	for (int32 K = 0; K < N; ++K)
	{
		const FVector S(R.FRand() * 1000.0, R.FRand() * 1000.0, R.FRand() * 1000.0);
		const FVector P(Wrap(S.X + V.X * Clock, Eye.X, DropBox * 2.0), Wrap(S.Y + V.Y * Clock, Eye.Y, DropTall), Wrap(S.Z + V.Z * Clock, Eye.Z, DropBox * 2.0));
		const bool bShow = K < Want && P.Y > CoverAt(P.X, P.Z) && P.Y > Ground->HeightAt(P.X, P.Z);
		const double Len = 0.32 + 0.25 * R.FRand();
		const double Near = FVector::Dist(P, Eye);
		const double Wide = FMath::Clamp(0.0011 * Near, 0.0012, 0.010);   // about a pixel wide near or far
		DropXf[K] = FTransform(Q, HabershamCoords::ToUE(P), bShow && Near > 0.8 ? FVector(Wide, Wide, Len) : FVector::ZeroVector);
		if (bShow && K < 260)   // and a splash under some of them
		{
			const double Gy = Ground->HeightAt(P.X, P.Z) + 0.12;
			const double Age = FMath::Frac(Clock * 5.0 + S.Y);
			if (CoverAt(P.X, P.Z) < Gy && FMath::Abs(Gy - Eye.Y) < 15.0) { Puff(FVector(P.X, Gy + Age * 0.04, P.Z), FVector(0.03 + 0.10 * Age, 0.05, 0.03 + 0.10 * Age), FLinearColor(0.75f, 0.79f, 0.83f), 0.35f * (1.0f - (float)Age)); }
		}
	}
	Drops->BatchUpdateInstancesTransforms(0, DropXf, true, true, true);
	if (Want == 0) { DropXf.Reset(); }
	else { DropXf.SetNum(Want, EAllowShrinking::No); }
}

/** The standing and running water as a surface over the grid; thin films are left to the wet look. */
void AHabershamWeather::DrawWater()
{
	const FRunoff& W = Shown;
	if (!W.IsReady()) { return; }
	const int32 N = W.Nx * W.Nz;
	TArray<FVector> V, Nm;
	TArray<FLinearColor> C;
	V.SetNum(N);
	C.SetNum(N);
	bool bAny = false;
	for (int32 K = 0; K < N; ++K)
	{
		const FVector2D P = W.PosOf(K);
		const double D = W.Depth[K];
		// From half an inch the surface shows, solid by six inches.
		const double A = W.Blocked[K] ? 0.0 : FMath::Clamp((D - 0.008) / 0.02, 0.0, 1.0) * FMath::Clamp(0.45 + D * 3.0, 0.0, 0.92);
		bAny |= A > 0.0;
		double H = W.Ground[K] + Offset[K] + D;
		if (A <= 0.0 && !W.Blocked[K])   // dry: meet the neighbors' water level, hidden under the ground
		{
			double Level = -1e9;
			const int32 I = K % W.Nx;
			if (I > 0 && W.Depth[K - 1] > 0.01f) { Level = FMath::Max(Level, (double)W.Ground[K - 1] + Offset[K - 1] + W.Depth[K - 1]); }
			if (I < W.Nx - 1 && W.Depth[K + 1] > 0.01f) { Level = FMath::Max(Level, (double)W.Ground[K + 1] + Offset[K + 1] + W.Depth[K + 1]); }
			if (K >= W.Nx && W.Depth[K - W.Nx] > 0.01f) { Level = FMath::Max(Level, (double)W.Ground[K - W.Nx] + Offset[K - W.Nx] + W.Depth[K - W.Nx]); }
			if (K + W.Nx < N && W.Depth[K + W.Nx] > 0.01f) { Level = FMath::Max(Level, (double)W.Ground[K + W.Nx] + Offset[K + W.Nx] + W.Depth[K + W.Nx]); }
			H = FMath::Min(H, Level > -1e8 ? Level : H - 0.05);
		}
		V[K] = HabershamCoords::ToUE(P.X, H, P.Y);
		const FLinearColor Shallow = W.Paved[K] ? FLinearColor(0.055f, 0.06f, 0.06f) : FLinearColor(0.11f, 0.085f, 0.055f);
		C[K] = FMath::Lerp(Shallow, FLinearColor(0.06f, 0.06f, 0.045f), (float)FMath::Clamp(D / 0.5, 0.0, 1.0));
		C[K].A = (float)A;
		if (bDepthMap)   // an inch, three, six, a foot, more
		{
			const double In = D * InPerM;
			C[K] = In < 1.0 ? FLinearColor(0.35f, 0.75f, 0.85f) : In < 3.0 ? FLinearColor(0.10f, 0.45f, 0.95f) : In < 6.0 ? FLinearColor(0.95f, 0.80f, 0.10f) : In < 12.0 ? FLinearColor(0.95f, 0.35f, 0.03f) : FLinearColor(0.65f, 0.02f, 0.25f);
			C[K].A = W.Blocked[K] || D < 0.0127 ? 0.0f : 0.8f;
		}
	}
	if (!bAny && !bWaterDrawn) { return; }
	bWaterDrawn = bAny;
	WaterMesh->SetVisibility(bAny);
	if (UMaterialInterface* M = bDepthMap ? DepthMat : WaterMat) { if (WaterMesh->GetMaterial(0) != M) { WaterMesh->SetMaterial(0, M); } }
	if (WaterMesh->GetNumSections() == 0)
	{
		TArray<int32> Tris;
		Tris.Reserve(N * 6);
		for (int32 J = 0; J + 1 < W.Nz; ++J)
		{
			for (int32 I = 0; I + 1 < W.Nx; ++I) { const int32 K = J * W.Nx + I; Tris.Append({ K, K + W.Nx, K + 1, K + 1, K + W.Nx, K + W.Nx + 1 }); }
		}
		Nm.Init(FVector::UpVector, N);
		WaterMesh->CreateMeshSection_LinearColor(0, V, Tris, Nm, TArray<FVector2D>(), C, TArray<FProcMeshTangent>(), false, false);
	}
	else
	{
		WaterMesh->UpdateMeshSection_LinearColor(0, V, Nm, TArray<FVector2D>(), C, TArray<FProcMeshTangent>(), false);
	}
}
