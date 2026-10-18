#include "Cards/JIPAssetLibrary.h"

#include "Cards/JIPCardMesh.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "UObject/Package.h"
#if WITH_EDITOR
#include "AssetRegistry/AssetRegistryModule.h"
#endif

UStaticMesh* UJIPAssetLibrary::BuildCardMeshAsset(const FString& PackagePath, UMaterialInterface* Material)
{
#if WITH_EDITOR
	const FString AssetName = FPackageName::GetLongPackageAssetName(PackagePath);
	UPackage* Package = CreatePackage(*PackagePath);
	Package->FullyLoad();

	UStaticMesh* Mesh = FindObject<UStaticMesh>(Package, *AssetName);
	if (!Mesh)
	{
		Mesh = NewObject<UStaticMesh>(Package, FName(*AssetName), RF_Public | RF_Standalone);
		FAssetRegistryModule::AssetCreated(Mesh);
	}

	Mesh->PreEditChange(nullptr);
	Mesh->GetStaticMaterials().Reset();
	Mesh->GetStaticMaterials().Add(FStaticMaterial(Material, FName(TEXT("Card")), FName(TEXT("Card"))));

	if (Mesh->GetNumSourceModels() == 0)
	{
		Mesh->AddSourceModel();
	}
	FStaticMeshSourceModel& Source = Mesh->GetSourceModel(0);
	Source.BuildSettings.bRecomputeNormals = false;
	Source.BuildSettings.bRecomputeTangents = false;
	Source.BuildSettings.bGenerateLightmapUVs = false;
	Source.BuildSettings.bBuildReversedIndexBuffer = false;

	FMeshDescription Desc;
	JIPCardMesh::BuildCardDescription(Desc);
	Mesh->CreateMeshDescription(0, MoveTemp(Desc));
	Mesh->CommitMeshDescription(0);

	// Nanite: 数十万枚のインスタンスでも軽く描ける
	FMeshNaniteSettings Nanite = Mesh->GetNaniteSettings();
	Nanite.bEnabled = true;
	Nanite.FallbackPercentTriangles = 1.f;
	Mesh->SetNaniteSettings(Nanite);

	Mesh->Build(false);
	Mesh->PostEditChange();
	Mesh->MarkPackageDirty();
	return Mesh;
#else
	return nullptr;
#endif
}
