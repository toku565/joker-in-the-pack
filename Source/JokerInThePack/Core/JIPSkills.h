// Joker in the Pack - スキルツリー (Unreal 非依存)
//
// 6系統 (発掘・電力・回収・工場・商売・本人) x 5段。ランごとにリセットし、そのランで稼いだチップで左の段から順に買う。
// 段 N のスキルは、同じ系統の段 N-1 を1つ以上買っていると買える。段の目安価格は10倍ずつ上がる (実際の価格はスキルごと)。
// 「Lv1-5」のようなスキルは 1つのノードを MaxLevel まで買い重ねる。価格は買うたびに PriceGrowth 倍になる。
// 装置を開放するスキルのうち、発電機・回収機・仕分け機 (と仕分け速度) は建設できる。残りは「近日」で買えない。
#pragma once

#include <array>
#include <cstdint>

namespace jip
{
	enum class EBranch : uint8_t { Dig = 0, Collect, Factory, Trade, Self, Count };

	enum class ESkill : uint8_t
	{
		// 発掘
		LeafBlower, StrongArms, Vacuum, VacuumPower, BatPlush, BatRange, BatEars,
		// 回収 (電力・ドローンもここ)
		Generator, Collector, CollectorRange, CollectorSpeed, Drone, DroneRange, DroneCap, DroneBox,
		// 工場 (コンベアもここ)
		Conveyor, ConveyorSpeed, Sorter, SorterSpeed, Bander, BoxPacker, SortBander,
		// 商売・持ち物
		Haggler, Pocket, PickSpeed, CardHolder, CardShooter,
		// 本人
		Stack4, Stack5, Stack6, Stack7, Stamina, Regen, MoveSpeed, Jump,
		// 工場 (あとから足したので、並びは最後)
		RoomExpand,
		Count,
		None = 255,
	};

	constexpr int NumSkills = static_cast<int>(ESkill::Count);
	constexpr int NumBranches = static_cast<int>(EBranch::Count);
	constexpr int NumTiers = 5;    // 列の数 (左から右へ開放が進む)
	constexpr int NumSlots = 3;    // 1つの列に縦に並べられる数

	struct SkillDef
	{
		ESkill Id;
		EBranch Branch;
		int Tier;              // 木の列 1..5 (左から右へ。前提のスキルより右に置く)
		int Slot;              // 列の中の縦の位置 0..2
		const char* Name;
		const char* Desc;
		int64_t PriceCents;    // 1回目の価格
		ESkill Requires;       // これを買ってあると開放できる (None = 最初から買える)
		int MaxLevel;          // 何回買えるか (1 = 1回だけ)
		float PriceGrowth;     // 2回目以降の価格の倍率
		int RequiresLevel = 1; // 前提のスキルが、このレベル以上であること
	};

	const SkillDef& GetSkill(ESkill Id);

	// ---- 表示言語 (システムの言語が日本語なら日本語。それ以外は英語) ----
	void SetJapanese(bool bJapanese);
	bool IsJapanese();
	// 表示用の名前・説明 (UTF-8)。SkillDef::Name / Desc は英語のまま (ログ・内部用)
	const char* SkillName(ESkill Id);
	const char* SkillDesc(ESkill Id);
	const char* BranchName(EBranch B);

	enum class EBuyCheck : uint8_t { Ok, Owned, MaxLevel, NeedRequirement, NotEnoughChips };
	const char* BuyCheckText(EBuyCheck C);

	class SkillTree
	{
	public:
		void Reset() { Levels.fill(0); }
		void SetLevel(int Index, int Lv) { if (Index >= 0 && Index < NumSkills) { Levels[Index] = Lv; } }   // オートセーブから戻すとき
		int Level(ESkill Id) const { return Levels[static_cast<int>(Id)]; }
		bool Has(ESkill Id) const { return Level(Id) > 0; }
		int64_t NextPrice(ESkill Id) const;
		EBuyCheck Check(ESkill Id, int64_t ChipsCents) const;
		// 買えたら価格を返す (買えなければ -1)
		int64_t Buy(ESkill Id, int64_t ChipsCents);
		// テスト・自動テスト用: 全部開放
		void UnlockAll();

		// ---- 効果 ----
		int StackSize() const;             // 右手のスタック 3..7
		float CarryMultiplier() const;     // 所持上限の倍率
		int BlowerLevel() const;           // カードブロワーのレベル 0 (未購入) .. 5
		float BlowerPower() const;         // 吹き飛ばす速さの倍率 (Lv2 = 1.0 = 以前の素手で掘る速さ)
		float BlowerRadius() const;        // 吹き飛ばす範囲の半径 (cm)
		float PickRate() const;            // 長押しで1秒に拾える枚数 (10 + 1/Lv)
		float DigSpeedPassive() const;
		float VacuumRateMul() const { return 1.f + 0.25f * static_cast<float>(Level(ESkill::VacuumPower)); }
		float VacuumRadiusMul() const { return 1.f + 0.15f * static_cast<float>(Level(ESkill::VacuumPower)); }     // 常に効く吹き飛ばす速さの倍率 (怪力)
		float StaminaDrain() const;        // スタミナの減り方の倍率 (体力アップ)
		float StaminaRegen() const;        // スタミナの回復する速さの倍率 (体力回復速度)
		float MoveSpeed() const;           // 歩く・走る速さの倍率
		float JumpPower() const;           // ジャンプの初速の倍率
		float BatRange() const;            // コウモリの探知半径 (cm)
		float SellPrice() const;           // 売値の倍率
		float RoomExpandCm() const { return 600.f * static_cast<float>(Level(ESkill::RoomExpand)); }   // 部屋が四方に広がる距離 (cm)

	private:
		std::array<int, NumSkills> Levels{};
	};
}
