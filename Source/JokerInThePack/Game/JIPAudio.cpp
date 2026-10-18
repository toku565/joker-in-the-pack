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
	FBgLoop GMusic, GTitleMusic, GAmbient;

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
}

void JIPAudio::TickBackground(const UObject* WorldContext, float DeltaSeconds, float TitleMusicLevel, float GameMusicLevel, float AmbientLevel)
{
	if (!WorldContext) { return; }
	TickLoop(GTitleMusic, WorldContext, TEXT("S_MusicTitle"), TitleMusicLevel, MusicGain(), DeltaSeconds);
	TickLoop(GMusic, WorldContext, TEXT("S_Music"), GameMusicLevel, MusicGain(), DeltaSeconds);
	TickLoop(GAmbient, WorldContext, TEXT("S_Ambient"), AmbientLevel * 0.55f, AmbientGain(), DeltaSeconds);   // 環境音は控えめに (初期の音量を下げた)
}
