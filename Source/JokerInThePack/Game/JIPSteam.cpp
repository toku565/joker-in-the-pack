#include "Game/JIPSteam.h"

#include "JokerInThePack.h"
#include "Misc/DateTime.h"
#include "OnlineSubsystem.h"

#if JIP_WITH_STEAM
THIRD_PARTY_INCLUDES_START
#include "steam/steam_api.h"
THIRD_PARTY_INCLUDES_END
#endif

namespace
{
	bool GSteamReady = false;

	struct FBoardState
	{
		JIPSteam::FBoardView View;
		double FetchedAt = -1.0;
#if JIP_WITH_STEAM
		TArray<CSteamID> TopIds;
		CSteamID MineId;
#endif
	};
	TMap<FString, FBoardState> GBoards;
}

#if JIP_WITH_STEAM
namespace
{
	TMap<FString, SteamLeaderboard_t> GHandles;

	ELeaderboardSortMethod SortOf(bool bHigherIsBetter) { return bHigherIsBetter ? k_ELeaderboardSortMethodDescending : k_ELeaderboardSortMethodAscending; }
	ELeaderboardDisplayType DisplayOf(bool bTime) { return bTime ? k_ELeaderboardDisplayTypeTimeSeconds : k_ELeaderboardDisplayTypeNumeric; }

	// 点数を送る (ボードを探してから)
	class FSubmitCall
	{
	public:
		FString Board;
		int64 Score = 0;
		bool bHigher = true;
		bool bTime = false;
		CCallResult<FSubmitCall, LeaderboardFindResult_t> FindResult;
		CCallResult<FSubmitCall, LeaderboardScoreUploaded_t> UploadResult;

		void Start()
		{
			SteamAPICall_t Call = SteamUserStats()->FindOrCreateLeaderboard(TCHAR_TO_UTF8(*Board), SortOf(bHigher), DisplayOf(bTime));
			FindResult.Set(Call, this, &FSubmitCall::OnFound);
		}
		void OnFound(LeaderboardFindResult_t* R, bool bIOFailure)
		{
			if (bIOFailure || !R || !R->m_bLeaderboardFound)
			{
				UE_LOG(LogJIP, Warning, TEXT("Steam: leaderboard %s was not found"), *Board);
				delete this;
				return;
			}
			GHandles.Add(Board, R->m_hSteamLeaderboard);
			SteamAPICall_t Call = SteamUserStats()->UploadLeaderboardScore(R->m_hSteamLeaderboard, k_ELeaderboardUploadScoreMethodKeepBest, static_cast<int32>(FMath::Clamp<int64>(Score, MIN_int32, MAX_int32)), nullptr, 0);
			UploadResult.Set(Call, this, &FSubmitCall::OnUploaded);
		}
		void OnUploaded(LeaderboardScoreUploaded_t* R, bool bIOFailure)
		{
			if (bIOFailure || !R || !R->m_bSuccess) { UE_LOG(LogJIP, Warning, TEXT("Steam: could not upload to %s"), *Board); }
			else { UE_LOG(LogJIP, Log, TEXT("Steam: %s = %lld (rank %d%s)"), *Board, static_cast<long long>(Score), R->m_nGlobalRankNew, R->m_bScoreChanged ? TEXT(", new best") : TEXT("")); }
			delete this;
		}
	};

	// 上位と自分の順位を取る
	class FFetchCall
	{
	public:
		FString Board;
		bool bHigher = true;
		bool bTime = false;
		int32 TopCount = 10;
		bool bGettingMine = false;
		CCallResult<FFetchCall, LeaderboardFindResult_t> FindResult;
		CCallResult<FFetchCall, LeaderboardScoresDownloaded_t> DownResult;
		SteamLeaderboard_t Handle = 0;

		void Start()
		{
			if (const SteamLeaderboard_t* H = GHandles.Find(Board)) { Handle = *H; Download(false); return; }
			SteamAPICall_t Call = SteamUserStats()->FindOrCreateLeaderboard(TCHAR_TO_UTF8(*Board), SortOf(bHigher), DisplayOf(bTime));
			FindResult.Set(Call, this, &FFetchCall::OnFound);
		}
		void Fail()
		{
			FBoardState& B = GBoards.FindOrAdd(Board);
			B.View.bLoading = false;
			B.View.bFailed = true;
			delete this;
		}
		void OnFound(LeaderboardFindResult_t* R, bool bIOFailure)
		{
			if (bIOFailure || !R || !R->m_bLeaderboardFound) { Fail(); return; }
			Handle = R->m_hSteamLeaderboard;
			GHandles.Add(Board, Handle);
			Download(false);
		}
		void Download(bool bMine)
		{
			bGettingMine = bMine;
			SteamAPICall_t Call = bMine
				? SteamUserStats()->DownloadLeaderboardEntries(Handle, k_ELeaderboardDataRequestGlobalAroundUser, 0, 0)
				: SteamUserStats()->DownloadLeaderboardEntries(Handle, k_ELeaderboardDataRequestGlobal, 1, TopCount);
			DownResult.Set(Call, this, &FFetchCall::OnDownloaded);
		}
		void OnDownloaded(LeaderboardScoresDownloaded_t* R, bool bIOFailure)
		{
			if (bIOFailure || !R) { Fail(); return; }
			FBoardState& B = GBoards.FindOrAdd(Board);
			if (!bGettingMine)
			{
				B.View.Top.Reset();
				B.TopIds.Reset();
				for (int32 I = 0; I < R->m_cEntryCount; ++I)
				{
					LeaderboardEntry_t E;
					if (!SteamUserStats()->GetDownloadedLeaderboardEntry(R->m_hSteamLeaderboardEntries, I, &E, nullptr, 0)) { continue; }
					JIPSteam::FEntry Out;
					Out.Rank = E.m_nGlobalRank;
					Out.Score = E.m_nScore;
					Out.bIsMe = E.m_steamIDUser == SteamUser()->GetSteamID();
					B.View.Top.Add(Out);
					B.TopIds.Add(E.m_steamIDUser);
					SteamFriends()->RequestUserInformation(E.m_steamIDUser, true);   // 名前を取り寄せておく
				}
				Download(true);   // 続けて、自分の順位を取る
				return;
			}
			B.View.bHasMine = false;
			if (R->m_cEntryCount > 0)
			{
				LeaderboardEntry_t E;
				if (SteamUserStats()->GetDownloadedLeaderboardEntry(R->m_hSteamLeaderboardEntries, 0, &E, nullptr, 0) && E.m_steamIDUser == SteamUser()->GetSteamID())
				{
					B.View.bHasMine = true;
					B.View.Mine.Rank = E.m_nGlobalRank;
					B.View.Mine.Score = E.m_nScore;
					B.View.Mine.bIsMe = true;
				}
			}
			B.View.bLoading = false;
			B.View.bFailed = false;
			B.FetchedAt = FPlatformTime::Seconds();
			delete this;
		}
	};
}
#endif

void JIPSteam::Init()
{
#if JIP_WITH_STEAM
	if (GSteamReady) { return; }
	// オンラインサブシステム (Steam) を読み込む。そのときに Steam の API が初期化される
	IOnlineSubsystem* OSS = IOnlineSubsystem::Get(FName(TEXT("Steam")));
	if (!OSS) { UE_LOG(LogJIP, Log, TEXT("Steam: not available (offline mode)")); return; }
	if (!SteamUser() || !SteamUserStats() || !SteamFriends())
	{
		UE_LOG(LogJIP, Log, TEXT("Steam: the Steam API is not initialized (offline mode)"));
		return;
	}
	GSteamReady = true;
	UE_LOG(LogJIP, Log, TEXT("Steam: ready. user=%s appid=%u"), *PlayerName(), SteamUtils() ? SteamUtils()->GetAppID() : 0);
#endif
}

void JIPSteam::Shutdown() { GSteamReady = false; }

void JIPSteam::Tick()
{
#if JIP_WITH_STEAM
	if (GSteamReady) { SteamAPI_RunCallbacks(); }
#endif
}

bool JIPSteam::IsReady() { return GSteamReady; }

FString JIPSteam::PlayerName()
{
#if JIP_WITH_STEAM
	if (GSteamReady && SteamFriends()) { return UTF8_TO_TCHAR(SteamFriends()->GetPersonaName()); }
#endif
	return FString();
}

void JIPSteam::UnlockAchievement(const FString& ApiName)
{
#if JIP_WITH_STEAM
	if (!GSteamReady || !SteamUserStats()) { return; }
	bool bAlready = false;
	if (SteamUserStats()->GetAchievement(TCHAR_TO_UTF8(*ApiName), &bAlready) && bAlready) { return; }
	if (SteamUserStats()->SetAchievement(TCHAR_TO_UTF8(*ApiName)))
	{
		SteamUserStats()->StoreStats();
		UE_LOG(LogJIP, Log, TEXT("Steam: achievement %s unlocked"), *ApiName);
	}
	else
	{
		UE_LOG(LogJIP, Log, TEXT("Steam: achievement %s is not registered for this app (ignored)"), *ApiName);
	}
#endif
}

void JIPSteam::SubmitScore(const FString& Board, int64 Score, bool bHigherIsBetter, bool bTime)
{
#if JIP_WITH_STEAM
	if (!GSteamReady || !SteamUserStats()) { return; }
	FSubmitCall* Call = new FSubmitCall();
	Call->Board = Board;
	Call->Score = Score;
	Call->bHigher = bHigherIsBetter;
	Call->bTime = bTime;
	Call->Start();
#endif
}

void JIPSteam::RequestBoard(const FString& Board, bool bHigherIsBetter, bool bTime, int32 TopCount)
{
#if JIP_WITH_STEAM
	if (!GSteamReady || !SteamUserStats()) { return; }
	FBoardState& B = GBoards.FindOrAdd(Board);
	if (B.View.bLoading) { return; }
	B.View.bLoading = true;
	B.View.bFailed = false;
	FFetchCall* Call = new FFetchCall();
	Call->Board = Board;
	Call->bHigher = bHigherIsBetter;
	Call->bTime = bTime;
	Call->TopCount = TopCount;
	Call->Start();
#endif
}

JIPSteam::FBoardView JIPSteam::GetBoard(const FString& Board)
{
	FBoardView Out;
	const FBoardState* B = GBoards.Find(Board);
	if (!B) { return Out; }
	Out = B->View;
#if JIP_WITH_STEAM
	for (int32 I = 0; I < Out.Top.Num() && I < B->TopIds.Num(); ++I)
	{
		Out.Top[I].Name = SteamFriends() ? UTF8_TO_TCHAR(SteamFriends()->GetFriendPersonaName(B->TopIds[I])) : FString();
	}
	if (Out.bHasMine) { Out.Mine.Name = PlayerName(); }
#endif
	Out.AgeSeconds = B->FetchedAt >= 0.0 ? FPlatformTime::Seconds() - B->FetchedAt : -1.0;
	return Out;
}
