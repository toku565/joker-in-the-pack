#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "JIPInvitation.generated.h"

class UPointLightComponent;
class UStaticMeshComponent;

/**
 * 「次のステージへの招待状」。山の中央の、床に置いてある。山を掘り下げていくと出てくる。
 * ステージはまだ無いので、近づくと「準備中」のメッセージが出るだけ。
 */
UCLASS()
class JOKERINTHEPACK_API AJIPInvitation : public AActor
{
	GENERATED_BODY()

public:
	AJIPInvitation();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	UPROPERTY() TObjectPtr<USceneComponent> Root;
	UPROPERTY() TObjectPtr<UPointLightComponent> Glow;
	float Cooldown = 0.f;
};
