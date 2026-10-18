#include "Cards/JIPCardMesh.h"

#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"

namespace JIPCardMesh
{
	namespace
	{
		struct FOutlinePoint
		{
			FVector2f P;
			FVector2f N; // 外向き法線 (縁用)
		};

		void BuildOutline(TArray<FOutlinePoint>& Out)
		{
			const float R = 0.45f; // 角の丸み (cm)
			// 角の丸みは 1 区分 (面取り)。カードは画面上で小さいので、4 区分の丸みと見分けがつかない。三角形は 80 → 32 枚
			const int32 Seg = 1;
			const FVector2f Centers[4] = {
				FVector2f(HalfWidth - R, HalfLength - R),
				FVector2f(-HalfWidth + R, HalfLength - R),
				FVector2f(-HalfWidth + R, -HalfLength + R),
				FVector2f(HalfWidth - R, -HalfLength + R),
			};
			for (int32 C = 0; C < 4; ++C)
			{
				for (int32 S = 0; S <= Seg; ++S)
				{
					const float A = FMath::DegreesToRadians(90.f * C + 90.f * S / Seg);
					const FVector2f Dir(FMath::Cos(A), FMath::Sin(A));
					Out.Add({ Centers[C] + Dir * R, Dir });
				}
			}
		}
	}

	void BuildCardDescription(FMeshDescription& Desc)
	{
		TArray<FOutlinePoint> Outline;
		BuildOutline(Outline);
		const int32 NumO = Outline.Num();

		FStaticMeshAttributes Attr(Desc);
		Attr.Register();

		TVertexAttributesRef<FVector3f> Positions = Attr.GetVertexPositions();
		TVertexInstanceAttributesRef<FVector3f> Normals = Attr.GetVertexInstanceNormals();
		TVertexInstanceAttributesRef<FVector3f> Tangents = Attr.GetVertexInstanceTangents();
		TVertexInstanceAttributesRef<float> Signs = Attr.GetVertexInstanceBinormalSigns();
		TVertexInstanceAttributesRef<FVector2f> UVs = Attr.GetVertexInstanceUVs();
		TVertexInstanceAttributesRef<FVector4f> Colors = Attr.GetVertexInstanceColors();
		UVs.SetNumChannels(1);

		const FPolygonGroupID Group = Desc.CreatePolygonGroup();
		Attr.GetPolygonGroupMaterialSlotNames()[Group] = FName(TEXT("Card"));

		auto AddVertex = [&Desc, &Positions](const FVector3f& P)
		{
			const FVertexID V = Desc.CreateVertex();
			Positions[V] = P;
			return V;
		};
		auto AddInstance = [&](FVertexID V, const FVector3f& N, const FVector3f& T, const FVector2f& UV, const FVector4f& Col)
		{
			const FVertexInstanceID I = Desc.CreateVertexInstance(V);
			Normals[I] = N;
			Tangents[I] = T;
			Signs[I] = 1.f;
			UVs.Set(I, 0, UV);
			Colors[I] = Col;
			return I;
		};
		auto AddTri = [&Desc, Group](FVertexInstanceID A, FVertexInstanceID B, FVertexInstanceID C)
		{
			const FVertexInstanceID Tri[3] = { A, B, C };
			Desc.CreateTriangle(Group, TArrayView<const FVertexInstanceID>(Tri, 3));
		};

		const FVector4f FrontCol(1.f, 0.f, 0.f, 1.f);
		const FVector4f BackCol(0.f, 1.f, 0.f, 1.f);
		const FVector4f EdgeCol(0.f, 0.f, 1.f, 1.f);

		auto FaceUV = [](const FVector2f& P, bool bBack)
		{
			float U = (P.X + HalfWidth) / (2.f * HalfWidth);
			const float V = (HalfLength - P.Y) / (2.f * HalfLength);
			// UE は左手系なので、表を正面から見ると +X が左に来る。表は U を反転して文字が鏡写しにならないようにする
			if (!bBack) { U = 1.f - U; }
			return FVector2f(U, V);
		};

		// ---- 表 (+Z) と 裏 (-Z): 中心からの扇形 ----
		// マテリアルは両面表示 + 頂点法線をそのまま使うので、巻き順に依存しない。
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const bool bBack = (Side == 1);
			const float Z = bBack ? -HalfThickness : HalfThickness;
			const FVector3f N(0.f, 0.f, bBack ? -1.f : 1.f);
			const FVector3f T(bBack ? -1.f : 1.f, 0.f, 0.f);
			const FVector4f& Col = bBack ? BackCol : FrontCol;

			const FVertexID CenterV = AddVertex(FVector3f(0.f, 0.f, Z));
			const FVertexInstanceID CenterI = AddInstance(CenterV, N, T, FaceUV(FVector2f::ZeroVector, bBack), Col);
			TArray<FVertexInstanceID> Ring;
			for (const FOutlinePoint& O : Outline)
			{
				const FVertexID V = AddVertex(FVector3f(O.P.X, O.P.Y, Z));
				Ring.Add(AddInstance(V, N, T, FaceUV(O.P, bBack), Col));
			}
			for (int32 I = 0; I < NumO; ++I)
			{
				const int32 J = (I + 1) % NumO;
				if (bBack) { AddTri(CenterI, Ring[I], Ring[J]); }
				else { AddTri(CenterI, Ring[J], Ring[I]); }
			}
		}

		// ---- 縁 ----
		for (int32 I = 0; I < NumO; ++I)
		{
			const int32 J = (I + 1) % NumO;
			const FOutlinePoint& A = Outline[I];
			const FOutlinePoint& B = Outline[J];
			const FVector3f NA(A.N.X, A.N.Y, 0.f);
			const FVector3f NB(B.N.X, B.N.Y, 0.f);
			const FVector3f TA(-A.N.Y, A.N.X, 0.f);
			const FVector3f TB(-B.N.Y, B.N.X, 0.f);
			const FVertexInstanceID ATop = AddInstance(AddVertex(FVector3f(A.P.X, A.P.Y, HalfThickness)), NA, TA, FVector2f(0.f, 0.f), EdgeCol);
			const FVertexInstanceID ABot = AddInstance(AddVertex(FVector3f(A.P.X, A.P.Y, -HalfThickness)), NA, TA, FVector2f(0.f, 1.f), EdgeCol);
			const FVertexInstanceID BTop = AddInstance(AddVertex(FVector3f(B.P.X, B.P.Y, HalfThickness)), NB, TB, FVector2f(1.f, 0.f), EdgeCol);
			const FVertexInstanceID BBot = AddInstance(AddVertex(FVector3f(B.P.X, B.P.Y, -HalfThickness)), NB, TB, FVector2f(1.f, 1.f), EdgeCol);
			AddTri(ATop, BTop, BBot);
			AddTri(ATop, BBot, ABot);
		}
	}

	void BuildShadowDescription(FMeshDescription& Desc)
	{
		// 影専用: 2 三角形の板 (影の形に角の丸みや厚みは要らない)
		FStaticMeshAttributes Attr(Desc);
		Attr.Register();
		TVertexAttributesRef<FVector3f> Positions = Attr.GetVertexPositions();
		TVertexInstanceAttributesRef<FVector3f> Normals = Attr.GetVertexInstanceNormals();
		TVertexInstanceAttributesRef<FVector3f> Tangents = Attr.GetVertexInstanceTangents();
		TVertexInstanceAttributesRef<float> Signs = Attr.GetVertexInstanceBinormalSigns();
		TVertexInstanceAttributesRef<FVector2f> UVs = Attr.GetVertexInstanceUVs();
		TVertexInstanceAttributesRef<FVector4f> Colors = Attr.GetVertexInstanceColors();
		UVs.SetNumChannels(1);
		const FPolygonGroupID Group = Desc.CreatePolygonGroup();
		Attr.GetPolygonGroupMaterialSlotNames()[Group] = FName(TEXT("Card"));

		const FVector2f Corners[4] = {
			FVector2f(HalfWidth, HalfLength), FVector2f(-HalfWidth, HalfLength), FVector2f(-HalfWidth, -HalfLength), FVector2f(HalfWidth, -HalfLength) };
		FVertexInstanceID I[4];
		for (int32 K = 0; K < 4; ++K)
		{
			const FVertexID V = Desc.CreateVertex();
			Positions[V] = FVector3f(Corners[K].X, Corners[K].Y, 0.f);
			I[K] = Desc.CreateVertexInstance(V);
			Normals[I[K]] = FVector3f(0.f, 0.f, 1.f);
			Tangents[I[K]] = FVector3f(1.f, 0.f, 0.f);
			Signs[I[K]] = 1.f;
			UVs.Set(I[K], 0, FVector2f((Corners[K].X + HalfWidth) / (2.f * HalfWidth), (HalfLength - Corners[K].Y) / (2.f * HalfLength)));
			Colors[I[K]] = FVector4f(1.f, 0.f, 0.f, 1.f);
		}
		const FVertexInstanceID T0[3] = { I[0], I[1], I[2] };
		const FVertexInstanceID T1[3] = { I[0], I[2], I[3] };
		Desc.CreateTriangle(Group, TArrayView<const FVertexInstanceID>(T0, 3));
		Desc.CreateTriangle(Group, TArrayView<const FVertexInstanceID>(T1, 3));
	}

	UStaticMesh* CreateShadowMesh(UObject* Outer, UMaterialInterface* Material)
	{
		FMeshDescription Desc;
		BuildShadowDescription(Desc);
		UStaticMesh* Mesh = NewObject<UStaticMesh>(Outer, TEXT("SM_CardShadow_Runtime"), RF_Transient);
		Mesh->GetStaticMaterials().Add(FStaticMaterial(Material, FName(TEXT("Card"))));
		UStaticMesh::FBuildMeshDescriptionsParams Params;
		Params.bBuildSimpleCollision = false;
		Params.bFastBuild = true;
		TArray<const FMeshDescription*> Descs;
		Descs.Add(&Desc);
		Mesh->BuildFromMeshDescriptions(Descs, Params);
		return Mesh;
	}

	UStaticMesh* CreateCardMesh(UObject* Outer, UMaterialInterface* Material)
	{
		FMeshDescription Desc;
		BuildCardDescription(Desc);

		UStaticMesh* Mesh = NewObject<UStaticMesh>(Outer, TEXT("SM_Card_Runtime"), RF_Transient);
		Mesh->GetStaticMaterials().Add(FStaticMaterial(Material, FName(TEXT("Card"))));

		UStaticMesh::FBuildMeshDescriptionsParams Params;
		Params.bBuildSimpleCollision = false;
		Params.bFastBuild = true;
		TArray<const FMeshDescription*> Descs;
		Descs.Add(&Desc);
		Mesh->BuildFromMeshDescriptions(Descs, Params);
		return Mesh;
	}
}
