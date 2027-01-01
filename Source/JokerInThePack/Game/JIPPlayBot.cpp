#include "Game/JIPPlayBot.h"

#if !UE_BUILD_SHIPPING

#include "Cards/JIPCardField.h"
#include "Engine/World.h"
#include "Game/JIPCharacter.h"
#include "Game/JIPDiscardTray.h"
#include "Game/JIPGameMode.h"
#include "Game/JIPMachine.h"
#include "Game/JIPSteam.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "JokerInThePack.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace
{
	bool BotIsolated()
	{
		const TCHAR* Args = FCommandLine::Get();
		return FParse::Param(Args, TEXT("JIPAutoTest")) && FParse::Param(Args, TEXT("JIPSaveTest"))
			&& !FParse::Param(Args, TEXT("JIPSteamTest")) && !FParse::Param(Args, TEXT("JIPLoadSave"))
			&& !JIPSteam::IsReady() && JIPAutoSave::Path() == (FPaths::ProjectSavedDir() / TEXT("AutoTest/SaveGames/JIPAutoSave.bin"));
	}
}

bool FJIPPlayBot::Initialize(jip::RunSetup& Requested, const FString& Output)
{
	StartReal = FPlatformTime::Seconds();
	RunId = FString::Printf(TEXT("bot_%llu"), FPlatformTime::Cycles64());
	Requested.Ranked = false;
	// PIE ではプロセス共通の起動引数を変えない。
#if WITH_EDITOR
	if (GIsEditor) { Fail(TEXT("requires_standalone_game")); return false; }
#endif
	// 通常のセーブ処理に入る前に -JIPSaveTest と同じ保存先に切り替える。
	if (!FParse::Param(FCommandLine::Get(), TEXT("JIPSaveTest"))) { FCommandLine::Append(TEXT(" -JIPSaveTest")); }
	const TCHAR* Args = FCommandLine::Get();
	Directory = FPaths::ConvertRelativePathToFull(Output.IsEmpty() ? FPaths::ProjectSavedDir() / TEXT("AutoTest") : Output);
	FPaths::NormalizeDirectoryName(Directory);
	const FString Saves = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("SaveGames"));
	if (Directory.IsEmpty() || Directory == Saves || FPaths::IsUnderDirectory(Directory, Saves)
		|| !IFileManager::Get().MakeDirectory(*Directory, true))
	{
		Directory.Reset();
		Fail(TEXT("invalid_output_directory"));
		return false;
	}
	if (!BotIsolated() || FParse::Param(Args, TEXT("JIPSaveResume")))
	{
		Fail(TEXT("isolation_or_options"));
		return false;
	}
	float Minutes = 20.f;
	FParse::Value(Args, TEXT("JIPBotMinutes="), Minutes);
	FParse::Value(Args, TEXT("JIPBotSpeed="), Speed);
	if (!FMath::IsFinite(Minutes) || Minutes <= 0.f || Minutes > 1440.f || !FMath::IsFinite(Speed) || Speed <= 0.f)
	{
		Speed = 1.f;
		Fail(TEXT("invalid_duration_or_speed"));
		return false;
	}
	Duration = Minutes * 60.f;
	Speed = FMath::Clamp(Speed, 1.f, 4.f);
	FString SeedText;
	if (FParse::Value(Args, TEXT("JIPBotSeed="), SeedText))
	{
		// 共通シードも符号付き64ビットを超える。桁あふれで別の山にしない。
		uint64 Parsed = 0;
		for (const TCHAR* P = *SeedText; *P; ++P)
		{
			const uint64 Digit = static_cast<uint64>(*P - TEXT('0'));
			if (Digit > 9 || Parsed > (~uint64(0) - Digit) / 10) { Fail(TEXT("invalid_seed")); return false; }
			Parsed = Parsed * 10 + Digit;
		}
		Requested.Seed = Parsed;
	}
	UE_LOG(LogJIP, Log, TEXT("JIPBot duration=%.2f speed=%.2f save=%s output=%s"), Duration, Speed, *JIPAutoSave::Path(), *Directory);
	return true;
}

// 名前は内部の英数字と下線だけ。連続達成でも写真の要求を上書きしない。
void FJIPPlayBot::Event(const FString& Name, int64 Value)
{
	const FString File = RunId + TEXT("_") + Name + TEXT(".png");
	Shots.Add(File);
	Events.Add(FString::Printf(TEXT("{\"seconds\":%.3f,\"event\":\"%s\",\"value\":%lld,\"shot\":\"%s\"}"), Now, *Name, Value, *File));
	UE_LOG(LogJIP, Log, TEXT("JIPBot t=%.3f %s value=%lld"), Now, *Name, Value);
}

void FJIPPlayBot::Screenshot()
{
	if (bWaitingShot)
	{
		if (!FScreenshotRequest::IsScreenshotRequested() && IFileManager::Get().FileSize(*(Directory / Shots[NextShot])) > 0)
		{
			bWaitingShot = false;
			++NextShot;
		}
		else if (FPlatformTime::Seconds() - ShotTime > 15.0) { Fail(TEXT("screenshot_timeout")); }
	}
	if (!bWaitingShot && Shots.IsValidIndex(NextShot) && !FScreenshotRequest::IsScreenshotRequested())
	{
		ShotTime = FPlatformTime::Seconds();
		FScreenshotRequest::RequestScreenshot(Directory / Shots[NextShot], true, false);
		bWaitingShot = true;
	}
}

void FJIPPlayBot::Finish(bool bPass, const TCHAR* Reason)
{
	if (bFinished) { return; }
	bFinished = true;
	const FString Report = FString::Printf(
		TEXT("{\"result\":\"%s\",\"reason\":\"%s\",\"seed\":\"%llu\",\"initial_cards\":%lld,\"seconds\":%.3f,\"target_seconds\":%.3f,")
		TEXT("\"speed_limit\":%.2f,\"real_seconds\":%.3f,\"missions\":%d,\"reloaded\":%s,\"screenshots\":%d,\n")
		TEXT("\"events\":[%s],\n\"checks\":[%s]}\n"),
		bPass ? TEXT("PASS") : TEXT("FAIL"), Reason, Seed, Initial, Now, Duration, Speed, FPlatformTime::Seconds() - StartReal,
		Mission, bRestored ? TEXT("true") : TEXT("false"), NextShot, *FString::Join(Events, TEXT(",\n")), *FString::Join(Checks, TEXT(",\n")));
	const bool bWritten = !Directory.IsEmpty() && FFileHelper::SaveStringToFile(Report, *(Directory / TEXT("bot_report.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	UE_LOG(LogJIP, Display, TEXT("JIPBot RESULT %s reason=%s t=%.3f missions=%d income_cents=%lld report=%d"),
		bPass && bWritten ? TEXT("PASS") : TEXT("FAIL"), bPass && !bWritten ? TEXT("report_write_failed") : Reason,
		Now, Mission, Income, bWritten ? 1 : 0);
#if WITH_EDITOR
	if (GIsEditor) { return; }
#endif
	FPlatformMisc::RequestExit(false, TEXT("JIPBot"));
}

void FJIPPlayBot::BeforeDelivery(const std::vector<jip::Card>& Automatic, const std::vector<jip::Card>& Manual)
{
	// SellCards の JunkCards は破棄されるが CardsSold には入らない。精算前の現物を数える。
	PendingJunk = 0;
	for (const jip::Card& C : Automatic) { if (C.IsFakeJoker()) { ++PendingJunk; } }
	for (const jip::Card& C : Manual) { if (C.IsFakeJoker()) { ++PendingJunk; } }
	bMachinePending = !Automatic.empty();
}

void FJIPPlayBot::BeforeLoadCollection(const AJIPGameMode& Game)
{
	if (bRestoring && !bFinished) { Check(Game, TEXT("before_load_collection")); }
}

bool FJIPPlayBot::Check(const AJIPGameMode& Game, const TCHAR* Label)
{
	FJIPRunSave State;
	Game.GetBotSnapshot(State);
	const jip::PileModel& Pile = Game.GetField()->GetPile();
	const FBox Room = Game.GetField()->GetFieldBounds();
	const double Floor = Pile.Config().FloorZ;
	const double Ceiling = Game.GetBotCeiling();
	auto Inside = [&](const FVector& P)
	{
		return !P.ContainsNaN() && P.X >= Room.Min.X && P.X <= Room.Max.X && P.Y >= Room.Min.Y && P.Y <= Room.Max.Y
			&& P.Z >= Floor - 0.5 && P.Z <= Ceiling;   // 動いている札は、床に 1mm ほど沈む瞬間がある
	};

	// 山に戻された分は CellCount に含まれる。ジョーカーの所在だけは戻り先も調べる。
	int64 Buried = 0;
	int32 ExpectedIds = 0;
	int32 SeenIds = 0;
	int32 JokerCount = 0;
	bool bPositions = true;
	bool bUnique = true;
	auto SeeJoker = [&](int32 Id)
	{
		++JokerCount;
		if (!jip::FindJoker(Id) || (SeenIds & (1 << Id)) != 0) { bUnique = false; return; }
		SeenIds |= 1 << Id;
	};
	for (int32 I = 0; I < Pile.NumCells(); ++I)
	{
		const int64 Count = Pile.CellCount(I);
		Buried += Count;
		const float Top = Pile.CellTopZ(I);
		if (Count < 0 || !FMath::IsFinite(Top) || Top < Floor || Top > Ceiling) { bPositions = false; }
	}
	for (const jip::JokerSlot& Slot : Pile.Jokers())
	{
		if (!jip::FindJoker(Slot.JokerId) || (ExpectedIds & (1 << Slot.JokerId)) != 0) { bUnique = false; continue; }
		ExpectedIds |= 1 << Slot.JokerId;
		if (!Slot.Spawned)
		{
			SeeJoker(Slot.JokerId);
			if (!Inside(FVector(Slot.X, Slot.Y, Slot.Z))) { bPositions = false; }
		}
	}
	auto CountCard = [&](const jip::Card& C)
	{
		if (C.IsJoker()) { SeeJoker(C.JokerId); }
		return C.IsBox() || C.IsBandedSet() ? 52 : 1;
	};
	for (const auto& Cell : State.Field.Pile.ReturnedCards)
	{
		for (const jip::Card& C : Cell) { if (C.IsJoker()) { SeeJoker(C.JokerId); } }
	}
	int64 Resting = 0;
	int64 Awake = 0;
	for (const FJIPLiveRec& R : State.Field.Live)
	{
		(R.bAwake ? Awake : Resting) += CountCard(R.Data);
		if (R.Pos.ContainsNaN() || !Inside(FVector(R.Pos)))
		{
			if (bPositions) { UE_LOG(LogJIP, Warning, TEXT("JIPBot card position %.3f %.3f %.3f"), R.Pos.X, R.Pos.Y, R.Pos.Z); }
			bPositions = false;
		}
	}

	// 再開すると装置の中身は床へ、床で重なるカードは山へ戻る。この3か所は合計で比較する。
	FString Key;
	int64 InMachines = 0;
	for (const FJIPSavedMachine& M : State.Machines)
	{
		if (!Inside(M.Location) || !FMath::IsFinite(M.Yaw) || !FMath::IsFinite(M.LengthCm)) { bPositions = false; }
		else if (M.Kind == static_cast<uint8>(jip::EMachine::Conveyor)
			&& (M.LengthCm <= 0.f || !Inside(M.Location + FRotator(0.f, M.Yaw, 0.f).Vector() * M.LengthCm))) { bPositions = false; }
		for (const jip::Card& C : M.Cards) { InMachines += CountCard(C); }
		// 真西は回転の変換で ±180 度のどちらにもなる。
		const float Yaw = M.Yaw <= -179.9999f ? 180.f : M.Yaw;
		Key += FString::Printf(TEXT("M%d/%.3f/%.3f/%.3f/%.3f/%.3f/%d/%lld"), static_cast<int32>(M.Kind),
			M.Location.X, M.Location.Y, M.Location.Z, Yaw, M.LengthCm, M.bEnabled ? 1 : 0, M.PaidCents);
	}
	for (int32 Level : State.SkillLevels) { Key += FString::Printf(TEXT("S%d"), Level); }
	std::vector<int> Found;
	for (int32 Id : State.Jokers)
	{
		SeeJoker(Id);
		Found.push_back(Id);
		Key += FString::Printf(TEXT("J%d"), Id);
	}
	// ジョーカーは取得時に自動で装着される。つづきからでも全効果が戻ること。
	const jip::BuffState Expected = jip::ComputeBuffs(Found);
	const jip::BuffState& Actual = Game.GetBuffs();
	const bool bBuffs = Actual.MoveSpeed == Expected.MoveSpeed && Actual.DigSpeed == Expected.DigSpeed
		&& Actual.HeldCapacity == Expected.HeldCapacity && Actual.PickRange == Expected.PickRange
		&& Actual.AllIncome == Expected.AllIncome && Actual.HandBonus == Expected.HandBonus
		&& Actual.PackedSetPrice == Expected.PackedSetPrice && Actual.MachineSpeed == Expected.MachineSpeed
		&& Actual.BatAlways == Expected.BatAlways && Actual.BatRange == Expected.BatRange && Actual.ToolRange == Expected.ToolRange && Actual.VacuumCapacity == Expected.VacuumCapacity;
	auto CountList = [&](const TArray<jip::Card>& List)
	{
		int64 Sum = 0;
		Key += TEXT("|");
		for (const jip::Card& C : List)
		{
			Sum += CountCard(C);
			Key += FString::Printf(TEXT("%d,%d,%d,%d,%d,%d,%d,%d/"), int32(C.Kind), int32(C.Suit), int32(C.Rank),
				int32(C.Back), int32(C.Condition), int32(C.JokerId), int32(C.FaceUp), int32(C.HandPaid));
		}
		return Sum;
	};
	const int64 Held = CountList(State.Held);
	for (uint8 Byte : State.HeldPacks.Save()) { Key += FString::Printf(TEXT("%02x"), static_cast<uint32>(Byte)); }
	const int64 Hand = CountList(State.Stack);
	const int64 Automatic = CountList(State.PendingMachine);
	// 復元直後は完全一致。読み込み中に台が受け取った末尾だけは床と合算する
	int64 Collected = 0;
	if (bRestoring && RestoredManual != INDEX_NONE)
	{
		if (State.PendingManual.Num() < RestoredManual) { Fail(TEXT("load_payout")); return false; }
		for (int32 I = RestoredManual; I < State.PendingManual.Num(); ++I) { Collected += CountCard(State.PendingManual[I]); }
		State.PendingManual.SetNum(RestoredManual);
	}
	const int64 Manual = CountList(State.PendingManual) + Collected;
	// 回収済みの本物は右手を通らず、FoundJokers に1枚ずつ移る。
	const int64 WorldCards = Buried + Resting + Awake + InMachines;
	const int64 Total = WorldCards + Held + Hand + Automatic + Manual + State.CardsSold + Junk + State.Jokers.Num();
	Key += FString::Printf(TEXT("|%.9f/%d/%d/%lld/%lld/%lld/%lld/%.6f"), State.Elapsed, State.MissionIndex,
		State.MissionProgress, State.ChipsCents, State.TotalIncome, State.CardsSold, WorldCards + Collected, State.DeliveryTimer);
	Checks.Add(FString::Printf(
		TEXT("{\"seconds\":%.3f,\"check\":\"%s\",\"mission_index\":%d,\"progress\":%d,\"pile\":%lld,\"resting\":%lld,\"awake\":%lld,")
		TEXT("\"held\":%lld,\"hand\":%lld,\"machines\":%lld,\"pending_machine\":%lld,\"pending_manual\":%lld,\"sold\":%lld,\"junk\":%lld,")
		TEXT("\"found\":%d,\"total\":%lld,\"jokers\":%d,\"joker_mask\":%d,\"income\":%lld,\"spent\":%lld,\"refunded\":%lld,\"chips\":%lld}"),
		Now, Label, State.MissionIndex, State.MissionProgress, Buried, Resting, Awake, Held, Hand, InMachines, Automatic, Manual,
		State.CardsSold, Junk, State.Jokers.Num(), Total, JokerCount, SeenIds, State.TotalIncome, Spent, Refunded, State.ChipsCents));

	if (Checks.Num() == 1) { InitialIds = ExpectedIds; }
	UE_LOG(LogJIP, Log, TEXT("JIPBot check %s"), *Checks[Checks.Num() - 1]);
	if (!bPositions || State.Machines.Num() != Game.GetMachines().Num()) { Fail(TEXT("invalid_position_or_machine")); }
	else if (!bUnique || JokerCount != Pile.Config().NumJokers || ExpectedIds != SeenIds || InitialIds != SeenIds || JokerCount != Game.GetJokersTotal()) { Fail(TEXT("joker_balance")); }
	else if (!bBuffs) { Fail(TEXT("joker_buffs")); }
	else if (Total != Initial || Initial != State.TotalCards || Seed != State.Seed || Buried != Pile.RemainingCards()) { Fail(TEXT("card_balance")); }
	else if (State.ChipsCents < 0 || State.ChipsCents != State.TotalIncome - Spent + Refunded) { Fail(TEXT("cash_balance")); }
	else if (bRestoring && Balance != Key) { Fail(TEXT("reload_mismatch")); }
	if (bRestoring) { RestoredManual = State.PendingManual.Num(); }
	Balance = MoveTemp(Key);
	return !bFinished;
}

void FJIPPlayBot::Observe(const AJIPGameMode& Game)
{
	const int32 Index = Game.GetMissionIndex();
	const int32 Amount = Game.GetMissionProgress();
	const int64 Earned = Game.GetRunStats().TotalIncome;
	if (Index < Mission || Index > Game.NumMissions() || Earned < Income) { Fail(TEXT("progress_reversed")); return; }
	if (Index > Mission || Amount > Progress || Earned > Income) { LastProgress = Now; }
	Income = Earned;
	Progress = Amount;
	while (Mission < Index)
	{
		const FMissionDef& Def = Game.GetMissionDef(Mission);
		++Mission;
		Event(FString::Printf(TEXT("mission_%02d"), Mission), Def.RewardCents);
		UE_LOG(LogJIP, Log, TEXT("JIPBot t=%.3f %s"), Now, Def.TitleEn);
		PauseUntil = Now + 0.5f;
	}
	if (!bJoker && !Game.GetFoundJokers().IsEmpty())
	{
		bJoker = true;
		Event(TEXT("first_joker"), Game.GetFoundJokers()[0]);
	}
}

void FJIPPlayBot::Tick(AJIPGameMode& Game, float DeltaSeconds, bool bQueueEmpty)
{
	if (bFinished) { return; }
	if (FPlatformTime::Seconds() - StartReal > 120.0 + 2.0 * Duration) { Fail(TEXT("real_timeout")); return; }
	if (!bStarted)
	{
		if (!BotIsolated() || Game.GetPhase() != EJIPPhase::Title) { Fail(TEXT("unsafe_start")); return; }
		bStarted = true;
		Game.StartNewGame(true);
		return;
	}
	if (Game.GetPhase() == EJIPPhase::Loading) { return; }
	if (Game.GetPhase() != EJIPPhase::Playing || Game.IsRanked() || Game.IsOptionsOpen()) { Fail(TEXT("unexpected_state")); return; }
	APlayerController* PC = Game.GetWorld()->GetFirstPlayerController();
	AJIPCharacter* Player = PC ? Cast<AJIPCharacter>(PC->GetPawn()) : nullptr;
	if (!PC || !Player || !Game.GetField() || !Game.GetTray()) { Fail(TEXT("missing_actor")); return; }

	Now = Game.GetElapsedSeconds();
	if (!FMath::IsFinite(Now)) { Now = 0.f; Fail(TEXT("invalid_clock")); return; }
	if (Initial == 0)
	{
		Seed = Game.GetSetup().Seed;
		Initial = Game.GetSetup().TotalCards;
		if (Game.GetChipsCents() != 0 || Game.GetRunStats().TotalIncome != 0 || Game.GetMissionIndex() != 0
			|| !Game.GetHeld().empty() || !Game.GetStack().Cards().empty() || !Game.GetMachines().IsEmpty()
			|| !Game.GetFoundJokers().IsEmpty() || !bQueueEmpty) { Fail(TEXT("not_new_run")); return; }
		for (int32 I = 0; I < jip::NumSkills; ++I)
		{
			if (Game.GetSkills().Has(static_cast<jip::ESkill>(I))) { Fail(TEXT("starting_skill")); return; }
		}
		Event(TEXT("start"), Initial);
	}
	if (bRestoring)
	{
		if (RestoredManual == INDEX_NONE) { Fail(TEXT("missing_load_check")); return; }
		if (!Check(Game, TEXT("after_load"))) { return; }
		bRestoring = false;
		bRestored = true;
		Event(TEXT("resumed"));
	}
	// カード物理は1フレーム最大1/30秒。重くなったら等速まで下げる。
	if (DeltaSeconds > 0.f && Speed > 1.f)
	{
		const float Limit = FMath::Clamp(Dilation / (36.f * DeltaSeconds), 1.f, Speed);
		Dilation = FMath::Min(Limit, Dilation + 0.02f);
		UGameplayStatics::SetGlobalTimeDilation(&Game, Dilation);
	}
	if (bQueueEmpty)
	{
		Junk += PendingJunk;
		if (!bDelivered && bMachinePending) { bDelivered = true; Event(TEXT("first_auto_delivery")); }
	}
	PendingJunk = 0;
	bMachinePending = false;
	Observe(Game);
	if (bFinished) { return; }
	if (Now >= NextMinute)
	{
		const int32 Minute = static_cast<int32>(NextMinute / 60.f);
		UE_LOG(LogJIP, Log, TEXT("JIPBot minute=%d income_cents=%lld"), Minute, Income - PreviousIncome);
		Events.Add(FString::Printf(TEXT("{\"seconds\":%.3f,\"event\":\"minute\",\"minute\":%d,\"income_cents\":%lld}"), Now, Minute, Income - PreviousIncome));
		PreviousIncome = Income;
		NextMinute += 60.f;
	}
	if (Now >= NextCheck)
	{
		if (!Check(Game, TEXT("periodic"))) { return; }
		NextCheck += 10.f;
	}
	if (Now - LastProgress >= 180.f)
	{
		UE_LOG(LogJIP, Warning, TEXT("JIPBot stuck (詰まり) completed=%d progress=%d player=%s"), Mission, Progress, *Player->GetActorLocation().ToString());
		if (Check(Game, TEXT("stuck"))) { Fail(TEXT("stuck")); }
		return;
	}
	if (NextShot < Shots.Num()) { Screenshot(); return; }
	if (!bRestored && Now >= Duration * 0.5f)
	{
		if (!BotIsolated()) { Fail(TEXT("unsafe_save")); return; }
		if (!Check(Game, TEXT("before_save"))) { return; }
		Game.ReturnToTitle();
		if (JIPAutoSave::TakeWriteFailed() || !Game.HasContinue() || Game.GetContinueSummary().Elapsed != Now)
		{
			Fail(TEXT("save_failed"));
			return;
		}
		Game.StartContinue();
		bRestoring = true;
		return;
	}
	if (Now >= Duration)
	{
		if (!Check(Game, TEXT("final"))) { return; }
		const bool bComplete = Mission == Game.NumMissions() && bJoker && bDelivered && bMoved && bRemoved && bRebuilt && bBlew && bRestored;
		Finish(bComplete, bComplete ? TEXT("ok") : TEXT("incomplete"));
		return;
	}
	if (Now >= PauseUntil)
	{
		Play(Game, *PC, *Player, DeltaSeconds);
		if (!bFinished) { Observe(Game); }
	}
}

bool FJIPPlayBot::Walk(AJIPCharacter& Player, const FVector& Destination, double Radius)
{
	const FVector Delta = Destination - Player.GetActorLocation();
	const double Distance = Delta.Size2D();
	if (Distance <= Radius)
	{
		BestDistance = 0.0;
		DetourUntil = 0.f;
		Blocked = 0;
		return true;
	}
	if (BestDistance == 0.0 || FVector::Dist2D(Destination, Goal) > 65.0)
	{
		Blocked = 0;
		Goal = Destination;
		DetourUntil = 0.f;
		BestDistance = Distance;
		WalkTime = Now;
	}
	FVector Direction = Delta.GetSafeNormal2D();
	if (Now < DetourUntil) { Direction = Detour; }
	else if (Distance < BestDistance - 12.0)
	{
		BestDistance = Distance;
		WalkTime = Now;
	}
	else if (Now - WalkTime > 0.9f)
	{
		// 同じ場所で足踏みしたら横へ。抜けなければ反対側を大きく回る。
		const double Sign = (Blocked % 2 == 0) ? 1.0 : -1.0;
		Detour = FVector(-Direction.Y * Sign, Direction.X * Sign, 0.0);
		DetourUntil = Now + 0.55f + 0.22f * static_cast<float>(Blocked % 4);
		WalkTime = DetourUntil;
		++Blocked;
		UE_LOG(LogJIP, Log, TEXT("JIPBot detour=%d distance=%.0f"), Blocked, Distance);
	}
	Player.AddMovementInput(Direction, Now < DetourUntil ? 1.f : FMath::Clamp(static_cast<float>((Distance - Radius) / 90.0), 0.25f, 1.f));
	return false;
}

void FJIPPlayBot::Sell(AJIPGameMode& Game, APlayerController& PC, AJIPCharacter& Player)
{
	const FVector Target = Game.GetTray()->GetDeliveryPoint();
	PC.SetControlRotation((Target - Player.GetViewLocation()).Rotation());
	if (!Game.GetTray()->IsInReach(Player.GetActorLocation()))
	{
		Walk(Player, Target, 120.0);
		return;
	}
	int32 Fake = 0;
	for (const jip::Card& C : Game.GetHeld()) { if (C.IsFakeJoker()) { ++Fake; } }
	Game.SellHeldAtTray(Player.GetActorLocation());
	if (!Game.GetHeld().empty()) { Fail(TEXT("sale_failed")); return; }
	Junk += Fake;
	bSelling = false;
	LastGather = Now;
	++Lane;
}

void FJIPPlayBot::Buy(AJIPGameMode& Game, jip::ESkill Skill)
{
	const int64 Cost = Game.GetSkills().NextPrice(Skill);
	if (!Game.TryBuySkill(Skill)) { Fail(TEXT("purchase_failed")); return; }
	Spent += Cost;
	Event(FString::Printf(TEXT("skill_%02d_lv%d"), static_cast<int32>(Skill), Game.GetSkills().Level(Skill)), Cost);
	UE_LOG(LogJIP, Log, TEXT("JIPBot bought %s cents=%lld"), UTF8_TO_TCHAR(jip::GetSkill(Skill).Name), Cost);
	PauseUntil = Now + 0.5f;
}

namespace
{
	// 山の左の斜面を探す。掘り進んだら狙う場所も奥へ移す。
	FVector BotSlope(const AJIPCardField& Field, float Y, float Height)
	{
		const jip::PileModel& Pile = Field.GetPile();
		for (float X = Pile.Config().OriginX; X < 0.f; X += 10.f)
		{
			const float Z = Pile.HeightAt(X, Y);
			if (Z >= Height) { return FVector(X, Y, Z); }
		}
		return FVector(0.f, Y, Pile.HeightAt(0.f, Y));
	}
}

void FJIPPlayBot::Gather(AJIPGameMode& Game, APlayerController& PC, AJIPCharacter& Player, float Dt, bool bVacuum)
{
	if ((bVacuum ? Game.GetVacuumRoom() : Game.GetHeldRoom()) <= (bVacuum ? 0 : 4))
	{
		bSelling = true;
		return;
	}
	const int32 Held = static_cast<int32>(Game.GetHeld().size());
	if (Held != LastHeld) { LastHeld = Held; LastGather = Now; }
	if (Now - LastGather > 6.f)
	{
		++Lane;
		LastGather = Now;
	}
	const float Y = 100.f + 42.f * static_cast<float>(Lane % 5);
	const FVector Spot = BotSlope(*Game.GetField(), Y, 32.f);
	const FVector Aim = Spot + FVector(8.f * FMath::Cos(Now * 2.f), 14.f * FMath::Sin(Now * 2.f), 0.f);
	PC.SetControlRotation((Aim - Player.GetViewLocation()).Rotation());
	if (!Walk(Player, Spot - FVector(98.f, 0.f, 0.f), 35.0)) { return; }
	const int32 Slot = bVacuum ? AJIPCharacter::SlotVacuum : AJIPCharacter::SlotThrow;
	if (Player.GetHotbarSlot() != Slot) { Player.SelectHotbar(Slot); return; }
	if (bVacuum) { Player.UseHeld(Dt, false); }
	else if (Now >= NextPick && Player.GetAimedCard() != INDEX_NONE)
	{
		Player.PickAimed();
		NextPick = Now + 1.f / Game.GetSkills().PickRate();
	}
}

void FJIPPlayBot::Build(AJIPGameMode& Game, APlayerController& PC, AJIPCharacter& Player, float Dt)
{
	using jip::EMachine;
	const bool bPractice = Mission == Game.NumMissions();
	const EMachine Kind = bPractice ? EMachine::Generator : static_cast<EMachine>(Game.GetMissionDef(Mission).Param);
	AJIPMachine* Collector = nullptr;
	AJIPMachine* Generator = nullptr;
	for (AJIPMachine* M : Game.GetMachines())
	{
		if (M->GetKind() == EMachine::Collector) { Collector = M; }
		if (M->GetKind() == EMachine::Generator) { Generator = M; }
	}
	if (Kind != EMachine::Collector && !Collector) { Fail(TEXT("missing_collector")); return; }

	FString Why;
	FVector Site = FVector::ZeroVector;
	const FVector Tray = Game.GetTray()->GetActorLocation();
	const FVector Base = Collector ? Collector->GetActorLocation() : Tray;
	float Yaw = 0.f;
	int64 Cost = Game.BuildCostFor(Kind);
	FVector End = FVector::ZeroVector;
	if (Kind == EMachine::Collector)
	{
		// 納品口に出口を向け、床が空いていて吸引範囲が山に届く位置を選ぶ。
		bool bFound = false;
		for (float Y : { -260.f, -180.f, -100.f, -20.f, 60.f })
		{
			const FVector Edge = BotSlope(*Game.GetField(), Y, 1.f);
			for (float Offset = 60.f; Offset <= 115.f; Offset += 5.f)
			{
				Site = FVector(Edge.X - Offset, Y, 0.f);
				if (FVector::Dist2D(Site, Tray) < 205.0) { continue; }
				Yaw = static_cast<float>((Site - Tray).Rotation().Yaw);
				FVector Target;
				if (Game.CanBuildAt(Kind, Site, Yaw, Why, jip::ConveyorLengthCm, false)
					&& Game.GetField()->FindCollectPoint(Site, jip::CollectorRadiusCm(0), Target)) { bFound = true; break; }
			}
			if (bFound) { break; }
		}
		if (!bFound) { Fail(TEXT("no_collector_site")); return; }
	}
	else if (Kind == EMachine::Generator)
	{
		bool bFound = false;
		for (float X : { -110.f, -180.f, -40.f, -250.f })
		{
			Site = Base + FVector(X, bPractice ? -370.f : -265.f, 0.f);
			if (Game.CanBuildAt(Kind, Site, 0.f, Why, jip::ConveyorLengthCm, false, Generator)) { bFound = true; break; }
		}
		if (!bFound) { Fail(TEXT("no_generator_site")); return; }
		if (bPractice && !bRemoved)
		{
			if (!Generator) { Fail(TEXT("missing_generator")); return; }
			if (!Player.IsBuildSelected()) { Player.SelectHotbar(AJIPCharacter::SlotBuild); return; }
			const AJIPCharacter::EBuildTool Tool = bMoved ? AJIPCharacter::EBuildTool::Demolish : AJIPCharacter::EBuildTool::Move;
			if (Player.GetBuildTool() != Tool) { Player.CycleBuildChoice(); return; }
			PC.SetControlRotation((Generator->GetActorLocation() - Player.GetViewLocation()).Rotation());
			if (!Walk(Player, Generator->GetActorLocation(), 215.0)) { return; }
			if (!bMoved)
			{
				if (!Game.TryMoveMachine(Generator, Site, 0.f) || FVector::Dist(Generator->GetActorLocation(), Site) > 1.0)
				{
					Fail(TEXT("move_failed"));
					return;
				}
				bMoved = true;
				Event(TEXT("moved_generator"));
			}
			else
			{
				const int64 Refund = Generator->GetCostCents();
				if (!Game.TryDemolish(Generator)) { Fail(TEXT("demolish_failed")); return; }
				Refunded += Refund;
				bRemoved = true;
				Event(TEXT("removed_generator"), Refund);
			}
			PauseUntil = Now + 0.5f;
			return;
		}
	}
	else if (Kind == EMachine::Conveyor)
	{
		TArray<FVector> Ports;
		Collector->GetOutputPorts(Ports);
		if (Ports.IsEmpty() || !Game.FindConveyorSnap(FVector(Ports[0].X, Ports[0].Y, 0.f), true, Base, Site)
			|| !Game.FindConveyorSnap(Tray, false, Site, End)) { Fail(TEXT("snap_failed")); return; }
		if (!Game.CanStartConveyorAt(Site, Why) || (!Game.CanBuildConveyorRun(Site, End, Why, Cost) && Game.GetChipsCents() >= Cost))
		{
			UE_LOG(LogJIP, Warning, TEXT("JIPBot conveyor: %s"), *Why);
			Fail(TEXT("no_belt_route"));
			return;
		}
	}
	else { Fail(TEXT("unknown_machine")); return; }

	if (Cost > Game.GetChipsCents())
	{
		Gather(Game, PC, Player, Dt, true);
		return;
	}
	if (!Player.IsBuildSelected()) { Player.SelectHotbar(AJIPCharacter::SlotBuild); return; }
	EMachine Choice;
	if (!Player.GetBuildChoice(Choice) || Choice != Kind) { Player.CycleBuildChoice(); return; }
	PC.SetControlRotation((Site - Player.GetViewLocation()).Rotation());
	if (!Walk(Player, Site, 260.0)) { return; }
	const bool bBuilt = Kind == EMachine::Conveyor ? Game.TryBuildConveyorRun(Site, End) : Game.TryBuildMachine(Kind, Site, Yaw);
	if (!bBuilt) { Fail(TEXT("build_failed")); return; }
	Spent += Cost;
	if (bPractice)
	{
		bRebuilt = true;
		Event(TEXT("rebuilt_generator"), Cost);
	}
}

void FJIPPlayBot::Play(AJIPGameMode& Game, APlayerController& PC, AJIPCharacter& Player, float Dt)
{
	using jip::ESkill;
	if (bSelling) { Sell(Game, PC, Player); return; }
	if (Mission < Game.NumMissions())
	{
		const FMissionDef& Def = Game.GetMissionDef(Mission);
		switch (Def.Kind)
		{
		case EMissionKind::PickCards:
			Gather(Game, PC, Player, Dt, false);
			return;
		case EMissionKind::Deliver:
			Sell(Game, PC, Player);
			return;
		case EMissionKind::BuySkill:
		{
			const ESkill Skill = static_cast<ESkill>(Def.Param);
			if (Game.GetChipsCents() >= Game.GetSkills().NextPrice(Skill)) { Buy(Game, Skill); }
			else { Gather(Game, PC, Player, Dt, Game.GetSkills().Has(ESkill::Vacuum)); }
			return;
		}
		case EMissionKind::UseVacuum:
			Gather(Game, PC, Player, Dt, true);
			return;
		case EMissionKind::BuildMachine:
			Build(Game, PC, Player, Dt);
			return;
		case EMissionKind::ConveyorDeliver:
		{
			// 回収機から離れて自動納品を待つ。山が後退したら範囲を広げる。
			if (Now - LastProgress > 15.f && !Game.GetSkills().Has(ESkill::CollectorRange))
			{
				if (Game.GetChipsCents() >= Game.GetSkills().NextPrice(ESkill::CollectorRange)) { Buy(Game, ESkill::CollectorRange); }
				else { Gather(Game, PC, Player, Dt, true); }
				return;
			}
			const FVector Watch = Game.GetTray()->GetActorLocation() + FVector(160.f, 320.f, 0.f);
			Walk(Player, Watch, 45.0);
			PC.SetControlRotation((Game.GetTray()->GetDeliveryPoint() - Player.GetViewLocation()).Rotation());
			return;
		}
		case EMissionKind::FindJoker:
		{
			FVector Target;
			if (!Game.GetGuideJokerTarget(Target)) { return; }
			PC.SetControlRotation((Target - Player.GetViewLocation()).Rotation());
			if (Player.GetHotbarSlot() != AJIPCharacter::SlotThrow) { Player.SelectHotbar(AJIPCharacter::SlotThrow); }
			if (!Walk(Player, Target, 115.0)) { return; }
			const jip::Card* Aimed = Game.GetField()->GetLiveCardData(Player.GetAimedCard());
			if (Aimed && Now >= NextPick)
			{
				if (!Aimed->IsJoker() && Game.GetHeldRoom() == 0) { bSelling = true; return; }
				Player.PickAimed();
				NextPick = Now + 1.f / Game.GetSkills().PickRate();
			}
			return;
		}
		default: Fail(TEXT("unknown_mission")); return;
		}
	}

	if (!bRebuilt) { Build(Game, PC, Player, Dt); return; }
	if (!Game.GetSkills().Has(ESkill::LeafBlower))
	{
		if (Game.GetChipsCents() >= Game.GetSkills().NextPrice(ESkill::LeafBlower)) { Buy(Game, ESkill::LeafBlower); }
		else { Gather(Game, PC, Player, Dt, true); }
		return;
	}
	if (!bBlew)
	{
		const FVector Aim = BotSlope(*Game.GetField(), 140.f, 32.f);
		PC.SetControlRotation((Aim - Player.GetViewLocation()).Rotation());
		if (!Walk(Player, Aim - FVector(100.f, 0.f, 0.f), 38.0)) { return; }
		if (Player.GetHotbarSlot() != AJIPCharacter::SlotBlower) { Player.SelectHotbar(AJIPCharacter::SlotBlower); return; }
		Player.UseHeld(Dt, false);
		if (Game.GetBotBlowerMs() >= 2000) { bBlew = true; Event(TEXT("blower")); }
		return;
	}
	// ミッションが終わったあとも納品を繰り返す。
	Gather(Game, PC, Player, Dt, true);
}

#endif
