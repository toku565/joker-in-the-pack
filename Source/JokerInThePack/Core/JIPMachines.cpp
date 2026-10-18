#include "JIPMachines.h"

#include <algorithm>
#include <cmath>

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
		return static_cast<int64_t>(std::llround(P / 100.0)) * 100;   // $1 単位
	}

	const MachineDef& GetMachineDef(EMachine Id)
	{
		return Defs[static_cast<int>(Id)];
	}

	// ---- 燃料タンク ----
	int FuelTank::RoomCards() const
	{
		const float MaxEnergy = static_cast<float>(Capacity) * CardEnergyKws;
		return std::max(0, static_cast<int>(std::floor((MaxEnergy - EnergyKws) / CardEnergyKws + 1e-4f)));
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

		// 燃料のある発電機の範囲内にある装置が「つながっている」
		float Load = 0.f;
		for (size_t I = 0; I < N; ++I)
		{
			if (Nodes[I].bGenerator) { continue; }
			for (size_t G = 0; G < N; ++G)
			{
				if (Nodes[G].bGenerator && Nodes[G].bHasFuel && Near(Nodes[I], Nodes[G])) { R.Connected[I] = 1; break; }
			}
			if (R.Connected[I]) { Load += Nodes[I].LoadKw; }
		}

		// つながった装置に届いている発電機だけが働く
		float Cap = 0.f;
		std::vector<uint8_t> Works(N, 0);
		for (size_t G = 0; G < N; ++G)
		{
			if (!Nodes[G].bGenerator || !Nodes[G].bHasFuel) { continue; }
			for (size_t I = 0; I < N; ++I)
			{
				if (!Nodes[I].bGenerator && R.Connected[I] && Near(Nodes[I], Nodes[G])) { Works[G] = 1; break; }
			}
			if (Works[G]) { Cap += Nodes[G].CapKw; }
		}

		const float Factor = Load <= 1e-4f ? 1.f : std::min(1.f, Cap / Load);
		for (size_t I = 0; I < N; ++I)
		{
			if (!Nodes[I].bGenerator && R.Connected[I]) { R.Factor[I] = Factor; }
		}
		const float Used = std::min(Load, Cap);
		for (size_t G = 0; G < N; ++G)
		{
			if (Works[G] && Cap > 1e-4f) { R.DrawKw[G] = Used * Nodes[G].CapKw / Cap; }
		}
		return R;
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

	int SorterModel::DepositFrom(std::vector<Card>& Src)
	{
		const int Room = std::max(0, SorterBoxCapacity - static_cast<int>(In.size()));
		const int N = std::min(Room, static_cast<int>(Src.size()));
		for (int I = 0; I < N; ++I)
		{
			In.push_back(Src.back());
			Src.pop_back();
		}
		return N;
	}

	int SorterModel::TakeTo(std::vector<Card>& Dst, int MaxCount)
	{
		const int N = std::max(0, std::min(MaxCount, static_cast<int>(Out.size())));
		Dst.insert(Dst.end(), Out.begin(), Out.begin() + N);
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

	int SorterModel::Step(float DeltaSeconds, float Rate)
	{
		if (In.empty()) { Accum = 0.f; return 0; }
		Accum += std::max(0.f, Rate) * DeltaSeconds;
		int Budget = static_cast<int>(std::floor(Accum));
		Accum -= static_cast<float>(Budget);
		int Done = 0;
		while (Budget > 0 && !In.empty())
		{
			const Card C = In.front();
			if (C.IsJoker())
			{
				// 本物のジョーカーは本体の中で止まる (出力の箱の空きは要らない)
				In.erase(In.begin());
				Stuck.push_back(C);
				--Budget;
				++Done;
				continue;
			}
			if (static_cast<int>(Out.size()) >= SorterBoxCapacity) { Accum = 0.f; break; }
			In.erase(In.begin());
			Out.insert(std::upper_bound(Out.begin(), Out.end(), C, SortedBefore), C);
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
		if (OutFull()) { return false; }
		if (Kind == EProcessor::SortBander) { return !In.empty(); }
		if (Kind == EProcessor::Packer) { return !In.empty(); }
		return !In.empty();   // 帯掛け機: 何か溜まっているあいだ (セットが作れるか待っているときも)
	}

	bool ProcessorModel::Accept(const Card& C)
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
			Out.push_back(C);
			return true;
		}
		const bool bMine = (Kind == EProcessor::Bander) ? C.IsRegular() : C.IsBandedSet();
		if (bMine)
		{
			const int Cap = (Kind == EProcessor::Bander) ? ProcessorStockCards : ProcessorInputItems;
			if (static_cast<int>(In.size()) >= Cap) { return false; }
			In.push_back(C);
			SinceInput = 0.f;
			return true;
		}
		// 扱えないもの (ジョーカー・偽ジョーカー・すでに帯付き・箱 など) は素通し
		if (OutFull()) { return false; }
		Out.push_back(C);
		return true;
	}

	bool ProcessorModel::TakeOutput(Card& Result)
	{
		if (Out.empty()) { return false; }
		Result = Out.front();
		Out.erase(Out.begin());
		return true;
	}

	int ProcessorModel::DepositFrom(std::vector<Card>& Src)
	{
		int N = 0;
		while (!Src.empty())
		{
			if (!Accept(Src.back())) { break; }
			Src.pop_back();
			++N;
		}
		return N;
	}

	int ProcessorModel::TakeTo(std::vector<Card>& Dst, int MaxCount)
	{
		const int N = std::max(0, std::min(MaxCount, static_cast<int>(Out.size())));
		Dst.insert(Dst.end(), Out.begin(), Out.begin() + N);
		Out.erase(Out.begin(), Out.begin() + N);
		return N;
	}

	// バラのカードが52枚 (絵柄・数字・裏柄は問わない) 溜まっていたら、古いものから52枚で帯付きセット1個を作って OUT へ。作れたら true
	bool ProcessorModel::TryBuildSet()
	{
		int Count = 0;
		for (const Card& C : In) { if (C.IsRegular()) { ++Count; } }
		if (Count < SetCards) { return false; }
		std::vector<int> Chosen;
		uint8_t Worst = 255;
		for (size_t I = 0; I < In.size() && static_cast<int>(Chosen.size()) < SetCards; ++I)
		{
			if (!In[I].IsRegular()) { continue; }
			Chosen.push_back(static_cast<int>(I));
			Worst = std::min(Worst, In[I].Condition);
		}
		for (int K = static_cast<int>(Chosen.size()) - 1; K >= 0; --K) { In.erase(In.begin() + Chosen[K]); }
		Card Set;
		Set.Kind = static_cast<uint8_t>(ECardKind::BandedSet);
		Set.Suit = 0;
		Set.Back = 0;
		Set.Condition = Worst;
		Set.FaceUp = 1;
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

	// 撤去したとき、溜まっているカードをバラのカードにして返す (絵柄は順に割り当てる)
	void ProcessorModel::ExpandStacks(std::vector<Card>& OutCards) const
	{
		int Index = 0;
		for (int Cond = 0; Cond < 3; ++Cond)
		{
			for (int K = 0; K < Pool[Cond]; ++K, ++Index)
			{
				Card C;
				C.Kind = static_cast<uint8_t>(ECardKind::Regular);
				C.Suit = static_cast<uint8_t>((Index / 13) % 4);
				C.Rank = static_cast<uint8_t>(Index % 13 + 1);
				C.Back = 0;
				C.Condition = static_cast<uint8_t>(Cond);
				C.FaceUp = 1;
				OutCards.push_back(C);
			}
		}
	}

	// 溜まっているカードが52枚以上なら、状態のいい方から52枚で、帯付きセット (箱詰め機能があれば箱) を1つ払い出す
	bool ProcessorModel::BuildFromPool()
	{
		if (StackedTotal < SetCards) { return false; }
		int Need = SetCards;
		uint8_t Worst = 255;
		for (int Cond = 2; Cond >= 0 && Need > 0; --Cond)
		{
			const int Take = std::min(Pool[Cond], Need);
			if (Take <= 0) { continue; }
			Pool[Cond] -= Take;
			Need -= Take;
			Worst = std::min<uint8_t>(Worst, static_cast<uint8_t>(Cond));
		}
		StackedTotal -= SetCards;
		Card Item;
		Item.Kind = static_cast<uint8_t>(bBoxing ? ECardKind::Box : ECardKind::BandedSet);
		Item.Suit = 0;
		Item.Back = 0;
		Item.Condition = Worst;
		Item.FaceUp = 1;
		Out.push_back(Item);
		++Produced;
		return true;
	}

	void ProcessorModel::Step(float DeltaSeconds, float CardsPerSec)
	{
		if (Kind == EProcessor::SortBander)
		{
			SinceInput += DeltaSeconds;
			if (OutFull()) { return; }
			if (In.empty()) { Accum = 0.f; }
			else
			{
				Accum += std::max(0.f, CardsPerSec) * DeltaSeconds;
				int Budget = static_cast<int>(std::floor(Accum));
				Accum -= static_cast<float>(Budget);
				while (Budget > 0 && !In.empty())
				{
					const Card C = In.front();
					In.erase(In.begin());
					--Budget;
					if (C.IsJoker()) { Stuck.push_back(C); continue; }
					++Pool[std::min<int>(C.Condition, 2)];
					++StackedTotal;
				}
			}
			while (!OutFull() && BuildFromPool()) {}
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
