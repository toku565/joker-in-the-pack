#include "Game/JIPHUD.h"
#include "RenderUtils.h"
#include "Game/JIPOptions.h"
#include "Misc/App.h"
#include "Misc/ScopeExit.h"

#include "Cards/JIPCardField.h"
#include "Core/JIPRules.h"
#include "Camera/PlayerCameraManager.h"
#include "CanvasItem.h"
#include "EngineFontServices.h"
#include "Fonts/FontMeasure.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Core/JIPSkills.h"
#include "Game/JIPAudio.h"
#include "Game/JIPRanking.h"
#include "Game/JIPSteam.h"
#include "Game/JIPCharacter.h"
#include "Game/JIPDiscardTray.h"
#include "Game/JIPFormat.h"
#include "Game/JIPGameMode.h"
#include "Game/JIPInput.h"
#include "Game/JIPLocalize.h"
#include "Game/JIPMachine.h"
#include "Game/JIPPlayerController.h"
#include "Game/JIPSaveGame.h"

// 日本語の文字列 (TEXT("…")) を正しく読めているか確かめる
static_assert(sizeof("あ") == 4, "Source files must be compiled as UTF-8");

// 英語 / 日本語 (システムの言語で切り替え)
#define JIP_TR(En, Ja) (jip::IsJapanese() ? TEXT(Ja) : TEXT(En))

namespace
{
	static const TCHAR* HandJa[9] = { TEXT(""), TEXT("ツーペア"), TEXT("スリーカード"), TEXT("ストレート"), TEXT("フラッシュ"), TEXT("フルハウス"), TEXT("フォーカード"), TEXT("ストレートフラッシュ"), TEXT("ロイヤルフラッシュ") };
	static const TCHAR* RarJa[4] = { TEXT("コモン"), TEXT("アンコモン"), TEXT("レア"), TEXT("レジェンダリー") };
	FString HudRarity(jip::ERarity Value)
	{
		return jip::IsJapanese() ? FString(RarJa[static_cast<int32>(Value)]) : FString(UTF8_TO_TCHAR(jip::RarityName(Value)));
	}

	FString RunName(const jip::RunSetup& Setup)
	{
		if (!jip::IsJapanese())
		{
			return FString::Printf(TEXT("%s / %s"), UTF8_TO_TCHAR(jip::GetStage(Setup.Stage).Name), UTF8_TO_TCHAR(jip::GetDifficulty(Setup.Difficulty).Name));
		}
		static const TCHAR* Stages[] = { TEXT("アパート"), TEXT("カジノ"), TEXT("工場"), TEXT("九龍") };
		static const TCHAR* Levels[] = { TEXT("かんたん"), TEXT("ふつう"), TEXT("難しい"), TEXT("超難関") };
		return FString::Printf(TEXT("%s / %s"), Stages[FMath::Clamp(static_cast<int32>(Setup.Stage), 0, 3)], Levels[FMath::Clamp(static_cast<int32>(Setup.Difficulty), 0, 3)]);
	}

	const TCHAR* HUDAtlasPath = TEXT("/Game/JokerInThePack/Textures/T_CardAtlas.T_CardAtlas");

	const FLinearColor HudGold(1.f, 0.82f, 0.35f);
	const FLinearColor HudDim(0.65f, 0.65f, 0.7f);
	const FLinearColor HudPanelBg(0.f, 0.f, 0.f, 0.82f);

	struct FCrosshairColor { FLinearColor Color; const TCHAR* En; const TCHAR* Ja; };
	const FCrosshairColor CrosshairColors[AJIPHUD::NumCrosshairColors] = {
		{ FLinearColor(1.f, 1.f, 1.f), TEXT("White"), TEXT("白") },
		{ FLinearColor(0.3f, 1.f, 0.3f), TEXT("Green"), TEXT("緑") },
		{ FLinearColor(1.f, 0.95f, 0.2f), TEXT("Yellow"), TEXT("黄") },
		{ FLinearColor(0.2f, 0.95f, 1.f), TEXT("Cyan"), TEXT("水色") },
		{ FLinearColor(1.f, 0.3f, 0.9f), TEXT("Pink"), TEXT("ピンク") },
		{ FLinearColor(1.f, 0.25f, 0.2f), TEXT("Red"), TEXT("赤") },
		{ FLinearColor(1.f, 0.6f, 0.1f), TEXT("Orange"), TEXT("橙") },
		{ FLinearColor(1.f, 0.82f, 0.35f), TEXT("Gold"), TEXT("金") },
	};
	const TCHAR* CrosshairStyleNames[AJIPHUD::NumCrosshairStyles] = {
		TEXT("Dot"), TEXT("Cross"), TEXT("Cross + Dot"), TEXT("Circle"), TEXT("Circle + Dot"), TEXT("T"),
	};

	FLinearColor RarityColor(jip::ERarity R)
	{
		switch (R)
		{
		case jip::ERarity::Uncommon: return FLinearColor(0.4f, 0.9f, 1.f);
		case jip::ERarity::Rare: return FLinearColor(0.9f, 0.5f, 1.f);
		case jip::ERarity::Legendary: return FLinearColor(1.f, 0.75f, 0.1f);
		default: return FLinearColor(0.9f, 0.9f, 0.95f);
		}
	}
}

using JIPFormat::Money;
using JIPFormat::Clock;
using JIPFormat::Num;

bool AJIPHUD::UsesGamepad() const
{
	const AJIPPlayerController* PC = Cast<AJIPPlayerController>(GetOwningPlayerController());
	return PC && PC->UsesGamepad();
}

FString AJIPHUD::ActionKey(const AJIPGameMode* GM, EJIPAction Action) const
{
	if (UsesGamepad())
	{
		switch (Action)
		{
		case EJIPAction::Pick: return TEXT("LT");
		case EJIPAction::Flip:
		case EJIPAction::ConveyorLen: return TEXT("Y");
		case EJIPAction::Interact: return TEXT("X");
		case EJIPAction::Demolish: return TEXT("B");
		case EJIPAction::SkillTree: return TEXT("View");
		case EJIPAction::Pause: return TEXT("Start");
		case EJIPAction::Codex: return JIP_TR("D-Up", "十字上");
		case EJIPAction::Help: return JIP_TR("D-Down", "十字下");
		case EJIPAction::BuildCycle: return JIP_TR("D-Left", "十字左");
		case EJIPAction::TogglePower: return JIP_TR("D-Right", "十字右");
		default: return TEXT("LB/RB");
		}
	}
	return JIPInput::KeyText(GM->GetSave() ? JIPInput::GetKey(GM->GetSave()->Options, Action) : JIPInput::DefaultKey(Action));
}

// 訳してから一度だけ差し込む。Q と G を交換した場合も再置換しない
FString AJIPHUD::Controls(const AJIPGameMode* GM, const FString& Text) const
{
	const FString Source = JIPLoc::Localize(Text);
	if (!Source.Contains(TEXT("["))) { return Source; }
	struct FBinding { const TCHAR* Token; EJIPAction Action; };
	static const FBinding Bindings[] = {
		{ TEXT("Q"), EJIPAction::Interact }, { TEXT("G"), EJIPAction::TogglePower }, { TEXT("R"), EJIPAction::BuildCycle },
		{ TEXT("V"), EJIPAction::Demolish }, { TEXT("C"), EJIPAction::ConveyorLen }, { TEXT("E"), EJIPAction::Pick },
		{ TEXT("F"), EJIPAction::Flip }, { TEXT("Tab"), EJIPAction::SkillTree }, { TEXT("X"), EJIPAction::Codex },
		{ TEXT("2"), EJIPAction::Hotbar2 }, { TEXT("3"), EJIPAction::Hotbar3 }, { TEXT("4"), EJIPAction::Hotbar4 }, { TEXT("5"), EJIPAction::Hotbar5 }
	};
	FString Result;
	int32 Pos = 0;
	while (Pos < Source.Len())
	{
		const int32 Open = Source.Find(TEXT("["), ESearchCase::CaseSensitive, ESearchDir::FromStart, Pos);
		if (Open == INDEX_NONE) { break; }
		const int32 Close = Source.Find(TEXT("]"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Open + 1);
		if (Close == INDEX_NONE) { break; }
		Result += Source.Mid(Pos, Open - Pos + 1);
		FString Token = Source.Mid(Open + 1, Close - Open - 1);
		if (Token == TEXT("RMB")) { Token = UsesGamepad() ? TEXT("RT") : JIPLoc::Localize(JIP_TR("RMB", "右クリック")); }
		else if (Token == TEXT("LMB")) { Token = UsesGamepad() ? TEXT("LT") : JIPLoc::Localize(JIP_TR("LMB", "左クリック")); }
		else
		{
			for (const FBinding& Binding : Bindings)
			{
				if (Token == Binding.Token) { Token = ActionKey(GM, Binding.Action); break; }
			}
		}
		Result += Token;
		Result.AppendChar(TEXT(']'));
		Pos = Close + 1;
	}
	return Result + Source.Mid(Pos);
}

void AJIPHUD::BeginPlay()
{
	Super::BeginPlay();
	Atlas = LoadObject<UTexture2D>(nullptr, HUDAtlasPath);
}

FString AJIPHUD::CardName(const jip::Card& C)
{
	if (C.IsJoker()) { return JIP_TR("Joker", "ジョーカー"); }
	if (C.IsFakeJoker()) { return JIP_TR("Joker...?", "ジョーカー…？"); }
	static const TCHAR* Ranks[14] = { TEXT("?"), TEXT("A"), TEXT("2"), TEXT("3"), TEXT("4"), TEXT("5"), TEXT("6"), TEXT("7"), TEXT("8"), TEXT("9"), TEXT("10"), TEXT("J"), TEXT("Q"), TEXT("K") };
	static const TCHAR* Suits[4] = { TEXT("Spades"), TEXT("Hearts"), TEXT("Diamonds"), TEXT("Clubs") };
	const TCHAR* Rank = Ranks[FMath::Clamp<int32>(C.Rank, 0, 13)];
	if (jip::IsJapanese())
	{
		static const TCHAR* SuitsJa[] = { TEXT("スペード"), TEXT("ハート"), TEXT("ダイヤ"), TEXT("クラブ") };
		return FString::Printf(TEXT("%sの%s"), SuitsJa[C.Suit % 4], Rank);
	}
	return FString::Printf(TEXT("%s of %s"), Rank, Suits[C.Suit % 4]);
}

// ============================================================================
// 描画の部品
// ============================================================================
// 文字は、出す大きさそのもので字の形を作って描く。
// (エンジンの DrawText は、決まった大きさの字を画像として引き伸ばすので、にじむ)
FSlateFontInfo AJIPHUD::SharpFont(const UFont* Font, float Scale)
{
	if (!Font || Font->FontCacheType != EFontCacheType::Runtime) { Font = GEngine->GetMediumFont(); }
	FSlateFontInfo Info = Font->GetLegacySlateFontInfo();
	const float Size = Info.Size * Scale;
	// 大きさの種類が増えすぎないように刻む (動きながら大きさが変わる文字があるため)
	const float Step = Size < 24.f ? 0.5f : (Size < 60.f ? 1.f : 2.f);
	Info.Size = FMath::Max(1.f, FMath::RoundToFloat(Size / Step) * Step);
	return Info;
}

void AJIPHUD::SharpSize(const FString& Str, float& OutW, float& OutH, const UFont* Font, float Scale) const
{
	OutW = OutH = 0.f;
	const TSharedPtr<FSlateFontMeasure> Measure = FEngineFontServices::Get().GetFontMeasure();
	if (!Measure.IsValid()) { return; }
	const FVector2D Size(Measure->Measure(Str, SharpFont(Font, Scale)));
	OutW = static_cast<float>(Size.X);
	OutH = static_cast<float>(Size.Y);
}

void AJIPHUD::SharpText(const FString& Str, const FLinearColor& Color, float X, float Y, const UFont* Font, float Scale)
{
	FCanvasTextItem Item(FVector2D(X, Y), FText::FromString(Str), SharpFont(Font, Scale), Color);
	Item.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Item);
}

void AJIPHUD::Label(const FString& RawStr, float X, float Y, const FLinearColor& Color, UFont* Font, float Scale, int32 Align, float MaxWidth, float MaxHeight, bool bTranslate)
{
	const FString Str = bTranslate ? JIPLoc::Localize(RawStr) : RawStr;   // 中国語のときだけ、ここで置き換わる
	float Sc = Scale * S * TextBoost;
	float W = 0.f, H = 0.f;
	SharpSize(Str, W, H, Font, Sc);
	if (bLabelBg && Align == 1 && X == Canvas->ClipX * 0.5f && MaxWidth <= 0.f)
	{
		MaxWidth = CenterWidth;
		if (MaxHeight <= 0.f) { MaxHeight = 28.f * S; }
	}
	// 長い名前も影のぶんまで画面内に収める
	const float Edge = (Align == 1 ? 2.f * FMath::Min(X, Canvas->ClipX - X) : Align == 2 ? X : Canvas->ClipX - X) - 4.f * S;
	if (Edge > 0.f) { MaxWidth = MaxWidth > 0.f ? FMath::Min(MaxWidth, Edge) : Edge; }
	const float Fit = FMath::Min(MaxWidth > 0.f && W > MaxWidth ? MaxWidth / W : 1.f,
		MaxHeight > 0.f && H > MaxHeight ? MaxHeight / H : 1.f);
	Sc *= Fit;
	W *= Fit;
	H *= Fit;
	if (Align == 1) { X -= W * 0.5f; }
	else if (Align == 2) { X -= W; }
	if (bLabelBg && W > 0.f)
	{
		const float PadX = 7.f * S, PadY = 2.f * S;
		Box(X - PadX, Y - PadY, W + PadX * 2.f, H + PadY * 2.f, FLinearColor(0.f, 0.f, 0.f, 0.5f * Color.A));
	}
	// 字の形がぼやけて見えないよう、影は近くに、位置は画面のドットに合わせる
	X = FMath::RoundToFloat(X);
	Y = FMath::RoundToFloat(Y);
	const float Drop = FMath::Max(1.f, FMath::RoundToFloat(1.4f * S));
	SharpText(Str, FLinearColor(0.f, 0.f, 0.f, 0.8f * Color.A), X + Drop, Y + Drop, Font, Sc);
	SharpText(Str, Color, X, Y, Font, Sc);
}

void AJIPHUD::Box(float X, float Y, float W, float H, const FLinearColor& Color)
{
	const float X0 = FMath::RoundToFloat(X), Y0 = FMath::RoundToFloat(Y);
	DrawRect(Color, X0, Y0, FMath::Max(1.f, FMath::RoundToFloat(X + W) - X0), FMath::Max(1.f, FMath::RoundToFloat(Y + H) - Y0));
}

void AJIPHUD::Frame(float X, float Y, float W, float H, const FLinearColor& Color, float Thickness)
{
	// 画面のドットに合わせる (小数の位置だと、細い線がところどころ消える)
	const float T = FMath::Max(1.f, FMath::RoundToFloat(Thickness * S));
	const float X0 = FMath::RoundToFloat(X), Y0 = FMath::RoundToFloat(Y);
	const float X1 = FMath::RoundToFloat(X + W), Y1 = FMath::RoundToFloat(Y + H);
	DrawRect(Color, X0, Y0, X1 - X0, T);
	DrawRect(Color, X0, Y1 - T, X1 - X0, T);
	DrawRect(Color, X0, Y0, T, Y1 - Y0);
	DrawRect(Color, X1 - T, Y0, T, Y1 - Y0);
}

void AJIPHUD::DrawCard(const jip::Card& C, float X, float Y, float W, bool bFaceUp)
{
	const float H = W * (8.8f / 6.3f);
	const int32 Index = bFaceUp ? jip::AtlasFrontIndex(C) : jip::AtlasBackIndex(C);
	if (Atlas)
	{
		const float Col = static_cast<float>(Index % jip::AtlasCols);
		const float Row = static_cast<float>(Index / jip::AtlasCols);
		const float CU = 1.f / static_cast<float>(jip::AtlasCols);
		const float CV = 1.f / static_cast<float>(jip::AtlasRows);
		DrawTexture(Atlas, X, Y, W, H, (Col + 0.03f) * CU, (Row + 0.03f) * CV, 0.94f * CU, 0.94f * CV, FLinearColor::White, BLEND_Translucent);
	}
	else
	{
		Box(X, Y, W, H, FLinearColor(0.95f, 0.95f, 0.92f));
		Label(CardName(C), X + 4.f * S, Y + 4.f * S, FLinearColor::Black, GEngine->GetSmallFont(), 0.8f, 0, W - 8.f * S);
	}
	if (C.Condition == 0)
	{
		Box(X, Y, W, H, FLinearColor(0.3f, 0.2f, 0.05f, 0.18f)); // 傷物は少しくすませる
	}
}

// ============================================================================
// メイン
// ============================================================================
void AJIPHUD::DrawHUD()
{
	struct FExtProf { double T0 = FPlatformTime::Seconds(); ~FExtProf() { GJIPProfExt[2] += (FPlatformTime::Seconds() - T0) * 1000.0; } } ExtProf;
	Super::DrawHUD();
	if (!Canvas || Canvas->ClipX <= 0.f || Canvas->ClipY <= 0.f) { return; }
	S = FMath::Min(Canvas->ClipY / 1080.f, Canvas->ClipX / 1680.f);
	TextBoost = 1.f;

	const float Dt = GetWorld()->GetDeltaSeconds();
	if (Dt > 0.f) { SmoothFps = FMath::Lerp(SmoothFps, 1.f / Dt, 0.05f); }

	AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
	if (!GM) { return; }
	// 各画面の早期 return でも最後に重ねる
	ON_SCOPE_EXIT { DrawSaveNotices(GM, Dt); };

	bReduceFlashing = GM->GetSave() && GM->GetSave()->Options.bReduceFlashing;
	if (GM->GetPhase() == EJIPPhase::Results)
	{
		DrawResults();
		return;
	}
	UiSyncPhase();
	if (GM->GetPhase() == EJIPPhase::Loading)
	{
		DrawLoading();
		return;
	}
	if (GM->GetPhase() == EJIPPhase::Title)
	{
		if (GM->IsOptionsOpen()) { DrawOptions(); return; }
		DrawTitle();
		if (UsesGamepad() && Ui != EUi::TitleRanking)
		{
			Label(Ui == EUi::TitleLanguage ? JIP_TR("[A] Select", "[A] 決定") : JIP_TR("[A] Select    [B] Back", "[A] 決定    [B] 戻る"), Canvas->ClipX * 0.5f, Canvas->ClipY - 48.f * S, HudDim, GEngine->GetMediumFont(), 1.35f, 1);
		}
		bLabelBg = true;
		NoticeX = Canvas->ClipX * 0.74f;
		NoticeWidth = CenterWidth = Canvas->ClipX * 0.48f;
		DrawToasts(FMath::Min(S, Canvas->ClipX / 1740.f));
		bLabelBg = false;
		return;
	}

	UpdateShownChips(Dt);
	if (!GM->IsOptionsOpen() && GM->IsTreeOpen())
	{
		// スキルツリーは画面全体を使う (後ろの HUD は描かない)
		DrawTree();
		return;
	}
	// 設定の HUD: 隠す・大きさ・ホットバー・コマンド一覧
	const FJIPOptions DefaultOpt;
	const FJIPOptions& HO = GM->GetSave() ? GM->GetSave()->Options : DefaultOpt;
	if (!GM->IsOptionsOpen())
	{
		if (GM->GetPhase() == EJIPPhase::Paused) { DrawPause(); return; }
		if (GM->IsInspectOpen()) { DrawJokerInspect(); return; }
		if (GM->IsCodexOpen()) { DrawCodex(); return; }
	}
	else if (OptTab != JIPOptions::TabHud) { DrawOptions(); return; }
	const float BaseS = S;
	// 設定のプレビューも同じ配置。1倍の寸法を基準に、各領域の空きに応じて拡大する。
	const float ScreenW = Canvas->ClipX, ScreenH = Canvas->ClipY;
	const float Factor = FMath::Clamp(HO.HudScale, 0.5f, 2.f);
	const float Requested = BaseS * Factor;
	const float Desired = FMath::Min(BaseS, ScreenW / 1740.f) * Factor;
	S = FMath::Min3(Desired, ScreenW / 1740.f, ScreenH / 1060.f);
	CenterWidth = FMath::Min(ScreenW * 0.48f, ScreenW - 1000.f * S);

	// 5枠と隙間。両脇に手札 (最大7枚) と道具名の場所を残す。
	constexpr int32 Slots = AJIPCharacter::SlotBuild + 1;
	const float SlotLimit = FMath::Min(154.f * S, (ScreenW - 996.f * S) / Slots);
	const float Slot = FMath::Clamp(134.f * Requested, 134.f * S, SlotLimit);
	const float Side = (ScreenW - Slots * Slot - (Slots - 1) * 6.f * S) * 0.5f - 16.f * S;
	const float HandScale = FMath::Min3(Desired, Side / 340.f, ScreenH * 0.22f / 150.f);
	// ホットバー非表示時、左下の道具名と中央の納品案内で幅を分ける。
	const float ToolScale = FMath::Min3(Desired, ScreenW * 0.36f / 406.f, ScreenH * 0.2f / 86.f);
	const float HintScale = FMath::Min3(Desired, CenterWidth / 400.f, ScreenH * 0.24f / 120.f);

	// 左上のカード (余白込みで最大484×332) と右上の統計の間に通知を収める。
	const AJIPCharacter* HudPawn = Cast<AJIPCharacter>(GetOwningPawn());
	const bool bBuilding = HudPawn && HudPawn->IsBuildSelected();
	const float MissionBottom = bBuilding ? ScreenH * 0.4f - 48.f * S : ScreenH * 0.47f;
	const float MissionScale = (GM->GetHandRevealTimeLeft() > 0.f || GM->GetJokerRevealTimeLeft() > 0.f) ? S : FMath::Min3(Desired, ScreenW * 0.4f / 484.f, MissionBottom / 332.f);
	const float NoticeLeft = 500.f * (HO.bShowMissions ? MissionScale : S);
	const float NoticeRight = ScreenW - FMath::Max(ScreenW * 0.25f + 7.f * Desired, 500.f * S);
	NoticeX = FMath::Max(ScreenW * 0.5f, (NoticeLeft + NoticeRight) * 0.5f);
	NoticeWidth = FMath::Min(CenterWidth, 2.f * (NoticeRight - NoticeX));

	TextBoost = 1.3f;
	if (!HO.bHideHud)
	{
		{
			TGuardValue<float> StatsScale(S, Requested);
			DrawStats();
		}
		// 照準下の長い建設・納品案内が、拡大した手札や道具名の高さまで届く場合もある。
		const float Corner = FMath::Max(340.f * HandScale, HO.bShowHotbar ? 0.f : 406.f * ToolScale);
		DrawHotbarAndGauges(Slot, Requested, HintScale, ScreenW - 2.f * (Corner + 7.f * HintScale));
		bLabelBg = true;
		{
			TGuardValue<float> StackScale(S, HandScale);
			DrawStack();
		}
		if (!HO.bShowHotbar)
		{
			TGuardValue<float> LeftScale(S, ToolScale);
			DrawLeftHand();
		}
	}
	bLabelBg = true;
	if (!HO.bHideHud) { DrawCrosshair(HintScale); }
	if (!HO.bHideHud)
	{
		DrawSeer();
		bLabelBg = false;
		DrawCommandHelp(HandScale);
		bLabelBg = true;
		DrawToasts(Desired);
		bLabelBg = false;
		{
			TGuardValue<float> MissionBoost(TextBoost, 1.f);
			TGuardValue<float> CardScale(S, MissionScale);
			DrawMissionCard();
		}
		DrawJokerReveal();
		DrawHandReveal();
	}
	bLabelBg = false;
	TextBoost = 1.f;
	S = BaseS;
	if (GM->IsOptionsOpen()) { DrawOptions(); return; }

	const AJIPPlayerController* PC = Cast<AJIPPlayerController>(GetOwningPlayerController());
	if ((PC && PC->IsDebugVisible()) || GM->GetPhase() == EJIPPhase::Benchmark)
	{
		DrawDebug();
	}
}

static const AJIPMachine* JokerInteractionTarget(const AJIPCharacter* Ch)
{
	if (!Ch) { return nullptr; }
	const FVector PlayerLocation = Ch->GetActorLocation();
	const AJIPMachine* Target = Ch->GetInteractionMachine(PlayerLocation);
	return Target && Target->GetHeldJokers() > 0 && FVector::Dist2D(PlayerLocation, Target->GetActorLocation()) < 230. ? Target : nullptr;
}

// ---- 右上 ----
// 使っている電力の数字を落ち着かせる。装置は 1 秒に何度も動いたり休んだりするので、直近 4 秒でいちばん多かった値を出す
// (増えたときはすぐ、減ったときは少し待ってから変わる)
float AJIPHUD::SteadyPower(float Now)
{
	constexpr double Hold = 4.0;
	const double Time = FPlatformTime::Seconds();
	if (Now >= PowerShown)
	{
		PowerShown = Now;
		PowerPeak = 0.f;
		PowerUntil = Time + Hold;
	}
	else
	{
		PowerPeak = FMath::Max(PowerPeak, Now);
		if (Time >= PowerUntil)
		{
			PowerShown = PowerPeak;
			PowerPeak = 0.f;
			PowerUntil = Time + Hold;
		}
	}
	return PowerShown;
}

void AJIPHUD::DrawStats()
{
	const AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
	UFont* Big = GEngine->GetLargeFont();
	UFont* Mid = GEngine->GetMediumFont();

	struct FStatRow { FString Text; FLinearColor Color; UFont* Font; float Scale; float Height; };
	TArray<FStatRow, TInlineAllocator<24>> Rows;
	float Width = 0.f, Height = 0.f;
	auto Add = [&](FString Text, FLinearColor Color, float Scale = 1.1f, UFont* Face = nullptr)
	{
		if (!Face) { Face = Mid; }
		float TW = 0.f, TH = 0.f;
		SharpSize(JIPLoc::Localize(Text), TW, TH, Face, Scale * S * TextBoost);
		Width = FMath::Max(Width, TW);
		TH += 5.f * S;
		Height += TH;
		Rows.Add({ MoveTemp(Text), Color, Face, Scale, TH });
	};
	Add(Money(static_cast<int64>(ShownChips)), HudGold, 2.5f, Big);
	Add(FString::Printf(TEXT("%s  %d / %d"), JIP_TR("Jokers", "ジョーカー"), GM->GetFoundJokers().Num(), GM->GetJokersTotal()), HudGold, 1.28f);
	Add(FString::Printf(TEXT("%s  %s"), JIP_TR("Cards left", "残り枚数"), *Num(GM->GetRemainingCards())), FLinearColor::White);
	Add(FString::Printf(TEXT("%s  %s"), JIP_TR("Per minute", "毎分"), *Money(GM->GetCentsPerMinute())), FLinearColor::White);
	const double AutoCents = GM->GetAutoCentsPerMinute();
	if (AutoCents > 0.)
	{
		FString AutoMoney = Money(FMath::RoundToInt64(AutoCents));
		AutoMoney.RemoveFromEnd(TEXT(".00"));
		Add(FString(JIP_TR("From machines ", "うち自動 ")) + AutoMoney, HudDim, 0.95f);
	}
	Add(FString::Printf(TEXT("%s  %s"), JIP_TR("Time", "時間"), *Clock(GM->GetElapsedSeconds())), FLinearColor::White);
	float Demand = 0.f, Supply = 0.f;
	GM->GetPowerSummary(Demand, Supply);
	Demand = SteadyPower(Demand);
	if (Demand > 0.f || Supply > 0.f)
	{
		Add(FString::Printf(TEXT("%s  %s / %s kW"), JIP_TR("Power", "電力"), *FString::SanitizeFloat(Demand, 0), *FString::SanitizeFloat(Supply, 0)),
			Demand > Supply ? FLinearColor(1.f, 0.25f, 0.2f) : FLinearColor::White);
	}
	int32 Count = 0;
	float Meters = 0.f;
	if (GM->GetHeldJokerAlert(Count, Meters))
	{
		const AJIPCharacter* Ch = Cast<AJIPCharacter>(GetOwningPawn());
		const FString Detail = JokerInteractionTarget(Ch)
			? FString::Printf(TEXT("[%s] %s"), *ActionKey(GM, EJIPAction::Interact), JIP_TR("Retrieve", "で取り出す"))
			: FString::Printf(TEXT("%.0fm"), Meters);
		Add(jip::IsJapanese() ? FString::Printf(TEXT("仕分け機にジョーカー %d枚 %s"), Count, *Detail)
			: FString::Printf(TEXT("Jokers in sorter: %d  %s"), Count, *Detail), HudGold, 1.f);
	}
	if (GM->GetSpeedRecordSeconds() >= 0.f)
	{
		Add(FString(JIP_TR("All found  ", "全発見  ")) + Clock(GM->GetSpeedRecordSeconds()), HudGold);
	}
	if (!GM->IsRanked()) { Add(JIP_TR("UNRANKED", "ランキング対象外"), FLinearColor(1.f, 0.5f, 0.4f), 1.f); }
	if (GM->GetAutoSaveFlash() > 0.f)
	{
		Add(JIP_TR("Autosaved", "オートセーブ"), FLinearColor(0.6f, 1.f, 0.7f, FMath::Min(GM->GetAutoSaveFlash(), 1.f)), 1.f);
	}
	// 後半は2列にして、一覧のために統計全体が小さくなるのを防ぐ
	const int32 JokerStart = Rows.Num();
	const bool bColumns = GM->GetFoundJokers().Num() > 5;
	for (int32 Id : GM->GetFoundJokers())
	{
		if (const jip::JokerDef* J = jip::FindJoker(Id))
		{
			Add(UTF8_TO_TCHAR(J->Name), RarityColor(J->Rarity), 1.f);
			if (bColumns && (Rows.Num() - JokerStart) % 2 == 0) { Height -= Rows.Last().Height; }
		}
	}
	if (bColumns) { Width = FMath::Max(Width, 300.f * S); }

	const bool bHelp = GM->GetSave() && GM->GetSave()->Options.bShowHelp;
	const float Fit = FMath::Min3(1.f, Canvas->ClipX * 0.25f / (Width + 44.f * S),
		Canvas->ClipY * (bHelp ? 0.46f : 0.78f) / (Height + 36.f * S));
	const float Pad = 12.f * S * Fit;
	const float R = Canvas->ClipX - 2.f * Pad;
	float Y = 2.f * Pad;
	StatsBottom = Y + Height * Fit + Pad;
	Box(R - Width * Fit - Pad, Pad, Width * Fit + 2.f * Pad, StatsBottom - Pad, FLinearColor(0.f, 0.f, 0.f, 0.64f));
	for (int32 I = 0; I < Rows.Num(); ++I)
	{
		const FStatRow& Row = Rows[I];
		const bool bPair = bColumns && I >= JokerStart;
		const bool bFirst = bPair && (I - JokerStart) % 2 == 0;
		const float Cell = Width * Fit * (bPair ? 0.5f : 1.f);
		Label(Row.Text, bFirst ? R - Cell : R, Y, Row.Color, Row.Font, Row.Scale * Fit, 2, Cell - (bPair ? Pad : 0.f), (bPair && !bFirst ? Rows[I - 1].Height : Row.Height) * Fit);
		if (!bFirst) { Y += (bPair ? Rows[I - 1].Height : Row.Height) * Fit; }
	}
}

// ---- 中央下 ----
void AJIPHUD::DrawHotbarAndGauges(float Slot, float Desired, float HintScale, float MaxPromptWidth)
{
	const AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
	const AJIPCharacter* Ch = Cast<AJIPCharacter>(GetOwningPawn());
	UFont* Mid = GEngine->GetMediumFont();
	const bool bShow = !GM->GetSave() || GM->GetSave()->Options.bShowHotbar;
	constexpr int32 Slots = AJIPCharacter::SlotBuild + 1;
	// 拡大時も案内はゲージから離し、枠は余白の中で広げる
	const float SlotH = FMath::Clamp(94.f * Desired, 94.f * S, 104.f * S);
	const float Gap = 6.f * S;
	const float TotalW = Slots * Slot + (Slots - 1) * Gap;
	const float CX = Canvas->ClipX * 0.5f;
	const float X0 = CX - TotalW * 0.5f;
	const float PromptWidth = FMath::Min(MaxPromptWidth, CenterWidth);
	const float Y0 = Canvas->ClipY - 114.f * S;
	const float SavedBoost = TextBoost;
	TextBoost = FMath::Max(1.f, Desired / S);
	const int32 NewSlot = GM->GetNewToolSlot();
	const float NewPulse = bReduceFlashing ? 0.65f : 0.5f + 0.5f * FMath::Sin(static_cast<float>(FPlatformTime::Seconds()) * 6.f);
	for (int32 I = 0; bShow && I < Slots; ++I)
	{
		const float X = X0 + I * (Slot + Gap);
		const bool bNew = I == NewSlot && (!Ch || Ch->GetHotbarSlot() != I);
		if (bNew)
		{
			// 新しく使えるようになった道具: 持ち替えるまで、枠のまわりを金色に光らせる
			for (int32 K = 3; K >= 1; --K)
			{
				const float G = static_cast<float>(K) * 5.f * S;
				Box(X - G, Y0 - G, Slot + G * 2.f, SlotH + G * 2.f, FLinearColor(1.f, 0.8f, 0.3f, (0.10f + 0.12f * NewPulse) / static_cast<float>(K)));
			}
		}
		Box(X, Y0, Slot, SlotH, HudPanelBg);
		const bool bSel = Ch && Ch->GetHotbarSlot() == I;
		Frame(X, Y0, Slot, SlotH, bNew ? FLinearColor(1.f, 0.85f, 0.35f, 0.6f + 0.4f * NewPulse) : (bSel ? HudGold : FLinearColor(1.f, 1.f, 1.f, 0.25f)), bNew ? 4.f : (bSel ? 3.f : 1.f));
		if (bNew)
		{
			Label(JIP_TR("NEW", "新着"), X + Slot - 6.f * S, Y0 + 6.f * S, HudGold, Mid, 1.f, 2, 38.f * S, 21.f * S);
		}
		const EJIPAction Action = static_cast<EJIPAction>(static_cast<int32>(EJIPAction::Hotbar1) + I);
		if (!UsesGamepad() || I == 0 || I == Slots - 1)
		{
			const FString Shortcut = UsesGamepad() ? FString(I == 0 ? TEXT("LB") : TEXT("RB")) : ActionKey(GM, Action);
			Label(Shortcut, X + 7.f * S, Y0 + 6.f * S, HudDim, Mid, 1.15f, 0, 37.f * S, 24.f * S);
		}
		const FString Name = Ch ? Ch->GetHotbarName(I) : FString();
		if (!Name.IsEmpty())
		{
			const float Center = X + Slot * 0.5f;
			const bool bIcon = I == AJIPCharacter::SlotBlower || I == AJIPCharacter::SlotVacuum || I == AJIPCharacter::SlotBat;
			if (bIcon)
			{
				const jip::ESkill Icon = I == AJIPCharacter::SlotBlower ? jip::ESkill::LeafBlower
					: I == AJIPCharacter::SlotVacuum ? jip::ESkill::Vacuum : jip::ESkill::BatPlush;
				DrawSkillIcon(static_cast<int32>(Icon), Center, Y0 + 32.f * S, 40.f * S, HudGold);
			}
			Label(Name, Center, Y0 + (bIcon ? 58.f : 38.f) * S, FLinearColor::White, Mid, 1.3f, 1, Slot - 12.f * S, SlotH - 65.f * S);
		}
	}

	TextBoost = SavedBoost;
	bLabelBg = true;

	// 新しく使えるようになった道具の案内 (しばらくのあいだ、画面上部に大きく出す)
	if (bShow && NewSlot >= 0 && Ch && Ch->GetHotbarSlot() != NewSlot && GM->GetNewToolAge() < 12.f && GM->GetSave())
	{
		const FString KeyText = ActionKey(GM, static_cast<EJIPAction>(static_cast<int32>(EJIPAction::Hotbar1) + NewSlot));
		const FString Tool = Ch->GetHotbarName(NewSlot);
		const FString Msg = jip::IsJapanese()
			? FString::Printf(TEXT("「%s」が使えるようになった!  [%s] で持ち替え"), *Tool, *KeyText)
			: FString::Printf(TEXT("%s is ready!  Press [%s] to use it"), *Tool, *KeyText);
		Label(Msg, NoticeX, Canvas->ClipY * 0.055f, FLinearColor(1.f, 0.85f, 0.35f, 0.75f + 0.25f * NewPulse), GEngine->GetLargeFont(), 1.0f, 1, NoticeWidth, 28.f * S);
	}

	// 所持ゲージとスタミナ
	const int32 HeldN = static_cast<int32>(GM->GetHeld().size());
	const int32 Cap = FMath::Max(1, GM->GetHeldCapacity());
	const float GY = bShow ? Y0 - 26.f * S : Canvas->ClipY - 46.f * S;
	float PromptTop = bShow ? GY - 30.f * S : Canvas->ClipY;
	if (bShow)
	{
		auto Gauge = [&](float X, float W, float Ratio, const FString& Text, FLinearColor Color)
		{
			Label(Text, X + 7.f * S, GY - 30.f * S, FLinearColor::White, Mid, 1.f, 0, W - 14.f * S, 24.f * S);
			Box(X, GY, W, 11.f * S, HudPanelBg);
			if (Ratio > 0.f) { Box(X, GY, W * FMath::Min(Ratio, 1.f), 11.f * S, Color); }
		};
		const bool bRunning = Ch && Ch->GetStamina01() < 1.f;
		Gauge(X0, bRunning ? TotalW * 0.6f : TotalW, static_cast<float>(HeldN) / Cap,
			FString::Printf(TEXT("%s %d / %d"), JIP_TR("Carrying", "所持"), HeldN, Cap), HeldN >= Cap ? FLinearColor(1.f, 0.35f, 0.25f) : HudGold);
		if (bRunning)
		{
			Gauge(X0 + TotalW * 0.63f, TotalW * 0.37f, Ch->GetStamina01(), JIP_TR("Stamina", "スタミナ"),
				Ch->IsExhausted() ? FLinearColor(1.f, 0.3f, 0.2f) : FLinearColor(0.4f, 0.9f, 1.f));
		}
		if (HeldN >= Cap)
		{
			PromptTop = GY - 62.f * S;
			Label(JIP_TR("Full — Sell at the Delivery Box", "満杯 — 納品ボックスで売ろう"), CX, GY - 62.f * S, HudGold, Mid, 1.f, 1, TotalW, 25.f * S);
		}
	}

	// 納品・装置操作は最低16px。キー差し替え後に収まらない分は上へ折り返す。
	auto DrawPrompt = [&](const FString& Text, const FLinearColor& Color, float Offset)
	{
		const float FontHeight = FMath::Max(1.f, Mid->GetMaxCharHeight()) * S * TextBoost;
		const float LineHeight = FMath::Max(16.f, FMath::Min(26.f * S, 1.05f * FontHeight));
		const float PromptScale = (LineHeight + 0.01f) / FontHeight;   // GetTextSize の整数切り捨てで 1px 減らないように
		const TArray<FString> Lines = WrapLines(Text, Mid, PromptScale, PromptWidth - 1.f);
		const float Step = LineHeight + 6.f * S;
		PromptTop = FMath::Min(GY - Offset * S, PromptTop - Lines.Num() * Step);
		for (int32 I = 0; I < Lines.Num(); ++I)
		{
			Label(Lines[I], CX, PromptTop + I * Step, Color, Mid, PromptScale, 1, PromptWidth, LineHeight, false);
		}
	};
	const AJIPDiscardTray* Tray = GM->GetTray();
	const int32 HandN = static_cast<int32>(GM->GetStack().Cards().size());
	const FString MachinePrompt = Ch ? GM->GetMachinePrompt(Ch->GetActorLocation()) : FString();
	if (Ch && Tray && MachinePrompt.IsEmpty() && Tray->IsInReach(Ch->GetActorLocation()) && (HeldN || HandN))
	{
		const bool bBoth = GM->GetSave() && GM->GetSave()->bDepositHandCards;
		const FString Key = ActionKey(GM, EJIPAction::Interact);
		FString Prompt;
		if (!bBoth && !HeldN)
		{
			const int32 Need = GM->GetStack().GetCapacity() - HandN;
			Prompt = jip::IsJapanese() ? FString::Printf(TEXT("所持 0枚　右手は役づくり用。あと%d枚で判定"), Need)
				: FString::Printf(TEXT("Carrying 0. Pick up %d more for a poker hand."), Need);
		}
		else
		{
			const int32 Sale = HeldN + (bBoth ? HandN : 0);
			Prompt = jip::IsJapanese() ? FString::Printf(TEXT("[%s] 所持%d枚を納品"), *Key, Sale)
				: FString::Printf(TEXT("[%s] Sell: %d"), *Key, Sale);
			if (bBoth && HandN)
			{
				Prompt = jip::IsJapanese() ? FString::Printf(TEXT("[%s] 右手も含めて%d枚を納品"), *Key, Sale)
					: FString::Printf(TEXT("[%s] Sell including right hand: %d"), *Key, Sale);
			}
			else if (HandN)
			{
				Prompt += jip::IsJapanese() ? FString::Printf(TEXT("　右手%d枚は役づくり用"), HandN)
					: FString::Printf(TEXT("   Right hand kept for poker: %d"), HandN);
			}
		}
		DrawPrompt(JIPLoc::Localize(Prompt), HudGold, 94.f);
	}
	if (Ch && !Ch->IsDigging() && GM->GetHandRevealTimeLeft() <= 0.f && GM->GetJokerRevealTimeLeft() <= 0.f)
	{
		const AJIPMachine* Inspected = Ch->GetInspectedMachine();
		if (!MachinePrompt.IsEmpty() && (!Inspected || Inspected->GetKind() != jip::EMachine::Sorter || MachinePrompt != Inspected->GetStatus()))
		{
			DrawPrompt(Controls(GM, MachinePrompt), FLinearColor(0.7f, 0.92f, 1.f), 126.f);
		}
		TGuardValue<float> BuildBoost(TextBoost, 1.24f);
		TGuardValue<float> GuideWidth(CenterWidth, FMath::Min(CenterWidth, MaxPromptWidth));
		// 照準から最終行の下端まで (建設・納品ボックス・装置)。下側の案内とは間を空ける。
		const float HintHeight = Ch->IsBuildSelected() ? 260.f : (Ch->IsAimingTray() ? 220.f : 154.f);
		DrawBuildInfo(FMath::Min(HintScale, (PromptTop - Canvas->ClipY * 0.5f - 6.f * S) / HintHeight));
	}
	bLabelBg = false;
}

FString AJIPHUD::MachineStatus(const AJIPGameMode* GM, const AJIPMachine* Machine) const
{
	const AJIPConveyor* Belt = Cast<AJIPConveyor>(Machine);
	if (Machine->GetHeldJokers() > 0)
	{
		if (JokerInteractionTarget(Cast<AJIPCharacter>(GetOwningPawn())) != Machine)
		{
			return JIPLoc::Localize(Machine->GetDisplayName()) + TEXT("   ") + JIPLoc::Localize(JIP_TR("Joker", "ジョーカー"));
		}
		return JIPLoc::Localize(Machine->GetDisplayName()) + Controls(GM, JIP_TR("   Joker inside. Press [Q] at the center.", "   ジョーカーあり。本体の近くで [Q]"));
	}
	if (!Belt)
	{
		FString Status = Machine->GetStatus();
		// 回収機・仕分け機の状態文は基本速度。画面には電力とバフを反映する。
		const bool bCollector = Machine->GetKind() == jip::EMachine::Collector;
		if (bCollector || Machine->GetKind() == jip::EMachine::Sorter)
		{
			const float BaseRate = bCollector ? jip::CollectorCardsPerSec(GM->GetSkills().Level(jip::ESkill::CollectorSpeed))
				: jip::SorterCardsPerSec(GM->GetSkills().Level(jip::ESkill::SorterSpeed));
			const float Power = Machine->IsEnabled() && Machine->IsPowered() && Machine->GetPowerFactor() > 0.01f ? Machine->GetPowerFactor() : 0.f;
			const float EffectiveRate = BaseRate * Power * GM->GetBuffs().MachineSpeed;
			if (EffectiveRate != BaseRate)
			{
				const TCHAR* Unit = JIP_TR("/s", "枚/秒");
				Status.ReplaceInline(*FString::Printf(TEXT(" %.0f%s"), BaseRate, Unit), *FString::Printf(TEXT(" %.1f%s"), EffectiveRate, Unit));
			}
		}
		return Controls(GM, Status);
	}
	const AJIPMachine* Source = Belt->GetSource();
	const AJIPMachine* Sink = Belt->GetSink();
	// 納品口だけは GetSink に入らない。RefreshSink と同じ判定
	const bool bTray = !Sink && GM->GetTray() && FVector::Dist2D(GM->GetTray()->GetDeliveryPoint(), Belt->GetEndPort()) < 160.;
	const bool bBlocked = Sink && Belt->IsOutputBlocked();
	FString State;
	if (!Source && !Sink && !bTray) { State = JIP_TR("Both ends disconnected", "入口・出口とも未接続"); }
	else if (!Sink && !bTray) { State = JIP_TR("Output disconnected", "出口未接続"); }
	else if (!Source) { State = JIP_TR("Input disconnected", "入口未接続"); }
	else if (!Belt->HasContents())
	{
		if (Source->NeedsPower() && !Source->IsEnabled()) { State = JIP_TR("Source switched off", "上流の電源が OFF"); }
		else if (Source->NeedsPower() && !Source->IsPowered()) { State = JIP_TR("Source has no power", "上流に電力なし"); }
		else { State = JIP_TR("Waiting for cards", "上流からのカード待ち"); }
	}
	else if (Sink && Sink->NeedsPower() && !Sink->IsEnabled()) { State = JIP_TR("Destination switched off", "下流の電源が OFF"); }
	else if (Sink && Sink->NeedsPower() && !Sink->IsPowered()) { State = JIP_TR("Destination has no power", "下流に電力なし"); }
	else if (!bBlocked) { State = JIP_TR("Connected", "接続済み"); }
	State = JIPLoc::Localize(State);
	if (bBlocked)
	{
		if (!State.IsEmpty()) { State += TEXT("   "); }
		State += JIPLoc::Localize(JIP_TR("Downstream full", "下流が満杯"));
	}
	const FString Destination = Sink ? Sink->GetDisplayName() : bTray ? FString(JIP_TR("Delivery Box", "納品ボックス")) : FString();
	const float Rate = Belt->GetCardsPerSecond();
	const FString Head = jip::IsJapanese()
		? FString::Printf(TEXT("コンベア %.1fm  約%.1f枚/秒  積載%d個"), Belt->GetLengthCm() / 100.f, Rate, Belt->NumItems())
		: FString::Printf(TEXT("Conveyor %.1fm  ~%.1f/s  Items: %d"), Belt->GetLengthCm() / 100.f, Rate, Belt->NumItems());
	return JIPLoc::Localize(Head) + TEXT("   ") + State + TEXT("   ") + JIPLoc::Localize(Destination);
}

void AJIPHUD::DrawCollectorRange(float Y)
{
	const AJIPCharacter* Ch = Cast<AJIPCharacter>(GetOwningPawn());
	if (!Ch || !Ch->HasCollectorSample()) { return; }
	const AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
	const float SampleRadius = jip::CollectorRadiusCm(GM->GetSkills().Level(jip::ESkill::CollectorRange)) / 100.f;
	const FString Info = Ch->HasCollectorTarget()
		? (jip::IsJapanese() ? FString::Printf(TEXT("半径 %.1fm　範囲内にカードあり"), SampleRadius) : FString::Printf(TEXT("Radius %.1f m   Cards in range"), SampleRadius))
		: (jip::IsJapanese() ? FString::Printf(TEXT("半径 %.1fm　範囲内にカードなし。山の縁へ寄せよう"), SampleRadius) : FString::Printf(TEXT("Radius %.1f m   No cards in range. Move closer to the pile."), SampleRadius));
	Label(Info, Canvas->ClipX * 0.5f, Y, Ch->HasCollectorTarget() ? FLinearColor(0.5f, 1.f, 0.6f) : HudGold, GEngine->GetMediumFont(), 1.f, 1);
}

// ---- 建設 (ホットバー5) ----
void AJIPHUD::DrawBuildInfo(float HintScale)
{
	const AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
	const AJIPCharacter* Ch = Cast<AJIPCharacter>(GetOwningPawn());
	if (!GM || !Ch) { return; }
	// 建設中でなくても、照準を向けた装置の状態を出す
	if (!Ch->IsBuildSelected())
	{
		TGuardValue<float> InspectScale(S, HintScale);
		if (const AJIPMachine* Aimed = Ch->GetInspectedMachine())
		{
			Label(MachineStatus(GM, Aimed), Canvas->ClipX * 0.5f, Canvas->ClipY * 0.5f + 53.f * S, FLinearColor(0.7f, 0.92f, 1.f), GEngine->GetMediumFont(), 1.05f, 1);
			if (Aimed->GetKind() == jip::EMachine::Collector) { DrawCollectorRange(Canvas->ClipY * 0.5f + 121.f * S); }
			if (Aimed == Ch->GetAimedMachine() && Aimed->NeedsPower())
			{
				Label(Controls(GM, JIP_TR("[G] Switch ON / OFF", "[G] 電源 ON / OFF")), Canvas->ClipX * 0.5f, Canvas->ClipY * 0.5f + 87.f * S, HudDim, GEngine->GetMediumFont(), 0.95f, 1);
			}
		}
		else if (Ch->IsAimingTray()) { DrawTrayInfo(); }
		return;
	}
	UFont* Mid = GEngine->GetMediumFont();
	jip::EMachine Chosen = jip::EMachine::Generator;
	const AJIPCharacter::EBuildTool Tool = Ch->GetBuildTool();
	const bool bPlaceTool = Ch->GetBuildChoice(Chosen);
	if (!bPlaceTool && Tool == AJIPCharacter::EBuildTool::Place) { return; }

	// 装置の一覧: 選んでいるものを枠で囲む。スキルツリーで開放していないものは暗く出す。下に「移動」「撤去」
	const float RowW = 300.f * S * TextBoost;
	const float RowH = 30.f * S * TextBoost;
	const float X0 = 28.f * S;
	float Y = Canvas->ClipY * 0.40f;
	Label(Controls(GM, JIP_TR("BUILD   [R] Switch machine", "建設   [R] で装置を切り替え")), X0, Y - 34.f * S * TextBoost, HudGold, Mid, 1.05f, 0, RowW, RowH);
	for (int32 I = 0; I < jip::NumBuildable; ++I)
	{
		const jip::EMachine Kind = jip::BuildOrder[I];
		const jip::MachineDef& Def = jip::GetMachineDef(Kind);
		const bool bOwned = GM->GetBuildableMachines().Contains(Kind);
		const bool bSel = bPlaceTool && bOwned && Kind == Chosen;
		Box(X0, Y, RowW, RowH, FLinearColor(0.04f, 0.04f, 0.05f, 1.f));   // 建設の一覧は透過なし
		Frame(X0, Y, RowW, RowH, bSel ? HudGold : FLinearColor(1.f, 1.f, 1.f, 0.2f), bSel ? 3.f : 1.f);
		const FString Name = UTF8_TO_TCHAR(jip::IsJapanese() ? Def.NameJa : Def.NameEn);
		const FLinearColor C = bOwned ? FLinearColor::White : FLinearColor(0.45f, 0.45f, 0.5f);
		Label(Name, X0 + 10.f * S, Y + 3.f * S, C, Mid, 1.f, 0, RowW * 0.5f - 16.f * S, RowH - 8.f * S);
		const FString Price = Kind == jip::EMachine::Conveyor ? FString::Printf(TEXT("%s/m"), *Money(GM->BuildCostFor(Kind, 100.f))) : Money(GM->BuildCostFor(Kind, Ch->GetConveyorLengthCm()));
		Label(bOwned ? Price : Controls(GM, JIP_TR("Skill tree [Tab]", "スキルツリー [Tab]")), X0 + RowW - 10.f * S, Y + 3.f * S, bOwned ? HudGold : C, Mid, 1.f, 2, RowW * 0.5f - 16.f * S, RowH - 8.f * S);
		Y += RowH + 6.f * S;
	}
	// 置いた装置の 移動 / 撤去
	Y += 8.f * S;
	{
		struct FToolRow { AJIPCharacter::EBuildTool Tool; const TCHAR* Name; const TCHAR* Note; FLinearColor Color; };
		const bool bJa = jip::IsJapanese();
		const FToolRow Rows[] = {
			{ AJIPCharacter::EBuildTool::Move, bJa ? TEXT("移動") : TEXT("Move"), bJa ? TEXT("無料") : TEXT("Free"), FLinearColor(0.55f, 0.85f, 1.f) },
			{ AJIPCharacter::EBuildTool::Demolish, bJa ? TEXT("撤去") : TEXT("Remove"), bJa ? TEXT("全額返金") : TEXT("Full refund"), FLinearColor(1.f, 0.55f, 0.45f) },
		};
		for (const FToolRow& R : Rows)
		{
			const bool bSel = Tool == R.Tool;
			Box(X0, Y, RowW, RowH, FLinearColor(0.04f, 0.04f, 0.05f, 1.f));
			Frame(X0, Y, RowW, RowH, bSel ? R.Color : FLinearColor(1.f, 1.f, 1.f, 0.2f), bSel ? 3.f : 1.f);
			Label(R.Name, X0 + 10.f * S, Y + 3.f * S, R.Color, Mid, 1.f, 0, RowW * 0.5f - 16.f * S, RowH - 8.f * S);
			Label(R.Note, X0 + RowW - 10.f * S, Y + 3.f * S, HudDim, Mid, 1.f, 2, RowW * 0.5f - 16.f * S, RowH - 8.f * S);
			Y += RowH + 6.f * S;
		}
	}
	TGuardValue<float> PlacementScale(S, HintScale);
	if (!bPlaceTool)
	{
		DrawMoveDemolishInfo();
		return;
	}

	// 置く場所の案内 (照準の下)
	const jip::MachineDef& Def = jip::GetMachineDef(Chosen);
	const float CX = Canvas->ClipX * 0.5f;
	float PY = Canvas->ClipY * 0.5f + 87.f * S;
	const bool bBelt = Chosen == jip::EMachine::Conveyor;
	if (bBelt)
	{
		// コンベア: 始点 → 終点。長さと費用、吸着の状態
		const bool bChain = Ch->IsConveyorChaining();
		const FString Head = bChain
			? (jip::IsJapanese() ? FString::Printf(TEXT("コンベア  %.1fm   %s"), Ch->GetConveyorRunLengthCm() / 100.f, *Money(Ch->GetConveyorRunCost()))
				: FString::Printf(TEXT("Conveyor  %.1f m   %s"), Ch->GetConveyorRunLengthCm() / 100.f, *Money(Ch->GetConveyorRunCost())))
			: (jip::IsJapanese() ? FString::Printf(TEXT("コンベア   %s/m"), *Money(GM->BuildCostFor(Chosen, 100.f))) : FString::Printf(TEXT("Conveyor   %s/m"), *Money(GM->BuildCostFor(Chosen, 100.f))));
		const float Rate = jip::BeltFeed::CardsPerSecond(GM->GetSkills().Level(jip::ESkill::ConveyorSpeed), GM->GetBuffs().MachineSpeed);
		const FString SpeedText = jip::IsJapanese() ? FString::Printf(TEXT("約%.1f枚/秒"), Rate) : FString::Printf(TEXT("~%.1f cards/s"), Rate);
		Label(JIPLoc::Localize(Head) + TEXT("   ") + JIPLoc::Localize(SpeedText), CX, PY, HudGold, Mid, 1.3f, 1);
		PY += 32.f * S * TextBoost;
		if (Ch->HasBuildLoc())
		{
			if (Ch->IsBuildLocValid())
			{
				Label(Controls(GM, bChain ? JIP_TR("[RMB] Lay to here. Continue to bend.", "[RMB] ここまで置く（続けて置くと曲がる）")
					: JIP_TR("[RMB] Choose the start", "[RMB] 始点を決める")), CX, PY, FLinearColor(0.5f, 1.f, 0.6f), Mid, 1.1f, 1);
			}
			else if (!Ch->GetBuildReason().IsEmpty())
			{
				Label(Ch->GetBuildReason().Replace(TEXT("ディスカードトレイ"), TEXT("納品ボックス")).Replace(TEXT("Discard Tray"), TEXT("Delivery Box")), CX, PY, FLinearColor(1.f, 0.55f, 0.4f), Mid, 1.1f, 1);
			}
			PY += 28.f * S * TextBoost;
		}
		const FString SnapText = Ch->IsConveyorSnapOn()
			? FString(JIP_TR("[C] Snap: ON  (sticks to ports, double ring = linked)", "[C] 吸着: ON  (接続部にくっつく。二重の輪 = つながる)"))
			: FString(JIP_TR("[C] Snap: OFF  (free placement)", "[C] 吸着: OFF  (自由に置ける)"));
		Label(Controls(GM, SnapText), CX, PY, Ch->IsConveyorSnapOn() ? FLinearColor(0.6f, 0.9f, 1.f) : HudDim, Mid, 0.95f, 1);
		PY += 26.f * S * TextBoost;
		Label(Controls(GM, bChain ? JIP_TR("[LMB] Finish    [V] Remove machine", "[LMB] 敷設を終える    [V] 装置を撤去")
			: JIP_TR("[V] Remove machine (full refund)", "[V] 装置を撤去（全額返金）")), CX, PY, HudDim, Mid, 0.95f, 1);
		if (const AJIPMachine* Aimed = Ch->GetInspectedMachine())
		{
			Label(MachineStatus(GM, Aimed), CX, Canvas->ClipY * 0.5f + 53.f * S, FLinearColor(0.7f, 0.92f, 1.f), Mid, 1.05f, 1);
		}
		return;
	}
	const int64 ShownCost = GM->BuildCostFor(Chosen, Ch->GetConveyorLengthCm());
	Label(FString::Printf(TEXT("%s   %s"), UTF8_TO_TCHAR(jip::IsJapanese() ? Def.NameJa : Def.NameEn), *Money(ShownCost)), CX, PY, HudGold, Mid, 1.3f, 1);
	PY += 32.f * S * TextBoost;
	if (Ch->HasBuildLoc())
	{
		if (Ch->IsBuildLocValid())
		{
			Label(Controls(GM, JIP_TR("[RMB] Place", "[RMB] 置く")), CX, PY, FLinearColor(0.5f, 1.f, 0.6f), Mid, 1.1f, 1);
			if (Ch->IsBuildOutOfPower())
			{
				PY += 26.f * S * TextBoost;
				Label(JIP_TR("No power. Place a generator within 15 m.", "電力なし。15m以内に発電機を置こう"), CX, PY, FLinearColor(1.f, 0.8f, 0.3f), Mid, 1.f, 1);
			}
		}
		else if (!Ch->GetBuildReason().IsEmpty())
		{
			Label(Ch->GetBuildReason().Replace(TEXT("ディスカードトレイ"), TEXT("納品ボックス")).Replace(TEXT("Discard Tray"), TEXT("Delivery Box")), CX, PY, FLinearColor(1.f, 0.55f, 0.4f), Mid, 1.1f, 1);
		}
		PY += 28.f * S * TextBoost;
	}
	Label(Controls(GM, UsesGamepad() ? JIP_TR("[LT + RS] Rotate    [V] Remove", "[LT + 右スティック] 回転    [V] 撤去")
		: JIP_TR("[LMB + mouse] Rotate    [V] Remove    [E] Pick up", "[左ドラッグ] 回転    [V] 撤去    [E] 拾う")), CX, PY, HudDim, Mid, 0.95f, 1);
	if (Chosen == jip::EMachine::Collector && Ch->HasBuildLoc()) { DrawCollectorRange(PY + 32.f * S); }

	if (const AJIPMachine* Aimed = Ch->GetInspectedMachine())
	{
		Label(MachineStatus(GM, Aimed), CX, Canvas->ClipY * 0.5f + 53.f * S, FLinearColor(0.7f, 0.92f, 1.f), Mid, 1.05f, 1);
	}
}

// 建設の「移動」「撤去」を選んでいるときの案内 (照準の下)
void AJIPHUD::DrawMoveDemolishInfo()
{
	const AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
	const AJIPCharacter* Ch = Cast<AJIPCharacter>(GetOwningPawn());
	if (!GM || !Ch) { return; }
	UFont* Mid = GEngine->GetMediumFont();
	const float CX = Canvas->ClipX * 0.5f;
	float PY = Canvas->ClipY * 0.5f + 87.f * S;
	const bool bJa = jip::IsJapanese();
	const FLinearColor Good(0.5f, 1.f, 0.6f), Bad(1.f, 0.55f, 0.4f);
	const AJIPMachine* Aimed = Ch->GetInspectedMachine();
	if (Ch->GetBuildTool() == AJIPCharacter::EBuildTool::Demolish)
	{
		Label(JIP_TR("Remove", "撤去"), CX, PY, FLinearColor(1.f, 0.55f, 0.45f), Mid, 1.3f, 1);
		PY += 32.f * S * TextBoost;
		if (Aimed)
		{
			TArray<jip::Card> Inside;
			Aimed->PeekCards(Inside);
			Label(Controls(GM, bJa ? FString::Printf(TEXT("[RMB] 「%s」を撤去  (+%s 全額返金)"), *Aimed->GetDisplayName(), *Money(Aimed->GetCostCents()))
				: FString::Printf(TEXT("[RMB] Remove %s  (+%s, full refund)"), *Aimed->GetDisplayName(), *Money(Aimed->GetCostCents()))), CX, PY, Bad, Mid, 1.1f, 1);
			if (Inside.Num() > 0)
			{
				PY += 26.f * S * TextBoost;
				Label(bJa ? FString::Printf(TEXT("中のカード %d枚は、その場に散らばる"), Inside.Num()) : FString::Printf(TEXT("The %d cards inside will spill out."), Inside.Num()), CX, PY, FLinearColor(1.f, 0.8f, 0.3f), Mid, 1.f, 1);
			}
			Label(MachineStatus(GM, Aimed), CX, Canvas->ClipY * 0.5f + 53.f * S, FLinearColor(0.7f, 0.92f, 1.f), Mid, 1.05f, 1);
		}
		else { Label(JIP_TR("Aim at the machine to remove", "撤去する装置に照準を向けよう"), CX, PY, HudDim, Mid, 1.05f, 1); }
		return;
	}
	// 移動
	const AJIPMachine* Moving = Ch->GetMovingMachine();
	if (!Moving)
	{
		Label(JIP_TR("Move", "移動"), CX, PY, FLinearColor(0.55f, 0.85f, 1.f), Mid, 1.3f, 1);
		PY += 32.f * S * TextBoost;
		if (Aimed)
		{
			Label(Controls(GM, bJa ? FString::Printf(TEXT("[RMB] 「%s」を持ち上げる"), *Aimed->GetDisplayName()) : FString::Printf(TEXT("[RMB] Pick up %s"), *Aimed->GetDisplayName())), CX, PY, Good, Mid, 1.1f, 1);
			Label(MachineStatus(GM, Aimed), CX, Canvas->ClipY * 0.5f + 53.f * S, FLinearColor(0.7f, 0.92f, 1.f), Mid, 1.05f, 1);
		}
		else { Label(JIP_TR("Aim at the machine to move", "移動する装置に照準を向けよう"), CX, PY, HudDim, Mid, 1.05f, 1); }
		PY += 28.f * S * TextBoost;
		Label(JIP_TR("Moving is free. Cards inside stay inside.", "置き直すのは無料。中のカードもそのまま"), CX, PY, HudDim, Mid, 0.9f, 1);
		return;
	}
	Label(bJa ? FString::Printf(TEXT("移動: %s"), *Moving->GetDisplayName()) : FString::Printf(TEXT("Moving: %s"), *Moving->GetDisplayName()), CX, PY, FLinearColor(0.55f, 0.85f, 1.f), Mid, 1.3f, 1);
	PY += 32.f * S * TextBoost;
	if (Ch->HasBuildLoc())
	{
		if (Ch->IsBuildLocValid())
		{
			Label(Controls(GM, JIP_TR("[RMB] Put it here", "[RMB] ここに置き直す")), CX, PY, Good, Mid, 1.1f, 1);
			if (Ch->IsBuildOutOfPower())
			{
				PY += 26.f * S * TextBoost;
				Label(JIP_TR("Out of generator range: it will have no power here.", "発電機の電力が届かない場所 (ここでは動かない)"), CX, PY, FLinearColor(1.f, 0.8f, 0.3f), Mid, 1.f, 1);
			}
		}
		else if (!Ch->GetBuildReason().IsEmpty()) { Label(Ch->GetBuildReason().Replace(TEXT("ディスカードトレイ"), TEXT("納品ボックス")).Replace(TEXT("Discard Tray"), TEXT("Delivery Box")), CX, PY, Bad, Mid, 1.1f, 1); }
		PY += 28.f * S * TextBoost;
	}
	if (Moving->GetKind() == jip::EMachine::Conveyor)
	{
		Label(Controls(GM, Ch->IsConveyorSnapOn() ? JIP_TR("[C] Snap: ON  (the near end sticks to an exit)", "[C] 吸着: ON  (手前の端が出口にくっつく)") : JIP_TR("[C] Snap: OFF", "[C] 吸着: OFF")),
			CX, PY, Ch->IsConveyorSnapOn() ? FLinearColor(0.6f, 0.9f, 1.f) : HudDim, Mid, 0.95f, 1);
		PY += 26.f * S * TextBoost;
	}
	Label(Controls(GM, UsesGamepad() ? JIP_TR("[LT + RS] Rotate    [V] Cancel", "[LT + 右スティック] 回転    [V] やめる")
		: JIP_TR("[LMB + mouse] Rotate    [V] Cancel", "[左ドラッグ] 回転    [V] やめる")), CX, PY, HudDim, Mid, 0.9f, 1);
	if (Moving->GetKind() == jip::EMachine::Collector && Ch->HasBuildLoc()) { DrawCollectorRange(PY + 32.f * S); }
}

// 翻訳・キーの差し替えを済ませた文を実際のフォントで折り返す
TArray<FString> AJIPHUD::WrapLines(const FString& Text, UFont* Font, float Scale, float Width) const
{
	TArray<FString> Lines;
	int32 Start = 0;
	while (Start < Text.Len())
	{
		int32 Low = Start + 1, High = Text.Len();
		float RemainingW = 0.f, RemainingH = 0.f;
		SharpSize(Text.Mid(Start), RemainingW, RemainingH, Font, Scale * S * TextBoost);
		if (RemainingW <= Width) { Lines.Add(Text.Mid(Start)); break; }
		while (Low < High)
		{
			const int32 Probe = (Low + High + 1) / 2;
			float TW = 0.f, TH = 0.f;
			SharpSize(Text.Mid(Start, Probe - Start), TW, TH, Font, Scale * S * TextBoost);
			if (TW <= Width) { Low = Probe; }
			else { High = Probe - 1; }
		}
		int32 End = Low;
		if (End < Text.Len() && Text[End] < 128 && Text[End] != TEXT(' '))
		{
			int32 Cut = End;
			while (Cut > Start && Text[Cut - 1] < 128 && Text[Cut - 1] != TEXT(' ')) { --Cut; }
			if (Cut > Start) { End = Cut; }
		}
		Lines.Add(Text.Mid(Start, End - Start));
		Start = End;
		while (Start < Text.Len() && Text[Start] == TEXT(' ')) { ++Start; }
	}
	return Lines;
}

// 左上のミッションカード: いまのミッションと、進み具合・報酬
void AJIPHUD::DrawMissionCard()
{
	const AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
	const UJIPSaveGame* Save = GM->GetSave();
	if (!Save || !Save->Options.bShowMissions || GM->GetPhase() == EJIPPhase::Results) { return; }
	const int32 Idx = GM->GetMissionIndex();
	const int32 Total = AJIPGameMode::NumMissions();
	UFont* Mid = GEngine->GetMediumFont();
	const bool bJa = jip::IsJapanese();
	const float X = 24.f * S, Y = 24.f * S, W = 460.f * S, Pad = 16.f * S;
	if (Idx >= Total)
	{
		const int32 Found = GM->GetFoundJokers().Num();
		if (Found >= GM->GetJokersTotal()) { return; }
		FString Next;
		if (!GM->GetSkills().Has(jip::ESkill::LeafBlower))
		{
			Next = JIP_TR("Buy the blower in the skill tree to dig into the pile", "スキルツリーでブロアーを買って山を掘る");
		}
		else if (!GM->GetSkills().Has(jip::ESkill::BatPlush))
		{
			Next = JIP_TR("Use the bat plush to find nearby Jokers", "コウモリのぬいぐるみで近くのジョーカーを探す");
		}
		else
		{
			const FString DigKey = ActionKey(GM, EJIPAction::Hotbar2);
			const FString BatKey = ActionKey(GM, EJIPAction::Hotbar3);
			Next = UsesGamepad() ? FString(JIP_TR("[LB/RB] Switch between blower and bat plush", "[LB/RB] でブロアーとコウモリを持ち替えよう"))
				: bJa ? FString::Printf(TEXT("[%s] で掘り、[%s] の目が光る場所を探す"), *DigKey, *BatKey)
				: FString::Printf(TEXT("Dig with [%s], then look for glowing eyes on [%s]"), *DigKey, *BatKey);
		}
		Box(X, Y, W, 80.f * S, HudPanelBg);
		Label(FString::Printf(TEXT("%s %d/%d"), JIP_TR("Jokers", "ジョーカー"), Found, GM->GetJokersTotal()), X + Pad, Y + 10.f * S, HudGold, Mid, 1.15f, 0, W - 2.f * Pad, 26.f * S);
		Label(Next, X + Pad, Y + 42.f * S, FLinearColor::White, Mid, 1.f, 0, W - 2.f * Pad, 26.f * S);
		return;
	}
	const FMissionDef& D = AJIPGameMode::GetMissionDef(Idx);
	const float Scale = 1.05f;
	// 説明を、カードの幅で折り返す
	FString Desc = bJa ? D.DescJa : D.DescEn;
	// 操作を含むミッションだけ、現在の割り当てで案内する
	switch (D.Kind)
	{
	case EMissionKind::PickCards:
		Desc = JIP_TR("Walk up to the pile. Hold [E] to pick up cards one after another.", "山に近づいて [E] で拾う。押し続けると連続で拾える。");
		break;
	case EMissionKind::Deliver:
		Desc = JIP_TR("Use [Q] at the green Delivery Box to sell the cards you carry. Your right hand is for poker.", "緑の台が納品ボックス。近くで [Q] を押すと所持カードを売れる。右手は役づくり用。");
		break;
	case EMissionKind::BuySkill:
		if (D.Param == static_cast<int32>(jip::ESkill::Stack4))
		{
			Desc = JIP_TR("Open the skill tree with [Tab] and unlock Hand of 4 ($10).", "[Tab] でスキルツリーを開き、「手札4枚」（$10）を開放しよう。");
		}
		else if (D.Param == static_cast<int32>(jip::ESkill::Stack5))
		{
			Desc = JIP_TR("Unlock Hand of 5 ($60) in the YOU row. Fill your hand to check for a bonus. Aim for two pair, a straight or a flush!", "「本人」で「手札5枚」（$60）を開放。右手が満杯になると役を判定し、役ができるとボーナス。ツーペア、ストレート、フラッシュをねらおう！");
		}
		break;
	case EMissionKind::UseVacuum:
		Desc = JIP_TR("Select the vacuum with [4]. Aim at the pile and hold [RMB]. Cards go straight into your inventory.", "[4] で掃除機を選び、山に向けて [RMB] を長押し。吸ったカードは所持に入る。");
		break;
	case EMissionKind::BuildMachine:
		if (D.Param == static_cast<int32>(jip::EMachine::Collector))
		{
			Desc = JIP_TR("[5] Build. Select the collector with [R]. Face the yellow outlet toward the Delivery Box. Use [RMB] on the floor near the pile with cards in range ($150).", "[5] 建設で [R] を押して回収機を選ぶ。黄色い出口は納品ボックス側へ。山の縁で範囲内にカードがある床に [RMB] で置こう（$150）。");
		}
		else if (D.Param == static_cast<int32>(jip::EMachine::Generator))
		{
			Desc = JIP_TR("[5] Build. Select the generator with [R]. Use [RMB] on the floor within 15 m of the collector ($100). Use [Q] at the collector to take cards out.", "[5] 建設で [R] を押して発電機を選ぶ。回収機から15m以内の床に [RMB] で置こう（$100）。回収機の近くで [Q] を押すとカードを取り出せる。");
		}
		else if (D.Param == static_cast<int32>(jip::EMachine::Conveyor))
		{
			Desc = JIP_TR("[5] Build. Choose the conveyor with [R]. Press [RMB] at the yellow outlet, then again at the end ($10/m). Continue to bend or press [LMB] to finish. No power needed.", "[5] 建設で [R] を押してコンベアを選ぶ。回収機の黄色い出口で [RMB]、終点でもう一度 [RMB]（1mあたり$10）。続けて置くと曲がる。[LMB] で終了。電力は不要。");
		}
		break;
	case EMissionKind::ConveyorDeliver:
		Desc = JIP_TR("Connect the yellow outlet to the Delivery Box by conveyor. If both ends are green but no cards arrive, check the collector's box, range and power.", "回収機の黄色い出口から納品ボックスまでコンベアをつなごう。両端が緑でも流れないときは、回収機の箱・範囲・電源を確認。");
		break;
	case EMissionKind::FindJoker:
		Desc = JIP_TR("Look for a face-up Joker on the pile. Pick it up with [E]. Its effect lasts for this run. The bat plush helps you find buried Jokers.", "山の表面で表向きのジョーカーを探し、[E] で拾おう。効果はこのランの間続く。埋まったジョーカーはコウモリのぬいぐるみで探せる。");
		break;
	default: break;
	}
	if (UsesGamepad() && (D.Kind == EMissionKind::PickCards || D.Kind == EMissionKind::FindJoker))
	{
		const AJIPCharacter* Ch = Cast<AJIPCharacter>(GetOwningPawn());
		if (Ch && Ch->IsBuildSelected())
		{
			Desc = JIP_TR("Leave Build with [LB], then pick up cards or Jokers with [LT].", "[LB] で建設を抜け、[LT] でカードやジョーカーを拾おう。");
		}
	}
	Desc = Controls(GM, Desc);
	const TArray<FString> Lines = WrapLines(Desc, Mid, Scale, W - Pad * 2.f);
	const float LineH = FMath::Min(25.f, 164.f / FMath::Max(1, Lines.Num())) * S;
	const bool bBar = D.Target > 1;
	const float H = Pad + 22.f * S + 38.f * S + Lines.Num() * LineH + (bBar ? 30.f * S : 0.f) + 30.f * S + Pad * 0.5f;
	const float Flash = bReduceFlashing ? 0.f : FMath::Clamp(GM->GetMissionFlash(), 0.f, 1.f);
	Box(X, Y, W, H, FLinearColor(0.02f, 0.02f, 0.03f, 0.82f));
	Frame(X, Y, W, H, FMath::Lerp(HudGold, FLinearColor(0.5f, 1.f, 0.6f), Flash), Flash > 0.f ? 3.f : 1.5f);
	float Cy = Y + Pad * 0.7f;
	Label(FString::Printf(TEXT("%s %d / %d"), bJa ? TEXT("ステップ") : TEXT("STEP"), Idx + 1, Total), X + Pad, Cy, HudDim, Mid, 0.9f, 0, W - 2.f * Pad, 22.f * S);
	Cy += 24.f * S;
	Label(D.Kind == EMissionKind::ConveyorDeliver ? JIP_TR("Connect to the Delivery Box", "回収機と納品ボックスをつなごう") : (bJa ? D.TitleJa : D.TitleEn), X + Pad, Cy, HudGold, Mid, 1.35f, 0, W - 2.f * Pad, 34.f * S);
	Cy += 38.f * S;
	for (const FString& L : Lines)
	{
		Label(L, X + Pad, Cy, FLinearColor::White, Mid, Scale, 0, W - 2.f * Pad, LineH - S, false);
		Cy += LineH;
	}
	if (bBar)
	{
		const float P = FMath::Clamp(static_cast<float>(GM->GetMissionProgress()) / static_cast<float>(D.Target), 0.f, 1.f);
		const float BW = W - Pad * 2.f - 110.f * S;
		Box(X + Pad, Cy + 8.f * S, BW, 8.f * S, FLinearColor(0.15f, 0.12f, 0.08f, 1.f));
		Box(X + Pad, Cy + 8.f * S, BW * P, 8.f * S, HudGold);
		const FString Count = D.Kind == EMissionKind::UseBlower
			? FString::Printf(TEXT("%.1f / %.0f %s"), GM->GetMissionProgress() / 1000.f, D.Target / 1000.f, bJa ? TEXT("秒") : TEXT("s"))
			: FString::Printf(TEXT("%d / %d"), GM->GetMissionProgress(), D.Target);
		Label(Count, X + W - Pad, Cy, HudDim, Mid, 0.95f, 2, 100.f * S, 26.f * S);
		Cy += 30.f * S;
	}
	Label(FString::Printf(TEXT("%s %s"), bJa ? TEXT("報酬") : TEXT("Reward"), *Money(D.RewardCents)), X + Pad, Cy + 2.f * S, FLinearColor(0.6f, 1.f, 0.7f), Mid, 1.0f);
}

// 納品ボックスに照準を向けたときの説明
void AJIPHUD::DrawTrayInfo()
{
	UFont* Mid = GEngine->GetMediumFont();
	const float CX = Canvas->ClipX * 0.5f;
	float Y = Canvas->ClipY * 0.5f + 53.f * S;
	const float Step = 34.f * S;
	Label(JIP_TR("Delivery Box", "納品ボックス"), CX, Y, FLinearColor(1.f, 0.88f, 0.45f), Mid, 1.1f, 1);
	const TCHAR* Lines[] = {
		JIP_TR("Sell cards here for chips.", "カードを売ってチップに変える場所。"),
		JIP_TR("Throw onto the green top. Cards bounce off the sides.", "緑の天板へ投げ入れよう。側面だと跳ね返る。"),
		JIP_TR("Connect conveyors here. Jokers return to the pile.", "コンベアも接続可。ジョーカーは山に戻る。"),
		JIP_TR("Sales in blue are automatic. Gold means manual.", "売上は自動納品なら水色、手動なら金色。"),
	};
	for (const TCHAR* L : Lines)
	{
		Y += Step;
		Label(L, CX, Y, HudDim, Mid, 0.9f, 1);
	}
}

// ---- 役ができたときの演出 (その役を初めて作ったとき・大きな役): 役の名前・使ったカード・ボーナスを中央に大きく出す ----
void AJIPHUD::DrawHandReveal()
{
	const AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
	if (!GM || GM->GetHandRevealTimeLeft() <= 0.f) { return; }
	const float Left = GM->GetHandRevealTimeLeft();
	const float Age = AJIPGameMode::HandRevealSeconds - Left;
	const float Pop = FMath::Clamp(Age / 0.3f, 0.f, 1.f);
	const float Out = FMath::Clamp(Left / 0.6f, 0.f, 1.f);
	const float Scale = (0.6f + 0.4f * (1.f - FMath::Square(1.f - Pop))) * (0.5f + 0.5f * Out);
	const jip::EHand Hand = GM->GetHandRevealHand();
	const int32 HI = FMath::Clamp(static_cast<int32>(Hand), 0, 8);
	const FString Name = jip::IsJapanese() ? FString(HandJa[HI]) : FString(UTF8_TO_TCHAR(jip::HandName(Hand)));

	const float CX = Canvas->ClipX * 0.5f;
	const float CY = Canvas->ClipY * 0.40f;
	// 仕分け機からの回収と役の演出が重なるときは、役と金額を上に寄せる
	if (GM->GetJokerRevealTimeLeft() > 0.f)
	{
		Label(Name + TEXT("  +") + Money(GM->GetHandRevealBonus()), CX, CY - 197.f * S, HudGold, GEngine->GetMediumFont(), 1.4f, 1, CenterWidth, 30.f * S);
		return;
	}
	UFont* Big = GEngine->GetLargeFont();
	UFont* Mid = GEngine->GetMediumFont();
	// 後ろを少し暗くする帯
	const float BandH = 390.f * S;
	const float BandX = FMath::Max(496.f * S, Canvas->ClipX * 0.25f);
	const float BandW = Canvas->ClipX - BandX * 2.f;
	Box(BandX, CY - BandH * 0.5f, BandW, BandH, FLinearColor(0.f, 0.f, 0.f, 0.86f * Out));
	Box(BandX, CY - BandH * 0.5f, BandW, 3.f * S, FLinearColor(1.f, 0.82f, 0.35f, 0.8f * Out));
	Box(BandX, CY + BandH * 0.5f - 3.f * S, BandW, 3.f * S, FLinearColor(1.f, 0.82f, 0.35f, 0.8f * Out));

	Label(FString::Printf(TEXT("%s!"), *Name), CX, CY - 181.f * S, FLinearColor(1.f, 0.92f, 0.52f, Out), Big, 2.1f * Scale, 1, BandW - 24.f * S, 88.f * S);
	// 役に使ったカード
	const TArray<jip::Card>& Cards = GM->GetHandRevealCards();
	if (Cards.Num() > 0)
	{
		const float CW = 92.f * S * Scale;
		const float CH = CW * (8.8f / 6.3f);
		const float Step = CW + 10.f * S;
		const float X0 = CX - (Step * Cards.Num() - 10.f * S) * 0.5f;
		for (int32 I = 0; I < Cards.Num(); ++I)
		{
			if (Age < I * 0.095f) { break; }
			Box(X0 + Step * I + 5.f * S, CY - CH * 0.5f + 17.f * S, CW, CH, FLinearColor(0.f, 0.f, 0.f, 0.65f * Out));
			jip::Card C = Cards[I];
			C.FaceUp = 1;
			DrawCard(C, X0 + Step * I, CY - CH * 0.5f + 10.f * S, CW, true);
			Frame(X0 + Step * I, CY - CH * 0.5f + 10.f * S, CW, CH, FLinearColor(1.f, 0.85f, 0.35f, Out), 2.f);
		}
	}
	Label(FString::Printf(TEXT("+%s"), *Money(GM->GetHandRevealBonus())), CX, CY + 84.f * S, FLinearColor(0.78f, 1.f, 0.8f, Out), Big, 1.8f, 1, BandW - 24.f * S, 64.f * S);
	if (GM->IsHandRevealFirstEver())
	{
		Label(JIP_TR("When the cards in your right hand fill up, the best poker hand pays a bonus.", "右手のカードが満杯になると役を判定。役ができるとボーナスがもらえる。"),
			CX, CY + 152.f * S, FLinearColor(1.f, 1.f, 1.f, Out), Mid, 1.05f, 1, BandW - 24.f * S, 32.f * S);
	}
}

// ---- ジョーカーを見つけたときの演出: 絵柄を大きく見せて、名前と効果を出す ----
void AJIPHUD::DrawJokerReveal()
{
	const AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
	if (!GM || GM->GetJokerRevealTimeLeft() <= 0.f || GM->GetJokerRevealId() <= 0) { return; }
	const jip::JokerDef* Def = jip::FindJoker(GM->GetJokerRevealId());
	if (!Def) { return; }
	const float Left = GM->GetJokerRevealTimeLeft();
	const float Age = 6.f - Left;
	// ぽんと大きくなってから、最後の 0.8 秒で小さくなって消える
	const float Pop = FMath::Clamp(Age / 0.35f, 0.f, 1.f);
	const float Out = FMath::Clamp(Left / 0.8f, 0.f, 1.f);
	const float Scale = (0.55f + 0.45f * (1.f - FMath::Square(1.f - Pop))) * (0.4f + 0.6f * Out);

	const FLinearColor RC = RarityColor(Def->Rarity);
	const float CW = 250.f * S * Scale;
	const float CH = CW * (8.8f / 6.3f);
	const float CX = Canvas->ClipX * 0.5f;
	const float CY = Canvas->ClipY * 0.46f - CH * 0.55f;
	Box(0.f, 0.f, Canvas->ClipX, Canvas->ClipY, FLinearColor(0.f, 0.f, 0.f, 0.45f * Out));
	// 光の縁取り
	const float Glow = 14.f * S * Scale;
	Box(CX - CW * 0.5f - Glow, CY - Glow, CW + Glow * 2.f, CH + Glow * 2.f, FLinearColor(RC.R, RC.G, RC.B, 0.35f * Out));
	jip::Card JC;
	JC.Kind = static_cast<uint8_t>(jip::ECardKind::Joker);
	JC.JokerId = static_cast<uint8_t>(Def->Id);
	JC.FaceUp = 1;
	JC.Condition = 2;
	DrawCard(JC, CX - CW * 0.5f, CY, CW, true);
	Frame(CX - CW * 0.5f, CY, CW, CH, RC, 3.f);

	UFont* Big = GEngine->GetLargeFont();
	UFont* Mid = GEngine->GetMediumFont();
	const float TY = CY + CH + 18.f * S;
	Label(JIP_TR("JOKER FOUND!", "ジョーカー発見!"), CX, TY, HudGold, Big, 1.3f, 1, Canvas->ClipX * 0.46f, 39.f * S);
	Label(FString::Printf(TEXT("%s   (%s)"), UTF8_TO_TCHAR(Def->Name), *HudRarity(Def->Rarity)), CX, TY + 42.f * S, RC, Mid, 1.3f, 1, Canvas->ClipX * 0.46f, 29.f * S);
	Label(UTF8_TO_TCHAR(jip::IsJapanese() ? Def->EffectJa : Def->EffectEn), CX, TY + 74.f * S, FLinearColor::White, Mid, 1.1f, 1, Canvas->ClipX * 0.46f, 29.f * S);
}

// ---- 右中央: コマンド一覧 (H で隠せる) ----
void AJIPHUD::ToggleHelp()
{
	const AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
	if (GM && GM->GetSave()) { GM->GetSave()->Options.bShowHelp = !GM->GetSave()->Options.bShowHelp; }
}

void AJIPHUD::DrawCommandHelp(float HandScale)
{
	const AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
	if (!GM || !GM->GetSave() || !GM->GetSave()->Options.bShowHelp) { return; }
	const AJIPCharacter* Ch = Cast<AJIPCharacter>(GetOwningPawn());
	if (!GM || !Ch || GM->GetPhase() != EJIPPhase::Playing) { return; }

	struct FRow { FString Key; const TCHAR* Text; };
	TArray<FRow> Rows;
	const bool bPad = UsesGamepad();
	const bool bBuild = Ch->IsBuildSelected();
	const bool bMove = bBuild && Ch->GetMovingMachine();
	const bool bBelt = bBuild && (Ch->IsConveyorSelected() || (bMove && Ch->GetMovingMachine()->GetKind() == jip::EMachine::Conveyor));
	auto K = [this, GM](EJIPAction A) { return ActionKey(GM, A); };
	const TCHAR* Use = bPad ? TEXT("RT") : JIP_TR("RMB", "右クリック");
	Rows.Add({ K(EJIPAction::SkillTree), JIP_TR("Skill tree", "スキルツリー") });
	if (!bBuild)
	{
		if (Ch->GetHotbarSlot() != AJIPCharacter::SlotBat) { Rows.Add({ Use, Ch->GetHotbarSlot() == AJIPCharacter::SlotThrow ? JIP_TR("Throw", "投げる") : JIP_TR("Use tool", "道具を使う") }); }
		Rows.Add({ K(EJIPAction::Pick) + (bPad ? TEXT("") : JIP_TR(" / LMB", " / 左クリック")), JIP_TR("Pick up a card", "カードを拾う") });
		if (bPad)
		{
			Rows.Add({ TEXT("A"), JIP_TR("Jump", "ジャンプ") });
			Rows.Add({ TEXT("L3 / R3"), JIP_TR("Sprint / crouch", "ダッシュ / しゃがむ") });
		}
	}
	else if (!bPad) { Rows.Add({ K(EJIPAction::Pick), JIP_TR("Pick up a card", "カードを拾う") }); }
	Rows.Add({ K(EJIPAction::Interact), JIP_TR("Machine / Delivery Box", "装置 / 納品ボックス") });
	Rows.Add({ bPad ? TEXT("LB/RB") : JIP_TR("Wheel", "ホイール"), JIP_TR("Switch tools", "道具を切り替え") });
	Rows.Add({ K(EJIPAction::TogglePower), JIP_TR("Machine power", "装置の電源 ON/OFF") });
	if (!bPad || !bBelt) { Rows.Add({ K(EJIPAction::Flip), JIP_TR("Flip a card", "カードをめくる") }); }
	Rows.Add({ K(EJIPAction::Codex), JIP_TR("Joker codex", "ジョーカー図鑑") });
	if (!bPad) { Rows.Add({ K(EJIPAction::Options), JIP_TR("Options", "設定") }); }
	Rows.Add({ K(EJIPAction::Pause) + (bPad ? TEXT("") : TEXT(" / Esc")), JIP_TR("Pause menu", "一時停止メニュー") });
	if (bBuild)
	{
		Rows.Add({ K(EJIPAction::BuildCycle), JIP_TR("Machine / Move / Remove", "装置 / 移動 / 撤去") });
		if (Ch->GetBuildTool() == AJIPCharacter::EBuildTool::Move)
		{
			Rows.Add({ Use, bMove ? JIP_TR("Put it here", "ここに置き直す") : JIP_TR("Lift machine", "装置を持ち上げる") });
		}
		else if (Ch->GetBuildTool() == AJIPCharacter::EBuildTool::Demolish)
		{
			Rows.Add({ Use, JIP_TR("Remove machine", "照準の装置を撤去") });
		}
		else if (bBelt)
		{
			Rows.Add({ Use, JIP_TR("Start / end point", "始点 / 終点") });
			if (Ch->IsConveyorChaining()) { Rows.Add({ bPad ? TEXT("LT") : JIP_TR("LMB", "左クリック"), JIP_TR("Finish conveyor", "置き終わる") }); }
		}
		else { Rows.Add({ Use, JIP_TR("Place", "置く") }); }
		if (bMove || (!bBelt && Ch->GetBuildTool() == AJIPCharacter::EBuildTool::Place))
		{
			Rows.Add({ bPad ? TEXT("LT + RS") : JIP_TR("Hold LMB", "左長押し"), bPad ? JIP_TR("Rotate", "回転") : JIP_TR("Rotate (move mouse)", "回転 (マウス左右)") });
		}
		if (bBelt) { Rows.Add({ K(EJIPAction::ConveyorLen), JIP_TR("Snap ON/OFF", "吸着 ON/OFF") }); }
		Rows.Add({ K(EJIPAction::Demolish), bMove ? JIP_TR("Cancel move", "移動をやめる") : JIP_TR("Remove machine", "照準の装置を撤去") });
	}
	Rows.Add({ K(EJIPAction::Help), JIP_TR("Hide this list", "この一覧を隠す") });

	UFont* Small = GEngine->GetMediumFont();   // 一覧も読みやすい大きさ (Medium)
	const float Y0 = FMath::Max(Canvas->ClipY * 0.36f, StatsBottom + 10.f * S);
	const float LineH = FMath::Min(24.f * S * TextBoost, (Canvas->ClipY - FMath::Max(176.f * S, 150.f * HandScale + 14.f * S) - Y0) / (Rows.Num() + 1));
	const float W = 340.f * S * TextBoost;
	const float H = LineH * (Rows.Num() + 1) + 14.f * S;
	const float X0 = Canvas->ClipX - W - 20.f * S;
	Box(X0, Y0, W, H, FLinearColor(0.f, 0.f, 0.f, 0.35f));
	Label(JIP_TR("COMMANDS", "コマンド"), X0 + 12.f * S, Y0 + 6.f * S, HudGold, Small, 1.05f, 0, W, LineH - 2.f * S);
	float Y = Y0 + 6.f * S + LineH;
	for (const FRow& R : Rows)
	{
		Label(R.Key, X0 + 12.f * S, Y, HudGold, Small, 0.85f, 0, W * 0.29f, LineH - 2.f * S);
		Label(R.Text, X0 + 130.f * S * TextBoost * 0.9f, Y, FLinearColor(0.88f, 0.88f, 0.92f), Small, 0.85f, 0, W * 0.62f, LineH - 2.f * S);
		Y += LineH;
	}
}

// ---- 右下 ----
void AJIPHUD::DrawStack()
{
	const AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
	const jip::CardStack& Stack = GM->GetStack();
	const std::vector<jip::Card>& Cards = Stack.Cards();
	const int32 Cap = Stack.GetCapacity();

	const float W = 58.f * S;
	const float H = W * (8.8f / 6.3f);
	const float Step = W * 0.72f;
	const float X0 = Canvas->ClipX - 28.f * S - W - Step * (Cap - 1);
	const float Y0 = Canvas->ClipY - H - 26.f * S;
	for (int32 I = 0; I < Cap; ++I)
	{
		const float X = X0 + I * Step;
		if (I < static_cast<int32>(Cards.size()))
		{
			DrawCard(Cards[I], X, Y0, W);
		}
		else
		{
			Frame(X, Y0, W, H, FLinearColor(1.f, 1.f, 1.f, 0.25f), 1.f);
		}
	}
	Label(FString::Printf(TEXT("%s %d / %d"), JIP_TR("Right hand", "右手"), static_cast<int32>(Cards.size()), Cap), Canvas->ClipX - 28.f * S, Y0 - 34.f * S, HudDim, GEngine->GetMediumFont(), 0.95f, 2, 300.f * S, 28.f * S);
}

// ---- 左下 ----
void AJIPHUD::DrawLeftHand()
{
	const AJIPCharacter* Ch = Cast<AJIPCharacter>(GetOwningPawn());
	if (!Ch) { return; }
	const FString Tool = Ch->GetHotbarName(Ch->GetHotbarSlot());
	Label(UsesGamepad() ? JIP_TR("TOOL  [LB/RB]", "道具  [LB/RB]") : JIP_TR("TOOL  [Wheel]", "道具  [ホイール]"), 28.f * S, Canvas->ClipY - 84.f * S, HudDim, GEngine->GetSmallFont(), 1.f, 0, 370.f * S, 26.f * S);
	Label(Tool, 28.f * S, Canvas->ClipY - 50.f * S, FLinearColor::White, GEngine->GetMediumFont(), 1.2f, 0, 370.f * S, 36.f * S);
}

// ---- 中央 ----
FJIPCrosshair* AJIPHUD::GetCrosshair() const
{
	const AJIPGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AJIPGameMode>() : nullptr;
	UJIPSaveGame* Save = GM ? GM->GetSave() : nullptr;
	return Save ? &Save->Crosshair : nullptr;
}

void AJIPHUD::HudLine(float X1, float Y1, float X2, float Y2, const FLinearColor& Color, float Thickness)
{
	if (FMath::IsNearlyEqual(Y1, Y2))
	{
		DrawRect(Color, FMath::Min(X1, X2), Y1 - Thickness * 0.5f, FMath::Abs(X2 - X1), Thickness);
	}
	else if (FMath::IsNearlyEqual(X1, X2))
	{
		DrawRect(Color, X1 - Thickness * 0.5f, FMath::Min(Y1, Y2), Thickness, FMath::Abs(Y2 - Y1));
	}
	else
	{
		DrawLine(X1, Y1, X2, Y2, Color, Thickness);
	}
}

void AJIPHUD::DrawCrosshairShape(float CX, float CY, const FJIPCrosshair& X)
{
	FLinearColor Col = CrosshairColors[FMath::Clamp(X.ColorIndex, 0, NumCrosshairColors - 1)].Color;
	Col.A = FMath::Clamp(X.Opacity, 0.1f, 1.f);
	const float T = FMath::Max(1.f, X.Thickness * S);
	const float Len = X.Size * S;
	const float Gap = X.Gap * S;
	const bool bDot = X.Style == 0 || X.Style == 2 || X.Style == 4;
	const bool bCross = X.Style == 1 || X.Style == 2 || X.Style == 5;
	const bool bCircle = X.Style == 3 || X.Style == 4;
	const bool bTop = X.Style != 5;

	for (int32 Pass = 0; Pass < 2; ++Pass)
	{
		const bool bOutlinePass = (Pass == 0);
		if (bOutlinePass && !X.bOutline) { continue; }
		const FLinearColor C = bOutlinePass ? FLinearColor(0.f, 0.f, 0.f, Col.A * 0.8f) : Col;
		const float W = bOutlinePass ? T + 2.f * S : T;
		const float Ext = bOutlinePass ? S : 0.f;
		if (bCross)
		{
			HudLine(CX - Gap - Len - Ext, CY, CX - Gap + Ext, CY, C, W);
			HudLine(CX + Gap - Ext, CY, CX + Gap + Len + Ext, CY, C, W);
			HudLine(CX, CY + Gap - Ext, CX, CY + Gap + Len + Ext, C, W);
			if (bTop) { HudLine(CX, CY - Gap - Len - Ext, CX, CY - Gap + Ext, C, W); }
		}
		if (bCircle)
		{
			const float R = Gap + Len * 0.5f;
			const int32 Seg = 28;
			for (int32 I = 0; I < Seg; ++I)
			{
				const float A0 = 2.f * PI * I / Seg;
				const float A1 = 2.f * PI * (I + 1) / Seg;
				DrawLine(CX + R * FMath::Cos(A0), CY + R * FMath::Sin(A0), CX + R * FMath::Cos(A1), CY + R * FMath::Sin(A1), C, W);
			}
		}
		if (bDot)
		{
			const float D = FMath::Max(2.f * S, T * 1.4f) + (bOutlinePass ? 2.f * S : 0.f);
			DrawRect(C, CX - D * 0.5f, CY - D * 0.5f, D, D);
		}
	}
}

void AJIPHUD::DrawCrosshair(float HintScale)
{
	const AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
	const AJIPCharacter* Ch = Cast<AJIPCharacter>(GetOwningPawn());
	const float CX = Canvas->ClipX * 0.5f;
	const float CY = Canvas->ClipY * 0.5f;
	const bool bAim = Ch && Ch->GetAimedCard() != INDEX_NONE;
	float HintY = CY + 22.f * HintScale;

	if (const FJIPCrosshair* X = GetCrosshair())
	{
		DrawCrosshairShape(CX, CY, *X);
		HintY = FMath::Max(HintY, CY + (X->Size + X->Gap + 7.f) * S);
	}
	else
	{
		Box(CX - 1.5f * S, CY - 1.5f * S, 3.f * S, 3.f * S, FLinearColor::White);
	}

	if (GM->GetHandRevealTimeLeft() > 0.f || GM->GetJokerRevealTimeLeft() > 0.f) { return; }
	if (Ch && Ch->IsBuildSelected() && !Ch->IsConveyorChaining() && !Ch->GetMovingMachine()
		&& Ch->GetAimedScreen() >= 0)
	{
		Label(Controls(GM, JIP_TR("Tap [LMB] to inspect", "[LMB] 短押しで拡大")), CX, CY - 90.f * S, HudGold, GEngine->GetMediumFont(), 1.f, 1);
	}
	if (!Ch || Ch->IsDigging() || Ch->IsBuildSelected()) { return; }
	// 装置の案内と重なるときは札・拡大の操作を照準の上へ。
	if (Ch->GetAimedMachine() || Ch->IsAimingTray()) { HintY = CY - (HintY - CY) - 62.f * HintScale; }
	TGuardValue<float> AimScale(S, HintScale);
	if (bAim && GM->GetField() && Ch->GetAimedScreen() < 0)
	{
		const jip::Card* C = GM->GetField()->GetLiveCardData(Ch->GetAimedCard());
		if (C)
		{
			const FString Name = C->FaceUp ? CardName(*C) : JIP_TR("Face down", "裏向き");
			Label(Name, CX, HintY, FLinearColor::White, GEngine->GetMediumFont(), 1.f, 1);
			const int32 Slot = Ch->GetHotbarSlot();
			const TCHAR* Rmb = Slot == AJIPCharacter::SlotThrow ? JIP_TR("    [RMB] Throw", "    [RMB] 投げる")
				: Slot == AJIPCharacter::SlotBlower ? JIP_TR("    [RMB] Blow", "    [RMB] 吹き飛ばす")
				: Slot == AJIPCharacter::SlotVacuum ? JIP_TR("    [RMB] Vacuum", "    [RMB] 吸い込む") : TEXT("");
			Label(Controls(GM, FString(JIP_TR("[LMB] Pick up    [F] Flip", "[LMB] 拾う    [F] めくる")) + Rmb), CX, HintY + 34.f * S, HudDim, GEngine->GetSmallFont(), 1.f, 1);
		}
	}
	else if (Ch && !Ch->IsConveyorChaining() && !Ch->GetMovingMachine())
	{
		// ジョーカーを飾ったスロットマシンを狙っている: クリックで拡大表示できることを出す
		const int32 Scr = Ch->GetAimedScreen();
		if (Scr >= 0 && GM->GetFoundJokers().IsValidIndex(Scr))
		{
			const jip::JokerDef* J = jip::FindJoker(GM->GetFoundJokers()[Scr]);
			if (J) { Label(UTF8_TO_TCHAR(J->Name), CX, HintY, RarityColor(J->Rarity), GEngine->GetMediumFont(), 1.f, 1); }
			Label(Controls(GM, JIP_TR("[LMB] Take a closer look", "[LMB] 拡大して見る")), CX, HintY + 34.f * S, HudDim, GEngine->GetSmallFont(), 1.f, 1);
		}
	}
}

void AJIPHUD::MenuMove(int32 Delta)
{
	MenuIndex = (MenuIndex + Delta + NumMenuItems) % NumMenuItems;
}

void AJIPHUD::MenuChange(int32 Delta)
{
	FJIPCrosshair* X = GetCrosshair();
	if (!X) { return; }
	switch (MenuIndex)
	{
	case 0: X->Style = (X->Style + Delta + NumCrosshairStyles) % NumCrosshairStyles; break;
	case 1: X->ColorIndex = (X->ColorIndex + Delta + NumCrosshairColors) % NumCrosshairColors; break;
	case 2: X->Opacity = FMath::Clamp(X->Opacity + 0.1f * Delta, 0.2f, 1.f); break;
	case 3: X->Size = FMath::Clamp(X->Size + 1.f * Delta, 2.f, 30.f); break;
	case 4: X->Thickness = FMath::Clamp(X->Thickness + 0.5f * Delta, 1.f, 6.f); break;
	case 5: X->Gap = FMath::Clamp(X->Gap + 1.f * Delta, 0.f, 15.f); break;
	case 6: X->bOutline = !X->bOutline; break;
	case 7:
	{
		const AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
		if (UJIPSaveGame* Save = GM ? GM->GetSave() : nullptr) { Save->bDepositHandCards = !Save->bDepositHandCards; }
		break;
	}
	default: break;
	}
}

// ゲーム進行側から英語で届く通知
static FString HudToast(const FString& Message, const AJIPGameMode* GM)
{
	if (Message == TEXT("Your hands are full. Drop cards at the Discard Tray [Q].") ||
		Message == TEXT("Your box is full. Drop cards at the Discard Tray [Q].") || Message == TEXT("箱がいっぱい。ディスカードトレイで降ろそう [Q]"))
	{
		return JIP_TR("Full. Sell at the Delivery Box [Q].", "所持が満杯。納品ボックスで売ろう [Q]");
	}
	if (Message == TEXT("Benchmark started. Hands off - press [B] to cancel.")) { return JIP_TR("Benchmark running. Press keyboard B to cancel.", "計測中。キーボードの B で中止。"); }
	if (Message == TEXT("Benchmark cancelled.")) { return JIP_TR("Benchmark cancelled.", "計測を中止しました。"); }
	if (Message == TEXT("Benchmark finished. Results are in Saved/Benchmark (F3 to view).")) { return JIP_TR("Benchmark complete. Results in Saved/Benchmark. Press F3 to view.", "計測完了。結果は Saved/Benchmark に保存。F3 で表示。"); }
	if (Message.StartsWith(TEXT("Hint: ")) || Message.StartsWith(TEXT("ヒント: ")))
	{
		if (Message.Contains(TEXT("Press Q")) || Message.Contains(TEXT(" Q "))) { return JIP_TR("Hint: Sell at the green Delivery Box with [Q].", "ヒント: 緑の納品ボックスで [Q] を押すと売れる。"); }
		if (Message.Contains(TEXT("Press Tab")) || Message.Contains(TEXT("Tab で"))) { return JIP_TR("Hint: Spend chips in the skill tree [Tab].", "ヒント: [Tab] でスキルツリーを開き、チップで開放しよう。"); }
		if (Message.Contains(TEXT("[5]"))) { return JIP_TR("Hint: [5] Build    [R] Choose machine    [RMB] Place on floor", "ヒント: [5] 建設    [R] 装置を選ぶ    [RMB] 床に置く"); }
		if (Message.Contains(TEXT(" X ")) || Message.Contains(TEXT("X で"))) { return JIP_TR("Hint: See Jokers on the wall or in the codex [X].", "ヒント: 壁際のスロットか [X] の図鑑でジョーカーを見よう。"); }
	}
	if (Message == TEXT("Keep digging for chips, or press [P] to retreat.")) { return JIP_TR("Keep digging or save and exit from the pause menu.", "掘り続けるか、一時停止メニューでセーブして終了しよう。"); }
	if (!jip::IsJapanese()) { return Message.Replace(TEXT("Discard Tray"), TEXT("Delivery Box")); }
	for (const jip::JokerDef& Def : jip::JokerCatalog())
	{
		if (Message == UTF8_TO_TCHAR(Def.EffectEn)) { return UTF8_TO_TCHAR(Def.EffectJa); }
	}
	if (Message.Contains(TEXT("  -  Find all ")))
	{
		return FString::Printf(TEXT("%s　%s枚からジョーカー%d枚を探そう"), *RunName(GM->GetSetup()), *Num(GM->GetSetup().TotalCards), GM->GetJokersTotal());
	}
	if (Message.StartsWith(TEXT("Discard Tray: ")))
	{
		FString Sale = Message;
		Sale.ReplaceInline(TEXT("Discard Tray: "), TEXT("納品ボックス: "));
		Sale.ReplaceInline(TEXT(" loose"), TEXT("枚（バラ）"));
		Sale.ReplaceInline(TEXT(" mixed sets"), TEXT("組（裏柄混在）"));
		Sale.ReplaceInline(TEXT(" matching sets"), TEXT("組（同じ裏柄）"));
		Sale.ReplaceInline(TEXT(" junk"), TEXT("枚（はずれ）"));
		return Sale;
	}
	if (Message.StartsWith(TEXT("ALL JOKERS FOUND in "))) { return Message.Replace(TEXT("ALL JOKERS FOUND in "), TEXT("全発見  ")); }
	if (Message.StartsWith(TEXT("JOKER!  ")))
	{
		FString Found = Message.Replace(TEXT("JOKER!"), TEXT("ジョーカー発見!"));
		for (int32 I = 0; I < 4; ++I) { Found.ReplaceInline(UTF8_TO_TCHAR(jip::RarityName(static_cast<jip::ERarity>(I))), RarJa[I], ESearchCase::CaseSensitive); }
		return Found;
	}
	if (Message.Contains(TEXT("!  +$")))
	{
		for (int32 I = 1; I <= 8; ++I)
		{
			const FString Name = UTF8_TO_TCHAR(jip::HandName(static_cast<jip::EHand>(I)));
			if (Message.StartsWith(Name + TEXT("!"))) { return FString(HandJa[I]) + Message.Mid(Name.Len()); }
		}
	}
	if (Message == TEXT("Walk up to the Discard Tray to drop your cards.")) { return TEXT("納品ボックスに近づこう"); }
	if (Message == TEXT("You're not carrying any cards.")) { return TEXT("納品できるカードがない"); }
	if (Message == TEXT("Custom card count or seed: this run is unranked.") || Message == TEXT("This run is now unranked.")) { return TEXT("ランキング対象外"); }
	if (Message == TEXT("Lucky Seven! +$5")) { return TEXT("ラッキーセブン! +$5"); }
	if (Message == TEXT("JOKER?! ...it's an advertising card.")) { return TEXT("ジョーカー?! …広告カードだ。"); }
	if (Message == TEXT("JOKER?! ...it's the rules card. Nice try.")) { return TEXT("ジョーカー?! …惜しい、ルール説明だ。"); }
	if (Message == TEXT("JOKER?! ...a bridge score card. Whatever that means.")) { return TEXT("ジョーカー?! …ブリッジの得点表だ。"); }
	return Message.Replace(TEXT("ディスカードトレイ"), TEXT("納品ボックス")).Replace(TEXT("ブロワー"), TEXT("ブロアー"));
}

void AJIPHUD::DrawSaveNotices(AJIPGameMode* GM, float Dt)
{
	float Y = 12.f * S;
	for (FJIPToast& Notice : GM->GetSaveNotices())
	{
		if (Notice.Text.IsEmpty() || Notice.TimeLeft <= 0.f) { continue; }
		const float W = Canvas->ClipX;
		Box(W * 0.02f, Y, W * 0.96f, 36.f * S, FLinearColor(0.f, 0.f, 0.f, 0.92f));
		Label(Notice.Text, W * 0.5f, Y + 3.f * S, Notice.Color, GEngine->GetMediumFont(), 1.4f, 1, W * 0.94f, 28.f * S);
		Y += 38.f * S;
		if (FApp::HasFocus()) { Notice.TimeLeft -= Dt; }
	}
}

void AJIPHUD::DrawToasts(float Desired)
{
	const AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
	const bool bReveal = GM->GetHandRevealTimeLeft() > 0.f || GM->GetJokerRevealTimeLeft() > 0.f;
	float Y = Canvas->ClipY * (bReveal ? 0.105f : 0.16f);
	const float Limit = Canvas->ClipY * 0.4f - (bReveal ? 204.f : 40.f) * S;
	float RowsHeight = 0.f;
	for (const FJIPToast& Row : GM->GetToasts()) { RowsHeight += Row.bBig ? 40.f : 32.f; }
	const float Fit = (Limit - Y) / FMath::Max(1.f, RowsHeight);
	TGuardValue<float> ToastScale(S, bReveal ? S : FMath::Min(Desired, Fit));
	for (const FJIPToast& T : GM->GetToasts())
	{
		FLinearColor C = T.Color;
		C.A = FMath::Clamp(T.TimeLeft / 0.6f, 0.f, 1.f);
		const float Step = (T.bBig ? 40.f : 32.f) * S;
		if (bReveal && Y + Step > Limit) { break; }
		UFont* Face = T.bBig ? GEngine->GetLargeFont() : GEngine->GetMediumFont();
		const float Scale = T.bBig ? 1.2f : 1.1f;
		const FString Msg = Controls(GM, HudToast(T.Text, GM));
		// 通知が少ないときは長い文を折り返し、極端な縮小を避ける
		if (GM->GetToasts().Num() <= 2 && !bReveal)
		{
			const TArray<FString> Lines = WrapLines(Msg, Face, Scale, NoticeWidth);
			const float Budget = (Limit - Canvas->ClipY * 0.16f) / GM->GetToasts().Num();
			const float LineStep = FMath::Min(Step, Budget / FMath::Max(1, Lines.Num()));
			for (const FString& Line : Lines)
			{
				Label(Line, NoticeX, Y, C, Face, Scale, 1, NoticeWidth, LineStep - 4.f * S, false);
				Y += LineStep;
			}
		}
		else
		{
			Label(Msg, NoticeX, Y, C, Face, Scale, 1, NoticeWidth, Step - 5.f * S, false);
			Y += Step;
		}
	}
	const FString Bench = GM->GetBenchStatus();
	if (!Bench.IsEmpty())
	{
		Label(Bench, NoticeX, Canvas->ClipY * 0.12f, FLinearColor(0.6f, 0.9f, 1.f), GEngine->GetLargeFont(), 1.f, 1, NoticeWidth, 28.f * S);
	}
}

void AJIPHUD::DrawSeer()
{
	const AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
	if (GM->GetHandRevealTimeLeft() > 0.f || GM->GetJokerRevealTimeLeft() > 0.f) { return; }
	// 目印は対象を追い、文字は通知と照準の間にまとめる
	const float CaptionY = Canvas->ClipY * 0.4f - 34.f * S;
	const float CellW = NoticeWidth / 3.f;
#if JIP_DEBUG_TOOLS
	// テスト用の目印 (F10): いちばん近いジョーカーに、金色の光の柱と距離を出す
	{
		FVector BT;
		if (GM->GetTestBeacon(BT))
		{
			const APlayerController* BPC = GetOwningPlayerController();
			const bool bFront = !BPC || !BPC->PlayerCameraManager
				|| FVector::DotProduct(BT - BPC->PlayerCameraManager->GetCameraLocation(), BPC->PlayerCameraManager->GetCameraRotation().Vector()) > 0.0;
			if (bFront)
			{
				const FVector Scr = Project(BT, false);
				const float BX = FMath::Clamp(static_cast<float>(Scr.X), 126.f * S, Canvas->ClipX - 126.f * S);
				const float BY = FMath::Clamp(static_cast<float>(Scr.Y), 30.f * S, Canvas->ClipY - 90.f * S);
				const float Pu = bReduceFlashing ? 0.85f : 0.6f + 0.4f * FMath::Sin(GetWorld()->GetTimeSeconds() * 6.f);
				for (int32 K = 0; K < 3; ++K)
				{
					const float Wd = (40.f - 12.f * K) * S;
					DrawRect(FLinearColor(1.f, 0.85f, 0.3f, (0.18f + 0.20f * K) * Pu), BX - Wd * 0.5f, 0.f, Wd, BY);   // 光の柱
				}
				Frame(BX - 24.f * S, BY - 24.f * S, 48.f * S, 48.f * S, FLinearColor(1.f, 0.9f, 0.4f, Pu), 4.f);
				float Dm = 0.f;
				if (BPC && BPC->GetPawn()) { Dm = static_cast<float>(FVector::Dist(BT, BPC->GetPawn()->GetActorLocation())) / 100.f; }
				Label(FString::Printf(TEXT("%s  %.0fm"), JIP_TR("JOKER", "ジョーカー"), Dm), NoticeX - CellW, CaptionY, FLinearColor(1.f, 0.9f, 0.4f), GEngine->GetMediumFont(), 1.4f, 1, CellW - 14.f * S, 27.f * S);
			}
		}
	}
#endif
	// 最後のミッションで表に出したジョーカー: 拾うまで、金色の目印と距離を出す (画面の外なら端に寄せる)
	{
		FVector GT;
		const APlayerController* GPC = GetOwningPlayerController();
		if (GM->GetGuideJokerTarget(GT) && GPC && GPC->PlayerCameraManager)
		{
			const FVector CamLoc = GPC->PlayerCameraManager->GetCameraLocation();
			const FVector CamDir = GPC->PlayerCameraManager->GetCameraRotation().Vector();
			FVector Scr = Project(GT, false);
			const bool bBehind = FVector::DotProduct(GT - CamLoc, CamDir) <= 0.0;
			if (bBehind) { Scr.X = Canvas->ClipX - Scr.X; Scr.Y = Canvas->ClipY - 40.f * S; }   // 後ろにあるときは、画面の下の端へ
			const float M = 100.f * S;
			const float GX = FMath::Clamp(static_cast<float>(Scr.X), M, Canvas->ClipX - M);
			const float GY = FMath::Clamp(static_cast<float>(Scr.Y), M, Canvas->ClipY - M * 2.5f);
			const float Pu = bReduceFlashing ? 0.85f : 0.6f + 0.4f * FMath::Sin(GetWorld()->GetTimeSeconds() * 6.f);
			const float R = (18.f + 6.f * Pu) * S;
			HudLine(GX, GY - R, GX + R, GY, FLinearColor(1.f, 0.85f, 0.3f, Pu), 3.f * S);
			HudLine(GX + R, GY, GX, GY + R, FLinearColor(1.f, 0.85f, 0.3f, Pu), 3.f * S);
			HudLine(GX, GY + R, GX - R, GY, FLinearColor(1.f, 0.85f, 0.3f, Pu), 3.f * S);
			HudLine(GX - R, GY, GX, GY - R, FLinearColor(1.f, 0.85f, 0.3f, Pu), 3.f * S);
			const float Dm = GPC->GetPawn() ? static_cast<float>(FVector::Dist(GT, GPC->GetPawn()->GetActorLocation())) / 100.f : 0.f;
			Label(FString::Printf(TEXT("%s  %.0fm"), JIP_TR("JOKER", "ジョーカー"), Dm), NoticeX, CaptionY, FLinearColor(1.f, 0.85f, 0.3f), GEngine->GetMediumFont(), 1.1f, 1, CellW - 14.f * S, 27.f * S);
		}
	}
	FVector Target;
	if (!GM->GetSeerTarget(Target)) { return; }
	if (const APlayerController* PC = GetOwningPlayerController())
	{
		if (PC->PlayerCameraManager)
		{
			const FVector CamLoc = PC->PlayerCameraManager->GetCameraLocation();
			const FVector CamDir = PC->PlayerCameraManager->GetCameraRotation().Vector();
			if (FVector::DotProduct(Target - CamLoc, CamDir) <= 0.0) { return; } // 背後
		}
	}
	const FVector Screen = Project(Target, false);
	const float X = FMath::Clamp(static_cast<float>(Screen.X), 30.f * S, Canvas->ClipX - 30.f * S);
	const float Y = FMath::Clamp(static_cast<float>(Screen.Y), 30.f * S, Canvas->ClipY - 70.f * S);
	const float Pulse = bReduceFlashing ? 0.85f : 0.6f + 0.4f * FMath::Sin(GetWorld()->GetTimeSeconds() * 8.f);
	Frame(X - 14.f * S, Y - 14.f * S, 28.f * S, 28.f * S, FLinearColor(0.9f, 0.5f, 1.f, Pulse), 3.f);
	Label(FString::Printf(TEXT("The Seer  %.0fs"), GM->GetSeerTimeLeft()), NoticeX + CellW, CaptionY, FLinearColor(0.9f, 0.5f, 1.f), GEngine->GetSmallFont(), 1.f, 1, CellW - 14.f * S, 27.f * S);
}

// ---- ジョーカーの拡大表示 (スロットマシンの画面をクリック) ----
void AJIPHUD::DrawJokerInspect()
{
	const AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
	const TArray<int32>& Found = GM->GetFoundJokers();
	const int32 Idx = GM->GetInspectIndex();
	if (!Found.IsValidIndex(Idx)) { return; }
	const jip::JokerDef* J = jip::FindJoker(Found[Idx]);
	if (!J) { return; }
	UFont* Big = GEngine->GetLargeFont();
	UFont* Mid = GEngine->GetMediumFont();
	static TWeakObjectPtr<UFont> CrispFont2;
	if (!CrispFont2.IsValid()) { CrispFont2 = LoadObject<UFont>(nullptr, TEXT("/Engine/EngineFonts/RobotoDistanceField.RobotoDistanceField")); }
	UFont* Crisp = CrispFont2.IsValid() ? CrispFont2.Get() : Big;
	const float W = Canvas->ClipX, H = Canvas->ClipY;
	const float Ease = 1.f;   // no animation in the inspect view (stutter fix)
	const FLinearColor Rc = RarityColor(J->Rarity);

	// ---- 日本語名・ひとこと ----
	static const TCHAR* NameJa[10] = { TEXT("ランナー"), TEXT("モグラ"), TEXT("ためこみ屋"), TEXT("マジシャン"), TEXT("ケチ"), TEXT("ギャンブラー"), TEXT("梱包屋"), TEXT("現場監督"), TEXT("予言者"), TEXT("ディーラー") };
	static const TCHAR* FlavorEn[10] = {
		TEXT("Never stops. Never looks back at the pile."), TEXT("Dig first. Ask questions later."),
		TEXT("One more pocket. There is always one more pocket."), TEXT("Pick a card. Any card. ...Yes, that one's mine too."),
		TEXT("Every chip counts. Especially the ones that aren't yours."), TEXT("The house always wins. The house is nervous tonight."),
		TEXT("52 cards, one band, zero regrets."), TEXT("Safety first. Production second. Jokes third."),
		TEXT("I know your next card. Don't rush me."), TEXT("Whatever that means.") };
	static const TCHAR* FlavorJa[10] = {
		TEXT("止まらない。山なんて、振り返らない。"), TEXT("まず掘れ。話はそれからだ。"),
		TEXT("ポケットはあと一つ。いつだって、あと一つ。"), TEXT("好きなカードを1枚。…それも、私のだ。"),
		TEXT("1チップも見逃さない。たとえ他人のでも。"), TEXT("胴元はいつも勝つ。今夜の胴元は、少し震えている。"),
		TEXT("52枚、帯ひとつ、後悔なし。"), TEXT("安全第一。生産第二。冗談は第三。"),
		TEXT("君が次に引くカードを、もう知っている。急かさないでくれ。"), TEXT("…それが何を意味するにせよ。") };
	const int32 Ri = FMath::Clamp(static_cast<int32>(J->Rarity), 0, 3);
	const int32 Ji = FMath::Clamp(J->Id - 1, 0, 9);

	// ---- 背景: 3D の世界は描かない (重くてカクつくので)。暗い藍色 + 札の色の光 ----
	Box(0.f, 0.f, W, H, FLinearColor(0.012f, 0.012f, 0.04f, 1.f));
	const float CardH = H * 0.78f * (0.9f + 0.1f * Ease);
	const float CardW = CardH * (6.3f / 8.8f);
	const float CX = W * 0.31f, CY = H * 0.5f;
	for (int32 K = 0; K < 6; ++K)
	{
		const float R = CardH * (0.95f - 0.11f * K);
		FillDisc(CX, CY, R, FLinearColor(Rc.R, Rc.G, Rc.B, (0.035f + 0.02f * K) * Ease));
	}
	// 放射状の光の筋 (ゆっくり回る)
	for (int32 K = 0; K < 18; ++K)
	{
		const float A = (2.f * PI * K / 18.f) + 0.f;
		const float R0 = CardH * 0.54f, R1 = CardH * (0.62f + 0.07f * FMath::Sin(K * 1.7f));
		HudLine(CX + FMath::Cos(A) * R0, CY + FMath::Sin(A) * R0, CX + FMath::Cos(A) * R1, CY + FMath::Sin(A) * R1, FLinearColor(Rc.R, Rc.G, Rc.B, 0.16f * Ease), 7.f * S);
	}

	// ---- カード: 3D のように回る (縦の細い帯に分けて、遠近をつけて描く。裏も見える) ----
	{
		const float Ang = 0.f;   // 回さない (正面を向けて、ふわふわ浮かせるだけ)
		const float Cs = FMath::Cos(Ang), Sn = FMath::Sin(Ang);
		const bool bFront = Cs >= 0.f;
		const float HW = CardW * 0.5f * (0.6f + 0.4f * Ease);
		const float Cam = CardW * 3.4f;                     // 視点からカードまでの距離
		const float CY2 = CY;
		// 床に落ちる影
		for (int32 K = -8; K <= 8; ++K)
		{
			const float T = static_cast<float>(K) / 8.f;
			const float Hw = HW * FMath::Abs(Cs) * FMath::Sqrt(1.f - T * T) * 1.05f + 6.f * S;
			Box(CX - Hw, CY + CardH * 0.5f + 26.f * S + K * 3.f * S, Hw * 2.f, 3.f * S, FLinearColor(0.f, 0.f, 0.f, 0.25f * Ease * (1.f - FMath::Abs(T) * 0.6f)));
		}
		if (Atlas && Atlas->GetResource())
		{
			jip::Card Cd;
			Cd.Kind = static_cast<uint8>(jip::ECardKind::Joker);
			Cd.JokerId = static_cast<uint8>(J->Id);
			Cd.Back = 0;
			const int32 Index = bFront ? jip::AtlasFrontIndex(Cd) : jip::AtlasBackIndex(Cd);
			const float CU = 1.f / static_cast<float>(jip::AtlasCols), CV = 1.f / static_cast<float>(jip::AtlasRows);
			const float U0 = (static_cast<float>(Index % jip::AtlasCols) + 0.03f) * CU, V0 = (static_cast<float>(Index / jip::AtlasCols) + 0.03f) * CV;
			const float DU = 0.94f * CU, DV = 0.94f * CV;
			const int32 N = 96;
			auto Proj = [&](float U, float& OutX, float& OutP)
			{
				const float X3 = U * HW * Cs;
				const float Z3 = U * HW * Sn;
				OutP = Cam / (Cam + Z3);
				OutX = CX + X3 * OutP;
			};
			for (int32 I = 0; I < N; ++I)
			{
				const float Ua = -1.f + 2.f * I / N, Ub = -1.f + 2.f * (I + 1) / N;
				float Xa, Pa, Xb, Pb;
				Proj(Ua, Xa, Pa);
				Proj(Ub, Xb, Pb);
				float Ta = (Ua + 1.f) * 0.5f, Tb = (Ub + 1.f) * 0.5f;
				if (!bFront) { Ta = 1.f - Ta; Tb = 1.f - Tb; }   // 裏は、向こう側から見るので左右が逆
				if (Xb < Xa) { Swap(Xa, Xb); Swap(Ta, Tb); Swap(Pa, Pb); }
				const float Hs = CardH * 0.25f * (Pa + Pb);
				float Lit = FMath::Lerp(0.4f, 1.f, FMath::Abs(Cs));                                  // 横を向くほど暗く
				DrawTexture(Atlas, Xa, CY2 - Hs, FMath::Max(1.f, Xb - Xa + 1.f), Hs * 2.f, U0 + FMath::Min(Ta, Tb) * DU, V0, FMath::Max(0.0005f, FMath::Abs(Tb - Ta) * DU), DV,
					FLinearColor(Lit, Lit, Lit, Ease), BLEND_Translucent);
			}
		}
	}

	// ---- 右: 説明 (下から順にふわっと出る) ----
	const float TX = W * 0.58f;
	const float TW = W * 0.38f;
	auto Rise = [&](float) { return 1.f; };
	{
		const float A = Rise(0.05f);
		Label(FString::Printf(TEXT("%s  No.%02d"), JIP_TR("JOKER", "ジョーカー"), J->Id), TX, H * 0.17f, FLinearColor(Rc.R, Rc.G, Rc.B, A), Mid, 1.7f, 0, TW, H * 0.04f);
		Box(TX, H * 0.215f, TW * A, 3.f * S, FLinearColor(Rc.R, Rc.G, Rc.B, 0.9f));
	}
	{
		const float A = Rise(0.12f);
		Label(UTF8_TO_TCHAR(J->Name), TX, H * 0.225f, FLinearColor(1.f, 1.f, 1.f, A), Crisp, 3.4f, 0, TW, H * 0.10f);
		if (jip::IsJapanese()) { Label(NameJa[Ji], TX, H * 0.335f, FLinearColor(Rc.R, Rc.G, Rc.B, A), Mid, 2.2f, 0, TW, H * 0.06f); }
	}
	{
		const float A = Rise(0.2f);
		FString Stars;
		for (int32 K = 0; K <= Ri; ++K) { Stars += TEXT("\u2605 "); }
		Label(Stars, TX, H * 0.4f, FLinearColor(1.f, 0.82f, 0.3f, A), Mid, 2.0f, 0, 210.f * S, H * 0.06f);
		Label(HudRarity(J->Rarity), TX + 220.f * S, H * 0.405f, FLinearColor(Rc.R, Rc.G, Rc.B, A), Mid, 1.6f);
	}
	{
		const float A = Rise(0.3f);
		Box(TX, H * 0.455f, TW, 2.f * S, FLinearColor(1.f, 1.f, 1.f, 0.18f * A));
		Label(JIP_TR("EFFECT", "効果"), TX, H * 0.47f, FLinearColor(0.7f, 0.7f, 0.75f, A), Mid, 1.4f, 0, TW, H * 0.035f);
		Label(jip::IsJapanese() ? FString(UTF8_TO_TCHAR(J->EffectJa)) : FString(UTF8_TO_TCHAR(J->EffectEn)), TX, H * 0.51f, FLinearColor(1.f, 0.95f, 0.8f, A), Mid, 1.9f, 0, TW, H * 0.06f);
		Label(JIP_TR("This effect lasts for the rest of the run.", "この効果は、このランのあいだ続く。"), TX, H * 0.575f, FLinearColor(0.62f, 0.62f, 0.68f, A), Mid, 1.3f, 0, TW, H * 0.035f);
	}
	{
		const float A = Rise(0.42f);
		Box(TX, H * 0.615f, TW, 2.f * S, FLinearColor(1.f, 1.f, 1.f, 0.18f * A));
		Label(FString::Printf(TEXT("\"%s\""), jip::IsJapanese() ? FlavorJa[Ji] : FlavorEn[Ji]), TX, H * 0.65f, FLinearColor(0.82f, 0.82f, 0.9f, A), Mid, 1.6f, 0, TW, H * 0.09f);
	}
	{
		const float A = Rise(0.55f);
		Label(jip::IsJapanese() ? FString::Printf(TEXT("%d 枚目に見つけたジョーカー  (%d / %d)"), Idx + 1, Found.Num(), GM->GetJokersTotal())
			: FString::Printf(TEXT("Found %d of %d  (%d / %d in this run)"), Idx + 1, Found.Num(), Found.Num(), GM->GetJokersTotal()), TX, H * 0.75f, FLinearColor(0.6f, 0.9f, 0.7f, A), Mid, 1.5f, 0, TW, H * 0.08f);

	}
	Label(UsesGamepad() ? (Found.Num() > 1 ? JIP_TR("Left/Right: previous / next    [B] Close", "左右で前後のジョーカー    [B] 閉じる") : JIP_TR("[B] Close", "[B] 閉じる"))
		: Found.Num() > 1 ? JIP_TR("[A/D / wheel] Prev / Next     [Click / Esc] Close", "[A/D・ホイール] 前後のジョーカー     [クリック / Esc] 閉じる")
		: JIP_TR("[Click / Esc] Close", "[クリック / Esc] 閉じる"), W * 0.5f, H - 44.f * S, HudDim, Mid, 1.3f, 1);
}

// ---- 図鑑 ----
void AJIPHUD::DrawCodex()
{
	const AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
	const UJIPSaveGame* Save = GM->GetSave();
	UFont* Mid = GEngine->GetMediumFont();
	const float JokerW = 900.f * S;       // ジョーカー一覧
	const float HandW = 720.f * S;        // ポーカー役
	const float W = JokerW + HandW;
	const float H = 830.f * S;
	const float X0 = (Canvas->ClipX - W) * 0.5f;
	const float Y0 = (Canvas->ClipY - H) * 0.5f;
	Box(X0, Y0, W, H, FLinearColor(0.f, 0.f, 0.f, 0.86f));
	Frame(X0, Y0, W, H, HudGold, 2.f);
	Label(JIP_TR("JOKER CODEX", "ジョーカー図鑑"), X0 + JokerW * 0.5f, Y0 + 14.f * S, HudGold, GEngine->GetLargeFont(), 1.2f, 1);

	// アトラスのカード1枚を、色を掛けて描く (見つけていないジョーカーは真っ黒)
	auto CardTinted = [&](int32 AtlasIndex, float X, float Y, float CW, const FLinearColor& Tint)
	{
		if (!Atlas) { return; }
		const float CU = 1.f / static_cast<float>(jip::AtlasCols), CV = 1.f / static_cast<float>(jip::AtlasRows);
		const float U0 = (static_cast<float>(AtlasIndex % jip::AtlasCols) + 0.03f) * CU, V0 = (static_cast<float>(AtlasIndex / jip::AtlasCols) + 0.03f) * CV;
		DrawTexture(Atlas, X, Y, CW, CW * (8.8f / 6.3f), U0, V0, 0.94f * CU, 0.94f * CV, Tint, BLEND_Translucent);
	};

	// ---- ポーカー役: サンプルのカードと、作った回数 (通算) ----
	{
		// サンプル (スート: 0 スペード / 1 ハート / 2 ダイヤ / 3 クラブ。ハートを中心に)
		struct FSample { int32 Suit, Rank; };
		static const FSample Samples[9][5] = {
			{},
			{ { 1, 13 }, { 0, 13 }, { 1, 7 }, { 2, 7 }, { 1, 2 } },       // ツーペア
			{ { 1, 9 }, { 0, 9 }, { 2, 9 }, { 1, 4 }, { 3, 2 } },         // スリーカード
			{ { 1, 5 }, { 0, 6 }, { 1, 7 }, { 3, 8 }, { 1, 9 } },         // ストレート
			{ { 1, 1 }, { 1, 11 }, { 1, 8 }, { 1, 5 }, { 1, 3 } },        // フラッシュ
			{ { 1, 12 }, { 0, 12 }, { 2, 12 }, { 1, 5 }, { 3, 5 } },      // フルハウス
			{ { 1, 8 }, { 0, 8 }, { 2, 8 }, { 3, 8 }, { 1, 13 } },        // フォーカード
			{ { 1, 5 }, { 1, 6 }, { 1, 7 }, { 1, 8 }, { 1, 9 } },         // ストレートフラッシュ
			{ { 1, 10 }, { 1, 11 }, { 1, 12 }, { 1, 13 }, { 1, 1 } },     // ロイヤルフラッシュ
		};
		const float HX = X0 + JokerW;
		Box(HX, Y0 + 14.f * S, 2.f * S, H - 28.f * S, FLinearColor(1.f, 0.82f, 0.35f, 0.35f));
		Label(JIP_TR("POKER HANDS", "ポーカー役"), HX + HandW * 0.5f, Y0 + 14.f * S, HudGold, GEngine->GetLargeFont(), 1.2f, 1);
		int32 Total = 0;
		const float CardW = 48.f * S;
		for (int32 K = 1; K <= 8; ++K)
		{
			const jip::EHand Hand = static_cast<jip::EHand>(K);
			const int32 Cnt = (Save && Save->HandCounts.IsValidIndex(K)) ? Save->HandCounts[K] : 0;
			Total += Cnt;
			const float Y = Y0 + 62.f * S + (K - 1) * 80.f * S;
			const bool bMade = Cnt > 0;
			const FLinearColor C = bMade ? (K >= 7 ? FLinearColor(1.f, 0.8f, 0.2f) : FLinearColor(0.6f, 1.f, 0.7f)) : FLinearColor(0.5f, 0.5f, 0.52f);
			Label(jip::IsJapanese() ? HandJa[K] : UTF8_TO_TCHAR(jip::HandName(Hand)), HX + 24.f * S, Y + 12.f * S, C, Mid, 1.15f, 0, 204.f * S, 26.f * S);
			Label(FString::Printf(TEXT("+%s"), *Money(jip::HandBonusCents(Hand))), HX + 24.f * S, Y + 40.f * S, HudDim, GEngine->GetSmallFont(), 1.0f);
			for (int32 Cd = 0; Cd < 5; ++Cd)
			{
				const FSample& Sm = Samples[K][Cd];
				const float Tint = bMade ? 1.f : 0.45f;
				CardTinted(Sm.Suit * 13 + Sm.Rank - 1, HX + 236.f * S + Cd * (CardW + 6.f * S), Y, CardW, FLinearColor(Tint, Tint, Tint, 1.f));
			}
			Label(FText::AsNumber(Cnt).ToString() + JIPLoc::Localize(JIP_TR("x", "回")), HX + HandW - 24.f * S, Y + 20.f * S, bMade ? FLinearColor::White : HudDim, Mid, 1.35f, 2, 184.f * S, 42.f * S);
		}
		const float TY = Y0 + 62.f * S + 8.f * 80.f * S;
		Box(HX + 24.f * S, TY + 2.f * S, HandW - 48.f * S, 1.f * S, FLinearColor(1.f, 1.f, 1.f, 0.25f));
		Label(JIP_TR("Total", "合計"), HX + 24.f * S, TY + 12.f * S, HudDim, Mid, 1.05f);
		Label(FText::AsNumber(Total).ToString() + JIPLoc::Localize(JIP_TR("x", "回")), HX + HandW - 24.f * S, TY + 10.f * S, HudGold, Mid, 1.35f, 2);
	}

	int32 Row = 0;
	for (const jip::JokerDef& J : jip::JokerCatalog())
	{
		const bool bThisRun = GM->GetFoundJokers().Contains(J.Id);
		const bool bSeen = bThisRun;   // 効果はランごとにリセットされるので、前のランで見つけたものは真っ黒
		const float Y = Y0 + 62.f * S + Row * 74.f * S;
		const float X = X0 + 24.f * S;
		FLinearColor C = RarityColor(J.Rarity);
		if (!bThisRun) { C *= 0.55f; C.A = 1.f; }
		// 小さなサンプル: 見つけたジョーカーは絵柄、まだのものは真っ黒
		const float CW = 44.f * S;
		jip::Card Cd;
		Cd.Kind = static_cast<uint8>(jip::ECardKind::Joker);
		Cd.JokerId = static_cast<uint8>(J.Id);
		if (bSeen) { CardTinted(jip::AtlasFrontIndex(Cd), X, Y - 4.f * S, CW, FLinearColor::White); }
		else
		{
			CardTinted(jip::AtlasFrontIndex(Cd), X, Y - 4.f * S, CW, FLinearColor(0.f, 0.f, 0.f, 1.f));
			Frame(X, Y - 4.f * S, CW, CW * (8.8f / 6.3f), FLinearColor(0.25f, 0.25f, 0.28f), 1.f);
		}
		const float TX = X + CW + 14.f * S;
		const float TextY = Y + 8.f * S;
		Label(FString::Printf(TEXT("%02d  %s"), J.Id, bSeen ? UTF8_TO_TCHAR(J.Name) : TEXT("???")), TX, TextY, C, Mid, 1.1f);
		Label(bSeen ? (jip::IsJapanese() ? FString(UTF8_TO_TCHAR(J.EffectJa)) : FString(UTF8_TO_TCHAR(J.EffectEn))) : HudRarity(J.Rarity), TX + 36.f * S, TextY + 28.f * S, HudDim, Mid, 1.05f, 0, JokerW - 144.f * S, 30.f * S);
		++Row;
	}
	Label(UsesGamepad() ? JIP_TR("[B] Close", "[B] 閉じる") : JIP_TR("[Esc] Close", "[Esc] 閉じる"), X0 + W * 0.5f, Y0 + H - 30.f * S, HudDim, Mid, 1.f, 1);
}

// ============================================================================
// タイトル・一時停止メニュー・ロード画面
// ============================================================================
void AJIPHUD::UiSyncPhase()
{
	const AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
	const EJIPPhase P = GM->GetPhase();
	if (bUiPhaseInit && static_cast<uint8>(P) == UiPhase) { return; }
	bUiPhaseInit = true;
	UiPhase = static_cast<uint8>(P);
	UiSel = 0;
	if (P == EJIPPhase::Title)
	{
		const UJIPSaveGame* Save = GM->GetSave();
		Ui = (Save && Save->Options.Language >= 0) ? EUi::TitleMain : EUi::TitleLanguage;
	}
	else if (P == EJIPPhase::Paused) { Ui = EUi::PauseMain; }
	else { Ui = EUi::None; }
}

void AJIPHUD::UiItems(TArray<FUiItem>& Out) const
{
	const AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
	auto Add = [&Out](const FString& L, bool bEnabled = true) { FUiItem I; I.Label = L; I.bEnabled = bEnabled; Out.Add(I); };
	switch (Ui)
	{
	case EUi::TitleLanguage:
		Add(TEXT("日本語")); Add(TEXT("English")); Add(TEXT("简体中文"));
		break;
	case EUi::TitleMain:
		Add(JIP_TR("NEW GAME", "ニューゲーム"));
		Add(JIP_TR("CONTINUE", "つづきから"), GM->HasContinue());
		Add(JIP_TR("RANKING", "ランキング"));
		Add(JIP_TR("OPTIONS", "設定"));
		Add(JIP_TR("QUIT", "終了"));
		break;
	case EUi::TitleQuit:
	case EUi::PauseConfirmQuit:
		Add(JIP_TR("Quit", "終了する")); Add(JIP_TR("Cancel", "やめる"));
		break;
	case EUi::TitleNewConfirm:
		Add(JIP_TR("Start over", "最初から始める")); Add(JIP_TR("Cancel", "やめる"));
		break;
	case EUi::PauseConfirmTitle:
		Add(GM->IsNoSaveRun() ? JIP_TR("Return to title", "タイトルへ戻る") : JIP_TR("Save and return to title", "セーブしてタイトルへ戻る")); Add(JIP_TR("Cancel", "やめる"));
		break;
	case EUi::TitleNewSize:
		Add(JIP_TR("2,000,000 cards   Small", "200万枚   小さな山"));
		Add(JIP_TR("20,000,000 cards   Standard", "2000万枚   ふつうの山"));
		Add(JIP_TR("200,000,000 cards   Towering", "2億枚   そびえる山"));
		Add(JIP_TR("BACK", "戻る"));
		break;
	case EUi::TitleRanking:
		for (int32 C = 0; C < JIPRanking::NumCats; ++C) { Add(jip::IsJapanese() ? JIPRanking::Cat(C).NameJa : JIPRanking::Cat(C).NameEn); }
		Add(JIP_TR("BACK", "戻る"));
		for (int32 P = 0; P < JIPRanking::NumPeriods; ++P) { Add(JIPRanking::PeriodName(P, jip::IsJapanese())); }
		for (int32 Sz = 0; Sz < JIPRanking::NumSizes; ++Sz) { Add(JIPRanking::SizeName(Sz, jip::IsJapanese())); }
		break;
	case EUi::PauseMain:
		Add(JIP_TR("Resume", "再開"));
		Add(JIP_TR("Options", "設定"));
		Add(JIP_TR("Crosshair", "照準の設定"));
		Add(GM->IsNoSaveRun() ? JIP_TR("Return to title", "タイトルへ戻る") : JIP_TR("Save and return to title", "セーブしてタイトルへ戻る"));
		Add(GM->IsNoSaveRun() ? JIP_TR("Quit game", "ゲームを終了") : JIP_TR("Save and quit game", "セーブしてゲームを終了"));
		break;
	default: break;
	}
}

void AJIPHUD::UiNav(int32 Dir)
{
	if (Ui == EUi::PauseCrosshair) { MenuMove(Dir); return; }
	TArray<FUiItem> Items;
	UiItems(Items);
	if (Items.Num() == 0) { return; }
	for (int32 Step = 0; Step < Items.Num(); ++Step)
	{
		const int32 N = (UiSel + Dir * (Step + 1) % Items.Num() + Items.Num() * 2) % Items.Num();
		if (Items[N].bEnabled)
		{
			if (N != UiSel) { JIPAudio::Play(this, EJIPSound::UIMove, 0.5f); }
			UiSel = N;
			return;
		}
	}
}

void AJIPHUD::UiAdjust(int32 Dir)
{
	if (Ui == EUi::PauseCrosshair) { MenuChange(Dir); return; }
	if (Ui == EUi::TitleRanking) { RankPeriod = (RankPeriod + Dir + JIPRanking::NumPeriods) % JIPRanking::NumPeriods; JIPAudio::Play(this, EJIPSound::UIMove, 0.5f); return; }
	if (Ui == EUi::TitleQuit || Ui == EUi::PauseConfirmQuit || Ui == EUi::PauseConfirmTitle || Ui == EUi::TitleNewConfirm) { UiNav(Dir); }
}

void AJIPHUD::UiConfirm()
{
	TArray<FUiItem> Items;
	UiItems(Items);
	if (Items.IsValidIndex(UiSel) && Items[UiSel].bEnabled) { UiActivate(UiSel); }
}

void AJIPHUD::UiBack()
{
	AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
	JIPAudio::Play(this, EJIPSound::UIOpen, 0.5f, 0.85f);
	switch (Ui)
	{
	case EUi::TitleMain: Ui = EUi::TitleQuit; UiSel = 1; break;
	case EUi::TitleQuit: Ui = EUi::TitleMain; UiSel = 4; break;
	case EUi::TitleRanking: Ui = EUi::TitleMain; UiSel = 2; break;
	case EUi::TitleNewConfirm: Ui = EUi::TitleMain; UiSel = 0; break;
	case EUi::TitleNewSize: Ui = EUi::TitleMain; UiSel = 0; break;
	case EUi::PauseMain:
		if (GM->GetSave()) { GM->GetSave()->Save(); }
		GM->TogglePause();
		break;
	case EUi::PauseCrosshair: Ui = EUi::PauseMain; UiSel = 2; break;
	case EUi::PauseConfirmTitle: Ui = EUi::PauseMain; UiSel = 3; break;
	case EUi::PauseConfirmQuit: Ui = EUi::PauseMain; UiSel = 4; break;
	default: break;
	}
}

void AJIPHUD::UiActivate(int32 Index)
{
	AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
	JIPAudio::Play(this, EJIPSound::UIOpen, 0.6f);
	switch (Ui)
	{
	case EUi::TitleLanguage:
		if (Index >= 0 && Index <= 2) { GM->SetLanguage(Index); Ui = EUi::TitleMain; UiSel = 0; }
		break;
	case EUi::TitleMain:
		if (Index == 0)
		{
			if (GM->HasContinue()) { Ui = EUi::TitleNewConfirm; UiSel = 1; }   // いまのセーブが消えるので、確認する
			else { Ui = EUi::TitleNewSize; UiSel = 1; }
		}
		else if (Index == 1) { GM->StartContinue(); }
		else if (Index == 2) { Ui = EUi::TitleRanking; UiSel = 0; }
		else if (Index == 3) { GM->ToggleOptions(); }
		else if (Index == 4) { Ui = EUi::TitleQuit; UiSel = 1; }
		break;
	case EUi::TitleQuit:
		if (Index == 0) { GM->QuitToDesktop(); } else { Ui = EUi::TitleMain; UiSel = 4; }
		break;
	case EUi::TitleNewConfirm:
		if (Index == 0) { Ui = EUi::TitleNewSize; UiSel = 1; } else { Ui = EUi::TitleMain; UiSel = 0; }   // セーブは、山の大きさを選んで始めるときに消す
		break;
	case EUi::TitleNewSize:
		if (Index >= 0 && Index <= 2)
		{
			static const int64 Sizes[3] = { 2000000, 20000000, 200000000 };
			GM->SetNewGameCards(Sizes[Index]);
			GM->StartNewGame(GM->HasContinue());
		}
		else { Ui = EUi::TitleMain; UiSel = 0; }
		break;
	case EUi::TitleRanking:
		if (Index < JIPRanking::NumCats) { RankCat = Index; }
		else if (Index == JIPRanking::NumCats) { Ui = EUi::TitleMain; UiSel = 2; }
		else if (Index - JIPRanking::NumCats - 1 < JIPRanking::NumPeriods) { RankPeriod = Index - JIPRanking::NumCats - 1; }
		else { RankSize = Index - JIPRanking::NumCats - 1 - JIPRanking::NumPeriods; }
		break;
	case EUi::PauseMain:
		if (Index == 0) { UiBack(); }
		else if (Index == 1) { GM->ToggleOptions(); }
		else if (Index == 2) { Ui = EUi::PauseCrosshair; }
		else if (Index == 3) { Ui = EUi::PauseConfirmTitle; UiSel = 1; }
		else if (Index == 4) { Ui = EUi::PauseConfirmQuit; UiSel = 1; }
		break;
	case EUi::PauseConfirmTitle:
		if (Index == 0) { GM->ReturnToTitle(); } else { Ui = EUi::PauseMain; UiSel = 3; }
		break;
	case EUi::PauseConfirmQuit:
		if (Index == 0) { GM->QuitToDesktop(); } else { Ui = EUi::PauseMain; UiSel = 4; }
		break;
	default: break;
	}
}

void AJIPHUD::UiMouse(bool bPressed)
{
	float MX = 0.f, MY = 0.f;
	if (!PlayerOwner || !PlayerOwner->GetMousePosition(MX, MY)) { return; }
	const FVector2D M(MX, MY);
	TArray<FUiItem> Items;
	UiItems(Items);
	int32 Hit = -1;
	for (const FUiHit& H : UiHits)
	{
		if (MX >= H.X && MX <= H.X + H.W && MY >= H.Y && MY <= H.Y + H.H && Items.IsValidIndex(H.Index) && Items[H.Index].bEnabled) { Hit = H.Index; break; }
	}
	if (!UsesGamepad() && !M.Equals(UiLastMouse, 0.5))
	{
		UiLastMouse = M;
		if (Hit >= 0 && Hit != UiSel) { UiSel = Hit; JIPAudio::Play(this, EJIPSound::UIMove, 0.35f); }
	}
	if (bPressed && Hit >= 0) { UiSel = Hit; UiActivate(Hit); }
}

void AJIPHUD::DebugSetUi(int32 Screen)
{
	Ui = static_cast<EUi>(Screen);
	UiSel = 0;
}

// 1つのボタン (選択中は金色)
void AJIPHUD::DrawUiButton(int32 Index, const FString& Text, bool bEnabled, float X, float Y, float W, float H, UFont* Font, float Scale, int32 Align)
{
	const bool bSel = (Index == UiSel) && bEnabled;
	if (bSel)
	{
		Box(X, Y, W, H, FLinearColor(1.f, 0.82f, 0.35f, 0.16f));
		Box(X, Y, 5.f * S, H, HudGold);
	}
	else if (!bEnabled) { Box(X, Y, W, H, FLinearColor(0.f, 0.f, 0.f, 0.15f)); }
	const FLinearColor C = !bEnabled ? FLinearColor(0.4f, 0.4f, 0.42f) : (bSel ? HudGold : FLinearColor::White);
	const float TX = Align == 1 ? X + W * 0.5f : X + 24.f * S;
	const bool bContinue = Ui == EUi::TitleMain && Index == 1 && bEnabled;
	Label(Text, TX, Y + H * 0.5f - 9.f * S * Scale, C, Font, Scale, Align, bContinue ? 184.f * S : W - 48.f * S, H * 0.5f + 8.f * S * Scale);
	UiHits.Add({ Index, X, Y, W, H });
}

// 真ん中の確認ダイアログ
void AJIPHUD::DrawUiDialog(const FString& Title, const FString& Body)
{
	Box(0.f, 0.f, Canvas->ClipX, Canvas->ClipY, FLinearColor(0.f, 0.f, 0.f, 0.6f));
	const float W = 900.f * S, H = 300.f * S;
	const float X = (Canvas->ClipX - W) * 0.5f, Y = (Canvas->ClipY - H) * 0.5f;
	Box(X, Y, W, H, FLinearColor(0.02f, 0.02f, 0.03f, 0.95f));
	Frame(X, Y, W, H, HudGold, 2.f);
	UFont* Mid = GEngine->GetMediumFont();
	Label(Title, X + W * 0.5f, Y + 34.f * S, HudGold, GEngine->GetLargeFont(), 2.0f, 1, W - 48.f * S, 66.f * S);
	Label(Body, X + W * 0.5f, Y + 112.f * S, FLinearColor::White, Mid, 1.7f, 1, W - 48.f * S, 76.f * S);
	TArray<FUiItem> Items;
	UiItems(Items);
	const float BW = 400.f * S, BH = 56.f * S;
	for (int32 I = 0; I < Items.Num(); ++I)
	{
		DrawUiButton(I, Items[I].Label, Items[I].bEnabled, X + W * 0.5f - BW - 14.f * S + I * (BW + 28.f * S), Y + H - BH - 34.f * S, BW, BH, Mid, 1.6f, 1);
	}
}

void AJIPHUD::DrawTitle()
{
	UiHits.Reset();
	const float L = 64.f * S;
	UFont* Big = GEngine->GetLargeFont();
	UFont* Mid = GEngine->GetMediumFont();
	if (Ui == EUi::TitleLanguage)
	{
		Box(0.f, 0.f, Canvas->ClipX, Canvas->ClipY, FLinearColor(0.f, 0.f, 0.f, 0.7f));
		const float CX = Canvas->ClipX * 0.5f;
		Label(TEXT("言語を選んでください   CHOOSE YOUR LANGUAGE"), CX, Canvas->ClipY * 0.2f, HudGold, Big, 2.4f, 1);
		Box(CX - 220.f * S, Canvas->ClipY * 0.2f + 70.f * S, 440.f * S, 2.f * S, FLinearColor(0.8f, 0.6f, 0.2f, 0.9f));
		TArray<FUiItem> Items;
		UiItems(Items);
		float Y = Canvas->ClipY * 0.34f;
		for (int32 I = 0; I < Items.Num(); ++I)
		{
			DrawUiButton(I, Items[I].Label, Items[I].bEnabled, CX - 260.f * S, Y, 520.f * S, 78.f * S, Big, 2.2f, 1);
			Y += 98.f * S;
		}
		Label(TEXT("あとで設定から変えられます   You can change it later in OPTIONS."), CX, Y + 30.f * S, HudDim, Mid, 1.5f, 1);
		return;
	}
	if (Ui == EUi::TitleRanking) { DrawRanking(); return; }
	// 左側を少し暗くして、文字を読みやすくする
	for (int32 K = 0; K < 14; ++K)
	{
		const float T = static_cast<float>(K) / 14.f;
		Box(Canvas->ClipX * 0.5f * T, 0.f, Canvas->ClipX * 0.5f / 14.f + 1.f, Canvas->ClipY, FLinearColor(0.f, 0.f, 0.f, 0.5f * (1.f - T)));
	}
	Box(0.f, Canvas->ClipY * 0.55f, Canvas->ClipX, Canvas->ClipY * 0.45f, FLinearColor(0.f, 0.f, 0.f, 0.4f));
	static TWeakObjectPtr<UFont> CrispFont;
	if (!CrispFont.IsValid()) { CrispFont = LoadObject<UFont>(nullptr, TEXT("/Engine/EngineFonts/RobotoDistanceField.RobotoDistanceField")); }
	UFont* Crisp = CrispFont.IsValid() ? CrispFont.Get() : Big;
	Label(TEXT("JOKER"), L, 48.f * S, FLinearColor::White, Crisp, 4.2f, 0, Canvas->ClipX * 0.90f, 120.f * S);
	Label(TEXT("IN THE PACK"), L, 48.f * S + 124.f * S, FLinearColor::White, Crisp, 4.2f, 0, Canvas->ClipX * 0.90f, 120.f * S);
	Label(TEXT("Whatever That Means"), L + 6.f * S, 48.f * S + 276.f * S, HudGold, Mid, 2.0f);

	if (Ui == EUi::TitleMain)
	{
		TArray<FUiItem> Items;
		UiItems(Items);
		float Y = Canvas->ClipY - (Items.Num() * 84.f + 50.f) * S;
		for (int32 I = 0; I < Items.Num(); ++I)
		{
			DrawUiButton(I, Items[I].Label, Items[I].bEnabled, L - 8.f * S, Y, 560.f * S, 72.f * S, Big, 1.4f, 0);
			if (I == 1 && Items[I].bEnabled)
			{
				// つづきから: 時間・チップ・ジョーカーの数を、ボタンの右に小さく出す
				const JIPAutoSave::FSummary& Sm = GetWorld()->GetAuthGameMode<AJIPGameMode>()->GetContinueSummary();
				Label(FString::Printf(TEXT("%s   %s   J %d/%d"), *Clock(Sm.Elapsed), *Money(Sm.ChipsCents), Sm.Jokers, Sm.JokersTotal), L - 8.f * S + 548.f * S, Y + 26.f * S, HudDim, Mid, 1.2f, 2, 324.f * S, 36.f * S);
			}
			Y += 84.f * S;
		}
	}
	else if (Ui == EUi::TitleNewSize)
	{
		TArray<FUiItem> Items;
		UiItems(Items);
		float Y = Canvas->ClipY - (Items.Num() * 84.f + 110.f) * S;
		Label(JIP_TR("Size of the pile", "山の大きさ"), L, Y, HudGold, Big, 1.4f);
		Y += 70.f * S;
		static const TCHAR* NoteEn[3] = { TEXT("For beginners. A smaller area makes searching easier."), TEXT("Standard. Take your time exploring and automating."), TEXT("Large scale. For high-end GPUs.") };
		static const TCHAR* NoteJa[3] = { TEXT("はじめての人向け。範囲が小さく探しやすい"), TEXT("標準。探索と自動化をじっくり"), TEXT("大規模。高性能な GPU 向け") };
		for (int32 I = 0; I < Items.Num(); ++I)
		{
			DrawUiButton(I, Items[I].Label, Items[I].bEnabled, L - 8.f * S, Y, 640.f * S, 72.f * S, Big, 1.5f, 0);
			TGuardValue<bool> NoteBg(bLabelBg, true);   // 明るい山に重なっても読めるように、文字の下に帯を敷く
			if (I < 3) { Label(jip::IsJapanese() ? NoteJa[I] : NoteEn[I], L - 8.f * S + 664.f * S, Y + 26.f * S, HudDim, Mid, 1.5f, 0, Canvas->ClipX - L - 690.f * S); }
			else if (I == 3) { Label(JIP_TR("Every pile has 10 Jokers", "どの大きさでもジョーカーは10枚"), L + 656.f * S, Y + 26.f * S, HudGold, Mid, 1.4f); }
			Y += 84.f * S;
		}
	}
	else if (Ui == EUi::TitleQuit)
	{
		DrawUiDialog(JIP_TR("Quit?", "終了しますか？"), JIP_TR("Close the game.", "ゲームを終了します。"));
	}
	else if (Ui == EUi::TitleNewConfirm)
	{
		DrawUiDialog(JIP_TR("Start over?", "最初から始めますか？"), JIP_TR("Your current save will be deleted.", "いまのセーブは消えます。"));
	}
	else if (Ui == EUi::TitleRanking)
	{
		DrawRanking();
	}
}

// ランキング画面: 左に部門、上に期間、右に上位の一覧
void AJIPHUD::DrawRanking()
{
	UFont* Big = GEngine->GetLargeFont();
	UFont* Mid = GEngine->GetMediumFont();
	const float W = Canvas->ClipX;
	const float H = Canvas->ClipY;
	Box(0.f, 0.f, W, H, FLinearColor(0.f, 0.f, 0.f, 0.88f));
	if (UiSel >= 0 && UiSel < JIPRanking::NumCats) { RankCat = UiSel; }
	TArray<FUiItem> Items;
	UiItems(Items);
	Label(JIP_TR("RANKING", "ランキング"), W * 0.5f, 34.f * S, HudGold, Big, 2.6f, 1, W * 0.9f, 78.f * S);

	// 期間のタブ
	const float TabW = 190.f * S;
	float TX = FMath::Max(W * 0.5f - TabW * 2.f, W * 0.06f + 470.f * S);
	for (int32 P = 0; P < JIPRanking::NumPeriods; ++P)
	{
		const int32 Idx = JIPRanking::NumCats + 1 + P;
		const bool bOn = P == RankPeriod;
		const bool bSel = UiSel == Idx;
		Box(TX, 118.f * S, TabW - 6.f * S, 52.f * S, bOn ? FLinearColor(1.f, 0.82f, 0.35f, 0.22f) : FLinearColor(1.f, 1.f, 1.f, bSel ? 0.12f : 0.05f));
		if (bSel) { Frame(TX, 118.f * S, TabW - 6.f * S, 52.f * S, FLinearColor::White, 2.f * S); }
		if (bOn) { Box(TX, 168.f * S, TabW - 6.f * S, 4.f * S, HudGold); }
		Label(Items[Idx].Label, TX + (TabW - 6.f * S) * 0.5f, 130.f * S, bOn ? HudGold : FLinearColor::White, Mid, 1.5f, 1, TabW - 18.f * S, 34.f * S);
		UiHits.Add({ Idx, TX, 118.f * S, TabW - 6.f * S, 52.f * S });
		TX += TabW;
	}

	// 山の大きさのタブ (大きさごとに別の順位表)
	{
		const float SW = 150.f * S;
		float SX = W * 0.06f;
		for (int32 Sz = 0; Sz < JIPRanking::NumSizes; ++Sz)
		{
			const int32 Idx = JIPRanking::NumCats + 1 + JIPRanking::NumPeriods + Sz;
			const bool bOn = Sz == RankSize;
			const bool bSel = UiSel == Idx;
			Box(SX, 118.f * S, SW - 6.f * S, 52.f * S, bOn ? FLinearColor(0.5f, 0.85f, 1.f, 0.22f) : FLinearColor(1.f, 1.f, 1.f, bSel ? 0.12f : 0.05f));
			if (bSel) { Frame(SX, 118.f * S, SW - 6.f * S, 52.f * S, FLinearColor::White, 2.f * S); }
			if (bOn) { Box(SX, 168.f * S, SW - 6.f * S, 4.f * S, FLinearColor(0.5f, 0.85f, 1.f)); }
			Label(Items[Idx].Label, SX + (SW - 6.f * S) * 0.5f, 130.f * S, bOn ? FLinearColor(0.6f, 0.9f, 1.f) : FLinearColor::White, Mid, 1.3f, 1, SW - 18.f * S, 34.f * S);
			UiHits.Add({ Idx, SX, 118.f * S, SW - 6.f * S, 52.f * S });
			SX += SW;
		}
	}

	// 部門
	const float LX = W * 0.06f;
	float Y = 200.f * S;
	for (int32 C = 0; C < JIPRanking::NumCats; ++C)
	{
		DrawUiButton(C, Items[C].Label, true, LX, Y, 360.f * S, 54.f * S, Mid, 1.5f, 0);
		if (C == RankCat) { Box(LX + 360.f * S - 8.f * S, Y + 8.f * S, 4.f * S, 38.f * S, HudGold); }
		Y += 58.f * S;
	}
	DrawUiButton(JIPRanking::NumCats, Items[JIPRanking::NumCats].Label, true, LX, Y + 14.f * S, 360.f * S, 54.f * S, Mid, 1.5f, 0);

	// 一覧
	const float RX = W * 0.06f + 420.f * S;
	const float RW = W - RX - W * 0.06f;
	Box(RX, 200.f * S, RW, 600.f * S, FLinearColor(1.f, 1.f, 1.f, 0.05f));
	const JIPRanking::FCat& Cat = JIPRanking::Cat(RankCat);
	Label(jip::IsJapanese() ? Cat.NameJa : Cat.NameEn, RX + 24.f * S, 214.f * S, HudGold, Big, 1.7f);
	if (!JIPSteam::IsReady())
	{
		Label(JIP_TR("Steam is not connected.", "Steam に接続されていません。"), RX + RW * 0.5f, 420.f * S, FLinearColor::White, Mid, 1.6f, 1, RW - 40.f * S, 42.f * S);
		Label(JIP_TR("Start Steam and launch the game from it to see the ranking.", "Steam を起動して、Steam からゲームを始めると、ランキングが表示されます。"), RX + RW * 0.5f, 470.f * S, HudDim, Mid, 1.3f, 1, RW - 40.f * S, 44.f * S);
		return;
	}
	const FString Board = JIPRanking::BoardName(RankCat, RankPeriod, RankSize);
	JIPSteam::FBoardView V = JIPSteam::GetBoard(Board);
	const double Now = FPlatformTime::Seconds();
	if (!V.bLoading && (V.AgeSeconds < 0.0 || V.AgeSeconds > 300.0) && Now - RankLastReq > 4.0)
	{
		RankLastReq = Now;
		JIPSteam::RequestBoard(Board, Cat.bHigherIsBetter, Cat.bTime, 10);
	}
	if (V.Top.Num() == 0)
	{
		const TCHAR* Msg = V.bFailed ? JIP_TR("Could not load the ranking.", "ランキングを取得できませんでした。") : (V.bLoading || V.AgeSeconds < 0.0 ? JIP_TR("Loading...", "読み込み中...") : JIP_TR("No records yet. Be the first!", "まだ記録がありません。一番乗りになろう!"));
		Label(Msg, RX + RW * 0.5f, 420.f * S, FLinearColor::White, Mid, 1.6f, 1, RW - 40.f * S, 42.f * S);
	}
	float RY = 272.f * S;
	for (const JIPSteam::FEntry& E : V.Top)
	{
		if (E.bIsMe) { Box(RX + 8.f * S, RY - 4.f * S, RW - 16.f * S, 44.f * S, FLinearColor(1.f, 0.82f, 0.35f, 0.16f)); }
		const FLinearColor C = E.bIsMe ? HudGold : FLinearColor::White;
		Label(FString::Printf(TEXT("%d"), E.Rank), RX + 80.f * S, RY, E.Rank <= 3 ? HudGold : C, Mid, 1.5f, 2);
		// Steam の表示名は翻訳しない
			const FString PlayerName = E.Name.Replace(TEXT("\n"), TEXT(" ")).Replace(TEXT("\r"), TEXT(" "));
			Label(PlayerName, RX + 110.f * S, RY, C, Mid, 1.5f, 0, RW * 0.64f - 134.f * S, 40.f * S, false);
		Label(JIPRanking::FormatValue(RankCat, E.Score), RX + RW - 28.f * S, RY, C, Mid, 1.5f, 2, RW * 0.36f - 28.f * S, 40.f * S);
		RY += 46.f * S;
	}
	if (V.bHasMine)
	{
		Box(RX + 8.f * S, 726.f * S, RW - 16.f * S, 2.f * S, FLinearColor(1.f, 1.f, 1.f, 0.25f));
		Label(FString::Printf(TEXT("%d"), V.Mine.Rank), RX + 80.f * S, 740.f * S, HudGold, Mid, 1.5f, 2, 72.f * S, 40.f * S);
		Label(JIP_TR("You", "あなた"), RX + 110.f * S, 740.f * S, HudGold, Mid, 1.5f);
		Label(JIPRanking::FormatValue(RankCat, V.Mine.Score), RX + RW - 28.f * S, 740.f * S, HudGold, Mid, 1.5f, 2);
	}
	Label(UsesGamepad() ? JIP_TR("Up/Down select   Left/Right period   [A] Apply   [B] Back", "上下 選ぶ   左右 期間   [A] 決定   [B] 戻る") : JIP_TR("A / D: period    W / S: category    Updates about every 5 min.", "A / D: 期間    W / S: 部門    約5分ごとに更新されます。"), W * 0.5f, H - 60.f * S, HudDim, Mid, 1.2f, 1);
}

void AJIPHUD::DrawLoading()
{
	const AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
	Box(0.f, 0.f, Canvas->ClipX, Canvas->ClipY, FLinearColor(0.012f, 0.008f, 0.01f, 1.f));
	UFont* Big = GEngine->GetLargeFont();
	UFont* Mid = GEngine->GetMediumFont();
	const float CX = Canvas->ClipX * 0.5f;
	float Y = Canvas->ClipY * 0.2f;
	Label(JIP_TR("THE JOB", "依頼"), CX, Y, HudGold, Big, 3.2f, 1);
	Box(CX - 160.f * S, Y + 86.f * S, 320.f * S, 2.f * S, FLinearColor(0.8f, 0.6f, 0.2f, 0.9f));
	Y += 150.f * S;
	const FString Total = FText::AsNumber(GM->GetSetup().TotalCards).ToString();
	const FString Lines[] = {
		jip::IsJapanese() ? FString::Printf(TEXT("カジノの床に、中古のトランプが %s 枚。"), *Total) : FString::Printf(TEXT("%s used playing cards are heaped on a casino floor."), *Total),
		jip::IsJapanese() ? FString::Printf(TEXT("この山のどこかに、%d 枚のジョーカーが紛れ込んでいる。"), GM->GetJokersTotal()) : FString::Printf(TEXT("Somewhere inside, %d Jokers are hiding."), GM->GetJokersTotal()),
		TEXT(""),
		jip::IsJapanese() ? FString(TEXT("掘って、拾って、売って、機械に任せて。")) : FString(TEXT("Dig. Pick. Sell. Let the machines do the work.")),
		jip::IsJapanese() ? FString(TEXT("ぜんぶ見つけ出してほしい。")) : FString(TEXT("Find them all.")),
	};
	for (const FString& L : Lines)
	{
		Label(L, CX, Y, FLinearColor::White, Mid, 1.9f, 1);
		Y += 58.f * S;
	}
	// ヒント (読み込みのたびに1つ)
	static const TCHAR* TipsJa[] = {
		TEXT("[E] でカードを拾い、納品ボックスで [Q] を押して売ろう。"),
		TEXT("ジョーカーは、手で拾うか、仕分け機から取り出すと見つかる。"),
		TEXT("[Tab] でスキルツリー。チップがたまったら、使い道を選ぼう。"),
		TEXT("コウモリのぬいぐるみは、ジョーカーが近いと目が光る。"),
	};
	static const TCHAR* TipsEn[] = {
		TEXT("Pick up cards with [E], then press [Q] at the Delivery Box to sell them."),
		TEXT("You find a Joker by picking it up by hand, or by taking it out of a sorter."),
		TEXT("Press [Tab] for the skill tree. Spend your chips wisely."),
		TEXT("The bat plush glows when a Joker is close."),
	};
	const int32 TipIdx = GM->GetRunCounter() % 4;
	Label(Controls(GM, jip::IsJapanese() ? TipsJa[TipIdx] : TipsEn[TipIdx]), CX, Canvas->ClipY * 0.8f, HudDim, Mid, 1.45f, 1);
	// 進み具合
	const float BW = 520.f * S;
	const float P = GM->GetLoadingProgress();
	Box(CX - BW * 0.5f, Canvas->ClipY * 0.86f, BW, 6.f * S, FLinearColor(0.15f, 0.12f, 0.08f, 1.f));
	Box(CX - BW * 0.5f, Canvas->ClipY * 0.86f, BW * P, 6.f * S, HudGold);
	Label(JIP_TR("Loading...", "読み込み中..."), CX, Canvas->ClipY * 0.86f + 22.f * S, HudDim, Mid, 1.3f, 1);
}

// 照準の設定 (一時停止メニューの中)
void AJIPHUD::DrawCrosshairPanel()
{
	Box(0.f, 0.f, Canvas->ClipX, Canvas->ClipY, FLinearColor(0.f, 0.f, 0.f, 0.55f));
	const float CX = Canvas->ClipX * 0.5f;
	float Y = Canvas->ClipY * 0.16f;
	Label(JIP_TR("CROSSHAIR", "照準の設定"), CX, Y, HudGold, GEngine->GetLargeFont(), 1.8f, 1);
	Y += 90.f * S;
	FJIPCrosshair* X = GetCrosshair();
	if (!X) { return; }
	const float PW = 760.f * S;
	const float PH = 400.f * S;
	const float PX = CX - PW * 0.5f;
	Box(PX, Y, PW, PH, FLinearColor(0.f, 0.f, 0.f, 0.6f));
	Frame(PX, Y, PW, PH, HudGold, 1.f);
	const AJIPGameMode* PGM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
	const bool bDepositHand = PGM && PGM->GetSave() && PGM->GetSave()->bDepositHandCards;

	static const TCHAR* StylesJa[] = { TEXT("点"), TEXT("十字"), TEXT("十字と点"), TEXT("円"), TEXT("円と点"), TEXT("T") };
	const FCrosshairColor& SelectedColor = CrosshairColors[FMath::Clamp(X->ColorIndex, 0, NumCrosshairColors - 1)];
	const FString Values[NumMenuItems] = {
		(jip::IsJapanese() ? StylesJa : CrosshairStyleNames)[FMath::Clamp(X->Style, 0, NumCrosshairStyles - 1)],
		JIPLoc::Localize(jip::IsJapanese() ? SelectedColor.Ja : SelectedColor.En),
		FString::Printf(TEXT("%d%%"), FMath::RoundToInt(X->Opacity * 100.f)),
		FString::Printf(TEXT("%.0f"), X->Size),
		FString::Printf(TEXT("%.1f"), X->Thickness),
		FString::Printf(TEXT("%.0f"), X->Gap),
		X->bOutline ? JIP_TR("On", "オン") : JIP_TR("Off", "オフ"),
		bDepositHand ? JIP_TR("On", "オン") : JIP_TR("Off", "オフ"),
	};
	const TCHAR* Names[NumMenuItems] = { TEXT("Crosshair style"), TEXT("Crosshair color"), TEXT("Opacity"), TEXT("Length"), TEXT("Thickness"), TEXT("Gap"), TEXT("Outline"), TEXT("Sell right hand too") };
	const TCHAR* NamesJa[NumMenuItems] = { TEXT("照準の形"), TEXT("照準の色"), TEXT("不透明度"), TEXT("長さ"), TEXT("太さ"), TEXT("間隔"), TEXT("縁取り"), TEXT("右手のカードも納品") };
	float RY = Y + 24.f * S;
	for (int32 I = 0; I < NumMenuItems; ++I)
	{
		const bool bSel = (I == MenuIndex);
		if (bSel) { Box(PX + 12.f * S, RY - 2.f * S, PW * 0.64f, 30.f * S, FLinearColor(1.f, 0.82f, 0.35f, 0.18f)); }
		Label(jip::IsJapanese() ? NamesJa[I] : Names[I], PX + 24.f * S, RY, bSel ? HudGold : FLinearColor::White, GEngine->GetMediumFont(), 1.1f, 0, 262.f * S, 32.f * S);
		Label(FString::Printf(TEXT("<  %s  >"), *JIPLoc::Localize(Values[I])), PX + PW * 0.64f, RY, bSel ? HudGold : FLinearColor::White, GEngine->GetMediumFont(), 1.1f, 2, 190.f * S, 32.f * S);
		RY += 40.f * S;
	}
	const float PrevX = PX + PW * 0.8f;
	const float PrevY = Y + PH * 0.5f;
	Box(PrevX - 80.f * S, PrevY - 80.f * S, 160.f * S, 160.f * S, FLinearColor(0.35f, 0.3f, 0.25f, 0.9f));
	DrawCrosshairShape(PrevX, PrevY, *X);
	Label(UsesGamepad() ? JIP_TR("Up/Down select    Left/Right change    [B] Back", "上下 選ぶ    左右 変える    [B] 戻る") : JIP_TR("[Up/Down] select   [Left/Right] change   [Esc] back", "[上下] 選ぶ   [左右] 変える   [Esc] 戻る"), CX, Y + PH + 14.f * S, HudDim, GEngine->GetMediumFont(), 1.0f, 1);
}

void AJIPHUD::DrawPause()
{
	UiHits.Reset();
	if (Ui == EUi::PauseCrosshair) { DrawCrosshairPanel(); return; }
	Box(0.f, 0.f, Canvas->ClipX, Canvas->ClipY, FLinearColor(0.f, 0.f, 0.f, 0.55f));
	const float CX = Canvas->ClipX * 0.5f;
	UFont* Big = GEngine->GetLargeFont();
	UFont* Mid = GEngine->GetMediumFont();
	const bool bNoSave = GetWorld()->GetAuthGameMode<AJIPGameMode>()->IsNoSaveRun();
	const TCHAR* NoSaveText = JIP_TR("This run will not be saved.", "今回はランの進行が保存されません。");
	if (Ui == EUi::PauseConfirmTitle)
	{
		DrawUiDialog(JIP_TR("Back to title?", "タイトルへ戻りますか？"),
			bNoSave ? NoSaveText : JIP_TR("Your progress is saved. Pick CONTINUE on the title screen to resume.", "進み具合は保存されます。タイトルの「つづきから」で再開できます。"));
		return;
	}
	if (Ui == EUi::PauseConfirmQuit)
	{
		DrawUiDialog(JIP_TR("Quit the game?", "ゲームを終了しますか？"),
			bNoSave ? NoSaveText : JIP_TR("Your progress is saved.", "進み具合は保存されます。"));
		return;
	}
	Label(JIP_TR("PAUSED", "一時停止"), CX, Canvas->ClipY * 0.12f, HudGold, Big, 3.f, 1);
	TArray<FUiItem> Items;
	UiItems(Items);
	float Y = Canvas->ClipY * 0.26f;
	for (int32 I = 0; I < Items.Num(); ++I)
	{
		DrawUiButton(I, Items[I].Label, Items[I].bEnabled, CX - 280.f * S, Y, 560.f * S, 68.f * S, Big, 2.0f, 1);
		Y += 80.f * S;
	}
	Label(UsesGamepad() ? JIP_TR("[A] Select    [B] Resume", "[A] 決定    [B] 再開") : JIP_TR("[Esc] Resume", "[Esc] 再開"), CX, Y + 24.f * S, HudDim, Mid, 1.4f, 1);
}

// ---- リザルト ----
void AJIPHUD::DrawResults()
{
	const AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
	UFont* Big = GEngine->GetLargeFont();
	UFont* Mid = GEngine->GetMediumFont();
	const float W = Canvas->ClipX, H = Canvas->ClipY;
	const float CX = W * 0.5f;
	Box(0.f, 0.f, W, H, FLinearColor(0.02f, 0.01f, 0.01f, 0.88f));

	const FLinearColor Gold(0.85f, 0.66f, 0.23f), GoldHi(1.f, 0.82f, 0.35f), GoldDim(0.54f, 0.42f, 0.12f);
	const FLinearColor Cream(0.95f, 0.91f, 0.82f), Soft(0.72f, 0.62f, 0.42f);
	const float PW = FMath::Min(880.f * S, W * 0.94f), PH = FMath::Min(760.f * S, H * 0.96f);
	const float PX = (W - PW) * 0.5f, PY = (H - PH) * 0.5f;

	// ---- 金の二重枠とワインレッドの菱形模様 (カジノの部屋に合わせる) ----
	Box(PX, PY, PW, PH, FLinearColor(0.075f, 0.016f, 0.03f, 1.f));
	{
		const float Step = 44.f * S;
		const FLinearColor Lc(0.115f, 0.03f, 0.05f, 1.f);
		for (float D = -PW; D < PH; D += Step)
		{
			const float T0 = FMath::Max(0.f, -D), T1 = FMath::Min(PW, PH - D);
			if (T1 > T0) { HudLine(PX + T0, PY + D + T0, PX + T1, PY + D + T1, Lc, 1.5f * S); }
		}
		for (float E = 0.f; E < PW + PH; E += Step)
		{
			const float T0 = FMath::Max(0.f, E - PH), T1 = FMath::Min(PW, E);
			if (T1 > T0) { HudLine(PX + T0, PY + E - T0, PX + T1, PY + E - T1, Lc, 1.5f * S); }
		}
	}
	Frame(PX, PY, PW, PH, Gold, 3.f);
	Frame(PX + 9.f * S, PY + 9.f * S, PW - 18.f * S, PH - 18.f * S, GoldDim, 1.f);

	auto Y = [&](float Offset) { return PY + Offset * S; };

	// ---- タイトル ----
	Label(TEXT("\u2605   \u2605   \u2605"), CX, Y(30.f), Gold, Mid, 1.4f, 1);
	Label(JIP_TR("RUN COMPLETE", "ラン完了"), CX, Y(66.f), GoldHi, Big, 3.0f, 1, PW - 52.f * S, 78.f * S);
	const int32 FoundNum = GM->GetFoundJokers().Num();
	const int32 TotalNum = GM->GetJokersTotal();
	Label(FoundNum >= TotalNum ? JIP_TR("All Jokers found!", "全ジョーカーを見つけた!") : JIP_TR("Run finished", "ラン終了"), CX, Y(150.f), Cream, Mid, 1.7f, 1);
	const jip::RunSetup& Setup = GM->GetSetup();
	Label(FString::Printf(TEXT("%s  \u30fb  %s%s  \u30fb  %s"), *RunName(Setup),
		*FText::AsNumber(Setup.TotalCards).ToString(), JIP_TR(" cards", " 枚"), GM->IsRanked() ? JIP_TR("Ranked", "ランキング対象") : JIP_TR("Unranked", "ランキング対象外")),
		CX, Y(190.f), Soft, Mid, 1.15f, 1, PW - 52.f * S, 32.f * S);

	// ---- 見つけたジョーカー (10 枠。見つけたものは本物の絵柄) ----
	{
		const float CW = 52.f * S, CH = 72.f * S, Gap = 9.f * S;
		const float X0 = CX - (10.f * CW + 9.f * Gap) * 0.5f;
		const float CY0 = Y(228.f);
		for (int32 I = 0; I < 10; ++I)
		{
			const int32 JokerId = I + 1;
			const float X = X0 + I * (CW + Gap);
			const bool bFound = GM->GetFoundJokers().Contains(JokerId);
			const jip::JokerDef* J = jip::FindJoker(JokerId);
			if (bFound && J && Atlas && Atlas->GetResource())
			{
				jip::Card Cd;
				Cd.Kind = static_cast<uint8>(jip::ECardKind::Joker);
				Cd.JokerId = static_cast<uint8>(JokerId);
				Cd.Back = 0;
				const int32 Index = jip::AtlasFrontIndex(Cd);
				const float CU = 1.f / static_cast<float>(jip::AtlasCols), CV = 1.f / static_cast<float>(jip::AtlasRows);
				const float U0 = (static_cast<float>(Index % jip::AtlasCols) + 0.03f) * CU, V0 = (static_cast<float>(Index / jip::AtlasCols) + 0.03f) * CV;
				DrawTexture(Atlas, X, CY0, CW, CH, U0, V0, 0.94f * CU, 0.94f * CV, FLinearColor::White, BLEND_Translucent);
				Frame(X, CY0, CW, CH, J->Rarity == jip::ERarity::Legendary ? GoldHi : RarityColor(J->Rarity), J->Rarity == jip::ERarity::Legendary ? 3.f : 2.f);
			}
			else
			{
				Box(X, CY0, CW, CH, FLinearColor(0.03f, 0.008f, 0.014f, 1.f));
				Frame(X, CY0, CW, CH, GoldDim, 1.f);
				Label(TEXT("?"), X + CW * 0.5f, CY0 + CH * 0.2f, GoldDim, Mid, 1.3f, 1);
			}
		}
		Label(FString::Printf(TEXT("%s  %d / %d"), JIP_TR("Jokers found", "見つけたジョーカー"), FoundNum, TotalNum), CX, Y(308.f), Soft, Mid, 1.15f, 1);
	}

	// ---- 最終チップ ----
	{
		const float HalfW = 220.f * S;
		Box(CX - HalfW, Y(346.f), HalfW * 2.f, 1.f * S, GoldDim);
		Label(JIP_TR("Final chips", "最終チップ"), CX, Y(356.f), Soft, Mid, 1.15f, 1);
		Label(Money(GM->GetChipsCents()), CX, Y(384.f), GoldHi, Big, 3.4f, 1, PW - 52.f * S, 90.f * S);
		Box(CX - HalfW, Y(474.f), HalfW * 2.f, 1.f * S, GoldDim);
	}

	// ---- 統計 ----
	{
		const float Speed = GM->GetSpeedRecordSeconds();
		struct FStat { FString Label; FString Value; };
		const FStat Stats[3] = {
			{ JIP_TR("Play time", "プレイ時間"), Clock(GM->GetElapsedSeconds()) },
			{ JIP_TR("All Jokers found at", "全ジョーカー発見"), Speed >= 0.f ? Clock(Speed) : FString(TEXT("--")) },
			{ JIP_TR("Cards sold", "納品したカード"), FText::AsNumber(GM->GetRunStats().CardsSold).ToString() },
		};
		for (int32 I = 0; I < 3; ++I)
		{
			const float SX = CX + (I - 1) * 250.f * S;
			Label(Stats[I].Label, SX, Y(492.f), Soft, Mid, 1.15f, 1, 240.f * S, 24.f * S);
			Label(Stats[I].Value, SX, Y(518.f), Cream, Mid, 1.8f, 1, 240.f * S, 42.f * S);
		}
	}

	// ---- 自己ベスト ----
	if (const UJIPSaveGame* Save = GM->GetSave())
	{
		if (const FJIPRecord* R = Save->Records.Find(GM->GetRecordKey()))
		{
			Label(FString::Printf(TEXT("%s   %s %s     %s %s"), JIP_TR("Personal best", "自己ベスト"),
				JIP_TR("Speed", "速さ"), R->BestSpeedSeconds >= 0.f ? *Clock(R->BestSpeedSeconds) : TEXT("--"),
				JIP_TR("Chips", "チップ"), R->BestChipsCents >= 0 ? *Money(R->BestChipsCents) : TEXT("--")), CX, Y(566.f), Soft, Mid, 1.15f, 1, PW - 52.f * S, 32.f * S);
		}
	}

	// ---- アップデートの告知 ----
	{
		const float BW = 500.f * S, BH = 74.f * S;
		const float BX = CX - BW * 0.5f, BY = Y(604.f);
		Box(BX, BY, BW, BH, FLinearColor(0.04f, 0.008f, 0.016f, 1.f));
		Frame(BX, BY, BW, BH, Gold, 1.5f);
		Label(JIP_TR("Stay tuned for updates!", "アップデートをお楽しみに!"), CX, BY + 8.f * S, GoldHi, Mid, 1.6f, 1, BW - 18.f * S, 32.f * S);
		Label(JIP_TR("New stages and machines are on the way.", "新しいステージと機械を準備中です。"), CX, BY + 44.f * S, Soft, Mid, 1.15f, 1, BW - 18.f * S, 26.f * S);
	}

	// ---- 操作 ----
	Label(UsesGamepad() ? JIP_TR("[A / B] Back to the game", "[A / B] プレイに戻る") : JIP_TR("[Enter] Back to the game", "[Enter] プレイに戻る"), CX, Y(694.f), GoldHi, Mid, 1.5f, 1);
}

// ---- デバッグ (F3) とベンチマーク結果 ----
void AJIPHUD::DrawDebug()
{
	const AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
	const AJIPCardField* Field = GM->GetField();
	UFont* Small = GEngine->GetSmallFont();
	const float X = 28.f * S;
	float Y = Canvas->ClipY * 0.32f; // 左上は配信者の顔出し枠のため空ける
	auto Line = [&](const FString& Str, const FLinearColor& C)
	{
		Label(Str, X, Y, C, Small, 1.05f);
		Y += 19.f * S;
	};

	Line(FString::Printf(TEXT("FPS %.0f  (%.2f ms)"), SmoothFps, 1000.f / FMath::Max(1.f, SmoothFps)), FLinearColor(0.6f, 1.f, 0.6f));
	if (Field)
	{
		const FJIPFieldStats St = Field->GetStats();
		Line(FString::Printf(TEXT("Surface cards %s  (moving %s)"), *Num(St.LiveCards), *Num(St.AwakeCards)), FLinearColor::White);
		Line(FString::Printf(TEXT("Card sim %.2f ms   instance sync %.2f ms"), St.SimMs, St.RenderSyncMs), FLinearColor::White);
		Line(FString::Printf(TEXT("Surface refill %.2f ms  (+%d cards)"), St.ShellMs, St.ShellSpawned), FLinearColor::White);
		Line(FString::Printf(TEXT("In the pile %s   surface budget %s"), *Num(Field->GetPile().RemainingCards()), *Num(Field->LiveBudget)), FLinearColor::White);
	}
	Line(FString::Printf(TEXT("Seed %llu"), static_cast<unsigned long long>(GM->GetSetup().Seed)), HudDim);
	Line(TEXT("[B] benchmark   [F5] restart   [F3] hide"), HudDim);

	const TArray<FJIPBenchRow>& Rows = GM->GetBenchRows();
	if (Rows.Num() > 0)
	{
		Y += 10.f * S;
		Line(TEXT("BENCHMARK   cards | resting fps | moving fps | sim ms"), FLinearColor(0.6f, 0.9f, 1.f));
		for (const FJIPBenchRow& R : Rows)
		{
			Line(FString::Printf(TEXT("%9s | %6.1f | %6.1f | %5.2f"), *Num(R.Cards), R.StaticFps, R.MovingFps, R.SimMs),
				R.MovingFps >= 60.f ? FLinearColor(0.6f, 1.f, 0.6f) : (R.MovingFps >= 30.f ? FLinearColor(1.f, 0.9f, 0.5f) : FLinearColor(1.f, 0.5f, 0.4f)));
		}
		if (!GM->GetBenchCsvPath().IsEmpty())
		{
			Line(GM->GetBenchCsvPath(), HudDim);
		}
	}
}

// ============================================================================
// チップの表示: 納品や役のボーナスで増えた分を、数字が順に増えていくように見せる
// ============================================================================
void AJIPHUD::UpdateShownChips(float Dt)
{
	const AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
	if (!GM) { return; }
	const int64 Target = GM->GetChipsCents();
	if (Target != LastTargetChips)
	{
		if (static_cast<double>(Target) > ShownChips)
		{
			// 増えた額が大きいほど少し長く (トレイに流し込む演出とだいたい同じ 1 秒前後)
			const double Diff = static_cast<double>(Target) - ShownChips;
			const double Seconds = FMath::Clamp(Diff / 2000.0, 0.45, 1.1);
			RollRate = Diff / Seconds;
		}
		LastTargetChips = Target;
	}
	if (static_cast<double>(Target) < ShownChips)
	{
		ShownChips = static_cast<double>(Target); // 使ったときはすぐ減らす
		LastTickChips = ShownChips;
		return;
	}
	if (ShownChips < static_cast<double>(Target))
	{
		ShownChips = FMath::Min(static_cast<double>(Target), ShownChips + RollRate * Dt);
		// 数字が増えるのに合わせてチップの音 (鳴らしすぎない)
		TickCooldown -= Dt;
		if (TickCooldown <= 0.f && ShownChips - LastTickChips >= 10.0)
		{
			const float Progress = RollRate > 0.0 ? static_cast<float>(1.0 - (static_cast<double>(Target) - ShownChips) / FMath::Max(1.0, RollRate * 1.1)) : 1.f;
			if (!GM->ShouldMuteChipTick()) { JIPAudio::Play(this, EJIPSound::Chip, 0.45f, 0.95f + 0.25f * FMath::Clamp(Progress, 0.f, 1.f) + FMath::FRandRange(-0.03f, 0.03f)); }
			LastTickChips = ShownChips;
			TickCooldown = 0.055f;
		}
	}
	else
	{
		LastTickChips = ShownChips;
	}
}

// ============================================================================
// スキルツリー (Tab)
// ============================================================================
namespace
{
	const FLinearColor BranchColors[jip::NumBranches] = {
			FLinearColor(1.f, 0.7f, 0.35f),   // 発掘
			FLinearColor(0.4f, 0.85f, 1.f),   // 回収
			FLinearColor(0.75f, 0.6f, 1.f),   // 工場
			FLinearColor(0.45f, 1.f, 0.55f),  // 商売・持ち物
			FLinearColor(1.f, 0.55f, 0.72f),  // 本人
	};

	// 価格の表示 (ちょうどのドルなら小数を出さない)
	FString TreePriceText(int64 Cents)
	{
		if (Cents % 100 == 0)
		{
			return TEXT("$") + FText::AsNumber(Cents / 100).ToString();
		}
		return Money(Cents);
	}
}

void AJIPHUD::ResetTreeCursor()
{
	LastMouse = FVector2D(-1.0, -1.0);
	TreeHits.Reset();
	bTreeFlying = false;
	TreeIntroStart = -100.0;
	// 開いたときは、いまのミッションで開放するスキルを選んでおく
	const AJIPGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AJIPGameMode>() : nullptr;
	if (GM && !GM->GetSkills().Has(jip::ESkill::Stack4)) { TreeSel = static_cast<int32>(jip::ESkill::Stack4); return; }
	const int32 Mission = GM ? GM->GetMissionSkill() : -1;
	if (Mission >= 0 && Mission < jip::NumSkills && GM->GetSkills().Level(static_cast<jip::ESkill>(Mission)) == 0) { TreeSel = Mission; }
}

void AJIPHUD::TreeMove(int32 DX, int32 DY)
{
	const AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
	if (!GM || !GM->GetSkills().Has(jip::ESkill::Stack4)) { return; }
	const jip::SkillDef& Cur = jip::GetSkill(static_cast<jip::ESkill>(TreeSel));
	int32 Best = -1;
	int32 BestScore = TNumericLimits<int32>::Max();
	for (int32 I = 0; I < jip::NumSkills; ++I)
	{
		if (I == TreeSel) { continue; }
		const jip::SkillDef& D = jip::GetSkill(static_cast<jip::ESkill>(I));
		if (D.Tier < 1) { continue; }   // 廃止したスキル
		const int32 DB = static_cast<int32>(D.Branch) - static_cast<int32>(Cur.Branch);
		const int32 DC = D.Tier - Cur.Tier;
		const int32 DS = D.Slot - Cur.Slot;
		int32 Score = -1;
		if (DX != 0)
		{
			// 同じ系統の中で、左右に一番近い列へ (縦の位置が近いものを優先)
			if (DB == 0 && DC * DX > 0) { Score = FMath::Abs(DC) * 100 + FMath::Abs(DS); }
		}
		else if (DY != 0)
		{
			if (DB == 0 && DC == 0 && DS * DY > 0) { Score = FMath::Abs(DS); }   // 同じ列の上下
			else if (DB * DY > 0) { Score = 1000 + FMath::Abs(DB) * 100 + FMath::Abs(DC) * 10 + (DY > 0 ? D.Slot : 2 - D.Slot); }   // 隣の系統へ
		}
		if (Score >= 0 && Score < BestScore) { BestScore = Score; Best = I; }
	}
	if (Best >= 0)
	{
		TreeSel = Best;
		JIPAudio::Play(this, EJIPSound::UIMove, 0.5f);
	}
}

int32 AJIPHUD::GetTreeSkillUnderMouse() const
{
	float MX = 0.f, MY = 0.f;
	if (!PlayerOwner || !PlayerOwner->GetMousePosition(MX, MY)) { return -1; }
	for (const FTreeHit& H : TreeHits)
	{
		if (MX >= H.X && MX <= H.X + H.W && MY >= H.Y && MY <= H.Y + H.H) { return H.Skill; }
	}
	return -1;
}

// 円 (横に細く切った帯で塗る)
void AJIPHUD::FillDisc(float CX, float CY, float R, const FLinearColor& Col)
{
	if (R <= 0.f) { return; }
	// 三角を並べた円。縁の 1.5 ドットは透明へぼかして、ギザギザを消す
	const int32 N = FMath::Clamp(FMath::CeilToInt(R * 0.9f), 20, 96);
	const float Soft = FMath::Min(1.5f, R * 0.5f);
	FLinearColor Clear = Col;
	Clear.A = 0.f;
	TArray<FCanvasUVTri> Tris;
	Tris.Reserve(N * 3);
	auto Add = [&Tris](const FVector2D& A, const FVector2D& B, const FVector2D& C, const FLinearColor& CA, const FLinearColor& CB, const FLinearColor& CC)
	{
		FCanvasUVTri T;
		T.V0_Pos = A; T.V1_Pos = B; T.V2_Pos = C;
		T.V0_Color = CA; T.V1_Color = CB; T.V2_Color = CC;
		Tris.Add(T);
	};
	const FVector2D Mid(CX, CY);
	FVector2D Prev(1., 0.);
	for (int32 I = 1; I <= N; ++I)
	{
		const float A = 2.f * PI * I / N;
		const FVector2D Dir(FMath::Cos(A), FMath::Sin(A));
		const FVector2D P0 = Mid + Prev * (R - Soft), P1 = Mid + Dir * (R - Soft), Q0 = Mid + Prev * R, Q1 = Mid + Dir * R;
		Add(Mid, P0, P1, Col, Col, Col);
		Add(P0, Q0, Q1, Col, Clear, Clear);
		Add(P0, Q1, P1, Col, Clear, Col);
		Prev = Dir;
	}
	FCanvasTriangleItem Item(Tris, GWhiteTexture);
	Item.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Item);
}

void AJIPHUD::DrawSkillGlow(float CX, float CY, float Size, const FLinearColor& Col, float Pulse, float Flash)
{
	if (bReduceFlashing) { Pulse = 0.5f; Flash = 0.f; }
	// 外から内へ、だんだん濃くなる3重の円
	for (int32 K = 0; K < 3; ++K)
	{
		const float R = Size * (1.15f - 0.22f * K) * (1.f + 0.25f * Flash);
		const float A = (0.16f + 0.10f * K) * (0.6f + 0.4f * Pulse) + 0.22f * Flash;
		FillDisc(CX, CY, R, FLinearColor(Col.R, Col.G, Col.B, FMath::Min(A, 0.6f)));
	}
	if (Flash > 0.f)
	{
		// 開放した瞬間: 輪が広がって消える
		const float T = 1.f - Flash;
		const float R = Size * (0.6f + 1.6f * T);
		const int32 Seg = 28;
		for (int32 I = 0; I < Seg; ++I)
		{
			const float A0 = 2.f * PI * I / Seg, A1 = 2.f * PI * (I + 1) / Seg;
			HudLine(CX + FMath::Cos(A0) * R, CY + FMath::Sin(A0) * R, CX + FMath::Cos(A1) * R, CY + FMath::Sin(A1) * R,
				FLinearColor(1.f, 1.f, 1.f, 0.8f * Flash), FMath::Max(1.5f, 3.f * S * Flash));
		}
	}
}

void AJIPHUD::DrawSkillIcon(int32 Skill, float CX, float CY, float Size, const FLinearColor& Col)
{
	const float Sc = Size * 0.5f;
	const float Th = FMath::Max(1.5f, Size * 0.075f);
	auto Ln = [&](float X1, float Y1, float X2, float Y2) { HudLine(CX + X1 * Sc, CY + Y1 * Sc, CX + X2 * Sc, CY + Y2 * Sc, Col, Th); };
	auto Fl = [&](float X, float Y, float W, float H) { DrawRect(Col, FMath::RoundToFloat(CX + X * Sc), FMath::RoundToFloat(CY + Y * Sc), FMath::Max(1.f, FMath::RoundToFloat(W * Sc)), FMath::Max(1.f, FMath::RoundToFloat(H * Sc))); };
	auto Rc = [&](float X, float Y, float W, float H)
	{
		Ln(X, Y, X + W, Y); Ln(X, Y + H, X + W, Y + H); Ln(X, Y, X, Y + H); Ln(X + W, Y, X + W, Y + H);
	};
	auto Ci = [&](float X, float Y, float R)
	{
		const int32 Seg = 14;
		for (int32 I = 0; I < Seg; ++I)
		{
			const float A0 = 2.f * PI * I / Seg, A1 = 2.f * PI * (I + 1) / Seg;
			Ln(X + FMath::Cos(A0) * R, Y + FMath::Sin(A0) * R, X + FMath::Cos(A1) * R, Y + FMath::Sin(A1) * R);
		}
	};
	auto Funnel = [&]()
	{
		Ln(-0.8f, -0.7f, 0.8f, -0.7f); Ln(-0.8f, -0.7f, -0.2f, 0.3f); Ln(0.8f, -0.7f, 0.2f, 0.3f);
		Ln(-0.2f, 0.3f, -0.2f, 0.8f); Ln(0.2f, 0.3f, 0.2f, 0.8f);
	};
	auto Chevron = [&](float X, float Y) { Ln(X, Y - 0.35f, X + 0.4f, Y); Ln(X + 0.4f, Y, X, Y + 0.35f); };
	auto Belt = [&]()
	{
		Ln(-0.9f, -0.05f, 0.9f, -0.05f); Ln(-0.9f, 0.6f, 0.9f, 0.6f); Ci(-0.7f, 0.28f, 0.3f); Ci(0.7f, 0.28f, 0.3f);
	};
	auto Fork = [&]()
	{
		Ln(-0.9f, 0.f, -0.1f, 0.f); Ln(-0.1f, 0.f, 0.8f, -0.6f); Ln(-0.1f, 0.f, 0.8f, 0.6f);
	};
	auto Drone = [&]()
	{
		Ln(-0.6f, -0.6f, 0.6f, 0.6f); Ln(0.6f, -0.6f, -0.6f, 0.6f);
		Ci(-0.7f, -0.7f, 0.28f); Ci(0.7f, -0.7f, 0.28f); Ci(-0.7f, 0.7f, 0.28f); Ci(0.7f, 0.7f, 0.28f);
		Fl(-0.15f, -0.15f, 0.3f, 0.3f);
	};

	switch (static_cast<jip::ESkill>(Skill))
	{
	case jip::ESkill::LeafBlower:
		Ln(-0.9f, -0.5f, 0.3f, -0.5f); Ln(-0.9f, 0.f, 0.7f, 0.f); Ln(-0.9f, 0.5f, 0.3f, 0.5f); Ln(0.7f, 0.f, 0.4f, -0.3f); Ln(0.7f, 0.f, 0.4f, 0.3f); break;
	case jip::ESkill::StrongArms:
		Ln(-0.6f, 0.f, 0.6f, 0.f); Fl(-0.9f, -0.5f, 0.3f, 1.f); Fl(0.6f, -0.5f, 0.3f, 1.f); Fl(-0.6f, -0.3f, 0.2f, 0.6f); Fl(0.4f, -0.3f, 0.2f, 0.6f); break;
	case jip::ESkill::Vacuum:
		Funnel(); break;
	case jip::ESkill::VacuumPower:
		Funnel(); Ln(0.7f, 0.35f, 0.7f, 0.95f); Ln(0.4f, 0.65f, 1.f, 0.65f); break;
	case jip::ESkill::BatPlush:
		Fl(-0.15f, -0.2f, 0.3f, 0.6f); Ln(-0.15f, -0.2f, -0.15f, -0.6f); Ln(0.15f, -0.2f, 0.15f, -0.6f);
		Ln(-0.15f, -0.1f, -0.9f, -0.5f); Ln(-0.9f, -0.5f, -0.75f, 0.1f); Ln(-0.75f, 0.1f, -0.45f, -0.1f); Ln(-0.45f, -0.1f, -0.15f, 0.4f);
		Ln(0.15f, -0.1f, 0.9f, -0.5f); Ln(0.9f, -0.5f, 0.75f, 0.1f); Ln(0.75f, 0.1f, 0.45f, -0.1f); Ln(0.45f, -0.1f, 0.15f, 0.4f); break;
	case jip::ESkill::BatRange:
		Ci(0.f, 0.f, 0.9f); Ci(0.f, 0.f, 0.45f); Fl(-0.08f, -0.08f, 0.16f, 0.16f); break;
	case jip::ESkill::BatEars:
		Ln(-0.8f, 0.7f, -0.6f, -0.8f); Ln(-0.6f, -0.8f, -0.1f, 0.7f); Ln(-0.8f, 0.7f, -0.1f, 0.7f);
		Ln(0.8f, 0.7f, 0.6f, -0.8f); Ln(0.6f, -0.8f, 0.1f, 0.7f); Ln(0.8f, 0.7f, 0.1f, 0.7f); break;
	case jip::ESkill::Generator:
		Ln(0.3f, -0.9f, -0.4f, 0.1f); Ln(0.34f, -0.86f, -0.36f, 0.14f); Ln(-0.4f, 0.1f, 0.1f, 0.1f); Ln(0.1f, 0.1f, -0.3f, 0.9f); Ln(0.14f, 0.12f, -0.26f, 0.92f); break;
	case jip::ESkill::Collector:
		Ln(-0.8f, 0.2f, -0.8f, 0.8f); Ln(-0.8f, 0.8f, 0.8f, 0.8f); Ln(0.8f, 0.8f, 0.8f, 0.2f); Ln(0.f, -0.8f, 0.f, 0.4f); Ln(0.f, 0.4f, -0.35f, 0.05f); Ln(0.f, 0.4f, 0.35f, 0.05f); break;
	case jip::ESkill::CollectorRange:
		Ci(0.f, 0.f, 0.9f); Ln(0.f, -0.45f, 0.f, 0.45f); Ln(0.f, 0.45f, -0.3f, 0.15f); Ln(0.f, 0.45f, 0.3f, 0.15f); break;
	case jip::ESkill::CollectorSpeed:
		Chevron(-0.7f, 0.f); Chevron(0.f, 0.f); break;
	case jip::ESkill::Drone:
		Drone(); break;
	case jip::ESkill::DroneRange:
		Ci(0.f, 0.f, 0.9f); Ln(-0.4f, -0.4f, 0.4f, 0.4f); Ln(0.4f, -0.4f, -0.4f, 0.4f); Fl(-0.1f, -0.1f, 0.2f, 0.2f); break;
	case jip::ESkill::DroneCap:
		Ln(-0.5f, -0.9f, 0.5f, -0.9f); Ln(0.f, -0.9f, 0.f, -0.3f); Rc(-0.8f, -0.3f, 1.6f, 1.1f); break;
	case jip::ESkill::DroneBox:
		Rc(-0.8f, -0.8f, 1.6f, 1.6f); Ln(-0.8f, -0.2f, 0.8f, -0.2f); Ln(0.f, -0.8f, 0.f, -0.2f); break;
	case jip::ESkill::Conveyor:
		Belt(); Rc(-0.3f, -0.7f, 0.6f, 0.5f); break;
	case jip::ESkill::ConveyorSpeed:
		Belt(); Chevron(-0.2f, -0.55f); break;
	case jip::ESkill::Sorter:
		Fork(); break;
	case jip::ESkill::SorterSpeed:
		Fork(); Chevron(-0.9f, -0.6f); break;
	case jip::ESkill::Bander:
		Rc(-0.8f, -0.5f, 1.6f, 1.f); Fl(-0.15f, -0.5f, 0.3f, 1.f); break;
	case jip::ESkill::BoxPacker:
		Rc(-0.7f, -0.5f, 1.4f, 1.2f); Ln(-0.7f, -0.5f, -0.4f, -0.9f); Ln(-0.4f, -0.9f, 0.9f, -0.9f); Ln(0.9f, -0.9f, 0.7f, -0.5f); Ln(0.9f, -0.9f, 0.9f, 0.3f); Ln(0.9f, 0.3f, 0.7f, 0.7f); break;
	case jip::ESkill::SortBander:
		Fork(); Fl(-0.6f, -0.3f, 0.2f, 0.6f); break;
	case jip::ESkill::Haggler:
		Ci(0.f, 0.f, 0.85f); Ln(0.f, -0.55f, 0.f, 0.55f); Ln(-0.3f, -0.25f, 0.3f, -0.25f); Ln(-0.3f, 0.25f, 0.3f, 0.25f); break;
	case jip::ESkill::Pocket:
		Ln(-0.7f, -0.2f, -0.5f, 0.8f); Ln(-0.5f, 0.8f, 0.5f, 0.8f); Ln(0.5f, 0.8f, 0.7f, -0.2f); Ln(-0.7f, -0.2f, 0.7f, -0.2f);
		Ln(-0.4f, -0.2f, -0.3f, -0.7f); Ln(0.4f, -0.2f, 0.3f, -0.7f); Ln(-0.3f, -0.7f, 0.3f, -0.7f); break;
	case jip::ESkill::PickSpeed:
		Ci(0.f, 0.f, 0.85f); Ln(0.f, 0.f, 0.f, -0.55f); Ln(0.f, 0.f, 0.4f, 0.2f); break;
	case jip::ESkill::CardHolder:
		Rc(-0.5f, -0.9f, 1.f, 1.8f); Fl(-0.2f, -0.2f, 0.4f, 0.4f); break;
	case jip::ESkill::CardShooter:
		Rc(-0.9f, -0.4f, 0.6f, 0.8f); Ln(-0.1f, 0.f, 0.9f, 0.f); Ln(0.9f, 0.f, 0.5f, -0.35f); Ln(0.9f, 0.f, 0.5f, 0.35f); break;
	case jip::ESkill::Stack4: case jip::ESkill::Stack5: case jip::ESkill::Stack6: case jip::ESkill::Stack7:
	{
		const int32 N = Skill - static_cast<int32>(jip::ESkill::Stack4) + 4;
		for (int32 I = 0; I < N; ++I)
		{
			Rc(-0.8f + I * (1.f / (N - 1)), -0.8f + I * (0.6f / (N - 1)), 0.6f, 0.9f);
		}
		break;
	}
	case jip::ESkill::Stamina:
		Rc(-0.8f, -0.4f, 1.4f, 0.8f); Fl(0.6f, -0.15f, 0.2f, 0.3f); Fl(-0.65f, -0.25f, 0.6f, 0.5f); break;
	case jip::ESkill::Regen:
		Ci(0.f, 0.f, 0.85f); Ln(0.f, -0.45f, 0.f, 0.45f); Ln(-0.45f, 0.f, 0.45f, 0.f); break;
	case jip::ESkill::MoveSpeed:
		Ln(-0.4f, 0.f, 0.9f, 0.f); Ln(0.9f, 0.f, 0.4f, -0.45f); Ln(0.9f, 0.f, 0.4f, 0.45f); Ln(-0.9f, -0.4f, -0.2f, -0.4f); Ln(-0.9f, 0.4f, -0.2f, 0.4f); break;
	case jip::ESkill::RoomExpand:
		Rc(-0.35f, -0.35f, 0.7f, 0.7f); Ln(-0.35f, -0.35f, -0.9f, -0.9f); Ln(0.35f, -0.35f, 0.9f, -0.9f); Ln(-0.35f, 0.35f, -0.9f, 0.9f); Ln(0.35f, 0.35f, 0.9f, 0.9f); break;
	case jip::ESkill::Jump:
		Ln(0.f, 0.8f, 0.f, -0.8f); Ln(0.f, -0.8f, -0.5f, -0.3f); Ln(0.f, -0.8f, 0.5f, -0.3f); Ln(-0.6f, 0.9f, 0.6f, 0.9f); break;
	default:
		Ci(0.f, 0.f, 0.7f); break;
	}
}

void AJIPHUD::DrawTree()
{
	const AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
	const jip::SkillTree& Tree = GM->GetSkills();
	const int64 Chips = GM->GetChipsCents();
	UFont* Big = GEngine->GetLargeFont();
	UFont* Mid = GEngine->GetMediumFont();
	UFont* Small = GEngine->GetSmallFont();

	// マウスが動いたら、マウスの下のスキルを選ぶ
	float MX = 0.f, MY = 0.f;
	if (PlayerOwner && PlayerOwner->GetMousePosition(MX, MY))
	{
		const FVector2D M(MX, MY);
		if (!UsesGamepad() && !M.Equals(LastMouse, 0.5))
		{
			LastMouse = M;
			const int32 Under = GetTreeSkillUnderMouse();
			if (Under >= 0 && Under != TreeSel)
			{
				TreeSel = Under;
				JIPAudio::Play(this, EJIPSound::UIMove, 0.35f);
			}
		}
	}

	Box(0.f, 0.f, Canvas->ClipX, Canvas->ClipY, FLinearColor(0.01f, 0.01f, 0.015f, 0.9f));
	const float L = 40.f * S;
	Label(JIP_TR("SKILL TREE", "スキルツリー"), L, 34.f * S, HudGold, Big, 1.6f, 0, Canvas->ClipX * 0.45f, 46.f * S);
	Label(JIP_TR("Spend chips to unlock along the lines. Everything resets when the run ends.",
		"稼いだチップで、線でつながった先へ開放していきます。ランが終わるとすべてリセットされます。"), L, 82.f * S, HudDim, Mid, 1.2f, 0, Canvas->ClipX - 2.f * L - 630.f * S, 38.f * S);
	Label(Money(static_cast<int64>(ShownChips)), Canvas->ClipX - L, 10.f * S, HudGold, Big, 3.2f, 2, Canvas->ClipX * 0.45f, 68.f * S);

	// ---- 木: 行 = 系統、列 = 左から右へ開放が進む。線は「前提のスキル」から引く ----
	const float LabelW = 140.f * S;
	const float GridX = L + LabelW;
	const float GridW = Canvas->ClipX - GridX - L;
	const float ColW = GridW / static_cast<float>(jip::NumTiers);
	const float GridY = 132.f * S;
	const float TipH = 168.f * S;
	const float RowH = (Canvas->ClipY - GridY - TipH - 40.f * S) / static_cast<float>(jip::NumBranches);

	TreeHits.Reset();
#if JIP_DEBUG_TOOLS
	// テスト用ボタン: 押すたびに $100,000 (F9 でも)。ストア用の撮影 (-JIPStoreShots) では出さない
	if (!FParse::Param(JIPLaunch::DebugArgs(), TEXT("JIPStoreShots")))
	{
		const float BW = 300.f * S, BH = 38.f * S;
		const float BX = Canvas->ClipX - L - BW;
		const float BY = 82.f * S;
		const bool bHot = GetTreeSkillUnderMouse() == -100;
		Box(BX, BY, BW, BH, bHot ? FLinearColor(0.3f, 0.22f, 0.04f, 0.95f) : FLinearColor(0.12f, 0.09f, 0.02f, 0.9f));
		Frame(BX, BY, BW, BH, HudGold, bHot ? 3.f : 1.5f);
		Label(JIP_TR("[TEST] +$100,000   (F9)", "[テスト用] +$100,000   (F9)"), BX + BW * 0.5f, BY + 7.f * S, HudGold, Mid, 1.05f, 1, BW - 8.f * S, BH - 12.f * S);
		TreeHits.Add({ -100, BX, BY, BW, BH });
		const float BX2 = BX - BW - 10.f * S, BY2 = BY;
		const bool bHot2 = GetTreeSkillUnderMouse() == -101;
		Box(BX2, BY2, BW, BH, bHot2 ? FLinearColor(0.3f, 0.22f, 0.04f, 0.95f) : FLinearColor(0.12f, 0.09f, 0.02f, 0.9f));
		Frame(BX2, BY2, BW, BH, HudGold, bHot2 ? 3.f : 1.5f);
		Label(JIP_TR("[TEST] Drop a Joker ahead   (F10)", "[テスト用] ジョーカーを前に出す   (F10)"), BX2 + BW * 0.5f, BY2 + 7.f * S, HudGold, Mid, 1.05f, 1, BW - 8.f * S, BH - 12.f * S);
		TreeHits.Add({ -101, BX2, BY2, BW, BH });
	}
#endif

	// 最初は「手札4枚」だけ見せる。買うと、ほかのスキルが全部見える
	if (!Tree.Has(jip::ESkill::Stack4))
	{
		bTreeFlying = false;
		const jip::ESkill Sk = jip::ESkill::Stack4;
		const int32 Id = static_cast<int32>(Sk);
		TreeSel = Id;
		const jip::EBuyCheck C = Tree.Check(Sk, Chips);
		const bool bOk = C == jip::EBuyCheck::Ok;
		const float W = 560.f * S, H = 92.f * S;
		const float X = (Canvas->ClipX - W) * 0.5f, Y = Canvas->ClipY * 0.36f;
		Box(X, Y, W, H, bOk ? FLinearColor(0.22f, 0.17f, 0.04f, 0.95f) : FLinearColor(0.1f, 0.09f, 0.06f, 0.95f));
		Frame(X, Y, W, H, bOk ? HudGold : FLinearColor(0.55f, 0.45f, 0.2f), bOk ? 3.f : 1.5f);
		{
			// アイコン (買えるときは光る)
			const float IS = 54.f * S;
			if (bOk) { DrawSkillGlow(X + 24.f * S + IS * 0.5f, Y + H * 0.5f, IS * 0.8f, BranchColors[static_cast<int32>(jip::EBranch::Self)], 0.5f + 0.5f * FMath::Sin(static_cast<float>(FPlatformTime::Seconds()) * 3.f), 0.f); }
			DrawSkillIcon(Id, X + 24.f * S + IS * 0.5f, Y + H * 0.5f, IS * 0.8f, bOk ? FLinearColor::White : FLinearColor(0.7f, 0.6f, 0.4f));
		}
		Label(UTF8_TO_TCHAR(jip::SkillName(Sk)), X + 100.f * S, Y + 14.f * S, FLinearColor::White, Mid, 1.5f, 0, 310.f * S, 38.f * S);
		Label(TreePriceText(Tree.NextPrice(Sk)), X + W - 24.f * S, Y + 14.f * S, HudGold, Mid, 1.5f, 2, 116.f * S, 38.f * S);
		Label(UTF8_TO_TCHAR(jip::SkillDesc(Sk)), X + 100.f * S, Y + 56.f * S, HudDim, Mid, 1.f, 0, W - 118.f * S, 29.f * S);
		TreeHits.Add({ Id, X, Y, W, H });
		bTreeLonePrev = true;
		TreeLoneRect = FVector4(X, Y, W, H);
		Label(JIP_TR("Start here. Unlock it and the rest of the tree appears.", "まずはここから。開放すると、ほかのスキルが見えるようになります。"),
			Canvas->ClipX * 0.5f, Y + H + 36.f * S, FLinearColor::White, Mid, 1.15f, 1);
		Label(bOk ? (UsesGamepad() ? JIP_TR("[A] Unlock", "[A] 開放") : JIP_TR("Click or press [Space] to unlock.", "クリックか [Space] で開放できます。"))
			: JIP_TR("Sell cards at the Delivery Box to earn chips.", "カードを拾って、納品ボックスに入れるとチップがたまります。"),
			Canvas->ClipX * 0.5f, Y + H + 72.f * S, bOk ? HudGold : HudDim, Mid, 1.05f, 1);
		Label(UsesGamepad() ? JIP_TR("[A] Unlock    [B] Close", "[A] 開放    [B] 閉じる") : JIP_TR("[Click / Space] Unlock    [Esc] Close", "[クリック / Space] 開放    [Esc] 閉じる"),
			Canvas->ClipX * 0.5f, Canvas->ClipY - 26.f * S, HudDim, Small, 1.2f, 1, Canvas->ClipX - 40.f * S, 23.f * S);
		return;
	}

	// まず全部の枠の位置を決める (線を先に描くため)
	struct FNodeRect { float X = 0.f, Y = 0.f, W = 0.f, H = 0.f; };
	TArray<FNodeRect> Rects;
	Rects.SetNum(jip::NumSkills);
	const float Gap = 6.f * S;
	const float NodeH = FMath::Min(48.f * S, (RowH - 14.f * S - Gap * (jip::NumSlots - 1)) / static_cast<float>(jip::NumSlots));
	const float TotalH = NodeH * jip::NumSlots + Gap * (jip::NumSlots - 1);
	for (int32 I = 0; I < jip::NumSkills; ++I)
	{
		const jip::SkillDef& D = jip::GetSkill(static_cast<jip::ESkill>(I));
		const float RY = GridY + RowH * static_cast<float>(D.Branch);
		FNodeRect& R = Rects[I];
		R.X = GridX + ColW * (D.Tier - 1) + 8.f * S;
		R.W = ColW - 28.f * S;
		R.H = NodeH;
		R.Y = RY + (RowH - TotalH) * 0.5f + (NodeH + Gap) * D.Slot;
	}

	for (int32 B = 0; B < jip::NumBranches; ++B)
	{
		const float RY = GridY + RowH * B;
		const FLinearColor BC = BranchColors[B];
		Box(L, RY + 3.f * S, GridX + GridW - L, RowH - 6.f * S, FLinearColor(BC.R, BC.G, BC.B, 0.035f));
		Box(L, RY + 3.f * S, 4.f * S, RowH - 6.f * S, BC);
		Label(UTF8_TO_TCHAR(jip::BranchName(static_cast<jip::EBranch>(B))), L + 16.f * S, RY + RowH * 0.5f - 12.f * S, BC, Mid, 1.25f, 0, LabelW - 22.f * S, 29.f * S);
	}

	// 前提のスキルから、開放できるスキルへ線を引く (前提を買っていれば系統の色で明るく)
	for (int32 I = 0; I < jip::NumSkills; ++I)
	{
		const jip::SkillDef& D = jip::GetSkill(static_cast<jip::ESkill>(I));
		if (D.Tier < 1 || D.Requires == jip::ESkill::None) { continue; }
		if (jip::GetSkill(D.Requires).Branch != D.Branch) { continue; }   // ほかの系統の前提 (コンベア ← 回収機) は、線を引かない
		const FNodeRect& P = Rects[static_cast<int32>(D.Requires)];
		const FNodeRect& C = Rects[I];
		const FLinearColor BC = BranchColors[static_cast<int32>(D.Branch)];
		const bool bOn = Tree.Level(D.Requires) >= D.RequiresLevel;
		const FLinearColor LC = bOn ? FLinearColor(BC.R, BC.G, BC.B, 0.95f) : FLinearColor(0.2f, 0.2f, 0.22f, 0.9f);
		const float X0 = P.X + P.W, Y0 = P.Y + P.H * 0.5f;
		const float X1 = C.X, Y1 = C.Y + C.H * 0.5f;
		const float XM = X0 + (X1 - X0) * 0.5f;
		const float Th = (bOn ? 3.f : 2.f) * S;
		HudLine(X0, Y0, XM, Y0, LC, Th);
		HudLine(XM, Y0, XM, Y1, LC, Th);
		HudLine(XM, Y1, X1, Y1, LC, Th);
	}

	// 開放した瞬間を見つける (前のフレームよりレベルが上がったスキルは、しばらく光の輪を広げる)
	const double Now = FPlatformTime::Seconds();
	if (TreePrevLevels.Num() != jip::NumSkills)
	{
		TreePrevLevels.SetNum(jip::NumSkills);
		TreeFlashStart.Init(-100.0, jip::NumSkills);
		for (int32 I = 0; I < jip::NumSkills; ++I) { TreePrevLevels[I] = Tree.Level(static_cast<jip::ESkill>(I)); }   // 開いた瞬間のぶんは光らせない
	}
	for (int32 I = 0; I < jip::NumSkills; ++I)
	{
		const int32 LvNow = Tree.Level(static_cast<jip::ESkill>(I));
		if (LvNow > TreePrevLevels[I]) { TreeFlashStart[I] = Now; }
		TreePrevLevels[I] = LvNow;
	}
	if (bTreeLonePrev)
	{
		// 手札4枚だけの画面から、全体の画面へ: 演出を始める
		bTreeLonePrev = false;
		TreeIntroStart = Now;
		TreeFlashStart[static_cast<int32>(jip::ESkill::Stack4)] = Now + 0.9;   // カードが着いたときに光る
	}
	constexpr double IntroDur = 3.2;
	const double IntroT = Now - TreeIntroStart;
	const bool bIntro = !bReduceFlashing && IntroT >= 0.0 && IntroT < IntroDur;
	bTreeFlying = bIntro && IntroT < 0.9;   // 手札4枚のカードが、木の位置へ飛んでいる間

	for (int32 Id = 0; Id < jip::NumSkills; ++Id)
	{
		const jip::ESkill Sk = static_cast<jip::ESkill>(Id);
		const jip::SkillDef& D = jip::GetSkill(Sk);
		if (D.Tier < 1) { continue; }   // 廃止したスキルは描かない
		if (bTreeFlying && Sk == jip::ESkill::Stack4) { continue; }   // 飛んでいるあいだは、飛ぶカードのほうを描く
		const FLinearColor BC = BranchColors[static_cast<int32>(D.Branch)];
		const FNodeRect& R = Rects[Id];
		const jip::EBuyCheck C = Tree.Check(Sk, Chips);
		const int32 Lv = Tree.Level(Sk);
		// 見た目の約束 (他のゲームのツリーと同じ): 開放済み = 系統の色でべったり塗る / 買える = 暗い地に白い太枠 /
		// チップ不足 = 暗い地に系統の色の細枠、値段は赤 / まだ開放できない = ほぼ黒で、文字も暗い
		FLinearColor Fill(0.02f, 0.02f, 0.025f, 0.92f);      // まだ開放できない = さらに暗く
		FLinearColor Edge(0.11f, 0.11f, 0.13f);
		FLinearColor Text(0.27f, 0.27f, 0.3f);
		FLinearColor PriceColor = Text;
		float EdgeW = 1.f;
		FString Right;
		switch (C)
		{
		case jip::EBuyCheck::Owned:
		case jip::EBuyCheck::MaxLevel:
			Fill = FLinearColor(BC.R * 0.4f, BC.G * 0.4f, BC.B * 0.4f, 1.f); Edge = BC; EdgeW = 2.f; Text = FLinearColor::White; PriceColor = FLinearColor::White;
			Right = C == jip::EBuyCheck::MaxLevel ? FString::Printf(TEXT("Lv %d  %s"), Lv, JIP_TR("MAX", "最大")) : FString(JIP_TR("OWNED", "開放済み"));
			break;
		case jip::EBuyCheck::Ok:
			Fill = FLinearColor(0.15f, 0.15f, 0.18f, 0.98f); Edge = FLinearColor::White; EdgeW = 3.f; Text = FLinearColor::White; PriceColor = HudGold; Right = TreePriceText(Tree.NextPrice(Sk)); break;
		case jip::EBuyCheck::NotEnoughChips:
			Fill = FLinearColor(0.05f, 0.05f, 0.06f, 0.95f); Edge = FLinearColor(BC.R * 0.65f, BC.G * 0.65f, BC.B * 0.65f); EdgeW = 1.5f; Text = FLinearColor(0.78f, 0.78f, 0.8f);
			PriceColor = FLinearColor(1.f, 0.16f, 0.14f); Right = TreePriceText(Tree.NextPrice(Sk)); break;
		default:
			Right = TreePriceText(Tree.NextPrice(Sk)); break;
		}
		if (D.MaxLevel > 1 && Lv > 0 && C != jip::EBuyCheck::MaxLevel)
		{
			Right = FString::Printf(TEXT("Lv %d  %s"), Lv, *TreePriceText(Tree.NextPrice(Sk)));
		}
		// ミッション対象は金枠で示す
		const bool bMissionNode = Id == GM->GetMissionSkill() && Lv == 0;
		const float MPulse = bReduceFlashing ? 0.65f : 0.5f + 0.5f * FMath::Sin(static_cast<float>(Now) * 5.f);
		if (bMissionNode)
		{
			const float TagY = GridY + RowH * (static_cast<float>(D.Branch) + 0.5f) + 23.f * S;
			Box(L + 12.f * S, TagY, LabelW - 20.f * S, 28.f * S, HudGold);
			Label(JIP_TR("MISSION", "ミッション"), L + LabelW * 0.5f + 2.f * S, TagY + 2.f * S, FLinearColor::Black, Mid, 1.f, 1, LabelW - 24.f * S, 24.f * S);
			for (int32 K = 3; K >= 1; --K)
			{
				const float G = static_cast<float>(K) * 5.f * S;
				Box(R.X - G, R.Y - G, R.W + G * 2.f, R.H + G * 2.f, FLinearColor(1.f, 0.8f, 0.3f, (0.10f + 0.16f * MPulse) / static_cast<float>(K)));
			}
		}
		Box(R.X, R.Y, R.W, R.H, Fill);
		if (C == jip::EBuyCheck::Ok || C == jip::EBuyCheck::NotEnoughChips) { Box(R.X, R.Y, 6.f * S, R.H, BC); }   // 系統の色の帯
		const bool bSel = (Id == TreeSel);
		Frame(R.X, R.Y, R.W, R.H, bMissionNode ? FLinearColor(1.f, 0.85f, 0.35f, 0.6f + 0.4f * MPulse) : (bSel ? FLinearColor(1.f, 0.82f, 0.35f) : Edge), (bSel || bMissionNode) ? 3.5f : EdgeW);
		if (bSel) { Frame(R.X + 4.f * S, R.Y + 4.f * S, R.W - 8.f * S, R.H - 8.f * S, FLinearColor::White, 1.f); }
		const float TextScale = R.H < 34.f * S ? 1.f : 1.3f;
		// アイコン: 開放済みは系統の色で光る / 買えるものは白 / ほかは暗く
		const float IconSize = FMath::Min(R.H - 12.f * S, 30.f * S);
		const float IconCX = R.X + 9.f * S + IconSize * 0.5f;
		const float IconCY = R.Y + R.H * 0.5f;
		const bool bOwnedNode = Lv > 0;
		if (bOwnedNode)
		{
			const float Pulse = 0.5f + 0.5f * FMath::Sin(static_cast<float>(Now) * 2.4f + Id * 0.7f);
			const float Flash = Now < TreeFlashStart[Id] ? 0.f : FMath::Clamp(1.f - static_cast<float>(Now - TreeFlashStart[Id]) / 0.9f, 0.f, 1.f);
			DrawSkillGlow(IconCX, IconCY, IconSize * 0.75f, BC, Pulse, Flash);
		}
		FLinearColor IconColor = FLinearColor(0.19f, 0.19f, 0.22f, 1.f);
		if (bOwnedNode) { IconColor = FLinearColor(0.4f * BC.R + 0.6f, 0.4f * BC.G + 0.6f, 0.4f * BC.B + 0.6f, 1.f); }
		else if (C == jip::EBuyCheck::Ok) { IconColor = FLinearColor::White; }
		else if (C == jip::EBuyCheck::NotEnoughChips) { IconColor = FLinearColor(BC.R * 0.7f, BC.G * 0.7f, BC.B * 0.7f, 1.f); }
		DrawSkillIcon(Id, IconCX, IconCY, IconSize * 0.8f, IconColor);
		const float NameX = R.X + IconSize + 16.f * S;
		const float Available = R.W - IconSize - 34.f * S;
		float PriceW = 0.f, PriceH = 0.f;
		SharpSize(JIPLoc::Localize(Right), PriceW, PriceH, Mid, TextScale * S);
		PriceW = FMath::Min(PriceW + 2.f * S, Available * 0.49f);
		const float TextY = R.Y + (R.H - FMath::Min(PriceH, R.H - 4.f * S)) * 0.5f;   // 枠の上下の真ん中
		const FString Name = Sk == jip::ESkill::BatPlush ? FString(JIP_TR("Bat plush", "コウモリ")) :
			FString(UTF8_TO_TCHAR(jip::SkillName(Sk))).Replace(TEXT("ブロワー"), TEXT("ブロアー"));
		Label(Name, NameX, TextY, Text, Mid, TextScale, 0, Available - PriceW, R.H - 4.f * S);
		Label(Right, R.X + R.W - 10.f * S, TextY, PriceColor, Mid, TextScale, 2, PriceW, R.H - 4.f * S);
		TreeHits.Add({ Id, R.X, R.Y, R.W, R.H });
	}

	// ---- 選択中のスキルの説明 ----
	{
		const jip::ESkill Sk = static_cast<jip::ESkill>(FMath::Clamp(TreeSel, 0, jip::NumSkills - 1));
		const jip::SkillDef& D = jip::GetSkill(Sk);
		const jip::EBuyCheck C = Tree.Check(Sk, Chips);
		const float TY = Canvas->ClipY - TipH - 30.f * S;
		const FLinearColor BC = BranchColors[static_cast<int32>(D.Branch)];
		Box(L, TY, Canvas->ClipX - L * 2.f, TipH, FLinearColor(0.f, 0.f, 0.f, 0.6f));
		Frame(L, TY, Canvas->ClipX - L * 2.f, TipH, BC, 1.f);
		const float DetailW = Canvas->ClipX - 2.f * L - 180.f * S;
		const FString Name = FString(UTF8_TO_TCHAR(jip::SkillName(Sk))).Replace(TEXT("ブロワー"), TEXT("ブロアー"));
		Label(Name, L + 20.f * S, TY + 10.f * S, BC, Big, 1.5f, 0, DetailW * 0.6f, 36.f * S);
		const FString Branch = UTF8_TO_TCHAR(jip::BranchName(D.Branch));
		const FString Caption = TreeSel == GM->GetMissionSkill() ? FString(JIP_TR("MISSION", "ミッション")) : Branch;
		Label(Caption, L + 20.f * S + DetailW, TY + 15.f * S, HudGold, Mid, 1.2f, 2, DetailW * 0.38f, 30.f * S);
		FString Desc = UTF8_TO_TCHAR(jip::SkillDesc(Sk));
		switch (Sk)
		{
		case jip::ESkill::ConveyorSpeed:
		{
			const float CurrentRate = jip::BeltFeed::CardsPerSecond(Tree.Level(Sk), GM->GetBuffs().MachineSpeed);
			const float MaxRate = jip::BeltFeed::CardsPerSecond(D.MaxLevel, GM->GetBuffs().MachineSpeed);
			Desc = jip::IsJapanese() ? FString::Printf(TEXT("通常札の搬出速度は現在約%.1f枚/秒、最大Lv%dで約%.1f枚/秒。"), CurrentRate, D.MaxLevel, MaxRate)
				: FString::Printf(TEXT("Loose cards leave the machine at about %.1f cards/s now, rising to %.1f cards/s at max level (%d)."), CurrentRate, MaxRate, D.MaxLevel);
			break;
		}
		case jip::ESkill::SorterSpeed:
		{
			const float CurrentRate = jip::SorterCardsPerSec(Tree.Level(Sk)) * GM->GetBuffs().MachineSpeed;
			const float MaxRate = jip::SorterCardsPerSec(D.MaxLevel) * GM->GetBuffs().MachineSpeed;
			Desc = jip::IsJapanese() ? FString::Printf(TEXT("仕分け機3種の速度は電力が十分なら現在%.1f枚/秒、最大Lv%dで%.1f枚/秒。"), CurrentRate, D.MaxLevel, MaxRate)
				: FString::Printf(TEXT("At full power, all three sorters process %.1f cards/s now and %.1f cards/s at max level (%d)."), CurrentRate, MaxRate, D.MaxLevel);
			break;
		}
		case jip::ESkill::SortBander:
			Desc = jip::IsJapanese()
				? FString::Printf(TEXT("バラ52枚で帯付き1束。傷物の基本額はバラで$5.20、帯付きで$7.80。消費8kW。基本速度は毎秒%.0f枚、仕分け速度Lv2で毎秒%.0f枚。処理が遅いと売上が下がることもある。"), jip::SorterCardsPerSec(0), jip::SorterCardsPerSec(2))
				: FString::Printf(TEXT("Bands any 52 loose cards. Worn cards: $5.20 loose, $7.80 banded before bonuses. 8 kW. Base speed %.0f cards/s (%.0f at Sorting Speed Lv 2). A slow sorter can limit sales."), jip::SorterCardsPerSec(0), jip::SorterCardsPerSec(2));
			break;
		case jip::ESkill::BoxPacker:
			Desc = JIP_TR("Packs 52 loose cards into a box. Sells for 1.8 times the mixed set price. The banding bonus does not stack.", "バラ52枚を箱詰めして払い出す。買取額は混在セットの1.8倍。帯掛けの倍率は重ならない。");
			break;
		case jip::ESkill::Sorter:
			Desc = JIP_TR("Sorts cards from IN to OUT. When the beacon lights up, approach the center and press [Q] to retrieve a Joker.", "IN から OUT へカードを仕分ける。回転灯が光ったら本体に近づき、[Q] でジョーカーを取り出そう。");
			break;
		case jip::ESkill::LeafBlower:
			Desc = JIP_TR("Select the blower with [2]. Hold [RMB] to dig. Power and range increase with each level (max Lv 5).", "[2] でブロアーを選び、[RMB] 長押しで山を掘る。レベルごとに強さと範囲が増す（最大Lv5）。");
			break;
		case jip::ESkill::Vacuum:
			Desc = JIP_TR("Select the vacuum with [4]. Hold [RMB] to add cards directly to your inventory. Jokers cannot be vacuumed.", "[4] で掃除機を選び、[RMB] 長押しで吸い込む。カードは所持に入る。ジョーカーは吸えない。");
			break;
		case jip::ESkill::BatPlush:
			Desc = JIP_TR("Select the bat plush with [3]. Its eyes glow within 1 m of a Joker.", "[3] でコウモリのぬいぐるみを選ぶ。1m以内にジョーカーがあると目が光る。");
			break;
		case jip::ESkill::CollectorRange:
			Desc = JIP_TR("Collector radius starts at 1.2 m. Each level adds 0.3 m, up to 2.7 m.", "回収半径は初期1.2m。レベルごとに0.3m広がり、最大2.7m。");
			break;
		default:
			Desc.ReplaceInline(TEXT("Discard Tray"), TEXT("Delivery Box"));
			Desc.ReplaceInline(TEXT("ブロワー"), TEXT("ブロアー"));
			Desc.ReplaceInline(TEXT("トレイの買い取り額"), TEXT("納品ボックスの買取額"));
			break;
		}
		const TArray<FString> Lines = WrapLines(Controls(GM, Desc), Mid, 1.35f, DetailW);
		const float LineH = FMath::Min(33.f, 78.f / FMath::Max(1, Lines.Num())) * S;
		for (int32 I = 0; I < Lines.Num(); ++I)
		{
			Label(Lines[I], L + 20.f * S, TY + 50.f * S + I * LineH, FLinearColor::White, Mid, 1.35f, 0, DetailW, LineH - S, false);
		}
		FString Status = UTF8_TO_TCHAR(jip::BuyCheckText(C));
		if (UsesGamepad() && C == jip::EBuyCheck::Ok) { Status = JIP_TR("[A] Unlock", "[A] 開放"); }
		if (C == jip::EBuyCheck::NeedRequirement && D.Requires != jip::ESkill::None)
		{
			const FString Req = FString(UTF8_TO_TCHAR(jip::SkillName(D.Requires))).Replace(TEXT("ブロワー"), TEXT("ブロアー"));
			if (D.RequiresLevel > 1)
			{
				Status = jip::IsJapanese() ? FString::Printf(TEXT("先に「%s」を Lv%d にする必要があります"), *Req, D.RequiresLevel) : FString::Printf(TEXT("Needs %s at Lv %d first"), *Req, D.RequiresLevel);
			}
			else { Status = jip::IsJapanese() ? FString::Printf(TEXT("先に「%s」が必要です"), *Req) : FString::Printf(TEXT("Needs %s first"), *Req); }
		}
		if (C == jip::EBuyCheck::Ok || C == jip::EBuyCheck::NotEnoughChips)
		{
			Status = FString::Printf(TEXT("%s   -   %s"), *TreePriceText(Tree.NextPrice(Sk)), *Status);
		}
		const FLinearColor SC = C == jip::EBuyCheck::Ok ? HudGold : (C == jip::EBuyCheck::Owned || C == jip::EBuyCheck::MaxLevel ? BC : FLinearColor(1.f, 0.6f, 0.45f));
		Label(Status, L + 20.f * S, TY + 129.f * S, SC, Mid, 1.35f, 0, DetailW, 34.f * S);
		// 右端に大きなアイコン
		{
			const float IS = 84.f * S;
			const float ICX = Canvas->ClipX - L - 70.f * S, ICY = TY + TipH * 0.5f + 8.f * S;
			const bool bOwned = Tree.Level(Sk) > 0;
			if (bOwned)
			{
				const float Pulse = 0.5f + 0.5f * FMath::Sin(static_cast<float>(FPlatformTime::Seconds()) * 2.4f);
				DrawSkillGlow(ICX, ICY, IS * 0.7f, BC, Pulse, 0.f);
			}
			const FLinearColor Ic = bOwned ? FLinearColor(0.4f * BC.R + 0.6f, 0.4f * BC.G + 0.6f, 0.4f * BC.B + 0.6f, 1.f) : FLinearColor(0.4f, 0.4f, 0.44f, 1.f);
			DrawSkillIcon(static_cast<int32>(Sk), ICX, ICY, IS * 0.8f, Ic);
		}
	}
	Label(UsesGamepad() ? JIP_TR("[A] Unlock    D-pad Move    [B] Close    [Y] Joker codex", "[A] 開放    十字キー 移動    [B] 閉じる    [Y] ジョーカー図鑑")
		: JIP_TR("[Click / Space] Unlock    [WASD / Arrows] Move    [Esc] Close", "[クリック / Space] 開放    [WASD / 矢印] 移動    [Esc] 閉じる"),
		Canvas->ClipX * 0.5f, Canvas->ClipY - 26.f * S, HudDim, Small, 1.2f, 1, Canvas->ClipX - 40.f * S, 23.f * S);

	// ---- 開放の演出 (映画のように): 黒帯が出て、カードが木の位置へ飛び、ツリーが左から広がる ----
	if (bIntro)
	{
		const float Wd = Canvas->ClipX, Ht = Canvas->ClipY;
		auto Ease3 = [](float X) { X = FMath::Clamp(X, 0.f, 1.f); return 1.f - FMath::Pow(1.f - X, 3.f); };
		const float T = static_cast<float>(IntroT);
		// 広がる幕 (まだ見せない右側を、暗い幕で隠す)
		const float Reveal = Ease3((T - 0.7f) / 1.9f);
		if (Reveal < 1.f)
		{
			const float WipeX = L + (Wd - L) * Reveal;
			Box(WipeX, GridY - 14.f * S, Wd - WipeX, Ht - GridY + 14.f * S - (Ht - (Ht - TipH - 30.f * S)) , FLinearColor(0.01f, 0.01f, 0.015f, 0.97f));
			Box(WipeX, Ht - TipH - 30.f * S, Wd - WipeX, TipH + 30.f * S, FLinearColor(0.01f, 0.01f, 0.015f, 0.97f));
			for (int32 K = 0; K < 14; ++K)
			{
				Box(WipeX - (K + 1) * 7.f * S, GridY - 14.f * S, 7.f * S, Ht - GridY + 14.f * S, FLinearColor(0.01f, 0.01f, 0.015f, 0.6f * (1.f - K / 14.f)));
			}
			Box(WipeX - 2.f * S, GridY - 14.f * S, 4.f * S, Ht - GridY + 14.f * S, FLinearColor(1.f, 0.85f, 0.4f, 0.9f));
			Box(WipeX - 10.f * S, GridY - 14.f * S, 20.f * S, Ht - GridY + 14.f * S, FLinearColor(1.f, 0.85f, 0.4f, 0.18f));
		}
		// 飛ぶカード: 画面中央の大きなカードが、木の「本人」の列の位置へ縮みながら移動する
		if (bTreeFlying)
		{
			const FNodeRect& R = Rects[static_cast<int32>(jip::ESkill::Stack4)];
			const float F = Ease3(T / 0.9f);
			const float X = FMath::Lerp(static_cast<float>(TreeLoneRect.X), R.X, F);
			const float Y = FMath::Lerp(static_cast<float>(TreeLoneRect.Y), R.Y, F);
			const float Wc = FMath::Lerp(static_cast<float>(TreeLoneRect.Z), R.W, F);
			const float Hc = FMath::Lerp(static_cast<float>(TreeLoneRect.W), R.H, F);
			const FLinearColor BC = BranchColors[static_cast<int32>(jip::EBranch::Self)];
			DrawSkillGlow(X + Wc * 0.5f, Y + Hc * 0.5f, FMath::Max(Wc, Hc) * 0.5f, BC, 0.8f, 0.f);
			Box(X, Y, Wc, Hc, FLinearColor(BC.R * 0.4f, BC.G * 0.4f, BC.B * 0.4f, 1.f));
			Frame(X, Y, Wc, Hc, BC, 3.f);
			const float IS = FMath::Min(Hc - 12.f * S, 54.f * S);
			DrawSkillIcon(static_cast<int32>(jip::ESkill::Stack4), X + 14.f * S + IS * 0.5f, Y + Hc * 0.5f, IS * 0.8f, FLinearColor::White);
			Label(UTF8_TO_TCHAR(jip::SkillName(jip::ESkill::Stack4)), X + 14.f * S + IS + 10.f * S, Y + Hc * 0.5f - 10.f * S * FMath::Lerp(1.5f, 1.05f, F), FLinearColor::White, Mid, FMath::Lerp(1.5f, 1.05f, F));
		}
		// 黒帯 (上下から入って、終わりに出ていく) と、字幕
		const float BarIn = Ease3(T / 0.35f);
		const float BarOut = 1.f - Ease3((T - static_cast<float>(IntroDur - 0.5)) / 0.5f);
		const float Bar = Ht * 0.1f * BarIn * BarOut;
		Box(0.f, 0.f, Wd, Bar, FLinearColor::Black);
		Box(0.f, Ht - Bar, Wd, Bar, FLinearColor::Black);
		if (Bar > 4.f)
		{
			const float A = FMath::Clamp((T - 0.5f) / 0.5f, 0.f, 1.f) * BarOut;
			Label(JIP_TR("THE TREE OPENS", "ツリーが開く"), Wd * 0.5f, Ht - Bar * 0.5f - 14.f * S, FLinearColor(1.f, 0.85f, 0.4f, A), Mid, 1.6f, 1);
		}
	}
}

// ============================================================================
// オプション画面 (T キー)
// ============================================================================
TArray<int32> AJIPHUD::OptionsItemsInTab(int32 Tab) const
{
	TArray<int32> Out;
	const TArray<JIPOptions::FItem>& Items = JIPOptions::Items();
	for (int32 I = 0; I < Items.Num(); ++I)
	{
		if (Items[I].Tab == Tab) { Out.Add(I); }
	}
	return Out;
}

void AJIPHUD::OptionsApplied(int32 ItemIndex)
{
	AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
	if (!GM) { return; }
	const JIPOptions::FItem& It = JIPOptions::Items()[ItemIndex];
	if (It.bDisplay) { GM->GetOptions().bDisplayCustomized = true; }
	GM->ApplyOptions(It.bDisplay);
	if (It.Tab == JIPOptions::TabGameplay && !GM->GetOptions().bScreenShake)
	{
		if (AJIPCharacter* Ch = Cast<AJIPCharacter>(GetOwningPawn())) { Ch->ResetToolMotion(); }
	}
}

void AJIPHUD::OptionsMove(int32 Delta)
{
	const TArray<int32> Rows = OptionsItemsInTab(OptTab);
	if (Rows.Num() == 0) { return; }
	OptSel = (OptSel + Delta + Rows.Num()) % Rows.Num();
	JIPAudio::Play(this, EJIPSound::UIMove, 0.4f);
}

void AJIPHUD::OptionsChange(int32 Delta)
{
	AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
	const TArray<int32> Rows = OptionsItemsInTab(OptTab);
	if (!GM || !Rows.IsValidIndex(OptSel)) { return; }
	const JIPOptions::FItem& It = JIPOptions::Items()[Rows[OptSel]];
	JIPOptions::Step(It, GM->GetOptions(), Delta);
	OptionsApplied(Rows[OptSel]);
}

void AJIPHUD::OptionsTab(int32 Delta)
{
	// 画面に並んでいる順 (JIPOptions::TabOrder) で切り替える
	int32 Pos = 0;
	for (int32 I = 0; I < JIPOptions::NumTabs; ++I) { if (JIPOptions::TabOrder[I] == OptTab) { Pos = I; break; } }
	Pos = (Pos + Delta + JIPOptions::NumTabs) % JIPOptions::NumTabs;
	OptTab = JIPOptions::TabOrder[Pos];
	OptSel = 0;
	OptScroll = 0;
	OptCaptureItem = -1;
	JIPAudio::Play(this, EJIPSound::UIMove, 0.5f, 1.1f);
}

void AJIPHUD::OptionsActivate()
{
	const TArray<int32> Rows = OptionsItemsInTab(OptTab);
	if (Rows.IsValidIndex(OptSel) && JIPOptions::Items()[Rows[OptSel]].Kind == JIPOptions::EKind::Key)
	{
		OptCaptureItem = Rows[OptSel];
		AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
		OptCandidate = JIPInput::GetKey(GM->GetOptions(), static_cast<EJIPAction>(JIPOptions::Items()[OptCaptureItem].Action));
		JIPAudio::Play(this, EJIPSound::UIOpen, 0.6f);
	}
	else if (Rows.IsValidIndex(OptSel) && !OptionsSelectedIsSlider()) { OptionsChange(1); }
}

// パッドでもキーボードの割り当てを選べる。パッド自体の操作は固定
void AJIPHUD::OptionsCycleCandidate(int32 Dir)
{
	TArray<FKey> Candidates;
	for (int32 I = 0; I < JIPInput::NumActions; ++I) { Candidates.AddUnique(JIPInput::DefaultKey(static_cast<EJIPAction>(I))); }
	TArray<FKey> All;
	EKeys::GetAllKeys(All);
	for (const FKey& K : All)
	{
		if (JIPInput::IsBindingKey(K)) { Candidates.AddUnique(K); }
	}
	const int32 Pos = Candidates.IndexOfByKey(OptCandidate);
	OptCandidate = Candidates[(FMath::Max(Pos, 0) + Dir + Candidates.Num()) % Candidates.Num()];
}

void AJIPHUD::OptionsConfirmCandidate()
{
	OptionsCaptureKey(OptCandidate);
}

void AJIPHUD::OptionsCaptureKey(const FKey& Key)
{
	AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
	if (GM && OptCaptureItem >= 0 && JIPInput::IsBindingKey(Key))
	{
		JIPInput::SetKey(GM->GetOptions(), static_cast<EJIPAction>(JIPOptions::Items()[OptCaptureItem].Action), Key);
		JIPAudio::Play(this, EJIPSound::Buy, 0.5f);
	}
	OptCaptureItem = -1;
}

void AJIPHUD::OptionsCancelCapture()
{
	OptCaptureItem = -1;
	JIPAudio::Play(this, EJIPSound::UIOpen, 0.5f, 0.85f);
}

void AJIPHUD::OptionsWheel(int32 Dir)
{
	const TArray<int32> Rows = OptionsItemsInTab(OptTab);
	if (Rows.Num() > 0) { OptSel = FMath::Clamp(OptSel + Dir * 3, 0, Rows.Num() - 1); }
}

void AJIPHUD::OptionsResetTab()
{
	AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
	if (!GM) { return; }
	JIPOptions::ResetTab(GM->GetOptions(), OptTab);
	if (OptTab == JIPOptions::TabDisplay) { GM->GetOptions().bDisplayCustomized = true; }
	GM->ApplyOptions(OptTab == JIPOptions::TabDisplay);
	JIPAudio::Play(this, EJIPSound::UIOpen, 0.5f, 0.9f);
}

void AJIPHUD::OptionsMouse(bool bPressed, bool bHeld)
{
	AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
	float MX = 0.f, MY = 0.f;
	if (!GM || !PlayerOwner || !PlayerOwner->GetMousePosition(MX, MY)) { OptDragItem = -1; return; }
	const TArray<JIPOptions::FItem>& Items = JIPOptions::Items();
	auto Inside = [MX, MY](float X, float Y, float W, float H) { return MX >= X && MX <= X + W && MY >= Y && MY <= Y + H; };

	if (bPressed)
	{
		for (const FOptRect& T : OptTabHits)
		{
			if (Inside(T.X, T.Y, T.W, T.H)) { if (OptTab != T.Id) { OptTab = T.Id; OptSel = 0; JIPAudio::Play(this, EJIPSound::UIMove, 0.5f, 1.1f); } return; }
		}
		if (Inside(OptResetHit.X, OptResetHit.Y, OptResetHit.W, OptResetHit.H)) { OptionsResetTab(); return; }
		if (Inside(OptCloseHit.X, OptCloseHit.Y, OptCloseHit.W, OptCloseHit.H)) { GM->ToggleOptions(); JIPAudio::Play(this, EJIPSound::UIOpen, 0.6f, 0.85f); return; }
		for (const FOptHit& H : OptRowHits)
		{
			if (!Inside(H.X, H.Y, H.W, H.H)) { continue; }
			OptSel = H.RowInTab;
			const JIPOptions::FItem& It = Items[H.Item];
			if (It.Kind == JIPOptions::EKind::Slider)
			{
				if (MX >= H.TrackX - 8.f * S && MX <= H.TrackX + H.TrackW + 8.f * S)
				{
					OptDragItem = H.Item;
					JIPOptions::SetSliderNormalized(It, GM->GetOptions(), (MX - H.TrackX) / H.TrackW);
					OptionsApplied(H.Item);
				}
				else if (MX >= H.ValueX)
				{
					JIPOptions::Step(It, GM->GetOptions(), MX < H.TrackX ? -1 : 1);
					OptionsApplied(H.Item);
				}
			}
			else if (It.Kind == JIPOptions::EKind::Key)
			{
				if (MX >= H.ValueX) { OptionsActivate(); }
			}
			else if (MX >= H.ValueX)
			{
				// 値の左半分で戻す、右半分で進める (切り替えは 1 回で反転)
				JIPOptions::Step(It, GM->GetOptions(), MX < H.ValueX + H.ValueW * 0.5f ? -1 : 1);
				OptionsApplied(H.Item);
				JIPAudio::Play(this, EJIPSound::UIMove, 0.4f);
			}
			return;
		}
		return;
	}
	if (bHeld && OptDragItem >= 0)
	{
		for (const FOptHit& H : OptRowHits)
		{
			if (H.Item != OptDragItem) { continue; }
			JIPOptions::SetSliderNormalized(Items[H.Item], GM->GetOptions(), (MX - H.TrackX) / H.TrackW);
			OptionsApplied(H.Item);
			break;
		}
	}
	if (!bHeld) { OptDragItem = -1; }
}

void AJIPHUD::DrawOptions()
{
	AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
	if (!GM) { return; }
	const bool bJa = jip::IsJapanese();
	const TArray<JIPOptions::FItem>& Items = JIPOptions::Items();
	const FJIPOptions& O = GM->GetOptions();
	UFont* Big = GEngine->GetLargeFont();
	UFont* Mid = GEngine->GetMediumFont();
	UFont* Small = GEngine->GetSmallFont();

	const TArray<int32> Rows = OptionsItemsInTab(OptTab);
	OptSel = FMath::Clamp(OptSel, 0, FMath::Max(0, Rows.Num() - 1));

	// マウスが動いたら、マウスの下の項目を選ぶ
	float MX = 0.f, MY = 0.f;
	const bool bHaveMouse = !UsesGamepad() && !IsCapturingKey() && PlayerOwner && PlayerOwner->GetMousePosition(MX, MY);
	bool bMouseMoved = false;
	if (bHaveMouse)
	{
		const FVector2D M(MX, MY);
		bMouseMoved = !M.Equals(OptLastMouse, 0.5);
		OptLastMouse = M;
	}

	// ---- パネル (左側。後ろの景色は見えたまま = 色合いを見ながら調整できる) ----
	const float RowH = 38.f * S;
	const float PX = 28.f * S;
	const float PY = 30.f * S;
	const float PW = 1000.f * S;
	const float HeaderH = 118.f * S;
	const float FooterH = 164.f * S;
	// 項目が画面に収まらないときは、選んでいる行が見えるようにスクロールする
	const int32 MaxRows = FMath::Max(6, FMath::FloorToInt((Canvas->ClipY - PY - HeaderH - FooterH - 20.f * S) / RowH));
	if (OptSel < OptScroll) { OptScroll = OptSel; }
	if (OptSel >= OptScroll + MaxRows) { OptScroll = OptSel - MaxRows + 1; }
	OptScroll = FMath::Clamp(OptScroll, 0, FMath::Max(0, Rows.Num() - MaxRows));
	const int32 VisCount = FMath::Min(Rows.Num() - OptScroll, MaxRows);
	const float PH = HeaderH + RowH * static_cast<float>(VisCount) + FooterH;
	Box(PX, PY, PW, PH, FLinearColor(0.02f, 0.02f, 0.03f, OptTab == JIPOptions::TabHud ? 1.f : 0.82f));
	Frame(PX, PY, PW, PH, HudGold, 1.f);
	Label(bJa ? TEXT("設定") : TEXT("OPTIONS"), PX + 22.f * S, PY + 12.f * S, HudGold, Big, 1.2f);
	Label(FString::Printf(TEXT("%.0f FPS"), SmoothFps), PX + PW - 20.f * S, PY + 18.f * S, HudDim, Mid, 1.f, 2);

	// タブ
	OptTabHits.Reset();
	OptRowHits.Reset();
	const float TabGap = 6.f * S;
	const float TabW = (PW - 44.f * S - TabGap * static_cast<float>(JIPOptions::NumTabs - 1)) / static_cast<float>(JIPOptions::NumTabs);
	const float TabH = 34.f * S;
	for (int32 K = 0; K < JIPOptions::NumTabs; ++K)
	{
		const int32 T = JIPOptions::TabOrder[K];
		const float TX = PX + 22.f * S + (TabW + TabGap) * static_cast<float>(K);
		const float TY = PY + 62.f * S;
		const bool bSelTab = (T == OptTab);
		const bool bHover = bHaveMouse && MX >= TX && MX <= TX + TabW && MY >= TY && MY <= TY + TabH;
		Box(TX, TY, TabW, TabH, bSelTab ? FLinearColor(1.f, 0.82f, 0.35f, 0.28f) : FLinearColor(1.f, 1.f, 1.f, bHover ? 0.12f : 0.05f));
		Frame(TX, TY, TabW, TabH, bSelTab ? HudGold : FLinearColor(1.f, 1.f, 1.f, 0.25f), 1.f);
		Label(JIPOptions::TabName(T, bJa), TX + TabW * 0.5f, TY + 6.f * S, bSelTab ? HudGold : FLinearColor::White, Mid, 0.9f, 1, TabW - 6.f * S, TabH - 10.f * S);
		OptTabHits.Add({ T, TX, TY, TabW, TabH });
	}

	// 項目
	const float ValueX = PX + 400.f * S;
	const float ValueW = PW - 400.f * S - 20.f * S;
	const float TrackW = 390.f * S;
	float RY = PY + HeaderH;
	if (OptScroll > 0) { Label(TEXT("^"), PX + PW - 30.f * S, PY + HeaderH - 24.f * S, HudDim, Mid, 1.f, 1); }
	if (OptScroll + VisCount < Rows.Num()) { Label(TEXT("v"), PX + PW - 30.f * S, PY + HeaderH + RowH * static_cast<float>(VisCount) - 4.f * S, HudDim, Mid, 1.f, 1); }
	for (int32 R = OptScroll; R < OptScroll + VisCount; ++R)
	{
		const int32 ItemIdx = Rows[R];
		const JIPOptions::FItem& It = Items[ItemIdx];
		if (bMouseMoved && bHaveMouse && MX >= PX && MX <= PX + PW && MY >= RY && MY <= RY + RowH) { OptSel = R; }
		const bool bSel = (R == OptSel);
		if (bSel) { Box(PX + 10.f * S, RY, PW - 20.f * S, RowH - 4.f * S, FLinearColor(1.f, 0.82f, 0.35f, 0.16f)); }
		const FLinearColor C = bSel ? HudGold : FLinearColor::White;
		Label(bJa ? It.NameJa : It.NameEn, PX + 26.f * S, RY + 6.f * S, C, Mid, 1.1f, 0, ValueX - PX - 44.f * S, RowH - 12.f * S);

		FOptHit Hit;
		Hit.Item = ItemIdx; Hit.RowInTab = R;
		Hit.X = PX + 10.f * S; Hit.Y = RY; Hit.W = PW - 20.f * S; Hit.H = RowH - 4.f * S;
		Hit.ValueX = ValueX; Hit.ValueW = ValueW; Hit.TrackX = ValueX; Hit.TrackW = TrackW;
		const FString Val = JIPOptions::ValueText(It, O, bJa);
		if (It.Kind == JIPOptions::EKind::Slider)
		{
			const float T01 = JIPOptions::GetNormalized(It, O);
			const float TY = RY + RowH * 0.5f - 2.f * S;
			Box(ValueX, TY - 2.f * S, TrackW, 4.f * S, FLinearColor(1.f, 1.f, 1.f, 0.22f));
			Box(ValueX, TY - 2.f * S, TrackW * T01, 4.f * S, bSel ? HudGold : FLinearColor(0.85f, 0.85f, 0.9f, 0.9f));
			Box(ValueX + TrackW * T01 - 5.f * S, TY - 10.f * S, 10.f * S, 20.f * S, bSel ? HudGold : FLinearColor::White);
			Label(Val, PX + PW - 22.f * S, RY + 6.f * S, C, Mid, 1.05f, 2, 170.f * S, RowH - 12.f * S);
		}
		else if (It.Kind == JIPOptions::EKind::Key)
		{
			const bool bCap = (OptCaptureItem == ItemIdx);
			const float BW2 = 220.f * S;
			const float BX2 = ValueX + ValueW * 0.5f - BW2 * 0.5f;
			Box(BX2, RY, BW2, RowH - 4.f * S, bCap ? FLinearColor(1.f, 0.82f, 0.35f, 0.3f) : FLinearColor(1.f, 1.f, 1.f, bSel ? 0.14f : 0.07f));
			Frame(BX2, RY, BW2, RowH - 4.f * S, bCap ? HudGold : FLinearColor(1.f, 1.f, 1.f, 0.3f), 1.f);
			const FString Candidate = bCap && UsesGamepad() ? FString::Printf(TEXT("< %s >"), *JIPInput::KeyText(OptCandidate)) : FString(JIP_TR("Press a key...", "キーを押してください"));
			Label(bCap ? Candidate : Val, BX2 + BW2 * 0.5f, RY + 6.f * S, bCap ? HudGold : C, Mid, 1.0f, 1, BW2 - 10.f * S, RowH - 12.f * S);
		}
		else
		{
			Label(FString::Printf(TEXT("<  %s  >"), *JIPLoc::Localize(Val)), ValueX + ValueW * 0.5f, RY + 6.f * S, C, Mid, 1.05f, 1, ValueW - 16.f * S, RowH - 12.f * S);
		}
		OptRowHits.Add(Hit);
		RY += RowH;
	}

	// 説明・操作の案内
	if (Rows.IsValidIndex(OptSel))
	{
		const JIPOptions::FItem& It = Items[Rows[OptSel]];
		const TCHAR* Hint = bJa ? It.HintJa : It.HintEn;
		if (UsesGamepad() && It.Kind == JIPOptions::EKind::Key)
		{
			Hint = JIP_TR("Keyboard bindings only. [A] edit, Left/Right choose a key, [A] swap, [B] cancel.", "キーボード用。 [A] 編集、左右でキーを選び [A] で入れ替え、[B] でやめる。");
		}
		if (Hint && Hint[0])
		{
			const float HintWidth = PW - 80.f * S;
			const TArray<FString> Lines = WrapLines(JIPLoc::Localize(Hint), Mid, 1.f, HintWidth);
			const float Step = FMath::Min(26.f, 62.f / FMath::Max(1, Lines.Num())) * S;
			for (int32 I = 0; I < Lines.Num(); ++I)
			{
				Label(Lines[I], PX + 26.f * S, RY + 6.f * S + I * Step, FLinearColor(0.85f, 0.9f, 1.f), Mid, 1.f, 0, HintWidth, Step - S, false);
			}
		}
	}
	if (IsCapturingKey()) { return; }
	Label(UsesGamepad() ? JIP_TR("Up/Down select   Left/Right change   LB/RB tabs   Y reset tab   B close", "上下 選ぶ   左右 変える   LB/RB タブ   Y タブを初期化   B 閉じる")
		: bJa ? TEXT("[上下] 選ぶ   [左右] 変える   [Q / E] タブ   [R] このタブを初期値へ   [Esc] 閉じる")
		: TEXT("[Up/Down] select   [Left/Right] change   [Q / E] tab   [R] reset tab   [Esc] close"),
		PX + 26.f * S, RY + 72.f * S, HudDim, Small, 1.2f, 0, PW - 52.f * S, 22.f * S);
	Label(bJa ? TEXT("変更はすぐ反映され、閉じたときに保存されます。開いている間はラン時間が止まります。")
		: TEXT("Changes apply immediately and are saved when you close. The run timer is paused while this is open."),
		PX + 26.f * S, RY + 96.f * S, HudDim, Small, 1.15f, 0, PW - 52.f * S, 22.f * S);

	// ボタン (マウス用)
	const float BW = 170.f * S;
	const float BH = 30.f * S;
	const float BY = RY + 122.f * S;
	auto Button = [&](FOptRect& Out, float BX, const FString& Text)
	{
		const bool bHover = bHaveMouse && MX >= BX && MX <= BX + BW && MY >= BY && MY <= BY + BH;
		Box(BX, BY, BW, BH, FLinearColor(1.f, 1.f, 1.f, bHover ? 0.18f : 0.08f));
		Frame(BX, BY, BW, BH, FLinearColor(1.f, 1.f, 1.f, 0.35f), 1.f);
		Label(Text, BX + BW * 0.5f, BY + 4.f * S, FLinearColor::White, Mid, 1.0f, 1, BW - 10.f * S, BH - 8.f * S);
		Out = { 0, BX, BY, BW, BH };
	};
	Button(OptResetHit, PX + 26.f * S, bJa ? TEXT("初期値に戻す") : TEXT("Reset tab"));
	Button(OptCloseHit, PX + 26.f * S + BW + 12.f * S, bJa ? TEXT("閉じる") : TEXT("Close"));
}

bool AJIPHUD::OptionsSelectedIsSlider() const
{
	const TArray<int32> Rows = OptionsItemsInTab(OptTab);
	return Rows.IsValidIndex(OptSel) && JIPOptions::Items()[Rows[OptSel]].Kind == JIPOptions::EKind::Slider;
}
