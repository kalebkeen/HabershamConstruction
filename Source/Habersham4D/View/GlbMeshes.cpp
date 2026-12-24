#include "View/GlbMeshes.h"
#include "Habersham4D.h"
#include "Engine/StaticMesh.h"
#include "StaticMeshResources.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	struct FGltf
	{
		TSharedPtr<FJsonObject> Json;
		TArray<uint8> Bin;

		/** Reads accessor A as a list of float vectors of Width components (normalized ints become 0-1). */
		bool Read(int32 A, int32 Width, TArray<float>& Out) const
		{
			const TArray<TSharedPtr<FJsonValue>>& Accessors = Json->GetArrayField(TEXT("accessors"));
			if (!Accessors.IsValidIndex(A)) { return false; }
			const TSharedPtr<FJsonObject> Acc = Accessors[A]->AsObject();
			const int32 Count = (int32)Acc->GetNumberField(TEXT("count"));
			const int32 Comp = (int32)Acc->GetNumberField(TEXT("componentType"));
			const FString Type = Acc->GetStringField(TEXT("type"));
			const int32 N = Type == TEXT("SCALAR") ? 1 : Type == TEXT("VEC2") ? 2 : Type == TEXT("VEC3") ? 3 : Type == TEXT("VEC4") ? 4 : 0;
			if (N == 0) { return false; }
			const TSharedPtr<FJsonObject> View = Json->GetArrayField(TEXT("bufferViews"))[(int32)Acc->GetNumberField(TEXT("bufferView"))]->AsObject();
			int32 ViewOffset = 0, AccOffset = 0, Stride = 0;
			View->TryGetNumberField(TEXT("byteOffset"), ViewOffset);
			Acc->TryGetNumberField(TEXT("byteOffset"), AccOffset);
			View->TryGetNumberField(TEXT("byteStride"), Stride);
			const int32 CompSize = (Comp == 5126 || Comp == 5125) ? 4 : (Comp == 5123 || Comp == 5122) ? 2 : 1;
			if (Stride == 0) { Stride = CompSize * N; }
			Out.SetNumZeroed(Count * Width);
			for (int32 I = 0; I < Count; ++I)
			{
				const int64 Base = (int64)ViewOffset + AccOffset + (int64)I * Stride;
				for (int32 C = 0; C < FMath::Min(N, Width); ++C)
				{
					const int64 At = Base + C * CompSize;
					if (At + CompSize > Bin.Num()) { return false; }
					float V = 0.f;
					switch (Comp)
					{
					case 5126: FMemory::Memcpy(&V, &Bin[At], 4); break;
					case 5125: { uint32 U; FMemory::Memcpy(&U, &Bin[At], 4); V = (float)U; break; }
					case 5123: { uint16 U; FMemory::Memcpy(&U, &Bin[At], 2); V = (float)U; if (Width != 1) { V /= 65535.f; } break; }
					case 5121: V = (float)Bin[At]; if (Width != 1) { V /= 255.f; } break;
					default: return false;
					}
					Out[I * Width + C] = V;
				}
				if (N < Width && Width == 4) { Out[I * Width + 3] = 1.f; }   // RGB colors get alpha 1
			}
			return true;
		}
	};

	/** Inverse of the linear-to-sRGB step FLinearColor::ToFColor(true) applies at build time. */
	float SrgbToLinear(float V)
	{
		V = FMath::Clamp(V, 0.f, 1.f);
		return V <= 0.04045f ? V / 12.92f : FMath::Pow((V + 0.055f) / 1.055f, 2.4f);
	}

	bool Parse(const TArray<uint8>& File, FGltf& G)
	{
		if (File.Num() < 20 || FMemory::Memcmp(File.GetData(), "glTF", 4) != 0) { return false; }
		int64 At = 12;
		while (At + 8 <= File.Num())
		{
			uint32 Len = 0, Type = 0;
			FMemory::Memcpy(&Len, &File[At], 4);
			FMemory::Memcpy(&Type, &File[At + 4], 4);
			if (At + 8 + (int64)Len > (int64)File.Num()) { return false; }
			if (Type == 0x4E4F534A)   // JSON
			{
				FUTF8ToTCHAR Conv((const ANSICHAR*)&File[At + 8], Len);
				const FString Text(Conv.Length(), Conv.Get());
				if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), G.Json)) { return false; }
			}
			else if (Type == 0x004E4942)   // BIN
			{
				G.Bin.Append(&File[At + 8], Len);
			}
			At += 8 + Len;
		}
		return G.Json.IsValid();
	}
}

namespace
{
	/** Reads the model file at Path into MD (one triangle mesh, Unreal frame). Returns its triangles (0: none or unreadable). */
	int32 Fill(const FString& Path, FMeshDescription& MD)
	{
		TArray<uint8> File;
		if (!FFileHelper::LoadFileToArray(File, *Path, FILEREAD_Silent)) { return 0; }
		FGltf G;
		if (!Parse(File, G))
		{
			UE_LOG(LogHabersham, Warning, TEXT("Could not read fixture model %s; using a primitive"), *Path);
			return 0;
		}
		const TArray<TSharedPtr<FJsonValue>>* Meshes = nullptr;
		if (!G.Json->TryGetArrayField(TEXT("meshes"), Meshes) || Meshes->Num() == 0) { return 0; }

		FStaticMeshAttributes Attr(MD);
		Attr.Register();
		TVertexAttributesRef<FVector3f> Pos = Attr.GetVertexPositions();
		TVertexInstanceAttributesRef<FVector3f> Normals = Attr.GetVertexInstanceNormals();
		TVertexInstanceAttributesRef<FVector3f> Tangents = Attr.GetVertexInstanceTangents();
		TVertexInstanceAttributesRef<float> Signs = Attr.GetVertexInstanceBinormalSigns();
		TVertexInstanceAttributesRef<FVector4f> Colors = Attr.GetVertexInstanceColors();
		TVertexInstanceAttributesRef<FVector2f> UVs = Attr.GetVertexInstanceUVs();
		UVs.SetNumChannels(1);
		const FPolygonGroupID PG = MD.CreatePolygonGroup();
		Attr.GetPolygonGroupMaterialSlotNames()[PG] = FName(TEXT("Mat"));

		int32 Tris = 0;
		// The models are one mesh; take the first, as the Godot reader does.
		for (const TSharedPtr<FJsonValue>& PV : (*Meshes)[0]->AsObject()->GetArrayField(TEXT("primitives")))
		{
			const TSharedPtr<FJsonObject> Prim = PV->AsObject();
			int32 ModeV = 4;
			Prim->TryGetNumberField(TEXT("mode"), ModeV);
			if (ModeV != 4) { continue; }   // triangles only
			const TSharedPtr<FJsonObject> A = Prim->GetObjectField(TEXT("attributes"));
			int32 PosA = -1, NrmA = -1, ColA = -1, RmA = -1, IdxA = -1;
			A->TryGetNumberField(TEXT("POSITION"), PosA);
			A->TryGetNumberField(TEXT("NORMAL"), NrmA);
			A->TryGetNumberField(TEXT("COLOR_0"), ColA);
			A->TryGetNumberField(TEXT("TEXCOORD_0"), RmA);   // v2 models: roughness and metallic
			Prim->TryGetNumberField(TEXT("indices"), IdxA);
			TArray<float> P, N, C, Rm, Idx;
			if (PosA < 0 || !G.Read(PosA, 3, P)) { continue; }
			const int32 NV = P.Num() / 3;
			if (NrmA < 0 || !G.Read(NrmA, 3, N)) { N.Init(0.f, NV * 3); }
			if (ColA < 0 || !G.Read(ColA, 4, C)) { C.Init(1.f, NV * 4); }
			if (RmA < 0 || !G.Read(RmA, 2, Rm)) { Rm.Init(-1.f, NV * 2); }   // below 0: the material's own values
			if (IdxA >= 0) { G.Read(IdxA, 1, Idx); }
			else { Idx.SetNum(NV); for (int32 I = 0; I < NV; ++I) { Idx[I] = (float)I; } }

			TArray<FVertexID> Verts;
			Verts.SetNum(NV);
			for (int32 V = 0; V < NV; ++V)
			{
				Verts[V] = MD.CreateVertex();
				Pos[Verts[V]] = FVector3f(P[V * 3] * 100.f, P[V * 3 + 2] * 100.f, P[V * 3 + 1] * 100.f);
			}
			// glTF faces are counter-clockwise in a right-handed frame; swapping y and z mirrors the
			// frame, which turns them into the winding Unreal draws as front faces. Keep the order.
			for (int32 T = 0; T + 2 < Idx.Num(); T += 3)
			{
				TArray<FVertexInstanceID, TFixedAllocator<3>> Tri;
				for (int32 K = 0; K < 3; ++K)
				{
					const int32 V = (int32)Idx[T + K];
					if (V < 0 || V >= NV) { break; }
					const FVertexInstanceID VI = MD.CreateVertexInstance(Verts[V]);
					const FVector3f Nrm = FVector3f(N[V * 3], N[V * 3 + 2], N[V * 3 + 1]).GetSafeNormal();
					Normals[VI] = Nrm;
					Tangents[VI] = FMath::Abs(Nrm.Z) < 0.9f ? FVector3f::CrossProduct(FVector3f::UpVector, Nrm).GetSafeNormal() : FVector3f::ForwardVector;
					Signs[VI] = 1.f;
					// Godot's fixture shader uses the model colors as sRGB (Blender wrote them so they
					// look right there: 0.22 grey roofs render near black, 0.93/0.7/0.08 scaffold boards
					// a deep yellow), so the albedo wanted here is SrgbToLinear(color). The material's
					// VertexColor reads the stored bytes without decoding, while the mesh build stores
					// them with a linear-to-sRGB step. Storing the linear albedo in a byte left dark colors
					// (black shingles are a few steps of 255) coarse; the sRGB-encoded byte keeps them exact.
					// So the byte now holds the sRGB-encoded albedo (the build encodes this value) and the
					// fixture materials decode it (make_assets.py, SRGB_DECODE).
					Colors[VI] = FVector4f(SrgbToLinear(C[V * 4]), SrgbToLinear(C[V * 4 + 1]), SrgbToLinear(C[V * 4 + 2]), C[V * 4 + 3]);
					UVs.Set(VI, 0, FVector2f(Rm[V * 2], Rm[V * 2 + 1]));
					Tri.Add(VI);
				}
				if (Tri.Num() == 3)
				{
					MD.CreateTriangle(PG, Tri);
					++Tris;
				}
			}
		}
		return Tris;
	}
}

UStaticMesh* HabershamGlb::Load(const FString& Path, UObject* Outer)
{
	FMeshDescription MD;
	const int32 Tris = Fill(Path, MD);
	if (Tris == 0) { return nullptr; }
	// A plant's far version ("<model>_far.glb", Pipeline/blender/plants_far.py): drawn once the plant is small on screen.
	FMeshDescription FarMD;
	const FString FarPath = Path.LeftChop(4) + TEXT("_far.glb");
	const bool bFar = FPaths::FileExists(FarPath) && Fill(FarPath, FarMD) > 0;
	UStaticMesh* SM = NewObject<UStaticMesh>(Outer, *(TEXT("Fixture_") + FPaths::GetBaseFilename(Path)));
	SM->GetStaticMaterials().Add(FStaticMaterial(nullptr, FName(TEXT("Mat"))));
	SM->GetStaticMaterials().Last().UVChannelData = FMeshUVChannelInfo(1.f);   // a packaged build does not work this out itself
	UStaticMesh::FBuildMeshDescriptionsParams Params;
	Params.bBuildSimpleCollision = false;
	Params.bFastBuild = true;
	TArray<const FMeshDescription*> List;
	List.Add(&MD);
	if (bFar) { List.Add(&FarMD); }
	SM->BuildFromMeshDescriptions(List, Params);
	if (bFar)
	{
		if (FStaticMeshRenderData* RD = SM->GetRenderData())
		{
			RD->ScreenSize[0].Default = 1.0f;
			RD->ScreenSize[1].Default = FarScreenSize;
		}
	}
	return SM;
}

// ---------------------------------------------------------------- cut through

namespace
{
	struct FCorner { FVector3f At, Normal; FVector4f Color; FVector2f Rough; };
	struct FTri { FCorner C[3]; };

	/** A model's triangles, read once. */
	const TArray<FTri>& TrisOf(const FString& Path)
	{
		static TMap<FString, TArray<FTri>> Known;
		if (const TArray<FTri>* Had = Known.Find(Path)) { return *Had; }
		TArray<FTri>& Out = Known.Add(Path);
		FMeshDescription MD;
		if (Fill(Path, MD) == 0) { return Out; }
		FStaticMeshAttributes Attr(MD);
		const auto Pos = Attr.GetVertexPositions();
		const auto Normals = Attr.GetVertexInstanceNormals();
		const auto Colors = Attr.GetVertexInstanceColors();
		const auto UVs = Attr.GetVertexInstanceUVs();
		for (const FTriangleID T : MD.Triangles().GetElementIDs())
		{
			const auto V = MD.GetTriangleVertexInstances(T);
			FTri& N = Out.AddDefaulted_GetRef();
			for (int32 K = 0; K < 3; ++K) { N.C[K] = { Pos[MD.GetVertexInstanceVertex(V[K])], Normals[V[K]], Colors[V[K]], UVs.Get(V[K], 0) }; }
		}
		return Out;
	}

	FCorner Between(const FCorner& A, const FCorner& B)
	{
		return { (A.At + B.At) * 0.5f, (A.Normal + B.Normal).GetSafeNormal(), (A.Color + B.Color) * 0.5f, (A.Rough + B.Rough) * 0.5f };
	}
}

void HabershamGlb::Warm(const FString& Path) { TrisOf(Path); }

void HabershamGlb::Corners(const FString& Path, const FTransform& X, TArray<FVector3f>& Out)
{
	for (const FTri& T : TrisOf(Path)) { for (const FCorner& C : T.C) { Out.Add(FVector3f(X.TransformPosition(FVector(C.At)))); } }
}

UStaticMesh* HabershamGlb::Cut(const FString& Path, UObject* Outer, const FTransform& X, TFunctionRef<double(const FVector&)> Edge, TArray<FVector3f>& OutCorners, bool& bOutCut)
{
	constexpr double Fine = 7.0;          // cm: how small the pieces along the cut are
	constexpr double Coarse = 16.0;       // below this the corners tell whether the edge of a hole runs through a piece
	constexpr double Ragged = 25.0;       // the edge of a hole wanders this much
	constexpr double Inside = 45.0;       // one looks into the cut end this far: the inner side is drawn there
	bOutCut = false;
	OutCorners.Reset();
	TArray<FTri> Left;
	// Keeps what is outside the holes; false when something of it went. What stayed whole is not left in pieces:
	// thousands of them would take most of a second to build.
	TFunction<bool(const FTri&)> Keep = [&](const FTri& T)
	{
		FVector W[3];
		for (int32 K = 0; K < 3; ++K) { W[K] = X.TransformPosition(FVector(T.C[K].At)); }
		const FVector Mid = (W[0] + W[1] + W[2]) / 3.0;
		const double Wide = FMath::Sqrt(FMath::Max3(FVector::DistSquared(W[0], Mid), FVector::DistSquared(W[1], Mid), FVector::DistSquared(W[2], Mid)));
		const double Off = Edge(Mid);
		int32 Long = 0;
		for (int32 K = 1; K < 3; ++K) { if (FVector::DistSquared(W[K], W[(K + 1) % 3]) > FVector::DistSquared(W[Long], W[(Long + 1) % 3])) { Long = K; } }
		const double Size = FVector::Dist(W[Long], W[(Long + 1) % 3]);
		bool bSplit = false;
		if (Size >= Coarse) { bSplit = FMath::Abs(Off) < Wide * 1.7 + Ragged; }
		else if (Size >= Fine) { for (const FVector& P : W) { bSplit |= (Edge(P) < 0.0) != (Off < 0.0); } }
		if (!bSplit)
		{
			if (Off < 0.0) { return false; }
			Left.Add(T);
			return true;
		}
		const int32 Had = Left.Num();
		const FCorner& A = T.C[Long];
		const FCorner& B = T.C[(Long + 1) % 3];
		const FCorner& C = T.C[(Long + 2) % 3];
		const FCorner M = Between(A, B);
		const bool bOne = Keep({ { A, M, C } }), bTwo = Keep({ { M, B, C } });
		if (!bOne || !bTwo) { return false; }
		Left.SetNum(Had, EAllowShrinking::No);
		Left.Add(T);
		return true;
	};
	for (const FTri& T : TrisOf(Path)) { if (!Keep(T)) { bOutCut = true; } }
	if (!bOutCut) { return nullptr; }
	for (int32 N = 0, Num = Left.Num(); N < Num; ++N)
	{
		const FTri T = Left[N];
		double Near = 1e9;
		for (const FCorner& C : T.C)
		{
			const FVector P = X.TransformPosition(FVector(C.At));
			OutCorners.Add(FVector3f(P));
			Near = FMath::Min(Near, Edge(P));
		}
		if (Near > Inside) { continue; }
		FTri Back = { { T.C[0], T.C[2], T.C[1] } };
		for (FCorner& C : Back.C) { C.Normal = -C.Normal; C.Color = FVector4f(C.Color.X * 0.5f, C.Color.Y * 0.5f, C.Color.Z * 0.5f, C.Color.W); }
		Left.Add(Back);
	}
	if (Left.Num() == 0) { return nullptr; }
	FMeshDescription MD;
	FStaticMeshAttributes Attr(MD);
	Attr.Register();
	auto Pos = Attr.GetVertexPositions();
	auto Normals = Attr.GetVertexInstanceNormals();
	auto Tangents = Attr.GetVertexInstanceTangents();
	auto Signs = Attr.GetVertexInstanceBinormalSigns();
	auto Colors = Attr.GetVertexInstanceColors();
	auto UVs = Attr.GetVertexInstanceUVs();
	UVs.SetNumChannels(1);
	const FPolygonGroupID PG = MD.CreatePolygonGroup();
	Attr.GetPolygonGroupMaterialSlotNames()[PG] = FName(TEXT("Mat"));
	for (const FTri& T : Left)
	{
		TArray<FVertexInstanceID, TFixedAllocator<3>> Tri;
		for (const FCorner& C : T.C)
		{
			const FVertexID V = MD.CreateVertex();
			Pos[V] = C.At;
			const FVertexInstanceID VI = MD.CreateVertexInstance(V);
			Normals[VI] = C.Normal;
			Tangents[VI] = FMath::Abs(C.Normal.Z) < 0.9f ? FVector3f::CrossProduct(FVector3f::UpVector, C.Normal).GetSafeNormal() : FVector3f::ForwardVector;
			Signs[VI] = 1.f;
			Colors[VI] = C.Color;
			UVs.Set(VI, 0, C.Rough);
			Tri.Add(VI);
		}
		MD.CreateTriangle(PG, Tri);
	}
	UStaticMesh* SM = NewObject<UStaticMesh>(Outer);
	SM->GetStaticMaterials().Add(FStaticMaterial(nullptr, FName(TEXT("Mat"))));
	SM->GetStaticMaterials().Last().UVChannelData = FMeshUVChannelInfo(1.f);
	UStaticMesh::FBuildMeshDescriptionsParams Params;
	Params.bBuildSimpleCollision = false;
	Params.bFastBuild = true;
	Params.bCommitMeshDescription = false;
	SM->BuildFromMeshDescriptions({ &MD }, Params);
	return SM;
}
