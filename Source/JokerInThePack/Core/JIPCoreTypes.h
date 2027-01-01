// Joker in the Pack - engine independent core types.
// このフォルダ (Core/) のコードは Unreal に依存しない純C++。
// クラウド側で g++ による単体テスト (Tests/) を回せるようにしてある。
#pragma once

#include <cstdint>

namespace jip
{
	enum class ECardKind : uint8_t
	{
		Regular = 0,
		Joker = 1,
		FakeJoker = 2, // 広告カード・ルール説明カード。ペナルティなし
		BandedSet = 3, // 帯付きの52枚セット (1個 = 52枚ぶん)。Suit: 1 = 同じ裏柄 / 0 = 裏柄混在、Back: 同じ裏柄のときの裏柄、Condition: セットの中でいちばん悪い状態
		Box = 4,       // 紙箱入りの帯付きセット (帯付きセットを箱に詰めたもの。Suit / Back / Condition は同じ)
	};

	enum class ECondition : uint8_t
	{
		Damaged = 0, // 傷物 x0.1
		Normal = 1,  // 普通 x1.0
		Mint = 2,    // 美品 x1.5
	};

	// 1枚のカード。山の中では保存せず、シードから都度生成する。
	struct Card
	{
		uint8_t Kind = 0;      // ECardKind
		uint8_t Suit = 0;      // 0..3  (Spade, Heart, Diamond, Club)
		uint8_t Rank = 1;      // 1..13 (A=1, J=11, Q=12, K=13)
		uint8_t Back = 0;      // 裏柄 0..15
		uint8_t Condition = 0; // ECondition
		uint8_t JokerId = 0;   // Joker: 1..20 / FakeJoker: 1..3
		uint8_t FaceUp = 0;    // 1 = 表向き
		uint8_t HandPaid = 0;  // 役の報酬を受け取った

		bool IsRegular() const { return Kind == static_cast<uint8_t>(ECardKind::Regular); }
		bool IsJoker() const { return Kind == static_cast<uint8_t>(ECardKind::Joker); }
		bool IsFakeJoker() const { return Kind == static_cast<uint8_t>(ECardKind::FakeJoker); }
		bool IsBandedSet() const { return Kind == static_cast<uint8_t>(ECardKind::BandedSet); }
		bool IsBox() const { return Kind == static_cast<uint8_t>(ECardKind::Box); }
	};

	// ---- テクスチャアトラス上のインデックス (14列 x 10行) ----
	// 0..51  : 表 (Suit*13 + Rank-1)
	// 52..71 : ジョーカー 1..20
	// 72..74 : 偽ジョーカー 1..3
	// 80..95 : 裏柄 0..15
	constexpr int AtlasCols = 14;
	constexpr int AtlasRows = 10;
	constexpr int AtlasJokerBase = 52;
	constexpr int AtlasFakeBase = 72;
	constexpr int AtlasBackBase = 80;
	constexpr int MaxBacks = 16;

	inline int AtlasFrontIndex(const Card& C)
	{
		if (C.IsJoker())
		{
			return AtlasJokerBase + (C.JokerId - 1);
		}
		if (C.IsFakeJoker())
		{
			return AtlasFakeBase + (C.JokerId - 1);
		}
		return C.Suit * 13 + (C.Rank - 1);
	}

	inline int AtlasBackIndex(const Card& C)
	{
		return AtlasBackBase + (C.Back % MaxBacks);
	}

	inline float ConditionMultiplier(uint8_t Condition)
	{
		switch (static_cast<ECondition>(Condition))
		{
		case ECondition::Mint: return 1.5f;
		case ECondition::Normal: return 1.0f;
		default: return 0.1f;
		}
	}

	// ---- 乱数 (SplitMix64 ベース。プラットフォーム間で結果が一致する) ----
	inline uint64_t Mix64(uint64_t X)
	{
		X += 0x9E3779B97F4A7C15ull;
		X = (X ^ (X >> 30)) * 0xBF58476D1CE4E5B9ull;
		X = (X ^ (X >> 27)) * 0x94D049BB133111EBull;
		return X ^ (X >> 31);
	}

	inline uint64_t HashCombine(uint64_t A, uint64_t B)
	{
		return Mix64(A ^ (Mix64(B) + 0x632BE59BD9B4E019ull));
	}

	struct Rng
	{
		uint64_t State;
		explicit Rng(uint64_t Seed) : State(Seed) {}
		uint64_t Next() { State = Mix64(State); return State; }
		// [0,1)
		double NextDouble() { return static_cast<double>(Next() >> 11) * (1.0 / 9007199254740992.0); }
		float NextFloat() { return static_cast<float>(NextDouble()); }
		// [Lo, Hi)
		float Range(float Lo, float Hi) { return Lo + (Hi - Lo) * NextFloat(); }
		// [0, N)
		uint64_t Below(uint64_t N) { return N == 0 ? 0 : Next() % N; }
	};

	// 文字列から安定したシードを作る (FNV-1a)
	inline uint64_t SeedFromString(const char* Str)
	{
		uint64_t H = 1469598103934665603ull;
		for (const char* P = Str; *P; ++P)
		{
			H ^= static_cast<uint8_t>(*P);
			H *= 1099511628211ull;
		}
		return Mix64(H);
	}
}
