#pragma once

#include "CoreMinimal.h"
#include "Cards/JIPCardField.h"
#include "Core/JIPCoreTypes.h"
#include "Core/JIPMachines.h"
#include "Core/JIPRules.h"
#include "Hash/Blake3.h"

// 開発用の道具 (テスト用チップ・ジョーカーを出すボタン・ジョーカーの目印) は、Shipping ビルドには入れない
#if UE_BUILD_SHIPPING
#define JIP_DEBUG_TOOLS 0
#else
#define JIP_DEBUG_TOOLS 1
#endif

namespace JIPLaunch
{
	const TCHAR* DebugArgs();
	bool IsAutoTest();
	bool IsSaveTest();
}

namespace JIPSaveFiles
{
	bool IsMissing(const FString& Filename);
}

/**
 * オートセーブ (ランの途中経過)。ランキング・設定を入れる JIPProfile とは別のファイル。
 *
 * 入れるもの: 山の掘った跡・地上のカード・チップ・スキル・見つけたジョーカー・手札と所持・売却待ち・装置 (種類・位置・向き・電源・支払額)・プレイヤーの位置
 * 装置の中のカードは、再開すると装置の場所に散らばって出てくる
 *
 * ファイル: Saved/SaveGames/JIPAutoSave.bin (ヘッダ + zlib 圧縮)。書き込みは別スレッドで行い、ゲームを止めない
 */

struct FJIPSavedMachine
{
	uint8 Kind = 0;                       // jip::EMachine
	FVector Location = FVector::ZeroVector;
	float Yaw = 0.f;
	float LengthCm = 0.f;                 // コンベアだけ
	bool bEnabled = true;
	int64 PaidCents = -1;
	TArray<jip::Card> Cards;              // 中に入っていたカード (再開すると床に散らばる)
	TArray<uint8> Extra;                  // 帯付き・箱の中の 52 枚 (装置の SaveExtra / LoadExtra)
};

struct FJIPEarning
{
	double Time = 0.0;
	int64 Cents = 0;
	bool bMachine = false;
};

struct FJIPRunSave
{
	uint64 Seed = 0;
	int64 TotalCards = 0;
	double Elapsed = 0.0;
	double SpeedRecord = -1.0;
	int64 ChipsCents = 0;
	TArray<int32> SkillLevels;
	TArray<int32> Jokers;                 // 見つけた順
	TArray<jip::Card> Stack;              // 右手の手札
	TArray<jip::Card> Held;               // 所持
	jip::Packages HeldPacks;
	FBlake3Hash RunOwner;
	bool bLegacyRun = false;              // 元の所有者を照合できなかったラン
	FVector PlayerLocation = FVector::ZeroVector;
	float Pitch = 0.f;
	float Yaw = 0.f;
	int32 Hotbar = 0;
	int32 MissionIndex = 0;
	int32 MissionProgress = 0;
	int32 VacuumCards = 0;
	bool bConveyorDelivered = false;
	bool bPileEmptyAcknowledged = false;
	bool bUnranked = false;
	TArray<FJIPEarning> Earnings;
	TArray<TPair<double, int32>> CardEvents;
	// ランキング用の記録 (そのランの途中経過)
	int64 PeakChips = 0;
	int64 TotalIncome = 0;
	int64 CardsSold = 0;
	int64 BestCpm = 0;
	int32 Builds = 0;
	int32 BeltMax = 0;
	int32 BestCardsPm = 0;
	TArray<FJIPSavedMachine> Machines;
	TArray<jip::Card> PendingMachine;
	TArray<jip::Card> PendingManual;
	float DeliveryTimer = 0.f;
	FJIPFieldSnapshot Field;

	void Write(FArchive& Ar) const;
	bool Read(FArchive& Ar, uint32 Version);
};

namespace JIPAutoSave
{
	enum class EReadIssue : uint8 { None, Corrupt, Unavailable, Unsupported, SetupMismatch };

	// タイトルの「つづきから」に出す概要
	struct FSummary
	{
		bool bValid = false;
		EReadIssue Issue = EReadIssue::None;
		float Elapsed = 0.f;
		int64 ChipsCents = 0;
		int32 Jokers = 0;
		int32 JokersTotal = 0;
	};

	FString Path();
	FSummary ReadSummary(const jip::RunSetup& Requested, bool bReadOnly = false);
	bool Read(FJIPRunSave& Out, FSummary& OutSummary, const jip::RunSetup& Requested, bool bReadOnly);
	void WriteAsync(FJIPRunSave&& Save, const FSummary& Summary, const jip::RunSetup& Requested);
	bool TakeSavedSummary(FSummary& Out);                // 書き込みに成功した最新の概要
	bool TakeWriteFailed();                              // 前に聞いてから、書き込みに失敗したか
	bool TryClearForNewGame(const jip::RunSetup& Requested, bool bDiscardSave);
	bool ArchiveForNewGame();
	bool Delete();
	bool Flush();                                        // 最後の書き込みの成否を返す (待つものがなければ成功)
}
