#include "Game/JIPSteam.h"

#include "Game/JIPAchievements.h"
#include "JokerInThePack.h"

#include "Game/JIPAutoSave.h"

namespace JIPSteam
{
	// Steam がない環境を経由しても、元の所有者を引き継ぐ
	static FBlake3Hash RunOwner;
	static bool bLegacyRun = false;
}

#if JIP_WITH_STEAM
#include "HAL/FileManager.h"
#include "Misc/CoreMisc.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "OnlineSubsystem.h"
#include "SteamSharedModule.h"
#include "Windows/WindowsHWrapper.h"

THIRD_PARTY_INCLUDES_START
#include "steam/steam_api.h"
#include <dpapi.h>
THIRD_PARTY_INCLUDES_END

namespace JIPSteam
{
	namespace Queue = JIPSteamQueue;
	static_assert(Queue::Categories == JIPRanking::NumCats && Queue::Periods == JIPRanking::NumPeriods && Queue::Sizes == JIPRanking::NumSizes);
	static_assert(JIPAch::Count == 46);

	static Queue::FPeriods PeriodsNow(const FDateTime& Utc)
	{
		Queue::FPeriods Keys{};
		for (int32 P = 0; P < Queue::Periods; ++P) { Keys[P] = JIPRanking::PeriodKey(P, Utc); }
		return Keys;
	}

	static int64 UtcMs()
	{
		return FDateTime::UtcNow().GetTicks() / 10000;
	}

	// ランキングは OSS と同じ方法で結果をゲームスレッドにコピーする。
	using Queue::EReply;
	using Queue::FRequest;
	static_assert(k_uAPICallInvalid == 0);

	static SteamAPICall_t FindBoard(const FString& Board, bool bHigher, bool bTime)
	{
		return SteamUserStats()->FindOrCreateLeaderboard(TCHAR_TO_UTF8(*Board),
			bHigher ? k_ELeaderboardSortMethodDescending : k_ELeaderboardSortMethodAscending,
			bTime ? k_ELeaderboardDisplayTypeTimeSeconds : k_ELeaderboardDisplayTypeNumeric);
	}

	struct FBoardState
	{
		FBoardView View;
		FRequest Request;
		double FetchedAt = -1.0;
		double RetryAt = 0.0;
		int32 Count = 10;
		SteamLeaderboard_t Handle = 0;
		bool bGettingMine = false;
		TArray<CSteamID> Ids;
		TArray<LeaderboardEntry_t> Staged;

		void Fail(double Now)
		{
			View.bLoading = false;
			View.bFailed = true;
			RetryAt = Now + 30.0;
			Staged.Reset();
			Handle = 0;
		}

		void Advance(double Now)
		{
			if (!Handle)
			{
				LeaderboardFindResult_t Found{};
				const EReply Status = Request.Poll(SteamUtils(), Found, Now);
				if (Status == EReply::Waiting) { return; }
				if (Status == EReply::Failed || !Found.m_bLeaderboardFound || !Found.m_hSteamLeaderboard) { Fail(Now); return; }
				Handle = Found.m_hSteamLeaderboard;
				if (!Request.Start(SteamUserStats()->DownloadLeaderboardEntries(Handle, k_ELeaderboardDataRequestGlobal, 1, Count), Now)) { Fail(Now); }
				return;
			}

			LeaderboardScoresDownloaded_t Result{};
			const EReply Status = Request.Poll(SteamUtils(), Result, Now);
			if (Status == EReply::Waiting) { return; }
			if (Status == EReply::Failed || Result.m_hSteamLeaderboard != Handle || Result.m_cEntryCount < 0 ||
				Result.m_cEntryCount > (bGettingMine ? 1 : Count) || (Result.m_cEntryCount && !Result.m_hSteamLeaderboardEntries))
			{
				Fail(Now);
				return;
			}
			LeaderboardEntry_t Entry{};
			for (int32 I = 0; I < Result.m_cEntryCount; ++I)
			{
				if (!SteamUserStats()->GetDownloadedLeaderboardEntry(Result.m_hSteamLeaderboardEntries, I, &Entry, nullptr, 0))
				{
					Fail(Now);
					return;
				}
				if (!bGettingMine) { Staged.Add(Entry); }
			}
			if (!bGettingMine)
			{
				bGettingMine = true;
				if (!Request.Start(SteamUserStats()->DownloadLeaderboardEntries(Handle, k_ELeaderboardDataRequestGlobalAroundUser, 0, 0), Now)) { Fail(Now); }
				return;
			}

			// 両方そろうまで前回の表示を残す。
			const CSteamID Me = SteamUser()->GetSteamID();
			View = FBoardView();
			Ids.Reset();
			for (const LeaderboardEntry_t& Top : Staged)
			{
				View.Top.Add(FEntry{Top.m_nGlobalRank, FString(), Top.m_nScore, Top.m_steamIDUser == Me});
				Ids.Add(Top.m_steamIDUser);
				SteamFriends()->RequestUserInformation(Top.m_steamIDUser, true);
			}
			Staged.Reset();
			if (Result.m_cEntryCount && Entry.m_steamIDUser == Me)
			{
				View.bHasMine = true;
				View.Mine = FEntry{Entry.m_nGlobalRank, FString(), Entry.m_nScore, true};
			}
			FetchedAt = Now;
		}
	};

	// Windows ユーザー単位の DPAPI。保存中に落ちても直前のファイルを残す。
	static bool SaveQueue(const FString& Path, Queue::FData& Data)
	{
		DATA_BLOB Input{sizeof(Data), reinterpret_cast<BYTE*>(&Data)};
		DATA_BLOB Output{};
		if (!::CryptProtectData(&Input, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &Output)) { return false; }
		const FString Temp = Path + TEXT(".tmp");
		const bool bWritten = FFileHelper::SaveArrayToFile(TArrayView64<const uint8>(Output.pbData, Output.cbData), *Temp);
		::LocalFree(Output.pbData);
		return bWritten && ::MoveFileExW(*Temp, *Path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
	}

	static bool LoadQueue(const FString& Path, Queue::FData& Data)
	{
		if (::GetFileAttributesW(*Path) == INVALID_FILE_ATTRIBUTES) { return ::GetLastError() == ERROR_FILE_NOT_FOUND; }
		const int64 Size = IFileManager::Get().FileSize(*Path);
		TArray<uint8> Bytes;
		if (Size <= 0 || Size > 65536 || !FFileHelper::LoadFileToArray(Bytes, *Path) || Bytes.Num() != Size) { return false; }
		DATA_BLOB Input{static_cast<DWORD>(Bytes.Num()), Bytes.GetData()};
		DATA_BLOB Output{};
		if (!::CryptUnprotectData(&Input, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &Output)) { return false; }
		Queue::FData Loaded;
		const bool bOld = Output.cbData == Queue::DataV1Bytes;
		const bool bSizeOk = bOld || Output.cbData == sizeof(Loaded);
		if (bSizeOk) { FMemory::Memcpy(&Loaded, Output.pbData, Output.cbData); }
		::LocalFree(Output.pbData);
		if (!bSizeOk || Loaded.Version != (bOld ? 1u : 2u)) { return false; }
		if (bOld)
		{
			Loaded.Version = 2;
			Loaded.PendingStats = Loaded.Earned;   // 旧版の受付済み・結果不明分も一度送る
		}
		if (!Loaded.Valid(Data.Owner, Data.App, JIPAch::Count)) { return false; }
		Data = Loaded;
		return true;
	}

	// OSS のスレッドからも届く。ワールドより長く生かし、Session には触れない
	struct FStatsListener
	{
		TWeakPtr<FSteamClientInstanceHandler> Client;
		Queue::FStatsReply Reply;
		CCallbackManual<FStatsListener, UserStatsStored_t> Callback;

		void OnStored(UserStatsStored_t* Event)
		{
			Reply.Receive(Event->m_nGameID, Event->m_eResult == k_EResultOK);
		}
	};
	static FStatsListener StatsListener;

	struct FSession
	{
		TSharedPtr<FSteamClientInstanceHandler> Client;
		TMap<FString, FBoardState> Boards;
		Queue::FQueue Uploads;
		FString Path;
		HANDLE Writer = nullptr;
		FRequest Find;
		SteamLeaderboard_t Target = 0;
		double NextTick = 0.0;
		double NextSave = 0.0;
		double NextStats = 0.0;
		double NextUpload = 0.0;
		bool bAllowWrites = false;
		bool bOwnRun = false;
		bool bOnline = false;
		bool bDirty = false;
		bool bWarned = false;
		bool bListening = false;
		uint64 StatsInFlight = 0;
		Queue::FRun AtResume;

		void MatchRun()
		{
			bOwnRun = false;
			const Queue::FData& Data = Uploads.Data;
			// キューを開けなくても、本人を確認できる新規ランには印を残す
			if (!CanRecord() && (!Data.Owner || AtResume.Cards || !SteamUser() ||
				SteamUser()->GetSteamID().ConvertToUint64() != Data.Owner || JIPLaunch::IsAutoTest())) { return; }
			const uint64 Input[] = { 0x4A495052554E0001ULL, Data.Owner };
			const FBlake3Hash Current = FBlake3::HashBuffer(Input, sizeof(Input));
			bOwnRun = Data.MatchRun(AtResume, Current, RunOwner, bLegacyRun);
		}

		bool Flush(double Now)
		{
			if (!bDirty) { return true; }
			NextSave = Now + 30.0;
			if (!SaveQueue(Path, Uploads.Data))
			{
				if (!bWarned) { UE_LOG(LogJIP, Warning, TEXT("Steam: could not save pending records, will retry")); }
				bWarned = true;
				return false;
			}
			bDirty = false;
			bWarned = false;
			return true;
		}

		void Bind(uint64 UserId, uint32 AppId)
		{
			Queue::FData& Data = Uploads.Data;
			Data.Owner = UserId;
			Data.App = AppId;
			if (!bAllowWrites) { return; }
			// 同時起動時にも、同じ送信枠を扱うプロセスは一つだけ。
			const FString Name = FString::Printf(TEXT("Local\\JIPSteam-%u-%llu"), AppId, static_cast<unsigned long long>(UserId));
			Writer = ::CreateMutexW(nullptr, false, *Name);
			if (!Writer || ::GetLastError() == ERROR_ALREADY_EXISTS)
			{
				if (Writer) { ::CloseHandle(Writer); Writer = nullptr; }
				bAllowWrites = false;
				return;
			}
			const FString Dir = FPaths::ProjectSavedDir() / TEXT("SteamQueue");
			const FString File = Dir / FString::Printf(TEXT("%u-%llu.bin"), AppId, static_cast<unsigned long long>(UserId));
			IFileManager& Files = IFileManager::Get();
			Path = Files.ConvertToAbsolutePathForExternalAppForWrite(*File);
			if (!Files.MakeDirectory(*Dir, true) || !LoadQueue(Path, Data))
			{
				UE_LOG(LogJIP, Warning, TEXT("Steam: cannot verify queue, preserving it and disabling uploads"));
				bAllowWrites = false;
				return;
			}
			Uploads.RestoreWindow(UtcMs(), FPlatformTime::Seconds());
			bDirty = Data.Expire(PeriodsNow(FDateTime::UtcNow()));
		}

		bool CanRecord() const
		{
			check(IsInGameThread());
			if (!bAllowWrites || !Uploads.Data.Owner) { return false; }
			// 切断中も同じ所有者に残す。次の Tick より先に別の ID が見えたら記録しない。
			const CSteamID Current = SteamUser() ? SteamUser()->GetSteamID() : CSteamID();
			return !Current.IsValid() || Current.ConvertToUint64() == Uploads.Data.Owner;
		}

		void Earn(int32 Index)
		{
			const uint64 Bit = uint64(1) << Index;
			if (Uploads.Data.Earned & Bit) { return; }
			Uploads.Data.Earned |= Bit;
			bDirty = true;
			NextStats = 0.0;
			Flush(FPlatformTime::Seconds());
		}

		void SyncStats(double Now)
		{
			Queue::FData& Data = Uploads.Data;
			const uint64 Game = CGameID(Data.App).ToUint64();
			// 通知に呼び出し番号がない。同じクライアントではワールドをまたいでも前の結果を待つ
			if (StatsListener.Reply.IsWaiting()) { return; }
			if (StatsInFlight)
			{
				if (StatsListener.Reply.Poll(Game, Data.Owner) == EReply::Done)
				{
					Data.PendingStats &= ~StatsInFlight;
					bDirty = true;
					Flush(Now);
				}
				StatsInFlight = 0;
				StatsListener.Reply.Arm(0, 0);
			}
			if (!Data.Earned || Now < NextStats) { return; }
			NextStats = Now + 120.0;
			uint64 Ready = 0;
			for (int32 I = 0; I < JIPAch::Count; ++I)
			{
				const uint64 Bit = uint64(1) << I;
				if (!(Data.Earned & Bit)) { continue; }
				const TCHAR* Api = JIPAch::Get(I).Api;
				bool bUnlocked = false;
				if (!SteamUserStats()->GetAchievement(TCHAR_TO_UTF8(Api), &bUnlocked)) { continue; }
				if (!bUnlocked)
				{
					if (!SteamUserStats()->SetAchievement(TCHAR_TO_UTF8(Api))) { continue; }
					Data.PendingStats |= Bit;
					bDirty = true;
				}
				Ready |= Data.PendingStats & Bit;
			}
			if (!Ready || !CanRecord() || !SteamUser() || SteamUser()->GetSteamID().ConvertToUint64() != Data.Owner ||
				!SteamUtils() || SteamUtils()->GetAppID() != Data.App) { return; }
			Flush(Now);
			StatsListener.Reply.Arm(Game, Data.Owner);
			if (SteamUserStats()->StoreStats())
			{
				StatsInFlight = Ready;
			}
			else { StatsListener.Reply.Arm(0, 0); }
		}

		void PumpUploads(double Now);
	};

	static FSession Session;
	static int32 Users = 0;
	// SDK には送信のキャンセルがない。ワールドをまたいでも同じクライアントの完了を待つ。
	static TWeakPtr<FSteamClientInstanceHandler> UploadClient;
	static FRequest Upload;

	void FSession::PumpUploads(double Now)
	{
		if (Now < NextUpload) { return; }
		if (Upload.Call != k_uAPICallInvalid)
		{
			LeaderboardScoreUploaded_t Result{};
			// タイムアウトだけでは次を出せない。未確認分はすでに保存してある。
			const EReply Status = Upload.Poll(SteamUtils(), Result, Now, false);
			if (Status == EReply::Waiting)
			{
				if (Now >= Upload.Deadline) { NextUpload = Now + 5.0; }
				return;
			}
			Upload = FRequest();
			if (Uploads.Active >= 0)
			{
				const bool bOk = Status == EReply::Done && Result.m_bSuccess && Result.m_hSteamLeaderboard == Target;
				Uploads.Finish(bOk, Now);
				bDirty = true;
				Flush(Now);
			}
		}

		const FDateTime Utc = FDateTime::UtcNow();
		if (Uploads.Data.Expire(PeriodsNow(Utc))) { bDirty = true; }
		if (Uploads.Active < 0)
		{
			const int32 Slot = Uploads.Begin(Now);
			if (Slot < 0) { NextUpload = Now + 1.0; return; }
			const int32 Category = Queue::CategoryOf(Slot);
			const JIPRanking::FCat& Cat = JIPRanking::Cat(Category);
			const FString Board = JIPRanking::BoardNameForKey(Category, Queue::PeriodOf(Slot), Queue::SizeOf(Slot), Uploads.Sent.PeriodKey);
			if (!Find.Start(FindBoard(Board, Cat.bHigherIsBetter, Cat.bTime), Now))
			{
				Uploads.Finish(false, Now);
				NextUpload = Now + 5.0;
			}
			return;
		}

		LeaderboardFindResult_t Found{};
		const EReply Status = Find.Poll(SteamUtils(), Found, Now);
		if (Status == EReply::Waiting) { return; }
		if (Status == EReply::Failed || !Found.m_bLeaderboardFound || !Found.m_hSteamLeaderboard || !Uploads.Reserve(UtcMs(), Now))
		{
			Uploads.Finish(false, Now);
			NextUpload = Now + 2.0;
			return;
		}

		// 応答前の終了・再起動でも枠を超えないように、送る前に枠を保存する。
		bDirty = true;
		if (!Flush(Now) || JIPRanking::PeriodKey(Queue::PeriodOf(Uploads.Active), FDateTime::UtcNow()) != Uploads.Sent.PeriodKey ||
			!SteamUtils() || SteamUtils()->GetAppID() != Uploads.Data.App ||
			!SteamUser() || !SteamUserStats() || !SteamUser()->BLoggedOn() || SteamUser()->GetSteamID().ConvertToUint64() != Uploads.Data.Owner)
		{
			Uploads.Finish(false, Now);
			NextUpload = Now + 30.0;
			return;
		}
		Target = Found.m_hSteamLeaderboard;
		UploadClient = Client;
		const SteamAPICall_t Call = SteamUserStats()->UploadLeaderboardScore(Target, k_ELeaderboardUploadScoreMethodKeepBest, Uploads.Sent.Best, nullptr, 0);
		Uploads.Issued(UtcMs(), FPlatformTime::Seconds());
		bDirty = true;
		if (!Upload.Start(Call, Now))
		{
			Uploads.Finish(false, Now);
			NextUpload = Now + 5.0;
		}
	}

	static bool HasSteamPump()
	{
		static const FName SteamName(TEXT("Steam"));
		if (IOnlineSubsystem::DoesInstanceExist(SteamName)) { return true; }
		// エディタなどで既定以外のインスタンスが先に作られている場合。
		bool bFound = false;
		if (FOnlineSubsystemModule* Module = FModuleManager::GetModulePtr<FOnlineSubsystemModule>(TEXT("OnlineSubsystem")))
		{
			FOnlineSubsystemModule::FEnumerateOnlineSubsystemCb Visit = [&bFound](IOnlineSubsystem* OSS)
			{
				if (OSS && OSS->GetSubsystemName() == SteamName) { bFound = true; }
			};
			Module->EnumerateOnlineSubsystems(Visit);
		}
		return bFound;
	}
}
#endif

void JIPSteam::Init(bool bAllowWrites)
{
#if JIP_WITH_STEAM
	check(IsInGameThread());
	if (++Users != 1) { return; }
	const FName SteamName(TEXT("Steam"));
	if (IsRunningDedicatedServer() || !IsRunningGame() || !IOnlineSubsystem::IsEnabled(SteamName)) { return; }
	IOnlineSubsystem::Get(SteamName);
	FSteamSharedModule* Shared = FModuleManager::LoadModulePtr<FSteamSharedModule>(TEXT("SteamShared"));
	if (!Shared || !Shared->AreSteamDllsLoaded()) { return; }
	Session.Client = Shared->ObtainSteamClientInstanceHandle();
	if (!Session.Client.IsValid()) { UE_LOG(LogJIP, Log, TEXT("Steam: not available (offline mode)")); return; }
	if (UploadClient.Pin() != Session.Client) { Upload = FRequest(); }
	Session.bAllowWrites = bAllowWrites;
	if (bAllowWrites)
	{
		if (StatsListener.Client.Pin() != Session.Client)
		{
			StatsListener.Reply.Arm(0, 0);
			StatsListener.Client = Session.Client;
		}
		StatsListener.Callback.Register(&StatsListener, &FStatsListener::OnStored);
		Session.bListening = true;
	}
	Tick();
#endif
}

void JIPSteam::Shutdown()
{
#if JIP_WITH_STEAM
	check(IsInGameThread());
	if (!Users || --Users) { return; }
	if (Session.bListening)
	{
		StatsListener.Callback.Unregister();
	}
	Session.Flush(FPlatformTime::Seconds());
	if (Session.Writer) { ::CloseHandle(Session.Writer); }
	Session = FSession();
#endif
}

void JIPSteam::Tick()
{
#if JIP_WITH_STEAM
	check(IsInGameThread());
	if (!Session.Client.IsValid()) { return; }
	const double Now = FPlatformTime::Seconds();
	if (Now < Session.NextTick) { return; }
	Session.NextTick = Now + 0.1;
	if (Now >= Session.NextSave) { Session.Flush(Now); }
	if (!HasSteamPump()) { SteamAPI_RunCallbacks(); }
	else { SteamAPI_ReleaseCurrentThreadMemory(); }

	const CSteamID User = SteamUser() ? SteamUser()->GetSteamID() : CSteamID();
	const uint32 App = SteamUtils() ? SteamUtils()->GetAppID() : 0;
	const bool bKnown = App && User.IsValid() && User.BIndividualAccount();
	const Queue::FData& Data = Session.Uploads.Data;
	if (!Data.Owner && bKnown) { Session.Bind(User.ConvertToUint64(), App); Session.MatchRun(); }
	const bool bSwitched = bKnown && (User.ConvertToUint64() != Data.Owner || App != Data.App);
	if (bSwitched) { Session.bAllowWrites = false; }
	const bool bConnected = bKnown && !bSwitched && SteamUser()->BLoggedOn() && SteamUserStats() && SteamFriends();
	if (!bConnected)
	{
		if (Session.bOnline)
		{
			Session.Boards.Reset();
			Session.Flush(Now);
			if (Session.Uploads.Active >= 0 && Session.Uploads.ReservedToken < 0) { Session.Uploads.Finish(false, Now); }
		}
		Session.bOnline = false;
		return;
	}
	if (!Session.bOnline) { Session.NextStats = 0.0; }
	Session.bOnline = true;
	for (auto& Pair : Session.Boards)
	{
		if (Pair.Value.View.bLoading) { Pair.Value.Advance(Now); }
	}
	if (Session.CanRecord())
	{
		Session.SyncStats(Now);
		Session.PumpUploads(Now);
	}
#endif
}

bool JIPSteam::IsReady()
{
#if JIP_WITH_STEAM
	return Session.bOnline;
#else
	return false;
#endif
}

FString JIPSteam::PlayerName()
{
#if JIP_WITH_STEAM
	if (IsReady() && SteamFriends()) { return UTF8_TO_TCHAR(SteamFriends()->GetPersonaName()); }
#endif
	return FString();
}

#if JIP_WITH_STEAM
static JIPSteamQueue::FRun SteamRunStats(const FJIPRunSave& Save)
{
	return {Save.Seed, Save.TotalCards, Save.Elapsed, Save.SpeedRecord, Save.ChipsCents, Save.PeakChips,
		Save.TotalIncome, Save.CardsSold, Save.BestCpm, Save.Builds, Save.BeltMax, Save.BestCardsPm, Save.Jokers.Num()};
}
#endif

void JIPSteam::BeginRun(const FJIPRunSave* Load)
{
	RunOwner = Load ? Load->RunOwner : FBlake3Hash();
	bLegacyRun = Load && Load->bLegacyRun;
#if JIP_WITH_STEAM
	Session.AtResume = Load ? SteamRunStats(*Load) : Queue::FRun();
	Session.MatchRun();
#endif
}

void JIPSteam::RememberRun(FJIPRunSave& Save)
{
	Save.RunOwner = RunOwner;
	Save.bLegacyRun = bLegacyRun;
#if JIP_WITH_STEAM
	if (!Session.CanRecord() || !Session.bOwnRun || bLegacyRun) { return; }
	Session.Uploads.Data.Remember(SteamRunStats(Save));
	Session.bDirty = true;
	Session.Flush(FPlatformTime::Seconds());
#endif
}

void JIPSteam::UnlockAchievement(int32 Index)
{
#if JIP_WITH_STEAM
	if (!Session.CanRecord() || Index < 0 || Index >= JIPAch::Count) { return; }
	// プロフィールの通算値は利用者共通。Steam 用には本人の分だけを数える。
	if (Index == JIPAch::Hands100 || Index == JIPAch::Hands1000 || Index == JIPAch::AllHands || Index == JIPAch::JokerCollector) { return; }
	// 他人や旧版のセーブを開いただけで解除しない。新しい行動による実績は受け付ける。
	if (!Session.bOwnRun)
	{
		switch (Index)
		{
		case JIPAch::Chips1K: case JIPAch::Chips100K: case JIPAch::Chips1M: case JIPAch::Chips10M:
		case JIPAch::Cpm10K: case JIPAch::Belt100: case JIPAch::Play1h: case JIPAch::Play10h: case JIPAch::Play100h:
		case JIPAch::CardsSold100K: case JIPAch::Cards1M: case JIPAch::Machines10: case JIPAch::AllMissions:
		case JIPAch::Jokers5: case JIPAch::JokersAll: case JIPAch::Clear2M: case JIPAch::Clear20M:
		case JIPAch::Clear200M: case JIPAch::FastClear: case JIPAch::RoomMax:
			return;
		default: break;
		}
	}
	// 控えのない旧版は、再開後に初めて到達した条件だけを送る
	if (bLegacyRun)
	{
		const Queue::FRun& Start = Session.AtResume;
		const int64 Peak = FMath::Max(Start.Chips, Start.Peak);
		switch (Index)
		{
		case JIPAch::Chips1K: if (Peak >= 100000) { return; } break;
		case JIPAch::Chips100K: if (Peak >= 10000000) { return; } break;
		case JIPAch::Chips1M: if (Peak >= 100000000) { return; } break;
		case JIPAch::Chips10M: if (Peak >= 1000000000) { return; } break;
		case JIPAch::Cpm10K: if (Start.Cpm >= 1000000) { return; } break;
		case JIPAch::Belt100: if (Start.Belt >= 100) { return; } break;
		case JIPAch::Play1h: if (Start.Elapsed >= 3600.0) { return; } break;
		case JIPAch::Play10h: if (Start.Elapsed >= 36000.0) { return; } break;
		case JIPAch::Play100h: if (Start.Elapsed >= 360000.0) { return; } break;
		case JIPAch::CardsSold100K: if (Start.Sold >= 100000) { return; } break;
		case JIPAch::Cards1M: if (Start.Sold >= 1000000) { return; } break;
		case JIPAch::Machines10: if (Start.Builds >= 10) { return; } break;
		case JIPAch::Jokers5: if (Start.Jokers >= 5) { return; } break;
		default: break;   // クリアなどは達成した瞬間だけ呼ばれる
		}
	}
	Session.Earn(Index);
#endif
}

void JIPSteam::RecordHand(int32 Hand)
{
#if JIP_WITH_STEAM
	Queue::FData& Data = Session.Uploads.Data;
	if (!Session.CanRecord() || !Data.AddHand(Hand)) { return; }
	Session.bDirty = true;
	if (Data.Hands >= 100) { Session.Earn(JIPAch::Hands100); }
	if (Data.Hands >= 1000) { Session.Earn(JIPAch::Hands1000); }
	if (Data.HandMask == 255) { Session.Earn(JIPAch::AllHands); }
#endif
}

void JIPSteam::RecordJoker(int32 JokerId)
{
#if JIP_WITH_STEAM
	Queue::FData& Data = Session.Uploads.Data;
	if (!Session.CanRecord() || !Data.AddJoker(JokerId)) { return; }
	Session.bDirty = true;
	if (Data.Jokers == 1023) { Session.Earn(JIPAch::JokerCollector); }
	Session.Flush(FPlatformTime::Seconds());
#endif
}

void JIPSteam::SubmitScores(int32 Size, const int64 (&Values)[JIPRanking::NumCats], bool bFinal)
{
#if JIP_WITH_STEAM
	if (!Session.CanRecord() || !Session.bOwnRun || bLegacyRun || Size < 0 || Size >= Queue::Sizes) { return; }
	const Queue::FPeriods Keys = PeriodsNow(FDateTime::UtcNow());
	Queue::FData& Data = Session.Uploads.Data;
	Data.Expire(Keys);
	for (int32 C = 0; C < Queue::Categories; ++C)
	{
		if (Values[C] <= 0) { continue; }
		const int32 Value = static_cast<int32>(FMath::Min<int64>(Values[C], MAX_int32));
		for (int32 P = 0; P < Queue::Periods; ++P)
		{
			Data.Offer(Queue::Index(Size, P, C), Keys[P], Value, JIPRanking::Cat(C).bHigherIsBetter, bFinal);
		}
	}
	Session.bDirty = true;
	Session.Flush(FPlatformTime::Seconds());
#endif
}

void JIPSteam::RequestBoard(const FString& Board, bool bHigherIsBetter, bool bTime, int32 TopCount)
{
#if JIP_WITH_STEAM
	check(IsInGameThread());
	if (!IsReady()) { return; }
	FBoardState& B = Session.Boards.FindOrAdd(Board);
	const double Now = FPlatformTime::Seconds();
	if (B.View.bLoading || Now < B.RetryAt) { return; }
	B.Count = FMath::Clamp(TopCount, 1, 10);
	B.bGettingMine = false;
	B.Handle = 0;
	B.View.bLoading = true;
	B.View.bFailed = false;
	if (!SteamUserStats() || !B.Request.Start(FindBoard(Board, bHigherIsBetter, bTime), Now)) { B.Fail(Now); }
#endif
}

JIPSteam::FBoardView JIPSteam::GetBoard(const FString& Board)
{
	FBoardView Out;
#if JIP_WITH_STEAM
	check(IsInGameThread());
	const FBoardState* B = Session.Boards.Find(Board);
	if (!B || !IsReady()) { return Out; }
	Out = B->View;
	for (int32 I = 0; I < Out.Top.Num() && SteamFriends(); ++I)
	{
		Out.Top[I].Name = UTF8_TO_TCHAR(SteamFriends()->GetFriendPersonaName(B->Ids[I]));
	}
	if (Out.bHasMine) { Out.Mine.Name = PlayerName(); }
	Out.AgeSeconds = B->FetchedAt >= 0.0 ? FPlatformTime::Seconds() - B->FetchedAt : -1.0;
#endif
	return Out;
}
