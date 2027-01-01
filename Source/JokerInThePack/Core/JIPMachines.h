// Joker in the Pack - 装置の中身 (Unreal 非依存)
//
// 発電機・据え置き回収機・カード仕分け機の「数字」と「しくみ」だけをここに置く。
// 見た目・設置・操作は Game/JIPMachine.* (アクター) が受け持つ。
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "JIPCoreTypes.h"

namespace jip
{
	class PileModel;

	enum class EMachine : uint8_t { Generator = 0, Collector, Sorter, Conveyor, DroneBase, Bander, Packer, SortBander, Count };
	constexpr int NumMachines = static_cast<int>(EMachine::Count);
	// 建設メニューの並び順 (列挙の値はセーブに入っているので変えず、表示順だけ変える。発電機 > コンベア > 回収機 > ドローン基地 > 仕分け機 > 帯掛け仕分け機 > 箱詰め仕分け機)
	constexpr int NumBuildable = 7;   // 廃止した帯掛け機 (Bander) は含めない
	constexpr EMachine BuildOrder[NumBuildable] = { EMachine::Generator, EMachine::Conveyor, EMachine::Collector, EMachine::DroneBase, EMachine::Sorter, EMachine::SortBander, EMachine::Packer };

	struct MachineDef
	{
		EMachine Id;
		const char* NameEn;
		const char* NameJa;
		int64_t CostCents;     // 建設費
		float LoadKw;          // 動いているときの消費電力 (発電機は 0)
		float FootprintCm;     // 置くのに要る半径 (cm)。仕分け機は一列の半分の長さ
	};

	const MachineDef& GetMachineDef(EMachine Id);

	// 同じ種類の機械を n 台持っているとき、次の1台の建設費の倍率 (台数が増えるほど高くなる。コンベアは長さで払うので、上がらない)
	inline double MachineCostGrowth(EMachine Id) { return Id == EMachine::Conveyor ? 1.0 : 1.15; }
	int64_t MachineCostCents(EMachine Id, int Owned, float ConveyorLengthCmArg);

	// ---- 電力 ----
	constexpr float PowerRadiusCm = 1500.f;      // 発電機から電力が届く範囲 (電柱ができるまでの仮の送電)
	constexpr float GeneratorOutputKw = 10.f;    // 発電機 (小) の出力
	constexpr float CardEnergyKws = 30.f;        // 傷んだカード1枚を燃やして得られる電力量 (kW・秒)
	constexpr int GeneratorHopperCards = 120;    // 発電機に入れておける枚数

	// 燃料タンク: 燃やしたカードを電力量にためておき、発電した分だけ減らす
	class FuelTank
	{
	public:
		explicit FuelTank(int CapacityCards = GeneratorHopperCards) : Capacity(CapacityCards) {}
		// 入れたい枚数のうち、入った枚数を返す
		int Burn(int NumCards);
		// 要求された電力量 (kW・秒) のうち、出せた分を返す
		float Draw(float Kws);
		float Energy() const { return EnergyKws; }
		float Fraction() const { return Capacity > 0 ? EnergyKws / (static_cast<float>(Capacity) * CardEnergyKws) : 0.f; }
		bool Empty() const { return EnergyKws <= 1e-4f; }
		int RoomCards() const;
		int CapacityCards() const { return Capacity; }
		void Clear() { EnergyKws = 0.f; }

	private:
		int Capacity;
		float EnergyKws = 0.f;
	};

	// 送電の計算に渡す1台分
	struct PowerNode
	{
		float X = 0.f, Y = 0.f;
		bool bGenerator = false;
		float CapKw = 0.f;    // 発電機: 出力
		float LoadKw = 0.f;   // 装置: いま使いたい電力
		bool bHasFuel = false;
		bool bConveyor = false;
		bool bEnabled = true;   // OFF でも範囲内かは調べる
	};

	struct PowerResult
	{
		std::vector<uint8_t> Connected;  // 装置: 燃料のある発電機の範囲内か
		std::vector<float> Factor;       // 装置: 足りている割合 (1 = 十分)
		std::vector<float> DrawKw;       // 発電機: いま出している電力
	};

	// 発電機と、その範囲に入る装置を結び、つながったグループごとに出力を分ける
	PowerResult SolvePower(const std::vector<PowerNode>& Nodes, float RadiusCm = PowerRadiusCm);

	// ---- コンベア (電力は要らない) ----
	constexpr float ConveyorLengthCm = 300.f;      // 1本の最大の長さ。置くときは始点と終点を選び、長い区間は 300cm 以下の本数に分けて置く
	constexpr float ConveyorMinLengthCm = 60.f;    // 1本の最小の長さ
	// 長さ (1〜3 = 1/3〜3/3) を cm に。範囲外は丸める
	inline float ConveyorLengthForThirds(int Thirds)
	{
		const int T = Thirds < 1 ? 1 : (Thirds > 3 ? 3 : Thirds);
		return ConveyorLengthCm * static_cast<float>(T) / 3.f;
	}
	// カードが運ばれる距離 (両端の接続部のぶんを引く)
	inline float ConveyorTravelCm(float LengthCm) { return LengthCm - 20.f; }
	// 建設費: 長さ 1m あたり $10 (300cm で $30)
	inline int64_t ConveyorCostCents(float LengthCm)
	{
		const double Price = 3000.0 * static_cast<double>(LengthCm) / static_cast<double>(ConveyorLengthCm);
		if (!(Price > 0.0)) { return 0; }
		return Price >= static_cast<double>(INT64_MAX) ? INT64_MAX : static_cast<int64_t>(Price + 0.5);
	}
	constexpr float ConnectorLinkCm = 45.f;        // 接続部の中心どうしがこの距離以内 (= 接続部が重なっている) ならつながる
	constexpr float ConveyorSpacingCm = 9.f;        // 通常札の長さ (搬出周期は BeltFeed)
	constexpr int ConveyorQueueCards = 34;          // ベルト1本に載るカード (300 / 9 + 1)
	constexpr float DeliveryRadiusCm = 100.f;       // 納品ボックスにこの距離 (水平) まで近づいたカードは納品される

	constexpr int MachineStepsPerSecond = 60;
	constexpr float MachineStepSeconds = 1.f / MachineStepsPerSecond;
	constexpr int MaxMachineSteps = 12;
	class MachineClock
	{
	public:
		int Advance(float Seconds);
	private:
		double Steps = 0.0;
	};

	// 搬送中と機械の精算待ちだけ、売れる品の未使用欄に回収機の印を残す。
	constexpr uint8_t CollectorMark = 0xff;
	inline bool FromCollector(const Card& C) { return C.JokerId == CollectorMark && (C.IsRegular() || C.IsBandedSet() || C.IsBox()); }
	inline void MarkCollectorOutput(Card& C)
	{
		if (C.IsRegular() || C.IsBandedSet() || C.IsBox()) { C.JokerId = CollectorMark; }
	}
	inline void ClearCollectorMark(Card& C) { if (FromCollector(C)) { C.JokerId = 0; } }

	struct BeltItem
	{
		jip::Card Card;
		float S = 0.f;   // 手前からの距離 (cm)。配列の先頭が一番奥
	};

	// 全ベルトを進めてから、継ぎ目の受け渡し、最後に装置からの搬出を行う
	bool AdvanceBelt(std::span<BeltItem> Items, float Travel, float Speed);
	bool CanEnterBelt(std::span<const BeltItem> Items, float Travel, const Card& Next);
	inline bool AtBeltEnd(const BeltItem& First, float Travel) { return First.S >= Travel - 0.01f; }

	class BeltFeed
	{
	public:
		bool Step() { Remaining = Remaining > 0 ? Remaining - 100 : 0; return Remaining <= 0; }
		void Loaded(float Speed, int Level);
		// 通常札を切れ目なく搬出したときの毎秒枚数
		static float CardsPerSecond(int Level, float SpeedMultiplier);
	private:
		int Remaining = 0;   // 1刻み = 100。空転中の貯め込みはしない
	};

	// 発電機の中心を原点にしたベルトの中点と向き
	bool BeltHitsGenerator(double X, double Y, double DirX, double DirY, double Length);
	bool BeltHitsPile(const PileModel& Pile, double X, double Y, double DirX, double DirY, double Length);
	bool ReburyRemaining(PileModel& Pile, int JokerId, uint64_t Seed);

	// ---- ドローン基地 (拠点) ----
	// 基地から飛び立ったドローンが、持てるだけ (または範囲内のカードが無くなるまで) 集めて基地へ戻り、基地の箱に入れる。箱が満タンなら飛び立たない
	constexpr float DroneBaseRadiusCm = 60.f;        // 基地の半径 (離着陸台)
	constexpr float DroneSpeedBaseCm = 520.f;        // 飛ぶ速さ (cm/秒)。ドローン回収範囲のレベルごとに +80
	inline float DroneSpeedCm(int RangeLevel) { return DroneSpeedBaseCm + 80.f * static_cast<float>(RangeLevel < 0 ? 0 : (RangeLevel > 5 ? 5 : RangeLevel)); }
	constexpr float DroneCruiseCm = 230.f;           // 飛ぶ高さ (床から)
	constexpr float DroneHoverCm = 100.f;            // カードを吸うときにカードの上で止まる高さ
	// 吸い込む速さ (枚/秒): 60 から、ドローン回収容量のレベルごとに +35 (Lv5 で 235)
	inline float DroneCardsPerSec(int CapLevel) { return 60.f + 35.f * static_cast<float>(CapLevel < 0 ? 0 : (CapLevel > 5 ? 5 : CapLevel)); }
	constexpr int MaxDroneSkillLevel = 5;
	// 行動範囲 (基地から)。500cm から、1レベルごとに +200cm (Lv5 で 1500cm)
	inline float DroneRangeCm(int Level)
	{
		const int L = Level < 0 ? 0 : (Level > MaxDroneSkillLevel ? MaxDroneSkillLevel : Level);
		return 500.f + 200.f * static_cast<float>(L);
	}
	// 一度に持てる枚数。60 から、1レベルごとに +60 (Lv5 で 360)
	inline int DroneCapacity(int Level)
	{
		const int L = Level < 0 ? 0 : (Level > MaxDroneSkillLevel ? MaxDroneSkillLevel : Level);
		return 60 + 60 * L;
	}
	// 基地の箱の容量。300 から、1レベルごとに +200
	inline int DroneBoxCapacity(int Level)
	{
		const int L = Level < 0 ? 0 : (Level > MaxDroneSkillLevel ? MaxDroneSkillLevel : Level);
		return 300 + 200 * L;
	}

	// ---- 回収機 ----
	constexpr float CollectorBodyRadiusCm = 60.f;    // 回収機の半径 r。吸い込む範囲はこれが基準
	constexpr int MaxMachineSkillLevel = 5;          // 回収範囲・回収速度・転送速度のレベルの上限
	// 吸い込む範囲の半径 (cm): 初期 2r、1レベルごとに +0.5r (最大 4.5r)
	inline float CollectorRadiusCm(int Level)
	{
		const int L = Level < 0 ? 0 : (Level > MaxMachineSkillLevel ? MaxMachineSkillLevel : Level);
		return CollectorBodyRadiusCm * (2.f + 0.5f * static_cast<float>(L));
	}
	// 1秒に吸い込む枚数: 25 → 1レベルごとに +60% (Lv5 で 100)
	inline float CollectorCardsPerSec(int Level)
	{
		const int L = Level < 0 ? 0 : (Level > MaxMachineSkillLevel ? MaxMachineSkillLevel : Level);
		return 25.f * (1.f + 0.6f * static_cast<float>(L));
	}
	// コンベアのベルトの速さ (cm/秒): 100 → 1レベルごとに +40 (Lv5 で 300)
	inline float ConveyorSpeedCm(int Level)
	{
		const int L = Level < 0 ? 0 : (Level > MaxMachineSkillLevel ? MaxMachineSkillLevel : Level);
		return 100.f + 40.f * static_cast<float>(L);
	}
	constexpr int CollectorBinCapacity = 600;

	// カードを入れておく箱。ジョーカーは自動では見つからない (手で取り出すか、仕分け機が見つける)
	class CardBin
	{
	public:
		explicit CardBin(int CapacityCards = CollectorBinCapacity) : Capacity(CapacityCards) {}
		int Room() const { return Capacity > Count() ? Capacity - Count() : 0; }
		// 容量を変える (スキルのレベルで変わる箱に使う)。中身が多くても捨てない
		void SetCapacity(int CapacityCards) { Capacity = CapacityCards; }
		int Count() const { return static_cast<int>(Cards.size()); }
		int CapacityCards() const { return Capacity; }
		int JokerCount() const;
		// 入った枚数を返す (箱が満杯ならそれ以上は入らない)
		int Add(const Card& C);
		// ジョーカー以外を Dst に移す。ジョーカーは箱に残る
		int TakeNonJokers(std::vector<Card>& Dst, int MaxCount);
		bool TakeOldest(Card& Result);
		std::vector<Card> Cards;

	private:
		int Capacity;
	};

	constexpr int SetCards = 52;
	// 通常札だけを2バイトずつ保存。完成品のある位置だけ中身を持つ
	using Pack = std::vector<uint16_t>;
	class Packages
	{
	public:
		void Insert(int Index, const Pack& Cards);
		Pack RemoveFront(int Count = 1);
		const Pack& Front() const;
		const Pack& At(int Index) const;
		bool IsEmpty() const { return Entries.empty(); }
		void RemoveSwap(int Index, int Last);
		int TakeNonJokers(CardBin& Bin, std::vector<Card>& Held, Packages& Carried, int Room);
		void Append(const Packages& Other, int Offset, int Limit = INT32_MAX);
		void Trim(std::size_t Count);
		void ReplaceTail(std::vector<Card>& Items, std::size_t Keep, std::span<const Card> Added = {}, const Packages* Contents = nullptr);
		const Pack& AtBack(const std::vector<Card>& Items);
		void Expand(std::span<const Card> Items, std::vector<Card>& Result) const;
		std::vector<uint8_t> Save() const;
		bool Load(std::span<const uint8_t> Bytes);
		bool LoadHeld(std::span<const uint8_t> Bytes, std::span<const Card> Items);
	private:
		bool Decode(std::span<const uint8_t> Bytes, std::size_t MaxItems);
		struct Entry { int Index; Pack Cards; };
		std::vector<Entry> Entries;
	};

	// ---- カード仕分け機 ----
	constexpr int SorterBoxCapacity = 1000;
	constexpr float SorterBaseCardsPerSec = 4.f;
	constexpr int SorterMaxSpeedLevel = 10;
	// 仕分け速度スキルのレベルから、1秒に仕分ける枚数
	float SorterCardsPerSec(int SpeedLevel);
	// 並び: 裏柄 → マーク → 数字 → 状態 (傷んだ順)
	bool SortedBefore(const Card& A, const Card& B);

	// 仕分け前の箱・本体・仕分け後の箱。本物のジョーカーは本体の中にたまる
	class SorterModel
	{
	public:
		// Src の後ろ (一番新しいもの) から、入るだけ移す。移した枚数を返す
		int DepositFrom(std::vector<Card>& Src, Packages* Carried = nullptr);
		// 仕分け後の箱から Dst へ、先頭 (並びの小さい順) から MaxCount 枚まで移す
		int TakeTo(std::vector<Card>& Dst, int MaxCount, Packages* Carried = nullptr);
		// 本体にたまったジョーカーを1枚取り出す。無ければ false
		bool TakeJoker(Card& Out);
		// Rate: 1秒に仕分ける枚数 (電力が足りないときは減らして渡す)。仕分けた枚数を返す
		int Step(float DeltaSeconds, float Rate);

		int InputCount() const { return static_cast<int>(In.size()); }
		int OutputCount() const { return static_cast<int>(Out.size()); }
		int StuckJokers() const { return static_cast<int>(Stuck.size()); }
		bool HasWork() const { return !In.empty() && (In.front().IsJoker() || OutputCount() < SorterBoxCapacity); }
		bool Accept(const Card& C, const Pack& Contents);
		Packages InPacks, OutPacks;

		std::vector<Card> In;     // 仕分け前の箱
		std::vector<Card> Out;    // 仕分け後の箱 (並んだ状態)
		std::vector<Card> Stuck;  // 本体の中にたまったジョーカー

	private:
		float Accum = 0.f;
	};

	// ---- 帯掛け機・箱詰め機 ----
	constexpr int ProcessorStockCards = 3000;         // 帯掛け機の IN に溜めておけるバラのカード (52枚そろうまでには、裏柄の数 x 数百枚が要る)
	constexpr int ProcessorInputItems = 20;           // 箱詰め機の IN に溜めておける帯付きセット
	constexpr int ProcessorOutputItems = 40;          // OUT に溜めておけるもの
	constexpr float BanderSecondsPerSet = 3.f;        // 52枚そろったセットに帯を掛ける時間
	constexpr float PackerSecondsPerBox = 2.f;        // 帯付きセット1つを箱に詰める時間

	// 帯付きセット・箱は 52枚のカードにほどく (撤去したときに散らばらせる)。それ以外はそのまま入れる
	void ExpandItem(const Card& Item, std::vector<Card>& Out);

	constexpr int SortBanderBoxSkillLevel = 2;        // 帯付け仕分け機: このレベルから箱詰め機能が付く

	enum class EProcessor : uint8_t { Bander, Packer, SortBander };

	// 帯掛け機 / 箱詰め機の中身。
	//  帯掛け機: IN のバラのカードが52枚たまったら (絵柄・数字・裏柄は問わない)、古いものから52枚で帯付きセット1個にして OUT へ出す。
	//            状態はその52枚の中でいちばん悪いカードで決まる。ジョーカーなど、バラのカードでないものは素通しで OUT へ出す。
	//  箱詰め機: IN の帯付きセットを1個ずつ箱に詰めて OUT へ出す。それ以外はそのまま OUT へ通す。
	//  帯付け仕分け機 (仕分け機 + 帯付け。Lv2 から箱詰めも): IN のカードを仕分けながら溜めて、52枚たまるごとに帯付きセット (箱詰め機能があれば箱) を払い出す。
	//            ジョーカーは本体の中で止まって知らせる (仕分け機と同じ)。
	//  どちらも、扱えないもの (違う種類のもの) は OUT へ素通しする。
	class ProcessorModel
	{
	public:
		explicit ProcessorModel(EProcessor InKind = EProcessor::Bander) : Kind(InKind) {}
		EProcessor GetKind() const { return Kind; }
		// 受け取る。入りきらなければ false (コンベアは待つ)
		bool Accept(const Card& C, const Pack& Contents = {});
		// 時間を進める。CardsPerSec: 帯付け仕分け機が1秒に仕分ける枚数 (それ以外では使わない)
		void Step(float DeltaSeconds, float CardsPerSec = 0.f);
		// OUT の先頭から1つ取り出す
		bool TakeOutput(Card& Out, Pack* Contents = nullptr);
		// 手で入れる (Src の後ろから、入るだけ。入れた数を返す) / 手で取り出す
		int DepositFrom(std::vector<Card>& Src, Packages* Carried = nullptr);
		int TakeTo(std::vector<Card>& Dst, int MaxCount, Packages* Carried = nullptr);

		int InputCount() const { return static_cast<int>(In.size()); }
		int OutputCount() const { return static_cast<int>(Out.size()); }
		// 仕事があるか (電力を使うか)
		bool HasWork() const;
		int ProducedCount() const { return Produced; }

		// ---- 帯付け仕分け機 ----
		void SetBoxing(bool bOn) { bBoxing = bOn; }
		bool IsBoxing() const { return bBoxing; }
		int StackTotal() const { return static_cast<int>(Pool.size()); }
		int StuckJokers() const { return static_cast<int>(Stuck.size()); }
		bool TakeJoker(Card& Result);
		// 溜まっているカードをバラのカードにほどく (撤去したとき)
		void ExpandStacks(std::vector<Card>& OutCards) const;
		std::vector<Card> Stuck;   // 本体の中に止まったジョーカー

		std::vector<Card> In;
		std::vector<Card> Out;
		Packages InPacks, OutPacks;

	private:
		EProcessor Kind;
		float Timer = 0.f;
		float SinceInput = 0.f;
		float SurplusTimer = 0.f;
		int Produced = 0;
		bool bBoxing = false;
		float Accum = 0.f;
		Pack Pool;
		bool bPoolFromCollector = false;
		void BuildFromPool();
		bool OutFull() const { return static_cast<int>(Out.size()) >= ProcessorOutputItems; }
		bool TryBuildSet();
	};
}
