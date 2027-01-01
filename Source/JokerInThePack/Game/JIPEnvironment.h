#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "JIPEnvironment.generated.h"

class UMaterialInterface;
class UMaterialInstanceDynamic;
class UStaticMesh;
class UPostProcessComponent;
class UInstancedStaticMeshComponent;
class AJIPCardField;
class URectLightComponent;
struct FJIPOptions;

/**
 * ステージの部屋 (M1 はカジノのフロア) を実行時に組み立てる。
 * 床・壁・天井・照明・霧・ポストプロセス。見た目の本番アセットは後で差し替える。
 */
UCLASS()
class JOKERINTHEPACK_API AJIPEnvironment : public AActor
{
	GENERATED_BODY()

public:
	AJIPEnvironment();

	// RoomBounds: 床の範囲 (XY) と天井の高さ (Max.Z)
	void BuildCasino(const FBox& RoomBounds);

	// 単色マテリアル (M_Solid) のインスタンスを作る。M_Solid が無ければ仮マテリアル
	// 床・壁・天井の柄 (M_Casino)。Mode: 0 = 床 / 1 = 壁 / 2 = 天井。無ければ単色
	static UMaterialInstanceDynamic* MakeCasinoSurface(UObject* Outer, int32 Mode, const FLinearColor& Fallback);
	static UMaterialInstanceDynamic* MakeSolid(UObject* Outer, const FLinearColor& Color, float Roughness, float Metallic = 0.f, const FLinearColor& Emissive = FLinearColor::Black);

	// 壁ぎわの固定の家具 (スロットマシン風の箱) に、点 P (床の座標) が重なるか。Margin: 少し広げる (cm)
	const TArray<FVector>& GetCabinets() const { return Cabinets; }
	bool HitsFixture(const FVector2D& P, float Margin = 0.f) const;

	// 壁ぎわのスロットマシン風の箱の画面に、見つけたジョーカーを、取得順に左から飾る (Field: カードの絵柄と材質を借りる)
	void SetJokerDisplay(const TArray<int32>& FoundJokerIdsInOrder, AJIPCardField* Field);
	virtual void Tick(float DeltaSeconds) override;
	// 視線がジョーカーを飾った画面に当たっていれば、その番号 (見つけた順) を返す。なければ -1
	int32 FindJokerScreenUnderRay(const FVector& Origin, const FVector& Dir, float MaxDist) const;

	// すきとおったガラス (M_Glass)。アセットが無ければ nullptr
	static UMaterialInstanceDynamic* MakeGlass(UObject* Outer, const FLinearColor& Color, float Opacity);

	// オプション画面の設定 (色合い・明るさなど) をポストプロセスに反映する
	void ApplyGrading(const FJIPOptions& Options);
	// 天井の照明が影を落とすか
	void SetLightShadows(bool bCast);
	// 影を落とさない弱い補助光 (間接光の代わり)。間接光が無い低品質でも、カードのすき間や影が真っ黒にならないようにする。0 = なし
	void SetFillLight(float Strength);

	// 立方体 (100cm) を置く
	UStaticMeshComponent* AddBox(const FVector& Center, const FVector& SizeCm, UMaterialInterface* Material, bool bCollision = true);
	// 円柱・球 (どちらも 100cm) を置く。Rot: 円柱は Z 軸が長さの向き
	UStaticMeshComponent* AddPart(const TCHAR* MeshPath, const FVector& Center, const FVector& SizeCm, const FRotator& Rot, UMaterialInterface* Material);

protected:
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> CubeMesh;

	UPROPERTY(Transient)
	TObjectPtr<UPostProcessComponent> PostProcess;

	UPROPERTY(Transient)
	TArray<TObjectPtr<URectLightComponent>> CeilingLights;

	UPROPERTY(Transient)
	TObjectPtr<URectLightComponent> FillLight;
	FBox RoomBoundsCache = FBox(ForceInit);
	TArray<FBox2D> Fixtures;
	TArray<FBox> CabinetSolids;
	// スロットマシン風の箱の画面の中心 (Y が小さい順 = 部屋の中から壁を見て左から)
	TArray<FVector> Cabinets;
	TArray<int32> JokerOrder;
	TArray<FTransform> JokerTransforms;
	TWeakObjectPtr<AJIPCardField> DisplayField;
	UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> JokerCards;
	bool bJokerCardsReady = false;
	void RefreshJokerDisplay();
	void UpdateJokerSpin();
	UPROPERTY(Transient) TArray<TObjectPtr<class UPointLightComponent>> JokerLights;
	// 見つけたジョーカーの台から立ちのぼる光の柱
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> JokerPillars;
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> PillarMats;
	TArray<double> JokerFoundTime;   // 台にジョーカーが並んだ時刻 (柱が伸びる演出用)
	int32 PrevJokerCount = 0;
};
