#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "JIPPlayerController.generated.h"

/**
 * 入力。M0/M1 ではキーを直接読む (アセット不要で壊れにくいため)。
 * キー割り当ての変更は M5 で Enhanced Input に移す。
 *
 *  WASD 移動 / Shift ダッシュ / Ctrl しゃがむ / Space ジャンプ
 *  右クリック長押し 掘る・かき分ける / 左クリック・E 拾う (長押しで連続) / F めくる
 *  Q 所持カードを降ろす (ディスカードトレイの近くで) / R 装置を置く (M3)
 *  1〜9・ホイール ホットバー / Tab スキルツリー (マウスで開放) / X ジョーカー図鑑 / P・Esc 一時停止 (Enter で撤収)
 *  B ベンチマーク / F3 デバッグ表示 / F5 ランをやり直す
 */
UCLASS()
class JOKERINTHEPACK_API AJIPPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	AJIPPlayerController();

	virtual void BeginPlay() override;
	virtual void PlayerTick(float DeltaTime) override;

	UPROPERTY(EditAnywhere, Category = "Input")
	float MouseSensitivity = 1.0f;

	bool IsDebugVisible() const { return bShowDebug; }
	void SetDebugVisible(bool bVisible) { bShowDebug = bVisible; }

	// スキルツリー画面を開いている間はマウスカーソルを出す
	void SetTreeOpen(bool bOpen);
	EMouseLockMode WantedCursorLock() const;

private:
	bool bShowDebug = false;
	bool bTreeCursor = false;
	EMouseLockMode TreeCursorLock = EMouseLockMode::LockAlways;   // メニュー中のカーソルの閉じ込め方 (ウィンドウ・ボーダーレスは出られる)
	bool bSprintToggled = false;
	bool bCrouchToggled = false;
	float PickRepeat = 0.f;
	double InspectClickTime = -1.0;   // 建設中: スロットマシンを左クリックした時刻 (短く押して離したら拡大表示。長押しは回転)
	float OptRepeat = 0.f; // オプション画面で左右キーを押し続けたときの連続入力
};
