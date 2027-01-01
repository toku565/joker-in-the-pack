#include "../Source/JokerInThePack/Cards/JIPShellMaintenance.h"
#include "../Source/JokerInThePack/Cards/JIPCardToolClock.h"

// 境界と、性質テストで見つけた失敗の再現
static void TestEdges()
{
	const float Nan = std::numeric_limits<float>::quiet_NaN();
	PileConfig Config;
	Config.TotalCards = 0;
	PileModel P;
	P.Build(Config);
	std::vector<Card> Cards;
	EXPECT(P.RemainingCards() == 0 && P.Jokers().empty());
	EXPECT(P.TakeFromCell(0, INT_MAX, Cards) == 0);
	int X, Y;
	float Z, SX, SY;
	EXPECT(!P.WorldToCell(Nan, 0.f, X, Y));
	EXPECT(!P.WorldToCell(1.e30f, 0.f, X, Y));
	EXPECT(!P.SurfaceAt(0.f, Nan, Z, SX, SY));
	for (int I : { INT_MIN, -1, P.NumCells(), INT_MAX })
	{
		P.ReturnToCell(I, Card{});
		EXPECT(P.CellCount(I) == 0 && P.TakeFromCell(I, INT_MAX, Cards) == 0);
		Card Dummy;
		EXPECT(!P.SurfaceJoker(I, Dummy));
		EXPECT(!FindJoker(I));
	}
	EXPECT(P.RemainingCards() == 0);
	PileConfig Invalid;
	Invalid.CellsX = INT_MAX;
	P.Build(Invalid);
	EXPECT(P.RemainingCards() == 0);
	Invalid.CellsX = INT_MIN;
	P.Build(Invalid);
	EXPECT(P.RemainingCards() == 0);
	Config.TotalCards = 1;
	P.Build(Config);
	EXPECT(P.RemainingCards() == 1 && P.Jokers().size() == 1);
	Config.TotalCards = 10;
	P.Build(Config);
	EXPECT(P.RemainingCards() == 10 && P.Jokers().size() == 10);

	Config.TotalCards = 400000;
	P.Build(Config);
	if (P.Jokers().size() != 10) { EXPECT(false); return; }
	const int Cell = P.Jokers().front().Cell;
	P.ReturnToCell(Cell, C(3, 8));
	Card J;
	EXPECT(P.SurfaceJoker(Cell, J, 1) && J.JokerId == 1);
	EXPECT(P.RemainingCards() == Config.TotalCards);
	Cards.clear();
	EXPECT(P.TakeFromCell(Cell, 1, Cards) == 1 && Cards.front().Rank == 8);
	EXPECT(P.ReburyJoker(1, 42));
	EXPECT(P.RemainingCards() == Config.TotalCards);
	EXPECT(!P.ReburyJoker(1, 42));
	PileSnapshot Snap;
	P.ExportState(Snap);
	PileModel Fresh;
	Fresh.Build(Config);
	const auto ConfigCount = Fresh.CellCount(Cell);
	auto Bad = Snap;
	Bad.ReturnedCells.push_back(INT_MAX);
	Bad.ReturnedCards.emplace_back();
	EXPECT(!Fresh.ImportState(Bad) && Fresh.CellCount(Cell) == ConfigCount);
	Bad = Snap;
	Bad.Jokers[0].Cell = INT_MIN;
	EXPECT(!Fresh.ImportState(Bad));
	Bad = Snap;
	Bad.Jokers[0].Depth = INT64_MAX;
	EXPECT(!Fresh.ImportState(Bad));
	Bad = Snap;
	Bad.Jokers[0].Spawned = true;
	EXPECT(!Fresh.ImportState(Bad));
	Bad = Snap;
	Bad.Jokers[0].JokerId = Bad.Jokers[1].JokerId;
	EXPECT(!Fresh.ImportState(Bad));

	SkillTree Tree;
	Tree.SetLevel(static_cast<int>(ESkill::Pocket), INT_MIN);
	EXPECT(Tree.Level(ESkill::Pocket) == 0);
	Tree.SetLevel(static_cast<int>(ESkill::Pocket), INT_MAX);
	EXPECT(Tree.Level(ESkill::Pocket) == 5 && Tree.NextPrice(ESkill::Pocket) > 0);
	EXPECT(MachineCostCents(EMachine::Generator, INT_MAX, 0.f) > 0);
	EXPECT(MachineCostCents(EMachine::Generator, INT_MIN, 0.f) == 10000);
	EXPECT(ConveyorCostCents(Nan) == 0);
	EXPECT(DroneCapacity(INT_MIN) == 60 && DroneCapacity(INT_MAX) == 360);

	CardBin Bin(1);
	EXPECT(Bin.Add(Card{}) == 1);
	Bin.SetCapacity(INT_MIN);
	EXPECT(Bin.Room() == 0 && Bin.Add(Card{}) == 0 && Bin.Count() == 1);
	FuelTank Large(INT_MAX);
	EXPECT(Large.RoomCards() == INT_MAX);
	EXPECT(Large.Burn(INT_MAX) == INT_MAX && Large.RoomCards() == 0);

	SorterModel Sort;
	Sort.In.push_back(Card{});
	EXPECT(Sort.Step(Nan, 1.f) == 0 && Sort.Step(1.f, 1.f) == 1);
	ProcessorModel Band(EProcessor::SortBander);
	Band.Accept(Card{});
	Band.Step(1.e30f, 24.f);
	EXPECT(Band.StackTotal() == 1);

	std::vector<PowerNode> Nodes(2);
	Nodes[0].bGenerator = Nodes[0].bHasFuel = true;
	Nodes[0].CapKw = 10.f;
	Nodes[1].LoadKw = -1.f;
	EXPECT(SolvePower(Nodes).DrawKw[0] == 0.f);
	Nodes[1].LoadKw = Nan;
	EXPECT(SolvePower(Nodes).DrawKw[0] == 0.f);
	Nodes[1].LoadKw = 1.f;
	Nodes[0].CapKw = -1.f;
	EXPECT(SolvePower(Nodes).Factor[1] == 0.f);

	SaleModifiers Mods;
	Tree.SetLevel(static_cast<int>(ESkill::Haggler), 1);
	EXPECT(std::llround(10.0 * Tree.SellPrice()) == 11);
	Tree.SetLevel(static_cast<int>(ESkill::Haggler), 3);
	EXPECT(std::llround(50.0 * Tree.SellPrice()) == 58);
	EXPECT(std::llround(18630000.0 * ComputeBuffs({5}).AllIncome) == 20120400);
	for (int L = 0; L <= 5; ++L)
	{
		Tree.SetLevel(static_cast<int>(ESkill::Haggler), L);
		for (int Cents = 0; Cents <= 10000; ++Cents)
		{
			EXPECT(std::llround(Cents * Tree.SellPrice()) == (Cents * (100 + 5 * L) + 50) / 100);
		}
	}
	Mods.AllIncome = 1.05f;
	EXPECT(SellCards({Card{}}, 4, Mods).TotalCents == 11);
	Mods.AllIncome = Nan;
	EXPECT(SellCards({Card{}}, 4, Mods).TotalCents == 0);
	Mods = {};
	Mods.PackedSet = 1.15f;
	EXPECT(SellCards(std::vector<Card>(1000, MakeCard(4, 0, 1, 0, 2)), 4, Mods).TotalCents == 18630000);
}

// 選んだ3～5枚を全部使う役だけを調べる。A はまず 1 として並べる。
static EHand ExactHand(const std::vector<Card>& Cards, unsigned Mask)
{
	const int N = std::popcount(Mask);
	if (N < 3 || N > 5) { return EHand::None; }
	std::array<int, 5> R{};
	int K = 0, Suit = -1;
	bool Flush = true;
	for (size_t I = 0; I < Cards.size(); ++I)
	{
		if (!(Mask & (1u << I))) { continue; }
		const Card& V = Cards[I];
		if (!V.IsRegular() || V.Suit > 3 || !V.Rank || V.Rank > 13) { return EHand::None; }
		if (K == 0) { Suit = V.Suit; }
		Flush &= Suit == V.Suit;
		R[K++] = V.Rank;
	}
	std::sort(R.begin(), R.begin() + N);
	if (N == 3) { return R[0] == R[2] ? EHand::ThreeOfAKind : EHand::None; }
	if (N == 4)
	{
		if (R[0] == R[3]) { return EHand::FourOfAKind; }
		return R[0] == R[1] && R[2] == R[3] ? EHand::TwoPair : EHand::None;
	}
	const bool Royal = R == std::array<int, 5>{1, 10, 11, 12, 13};
	const bool Straight = Royal || (R[4] - R[0] == 4 && std::adjacent_find(R.begin(), R.end()) == R.end());
	if (Flush && Straight) { return Royal ? EHand::RoyalFlush : EHand::StraightFlush; }
	if (R[0] != R[4] && R[0] == R[1] && R[3] == R[4] && (R[2] == R[0] || R[2] == R[4])) { return EHand::FullHouse; }
	if (Flush) { return EHand::Flush; }
	return Straight ? EHand::Straight : EHand::None;
}

static void CheckHand(const std::vector<Card>& Cards)
{
	const HandResult Best = EvaluateBestHand(Cards);
	EHand Expected = EHand::None;
	for (unsigned M = 1; M < (1u << Cards.size()); ++M) { Expected = std::max(Expected, ExactHand(Cards, M)); }
	EXPECT(Best.Hand == Expected);
	unsigned Used = 0;
	for (int I : Best.Used)
	{
		if (I < 0 || static_cast<size_t>(I) >= Cards.size()) { EXPECT(false); return; }
		EXPECT(!(Used & (1u << I)));
		Used |= 1u << I;
	}
	EXPECT(ExactHand(Cards, Used) == Expected && (Expected != EHand::None || !Used));
}

static void RandomHands(std::mt19937& Rand)
{
	std::vector<Card> Cards;
	const int N = 3 + Iteration % 5;
	for (int I = 0; I < N; ++I)
	{
		const int Suit = Iteration % 7 == 0 ? 1 : static_cast<int>(Rand() % 4);
		const int Rank = 1 + static_cast<int>(Rand() % (Iteration % 3 == 0 ? 5 : 13));
		Card V = C(Suit, Rank);
		if (Rand() % 9 == 0) { V.Kind = static_cast<uint8_t>(1 + Rand() % 2); }
		if (I && Rand() % 9 == 0) { V = Cards.back(); }
		Cards.push_back(V);
	}
	CheckHand(Cards);
	CardStack Stack(N);
	StackResolve Result;
	for (const Card& V : Cards) { Result = Stack.Push(V, 1.5f); }
	EXPECT(Result.Resolved && Result.Hand == EvaluateBestHand(Cards).Hand);
	EXPECT(Result.ToHeld.size() + Stack.Cards().size() == Cards.size());
	EXPECT(Result.BonusCents == HandBonusCents(Result.Hand) * 3 / 2);
	if (Result.Hand != EHand::None)
	{
		StackResolve ResultReplay;
		CardStack Replay(static_cast<int>(Result.ToHeld.size()));
		for (const Card& V : Result.ToHeld) { EXPECT(V.HandPaid); ResultReplay = Replay.Push(V, 1.f); }
		EXPECT(ResultReplay.Hand == Result.Hand && ResultReplay.BonusCents == 0);
	}
}

static auto CardKey(const Card& V)
{
	return std::make_tuple(V.Kind, V.Suit, V.Rank, V.Back, V.Condition, V.JokerId, V.FaceUp, V.HandPaid);
}

// 戻した札を残したまま、同じセルで案内と納品を繰り返す。
static void TestJokerReturns()
{
	PileConfig Config;
	Config.CellsX = Config.CellsY = 1;
	Config.TotalCards = 1000;
	PileModel P;
	P.Build(Config);
	auto Resume = [&]()
	{
		PileSnapshot Snap;
		P.ExportState(Snap);
		P.Build(Config);
		EXPECT(P.ImportState(Snap));
	};

	std::vector<Card> Stack;
	EXPECT(P.TakeFromCell(0, 2, Stack) == 2);
	Card Other;
	EXPECT(P.SurfaceJoker(0, Other, 2) && Other.IsJoker() && Other.JokerId == 2);
	Stack.insert(Stack.begin() + 1, Other);
	for (const Card& V : Stack) { P.ReturnToCell(0, V); }
	Resume();

	for (int Round = 0; Round < 32; ++Round)
	{
		Card Guided;
		EXPECT(P.SurfaceJoker(0, Guided, 1) && Guided.IsJoker() && Guided.JokerId == 1);
		EXPECT(P.RemainingCards() == Config.TotalCards - 1 && P.CellCount(0) == P.RemainingCards());
		Resume();
		const PileModel Before = P;
		EXPECT(P.ReburyJoker(1, 42));
		EXPECT(!P.ReburyJoker(1, 42));
		Resume();
		EXPECT(P.RemainingCards() == Config.TotalCards && P.CellCount(0) == Config.TotalCards);
		for (const JokerSlot& Slot : P.Jokers())
		{
			if (Slot.JokerId != 1) { continue; }
			EXPECT(!Slot.Spawned && Slot.Cell == 0);
			Stack.push_back(Before.GenerateCard(0, Slot.Depth));
			EXPECT(!Stack.back().IsJoker());
		}
	}

	std::vector<Card> All;
	EXPECT(P.TakeFromCell(0, INT_MAX, All) == Config.TotalCards && P.RemainingCards() == 0);
	EXPECT(All.size() >= Stack.size() && std::equal(Stack.rbegin(), Stack.rend(), All.begin(),
		[](const Card& A, const Card& B) { return CardKey(A) == CardKey(B); }));
	std::set<int> Ids;
	for (const Card& V : All) { if (V.IsJoker()) { EXPECT(Ids.insert(V.JokerId).second); } }
	EXPECT(Ids.size() == 10);
	Resume();
	EXPECT(!P.ReburyJoker(1, 42) && P.RemainingCards() == 0);
}

static void RandomPile(std::mt19937& Rand)
{
	PileConfig Config;
	Config.Seed = Rand();
	Config.CellsX = Config.CellsY = 12;
	Config.TotalCards = 1000 + Rand() % 15000;
	Config.ReposeSlope = 0.02f;
	PileModel A, B;
	A.Build(Config);
	B.Build(Config);
	EXPECT(A.Jokers().size() == 10);
	std::vector<Card> Held;
	std::set<int> Found;
	auto Receive = [&](const Card& V)
	{
		if (V.IsJoker()) { EXPECT(V.JokerId >= 1 && V.JokerId <= 10 && Found.insert(V.JokerId).second); }
		else { Held.push_back(V); }
	};
	auto Take = [&](int Cell, int Count)
	{
		std::vector<Card> Left, Right;
		const auto Expected = std::min<int64_t>(A.CellCount(Cell), Count);
		EXPECT(A.TakeFromCell(Cell, Count, Left) == Expected);
		EXPECT(B.TakeFromCell(Cell, Count, Right) == Expected);
		EXPECT(std::equal(Left.begin(), Left.end(), Right.begin(), Right.end(),
			[](const Card& U, const Card& V) { return CardKey(U) == CardKey(V); }));
		for (const Card& V : Left) { Receive(V); }
	};
	for (int Step = 0; Step < 180; ++Step)
	{
		const int Cell = static_cast<int>(Rand() % A.NumCells());
		const int Op = static_cast<int>(Rand() % 10);
		if (Op < 3 && !Held.empty())
		{
			A.ReturnToCell(Cell, Held.back());
			B.ReturnToCell(Cell, Held.back());
			Held.pop_back();
		}
		else if (Op == 3)
		{
			Card L, R;
			const bool Ok = A.SurfaceJoker(Cell, L, 1);
			EXPECT(Ok == B.SurfaceJoker(Cell, R, 1));
			if (Ok) { EXPECT(L.IsJoker() && CardKey(L) == CardKey(R)); Receive(L); }
		}
		else if (Op == 4 && !Found.empty())
		{
			const int Id = *Found.begin();
			const auto Seed = Rand();
			const bool Ok = A.ReburyJoker(Id, Seed);
			EXPECT(Ok == B.ReburyJoker(Id, Seed));
			if (Ok) { Found.erase(Id); }
		}
		else if (Op == 5 && Step < 90)
		{
			std::vector<SpilledCard> L, R;
			std::vector<int> LowL, LowR;
			const int Limit = static_cast<int>(Rand() % 80);
			const int Moves = A.Relax(Limit, 4, L, LowL);
			EXPECT(B.Relax(Limit, 4, R, LowR) == Moves && Moves <= Limit && L.size() == R.size() && LowL == LowR);
			for (size_t I = 0; I < L.size(); ++I)
			{
				EXPECT(I < R.size() && CardKey(L[I].C) == CardKey(R[I].C));
				Receive(L[I].C);
			}
		}
		else { Take(Cell, static_cast<int>(Rand() % 150)); }
		if (Step == 90)
		{
			// 崩れ待ちの順序はセーブ対象外。復元後は同じセルを指定して掘る
			PileSnapshot Snap;
			A.ExportState(Snap);
			B.Build(Config);
			EXPECT(B.ImportState(Snap));
		}
		EXPECT(A.RemainingCards() == B.RemainingCards());
		EXPECT(A.RemainingCards() + static_cast<int64_t>(Held.size() + Found.size()) == Config.TotalCards);
	}
	for (int Cell = 0; Cell < A.NumCells(); ++Cell) { Take(Cell, INT_MAX); }
	EXPECT(A.RemainingCards() == 0 && B.RemainingCards() == 0);
	EXPECT(Found.size() == 10 && static_cast<int64_t>(Held.size()) == Config.TotalCards - 10);
}

static void TestSizes()
{
	for (int I = 0; I < 4; ++I)
	{
		for (int64_t Size : { 1000LL, 2000000LL, 20000000LL, 200000000LL, INT64_MAX })
		{
			RunSetup Setup;
			Setup.Difficulty = static_cast<EDifficulty>(I);
			Setup.TotalCards = Size;
			const auto Config = MakePileConfig(Setup);
			EXPECT(Setup.Ranked == (Size >= 2000000 && Size <= 200000000));
			PileModel P;
			P.Build(Config);
			int64_t Sum = 0;
			for (int Cell = 0; Cell < P.NumCells(); ++Cell) { Sum += P.CellCount(Cell); }
			EXPECT(Sum == std::min(Size, MaxCardsSlider) && Sum == P.RemainingCards());
			EXPECT(P.Jokers().size() == 10);
			std::set<int> Seen;
			for (const JokerSlot& Slot : P.Jokers())
			{
				if (Slot.Spawned) { continue; }
				std::vector<Card> Dug;
				P.TakeFromCell(Slot.Cell, INT_MAX, Dug);
				for (const Card& V : Dug)
				{
					EXPECT(V.Back < Config.NumBacks && V.Condition == 0);
					if (V.IsJoker()) { EXPECT(Seen.insert(V.JokerId).second); }
				}
			}
			EXPECT(Seen.size() == 10);
		}
	}
}

static void RandomPower(std::mt19937& Rand)
{
	std::vector<PowerNode> Nodes(1 + Rand() % 30);
	for (PowerNode& Node : Nodes)
	{
		Node.X = static_cast<float>(Rand() % 6000);
		Node.Y = static_cast<float>(Rand() % 6000);
		Node.bGenerator = Rand() % 4 == 0;
		Node.bHasFuel = Rand() % 3 != 0;
		if (Node.bGenerator) { Node.CapKw = static_cast<float>(Rand() % 20); }
		else
		{
			const auto Load = Rand() % 24;
			Node.bEnabled = Load != 0;   // 0 は OFF、12 は ON で待機
			Node.LoadKw = static_cast<float>(Load % 12);
		}
	}
	const auto A = SolvePower(Nodes);
	std::reverse(Nodes.begin(), Nodes.end());
	const auto B = SolvePower(Nodes);
	std::reverse(Nodes.begin(), Nodes.end());
	double Draw = 0, Used = 0;
	for (size_t I = 0; I < Nodes.size(); ++I)
	{
		const PowerNode& V = Nodes[I];
		const size_t J = Nodes.size() - I - 1;
		EXPECT(A.Connected[I] == B.Connected[J] && A.Factor[I] == B.Factor[J] && A.DrawKw[I] == B.DrawKw[J]);
		EXPECT(A.Factor[I] >= 0 && A.Factor[I] <= 1 && A.DrawKw[I] >= 0 && A.DrawKw[I] <= V.CapKw);
		bool Near = false;
		for (const auto& W : Nodes)
		{
			if (V.bGenerator == W.bGenerator || !(V.bGenerator ? V : W).bHasFuel) { continue; }
			if (std::hypot(double(V.X) - W.X, double(V.Y) - W.Y) <= 1500.0) { Near = true; }
		}
		EXPECT(A.Connected[I] == (Near && !V.bGenerator));
		if (!Near) { EXPECT(A.Factor[I] == 0 && A.DrawKw[I] == 0); }
		Draw += A.DrawKw[I];
		Used += V.LoadKw * A.Factor[I];
	}
	EXPECT(std::fabs(Used - Draw) < 1.e-4);
	// 各グループを別途たどり、余力が他のグループへ流れていないか調べる
	for (size_t I = 0; I < Nodes.size(); ++I)
	{
		if (!A.Connected[I] || !Nodes[I].bEnabled) { continue; }
		std::set<size_t> Group{ I };
		std::vector<size_t> Work{ I };
		double Supply = 0, Demand = 0;
		while (!Work.empty())
		{
			const auto& V = Nodes[Work.back()];
			Work.pop_back();
			Supply += V.CapKw;
			Demand += V.LoadKw;
			for (size_t J = 0; J < Nodes.size(); ++J)
			{
				const auto& W = Nodes[J];
				if (!W.bEnabled || V.bGenerator == W.bGenerator || !(V.bGenerator ? V : W).bHasFuel) { continue; }
				if (std::hypot(double(V.X) - W.X, double(V.Y) - W.Y) <= 1500.0 && Group.insert(J).second) { Work.push_back(J); }
			}
		}
		EXPECT(std::fabs(A.Factor[I] - (Demand > Supply ? Supply / Demand : 1.0)) < 1.e-6);
	}
}

static void RandomSales(std::mt19937& Rand)
{
	const int Count = static_cast<int>(Rand() % 500);
	const int Cond = static_cast<int>(Rand() % 3);
	const int Backs = 1 + static_cast<int>(Rand() % 4);
	std::vector<Card> Bag;
	for (int I = 0; I < Count; ++I) { Bag.push_back(C(I % 4, 1 + I % 13, I % Backs, Cond)); }
	int Same = 0;
	for (int B = 0; B < Backs; ++B) { Same += (Count / Backs + (B < Count % Backs ? 1 : 0)) / 52; }
	const int Mixed = Count / 52 - Same;
	const int Quality[] = { 1, 10, 15 };
	int64_t Base = (Same * 1200 + Mixed * 600 + Count % 52 * 10) * Quality[Cond];
	for (int I = 0; I < Count % 19; ++I)
	{
		const bool Box = Rand() % 2 != 0;
		Bag.push_back(MakeCard(Box ? 4 : 3, 0, 1, 0, static_cast<uint8_t>(Cond)));
		Base += (Box ? 1080 : 780) * Quality[Cond] * 115 / 100;
	}
	const int Income = Rand() % 2 ? 108 : 100 + 5 * static_cast<int>(Rand() % 6);
	SaleModifiers Mods;
	Mods.AllIncome = static_cast<float>(Income) / 100.f;
	Mods.PackedSet = 1.15f;
	const auto Result = SellCards(Bag, Backs, Mods);
	EXPECT(Result.TotalCents == (Base * Income + 50) / 100);
	EXPECT(Result.SameBackSets == Same && Result.MixedSets == Mixed && Result.LooseCards == Count % 52);
}

static void RandomProcessing(std::mt19937& Rand)
{
	const int Count = static_cast<int>(Rand() % 900);
	std::vector<Card> Src;
	for (int I = 0; I < Count; ++I)
	{
		const int Cond = static_cast<int>(Rand() % 3);
		Src.push_back(C(I % 4, 1 + I % 13, I % 4, Cond));
	}
	Src.push_back(MakeCard(1, 0, 1, 0, 0, 7));
	Src.push_back(MakeCard(2, 0, 1, 0, 0, 1));
	std::shuffle(Src.begin(), Src.end(), Rand);
	const auto Original = Src;
	SorterModel Sort;
	EXPECT(Sort.DepositFrom(Src) == Count + 2 && Src.empty());
	while (Sort.InputCount() && !Failures) { EXPECT(Sort.Step(1.f, SorterCardsPerSec(static_cast<int>(Rand() % 11))) > 0); }
	Card J;
	EXPECT(Sort.TakeJoker(J) && J.JokerId == 7 && Sort.StuckJokers() == 0);
	EXPECT(std::is_sorted(Sort.Out.begin(), Sort.Out.end(), SortedBefore));
	EXPECT(SellCards(Sort.Out, 4, {}).TotalCents == SellCards(Original, 4, {}).TotalCents);
	ProcessorModel Band(EProcessor::SortBander), Packer(EProcessor::Packer);
	const bool Boxing = Rand() % 2 == 0;
	Band.SetBoxing(Boxing);
	EXPECT(Band.Accept(J));
	Band.Step(1.f, 4.f);
	EXPECT(Band.TakeJoker(J) && J.JokerId == 7);
	int Worst = 2, N = 0, Fake = 0, Sets = 0;
	int64_t BoxPrice = 0;
	std::vector<Card> Items;
	for (const Card& V : Sort.Out)
	{
		EXPECT(Band.Accept(V));
		Band.Step(0.25f, 4.f);
		if (V.IsRegular()) { Worst = std::min<int>(Worst, V.Condition); ++N; }
		Card Item;
		if (V.IsFakeJoker()) { EXPECT(Band.TakeOutput(Item) && Item.IsFakeJoker()); ++Fake; }
		else if (N == 52)
		{
			EXPECT(Band.TakeOutput(Item) && Item.Condition == Worst);
			EXPECT(Boxing ? Item.IsBox() : Item.IsBandedSet());
			const int Quality[] = {1, 10, 15};
			Items.push_back(Item);
			BoxPrice += 1080 * Quality[Worst];
			EXPECT(Packer.Accept(Item));
			Packer.Step(2.f);
			++Sets;
			Worst = 2;
			N = 0;
		}
		EXPECT(Band.StackTotal() == N && !Band.OutputCount());
	}
	std::vector<Card> Loose;
	Band.ExpandStacks(Loose);
	EXPECT(Loose.size() == static_cast<size_t>(N) && Fake == 1 && Sets == Count / 52);
	EXPECT(SellCards(Items, 4, {}).TotalCents == (Boxing ? BoxPrice : BoxPrice / 1080 * 780));
	EXPECT(SellCards(Packer.Out, 4, {}).TotalCents == BoxPrice);
	for (const Card& Box : Packer.Out) { EXPECT(Box.IsBox()); ExpandItem(Box, Loose); }
	EXPECT(Loose.size() == static_cast<size_t>(Count));
}

static void CheckSkills()
{
	// ESkill 順。コンベア単独の価格は Core の定義（ゲームでは自動開放）
	constexpr int Dollars[] = { 25, 2000, 50, 500, 100, 2000, 50000, 25, 50, 100, 100, 500, 2500, 8250, 25000,
		25, 200, 25, 200, 0, 125000, 5000, 40, 50, 25, 5000, 125000, 10, 60, 200, 300, 30, 75, 100, 300, 25000 };
	constexpr int Max[] = { 5,1,1,5,1,5,1, 1,1,5,5,1,5,5,5, 1,5,1,10,0,1,1, 5,5,5,1,1, 1,1,1,1,3,3,3,3,3 };
	constexpr int Growth[] = { 50,10,10,18,10,18,10, 10,10,18,18,10,16,16,16, 10,18,10,16,10,10,10, 18,22,20,10,10,
		10,10,10,10,30,30,30,30,50 };
	static_assert(std::size(Dollars) == NumSkills && std::size(Max) == NumSkills && std::size(Growth) == NumSkills);
	for (int I = 0; I < NumSkills; ++I)
	{
		SkillTree Tree;
		const auto Id = static_cast<ESkill>(I);
		const auto& Def = GetSkill(Id);
		if (!Max[I]) { EXPECT(Tree.Buy(Id, INT64_MAX) == -1); continue; }
		EXPECT(Def.MaxLevel == Max[I]);
		if (Def.Requires != ESkill::None)
		{
			const int Req = static_cast<int>(Def.Requires);
			Tree.SetLevel(Req, Def.RequiresLevel - 1);
			EXPECT(Tree.Buy(Id, INT64_MAX) == -1 && !Tree.Has(Id));
			Tree.SetLevel(Req, Def.RequiresLevel);
		}
		int64_t Num = Dollars[I], Den = 1;
		for (int L = 0; L < Max[I]; ++L)
		{
			const int64_t Price = ((Num + Den / 2) / Den) * 100;
			EXPECT(Tree.NextPrice(Id) == Price && Price > 0);
			EXPECT(Tree.Buy(Id, INT64_MIN) == -1 && Tree.Buy(Id, Price - 1) == -1 && Tree.Level(Id) == L);
			EXPECT(Tree.Buy(Id, Price) == Price && Tree.Level(Id) == L + 1);
			Num *= Growth[I];
			Den *= 10;
		}
		EXPECT(Tree.Buy(Id, INT64_MAX) == -1 && Tree.Level(Id) == Max[I]);
	}
	SkillTree Tree;
	for (const auto Id : { ESkill::None, ESkill::Count })
	{
		EXPECT(Tree.NextPrice(Id) == 0 && Tree.Buy(Id, INT64_MAX) == -1 && !Tree.Has(Id));
		SetJapanese(true);
		EXPECT(!*SkillName(Id) && !*SkillDesc(Id));
		SetJapanese(false);
	}
	EXPECT(GetMachineDef(EMachine::Count).Id == EMachine::Count);
}

static void TestBatches()
{
	// 同じ104枚を1回で処理しても、52枚ずつ処理しても同じセットになる
	ProcessorModel Both(EProcessor::SortBander), Split(EProcessor::SortBander);
	for (int I = 0; I < 104; ++I)
	{
		const Card V = C(0, 1, 0, I % 2 ? 0 : 2);
		Both.Accept(V);
		Split.Accept(V);
		if (I % 52 == 51) { Split.Step(52.f, 1.f); }
	}
	Both.Step(104.f, 1.f);
	EXPECT(Both.OutputCount() == 2 && Split.OutputCount() == 2);
	EXPECT(SellCards(Both.Out, 4, {}).TotalCents == SellCards(Split.Out, 4, {}).TotalCents);

	ProcessorModel Full(EProcessor::SortBander);
	for (int I = 1; I < ProcessorOutputItems; ++I) { Full.Accept(MakeCard(2, 0, 1, 0)); }
	for (int I = 0; I < 104; ++I) { Full.Accept(Card{}); }
	Full.Step(104.f, 1.f);
	Card Item;
	EXPECT(Full.OutputCount() == ProcessorOutputItems && Full.TakeOutput(Item));
	EXPECT(Full.HasWork());
	Full.Step(104.f, 1.f);
	EXPECT(Full.ProducedCount() == 2);

	// 上限の手前で整数化し、残った小数は次へ繰り越す
	SorterModel Sort;
	Sort.In.push_back(Card{});
	Sort.Step(1000.5f, 1.f);
	Sort.In.push_back(Card{});
	EXPECT(Sort.Step(0.5f, 1.f) == 1);
}

static void TestCatalog()
{
	constexpr int Dollars[] = {100, 10, 150, 1200, 200, 800, 1500};
	constexpr float Kw[] = {0, 0, 4, 5, 6, 8, 8};
	static_assert(std::size(Dollars) == NumBuildable && std::size(Kw) == NumBuildable);
	for (int I = 0; I < NumBuildable; ++I)
	{
		const auto Id = BuildOrder[I];
		EXPECT(GetMachineDef(Id).Id == Id && GetMachineDef(Id).LoadKw == Kw[I]);
		EXPECT(MachineCostCents(Id, 0, 100.f) == Dollars[I] * 100);
		EXPECT(MachineCostGrowth(Id) == (Id == EMachine::Conveyor ? 1.0 : 1.15));
	}
	EXPECT(MachineCostCents(EMachine::Collector, 10, 0.f) == 60700);
	static_assert(GeneratorOutputKw == 10.f && PowerRadiusCm == 1500.f);
	EXPECT(DroneCardsPerSec(0) == 60.f && DroneCardsPerSec(5) == 235.f);
	static_assert(CollectorBinCapacity == 600 && SorterBoxCapacity == 1000);
	constexpr float Power[] = {0.f, 0.6f, 1.f, 1.6f, 2.5f, 4.f};
	constexpr float Radius[] = {0.f, 22.f, 28.f, 35.f, 44.f, 56.f};
	SkillTree T;
	for (int L = 0; L <= 5; ++L)
	{
		T.SetLevel(static_cast<int>(ESkill::LeafBlower), L);
		EXPECT(T.BlowerPower() == Power[L] && T.BlowerRadius() == Radius[L]);
	}
	PileModel P;
	PileConfig Config;
	P.Build(Config);
	EXPECT(P.Config().FakeJokerRate == 1.f / 3000.f);
	int Fakes = 0;
	std::set<int> Types;
	for (int Depth = 0; Depth < 300000; ++Depth)
	{
		const Card V = P.GenerateCard(0, Depth);
		if (V.IsFakeJoker()) { ++Fakes; Types.insert(V.JokerId); }
	}
	EXPECT(Types == std::set<int>({1, 2, 3}) && Fakes > 50 && Fakes < 150);
}

// セルの中央は過密だが、端の穴を覆うのは最後の1枚だけとする。
static void TestShellConvergence()
{
	PileConfig Config;
	Config.CellsX = Config.CellsY = 1;
	Config.TotalCards = 1000;
	Config.NumJokers = 0;
	PileModel P;
	P.Build(Config);
	std::vector<Card> Draw;
	std::vector<int> Dirty;
	P.ConsumeDirtyCells(Dirty);
	auto Seen = P.CellCount(0);
	auto Changed = [&]()
	{
		P.ConsumeDirtyCells(Dirty);
		EXPECT(Dirty.size() == 1 && Dirty[0] == 0);
		return ShellMaintenance::HeightChanged(Seen, P.CellCount(0));
	};

	// 同じセルの10個の穴で1.5秒の待ちが0.15秒ずつずれて切れる。
	// 失敗の dirty を次の補充へ渡すと、隣の穴が毎回試行をつなぐ。
	for (bool Legacy : { true, false })
	{
		int Next[10];
		for (int I = 0; I < 10; ++I) { Next[I] = I; }
		bool Pending = true;
		int Attempts = 0;
		for (int Step = 0; Step < 1000 && Pending; ++Step)
		{
			Pending = false;
			for (int& Due : Next)
			{
				if (Due > Step) { continue; }
				Draw.clear();
				EXPECT(P.TakeFromCell(0, 1, Draw) == 1);
				P.ReturnToCell(0, Draw.back());
				Due = Step + 10;
				++Attempts;
				const bool HeightMoved = Changed();
				EXPECT(!HeightMoved);
				Pending = Pending || Legacy || HeightMoved;
			}
		}
		EXPECT(Attempts == (Legacy ? 1000 : 1));
	}

	// 毎回間引く旧方式では毎回置き直す。新方式では実際に向きが変わるまで1回。
	for (bool Legacy : { true, false })
	{
		ShellMaintenance Work;
		std::uint64_t Id = 1;
		Draw.clear();
		EXPECT(P.TakeFromCell(0, 1, Draw) == 1);
		EXPECT(Changed());
		int Replaced = 0;
		for (int Step = 0; Step < 1000; ++Step)
		{
			if (Step == 500) { Work.RequestSweep(); }
			if (!Legacy && (!Work.BeginSweep(Id, false) || !Work.Eligible(Id))) { continue; }
			P.ReturnToCell(0, Draw.back());
			EXPECT(Changed());
			Draw.clear();
			EXPECT(P.TakeFromCell(0, 1, Draw) == 1);
			EXPECT(Changed());
			++Id;
			++Replaced;
		}
		EXPECT(Replaced == (Legacy ? 1000 : 2));
		P.ReturnToCell(0, Draw.back());
		EXPECT(Changed() && P.RemainingCards() == Config.TotalCards);
	}

	ShellMaintenance Work;
	EXPECT(Work.BeginSweep(4001, false));
	Work.More = true;
	EXPECT(Work.BeginSweep(8001, false));
	EXPECT(Work.Eligible(4001) && !Work.Eligible(4002));
	EXPECT(!Work.BeginSweep(8001, false));
	EXPECT(Work.BeginSweep(8001, true) && !Work.CanExpand);
	EXPECT(!Work.BeginSweep(8001, false) && !Work.CanExpand);
	Work.RequestSweep();
	EXPECT(Work.CanExpand && Work.BeginSweep(8002, false) && Work.Eligible(8002));
}

static void TestCardMaintenance()
{
	// 走査の途中で上限を戻した場合と、バッチ内で上限に達した場合。
	EXPECT(ShellMaintenance::CanThinCell(30, 40, 20, 105, 4, 100));
	EXPECT(!ShellMaintenance::CanThinCell(30, 40, 20, 105, 4, 110));
	EXPECT(!ShellMaintenance::CanThinCell(30, 40, 20, 105, 5, 100));
	EXPECT(!ShellMaintenance::CanThinCell(20, 40, 20, 105, 0, 100));
	EXPECT(ShellMaintenance::CanThinCell(41, 40, 20, 105, 5, 110));

	// 途中の追加・削除で末尾の札が未走査の枠や走査済みの枠へ移る。
	std::mt19937 Rand(20270101);
	SweepOrder Order;
	for (int Run = 1; Run <= 128; ++Run)
	{
		Order.Begin(Run);
		std::vector<int> Live(Run);
		std::iota(Live.begin(), Live.end(), 0);
		int Next = Run;
		for (int Step = 0; Step < 256; ++Step)
		{
			if (Live.empty() || Rand() % 3 == 0) { Live.push_back(Next++); }
			else
			{
				const int Last = static_cast<int>(Live.size()) - 1;
				const int Removed = static_cast<int>(Rand() % Live.size());
				Order.RemoveSwap(Removed, Last);
				Live[Removed] = Live.back();
				Live.pop_back();
			}
			int Remaining = 0;
			for (int I = 0; I < static_cast<int>(Live.size()); ++I)
			{
				EXPECT(Order.RankOf(I) == (Live[I] < Run ? Live[I] : -1));
				if (Live[I] < Run) { ++Remaining; }
			}
			for (int Rank = 0; Rank < Order.Size(); ++Rank)
			{
				const int I = Order.Index(Rank);
				if (I < 0) { continue; }
				EXPECT(I < static_cast<int>(Live.size()) && Live[I] == Rank);
				--Remaining;
			}
			EXPECT(Remaining == 0);
		}
	}

	// 戻した枚数のキャッシュは再開・取り切り後も積み直した枚数と一致する。
	PileConfig Config;
	Config.TotalCards = 0;
	Config.CellsX = Config.CellsY = 4;
	PileModel P;
	P.Build(Config);
	std::vector<Card> Draw;
	for (int I = 0; I < 80; ++I) { P.ReturnToCell(5, C(1, 2)); }
	PileSnapshot Saved;
	P.ExportState(Saved);
	EXPECT(P.TakeFromCell(5, 40, Draw) == 40 && P.CellCount(5) == 40);
	EXPECT(P.ImportState(Saved) && P.CellCount(5) == 80);
	EXPECT(P.SurfaceVertexZ(5) == Config.FloorZ + 2.f);
	EXPECT(P.TakeFromCell(5, 81, Draw) == 80 && P.CellCount(5) == 0);
	EXPECT(P.SurfaceVertexZ(5) == Config.FloorZ - PileModel::EmptyCellDrop);
	P.Build(Config);
	EXPECT(P.CellCount(5) == 0);

	// 水平札から長辺方向に6cm、高さ2.5cm、傾き30度。水平面だけで分離できる。
	for (bool Under : { false, true })
	{
		const float Nz = std::cos(0.52359878f);
		const float Other = 2.5f * Nz - 3.f;
		float Gap = 0.f;
		EXPECT(CornerClearance(2.5f, Other, 2.44f, 2.44f, 1.f, Nz, Under, &Gap) == 0.f && Gap == 0.f);
		EXPECT(CornerClearance(0.24f, 0.f, 0.24f, 0.24f, 1.f, 1.f, Under) == 0.f);
		EXPECT(CornerClearance(-Other, -2.5f, 2.44f, 2.44f, Nz, 1.f, Under) == 0.f);
		const float Move = CornerClearance(0.1f, -0.2f, 0.5f, 0.4f, 1.f, Nz, Under);
		EXPECT(Under ? Move <= -0.6f : Move >= 0.6f);
		EXPECT(CornerClearance(-0.2f, 0.1f, 0.4f, 0.5f, Nz, 1.f, Under) == Move);
	}

	// 傾いた2枚の断面。厚みを含め分離する組と、実際に交わる組を分ける。
	int Pairs = 0, Close = 0;
	for (int Degree = -10; Degree <= 10; ++Degree)
	{
		const float Angle = static_cast<float>(Degree) * 0.01745329252f;
		const float Sine = std::sin(Angle), Cosine = std::cos(Angle);
		const float Ext = 4.4f * std::abs(Sine);
		for (int X = -12; X <= 12; ++X)
		{
			for (int Z = 5; Z <= 30; ++Z)
			{
				const float Height = 0.05f * static_cast<float>(Z);
				const float Other = Height * Cosine - 0.5f * static_cast<float>(X) * Sine;
				float Gap = 0.f;
				const float Lift = CornerClearance(Height, Other, Ext + 0.24f, Ext + 0.24f, 1.f, Cosine, false, &Gap);
				if (Height >= Ext + 0.24f || std::abs(Other) >= Ext + 0.24f) { EXPECT(Lift == 0.f); }
				else { EXPECT(Height + Lift - Ext > 0.2f && Other + Cosine * Lift - Ext > 0.2f); }
				if (Height - Ext < 0.24f) { continue; }
				++Pairs;
				if (Other - Ext <= 0.2f) { ++Close; }
				EXPECT(Height + Gap - Ext > 0.2f && Other + Cosine * Gap - Ext > 0.2f);
			}
		}
	}
	EXPECT(Pairs == 9300 && Close == 1234);
}

static void TestCardToolClock()
{
	// 装置・手持ちの順序と毎刻みの位置を60Hzの基準と照合する。
	for (int Mode = 0; Mode < 4; ++Mode)
	{
		const bool Machine = (Mode & 1) != 0, Hand = (Mode & 2) != 0;
		std::vector<float> Positions;
		float X = 0.f, V = 0.f;
		for (int I = 0; I < 300; ++I)
		{
			if (Machine) { V += (100.f - V) * 0.35f; }
			if (Hand) { V += (60.f - V) * 0.35f; }
			X += V * MachineStepSeconds;
			Positions.push_back(X);
		}
		for (int Fps : { 30, 40, 60, 144, 0 })
		{
			CardToolClock Clock;
			int Stage = 0;
			size_t Done = 0;
			X = V = 0.f;
			auto Frame = [&](float Dt)
			{
				Clock.Advance(Dt, [&]()
				{
					EXPECT(Stage == 0 && Clock.Number() == Done + 1);
					Stage = 1;
					if (Machine) { V += (100.f - V) * 0.35f; }
				}, [&]()
				{
					EXPECT(Stage == 1 && Clock.Number() == Done + 1);
					Stage = 2;
					if (Hand) { V += (60.f - V) * 0.35f; }
				}, [&]()
				{
					EXPECT(Stage == 2 && Clock.Number() == Done + 1);
					Stage = 0;
					X += V * MachineStepSeconds;
					EXPECT(Done < Positions.size() && std::abs(X - Positions[Done]) < 0.001f);
					++Done;
				});
				EXPECT(Stage == 0 && Clock.Number() == Done);
			};
			if (Fps == 0)
			{
				for (int I = 0; I < 50; ++I)
				{
					for (float Dt : { 0.005f, 0.025f, 0.012f, 0.008f, 0.05f }) { Frame(Dt); }
				}
			}
			else
			{
				for (int I = 1; I <= Fps * 5; ++I)
				{
					Frame(1.f / static_cast<float>(Fps));
					if (Fps == 40) { EXPECT(Done == static_cast<size_t>(3 * I / 2)); }
				}
			}
			EXPECT(Done == 300);
		}
	}
	CardToolClock Slow;
	auto Idle = [](){};
	// 120fpsで短押しして離し、次の長いフレームの最初の刻みだけ使う。
	CardToolClock Tap;
	int Used = 0;
	auto Use = [&]() { ++Used; };
	EXPECT(Tap.Advance(1.f / 120.f, Idle, Use, Idle) == 0 && Used == 0);
	EXPECT(Tap.Advance(0.125f, Idle, Use, Idle, true) == 8 && Used == 1);
	EXPECT(Tap.Advance(0.05f, Idle, Use, Idle) == 3 && Used == 4);
	int Ms = 0;
	for (int I = 1; I <= 120; ++I)
	{
		Ms += Tap.BlowerMilliseconds(1);
		EXPECT(Ms == I * 1000 / MachineStepsPerSecond);
	}
	EXPECT(Ms == 2000);
	Slow.Advance(0.025f, Idle, Idle, Idle);
	Slow.Advance(10.f, Idle, Idle, Idle);
	EXPECT(Slow.Number() == 1 + MaxMachineSteps);
	Slow.Advance(0.f, Idle, Idle, Idle);
	Slow.Advance(0.025f, Idle, Idle, Idle);
	EXPECT(Slow.Number() == 3 + MaxMachineSteps);
}

static void TestProperties(bool Long)
{
	TestEdges();
	TestJokerReturns();
	TestShellConvergence();
	TestCardMaintenance();
	TestCardToolClock();
	TestSizes();
	CheckSkills();
	TestBatches();
	TestCatalog();
	constexpr int Bonuses[] = {0, 100, 200, 300, 400, 600, 1000, 2500, 5000};
	for (int I = 0; I <= static_cast<int>(EHand::RoyalFlush); ++I) { EXPECT(HandBonusCents(static_cast<EHand>(I)) == Bonuses[I]); }
	const auto Buffs = ComputeBuffs({3, 4, 5, 6, 7});
	EXPECT(Buffs.HeldCapacity == 1.5f && Buffs.PickRange == 1.25f && Buffs.AllIncome == 1.08);
	EXPECT(Buffs.HandBonus == 1.5f && Buffs.PackedSetPrice == 1.15f);
	CheckHand({});
	CheckHand({ C(0, 1), C(0, 2), C(0, 3), C(0, 4), C(0, 5), C(0, 5), MakeCard(1, 0, 1, 0) });
	CheckHand({ C(0, 1), C(0, 10), C(0, 11), C(0, 12), C(0, 13), C(255, 255) });
	const int Runs = Long ? 100 : 4;
	for (int Run = 0; Run < Runs && !Failures; ++Run)
	{
		TestSeed = 0x51a70000u + Run;
		std::mt19937 Rand(TestSeed);
		for (Iteration = 0; Iteration < 5000 && !Failures; ++Iteration)
		{
			RandomHands(Rand);
			if (Iteration % 5 == 0) { RandomPower(Rand); }
			if (Iteration % 10 == 0) { RandomSales(Rand); }
			if (Iteration % 100 == 0) { RandomProcessing(Rand); }
			if (Iteration % 500 == 0) { RandomPile(Rand); }
		}
	}
	if (!Failures) { std::printf("  properties: %d seeds, %d hands, %d piles\n", Runs, Runs * 5000, Runs * 10); }
}
