#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "JIPBlowFx.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UStaticMesh;
class UStaticMeshComponent;

// ブロアーの風の見た目: 筒の先から広がる空気のすじ、当たった所から転がり出るほこり、飛び散る紙くず。
// 見た目だけで、カードの動きやゲームの決まりには関わらない。素材は Tools/models/fx.py と Content/Python/jip_fx.py
UCLASS()
class JOKERINTHEPACK_API UJIPBlowFx : public USceneComponent
{
	GENERATED_BODY()

public:
	UJIPBlowFx();

	struct FState
	{
		bool bBlowing = false;
		bool bHit = false;             // カードの山・床に当たっているか
		FVector Tip = FVector::ZeroVector;    // 筒の先
		FVector End = FVector::ZeroVector;    // 当たった所 (当たらなければ、風の届く先)
		FVector Normal = FVector::UpVector;   // 当たった所の面の向き (山の斜面)
		FVector Camera = FVector::ZeroVector;
		float Radius = 40.f;           // 当たる広さ (cm)
		float Power = 1.f;             // 0..1 (ブロアーのレベル)
	};
	void Advance(float DeltaSeconds, const FState& State);
	// 風だけをすぐ止める (道具を持ち替えたとき)。舞っているほこりは、そのまま消えていく
	void Cut() { Flow = 0.f; }

protected:
	virtual void BeginPlay() override;

private:
	struct FMote
	{
		FVector Pos, Vel;
		FVector Base = FVector::ZeroVector, Up = FVector::UpVector;   // 出た所の面 (この下へはもぐらない)
		float Age = 0.f, Life = 0.f;   // Life 0 = 空き
		float Size = 0.f, Grow = 0.f, Alpha = 0.f, Roll = 0.f, Spin = 0.f, Tone = 1.f;
		int32 Kind = 0;                // 0..3 = ほこり、4 = 紙くず
	};
	static constexpr int32 NumDust = 72;
	static constexpr int32 NumBits = 96;

	void SpawnDust(const FState& State, const FVector& Out);
	void SpawnBit(const FState& State, const FVector& Out, bool bInStream);
	void Draw(const FVector& Camera);

	UPROPERTY() TObjectPtr<UStaticMesh> QuadMesh;
	UPROPERTY() TObjectPtr<UStaticMesh> ConeMesh;
	UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> Motes;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Stream[2];
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> StreamMat[2];

	TArray<FMote> Dust, Bits;
	FRandomStream Rng{ 4711 };
	float Flow = 0.f;        // 風の強さ (なめらかに出て、止まる)
	float DustDebt = 0.f, BitDebt = 0.f, StreamDebt = 0.f;
	FVector LastEnd = FVector::ZeroVector;
	bool bDrawn = false;
	TArray<FTransform> At;
};
