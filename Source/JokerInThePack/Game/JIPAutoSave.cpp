#include "Game/JIPAutoSave.h"

#include "JokerInThePack.h"

#include "Async/Async.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/CommandLine.h"
#include "HAL/CriticalSection.h"
#include "Misc/DateTime.h"
#include "Misc/ScopeLock.h"
#include "Core/JIPMachines.h"
#include "Core/JIPSkills.h"
#include "Misc/Compression.h"
#include "Misc/Paths.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

namespace JIPLaunch
{
	const TCHAR* DebugArgs()
	{
#if JIP_DEBUG_TOOLS
		return FCommandLine::Get();
#else
		return TEXT("");
#endif
	}

	bool IsAutoTest()
	{
		return FParse::Param(DebugArgs(), TEXT("JIPAutoTest"));
	}

	bool IsSaveTest()
	{
		return IsAutoTest() && FParse::Param(DebugArgs(), TEXT("JIPSaveTest"));
	}
}

namespace
{
	constexpr uint32 AutoSaveMagic = 0x5350494A;   // "JIPS"
	constexpr uint32 AutoSaveVersion = 6;
	constexpr int32 AutoSaveMaxItems = 8000000;    // 壊れたファイルで巨大な確保をしないための上限

	struct FAutoSaveJob
	{
		FJIPRunSave Save;
		JIPAutoSave::FSummary Summary;
		jip::RunSetup Requested;
	};

	// 依頼・待機はゲームスレッドだけ。書き込み中の次は、最新の1件だけ残す
	TFuture<bool> GAutoSaveWriter;
	FCriticalSection GAutoSaveLock;
	TUniquePtr<FAutoSaveJob> GAutoSaveNext;
	bool GAutoSaveRunning = false;
	bool GAutoSaveFailed = false;
	JIPAutoSave::FSummary GAutoSaveDone;

	void AutoSaveReadTime(FArchive& Ar, uint32 Version, double& Seconds)
	{
		if (Version == 4)
		{
			float OldSeconds = 0.f;
			Ar << OldSeconds;
			Seconds = OldSeconds;
		}
		else { Ar << Seconds; }
	}

	bool ValidSavedCard(const jip::Card& C)
	{
		if (C.Back >= jip::MaxBacks || C.Condition > static_cast<uint8>(jip::ECondition::Mint) || C.FaceUp > 1 || C.HandPaid > 1) { return false; }
		if (C.IsRegular()) { return C.Suit < 4 && C.Rank >= 1 && C.Rank <= 13; }
		if (C.IsJoker()) { return C.JokerId >= 1 && C.JokerId <= jip::NumJokerTypes; }
		if (C.IsFakeJoker()) { return C.JokerId >= 1 && C.JokerId <= 3; }
		return (C.IsBandedSet() || C.IsBox()) && C.Suit <= 1;
	}

	void AutoSaveSerCards(FArchive& Ar, TArray<jip::Card>& Cards, bool bSaving, uint32 Version = AutoSaveVersion)
	{
		int32 N = Cards.Num();
		Ar << N;
		if (!bSaving)
		{
			if (Ar.IsError() || N < 0 || N > AutoSaveMaxItems || N > (Ar.TotalSize() - Ar.Tell()) / (Version == 4 ? 7 : 8)) { Ar.SetError(); return; }
			Cards.SetNum(N);
		}
		for (jip::Card& C : Cards)
		{
			JIPSerCard(Ar, C);
			if (Version >= 5) { Ar << C.HandPaid; }
			else { C.HandPaid = 0; }
			if (!bSaving && (Ar.IsError() || !ValidSavedCard(C))) { Ar.SetError(); return; }
		}
	}

	void AutoSaveSerInts(FArchive& Ar, TArray<int32>& A, bool bSaving)
	{
		int32 N = A.Num();
		Ar << N;
		if (!bSaving)
		{
			if (Ar.IsError() || N < 0 || N > 100000 || N > (Ar.TotalSize() - Ar.Tell()) / 4) { Ar.SetError(); return; }
			A.SetNum(N);
		}
		for (int32& V : A) { Ar << V; }
	}

	bool ReadCount(FArchive& Ar, int32& Count, int32 Limit, int32 MinBytes)
	{
		Ar << Count;
		return !Ar.IsError() && Count >= 0 && Count <= Limit && Count <= (Ar.TotalSize() - Ar.Tell()) / MinBytes;
	}

	// Field.Read が配列を確保する前に、版4～6の各件数と残りバイト数を照合する
	bool CheckFieldSize(FArchive& Ar)
	{
		const int64 Start = Ar.Tell();
		int32 Cells = 0, Returned = 0;
		if (!ReadCount(Ar, Cells, AutoSaveMaxItems, 8)) { return false; }
		Ar.Seek(Ar.Tell() + 8LL * Cells);
		if (!ReadCount(Ar, Returned, Cells, 8)) { return false; }
		for (int32 I = 0; I < Returned; ++I)
		{
			int32 Cell = 0, Cards = 0;
			Ar << Cell;
			if (!ReadCount(Ar, Cards, AutoSaveMaxItems, 7) || Cell < 0 || Cell >= Cells) { return false; }
			Ar.Seek(Ar.Tell() + 7LL * Cards);
		}
		int32 Jokers = 0, Live = 0;
		if (!ReadCount(Ar, Jokers, jip::NumJokerTypes, 29)) { return false; }
		Ar.Seek(Ar.Tell() + 29LL * Jokers);
		if (!ReadCount(Ar, Live, AutoSaveMaxItems, 36)) { return false; }
		const int64 Remaining = Ar.TotalSize() - Ar.Tell();
		if (Remaining > 60LL * Live || (Remaining - 36LL * Live) % 24 != 0) { return false; }   // 動く札だけ速度と回転速度がある
		Ar.Seek(Start);
		return true;
	}

	bool ValidSavedField(const FJIPFieldSnapshot& Field, int64 TotalCards)
	{
		for (const auto& Group : Field.Pile.ReturnedCards)
		{
			for (const jip::Card& C : Group) { if (!ValidSavedCard(C)) { return false; } }
		}
		for (const jip::JokerSlot& J : Field.Pile.Jokers)
		{
			if (J.JokerId < 1 || J.JokerId > jip::NumJokerTypes || J.Cell < 0 || static_cast<size_t>(J.Cell) >= Field.Pile.Taken.size() ||
				J.Depth < 0 || J.Depth >= TotalCards || !FMath::IsFinite(J.X) || !FMath::IsFinite(J.Y) || !FMath::IsFinite(J.Z)) { return false; }
		}
		for (const FJIPLiveRec& R : Field.Live)
		{
			if (!ValidSavedCard(R.Data) || R.Pos.ContainsNaN() || R.Pos.GetAbsMax() > 1.e6f || R.Rot.ContainsNaN() || !R.Rot.IsNormalized() ||
				(R.bAwake && (R.Vel.ContainsNaN() || R.Ang.ContainsNaN() || R.Vel.GetAbsMax() > 1.e6f || R.Ang.GetAbsMax() > 1.e6f))) { return false; }
		}
		return true;
	}
}

void FJIPRunSave::Write(FArchive& Ar) const
{
	FJIPRunSave& S = const_cast<FJIPRunSave&>(*this);   // 書くだけ (中身は変えない)
	Ar << S.Seed << S.TotalCards << S.Elapsed << S.SpeedRecord << S.ChipsCents;
	AutoSaveSerInts(Ar, S.SkillLevels, true);
	AutoSaveSerInts(Ar, S.Jokers, true);
	AutoSaveSerCards(Ar, S.Stack, true);
	AutoSaveSerCards(Ar, S.Held, true);
	Ar << S.PlayerLocation << S.Pitch << S.Yaw << S.Hotbar << S.MissionIndex << S.MissionProgress;
	Ar << S.PeakChips << S.TotalIncome << S.CardsSold << S.BestCpm << S.Builds << S.BeltMax << S.BestCardsPm;
	int32 NM = S.Machines.Num();
	Ar << NM;
	for (FJIPSavedMachine& M : S.Machines)
	{
		Ar << M.Kind << M.Location << M.Yaw << M.LengthCm << M.bEnabled << M.PaidCents;
		AutoSaveSerCards(Ar, M.Cards, true);
		int32 ExtraBytes = M.Extra.Num();   // 版6: 装置内の実カード用。長さはこの値自身を含めない
		Ar << ExtraBytes;
		if (ExtraBytes > 0) { Ar.Serialize(M.Extra.GetData(), ExtraBytes); }
	}
	AutoSaveSerCards(Ar, S.PendingMachine, true);
	AutoSaveSerCards(Ar, S.PendingManual, true);
	Ar << S.DeliveryTimer;
	Ar << S.bPileEmptyAcknowledged << S.bUnranked << S.VacuumCards << S.bConveyorDelivered;
	int32 NE = S.Earnings.Num(), NC = S.CardEvents.Num();
	Ar << NE;
	for (FJIPEarning& E : S.Earnings) { Ar << E.Time << E.Cents << E.bMachine; }
	Ar << NC;
	for (TPair<double, int32>& E : S.CardEvents) { Ar << E.Key << E.Value; }
	Ar << S.RunOwner << S.bLegacyRun;
	std::vector<uint8_t> Packed = S.HeldPacks.Save();
	int32 PackedBytes = static_cast<int32>(Packed.size());
	Ar << PackedBytes;
	if (PackedBytes > 0) { Ar.Serialize(Packed.data(), PackedBytes); }
	S.Field.Write(Ar);
}

bool FJIPRunSave::Read(FArchive& Ar, uint32 Version)
{
	if (Version < 4 || Version > AutoSaveVersion) { return false; }
	Ar << Seed << TotalCards;
	AutoSaveReadTime(Ar, Version, Elapsed);
	AutoSaveReadTime(Ar, Version, SpeedRecord);
	Ar << ChipsCents;
	if (Ar.IsError() || TotalCards < 1000 || TotalCards > jip::MaxCardsSlider || ChipsCents < 0 || ChipsCents > MAX_int64 / 2 ||
		!FMath::IsFinite(Elapsed) || Elapsed < 0.0 || Elapsed > MAX_int32 || !FMath::IsFinite(SpeedRecord) ||
		(SpeedRecord != -1.0 && (SpeedRecord < 0.0 || SpeedRecord > Elapsed))) { return false; }
	AutoSaveSerInts(Ar, SkillLevels, false);
	AutoSaveSerInts(Ar, Jokers, false);
	if (Ar.IsError() || SkillLevels.Num() > jip::NumSkills || Jokers.Num() > jip::NumJokerTypes) { return false; }
	for (int32 I = 0; I < SkillLevels.Num(); ++I)
	{
		if (SkillLevels[I] < 0) { return false; }
		SkillLevels[I] = FMath::Min(SkillLevels[I], jip::GetSkill(static_cast<jip::ESkill>(I)).MaxLevel);   // 上限を後で下げても、前のセーブを読む
	}
	for (int32 I = 0; I < Jokers.Num(); ++I)
	{
		if (!jip::FindJoker(Jokers[I]) || Jokers.IndexOfByKey(Jokers[I]) != I) { return false; }
	}
	AutoSaveSerCards(Ar, Stack, false, Version);
	AutoSaveSerCards(Ar, Held, false, Version);
	Ar << PlayerLocation << Pitch << Yaw << Hotbar << MissionIndex << MissionProgress;
	Ar << PeakChips << TotalIncome << CardsSold << BestCpm << Builds << BeltMax << BestCardsPm;
	int32 NM = 0;
	if (Ar.IsError() || Stack.Num() > 7 || PlayerLocation.ContainsNaN() || PlayerLocation.GetAbsMax() > 1.e6 ||
		!FMath::IsFinite(Pitch) || !FMath::IsFinite(Yaw) ||
		Hotbar < 0 || Hotbar >= 9 || MissionIndex < 0 || MissionProgress < 0 || MissionProgress > 1000000 ||
		PeakChips < 0 || TotalIncome < 0 || TotalIncome > MAX_int64 / 2 || CardsSold < 0 || CardsSold > MAX_int32 ||
		BestCpm < 0 || Builds < 0 || Builds == MAX_int32 || BeltMax < 0 || BestCardsPm < 0) { return false; }
	// 視点の向きは何周でも積み上がる (範囲では弾かない)
	Pitch = FRotator3f::NormalizeAxis(Pitch);
	Yaw = FRotator3f::NormalizeAxis(Yaw);
	if (!ReadCount(Ar, NM, 10000, 41)) { return false; }
	int32 SpillCount = 0;
	Machines.SetNum(NM);
	for (FJIPSavedMachine& M : Machines)
	{
		Ar << M.Kind << M.Location << M.Yaw << M.LengthCm << M.bEnabled;
		if (Version >= 5) { Ar << M.PaidCents; }
		else { M.PaidCents = -1; }
		if (Ar.IsError() || M.Kind >= jip::NumMachines || M.Location.ContainsNaN() || M.Location.GetAbsMax() > 1.e6 ||
			!FMath::IsFinite(M.Yaw) || !FMath::IsFinite(M.LengthCm) || M.LengthCm < 0.f ||
			M.PaidCents < -1 || M.PaidCents > MAX_int64 / 2) { return false; }
		AutoSaveSerCards(Ar, M.Cards, false, Version);
		if (Ar.IsError()) { return false; }
		for (const jip::Card& C : M.Cards)
		{
			SpillCount += C.IsBox() || C.IsBandedSet() ? 52 : 1;
			if (SpillCount > AutoSaveMaxItems) { return false; }
		}
		if (Version >= 6)
		{
			int32 ExtraBytes = 0;
			Ar << ExtraBytes;
			if (Ar.IsError() || ExtraBytes < 0 || ExtraBytes > Ar.TotalSize() - Ar.Tell()) { return false; }
			// 大きすぎる中身は読まずに飛ばす (中身の検査は LoadExtra がする)
			if (ExtraBytes > 0 && ExtraBytes <= 1024 * 1024)
			{
				M.Extra.SetNumUninitialized(ExtraBytes);
				Ar.Serialize(M.Extra.GetData(), ExtraBytes);
			}
			else { Ar.Seek(Ar.Tell() + ExtraBytes); }
		}
	}
	PendingMachine.Reset();
	PendingManual.Reset();
	DeliveryTimer = 0.f;
	if (Version >= 5)
	{
		AutoSaveSerCards(Ar, PendingMachine, false, Version);
		AutoSaveSerCards(Ar, PendingManual, false, Version);
		Ar << DeliveryTimer;
		if (!FMath::IsFinite(DeliveryTimer) || DeliveryTimer < 0.f) { return false; }
	}
	bPileEmptyAcknowledged = false;
	bUnranked = false;
	VacuumCards = 0;
	bConveyorDelivered = false;
	RunOwner.Reset();
	bLegacyRun = false;
	HeldPacks = {};
	Earnings.Reset();
	CardEvents.Reset();
	if (Version >= 6)
	{
		Ar << bPileEmptyAcknowledged << bUnranked << VacuumCards << bConveyorDelivered;
		int32 NE = 0, NC = 0;
		if (VacuumCards < 0 || !ReadCount(Ar, NE, AutoSaveMaxItems, 20)) { return false; }
		double Previous = FMath::Max(0.0, Elapsed - 60.0);
		int64 IncomeLeft = TotalIncome;
		Earnings.SetNum(NE);
		for (FJIPEarning& E : Earnings)
		{
			Ar << E.Time << E.Cents << E.bMachine;
			if (Ar.IsError() || !FMath::IsFinite(E.Time) || E.Time < Previous || E.Time > Elapsed || E.Cents <= 0 || E.Cents > IncomeLeft) { return false; }
			Previous = E.Time;
			IncomeLeft -= E.Cents;
		}
		if (!ReadCount(Ar, NC, AutoSaveMaxItems, 12)) { return false; }
		Previous = FMath::Max(0.0, Elapsed - 60.0);
		int64 CardsLeft = CardsSold;
		CardEvents.SetNum(NC);
		for (TPair<double, int32>& E : CardEvents)
		{
			Ar << E.Key << E.Value;
			if (Ar.IsError() || !FMath::IsFinite(E.Key) || E.Key < Previous || E.Key > Elapsed || E.Value <= 0 || E.Value > CardsLeft) { return false; }
			Previous = E.Key;
			CardsLeft -= E.Value;
		}
		Ar << RunOwner << bLegacyRun;
		int32 PackedBytes = 0;
		if (!ReadCount(Ar, PackedBytes, 3 + (1 + jip::SetCards) * 2 * MAX_uint16, 1)) { return false; }
		std::vector<uint8_t> Packed(static_cast<size_t>(PackedBytes));
		if (PackedBytes > 0) { Ar.Serialize(Packed.data(), PackedBytes); }
		if (Ar.IsError()) { return false; }
		// 中身の記録だけがおかしいときは、ランは捨てず、中身なし (従来の展開) で続ける
		HeldPacks.LoadHeld(Packed, { Held.GetData(), static_cast<size_t>(Held.Num()) });
	}
	return !Ar.IsError() && CheckFieldSize(Ar) && Field.Read(Ar, Version) && !Ar.IsError() && ValidSavedField(Field, TotalCards);
}

namespace JIPAutoSave
{
	FString Path()
	{
		const bool bSaveTest = JIPLaunch::IsSaveTest();
		return FPaths::ProjectSavedDir() / (bSaveTest ? TEXT("AutoTest/SaveGames") : TEXT("SaveGames")) / TEXT("JIPAutoSave.bin");
	}

	static constexpr int32 FileAttempts = 4;
	static constexpr float RetrySeconds = 0.05f;

	static EReadIssue ReadHeader(FArchive& Ar, uint32& Version, FSummary& Summary, int32& RawSize, int32& CSize)
	{
		// 実サイズが足りない場合と、存在するはずのバイトを読めない場合を区別する
		if (Ar.TotalSize() < 0) { return EReadIssue::Unavailable; }
		if (Ar.TotalSize() < 8) { return EReadIssue::Corrupt; }
		uint32 Magic = 0;
		Ar << Magic << Version;
		if (Ar.IsError()) { return EReadIssue::Unavailable; }
		if (Magic != AutoSaveMagic) { return EReadIssue::Corrupt; }
		if (Version < 4 || Version > AutoSaveVersion) { return EReadIssue::Unsupported; }
		if (Ar.TotalSize() < (Version == 4 ? 36 : 40)) { return EReadIssue::Corrupt; }
		double Seconds = 0.0;
		AutoSaveReadTime(Ar, Version, Seconds);
		Ar << Summary.ChipsCents << Summary.Jokers << Summary.JokersTotal << RawSize << CSize;
		if (Ar.IsError()) { return EReadIssue::Unavailable; }
		if (!FMath::IsFinite(Seconds) || Seconds < 0.0 || Seconds > MAX_int32) { return EReadIssue::Corrupt; }
		if (Summary.ChipsCents < 0 || Summary.Jokers < 0 || Summary.Jokers > jip::NumJokerTypes ||
			Summary.JokersTotal < 0 || Summary.JokersTotal > jip::NumJokerTypes) { return EReadIssue::Corrupt; }
		// deflate は最短2ビットで最大258バイト。小さなファイルの偽の展開長を先に弾く
		if (CSize < 6 || CSize > 1600000000 || Ar.Tell() + CSize != Ar.TotalSize() ||
			RawSize <= 0 || RawSize > 1500000000 || RawSize > 1032LL * CSize) { return EReadIssue::Corrupt; }
		Summary.Elapsed = static_cast<float>(Seconds);
		return EReadIssue::None;
	}

	// 読めなかった世代・退避できなかった世代は、次の保存時に必ず中身を再検証する
	static TSet<FString> ProtectedFiles;
	static FDateTime VerifiedTime;

	static void Quarantine(const FString& Filename)
	{
		IFileManager& Files = IFileManager::Get();
		const FString Dir = FPaths::GetPath(Filename);
		const FString Stamp = FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S-%s"));
		const FString Prefix = Dir / (TEXT("JIPAutoSave.bad-") + Stamp);
		FString Bad = Prefix + TEXT(".bin");
		for (int32 I = 1; Files.FileExists(*Bad); ++I) { Bad = Prefix + FString::Printf(TEXT("-%d.bin"), I); }
		if (!Files.Move(*Bad, *Filename, false))
		{
			ProtectedFiles.Add(Filename);
			UE_LOG(LogJIP, Error, TEXT("AutoSave: could not preserve %s as %s"), *Filename, *Bad);
			return;
		}
		ProtectedFiles.Remove(Filename);
		UE_LOG(LogJIP, Warning, TEXT("AutoSave: moved corrupt save to %s"), *Bad);
		TArray<FString> Old;
		Files.FindFiles(Old, *(Dir / TEXT("JIPAutoSave.bad-*.bin")), true, false);
		Old.Sort();
		for (int32 I = 0; I < Old.Num() - 3; ++I)
		{
			if (!Files.Delete(*(Dir / Old[I]))) { UE_LOG(LogJIP, Warning, TEXT("AutoSave: could not remove %s"), *Old[I]); }
		}
	}

	// Out がなければ概要だけを読む。ファイルからの読み取りとメモリ上の検証を分ける。
	static EReadIssue ReadFileData(const FString& Filename, FSummary& Summary, FJIPRunSave* Out = nullptr, jip::RunSetup Expected = {})
	{
		TUniquePtr<FArchive> Reader;
		for (int32 Attempt = 0; Attempt < FileAttempts && !Reader; ++Attempt)
		{
			if (Attempt > 0) { FPlatformProcess::Sleep(RetrySeconds); }
			Reader.Reset(IFileManager::Get().CreateFileReader(*Filename));
		}
		if (!Reader) { return EReadIssue::Unavailable; }
		uint32 Version = 0;
		int32 RawSize = 0, CSize = 0;
		const EReadIssue Header = ReadHeader(*Reader, Version, Summary, RawSize, CSize);
		if (Header != EReadIssue::None || !Out) { return Header; }
		TArray<uint8> Compressed;
		Compressed.SetNumUninitialized(CSize);
		Reader->Serialize(Compressed.GetData(), CSize);
		if (Reader->IsError() || Reader->Tell() != Reader->TotalSize()) { return EReadIssue::Unavailable; }
		if ((Compressed[1] & 0x20) != 0) { return EReadIssue::Corrupt; }   // 外部辞書を使う zlib は書かない
		TArray<uint8> Raw;
		Raw.SetNumUninitialized(RawSize);
		if (!FCompression::UncompressMemory(NAME_Zlib, Raw.GetData(), RawSize, Compressed.GetData(), CSize)) { return EReadIssue::Corrupt; }
		FMemoryReader RR(Raw);
		if (!Out->Read(RR, Version) || RR.Tell() != Raw.Num()) { return EReadIssue::Corrupt; }
		if (Summary.Elapsed != static_cast<float>(Out->Elapsed) || Summary.ChipsCents != Out->ChipsCents ||
			Summary.Jokers != Out->Jokers.Num() || Summary.JokersTotal != static_cast<int32>(Out->Field.Pile.Jokers.size())) { return EReadIssue::Corrupt; }

		// ランを切り替える前に、同じ山を仮に作ってセルごとの採取数も確かめる
		Expected.TotalCards = Out->TotalCards;
		const jip::PileConfig Config = jip::MakePileConfig(Expected);
		if (Out->Seed != Config.Seed || Out->TotalCards != Config.TotalCards) { return EReadIssue::SetupMismatch; }
		jip::PileModel Pile;
		Pile.Build(Config);
		return Pile.ImportState(Out->Field.Pile) ? EReadIssue::None : EReadIssue::Corrupt;
	}

	static void Preserve(const FString& Filename, EReadIssue Issue)
	{
		if (Issue == EReadIssue::Corrupt) { Quarantine(Filename); }
		else { ProtectedFiles.Add(Filename); }
	}

	static FSummary ReadAvailable(bool bReadOnly, FJIPRunSave* Out, const jip::RunSetup& Requested)
	{
		Flush();
		FSummary Result;
		const FString Primary = Path();
		const FString Tmp = Primary + TEXT(".tmp");
		TArray<FString> CorruptFiles;
		for (const FString& Filename : { Primary, Primary + TEXT(".bak"), Tmp })
		{
			// 本体か .bak が一時的に開けないだけなら、.tmp より再試行を優先する
			if (Filename == Tmp && Result.Issue == EReadIssue::Unavailable) { break; }
			if (JIPSaveFiles::IsMissing(Filename)) { ProtectedFiles.Remove(Filename); continue; }
			FJIPRunSave Candidate;
			FSummary Summary;
			// 書きかけの可能性がある .tmp は、タイトルでも本文と山まで検証する
			const EReadIssue Issue = ReadFileData(Filename, Summary, (Out || Filename == Tmp) ? &Candidate : nullptr, Requested);
			if (Issue == EReadIssue::None)
			{
				if (Out)
				{
					if (!bReadOnly)
					{
						for (const FString& BadFile : CorruptFiles) { Quarantine(BadFile); }
					}
					*Out = MoveTemp(Candidate);
					ProtectedFiles.Remove(Filename);
					if (Filename == Primary) { VerifiedTime = IFileManager::Get().GetTimeStamp(*Filename); }
					UE_LOG(LogJIP, Log, TEXT("AutoSave: loaded %s"), *Filename);
				}
				Summary.bValid = true;
				Summary.Issue = Result.Issue;
				return Summary;
			}
			if (Issue == EReadIssue::Corrupt)
			{
				if (Filename == Tmp) { continue; }   // 書きかけは通常の保存で上書きする
				CorruptFiles.Add(Filename);
			}
			if (!bReadOnly) { ProtectedFiles.Add(Filename); }
			if (Result.Issue == EReadIssue::None || Result.Issue == EReadIssue::Corrupt || Issue == EReadIssue::Unavailable) { Result.Issue = Issue; }
		}
		return Result;
	}

	FSummary ReadSummary(const jip::RunSetup& Requested, bool bReadOnly)
	{
		return ReadAvailable(bReadOnly, nullptr, Requested);
	}

	bool Read(FJIPRunSave& Out, FSummary& OutSummary, const jip::RunSetup& Requested, bool bReadOnly)
	{
		const FSummary Result = ReadAvailable(bReadOnly, &Out, Requested);
		// 一時的な失敗では前回の表示値だけを残す。読み込み成功とは扱わない
		if (!Result.bValid && Result.Issue == EReadIssue::Unavailable)
		{
			OutSummary.bValid = false;
			OutSummary.Issue = Result.Issue;
		}
		else { OutSummary = Result; }
		return Result.bValid;
	}

	static bool HasCorruptHeader(const FString& Filename)
	{
		FSummary Summary;
		return ReadFileData(Filename, Summary) == EReadIssue::Corrupt;
	}

	// 概要だけ読める破損もある。確認済みで、中身まで読めた世代だけを消す
	bool TryClearForNewGame(const jip::RunSetup& Requested, bool bDiscardSave)
	{
		Flush();
		const FString Primary = Path();
		const FString Tmp = Primary + TEXT(".tmp");
		if (!JIPSaveFiles::IsMissing(Tmp) && !HasCorruptHeader(Tmp)) { return false; }
		bool bFound = false;
		for (const FString& Filename : { Primary, Primary + TEXT(".bak") })
		{
			if (JIPSaveFiles::IsMissing(Filename)) { continue; }
			if (!bDiscardSave) { return false; }
			bFound = true;
			FJIPRunSave Previous;
			FSummary Summary;
			if (ReadFileData(Filename, Summary, &Previous, Requested) != EReadIssue::None) { return false; }
			ProtectedFiles.Remove(Filename);
		}
		return !bFound || Delete();
	}

	// 山や所有者だけではランを区別できない。別の退避に同じ内容が残ることを確かめる
	static bool SameArchive(const FString& First, const FString& Second, int64 Size)
	{
		IFileManager& Files = IFileManager::Get();
		TUniquePtr<FArchive> A(Files.CreateFileReader(*First));
		TUniquePtr<FArchive> B(Files.CreateFileReader(*Second));
		if (!A || !B || A->TotalSize() != Size || B->TotalSize() != Size) { return false; }
		uint8 Left[4096], Right[4096];
		while (Size > 0)
		{
			const int64 Count = FMath::Min(Size, static_cast<int64>(sizeof(Left)));
			A->Serialize(Left, Count);
			B->Serialize(Right, Count);
			if (A->IsError() || B->IsError() || FMemory::Memcmp(Left, Right, static_cast<SIZE_T>(Count)) != 0) { return false; }
			Size -= Count;
		}
		return true;
	}

	static void TrimArchives(const FString& Primary)
	{
		IFileManager& Files = IFileManager::Get();
		const FString Dir = FPaths::GetPath(Primary);
		const FString Tmp = Primary + TEXT(".tmp");
		struct FEntry { FString Stamp, Filename; int64 Size; bool bTemp; };
		TArray<FEntry> Entries;
		for (const FString& Source : { Primary, Primary + TEXT(".bak"), Tmp })
		{
			const FString Prefix = FPaths::GetCleanFilename(Source) + TEXT(".saved-");
			TArray<FString> Names;
			Files.FindFiles(Names, *(Dir / (Prefix + TEXT("*"))), true, false);
			for (const FString& Name : Names)
			{
				const FString Stamp = Name.Mid(Prefix.Len());
				// 日時と、同時刻の連番だけを対象にする
				bool bOurs = Stamp.Len() >= 19 && Stamp.Len() != 20;
				for (int32 K = 0; bOurs && K < Stamp.Len(); ++K)
				{
					bOurs = (K == 8 || K == 15 || K == 19) ? Stamp[K] == TEXT('-') : FChar::IsDigit(Stamp[K]);
				}
				if (!bOurs) { continue; }
				const FString Filename = Dir / Name;
				Entries.Add(FEntry{ Stamp, Filename, Files.FileSize(*Filename), Source == Tmp });
			}
		}
		Entries.Sort([](const FEntry& A, const FEntry& B)
		{
			const int32 Order = FCString::Strncmp(*A.Stamp, *B.Stamp, 19);
			if (Order != 0) { return Order > 0; }
			return A.Stamp.Len() != B.Stamp.Len() ? A.Stamp.Len() > B.Stamp.Len() : A.Stamp.Compare(B.Stamp) > 0;
		});
		// 最新3個と、旧ランの唯一の写しかもしれないものは残す
		for (int32 I = 3; I < Entries.Num(); ++I)
		{
			FEntry& Old = Entries[I];
			if (Old.Size < 0) { continue; }
			// 本体と .bak は最短のヘッダ (版4) 以上あれば破損していても保護する
			bool bRemove = (Old.bTemp || Old.Size < 36) && HasCorruptHeader(Old.Filename);
			for (int32 J = 0; !bRemove && J < I; ++J)
			{
				const FEntry& Newer = Entries[J];
				bRemove = Old.Size == Newer.Size && SameArchive(Old.Filename, Newer.Filename, Old.Size);
			}
			if (!bRemove) { continue; }
			if (!Files.Delete(*Old.Filename)) { UE_LOG(LogJIP, Warning, TEXT("AutoSave: could not remove %s"), *Old.Filename); }
			Old.Size = -1;   // 削除対象を別の写しとして数えない
		}
	}

	bool ArchiveForNewGame()
	{
		Flush();
		IFileManager& Files = IFileManager::Get();
		const FString Primary = Path();
		const FString Stamp = FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S-%s"));
		TArray<TPair<FString, FString>> Moved;
		// 本体は最後に移す。書きかけは通常の保存で上書きする
		const FString Tmp = Primary + TEXT(".tmp");
		for (const FString& Filename : { Tmp, Primary + TEXT(".bak"), Primary })
		{
			if (JIPSaveFiles::IsMissing(Filename)) { continue; }
			if (Filename == Tmp && HasCorruptHeader(Tmp)) { continue; }
			const FString Prefix = Filename + TEXT(".saved-") + Stamp;
			FString Dest = Prefix;
			for (int32 I = 1; Files.FileExists(*Dest); ++I) { Dest = Prefix + FString::Printf(TEXT("-%d"), I); }
			if (Files.DirectoryExists(*Filename) || !Files.Move(*Dest, *Filename, false, false, false, true))
			{
				// 途中で失敗したら、可能な限り元の名前に戻す。退避先は消さない
				for (const auto& Pair : Moved)
				{
					if (!Files.Move(*Pair.Key, *Pair.Value, false, false, false, true))
					{
						UE_LOG(LogJIP, Warning, TEXT("AutoSave: kept %s at %s"), *Pair.Key, *Pair.Value);
					}
				}
				return false;
			}
			Moved.Emplace(Filename, Dest);
		}
		for (const auto& Pair : Moved) { ProtectedFiles.Remove(Pair.Key); }
		TrimArchives(Primary);
		VerifiedTime = FDateTime::MinValue();
		GAutoSaveDone = FSummary();
		return true;
	}

	static bool WriteTemp(const FString& Tmp, const FAutoSaveJob& Job)
	{
		const FSummary& S = Job.Summary;
		TArray<uint8> Raw;
		FMemoryWriter Writer(Raw);
		Job.Save.Write(Writer);
		if (Writer.IsError() || Raw.Num() > 1500000000) { return false; }
		const int32 Bound = FCompression::CompressMemoryBound(NAME_Zlib, Raw.Num());
		if (Bound <= 0) { return false; }
		TArray<uint8> Comp;
		Comp.SetNumUninitialized(Bound);
		int32 CSize = Bound;
		if (!FCompression::CompressMemory(NAME_Zlib, Comp.GetData(), CSize, Raw.GetData(), Raw.Num())) { return false; }
		TUniquePtr<FArchive> Output(IFileManager::Get().CreateFileWriter(*Tmp));
		if (!Output) { return false; }
		uint32 M = AutoSaveMagic, V = AutoSaveVersion;
		double Elapsed = Job.Save.Elapsed;
		int64 Chips = S.ChipsCents;
		int32 Jokers = S.Jokers, JokersTotal = S.JokersTotal, RawSize = Raw.Num();
		*Output << M << V << Elapsed << Chips << Jokers << JokersTotal << RawSize << CSize;
		Output->Serialize(Comp.GetData(), CSize);
		return Output->Close() && !Output->IsError();
	}

	// 本体以外にも未対応版が残っている可能性がある。削除時は保護中の世代に触らない。
	static bool CanReplaceFiles(const FString& Primary, const jip::RunSetup* ForWrite)
	{
		IFileManager& Files = IFileManager::Get();
		const FString Tmp = Primary + TEXT(".tmp");
		for (const FString& Filename : { Primary, Primary + TEXT(".bak"), Tmp })
		{
			if (JIPSaveFiles::IsMissing(Filename))
			{
				ProtectedFiles.Remove(Filename);   // もう無いので、守るものも無い
				continue;
			}
			if (!ForWrite && ProtectedFiles.Contains(Filename)) { return false; }
			// 唯一残った正常な .tmp を次の書き込みで切り詰めない
			const bool bOnlyTemp = ForWrite && Filename == Tmp && JIPSaveFiles::IsMissing(Primary) && JIPSaveFiles::IsMissing(Primary + TEXT(".bak"));
			const bool bVerify = ForWrite && (bOnlyTemp || ProtectedFiles.Contains(Filename) || (Filename == Primary &&
				(VerifiedTime == FDateTime::MinValue() || VerifiedTime != Files.GetTimeStamp(*Primary))));
			FJIPRunSave Previous;
			FSummary Summary;
			const EReadIssue Issue = bVerify ? ReadFileData(Filename, Summary, &Previous, *ForWrite) : ReadFileData(Filename, Summary);
			if (Issue == EReadIssue::None)
			{
				if (bOnlyTemp && !Files.Move(*Primary, *Tmp, false, false, false, true)) { return false; }
				ProtectedFiles.Remove(Filename);
				continue;
			}
			if (Filename == Tmp)
			{
				if (Issue == EReadIssue::Corrupt) { continue; }   // 書きかけの一時ファイル
				return false;
			}
			if (!ForWrite && Issue == EReadIssue::Corrupt) { continue; }
			Preserve(Filename, Issue);
			if (ProtectedFiles.Contains(Filename)) { return false; }
		}
		return true;
	}

	static bool AutoSaveDoWrite(const FAutoSaveJob& Job)
	{
		IFileManager& Files = IFileManager::Get();
		const FString Primary = Path();
		const FString Tmp = Primary + TEXT(".tmp");
		const FString Bak = Primary + TEXT(".bak");
		if (!CanReplaceFiles(Primary, &Job.Requested)) { return false; }
		if (!Files.MakeDirectory(*FPaths::GetPath(Primary), true) || !WriteTemp(Tmp, Job)) { return false; }
		if (Files.FileExists(*Primary) && !Files.Move(*Bak, *Primary, true, true))
		{
			UE_LOG(LogJIP, Error, TEXT("AutoSave: could not back up %s"), *Primary);
			return false;
		}
		// 置換に失敗しても、前の世代は .bak から読める
		if (!Files.Move(*Primary, *Tmp, false)) { return false; }
		VerifiedTime = Files.GetTimeStamp(*Primary);
		return true;
	}

	static bool AutoSaveDrain()
	{
		bool bSaved = false;
		for (;;)
		{
			TUniquePtr<FAutoSaveJob> Job;
			{
				FScopeLock Lock(&GAutoSaveLock);
				if (!GAutoSaveNext) { GAutoSaveRunning = false; return bSaved; }
				Job = MoveTemp(GAutoSaveNext);
			}
			bSaved = AutoSaveDoWrite(*Job);
			if (bSaved)
			{
				FScopeLock Lock(&GAutoSaveLock);
				GAutoSaveDone = Job->Summary;
			}
			else
			{
				UE_LOG(LogJIP, Error, TEXT("AutoSave: write failed for %s"), *JIPAutoSave::Path());
				FScopeLock Lock(&GAutoSaveLock);
				GAutoSaveFailed = true;
			}
		}
	}

	void WriteAsync(FJIPRunSave&& Save, const FSummary& Summary, const jip::RunSetup& Requested)
	{
		auto Job = MakeUnique<FAutoSaveJob>();
		Job->Save = MoveTemp(Save);
		Job->Summary = Summary;
		Job->Requested = Requested;
		{
			FScopeLock Lock(&GAutoSaveLock);
			Swap(GAutoSaveNext, Job);
			if (GAutoSaveRunning) { return; }
			GAutoSaveRunning = true;
		}
		GAutoSaveWriter = Async(EAsyncExecution::ThreadPool, []() { return AutoSaveDrain(); });
	}

	bool TakeSavedSummary(FSummary& Out)
	{
		FScopeLock Lock(&GAutoSaveLock);
		if (!GAutoSaveDone.bValid) { return false; }
		Out = GAutoSaveDone;
		GAutoSaveDone = FSummary();
		return true;
	}

	bool TakeWriteFailed()
	{
		FScopeLock Lock(&GAutoSaveLock);
		const bool bFailed = GAutoSaveFailed;
		GAutoSaveFailed = false;
		return bFailed;
	}

	bool Delete()
	{
		Flush();
		IFileManager& Files = IFileManager::Get();
		const FString Primary = Path();
		const FString Bak = Primary + TEXT(".bak");
		if (!CanReplaceFiles(Primary, nullptr)) { return false; }
		for (const FString& Filename : { Primary + TEXT(".tmp"), Bak, Primary })
		{
			const int32 Attempts = Filename == Bak ? FileAttempts : 1;
			for (int32 Attempt = 0; !JIPSaveFiles::IsMissing(Filename) && !Files.Delete(*Filename, true, true, true); ++Attempt)
			{
				if (Attempt + 1 >= Attempts)
				{
					UE_LOG(LogJIP, Error, TEXT("AutoSave: could not delete %s"), *Filename);
					return false;
				}
				FPlatformProcess::Sleep(RetrySeconds);
			}
		}
		VerifiedTime = FDateTime::MinValue();
		GAutoSaveDone = FSummary();
		return true;
	}

	bool Flush()
	{
		const bool bSaved = !GAutoSaveWriter.IsValid() || GAutoSaveWriter.Get();
		GAutoSaveWriter = TFuture<bool>();
		return bSaved;
	}
}
