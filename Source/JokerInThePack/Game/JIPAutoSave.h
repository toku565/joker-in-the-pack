#pragma once

#include "CoreMinimal.h"
#include "Cards/JIPCardField.h"
#include "Core/JIPCoreTypes.h"

/**
 * オートセーブ (ランの途中経過)。ランキング・設定を入れる JIPProfile とは別のファイル。
 *
 * 入れるもの: 山の掘った跡・地上のカード・チップ・スキル・見つけたジョーカー・手札と所持・装置 (種類・位置・向き・電源)・プレイヤーの位置
 * 入れないもの: 装置の中のカード。再開すると、装置の場所に散らばって出てくる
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
	TArray<jip::Card> Cards;              // 中に入っていたカード (再開すると床に散らばる)
};

struct FJIPRunSave
{
	uint64 Seed = 0;
	int64 TotalCards = 0;
	float Elapsed = 0.f;
	float SpeedRecord = -1.f;
	int64 ChipsCents = 0;
	TArray<int32> SkillLevels;
	TArray<int32> Jokers;                 // 見つけた順
	TArray<jip::Card> Stack;              // 右手の手札
	TArray<jip::Card> Held;               // 所持
	FVector PlayerLocation = FVector::ZeroVector;
	float Pitch = 0.f;
	float Yaw = 0.f;
	int32 Hotbar = 0;
	int32 MissionIndex = 0;
	int32 MissionProgress = 0;
	// ランキング用の記録 (そのランの途中経過)
	int64 PeakChips = 0;
	int64 TotalIncome = 0;
	int64 CardsSold = 0;
	int64 BestCpm = 0;
	int32 Builds = 0;
	int32 BeltMax = 0;
	int32 BestCardsPm = 0;
	TArray<FJIPSavedMachine> Machines;
	FJIPFieldSnapshot Field;

	void Write(FArchive& Ar) const;
	bool Read(FArchive& Ar);
};

namespace JIPAutoSave
{
	// タイトルの「つづきから」に出す概要
	struct FSummary
	{
		bool bValid = false;
		float Elapsed = 0.f;
		int64 ChipsCents = 0;
		int32 Jokers = 0;
		int32 JokersTotal = 0;
	};

	FString Path();
	FSummary ReadSummary();                              // ヘッダだけ読む (無い・壊れている・版が違うときは bValid = false)
	bool Read(FJIPRunSave& Out);                         // 全部読む
	void WriteAsync(const FJIPRunSave& Save, const FSummary& Summary);   // 別スレッドで圧縮して書く
	void WriteSync(const FJIPRunSave& Save, const FSummary& Summary);    // 書き終わるまで待つ (終了するとき)
	void Delete();
	void Flush();                                        // 書き込み中のものがあれば待つ
}
