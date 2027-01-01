#include "JIPMachines.h"
#include "JIPPileModel.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace jip
{
	namespace
	{
		//                                      Id                     En           Ja            建設費  電力  半径
		const MachineDef Defs[NumMachines] = {
			{ EMachine::Generator, "Generator",  "発電機",       10000, 0.f,  70.f },
			{ EMachine::Collector, "Collector",  "回収機",       15000, 4.f,  60.f },
			{ EMachine::Sorter,    "Card Sorter", "カード仕分け機", 20000, 6.f, 85.f },
			{ EMachine::Conveyor,  "Conveyor",   "コンベア",     3000,  0.f,  150.f },
			{ EMachine::DroneBase, "Drone Base", "ドローン基地", 120000, 5.f, 100.f },
			{ EMachine::Bander,    "Banding Machine", "帯掛け機",  40000,  6.f, 85.f },
			{ EMachine::Packer,    "Boxing Sorter", "箱詰め仕分け機", 150000, 8.f, 85.f },
			{ EMachine::SortBander, "Banding Sorter", "帯掛け仕分け機", 80000, 8.f, 85.f },
		};
	}

	int64_t MachineCostCents(EMachine Id, int Owned, float ConveyorLengthCmArg)
	{
		const double Base = Id == EMachine::Conveyor ? static_cast<double>(ConveyorCostCents(ConveyorLengthCmArg)) : static_cast<double>(GetMachineDef(Id).CostCents);
		const double P = Base * std::pow(MachineCostGrowth(Id), Owned < 0 ? 0 : Owned);
		if (P >= static_cast<double>(INT64_MAX)) { return INT64_MAX; }
		return static_cast<int64_t>(std::llround(P / 100.0)) * 100;   // $1 単位
	}

	const MachineDef& GetMachineDef(EMachine Id)
	{
		static const MachineDef Invalid{ EMachine::Count, "", "", 0, 0.f, 0.f };
		return Id < EMachine::Count ? Defs[static_cast<int>(Id)] : Invalid;
	}

	// ---- 燃料タンク ----
	int FuelTank::RoomCards() const
	{
		if (Capacity <= 0) { return 0; }
		const double Room = Capacity - static_cast<double>(EnergyKws) / CardEnergyKws;
		return static_cast<int>(std::max(0.0, std::floor(Room + 1e-4)));
	}

	int FuelTank::Burn(int NumCards)
	{
		const int N = std::max(0, std::min(NumCards, RoomCards()));
		EnergyKws += static_cast<float>(N) * CardEnergyKws;
		return N;
	}

	float FuelTank::Draw(float Kws)
	{
		const float Got = std::max(0.f, std::min(Kws, EnergyKws));
		EnergyKws -= Got;
		return Got;
	}

	// ---- 送電 ----
	PowerResult SolvePower(const std::vector<PowerNode>& Nodes, float RadiusCm)
	{
		const size_t N = Nodes.size();
		PowerResult R;
		R.Connected.assign(N, 0);
		R.Factor.assign(N, 0.f);
		R.DrawKw.assign(N, 0.f);
		const float R2 = RadiusCm * RadiusCm;
		auto Near = [&](const PowerNode& A, const PowerNode& B)
		{
			const float DX = A.X - B.X, DY = A.Y - B.Y;
			return DX * DX + DY * DY <= R2;
		};

		auto Positive = [](float Kw) { return std::isfinite(Kw) && Kw > 0.f ? Kw : 0.f; };
		std::vector<uint8_t> Seen(N, 0);
		std::vector<size_t> Group;
		for (size_t G = 0; G < N; ++G)
		{
			if (Seen[G] || !Nodes[G].bGenerator || !Nodes[G].bHasFuel) { continue; }
			Group.clear();
			Group.push_back(G);
			Seen[G] = 1;
			double Cap = 0.0, Load = 0.0;
			for (size_t K = 0; K < Group.size(); ++K)
			{
				const PowerNode& A = Nodes[Group[K]];
				// OFF は範囲内でも中継しない。ON で待機中なら従来どおり
				if (!A.bGenerator && !A.bEnabled) { continue; }
				if (A.bGenerator) { Cap += Positive(A.CapKw); }
				else { Load += Positive(A.LoadKw); }
				// 同じ装置に届く発電機どうしだけが出力を共有する
				for (size_t I = 0; I < N; ++I)
				{
					const PowerNode& B = Nodes[I];
					if (Seen[I] || B.bConveyor || A.bGenerator == B.bGenerator || (B.bGenerator && !B.bHasFuel) || !Near(A, B)) { continue; }
					Seen[I] = 1;
					Group.push_back(I);
				}
			}
			const float Factor = Load == 0.0 ? 1.f : static_cast<float>(std::min(1.0, Cap / Load));
			const double Draw = Cap > 0.0 ? std::min(Load, Cap) / Cap : 0.0;
			for (size_t I : Group)
			{
				if (Nodes[I].bGenerator) { R.DrawKw[I] = static_cast<float>(Draw * Positive(Nodes[I].CapKw)); }
				else
				{
					R.Connected[I] = 1;
					// OFF は複数の系統に届くことがある。帰還中のドローンには高い方を使う
					R.Factor[I] = std::max(R.Factor[I], Factor);
					if (!Nodes[I].bEnabled) { Seen[I] = 0; }
				}
			}
		}
		return R;
	}

	int MachineClock::Advance(float Seconds)
	{
		if (!(Seconds > 0.f) || !std::isfinite(Seconds)) { return 0; }
		Steps += std::min(static_cast<double>(Seconds) * MachineStepsPerSecond, static_cast<double>(MaxMachineSteps));
		const int Count = static_cast<int>(Steps + 1.e-7);
		Steps = std::max(0.0, Steps - Count);
		return Count;
	}

	static float ItemGap(const Card& Front, const Card& Back)
	{
		auto Length = [](const Card& C) { return C.IsBox() ? 14.f : (C.IsBandedSet() ? 10.f : ConveyorSpacingCm); };
		return (Length(Front) + Length(Back)) * 0.5f + 0.5f;
	}

	bool AdvanceBelt(std::span<BeltItem> Items, float Travel, float Speed)
	{
		bool Moved = false;
		float Limit = Travel;
		for (size_t I = 0; I < Items.size(); ++I)
		{
			if (I > 0) { Limit = Items[I - 1].S - ItemGap(Items[I - 1].Card, Items[I].Card); }
			const float Next = std::min(Items[I].S + Speed * MachineStepSeconds, Limit);
			Moved |= Next != Items[I].S;
			Items[I].S = Next;
		}
		return Moved;
	}

	bool CanEnterBelt(std::span<const BeltItem> Items, float Travel, const Card& Next)
	{
		const int Capacity = std::min(ConveyorQueueCards, static_cast<int>(Travel / 9.5f) + 1);
		return static_cast<int>(Items.size()) < Capacity && (Items.empty() || Items.back().S >= ItemGap(Items.back().Card, Next));
	}

	void BeltFeed::Loaded(float Speed, int Level)
	{
		// 旧60fpsで装置が12cmごとに搬出していた周期。Lv3・5だけ同率の段を約1%短縮
		const int Ticks = static_cast<int>(std::ceil(12.f * MachineStepsPerSecond / std::max(1.f, Speed)));
		const bool Shorten = (Level == 3 && Ticks == 4) || (Level == 5 && Ticks == 3);
		Remaining += Ticks * (Shorten ? 99 : 100);
	}

	float BeltFeed::CardsPerSecond(int Level, float SpeedMultiplier)
	{
		BeltFeed Feed;
		Feed.Loaded(ConveyorSpeedCm(Level) * SpeedMultiplier, Level);
		return 100.f * MachineStepsPerSecond / static_cast<float>(Feed.Remaining);
	}

	// ---- 建設 ----
	bool BeltHitsGenerator(double X, double Y, double DirX, double DirY, double Length)
	{
		// 発電機の底面とベルトの各辺に投影。どれか1軸でも離れていれば置ける。
		constexpr double HalfX = 55.0, HalfY = 40.0, HalfWidth = 16.0;
		const double Half = Length * 0.5;
		const double C = std::abs(DirX), S = std::abs(DirY);
		return std::abs(X) < HalfX + Half * C + HalfWidth * S
			&& std::abs(Y) < HalfY + Half * S + HalfWidth * C
			&& std::abs(X * DirX + Y * DirY) < Half + HalfX * C + HalfY * S
			&& std::abs(Y * DirX - X * DirY) < HalfWidth + HalfX * S + HalfY * C;
	}

	bool BeltHitsPile(const PileModel& Pile, double X, double Y, double DirX, double DirY, double Length)
	{
		const auto& Cfg = Pile.Config();
		const float Limit = Cfg.FloorZ + 0.3f;
		constexpr double Half = 16.0;   // 蓋まで含む幅 (AppendObstacles)
		// 三角形と長方形が重なる部分の最高点は、長方形の角か、切り取った辺の端にある
		for (double T : { 0.0, Length })
		{
			for (double Side : { -Half, Half })
			{
				if (Pile.HeightAt(static_cast<float>(X + DirX * T - DirY * Side), static_cast<float>(Y + DirY * T + DirX * Side)) > Limit) { return true; }
			}
		}
		auto Edge = [&](double U, double V, float H, double DX, double DY, int Next)
		{
			const float End = Pile.SurfaceVertexZ(Next);
			if (H <= Limit && End <= Limit) { return false; }
			double First = 0.0, Last = 1.0;
			auto Clip = [&](double Start, double Delta, double Lo, double Hi)
			{
				if (std::abs(Delta) < 1.e-10) { return Start >= Lo && Start <= Hi; }
				const double A = (Lo - Start) / Delta, B = (Hi - Start) / Delta;
				First = std::max(First, std::min(A, B));
				Last = std::min(Last, std::max(A, B));
				return First <= Last;
			};
			return Clip(U, DX * DirX + DY * DirY, 0.0, Length) && Clip(V, DY * DirX - DX * DirY, -Half, Half)
				&& H + (End - H) * (End > H ? Last : First) > Limit;
		};
		const double Step = Cfg.CellSize;
		auto Range = [Step, Length](double A, double D, double Origin, int Count)
		{
			const double B = A + D * Length;
			const int Lo = static_cast<int>(std::floor((std::min(A, B) - Half - Origin) / Step - 0.5));
			const int Hi = static_cast<int>(std::ceil((std::max(A, B) + Half - Origin) / Step - 0.5));
			return std::pair{ std::max(0, Lo), std::min(Count - 1, Hi) };
		};
		const auto [X0, X1] = Range(X, DirX, Cfg.OriginX, Cfg.CellsX);
		const auto [Y0, Y1] = Range(Y, DirY, Cfg.OriginY, Cfg.CellsY);
		for (int CY = Y0; CY <= Y1; ++CY)
		{
			for (int CX = X0; CX <= X1; ++CX)
			{
				const int Cell = Pile.CellIndex(CX, CY);
				const float H = Pile.SurfaceVertexZ(Cell);
				const double DX = Cfg.OriginX + (CX + 0.5) * Step - X, DY = Cfg.OriginY + (CY + 0.5) * Step - Y;
				const double U = DX * DirX + DY * DirY, V = DY * DirX - DX * DirY;
				if (CX < X1 && Edge(U, V, H, Step, 0.0, Cell + 1)) { return true; }
				if (CY < Y1 && Edge(U, V, H, 0.0, Step, Cell + Cfg.CellsX)) { return true; }
				if (CX < X1 && CY < Y1 && Edge(U, V, H, Step, Step, Cell + Cfg.CellsX + 1)) { return true; }
			}
		}
		return false;
	}

	// 通常の抽選が外れたときだけ、戻された札を除く残りと空き深さを調べる
	bool ReburyRemaining(PileModel& Pile, int JokerId, uint64_t Seed)
	{
		PileSnapshot State;
		Pile.ExportState(State);
		auto Slot = std::find_if(State.Jokers.begin(), State.Jokers.end(), [JokerId](const JokerSlot& J) { return J.JokerId == JokerId; });
		if (Slot == State.Jokers.end() || !Slot->Spawned) { return false; }
		std::vector<int64_t> Returned(State.Taken.size());
		for (size_t I = 0; I < State.ReturnedCells.size(); ++I)
		{
			Returned[State.ReturnedCells[I]] = static_cast<int64_t>(State.ReturnedCards[I].size());
		}
		const auto& Cfg = Pile.Config();
		Rng Random(Seed);
		int Cell = -1;
		int64_t First = 0, End = 0;
		uint64_t Candidates = 0;
		for (int I = 0; I < Pile.NumCells(); ++I)
		{
			const int64_t Rem = Pile.CellCount(I) - Returned[I];
			if (Rem < 20) { continue; }
			// 上10%を除いても18枚以上。ジョーカーは山全体で最大10枚
			if (Random.Below(++Candidates) == 0)
			{
				Cell = I;
				First = State.Taken[I] + Rem / 10;
				End = State.Taken[I] + Rem;
			}
		}
		if (Cell < 0) { return false; }
		std::vector<int64_t> Occupied;
		for (const JokerSlot& J : State.Jokers)
		{
			if (J.Cell == Cell && J.Depth >= First && J.Depth < End) { Occupied.push_back(J.Depth); }
		}
		std::sort(Occupied.begin(), Occupied.end());
		const int64_t Free = End - First - static_cast<int64_t>(Occupied.size());
		int64_t Depth = First + static_cast<int64_t>(Random.Below(static_cast<uint64_t>(Free)));
		for (int64_t D : Occupied) { if (D <= Depth) { ++Depth; } }
		const Card Original = Pile.GenerateCard(Cell, Depth);
		Slot->Cell = Cell;
		Slot->Depth = Depth;
		Slot->Spawned = false;
		Pile.CellCenter(Cell, Slot->X, Slot->Y);
		Slot->Z = Cfg.FloorZ + static_cast<float>(End - Depth) / Cfg.CardsPerCellPerCm;
		if (!Pile.ImportState(State)) { return false; }
		Pile.ReturnToCell(Cell, Original);
		return true;
	}

	// ---- 箱 ----
	int CardBin::JokerCount() const
	{
		int N = 0;
		for (const Card& C : Cards) { if (C.IsJoker()) { ++N; } }
		return N;
	}

	int CardBin::Add(const Card& C)
	{
		if (Room() <= 0) { return 0; }
		Cards.push_back(C);
		return 1;
	}

	bool CardBin::TakeOldest(Card& Result)
	{
		if (Cards.empty()) { return false; }
		Result = Cards.front();
		Cards.erase(Cards.begin());
		return true;
	}

	int CardBin::TakeNonJokers(std::vector<Card>& Dst, int MaxCount)
	{
		int Taken = 0;
		std::vector<Card> Keep;
		for (const Card& C : Cards)
		{
			if (!C.IsJoker() && Taken < MaxCount) { Dst.push_back(C); ++Taken; }
			else { Keep.push_back(C); }
		}
		Cards.swap(Keep);
		return Taken;
	}

	// ランク4・スート2・裏柄4・状態2・表裏1・役の受取1
	static uint16_t PackCard(const Card& C)
	{
		return static_cast<uint16_t>(C.Rank | (C.Suit << 4) | (C.Back << 6) | (C.Condition << 10) | (C.FaceUp << 12) | (C.HandPaid << 13));
	}

	static Card UnpackCard(uint16_t Bits)
	{
		Card C;
		C.Rank = Bits & 15;
		C.Suit = (Bits >> 4) & 3;
		C.Back = (Bits >> 6) & 15;
		C.Condition = (Bits >> 10) & 3;
		C.FaceUp = (Bits >> 12) & 1;
		C.HandPaid = (Bits >> 13) & 1;
		return C;
	}

	void Packages::Insert(int Index, const Pack& Cards)
	{
		auto Pos = Entries.end();
		while (Pos != Entries.begin() && (Pos - 1)->Index >= Index) { --Pos; ++Pos->Index; }
		if (Cards.size() == SetCards) { Entries.insert(Pos, Entry{ Index, Cards }); }
	}

	const Pack& Packages::Front() const
	{
		static const Pack Empty;
		return !Entries.empty() && Entries.front().Index == 0 ? Entries.front().Cards : Empty;
	}

	const Pack& Packages::At(int Index) const
	{
		static const Pack Empty;
		if (Entries.empty() || Entries.back().Index < Index) { return Empty; }
		const auto It = std::lower_bound(Entries.begin(), Entries.end(), Index, [](const Entry& E, int I) { return E.Index < I; });
		return It != Entries.end() && It->Index == Index ? It->Cards : Empty;
	}

	// 地上札の末尾交換に合わせる。ほかの添字は変えない。
	void Packages::RemoveSwap(int Index, int Last)
	{
		if (Entries.empty() || Entries.back().Index < Index) { return; }
		Pack Tail;
		if (Entries.back().Index == Last)
		{
			Tail = std::move(Entries.back().Cards);
			Entries.pop_back();
		}
		if (Index == Last) { return; }
		auto It = std::lower_bound(Entries.begin(), Entries.end(), Index, [](const Entry& E, int I) { return E.Index < I; });
		if (It != Entries.end() && It->Index == Index) { It = Entries.erase(It); }
		if (!Tail.empty()) { Entries.insert(It, Entry{ Index, std::move(Tail) }); }
	}

	int Packages::TakeNonJokers(CardBin& Bin, std::vector<Card>& Held, Packages& Carried, int Room)
	{
		// 箱に残るジョーカーを飛ばす。後ろの積み荷も取り出した数だけ詰める。
		if (!Entries.empty())
		{
			int Taken = 0;
			int I = 0;
			auto It = Entries.begin();
			for (; I < Bin.Count() && Taken < Room; ++I)
			{
				if (Bin.Cards[I].IsJoker()) { continue; }
				if (It != Entries.end() && It->Index == I)
				{
					Carried.Insert(static_cast<int>(Held.size()) + Taken, It->Cards);
					++It;
				}
				++Taken;
			}
			Entries.erase(Entries.begin(), It);
			for (Entry& E : Entries) { E.Index -= Taken; }
		}
		return Bin.TakeNonJokers(Held, Room);
	}

	Pack Packages::RemoveFront(int Count)
	{
		Pack Result;
		if (Count == 1 && !Front().empty()) { Result = std::move(Entries.front().Cards); }
		for (Entry& E : Entries) { E.Index -= Count; }
		std::erase_if(Entries, [](const Entry& E) { return E.Index < 0; });
		return Result;
	}

	void Packages::Append(const Packages& Other, int Offset, int Limit)
	{
		for (const Entry& E : Other.Entries)
		{
			if (E.Index >= Limit) { break; }
			Entries.push_back({ Offset + E.Index, E.Cards });
		}
	}

	// 手持ちは末尾から投げるか、納品で空になる
	void Packages::Trim(std::size_t Count)
	{
		while (!Entries.empty() && static_cast<size_t>(Entries.back().Index) >= Count) { Entries.pop_back(); }
	}

	// 所持の末尾と対応する中身を一緒に入れ替える
	void Packages::ReplaceTail(std::vector<Card>& Items, std::size_t Keep, std::span<const Card> Added, const Packages* Contents)
	{
		Keep = std::min(Keep, Items.size());
		Trim(Keep);
		Items.resize(Keep);
		if (!Added.empty()) { Items.insert(Items.end(), Added.begin(), Added.end()); }
		if (Contents) { Append(*Contents, static_cast<int>(Keep), static_cast<int>(Added.size())); }
	}

	const Pack& Packages::AtBack(const std::vector<Card>& Items)
	{
		Trim(Items.size());
		static const Pack Empty;
		if (Entries.empty() || static_cast<size_t>(Entries.back().Index + 1) != Items.size()) { return Empty; }
		return Items.back().IsBox() || Items.back().IsBandedSet() ? Entries.back().Cards : Empty;
	}

	void Packages::Expand(std::span<const Card> Items, std::vector<Card>& Result) const
	{
		auto It = Entries.begin();
		for (size_t I = 0; I < Items.size(); ++I)
		{
			const Card& Item = Items[I];
			if (It != Entries.end() && static_cast<size_t>(It->Index) == I)
			{
				const Pack& Cards = It->Cards;
				++It;
				if (Item.IsBox() || Item.IsBandedSet())
				{
					for (uint16_t Bits : Cards) { Result.push_back(UnpackCard(Bits)); }
					continue;
				}
			}
			Result.push_back(Item);   // 旧セーブの完成品は従来どおり SpillCards でほどく
		}
	}

	// 版と組数、以降は PeekCards 内の添字と52枚 (すべて下位バイトから)
	std::vector<uint8_t> Packages::Save() const
	{
		if (Entries.empty()) { return {}; }
		std::vector<uint8_t> Bytes{ 1 };
		auto Put = [&](uint16_t V)
		{
			Bytes.push_back(static_cast<uint8_t>(V));
			Bytes.push_back(static_cast<uint8_t>(V >> 8));
		};
		Put(static_cast<uint16_t>(Entries.size()));
		for (const Entry& E : Entries)
		{
			Put(static_cast<uint16_t>(E.Index));
			for (uint16_t Bits : E.Cards) { Put(Bits); }
		}
		return Bytes;
	}

	bool Packages::Load(std::span<const uint8_t> Bytes)
	{
		return Decode(Bytes, ProcessorStockCards + ProcessorOutputItems);
	}

	bool Packages::LoadHeld(std::span<const uint8_t> Bytes, std::span<const Card> Items)
	{
		if (!Decode(Bytes, Items.size())) { return false; }
		for (const Entry& E : Entries)
		{
			if (!Items[E.Index].IsBox() && !Items[E.Index].IsBandedSet()) { Entries.clear(); return false; }
		}
		return true;
	}

	bool Packages::Decode(std::span<const uint8_t> Bytes, std::size_t MaxItems)
	{
		Entries.clear();
		if (Bytes.empty()) { return true; }
		constexpr size_t Record = 2 * (1 + SetCards);
		if (Bytes.size() < 3 || Bytes[0] != 1) { return false; }
		auto Get = [&](size_t I) { return static_cast<uint16_t>(Bytes[I] | (Bytes[I + 1] << 8)); };
		const size_t Count = Get(1);
		if (Count > MaxItems || Bytes.size() != 3 + Count * Record) { return false; }
		std::vector<Entry> Temp;
		for (size_t Pos = 3; Pos < Bytes.size(); Pos += Record)
		{
			const int Index = Get(Pos);
			if (static_cast<size_t>(Index) >= MaxItems || (!Temp.empty() && Temp.back().Index >= Index)) { return false; }
			Entry E{ Index, {} };
			E.Cards.reserve(SetCards);
			for (size_t I = Pos + 2; I < Pos + Record; I += 2)
			{
				const uint16_t Bits = Get(I);
				const Card C = UnpackCard(Bits);
				if (Bits >= 0x4000 || C.Rank < 1 || C.Rank > 13 || C.Condition > 2) { return false; }
				E.Cards.push_back(Bits);
			}
			Temp.push_back(std::move(E));
		}
		Entries.swap(Temp);
		return true;
	}

	// ---- 仕分け機 ----
	float SorterCardsPerSec(int SpeedLevel)
	{
		const int L = std::max(0, std::min(SpeedLevel, SorterMaxSpeedLevel));
		return SorterBaseCardsPerSec * (1.f + 0.5f * static_cast<float>(L));
	}

	bool SortedBefore(const Card& A, const Card& B)
	{
		if (A.Back != B.Back) { return A.Back < B.Back; }
		if (A.Suit != B.Suit) { return A.Suit < B.Suit; }
		if (A.Rank != B.Rank) { return A.Rank < B.Rank; }
		return A.Condition < B.Condition;
	}

	bool SorterModel::Accept(const Card& C, const Pack& Contents)
	{
		if (InputCount() >= SorterBoxCapacity) { return false; }
		InPacks.Insert(InputCount(), Contents);
		In.push_back(C);
		return true;
	}

	int SorterModel::DepositFrom(std::vector<Card>& Src, Packages* Carried)
	{
		const int Room = std::max(0, SorterBoxCapacity - static_cast<int>(In.size()));
		const int N = std::min(Room, static_cast<int>(Src.size()));
		for (int I = 0; I < N; ++I)
		{
			if (Carried) { InPacks.Insert(InputCount(), Carried->AtBack(Src)); }
			In.push_back(Src.back());
			Src.pop_back();
		}
		if (Carried) { Carried->Trim(Src.size()); }
		return N;
	}

	int SorterModel::TakeTo(std::vector<Card>& Dst, int MaxCount, Packages* Carried)
	{
		const int N = std::max(0, std::min(MaxCount, static_cast<int>(Out.size())));
		if (Carried)
		{
			Carried->Trim(Dst.size());
			Carried->Append(OutPacks, static_cast<int>(Dst.size()), N);
		}
		Dst.insert(Dst.end(), Out.begin(), Out.begin() + N);
		for (size_t I = Dst.size() - N; I < Dst.size(); ++I) { ClearCollectorMark(Dst[I]); }
		OutPacks.RemoveFront(N);
		Out.erase(Out.begin(), Out.begin() + N);
		return N;
	}

	bool SorterModel::TakeJoker(Card& Result)
	{
		if (Stuck.empty()) { return false; }
		Result = Stuck.back();
		Stuck.pop_back();
		return true;
	}

	// 長いフレームでも整数化する前に樽の上限で止める
	static int SortBudget(float& Accum, float Rate, float DeltaSeconds)
	{
		if (!std::isfinite(Rate) || !std::isfinite(DeltaSeconds) || DeltaSeconds <= 0.f) { return 0; }
		const float Total = Accum + std::max(0.f, Rate) * DeltaSeconds;
		Accum = std::isfinite(Total) ? Total - std::floor(Total) : 0.f;
		return static_cast<int>(std::min(static_cast<float>(SorterBoxCapacity), Total));
	}

	int SorterModel::Step(float DeltaSeconds, float Rate)
	{
		if (In.empty()) { Accum = 0.f; return 0; }
		int Budget = SortBudget(Accum, Rate, DeltaSeconds);
		int Done = 0;
		while (Budget > 0 && !In.empty())
		{
			const Card C = In.front();
			if (C.IsJoker())
			{
				// 本物のジョーカーは本体の中で止まる (出力の箱の空きは要らない)
				InPacks.RemoveFront();
				In.erase(In.begin());
				Stuck.push_back(C);
				--Budget;
				++Done;
				continue;
			}
			if (static_cast<int>(Out.size()) >= SorterBoxCapacity) { Accum = 0.f; break; }
			In.erase(In.begin());
			const auto Pos = std::upper_bound(Out.begin(), Out.end(), C, SortedBefore);
			OutPacks.Insert(static_cast<int>(Pos - Out.begin()), InPacks.RemoveFront());
			Out.insert(Pos, C);
			--Budget;
			++Done;
		}
		return Done;
	}

	// ---- 帯掛け機・箱詰め機 ----
	void ExpandItem(const Card& Item, std::vector<Card>& Out)
	{
		if (!Item.IsBandedSet() && !Item.IsBox())
		{
			Out.push_back(Item);
			return;
		}
		for (int Suit = 0; Suit < 4; ++Suit)
		{
			for (int Rank = 1; Rank <= 13; ++Rank)
			{
				Card C;
				C.Kind = static_cast<uint8_t>(ECardKind::Regular);
				C.Suit = static_cast<uint8_t>(Suit);
				C.Rank = static_cast<uint8_t>(Rank);
				C.Back = Item.Back;
				C.Condition = Item.Condition;
				C.FaceUp = 1;
				Out.push_back(C);
			}
		}
	}

	bool ProcessorModel::HasWork() const
	{
		return !In.empty() && (!OutFull() || (Kind == EProcessor::SortBander && In.front().IsJoker()));
	}

	bool ProcessorModel::Accept(const Card& C, const Pack& Contents)
	{
		if (Kind == EProcessor::SortBander)
		{
			if (C.IsRegular() || C.IsJoker())
			{
				if (static_cast<int>(In.size()) >= SorterBoxCapacity) { return false; }
				In.push_back(C);
				SinceInput = 0.f;
				return true;
			}
			if (OutFull()) { return false; }   // 偽ジョーカー・帯付き・箱などは素通し
			OutPacks.Insert(OutputCount(), Contents);
			Out.push_back(C);
			return true;
		}
		const bool bMine = (Kind == EProcessor::Bander) ? C.IsRegular() : C.IsBandedSet();
		if (bMine)
		{
			const int Cap = (Kind == EProcessor::Bander) ? ProcessorStockCards : ProcessorInputItems;
			if (static_cast<int>(In.size()) >= Cap) { return false; }
			InPacks.Insert(InputCount(), Contents);
			In.push_back(C);
			SinceInput = 0.f;
			return true;
		}
		// 扱えないもの (ジョーカー・偽ジョーカー・すでに帯付き・箱 など) は素通し
		if (OutFull()) { return false; }
		OutPacks.Insert(OutputCount(), Contents);
		Out.push_back(C);
		return true;
	}

	bool ProcessorModel::TakeOutput(Card& Result, Pack* Contents)
	{
		if (Out.empty()) { return false; }
		Result = Out.front();
		Pack Removed = OutPacks.RemoveFront();
		if (Contents) { *Contents = std::move(Removed); }
		Out.erase(Out.begin());
		return true;
	}

	int ProcessorModel::DepositFrom(std::vector<Card>& Src, Packages* Carried)
	{
		int N = 0;
		while (!Src.empty())
		{
			const bool Accepted = Carried ? Accept(Src.back(), Carried->AtBack(Src)) : Accept(Src.back());
			if (!Accepted) { break; }
			Src.pop_back();
			++N;
		}
		if (Carried) { Carried->Trim(Src.size()); }
		return N;
	}

	int ProcessorModel::TakeTo(std::vector<Card>& Dst, int MaxCount, Packages* Carried)
	{
		const int N = std::max(0, std::min(MaxCount, static_cast<int>(Out.size())));
		if (Carried)
		{
			Carried->Trim(Dst.size());
			Carried->Append(OutPacks, static_cast<int>(Dst.size()), N);
		}
		Dst.insert(Dst.end(), Out.begin(), Out.begin() + N);
		for (size_t I = Dst.size() - N; I < Dst.size(); ++I) { ClearCollectorMark(Dst[I]); }
		OutPacks.RemoveFront(N);
		Out.erase(Out.begin(), Out.begin() + N);
		return N;
	}

	// バラのカードが52枚 (絵柄・数字・裏柄は問わない) 溜まっていたら、古いものから52枚で帯付きセット1個を作って OUT へ。作れたら true
	bool ProcessorModel::TryBuildSet()
	{
		// 帯掛け機の IN は通常札だけ。異常な入力でも他の札を消さない
		if (InputCount() < SetCards) { return false; }
		Pack Chosen;
		Chosen.reserve(SetCards);
		uint8_t Worst = 255;
		for (int I = 0; I < SetCards; ++I)
		{
			if (!In[I].IsRegular()) { return false; }
			Chosen.push_back(PackCard(In[I]));
			Worst = std::min(Worst, In[I].Condition);
		}
		const bool bFromCollector = std::any_of(In.begin(), In.begin() + SetCards, FromCollector);
		In.erase(In.begin(), In.begin() + SetCards);
		OutPacks.Insert(OutputCount(), Chosen);
		Card Set;
		Set.Kind = static_cast<uint8_t>(ECardKind::BandedSet);
		Set.Suit = 0;
		Set.Back = 0;
		Set.Condition = Worst;
		Set.FaceUp = 1;
		if (bFromCollector) { MarkCollectorOutput(Set); }
		Out.push_back(Set);
		++Produced;
		return true;
	}

	bool ProcessorModel::TakeJoker(Card& Result)
	{
		if (Stuck.empty()) { return false; }
		Result = Stuck.back();
		Stuck.pop_back();
		return true;
	}

	void ProcessorModel::ExpandStacks(std::vector<Card>& OutCards) const
	{
		for (uint16_t Bits : Pool) { OutCards.push_back(UnpackCard(Bits)); }
	}

	void ProcessorModel::BuildFromPool()
	{
		uint8_t Worst = 255;
		for (uint16_t Bits : Pool) { Worst = std::min(Worst, UnpackCard(Bits).Condition); }
		OutPacks.Insert(OutputCount(), Pool);
		Pool.clear();
		Card Item;
		Item.Kind = static_cast<uint8_t>(bBoxing ? ECardKind::Box : ECardKind::BandedSet);
		Item.Suit = 0;
		Item.Back = 0;
		Item.Condition = Worst;
		Item.FaceUp = 1;
		if (bPoolFromCollector) { MarkCollectorOutput(Item); }
		bPoolFromCollector = false;
		Out.push_back(Item);
		++Produced;
	}

	void ProcessorModel::Step(float DeltaSeconds, float CardsPerSec)
	{
		if (!std::isfinite(DeltaSeconds) || DeltaSeconds < 0.f) { return; }
		if (Kind == EProcessor::SortBander)
		{
			SinceInput += DeltaSeconds;
			if (OutFull() && !HasWork()) { return; }
			if (In.empty()) { Accum = 0.f; }
			else
			{
				int Budget = SortBudget(Accum, CardsPerSec, DeltaSeconds);
				while (Budget > 0 && HasWork())
				{
					const Card C = In.front();
					In.erase(In.begin());
					--Budget;
					if (C.IsJoker()) { Stuck.push_back(C); continue; }
					bPoolFromCollector |= FromCollector(C);
					Pool.push_back(PackCard(C));
					if (StackTotal() == SetCards) { BuildFromPool(); }
				}
			}
			return;
		}
		SinceInput += DeltaSeconds;
		if (Kind == EProcessor::Packer)
		{
			if (In.empty() || OutFull()) { Timer = 0.f; return; }
			Timer += DeltaSeconds;
			if (Timer < PackerSecondsPerBox) { return; }
			Timer = 0.f;
			Card Box = In.front();
			In.erase(In.begin());
			Box.Kind = static_cast<uint8_t>(ECardKind::Box);
			OutPacks.Insert(OutputCount(), InPacks.RemoveFront());
			Out.push_back(Box);
			++Produced;
			return;
		}

		// 帯掛け機: 52枚たまったら、3秒かけて帯を掛ける
		if (OutFull()) { return; }
		Timer += DeltaSeconds;
		if (Timer >= BanderSecondsPerSet)
		{
			if (TryBuildSet()) { Timer = 0.f; }
			else { Timer = BanderSecondsPerSet - 0.5f; }   // まだ52枚に足りない: 0.5秒ごとに調べ直す
		}
	}
}
