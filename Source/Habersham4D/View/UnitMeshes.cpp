#include "View/UnitMeshes.h"
#include "Habersham4D.h"
#include "Engine/StaticMesh.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"

namespace
{
	TMap<FString, TWeakObjectPtr<UStaticMesh>> Cache;

	/** Builds a flat-shaded static mesh from convex faces. Each face is wound so it faces away
	 *  from Inside, a point inside the solid (Unreal's front face has (P1-P2)x(P0-P2) as its normal). */
	UStaticMesh* BuildMesh(const TArray<TArray<FVector>>& Faces, UObject* Outer, const FName Name, const FVector& Inside = FVector::ZeroVector)
	{
		FMeshDescription MD;
		FStaticMeshAttributes Attr(MD);
		Attr.Register();
		TVertexAttributesRef<FVector3f> Pos = Attr.GetVertexPositions();
		TVertexInstanceAttributesRef<FVector3f> Normals = Attr.GetVertexInstanceNormals();
		TVertexInstanceAttributesRef<FVector3f> Tangents = Attr.GetVertexInstanceTangents();
		TVertexInstanceAttributesRef<float> Signs = Attr.GetVertexInstanceBinormalSigns();
		TVertexInstanceAttributesRef<FVector2f> UVs = Attr.GetVertexInstanceUVs();
		UVs.SetNumChannels(1);
		TPolygonGroupAttributesRef<FName> SlotNames = Attr.GetPolygonGroupMaterialSlotNames();
		const FPolygonGroupID PG = MD.CreatePolygonGroup();
		SlotNames[PG] = FName(TEXT("Mat"));

		for (const TArray<FVector>& Face : Faces)
		{
			FVector C = FVector::ZeroVector;
			for (const FVector& P : Face) { C += P; }
			C /= Face.Num();
			FVector N = FVector::CrossProduct(Face[1] - Face[0], Face[2] - Face[0]).GetSafeNormal();
			if (FVector::DotProduct(N, C - Inside) < 0.0) { N = -N; }
			const FVector T = FMath::Abs(N.Z) < 0.9 ? FVector::CrossProduct(FVector::UpVector, N).GetSafeNormal() : FVector::ForwardVector;
			for (int32 k = 1; k + 1 < Face.Num(); ++k)
			{
				FVector A = Face[0], B = Face[k], D = Face[k + 1];
				// The standard cross product must point inward for an outward front face.
				if (FVector::DotProduct(FVector::CrossProduct(B - A, D - A), N) > 0.0) { Swap(B, D); }
				TArray<FVertexInstanceID, TFixedAllocator<3>> Tri;
				for (const FVector& P : { A, B, D })
				{
					const FVertexID V = MD.CreateVertex();
					Pos[V] = FVector3f(P);
					const FVertexInstanceID VI = MD.CreateVertexInstance(V);
					Normals[VI] = FVector3f(N);
					Tangents[VI] = FVector3f(T);
					Signs[VI] = 1.0f;
					UVs.Set(VI, 0, FVector2f(float(P.X / 100.0 + 0.5), float(P.Y / 100.0 + 0.5)));
					Tri.Add(VI);
				}
				MD.CreateTriangle(PG, Tri);
			}
		}

		UStaticMesh* SM = NewObject<UStaticMesh>(Outer, Name);
		SM->GetStaticMaterials().Add(FStaticMaterial(nullptr, FName(TEXT("Mat"))));
		SM->GetStaticMaterials().Last().UVChannelData = FMeshUVChannelInfo(1.f);   // a packaged build does not work this out itself
		UStaticMesh::FBuildMeshDescriptionsParams Params;
		Params.bBuildSimpleCollision = false;
		Params.bFastBuild = true;
		TArray<const FMeshDescription*> List;
		List.Add(&MD);
		SM->BuildFromMeshDescriptions(List, Params);
		return SM;
	}

	UStaticMesh* MakePrism(UObject* Outer)
	{
		// Godot PrismMesh: triangle in local x-y (here X-Z), apex at the top center, ridge along z (here Y).
		const double H = 50.0;
		const FVector L0(-H, -H, -H), R0(H, -H, -H), A0(0, -H, H);
		const FVector L1(-H, H, -H), R1(H, H, -H), A1(0, H, H);
		TArray<TArray<FVector>> Faces = {
			{ L0, R0, A0 }, { L1, R1, A1 },
			{ L0, R0, R1, L1 }, { L0, A0, A1, L1 }, { R0, A0, A1, R1 } };
		return BuildMesh(Faces, Outer, TEXT("Shape_Prism"));
	}

	UStaticMesh* MakeWedge(UObject* Outer)
	{
		// Half a unit square in X-Y: right angle at (-X, -Y), sloped side from (+X, -Y) to (-X, +Y); extruded along Z.
		const double H = 50.0;
		const FVector A(-H, -H, 0), B(H, -H, 0), C(-H, H, 0), Up(0, 0, H);
		TArray<TArray<FVector>> Faces = {
			{ A + Up, B + Up, C + Up }, { A - Up, B - Up, C - Up },
			{ A - Up, B - Up, B + Up, A + Up }, { B - Up, C - Up, C + Up, B + Up }, { C - Up, A - Up, A + Up, C + Up } };
		// The pivot stays at the box center, as in the data; faces are turned away from the triangle's centroid.
		return BuildMesh(Faces, Outer, TEXT("Shape_Wedge"), (A + B + C) / 3.0);
	}
}

UStaticMesh* HabershamUnitMeshes::Get(const FString& Shape, UObject* Outer)
{
	if (const TWeakObjectPtr<UStaticMesh>* Found = Cache.Find(Shape))
	{
		if (Found->IsValid()) { return Found->Get(); }
	}
	UStaticMesh* SM = nullptr;
	if (Shape == TEXT("prism"))
	{
		SM = MakePrism(Outer);
	}
	else if (Shape == TEXT("wedge"))
	{
		SM = MakeWedge(Outer);
	}
	else
	{
		const TCHAR* Path = TEXT("/Engine/BasicShapes/Cube.Cube");
		if (Shape == TEXT("cylinder")) { Path = TEXT("/Engine/BasicShapes/Cylinder.Cylinder"); }
		else if (Shape == TEXT("sphere")) { Path = TEXT("/Engine/BasicShapes/Sphere.Sphere"); }
		SM = LoadObject<UStaticMesh>(nullptr, Path);
	}
	if (SM == nullptr)
	{
		UE_LOG(LogHabersham, Error, TEXT("Could not make the %s mesh"), *Shape);
	}
	Cache.Add(Shape, SM);
	return SM;
}
