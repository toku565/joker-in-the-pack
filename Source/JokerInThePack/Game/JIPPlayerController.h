#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "JIPPlayerController.generated.h"

// プレイ中のキー割り当てと、画面ごとの固定操作を振り分ける。
UCLASS()
class JOKERINTHEPACK_API AJIPPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	AJIPPlayerController();

	virtual void BeginPlay() override;
	virtual void FlushPressedKeys() override;
	virtual bool InputKey(const FInputKeyEventArgs& Params) override;
	bool UsesGamepad() const { return bUsingGamepad; }
	virtual void PlayerTick(float DeltaTime) override;

	UPROPERTY(EditAnywhere, Category = "Input")
	float MouseSensitivity = 1.0f;

	bool IsDebugVisible() const { return bShowDebug; }
	void SetDebugVisible(bool bVisible) { bShowDebug = bVisible; }

	// スキルツリー画面を開いている間はマウスカーソルを出す
	void SetTreeOpen(bool bOpen);
	EMouseLockMode WantedCursorLock() const;

private:
	bool bUsingGamepad = false;
	FVector2D LastCursor = FVector2D(-1., -1.);
	bool bShowDebug = false;
	bool bTreeCursor = false;
	EMouseLockMode TreeCursorLock = EMouseLockMode::LockAlways;   // メニュー中のカーソルの閉じ込め方 (ウィンドウ・ボーダーレスは出られる)
	bool bSprintToggled = false;
	bool bCrouchToggled = false;
	bool bPicking = false;
	int32 UseSlot = INDEX_NONE;
	float PickRepeat = 0.f;
	double InspectMouseTime = -1.0;
	double InspectTriggerTime = -1.0;
	bool bKeysFlushed = false;
	int32 OptionStep(float DeltaTime, bool bCapture, bool bSlider);
	FKey OptRepeatKey;
	int32 OptDirection = 0;
	bool bRepeatCapture = false;
	float OptRepeat = 0.f; // オプション画面で左右キーを押し続けたときの連続入力
};
