#include "JIPSkills.h"

#include <algorithm>
#include <cmath>

// 日本語の文字列は UTF-8 で書く (コンパイラが UTF-8 として読んでいるか確かめる)
static_assert(sizeof("あ") == 4, "Source files must be compiled as UTF-8");

namespace jip
{
	namespace
	{
		bool GJapanese = false;

		// 日本語の名前と説明。並びは ESkill と同じ順にすること
		struct SkillTextJa { const char* Name; const char* Desc; };
		const SkillTextJa SkillsJa[NumSkills] = {
			// ---- 発掘 ----
			{ "カードブロワー", "右クリックでカードを吹き飛ばして山を掘り進む (ホットバー2)。レベルを上げるほど強く広く吹き飛ばす。最大Lv5。" },
			{ "怪力", "カードブロワーで吹き飛ばす力が1.4倍になる (ブロワーのレベルとは別にかかる倍率)。" },
			{ "業務用掃除機", "右クリックでカードをまとめて吸い込み、所持 (箱) に直接入れる (ホットバー4)。ジョーカーは吸い込み口に入らない。" },
			{ "吸引力アップ", "掃除機がカードを吸い込む速さと範囲が、レベルごとに上がる (速さ +25%、範囲 +15%)。最大Lv5。" },
			{ "コウモリのぬいぐるみ", "1m以内にジョーカーがあると目が光る (ホットバー3)。" },
			{ "コウモリ探知範囲", "ぬいぐるみが感じ取る距離がレベルごとに25cmのびる (1m → 最大2.25m)。最大Lv5。" },
			{ "コウモリの耳", "ぬいぐるみの耳が、一番近いジョーカーの方を向く。" },
			// ---- 回収 (電力・ドローンもここ) ----
			{ "発電機", "置くだけで、まわり15mの装置に電気を送る。電気が必要な装置は、発電機の近くでないと動かない。" },
			{ "回収機", "置いた場所の周りのカードを吸い込む。電気で動くので、発電機の近くでないと動かない。" },
			{ "回収機範囲", "回収機の届く範囲が広がる。回収機の半径を r として、初期は 2r、1レベルごとに +0.5r。最大Lv5。" },
			{ "回収機速度", "回収機がカードを吸い込む速さが上がる。最大Lv5。" },
			{ "回収ドローン", "電力で動く。山の上を飛んでカードを集め、自動で拠点に戻って、箱にカードを入れる。" },
			{ "ドローン回収範囲", "ドローンが飛んで集める範囲が広がり、飛ぶ速さも上がる (半径 5m → 最大 15m)。最大Lv5。" },
			{ "ドローン回収容量", "ドローンが一度に運べる枚数と、カードを吸い込む速さが上がる (60枚 → 360枚)。最大Lv5。" },
			{ "ドローン箱容量", "ドローンが戻って入れる箱に、入る枚数が増える。最大Lv5。" },
			// ---- 工場 (コンベアもここ) ----
			{ "コンベア", "回収機を開放すると、いっしょに使えるようになる。始点と終点を選んでのばし、途中で曲げられる。電力は要らない。" },
			{ "転送速度", "コンベアがカードを運ぶ速さが上がる。最大Lv5。" },
			{ "カード仕分け機", "仕分け前の箱・本体・仕分け後の箱の3つで1組。仕分け前の箱のカードを仕分けて、仕分け後の箱へ移す。ジョーカーがあると上のパトランプと音で知らせ、本体の中にたまる (手で取り出す)。掃除機やロボットの箱からはジョーカーを自動で見つけない。自動で見つけるのは手でカードを取ったときだけ。" },
			{ "仕分け速度", "カードを仕分ける速さが上がる。最大Lv10。" },
			{ "(廃止)", "" },
			{ "箱詰め仕分け機", "帯掛け仕分け機に、箱詰めが付いた仕分け機を建てられる。52枚そろった帯付きセットを、箱に詰めて払い出す (x1.8)。" },
			{ "帯掛け仕分け機", "柄や数字を問わずバラ52枚を帯付き1束にする。山の傷んだカードなら、バラ売り$5.20ぶんが$7.80になる。" },
			// ---- 商売・持ち物 ----
			{ "交渉上手", "トレイの買い取り額がレベルごとに5%上がる（最大Lv5で+25%）。" },
			{ "ポケット", "持てる枚数がレベルごとに15%増える。最大Lv5。" },
			{ "拾う速度", "長押しでカードを拾う速さがレベルごとに上がる（毎秒10枚 → 最大Lv5で毎秒15枚）。最大Lv5。" },
			{ "カードホルダー", "ポケットがLv5になると開放できる。ポケットを強化して、持てる枚数が4倍になる。" },
			{ "大型カードホルダー", "ホルダーをさらに強化して、持てる枚数が10倍になる (ホルダーの4倍と置き換え)。" },
			// ---- 本人 ----
			{ "手札4枚", "右手にカードを4枚持てる。" },
			{ "手札5枚", "右手にカードを5枚持てる。ストレートとフラッシュが出せるようになる。" },
			{ "手札6枚", "右手にカードを6枚持てる。" },
			{ "手札7枚", "テキサスホールデムのように、右手にカードを7枚持てる。" },
			{ "体力アップ", "走れる時間がレベルごとに30%のびる。最大Lv3。" },
			{ "体力回復速度", "走ったあとの体力の回復がレベルごとに40%速くなる。最大Lv3。" },
			{ "移動速度UP", "歩く・走る速さがレベルごとに8%上がる。最大Lv3。" },
			{ "ジャンプ力", "ジャンプがレベルごとに12%高くなる。最大Lv3。" },
			// ---- 工場 (あとから足した) ----
			{ "部屋拡張", "部屋が四方にレベルごとに6mずつ広がる。壁ぎわのスロットマシンも奥の壁へ動く。納品ボックスは動かない。最大Lv3。" },
		};

		constexpr ESkill NoReq = ESkill::None;

		// 並びは ESkill と同じ順にすること
		const SkillDef Skills[NumSkills] = {
			// ---- 発掘 ----
			{ ESkill::LeafBlower, EBranch::Dig, 1, 0, "Card Blower", "Right-click to blow cards away and dig into the pile (hotbar 2). Stronger and wider each level. Max Lv 5.", 2500, NoReq, 5, 5.0f },
			{ ESkill::StrongArms, EBranch::Dig, 2, 0, "Strong Arms", "The Card Blower blows 1.4x harder (on top of its level).", 100000, ESkill::LeafBlower, 1, 1.0f },
			{ ESkill::Vacuum, EBranch::Dig, 1, 1, "Industrial Vacuum", "Right-click to suck up cards in bulk, straight into your box (hotbar 4). Jokers won't fit through the nozzle.", 5000, NoReq, 1, 1.0f },
			{ ESkill::VacuumPower, EBranch::Dig, 2, 1, "Suction Power", "The vacuum pulls cards in faster and from a wider area each level (+25% speed, +15% range). Max Lv 5.", 25000, ESkill::Vacuum, 5, 1.8f },
			{ ESkill::BatPlush, EBranch::Dig, 1, 2, "Bat Plush", "Its eyes glow when a Joker is within 1 m (hotbar 3).", 10000, NoReq, 1, 1.0f },
			{ ESkill::BatRange, EBranch::Dig, 2, 2, "Bat Range", "The plush senses Jokers 25 cm farther per level (1 m up to 2.25 m). Max Lv 5.", 100000, ESkill::BatPlush, 5, 1.8f },
			{ ESkill::BatEars, EBranch::Dig, 3, 2, "Bat Ears", "The plush's ears point toward the nearest Joker.", 1000000, ESkill::BatRange, 1, 1.0f },
			// ---- 回収 (電力・ドローンもここ) ----
			{ ESkill::Generator, EBranch::Collect, 1, 0, "Generator", "Just place it: it powers machines within 15 m. Powered machines only run near a generator.", 2500, NoReq, 1, 1.0f },
			{ ESkill::Collector, EBranch::Collect, 1, 2, "Collector", "Sucks up cards around where you place it. Needs power: it only runs near a generator.", 5000, NoReq, 1, 1.0f },
			{ ESkill::CollectorRange, EBranch::Collect, 2, 1, "Collector Range", "The collector reaches farther. With the collector radius r: 2r at first, +0.5r per level. Max Lv 5.", 5000, ESkill::Collector, 5, 1.8f },
			{ ESkill::CollectorSpeed, EBranch::Collect, 2, 2, "Collector Speed", "The collector sucks cards faster. Max Lv 5.", 5000, ESkill::Collector, 5, 1.8f },
			{ ESkill::Drone, EBranch::Collect, 2, 0, "Collector Drone", "Needs power. Flies over the pile gathering cards, then returns home by itself and drops them in the box.", 25000, ESkill::Generator, 1, 1.0f },
			{ ESkill::DroneRange, EBranch::Collect, 3, 0, "Drone Range", "The drone flies farther and faster (5 m up to 15 m radius). Max Lv 5.", 50000, ESkill::Drone, 5, 1.6f },
			{ ESkill::DroneCap, EBranch::Collect, 4, 0, "Drone Load", "The drone carries more cards per trip and sucks them in faster (60 up to 360). Max Lv 5.", 55000, ESkill::DroneRange, 5, 1.6f },
			{ ESkill::DroneBox, EBranch::Collect, 5, 0, "Drone Box", "The box the drone returns to holds more cards. Max Lv 5.", 62500, ESkill::DroneCap, 5, 1.6f },
			// ---- 工場 (コンベアもここ) ----
			{ ESkill::Conveyor, EBranch::Factory, 1, 0, "Conveyor", "Comes free with the Collector. Pick a start and an end to lay it, and bend it on the way. No power needed.", 2500, ESkill::Collector, 1, 1.0f },
			{ ESkill::ConveyorSpeed, EBranch::Factory, 2, 0, "Conveyor Speed", "Cards ride the conveyor faster. Max Lv 5.", 10000, ESkill::Conveyor, 5, 1.8f },
			{ ESkill::Sorter, EBranch::Factory, 1, 2, "Card Sorter", "A set of three: input box, the machine, output box. Sorts cards from the input box into the output box. If a Joker turns up, a beacon light and a sound warn you and the Joker stays stuck inside the machine until you take it out by hand. Boxes from vacuums and robots never auto-detect Jokers; only cards you pick up by hand do.", 2500, NoReq, 1, 1.0f },
			{ ESkill::SorterSpeed, EBranch::Factory, 2, 2, "Sorting Speed", "The sorter works faster. Max Lv 10.", 10000, ESkill::Sorter, 10, 1.6f },
			{ ESkill::Bander, EBranch::Factory, 0, 0, "(retired)", "", 0, NoReq, 1, 1.0f },   // 廃止 (Tier 0 = 木に出さない・買えない。セーブの並びを保つため枠だけ残す)
			{ ESkill::BoxPacker, EBranch::Factory, 3, 1, "Boxing Sorter", "Build a sorter that also packs each banded set into a box and pays it out (x1.8).", 2500000, ESkill::SortBander, 1, 1.0f },
			{ ESkill::SortBander, EBranch::Factory, 2, 1, "Banding Sorter", "Bands any 52 loose cards into one set. The worn cards from the pile sell for $7.80 banded instead of $5.20 loose.", 250000, ESkill::Sorter, 1, 1.0f },
			// ---- 商売・持ち物 ----
			{ ESkill::Haggler, EBranch::Trade, 1, 0, "Haggler", "The Discard Tray pays 5% more per level. Max Lv 5.", 4000, NoReq, 5, 1.8f },
			{ ESkill::Pocket, EBranch::Trade, 1, 1, "Pockets", "Carry 15% more cards per level. Max Lv 5.", 5000, NoReq, 5, 2.2f },
			{ ESkill::PickSpeed, EBranch::Trade, 1, 2, "Pick Speed", "Holding the pick-up button grabs cards faster: 10 per second, +1 per level (15 at Lv 5). Max Lv 5.", 2500, NoReq, 5, 2.0f },
			{ ESkill::CardHolder, EBranch::Trade, 2, 1, "Card Holder", "Needs Pockets at Lv 5. Upgrades your pockets: carry 4x as many cards.", 250000, ESkill::Pocket, 1, 1.0f, 5 },
			{ ESkill::CardShooter, EBranch::Trade, 3, 1, "Large Card Holder", "Upgrades the holder: carry 10x as many cards (replaces the holder's x4).", 2500000, ESkill::CardHolder, 1, 1.0f },
			// ---- 本人 ----
			{ ESkill::Stack4, EBranch::Self, 1, 0, "Hand of 4", "Hold 4 cards in your right hand.", 1000, NoReq, 1, 1.0f },
			{ ESkill::Stack5, EBranch::Self, 2, 0, "Hand of 5", "Hold 5 cards. Straights and flushes become possible.", 6000, ESkill::Stack4, 1, 1.0f },
			{ ESkill::Stack6, EBranch::Self, 3, 0, "Hand of 6", "Hold 6 cards in your right hand.", 20000, ESkill::Stack5, 1, 1.0f },
			{ ESkill::Stack7, EBranch::Self, 4, 0, "Hand of 7", "Hold 7 cards, like Texas hold'em.", 30000, ESkill::Stack6, 1, 1.0f },
			{ ESkill::Stamina, EBranch::Self, 1, 1, "Stamina Up", "Sprint 30% longer per level. Max Lv 3.", 3000, NoReq, 3, 3.0f },
			{ ESkill::Regen, EBranch::Self, 2, 1, "Stamina Recovery", "Stamina refills 40% faster per level. Max Lv 3.", 7500, ESkill::Stamina, 3, 3.0f },
			{ ESkill::MoveSpeed, EBranch::Self, 1, 2, "Move Speed", "Walk and run 8% faster per level. Max Lv 3.", 10000, NoReq, 3, 3.0f },
			{ ESkill::Jump, EBranch::Self, 2, 2, "Jump Power", "Jump 12% harder per level. Max Lv 3.", 30000, ESkill::MoveSpeed, 3, 3.0f },
			// ---- 工場 (あとから足した) ----
			{ ESkill::RoomExpand, EBranch::Factory, 3, 0, "Room Expansion", "The room grows 6 m on every side per level. The cabinets along the wall move to the new far wall; the Discard Tray stays put. Max Lv 3.", 500000, ESkill::ConveyorSpeed, 3, 5.0f },
		};
	}

	const SkillDef& GetSkill(ESkill Id)
	{
		static const SkillDef Invalid{ ESkill::None, EBranch::Count, 0, 0, "", "", 0, ESkill::None, 0, 1.f };
		return Id < ESkill::Count ? Skills[static_cast<int>(Id)] : Invalid;
	}

	void SetJapanese(bool bJapanese) { GJapanese = bJapanese; }
	bool IsJapanese() { return GJapanese; }

	const char* SkillName(ESkill Id)
	{
		return GJapanese && Id < ESkill::Count ? SkillsJa[static_cast<int>(Id)].Name : GetSkill(Id).Name;
	}

	const char* SkillDesc(ESkill Id)
	{
		return GJapanese && Id < ESkill::Count ? SkillsJa[static_cast<int>(Id)].Desc : GetSkill(Id).Desc;
	}

	const char* BranchName(EBranch B)
	{
		if (GJapanese)
		{
			switch (B)
			{
			case EBranch::Dig: return "発掘";
			case EBranch::Collect: return "回収";
			case EBranch::Factory: return "工場";
			case EBranch::Trade: return "商売";
				case EBranch::Self: return "本人";
			default: return "";
			}
		}
		switch (B)
		{
		case EBranch::Dig: return "DIG";
		case EBranch::Collect: return "COLLECT";
		case EBranch::Factory: return "FACTORY";
		case EBranch::Trade: return "TRADE";
			case EBranch::Self: return "YOU";
		default: return "";
		}
	}

	const char* BuyCheckText(EBuyCheck C)
	{
		if (GJapanese)
		{
			switch (C)
			{
			case EBuyCheck::Ok: return "クリックか [Space] で開放";
			case EBuyCheck::Owned: return "開放済み";
			case EBuyCheck::MaxLevel: return "最大レベル";
			case EBuyCheck::NeedRequirement: return "先に別のスキルが必要です";
			case EBuyCheck::NotEnoughChips: return "チップが足りません";
			default: return "";
			}
		}
		switch (C)
		{
		case EBuyCheck::Ok: return "Click or [Space] to unlock";
		case EBuyCheck::Owned: return "Unlocked";
		case EBuyCheck::MaxLevel: return "Maxed out";
		case EBuyCheck::NeedRequirement: return "Needs another skill first";
		case EBuyCheck::NotEnoughChips: return "Not enough chips";
		default: return "";
		}
	}

	void SkillTree::SetLevel(int Index, int Lv)
	{
		if (Index >= 0 && Index < NumSkills) { Levels[Index] = std::clamp(Lv, 0, Skills[Index].MaxLevel); }
	}

	int64_t SkillTree::NextPrice(ESkill Id) const
	{
		const SkillDef& D = GetSkill(Id);
		if (D.Tier < 1) { return 0; }
		// 列が進むほど高くする (本人の手札・体力などは、そのまま)
		static const double TierMul[NumTiers] = { 1.0, 2.0, 5.0, 15.0, 40.0 };
		const double Mul = D.Branch == EBranch::Self ? 1.0 : TierMul[D.Tier - 1];
		const double P = static_cast<double>(D.PriceCents) * Mul * std::pow(static_cast<double>(D.PriceGrowth), Level(Id));
		// 切りのいい額にする ($1 単位)
		return static_cast<int64_t>(std::llround(P / 100.0)) * 100;
	}

	EBuyCheck SkillTree::Check(ESkill Id, int64_t ChipsCents) const
	{
		const SkillDef& D = GetSkill(Id);
		if (D.Tier < 1) { return EBuyCheck::NeedRequirement; }   // 廃止したスキル
		if (Level(Id) >= D.MaxLevel) { return D.MaxLevel > 1 ? EBuyCheck::MaxLevel : EBuyCheck::Owned; }
		if (D.Requires != ESkill::None && Level(D.Requires) < D.RequiresLevel) { return EBuyCheck::NeedRequirement; }
		if (ChipsCents < NextPrice(Id)) { return EBuyCheck::NotEnoughChips; }
		return EBuyCheck::Ok;
	}

	int64_t SkillTree::Buy(ESkill Id, int64_t ChipsCents)
	{
		if (Check(Id, ChipsCents) != EBuyCheck::Ok) { return -1; }
		const int64_t Price = NextPrice(Id);
		++Levels[static_cast<int>(Id)];
		return Price;
	}

	void SkillTree::UnlockAll()
	{
		for (int I = 0; I < NumSkills; ++I)
		{
			if (Levels[I] == 0 && Skills[I].Tier >= 1) { Levels[I] = 1; }
		}
	}

	int SkillTree::StackSize() const
	{
		int N = 3;
		if (Has(ESkill::Stack4)) { N = 4; }
		if (Has(ESkill::Stack5)) { N = 5; }
		if (Has(ESkill::Stack6)) { N = 6; }
		if (Has(ESkill::Stack7)) { N = 7; }
		return N;
	}

	float SkillTree::CarryMultiplier() const
	{
		float M = 1.f + 0.15f * static_cast<float>(Level(ESkill::Pocket));
		if (Has(ESkill::CardShooter)) { M *= 10.f; }
		else if (Has(ESkill::CardHolder)) { M *= 4.f; }
		return M;
	}

	int SkillTree::BlowerLevel() const { return Level(ESkill::LeafBlower); }

	float SkillTree::BlowerPower() const
	{
		// Lv2 が以前の「素手で掘る」速さ (200枚/秒) くらい
		static const float Power[6] = { 0.f, 0.6f, 1.f, 1.6f, 2.5f, 4.f };
		return Power[std::clamp(BlowerLevel(), 0, 5)];
	}

	float SkillTree::BlowerRadius() const
	{
		static const float Radius[6] = { 0.f, 22.f, 28.f, 35.f, 44.f, 56.f };
		return Radius[std::clamp(BlowerLevel(), 0, 5)];
	}
	float SkillTree::PickRate() const { return 10.f + static_cast<float>(Level(ESkill::PickSpeed)); }
	float SkillTree::DigSpeedPassive() const { return Has(ESkill::StrongArms) ? 1.4f : 1.f; }
	float SkillTree::StaminaDrain() const { return 1.f / (1.f + 0.3f * static_cast<float>(Level(ESkill::Stamina))); }
	float SkillTree::StaminaRegen() const { return 1.f + 0.4f * static_cast<float>(Level(ESkill::Regen)); }
	float SkillTree::MoveSpeed() const { return 1.f + 0.08f * static_cast<float>(Level(ESkill::MoveSpeed)); }
	float SkillTree::JumpPower() const { return 1.f + 0.12f * static_cast<float>(Level(ESkill::Jump)); }
	float SkillTree::BatRange() const { return 100.f + 25.f * static_cast<float>(Level(ESkill::BatRange)); }
	double SkillTree::SellPrice() const { return (100 + 5 * Level(ESkill::Haggler)) * 0.01; }
}
