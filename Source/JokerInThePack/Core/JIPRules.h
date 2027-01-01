// Joker in the Pack - ルール (役判定・スタック・売却・ジョーカー) (Unreal 非依存)
#pragma once

#include "JIPCoreTypes.h"
#include "JIPPileModel.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace jip
{
	// ================= ポーカー役 =================
	// ワンペアは役にしない。ファイブカードは作らずフォーカード扱い。
	enum class EHand : uint8_t
	{
		None = 0,
		TwoPair,
		ThreeOfAKind,
		Straight,
		Flush,
		FullHouse,
		FourOfAKind,
		StraightFlush,
		RoyalFlush,
	};

	struct HandResult
	{
		EHand Hand = EHand::None;
		std::vector<int> Used; // 役に使ったカードの添字 (入力配列に対する)
	};

	// Cards の中で一番強い役を返す。ジョーカー/偽ジョーカーは無視する。
	HandResult EvaluateBestHand(const std::vector<Card>& Cards);

	// 役のボーナス (セント単位。$1 = 100)
	int64_t HandBonusCents(EHand Hand);
	const char* HandName(EHand Hand);

	// ================= 右手のスタック =================
	struct StackResolve
	{
		bool Resolved = false;      // 満杯で判定が走った
		EHand Hand = EHand::None;
		int64_t BonusCents = 0;     // 倍率適用後
		std::vector<Card> ToHeld;   // 所持カードへ移ったカード
	};

	class CardStack
	{
	public:
		explicit CardStack(int InCapacity = 7) : Capacity(InCapacity) {}

		int GetCapacity() const { return Capacity; }
		void SetCapacity(int InCapacity) { Capacity = InCapacity; }
		const std::vector<Card>& Cards() const { return Items; }
		bool IsFull() const { return static_cast<int>(Items.size()) >= Capacity; }
		void Clear() { Items.clear(); }
		void SetCards(const std::vector<Card>& In) { Items = In; }   // オートセーブから戻すとき

		// 1枚追加して、満杯なら役判定する。役あり: ボーナスを払い、役に使ったカードを所持へ。
		// 満杯で役なしのときはそのまま持ち、次に足すときに一番古いカードを所持へ押し出す。
		StackResolve Push(const Card& InCard, float BonusMultiplier);
		// 一番新しいカードを取り出す (投げるとき)
		bool TakeNewest(Card& Out);

	private:
		int Capacity;
		std::vector<Card> Items; // [0] が一番古い
	};

	// ================= 売却 (ディスカードトレイ) =================
	struct SaleResult
	{
		int64_t TotalCents = 0;
		int SameBackSets = 0;
		int MixedSets = 0;
		int LooseCards = 0;
		int JunkCards = 0; // 偽ジョーカーなど値段のつかないもの
		int BandedSets = 0; // 帯付きセット
		int Boxes = 0;      // 紙箱入りセット
	};

	struct SaleModifiers
	{
		float AllIncome = 1.0f;      // すべてのチップ収入
		float SameBackSet = 1.0f;    // 同じ裏柄セット
		float SetPrice = 1.0f;       // セット売値
		float FaceCards = 1.0f;      // 絵札 (バラ)
		float PackedSet = 1.0f;      // 帯付き・紙箱入りセット (The Packer)
		bool bAutomatic = false;     // 自動納品のバラはまとめ売りしない
		float Haggler = 1.f;
		float Difficulty = 1.f;
	};

	// 所持カードをすべて売る。52枚セットを優先して作る (同じ裏柄セット -> 混在セット -> バラ)。
	SaleResult SellCards(const std::vector<Card>& Cards, int NumBacks, const SaleModifiers& Mods);

	constexpr int64_t PriceLooseCents = 100;      // $1 / 枚
	constexpr int64_t PriceMixedSetCents = 6000;  // $60
	constexpr int64_t PriceSameBackSetCents = 12000; // $120
	constexpr float BandMultiplier = 1.3f;        // 帯付きセット: セット額 x1.3
	constexpr float BoxMultiplier = 1.8f;         // 紙箱入りセット: セット額 x1.8 (帯の x1.3 に重ねない)

	// ================= ジョーカー 20種 =================
	enum class ERarity : uint8_t { Common, Uncommon, Rare, Legendary };

	enum class EBuff : uint8_t
	{
		MoveSpeed,        // The Runner
		DigSpeed,         // The Mole
		HeldCapacity,     // The Hoarder
		PickRange,        // The Magician
		AllIncome,        // The Miser
		HandBonus,        // The Gambler
		PackedSetPrice,   // The Packer
		MachineSpeed,     // The Foreman
		BatAlways,        // The Seer: コウモリのぬいぐるみを、ほかの道具を持っていても使える
		ToolBoost,        // The Dealer: 掃除機の容量 +50%、掃除機とブロアーの範囲 +20%
	};

	constexpr int NumJokerTypes = 10;   // ジョーカーは10種 (1ランに10枚、全部入っている)

	struct JokerDef
	{
		int Id;
		const char* Name;
		ERarity Rarity;
		EBuff Buff;
		float Value;          // 効果量 (0.2 = +20%, 2.0 = 2倍 など)
		const char* EffectEn; // 画面表示用 (英語UI)
		const char* EffectJa;
	};

	const std::array<JokerDef, NumJokerTypes>& JokerCatalog();
	const JokerDef* FindJoker(int Id);
	const char* RarityName(ERarity R);

	// 見つけたジョーカーから、そのランのバフを集計する
	struct BuffState
	{
		float MoveSpeed = 1.f;
		float DigSpeed = 1.f;
		float HeldCapacity = 1.f;
		float PickRange = 1.f;
		double AllIncome = 1.0;
		float HandBonus = 1.f;
		float SameBackSetPrice = 1.f;
		float FaceCardPrice = 1.f;
		float PackedSetPrice = 1.f;
		float LuckySevenChance = 0.f;
		float RestoreChance = 0.f;
		bool NightVision = false;
		bool BatAlways = false;
		float BatRange = 0.f;         // コウモリの探知範囲に足す長さ (cm)。The Seer: +1m
		float VacuumCapacity = 1.f;   // 掃除機で吸い込める枚数の上限 (所持の容量に対する倍率)
		float ToolRange = 1.f;        // 掃除機とブロアーの範囲
		// 生産ライン系 (M3 で使う)
		float ShredderSpeed = 1.f;
		float RecycleOutput = 1.f;
		float PrinterMintChance = 0.f;
		float MarketBoost = 0.f;
		float SorterSpeed = 1.f;
		float MachineSpeed = 1.f;   // 回収機・コンベア・仕分け機・帯掛け機などの速さ (The Foreman)
	};

	BuffState ComputeBuffs(const std::vector<int>& FoundJokerIds);

	// ================= ステージと難易度 =================
	enum class EStage : uint8_t { Apartment = 0, Casino = 1, Factory = 2, Kowloon = 3 };
	enum class EDifficulty : uint8_t { Easy = 0, Normal = 1, Hard = 2, Insane = 3 };

	struct StageDef
	{
		EStage Stage;
		const char* Name;
		int64_t StandardCards;
		int StandardBacks;
		float FloorSizeCm;  // 山を置く範囲の一辺 (標準枚数のとき)
	};

	struct DifficultyDef
	{
		EDifficulty Difficulty;
		const char* Name;
		float CardMultiplier;
		int BackDelta;
		int Jokers;
		float RewardMultiplier;
	};

	const StageDef& GetStage(EStage S);
	const DifficultyDef& GetDifficulty(EDifficulty D);

	struct RunSetup
	{
		EStage Stage = EStage::Casino;
		EDifficulty Difficulty = EDifficulty::Normal;
		int64_t TotalCards = 0;  // 0 = 標準
		uint64_t Seed = 0;       // 0 = ランキング用の共通シード
		bool Ranked = true;
	};

	// 標準値を埋めて PileConfig を作る。カード枚数が標準と違えばランキング対象外。
	PileConfig MakePileConfig(RunSetup& InOutSetup);

	constexpr int64_t MaxCardsSlider = 500000000; // 5億枚

	// ランキング対象の山の大きさ (ニューゲームで選べる3つ)。大きさごとに別の順位表になる
	inline bool IsRankedCardCount(int64_t Cards) { return Cards == 2000000 || Cards == 20000000 || Cards == 200000000; }
}
