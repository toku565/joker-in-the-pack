#include "Game/JIPAudio.h"

#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Components/AudioComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"

namespace
{
	const TCHAR* const SoundNames[static_cast<int32>(EJIPSound::Count)] = {
		TEXT("S_Pickup"), TEXT("S_Flip"), TEXT("S_Dig"), TEXT("S_Deposit"), TEXT("S_Chip"),
		TEXT("S_Hand1"), TEXT("S_Hand2"), TEXT("S_Hand3"), TEXT("S_Hand4"),
		TEXT("S_Joker"), TEXT("S_Buy"), TEXT("S_UIMove"), TEXT("S_UIOpen"), TEXT("S_Error"),
		TEXT("S_Step1"), TEXT("S_Step2"), TEXT("S_Step3"), TEXT("S_Step4"),
		TEXT("S_Throw"), TEXT("S_Blower"), TEXT("S_Vacuum"),
	};

	USoundBase* GetSound(EJIPSound Sound)
	{
		static USoundBase* Cache[static_cast<int32>(EJIPSound::Count)] = {};
		static bool Tried[static_cast<int32>(EJIPSound::Count)] = {};
		const int32 I = static_cast<int32>(Sound);
		if (!Tried[I])
		{
			Tried[I] = true;
			const FString Path = FString::Printf(TEXT("/Game/JokerInThePack/Sounds/%s.%s"), SoundNames[I], SoundNames[I]);
			Cache[I] = LoadObject<USoundBase>(nullptr, *Path);
			if (Cache[I])
			{
				Cache[I]->AddToRoot(); // ずっと使うので GC させない
			}
		}
		return Cache[I];
	}
}

int32 JIPAudio::CountAvailable()
{
	int32 Loaded = 0;
	for (int32 I = 0; I < static_cast<int32>(EJIPSound::Count); ++I)
	{
		if (GetSound(static_cast<EJIPSound>(I))) { ++Loaded; }
	}
	return Loaded;
}

namespace
{
	float GAudioMaster = 0.9f, GAudioSfx = 1.f, GAudioMusic = 0.55f, GAudioAmbient = 0.8f;
}

void JIPAudio::SetVolumes(float Master, float Sfx, float Music, float Ambient)
{
	GAudioMaster = FMath::Clamp(Master, 0.f, 1.f);
	GAudioSfx = FMath::Clamp(Sfx, 0.f, 1.f);
	GAudioMusic = FMath::Clamp(Music, 0.f, 1.f);
	GAudioAmbient = FMath::Clamp(Ambient, 0.f, 1.f);
}

float JIPAudio::MusicGain() { return GAudioMaster * GAudioMusic; }
float JIPAudio::AmbientGain() { return GAudioMaster * GAudioAmbient; }

void JIPAudio::Play(const UObject* WorldContext, EJIPSound Sound, float Volume, float Pitch)
{
	if (!WorldContext || Sound >= EJIPSound::Count) { return; }
	if (USoundBase* S = GetSound(Sound))
	{
		UGameplayStatics::PlaySound2D(WorldContext, S, Volume * GAudioMaster * GAudioSfx, Pitch);
	}
}

UAudioComponent* JIPAudio::PlayStoppable(const UObject* WorldContext, EJIPSound Sound, float Volume, float Pitch)
{
	if (!WorldContext || Sound >= EJIPSound::Count) { return nullptr; }
	USoundBase* S = GetSound(Sound);
	if (!S) { return nullptr; }
	return UGameplayStatics::SpawnSound2D(WorldContext, S, Volume * GAudioMaster * GAudioSfx, Pitch, 0.f, nullptr, false, true);
}

void JIPAudio::PlayAt(const UObject* WorldContext, EJIPSound Sound, const FVector& Location, float Volume, float Pitch, float MaxDistance, float FullDistance)
{
	if (!WorldContext) { return; }
	const UWorld* World = WorldContext->GetWorld();
	const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!Pawn) { return; }
	const float Dist = static_cast<float>(FVector::Dist(Pawn->GetActorLocation(), Location));
	if (Dist >= MaxDistance) { return; }
	float Fall;
	if (FullDistance > 0.f && FullDistance < MaxDistance)
	{
		// FullDistance までは同じ音量、そこから MaxDistance までで一気に消える
		Fall = Dist <= FullDistance ? 1.f : FMath::Square((MaxDistance - Dist) / (MaxDistance - FullDistance));
	}
	else
	{
		// 近いうちは大きく、離れるほど小さく (二乗で落とす)
		Fall = FMath::Square(1.f - Dist / MaxDistance);
	}
	Play(WorldContext, Sound, Volume * Fall, Pitch);
}

namespace
{
	struct FBgLoop
	{
		TWeakObjectPtr<UAudioComponent> Comp;
		TWeakObjectPtr<USoundBase> Sound;
		float Level = 0.f;
	};
	FBgLoop GTitleMusic, GAmbient;

	void TickLoop(FBgLoop& L, const UObject* Ctx, const TCHAR* Asset, float Target, float Gain, float Dt)
	{
		L.Level = FMath::FInterpTo(L.Level, Target, Dt, 1.2f);
		const float Vol = L.Level * Gain;
		if (!L.Comp.IsValid())
		{
			if (Vol <= 0.001f) { return; }
			if (!L.Sound.IsValid())
			{
				USoundBase* S = LoadObject<USoundBase>(nullptr, *FString::Printf(TEXT("/Game/JokerInThePack/Sounds/%s.%s"), Asset, Asset));
				if (S) { S->AddToRoot(); }
				L.Sound = S;
			}
			if (!L.Sound.IsValid()) { return; }
			L.Comp = UGameplayStatics::CreateSound2D(Ctx, L.Sound.Get(), Vol, 1.f, 0.f, nullptr, true, false);
			if (L.Comp.IsValid()) { L.Comp->Play(); }
			return;
		}
		L.Comp->SetVolumeMultiplier(FMath::Max(Vol, 0.0001f));
	}

	// ---- ゲーム中の BGM: 何曲かを順番に1回ずつ流す (同じ曲のくり返しで単調にならないように) ----
	const TCHAR* const GameTracks[] = { TEXT("S_Music"), TEXT("S_Music2"), TEXT("S_Music3"), TEXT("S_Music4") };
	constexpr int32 NumGameTracks = UE_ARRAY_COUNT(GameTracks);
	constexpr float TrackGapSeconds = 4.f;   // 曲と曲のあいだの静かな時間

	struct FBgPlaylist
	{
		TWeakObjectPtr<UAudioComponent> Comp;
		TWeakObjectPtr<USoundBase> Sounds[NumGameTracks];
		bool bTried[NumGameTracks] = {};
		int32 Index = -1;
		float Level = 0.f;
		float Gap = 0.f;
	};
	FBgPlaylist GPlaylist;

	USoundBase* LoadTrack(FBgPlaylist& P, int32 I)
	{
		if (!P.Sounds[I].IsValid() && !P.bTried[I])
		{
			P.bTried[I] = true;
			USoundBase* S = LoadObject<USoundBase>(nullptr, *FString::Printf(TEXT("/Game/JokerInThePack/Sounds/%s.%s"), GameTracks[I], GameTracks[I]));
			if (S) { S->AddToRoot(); }
			P.Sounds[I] = S;
		}
		return P.Sounds[I].Get();
	}

	void TickPlaylist(FBgPlaylist& P, const UObject* Ctx, float Target, float Gain, float Dt)
	{
		P.Level = FMath::FInterpTo(P.Level, Target, Dt, 1.2f);
		const float Vol = P.Level * Gain;
		if (P.Comp.IsValid())
		{
			if (P.Comp->IsPlaying())
			{
				P.Comp->SetVolumeMultiplier(FMath::Max(Vol, 0.0001f));
				return;
			}
			// 1曲終わった: 少し間をあけて次の曲へ
			P.Comp->DestroyComponent();
			P.Comp.Reset();
			P.Gap = TrackGapSeconds;
			return;
		}
		if (P.Gap > 0.f) { P.Gap -= Dt; return; }
		if (Vol <= 0.001f) { return; }
		// 次の曲 (初めはどれから始まるかを変える)。読み込めない曲は飛ばす
		for (int32 Step = 0; Step < NumGameTracks; ++Step)
		{
			const int32 I = P.Index < 0 ? FMath::RandRange(0, NumGameTracks - 1) : (P.Index + 1) % NumGameTracks;
			P.Index = I;
			if (USoundBase* S = LoadTrack(P, I))
			{
				P.Comp = UGameplayStatics::CreateSound2D(Ctx, S, Vol, 1.f, 0.f, nullptr, true, false);
				if (P.Comp.IsValid()) { P.Comp->Play(); }
				return;
			}
		}
	}
}

int32 JIPAudio::GetGameMusicTrack()
{
	return GPlaylist.Comp.IsValid() ? GPlaylist.Index : -1;
}

void JIPAudio::SkipGameMusicTrack()
{
	if (GPlaylist.Comp.IsValid()) { GPlaylist.Comp->Stop(); }
}

void JIPAudio::StopGameMusic()
{
	if (UAudioComponent* Playing = GPlaylist.Comp.Get())
	{
		Playing->Stop();
		Playing->DestroyComponent();
	}
	GPlaylist.Comp.Reset();
	GPlaylist.Index = -1;
	GPlaylist.Level = 0.f;
	GPlaylist.Gap = 0.f;
}

void JIPAudio::TickBackground(const UObject* WorldContext, float DeltaSeconds, float TitleMusicLevel, float GameMusicLevel, float AmbientLevel)
{
	if (!WorldContext) { return; }
	TickLoop(GTitleMusic, WorldContext, TEXT("S_MusicTitle"), TitleMusicLevel, MusicGain(), DeltaSeconds);
	if (GameMusicLevel > 0.f) { TickPlaylist(GPlaylist, WorldContext, GameMusicLevel, MusicGain(), DeltaSeconds); }
	else { StopGameMusic(); }
	TickLoop(GAmbient, WorldContext, TEXT("S_Ambient"), AmbientLevel * 0.55f, AmbientGain(), DeltaSeconds);   // 環境音は控えめに (初期の音量を下げた)
}
