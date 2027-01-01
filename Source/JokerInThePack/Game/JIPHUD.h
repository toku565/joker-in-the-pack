#pragma once

#include "CoreMinimal.h"
#include "Core/JIPCoreTypes.h"
#include "GameFramework/HUD.h"
#include "InputCoreTypes.h"
#include "Game/JIPSaveGame.h"
#include "Fonts/SlateFontInfo.h"
#include "JIPHUD.generated.h"

class UTexture2D;
class UFont;
class AJIPGameMode;
class AJIPMachine;
enum class EJIPAction : uint8;

/**
 * 画面表示 (Canvas で描く仮UI。本番は M5 で UMG に作り直す)。UI 文言は英語 (海外向け)。
 *
 *  右上: チップ・残りカード・毎分の稼ぎ・プレイ時間・ジョーカー数・電力、その下に有効なジョーカー
 *  中央下: ホットバー / その上: 所持ゲージとスタミナ
 *  右下: 右手のスタック / 左下: 左手の道具
 *  左上: 配信者の顔出し枠のため空けておく
 */
UCLASS()
class JOKERINTHEPACK_API AJIPHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void BeginPlay() override;
	virtual void DrawHUD() override;

	static FString CardName(const jip::Card& C);

	// 一時停止メニュー (クロスヘア設定) の操作
	void MenuMove(int32 Delta);
	void MenuChange(int32 Delta);
	static constexpr int32 NumCrosshairColors = 8;
	static constexpr int32 NumCrosshairStyles = 6;
	static constexpr int32 NumMenuItems = 8;

	// ---- タイトル・一時停止メニュー (キーとマウスで操作) ----
	void UiNav(int32 Dir);           // 上下 (確認ダイアログでは左右も)
	void UiAdjust(int32 Dir);        // 左右
	void UiConfirm();                // Enter
	void UiBack();                   // Esc
	void UiMouse(bool bPressed);     // マウス (毎フレーム呼ぶ。bPressed = クリックした瞬間)
	void DebugSetUi(int32 Screen);   // 見た目の確認用
	enum class EUi : uint8 { None, TitleLanguage, TitleMain, TitleQuit, TitleRanking, PauseMain, PauseCrosshair, PauseConfirmTitle, PauseConfirmQuit, TitleNewConfirm, TitleNewSize };
	EUi GetUi() const { return Ui; }

	// ---- スキルツリー画面 ----
	void TreeMove(int32 DX, int32 DY);
	bool IsTreeAnimating() const { return bTreeFlying; }
	int32 GetTreeSelection() const { return TreeSel; }      // 選択中のスキル (jip::ESkill の番号)
	int32 GetTreeSkillUnderMouse() const;                   // マウスの下のスキル (なければ -1)
	void ResetTreeCursor();

	// ---- オプション画面 (T キー) ----
	void OptionsMove(int32 Delta);          // 項目の選択を上下に動かす
	void OptionsChange(int32 Delta);        // 選んだ項目の値を変える
	void OptionsTab(int32 Delta);           // タブを切り替える
	void OptionsResetTab();                 // 今のタブを初期値に戻す
	void OptionsMouse(bool bPressed, bool bHeld);
	bool OptionsSelectedIsSlider() const;
	// キー割り当て: Enter かクリックで受け付け状態にして、次に押したキーを割り当てる
	bool IsCapturingKey() const { return OptCaptureItem >= 0; }
	void OptionsActivate();
	void OptionsCaptureKey(const FKey& Key);
	void OptionsCancelCapture();
	void OptionsCycleCandidate(int32 Dir);
	void OptionsConfirmCandidate();
	void OptionsWheel(int32 Dir);  // 選んでいる項目がスライダーか (押し続けで連続して変える)

private:
	UPROPERTY(Transient) TObjectPtr<UTexture2D> Atlas;

	float S = 1.f;     // 1080p 基準の拡大率
	int32 MenuIndex = 0;
	FJIPCrosshair* GetCrosshair() const;
	void DrawCrosshairShape(float CX, float CY, const FJIPCrosshair& X);
	void HudLine(float X1, float Y1, float X2, float Y2, const FLinearColor& Color, float Thickness);
	float SmoothFps = 60.f;

	// チップの表示 (実際の額に向かって数字が順に増えていく)
	double ShownChips = 0.0;
	int64 LastTargetChips = 0;
	double RollRate = 0.0;
	double LastTickChips = 0.0;
	float TickCooldown = 0.f;
	void UpdateShownChips(float Dt);

	// スキルツリー画面の当たり判定 (最後に描いたときの位置)
	struct FTreeHit { int32 Skill; float X, Y, W, H; };
	TArray<FTreeHit> TreeHits;
	int32 TreeSel = 0;
	FVector2D LastMouse = FVector2D(-1.0, -1.0);
	void DrawTree();
	// スキルのアイコン (線と箱だけの簡単な絵)。CX, CY = 中心、Size = 一辺 (px)
	void DrawSkillIcon(int32 Skill, float CX, float CY, float Size, const FLinearColor& Col);
	// 開放済みのスキルのアイコンのまわりに、ふわっと光る輪を描く。Flash = 開放した直後の演出 (0..1、1 = 開放した瞬間)
	void DrawSkillGlow(float CX, float CY, float Size, const FLinearColor& Col, float Pulse, float Flash);
	void FillDisc(float CX, float CY, float R, const FLinearColor& Col);
	TArray<int32> TreePrevLevels;     // 前のフレームのスキルのレベル (開放した瞬間を見つける)
	TArray<double> TreeFlashStart;    // スキルを開放した時刻 (実時間)
	// 最初の「手札4枚」を開放した瞬間の演出 (カードが木の位置へ飛び、ツリーが左から広がる)
	bool bTreeLonePrev = false;       // 直前のフレームは、手札4枚だけの画面だった
	bool bTreeFlying = false;
	double TreeIntroStart = -100.0;
	FVector4 TreeLoneRect = FVector4(0, 0, 0, 0);   // 手札4枚だけの画面での、カードの位置 (X, Y, W, H)

public:
	// H: 右中央のコマンド一覧を出す・隠す
	void ToggleHelp();

private:

	// オプション画面
	struct FOptHit { int32 Item; int32 RowInTab; float X, Y, W, H; float ValueX, ValueW; float TrackX, TrackW; };
	struct FOptRect { int32 Id; float X, Y, W, H; };
	TArray<FOptHit> OptRowHits;
	TArray<FOptRect> OptTabHits;
	FOptRect OptResetHit = { 0, 0.f, 0.f, 0.f, 0.f };
	FOptRect OptCloseHit = { 0, 0.f, 0.f, 0.f, 0.f };
	int32 OptTab = 0;
	int32 OptSel = 0;
	int32 OptDragItem = -1;
	int32 OptCaptureItem = -1;   // キーの割り当て待ちの項目 (-1 = 待っていない)
	FKey OptCandidate;
	int32 OptScroll = 0;         // 項目が画面に収まらないときの、先頭の行
	FVector2D OptLastMouse = FVector2D(-1.0, -1.0);
	void DrawOptions();
	TArray<int32> OptionsItemsInTab(int32 Tab) const;
	void OptionsApplied(int32 ItemIndex);

	static FSlateFontInfo SharpFont(const UFont* Font, float Scale);
	void SharpSize(const FString& Str, float& OutW, float& OutH, const UFont* Font, float Scale) const;
	void SharpText(const FString& Str, const FLinearColor& Color, float X, float Y, const UFont* Font, float Scale);
	float SteadyPower(float Now);
	float PowerShown = 0.f, PowerPeak = 0.f;
	double PowerUntil = 0.0;
	void Label(const FString& Str, float X, float Y, const FLinearColor& Color, UFont* Font, float Scale = 1.f, int32 Align = 0, float MaxWidth = 0.f, float MaxHeight = 0.f, bool bTranslate = true);
	void Box(float X, float Y, float W, float H, const FLinearColor& Color);
	void Frame(float X, float Y, float W, float H, const FLinearColor& Color, float Thickness = 2.f);
	void DrawCard(const jip::Card& C, float X, float Y, float W, bool bFaceUp = true);

	bool UsesGamepad() const;
	bool bReduceFlashing = false;
	FString ActionKey(const AJIPGameMode* GM, EJIPAction Action) const;
	FString Controls(const AJIPGameMode* GM, const FString& Text) const;
	FString MachineStatus(const AJIPGameMode* GM, const AJIPMachine* Machine) const;
	void DrawCollectorRange(float Y);
	void DrawStats();
	void DrawHotbarAndGauges(float Slot, float Desired, float HintScale, float MaxPromptWidth);
	float CenterWidth = 0.f;
	float NoticeX = 0.f;
	float NoticeWidth = 0.f;
	void DrawStack();
	void DrawBuildInfo(float HintScale);
	void DrawMoveDemolishInfo();
	float StatsBottom = 0.f;
	void DrawTrayInfo();
	TArray<FString> WrapLines(const FString& Text, UFont* Font, float Scale, float Width) const;
	void DrawMissionCard();
	// 文字の大きさの倍率 (ゲーム中の HUD は大きめ。メニュー画面は 1)
	float TextBoost = 1.f;
	void DrawCommandHelp(float HandScale);
	void DrawJokerReveal();
	void DrawHandReveal();
	// ゲーム中の文字の後ろに、半透明の黒い帯を敷く (背景が明るくても読めるように)
	bool bLabelBg = false;
	void DrawLeftHand();
	void DrawCrosshair(float HintScale);
	void DrawToasts(float Desired);
	void DrawSaveNotices(AJIPGameMode* GM, float Dt);
	void DrawSeer();
	void DrawCodex();
	void DrawJokerInspect();
	void DrawPause();
	void DrawCrosshairPanel();
	void DrawTitle();
	void DrawLoading();
	void DrawUiDialog(const FString& Title, const FString& Body);
	void DrawUiButton(int32 Index, const FString& Text, bool bEnabled, float X, float Y, float W, float H, UFont* Font, float Scale, int32 Align);
	struct FUiItem { FString Label; bool bEnabled = true; };
	struct FUiHit { int32 Index; float X, Y, W, H; };
	EUi Ui = EUi::None;
	int32 UiSel = 0;
	int32 RankCat = 0;        // ランキング画面: 見ている部門
	int32 RankPeriod = 3;     // 期間 (0 日間 / 1 週間 / 2 月間 / 3 総合)
	int32 RankSize = 1;       // 山の大きさ (0 = 200万 / 1 = 2000万 / 2 = 2億)
	double RankLastReq = -100.0;
	void DrawRanking();
	uint8 UiPhase = 255;   // EJIPPhase の番号
	bool bUiPhaseInit = false;
	FVector2D UiLastMouse = FVector2D(-1.0, -1.0);
	TArray<FUiHit> UiHits;
	void UiSyncPhase();
	void UiItems(TArray<FUiItem>& Out) const;
	void UiActivate(int32 Index);
	void DrawResults();
	void DrawDebug();
};
