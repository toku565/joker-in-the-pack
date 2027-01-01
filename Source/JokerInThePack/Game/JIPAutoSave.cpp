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
#include "Misc/Compression.h"
#include "Misc/Paths.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

namespace
{
	constexpr uint32 AutoSaveMagic = 0x5350494A;   // "JIPS"
	constexpr uint32 AutoSaveVersion = 5;
	constexpr int32 AutoSaveMaxItems = 8000000;    // 壊れたファイルで巨大な確保をしないための上限

	struct FAutoSaveJob
	{
		FJIPRunSave Save;
		JIPAutoSave::FSummary Summary;
		jip::RunSetup Requested;
	};

	// 依頼・待機はゲームスレッドだけ。書き込み中の次は、最新の1件だけ残す
	TFuture<void> GAutoSaveWriter;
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
	}
	AutoSaveSerCards(Ar, S.PendingMachine, true);
	AutoSaveSerCards(Ar, S.PendingManual, true);
	Ar << S.DeliveryTimer;
	S.Field.Write(Ar);
}

bool FJIPRunSave::Read(FArchive& Ar, uint32 Version)
{
	Ar << Seed << TotalCards;
	AutoSaveReadTime(Ar, Version, Elapsed);
	AutoSaveReadTime(Ar, Version, SpeedRecord);
	Ar << ChipsCents;
	if (Ar.IsError() || !FMath::IsFinite(Elapsed) || Elapsed < 0.0 || !FMath::IsFinite(SpeedRecord)) { return false; }
	AutoSaveSerInts(Ar, SkillLevels, false);
	AutoSaveSerInts(Ar, Jokers, false);
	AutoSaveSerCards(Ar, Stack, false, Version);
	AutoSaveSerCards(Ar, Held, false, Version);
	Ar << PlayerLocation << Pitch << Yaw << Hotbar << MissionIndex << MissionProgress;
	Ar << PeakChips << TotalIncome << CardsSold << BestCpm << Builds << BeltMax << BestCardsPm;
	int32 NM = 0;
	Ar << NM;
	if (Ar.IsError() || NM < 0 || NM > 10000) { return false; }
	Machines.SetNum(NM);
	for (FJIPSavedMachine& M : Machines)
	{
		Ar << M.Kind << M.Location << M.Yaw << M.LengthCm << M.bEnabled;
		if (Version >= 5) { Ar << M.PaidCents; }
		else { M.PaidCents = -1; }
		if (Ar.IsError() || M.Kind >= jip::NumMachines || M.Location.ContainsNaN() || !FMath::IsFinite(M.Yaw) || !FMath::IsFinite(M.LengthCm)) { return false; }
		AutoSaveSerCards(Ar, M.Cards, false, Version);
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
	if (Ar.IsError() || PlayerLocation.ContainsNaN() || !FMath::IsFinite(Pitch) || !FMath::IsFinite(Yaw) || MissionIndex < 0) { return false; }
	return Field.Read(Ar) && !Ar.IsError();
}

namespace JIPAutoSave
{
	FString Path()
	{
		const bool bSaveTest = FParse::Param(FCommandLine::Get(), TEXT("JIPAutoTest")) && FParse::Param(FCommandLine::Get(), TEXT("JIPSaveTest"));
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
		if (Version != 4 && Version != AutoSaveVersion) { return EReadIssue::Unsupported; }
		if (Ar.TotalSize() < (Version == 4 ? 36 : 40)) { return EReadIssue::Corrupt; }
		double Seconds = 0.0;
		AutoSaveReadTime(Ar, Version, Seconds);
		Ar << Summary.ChipsCents << Summary.Jokers << Summary.JokersTotal << RawSize << CSize;
		if (Ar.IsError()) { return EReadIssue::Unavailable; }
		if (!FMath::IsFinite(Seconds) || Seconds < 0.0 || Seconds > MAX_int32) { return EReadIssue::Corrupt; }
		if (RawSize <= 0 || RawSize > 1500000000 || CSize <= 0 || CSize > 1600000000 || Ar.Tell() + CSize != Ar.TotalSize()) { return EReadIssue::Corrupt; }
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
		TArray<uint8> Raw;
		Raw.SetNumUninitialized(RawSize);
		if (!FCompression::UncompressMemory(NAME_Zlib, Raw.GetData(), RawSize, Compressed.GetData(), CSize)) { return EReadIssue::Corrupt; }
		FMemoryReader RR(Raw);
		if (!Out->Read(RR, Version) || RR.Tell() != Raw.Num()) { return EReadIssue::Corrupt; }
		if (Summary.Elapsed != static_cast<float>(Out->Elapsed) || Summary.ChipsCents != Out->ChipsCents || Summary.Jokers != Out->Jokers.Num()) { return EReadIssue::Corrupt; }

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

	static FSummary ReadAvailable(bool bReadOnly, FJIPRunSave* Out = nullptr, const jip::RunSetup& Requested = {})
	{
		Flush();
		FSummary Result;
		for (const FString& Filename : { Path(), Path() + TEXT(".bak") })
		{
			if (!IFileManager::Get().FileExists(*Filename)) { continue; }
			FJIPRunSave Candidate;
			FSummary Summary;
			const EReadIssue Issue = ReadFileData(Filename, Summary, Out ? &Candidate : nullptr, Requested);
			if (Issue == EReadIssue::None)
			{
				if (Out)
				{
					*Out = MoveTemp(Candidate);
					ProtectedFiles.Remove(Filename);
					if (Filename == Path()) { VerifiedTime = IFileManager::Get().GetTimeStamp(*Filename); }
					UE_LOG(LogJIP, Log, TEXT("AutoSave: loaded %s"), *Filename);
				}
				Summary.bValid = true;
				Summary.Issue = Result.Issue;
				return Summary;
			}
			if (!bReadOnly) { Preserve(Filename, Issue); }
			if (Result.Issue == EReadIssue::None || Result.Issue == EReadIssue::Corrupt) { Result.Issue = Issue; }
		}
		return Result;
	}

	FSummary ReadSummary(bool bReadOnly)
	{
		return ReadAvailable(bReadOnly);
	}

	bool Read(FJIPRunSave& Out, FSummary& OutSummary, const jip::RunSetup& Requested, bool bReadOnly)
	{
		OutSummary = ReadAvailable(bReadOnly, &Out, Requested);
		return OutSummary.bValid;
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
		if (!ForWrite && !ProtectedFiles.IsEmpty()) { return false; }
		IFileManager& Files = IFileManager::Get();
		const FString Tmp = Primary + TEXT(".tmp");
		for (const FString& Filename : { Primary, Primary + TEXT(".bak"), Tmp })
		{
			if (!Files.FileExists(*Filename))
			{
				ProtectedFiles.Remove(Filename);   // もう無いので、守るものも無い
				continue;
			}
			const bool bVerify = ForWrite && (ProtectedFiles.Contains(Filename) || (Filename == Primary &&
				(VerifiedTime == FDateTime::MinValue() || VerifiedTime != Files.GetTimeStamp(*Primary))));
			FJIPRunSave Previous;
			FSummary Summary;
			const EReadIssue Issue = bVerify ? ReadFileData(Filename, Summary, &Previous, *ForWrite) : ReadFileData(Filename, Summary);
			if (Issue == EReadIssue::None) { ProtectedFiles.Remove(Filename); continue; }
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

	static void AutoSaveDrain()
	{
		for (;;)
		{
			TUniquePtr<FAutoSaveJob> Job;
			{
				FScopeLock Lock(&GAutoSaveLock);
				if (!GAutoSaveNext) { GAutoSaveRunning = false; return; }
				Job = MoveTemp(GAutoSaveNext);
			}
			if (AutoSaveDoWrite(*Job))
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
		GAutoSaveWriter = Async(EAsyncExecution::ThreadPool, []() { AutoSaveDrain(); });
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

	void Delete()
	{
		Flush();
		VerifiedTime = FDateTime::MinValue();
		GAutoSaveDone = FSummary();
		IFileManager& Files = IFileManager::Get();
		const FString Primary = Path();
		const FString Bak = Primary + TEXT(".bak");
		if (!CanReplaceFiles(Primary, nullptr)) { return; }
		for (const FString& Filename : { Bak, Primary + TEXT(".tmp"), Primary })
		{
			const int32 Attempts = Filename == Bak ? FileAttempts : 1;
			for (int32 Attempt = 0; !Files.Delete(*Filename, false, true, true); ++Attempt)
			{
				if (Attempt + 1 >= Attempts)
				{
					UE_LOG(LogJIP, Error, TEXT("AutoSave: could not delete %s"), *Filename);
					return;
				}
				FPlatformProcess::Sleep(RetrySeconds);
			}
		}
	}

	void Flush()
	{
		GAutoSaveWriter.Wait();
		GAutoSaveWriter = TFuture<void>();
	}
}
