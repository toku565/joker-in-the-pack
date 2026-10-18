#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "JIPAssetLibrary.generated.h"

class UStaticMesh;
class UMaterialInterface;

// エディタの Python (Content/Python/jip_setup.py) から呼ぶアセット生成関数
UCLASS()
class JOKERINTHEPACK_API UJIPAssetLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	// カードのメッシュを Nanite 付きのアセットとして作る (エディタ専用)。
	// PackagePath 例: "/Game/JokerInThePack/Meshes/SM_Card"。保存は呼び出し側 (Python) で行う
	UFUNCTION(BlueprintCallable, Category = "JIP")
	static UStaticMesh* BuildCardMeshAsset(const FString& PackagePath, UMaterialInterface* Material);
};
