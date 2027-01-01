#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "JIPSaveGame.generated.h"

// ステージ × 難易度ごとの自己ベスト (Steam リーダーボードは M5 で接続)
USTRUCT()
struct FJIPRecord
{
	GENERATED_BODY()

	// スピード部門: 全ジョーカー発見までの秒数。-1 = 記録なし
	UPROPERTY() float BestSpeedSeconds = -1.f;

	// チップ部門: ラン終了時の最終チップ (セント)
	UPROPERTY() int64 BestChipsCents = -1;

	// チップ同点のときはプレイ時間が短い方が上
	UPROPERTY() float BestChipsPlaySeconds = 0.f;
};

// クロスヘア (照準) の見た目。一時停止メニューで変更できる
USTRUCT()
struct FJIPCrosshair
{
	GENERATED_BODY()

	// 0=点 1=十字 2=十字+点 3=円 4=円+点 5=T字
	UPROPERTY() int32 Style = 2;
	// 色のプリセット番号 (JIPHUD の CrosshairColors)
	UPROPERTY() int32 ColorIndex = 0;
	UPROPERTY() float Opacity = 0.9f;
	UPROPERTY() float Size = 8.f;      // 線の長さ (1080p 基準 px)
	UPROPERTY() float Thickness = 2.f;
	UPROPERTY() float Gap = 3.f;       // 中心からのすき間
	UPROPERTY() bool bOutline = true;
};

// オプション画面 (T キー) の設定。画面・色合い・描画
USTRUCT()
struct FJIPOptions
{
	GENERATED_BODY()

	// ---- サウンド ----
	UPROPERTY() float MasterVolume = 0.9f;
	UPROPERTY() float MusicVolume = 0.55f;
	UPROPERTY() float SfxVolume = 1.f;
	UPROPERTY() float AmbientVolume = 0.6f;

	// ---- 操作 ----
	UPROPERTY() float MouseSens = 1.f;
	UPROPERTY() bool bInvertX = false;
	UPROPERTY() bool bInvertY = false;
	UPROPERTY() bool bToggleSprint = false;   // false = 押している間だけ走る
	UPROPERTY() bool bToggleCrouch = false;
	// 行動ごとのキー (JIPInput の EJIPAction の順。空 = 初期のキー)
	UPROPERTY() TArray<FName> Keys;

	// ---- HUD ----
	UPROPERTY() bool bHideHud = false;       // 保存はしない (起動するとまた出る)
	UPROPERTY() float HudScale = 1.f;
	UPROPERTY() bool bShowHotbar = true;     // ホットバーとゲージ
	UPROPERTY() bool bShowHelp = true;       // 右側のコマンド一覧

	// ---- ゲームプレイ ----
	UPROPERTY() bool bShowMissions = true;   // 左上のミッションカード
	UPROPERTY() bool bShowHints = true;      // 1回きりのヒント

	// ---- 言語 ----
	UPROPERTY() int32 Language = -1;         // -1 = まだ選んでいない (初回は選ぶ画面を出す) / 0 = 日本語 / 1 = English / 2 = 简体中文

	// ---- 画面 ----
	// 画面の設定を一度でも変えたら true。false の間は起動時にウィンドウの大きさなどを触らない
	UPROPERTY() bool bDisplayCustomized = false;
	UPROPERTY() int32 WindowMode = 0;        // 0=ウィンドウ 1=ボーダーレス全画面 2=全画面
	UPROPERTY() int32 ResolutionIndex = 2;   // JIPOptions::Resolutions の番号
	UPROPERTY() float ResolutionScale = 100.f; // 描画解像度の割合 (%)
	UPROPERTY() bool bVSync = true;          // 初期値は ON (OFF だと fps は高くても画面の書き換えと合わず、動きがガタついて見える)
	UPROPERTY() int32 FpsLimitIndex = 0;     // JIPOptions::FpsLimits の番号 (0 = 無制限)

	// ---- 色合い ----
	UPROPERTY() float Brightness = -0.1f;    // 露出の補正 (EV)。以前の -0.6 は薄暗かった
	UPROPERTY() float Warmth = 5300.f;       // 色温度 (K)。小さいほど青く、大きいほど黄色く。照明が暖色なので 6500 では黄色みが強かった
	UPROPERTY() float Saturation = 1.f;
	UPROPERTY() float Contrast = 1.f;
	UPROPERTY() float Vignette = 0.45f;
	UPROPERTY() float Bloom = 0.7f;
	UPROPERTY() float FilmGrain = 0.08f;

	// ---- 描画 ----
	// 既定値は「最軽量」(品質プリセット Low)。重さを気にせず見た目を上げたい人は、オプションで上げる
	UPROPERTY() int32 QualityPreset = 0;     // 0=Low 1=Medium 2=High 3=Ultra
	UPROPERTY() int32 ShadowQuality = 1;     // 0=なし 1=低 2=中 3=高
	UPROPERTY() float CardShadowRange = 200.f; // カードが影を落とす範囲 (cm)
	UPROPERTY() int32 CardLayers = 2;        // 表面の下に敷くカードの層の数
	UPROPERTY() float CardRangeFront = 800.f; // 前方でカードを描く距離 (cm)。最大 (4000) = 全部。外側は山のメッシュだけ
	UPROPERTY() float CardRangeBack = 400.f;  // 背後でカードを描く距離 (cm)
	UPROPERTY() float MaxCards = 40000.f;     // 地上のカードの上限。超えると、カードを描く距離を自動で縮める
	UPROPERTY() int32 AntiAliasing = 0;      // 0=FXAA 1=なし 2=TSR
	UPROPERTY() int32 GlobalIllumination = 0; // 1=Lumen 0=なし
	UPROPERTY() int32 Reflections = 1;       // 0=Lumen 1=画面空間 2=なし
	UPROPERTY() bool bVolumetricFog = false;
	UPROPERTY() int32 Anisotropy = 0;        // 0=4x 1=8x 2=16x
	// 描画の既定値を最軽量にした版 (これより古いセーブは、描画の項目を最軽量に直す)
	UPROPERTY() int32 GraphicsRev = 0;

	// ゲームプレイ（旧プロフィールは初期値のまま）
	UPROPERTY() bool bScreenShake = true;
	UPROPERTY() bool bReduceFlashing = false;
};

UCLASS()
class JOKERINTHEPACK_API UJIPSaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	UPROPERTY() int32 SaveVersion = 2;   // 2: 垂直同期の初期値を ON にした (古いセーブも1回だけ ON にする)

	// キー: "Casino/Normal"
	UPROPERTY() TMap<FString, FJIPRecord> Records;

	// 図鑑: 一度でも見つけたジョーカー
	UPROPERTY() TArray<int32> CodexJokers;

	UPROPERTY() FJIPCrosshair Crosshair;

	UPROPERTY() FJIPOptions Options;

	// ポーカー役を作った回数 (通算)。添字 = jip::EHand の番号 (1 = ツーペア .. 8 = ロイヤルフラッシュ)
	UPROPERTY() TArray<int32> HandCounts;

	// 解除した実績 (JIPAchievements の Api 名)
	UPROPERTY() TArray<FName> Achievements;

	// 見せたヒント (ビットごと。プロフィールに残る = 1回きり)
	UPROPERTY() int32 SeenHints = 0;

	// 納品 (Q) のとき右手のスタックのカードも一緒に流し込む
	UPROPERTY() bool bDepositHandCards = false;

	static const TCHAR* SlotName() { return TEXT("JIPProfile"); }
	static UJIPSaveGame* LoadOrCreate();
	bool Save();
	bool IsWriteBlocked() const { return bWriteBlocked; }
	bool TakeSaveFailure();

private:
	// この起動中だけの状態。プロフィールには保存しない
	bool bWriteBlocked = false;
	bool bCanReplace = false;
	bool bSaveFailure = false;
};
