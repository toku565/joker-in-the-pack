#include "Game/JIPGameMode.h"

#include "Cards/JIPCardField.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Game/JIPAudio.h"
#include "Game/JIPAchievements.h"
#include "Game/JIPAutoSave.h"
#include "Game/JIPRanking.h"
#include "Game/JIPSteam.h"
#include "Game/JIPCharacter.h"
#include "Game/JIPDiscardTray.h"
#include "Game/JIPInvitation.h"
#include "Game/JIPLocalize.h"
#include "Game/JIPEnvironment.h"
#include "Game/JIPFormat.h"
#include "Game/JIPHUD.h"
#include "Game/JIPMachine.h"
#include "Game/JIPPlayerController.h"
#include "Game/JIPPlayBot.h"
#include "Game/JIPSaveGame.h"
#include "Game/JIPOptions.h"
#include "GameFramework/GameUserSettings.h"
#include "GameFramework/PlayerStart.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "JokerInThePack.h"
#include "Engine/GameViewportClient.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/DateTime.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/MessageDialog.h"
#include "Templates/UnrealTemplate.h"
#include "RenderCore.h"
#include "RHI.h"
#include "HAL/IConsoleManager.h"
#include "UnrealClient.h"
#include "Slate/SceneViewport.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/OutputDeviceRedirector.h"
#include "HAL/PlatformOutputDevices.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

namespace
{
	const int32 BenchSteps[] = { 10000, 20000, 50000, 100000, 200000, 300000, 500000 };
	constexpr int32 NumBenchSteps = UE_ARRAY_COUNT(BenchSteps);

#if JIP_DEBUG_TOOLS
	FString GetOption(const FString& Options, const TCHAR* Key)
	{
		FString Value = UGameplayStatics::ParseOption(Options, Key);
		if (Value.IsEmpty())
		{
			FParse::Value(FCommandLine::Get(), *(FString(Key) + TEXT("=")), Value);
		}
		return Value;
	}
#endif

	const TCHAR* ProfileFailure(bool bBlocked)
	{
		if (bBlocked)
		{
			if (JIPLoc::IsChinese()) { return TEXT("无法读取个人资料。为保护原文件，本次不会保存设置和累计记录。请重启游戏。"); }
			return jip::IsJapanese() ? TEXT("プロフィールを読めません。元のファイルを保護するため設定と通算記録は保存しません。再起動してください。")
				: TEXT("Can't read your profile. Settings and lifetime records won't be saved. Please restart the game.");
		}
		if (JIPLoc::IsChinese()) { return TEXT("无法保存设置和累计记录。请检查磁盘空间和写入权限。"); }
		return jip::IsJapanese() ? TEXT("設定と通算記録を保存できません。空き容量と書き込み権限を確認してください。")
			: TEXT("Can't save settings and lifetime records. Check free space and write permissions.");
	}
}

using JIPFormat::Money;
using JIPFormat::Clock;

AJIPGameMode::AJIPGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bTickEvenWhenPaused = true;
	DefaultPawnClass = AJIPCharacter::StaticClass();
	PlayerControllerClass = AJIPPlayerController::StaticClass();
	HUDClass = AJIPHUD::StaticClass();
}

// ============================================================================
// 起動
// ============================================================================
void AJIPGameMode::ParseOptions(const FString& Options)
{
	RequestedSetup = jip::RunSetup();
#if JIP_DEBUG_TOOLS

	const FString StageStr = GetOption(Options, TEXT("Stage"));
	if (StageStr.Equals(TEXT("Apartment"), ESearchCase::IgnoreCase)) { RequestedSetup.Stage = jip::EStage::Apartment; }
	else if (StageStr.Equals(TEXT("Factory"), ESearchCase::IgnoreCase)) { RequestedSetup.Stage = jip::EStage::Factory; }
	else if (StageStr.Equals(TEXT("Kowloon"), ESearchCase::IgnoreCase)) { RequestedSetup.Stage = jip::EStage::Kowloon; }
	else { RequestedSetup.Stage = jip::EStage::Casino; } // 発売時はカジノだけ

	const FString DiffStr = GetOption(Options, TEXT("Difficulty"));
	if (DiffStr.Equals(TEXT("Easy"), ESearchCase::IgnoreCase)) { RequestedSetup.Difficulty = jip::EDifficulty::Easy; }
	else if (DiffStr.Equals(TEXT("Hard"), ESearchCase::IgnoreCase)) { RequestedSetup.Difficulty = jip::EDifficulty::Hard; }
	else if (DiffStr.Equals(TEXT("Insane"), ESearchCase::IgnoreCase)) { RequestedSetup.Difficulty = jip::EDifficulty::Insane; }
	else { RequestedSetup.Difficulty = jip::EDifficulty::Normal; }

	// カード枚数とシードは、みんな同じ山で競うために固定 (開発用の -JIPDev を付けたときだけ変えられる)
	if (FParse::Param(FCommandLine::Get(), TEXT("JIPDev")))
	{
		const FString CardsStr = GetOption(Options, TEXT("Cards"));
		if (!CardsStr.IsEmpty())
		{
			RequestedSetup.TotalCards = FCString::Atoi64(*CardsStr);
			bDevCardsFromCommandLine = true;
		}
		const FString SeedStr = GetOption(Options, TEXT("Seed"));
		if (!SeedStr.IsEmpty())
		{
			RequestedSetup.Seed = FCString::Strtoui64(*SeedStr, nullptr, 10);
		}
	}
	const FString SurfaceStr = GetOption(Options, TEXT("Surface"));
	if (!SurfaceStr.IsEmpty())
	{
		InitialSurfaceCards = FMath::Clamp(FCString::Atoi(*SurfaceStr), 0, 1000000);
	}
	if (RequestedSetup.Stage != jip::EStage::Casino || RequestedSetup.Difficulty != jip::EDifficulty::Normal ||
		bDevCardsFromCommandLine || InitialSurfaceCards > 0)
	{
		RequestedSetup.Ranked = false;
	}
#endif
}

void AJIPGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);
	ParseOptions(Options);
	bAutoTest = JIPLaunch::IsAutoTest();
	FParse::Value(JIPLaunch::DebugArgs(), TEXT("JIPOutDir="), AutoTestOutDir);
	// Shipping でもこの組み合わせで従来の自動テストや通常のプロフィール読込に進ませない。
	bBotRequested = bAutoTest && FParse::Param(JIPLaunch::DebugArgs(), TEXT("JIPBot"));
#if !UE_BUILD_SHIPPING
	if (bBotRequested)
	{
		PlayBot = MakeShared<FJIPPlayBot>();
		if (!PlayBot->Initialize(RequestedSetup, AutoTestOutDir)) { return; }
	}
#endif
	Setup = RequestedSetup;
	PileCfg = jip::MakePileConfig(Setup);

	// 山の手前 (-X 側) から山の中心を向いて始める
	StartLocation = FVector(PileCfg.OriginX - 150.f, 0.f, 100.f);
	StartRotation = FRotator(4.f, 0.f, 0.f);
	SaveData = bBotRequested ? Cast<UJIPSaveGame>(UGameplayStatics::CreateSaveGameObject(UJIPSaveGame::StaticClass())) : UJIPSaveGame::LoadOrCreate();
	if (SaveData && SaveData->Options.GraphicsRev < 2)
	{
		// 描画の既定値を最軽量にした版へ。古いセーブの描画の項目は最軽量に直す (画面・色合いは触らない)
		JIPOptions::ApplyPreset(SaveData->Options, 0);
		SaveData->Options.AntiAliasing = FJIPOptions().AntiAliasing;
		SaveData->Options.GraphicsRev = 2;
	}

	if (SaveData) { SaveData->Options.bHideHud = false; }   // HUD を隠す設定は、起動するとまた出る
	if (bAutoTest)
	{
		UE_LOG(LogJIP, Log, TEXT("AutoTest enabled. OutDir=%s"), *AutoTestOutDir);
	}
}

AActor* AJIPGameMode::ChoosePlayerStart_Implementation(AController* Player)
{
	if (!StartSpot)
	{
		FActorSpawnParameters P;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		StartSpot = GetWorld()->SpawnActor<APlayerStart>(StartLocation, FRotator(0.f, StartRotation.Yaw, 0.f), P);
	}
	return StartSpot;
}

void AJIPGameMode::StartPlay()
{
#if !UE_BUILD_SHIPPING
	if (PlayBot && !SaveData) { PlayBot->Fail(TEXT("no_test_profile")); return; }
#endif
	// 表示言語: システムの言語が日本語なら日本語、それ以外は英語 (-JIPLang=ja / -JIPLang=en で上書き)
	{
		FString Lang = FPlatformMisc::GetDefaultLanguage();
		FString Override;
		if (FParse::Value(JIPLaunch::DebugArgs(), TEXT("JIPLang="), Override)) { Lang = Override; }
		int32 LangIndex = Lang.StartsWith(TEXT("ja")) ? 0 : (Lang.StartsWith(TEXT("zh")) ? 2 : 1);
		if (SaveData && SaveData->Options.Language >= 0 && !(bAutoTest && !Override.IsEmpty())) { LangIndex = SaveData->Options.Language; }   // 選んだ言語が先 (自動テストで -JIPLang を付けたときは、そちらが先)
		ApplyLanguageIndex(LangIndex);
		UE_LOG(LogJIP, Log, TEXT("Language: %s -> %d"), *Lang, LangIndex);
	}
	if (!bBotRequested) { JIPSteam::Init(!bAutoTest || FParse::Param(JIPLaunch::DebugArgs(), TEXT("JIPSteamTest"))); }   // Steam が使えれば、実績とランキングをつなぐ
	UWorld* World = GetWorld();
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	Environment = World->SpawnActor<AJIPEnvironment>(FVector::ZeroVector, FRotator::ZeroRotator, P);
	Field = World->SpawnActor<AJIPCardField>(FVector::ZeroVector, FRotator::ZeroRotator, P);
	Tray = World->SpawnActor<AJIPDiscardTray>(FVector(PileCfg.OriginX - 260.f, -260.f, 0.f), FRotator(0.f, 90.f, 0.f), P);
	{
		const FBox IB = Field->GetFieldBounds();
		const FVector C = IB.GetCenter();
		World->SpawnActor<AJIPInvitation>(FVector(C.X, C.Y, 0.f), FRotator::ZeroRotator, P);   // 山の中央の床に、次のステージへの招待状
	}
	BuildGhost = World->SpawnActor<AJIPBuildGhost>(FVector(0.f, 0.f, -1000.f), FRotator::ZeroRotator, P);
	RangeRing = World->SpawnActor<AJIPBuildGhost>(FVector(0.f, 0.f, -1000.f), FRotator::ZeroRotator, P);

	BeginRun();

	ApplyOptions(true);   // 部屋は BeginRun の中で組み立て済み

	if (!bAutoTest)
	{
		ContinueSummary = JIPAutoSave::ReadSummary(RequestedSetup);
		ExitViewport = World->GetGameViewport();
		if (ExitViewport.IsValid())
		{
			// ×・Alt+F4 は閉じる前に確認する。閉じ始めたあとの通知では保存だけ行う
			if (!World->IsPlayInEditor() && !ExitViewport->OnWindowCloseRequested().IsBound())
			{
				ExitViewport->OnWindowCloseRequested().BindUObject(this, &AJIPGameMode::SaveBeforeExit, true);
			}
			CloseRequestHandle = ExitViewport->OnCloseRequested().AddWeakLambda(this, [this](FViewport*) { SaveBeforeExit(false); });
		}
	}

	// 自動テスト・ベンチマークのときは、タイトルを飛ばして、すぐ始める (-JIPSkipTitle でも飛ばせる)
	const bool bMenuShots = FParse::Param(JIPLaunch::DebugArgs(), TEXT("JIPMenuShots")) || JIPLaunch::IsSaveTest() || FParse::Param(JIPLaunch::DebugArgs(), TEXT("JIPCollectTest")) || FParse::Param(JIPLaunch::DebugArgs(), TEXT("JIPOptShots"));
	if (!bBotRequested && ((bAutoTest && !bMenuShots) || FParse::Param(JIPLaunch::DebugArgs(), TEXT("JIPSkipTitle"))))
	{
		RunCounter = 1;
		// 自動テストで -JIPLoadSave を付けたときは、遊んでいるセーブを読んで始める (読むだけ。自動テストでは保存しない)
		if (bAutoTest && FParse::Param(JIPLaunch::DebugArgs(), TEXT("JIPLoadSave")) && JIPAutoSave::ReadSummary(RequestedSetup, true).bValid)
		{
			Phase = EJIPPhase::Loading;
			LoadingTime = 0.f;
			LoadingFrames = 0;
			bLoadPending = true;
			bRunDirty = true;
		}
	}
	else
	{
		Phase = EJIPPhase::Title;
		Toasts.Reset();
	}

	Super::StartPlay();
	if (Phase == EJIPPhase::Title && ContinueSummary.Issue != JIPAutoSave::EReadIssue::None) { ShowLoadFailure(); }
}

void AJIPGameMode::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	JIPAudio::StopGameMusic();
	if (ExitViewport.IsValid())
	{
		if (ExitViewport->OnWindowCloseRequested().IsBoundToObject(this)) { ExitViewport->OnWindowCloseRequested().Unbind(); }
		ExitViewport->OnCloseRequested().Remove(CloseRequestHandle);
	}
	JIPAutoSave::Flush();
	JIPSteam::Shutdown();
	Super::EndPlay(EndPlayReason);
}

void AJIPGameMode::ShowLoadFailure()
{
#if !UE_BUILD_SHIPPING
	if (PlayBot) { PlayBot->Fail(TEXT("load_failed")); return; }
#endif
	UE_LOG(LogJIP, Warning, TEXT("AutoSave: could not read a save (issue=%d)."), static_cast<int32>(ContinueSummary.Issue));
	if (bAutoTest)
	{
		AutoTestReport += TEXT("SAVE RESULT: load failed\n");
		AutoTestFinish();
		return;
	}
	const bool bJa = jip::IsJapanese();
	const bool bZh = JIPLoc::IsChinese();
	const TCHAR* Notice = bZh ? TEXT("暂时无法读取存档。") : bJa ? TEXT("今はセーブを読み込めません。") : TEXT("Can't read the save right now.");
	switch (ContinueSummary.Issue)
	{
	case JIPAutoSave::EReadIssue::Corrupt:
		Notice = bZh ? TEXT("存档已损坏，无法读取。") : bJa ? TEXT("セーブファイルが壊れていたため、読み込めませんでした。") : TEXT("The save file was damaged and could not be loaded.");
		break;
	case JIPAutoSave::EReadIssue::Unsupported:
		Notice = bZh ? TEXT("此版本无法读取该存档。") : bJa ? TEXT("このバージョンでは読めないセーブです。上書きせずに残します。") : TEXT("This version can't read the save. It won't be overwritten.");
		break;
	case JIPAutoSave::EReadIssue::SetupMismatch:
		Notice = bZh ? TEXT("牌堆设置不同，无法读取存档。") : bJa ? TEXT("山の設定が違うため、セーブを読み込めません。") : TEXT("The save uses different pile settings and can't be loaded.");
		break;
	default: break;
	}
	SaveNotices[RunStatusNotice] = { Notice, FLinearColor(1.f, 0.6f, 0.4f), 12.f };
	if (ContinueSummary.Issue == JIPAutoSave::EReadIssue::Unavailable && !ContinueSummary.bValid)
	{
		SaveNotices[LoadHintNotice] = { bZh ? TEXT("存档信息未更新。请选择“继续”重试。") : bJa ? TEXT("セーブの表示は更新されていません。「つづきから」で再試行できます。")
			: TEXT("Save details haven't been updated. Select Continue to retry."), FLinearColor(1.f, 0.8f, 0.5f), 12.f };
	}
	else if (!ContinueSummary.bValid)
	{
		SaveNotices[LoadHintNotice] = { bZh ? TEXT("选择新游戏可保留原文件。") : bJa ? TEXT("元のファイルを残してニューゲームを始められます。")
			: TEXT("Choose New Game to keep the old file and start again."), FLinearColor(1.f, 0.8f, 0.5f), 12.f };
	}
}

// 部屋は山の大きさから決める (山 + 外周 4m、天井は山の頂上のすぐ上)。
// 山の大きさ (200万 / 2000万 / 2億枚) を選び直したときは、部屋・納品ボックス・スタート位置を作り直す
void AJIPGameMode::BuildRoom(bool bForce)
{
	if (!Field || !Environment) { return; }
	const FBox FB = Field->GetFieldBounds();
	const float Ceiling = FMath::Max(650.f, Field->GetPile().MaxTopZ() + 130.f);
	if (!bForce && bRoomBuilt && BuiltCells == PileCfg.CellsX && FMath::IsNearlyEqual(BuiltCeiling, Ceiling, 1.f) && FMath::IsNearlyEqual(BuiltWidth, static_cast<float>(FB.GetSize().X), 1.f)) { return; }
	if (bRoomBuilt)
	{
		Environment->Destroy();
		FActorSpawnParameters P;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Environment = GetWorld()->SpawnActor<AJIPEnvironment>(FVector::ZeroVector, FRotator::ZeroRotator, P);
	}
	Environment->BuildCasino(FBox(FVector(FB.Min.X, FB.Min.Y, 0.f), FVector(FB.Max.X, FB.Max.Y, Ceiling)));
	Environment->SetJokerDisplay(FoundJokers, Field);
	if (bRoomBuilt)
	{
		StartLocation = FVector(PileCfg.OriginX - 150.f, 0.f, 100.f);
		if (Tray) { Tray->SetActorLocation(FVector(PileCfg.OriginX - 260.f, -260.f, 0.f)); }   // 納品ボックスは山を基準に置く (部屋が広がっても動かない)
		if (StartSpot) { StartSpot->SetActorLocation(StartLocation); }
		ApplyOptions(false);
	}
	bRoomBuilt = true;
	BuiltCells = PileCfg.CellsX;
	BuiltCeiling = Ceiling;
	BuiltWidth = static_cast<float>(FB.GetSize().X);
}

float AJIPGameMode::DesiredRoomMargin() const
{
	// 標準 (2000万枚) より大きな山は、そのぶん余白も広げる (2億枚で +約400cm)
	const float Ratio = static_cast<float>(PileCfg.TotalCards) / 20000000.f;
	const float Big = Ratio > 1.f ? 350.f * (FMath::Pow(Ratio, 1.f / 3.f) - 1.f) : 0.f;
	return 400.f + Big + Skills.RoomExpandCm();
}

// タイトルの「ニューゲーム」で選んだ山の枚数 (標準の枚数でなければランキング対象外)
void AJIPGameMode::SetNewGameCards(int64 Cards)
{
	if (bDevCardsFromCommandLine) { return; }   // 開発用: -JIPDev -Cards=N が先 (1000 枚などの小さい山で試せる)
	RequestedSetup.TotalCards = Cards;
}

void AJIPGameMode::BeginRun(const FJIPRunSave* Load)
{
	JIPAudio::StopGameMusic();
	JIPSteam::BeginRun(Load);
	bPileEmptyAcknowledged = Load && Load->bPileEmptyAcknowledged;
	Setup = RequestedSetup;
	if (Load)
	{
		Setup.TotalCards = Load->TotalCards;
		if (Load->bUnranked) { Setup.Ranked = false; }
	}
	PileCfg = jip::MakePileConfig(Setup);

	Skills.Reset();
	if (Load) { for (int32 I = 0; I < Load->SkillLevels.Num(); ++I) { Skills.SetLevel(I, Load->SkillLevels[I]); } }
	// コンベアは回収機といっしょに使えるようになる (前の版のセーブでも合わせる)
	if (Skills.Has(jip::ESkill::Collector) && !Skills.Has(jip::ESkill::Conveyor)) { Skills.SetLevel(static_cast<int32>(jip::ESkill::Conveyor), 1); }
	bGuideJokerChecked = false;
	bGuideRetry = false;
	GuideJokerPos = FVector::ZeroVector;
	GuideJokerTimer = 0.f;
	HandRevealTime = 0.f;
	NewToolSlot = -1;
	ClearMachines();
	PendingMachine.clear();
	PendingManual.clear();
	DeliveryTimer = 0.f;
	LastMachineDeliveryTime = -100.0;
	Stack = jip::CardStack(Skills.StackSize());
	FoundJokers.Reset();
	if (Load)
	{
		HeldPacks.ReplaceTail(Held, 0, { Load->Held.GetData(), static_cast<size_t>(Load->Held.Num()) }, &Load->HeldPacks);
		Stack.SetCards(std::vector<jip::Card>(Load->Stack.GetData(), Load->Stack.GetData() + Load->Stack.Num()));
		FoundJokers = Load->Jokers;
		for (const jip::Card& C : Load->PendingMachine) { PendingMachine.push_back(C); }
		for (const jip::Card& C : Load->PendingManual) { PendingManual.push_back(C); }
		DeliveryTimer = Load->DeliveryTimer;
	}
	else { HeldPacks.ReplaceTail(Held, 0); }
	if (Environment && Field) { Environment->SetJokerDisplay(FoundJokers, Field); }
	{
		std::vector<int> Ids;
		for (int32 Id : FoundJokers) { Ids.push_back(Id); }
		Buffs = jip::ComputeBuffs(Ids);
	}
	ChipsCents = Load ? Load->ChipsCents : TestStartChipsCents;
	MissionIndex = Load ? Load->MissionIndex : 0;
	MissionProgress = Load ? Load->MissionProgress : 0;
	VacuumCards = Load ? Load->VacuumCards : 0;
	bConveyorDelivered = Load && Load->bConveyorDelivered;
	if (MissionIndex < NumMissions() && GetMissionDef(MissionIndex).Kind == EMissionKind::UseVacuum)
	{
		VacuumCards = FMath::Max(VacuumCards, MissionProgress);   // 版4・5は進行中の枚数だけ残っている
		MissionProgress = VacuumCards;
	}
	Stats = FJIPRunStats();
	CardEvents.Reset();
	Earnings.Reset();
	AutoCentsLastMinute = 0;
	BlowerMs = 0;
	if (Load)
	{
		Earnings = Load->Earnings;
		CardEvents = Load->CardEvents;
		for (const FJIPEarning& E : Earnings) { if (E.bMachine) { AutoCentsLastMinute += E.Cents; } }
		Stats.PeakChips = Load->PeakChips; Stats.TotalIncome = Load->TotalIncome; Stats.CardsSold = Load->CardsSold;
		Stats.BestCpm = Load->BestCpm; Stats.Builds = Load->Builds; Stats.BeltMax = Load->BeltMax; Stats.BestCardsPm = Load->BestCardsPm;
	}
	Stats.PeakChips = FMath::Max(Stats.PeakChips, ChipsCents);
	MissionFlash = 0.f;
	Elapsed = Load ? Load->Elapsed : 0.0;
	SpeedRecord = Load ? Load->SpeedRecord : -1.0;
	AutoSaveFlash = 0.f;
	Toasts.Reset();
	SeerTime = 0.f;
	bBenchmarkUsed = false;
	bShowCodex = false;
	bShowTree = false;
	bTestBeacon = false;
	bShowInspect = false;
	Phase = EJIPPhase::Playing;
	LuckRandom.Initialize(static_cast<int32>(Setup.Seed & 0x7FFFFFFF));

	if (bAutoTest && !bBotRequested && !Load && !FParse::Param(JIPLaunch::DebugArgs(), TEXT("JIPTreeIntroTest")))
	{
		// 自動テスト: カードブロワー Lv2・右手4枚・コウモリを買った状態から始める (ツリー画面の確認用に一部だけ)
		ChipsCents = 100000;
		int32 BlowerLv = 2;
		FParse::Value(JIPLaunch::DebugArgs(), TEXT("BlowerLv="), BlowerLv);
		ChipsCents = 100000000;
		for (int32 L = 0; L < BlowerLv; ++L) { TryBuySkill(jip::ESkill::LeafBlower); }
		ChipsCents = 100000;
		TryBuySkill(jip::ESkill::Stack4);
		TryBuySkill(jip::ESkill::BatPlush);
		ChipsCents = 100000000;
		TryBuySkill(jip::ESkill::Vacuum);
		ChipsCents = 0;
		if (FParse::Param(JIPLaunch::DebugArgs(), TEXT("JIPRoomTest")))
		{
			// テスト用: 部屋拡張を Lv2 まで買った状態で始める (山の大きさの決め方を通すので、TryBuySkill ではなく直接買う)
			const int64 Rich = 1000000000000LL;
			Skills.Buy(jip::ESkill::Conveyor, Rich); Skills.Buy(jip::ESkill::ConveyorSpeed, Rich);
			Skills.Buy(jip::ESkill::RoomExpand, Rich); Skills.Buy(jip::ESkill::RoomExpand, Rich);
		}
	}

	if (Field)
	{
		Field->bAutoAbsorb = true;
		// 調整用: -ShellDepth=層の数 -ShellFloor=いちばん深い層 (cm, 負) -ShellRadius=層を厚くする範囲 (cm)
		{
			int32 IV = 0; float FV = 0.f;
			if (FParse::Value(JIPLaunch::DebugArgs(), TEXT("ShellDepth="), IV)) { Field->ShellDepthNear = FMath::Clamp(IV, 1, 255); }
			if (FParse::Value(JIPLaunch::DebugArgs(), TEXT("ShellFloor="), FV)) { Field->ShellFloorLayer = FV; }
			if (FParse::Value(JIPLaunch::DebugArgs(), TEXT("ShellRadius="), FV)) { Field->ShellDepthRadius = FV; }
		}
		{
			float FV2 = 0.f; int32 IV2 = 0;
			if (FParse::Value(JIPLaunch::DebugArgs(), TEXT("AwakeSecs="), FV2)) { Field->MaxAwakeSeconds = FV2; } // 調整用: 吹き飛ばされたカードが動ける時間 (秒)
			if (FParse::Value(JIPLaunch::DebugArgs(), TEXT("AwakeCap="), IV2)) { Field->AwakeCrowdCap = IV2; }
		}
		Field->SetRoomMargin(DesiredRoomMargin());
		{
			// 最初から、見える範囲のカードだけを敷く (山全体に敷いてから遠くを片づけると、巨大な山では数分かかる)
			const FJIPOptions& O0 = GetOptions();
			Field->SetCoverRange(O0.CardRangeFront, O0.CardRangeBack);
			Field->SetCardBudget(static_cast<int32>(O0.MaxCards));
			if (Load) { Field->PrepareInitialView(Load->PlayerLocation, Load->Yaw); }
			else { Field->PrepareInitialView(StartLocation, StartRotation.Yaw); }
		}
		Field->InitField(PileCfg, InitialSurfaceCards, Load ? &Load->Field : nullptr);
		{
			int64 SpikeN = 0;
			if (FParse::Value(JIPLaunch::DebugArgs(), TEXT("Spike="), SpikeN) && SpikeN > 0) { Setup.Ranked = false; Field->BuildSpike(SpikeN); }
		}
	}

	BuildRoom();
	if (Load)
	{
		RestoreMachines(*Load);
		if (Field && FoundJokers.IsEmpty() && MissionIndex < NumMissions() && GetMissionDef(MissionIndex).Kind == EMissionKind::FindJoker)
		{
			bGuideJokerChecked = Field->FindLiveJoker(GuideJokerPos);
		}
	}
	else { RefreshObstacles(); ShowRunStartToasts(); }
	const jip::StageDef& S = jip::GetStage(Setup.Stage);
	const jip::DifficultyDef& D = jip::GetDifficulty(Setup.Difficulty);
	UE_LOG(LogJIP, Log, TEXT("Run start: %s/%s cards=%lld seed=%llu ranked=%d"), UTF8_TO_TCHAR(S.Name), UTF8_TO_TCHAR(D.Name),
		static_cast<long long>(Setup.TotalCards), static_cast<unsigned long long>(Setup.Seed), Setup.Ranked ? 1 : 0);
}

void AJIPGameMode::ShowRunStartToasts()
{
	const jip::StageDef& S = jip::GetStage(Setup.Stage);
	const jip::DifficultyDef& D = jip::GetDifficulty(Setup.Difficulty);
	AddToast(FString::Printf(TEXT("%s / %s  -  Find all %d Jokers in %s cards"),
		UTF8_TO_TCHAR(S.Name), UTF8_TO_TCHAR(D.Name), GetJokersTotal(),
		*FText::AsNumber(Setup.TotalCards).ToString()), FLinearColor(1.f, 0.85f, 0.4f), 6.f, true);
	if (!Setup.Ranked)
	{
		AddToast(TEXT("This run is now unranked."), FLinearColor(1.f, 0.5f, 0.4f), 6.f);
	}
}

void AJIPGameMode::PlacePlayerAtStart()
{
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		if (APawn* Pawn = PC->GetPawn())
		{
			Pawn->SetActorLocation(StartLocation, false, nullptr, ETeleportType::TeleportPhysics);
		}
		PC->SetControlRotation(StartRotation);
	}
}

void AJIPGameMode::ShowDeleteFailure()
{
	if (bAutoTest) { AutoTestReport += TEXT("SAVE RESULT: delete failed\n"); AutoTestFinish(); return; }
	const TCHAR* Notice = JIPLoc::IsChinese() ? TEXT("无法删除旧存档。请检查文件是否受保护或正在使用。")
		: jip::IsJapanese() ? TEXT("前のセーブを削除できません。ファイルが保護中か、ほかのソフトが使用中です。")
		: TEXT("Can't delete the previous save. Check whether the file is protected or in use.");
	if (Phase == EJIPPhase::Results) { FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(Notice)); }
	else { SaveNotices[RunStatusNotice] = { Notice, FLinearColor(1.f, 0.6f, 0.4f), 12.f }; }
}

void AJIPGameMode::StartNewGame(bool bDiscardSave)
{
	if (Phase != EJIPPhase::Title) { return; }
	bool bSkipSave = false;
	if (bAutoTest)
	{
		if (JIPLaunch::IsSaveTest())
		{
			if (bDiscardSave && !JIPAutoSave::Delete()) { ShowDeleteFailure(); return; }
			if (!bDiscardSave)
			{
				ContinueSummary = JIPAutoSave::ReadSummary(RequestedSetup);
				if (ContinueSummary.bValid || ContinueSummary.Issue != JIPAutoSave::EReadIssue::None) { ShowLoadFailure(); return; }
			}
		}
	}
	else if (!JIPAutoSave::TryClearForNewGame(RequestedSetup, bDiscardSave && ContinueSummary.bValid))
	{
		const TCHAR* Preserve = JIPLoc::IsChinese() ? TEXT("有无法安全覆盖的存档。要将原文件另存为其他名称并开始新游戏吗？")
			: jip::IsJapanese() ? TEXT("安全に上書きできないセーブがあります。元のファイルを別名で残して、ニューゲームを始めますか？")
			: TEXT("The save can't be safely overwritten. Keep it under another name and start a new game?");
		if (FMessageDialog::Open(EAppMsgType::YesNo, FText::FromString(Preserve)) != EAppReturnType::Yes) { return; }
		if (!JIPAutoSave::ArchiveForNewGame())
		{
			const TCHAR* Warning = JIPLoc::IsChinese() ? TEXT("无法备份原文件。本次游戏进度将不会保存，退出后无法继续。仍要开始吗？")
				: jip::IsJapanese() ? TEXT("元のファイルを退避できません。今回はランの進行が保存されません。終了すると再開できませんが、始めますか？")
				: TEXT("Couldn't move the old save. This run will not be saved. You won't be able to resume it after you leave. Start anyway?");
			if (FMessageDialog::Open(EAppMsgType::YesNo, FText::FromString(Warning)) != EAppReturnType::Yes) { return; }
			bSkipSave = true;
		}
	}
	bNoRunSave = bSkipSave;
	if (!bNoRunSave) { ContinueSummary = JIPAutoSave::FSummary(); }
	bShowOptions = false;
	LoadingTime = 0.f;
	LoadingFrames = 0;
	bLoadPending = false;
	bLoadedRun = false;
	bRunDirty = true;   // 起動して最初のゲームでも、選んだ山の大きさで必ず作り直す
	++RunCounter;
	Phase = EJIPPhase::Loading;
}

void AJIPGameMode::StartContinue()
{
	if (Phase != EJIPPhase::Title || !HasContinue()) { return; }
	bNoRunSave = false;
	bShowOptions = false;
	LoadingTime = 0.f;
	LoadingFrames = 0;
	bLoadPending = true;
	bLoadedRun = false;
	bRunDirty = true;
	++RunCounter;
	Phase = EJIPPhase::Loading;
}

void AJIPGameMode::ReturnToTitle()
{
	JIPAudio::StopGameMusic();
	if (bShowOptions) { ToggleOptions(); }
	if (Phase == EJIPPhase::Playing || Phase == EJIPPhase::Paused) { DoAutoSave(true); }   // 進み具合を保存する。「つづきから」で再開できる
	JIPAutoSave::Flush();
	if (SaveData) { SaveData->Save(); }
	bShowOptions = false;
	bShowTree = false;
	bShowCodex = false;
	bShowInspect = false;
	bRunDirty = true;
	Phase = EJIPPhase::Title;
	if (bNoRunSave)
	{
		ContinueSummary = JIPAutoSave::ReadSummary(RequestedSetup, true);
		const TCHAR* Notice = JIPLoc::IsChinese() ? TEXT("本次游戏进度未保存。")
			: jip::IsJapanese() ? TEXT("今回のランは保存されていません。") : TEXT("This run was not saved.");
		SaveNotices[RunStatusNotice] = { Notice, FLinearColor(1.f, 0.6f, 0.4f), 12.f };
	}
}

bool AJIPGameMode::SaveBeforeExit(bool bCanPrompt)
{
	if (bAutoTest) { return true; }
	if (bExitSaveStarted) { return !bCanPrompt || IsEngineExitRequested(); }
	bExitSaveStarted = true;
	bool bRunSaved = false;
	bool bProfileSaved = false;
	for (;;)
	{
		// 再試行は失敗した側だけ。成功したランの .bak をもう一度入れ替えない
		if (!bRunSaved) { bRunSaved = DoAutoSave(true); }
		JIPAutoSave::Flush();
		if (!bProfileSaved) { bProfileSaved = !SaveData || SaveData->Save(); }
		JIPAutoSave::TakeWriteFailed();
		if (SaveData) { SaveData->TakeSaveFailure(); }
		if (bRunSaved && bProfileSaved) { return true; }
		if (!bCanPrompt || IsEngineExitRequested() || GIsEditor || GIsAutomationTesting || FApp::IsUnattended() || GIsRunningUnattendedScript) { return true; }
#if PLATFORM_WINDOWS
		if (::GetSystemMetrics(SM_SHUTTINGDOWN)) { return true; }
#endif
		const bool bZh = JIPLoc::IsChinese();
		const bool bJa = jip::IsJapanese();
		FString Notice;
		if (!bRunSaved)
		{
			Notice = bZh ? TEXT("无法保存本次游戏进度。请检查磁盘空间及文件是否被占用。\n")
				: bJa ? TEXT("ランの進行を保存できませんでした。空き容量と、ファイルが使用中でないかを確認してください。\n")
				: TEXT("Couldn't save this run. Check free disk space and whether the file is in use.\n");
		}
		if (!bProfileSaved) { Notice += ProfileFailure(SaveData->IsWriteBlocked()); Notice += TEXT("\n"); }
		Notice += bZh ? TEXT("\n是 (Yes)：重试\n否 (No)：不保存并退出\n取消 (Cancel)：取消退出")
			: bJa ? TEXT("\nはい (Yes)　もう一度試す\nいいえ (No)　保存せずに終了\nキャンセル (Cancel)　終了をやめる")
			: TEXT("\nYes: Retry\nNo: Quit without saving\nCancel: Stay in the game");
		const auto Choice = FMessageDialog::Open(EAppMsgType::YesNoCancel, FText::FromString(Notice));
		if (Choice == EAppReturnType::Yes) { continue; }
		if (Choice == EAppReturnType::No) { return true; }
		bExitSaveStarted = false;
		return false;
	}
}

void AJIPGameMode::QuitToDesktop()
{
	if (!SaveBeforeExit(true)) { return; }
	UKismetSystemLibrary::QuitGame(GetWorld(), GetWorld()->GetFirstPlayerController(), EQuitPreference::Quit, false);
}

// 0 = 日本語 / 1 = English / 2 = 簡体字中国語 (中国語は日本語の文字列を、描く直前に置き換える)
void AJIPGameMode::ApplyLanguageIndex(int32 Index)
{
	jip::SetJapanese(Index != 1);
	JIPLoc::SetChinese(Index == 2);
}

void AJIPGameMode::SetLanguage(int32 Index)
{
	if (!SaveData) { return; }
	SaveData->Options.Language = FMath::Clamp(Index, 0, 2);
	ApplyLanguageIndex(SaveData->Options.Language);
	SaveData->Save();
}

void AJIPGameMode::RestartRun()
{
	if (Phase == EJIPPhase::Benchmark)
	{
		FinishBenchmark(false);
	}
	BeginRun();
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		if (APawn* Pawn = PC->GetPawn())
		{
			Pawn->SetActorLocation(StartLocation, false, nullptr, ETeleportType::TeleportPhysics);
		}
		PC->SetControlRotation(StartRotation);
	}
}

// ============================================================================
// Tick
// ============================================================================
void AJIPGameMode::CollectWithoutPayout()
{
	// 装置と道具は止め、通常と同じ物理の刻みで取り込む。
	if (Field) { Field->AdvanceCards(GetWorld()->GetDeltaSeconds(), *this, [](){}); }
	TickDeliveries(0.f);
}

void AJIPGameMode::Tick(float DeltaSeconds)
{
	struct FExtProf { double T0 = FPlatformTime::Seconds(); ~FExtProf() { GJIPProfExt[1] += (FPlatformTime::Seconds() - T0) * 1000.0; } } ExtProf;
	Super::Tick(DeltaSeconds);
	if (!bBotRequested) { JIPSteam::Tick(); }
	if (bWinPending) { WinApplyDelay -= DeltaSeconds; if (WinApplyDelay <= 0.f) { ApplyWindowNow(); } }
	// ジョーカーの拡大表示のあいだは、後ろの 3D の世界を描かない (重くてカクつくので。画面は暗幕で隠れている)
	if (UGameViewportClient* VP = GetWorld() ? GetWorld()->GetGameViewport() : nullptr) { VP->bDisableWorldRendering = bShowInspect && Phase == EJIPPhase::Playing; }
	if (!bAutoTest || FParse::Param(JIPLaunch::DebugArgs(), TEXT("JIPBuildTest")))   // 建設の自動テストでは BGM の切り替えも確かめる
	{
		const bool bInGame = Phase == EJIPPhase::Playing || Phase == EJIPPhase::Paused || Phase == EJIPPhase::Results;
		const float TitleLevel = Phase == EJIPPhase::Title ? 1.f : 0.f;
		const float GameLevel = bInGame ? (Phase == EJIPPhase::Paused ? 0.5f : 0.45f) : 0.f;
		JIPAudio::TickBackground(this, DeltaSeconds, TitleLevel, GameLevel, bInGame ? 1.f : 0.3f);
	}

	for (int32 I = Toasts.Num() - 1; I >= 0; --I)
	{
		Toasts[I].TimeLeft -= DeltaSeconds;
		if (Toasts[I].TimeLeft <= 0.f) { Toasts.RemoveAt(I); }
	}
	JokerRevealTime = FMath::Max(0.f, JokerRevealTime - DeltaSeconds);
	HandRevealTime = FMath::Max(0.f, HandRevealTime - DeltaSeconds);
	NewToolAge += DeltaSeconds;
	AutoSaveFlash = FMath::Max(0.f, AutoSaveFlash - DeltaSeconds);
	if (JIPAutoSave::TakeSavedSummary(ContinueSummary)) { AutoSaveFlash = 2.5f; }
	if (!bAutoTest && !bExitSaveStarted && Phase != EJIPPhase::Loading && SaveData && SaveData->TakeSaveFailure())
	{
		SaveNotices[ProfileNotice] = { ProfileFailure(SaveData->IsWriteBlocked()), FLinearColor(1.f, 0.6f, 0.4f), 12.f };
	}
	if (JIPAutoSave::TakeWriteFailed())
	{
		SaveNotices[RunWriteNotice] = { jip::IsJapanese() ? TEXT("セーブできませんでした。ディスクの空きや、ほかのソフトがファイルを使っていないか確かめてください。") : TEXT("Couldn't save. Check free disk space and whether another program is using the file."), FLinearColor(1.f, 0.5f, 0.4f), 10.f };
	}
	MissionFlash = FMath::Max(0.f, MissionFlash - DeltaSeconds);

	if ((Phase == EJIPPhase::Playing && bShowOptions) || Phase == EJIPPhase::Paused) { CollectWithoutPayout(); }
	if (Phase == EJIPPhase::Playing && !bShowOptions)
	{
		TickGuideJoker(DeltaSeconds);
		Elapsed += DeltaSeconds;
		while (!Earnings.IsEmpty() && Earnings[0].Time < Elapsed - 60.0)
		{
			if (Earnings[0].bMachine) { AutoCentsLastMinute -= Earnings[0].Cents; }
			Earnings.RemoveAt(0);
		}
		SeerTime = FMath::Max(0.f, SeerTime - DeltaSeconds);
		UpdateMachinePower(DeltaSeconds);
#if !UE_BUILD_SHIPPING
		if (PlayBot) { PlayBot->BeforeDelivery(PendingMachine, PendingManual); }
#endif
		TickDeliveries(DeltaSeconds);
		// ヒント: チップがたまったら、ツリーのことを教える
		HintCheckTimer += DeltaSeconds;
		if (HintCheckTimer >= 1.f)
		{
			HintCheckTimer = 0.f;
			// ランキング・実績の集計 (毎秒)
			Stats.PeakChips = FMath::Max(Stats.PeakChips, ChipsCents);
			Stats.BestCpm = FMath::Max(Stats.BestCpm, GetCentsPerMinute());
			{
				for (int32 I = CardEvents.Num() - 1; I >= 0; --I) { if (CardEvents[I].Key < Elapsed - 60.0) { CardEvents.RemoveAt(I); } }
				int64 Sum = 0;
				for (const TPair<double, int32>& E : CardEvents) { Sum += E.Value; }
				Stats.BestCardsPm = FMath::Max(Stats.BestCardsPm, static_cast<int32>(FMath::Min<int64>(Sum, MAX_int32)));
				int32 Belt = 0;
				for (const AJIPMachine* M : Machines) { if (const AJIPConveyor* Cv = Cast<AJIPConveyor>(M)) { Belt += Cv->NumItems(); } }
				Stats.BeltMax = FMath::Max(Stats.BeltMax, Belt);
			}
			if (Stats.PeakChips >= 100000) { UnlockAchievement(JIPAch::Chips1K); }
			if (Stats.PeakChips >= 10000000) { UnlockAchievement(JIPAch::Chips100K); }
			if (Stats.PeakChips >= 100000000) { UnlockAchievement(JIPAch::Chips1M); }
			if (Stats.PeakChips >= 1000000000) { UnlockAchievement(JIPAch::Chips10M); }
			if (Stats.BestCpm >= 1000000) { UnlockAchievement(JIPAch::Cpm10K); }
			if (Stats.BeltMax >= 100) { UnlockAchievement(JIPAch::Belt100); }
			if (Elapsed >= 3600.f) { UnlockAchievement(JIPAch::Play1h); }
			if (Elapsed >= 36000.f) { UnlockAchievement(JIPAch::Play10h); }
			if (Elapsed >= 360000.f) { UnlockAchievement(JIPAch::Play100h); }
			if (ChipsCents >= 1000 && !Skills.Has(jip::ESkill::Stack4))
			{
				ShowHint(1, TEXT("Press Tab for the skill tree. Spend chips to unlock skills and machines."), TEXT("Tab でスキルツリー。チップで、スキルや機械を開放できる。"));
			}
		}
		// オートセーブ: 5分ごと。装置・スキル・ジョーカーが変わったときは、少しあとに (RequestAutoSave)
		if (!bAutoTest && !bBenchmarkUsed && !bNoRunSave)
		{
			AutoSaveTimer += DeltaSeconds;
			if (AutoSaveTimer >= 300.f) { AutoSaveTimer = 0.f; RequestAutoSave(); }
			if (AutoSaveDelay > 0.f)
			{
				AutoSaveDelay -= DeltaSeconds;
				if (AutoSaveDelay <= 0.f) { AutoSaveDelay = -1.f; DoAutoSave(false); }
			}
		}
		// 山が空になったらラン終了
		if (Field && !bPileEmptyAcknowledged && Field->GetStats().RemainingCards <= 0)
		{
			AddToast(jip::IsJapanese() ? TEXT("山が空になった。") : TEXT("The pile is empty."), FLinearColor::White, 4.f, true);
			EndRun();
		}
	}
	else if (Phase == EJIPPhase::Benchmark)
	{
		TickBenchmark(DeltaSeconds);
	}
	else if (Phase == EJIPPhase::Loading)
	{
		// 読み込み画面を数フレーム見せてから、山を作り直す・セーブを読む。最低でも MinLoadingSeconds のあいだ、目的を見せる
		LoadingTime += DeltaSeconds;
		++LoadingFrames;
		if ((bRunDirty || bLoadPending) && LoadingFrames >= 3)
		{
			FJIPRunSave Save;
			if (bLoadPending && !JIPAutoSave::Read(Save, ContinueSummary, RequestedSetup, bAutoTest && !JIPLaunch::IsSaveTest()))
			{
				bLoadPending = false;
				bLoadedRun = false;
				Phase = EJIPPhase::Title;
				ShowLoadFailure();
				return;
			}
			bLoadedRun = bLoadPending;
			BeginRun(bLoadedRun ? &Save : nullptr);
			Phase = EJIPPhase::Loading;
			if (bLoadedRun) { PlacePlayerFromSave(Save); } else { PlacePlayerAtStart(); }
#if !UE_BUILD_SHIPPING
			if (PlayBot && bLoadedRun) { PlayBot->BeforeLoadCollection(*this); }
#endif
			bLoadPending = false;
			bRunDirty = false;
		}
		if (!bRunDirty && !bLoadPending) { CollectWithoutPayout(); }
		if (!bRunDirty && !bLoadPending && LoadingTime >= MinLoadingSeconds)
		{
			Phase = EJIPPhase::Playing;
			Toasts.Reset();
			SaveNotices[RunStatusNotice] = {};
			SaveNotices[LoadHintNotice] = {};
			AutoSaveTimer = 0.f;
			AutoSaveDelay = -1.f;
			if (bLoadedRun)
			{
				AddToast(jip::IsJapanese() ? TEXT("つづきから再開しました") : TEXT("Resumed from your last save."), FLinearColor(0.6f, 1.f, 0.7f), 4.f);
			}
			else
			{
				PlacePlayerAtStart();
				ShowRunStartToasts();
				if (bNoRunSave)
				{
					const TCHAR* Notice = JIPLoc::IsChinese() ? TEXT("本次游戏进度不会保存。")
						: jip::IsJapanese() ? TEXT("今回はランの進行が保存されません。") : TEXT("This run will not be saved.");
					SaveNotices[RunStatusNotice] = { Notice, FLinearColor(1.f, 0.6f, 0.4f), 12.f };
				}
			}
		}
	}

#if JIP_DEBUG_TOOLS
	if (bAutoTest)
	{
#if !UE_BUILD_SHIPPING
		if (PlayBot) { PlayBot->Tick(*this, DeltaSeconds, PendingMachine.empty() && PendingManual.empty()); return; }
#endif
		if (!bBotRequested) { TickAutoTest(DeltaSeconds); }
	}
#endif
}

// ============================================================================
// カードを拾う・売る
// ============================================================================
int32 AJIPGameMode::GetHeldCapacity() const
{
	return FMath::RoundToInt(100.f * Buffs.HeldCapacity * Skills.CarryMultiplier());
}

int32 AJIPGameMode::GetJokersTotal() const
{
	return Field ? static_cast<int32>(Field->GetPile().Jokers().size()) : 0;
}

jip::SaleResult AJIPGameMode::SellAndCredit(const std::vector<jip::Card>& Cards, bool bMachine)
{
	jip::SaleModifiers Mods;
	Mods.SameBackSet = Buffs.SameBackSetPrice;
	Mods.FaceCards = Buffs.FaceCardPrice;
	Mods.PackedSet = Buffs.PackedSetPrice;
	Mods.bAutomatic = bMachine;
	Mods.Haggler = static_cast<float>(Skills.SellPrice());
	Mods.AllIncome = Buffs.AllIncome;
	Mods.Difficulty = jip::GetDifficulty(Setup.Difficulty).RewardMultiplier;
	const jip::SaleResult Sale = jip::SellCards(Cards, PileCfg.NumBacks, Mods);
	CreditIncome(Sale.TotalCents, bMachine);
	return Sale;
}

void AJIPGameMode::AddIncome(int64 Cents)
{
	if (Cents <= 0) { return; }
	const double Mult = static_cast<double>(Buffs.AllIncome) * jip::GetDifficulty(Setup.Difficulty).RewardMultiplier;
	const int64 Final = static_cast<int64>(FMath::RoundToDouble(static_cast<double>(Cents) * Mult));
	CreditIncome(Final, false);
}

void AJIPGameMode::CreditIncome(int64 Final, bool bMachine)
{
	if (Final <= 0) { return; }
	ChipsCents += Final;
	Stats.TotalIncome += Final;
	Earnings.Add(FJIPEarning{ Elapsed, Final, bMachine });
	if (bMachine) { AutoCentsLastMinute += Final; }
}

int64 AJIPGameMode::GetCentsPerMinute() const
{
	int64 Sum = 0;
	for (const FJIPEarning& E : Earnings) { Sum += E.Cents; }
	return Sum;
}

double AJIPGameMode::GetAutoCentsPerMinute() const
{
	return static_cast<double>(AutoCentsLastMinute);
}

bool AJIPGameMode::TakeCardToThrow(jip::Card& OutCard, jip::Pack& Contents)
{
	if (Phase != EJIPPhase::Playing) { return false; }
	// 右手の手札を先に投げ、手札が空になったら所持 (箱) の一番上から投げる
	Contents.clear();
	if (Stack.TakeNewest(OutCard)) { return true; }
	if (Held.empty()) { return false; }
	OutCard = Held.back();
	Contents = HeldPacks.AtBack(Held);
	HeldPacks.ReplaceTail(Held, Held.size() - 1);
	return true;
}

void AJIPGameMode::AddVacuumedCards(const TArray<jip::Card>& Cards, const jip::Packages& Contents)
{
	if (Phase != EJIPPhase::Playing) { return; }
	if (Cards.Num() > 0) { UnlockAchievement(JIPAch::Vacuum); }
	const size_t First = Held.size();
	HeldPacks.ReplaceTail(Held, First, { Cards.GetData(), static_cast<size_t>(Cards.Num()) }, &Contents);
	for (size_t I = First; I < Held.size(); ++I) { Held[I].FaceUp = 1; }
	MissionEvent(EMissionKind::UseVacuum, 0, Cards.Num());
}

int64 AJIPGameMode::GetRemainingCards() const
{
	const int64 OnField = Field ? Field->GetStats().RemainingCards : 0;
	return OnField + static_cast<int64>(Held.size()) + static_cast<int64>(Stack.Cards().size());
}

bool AJIPGameMode::TryPickCard(int32 LiveIndex)
{
	if (Phase != EJIPPhase::Playing || !Field) { return false; }
	const jip::Card* Peek = Field->GetLiveCardData(LiveIndex);
	if (!Peek) { return false; }

	if (!Peek->IsJoker() && static_cast<int32>(Held.size()) >= GetHeldCapacity())
	{
		AddToast(TEXT("Your hands are full. Drop cards at the Discard Tray [Q]."), FLinearColor(1.f, 0.6f, 0.4f), 2.5f);
		return false;
	}

	jip::Card Card;
	jip::Pack Contents;
	if (!Field->TakeLiveCard(LiveIndex, Card, Contents)) { return false; }

	if (Card.IsJoker())
	{
		OnJokerFound(Card.JokerId);
		return true;
	}

	JIPAudio::Play(this, EJIPSound::Pickup, 0.8f, FMath::FRandRange(0.9f, 1.12f));
	Card.FaceUp = 1;
	if (Card.IsFakeJoker())
	{
		static const TCHAR* Lines[3] = {
			TEXT("...it's an advertising card."),
			TEXT("...it's the rules card. Nice try."),
			TEXT("...a bridge score card. Whatever that means."),
		};
		AddToast(FString::Printf(TEXT("JOKER?! %s"), Lines[(Card.JokerId - 1) % 3]), FLinearColor(0.8f, 0.8f, 0.8f), 3.5f, true);
		UnlockAchievement(JIPAch::FakeJoker);
		HeldPacks.ReplaceTail(Held, Held.size(), { &Card, 1 });
		return true;
	}

	// ジョーカーのバフ
	if (Buffs.RestoreChance > 0.f && Card.Condition < static_cast<uint8>(jip::ECondition::Mint) && LuckRandom.FRand() < Buffs.RestoreChance)
	{
		++Card.Condition;
	}
	if (Buffs.LuckySevenChance > 0.f && Card.Rank == 7 && LuckRandom.FRand() < Buffs.LuckySevenChance)
	{
		AddIncome(500);
		AddToast(TEXT("Lucky Seven! +$5"), FLinearColor(0.5f, 1.f, 0.5f), 2.f);
	}

	MissionEvent(EMissionKind::PickCards);
	UnlockAchievement(JIPAch::FirstCard);
	ShowHint(0, TEXT("Press Q next to the Discard Tray (the green table) to sell the cards you carry."), TEXT("納品ボックス（緑の台）の近くで Q を押すと、持っているカードを売れる。"));
	// 完成品は役の対象外。中身ごと所持へ入れる。
	if (Card.IsBox() || Card.IsBandedSet())
	{
		HeldPacks.Insert(static_cast<int32>(Held.size()), Contents);
		Held.push_back(Card);
		return true;
	}
	const jip::StackResolve R = Stack.Push(Card, Buffs.HandBonus);
	// 所持ゲージの上限まで入れて、入りきらないぶんは足もとに落とす
	{
		const int32 HeldCap = GetHeldCapacity();
		TArray<jip::Card> Overflow;
		for (const jip::Card& C : R.ToHeld)
		{
			if (static_cast<int32>(Held.size()) < HeldCap) { HeldPacks.ReplaceTail(Held, Held.size(), { &C, 1 }); }
			else { Overflow.Add(C); }
		}
		if (Overflow.Num() > 0)
		{
			const APlayerController* PC = GetWorld()->GetFirstPlayerController();
			const AJIPCharacter* Ch = PC ? Cast<AJIPCharacter>(PC->GetPawn()) : nullptr;
			if (Ch && Field)
			{
				const FVector Base = Ch->GetActorLocation() + Ch->GetViewDirection().GetSafeNormal2D() * 45.f;
				for (jip::Card Dropped : Overflow)
				{
					const FVector Pos = Base + FVector(LuckRandom.FRandRange(-18.f, 18.f), LuckRandom.FRandRange(-18.f, 18.f), LuckRandom.FRandRange(-5.f, 20.f));
					const FVector Vel(LuckRandom.FRandRange(-70.f, 70.f), LuckRandom.FRandRange(-70.f, 70.f), LuckRandom.FRandRange(0.f, 60.f));
					const FQuat Rot(FVector(0.f, 0.f, 1.f), LuckRandom.FRandRange(0.f, 2.f * PI));
					Dropped.FaceUp = 1;
					Field->ThrowCard(Dropped, Pos, Vel, Rot, FVector(0.f, 0.f, LuckRandom.FRandRange(-6.f, 6.f)));
				}
			}
			AddToast(jip::IsJapanese() ? FString::Printf(TEXT("持ちきれない! %d枚を足もとに落とした"), Overflow.Num())
				: FString::Printf(TEXT("Hands full! Dropped %d cards at your feet."), Overflow.Num()), FLinearColor(1.f, 0.6f, 0.4f), 3.f);
		}
	}
	if (R.Hand != jip::EHand::None && R.BonusCents > 0)
	{
		ShowHint(2, TEXT("When the cards in your right hand fill up, the best poker hand pays a bonus."), TEXT("右手のカードが満杯になると役を判定。役ができるとボーナスがもらえる。"));
		if (R.Hand == jip::EHand::Flush) { UnlockAchievement(JIPAch::Flush); }
		else if (R.Hand == jip::EHand::FullHouse) { UnlockAchievement(JIPAch::FullHouse); }
		else if (R.Hand == jip::EHand::FourOfAKind) { UnlockAchievement(JIPAch::FourKind); }
		else if (R.Hand == jip::EHand::RoyalFlush) { UnlockAchievement(JIPAch::RoyalFlush); }
		if (R.Hand == jip::EHand::StraightFlush || R.Hand == jip::EHand::RoyalFlush) { UnlockAchievement(JIPAch::StraightFlush); }
		if (SaveData)
		{
			const int32 HandIdx = static_cast<int32>(R.Hand);
			JIPSteam::RecordHand(HandIdx);
			if (SaveData->HandCounts.Num() <= HandIdx) { SaveData->HandCounts.SetNumZeroed(HandIdx + 1); }
			++SaveData->HandCounts[HandIdx];
			{
				int32 TotalHands = 0;
				bool bAll = true;
				for (int32 K = 1; K <= 8; ++K)
				{
					const int32 Cn = SaveData->HandCounts.IsValidIndex(K) ? SaveData->HandCounts[K] : 0;
					TotalHands += Cn;
					if (Cn <= 0) { bAll = false; }
				}
				if (TotalHands >= 100) { UnlockAchievement(JIPAch::Hands100); }
				if (TotalHands >= 1000) { UnlockAchievement(JIPAch::Hands1000); }
				if (bAll) { UnlockAchievement(JIPAch::AllHands); }
			}
			if (R.Hand >= jip::EHand::Flush) { SaveData->Save(); }   // 大きな役だけすぐ保存 (ほかは、一時停止・終了のときに保存)
		}
		bool bFirstEver = true;
		if (SaveData)
		{
			const int32 HandIdx = static_cast<int32>(R.Hand);
			bFirstEver = SaveData->HandCounts.IsValidIndex(HandIdx) && SaveData->HandCounts[HandIdx] <= 1;
		}
		const int64 Before = ChipsCents;
		AddIncome(R.BonusCents);
		// その役を初めて作ったとき・大きな役のときは、ジョーカーのときのように画面の中央に大きく出す
		if (bFirstEver || R.Hand >= jip::EHand::FourOfAKind)
		{
			HandRevealHand = R.Hand;
			HandRevealCards.Reset();
			for (const jip::Card& C : R.ToHeld) { HandRevealCards.Add(C); }
			HandRevealBonus = ChipsCents - Before;
			bHandRevealFirstEver = bFirstEver;
			HandRevealTime = HandRevealSeconds;
		}
		const bool bBig = R.Hand >= jip::EHand::StraightFlush;
		EJIPSound HandSound = EJIPSound::Hand1;
		if (R.Hand >= jip::EHand::Straight) { HandSound = EJIPSound::Hand2; }
		if (R.Hand >= jip::EHand::FourOfAKind) { HandSound = EJIPSound::Hand3; }
		if (R.Hand >= jip::EHand::RoyalFlush) { HandSound = EJIPSound::Hand4; }
		JIPAudio::Play(this, HandSound);
		AddToast(FString::Printf(TEXT("%s!  +%s"), UTF8_TO_TCHAR(jip::HandName(R.Hand)), *Money(ChipsCents - Before)),
			bBig ? FLinearColor(1.f, 0.8f, 0.2f) : FLinearColor(0.6f, 1.f, 0.7f), bBig ? 5.f : 2.f, bBig);
	}
	return true;
}

void AJIPGameMode::SellHeldAtTray(const FVector& PlayerLocation)
{
	if (Phase != EJIPPhase::Playing || !Tray) { return; }
	if (!Tray->IsInReach(PlayerLocation))
	{
		AddToast(TEXT("Walk up to the Discard Tray to drop your cards."), FLinearColor(1.f, 0.8f, 0.6f), 2.f);
		return;
	}
	// オプション: 右手のスタックも一緒に納品する
	if (SaveData && SaveData->bDepositHandCards && !Stack.Cards().empty())
	{
		HeldPacks.ReplaceTail(Held, Held.size(), Stack.Cards());
		Stack.Clear();
	}
	if (Held.empty())
	{
		AddToast(TEXT("You're not carrying any cards."), FLinearColor(0.8f, 0.8f, 0.8f), 2.f);
		return;
	}

	const jip::SaleResult S = SellAndCredit(Held, false);
	JIPAudio::Play(this, EJIPSound::Deposit);
	const int64 Got = S.TotalCents;
	MissionEvent(EMissionKind::Deliver);
	UnlockAchievement(JIPAch::FirstSale);
	NoteCardsSold(S.LooseCards + (S.MixedSets + S.SameBackSets + S.BandedSets + S.Boxes) * 52);
	if (S.Boxes > 0) { UnlockAchievement(JIPAch::BoxSold); }
	Tray->PopReward(FString::Printf(TEXT("+%s"), *Money(Got)), FColor(255, 215, 90));   // 手で降ろしたぶんは金色

	FString Detail = FString::Printf(TEXT("%d loose"), S.LooseCards);
	if (S.MixedSets > 0) { Detail += FString::Printf(TEXT(", %d mixed sets"), S.MixedSets); }
	if (S.SameBackSets > 0) { Detail += FString::Printf(TEXT(", %d matching sets"), S.SameBackSets); }
	if (S.JunkCards > 0) { Detail += FString::Printf(TEXT(", %d junk"), S.JunkCards); }
	AddToast(FString::Printf(TEXT("Discard Tray: +%s  (%s)"), *Money(Got), *Detail), FLinearColor(0.4f, 1.f, 0.6f), 3.f);

	// 手元からトレイへカードを流し込む演出
	if (Field)
	{
		const APlayerController* PC = GetWorld()->GetFirstPlayerController();
		const AJIPCharacter* Ch = PC ? Cast<AJIPCharacter>(PC->GetPawn()) : nullptr;
		if (Ch)
		{
			TArray<jip::Card> Sample;
			const int32 Step = FMath::Max(1, static_cast<int32>(Held.size()) / Tray->MaxFlyCards);
			for (int32 I = 0; I < static_cast<int32>(Held.size()) && Sample.Num() < Tray->MaxFlyCards; I += Step)
			{
				Sample.Add(Held[I]);
			}
			Tray->PlayDeposit(Ch->GetRightHandLocation(), Ch->GetViewRight(), Sample, Field->GetCardMesh(), Field->GetCardMaterial());
		}
	}
	HeldPacks.ReplaceTail(Held, 0);
	Tray->PlayPayout(Got);
}

void AJIPGameMode::OnJokerFound(int32 JokerId)
{
	if (FoundJokers.Contains(JokerId)) { return; }
	FoundJokers.Add(JokerId);
	RequestAutoSave();
	MissionEvent(EMissionKind::FindJoker);
	JIPSteam::RecordJoker(JokerId);
	UnlockAchievement(JIPAch::FirstJoker);
	if (FoundJokers.Num() >= 5) { UnlockAchievement(JIPAch::Jokers5); }
	if (Elapsed <= 180.f) { UnlockAchievement(JIPAch::LuckyStart); }
	if (JokerId == 10) { UnlockAchievement(JIPAch::Dealer); }
	if (FoundJokers.Num() >= GetJokersTotal() && GetJokersTotal() > 0)
	{
		UnlockAchievement(JIPAch::JokersAll);
		if (Setup.TotalCards == 2000000) { UnlockAchievement(JIPAch::Clear2M); }
		if (Setup.TotalCards == 20000000)
		{
			UnlockAchievement(JIPAch::Clear20M);
			if (Elapsed <= 1800.f) { UnlockAchievement(JIPAch::FastClear); }
		}
		if (Setup.TotalCards == 200000000) { UnlockAchievement(JIPAch::Clear200M); }
	}
	ShowHint(5, TEXT("Found Jokers are displayed on the slot machines along the wall. Press X for the Joker book."), TEXT("見つけたジョーカーは、壁ぎわのスロットマシンに飾られる。X でジョーカー図鑑。"));
	if (Environment) { Environment->SetJokerDisplay(FoundJokers, Field); }   // スロットマシン風の箱に飾る (取得順に左から)
	JIPAudio::Play(this, EJIPSound::Joker);
	JokerRevealId = JokerId;     // どこで見つけても (手で拾う・仕分け機から取り出す)、カードを大きく見せる
	JokerRevealTime = 6.f;

	std::vector<int> Ids;
	for (int32 Id : FoundJokers) { Ids.push_back(Id); }
	Buffs = jip::ComputeBuffs(Ids);

	const jip::JokerDef* Def = jip::FindJoker(JokerId);
	if (Def)
	{
		FLinearColor Color(0.9f, 0.9f, 1.f);
		switch (Def->Rarity)
		{
		case jip::ERarity::Uncommon: Color = FLinearColor(0.4f, 0.9f, 1.f); break;
		case jip::ERarity::Rare: Color = FLinearColor(0.9f, 0.5f, 1.f); break;
		case jip::ERarity::Legendary: Color = FLinearColor(1.f, 0.75f, 0.1f); break;
		default: break;
		}
		AddToast(FString::Printf(TEXT("JOKER!  %s  (%s)"), UTF8_TO_TCHAR(Def->Name), UTF8_TO_TCHAR(jip::RarityName(Def->Rarity))), Color, 6.f, true);
		AddToast(UTF8_TO_TCHAR(Def->EffectEn), Color, 6.f);
	}

	if (SaveData && !SaveData->CodexJokers.Contains(JokerId))
	{
		SaveData->CodexJokers.Add(JokerId);
		SaveData->Save();
		if (SaveData->CodexJokers.Num() >= 10) { UnlockAchievement(JIPAch::JokerCollector); }
	}

	if (FoundJokers.Num() >= GetJokersTotal() && SpeedRecord < 0.f)
	{
		SpeedRecord = Elapsed;
		AddToast(FString::Printf(TEXT("ALL JOKERS FOUND in %s"), *Clock(GetElapsedSeconds())), FLinearColor(1.f, 0.85f, 0.2f), 8.f, true);
		AddToast(TEXT("Keep digging for chips, or press [P] to retreat."), FLinearColor::White, 8.f);
		SaveRecords(false);
	}
}

bool AJIPGameMode::TryBuySkill(jip::ESkill Skill)
{
	if (Phase != EJIPPhase::Playing) { return false; }
	const jip::EBuyCheck Check = Skills.Check(Skill, ChipsCents);
	if (Check != jip::EBuyCheck::Ok)
	{
		JIPAudio::Play(this, EJIPSound::Error, 0.7f);
		if (Check == jip::EBuyCheck::NotEnoughChips)
		{
			const FString Name = UTF8_TO_TCHAR(jip::SkillName(Skill));
			AddToast(jip::IsJapanese()
				? FString::Printf(TEXT("%s は %s です。"), *Name, *Money(Skills.NextPrice(Skill)))
				: FString::Printf(TEXT("%s costs %s."), *Name, *Money(Skills.NextPrice(Skill))), FLinearColor(1.f, 0.6f, 0.4f), 2.f);
		}
		return false;
	}
	const bool bHadBuild = GetBuildableMachines().Num() > 0;
	const int64 Price = Skills.Buy(Skill, ChipsCents);
	ChipsCents -= Price;
	Stack.SetCapacity(Skills.StackSize());
	// 回収機を開放すると、コンベアもいっしょに使えるようになる (別に買わなくてよい)
	if (Skill == jip::ESkill::Collector && !Skills.Has(jip::ESkill::Conveyor))
	{
		Skills.SetLevel(static_cast<int32>(jip::ESkill::Conveyor), 1);
		AddToast(jip::IsJapanese() ? TEXT("コンベアも使えるようになった (建設 [5])") : TEXT("Conveyors are now available too (Build [5])"), FLinearColor(1.f, 0.85f, 0.4f), 3.5f);
	}
	NoteNewTool(Skill, bHadBuild);
	if (Skill == jip::ESkill::RoomExpand && Skills.Level(Skill) >= 3) { UnlockAchievement(JIPAch::RoomMax); }
	if (Skill == jip::ESkill::RoomExpand && Field)
	{
		Field->SetRoomMargin(DesiredRoomMargin());
		BuildRoom();   // 壁・天井・スロットマシンを、広げた範囲で作り直す
	}
	JIPAudio::Play(this, EJIPSound::Buy);
	const int32 Lv = Skills.Level(Skill);
	const FString Name = UTF8_TO_TCHAR(jip::SkillName(Skill));
	const TCHAR* Head = jip::IsJapanese() ? TEXT("開放") : TEXT("Unlocked");
	AddToast(Lv > 1 ? FString::Printf(TEXT("%s: %s (Lv %d)"), Head, *Name, Lv) : FString::Printf(TEXT("%s: %s"), Head, *Name),
		FLinearColor(1.f, 0.85f, 0.4f), 2.5f);
	RequestAutoSave();
	MissionEvent(EMissionKind::BuySkill, static_cast<int32>(Skill));
	UnlockAchievement(JIPAch::FirstSkill);
	if (Skill == jip::ESkill::Generator)
	{
		ShowHint(3, TEXT("Select [5] Build in the hotbar, pick a machine with R, and right-click bare floor to place it."), TEXT("ホットバー [5] 建設。R で装置を選んで、床が見えている所を右クリックで置く。"));
	}
	return true;
}

// 道具を新しく使えるようにしたら、ホットバーのその枠を、持ち替えるまで光らせる
void AJIPGameMode::NoteNewTool(jip::ESkill Skill, bool bHadBuild)
{
	int32 Slot = -1;
	if (Skill == jip::ESkill::LeafBlower && Skills.Level(Skill) == 1) { Slot = AJIPCharacter::SlotBlower; }
	else if (Skill == jip::ESkill::BatPlush) { Slot = AJIPCharacter::SlotBat; }
	else if (Skill == jip::ESkill::Vacuum) { Slot = AJIPCharacter::SlotVacuum; }
	else if (!bHadBuild && GetBuildableMachines().Num() > 0) { Slot = AJIPCharacter::SlotBuild; }
	else if (GetBuildableMachines().Num() > 0 && (Skill == jip::ESkill::Generator || Skill == jip::ESkill::Collector || Skill == jip::ESkill::Drone
		|| Skill == jip::ESkill::Sorter || Skill == jip::ESkill::SortBander || Skill == jip::ESkill::BoxPacker)) { Slot = AJIPCharacter::SlotBuild; }   // 建てられる装置が増えた
	if (Slot < 0) { return; }
	NewToolSlot = Slot;
	NewToolAge = 0.f;
}

bool AJIPGameMode::GetGuideJokerTarget(FVector& Out) const
{
	if (!Field || !bGuideJokerChecked || FoundJokers.Num() > 0 || MissionIndex >= NumMissions()) { return false; }
	if (GetMissionDef(MissionIndex).Kind != EMissionKind::FindJoker) { return false; }
	return Field->FindLiveJoker(Out);
}

int32 AJIPGameMode::GetMissionSkill() const
{
	if (MissionIndex < 0 || MissionIndex >= NumMissions()) { return -1; }
	const FMissionDef& D = GetMissionDef(MissionIndex);
	return D.Kind == EMissionKind::BuySkill ? D.Param : -1;
}

// 最後のミッション (ジョーカーを見つけよう) になったら、決まったジョーカー (The Runner) を1枚、山の表面に表向きで出す。
// 案内の状態は保存せず、地上にジョーカーがある間はその札を案内する。
void AJIPGameMode::TickGuideJoker(float DeltaSeconds)
{
	if (bGuideJokerChecked || !Field || FoundJokers.Num() > 0 || MissionIndex >= NumMissions()) { return; }
	if (GetMissionDef(MissionIndex).Kind != EMissionKind::FindJoker) { return; }
	GuideJokerTimer += DeltaSeconds;
	if (!bGuideRetry && GuideJokerTimer < 1.5f) { return; }   // ミッション達成の演出が落ち着いてから
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!Pawn) { return; }
	// プレイヤーから山の中心へ向かう向き (山の手前の斜面に出す)
	const FVector From = Pawn->GetActorLocation();
	if (bGuideRetry && GuideJokerTimer < 5.f && FVector::Dist2D(GuideAttemptFrom, From) < 200.0) { return; }
	if (Field->FindLiveJoker(GuideJokerPos)) { bGuideJokerChecked = true; return; }
	GuideAttemptFrom = From;
	GuideJokerTimer = 0.f;
	bGuideRetry = true;
	const float CX = PileCfg.OriginX + PileCfg.CellsX * PileCfg.CellSize * 0.5f;
	const float CY = PileCfg.OriginY + PileCfg.CellsY * PileCfg.CellSize * 0.5f;
	FVector2D Dir(CX - From.X, CY - From.Y);
	if (Dir.SizeSquared() < 1.f) { Dir = FVector2D(1.f, 0.f); }
	constexpr int32 GuideJokerId = 1;   // The Runner (移動速度 +15%)
	FVector Pos;
	if (Field->DropJokerOnPile(From, Dir, GuideJokerId, Pos))
	{
		bGuideJokerChecked = true;
		bGuideRetry = false;
		GuideJokerPos = Pos;
		// The Runner が既に出ていれば別の札。追加した末尾の実物を覚える。
		const jip::Card* Dropped = Field->GetLiveCardData(Field->GetStats().LiveCards - 1);
		DroppedGuideId = Dropped && Dropped->IsJoker() ? Dropped->JokerId : 0;
		RequestAutoSave();
		JIPAudio::Play(this, EJIPSound::Joker, 0.5f, 1.2f);
		AddToast(jip::IsJapanese() ? TEXT("山の表面に、表向きのジョーカーが1枚出てきた! 探して拾おう") : TEXT("A face-up Joker has appeared on the surface of the pile! Find it and pick it up."),
			FLinearColor(1.f, 0.82f, 0.35f), 6.f, true);
	}
}

bool AJIPGameMode::GetSeerTarget(FVector& Out) const
{
	if (SeerTime <= 0.f || !Field) { return false; }
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!Pawn) { return false; }
	float Dist = 0.f;
	return Field->FindNearestJoker(Pawn->GetActorLocation(), 1.0e7f, Out, Dist);
}

// ============================================================================
// ラン終了・記録
// ============================================================================
FJIPOptions& AJIPGameMode::GetOptions()
{
	return SaveData ? SaveData->Options : FallbackOptions;
}

void AJIPGameMode::ToggleOptions()
{
	if (Phase != EJIPPhase::Playing && Phase != EJIPPhase::Paused && Phase != EJIPPhase::Title) { return; }
	bShowOptions = !bShowOptions;
	if (Phase == EJIPPhase::Playing || !bShowOptions)
	{
		// 世界の時計は止めず、装置と体の更新だけ止める (カードは動かしたまま。描画の設定を景色で確かめられるように)
		// 閉じるときは、どの場面でも必ず動かし直す
		const bool bRun = !bShowOptions;
		for (AJIPMachine* M : Machines) { if (M) { M->SetActorTickEnabled(bRun); } }
		const APlayerController* PC = GetWorld()->GetFirstPlayerController();
		if (AJIPCharacter* Ch = PC ? Cast<AJIPCharacter>(PC->GetPawn()) : nullptr)
		{
			Ch->SetActorTickEnabled(bRun);
			Ch->GetCharacterMovement()->SetComponentTickEnabled(bRun);
		}
	}
	if (bShowOptions)
	{
		bShowTree = false;
		bShowCodex = false;
	}
	else if (SaveData && !bAutoTest)
	{
		SaveData->Save();
	}
}

void AJIPGameMode::ApplyOptions(bool bDisplay)
{
	FJIPOptions O = GetOptions();
	// テスト用: 保存はせず、起動オプションで色合いだけ上書きできる
	{
		int32 PresetOverride = -1;
		if (FParse::Value(JIPLaunch::DebugArgs(), TEXT("OptPreset="), PresetOverride)) { JIPOptions::ApplyPreset(O, PresetOverride); } // テスト用: 品質プリセットを保存せずに指定
	}
	FParse::Value(JIPLaunch::DebugArgs(), TEXT("OptBrightness="), O.Brightness);
	FParse::Value(JIPLaunch::DebugArgs(), TEXT("OptWarmth="), O.Warmth);
	FParse::Value(JIPLaunch::DebugArgs(), TEXT("OptSaturation="), O.Saturation);
	FParse::Value(JIPLaunch::DebugArgs(), TEXT("OptContrast="), O.Contrast);
	FParse::Value(JIPLaunch::DebugArgs(), TEXT("OptCardFront="), O.CardRangeFront);
	FParse::Value(JIPLaunch::DebugArgs(), TEXT("OptCardBack="), O.CardRangeBack);
	FParse::Value(JIPLaunch::DebugArgs(), TEXT("OptMaxCards="), O.MaxCards);

	FString LangOverride;
	const bool bLangFromCommandLine = bAutoTest && FParse::Value(JIPLaunch::DebugArgs(), TEXT("JIPLang="), LangOverride) && !LangOverride.IsEmpty();   // 自動テストの -JIPLang が先
	if (O.Language >= 0 && !bLangFromCommandLine) { ApplyLanguageIndex(O.Language); }   // 設定の「言語」を変えたとき
	JIPAudio::SetVolumes(O.MasterVolume, O.SfxVolume, O.MusicVolume, O.AmbientVolume);
	auto SetCV = [](const TCHAR* Name, float V)
	{
		if (IConsoleVariable* CV = IConsoleManager::Get().FindConsoleVariable(Name)) { CV->Set(V, ECVF_SetByCode); }
	};

	// ---- 色合い・影 ----
	if (Environment)
	{
		Environment->ApplyGrading(O);
		Environment->SetLightShadows(O.ShadowQuality > 0 && !FParse::Param(JIPLaunch::DebugArgs(), TEXT("JIPNoShadows"))); // -JIPNoShadows: テスト用
		{
			// 間接光 (Lumen) が無いと、影やカードのすき間が真っ黒でノイズ状になる。その代わりに、影を落とさない弱い補助光を足す
			float Fill = O.GlobalIllumination > 0 ? 0.f : 2.5f;
			FParse::Value(JIPLaunch::DebugArgs(), TEXT("JIPFill="), Fill); // テスト用: 補助光の強さを上書き
			Environment->SetFillLight(Fill);
		}
	}
	struct FShadowQ { int32 Rays; int32 Samples; int32 LodBias; };
	// 影の解像度 (LodBias) を 0 にすると、非 Nanite の影の処理が溢れて GPU がハングすることがある (最高品質で起動直後にクラッシュした)。最高でも 1 までにする
	static const FShadowQ ShadowQ[4] = { { 1, 2, 2 }, { 1, 2, 2 }, { 2, 4, 1 }, { 4, 8, 1 } };
	const FShadowQ& SQ = ShadowQ[FMath::Clamp(O.ShadowQuality, 0, 3)];
	// Lumen の非同期コンピュートと、影 (Virtual Shadow Map) の処理が重なると、起動直後に GPU がハングすることがある (起動時クラッシュの原因)。
	// 非同期コンピュートを使わない設定にして、同時に走らないようにする
	SetCV(TEXT("r.Shadow.Virtual.AllowScreenOverflowMessages"), 0.f);   // 黄色い警告を画面に出さない
	SetCV(TEXT("r.Lumen.AsyncCompute"), 0.f);
	SetCV(TEXT("r.Lumen.DiffuseIndirect.AsyncCompute"), 0.f);
	SetCV(TEXT("r.Shadow.Virtual.SMRT.RayCountLocal"), static_cast<float>(SQ.Rays));
	SetCV(TEXT("r.Shadow.Virtual.SMRT.SamplesPerRayLocal"), static_cast<float>(SQ.Samples));
	SetCV(TEXT("r.Shadow.Virtual.ResolutionLodBiasLocal"), static_cast<float>(SQ.LodBias));

	// ---- 描画 ----
	static const float AA[3] = { 1.f, 0.f, 4.f };       // FXAA / なし / TSR
	static const float Refl[3] = { 1.f, 2.f, 0.f };     // Lumen / 画面空間 / なし
	static const float Aniso[3] = { 4.f, 8.f, 16.f };
	SetCV(TEXT("r.AntiAliasingMethod"), AA[FMath::Clamp(O.AntiAliasing, 0, 2)]);
	SetCV(TEXT("r.DynamicGlobalIlluminationMethod"), O.GlobalIllumination > 0 ? 1.f : 0.f);
	SetCV(TEXT("r.ReflectionMethod"), Refl[FMath::Clamp(O.Reflections, 0, 2)]);
	SetCV(TEXT("r.VolumetricFog"), O.bVolumetricFog ? 1.f : 0.f);
	SetCV(TEXT("r.MaxAnisotropy"), Aniso[FMath::Clamp(O.Anisotropy, 0, 2)]);
	SetCV(TEXT("r.ScreenPercentage"), FMath::Clamp(O.ResolutionScale, 50.f, 100.f));
	// ベンチマーク・自動テストは限界の fps を測るので、垂直同期と上限を外す
	const bool bMeasureFps = bAutoTest || Phase == EJIPPhase::Benchmark;
	SetCV(TEXT("r.VSync"), (O.bVSync && !bMeasureFps) ? 1.f : 0.f);
	SetCV(TEXT("t.MaxFPS"), bMeasureFps ? 0.f : JIPOptions::FpsLimits[FMath::Clamp(O.FpsLimitIndex, 0, JIPOptions::NumFpsLimits - 1)]);

	if (Field)
	{
		int32 IV = 0;
		const bool bForcedDepth = FParse::Value(JIPLaunch::DebugArgs(), TEXT("ShellDepth="), IV); // 起動オプションがあればそちらを優先
		Field->DebugSetShadowLimits(O.CardShadowRange, 30000);
		if (FParse::Param(JIPLaunch::DebugArgs(), TEXT("JIPPileHide"))) { Field->DebugSetPileVisible(false); } // テスト用: 山のメッシュを隠す
		if (FParse::Param(JIPLaunch::DebugArgs(), TEXT("JIPNoCardShadows"))) { Field->DebugSetCardShadows(false); } // テスト用: カードの影を消す
		Field->SetCoverRange(O.CardRangeFront, O.CardRangeBack);
		Field->SetCardBudget(static_cast<int32>(O.MaxCards));
		if (!bForcedDepth) { Field->SetShellLayers(O.CardLayers); }
	}

#if JIP_DEBUG_TOOLS
	// テスト用: -JIPCVars=名前=値,名前=値 で任意の cvar を最後に上書きする (影の設定などを見比べる用)
	{
		FString CVarStr;
		if (FParse::Value(JIPLaunch::DebugArgs(), TEXT("JIPCVars="), CVarStr))
		{
			TArray<FString> Pairs;
			CVarStr.ParseIntoArray(Pairs, TEXT(","));
			for (const FString& Pair : Pairs)
			{
				FString Name, Val;
				if (Pair.Split(TEXT("="), &Name, &Val))
				{
					if (IConsoleVariable* CV = IConsoleManager::Get().FindConsoleVariable(*Name)) { CV->Set(*Val, ECVF_SetByConsole); }
					else { UE_LOG(LogJIP, Warning, TEXT("JIPCVars: unknown cvar %s"), *Name); }
				}
			}
		}
	}
#endif

	// ---- ウィンドウ (一度でも画面の設定を変えたときだけ。自動テストでは触らない) ----
	// その場では変えず、Tick で少し待ってから反映する。ボーダーレス全画面 (仮想フルスクリーン) は、モニターの解像度に合わせる
	if (bDisplay && O.bDisplayCustomized && !bAutoTest && GEngine)
	{
		WinPendingMode = FMath::Clamp(O.WindowMode, 0, 2);
		WinPendingRes = JIPOptions::Resolutions[FMath::Clamp(O.ResolutionIndex, 0, JIPOptions::NumResolutions - 1)];
		bWinPending = true;
		WinApplyDelay = 0.35f;
	}
}

void AJIPGameMode::ApplyWindowNow()
{
	bWinPending = false;
	if (!GEngine) { return; }
	if (UGameUserSettings* GUS = GEngine->GetGameUserSettings())
	{
		// 適用直前に画面を選び直す。UE は保存された ID を番号より優先する。
		int32 Monitor = INDEX_NONE;
		FString DisplayID;
		if (FSlateApplication::IsInitialized())
		{
			const UGameViewportClient* Client = GetWorld()->GetGameViewport();
			const FSceneViewport* Viewport = Client ? Client->GetGameViewport() : nullptr;
			const auto& Monitors = FSlateApplication::Get().GetCachedDisplayMetricsByRef().MonitorInfo;
			Monitor = Viewport ? Viewport->GetCurrentMonitorIndex() : INDEX_NONE;
			if (!Monitors.IsValidIndex(Monitor))
			{
				Monitor = Monitors.IndexOfByPredicate([](const FMonitorInfo& Info) { return Info.bIsPrimary; });
				if (Monitor == INDEX_NONE && !Monitors.IsEmpty()) { Monitor = 0; }
			}
			if (Monitors.IsValidIndex(Monitor)) { DisplayID = Monitors[Monitor].ID; }
		}
		const bool bSameDisplay = GUS->GetDisplayID() == DisplayID && GUS->GetDisplayIndex() == Monitor;
		GUS->SetDisplayProperties(DisplayID, Monitor);
		if (WinPendingMode == 1)
		{
			const FIntPoint Desktop = GUS->GetDesktopResolution();
			if (Desktop.X > 0 && Desktop.Y > 0) { WinPendingRes = Desktop; }
		}
		if (bSameDisplay && WinPendingMode == WinAppliedMode && WinPendingRes == WinAppliedRes) { return; }
		static const EWindowMode::Type Modes[3] = { EWindowMode::Windowed, EWindowMode::WindowedFullscreen, EWindowMode::Fullscreen };
		GUS->SetFullscreenMode(Modes[WinPendingMode]);
		GUS->SetScreenResolution(WinPendingRes);
		GUS->ApplyResolutionSettings(false);
		WinAppliedMode = WinPendingMode;
		WinAppliedRes = WinPendingRes;
	}
}

void AJIPGameMode::TogglePause()
{
	if (Phase == EJIPPhase::Playing) { Phase = EJIPPhase::Paused; }
	else if (Phase == EJIPPhase::Paused) { Phase = EJIPPhase::Playing; }
}

void AJIPGameMode::ResumeAfterResults()
{
	if (Phase != EJIPPhase::Results) { return; }
	Phase = EJIPPhase::Playing;
	if (Field && Field->GetStats().RemainingCards <= 0) { bPileEmptyAcknowledged = true; }
	RequestAutoSave();
}

void AJIPGameMode::EndRun()
{
	if (Phase != EJIPPhase::Playing && Phase != EJIPPhase::Paused) { return; }
	Phase = EJIPPhase::Results;
	SaveRecords(true);
	UploadRankings(true);
	if (bNoRunSave) { return; }
	if ((!bAutoTest || JIPLaunch::IsSaveTest()) && !JIPAutoSave::Delete()) { ShowDeleteFailure(); return; }
	ContinueSummary = JIPAutoSave::FSummary();
}

FString AJIPGameMode::GetRecordKey() const
{
	const int32 SizeIdx = JIPRanking::SizeIndexFromCards(Setup.TotalCards);
	const TCHAR* SizeTag = SizeIdx == 0 ? TEXT("/2M") : (SizeIdx == 2 ? TEXT("/200M") : TEXT(""));   // 標準の大きさは今までのキーのまま
	return FString::Printf(TEXT("%s/%s%s"), UTF8_TO_TCHAR(jip::GetStage(Setup.Stage).Name), UTF8_TO_TCHAR(jip::GetDifficulty(Setup.Difficulty).Name), SizeTag);
}

void AJIPGameMode::SaveRecords(bool bIncludeChips)
{
	if (!SaveData || !IsRanked()) { return; }
	FJIPRecord& R = SaveData->Records.FindOrAdd(GetRecordKey());
	if (SpeedRecord >= 0.f && (R.BestSpeedSeconds < 0.f || SpeedRecord < R.BestSpeedSeconds))
	{
		R.BestSpeedSeconds = GetSpeedRecordSeconds();
	}
	if (bIncludeChips)
	{
		if (ChipsCents > R.BestChipsCents || (ChipsCents == R.BestChipsCents && Elapsed < R.BestChipsPlaySeconds))
		{
			R.BestChipsCents = ChipsCents;
			R.BestChipsPlaySeconds = GetElapsedSeconds();
		}
	}
	SaveData->Save();
}

void AJIPGameMode::AddToast(const FString& Text, const FLinearColor& Color, float Seconds, bool bBig)
{
	FJIPToast T;
	T.Text = Text;
	T.Color = Color;
	T.TimeLeft = Seconds;
	T.bBig = bBig;
	Toasts.Add(T);
	if (Toasts.Num() > 6) { Toasts.RemoveAt(0); }
}

// ============================================================================
// ベンチマーク (M0: 表層に何枚まで出せるか)
// ============================================================================
void AJIPGameMode::ToggleBenchmark()
{
	if (Phase == EJIPPhase::Benchmark)
	{
		FinishBenchmark(false);
		return;
	}
	if (Phase != EJIPPhase::Playing || !Field) { return; }

	Phase = EJIPPhase::Benchmark;
	bBenchmarkUsed = true;
	ApplyOptions(false);   // 垂直同期・fps 上限を外す (終わったら戻す)
	BenchRows.Reset();
	BenchStep = 0;
	BenchTimer = 0.f;
	BenchStage = EBenchStage::Warmup;
	Field->bAutoAbsorb = false;
	Field->ClearLive();
	Field->SpawnSurfaceCards(BenchSteps[0], false);
	PlacePlayerForBenchmark();

	const FString Dir = FPaths::ProjectSavedDir() / TEXT("Benchmark");
	IFileManager::Get().MakeDirectory(*Dir, true);
	BenchCsvPath = Dir / FString::Printf(TEXT("bench_%s.csv"), *FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S")));
	AddToast(TEXT("Benchmark started. Hands off - press [B] to cancel."), FLinearColor(0.6f, 0.9f, 1.f), 4.f, true);
}

void AJIPGameMode::PlacePlayerForBenchmark()
{
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!Pawn || !Field) { return; }
	Pawn->SetActorLocation(StartLocation, false, nullptr, ETeleportType::TeleportPhysics);
	const FVector Target(0.f, 0.f, Field->GetPile().MaxTopZ() * 0.4f);
	PC->SetControlRotation((Target - (StartLocation + FVector(0.f, 0.f, 60.f))).Rotation());
}

void AJIPGameMode::ComputeFrameStats(const TArray<float>& Frames, float& OutFps, float& OutP95Ms)
{
	OutFps = 0.f;
	OutP95Ms = 0.f;
	if (Frames.Num() == 0) { return; }
	double Sum = 0.0;
	for (float F : Frames) { Sum += F; }
	OutFps = static_cast<float>(Frames.Num() / FMath::Max(Sum, 1e-6));
	TArray<float> Sorted = Frames;
	Sorted.Sort();
	OutP95Ms = Sorted[FMath::FloorToInt(0.95f * static_cast<float>(Sorted.Num() - 1))] * 1000.f;
}

void AJIPGameMode::TickBenchmark(float DeltaSeconds)
{
	if (!Field) { FinishBenchmark(false); return; }
	BenchTimer += DeltaSeconds;
	const FJIPFieldStats FStats = Field->GetStats();

	switch (BenchStage)
	{
	case EBenchStage::Warmup:
		if (BenchTimer >= 1.5f)
		{
			BenchStage = EBenchStage::MeasureStatic;
			BenchTimer = 0.f;
			BenchFrames.Reset();
			BenchCurrent = FJIPBenchRow();
			BenchCurrent.Cards = FStats.LiveCards;
		}
		break;

	case EBenchStage::MeasureStatic:
		BenchFrames.Add(DeltaSeconds);
		if (BenchTimer >= 3.f)
		{
			ComputeFrameStats(BenchFrames, BenchCurrent.StaticFps, BenchCurrent.StaticP95Ms);
			Field->StirAll(380.f);
			BenchStage = EBenchStage::Stir;
			BenchTimer = 0.f;
		}
		break;

	case EBenchStage::Stir:
		if (BenchTimer >= 0.5f)
		{
			BenchStage = EBenchStage::MeasureMoving;
			BenchTimer = 0.f;
			BenchStirTimer = 0.f;
			BenchFrames.Reset();
			BenchSimAcc = 0.0;
			BenchSyncAcc = 0.0;
		}
		break;

	case EBenchStage::MeasureMoving:
		BenchFrames.Add(DeltaSeconds);
		BenchSimAcc += FStats.SimMs;
		BenchSyncAcc += FStats.RenderSyncMs;
		BenchStirTimer += DeltaSeconds;
		if (BenchStirTimer >= 1.5f)
		{
			BenchStirTimer = 0.f;
			Field->StirAll(380.f);
		}
		if (BenchTimer >= 5.f)
		{
			ComputeFrameStats(BenchFrames, BenchCurrent.MovingFps, BenchCurrent.MovingP95Ms);
			BenchCurrent.SimMs = static_cast<float>(BenchSimAcc / FMath::Max(1, BenchFrames.Num()));
			BenchCurrent.SyncMs = static_cast<float>(BenchSyncAcc / FMath::Max(1, BenchFrames.Num()));
			BenchRows.Add(BenchCurrent);
			UE_LOG(LogJIP, Log, TEXT("Bench %d cards: static %.1f fps, moving %.1f fps (sim %.2f ms)"),
				BenchCurrent.Cards, BenchCurrent.StaticFps, BenchCurrent.MovingFps, BenchCurrent.SimMs);

			++BenchStep;
			if (BenchCurrent.MovingFps < 20.f || BenchStep >= NumBenchSteps)
			{
				FinishBenchmark(true);
				return;
			}
			Field->ClearLive();
			Field->SpawnSurfaceCards(BenchSteps[BenchStep], false);
			BenchStage = EBenchStage::Warmup;
			BenchTimer = 0.f;
		}
		break;

	default:
		break;
	}
}

void AJIPGameMode::FinishBenchmark(bool bCompleted)
{
	if (BenchRows.Num() > 0)
	{
		FVector2D ViewSize(0.0, 0.0);
		if (GEngine && GEngine->GameViewport)
		{
			GEngine->GameViewport->GetViewportSize(ViewSize);
		}
		FString Csv;
		Csv += TEXT("# Joker in the Pack - surface card benchmark (M0)\n");
		Csv += FString::Printf(TEXT("# GPU: %s\n"), *FPlatformMisc::GetPrimaryGPUBrand());
		Csv += FString::Printf(TEXT("# CPU: %s (%d threads)\n"), *FPlatformMisc::GetCPUBrand(), FPlatformMisc::NumberOfCoresIncludingHyperthreads());
		Csv += FString::Printf(TEXT("# Resolution: %.0fx%.0f\n"), ViewSize.X, ViewSize.Y);
		Csv += FString::Printf(TEXT("# Date: %s\n"), *FDateTime::Now().ToString());
		Csv += TEXT("cards,static_fps,static_p95_ms,moving_fps,moving_p95_ms,sim_ms,instance_sync_ms\n");
		for (const FJIPBenchRow& R : BenchRows)
		{
			Csv += FString::Printf(TEXT("%d,%.1f,%.2f,%.1f,%.2f,%.2f,%.2f\n"), R.Cards, R.StaticFps, R.StaticP95Ms, R.MovingFps, R.MovingP95Ms, R.SimMs, R.SyncMs);
		}
		FFileHelper::SaveStringToFile(Csv, *BenchCsvPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		UE_LOG(LogJIP, Log, TEXT("Benchmark saved: %s"), *BenchCsvPath);
	}

	BenchStage = EBenchStage::Idle;
	Phase = EJIPPhase::Playing;
	ApplyOptions(false);   // 垂直同期・fps 上限を設定に戻す
	if (Field)
	{
		Field->ClearLive();
		Field->RebuildShell();
		if (InitialSurfaceCards > 0) { Field->SpawnSurfaceCards(InitialSurfaceCards, false); }
		Field->bAutoAbsorb = true;
	}
	AddToast(bCompleted ? TEXT("Benchmark finished. Results are in Saved/Benchmark (F3 to view).") : TEXT("Benchmark cancelled."),
		FLinearColor(0.6f, 0.9f, 1.f), 6.f, true);
	AddToast(TEXT("This run is now unranked."), FLinearColor(1.f, 0.5f, 0.4f), 6.f);
}

FString AJIPGameMode::GetBenchStatus() const
{
	if (Phase != EJIPPhase::Benchmark) { return FString(); }
	const TCHAR* StageName = TEXT("");
	switch (BenchStage)
	{
	case EBenchStage::Warmup: StageName = TEXT("warming up"); break;
	case EBenchStage::MeasureStatic: StageName = TEXT("measuring (resting)"); break;
	case EBenchStage::Stir: StageName = TEXT("stirring"); break;
	case EBenchStage::MeasureMoving: StageName = TEXT("measuring (all moving)"); break;
	default: break;
	}
	return FString::Printf(TEXT("BENCHMARK  step %d/%d  %s cards  -  %s  %.1fs"),
		BenchStep + 1, NumBenchSteps, *FText::AsNumber(BenchSteps[FMath::Min(BenchStep, NumBenchSteps - 1)]).ToString(), StageName, BenchTimer);
}

// ============================================================================
// 自動テスト
// ============================================================================
void AJIPGameMode::AutoTestShot(const FString& Name)
{
	const FString Path = FPaths::ProjectSavedDir() / TEXT("AutoTest") / (Name + TEXT(".png"));
	FScreenshotRequest::RequestScreenshot(Path, true, false);
	UE_LOG(LogJIP, Log, TEXT("AutoTest screenshot: %s"), *Path);
}

void AJIPGameMode::AutoTestLogState(const TCHAR* Label)
{
	const FJIPFieldStats St = Field ? Field->GetStats(true) : FJIPFieldStats();
	const float Fps = AutoTestFrames > 0 ? static_cast<float>(AutoTestFrames / FMath::Max(AutoTestFpsAcc, 1e-6)) : 0.f;
	const FString Line = FString::Printf(TEXT("AutoTest [%s] t=%.1f fps=%.1f live=%d awake=%d remaining=%lld sim=%.2fms sync=%.2fms shell=%.2fms(+%d) near=%d bare=%d thin=%d picks=%d popped=%d stack=%d held=%d chips=%lld jokers=%d/%d phase=%d"),
		Label, AutoTestTime, Fps, St.LiveCards, St.AwakeCards, static_cast<long long>(St.RemainingCards), St.SimMs, St.RenderSyncMs, St.ShellMs, St.ShellSpawned, St.NearSubs, St.NearBare, St.NearThin, St.Picks, St.PickPops,
		static_cast<int32>(Stack.Cards().size()), static_cast<int32>(Held.size()), static_cast<long long>(ChipsCents),
		FoundJokers.Num(), GetJokersTotal(), static_cast<int32>(Phase));
	UE_LOG(LogJIP, Log, TEXT("%s"), *Line);
	AutoTestReport += Line + TEXT("\n");
	if (Field) { AutoTestReport += Field->ConsumeProfReport(); AutoTestReport += Field->DebugClassifyLive(); }
	if (Field) { AutoTestReport += FString::Printf(TEXT("  grid_errors=%d\n"),Field->GridValidate()); }
	if (AutoTestFrames > 0)
	{
		const double N = static_cast<double>(AutoTestFrames);
		AutoTestReport += FString::Printf(TEXT("  frame: game=%.1fms render=%.1fms gpu=%.1fms\n"), AutoTestGameMs / N, AutoTestRenderMs / N, AutoTestGpuMs / N);
	}
	AutoTestGameMs = AutoTestRenderMs = AutoTestGpuMs = 0.0;
	if (!AutoTestReport.Contains(TEXT("Sounds loaded")))
	{
		AutoTestReport += FString::Printf(TEXT("Sounds loaded: %d / %d\n"), JIPAudio::CountAvailable(), static_cast<int32>(EJIPSound::Count));
	}
	AutoTestFpsAcc = 0.0;
	AutoTestFrames = 0;
}

void AJIPGameMode::TickAutoTest(float DeltaSeconds)
{
	AutoTestTime += DeltaSeconds;
	AutoTestFpsAcc += DeltaSeconds;
	++AutoTestFrames;
	AutoTestGameMs += FPlatformTime::ToMilliseconds(GGameThreadTime);
	AutoTestRenderMs += FPlatformTime::ToMilliseconds(GRenderThreadTime);
	AutoTestGpuMs += FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());

	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	AJIPCharacter* Ch = PC ? Cast<AJIPCharacter>(PC->GetPawn()) : nullptr;
	if (!PC || !Ch || !Field) { return; }

	if (FParse::Param(FCommandLine::Get(), TEXT("JIPShowcase"))) { TickShowcase(DeltaSeconds, PC, Ch); return; }
	if (FParse::Param(FCommandLine::Get(), TEXT("JIPBuildTest"))) { TickBuildTest(DeltaSeconds, PC, Ch); return; }
	if (FParse::Param(FCommandLine::Get(), TEXT("JIPSmoothTest"))) { TickSmoothTest(DeltaSeconds, PC, Ch); return; }
	if (FParse::Param(FCommandLine::Get(), TEXT("JIPOverlapTest"))) { TickOverlapTest(DeltaSeconds, PC, Ch); return; }
	if (FParse::Param(FCommandLine::Get(), TEXT("JIPStoreShots"))) { TickStoreShots(DeltaSeconds, PC, Ch); return; }
	if (FParse::Param(FCommandLine::Get(), TEXT("JIPToolShots")))
	{
		// ブロアーを手に持って吹き、風・反動・画面の文字を撮影する (-JIPHudScale= で HUD の大きさも変えられる)
		const float T = AutoTestTime;
		const FVector Ctr = Field->GetFieldBounds().GetCenter();
		if (MenuShotStep == 0)
		{
			float HudScale = 1.f;
			if (SaveData && FParse::Value(FCommandLine::Get(), TEXT("JIPHudScale="), HudScale)) { SaveData->Options.HudScale = HudScale; }
			ChipsCents = 500000000;
			for (int32 I = 0; I < 3; ++I) { TryBuySkill(jip::ESkill::LeafBlower); }
			TryBuySkill(jip::ESkill::BatPlush);
			MissionIndex = NumMissions();
			Ch->SelectHotbar(AJIPCharacter::SlotBlower);
			MenuShotStep = 1;
		}
		FRotator Look = (Ctr - Ch->GetViewLocation()).Rotation();
		Look.Pitch = -22.f;
		if (T > 16.f && T < 21.5f) { Look.Yaw += 12.f * FMath::Sin(3.f * (T - 16.f)); }   // 持ったまま見回す (チラつきの確認。連写 burst_*)
		PC->SetControlRotation(Look);
		if (T < 6.f) { Ch->AddMovementInput((Ctr - Ch->GetActorLocation()).GetSafeNormal2D(), 1.f); }
		if (T > 6.5f && (T < 10.f || (T > 14.5f && T < 15.5f))) { Ch->UseHeld(DeltaSeconds, false); }
		if (FParse::Param(FCommandLine::Get(), TEXT("JIPSeerRange")))
		{
			// 山の上のジョーカーから 1m と 2m の間に立って、The Seer の有無で反応が変わるかを確かめる (seer_0 = なし、seer_1 = あり)
			static FVector Joker;
			float Dist = 0.f;
			if (T < 7.f) { return; }
			if (MenuShotStep == 1) { SpawnTestJoker(); MenuShotStep = 2; }
			if (T < 9.f) { return; }
			if (MenuShotStep == 2)
			{
				Field->FindNearestJoker(Ch->GetActorLocation(), 1.0e7f, Joker, Dist);
				MenuShotStep = 3;
			}
			const bool bSeer = T >= 12.f;
			Buffs = jip::ComputeBuffs(bSeer ? std::vector<int>{ 9 } : std::vector<int>{});
			Ch->SelectHotbar(bSeer ? AJIPCharacter::SlotBlower : AJIPCharacter::SlotBat);
			Look.Pitch = -30.f;
			PC->SetControlRotation(Look);
			if (MenuShotStep == 3 || (MenuShotStep == 4 && bSeer)) { ++MenuShotStep; }
			{
				// 山は急でずり落ちるので、毎コマ同じ場所に置き直す
				const FVector Ahead = FRotator(0.f, Look.Yaw, 0.f).RotateVector(FVector(40., -30., 0.));
				Ch->SetActorLocation(FVector(Joker.X - Ahead.X, Joker.Y - Ahead.Y, Field->GetGroundHeight(Joker.X - Ahead.X, Joker.Y - Ahead.Y) + 160.f), false, nullptr, ETeleportType::TeleportPhysics);
			}
			const int32 Want = bSeer ? 5 : 4;
			if (T >= (bSeer ? 14.f : 11.f) && MenuShotStep == Want && !(bSeer && MenuShotStep > 5))
			{
				static int32 Done = 0;
				if (Done == (bSeer ? 1 : 0))
				{
					++Done;
					const bool bIn = Field->FindNearestJoker(Ch->GetViewLocation(), Skills.BatRange() + Buffs.BatRange + 60.f, Joker, Dist);
					AutoTestReport += FString::Printf(TEXT("seer=%d range=%.0f eye_to_joker=%.0f found=%d signal=%.2f\n"), bSeer, Skills.BatRange() + Buffs.BatRange, Dist, bIn, Ch->GetBatSignal01());
					AutoTestShot(FString::Printf(TEXT("seer_%d"), bSeer));
				}
			}
			if (T >= 15.f && MenuShotStep < 99) { MenuShotStep = 99; AutoTestLogState(TEXT("end")); AutoTestFinish(); }
			return;
		}
		if (FParse::Param(FCommandLine::Get(), TEXT("JIPGlowShots")))
		{
			// コウモリの光り方を、ジョーカーの近さごとに撮る (gl_<fly|hand>_<近さ%>_<コマ>)
			static const float Part[] = { 0.f, 0.05f, 0.4f, 0.9f };
			const int32 K = FMath::FloorToInt((T - 7.f) / 1.2f);
			if (T < 7.f || K >= 8) { if (K >= 8 && MenuShotStep < 99) { MenuShotStep = 99; AutoTestFinish(); } return; }
			const bool bFly = K < 4;
			Buffs.BatAlways = bFly;
			Ch->SelectHotbar(bFly ? AJIPCharacter::SlotBlower : AJIPCharacter::SlotBat);
			Ch->TestBatSignal = Part[K % 4];
			const float In = T - 7.f - 1.2f * K;
			static int32 Last = -1;
			const int32 Frame = In < 0.6f ? -1 : FMath::FloorToInt((In - 0.6f) / 0.15f);
			if (Frame >= 0 && Last != K * 10 + Frame) { Last = K * 10 + Frame; AutoTestShot(FString::Printf(TEXT("gl_%s_%d_%d"), bFly ? TEXT("fly") : TEXT("hand"), FMath::RoundToInt(Part[K % 4] * 100.f), Frame)); }
			return;
		}
		if (FParse::Param(FCommandLine::Get(), TEXT("JIPBlowShots")))
		{
			// ブロアーの風だけを連写する (blow_*)
			if (MenuShotStep < 31 && T >= 6.6f + 0.09f * MenuShotStep) { AutoTestShot(FString::Printf(TEXT("blow_%02d"), MenuShotStep - 1)); ++MenuShotStep; }
			if (MenuShotStep >= 31 && MenuShotStep < 99) { MenuShotStep = 99; AutoTestFinish(); }
			return;
		}
		// 続けて、コウモリ (5, 6) と掃除機 (7, 8)
		if (T > 10.f && T < 21.f) { Ch->SelectHotbar(T < 13.f || T > 15.6f ? AJIPCharacter::SlotBat : AJIPCharacter::SlotVacuum); }
		const float ShotAt[] = { 6.2f, 7.2f, 8.4f, 9.6f, 11.2f, 12.8f, 14.2f, 15.4f };
		if (MenuShotStep <= 8 && T >= ShotAt[MenuShotStep - 1]) { AutoTestShot(FString::Printf(TEXT("tool_%d"), MenuShotStep)); ++MenuShotStep; }
		if (MenuShotStep >= 9 && MenuShotStep < 21 && T >= 17.f + 0.12f * (MenuShotStep - 9)) { AutoTestShot(FString::Printf(TEXT("burst_%02d"), MenuShotStep - 9)); ++MenuShotStep; }
		// ジョーカーのすぐ上へ移って、目が光り耳が向くところ (glow_*)
		if (MenuShotStep >= 21 && MenuShotStep < 30 && T >= 19.f)
		{
			FVector Joker;
			float Dist = 0.f;
			if (MenuShotStep == 21)
			{
				ChipsCents = 500000000000;
				for (int32 I = 0; I < 5; ++I) { TryBuySkill(jip::ESkill::BatRange); }
				TryBuySkill(jip::ESkill::BatEars);
				if (Field->FindNearestJoker(Ch->GetActorLocation(), 1.0e7f, Joker, Dist)) { Ch->SetActorLocation(Joker + FVector(-50.f, 30.f, 60.f), false, nullptr, ETeleportType::TeleportPhysics); }
				++MenuShotStep;
			}
			else if (T >= 19.8f + 0.15f * (MenuShotStep - 22)) { AutoTestShot(FString::Printf(TEXT("glow_%d"), MenuShotStep - 22)); ++MenuShotStep; }
		}
		// The Seer: 道具を持ったまま、横をコウモリが飛ぶ (fly_*)
		if (MenuShotStep == 30 && T >= 21.5f) { Buffs.BatAlways = true; Ch->SelectHotbar(AJIPCharacter::SlotBlower); ++MenuShotStep; }
		if (MenuShotStep >= 31 && MenuShotStep < 45 && T >= 22.5f + 0.08f * (MenuShotStep - 31)) { AutoTestShot(FString::Printf(TEXT("fly_%d"), MenuShotStep - 31)); ++MenuShotStep; }
		if (MenuShotStep == 45 && T >= 24.5f) { Ch->SelectHotbar(AJIPCharacter::SlotBat); ++MenuShotStep; }
		if (MenuShotStep == 46 && T >= 25.5f) { AutoTestShot(TEXT("fly_bat")); ++MenuShotStep; }
		if (T >= 26.5f && MenuShotStep < 99) { MenuShotStep = 99; AutoTestLogState(TEXT("end")); AutoTestFinish(); }
		return;
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("JIPMenuShots"))) { TickMenuShots(DeltaSeconds); return; }
	if (JIPLaunch::IsSaveTest() || FParse::Param(FCommandLine::Get(), TEXT("JIPCollectTest"))) { TickSaveTest(DeltaSeconds); return; }
	if (FParse::Param(FCommandLine::Get(), TEXT("JIPOptShots")))
	{
		// 設定の全タブを順に撮影する
		MenuShotTime += DeltaSeconds;
		AJIPHUD* Hud = Cast<AJIPHUD>(PC->GetHUD());
		if (!Hud) { return; }
		if (MenuShotStep == 0 && MenuShotTime >= 3.f) { ToggleOptions(); MenuShotStep = 1; MenuShotTime = 0.f; }
		else if (MenuShotStep >= 1 && MenuShotStep <= 9 && MenuShotTime >= 1.5f)
		{
			AutoTestShot(FString::Printf(TEXT("opt_%d"), MenuShotStep));
			Hud->OptionsTab(1);
			++MenuShotStep;
			MenuShotTime = 0.f;
		}
		else if (MenuShotStep == 10 && MenuShotTime >= 1.5f) { AutoTestFinish(); ++MenuShotStep; }
		return;
	}

	auto LookAt = [PC, Ch](const FVector& Target)
	{
		PC->SetControlRotation((Target - Ch->GetViewLocation()).Rotation());
	};
	// テスト用 (-JIPTreeIntroTest): 手札4枚を開放する演出を撮影する
	if (FParse::Param(FCommandLine::Get(), TEXT("JIPTreeIntroTest")))
	{
		static int32 St = 0;
		static float T0 = 0.f;
		if (St == 0 && AutoTestTime > 3.f) { ChipsCents = 100000; ToggleTree(); St = 1; T0 = AutoTestTime; }
		else if (St == 1 && AutoTestTime > T0 + 1.5f) { AutoTestShot(TEXT("tree_0_lone")); St = 2; T0 = AutoTestTime; }
		else if (St == 2 && AutoTestTime > T0 + 1.f) { TryBuySkill(jip::ESkill::Stack4); St = 3; T0 = AutoTestTime; }
		else if (St == 3 && AutoTestTime > T0 + 0.35f) { AutoTestShot(TEXT("tree_1_fly")); St = 4; T0 = AutoTestTime; }
		else if (St == 4 && AutoTestTime > T0 + 0.8f) { AutoTestShot(TEXT("tree_2_wipe")); St = 5; T0 = AutoTestTime; }
		else if (St == 5 && AutoTestTime > T0 + 0.9f) { AutoTestShot(TEXT("tree_3_wipe2")); St = 6; T0 = AutoTestTime; }
		else if (St == 6 && AutoTestTime > T0 + 2.6f) { AutoTestShot(TEXT("tree_4_done")); St = 7; T0 = AutoTestTime; }
		else if (St == 7 && AutoTestTime > T0 + 1.f) { AutoTestFinish(); St = 8; }
		return;
	}
	// テスト用 (-JIPInspectTest): スロットマシンの前で、回るカードと拡大表示を撮影する
	if (FParse::Param(FCommandLine::Get(), TEXT("JIPInspectTest")) && Environment && Environment->GetCabinets().Num() > 3)
	{
		static int32 St = 0;
		static float T0 = 0.f;
		const FVector Cab = Environment->GetCabinets()[1];
		if (St == 0 && AutoTestTime > 3.f)
		{
			FoundJokers = { 4, 10, 6, 9, 1 };
			Environment->SetJokerDisplay(FoundJokers, Field);
			Ch->SetActorLocation(Cab + FVector(-330.f, 40.f, -20.f), false, nullptr, ETeleportType::TeleportPhysics);
			St = 1; T0 = AutoTestTime;
		}
		else if (St >= 1) { LookAt(Cab + FVector(-40.f, 0.f, 0.f)); }
		if (St == 1 && AutoTestTime > T0 + 2.f) { AutoTestShot(TEXT("insp_1_cabinet")); St = 2; T0 = AutoTestTime; }
		else if (St == 2 && AutoTestTime > T0 + 1.2f) { AutoTestShot(TEXT("insp_1b_cabinet")); St = 3; T0 = AutoTestTime; }
		else if (St == 3 && AutoTestTime > T0 + 0.5f) { TryInspectJokerInView(Ch->GetViewLocation(), Ch->GetViewDirection()); St = 4; T0 = AutoTestTime; }
		else if (St == 4 && AutoTestTime > T0 + 2.f) { AutoTestLogState(TEXT("inspect_open")); AutoTestShot(TEXT("insp_2_open")); St = 5; T0 = AutoTestTime; }
		else if (St == 5 && AutoTestTime > T0 + 1.f) { InspectStep(1); St = 6; T0 = AutoTestTime; }
		else if (St == 6 && AutoTestTime > T0 + 1.5f) { AutoTestShot(TEXT("insp_3_next")); St = 7; T0 = AutoTestTime; }
		else if (St == 7 && AutoTestTime > T0 + 1.f) { AutoTestFinish(); St = 8; }
		return;
	}
	const float EdgeX = PileCfg.OriginX + static_cast<float>(PileCfg.CellsX) * PileCfg.CellSize * 0.2f;

	switch (AutoTestStep)
	{
	case 0: // 起動直後の全景
		if (AutoTestTime > 4.f)
		{
			{
				const FJIPOptions& OO = GetOptions();
				AutoTestReport += FString::Printf(TEXT("Options in use: preset=%d shadows=%d cardShadowRange=%.0f layers=%d maxCards=%.0f rangeFront=%.0f rangeBack=%.0f GI=%d refl=%d fog=%d\n"),
					OO.QualityPreset, OO.ShadowQuality, OO.CardShadowRange, OO.CardLayers, OO.MaxCards, OO.CardRangeFront, OO.CardRangeBack, OO.GlobalIllumination, OO.Reflections, OO.bVolumetricFog ? 1 : 0);
			}
			AutoTestLogState(TEXT("start"));
			AutoTestShot(TEXT("01_start_overview"));
			if (FParse::Param(FCommandLine::Get(), TEXT("JIPJokerTest"))) { SpawnTestJoker(); }   // テスト用: ジョーカーの目印の確認
			++AutoTestStep;
		}
		break;
	case 1: // 山の近くへ
		if (AutoTestTime > 5.f)
		{
			if (FParse::Param(FCommandLine::Get(), TEXT("JIPBlowSkirt")))
			{
				// 山のすそ野 (薄い所) で掘る: 掘り抜いて床が見えるかを調べる
				float SX = PileCfg.OriginX;
				while (SX < 0.f && Field->GetGroundHeight(SX, 0.f) < 14.f) { SX += 10.f; }
				float SkirtDist = 110.f; // -JIPSkirtDist=cm: 山の縁から離れる距離 (小さいと足元に近い所を掘る)
				FParse::Value(FCommandLine::Get(), TEXT("JIPSkirtDist="), SkirtDist);
				const float G0 = Field->GetGroundHeight(SX - SkirtDist, 0.f);
				Ch->SetActorLocation(FVector(SX - SkirtDist, 0.f, G0 + 100.f), false, nullptr, ETeleportType::TeleportPhysics);
				LookAt(FVector(SX + 30.f, 0.f, Field->GetGroundHeight(SX + 30.f, 0.f)));
				++AutoTestStep;
				break;
			}
			const float Ground = Field->GetGroundHeight(EdgeX, 0.f);
			Ch->SetActorLocation(FVector(EdgeX, 0.f, Ground + 100.f), false, nullptr, ETeleportType::TeleportPhysics);
			LookAt(FVector(EdgeX + 150.f, 0.f, Field->GetGroundHeight(EdgeX + 150.f, 0.f)));
			++AutoTestStep;
		}
		break;
	case 2:
		if (AutoTestTime > 7.f)
		{
			AutoTestLogState(TEXT("close"));
			AutoTestShot(TEXT("02_close_surface"));
			++AutoTestStep;
		}
		break;
	case 3: // カードブロワーで掘る (4秒)
		Ch->SelectHotbar(AJIPCharacter::SlotBlower);
		Ch->UseHeld(DeltaSeconds, false);
		if (FParse::Param(FCommandLine::Get(), TEXT("JIPBlowDiag")))
		{
			// 掘っている最中の「未描画の穴」を調べる: 視線を左右に振りながら 8 秒掘り続け、0.5 秒ごとに状態と画像を残す
			float BlowSecs = 8.f;
			FParse::Value(FCommandLine::Get(), TEXT("JIPBlowSecs="), BlowSecs);
			const bool bSweep = !FParse::Param(FCommandLine::Get(), TEXT("JIPBlowStill")); // -JIPBlowStill: 同じ点を掘り続ける
			const float T = AutoTestTime - 7.f;
			if (FParse::Param(FCommandLine::Get(), TEXT("JIPTunnel")))
			{
				// -JIPTunnel: 前へ歩きながら、斜め下を掘り続ける (トンネルを掘り進める遊び方)
				FRotator TR = PC->GetControlRotation();
				float TunnelSpeed = 0.06f;
				FParse::Value(FCommandLine::Get(), TEXT("JIPTunnelSpeed="), TunnelSpeed);
				float TunnelPitch = -20.f;
				FParse::Value(FCommandLine::Get(), TEXT("JIPTunnelPitch="), TunnelPitch); // 視線の上下 (度。-8 なら床に近い所を水平に近く吹く)
				TR.Pitch = TunnelPitch;
				PC->SetControlRotation(TR);
				Ch->AddMovementInput(FRotationMatrix(FRotator(0.f, TR.Yaw, 0.f)).GetUnitAxis(EAxis::X), TunnelSpeed); // ゆっくり (トンネルを掘り進める速さ)
			}
			{
				float FixedPitch = 999.f; // -JIPBlowPitch=度: 視線の上下を固定 (-55 なら足元近くを真下に近く吹く)
				if (FParse::Value(FCommandLine::Get(), TEXT("JIPBlowPitch="), FixedPitch) && !FParse::Param(FCommandLine::Get(), TEXT("JIPTunnel")))
				{
					FRotator PR = PC->GetControlRotation();
					PR.Pitch = FixedPitch;
					PC->SetControlRotation(PR);
				}
			}
			if (bSweep)
			{
				// -JIPBlowSweepRate=N: 視点を振る速さの倍率 (3 = 速く振る。ピッチも上下に動かして、近くと遠くを掘る)
				float Rate = 1.f;
				FParse::Value(FCommandLine::Get(), TEXT("JIPBlowSweepRate="), Rate);
				FRotator R = PC->GetControlRotation();
				R.Yaw += 55.f * Rate * DeltaSeconds * FMath::Cos(T * 1.2f * Rate);
				if (Rate > 1.5f) { R.Pitch = -38.f + 18.f * FMath::Sin(T * 2.3f * Rate); }
				PC->SetControlRotation(R);
			}
			float SlotLen = BlowSecs > 10.f ? 2.f : 0.5f;
			FParse::Value(FCommandLine::Get(), TEXT("JIPBlowSlot="), SlotLen);
			const int32 Slot = FMath::FloorToInt(T / SlotLen);
			if (Slot >= 1 && Slot > BlowDiagLastSlot && T <= BlowSecs + 0.1f)
			{
				BlowDiagLastSlot = Slot;
				AutoTestLogState(*FString::Printf(TEXT("blow_%d"), Slot));
				if (Slot == 3 && FParse::Param(FCommandLine::Get(), TEXT("JIPProfileGPU")) && GEngine) { GEngine->Exec(GetWorld(), TEXT("ProfileGPU")); } // 掘っている最中の GPU の内訳
				AutoTestReport += FString::Printf(TEXT("  player=(%.0f, %.0f, %.0f)\n"), Ch->GetActorLocation().X, Ch->GetActorLocation().Y, Ch->GetActorLocation().Z);
				AutoTestShot(FString::Printf(TEXT("03_blow_%02d"), Slot));
			}
			if (T > BlowSecs + 0.5f) { ++AutoTestStep; }
			break;
		}
		if (AutoTestTime > 9.f && AutoTestTime - DeltaSeconds <= 9.f)
		{
			AutoTestShot(TEXT("03_digging"));
		}
		if (AutoTestTime > 11.f)
		{
			AutoTestLogState(TEXT("after_dig"));
			++AutoTestStep;
		}
		break;
	case 4: // 拾う (少しずつ視線を振りながら)
	{
		FRotator R = PC->GetControlRotation();
		R.Yaw += 25.f * DeltaSeconds * FMath::Sin(AutoTestTime * 1.3f);
		PC->SetControlRotation(R);
		if (Ch->GetAimedCard() != INDEX_NONE && AutoTestPicks < 40)
		{
			Ch->PickAimed();
			++AutoTestPicks;
		}
		if (AutoTestTime > 15.f)
		{
			AutoTestLogState(TEXT("after_pick"));
			if (Field) { AutoTestReport += Field->PickDiag; }
			// 投げる: 右手の手札を2枚投げる。残り枚数は変わらないはず
			{
				const int64 RemainBefore = GetRemainingCards();
				const int32 StackBefore = static_cast<int32>(Stack.Cards().size());
				Ch->SelectHotbar(AJIPCharacter::SlotThrow);
				Ch->UseHeld(DeltaSeconds, true);
				Ch->UseHeld(DeltaSeconds, true);
				AutoTestReport += FString::Printf(TEXT("Throw: stack %d -> %d, remaining %lld -> %lld\n"), StackBefore, static_cast<int32>(Stack.Cards().size()),
					static_cast<long long>(RemainBefore), static_cast<long long>(GetRemainingCards()));
			}
			AutoTestShot(TEXT("04_after_pick_hud"));
			++AutoTestStep;
		}
		break;
	}
	case 5: // ディスカードトレイで売る
		if (AutoTestTime > 16.f)
		{
			if (Tray)
			{
				const FVector T = Tray->GetActorLocation();
				Ch->SetActorLocation(T + FVector(120.f, 0.f, 100.f), false, nullptr, ETeleportType::TeleportPhysics);
				LookAt(T + FVector(0.f, 0.f, 90.f));
			}
			++AutoTestStep;
		}
		break;
	case 6:
		if (AutoTestTime > 17.5f)
		{
			SellHeldAtTray(Ch->GetActorLocation());
			AutoTestLogState(TEXT("after_sell"));
			AutoTestShot(TEXT("05_tray_sell"));
			++AutoTestStep;
		}
		break;
	case 7: // ジョーカーの近くでコウモリ
		if (AutoTestTime > 17.85f && AutoTestTime - DeltaSeconds <= 17.85f)
		{
			AutoTestShot(TEXT("05b_tray_flow"));
		}
		if (AutoTestTime > 18.1f && AutoTestTime - DeltaSeconds <= 18.1f)
		{
			ToggleTree(); // スキルツリー画面
		}
		if (AutoTestTime > 18.4f && AutoTestTime - DeltaSeconds <= 18.4f)
		{
			AutoTestShot(TEXT("05c_skill_tree"));
		}
		if (AutoTestTime > 18.7f && AutoTestTime - DeltaSeconds <= 18.7f)
			{
				ToggleTree();
			}
		// オプション画面 (T) の確認: 画面 → 色合い → 描画の順に撮る
		if (AutoTestTime > 18.8f && AutoTestTime - DeltaSeconds <= 18.8f) { ToggleOptions(); }
		if (AutoTestTime > 18.95f && AutoTestTime - DeltaSeconds <= 18.95f) { AutoTestShot(TEXT("05d_options_display")); }
		if (AutoTestTime > 19.0f && AutoTestTime - DeltaSeconds <= 19.0f) { if (AJIPHUD* H = Cast<AJIPHUD>(PC->GetHUD())) { H->OptionsTab(1); } }
		if (AutoTestTime > 19.15f && AutoTestTime - DeltaSeconds <= 19.15f) { AutoTestShot(TEXT("05e_options_color")); }
		if (AutoTestTime > 19.17f && AutoTestTime - DeltaSeconds <= 19.17f)
		{
			// 左右キー相当: 色合いタブの 1 番目 (明るさ) を 1 段上げて、設定に反映されるか確かめる
			if (AJIPHUD* H = Cast<AJIPHUD>(PC->GetHUD()))
			{
				const float B0 = GetOptions().Brightness;
				H->OptionsChange(1);
				const float B1 = GetOptions().Brightness;
				H->OptionsChange(-1); // 元に戻す
				H->OptionsResetTab(); // 「初期値に戻す」も確かめる (色合いタブ)
				AutoTestReport += FString::Printf(TEXT("Options: after reset tab -> brightness %.2f, warmth %.0f\n"), GetOptions().Brightness, GetOptions().Warmth);
				AutoTestReport += FString::Printf(TEXT("Options: brightness %.2f -> %.2f (tab=Color, first row, +1 step)\n"),B0, B1);
			}
		}
		if (AutoTestTime > 19.2f && AutoTestTime - DeltaSeconds <= 19.2f) { if (AJIPHUD* H = Cast<AJIPHUD>(PC->GetHUD())) { H->OptionsTab(1); } }
		if (AutoTestTime > 19.35f && AutoTestTime - DeltaSeconds <= 19.35f) { AutoTestShot(TEXT("05f_options_graphics")); }
		if (AutoTestTime > 19.45f && AutoTestTime - DeltaSeconds <= 19.45f) { ToggleOptions(); }
		if (AutoTestTime > 19.6f)
		{
			Ch->SelectHotbar(AJIPCharacter::SlotBlower);
			if (Field->GetPile().Jokers().size() > 0)
			{
				const jip::JokerSlot& J = Field->GetPile().Jokers()[0];
				const float Top = Field->GetGroundHeight(J.X, J.Y);
				UE_LOG(LogJIP, Log, TEXT("AutoTest joker0 id=%d at (%.0f, %.0f, %.0f) surface=%.0f"), J.JokerId, J.X, J.Y, J.Z, Top);
				Ch->SetActorLocation(FVector(J.X - 60.f, J.Y, Top + 100.f), false, nullptr, ETeleportType::TeleportPhysics);
				LookAt(FVector(J.X, J.Y, Top));
			}
			++AutoTestStep;
		}
		break;
	case 8: // カードブロワーで掘り進め
		if (FParse::Param(FCommandLine::Get(), TEXT("JIPQuick"))) { AutoTestFinish(); ++AutoTestStep; break; } // 色合いなどの見た目の確認だけで終える、最後はコウモリに持ち替える
		if (AutoTestTime > 26.f) { Ch->SelectHotbar(AJIPCharacter::SlotBat); }
		else { Ch->UseHeld(DeltaSeconds, false); }
		if (AutoTestTime > 27.f)
		{
			AutoTestLogState(TEXT("joker_dig"));
			AutoTestShot(TEXT("06_joker_dig_bat"));
			// 走るテストは山のすそ野 (登れる傾き) で、山の周りをまわるように走る
			float SkirtX = PileCfg.OriginX;
			while (SkirtX < 0.f && Field->GetGroundHeight(SkirtX, 0.f) < 30.f) { SkirtX += 10.f; }
			AutoTestSkirtRadius = FMath::Abs(SkirtX) + 30.f;
			Ch->SetActorLocation(FVector(-AutoTestSkirtRadius, 0.f, Field->GetGroundHeight(-AutoTestSkirtRadius, 0.f) + 100.f), false, nullptr, ETeleportType::TeleportPhysics);
			++AutoTestStep;
		}
		break;
	case 9: // 山の上を走る (足元のカードが散る → すき間がすぐ埋まるか)
	{
		// 山のすそ野を円を描くように走る (半径を保つように少し内側へ寄せる)
		const FVector Pos = Ch->GetActorLocation();
		const FVector Radial = FVector(Pos.X, Pos.Y, 0.f).GetSafeNormal();
		const float Rad = static_cast<float>(FVector(Pos.X, Pos.Y, 0.f).Size());
		const FVector Tangent(-Radial.Y, Radial.X, 0.f);
		const FVector Dir = (Tangent - Radial * FMath::Clamp((Rad - AutoTestSkirtRadius) / 60.f, -1.f, 1.f)).GetSafeNormal();
		PC->SetControlRotation(FRotator(-30.f, Dir.Rotation().Yaw, 0.f));
		Ch->SetSprintHeld(true);
		Ch->AddMovementInput(Dir, 1.f);
		if (AutoTestTime > 29.5f && AutoTestTime - DeltaSeconds <= 29.5f)
		{
			AutoTestShot(TEXT("06a_sprinting"));
		}
		if (AutoTestTime > 31.f)
		{
			Ch->SetSprintHeld(false);
			{
				// 振り返って走ってきた跡を見る
				const FVector P2 = Ch->GetActorLocation();
				const FVector R2 = FVector(P2.X, P2.Y, 0.f).GetSafeNormal();
				PC->SetControlRotation(FRotator(-25.f, FVector(R2.Y, -R2.X, 0.f).Rotation().Yaw, 0.f));
			}
			++AutoTestStep;
		}
		break;
	}
	case 10: // 振り返って歩いた跡を見る
		if (AutoTestTime > 31.2f && AutoTestTime - DeltaSeconds <= 31.2f)
		{
			AutoTestShot(TEXT("06b_walk_trail_fresh"));
		}
		if (AutoTestTime > 33.5f)
		{
			AutoTestLogState(TEXT("after_walk"));
			if (FParse::Param(FCommandLine::Get(), TEXT("JIPProfileGPU")) && GEngine) { GEngine->Exec(GetWorld(), TEXT("ProfileGPU")); } // GPU の内訳をログへ
			AutoTestShot(TEXT("06c_walk_trail_later"));
			++AutoTestStep;
		}
		break;
	case 11: // 業務用掃除機で吸う (4秒): 所持が増え、吸った分だけ地上のカードが減るはず
	{
		if (!bAutoVacuumStarted)
		{
			bAutoVacuumStarted = true;
			AutoVacuumStartTime = AutoTestTime;
			AutoVacuumHeldBefore = static_cast<int32>(Held.size());
			AutoVacuumRemainBefore = GetRemainingCards();
			const float Ground = Field->GetGroundHeight(EdgeX, 0.f);
			Ch->SetActorLocation(FVector(EdgeX, 0.f, Ground + 100.f), false, nullptr, ETeleportType::TeleportPhysics);
			LookAt(FVector(EdgeX + 120.f, 0.f, Field->GetGroundHeight(EdgeX + 120.f, 0.f)));
			Ch->SelectHotbar(AJIPCharacter::SlotVacuum);
		}
		else if (AutoTestTime - AutoVacuumStartTime < 4.f)
		{
			Ch->UseHeld(DeltaSeconds, false);
			if (AutoTestTime - AutoVacuumStartTime > 2.f && AutoTestTime - DeltaSeconds - AutoVacuumStartTime <= 2.f)
			{
				AutoTestShot(TEXT("06d_vacuum"));
			}
		}
		else
		{
			AutoTestLogState(TEXT("after_vacuum"));
			AutoTestReport += FString::Printf(TEXT("Vacuum: hotbar=%s held %d -> %d (cap %d), remaining %lld -> %lld\n"),
				Ch->GetHotbarSlot() == AJIPCharacter::SlotVacuum ? TEXT("ok") : TEXT("NOT SELECTED"),
				AutoVacuumHeldBefore, static_cast<int32>(Held.size()), GetHeldCapacity(),
				static_cast<long long>(AutoVacuumRemainBefore), static_cast<long long>(GetRemainingCards()));
			++AutoTestStep;
		}
		break;
	}
	case 12: // ベンチマーク
		if (AutoTestTime > 34.5f)
		{
			if (APlayerController* P = GetWorld()->GetFirstPlayerController())
			{
				if (AJIPPlayerController* JPC = Cast<AJIPPlayerController>(P)) { JPC->SetDebugVisible(true); }
			}
			ToggleBenchmark();
			++AutoTestStep;
		}
		break;
	case 13:
		if (Phase == EJIPPhase::Benchmark && BenchStage == EBenchStage::MeasureMoving && BenchStep == 1 && BenchTimer > 2.f && BenchTimer - DeltaSeconds <= 2.f)
		{
			AutoTestShot(TEXT("07_bench_moving_20k"));
		}
		if (Phase != EJIPPhase::Benchmark || AutoTestTime > 200.f)
		{
			AutoTestLogState(TEXT("after_bench"));
			AutoTestShot(TEXT("08_bench_result"));
			AutoTestTime = 0.f;
			++AutoTestStep;
		}
		break;
	case 14:
		// 描画の重さの内訳を調べる: 条件を変えて 1秒ずつ測る (最初の 0.3秒は捨てる)
		if (AutoTestTime > 3.f)
		{
			static const TCHAR* TrialNames[9] = {
				TEXT("baseline"), TEXT("card shadows off"), TEXT("cards hidden"), TEXT("virtual shadows off"), TEXT("pile mesh hidden"), TEXT("pile shadow off"), TEXT("shadow cards 10k"), TEXT("shadow r=250"), TEXT("baseline again") };
			auto SetCVar = [](const TCHAR* Name, int32 V)
			{
				if (IConsoleVariable* CV = IConsoleManager::Get().FindConsoleVariable(Name)) { CV->Set(V, ECVF_SetByCode); }
			};
			auto Apply = [this, &SetCVar](int32 T)
			{
				Field->DebugSetCardShadows(T != 1);
				Field->DebugSetCardsVisible(T != 2);
				SetCVar(TEXT("r.Shadow.Virtual.Enable"), T == 3 ? 0 : 1);
				Field->DebugSetPileVisible(T != 4);
				Field->DebugSetPileShadow(T != 5);
				Field->DebugSetShadowLimits(T == 7 ? 250.f : 300.f, T == 6 ? 10000 : 30000);
			};
			const float TrialStart = 3.f + 1.3f * static_cast<float>(AutoTestPerfTrial);
			if (AutoTestPerfTrial == 0 && AutoTestTime - DeltaSeconds <= 3.f)
			{
				AutoTestReport += FString::Printf(TEXT("Perf trials (Nanite=%d, live=%d):\n"), Field->DebugIsNanite() ? 1 : 0, Field->GetStats().LiveCards);
				Apply(0);
			}
			if (AutoTestTime > TrialStart + 0.3f && AutoTestTime - DeltaSeconds <= TrialStart + 0.3f)
			{
				AutoTestFpsAcc = 0.0; AutoTestFrames = 0; AutoTestGameMs = AutoTestRenderMs = AutoTestGpuMs = 0.0;
			}
			if (AutoTestTime > TrialStart + 1.3f)
			{
				const double N = FMath::Max(1, AutoTestFrames);
				AutoTestReport += FString::Printf(TEXT("  %-20s fps=%.1f game=%.1fms render=%.1fms gpu=%.1fms\n"), TrialNames[AutoTestPerfTrial],
					AutoTestFrames / FMath::Max(AutoTestFpsAcc, 1e-6), AutoTestGameMs / N, AutoTestRenderMs / N, AutoTestGpuMs / N);
				++AutoTestPerfTrial;
				if (AutoTestPerfTrial >= 9)
				{
					Apply(0);
					AutoTestFinish();
					++AutoTestStep;
				}
				else
				{
					Apply(AutoTestPerfTrial == 5 ? 0 : AutoTestPerfTrial);
				}
			}
		}
		break;
	default:
		break;
	}
}

void AJIPGameMode::AutoTestFinish()
{
	JIPAutoSave::Flush();
	UE_LOG(LogJIP, Log, TEXT("AutoTest finished"));
	GLog->Flush();
	if (!AutoTestOutDir.IsEmpty())
	{
		IFileManager& FM = IFileManager::Get();
		FM.MakeDirectory(*AutoTestOutDir, true);
		TArray<FString> Files;
		FM.FindFiles(Files, *(FPaths::ProjectSavedDir() / TEXT("AutoTest")), TEXT("*.png"));
		for (const FString& F : Files)
		{
			FM.Copy(*(AutoTestOutDir / F), *(FPaths::ProjectSavedDir() / TEXT("AutoTest") / F));
		}
		FM.Copy(*(AutoTestOutDir / TEXT("game.log")), *FPlatformOutputDevices::GetAbsoluteLogFilename(), true, true);
		FFileHelper::SaveStringToFile(AutoTestReport, *(AutoTestOutDir / TEXT("autotest.txt")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		if (!BenchCsvPath.IsEmpty())
		{
			FM.Copy(*(AutoTestOutDir / TEXT("benchmark.csv")), *BenchCsvPath);
		}
	}
	FGenericPlatformMisc::RequestExit(false);
}

// ---- 見た目の確認用: タイトル・メニューの画面を順に撮影する ----
void AJIPGameMode::TickMenuShots(float DeltaSeconds)
{
	MenuShotTime += DeltaSeconds;
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	AJIPHUD* Hud = PC ? Cast<AJIPHUD>(PC->GetHUD()) : nullptr;
	if (!Hud) { return; }
	auto Next = [this](float At) { return MenuShotTime >= At; };
	switch (MenuShotStep)
	{
	case 0: if (Next(3.f)) { Hud->DebugSetUi(1); ++MenuShotStep; } break;                       // 言語の選択
	case 1: if (Next(4.5f)) { AutoTestShot(TEXT("menu_1_language")); Hud->DebugSetUi(2); ++MenuShotStep; } break;   // タイトル
	case 2: if (Next(6.f)) { AutoTestShot(TEXT("menu_2_title")); Hud->DebugSetUi(10); ++MenuShotStep; } break;     // 山の大きさ
	case 3: if (Next(7.5f)) { AutoTestShot(TEXT("menu_3_size")); Hud->DebugSetUi(4); ++MenuShotStep; } break;      // ランキング
	case 4: if (Next(9.f)) { AutoTestShot(TEXT("menu_4_ranking")); Hud->DebugSetUi(2); StartNewGame(); ++MenuShotStep; } break;
	case 5: if (Next(10.5f)) { AutoTestShot(TEXT("menu_5_loading")); MenuShotStep = 11; } break;
	case 11: if (Next(14.5f))
	{
		if (SaveData) { SaveData->HandCounts = { 0, 120, 45, 30, 12, 8, 3, 1, 0 }; }
		ToggleTree(); ++MenuShotStep;
	} break;
	case 12: if (Next(16.f)) { AutoTestShot(TEXT("menu_6_tree")); ++MenuShotStep; } break;
	case 13: if (Next(17.5f)) { ToggleTree(); ToggleCodex(); MenuShotStep = 14; } break;
	case 14: if (Next(19.f)) { AutoTestShot(TEXT("menu_7_codex")); MenuShotStep = 15; } break;
	case 15: if (Next(20.5f)) { ToggleCodex(); TogglePause(); MenuShotStep = 16; } break;
	case 16: if (Next(21.5f))
	{
		// リザルト画面の確認用: 全ジョーカーを見つけた状態にして、ランを終える
		TogglePause();
		FoundJokers.Reset();
		for (int32 Id = 1; Id <= 10; ++Id) { FoundJokers.Add(Id); }
		Stats.CardsSold = 1000;
		EndRun();
		MenuShotStep = 17;
	} break;
	case 17: if (Next(23.f)) { AutoTestShot(TEXT("menu_8_results")); MenuShotStep = 6; } break;
	case 6: if (Next(24.5f)) { AutoTestFinish(); MenuShotStep = 99; } break;
	default: break;
	}
}

// ============================================================================
// オートセーブ
// ============================================================================
void AJIPGameMode::RequestAutoSave()
{
	if (AutoSaveDelay < 0.f) { AutoSaveDelay = 1.5f; }
}

void AJIPGameMode::BuildRunSave(FJIPRunSave& Out) const
{
	Out.Seed = PileCfg.Seed;
	Out.TotalCards = PileCfg.TotalCards;
	Out.Elapsed = Elapsed;
	Out.SpeedRecord = SpeedRecord;
	Out.ChipsCents = ChipsCents;
	Out.SkillLevels.Reset();
	for (int32 I = 0; I < jip::NumSkills; ++I) { Out.SkillLevels.Add(Skills.Level(static_cast<jip::ESkill>(I))); }
	Out.Jokers = FoundJokers;
	Out.Stack.Reset();
	for (const jip::Card& C : Stack.Cards()) { Out.Stack.Add(C); }
	Out.Held.Reset();
	Out.Held.Reserve(static_cast<int32>(Held.size()));
	for (const jip::Card& C : Held) { Out.Held.Add(C); }
	Out.HeldPacks = HeldPacks;
	if (const APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		if (const APawn* Pawn = PC->GetPawn()) { Out.PlayerLocation = Pawn->GetActorLocation(); }
		const FRotator R = PC->GetControlRotation();
		Out.Pitch = R.Pitch;
		Out.Yaw = R.Yaw;
		if (const AJIPCharacter* Ch = Cast<AJIPCharacter>(PC->GetPawn())) { Out.Hotbar = Ch->GetHotbarSlot(); }
	}
	Out.MissionIndex = MissionIndex;
	Out.MissionProgress = MissionProgress;
	Out.VacuumCards = VacuumCards;
	Out.bConveyorDelivered = bConveyorDelivered;
	Out.bPileEmptyAcknowledged = bPileEmptyAcknowledged;
	Out.bUnranked = !Setup.Ranked;
	Out.Earnings.Reset();
	Out.CardEvents.Reset();
	for (const FJIPEarning& E : Earnings) { if (E.Time >= Elapsed - 60.0) { Out.Earnings.Add(E); } }
	for (const TPair<double, int32>& E : CardEvents) { if (E.Key >= Elapsed - 60.0) { Out.CardEvents.Add(E); } }
	Out.PeakChips = Stats.PeakChips; Out.TotalIncome = Stats.TotalIncome; Out.CardsSold = Stats.CardsSold;
	Out.BestCpm = Stats.BestCpm; Out.Builds = Stats.Builds; Out.BeltMax = Stats.BeltMax; Out.BestCardsPm = Stats.BestCardsPm;
	Out.Machines.Reset();
	for (const AJIPMachine* M : Machines)
	{
		if (!M) { continue; }
		FJIPSavedMachine SM;
		SM.Kind = static_cast<uint8>(M->GetKind());
		SM.Location = M->GetActorLocation();
		SM.Yaw = static_cast<float>(M->GetActorRotation().Yaw);
		if (const AJIPConveyor* Cv = Cast<AJIPConveyor>(M)) { SM.LengthCm = Cv->GetLengthCm(); }
		SM.bEnabled = M->IsEnabled();
		SM.PaidCents = M->GetCostCents();
		M->PeekCards(SM.Cards);
		M->SaveExtra(SM.Extra);
		Out.Machines.Add(MoveTemp(SM));
	}
	for (const jip::Card& C : PendingMachine) { Out.PendingMachine.Add(C); }
	for (const jip::Card& C : PendingManual) { Out.PendingManual.Add(C); }
	Out.DeliveryTimer = DeliveryTimer;
	if (Field) { Field->ExportSnapshot(Out.Field); }
}

bool AJIPGameMode::DoAutoSave(bool bSync)
{
	if (bNoRunSave || (bAutoTest && !JIPLaunch::IsSaveTest()) || bBenchmarkUsed || !Field) { return true; }
	if (Phase != EJIPPhase::Playing && Phase != EJIPPhase::Paused) { return true; }
	FJIPRunSave Save;
	BuildRunSave(Save);
	JIPAutoSave::FSummary Sum;
	Sum.bValid = true;
	Sum.Elapsed = GetElapsedSeconds();
	Sum.ChipsCents = ChipsCents;
	Sum.Jokers = FoundJokers.Num();
	Sum.JokersTotal = GetJokersTotal();
	AutoSaveDelay = -1.f;
	JIPSteam::RememberRun(Save);
	UploadRankings(bSync);
	JIPAutoSave::WriteAsync(MoveTemp(Save), Sum, RequestedSetup);
	if (!bSync) { return true; }
	const bool bSaved = JIPAutoSave::Flush();
	JIPAutoSave::TakeSavedSummary(ContinueSummary);
	return bSaved;
}

void AJIPGameMode::PlacePlayerFromSave(const FJIPRunSave& Save)
{
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		if (APawn* Pawn = PC->GetPawn())
		{
			Pawn->SetActorLocation(Save.PlayerLocation, false, nullptr, ETeleportType::TeleportPhysics);
			if (AJIPCharacter* Ch = Cast<AJIPCharacter>(Pawn)) { Ch->SelectHotbar(Save.Hotbar); }
		}
		PC->SetControlRotation(FRotator(Save.Pitch, Save.Yaw, 0.f));
	}
}

// 箱詰め・帯付きはほどいて、装置の場所にカードを散らばらせる
int32 AJIPGameMode::SpillCards(const TArray<jip::Card>& In, const FVector& Base, float Spread)
{
	TArray<jip::Card> Spill;
	for (const jip::Card& C : In)
	{
		std::vector<jip::Card> Tmp;
		jip::ExpandItem(C, Tmp);
		for (const jip::Card& T : Tmp) { Spill.Add(T); }
	}
	if (!Field || Spill.Num() == 0) { return 0; }
	FRandomStream R(static_cast<int32>(FPlatformTime::Cycles()));
	for (const jip::Card& C : Spill)
	{
		const float A = R.FRandRange(0.f, 2.f * PI);
		const float D = R.FRandRange(0.f, Spread);
		const FVector Pos = Base + FVector(FMath::Cos(A) * D, FMath::Sin(A) * D, R.FRandRange(25.f, 70.f));
		const FVector Vel(FMath::Cos(A) * R.FRandRange(60.f, 220.f), FMath::Sin(A) * R.FRandRange(60.f, 220.f), R.FRandRange(80.f, 260.f));
		const FQuat Rot = FQuat(FRotator(R.FRandRange(-40.f, 40.f), R.FRandRange(0.f, 360.f), R.FRandRange(-40.f, 40.f)));
		const FVector Spin(R.FRandRange(-8.f, 8.f), R.FRandRange(-8.f, 8.f), R.FRandRange(-8.f, 8.f));
		jip::Card Out = C;
		Out.FaceUp = static_cast<uint8>(R.FRand() < 0.5f ? 1 : 0);
		Field->ThrowCard(Out, Pos, Vel, Rot, Spin);
	}
	return Spill.Num();
}

void AJIPGameMode::RestoreMachines(const FJIPRunSave& Save)
{
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	int32 Spilled = 0;
	for (const FJIPSavedMachine& SM : Save.Machines)
	{
		const jip::EMachine Kind = static_cast<jip::EMachine>(SM.Kind);
		AJIPMachine* M = GetWorld()->SpawnActor<AJIPMachine>(AJIPMachine::ClassForKind(Kind), SM.Location, FRotator(0.f, SM.Yaw, 0.f), P);
		if (!M) { continue; }
		if (AJIPConveyor* Cv = Cast<AJIPConveyor>(M)) { Cv->SetLengthCm(SM.LengthCm); }
		M->SetEnabled(SM.bEnabled);
		M->SetPaidCents(SM.PaidCents);
		Machines.Add(M);
		// 中に入っていたカードは、装置の場所に散らばる
		TArray<jip::Card> Cards = SM.Cards;
		M->LoadExtra(SM.Extra);
		M->ExpandSavedCards(Cards);   // 帯付き・箱は、詰めた時の 52 枚に戻す
		Spilled += SpillCards(Cards, SM.Location, FMath::Max(40.f, M->GetFootprint() * 0.6f));
	}
	RefreshObstacles();
	if (Spilled > 0)
	{
		AddToast(jip::IsJapanese() ? FString::Printf(TEXT("装置の中のカード %d 枚が、床に散らばった"), Spilled)
			: FString::Printf(TEXT("%d cards from inside the machines spilled onto the floor."), Spilled), FLinearColor(0.8f, 0.8f, 0.8f), 4.f);
	}
}

// ---- オートセーブの確認用 ----
FString AJIPGameMode::SaveTestState() const
{
	int32 SkillSum = 0;
	for (int32 I = 0; I < jip::NumSkills; ++I) { SkillSum += Skills.Level(static_cast<jip::ESkill>(I)) * (I + 1); }
	return FString::Printf(TEXT("chips=%lld skillSum=%d jokers=%d held=%d stack=%d machines=%d remaining=%lld elapsed=%.0f mission=%d/%d"),
		static_cast<long long>(ChipsCents), SkillSum, FoundJokers.Num(), static_cast<int32>(Held.size()), static_cast<int32>(Stack.Cards().size()),
		Machines.Num(), static_cast<long long>(GetRemainingCards()), Elapsed, MissionIndex, MissionProgress);
}

void AJIPGameMode::TickSaveTest(float DeltaSeconds)
{
	SaveTestTime += DeltaSeconds;
	switch (SaveTestStep)
	{
	case 0:
		if (SaveTestTime < 2.f) { break; }
		if (JIPLaunch::IsSaveTest() && FParse::Param(FCommandLine::Get(), TEXT("JIPSaveResume")))
		{
			// 置いてあるセーブ (古い版・壊れた本体と .bak など) を読むところから始める
			ContinueSummary = JIPAutoSave::ReadSummary(RequestedSetup);
			AutoTestReport += FString::Printf(TEXT("SAVE resume: valid=%d issue=%d\n"), ContinueSummary.bValid ? 1 : 0, static_cast<int32>(ContinueSummary.Issue));
			if (!HasContinue()) { ShowLoadFailure(); return; }
			StartContinue();
			SaveTestStep = 2;
		}
		else { StartNewGame(true); ++SaveTestStep; }
		SaveTestTime = 0.f;
		break;
	case 1:
		if (Phase == EJIPPhase::Playing && SaveTestTime >= 1.f)
		{
			// 状態を作る: チップ・スキル・手札・所持・装置・投げたカード
			ChipsCents = 500000000;
			TryBuySkill(jip::ESkill::Stack4);
			TryBuySkill(jip::ESkill::LeafBlower);
			TryBuySkill(jip::ESkill::LeafBlower);
			TryBuySkill(jip::ESkill::Generator);
			TryBuySkill(jip::ESkill::Collector);
			for (int32 I = 0; I < 40; ++I)
			{
				jip::Card C;
				C.Kind = 0; C.Suit = static_cast<uint8>(I % 4); C.Rank = static_cast<uint8>(1 + I % 13); C.Back = static_cast<uint8>(I % 3); C.Condition = 1;
				HeldPacks.ReplaceTail(Held, Held.size(), { &C, 1 });
			}
			OnJokerFound(3);
			float X = PileCfg.OriginX - 300.f;
			if (FParse::Param(FCommandLine::Get(), TEXT("JIPCollectTest")) && Field)
			{
				const FBox FB = Field->GetFieldBounds();
				X = static_cast<float>(FB.GetCenter().X) - 520.f;
			}
			if (FParse::Param(FCommandLine::Get(), TEXT("JIPCollectTest")) && Field)
			{
				// 山のふちの床が見える所を探して置く
				const FVector Ctr = Field->GetFieldBounds().GetCenter();
				for (float D = 300.f; D <= 1400.f; D += 40.f)
				{
					if (TryBuildMachine(jip::EMachine::Collector, FVector(Ctr.X - D, Ctr.Y, 0.f), 90.f))
					{
						TryBuildMachine(jip::EMachine::Generator, FVector(Ctr.X - D, Ctr.Y - 200.f, 0.f), 0.f);
						UE_LOG(LogJIP, Log, TEXT("COLLECT placed at distance %.0f"), D);
						break;
					}
				}
			}
			else
			{
			TryBuildMachine(jip::EMachine::Generator, FVector(X, -120.f, 0.f), 0.f);
			TryBuildMachine(jip::EMachine::Generator, FVector(X, -420.f, 0.f), 0.f);   // 2台目は値上がりする (払い戻しの額が残るか)
			TryBuildMachine(jip::EMachine::Collector, FVector(X, 120.f, 0.f), 90.f);
			}
			if (Field)
			{
				for (int32 I = 0; I < 30; ++I)
				{
					jip::Card C;
					C.Kind = 0; C.Suit = static_cast<uint8>(I % 4); C.Rank = static_cast<uint8>(1 + I % 13); C.Condition = 1;
					Field->ThrowCard(C, FVector(X + 80.f, -300.f + I * 6.f, 90.f), FVector(0.f, 0.f, 50.f), FQuat::Identity, FVector::ZeroVector);
				}
			}
			SaveTestTime = 0.f;
			++SaveTestStep;
		}
		break;
	case 2:
		if (Phase != EJIPPhase::Playing) { SaveTestTime = 0.f; break; }
		if (FParse::Param(FCommandLine::Get(), TEXT("JIPCollectTest")))
		{
			// 回収機が、長い間、集め続けるかの確認: 5秒ごとに状態を出して、箱を空にする (Q を押す代わり)
			static float LogTimer = 0.f;
			LogTimer += DeltaSeconds;
			if (LogTimer >= 5.f)
			{
				LogTimer = 0.f;
				UE_LOG(LogJIP, Log, TEXT("COLLECT t=%.0f machines=%d phase=%d"), SaveTestTime, Machines.Num(), static_cast<int32>(Phase));
				for (AJIPMachine* M : Machines)
				{
					if (M && M->GetKind() == jip::EMachine::Collector)
					{
						UE_LOG(LogJIP, Log, TEXT("COLLECT t=%.0f remaining=%lld %s | %s"), SaveTestTime, static_cast<long long>(GetRemainingCards()), *M->GetStatus(), Field ? *Field->DebugCollectInfo(M->GetActorLocation(), 120.f) : TEXT(""));
						TArray<jip::Card> Tmp;
						M->DrainCards(Tmp);
						if (Field && SaveTestTime < 100.f)
						{
							// 回収機の範囲内 (40-100cm) に、カードを60枚、上から落とす
							for (int32 I = 0; I < 60; ++I)
							{
								jip::Card C;
								C.Kind = 0; C.Suit = static_cast<uint8>(I % 4); C.Rank = static_cast<uint8>(1 + I % 13); C.Condition = 1;
								const float Ang = FMath::FRandRange(0.f, 2.f * PI), Rad = FMath::FRandRange(40.f, 100.f);
								Field->ThrowCard(C, M->GetActorLocation() + FVector(FMath::Cos(Ang) * Rad, FMath::Sin(Ang) * Rad, 60.f), FVector::ZeroVector, FQuat::Identity, FVector::ZeroVector);
							}
						}
					}
				}
				HeldPacks.ReplaceTail(Held, 0);
			}
			if (SaveTestTime >= 120.f) { AutoTestFinish(); SaveTestStep = 99; }
			break;
		}
		if (SaveTestTime >= 4.f)   // 投げたカードが落ち着くまで待つ
		{
			SaveTestBefore = SaveTestState();
			AutoTestReport += TEXT("SAVE before: ") + SaveTestBefore + TEXT("\n");
			{
				int64 Paid = 0;
				for (const AJIPMachine* M : Machines) { if (M) { Paid += M->GetCostCents(); } }
				AutoTestReport += FString::Printf(TEXT("SAVE before: ranked=%d paid=%lld\n"), IsRanked() ? 1 : 0, static_cast<long long>(Paid));
			}
			DoAutoSave(true);
			ReturnToTitle();
			SaveTestTime = 0.f;
			++SaveTestStep;
		}
		break;
	case 3:
		if (SaveTestTime >= 1.f)
		{
			AutoTestReport += FString::Printf(TEXT("SAVE summary: valid=%d elapsed=%.0f chips=%lld jokers=%d/%d\n"), ContinueSummary.bValid ? 1 : 0, ContinueSummary.Elapsed, static_cast<long long>(ContinueSummary.ChipsCents), ContinueSummary.Jokers, ContinueSummary.JokersTotal);
			if (!HasContinue()) { ShowLoadFailure(); return; }
			StartContinue();
			SaveTestTime = 0.f;
			++SaveTestStep;
		}
		break;
	case 4:
		if (Phase == EJIPPhase::Playing && SaveTestTime >= 1.5f)
		{
			const FString After = SaveTestState();
			AutoTestReport += TEXT("SAVE after:  ") + After + TEXT("\n");
			{
				int64 Paid = 0;
				for (const AJIPMachine* M : Machines) { if (M) { Paid += M->GetCostCents(); } }
				AutoTestReport += FString::Printf(TEXT("SAVE after:  ranked=%d paid=%lld\n"), IsRanked() ? 1 : 0, static_cast<long long>(Paid));
			}
			AutoTestReport += (After == SaveTestBefore) ? TEXT("SAVE RESULT: same\n") : TEXT("SAVE RESULT: DIFFERENT\n");
			AutoTestShot(TEXT("save_after"));
			SaveTestTime = 0.f;
			++SaveTestStep;
		}
		break;
	case 5:
		if (SaveTestTime >= 1.5f) { AutoTestFinish(); ++SaveTestStep; }
		break;
	default: break;
	}
}

// ============================================================================
// ミッションとヒント
// ============================================================================
namespace
{
	const FMissionDef MissionDefs[] = {
		{ EMissionKind::PickCards, 0, 10, 1000,
			TEXT("Pick up cards"), TEXT("カードを拾おう"),
			TEXT("Walk up to the pile and press E or left click to pick up cards. Hold the button to keep picking."),
			TEXT("山に近づいて、E か左クリックでカードを拾う。押し続けると、続けて拾える。") },
		{ EMissionKind::Deliver, 0, 1, 1000,
			TEXT("Sell your cards"), TEXT("カードを売ろう"),
			TEXT("Press Q next to the Discard Tray (the green table) to turn your cards into chips."),
			TEXT("納品ボックス（緑の台）の近くで Q を押すと、持っているカードをチップに換えられる。") },
		{ EMissionKind::BuySkill, static_cast<int32>(jip::ESkill::Stack4), 1, 4000,
			TEXT("Unlock your first skill"), TEXT("最初のスキルを開放しよう"),
			TEXT("Press Tab to open the skill tree, and unlock \"Hand of 4\" ($10)."),
			TEXT("Tab でスキルツリーを開いて、「手札4枚」（$10）を開放する。") },
		{ EMissionKind::BuySkill, static_cast<int32>(jip::ESkill::Stack5), 1, 8000,
			TEXT("Hold 5 cards"), TEXT("手札を5枚にしよう"),
			TEXT("Unlock \"Hand of 5\" ($60) in the Self row. When the cards in your right hand fill up, the poker hand pays a bonus: two pair, straights, flushes and more!"),
			TEXT("ツリーの「本人」で「手札5枚」（$60）を開放する。右手のカードが満杯になると役を判定して、役ができるとボーナス。ツーペア、ストレート、フラッシュをねらおう!") },
		{ EMissionKind::BuySkill, static_cast<int32>(jip::ESkill::Vacuum), 1, 5000,
			TEXT("Get a vacuum"), TEXT("掃除機を手に入れよう"),
			TEXT("Unlock the Industrial Vacuum in the \"Dig\" row of the skill tree ($50). Sell more cards if you need chips."),
			TEXT("ツリーの「発掘」で「業務用掃除機」（$50）を開放する。チップが足りなければ、カードを売ろう。") },
		{ EMissionKind::UseVacuum, 0, 100, 5000,
			TEXT("Vacuum up cards"), TEXT("掃除機でカードを吸い込もう"),
			TEXT("Select the vacuum in the hotbar [4], and hold the right mouse button over the pile. Sucked cards go straight into your box."),
			TEXT("ホットバー [4] で掃除機を持って、山に向けて右クリック長押し。吸ったカードは、そのまま持ち物の箱に入る。") },
		{ EMissionKind::BuySkill, static_cast<int32>(jip::ESkill::Collector), 1, 6000,
			TEXT("Unlock the collector"), TEXT("回収機を開放しよう"),
			TEXT("A collector sucks cards from the floor by itself. Unlock it in the \"Collect\" row of the skill tree ($50). Conveyors come with it."),
			TEXT("回収機は、床のカードを自動で吸い込む。ツリーの「回収」で開放する（$50）。コンベアもいっしょに使えるようになる。") },
		{ EMissionKind::BuildMachine, static_cast<int32>(jip::EMachine::Collector), 1, 10000,
			TEXT("Place a collector"), TEXT("回収機を置こう"),
			TEXT("Place it on bare floor ($150). It runs on electricity, so it will not move yet. We will fix that next."),
			TEXT("床が見えている所に置く（$150）。電気で動くので、まだ動かない。次のミッションで動かそう。") },
		{ EMissionKind::BuySkill, static_cast<int32>(jip::ESkill::Generator), 1, 5000,
			TEXT("Unlock the generator"), TEXT("発電機を開放しよう"),
			TEXT("Machines need electricity. Unlock the Generator in the \"Collect\" row of the skill tree."),
			TEXT("機械は電気がないと動かない。ツリーの「回収」にある、発電機を開放する。") },
		{ EMissionKind::BuildMachine, static_cast<int32>(jip::EMachine::Generator), 1, 10000,
			TEXT("Place a generator"), TEXT("発電機を置こう"),
			TEXT("Select [5] Build in the hotbar, choose the generator with R, and right-click bare floor within 15 m of the collector ($100). Then press Q next to the collector to take out its cards."),
			TEXT("ホットバー [5] 建設。R で発電機を選んで、回収機から15m以内の床が見えている所に右クリックで置く（$100）。回収機の近くで Q を押すと、中のカードを取り出せる。") },
		{ EMissionKind::BuildMachine, static_cast<int32>(jip::EMachine::Conveyor), 1, 6000,
			TEXT("Place a conveyor"), TEXT("コンベアを置こう"),
			TEXT("Conveyors carry cards and need no power. In [5] Build, choose the conveyor with R. Right-click the collector's yellow outlet to start, then right-click again where it should end ($10 per meter). Keep right-clicking to bend it; left-click to finish."),
			TEXT("コンベアはカードを運んでくれる。電気は要らない。[5] 建設で R でコンベアを選び、回収機の黄色い出口を右クリックして始点にし、終わらせたい所でもう一度右クリック（1mあたり$10）。続けて右クリックすると曲げられる。左クリックで終わる。") },
		{ EMissionKind::ConveyorDeliver, 0, 1, 25000,
			TEXT("Connect the collector to the tray"), TEXT("回収機と納品ボックスをつなごう"),
			TEXT("Connect the collector's yellow part to the Discard Tray with conveyors. Cards ride the belt into the tray and turn into chips by themselves. Bonus for the first delivery!"),
			TEXT("回収機の黄色いところと、納品ボックスを、コンベアでつなぐ。カードがコンベアで運ばれて、自動でチップになる。最初の納品でボーナス!") },
		{ EMissionKind::FindJoker, 0, 1, 20000,
			TEXT("Find a Joker"), TEXT("ジョーカーを見つけよう"),
			TEXT("A face-up Joker has appeared on the surface of the pile. Find it and pick it up. Each Joker gives a permanent buff; the rest are buried in the pile, and the bat plush glows when one is near."),
			TEXT("山の表面に、表向きのジョーカーが1枚出てきた。探して拾おう。ジョーカーは見つけるたびに、ずっと効くバフがつく。ほかは山の中に埋まっていて、コウモリのぬいぐるみは近くにあると目が光る。") },
	};
}

int32 AJIPGameMode::NumMissions() { return UE_ARRAY_COUNT(MissionDefs); }
const FMissionDef& AJIPGameMode::GetMissionDef(int32 Index) { return MissionDefs[FMath::Clamp(Index, 0, NumMissions() - 1)]; }

bool AJIPGameMode::MissionAlreadyDone(const FMissionDef& D) const
{
	switch (D.Kind)
	{
	case EMissionKind::BuySkill: return Skills.Has(static_cast<jip::ESkill>(D.Param));
	case EMissionKind::BuildMachine:
		for (const AJIPMachine* M : Machines) { if (M && static_cast<int32>(M->GetKind()) == D.Param) { return true; } }
		return false;
	case EMissionKind::UseVacuum: return VacuumCards >= D.Target;
	case EMissionKind::ConveyorDeliver: return bConveyorDelivered;
	case EMissionKind::FindJoker: return FoundJokers.Num() >= D.Target;
	default: return false;
	}
}

void AJIPGameMode::CompleteMission()
{
	if (MissionIndex >= NumMissions()) { return; }
	const FMissionDef& D = MissionDefs[MissionIndex];
	ChipsCents += D.RewardCents;   // ミッションの報酬も、ランキングの数字に入る
	Stats.TotalIncome += D.RewardCents;
	MissionFlash = 1.6f;
	JIPAudio::Play(this, EJIPSound::Hand2, 0.7f);
	AddToast(jip::IsJapanese() ? FString::Printf(TEXT("ミッション達成: %s   +%s"), D.TitleJa, *Money(D.RewardCents))
		: FString::Printf(TEXT("Mission complete: %s   +%s"), D.TitleEn, *Money(D.RewardCents)), FLinearColor(0.6f, 1.f, 0.7f), 4.f, true);
	++MissionIndex;
	MissionProgress = MissionIndex < NumMissions() && MissionDefs[MissionIndex].Kind == EMissionKind::UseVacuum ? VacuumCards : 0;
	if (MissionIndex >= NumMissions())
	{
		UnlockAchievement(JIPAch::AllMissions);
		AddToast(jip::IsJapanese() ? TEXT("ミッションをすべて達成!") : TEXT("All missions complete!"), FLinearColor(1.f, 0.82f, 0.35f), 5.f, true);
	}
	else if (MissionAlreadyDone(MissionDefs[MissionIndex])) { CompleteMission(); }   // もう済んでいるものは、続けて達成にする
	RequestAutoSave();
}

void AJIPGameMode::MissionEvent(EMissionKind Kind, int32 Param, int32 Amount)
{
	if (Phase != EJIPPhase::Playing) { return; }
	if (Kind == EMissionKind::UseBlower) { BlowerMs += Amount; if (BlowerMs >= 2000) { UnlockAchievement(JIPAch::Blower); } }
	if (MissionIndex >= NumMissions()) { return; }
	const FMissionDef& D = MissionDefs[MissionIndex];
	if (Kind == EMissionKind::UseVacuum) { VacuumCards += FMath::Clamp(Amount, 0, MAX_int32 - VacuumCards); }
	if (Kind == EMissionKind::ConveyorDeliver) { bConveyorDelivered = true; }
	if (D.Kind != Kind) { return; }
	if ((Kind == EMissionKind::BuySkill || Kind == EMissionKind::BuildMachine) && D.Param != Param) { return; }
	MissionProgress = Kind == EMissionKind::UseVacuum ? VacuumCards : MissionProgress + Amount;
	if (MissionProgress >= D.Target) { CompleteMission(); }
}

void AJIPGameMode::ShowHint(int32 Bit, const TCHAR* En, const TCHAR* Ja)
{
	if (!SaveData || Phase != EJIPPhase::Playing || !SaveData->Options.bShowHints) { return; }
	const int32 Mask = 1 << Bit;
	if (SaveData->SeenHints & Mask) { return; }
	SaveData->SeenHints |= Mask;
	AddToast(jip::IsJapanese() ? FString::Printf(TEXT("ヒント: %s"), Ja) : FString::Printf(TEXT("Hint: %s"), En), FLinearColor(0.6f, 0.9f, 1.f), 7.f);
}

// ============================================================================
// 実績とランキング
// ============================================================================
bool AJIPGameMode::HasAchievement(int32 Index) const
{
	return SaveData && SaveData->Achievements.Contains(FName(JIPAch::Get(Index).Api));
}

void AJIPGameMode::UnlockAchievement(int32 Index)
{
	if (!SaveData || Index < 0 || Index >= JIPAch::Count) { return; }
	if (bAutoTest && !FParse::Param(JIPLaunch::DebugArgs(), TEXT("JIPSteamTest"))) { return; }   // 自動テストでは、プロフィールを汚さない
	JIPSteam::UnlockAchievement(Index);   // 共通プロフィールで解除済みでも、本人が条件を満たせば送る
	if (HasAchievement(Index)) { return; }
	const FJIPAchievementDef& D = JIPAch::Get(Index);
	SaveData->Achievements.Add(FName(D.Api));
	SaveData->Save();
	JIPAudio::Play(this, EJIPSound::Hand3, 0.6f);
	AddToast(jip::IsJapanese() ? FString::Printf(TEXT("実績解除: %s"), D.TitleJa) : FString::Printf(TEXT("Achievement unlocked: %s"), D.TitleEn), FLinearColor(1.f, 0.82f, 0.35f), 5.f, true);
}

void AJIPGameMode::NoteCardsSold(int32 Count)
{
	if (Count <= 0) { return; }
	Stats.CardsSold += Count;
	CardEvents.Add(TPair<double, int32>(Elapsed, Count));
	if (Stats.CardsSold >= 100000) { UnlockAchievement(JIPAch::CardsSold100K); }
	if (Stats.CardsSold >= 1000000) { UnlockAchievement(JIPAch::Cards1M); }
}

void AJIPGameMode::UploadRankings(bool bFinal)
{
	if (!IsRanked() || !jip::IsRankedCardCount(Setup.TotalCards) ||
		Setup.Stage != jip::EStage::Casino || Setup.Difficulty != jip::EDifficulty::Normal) { return; }
	if (bAutoTest && !FParse::Param(JIPLaunch::DebugArgs(), TEXT("JIPSteamTest"))) { return; }
	const double Now = FPlatformTime::Seconds();
	if (!bFinal && Now - LastRankUpload < 120.0) { return; }   // 続けて送りすぎない
	LastRankUpload = Now;
	Stats.PeakChips = FMath::Max(Stats.PeakChips, ChipsCents);
	const int64 Values[JIPRanking::NumCats] = {
		Stats.PeakChips / 100,
		Stats.TotalIncome / 100,
		Stats.BestCpm / 100,
		Stats.CardsSold,
		Stats.BestCardsPm,
		FoundJokers.Num(),
		Stats.BeltMax,
		SpeedRecord >= 0.f ? static_cast<int64>(SpeedRecord) : 0,
		Stats.Builds,
		static_cast<int64>(Elapsed),
	};
	JIPSteam::SubmitScores(JIPRanking::SizeIndexFromCards(Setup.TotalCards), Values, Phase == EJIPPhase::Results);
}
