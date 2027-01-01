#pragma once

#include <array>
#include <cstdint>
#include <type_traits>
#include <mutex>
#include <cstddef>

// ボードの並びと実績の番号は送信待ちファイルにも使う。
namespace JIPSteamQueue
{
	constexpr int Categories = 10;
	constexpr int Periods = 4;
	constexpr int Sizes = 3;
	constexpr int Boards = Categories * Periods * Sizes;
	using FPeriods = std::array<int32_t, Periods>;

	constexpr int Index(int Size, int Period, int Category) { return (Size * Periods + Period) * Categories + Category; }
	constexpr int SizeOf(int Slot) { return Slot / (Periods * Categories); }
	constexpr int PeriodOf(int Slot) { return Slot / Categories % Periods; }
	constexpr int CategoryOf(int Slot) { return Slot % Categories; }

	enum class EReply : uint8_t { Waiting, Failed, Done };

	// StoreStats は呼び出し番号を返さない。1件ずつ送り、通知側では結果だけ渡す
	struct FStatsReply
	{
		void Arm(uint64_t Game, uint64_t User)
		{
			std::lock_guard Guard(Lock);
			GameId = Game;
			Owner = User;
			Result = EReply::Waiting;
		}

		void Receive(uint64_t Game, bool Success)
		{
			std::lock_guard Guard(Lock);
			if (GameId && Game == GameId && Result == EReply::Waiting)
			{
				Result = Success ? EReply::Done : EReply::Failed;
			}
		}

		bool IsWaiting()
		{
			std::lock_guard Guard(Lock);
			return GameId && Result == EReply::Waiting;
		}

		EReply Poll(uint64_t Game, uint64_t User)
		{
			std::lock_guard Guard(Lock);
			return GameId && Game == GameId && Owner == User ? Result : EReply::Failed;
		}
	private:
		std::mutex Lock;
		uint64_t GameId = 0;
		uint64_t Owner = 0;
		EReply Result = EReply::Waiting;
	};

	struct FRequest
	{
		uint64_t Call = 0;
		double Deadline = 0.0;

		bool Start(uint64_t NewCall, double Now)
		{
			Call = NewCall;
			Deadline = Now + 30.0;
			return Call != 0;
		}

		template<typename TUtils, typename TResult>
		EReply Poll(TUtils* Utils, TResult& Out, double Now, bool AllowTimeout = true) const
		{
			if (!Utils || Call == 0) { return EReply::Failed; }
			bool bFailed = false;
			if (!Utils->IsAPICallCompleted(Call, &bFailed))
			{
				return bFailed || (AllowTimeout && Now >= Deadline) ? EReply::Failed : EReply::Waiting;
			}
			if (bFailed) { return EReply::Failed; }
			if (!Utils->GetAPICallResult(Call, &Out, static_cast<int>(sizeof(Out)), TResult::k_iCallback, &bFailed) || bFailed)
			{
				return EReply::Failed;
			}
			return EReply::Done;
		}
	};

	struct FScore
	{
		int32_t PeriodKey = 0;
		int32_t Best = 0;
		uint32_t Pending = 0;   // 0 = 送信済み、1 = 途中、2 = 最終
	};

	// 所有者のない旧セーブは直近の控えと照合する。
	struct FRun
	{
		uint64_t Seed = 0;
		int64_t Cards = 0;
		double Elapsed = 0.0;
		double Speed = 0.0;
		int64_t Chips = 0;
		int64_t Peak = 0;
		int64_t Income = 0;
		int64_t Sold = 0;
		int64_t Cpm = 0;
		int32_t Builds = 0;
		int32_t Belt = 0;
		int32_t CardsPm = 0;
		int32_t Jokers = 0;
		bool operator==(const FRun&) const = default;
	};

	// 固定長。ボード名・並び順・表示形式はファイルから受け取らない。
	struct FData
	{
		uint64_t Owner = 0;
		uint64_t Earned = 0;
		uint32_t App = 0;
		uint32_t Version = 2;
		uint32_t Hands = 0;
		uint32_t HandMask = 0;
		uint32_t Jokers = 0;
		int32_t Cursor = 0;
		std::array<int64_t, 10> Attempts{};   // UTC ミリ秒。失敗も数える
		std::array<FScore, Boards> Scores{};
		std::array<FRun, 4> Recent{};
		uint64_t PendingStats = 0;   // 版2で末尾に追加。成功通知まで残す

		bool AddHand(int Hand)
		{
			if (Hand < 1 || Hand > 8 || (Hands >= 1000 && HandMask == 255)) { return false; }
			if (Hands < 1000) { ++Hands; }
			HandMask |= 1u << (Hand - 1);
			return true;
		}

		bool AddJoker(int JokerId)
		{
			if (JokerId < 1 || JokerId > 10) { return false; }
			const uint32_t Bit = 1u << (JokerId - 1);
			if (Jokers & Bit) { return false; }
			Jokers |= Bit;
			return true;
		}

		bool Owns(const FRun& Run) const
		{
			if (Run.Cards <= 0) { return false; }
			for (const FRun& Saved : Recent) { if (Saved == Run) { return true; } }
			return false;
		}

		// 本体の印を優先。旧版の引き継ぎ後も、照合できなかった記録は区別する
		template<class THash>
		bool MatchRun(const FRun& AtResume, const THash& Current, THash& Saved, bool& Legacy) const
		{
			if (Saved.IsZero())
			{
				Legacy = AtResume.Cards > 0 && !Owns(AtResume);
				Saved = Current;
			}
			return Saved == Current;
		}

		void Remember(const FRun& Run)
		{
			if (Recent[0] == Run) { return; }
			for (int I = 3; I > 0; --I) { Recent[I] = Recent[I - 1]; }
			Recent[0] = Run;
		}

		bool Valid(uint64_t UserId, uint32_t AppId, int AchievementCount) const
		{
			if (!UserId || !AppId || Owner != UserId || App != AppId || Version != 2 || (PendingStats & ~Earned) ||
				Cursor < 0 || Cursor >= Boards || Hands > 1000 || HandMask > 255 || Jokers > 1023 ||
				AchievementCount < 1 || AchievementCount >= 64 || (Earned >> AchievementCount)) { return false; }
			for (int64_t At : Attempts) { if (At < 0) { return false; } }
			for (const FScore& Row : Scores)
			{
				if (Row.Best < 0 || Row.Pending > 2 || (!Row.Best && Row.Pending)) { return false; }
			}
			return true;
		}

		bool Expire(const FPeriods& Current)
		{
			bool Changed = false;
			for (int I = 0; I < Boards; ++I)
			{
				if (Scores[I].Best && Scores[I].PeriodKey != Current[PeriodOf(I)])
				{
					Scores[I] = {};
					Changed = true;
				}
			}
			return Changed;
		}

		void Offer(int Slot, int32_t Key, int32_t Value, bool Higher, bool Final)
		{
			if (Value <= 0) { return; }
			FScore& Row = Scores[Slot];
			if (Row.PeriodKey != Key) { Row = {}; }
			if (!Row.Best || (Higher ? Value > Row.Best : Value < Row.Best))
			{
				Row.PeriodKey = Key;
				Row.Best = Value;
				if (!Row.Pending) { Row.Pending = 1; }
			}
			if (Final && Row.Pending) { Row.Pending = 2; }
		}
	};
	constexpr std::size_t DataV1Bytes = offsetof(FData, PendingStats);
	static_assert(std::is_trivially_copyable_v<FData> && DataV1Bytes == 120 + 12 * Boards + 4 * 88 && sizeof(FData) == DataV1Bytes + 8);

	struct FQueue
	{
		FData Data;
		int Active = -1;
		FScore Sent;
		int ReservedToken = -1;
		std::array<double, Boards> RetryAt{};
		std::array<double, 10> AvailableAt{};

		// 再起動時だけ UTC から復元し、以後は単調時計で測る。
		void RestoreWindow(int64_t NowMs, double Now)
		{
			for (int I = 0; I < 10; ++I)
			{
				const int64_t At = Data.Attempts[I];
				const int64_t Age = NowMs > At ? NowMs - At : 0;
				AvailableAt[I] = !At || Age >= 600000 ? Now : Now + static_cast<double>(600000 - Age) / 1000.0;
			}
		}

		int FreeToken(double Now) const
		{
			for (int I = 0; I < 10; ++I) { if (Now >= AvailableAt[I]) { return I; } }
			return -1;
		}

		// 最終記録を優先。同じ優先度では前回の次から一巡する。
		int Begin(double Now)
		{
			if (Active >= 0 || FreeToken(Now) < 0) { return -1; }
			uint32_t Priority = 0;
			for (int N = 0; N < Boards; ++N)
			{
				const int I = (Data.Cursor + N) % Boards;
				if (Data.Scores[I].Pending > Priority && Now >= RetryAt[I])
				{
					Active = I;
					Priority = Data.Scores[I].Pending;
					if (Priority == 2) { break; }
				}
			}
			if (Active >= 0)
			{
				Data.Cursor = (Active + 1) % Boards;
				Sent = Data.Scores[Active];
			}
			return Active;
		}

		bool Reserve(int64_t NowMs, double Now)
		{
			const int Token = FreeToken(Now);
			if (ReservedToken >= 0 || Active < 0 || Token < 0 || Data.Scores[Active].PeriodKey != Sent.PeriodKey ||
				!Data.Scores[Active].Pending) { return false; }
			Sent = Data.Scores[Active];
			ReservedToken = Token;
			Data.Attempts[Token] = NowMs;
			AvailableAt[Token] = Now + 600.0;
			return true;
		}

		void Issued(int64_t NowMs, double Now)
		{
			if (ReservedToken < 0) { return; }
			Data.Attempts[ReservedToken] = NowMs;
			AvailableAt[ReservedToken] = Now + 600.0;
		}

		void Finish(bool Success, double Now)
		{
			if (Active < 0) { return; }
			FScore& Row = Data.Scores[Active];
			if (Row.PeriodKey == Sent.PeriodKey)
			{
				if (Success && Row.Best == Sent.Best) { Row.Pending = 0; }
				RetryAt[Active] = Success ? 0.0 : Now + 30.0;
			}
			ReservedToken = -1;
			Active = -1;
		}
	};
}

#ifndef JIP_STEAM_QUEUE_TEST
#include "CoreMinimal.h"
#include "Game/JIPRanking.h"

struct FJIPRunSave;

namespace JIPSteam
{
	struct FEntry
	{
		int32 Rank = 0;
		FString Name;
		int64 Score = 0;
		bool bIsMe = false;
	};

	struct FBoardView
	{
		TArray<FEntry> Top;       // 上位
		bool bHasMine = false;    // 自分が載っているか
		FEntry Mine;
		bool bLoading = false;    // 取得中
		bool bFailed = false;
		double AgeSeconds = -1.0; // 最後に取得してからの秒 (まだなら -1)
	};

	void Init(bool bAllowWrites);
	void Shutdown();
	void Tick();
	bool IsReady();
	FString PlayerName();

	void BeginRun(const FJIPRunSave* Load);
	void RememberRun(FJIPRunSave& Save);
	void UnlockAchievement(int32 Index);
	void RecordHand(int32 Hand);
	void RecordJoker(int32 JokerId);
	void SubmitScores(int32 Size, const int64 (&Values)[JIPRanking::NumCats], bool bFinal);
	void RequestBoard(const FString& Board, bool bHigherIsBetter, bool bTime = false, int32 TopCount = 10);
	FBoardView GetBoard(const FString& Board);
}
#endif
