// cl /std:c++20 /utf-8 /W4 /WX /EHsc steam_queue_tests.cpp
#define JIP_STEAM_QUEUE_TEST
#include "../Source/JokerInThePack/Game/JIPSteam.h"
#include "../Source/JokerInThePack/Core/JIPRules.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <thread>

using namespace JIPSteamQueue;

static constexpr FPeriods Today{20270101, 1408, 202701, 0};
static constexpr int64_t Start = 1798761600000;

struct FFakeResult
{
	enum { k_iCallback = 42 };
	int Value = 0;
};

struct FFakeUtils
{
	bool Complete = false;
	bool Failed = false;
	bool Copied = true;
	bool ResultFailed = false;
	FFakeResult Reply{100};

	bool IsAPICallCompleted(uint64_t Call, bool* Error) const
	{
		assert(Call == 7);
		*Error = Failed;
		return Complete;
	}

	bool GetAPICallResult(uint64_t Call, void* Out, int Bytes, int Type, bool* Error) const
	{
		assert(Call == 7 && Bytes == sizeof(Reply) && Type == FFakeResult::k_iCallback);
		*Error = ResultFailed;
		std::memcpy(Out, &Reply, sizeof(Reply));
		return Copied;
	}
};

static void TestRequests()
{
	FRequest R;
	FFakeUtils Utils;
	FFakeResult Result;
	assert(!R.Start(0, 0) && R.Poll(&Utils, Result, 0) == EReply::Failed);
	assert(R.Start(7, 1));
	assert(R.Poll(&Utils, Result, 30) == EReply::Waiting);
	assert(R.Poll(&Utils, Result, 31) == EReply::Failed);
	assert(R.Poll(&Utils, Result, 60, false) == EReply::Waiting);   // 送信は完了まで次を出さない
	Utils.Complete = true;
	Utils.Failed = true;
	assert(R.Poll(&Utils, Result, 60) == EReply::Failed);
	Utils.Failed = false;
	Utils.Copied = false;
	assert(R.Poll(&Utils, Result, 60) == EReply::Failed);
	Utils.Copied = true;
	Utils.ResultFailed = true;
	assert(R.Poll(&Utils, Result, 60) == EReply::Failed);
	Utils.ResultFailed = false;
	assert(R.Poll(&Utils, Result, 60) == EReply::Done);
	Utils.Reply.Value = 200;
	assert(Result.Value == 100);
}

static void TestBoards()
{
	for (int64_t Cards : {2000000, 20000000, 200000000})
	{
		assert(jip::IsRankedCardCount(Cards));
		assert(!jip::IsRankedCardCount(Cards - 1) && !jip::IsRankedCardCount(Cards + 1));
	}
	FQueue Q;
	for (int I = 0; I < Boards; ++I)
	{
		assert(Index(SizeOf(I), PeriodOf(I), CategoryOf(I)) == I);
		Q.Data.Offer(I, Today[PeriodOf(I)], 10, true, false);
	}
	assert(!Q.Data.Expire(Today));
	assert(Q.Data.Expire({20270102, Today[1], Today[2], 0}));
	assert(Q.Data.Expire({20270104, Today[1] + 1, Today[2], 0}));
	assert(Q.Data.Expire({20270201, Today[1] + 5, 202702, 0}));
	for (int I = 0; I < Boards; ++I)
	{
		assert(Q.Data.Scores[I].Pending == (PeriodOf(I) == 3 ? 1u : 0u));
	}
}

struct FTestHash
{
	int Value = 0;
	bool IsZero() const { return Value == 0; }
	bool operator==(const FTestHash&) const = default;
};

static void TestStatsReply()
{
	FStatsReply Reply;
	assert(!Reply.IsWaiting());
	Reply.Arm(480, 123);
	Reply.Receive(481, true);
	assert(Reply.IsWaiting() && Reply.Poll(480, 123) == EReply::Waiting);
	std::thread Worker([&Reply]() { Reply.Receive(480, false); });
	Worker.join();
	assert(!Reply.IsWaiting());
	Reply.Receive(480, true);
	assert(Reply.Poll(480, 123) == EReply::Failed);
	Reply.Arm(480, 123);
	Reply.Receive(480, true);
	assert(Reply.Poll(480, 124) == EReply::Failed);
	assert(!Reply.IsWaiting() && Reply.Poll(480, 123) == EReply::Done);
	Reply.Arm(0, 0);
	Reply.Receive(480, true);
	assert(Reply.Poll(480, 123) == EReply::Failed);

	FData D;
	D.Owner = 123;
	D.App = 480;
	D.Earned = 3;
	D.PendingStats = 2;
	assert(D.Valid(123, 480, 46));
	D.PendingStats = 4;
	assert(!D.Valid(123, 480, 46));
}

static void TestOwner()
{
	FData A;
	FData B;
	assert(!A.AddHand(0) && !A.AddHand(9));
	for (int I = 0; I < 1000; ++I) { assert(A.AddHand(I % 8 + 1)); }
	assert(A.Hands == 1000 && A.HandMask == 255 && !A.AddHand(1));
	assert(!A.AddJoker(0) && !A.AddJoker(11));
	for (int I = 1; I <= 10; ++I) { assert(A.AddJoker(I) && !A.AddJoker(I)); }
	assert(A.Jokers == 1023 && !B.Hands && !B.Jokers);
	FRun Run;
	assert(!A.Owns(Run));
	Run.Cards = 20000000;
	Run.Elapsed = 123.456;
	A.Remember(Run);
	assert(A.Owns(Run) && !B.Owns(Run));
	const FTestHash Me{ 7 }, Other{ 8 };
	FTestHash Saved;
	bool Legacy = false;
	assert(A.MatchRun(Run, Me, Saved, Legacy) && !Legacy);
	assert(B.MatchRun(Run, Me, Saved, Legacy) && !Legacy);   // 別PC
	assert(!A.MatchRun(Run, Other, Saved, Legacy) && Saved == Me);
	Saved = {};
	assert(B.MatchRun(Run, Me, Saved, Legacy) && Legacy);
	assert(A.MatchRun(Run, Me, Saved, Legacy) && Legacy);
	Saved = {};
	assert(B.MatchRun({}, Me, Saved, Legacy) && !Legacy);
	FRun Changed = Run;
	++Changed.Peak;
	assert(!A.Owns(Changed));
	for (int I = 0; I < 3; ++I)
	{
		Changed.Elapsed += 1.0;
		A.Remember(Changed);
		A.Remember(Changed);
	}
	assert(A.Owns(Run));
	Changed.Elapsed += 1.0;
	A.Remember(Changed);
	assert(!A.Owns(Run));
}

static void TestPriority()
{
	FQueue Q;
	auto& D = Q.Data;
	D.Offer(0, Today[0], 5, true, false);
	D.Offer(1, Today[0], 0, true, true);
	D.Offer(2, Today[0], 10, true, false);
	D.Offer(2, Today[0], 9, true, true);
	D.Offer(7, Today[0], 60, false, true);
	D.Offer(7, Today[0], 75, false, false);
	assert(Q.Begin(0) == 2 && Q.Sent.Best == 10);
	assert(Q.Begin(0) == -1);
	Q.Finish(false, 0);   // 検索失敗
	assert(Q.Begin(1) == 7);
	D.Offer(7, Today[0], 55, false, false);
	assert(Q.Reserve(Start, 1) && Q.Sent.Best == 55);
	assert(!Q.Reserve(Start, 1) && Q.Begin(1) == -1);
	D.Offer(7, Today[0], 50, false, false);
	Q.Finish(true, 1);
	assert(Q.Begin(2) == 7 && Q.Sent.Best == 50);
	assert(Q.Reserve(Start, 2));
	Q.Finish(true, 2);
	D.Offer(7, Today[0], 51, false, true);
	assert(!D.Scores[7].Pending);
	assert(Q.Begin(3) == 0);
	assert(Q.Reserve(Start, 3));
	Q.Finish(false, 3);
	assert(Q.Begin(29) == -1);
	assert(Q.Begin(30) == 2);
	assert(Q.Reserve(Start, 30));
	Q.Finish(true, 30);
	assert(Q.Begin(33) == 0);
	D.Offer(0, Today[0] + 1, 1, true, false);
	assert(!Q.Reserve(Start, 33));   // 検索中に日付変更
	Q.Finish(false, 33);
	assert(Q.Begin(34) == 0 && Q.Reserve(Start, 34));
	D.Offer(0, Today[0] + 2, 1, true, false);
	Q.Finish(true, 34);   // 同じ値でも翌日の分は消さない
	assert(Q.Begin(35) == 0);
}

static void TestWindow()
{
	FQueue Q;
	Q.Data.App = 480;
	Q.Data.Owner = 123;
	for (int I = 0; I < 40; ++I) { Q.Data.Offer(I, Today[PeriodOf(I)], 100, true, false); }
	for (int I = 0; I < 10; ++I)
	{
		assert(Q.Begin(I) == I);
		assert(Q.Reserve(Start + 1000 * I, I));
		Q.Issued(Start + 1000 * I, I);
		if (I != 9) { Q.Finish(I != 3, I); }
	}
	// 送信中に終了。成功未確認の分と失敗分、直近10件の枠は残る。
	FQueue Restart;
	std::memcpy(&Restart.Data, &Q.Data, sizeof(FData));
	assert(Restart.Data.Valid(123, 480, 46));
	assert(!Restart.Data.Valid(124, 480, 46));
	assert(!Restart.Data.Valid(123, 481, 46));
	assert(Restart.Data.Scores[3].Pending && Restart.Data.Scores[9].Pending);
	Restart.RestoreWindow(Start + 10000, 0);
	assert(Restart.Begin(589.999) == -1);
	assert(Restart.Begin(590) == 10 && Restart.Reserve(Start + 600000, 590));
	Restart.Finish(true, 590);
	assert(Restart.Begin(590.999) == -1);
	assert(Restart.Begin(591) == 11);

	Q.Finish(true, 10);
	assert(Q.Begin(599.99) == -1 && Q.Begin(600) == 10);
	Q.RestoreWindow(Start - 1000, 0);
	assert(Q.FreeToken(599) == -1 && Q.FreeToken(600) >= 0);
	Q.Data.Cursor = Boards;
	assert(!Q.Data.Valid(123, 480, 46));
	Q.Data.Cursor = 0;
	Q.Data.Scores[0].Pending = 3;
	assert(!Q.Data.Valid(123, 480, 46));
}

int main()
{
	TestRequests();
	TestStatsReply();
	TestBoards();
	TestOwner();
	TestPriority();
	TestWindow();
	std::puts("steam_queue_tests: PASS");
}
