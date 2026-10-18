#pragma once

#include "CoreMinimal.h"

/**
 * Steam との橋渡し (実績・リーダーボード)。Steam が起動していない・Steam 版でないときは、何もせずに動く (失敗しても、ゲームには出さない)。
 * 開発中はテスト用のアプリ ID 480 (Spacewar) で動かす。実績の名前 (ApiName) は、本物のアプリを作ったあと、Steamworks の管理画面に登録する。
 */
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

	void Init();                  // 起動時に1回。Steam が使えなければ、何もしない
	void Shutdown();
	void Tick();                  // 毎フレーム (Steam のコールバックを回す)
	bool IsReady();
	FString PlayerName();

	// 実績を取得済みにする。Steam に実績が登録されていなければ、黙って何もしない
	void UnlockAchievement(const FString& ApiName);

	// リーダーボード。Board は名前 (例: "peak_chips_all")。無ければ Steam 側に作られる
	// bHigherIsBetter: 大きいほど上位 (false = 小さいほど上位。最速タイムなど)。bTime: 値を秒として表示する
	void SubmitScore(const FString& Board, int64 Score, bool bHigherIsBetter, bool bTime = false);
	// 上位と自分の順位を取得し始める。終わったら GetBoard で読める
	void RequestBoard(const FString& Board, bool bHigherIsBetter, bool bTime = false, int32 TopCount = 10);
	FBoardView GetBoard(const FString& Board);
}
