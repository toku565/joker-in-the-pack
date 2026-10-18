#include "Game/JIPAutoSave.h"

#include "JokerInThePack.h"

#include "Async/Async.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/Compression.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "HAL/ThreadSafeCounter.h"

namespace
{
	constexpr uint32 AutoSaveMagic = 0x5350494A;   // "JIPS"
	constexpr uint32 AutoSaveVersion = 4;
	constexpr int32 AutoSaveMaxItems = 8000000;    // 壊れたファイルで巨大な確保をしないための上限

	FThreadSafeCounter GAutoSavePending;

	void AutoSaveSerCards(FArchive& Ar, TArray<jip::Card>& Cards, bool bSaving)
	{
		int32 N = Cards.Num();
		Ar << N;
		if (!bSaving)
		{
			if (N < 0 || N > AutoSaveMaxItems) { Ar.SetError(); return; }
			Cards.SetNum(N);
		}
		for (jip::Card& C : Cards) { JIPSerCard(Ar, C); }
	}

	void AutoSaveSerInts(FArchive& Ar, TArray<int32>& A, bool bSaving)
	{
		int32 N = A.Num();
		Ar << N;
		if (!bSaving)
		{
			if (N < 0 || N > 100000) { Ar.SetError(); return; }
			A.SetNum(N);
		}
		for (int32& V : A) { Ar << V; }
	}

	void AutoSaveDoWrite(const TArray<uint8>& Raw, const JIPAutoSave::FSummary& S)
	{
		int32 Bound = FCompression::CompressMemoryBound(NAME_Zlib, Raw.Num());
		TArray<uint8> Comp;
		Comp.SetNumUninitialized(Bound);
		int32 CSize = Bound;
		if (!FCompression::CompressMemory(NAME_Zlib, Comp.GetData(), CSize, Raw.GetData(), Raw.Num())) { return; }
		TArray<uint8> File;
		FMemoryWriter W(File);
		uint32 M = AutoSaveMagic, V = AutoSaveVersion;
		float Elapsed = S.Elapsed;
		int64 Chips = S.ChipsCents;
		int32 Jokers = S.Jokers, JokersTotal = S.JokersTotal, RawSize = Raw.Num();
		W << M << V << Elapsed << Chips << Jokers << JokersTotal << RawSize << CSize;
		W.Serialize(Comp.GetData(), CSize);
		const FString Path = JIPAutoSave::Path();
		const FString Tmp = Path + TEXT(".tmp");
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
		if (FFileHelper::SaveArrayToFile(File, *Tmp))
		{
			IFileManager::Get().Move(*Path, *Tmp, true, true);
		}
	}

	void AutoSaveBuild(const FJIPRunSave& Save, TArray<uint8>& Raw)
	{
		FMemoryWriter W(Raw);
		Save.Write(W);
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
		Ar << M.Kind << M.Location << M.Yaw << M.LengthCm << M.bEnabled;
		AutoSaveSerCards(Ar, M.Cards, true);
	}
	S.Field.Write(Ar);
}

bool FJIPRunSave::Read(FArchive& Ar)
{
	Ar << Seed << TotalCards << Elapsed << SpeedRecord << ChipsCents;
	AutoSaveSerInts(Ar, SkillLevels, false);
	AutoSaveSerInts(Ar, Jokers, false);
	AutoSaveSerCards(Ar, Stack, false);
	AutoSaveSerCards(Ar, Held, false);
	Ar << PlayerLocation << Pitch << Yaw << Hotbar << MissionIndex << MissionProgress;
	Ar << PeakChips << TotalIncome << CardsSold << BestCpm << Builds << BeltMax << BestCardsPm;
	int32 NM = 0;
	Ar << NM;
	if (Ar.IsError() || NM < 0 || NM > 10000) { return false; }
	Machines.SetNum(NM);
	for (FJIPSavedMachine& M : Machines)
	{
		Ar << M.Kind << M.Location << M.Yaw << M.LengthCm << M.bEnabled;
		AutoSaveSerCards(Ar, M.Cards, false);
	}
	if (Ar.IsError()) { return false; }
	return Field.Read(Ar) && !Ar.IsError();
}

namespace JIPAutoSave
{
	FString Path()
	{
		return FPaths::ProjectSavedDir() / TEXT("SaveGames") / TEXT("JIPAutoSave.bin");
	}

	FSummary ReadSummary()
	{
		FSummary Out;
		TUniquePtr<FArchive> F(IFileManager::Get().CreateFileReader(*Path()));
		if (!F) { return Out; }
		uint32 M = 0, V = 0;
		*F << M << V;
		if (M != AutoSaveMagic || V != AutoSaveVersion) { return Out; }
		*F << Out.Elapsed << Out.ChipsCents << Out.Jokers << Out.JokersTotal;
		Out.bValid = !F->IsError();
		return Out;
	}

	bool Read(FJIPRunSave& Out)
	{
		Flush();
		TArray<uint8> File;
		if (!FFileHelper::LoadFileToArray(File, *Path())) { return false; }
		FMemoryReader R(File);
		uint32 M = 0, V = 0;
		float Elapsed = 0.f;
		int64 Chips = 0;
		int32 Jokers = 0, JokersTotal = 0, RawSize = 0, CSize = 0;
		R << M << V;
		if (M != AutoSaveMagic || V != AutoSaveVersion) { return false; }
		R << Elapsed << Chips << Jokers << JokersTotal << RawSize << CSize;
		const int64 Pos = R.Tell();
		if (R.IsError() || RawSize <= 0 || RawSize > 1500000000 || CSize <= 0 || Pos + CSize > File.Num())
		{
			UE_LOG(LogJIP, Warning, TEXT("AutoSave: bad header (raw=%d comp=%d pos=%lld file=%d)"), RawSize, CSize, Pos, File.Num());
			return false;
		}
		TArray<uint8> Raw;
		Raw.SetNumUninitialized(RawSize);
		if (!FCompression::UncompressMemory(NAME_Zlib, Raw.GetData(), RawSize, File.GetData() + Pos, CSize))
		{
			UE_LOG(LogJIP, Warning, TEXT("AutoSave: could not decompress"));
			return false;
		}
		FMemoryReader RR(Raw);
		const bool bOk = Out.Read(RR);
		if (!bOk) { UE_LOG(LogJIP, Warning, TEXT("AutoSave: could not read the data (pos %lld of %d)"), RR.Tell(), Raw.Num()); }
		return bOk;
	}

	void WriteAsync(const FJIPRunSave& Save, const FSummary& Summary)
	{
		TArray<uint8> Raw;
		AutoSaveBuild(Save, Raw);   // ゲームスレッドで中身をコピーしておく (圧縮と書き込みだけ別スレッド)
		GAutoSavePending.Increment();
		Async(EAsyncExecution::ThreadPool, [Raw = MoveTemp(Raw), Summary]()
		{
			AutoSaveDoWrite(Raw, Summary);
			GAutoSavePending.Decrement();
		});
	}

	void WriteSync(const FJIPRunSave& Save, const FSummary& Summary)
	{
		Flush();
		TArray<uint8> Raw;
		AutoSaveBuild(Save, Raw);
		AutoSaveDoWrite(Raw, Summary);
	}

	void Delete()
	{
		Flush();
		IFileManager::Get().Delete(*Path(), false, true, true);
	}

	void Flush()
	{
		while (GAutoSavePending.GetValue() > 0) { FPlatformProcess::Sleep(0.005f); }
	}
}
