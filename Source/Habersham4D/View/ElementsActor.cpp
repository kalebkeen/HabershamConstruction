#include "View/ElementsActor.h"
#include "Habersham4D.h"
#include "Data/HabershamCoords.h"
#include "View/UnitMeshes.h"
#include "View/GlbMeshes.h"
#include "Sim/FourD.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Misc/PackageName.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/Parse.h"
#include "Misc/CommandLine.h"
#include "ProceduralMeshComponent.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	/** What "Hide walls and finishes" takes away so the ducts, pipes and wiring show. */
	const TSet<FString> WallCategories = {
		TEXT("wall_framing"), TEXT("drywall"), TEXT("wall_insulation"), TEXT("wrb"), TEXT("brick_veneer"), TEXT("siding"), TEXT("windows"), TEXT("door_frames"),
		TEXT("interior_doors"), TEXT("ext_unit_doors"), TEXT("patio_doors"), TEXT("riser_door"), TEXT("garage_doors"), TEXT("cabinets"), TEXT("countertops"), TEXT("backsplash"), TEXT("appliances"),
		TEXT("furniture"), TEXT("carpet"), TEXT("floor_finish"), TEXT("hat_channel"), TEXT("attic_insulation"), TEXT("unit_signage"), TEXT("rails"), TEXT("fascia"), TEXT("soffit"), TEXT("gutters"), TEXT("downspouts"), TEXT("splash_blocks"),
		TEXT("roofing"), TEXT("roof_underlayment"), TEXT("roof_decking"), TEXT("roof_trusses"), TEXT("scaffolding"), TEXT("stucco"), TEXT("exterior_trim"), TEXT("struct_trim"), TEXT("struct_roof"), TEXT("struct_roof_deck") };

	/** The model a whole category is drawn with. */
	const TMap<FString, FString> CategoryAssets = {
		{ TEXT("door_frames"), TEXT("door_frame") }, { TEXT("interior_doors"), TEXT("interior_door") }, { TEXT("ext_unit_doors"), TEXT("entry_door") },
		{ TEXT("patio_doors"), TEXT("patio_door") }, { TEXT("riser_door"), TEXT("riser_door") }, { TEXT("roofing"), TEXT("roof_shingles") },
		{ TEXT("roof_trusses"), TEXT("roof_truss") }, { TEXT("gutters"), TEXT("gutter") }, { TEXT("downspouts"), TEXT("downspout") }, { TEXT("soffit"), TEXT("soffit") },
		{ TEXT("windows"), TEXT("window") }, { TEXT("stairs"), TEXT("stair_tread") }, { TEXT("electrical_gear"), TEXT("meter_bank") },
		{ TEXT("condensers"), TEXT("condenser") }, { TEXT("site_furnishings"), TEXT("picnic_table") }, { TEXT("wall_framing"), TEXT("stud_wall") },
		{ TEXT("scaffolding"), TEXT("scaffold_bay") } };

	const double CabinetModule = 0.6096;
	/** Models repeated along a record: local axis (0 = x, 1 = y, 2 = z in the data frame) and module length in meters. */
	const TMap<FString, TPair<int32, double>> Tiled = {
		{ TEXT("cabinet_base"), { 0, CabinetModule } }, { TEXT("cabinet_upper"), { 0, CabinetModule } }, { TEXT("roof_truss"), { 2, 0.6096 } },
		{ TEXT("window"), { 0, 1.0 } }, { TEXT("rail_panel"), { 0, 0.1016 } }, { TEXT("lap_siding"), { 1, 0.127 } },
		{ TEXT("stud_wall"), { 0, 0.4064 } }, { TEXT("scaffold_bay"), { 0, 2.134 } } };

	/** Models whose cross piece is stored with its sizes swapped. */
	const TSet<FString> SwapAssets = { TEXT("fan_blade"), TEXT("window"), TEXT("rail_panel"), TEXT("lap_siding"), TEXT("mailbox_bank"), TEXT("stud_wall") };
	/** Only these models have lamps or lit displays; gutters and transformers must not shine at night. */
	const TSet<FString> GlowCategories = { TEXT("electrical_devices"), TEXT("appliances"), TEXT("light_poles") };
	const TSet<FString> GlassAssets = { TEXT("window") };
	const TSet<FString> GlassAssetsV2 = { TEXT("window"), TEXT("patio_door") };
	const TSet<FString> MatteAssets = {
		TEXT("tree_canopy"), TEXT("tree_trunk"), TEXT("shrub"), TEXT("lap_siding"), TEXT("roof_shingles"), TEXT("roof_truss"), TEXT("wheel_stop"), TEXT("stair_tread"),
		TEXT("soffit"), TEXT("picnic_table"), TEXT("stud_wall"), TEXT("scaffold_bay"), TEXT("mobile_crane"), TEXT("telehandler"), TEXT("excavator"), TEXT("dumpster"),
		TEXT("carport"), TEXT("queen_bed"), TEXT("sofa"), TEXT("armchair"), TEXT("area_rug"), TEXT("dresser"), TEXT("nightstand"), TEXT("coffee_table"),
		TEXT("tv_console"), TEXT("dining_set"), TEXT("floor_lamp") };

	/** Flat site surfaces drawn draped over the ground, with their top height above it (m). */
	const TMap<FString, double> DrapedCategories = {
		{ TEXT("paving"), 0.0914 }, { TEXT("parking_subgrade"), -0.0152 }, { TEXT("curbs"), 0.2438 },
		{ TEXT("sidewalks"), 0.1067 }, { TEXT("pavement_markings"), 0.1159 } };

	/** How much of a hydrant record is below grade (m): Pipeline/site_mep.py. */
	constexpr double HydrantBuried = 0.95;

	const TCHAR* MaterialDir = TEXT("/Game/Habersham4D/Materials/");

	/** A category or record color (sRGB hex) as a linear color. */
	FLinearColor Html(const FString& Hex, const FLinearColor& Fallback)
	{
		if (Hex.IsEmpty()) { return Fallback; }
		return FFourD::GodotColor(Hex);
	}

	FVector Vec3(const TSharedPtr<FJsonObject>& O, const TCHAR* Key, const FVector& Default = FVector::ZeroVector)
	{
		const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
		if (O->TryGetArrayField(Key, A) && A->Num() >= 3)
		{
			return FVector((*A)[0]->AsNumber(), (*A)[1]->AsNumber(), (*A)[2]->AsNumber());
		}
		return Default;
	}

	FString StrField(const TSharedPtr<FJsonObject>& O, const TCHAR* Key)
	{
		FString S;
		const TSharedPtr<FJsonValue> V = O->TryGetField(Key);
		if (V.IsValid() && !V->IsNull()) { V->TryGetString(S); }
		return S;
	}

	bool BoolField(const TSharedPtr<FJsonObject>& O, const TCHAR* Key)
	{
		bool B = false;
		O->TryGetBoolField(Key, B);
		return B;
	}

	/** A data-frame axis (0 x, 1 y, 2 z) as the Unreal local axis of the unit meshes. */
	int32 UEAxis(int32 DataAxis) { return DataAxis == 0 ? 0 : DataAxis == 1 ? 2 : 1; }
}

AHabershamElements::AHabershamElements()
{
	PrimaryActorTick.bCanEverTick = false;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	DrapeMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Draped"));
	DrapeMesh->SetupAttachment(Root);
	DrapeMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

bool AHabershamElements::LoadFiles(const FString& ElementsPath, const FString& CategoriesPath, FString& OutError)
{
	FString EText, CText;
	if (!FFileHelper::LoadFileToString(EText, *ElementsPath) || !FFileHelper::LoadFileToString(CText, *CategoriesPath))
	{
		OutError = FString::Printf(TEXT("Could not read %s or %s"), *ElementsPath, *CategoriesPath);
		return false;
	}
	TSharedPtr<FJsonObject> E;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(EText), E) || !E.IsValid()
		|| !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(CText), Categories) || !Categories.IsValid())
	{
		OutError = TEXT("Could not read the element registry files (not valid JSON)");
		return false;
	}
	Meta = E->GetObjectField(TEXT("meta"));
	for (const TSharedPtr<FJsonValue>& V : E->GetArrayField(TEXT("elements")))
	{
		Records.Add(V->AsObject());
	}
	UE_LOG(LogHabersham, Log, TEXT("Elements: %d records"), Records.Num());
	return true;
}

void AHabershamElements::LoadSurfaces(const FString& Path)
{
	// Textures per category (Pipeline/make_surfaces.py writes the file); without it everything is a plain color.
	FString Text;
	TSharedPtr<FJsonObject> J;
	if (!FFileHelper::LoadFileToString(Text, *Path) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), J) || !J.IsValid()) { return; }
	const TSharedPtr<FJsonObject> Tex = J->GetObjectField(TEXT("textures"));
	for (const auto& P : J->GetObjectField(TEXT("surfaces"))->Values)
	{
		const TSharedPtr<FJsonObject> S = P.Value->AsObject();
		FSurface F;
		const FString Name = S->GetStringField(TEXT("tex"));
		const FString Asset = TEXT("/Game/Habersham4D/Textures/T_") + Name + TEXT(".T_") + Name;
		F.Texture = LoadObject<UTexture>(this, *Asset);
		if (F.Texture == nullptr) { UE_LOG(LogHabersham, Warning, TEXT("Missing texture %s: run Scripts\\make_materials_v2.bat"), *Asset); continue; }
		const TArray<TSharedPtr<FJsonValue>>& M = Tex->GetArrayField(Name);
		F.Mean = FLinearColor(M[0]->AsNumber(), M[1]->AsNumber(), M[2]->AsNumber());
		for (const TCHAR* K : { TEXT("cm"), TEXT("amount"), TEXT("bump"), TEXT("swap"), TEXT("rand") })
		{
			FString Par(K);
			Par[0] = FChar::ToUpper(Par[0]);
			F.Values.Add(FName(*Par), (float)S->GetNumberField(K));
		}
		F.Rough = (float)S->GetNumberField(TEXT("rough"));
		F.Spec = (float)S->GetNumberField(TEXT("spec"));
		SurfaceRefs.AddUnique(F.Texture);
		Surfaces.Add(P.Key, F);
	}
	UE_LOG(LogHabersham, Log, TEXT("Surfaces: textures on %d categories"), Surfaces.Num());
}

UMaterialInterface* AHabershamElements::MaterialFor(const FString& InKind, const FString& Category)
{
	// Own models, matte models and draped sheets get one material for each textured category.
	const FString Kind = InKind;
	const FString Cat = Category.IsEmpty() ? InKind : Category;
	const FSurface* Surf = Kind == TEXT("glass_model") || Kind == TEXT("windows") || Kind == TEXT("plant") ? nullptr : Surfaces.Find(Cat);
	const FString Name = Surf && Cat != Kind ? Kind + TEXT("|") + Cat : Kind;
	if (const TObjectPtr<UMaterialInstanceDynamic>* Found = Materials.Find(Name))
	{
		return *Found;
	}
	// Kind: a category for primitives ("windows" is glass), or "fixture", "matte", "glass_model", "draped".
	FString Parent = TEXT("M_ElementV2");
	if (Kind == TEXT("windows")) { Parent = TEXT("M_Glass"); }
	else if (Kind == TEXT("fixture") || Kind == TEXT("unlit") || Kind == TEXT("matte")) { Parent = TEXT("M_FixtureV2"); }
	else if (Kind == TEXT("plant")) { Parent = TEXT("M_PlantV2"); }
	else if (Kind == TEXT("glass_model")) { Parent = TEXT("M_FixtureGlass"); }
	else if (Kind == TEXT("draped")) { Parent = TEXT("M_GroundV2"); }
	const FString Path = FString(MaterialDir) + Parent + TEXT(".") + Parent;
	UMaterialInterface* P = LoadObject<UMaterialInterface>(nullptr, *Path);
	if (P == nullptr)
	{
		UE_LOG(LogHabersham, Error, TEXT("Missing material %s: run Scripts\\make_assets.bat"), *Path);
		return nullptr;
	}
	UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(P, this);
	if (Kind == TEXT("windows"))
	{
		M->SetScalarParameterValue(TEXT("Opacity"), 0.55f);
		M->SetScalarParameterValue(TEXT("Roughness"), 0.15f);
	}
	else if (Kind == TEXT("fixture") || Kind == TEXT("unlit"))
	{
		// Godot's fixture shader values; -fixrough= / -fixspec= tune them without a rebuild.
		float Rough = 0.38f, Spec = 0.5f;
		FParse::Value(FCommandLine::Get(), TEXT("fixrough="), Rough);
		FParse::Value(FCommandLine::Get(), TEXT("fixspec="), Spec);
		M->SetScalarParameterValue(TEXT("Roughness"), Rough);
		M->SetScalarParameterValue(TEXT("Specular"), Spec);
		M->SetScalarParameterValue(TEXT("Glow"), 0.0f);
	}
	else if (Kind == TEXT("matte"))
	{
		// Godot's matte copy of the fixture shader (roofing, siding, foliage); -matterough= / -mattespec= tune it.
		// Specular 0, not Godot's 0.2: Unreal's sky reflection on the near-black shingles lit roofs
		// 15-30 % lighter and greyer than Godot, whose compatibility renderer reflects far less sky.
		float Rough = 0.92f, Spec = 0.2f;
		FParse::Value(FCommandLine::Get(), TEXT("matterough="), Rough);
		FParse::Value(FCommandLine::Get(), TEXT("mattespec="), Spec);
		M->SetScalarParameterValue(TEXT("Roughness"), Rough);
		M->SetScalarParameterValue(TEXT("Specular"), Spec);
		M->SetScalarParameterValue(TEXT("Glow"), 0.0f);
	}
	else if (Kind != TEXT("glass_model") && Kind != TEXT("plant") && Kind != TEXT("draped"))
	{
		M->SetScalarParameterValue(TEXT("Roughness"), 0.85f);
		M->SetScalarParameterValue(TEXT("Glow"), 0.0f);
	}
	if (Surf)
	{
		M->SetTextureParameterValue(TEXT("Tex"), Surf->Texture);
		M->SetVectorParameterValue(TEXT("Mean"), Surf->Mean);
		for (const auto& V : Surf->Values) { M->SetScalarParameterValue(V.Key, V.Value); }
		M->SetScalarParameterValue(TEXT("Roughness"), Surf->Rough);
		M->SetScalarParameterValue(TEXT("Specular"), Surf->Spec);
	}
	else if (Kind == TEXT("draped"))
	{
		M->SetScalarParameterValue(TEXT("Amount"), 0.0f);
		M->SetScalarParameterValue(TEXT("Bump"), 0.0f);
	}
	if (Kind == TEXT("draped")) { M->SetScalarParameterValue(TEXT("GrassOn"), 0.0f); }
	Materials.Add(Name, M);
	return M;
}

FString AHabershamElements::AssetKey(const TSharedPtr<FJsonObject>& Rec, const FString& Cat, const FVector& Size) const
{
	const FString F = StrField(Rec, TEXT("fixture"));
	if (!F.IsEmpty()) { return F; }
	if (Cat == TEXT("cabinets")) { return Size.Y < 0.8 ? TEXT("cabinet_upper") : TEXT("cabinet_base"); }
	if (Cat == TEXT("landscape"))
	{
		if (StrField(Rec, TEXT("shape")) == TEXT("cylinder")) { return TEXT("tree_trunk"); }
		return Size.Y >= 1.5 ? TEXT("tree_canopy") : TEXT("shrub");
	}
	if (Cat == TEXT("siding")) { return Size.Y >= 0.5 ? TEXT("lap_siding") : FString(); }
	if (Cat == TEXT("rails"))
	{
		const double Long = FMath::Max(Size.X, Size.Z);
		if (Size.Y > 0.3 && Size.Y < 0.4) { return TEXT("stair_guard"); }
		return (Size.Y < 0.22 && Long > 0.5) ? TEXT("rail_panel") : FString();
	}
	const FString* A = CategoryAssets.Find(Cat);
	return A ? *A : FString();
}

UStaticMesh* AHabershamElements::AssetMesh(const FString& Key)
{
	if (Key.IsEmpty() || FixtureDir.IsEmpty()) { return nullptr; }
	if (UStaticMesh** Found = AssetMeshes.Find(Key)) { return *Found; }
	FString Path = FPaths::Combine(FixtureDir, Key + TEXT(".glb"));
	if (bUseV2)
	{
		// "roof_shingles__brilliant_black" -> "roof_shingles_v2__brilliant_black"
		FString Base = Key, Rest;
		Key.Split(TEXT("__"), &Base, &Rest);
		const FString V2 = FPaths::Combine(FixtureDir, Base + TEXT("_v2") + (Rest.IsEmpty() ? FString() : TEXT("__") + Rest) + TEXT(".glb"));
		// A newer model of it made from the real product, kept on this computer only: "blinds_rm_v2__<size>.glb"
		const FString Newer = FPaths::Combine(FixtureDir, Base + TEXT("_rm_v2") + (Rest.IsEmpty() ? FString() : TEXT("__") + Rest) + TEXT(".glb"));
		const bool bNewer = bRemakes && FPaths::FileExists(Newer);
		if (bNewer || FPaths::FileExists(V2))
		{
			Path = bNewer ? Newer : V2;
			V2Keys.Add(Key);
		}
	}
	UStaticMesh* SM = FPaths::FileExists(Path) ? HabershamGlb::Load(Path, this) : nullptr;
	if (SM)
	{
		AssetRefs.Add(SM);
		AssetFiles.Add(Key, Path);
		++ModelsLoaded;
		if (V2Keys.Contains(Key)) { ++ModelsV2; }
	}
	else
	{
		V2Keys.Remove(Key);
	}
	AssetMeshes.Add(Key, SM);
	return SM;
}

void AHabershamElements::Build()
{
	LoadSurfaces(FPaths::Combine(FPaths::GetPath(FixtureDir), TEXT("surfaces.json")));
	LoadRemakes();
	AddSpares();
	const int32 N = Records.Num();
	BaseColors.SetNum(N);
	Skin.SetNumZeroed(N);
	Quiet.SetNumZeroed(N);
	Ceiling.SetNumZeroed(N);
	Wall.SetNumZeroed(N);
	Cover.SetNumZeroed(N);
	Temporary.SetNumZeroed(N);
	Existing.SetNumZeroed(N);
	HiddenFlag.SetNumZeroed(N);
	LevelId.SetNum(N);
	BuildingId.SetNum(N);
	Links.SetNum(N);
	Boxes.SetNum(N);
	Xforms.SetNum(N);
	BatchOf.Init(-1, N);
	SlotOf.SetNum(N);
	SlotCount.Init(1, N);
	VisibleNow.SetNumZeroed(N);
	ColorNow.Init(FLinearColor(0, 0, 0, 0), N);
	DrapeSectionOf.Init(-1, N);
	Sizes.SetNum(N);
	RotY.SetNum(N);
	Centers.SetNum(N);

	// The hydrants' asset pack is not in the GitHub repository (ASSET_SOURCES.md); without it they keep the model in JobData.
	UStaticMesh* HydrantMesh = nullptr;
	if (bUseV2 && FPackageName::DoesPackageExist(TEXT("/Game/Firehydrant/Props/SM_FireHydrant")))
	{
		HydrantMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Firehydrant/Props/SM_FireHydrant.SM_FireHydrant"));
	}

	struct FGroup { TArray<int32> Slots; FString Mesh; FString Category; };
	TMap<FString, FGroup> Groups;
	TArray<FString> GroupOrder;
	for (int32 I = 0; I < N; ++I)
	{
		const TSharedPtr<FJsonObject>& Rec = Records[I];
		const FString Cat = StrField(Rec, TEXT("category"));
		const TSharedPtr<FJsonObject>* CatObj = nullptr;
		Categories->TryGetObjectField(Cat, CatObj);
		FString Shape = StrField(Rec, TEXT("shape"));
		if (Shape.IsEmpty()) { Shape = TEXT("box"); }
		FVector Size = Vec3(Rec, TEXT("size"), FVector::OneVector);
		const FVector Center = Vec3(Rec, TEXT("center"));
		double Rot = 0.0;
		Rec->TryGetNumberField(TEXT("rot_y"), Rot);

		// Site surfaces with their own model are already shaped to the finished ground.
		const double* DrapeTop = StrField(Rec, TEXT("fixture")).IsEmpty() ? DrapedCategories.Find(Cat) : nullptr;
		FString AKey = DrapeTop ? FString() : AssetKey(Rec, Cat, Size);
		const int32* KitIndex = RemakeOf.Find(I);
		const FRemakeKit* Kit = KitIndex ? &RemakeKits[*KitIndex] : nullptr;
		if (Kit && !Kit->Base.IsEmpty()) { AKey = Kit->Base == TEXT("none") ? FString() : Kit->Base; }
		UStaticMesh* Asset = AssetMesh(AKey);
		FString BaseKey = AKey;
		AKey.Split(TEXT("__"), &BaseKey, nullptr);
		if (BaseKey.IsEmpty()) { BaseKey = AKey; }
		if (Asset)
		{
			Shape = TEXT("asset:") + AKey;
			if (Size.Z > Size.X && SwapAssets.Contains(BaseKey))
			{
				Size = FVector(Size.Z, Size.Y, Size.X);   // the cross piece is stored with its sizes swapped
				Rot += 90.0;
			}
			if (Cat == TEXT("landscape"))
			{
				Rot += (double)((I * 137) % 360);   // vary each tree's facing
			}
		}

		const FString CatColor = CatObj ? StrField(*CatObj, TEXT("color")) : FString();
		const FLinearColor Fallback = Asset || Kit ? FLinearColor::White : Html(CatColor, FFourD::GodotColor(TEXT("cccccc")));
		BaseColors[I] = Html(StrField(Rec, TEXT("color")), Fallback);
		Skin[I] = (CatObj && BoolField(*CatObj, TEXT("skin"))) ? 1 : 0;
		Quiet[I] = (CatObj && BoolField(*CatObj, TEXT("quiet"))) ? 1 : 0;
		Wall[I] = WallCategories.Contains(Cat) ? 1 : 0;
		static const TSet<FString> CoverCategories = { TEXT("site_grade"), TEXT("parking_subgrade"), TEXT("paving"), TEXT("pavement_markings"), TEXT("curbs"), TEXT("sidewalks"),
			TEXT("building_pad"), TEXT("sub_base"), TEXT("vapor_barrier"), TEXT("slab"), TEXT("patio_slab"), TEXT("gravel_parking"), TEXT("yard_gravel"), TEXT("existing_paving"),
			TEXT("existing_lawn"), TEXT("mulch"), TEXT("wheel_stops"), TEXT("struct_slab") };
		Cover[I] = CoverCategories.Contains(Cat) ? 1 : 0;
		Temporary[I] = BoolField(Rec, TEXT("temporary")) ? 1 : 0;
		Existing[I] = BoolField(Rec, TEXT("existing")) ? 1 : 0;
		HiddenFlag[I] = BoolField(Rec, TEXT("hidden")) ? 1 : 0;
		const TArray<TSharedPtr<FJsonValue>>* TagArr = nullptr;
		if (Rec->TryGetArrayField(TEXT("tags"), TagArr))
		{
			for (const TSharedPtr<FJsonValue>& T : *TagArr)
			{
				if (T->AsString() == TEXT("ceiling")) { Ceiling[I] = 1; }
			}
		}
		const FString Level = StrField(Rec, TEXT("level"));
		const FString Building = StrField(Rec, TEXT("building"));
		LevelId[I] = LevelNames.AddUnique(Level);
		BuildingId[I] = BuildingNames.AddUnique(Building);

		const TArray<TSharedPtr<FJsonValue>>* LinkList = nullptr;
		if (Rec->TryGetArrayField(TEXT("links"), LinkList))
		{
			for (const TSharedPtr<FJsonValue>& LV : *LinkList)
			{
				const TSharedPtr<FJsonObject> L = LV->AsObject();
				FElementLink Link;
				Link.Uid = (int32)L->GetNumberField(TEXT("uid"));
				const FString LinkRole = StrField(L, TEXT("role"));
				Link.bBuild = LinkRole == TEXT("build");
				L->TryGetNumberField(TEXT("seq"), Link.Seq);
				const FString C = StrField(L, TEXT("color"));
				Link.bHasColor = !C.IsEmpty();
				if (Link.bHasColor) { Link.Color = Html(C, FLinearColor::White); }
				if (Link.bBuild || LinkRole == TEXT("finish"))
				{
					Links[I].Add(Link);
				}
			}
		}

		Sizes[I] = Size;
		RotY[I] = Rot;
		Centers[I] = Center;
		// Data frame: unit shape scaled by size, turned rot_y about +y, moved to center.
		// Ground sheets are drawn in a cube: "solid" has the extents they really fill.
		const bool bSheet = Rec->HasField(TEXT("solid"));
		if (bSheet)
		{
			TArray<uint8> Glb;
			const FString Path = FPaths::Combine(FixtureDir, StrField(Rec, TEXT("fixture")) + TEXT(".glb"));
			if (FFileHelper::LoadFileToArray(Glb, *Path) && Glb.Num() > 28)
			{
				const uint32 JsonLen = *reinterpret_cast<const uint32*>(Glb.GetData() + 12);
				const int32 Start = 28 + JsonLen, Count = (Glb.Num() - Start) / 40;   // positions first: 12 of 40 bytes a vertex
				TArray<FVector3f>& V = Sheets.Add(I);
				V.SetNumUninitialized(Count);
				FMemory::Memcpy(V.GetData(), Glb.GetData() + Start, Count * 12);
			}
		}
		const FTransform GX(FQuat(FVector(0.0, 1.0, 0.0), FMath::DegreesToRadians(Rot)), Center, bSheet ? Vec3(Rec, TEXT("solid")) : Size);
		FBox B(ForceInit);
		for (int32 c = 0; c < 8; ++c)
		{
			const FVector Corner((c & 1) ? 0.5 : -0.5, (c & 2) ? 0.5 : -0.5, (c & 4) ? 0.5 : -0.5);
			B += GX.TransformPosition(Corner);
		}
		Boxes[I] = B;
		Xforms[I] = FTransform(FRotator(0.0, HabershamCoords::YawToUE(Rot), 0.0), HabershamCoords::ToUE(Center), HabershamCoords::SizeToScale(Size));

		if (Kit && Kit->Lift > 0.0)      // the load stands on a new pallet of that height
		{
			Xforms[I].SetLocation(HabershamCoords::ToUE(Center + FVector(0.0, Kit->Lift * 0.5, 0.0)));
			Xforms[I].SetScale3D(HabershamCoords::SizeToScale(FVector(Size.X, Size.Y - Kit->Lift, Size.Z)));
		}
		if (Kit && Kit->Base == TEXT("none")) { continue; }

		if (DrapeTop)
		{
			int32 Sec = DrapeCategories.IndexOfByKey(Cat);
			if (Sec == INDEX_NONE)
			{
				Sec = DrapeCategories.Add(Cat);
				DrapeTopOffset.Add(*DrapeTop);
				DrapeMembers.AddDefaulted();
				DrapeDirty.Add(1);
			}
			DrapeSectionOf[I] = Sec;
			DrapeMembers[Sec].Add(I);
			continue;
		}

		if (HydrantMesh && Cat == TEXT("hydrants") && Size.Y > HydrantBuried + 0.3)   // not the fire department connections
		{
			// Real size: the model's origin is its ground line, set at grade, and it stands as tall as the drawn one.
			const FBox MB = HydrantMesh->GetBoundingBox();
			const double Scale = (Size.Y - HydrantBuried) * HabershamCoords::CmPerM / MB.Max.Z;
			UStaticMeshComponent* M = NewObject<UStaticMeshComponent>(this, *FString::Printf(TEXT("Hydrant_%d"), I));
			M->SetupAttachment(Root);
			M->SetMobility(EComponentMobility::Movable);
			M->SetStaticMesh(HydrantMesh);
			M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			M->SetVisibility(false);
			M->RegisterComponent();
			M->SetWorldTransform(FTransform(FRotator(0.0, HabershamCoords::YawToUE(Rot), 0.0),
				HabershamCoords::ToUE(Center + FVector(0.0, HydrantBuried - Size.Y * 0.5, 0.0)), FVector(Scale)));
			Models.Add(I, M);
			continue;
		}

		int32 Tiles = 1;
		if (Asset)
		{
			if (const TPair<int32, double>* T = Tiled.Find(BaseKey))
			{
				const int32 Axis = T->Key;
				Tiles = FMath::Max(1, FMath::RoundToInt(Size[Axis] / T->Value));
				if (Tiles > 1)
				{
					const int32 UA = UEAxis(Axis);
					FVector Sc = FVector::OneVector;
					Sc[UA] = 1.0 / Tiles;
					TArray<FTransform>& Parts = TileXforms.Add(I);
					for (int32 K = 0; K < Tiles; ++K)
					{
						FVector Off = FVector::ZeroVector;
						Off[UA] = (-0.5 + (K + 0.5) / Tiles) * 100.0;
						Parts.Add(FTransform(FQuat::Identity, Off, Sc) * Xforms[I]);
					}
				}
			}
		}
		// Parts made from the architect's model repeat from building to building: one batch for each shape.
		const FString Key = I >= PatchFrom ? TEXT("patches|") + Cat : BaseKey.StartsWith(TEXT("h")) && BaseKey.Mid(2, 1) == TEXT("-") ? Cat + TEXT("|") + Shape
			: FString::Printf(TEXT("%s|%s|%s|%s"), *Building, *Level, *Cat, *Shape);
		FGroup* G = Groups.Find(Key);
		if (G == nullptr)
		{
			G = &Groups.Add(Key);
			G->Mesh = Shape;
			G->Category = Cat;
			GroupOrder.Add(Key);
		}
		SlotOf[I] = G->Slots.Num();
		SlotCount[I] = Tiles;
		for (int32 K = 0; K < Tiles; ++K) { G->Slots.Add(I); }
	}

	BatchDirty.Init(0, GroupOrder.Num());
	for (const FString& Key : GroupOrder)
	{
		const FGroup& G = Groups[Key];
		const FString CompName = FString::Printf(TEXT("B%04d_%s"), Batches.Num(), *Key.Replace(TEXT("|"), TEXT("_")).Replace(TEXT("."), TEXT("_")).Replace(TEXT(" "), TEXT("_")).Replace(TEXT(":"), TEXT("_")));
		// Plants draw as foliage: the hierarchical component picks the near or far model (GlbMeshes, LOD 1) for each
		// small cluster of plants, and groundcover and shrubs stop drawing far away (heights in meters).
		const bool bPlant = G.Mesh.StartsWith(TEXT("asset:plant_"));
		UInstancedStaticMeshComponent* ISM = bPlant ? NewObject<UHierarchicalInstancedStaticMeshComponent>(this, *CompName)
			: NewObject<UInstancedStaticMeshComponent>(this, *CompName);
		if (bPlant && G.Slots.Num() > 0)
		{
			const double H = Sizes[G.Slots[0]].Y;
			if (H < 0.3) { ISM->SetCullDistances(12000, 15000); }        // groundcover: gone past about 150 m
			else if (H < 1.5) { ISM->SetCullDistances(25000, 30000); }   // shrubs: past about 300 m
		}
		ISM->SetupAttachment(Root);
		ISM->SetMobility(EComponentMobility::Movable);
		ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		UMaterialInterface* Mat = nullptr;
		if (G.Mesh.StartsWith(TEXT("asset:")))
		{
			const FString AKey = G.Mesh.RightChop(6);
			FString Base = AKey;
			AKey.Split(TEXT("__"), &Base, nullptr);
			if (Base.IsEmpty()) { Base = AKey; }
			ISM->SetStaticMesh(AssetMeshes.FindRef(AKey));
			const bool bGlass = Base.StartsWith(TEXT("hg-")) || (V2Keys.Contains(AKey) ? GlassAssetsV2.Contains(Base) : GlassAssets.Contains(Base));
			Mat = MaterialFor(bGlass ? TEXT("glass_model") : Base.StartsWith(TEXT("plant_")) ? TEXT("plant") : (MatteAssets.Contains(Base) || Base.StartsWith(TEXT("hm-"))) ? TEXT("matte") : GlowCategories.Contains(G.Category) ? TEXT("fixture") : TEXT("unlit"), G.Category);
		}
		else
		{
			ISM->SetStaticMesh(HabershamUnitMeshes::Get(G.Mesh, this));
			Mat = MaterialFor(G.Category);
		}
		if (Mat) { ISM->SetMaterial(0, Mat); }
		ISM->SetNumCustomDataFloats(4);
		ISM->RegisterComponent();
		TArray<FTransform> Hidden;
		Hidden.Reserve(G.Slots.Num());
		for (const int32 I : G.Slots)
		{
			Hidden.Add(FTransform(FQuat::Identity, Xforms[I].GetLocation(), FVector::ZeroVector));
		}
		ISM->AddInstances(Hidden, false, true);
		for (int32 S = 0; S < G.Slots.Num(); ++S)
		{
			const FLinearColor& C = BaseColors[G.Slots[S]];
			ISM->SetCustomData(S, TArray<float>{ C.R, C.G, C.B, YawOf(G.Slots[S]) }, false);
		}
		ISM->MarkRenderStateDirty();
		const int32 BI = Batches.Add(ISM);
		for (const int32 I : G.Slots) { BatchOf[I] = BI; }
	}
	BuildRemakes();
	TMap<FString, int32> Named;
	for (int32 I = 0; I < N; ++I) { if (StrField(Records[I], TEXT("category")) == TEXT("patio_doors")) { Named.Add(StrField(Records[I], TEXT("id")), I); } }
	for (const auto& P : Named)
	{
		if (const int32* Door = Named.Find(StrField(Records[P.Value], TEXT("leaf_of")))) { LeafOf.Add(*Door, P.Value); DoorOf.Add(P.Value, *Door); }
	}
	for (int32 Sec = 0; Sec < DrapeCategories.Num(); ++Sec)
	{
		if (UMaterialInterface* DM = MaterialFor(TEXT("draped"), DrapeCategories[Sec])) { DrapeMesh->SetMaterial(Sec, DM); }
	}
	for (int32 I = 0; I < N; ++I)
	{
		if (StrField(Records[I], TEXT("category")) == TEXT("unit_signage") && Records[I]->HasField(TEXT("label")))
		{
			MakeSign(I);
		}
	}
	int32 NumDraped = 0;
	for (const TArray<int32>& M : DrapeMembers) { NumDraped += M.Num(); }
	UE_LOG(LogHabersham, Log, TEXT("Elements: %d records in %d batches, %d draped; %d fixture models (%d v2) from %s; %d hydrants from the asset pack"),
		N, Batches.Num(), NumDraped, ModelsLoaded, ModelsV2, *FixtureDir, Models.Num());
}

void AHabershamElements::SetLost(int32 I, bool bPatches)
{
	if (Lost.Num() == 0) { Lost.SetNumZeroed(Records.Num()); }
	if (Lost[I]) { return; }
	Lost[I] = 1;
	++NumLost;
	SetState(I, false, ColorNow[I]);
	if (const int32* Leaf = LeafOf.Find(I)) { SetLost(*Leaf); }
	if (const TArray<int32>* Mine = bPatches ? PatchesOf.Find(I) : nullptr) { for (const int32 P : *Mine) { SetLost(P); } }
}

void AHabershamElements::SetTint(int32 I, const FLinearColor& C)
{
	Tints.Add(I, C);
	if (VisibleNow[I]) { SetState(I, true, C); }
	if (const int32* Leaf = LeafOf.Find(I)) { SetTint(*Leaf, C); }
	if (const TArray<int32>* Mine = PatchesOf.Find(I)) { for (const int32 P : *Mine) { SetTint(P, C); } }
}

void AHabershamElements::ClearDamage()
{
	Lost.Reset();
	Tints.Reset();
	NumLost = 0;
	for (const int32 I : BreakLost) { SetLost(I, false); }      // broken by hand, not by the weather
}

void AHabershamElements::SetWet(float K)
{
	if (FMath::Abs(K - WetNow) < 0.02f) { return; }
	WetNow = K;
	static const TSet<FString> Outside = { TEXT("matte"), TEXT("roofing"), TEXT("siding"), TEXT("stucco"), TEXT("roof_decking"), TEXT("roof_underlayment"), TEXT("brick_veneer"), TEXT("wrb") };
	for (const auto& P : Materials)
	{
		FString Kind = P.Key, Cat;
		P.Key.Split(TEXT("|"), &Kind, &Cat);
		UMaterialInstanceDynamic* M = P.Value;
		if (Kind == TEXT("draped")) { M->SetScalarParameterValue(TEXT("Wet"), K); }
		if (!Outside.Contains(Kind)) { continue; }
		const FSurface* Surf = Surfaces.Find(Cat.IsEmpty() ? Kind : Cat);
		M->SetScalarParameterValue(TEXT("Roughness"), FMath::Lerp(Surf ? Surf->Rough : Kind == TEXT("matte") ? 0.92f : 0.85f, 0.35f, K));
		if (Kind == TEXT("matte")) { M->SetScalarParameterValue(TEXT("Specular"), FMath::Lerp(Surf ? Surf->Spec : 0.2f, 0.45f, K)); }
	}
}

void AHabershamElements::SetState(int32 I, bool bShow, const FLinearColor& InColor)
{
	if (Masked.Num() > 0)      // drawn as the pieces like it (ElementsPatches.cpp)
	{
		if (TPair<bool, FLinearColor>* M = Masked.Find(I)) { *M = TPair<bool, FLinearColor>(bShow, InColor); return; }
	}
	FLinearColor C = InColor;
	if (bShow && Tints.Num() > 0) { if (const FLinearColor* Tint = Tints.Find(I)) { C = *Tint; } }
	if (bShow && IsLost(I)) { bShow = false; }
	if (bShow && HiddenFlag[I])
	{
		bShow = false;   // a cabinet or countertop an appliance stands in place of
	}
	const bool bWas = VisibleNow[I] != 0;
	if (bShow == bWas && (!bShow || C == ColorNow[I]))
	{
		return;
	}
	if (DrapeSectionOf[I] >= 0)
	{
		VisibleNow[I] = bShow ? 1 : 0;
		if (bShow) { ColorNow[I] = C; }
		DrapeDirty[DrapeSectionOf[I]] = 1;
		return;
	}
	if (const TObjectPtr<UStaticMeshComponent>* M = Models.Find(I))   // keeps its own materials: no schedule or picked colors
	{
		VisibleNow[I] = bShow ? 1 : 0;
		if (bShow) { ColorNow[I] = C; }
		(*M)->SetVisibility(bShow);
		return;
	}
	if (NewRuns.Contains(I))      // rerouted: drawn from its pieces
	{
		VisibleNow[I] = bShow ? 1 : 0;
		if (bShow) { ColorNow[I] = C; }
		DrawRun(I);
		return;
	}
	ShowRemake(I, bShow, bShow ? C : ColorNow[I]);
	if (BatchOf[I] < 0)
	{
		VisibleNow[I] = bShow ? 1 : 0;
		if (bShow) { ColorNow[I] = C; }
		return;
	}
	UInstancedStaticMeshComponent* ISM = Batches[BatchOf[I]];
	const TArray<FTransform>* Tiles = TileXforms.Find(I);
	if (bShow != bWas)
	{
		VisibleNow[I] = bShow ? 1 : 0;
		for (int32 K = 0; K < SlotCount[I]; ++K)
		{
			const FTransform X = bShow ? (Tiles ? (*Tiles)[K] : Xforms[I]) : FTransform(FQuat::Identity, Xforms[I].GetLocation(), FVector::ZeroVector);
			ISM->UpdateInstanceTransform(SlotOf[I] + K, X, true, false, true);
		}
		if (TObjectPtr<UTextRenderComponent>* Sign = Signs.Find(I))
		{
			(*Sign)->SetVisibility(bShow);
		}
	}
	if (bShow && C != ColorNow[I])
	{
		ColorNow[I] = C;
		for (int32 K = 0; K < SlotCount[I]; ++K)
		{
			ISM->SetCustomData(SlotOf[I] + K, TArray<float>{ C.R, C.G, C.B, YawOf(I) }, false);
		}
	}
	BatchDirty[BatchOf[I]] = 1;
}

void AHabershamElements::SetPose(int32 I, const FVector& Center, double RotDeg, double TiltDeg)
{
	if (DrapeSectionOf[I] >= 0 || TileXforms.Contains(I) || Models.Contains(I)) { return; }
	const FQuat Q = FQuat(FVector(0.0, 1.0, 0.0), FMath::DegreesToRadians(RotDeg)) * FQuat(FVector(1.0, 0.0, 0.0), FMath::DegreesToRadians(TiltDeg));
	const FTransform GX(Q, Center, Sizes[I]);
	FBox B(ForceInit);
	for (int32 c = 0; c < 8; ++c)
	{
		B += GX.TransformPosition(FVector((c & 1) ? 0.5 : -0.5, (c & 2) ? 0.5 : -0.5, (c & 4) ? 0.5 : -0.5));
	}
	Boxes[I] = B;
	Centers[I] = Center;
	RotY[I] = RotDeg;
	// The data frame's x, z, y are Unreal's X, Y, Z (a mirror image, so turns change sign).
	const FQuat U = FQuat(FVector::UpVector, -FMath::DegreesToRadians(RotDeg)) * FQuat(FVector::ForwardVector, -FMath::DegreesToRadians(TiltDeg));
	Xforms[I] = FTransform(U, HabershamCoords::ToUE(Center), HabershamCoords::SizeToScale(Sizes[I]));
	if (VisibleNow[I])
	{
		ShowRemake(I, true, ColorNow[I]);
		if (BatchOf[I] < 0) { return; }
		Batches[BatchOf[I]]->UpdateInstanceTransform(SlotOf[I], Xforms[I], true, false, true);
		BatchDirty[BatchOf[I]] = 1;
	}
}

void AHabershamElements::Flush()
{
	FlushRuns();
	for (int32 P = 0; P < RemakePools.Num(); ++P)
	{
		if (RemakeDirty[P]) { RemakeDirty[P] = 0; RemakePools[P]->MarkRenderStateDirty(); }
	}
	for (int32 B = 0; B < Batches.Num(); ++B)
	{
		if (BatchDirty[B])
		{
			BatchDirty[B] = 0;
			if (UHierarchicalInstancedStaticMeshComponent* Plants = Cast<UHierarchicalInstancedStaticMeshComponent>(Batches[B]))
			{
				// Instances start at zero size and are scaled up in place when they are planted. The cluster tree keeps the
				// sizes it was built with and culls every plant it saw at zero, so it is built again.
				Plants->BuildTreeIfOutdated(false, true);
			}
			Batches[B]->MarkRenderStateDirty();
		}
	}
	for (int32 Sec = 0; Sec < DrapeCategories.Num(); ++Sec)
	{
		if (DrapeDirty[Sec])
		{
			DrapeDirty[Sec] = 0;
			RebuildDrape(Sec);
		}
	}
}

void AHabershamElements::RebuildDrape(int32 Sec)
{
	// Each visible tile is a box whose top corners sit top_off above the finished grade and whose
	// bottom is its thickness below that, as Godot's drape shader does per vertex. Long tiles are cut
	// to the pitch of the ground grid (2.5 ft), so the ground between their corners can't show through.
	TArray<FVector> Verts;
	TArray<int32> Tris;
	TArray<FVector> Normals;
	TArray<FVector2D> UV;
	TArray<FLinearColor> Colors;
	TArray<FProcMeshTangent> Tangents;
	const double TopOff = DrapeTopOffset[Sec];
	static const int32 Faces[6][4] = { { 4, 5, 7, 6 }, { 0, 1, 3, 2 }, { 0, 1, 5, 4 }, { 2, 3, 7, 6 }, { 0, 2, 6, 4 }, { 1, 3, 7, 5 } };
	for (const int32 I : DrapeMembers[Sec])
	{
		if (!VisibleNow[I]) { continue; }
		const FQuat Q(FVector(0.0, 1.0, 0.0), FMath::DegreesToRadians(RotY[I]));   // the data frame is y up
		const double Thick = Sizes[I].Y;
		const int32 Cx = FMath::Clamp(FMath::CeilToInt(Sizes[I].X / 0.77), 1, 80), Cz = FMath::Clamp(FMath::CeilToInt(Sizes[I].Z / 0.77), 1, 80);
		const FLinearColor Col = ColorNow[I];
		for (int32 Piece = 0; Piece < Cx * Cz; ++Piece)
		{
			const int32 Px = Piece % Cx, Pz = Piece / Cx;
			FVector Corner[8];   // bit 0: +x, bit 1: +z, bit 2: top
			for (int32 C = 0; C < 4; ++C)
			{
				const FVector Local(((Px + (C & 1)) / (double)Cx - 0.5) * Sizes[I].X, 0.0, ((Pz + ((C >> 1) & 1)) / (double)Cz - 0.5) * Sizes[I].Z);
				const FVector P = Centers[I] + Q.RotateVector(Local);
				const double Top = (DrapeHeight ? DrapeHeight(P.X, P.Z) : Centers[I].Y + Thick * 0.5) + TopOff;
				Corner[C] = HabershamCoords::ToUE(P.X, Top - Thick, P.Z);
				Corner[C + 4] = HabershamCoords::ToUE(P.X, Top, P.Z);
			}
			FVector Mid = FVector::ZeroVector;
			for (const FVector& P : Corner) { Mid += P; }
			Mid /= 8.0;
			const bool Outer[6] = { true, Cx * Cz == 1, Pz == 0, Pz == Cz - 1, Px == 0, Px == Cx - 1 };   // sides between pieces are never seen
			for (int32 Fi = 0; Fi < 6; ++Fi)
			{
				if (!Outer[Fi]) { continue; }
				const int32* F = Faces[Fi];
				const FVector A = Corner[F[0]], B = Corner[F[1]], C = Corner[F[2]], D = Corner[F[3]];
				FVector N = FVector::CrossProduct(B - A, D - A).GetSafeNormal();
				if (FVector::DotProduct(N, (A + B + C + D) * 0.25 - Mid) < 0.0) { N = -N; }
				const int32 Base = Verts.Num();
				for (const FVector& P : { A, B, C, D })
				{
					Verts.Add(P);
					Normals.Add(N);
					UV.Add(FVector2D::ZeroVector);
					Colors.Add(Col);
				}
				// Unreal's front face: the standard cross product points inward.
				const bool bFlip = FVector::DotProduct(FVector::CrossProduct(B - A, C - A), N) > 0.0;
				if (bFlip) { Tris.Append({ Base, Base + 2, Base + 1, Base, Base + 3, Base + 2 }); }
				else { Tris.Append({ Base, Base + 1, Base + 2, Base, Base + 2, Base + 3 }); }
			}
		}
	}
	if (Verts.Num() == 0)
	{
		DrapeMesh->ClearMeshSection(Sec);
		return;
	}
	DrapeMesh->CreateMeshSection_LinearColor(Sec, Verts, Tris, Normals, UV, Colors, Tangents, false, false);
}

FString AHabershamElements::CategoryLabel(int32 I) const
{
	const FString Cat = StrField(Records[I], TEXT("category"));
	const TSharedPtr<FJsonObject>* CatObj = nullptr;
	if (Categories->TryGetObjectField(Cat, CatObj))
	{
		const FString L = StrField(*CatObj, TEXT("label"));
		if (!L.IsEmpty()) { return L; }
	}
	return Cat;
}

FBox AHabershamElements::Bounds(const FString& Building) const
{
	FBox Box(ForceInit);
	for (int32 I = 0; I < Num(); ++I)
	{
		const FString& B = BuildingNames[BuildingId[I]];
		if (!Building.IsEmpty() && B != Building) { continue; }
		if (Building.IsEmpty() && B == TEXT("SITE")) { continue; }
		Box += Boxes[I];
	}
	return Box;
}

double AHabershamElements::PavedTop(double X, double Z, double GroundY) const
{
	double Top = GroundY;
	const FVector From(X, GroundY + 0.4, Z), End(X, GroundY, Z);
	for (const auto& S : Sheets)
	{
		const int32 I = S.Key;
		const FBox& B = Boxes[I];
		if (!VisibleNow[I] || X < B.Min.X || X > B.Max.X || Z < B.Min.Z || Z > B.Max.Z || B.Max.Y <= Top || B.Min.Y > From.Y) { continue; }
		const FTransform F(FQuat(FVector(0.0, 1.0, 0.0), FMath::DegreesToRadians(RotY[I])), Centers[I], Sizes[I]);
		for (int32 K = 0; K + 2 < S.Value.Num(); K += 3)
		{
			FVector P, Nm;
			if (FMath::SegmentTriangleIntersection(From, End, F.TransformPosition(FVector(S.Value[K])), F.TransformPosition(FVector(S.Value[K + 1])), F.TransformPosition(FVector(S.Value[K + 2])), P, Nm))
			{
				Top = FMath::Max(Top, P.Y);
			}
		}
	}
	return Top;
}

int32 AHabershamElements::FloorUnder(const FVector& Feet, const TArray<int32>& Floors) const
{
	// Paving and slabs without walking collision lie up to 0.3 m over the feet; on stairs the feet ride above the tread.
	const FVector From(Feet.X, Feet.Y + 0.3, Feet.Z), End(Feet.X, Feet.Y - 0.25, Feet.Z);
	int32 Best = -1;
	double Top = End.Y;
	for (int32 K = 0; K < Floors.Num() + PatchesNow.Num(); ++K)
	{
		const int32 I = K < Floors.Num() ? Floors[K] : PatchesNow[K - Floors.Num()];
		if (K >= Floors.Num() && !StrField(Records[I], TEXT("category")).StartsWith(TEXT("floor")) && StrField(Records[I], TEXT("category")) != TEXT("carpet")) { continue; }
		const FBox& B = Boxes[I];
		if (!VisibleNow[I] || Feet.X < B.Min.X || Feet.X > B.Max.X || Feet.Z < B.Min.Z || Feet.Z > B.Max.Z || B.Max.Y <= Top || B.Min.Y > From.Y) { continue; }
		const FQuat Turn(FVector(0.0, 1.0, 0.0), FMath::DegreesToRadians(RotY[I]));
		if (const TArray<FVector3f>* V = Sheets.Find(I))
		{
			const FTransform F(Turn, Centers[I], Sizes[I]);
			for (int32 V0 = 0; V0 + 2 < V->Num(); V0 += 3)
			{
				FVector P, Nm;
				if (FMath::SegmentTriangleIntersection(From, End, F.TransformPosition(FVector((*V)[V0])), F.TransformPosition(FVector((*V)[V0 + 1])), F.TransformPosition(FVector((*V)[V0 + 2])), P, Nm) && P.Y > Top)
				{
					Top = P.Y;
					Best = I;
				}
			}
			continue;
		}
		const FVector L = Turn.UnrotateVector(Feet - Centers[I]);
		if (B.Max.Y <= From.Y && FMath::Abs(L.X) <= Sizes[I].X * 0.5 && FMath::Abs(L.Z) <= Sizes[I].Z * 0.5)
		{
			Top = B.Max.Y;
			Best = I;
		}
	}
	return LikeOf(Best);
}

double AHabershamElements::TopSpot(int32 I, FVector& Out) const
{
	const TArray<FVector3f>* V = Sheets.Find(I);
	if (V == nullptr)
	{
		Out = FVector(Centers[I].X, Boxes[I].Max.Y, Centers[I].Z);
		return Sizes[I].X * Sizes[I].Z;
	}
	const FTransform F(FQuat(FVector(0.0, 1.0, 0.0), FMath::DegreesToRadians(RotY[I])), Centers[I], Sizes[I]);
	double Best = 0.0;
	for (int32 K = 0; K + 2 < V->Num(); K += 3)
	{
		const FVector A = F.TransformPosition(FVector((*V)[K])), B = F.TransformPosition(FVector((*V)[K + 1])), C = F.TransformPosition(FVector((*V)[K + 2]));
		const FVector N = FVector::CrossProduct(B - A, C - A) * 0.5;   // level pieces have it along y
		if (FMath::Abs(N.Y) > Best && FMath::Abs(N.Y) > 0.9 * N.Size())
		{
			Best = FMath::Abs(N.Y);
			Out = (A + B + C) / 3.0;
		}
	}
	return Best;
}

int32 AHabershamElements::Pick(const FVector& From, const FVector& Dir, double MaxDist) const
{
	int32 Best = -1;
	double BestD = MaxDist;
	const FVector End = From + Dir.GetSafeNormal() * MaxDist;
	for (int32 I = 0; I < Records.Num(); ++I)
	{
		if (!VisibleNow[I]) { continue; }
		FVector Hit, Normal;
		float Time = 0.f;
		if (FMath::LineExtentBoxIntersection(Boxes[I], From, End, FVector::ZeroVector, Hit, Normal, Time))
		{
			double D = FVector::Dist(From, Hit);
			if (const TArray<FVector3f>* V = D < BestD ? Sheets.Find(I) : nullptr)
			{
				const FTransform X(FQuat(FVector(0.0, 1.0, 0.0), FMath::DegreesToRadians(RotY[I])), Centers[I], Sizes[I]);
				double Near = 1e18;
				for (int32 K = 0; K + 2 < V->Num(); K += 3)
				{
					FVector P, Nm;
					if (FMath::SegmentTriangleIntersection(From, End, X.TransformPosition(FVector((*V)[K])), X.TransformPosition(FVector((*V)[K + 1])), X.TransformPosition(FVector((*V)[K + 2])), P, Nm))
					{
						Near = FMath::Min(Near, FVector::Dist(From, P));
					}
				}
				D = Near;
			}
			else if (D < BestD && FMath::Abs(FMath::Fmod(RotY[I], 90.0)) > 0.1)      // the upright box round a turned wall stands out in front of what hangs on it
			{
				const FVector A = Xforms[I].InverseTransformPosition(HabershamCoords::ToUE(From)), B = Xforms[I].InverseTransformPosition(HabershamCoords::ToUE(End));
				if (!FMath::LineExtentBoxIntersection(FBox(FVector(-50.0), FVector(50.0)), A, B, FVector::ZeroVector, Hit, Normal, Time)) { continue; }
				D = FVector::Dist(HabershamCoords::ToUE(From), Xforms[I].TransformPosition(Hit)) / 100.0;
			}
			if (D < BestD)
			{
				BestD = D;
				Best = I;
			}
		}
	}
	return LikeOf(Best);
}

bool AHabershamElements::IsBlocked(const FVector& From, const FVector& Dir, double MaxDist, int32 Except) const
{
	const FVector End = From + Dir.GetSafeNormal() * MaxDist;
	for (int32 I = 0; I < Records.Num(); ++I)
	{
		if (!VisibleNow[I] || I == Except || Sheets.Contains(I)) { continue; }
		FVector Hit, Normal;
		float Time = 0.f;
		if (!FMath::LineExtentBoxIntersection(Boxes[I], From, End, FVector::ZeroVector, Hit, Normal, Time)) { continue; }
		if (Records[I]->HasField(TEXT("solid"))) { if (!Boxes[I].IsInside(From)) { return true; } continue; }
		const FQuat Back(FVector(0.0, 1.0, 0.0), -FMath::DegreesToRadians(RotY[I]));
		const FVector A = Back.RotateVector(From - Centers[I]), B = Back.RotateVector(End - Centers[I]);
		const FBox Own(-Sizes[I] * 0.5, Sizes[I] * 0.5);
		if (!Own.IsInside(A) && FMath::LineExtentBoxIntersection(Own, A, B, FVector::ZeroVector, Hit, Normal, Time)) { return true; }
	}
	return false;
}

void AHabershamElements::SetFixturesLit(bool bOn)
{
	// Godot's glow values, raised by the fixed exposure's -1.5 stops so the lit fixtures read as
	// bright as Godot's (-glowboost= tunes it).
	static float Boost = []() { float B = 2.83f; FParse::Value(FCommandLine::Get(), TEXT("glowboost="), B); return B; }();
	if (UMaterialInstanceDynamic* M = Cast<UMaterialInstanceDynamic>(MaterialFor(TEXT("electrical_devices"))))
	{
		M->SetScalarParameterValue(TEXT("Glow"), bOn ? 1.4f * Boost : 0.0f);
	}
	MaterialFor(TEXT("fixture"));
	for (const auto& P : Materials)
	{
		if (P.Key != TEXT("fixture") && !P.Key.StartsWith(TEXT("fixture|"))) { continue; }
		UMaterialInstanceDynamic* M = P.Value;
		M->SetScalarParameterValue(TEXT("Glow"), bOn ? 1.1f * Boost : 0.0f);
	}
	for (UMaterialInstanceDynamic* M : RemakeGlow) { M->SetScalarParameterValue(TEXT("Glow"), bOn ? 1.1f * Boost : 0.0f); }
}

void AHabershamElements::BuildCollision(const TSet<FString>& CollideCategories)
{
	if (CollisionBoxes == nullptr)
	{
		CollisionBoxes = NewObject<UInstancedStaticMeshComponent>(this, TEXT("WalkCollision"));
		CollisionBoxes->SetupAttachment(Root);
		CollisionBoxes->SetMobility(EComponentMobility::Movable);
		CollisionBoxes->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));   // 100 cm, centered, box collision
		CollisionBoxes->SetHiddenInGame(true);
		CollisionBoxes->SetVisibility(false);
		CollisionBoxes->SetCastShadow(false);
		CollisionBoxes->SetCollisionProfileName(TEXT("BlockAll"));
		CollisionBoxes->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		CollisionBoxes->RegisterComponent();
	}
	CollideNow = CollideCategories;
	CollisionOf.Init(-1, Records.Num());
	CollisionBoxes->ClearInstances();
	TArray<FTransform> X;
	for (int32 I = 0; I < Records.Num(); ++I)
	{
		if (const FBroken* B = Broken.Find(I); !VisibleNow[I] && !(B && B->bSheet && !B->bOwnHits)) { continue; }      // torn up but still whole to stand on
		if (!CollideCategories.Contains(StrField(Records[I], TEXT("category"))) && !BoolField(Records[I], TEXT("collide"))) { continue; }
		if (Sheets.Contains(I)) { continue; }   // paving lies on the ground, which has its own collision
		if (const FBroken* B = Broken.Find(I)) { if (B->bOwnHits) { continue; } }      // what is left of it has its own
		CollisionOf[I] = X.Add(Xforms[I]);
	}
	CollisionBoxes->AddInstances(X, false, true);
	UE_LOG(LogHabersham, Log, TEXT("Walk collision: %d boxes"), X.Num());
}

UStaticMesh* AHabershamElements::ModelMesh(const FString& Name, UMaterialInterface*& Material)
{
	Material = MaterialFor(TEXT("unlit"), TEXT("golf_carts"));
	return AssetMesh(Name);
}

void AHabershamElements::ClearCollision()
{
	if (CollisionBoxes) { CollisionBoxes->ClearInstances(); }
}

int32 AHabershamElements::NumCollisionBoxes() const
{
	return CollisionBoxes ? CollisionBoxes->GetInstanceCount() : 0;
}

void AHabershamElements::MakeSign(int32 I)
{
	const TSharedPtr<FJsonObject>& Rec = Records[I];
	const bool bBuildingSign = StrField(Rec, TEXT("sign")) == TEXT("building");
	UTextRenderComponent* T = NewObject<UTextRenderComponent>(this);
	T->SetupAttachment(Root);
	T->SetText(FText::FromString(StrField(Rec, TEXT("label"))));
	T->SetHorizontalAlignment(EHTA_Center);
	T->SetVerticalAlignment(EVRTA_TextCenter);
	T->SetWorldSize(bBuildingSign ? 25.6f : 5.12f);
	T->SetTextRenderColor(FColor::FromHex(TEXT("f4f1e8")));
	double Rot = 0.0;
	Rec->TryGetNumberField(TEXT("rot_y"), Rot);
	FVector2D F(0, 1);
	const TArray<TSharedPtr<FJsonValue>>* FA = nullptr;
	if (Rec->TryGetArrayField(TEXT("facing"), FA) && FA->Num() >= 2)
	{
		F = FVector2D((*FA)[0]->AsNumber(), (*FA)[1]->AsNumber());
	}
	const FVector FaceG = FQuat(FVector(0.0, 1.0, 0.0), FMath::DegreesToRadians(Rot)).RotateVector(FVector(F.X, 0.0, F.Y));
	const FVector FaceU = HabershamCoords::DirToUE(FaceG).GetSafeNormal();
	const FVector Pos = HabershamCoords::ToUE(Vec3(Rec, TEXT("center")) + FaceG * 0.04);
	T->SetWorldLocationAndRotation(Pos, FaceU.Rotation());
	T->SetVisibility(false);
	T->RegisterComponent();
	Signs.Add(I, T);
}
