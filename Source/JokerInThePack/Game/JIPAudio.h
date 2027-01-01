#pragma once

#include "CoreMinimal.h"

// 効果音 (RawAssets/Sounds/S_*.wav を jip_setup.py が /Game/JokerInThePack/Sounds に取り込む)
enum class EJIPSound : uint8
{
	Pickup,
	Flip,
	Dig,
	Deposit,
	Chip,
	Hand1,  // ツーペア・スリーカード
	Hand2,  // ストレート・フラッシュ・フルハウス
	Hand3,  // フォーカード・ストレートフラッシュ
	Hand4,  // ロイヤルストレートフラッシュ
	Joker,
	Buy,
	UIMove,
	UIOpen,
	Error,
	Step1,  // 足音 (4種から選んで鳴らす)
	Step2,
	Step3,
	Step4,
	Throw,  // カードを投げる (ヒュッ)
	Blower, // カードブロワーの風 (短い音を重ねて鳴らす)
	Vacuum, // 業務用掃除機のモーター (短い音を重ねて鳴らす)
	Count,
};

namespace JIPAudio
{
	// 画面全体に鳴らす (一人称なので位置は付けない)。Pitch に少し揺らぎを付けると繰り返しても耳につかない
	void Play(const UObject* WorldContext, EJIPSound Sound, float Volume = 1.f, float Pitch = 1.f);
	// 画面全体に鳴らす。あとから止められるように音の部品を返す (鳴り終わると自動で消える)
	class UAudioComponent* PlayStoppable(const UObject* WorldContext, EJIPSound Sound, float Volume = 1.f, float Pitch = 1.f);
	// 場所から鳴らす (プレイヤーとの距離で小さくなり、MaxDistance 以上離れると聞こえない)
	// FullDistance: この距離までは小さくならず、そこから MaxDistance までで一気に聞こえなくなる (0 = なだらかに小さくなる)
	void PlayAt(const UObject* WorldContext, EJIPSound Sound, const FVector& Location, float Volume = 1.f, float Pitch = 1.f, float MaxDistance = 2500.f, float FullDistance = 0.f);
	// 設定の音量 (0..1)。効果音は Master x Sfx。音楽・環境音は Master x Music / Master x Ambient を MusicGain / AmbientGain で読む
	void SetVolumes(float Master, float Sfx, float Music, float Ambient);
	float MusicGain();
	float AmbientGain();
	// BGM と環境音 (ループ)。毎フレーム呼ぶ。TitleMusicLevel / GameMusicLevel / AmbientLevel = 0..1 の目標 (なめらかに近づく。設定の音量はここで掛ける)
	void TickBackground(const UObject* WorldContext, float DeltaSeconds, float TitleMusicLevel, float GameMusicLevel, float AmbientLevel);
	// ゲーム中の BGM は何曲かを順に流す (1曲終わると少し間をあけて次へ)。いまの曲の番号 (0..)。鳴らしていなければ -1
	int32 GetGameMusicTrack();
	// 自動テスト用: いまの曲を終わったことにする (間をあけて次の曲へ)
	void SkipGameMusicTrack();
	// ランを離れるときに演奏と曲順をリセットする
	void StopGameMusic();
	// 読み込めた効果音の数 (自動テストの確認用)
	int32 CountAvailable();
}
