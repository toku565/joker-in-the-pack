// UEなしで旧60fpsと固定刻みを比較。3mの直結と、短い継ぎ目を含むライン
static int MeasureLine(int Level, int Fps, bool Legacy, bool Chain, bool Reverse, float Buff = 1.f)
{
	const float Speed = ConveyorSpeedCm(Level) * Buff;
	const int N = Chain ? 3 : 1;
	const float Travel[] = { 280.f, 40.f, 119.f };
	std::vector<BeltItem> Belts[3];
	BeltFeed Feed;
	MachineClock Clock;
	int Count = 0, Step = 0;
	auto Tick = [&]()
	{
		++Step;
		if (Legacy)
		{
			auto& Line = Belts[0];
			for (size_t I = 0; I < Line.size(); ++I)
			{
				const float Limit = I == 0 ? 280.f : Line[I - 1].S - 9.5f;
				Line[I].S = std::min(Line[I].S + Speed * (1.f / 60.f), Limit);
			}
			if (!Line.empty() && Line.front().S >= 280.f - 0.01f)
			{
				Line.erase(Line.begin());
				if (Step > 600) { ++Count; }
			}
			if (Line.size() < 30 && (Line.empty() || Line.back().S >= 12.f)) { Line.push_back({}); }
			return;
		}
		for (int I = 0; I < N; ++I) { AdvanceBelt(Belts[I], Travel[I], Speed); }
		for (int K = 0; K < N; ++K)
		{
			const int I = Reverse ? N - 1 - K : K;
			auto& Line = Belts[I];
			if (Line.empty() || !AtBeltEnd(Line.front(), Travel[I])) { continue; }
			if (I + 1 == N)
			{
				if (Step > 600) { ++Count; }
			}
			else
			{
				if (!CanEnterBelt(Belts[I+1], Travel[I+1], Line.front().Card)) { continue; }
				Belts[I+1].push_back({ Line.front().Card, 0.f });
			}
			Line.erase(Line.begin());
		}
		if (Feed.Step() && CanEnterBelt(Belts[0], Travel[0], Card{}))
		{
			Belts[0].push_back({});
			Feed.Loaded(Speed, Level);
		}
	};
	// 10秒の助走のあと60秒。変動時も最後のフレームを切り詰めて同じ実時間にする
	std::mt19937 Random(42);
	for (double Time = 0; Time < 70.0 - 1.e-9; )
	{
		const double Frame = Fps > 0 ? 1.0 / Fps : (1.0 + Random() % 83) / 1000.0;
		const double Dt = std::min(70.0 - Time, Frame);
		Time += Dt;
		const int Steps = Legacy ? 1 : Clock.Advance(static_cast<float>(Dt));
		for (int I = 0; I < Steps; ++I) { Tick(); }
	}
	EXPECT(Step == 4200);
	return Count;
}

static void TestTransport()
{
	const int Baseline[] = { 450, 600, 900, 900, 1200, 1200 };
	int Previous = 0;
	std::printf("  cards/min   old60     30     60    120    144    240  mixed\n");
	for (int Level = 0; Level <= 5; ++Level)
	{
		const int Old = MeasureLine(Level, 60, true, false, false);
		const int Target = MeasureLine(Level, 60, false, false, false);
		EXPECT(Old == Baseline[Level] && Target > Previous && std::abs(Target - Old) * 100 <= Old);
		Previous = Target;
		std::printf("  Lv%d       %7d", Level, Old);
		for (int Fps : { 30, 60, 120, 144, 240, 0 })
		{
			const int Result = MeasureLine(Level, Fps, false, false, false);
			std::printf("%7d", Result);
			EXPECT(Result == Target);
			for (float Buff : { 1.f, 1.2f })
			{
				const int Ref = MeasureLine(Level, 60, false, true, false, Buff);
				EXPECT(MeasureLine(Level, Fps, false, true, true, Buff) == Ref);
				EXPECT(MeasureLine(Level, Fps, false, true, false, Buff) == Ref);
				if (Buff == 1.f) { EXPECT(std::abs(Ref - Target) <= 1); }
			}
		}
		std::printf("\n");
	}
	MachineClock Clock;
	EXPECT(Clock.Advance(10.f) == MaxMachineSteps && Clock.Advance(MachineStepSeconds) == 1);
	EXPECT(Clock.Advance(-1.f) == 0 && Clock.Advance(std::numeric_limits<float>::infinity()) == 0);
	std::vector<BeltItem> Line{ { Card{}, 9.5f } };
	Card Box;
	Box.Kind = static_cast<uint8_t>(ECardKind::Box);
	EXPECT(CanEnterBelt(Line, 40.f, Card{}) && !CanEnterBelt(Line, 40.f, Box));
	Line[0].S = 40.f;
	EXPECT(!AdvanceBelt(Line, 40.f, 300.f));
}

static void TestMachineRegressions()
{
	// 平行、直角、斜め。発電機の角とベルトの側面が離れる場合も調べる。
	EXPECT(!BeltHitsGenerator(0, 150, 1, 0, 300));
	EXPECT(BeltHitsGenerator(0, 55, 1, 0, 300));
	EXPECT(!BeltHitsGenerator(0, 56, 1, 0, 300));
	EXPECT(BeltHitsGenerator(70, 0, 0, -1, 300));
	EXPECT(!BeltHitsGenerator(71, 0, 0, -1, 300));
	const double Diagonal = std::sqrt(0.5);
	EXPECT(BeltHitsGenerator(60, -57, Diagonal, Diagonal, 300));
	EXPECT(!BeltHitsGenerator(60, -58, Diagonal, Diagonal, 300));

	// 手投入と回収機からの搬送が混ざっても、売れる品だけに印を残す。
	{
		Card Marked = C(0, 1);
		Marked.HandPaid = 1;
		MarkCollectorOutput(Marked);
		BeltItem First{ Marked }, Second{ First.Card };
		EXPECT(FromCollector(Second.Card) && !FromCollector(C(0, 1)));
		for (ECardKind Kind : { ECardKind::Joker, ECardKind::FakeJoker })
		{
			Card Special;
			Special.Kind = static_cast<uint8_t>(Kind);
			Special.JokerId = 1;
			MarkCollectorOutput(Special);
			EXPECT(!FromCollector(Special) && Special.JokerId == 1);
		}
		SorterModel Line;
		EXPECT(Line.Accept(Second.Card, {}) && Line.Step(1.f, 4.f) == 1 && FromCollector(Line.Out.front()));
		std::vector<Card> Manual;
		EXPECT(Line.TakeTo(Manual, 1) == 1 && !FromCollector(Manual.front()) && Manual.front().HandPaid == 1);
		for (EProcessor Kind : { EProcessor::Bander, EProcessor::SortBander })
		{
			ProcessorModel Packing(Kind);
			for (int I = 0; I < SetCards * 2; ++I) { EXPECT(Packing.Accept(I == 12 ? Marked : C(0, 1))); }
			Packing.Step(3.f, 20.f);
			Packing.Step(3.f, 20.f);
			EXPECT(Packing.OutputCount() == 2 && FromCollector(Packing.Out[0]) && !FromCollector(Packing.Out[1]));
			EXPECT(Packing.TakeTo(Manual, 1) == 1 && !FromCollector(Manual.back()));
		}
	}
	std::vector<PowerNode> Nodes(5);
	Nodes[0].bGenerator = Nodes[0].bHasFuel = true;
	Nodes[0].CapKw = 10.f;
	Nodes[1] = Nodes[0];
	Nodes[1].X = 3000.f;
	Nodes[2].LoadKw = Nodes[3].LoadKw = 6.f;
	Nodes[4].X = 1500.f;
	Nodes[4].bConveyor = true;
	auto Power = SolvePower(Nodes);
	EXPECT(!Power.Connected[4] && Power.Factor[2] == 10.f / 12.f && Power.DrawKw[1] == 0.f);
	Nodes[4].bConveyor = false;
	Nodes[4].bEnabled = false;
	Power = SolvePower(Nodes);
	EXPECT(Power.Connected[4] && Power.Factor[2] == 10.f / 12.f && Power.DrawKw[1] == 0.f);
	EXPECT(Power.Factor[4] == 1.f);
	Nodes[4].X = 1499.f;
	EXPECT(SolvePower(Nodes).Factor[4] == 10.f / 12.f);
	Nodes[4].X = 1500.f;
	Nodes[4].Y = 100.f;
	EXPECT(!SolvePower(Nodes).Connected[4]);
	Nodes[4].Y = 0.f;
	Nodes[4].bEnabled = true;
	Power = SolvePower(Nodes);
	EXPECT(Power.Connected[4] && Power.Factor[2] == 1.f && Power.DrawKw[1] == 6.f);
	Nodes[4].X += 1.f;
	Nodes[4].LoadKw = 2.f;
	Power = SolvePower(Nodes);
	EXPECT(Power.Factor[3] == 10.f / 12.f && Power.Factor[4] == 1.f && Power.DrawKw[1] == 2.f);
	Nodes[4].X = 1500.f;
	Power = SolvePower(Nodes);
	EXPECT(Power.Factor[3] == 1.f && Power.DrawKw[1] == 7.f && Power.DrawKw[0] == 7.f);

	Card Joker;
	Joker.Kind = static_cast<uint8_t>(ECardKind::Joker);
	Joker.JokerId = 1;
	CardBin Bin;
	Card Got;
	EXPECT(Bin.Add(Joker) && Bin.Add(Card{}) && Bin.TakeOldest(Got) && Got.IsJoker());
	EXPECT(Bin.TakeOldest(Got) && !Got.IsJoker() && !Bin.TakeOldest(Got));
	SorterModel Sort;
	Sort.Out.resize(SorterBoxCapacity);
	Sort.In = { Joker, Card{}, Joker };
	EXPECT(Sort.HasWork() && Sort.Step(1.f, 4.f) == 1 && !Sort.HasWork() && Sort.StuckJokers() == 1);

	for (bool Boxing : { false, true })
	{
		ProcessorModel Model(EProcessor::SortBander);
		Model.SetBoxing(Boxing);
		Model.Out.resize(ProcessorOutputItems);
		Model.In = { Joker, Card{}, Joker };
		EXPECT(Model.HasWork());
		Model.Step(1.f, 4.f);
		EXPECT(!Model.HasWork() && Model.StuckJokers() == 1 && Model.InputCount() == 2);
		Model.Out.clear();
		Model.In.clear();
		std::vector<Card> Original;
		for (int I = 0; I < 155; ++I)
		{
			Card V = C(I % 4, 1 + I % 13, I % 16, I % 3);
			V.HandPaid = static_cast<uint8_t>(I % 2);
			V.FaceUp = static_cast<uint8_t>(I / 2 % 2);
			EXPECT(Model.Accept(V));
			Original.push_back(V);
		}
		Model.Step(10.f, 24.f);
		EXPECT(Model.OutputCount() == 2 && Model.StackTotal() == 51);
		const auto Bytes = Model.OutPacks.Save();
		Packages Saved;
		EXPECT(Bytes.size() == 215 && Saved.Load(Bytes));
		std::vector<Card> Loose;
		Saved.Expand(Model.Out, Loose);
		Model.ExpandStacks(Loose);
		auto Same = [](Card A, Card B) { return std::bit_cast<uint64_t>(A) == std::bit_cast<uint64_t>(B); };
		EXPECT(std::equal(Loose.begin(), Loose.end(), Original.begin(), Original.end(), Same));
		Pack Contents;
		EXPECT(Model.TakeOutput(Got, &Contents) && Contents.size() == SetCards && Got.IsBox() == Boxing);
		SorterModel Next;
		EXPECT(Next.Accept(Got, Contents) && Next.Accept(C(0, 1), {}));
		Next.Step(1.f, 10.f);
		Loose.clear();
		Next.OutPacks.Expand(Next.Out, Loose);
		EXPECT(Loose.size() == 53);
		// Q で1個だけ取り出し、別の仕分け機へ渡してからもう一度取り出す
		Packages HeldPacks;
		std::vector<Card> Held{ C(1, 2) };
		EXPECT(Model.TakeTo(Held, 1, &HeldPacks) == 1 && Model.OutPacks.Save().empty());
		const auto Carried = HeldPacks.Save();
		HeldPacks = {};
		EXPECT(HeldPacks.LoadHeld(Carried, Held));
		EXPECT(HeldPacks.Save() == Carried);
		const auto Restored = HeldPacks;
		const auto Snapshot = Held;
		HeldPacks.ReplaceTail(Held, 0, Snapshot, &Restored);
		EXPECT(HeldPacks.Save() == Carried);
		HeldPacks.ReplaceTail(Held, Held.size(), { &Got, 1 });
		EXPECT(HeldPacks.AtBack(Held).empty());
		HeldPacks.ReplaceTail(Held, Held.size() - 1);
		EXPECT(HeldPacks.AtBack(Held).size() == SetCards);
		SorterModel Again;
		EXPECT(Again.DepositFrom(Held, &HeldPacks) == 2 && Held.empty() && HeldPacks.Save().empty());
		Again.Step(1.f, 10.f);
		EXPECT(Again.TakeTo(Held, 1, &HeldPacks) == 1 && Held.front().IsBox() == Boxing);
		ProcessorModel Through(EProcessor::SortBander);
		EXPECT(Through.DepositFrom(Held, &HeldPacks) == 1);
		Loose.clear();
		Through.OutPacks.Expand(Through.Out, Loose);
		EXPECT(std::equal(Loose.begin(), Loose.end(), Original.begin() + 52, Original.begin() + 104, Same));
		EXPECT(Through.TakeTo(Held, 1, &HeldPacks) == 1);
		// 2組の完成品を別々に投げ、削除・末尾交換と回収を通す。
		const Pack Second = HeldPacks.AtBack(Held);
		EXPECT(Second.size() == SetCards && Second != Contents);
		Packages Ground;
		Ground.Insert(1, Contents);
		Ground.Insert(3, Second);
		Ground.RemoveSwap(0, 3);
		EXPECT(Ground.At(0) == Second && Ground.At(1) == Contents && Ground.At(3).empty());
		Ground.RemoveSwap(1, 2);
		EXPECT(Ground.At(1).empty() && Ground.Front() == Second);
		Ground.Insert(2, Contents);
		Ground.RemoveSwap(0, 2);
		EXPECT(Ground.Front() == Contents && Ground.At(2).empty());
		Ground.RemoveSwap(0, 0);
		EXPECT(Ground.Save().empty());

		// 山の同じセルでの出し入れ、配置取り消し、ロード。
		PileConfig Cfg;
		Cfg.CellsX = Cfg.CellsY = 2;
		Cfg.TotalCards = 0;
		Cfg.ReposeSlope = 0.f;
		PileModel Pile;
		Pile.Build(Cfg);
		Pile.ReturnToCell(0, Got, Contents);
		Pile.ReturnToCell(0, C(2, 5));
		Pile.ReturnToCell(0, Got, Second);
		std::vector<Card> Drawn;
		EXPECT(Pile.TakeFromCell(0, 1, Drawn, &Ground) == 1 && Ground.Front() == Second);
		Pile.ReturnToCell(0, Drawn.front(), Ground.Front());
		Ground = {};
		Drawn.clear();
		EXPECT(Pile.TakeFromCell(0, 3, Drawn, &Ground) == 3);
		EXPECT(Ground.Front() == Second && Ground.At(1).empty() && Ground.At(2) == Contents);
		Loose.clear();
		Ground.Expand(Drawn, Loose);
		EXPECT(Loose.size() == 105 && std::equal(Loose.begin(), Loose.begin() + 52, Original.begin() + 52, Same)
			&& std::equal(Loose.begin() + 53, Loose.end(), Original.begin(), Same));
		// 掃除機で受け取った複数の札を所持の末尾へ足し、仕分け機に渡して撤去。
		std::vector<Card> CarriedCards{ Card{} };
		Packages Vacuumed;
		Vacuumed.ReplaceTail(CarriedCards, CarriedCards.size(), Drawn, &Ground);
		SorterModel Unload;
		EXPECT(Unload.DepositFrom(CarriedCards, &Vacuumed) == 4 && Vacuumed.IsEmpty());
		Loose.clear();
		Unload.InPacks.Expand(Unload.In, Loose);
		EXPECT(Loose.size() == 106 && std::equal(Loose.begin(), Loose.begin() + 52, Original.begin(), Same)
			&& std::equal(Loose.begin() + 53, Loose.begin() + 105, Original.begin() + 52, Same));
		Pile.ReturnToCell(0, Got, Second);
		PileSnapshot State;
		Pile.ExportState(State, false);
		EXPECT(Pile.ImportState(State));
		Ground = {};
		Drawn.clear();
		EXPECT(Pile.TakeFromCell(0, 1, Drawn, &Ground) == 1 && Ground.Save().empty());

		// 崩れで地上へ出る組と、別のセルへ移る組。
		Pile.ReturnToCell(0, Card{});
		Pile.ReturnToCell(0, Card{});
		Pile.ReturnToCell(0, Got, Contents);
		Pile.ReturnToCell(0, Got, Second);
		std::vector<SpilledCard> Spilled;
		std::vector<int> Lowered;
		EXPECT(Pile.Relax(2, 1, Spilled, Lowered) == 2);
		EXPECT(Spilled.size() == 1 && Spilled.front().Contents == Second);
		Drawn.clear();
		EXPECT(Pile.TakeFromCell(1, 1, Drawn, &Ground) == 1 && Ground.Front() == Contents);

		// 箱のジョーカーと積み荷を残し、Q とコンベアで順に受け取る。
		CardBin Box;
		Box.Cards = { Joker, Got, Joker, Got };
		Packages Stored, Received;
		Stored.Insert(1, Contents);
		Stored.Insert(3, Second);
		Stored.Insert(4, Second);
		Stored.Insert(4, Contents);
		std::vector<Card> Dst{ Card{} };
		EXPECT(Stored.TakeNonJokers(Box, Dst, Received, 1) == 1);
		EXPECT(Received.AtBack(Dst) == Contents && Stored.At(2) == Second && Stored.At(3) == Contents);
		EXPECT(Stored.TakeNonJokers(Box, Dst, Received, 5) == 1);
		EXPECT(Received.AtBack(Dst) == Second && Box.Count() == 2);
		EXPECT(Stored.RemoveFront().empty() && Stored.RemoveFront().empty());
		EXPECT(Stored.RemoveFront() == Contents && Stored.RemoveFront() == Second && Stored.Save().empty());

		// 投げた直後に同じ位置へ、回収機から別の完成品を受け取る
		HeldPacks.ReplaceTail(Held, Held.size() - 1);
		EXPECT(Bin.Add(Got) && Bin.TakeNonJokers(Held, 1) == 1);
		EXPECT(HeldPacks.AtBack(Held).empty());
		HeldPacks.Insert(0, Contents);
		HeldPacks.ReplaceTail(Held, 0);
		EXPECT(Held.empty());
		EXPECT(!HeldPacks.LoadHeld(Carried, Held));
		Held.resize(4000);
		Held.back() = Got;
		HeldPacks.Insert(3999, Contents);
		const auto HighIndex = HeldPacks.Save();
		EXPECT(HeldPacks.LoadHeld(HighIndex, Held) && HeldPacks.AtBack(Held) == Contents);
		Held.back() = C(0, 1);
		EXPECT(!HeldPacks.LoadHeld(HighIndex, Held));
		EXPECT(HeldPacks.Save().empty());

		EXPECT(Saved.Load({}) && Saved.Save().empty());
		for (size_t I = 1; I < Bytes.size(); ++I)
		{
			EXPECT(!Saved.Load(std::span(Bytes).first(I)) && Saved.Save().empty());
		}
		auto Bad = Bytes;
		Bad.back() = 255;
		EXPECT(!Saved.Load(Bad) && Saved.Save().empty());
		Bad = Bytes;
		Bad[109] = 0;
		EXPECT(!Saved.Load(Bad));
	}
	SaleModifiers Mods;
	Mods.bAutomatic = true;
	std::vector<Card> Sale(52);
	EXPECT(SellCards(Sale, 4, Mods).TotalCents == 520 && SellCards(Sale, 4, {}).TotalCents == 1200);
	Sale.back().Back = 1;
	EXPECT(SellCards(Sale, 4, Mods).TotalCents == 520 && SellCards(Sale, 4, {}).TotalCents == 600);
	Card Packed;
	Packed.Kind = static_cast<uint8_t>(ECardKind::BandedSet);
	Sale.push_back(Packed);
	Packed.Kind = static_cast<uint8_t>(ECardKind::Box);
	Sale.push_back(Packed);
	Mods.PackedSet = 2.f;
	EXPECT(SellCards(Sale, 4, Mods).TotalCents == 520 + 2 * (780 + 1080));

	PileConfig Cfg;
	Cfg.TotalCards = 0;
	Cfg.OriginX = Cfg.OriginY = 0.f;
	PileModel Pile;
	Pile.Build(Cfg);
	const int Cell = Pile.CellIndex(5, 5);
	for (int I = 0; I < 40; ++I) { Pile.ReturnToCell(Cell, Card{}); }
	EXPECT(BeltHitsPile(Pile, 35, 110, 1, 0, 300));
	EXPECT(!BeltHitsPile(Pile, 35, 130, 1, 0, 300));
	EXPECT(BeltHitsPile(Pile, 35, 129, 1, 0, 300));
	EXPECT(BeltHitsPile(Pile, 35, 35, std::sqrt(0.5), std::sqrt(0.5), 300));
	EXPECT(!BeltHitsPile(Pile, 35, 110, 1, 0, 70));

	Cfg.TotalCards = 1000000;
	Cfg.NumJokers = 2;
	Pile.Build(Cfg);
	PileSnapshot State;
	Pile.ExportState(State);
	const int Last = Pile.CellIndex(40, 40);
	for (int I = 0; I < Pile.NumCells(); ++I) { State.Taken[I] = Pile.CellCount(I); }
	State.Taken[Last] -= 20;
	State.Jokers[0].Spawned = true;
	State.Jokers[0].Cell = Last;
	State.Jokers[0].Depth = 0;
	State.Jokers[1].Cell = Last;
	State.Jokers[1].Depth = State.Taken[Last] + 7;
	const int Id = State.Jokers[0].JokerId;
	EXPECT(Pile.ImportState(State));
	// 有効なセルが1つだけ。旧抽選が実際に外れるシードを探す
	bool Missed = false;
	for (uint64_t Seed = 0; Seed < 64; ++Seed)
	{
		if (!Pile.ReburyJoker(Id, Seed)) { Missed = true; break; }
		EXPECT(Pile.ImportState(State));
	}
	EXPECT(Missed);
	for (uint64_t Seed = 0; Seed < 40; ++Seed)
	{
		EXPECT(Pile.ImportState(State));
		EXPECT(ReburyRemaining(Pile, Id, Seed) && Pile.RemainingCards() == 21);
		const auto& J = Pile.Jokers()[0];
		EXPECT(J.Cell == Last && !J.Spawned && J.Depth >= State.Taken[Last] + 2 && J.Depth < State.Taken[Last] + 20);
		EXPECT(J.Depth != State.Jokers[1].Depth && Pile.GenerateCard(Last, J.Depth).JokerId == Id);
		EXPECT(!ReburyRemaining(Pile, Id, Seed));
	}
	// ジョーカーを埋め直す一時コピーでは、山の中の完成品もそのまま。
	EXPECT(Pile.ImportState(State));
	const Pack Buried(SetCards, 1);
	Pile.ReturnToCell(Cell, Packed, Buried);
	EXPECT(ReburyRemaining(Pile, Id, 1));
	Packages Found;
	std::vector<Card> Taken;
	EXPECT(Pile.TakeFromCell(Cell, 1, Taken, &Found) == 1 && Found.Front() == Buried);
	++State.Taken[Last];
	EXPECT(Pile.ImportState(State));
	Pile.ReturnToCell(Last, Card{});
	EXPECT(!ReburyRemaining(Pile, Id, 1));
}
