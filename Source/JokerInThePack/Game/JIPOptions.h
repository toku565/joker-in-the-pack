// Joker in the Pack - オプション画面 (T キー) の項目定義
//
// 設定の実体は FJIPOptions (JIPSaveGame.h。セーブに入る)。ここでは画面に並べる項目と、プリセット・初期値だけを持つ。
// 反映 (ポストプロセス・cvar・ウィンドウ) は AJIPGameMode::ApplyOptions が行う。
#pragma once

#include "CoreMinimal.h"
#include "Game/JIPSaveGame.h"

namespace JIPOptions
{
	enum class EKind : uint8 { Choice, Slider, Toggle, Key };

	enum ETab : int32 { TabDisplay = 0, TabColor, TabGraphics, TabSound, TabControls, TabKeys, TabHud, TabGameplay, NumTabs };
	// 画面に並べるタブの順 (ETab の値)
	extern const int32 TabOrder[NumTabs];

	struct FItem
	{
		int32 Tab = 0;
		const TCHAR* NameEn = TEXT("");
		const TCHAR* NameJa = TEXT("");
		EKind Kind = EKind::Choice;
		// Slider: 範囲と刻み。表示は Value * DispScale を Decimals 桁で出し、Unit を後ろに付ける
		float Min = 0.f, Max = 1.f, Step = 0.1f;
		float DispScale = 1.f;
		int32 Decimals = 1;
		const TCHAR* Unit = TEXT("");
		// Slider: 最大値のときに数字の代わりに出す言葉 (例: 「すべて」)
		const TCHAR* MaxTextEn = nullptr;
		const TCHAR* MaxTextJa = nullptr;
		// Choice: 選択肢 (英語, 日本語)。Toggle は Off / On を自動で使う
		TArray<TPair<const TCHAR*, const TCHAR*>> Choices;
		// 値の取得と設定 (Choice は選択肢の番号、Toggle は 0/1)
		// (std::function は TArray の移動で壊れるので、キャプチャの無い関数ポインタにする)
		float (*Get)(const FJIPOptions&) = nullptr;
		void (*Set)(FJIPOptions&, float) = nullptr;
		// 画面サイズ・ウィンドウ設定を変える項目 (反映にウィンドウの更新が要る)
		bool bDisplay = false;
		// Key: 行動の番号 (EJIPAction)
		int32 Action = -1;
		// 説明 (選択中に下に出す)
		const TCHAR* HintEn = TEXT("");
		const TCHAR* HintJa = TEXT("");
	};

	const TArray<FItem>& Items();
	FString TabName(int32 Tab, bool bJapanese);

	// 解像度の候補
	extern const FIntPoint Resolutions[];
	extern const int32 NumResolutions;
	extern const float FpsLimits[];
	extern const int32 NumFpsLimits;

	// 値の表示用の文字列
	FString ValueText(const FItem& Item, const FJIPOptions& O, bool bJapanese);
	// 値を Delta 段階動かす (Choice は循環、Slider は範囲内)
	void Step(const FItem& Item, FJIPOptions& O, int32 Delta);
	// スライダーを 0..1 の位置で設定
	void SetSliderNormalized(const FItem& Item, FJIPOptions& O, float T01);
	float GetNormalized(const FItem& Item, const FJIPOptions& O);

	// 品質プリセット (0=Low 1=Medium 2=High 3=Ultra) を描画の項目に反映する
	void ApplyPreset(FJIPOptions& O, int32 Preset);
	// そのタブの項目を初期値に戻す
	void ResetTab(FJIPOptions& O, int32 Tab);
}
