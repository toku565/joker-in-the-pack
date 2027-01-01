#include "Game/JIPSaveGame.h"

#include "Game/JIPAutoSave.h"
#include "JokerInThePack.h"
#include "HAL/FileManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/EngineVersion.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/CustomVersion.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "UObject/ObjectVersion.h"
#include "UObject/UObjectGlobals.h"
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

bool JIPSaveFiles::IsMissing(const FString& Filename)
{
	IFileManager& Files = IFileManager::Get();
#if PLATFORM_WINDOWS
	// アクセス拒否を「ファイルなし」と取り違えない
	const FString Absolute = Files.ConvertToAbsolutePathForExternalAppForWrite(*Filename);
	if (::GetFileAttributesW(*Absolute) != MAX_uint32) { return false; }
	const uint32 ErrorCode = ::GetLastError();
	return ErrorCode == ERROR_FILE_NOT_FOUND || ErrorCode == ERROR_PATH_NOT_FOUND;
#else
	return !Files.FileExists(*Filename);
#endif
}

namespace
{
	constexpr int32 MaxProfileBytes = 16 * 1024 * 1024;

	FString JIPProfilePath()
	{
		return FPaths::ProjectSavedDir() / TEXT("SaveGames") / (FString(UJIPSaveGame::SlotName()) + TEXT(".sav"));
	}

	// UE 5.8 の GVAS。ヘッダの途中で切れていると、UE 標準の読込は不明な版で check に入る
	UJIPSaveGame* ReadProfile(const TArray<uint8>& Bytes)
	{
		FMemoryReader Reader(Bytes, true);
		Reader.ArMaxSerializeSize = Bytes.Num();
		int32 Tag = 0, Version = 0;
		Reader << Tag << Version;
		if (Reader.IsError() || Tag != 0x53415647 || Version != 3) { return nullptr; }
		FPackageFileVersion PackageVersion;
		FEngineVersion EngineVersion;
		Reader << PackageVersion;
		if (Reader.IsError() || PackageVersion < EUnrealEngineObjectUE5Version::INITIAL_VERSION ||
			PackageVersion.ToValue() > GPackageFileUEVersion.ToValue()) { return nullptr; }
		Reader << EngineVersion;
		int32 Format = 0, Count = 0;
		Reader << Format << Count;
		if (Reader.IsError() || Format != static_cast<int32>(ECustomVersionSerializationFormat::Optimized) ||
			Count < 0 || Count > (Reader.TotalSize() - Reader.Tell()) / 20) { return nullptr; }   // GUID と版
		Reader.SetUEVer(PackageVersion);
		Reader.SetEngineVer(EngineVersion);
		Reader.Seek(Reader.Tell() - 4);
		FCustomVersionContainer Versions;
		Versions.Serialize(Reader, ECustomVersionSerializationFormat::Optimized);
		Reader.SetCustomVersions(Versions);
		FString ClassName;
		Reader << ClassName;
		if (Reader.IsError() || ClassName != UJIPSaveGame::StaticClass()->GetPathName()) { return nullptr; }

		UJIPSaveGame* Profile = Cast<UJIPSaveGame>(UGameplayStatics::CreateSaveGameObject(UJIPSaveGame::StaticClass()));
		if (!Profile) { return nullptr; }
		FObjectAndNameAsStringProxyArchive Archive(Reader, true);
		Profile->Serialize(Archive);
		return !Archive.IsError() && !Reader.IsError() && Reader.Tell() == Reader.TotalSize() ? Profile : nullptr;
	}

	bool WriteProfile(UJIPSaveGame* Profile, bool bAllowReplace)
	{
		TArray<uint8> Bytes;
		if (!UGameplayStatics::SaveGameToMemory(Profile, Bytes) || Bytes.IsEmpty() || Bytes.Num() > MaxProfileBytes) { return false; }
		IFileManager& Files = IFileManager::Get();
		const FString Dest = JIPProfilePath();
		const FString Dir = FPaths::GetPath(Dest);
		if (!Files.MakeDirectory(*Dir, true)) { return false; }
		const FString Temp = FPaths::CreateTempFilename(*Dir, TEXT("JIPProfile-"));
		if (FFileHelper::SaveArrayToFile(Bytes, *Temp) && Files.FileSize(*Temp) == Bytes.Num())
		{
#if PLATFORM_WINDOWS
			// IFileManager::Move の置換は先に本体を消す。同じディレクトリ内で一度に置き換える
			const FString From = Files.ConvertToAbsolutePathForExternalAppForWrite(*Temp);
			const FString To = Files.ConvertToAbsolutePathForExternalAppForWrite(*Dest);
			const uint32 Flags = MOVEFILE_WRITE_THROUGH | (bAllowReplace ? MOVEFILE_REPLACE_EXISTING : 0);
			if (::MoveFileExW(*From, *To, Flags)) { return true; }
#else
			if ((bAllowReplace || !Files.FileExists(*Dest)) && Files.Move(*Dest, *Temp, false)) { return true; }
#endif
		}
		Files.Delete(*Temp);
		return false;
	}
}

UJIPSaveGame* UJIPSaveGame::LoadOrCreate()
{
	const FString Filename = JIPProfilePath();
	const bool bExisting = !JIPLaunch::IsSaveTest() && !JIPSaveFiles::IsMissing(Filename);
	if (bExisting)
	{
		TArray<uint8> Bytes;
		const int64 Size = IFileManager::Get().FileSize(*Filename);
		if (Size > 0 && Size <= MaxProfileBytes && FFileHelper::LoadFileToArray(Bytes, *Filename) && Bytes.Num() == Size)
		{
			UJIPSaveGame* Loaded = ReadProfile(Bytes);
			if (Loaded && Loaded->SaveVersion >= 0 && Loaded->SaveVersion <= GetDefault<UJIPSaveGame>()->SaveVersion)
			{
				Loaded->bCanReplace = true;
				if (Loaded->SaveVersion < 2)
				{
					// 垂直同期の初期値を ON に変えた。前の OFF は選んだものではなく初期値なので、1回だけ ON にする
					Loaded->Options.bVSync = true;
					Loaded->SaveVersion = 2;
				}
				return Loaded;
			}
		}
		UE_LOG(LogJIP, Warning, TEXT("Profile: could not load %s, writes disabled"), *Filename);
	}
	UJIPSaveGame* Fresh = Cast<UJIPSaveGame>(UGameplayStatics::CreateSaveGameObject(UJIPSaveGame::StaticClass()));
	if (Fresh && bExisting)
	{
		Fresh->bWriteBlocked = true;
		Fresh->bSaveFailure = true;
	}
	return Fresh;
}

bool UJIPSaveGame::Save()
{
	if (JIPLaunch::IsAutoTest()) { return true; }
	if (bWriteBlocked) { bSaveFailure = true; return false; }
	if (!WriteProfile(this, bCanReplace))
	{
		UE_LOG(LogJIP, Warning, TEXT("Profile: could not save %s"), *JIPProfilePath());
		bSaveFailure = true;
		return false;
	}
	bCanReplace = true;
	return true;
}

bool UJIPSaveGame::TakeSaveFailure()
{
	const bool bFailed = bSaveFailure;
	bSaveFailure = false;
	return bFailed;
}
