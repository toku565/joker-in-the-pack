#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Core/JIPCoreTypes.h"
#include "JIPDiscardTray.generated.h"

class UStaticMeshComponent;
class UTextRenderComponent;
class UPointLightComponent;
class UInstancedStaticMeshComponent;
class UStaticMesh;
class UMaterialInterface;

/**
 * ディスカードトレイ (カードの投入口)。ラン開始時に置かれている唯一の装置。
 * 近くで Q を押すと所持カードをすべて投入し、その場でチップが払い出される。
 */
UCLASS()
class JOKERINTHEPACK_API AJIPDiscardTray : public AActor
{
	GENERATED_BODY()

public:
	AJIPDiscardTray();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	bool IsInReach(const FVector& Location) const;
	bool HitsTop(const FVector& Start, const FVector& End) const;
	// 納品口 (コンベアの終点・飛んでくるカードの目標)
	FVector GetDeliveryPoint() const;

	// 払い出しの演出
	void PlayPayout(int64 Cents);
	// 納品ボックスの上に報酬の文字をポップさせる (ふわっと上がって消える)
	// Color: 機械・コンベアの納品と、投げた・手持ちの納品で色を変えて区別する。HeightOffset: 同時に出る文字が重ならないようにずらす (cm)
	void PopReward(const FString& Text, const FColor& Color = FColor(255, 215, 90), float HeightOffset = 0.f);

	// 所持カードを手元からトレイへまとめて流し込む演出。
	// 枚数が多くても見せるのは最大 MaxFlyCards 枚で、全体は約 FlowSeconds 秒で流し込みきる
	void PlayDeposit(const FVector& From, const FVector& FromRight, const TArray<jip::Card>& Sample, UStaticMesh* CardMesh, UMaterialInterface* CardMaterial);

	UPROPERTY(EditAnywhere, Category = "Tray")
	int32 MaxFlyCards = 90;

	UPROPERTY(EditAnywhere, Category = "Tray")
	float FlowSeconds = 0.7f;

	UPROPERTY(EditAnywhere, Category = "Tray")
	float FlightSeconds = 0.32f;

	UPROPERTY(EditAnywhere, Category = "Tray")
	float ReachRadius = 230.f;

protected:
	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Table;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Tray;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Slot;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPointLightComponent> Glow;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> FlyCards;

private:
	float PulseTime = 0.f;

	struct FPopup
	{
		TObjectPtr<UTextRenderComponent> Text;
		float Age = 0.f;
		float Offset = 0.f;
	};
	TArray<FPopup> Popups;
	void TickPopups(float DeltaSeconds);

	struct FFlyCard
	{
		FVector Start;
		FVector Ctrl;
		FQuat StartRot;
		float Delay = 0.f;
	};
	TArray<FFlyCard> Flying;
	float FlyTime = 0.f;
	void TickDeposit(float DeltaSeconds);
};
