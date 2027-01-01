// コアロジックの単体テスト (Unreal なしで動く)
//   Windows: Tests\run_core_tests.bat [--long] [--asan | --checked]
//   g++ -std=c++20 -O2 -Wall -Wextra -Wshadow -Werror -I../Source/JokerInThePack/Core
//       core_tests.cpp ../Source/JokerInThePack/Core/*.cpp -o core_tests && ./core_tests
#include "JIPPileModel.h"
#include "JIPRules.h"
#include "JIPSkills.h"
#include "JIPMachines.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <bit>
#include <climits>
#include <limits>
#include <map>
#include <random>
#include <string_view>
#include <tuple>
#include <set>

using namespace jip;

static unsigned TestSeed = 12345;
static int Iteration = 0;
static int Failures = 0;
#define EXPECT(Cond) do { if (!(Cond)) { std::printf("FAIL seed=%u case=%d %s:%d  %s\n", TestSeed, Iteration, __FILE__, __LINE__, #Cond); ++Failures; } } while (0)

static Card C(int Suit, int Rank, int Back = 0, int Cond = 0)
{
	Card X;
	X.Kind = static_cast<uint8_t>(ECardKind::Regular);
	X.Suit = static_cast<uint8_t>(Suit);
	X.Rank = static_cast<uint8_t>(Rank);
	X.Back = static_cast<uint8_t>(Back);
	X.Condition = static_cast<uint8_t>(Cond);
	return X;
}

static void TestHands()
{
	// ワンペアは役にならない
	EXPECT(EvaluateBestHand({ C(0, 2), C(1, 2), C(2, 5), C(3, 9), C(0, 11), C(1, 13), C(2, 7) }).Hand == EHand::None);
	EXPECT(EvaluateBestHand({ C(0, 2), C(1, 2), C(2, 5), C(3, 5), C(0, 11), C(1, 13), C(2, 7) }).Hand == EHand::TwoPair);
	EXPECT(EvaluateBestHand({ C(0, 2), C(1, 2), C(2, 2), C(3, 9), C(0, 11), C(1, 13), C(2, 7) }).Hand == EHand::ThreeOfAKind);
	// A-2-3-4-5 (ホイール) と 10-J-Q-K-A
	EXPECT(EvaluateBestHand({ C(0, 1), C(1, 2), C(2, 3), C(3, 4), C(0, 5), C(1, 9), C(2, 9) }).Hand == EHand::Straight);
	EXPECT(EvaluateBestHand({ C(0, 10), C(1, 11), C(2, 12), C(3, 13), C(0, 1), C(1, 3), C(2, 8) }).Hand == EHand::Straight);
	// K-A-2-3-4 はストレートではない
	EXPECT(EvaluateBestHand({ C(0, 13), C(1, 1), C(2, 2), C(3, 3), C(0, 4), C(1, 9), C(2, 7) }).Hand == EHand::None);
	EXPECT(EvaluateBestHand({ C(1, 2), C(1, 5), C(1, 9), C(1, 11), C(1, 13), C(0, 3), C(2, 3) }).Hand == EHand::Flush);
	EXPECT(EvaluateBestHand({ C(0, 2), C(1, 2), C(2, 2), C(3, 9), C(0, 9), C(1, 13), C(2, 7) }).Hand == EHand::FullHouse);
	// 3+3 もフルハウス (複数デッキ)
	EXPECT(EvaluateBestHand({ C(0, 2), C(1, 2), C(2, 2), C(3, 9), C(0, 9), C(1, 9), C(2, 7) }).Hand == EHand::FullHouse);
	EXPECT(EvaluateBestHand({ C(0, 6), C(1, 6), C(2, 6), C(3, 6), C(0, 9), C(1, 13), C(2, 7) }).Hand == EHand::FourOfAKind);
	// 同じランク5枚はフォーカード (ファイブカードは作らない)
	{
		HandResult R = EvaluateBestHand({ C(0, 6), C(1, 6), C(2, 6), C(3, 6), C(0, 6), C(1, 13), C(2, 7) });
		EXPECT(R.Hand == EHand::FourOfAKind);
		EXPECT(R.Used.size() == 4);
	}
	EXPECT(EvaluateBestHand({ C(2, 5), C(2, 6), C(2, 7), C(2, 8), C(2, 9), C(1, 13), C(0, 7) }).Hand == EHand::StraightFlush);
	EXPECT(EvaluateBestHand({ C(3, 10), C(3, 11), C(3, 12), C(3, 13), C(3, 1), C(1, 13), C(0, 7) }).Hand == EHand::RoyalFlush);
	// 同じカード2枚 (複数デッキ) が混ざったストレート
	{
		HandResult R = EvaluateBestHand({ C(0, 5), C(0, 5), C(1, 6), C(2, 7), C(3, 8), C(0, 9), C(1, 2) });
		EXPECT(R.Hand == EHand::Straight);
		EXPECT(R.Used.size() == 5);
	}
	// ジョーカーは無視される
	{
		Card J; J.Kind = static_cast<uint8_t>(ECardKind::Joker); J.JokerId = 3;
		EXPECT(EvaluateBestHand({ J, C(0, 2), C(1, 2), C(2, 2) }).Hand == EHand::ThreeOfAKind);
	}
}

static void TestStack()
{
	CardStack S(7);
	StackResolve R;
	const int Ranks[6] = { 2, 4, 6, 8, 10, 13 };
	for (int I = 0; I < 6; ++I) { R = S.Push(C(I % 4, Ranks[I]), 1.f); EXPECT(!R.Resolved); }
	R = S.Push(C(0, 13), 1.f); // 満杯で役なし (ワンペアは役ではない) -> 7枚とも所持へ。右手は空になる
	EXPECT(R.Resolved);
	EXPECT(R.Hand == EHand::None);
	EXPECT(R.ToHeld.size() == 7 && R.ToHeld[0].Rank == 2);
	EXPECT(S.Cards().empty());
	// 満杯になるまで判定しない: 3枚目のスリーカードが、途中で先に消えない
	const int Rk[7] = { 9, 9, 3, 9, 3, 12, 6 };   // 9 が3枚、3 が2枚 = フルハウス
	for (int I = 0; I < 6; ++I) { R = S.Push(C(I % 4, Rk[I]), 1.f); EXPECT(!R.Resolved); }
	EXPECT(S.Cards().size() == 6);
	R = S.Push(C(2, Rk[6]), 2.f);
	EXPECT(R.Hand == EHand::FullHouse && R.BonusCents == 1200);
	EXPECT(R.ToHeld.size() == 5 && S.Cards().size() == 2);   // 役に使った5枚だけ所持へ。残りの2枚は右手に残る
	// 残った2枚に5枚足すと、また判定する
	for (int I = 0; I < 4; ++I) { R = S.Push(C(I % 4, 2 + I), 1.f); EXPECT(!R.Resolved); }
	R = S.Push(C(0, 11), 1.f);
	EXPECT(R.Resolved);
	// 投げる: 一番新しいカードを取り出す
	S.Clear();
	S.Push(C(0, 2), 1.f); S.Push(C(1, 5), 1.f);
	Card T;
	EXPECT(S.TakeNewest(T) && T.Rank == 5 && S.Cards().size() == 1);
	// 容量4: 4枚まで持てる
	CardStack S4(4);
	for (int I = 0; I < 3; ++I) { S4.Push(C(I % 4, Ranks[I]), 1.f); }
	EXPECT(S4.Cards().size() == 3);
	R = S4.Push(C(3, 8), 1.f);   // 4枚で判定 (役なし) -> 全部所持へ
	EXPECT(R.ToHeld.size() == 4 && S4.Cards().empty());
}

static void TestSell()
{
	SaleModifiers M;
	// 同じ裏柄の52枚 (普通) + 別の裏柄のバラ2枚 (傷物)。絵柄・数字は問わない
	std::vector<Card> Cards;
	for (int I = 0; I < 52; ++I) Cards.push_back(C(I % 4, 1 + I % 13, 1, 1));
	Cards.push_back(C(0, 1, 2, 0));
	Cards.push_back(C(0, 2, 2, 0));
	SaleResult Out = SellCards(Cards, 4, M);
	EXPECT(Out.SameBackSets == 1);
	EXPECT(Out.LooseCards == 2);
	EXPECT(Out.TotalCents == 12000 + 20);

	// 裏柄が混ざった52枚 (1枚だけ傷物 -> セット全体が傷物扱い)。同じカードが何枚あっても、52枚で1セット
	Cards.clear();
	for (int I = 0; I < 52; ++I) Cards.push_back(C(0, 1, I % 3, I == 0 ? 0 : 1));
	Out = SellCards(Cards, 4, M);
	EXPECT(Out.MixedSets == 1 && Out.SameBackSets == 0 && Out.LooseCards == 0);
	EXPECT(Out.TotalCents == 600);

	// 51枚ではセットにならず、バラ売り (傷物は x0.1)
	Cards.resize(51);
	Out = SellCards(Cards, 4, M);
	EXPECT(Out.MixedSets == 0 && Out.LooseCards == 51);

	// 偽ジョーカーは値段なし
	Card F; F.Kind = static_cast<uint8_t>(ECardKind::FakeJoker); F.JokerId = 1;
	Out = SellCards({ F }, 4, M);
	EXPECT(Out.JunkCards == 1 && Out.TotalCents == 0);

	// 交渉・ジョーカー・難易度の途中で丸めない
	const Card Worn = C(0, 2, 0, 0);
	for (bool Automatic : { false, true })
	{
		SaleModifiers Sale;
		Sale.bAutomatic = Automatic;
		Sale.Haggler = 1.05f;
		EXPECT(SellCards({ Worn }, 4, Sale).TotalCents == 11);
		Sale.AllIncome = 1.08f;
		EXPECT(SellCards({ Worn }, 4, Sale).TotalCents == 11);
		EXPECT(SellCards({ Worn, Worn }, 4, Sale).TotalCents == 23);
		Sale.Difficulty = 1.2f;
		EXPECT(SellCards({ Worn }, 4, Sale).TotalCents == 14);
	}
}

static void TestPileSnapshot()
{
	PileConfig Cfg;
	Cfg.TotalCards = 400000;
	Cfg.Seed = 7;
	PileModel A;
	A.Build(Cfg);
	std::vector<Card> Out;
	for (int Cell = 0; Cell < A.NumCells(); Cell += 37) { A.TakeFromCell(Cell, 25, Out); }
	int Hot = 0;
	for (int Cell = 0; Cell < A.NumCells(); ++Cell) { if (A.CellCount(Cell) > A.CellCount(Hot)) { Hot = Cell; } }
	A.ReturnToCell(Hot, Out[0]);
	A.ReturnToCell(Hot, Out[1]);
	PileSnapshot Snap;
	A.ExportState(Snap);
	PileModel B;
	B.Build(Cfg);
	EXPECT(B.RemainingCards() != A.RemainingCards());
	EXPECT(B.ImportState(Snap));
	EXPECT(B.RemainingCards() == A.RemainingCards());
	bool bSame = true;
	for (int Cell = 0; Cell < A.NumCells(); ++Cell) { bSame = bSame && A.CellCount(Cell) == B.CellCount(Cell); }
	EXPECT(bSame);
	EXPECT(A.Jokers().size() == B.Jokers().size());
	// 続きを取ると、同じカードが出る
	std::vector<Card> NA, NB;
	A.TakeFromCell(Hot, 5, NA);
	B.TakeFromCell(Hot, 5, NB);
	EXPECT(NA.size() == 5 && NB.size() == 5 && NA[0].Rank == NB[0].Rank && NA[4].Suit == NB[4].Suit && NA[4].Rank == NB[4].Rank);
	// 形が合わないセーブは受け付けない
	PileSnapshot Bad = Snap;
	Bad.Taken.pop_back();
	PileModel C2;
	C2.Build(Cfg);
	EXPECT(!C2.ImportState(Bad));
}

static void TestBuffs()
{
	BuffState B = ComputeBuffs({ 1, 2 });
	EXPECT(B.MoveSpeed > 1.149f && B.MoveSpeed < 1.151f);
	EXPECT(B.DigSpeed > 1.199f && B.DigSpeed < 1.201f);
	B = ComputeBuffs({ 8, 10, 9 });
	EXPECT(B.MachineSpeed > 1.199f && B.MachineSpeed < 1.201f && B.VacuumCapacity == 1.5f && B.ToolRange == 1.2f && B.BatAlways && B.BatRange == 100.f);
	EXPECT(JokerCatalog().size() == 10);
	int Rar[4] = { 0, 0, 0, 0 };
	for (const JokerDef& J : JokerCatalog()) { ++Rar[static_cast<int>(J.Rarity)]; }
	EXPECT(Rar[0] == 4 && Rar[1] == 3 && Rar[2] == 2 && Rar[3] == 1);
	EXPECT(GetDifficulty(EDifficulty::Normal).Jokers == 10);
}

static void TestPile()
{
	RunSetup Setup; // Casino / Normal
	PileConfig Cfg = MakePileConfig(Setup);
	EXPECT(Setup.Ranked);
	EXPECT(Setup.TotalCards == 20000000);
	EXPECT(Cfg.NumBacks == 4 && Cfg.NumJokers == 10);

	PileModel P;
	P.Build(Cfg);
	EXPECT(P.RemainingCards() == 20000000);
	EXPECT(P.Jokers().size() == 10);
	std::set<int> Ids;
	for (const JokerSlot& J : P.Jokers()) { Ids.insert(J.JokerId); EXPECT(J.Z > 0.f); }
	EXPECT(Ids.size() == 10); // 同じ種類は出ない
	std::printf("  pile: cells=%dx%d maxTop=%.1fcm center=%.1fcm\n", Cfg.CellsX, Cfg.CellsY, P.MaxTopZ(), P.HeightAt(0, 0));

	// 決定性: 同じシードなら同じカード
	PileModel P2;
	P2.Build(Cfg);
	std::vector<Card> A, B;
	const int Cell = P.CellIndex(Cfg.CellsX / 2, Cfg.CellsY / 2);
	P.TakeFromCell(Cell, 50, A);
	P2.TakeFromCell(Cell, 50, B);
	EXPECT(A.size() == 50 && B.size() == 50);
	bool Same = true;
	for (size_t I = 0; I < A.size(); ++I)
	{
		Same = Same && A[I].Suit == B[I].Suit && A[I].Rank == B[I].Rank && A[I].Back == B[I].Back && A[I].Kind == B[I].Kind;
	}
	EXPECT(Same);
	EXPECT(P.RemainingCards() == 20000000 - 50);

	// 戻したカードは次に取ると一番上から出てくる
	Card Mark = C(3, 12, 3, 2);
	P.ReturnToCell(Cell, Mark);
	std::vector<Card> Back1;
	P.TakeFromCell(Cell, 1, Back1);
	EXPECT(Back1.size() == 1 && Back1[0].Rank == 12 && Back1[0].Condition == 2);

	// ジョーカーのセルを掘り切るとジョーカーが出る
	const JokerSlot J0 = P.Jokers()[0];
	std::vector<Card> Dig;
	int Guard = 0;
	bool Found = false;
	while (P.CellCount(J0.Cell) > 0 && Guard++ < 100000)
	{
		Dig.clear();
		P.TakeFromCell(J0.Cell, 500, Dig);
		for (const Card& X : Dig) { if (X.IsJoker() && X.JokerId == J0.JokerId) { Found = true; } }
	}
	EXPECT(Found);
	EXPECT(P.Jokers()[0].Spawned);

	// 形: 天井近くまでの急な山。最大傾き (隣のセルとの段差) が安息角以下
	{
		PileModel Q;
		Q.Build(Cfg);
		const float Limit = Cfg.ReposeSlope * Cfg.CellSize;
		float MaxStep = 0.f;
		int Footprint = 0;
		for (int Y = 0; Y < Cfg.CellsY; ++Y)
		{
			for (int X = 0; X + 1 < Cfg.CellsX; ++X)
			{
				const float D = std::fabs(Q.CellTopZ(Q.CellIndex(X, Y)) - Q.CellTopZ(Q.CellIndex(X + 1, Y)));
				MaxStep = std::max(MaxStep, D);
			}
		}
		for (int Cl = 0; Cl < Q.NumCells(); ++Cl) { if (Q.CellCount(Cl) > 0) { ++Footprint; } }
		std::printf("  cone: maxTop=%.0fcm maxStep=%.1fcm (limit %.1f, %.0f deg) footprint=%d cells (radius ~%.0fcm)\n",
			Q.MaxTopZ(), MaxStep, Limit, std::atan(MaxStep / Cfg.CellSize) * 57.2958, Footprint, std::sqrt(Footprint * Cfg.CellSize * Cfg.CellSize / 3.14159));
		EXPECT(Q.MaxTopZ() > 500.f);
		EXPECT(MaxStep <= Limit);

		// 最初の山は崩れない
		std::vector<SpilledCard> Sp;
		std::vector<int> Low;
		Q.QueueAllForRelax();
		const int Moved0 = Q.Relax(1000000, 0, Sp, Low);
		EXPECT(Moved0 == 0);

		// ふもとを深く掘ると上から崩れてくる。枚数は保存される
		int Cx = Cfg.CellsX / 2, Cy = Cfg.CellsY / 2;
		while (Cx < Cfg.CellsX - 1 && Q.CellTopZ(Q.CellIndex(Cx, Cy)) > 150.f) { ++Cx; }
		const int Hole = Q.CellIndex(Cx, Cy);
		const float UpBefore = Q.CellTopZ(Q.CellIndex(Cx - 2, Cy));
		std::vector<Card> Dug;
		Q.TakeFromCell(Hole, static_cast<int>(Q.CellCount(Hole)), Dug);
		const int64_t AfterDig = Q.RemainingCards();
		int64_t Spilled = 0;
		int Total = 0, Rounds = 0;
		while (Q.HasPendingRelax() && Rounds < 10000)
		{
			Sp.clear();
			Low.clear();
			Total += Q.Relax(4000, 50, Sp, Low);
			Spilled += static_cast<int64_t>(Sp.size());
			++Rounds;
		}
		std::printf("  avalanche: dug %zu cards at cell (%d,%d) -> moved %d cards in %d rounds, spilled %lld, hole now %.0fcm, uphill %.0f -> %.0fcm\n",
			Dug.size(), Cx, Cy, Total, Rounds, static_cast<long long>(Spilled), Q.CellTopZ(Hole), UpBefore, Q.CellTopZ(Q.CellIndex(Cx - 2, Cy)));
		EXPECT(Total > 0);
		EXPECT(Q.CellCount(Hole) > 0);
		EXPECT(Q.RemainingCards() + Spilled == AfterDig);
		float MaxStep2 = 0.f;
		for (int Y = 1; Y + 1 < Cfg.CellsY; ++Y)
		{
			for (int X = 1; X + 1 < Cfg.CellsX; ++X)
			{
				MaxStep2 = std::max(MaxStep2, Q.CellTopZ(Q.CellIndex(X, Y)) - Q.CellTopZ(Q.CellIndex(X + 1, Y)));
				MaxStep2 = std::max(MaxStep2, Q.CellTopZ(Q.CellIndex(X, Y)) - Q.CellTopZ(Q.CellIndex(X, Y + 1)));
			}
		}
		EXPECT(MaxStep2 <= Limit + 0.1f);
	}

	// カード枚数スライダーを変えるとランキング対象外
	RunSetup S2;
	S2.TotalCards = 500000000;
	PileConfig Cfg2 = MakePileConfig(S2);
	EXPECT(!S2.Ranked);
	PileModel P3;
	P3.Build(Cfg2);
	EXPECT(P3.RemainingCards() == 500000000);
	std::printf("  pile 500M: cells=%dx%d maxTop=%.1fcm\n", Cfg2.CellsX, Cfg2.CellsY, P3.MaxTopZ());
}

static void TestSkills()
{
	// 表の並びが ESkill と一致している
	for (int I = 0; I < NumSkills; ++I) { EXPECT(static_cast<int>(GetSkill(static_cast<ESkill>(I)).Id) == I); }

	SkillTree T;
	T.Reset();
	EXPECT(T.StackSize() == 3);
	EXPECT(T.Check(ESkill::Stack4, 0) == EBuyCheck::NotEnoughChips);
	// 前提のスキルを買うまで開放できない。前提が無いスキルは最初から買える
	EXPECT(T.Check(ESkill::Stack5, 1000000000) == EBuyCheck::NeedRequirement);
	EXPECT(T.Check(ESkill::CollectorRange, 1000000000) == EBuyCheck::NeedRequirement);
	EXPECT(T.Check(ESkill::Generator, 1000000000) == EBuyCheck::Ok);
	EXPECT(T.Buy(ESkill::Haggler, 1000000000) == 4000);
	EXPECT(T.Check(ESkill::Stack5, 1000000000) == EBuyCheck::NeedRequirement);   // 別の系統のスキルでは開かない
	EXPECT(T.Buy(ESkill::Stack4, 1000) == 1000);
	EXPECT(T.Check(ESkill::Stack5, 1000000000) == EBuyCheck::Ok);
	EXPECT(T.StackSize() == 4);
	EXPECT(T.Check(ESkill::Stack4, 1000000000) == EBuyCheck::Owned);
	// ポケット Lv1-5: 価格が上がっていく、1レベルで +15%
	const int64_t P1 = T.Buy(ESkill::Pocket, 1000000000);
	const int64_t P2 = T.Buy(ESkill::Pocket, 1000000000);
	EXPECT(P1 == 5000 && P2 == 11000);
	EXPECT(std::fabs(T.CarryMultiplier() - 1.3f) < 1e-4f);
	for (int L = 3; L <= 5; ++L) { EXPECT(T.Buy(ESkill::Pocket, 1000000000) > 0); }
	EXPECT(T.Check(ESkill::Pocket, 1000000000) == EBuyCheck::MaxLevel);
	EXPECT(T.Check(ESkill::CardHolder, 1000000000) == EBuyCheck::Ok);   // ポケット Lv5 で開放できる
	{ SkillTree Partial; Partial.Buy(ESkill::Pocket, 1000000000); EXPECT(Partial.Check(ESkill::CardHolder, 1000000000) == EBuyCheck::NeedRequirement); }
	T.UnlockAll();
	EXPECT(T.StackSize() == 7);
	EXPECT(std::fabs(T.CarryMultiplier() - 1.75f * 10.f) < 1e-4f);
	EXPECT(T.BatRange() == 125.f);   // コウモリ探知範囲 Lv1
	EXPECT(T.Has(ESkill::Generator) && T.Has(ESkill::Sorter));
	// 本人スキル: Lv0 は倍率 1、Lv3 まで買える (体力アップ・移動速度は最初から買える)
	SkillTree Me;
	EXPECT(Me.MoveSpeed() == 1.f && Me.JumpPower() == 1.f && Me.StaminaRegen() == 1.f && Me.StaminaDrain() == 1.f && Me.BatRange() == 100.f);
	EXPECT(Me.Check(ESkill::Regen, 1000000000) == EBuyCheck::NeedRequirement);   // 体力アップの先
	for (int L = 1; L <= 3; ++L)
	{
		EXPECT(Me.Buy(ESkill::Stamina, 1000000000) > 0);
		EXPECT(Me.Buy(ESkill::Regen, 1000000000) > 0);
	}
	EXPECT(Me.Check(ESkill::Stamina, 1000000000) == EBuyCheck::MaxLevel);
	EXPECT(std::fabs(Me.StaminaDrain() - 1.f / 1.9f) < 1e-4f);
	EXPECT(Me.Check(ESkill::Jump, 1000000000) == EBuyCheck::NeedRequirement);   // 移動速度の先
	SkillTree Me2;
	for (int L = 1; L <= 3; ++L) { EXPECT(Me2.Buy(ESkill::MoveSpeed, 1000000000) > 0); }
	EXPECT(std::fabs(Me2.MoveSpeed() - 1.24f) < 1e-4f);
	EXPECT(Me2.Check(ESkill::MoveSpeed, 1000000000) == EBuyCheck::MaxLevel);
	EXPECT(Me2.Check(ESkill::Jump, 1000000000) == EBuyCheck::Ok);
	// レベル付きスキルの上限 (表と説明の「最大Lv」が一致する)
	EXPECT(GetSkill(ESkill::SorterSpeed).MaxLevel == 10 && GetSkill(ESkill::DroneBox).MaxLevel == 5);
	EXPECT(GetSkill(ESkill::Jump).MaxLevel == 3 && GetSkill(ESkill::BatRange).MaxLevel == 5);
	// 木の形: 位置が範囲内で重ならず、前提のスキルは同じ系統の、より左の列にある (線が左から右へ流れる)
	for (int I = 0; I < NumSkills; ++I)
	{
		const SkillDef& D = GetSkill(static_cast<ESkill>(I));
		if (D.Id == ESkill::Bander) { EXPECT(D.Tier == 0); continue; }
		EXPECT(D.Tier >= 1 && D.Tier <= NumTiers && D.Slot >= 0 && D.Slot < NumSlots);
		for (int J = I + 1; J < NumSkills; ++J)
		{
			const SkillDef& E = GetSkill(static_cast<ESkill>(J));
			EXPECT(!(D.Branch == E.Branch && D.Tier == E.Tier && D.Slot == E.Slot));
		}
		if (D.Requires != ESkill::None)
		{
			const SkillDef& R = GetSkill(D.Requires);
			if (D.Id == ESkill::Conveyor) { EXPECT(R.Id == ESkill::Collector); continue; }
			EXPECT(R.Branch == D.Branch && R.Tier < D.Tier);
		}
	}
	// どの系統にも、最初から買えるスキルが1つ以上ある
	for (int B = 0; B < NumBranches; ++B)
	{
		int Roots = 0;
		for (int I = 0; I < NumSkills; ++I)
		{
			const SkillDef& D = GetSkill(static_cast<ESkill>(I));
			if (static_cast<int>(D.Branch) == B && D.Tier > 0 && D.Requires == ESkill::None) { ++Roots; }
		}
		EXPECT(Roots >= 1);
	}
	// 名前と説明が日英とも入っている
	for (int I = 0; I < NumSkills; ++I)
	{
		EXPECT(GetSkill(static_cast<ESkill>(I)).Name != nullptr);
		SetJapanese(true);
		EXPECT(SkillName(static_cast<ESkill>(I)) != nullptr && SkillDesc(static_cast<ESkill>(I)) != nullptr);
		SetJapanese(false);
	}
	// カードブロワー: Lv1-5、Lv2 が以前の掘る速さ
	SkillTree B;
	EXPECT(B.BlowerLevel() == 0 && B.BlowerPower() == 0.f);
	for (int L = 1; L <= 5; ++L) { EXPECT(B.Buy(ESkill::LeafBlower, 1000000000) > 0); }
	EXPECT(B.BlowerLevel() == 5);
	EXPECT(B.Check(ESkill::LeafBlower, 1000000000) == EBuyCheck::MaxLevel);
	SkillTree B2; B2.Buy(ESkill::LeafBlower, 1000000000); B2.Buy(ESkill::LeafBlower, 1000000000);
	EXPECT(B2.BlowerPower() == 1.f);
}


static Card MakeCard(uint8_t Kind, uint8_t Suit, uint8_t Rank, uint8_t Back, uint8_t Cond = 0, uint8_t JokerId = 0)
{
	Card C; C.Kind = Kind; C.Suit = Suit; C.Rank = Rank; C.Back = Back; C.Condition = Cond; C.JokerId = JokerId; return C;
}

static Card Reg(int Suit, int Rank, int Back, int Cond = 1)
{
	Card C; C.Kind = 0; C.Suit = static_cast<uint8_t>(Suit); C.Rank = static_cast<uint8_t>(Rank); C.Back = static_cast<uint8_t>(Back); C.Condition = static_cast<uint8_t>(Cond); return C;
}

static void TestProcessors()
{
	// 帯掛け機: 絵柄・数字・裏柄は問わず、バラのカード52枚で帯付きセット1個。余りは IN に残る
	ProcessorModel Bander(EProcessor::Bander);
	for (int K = 0; K < 52; ++K) { EXPECT(Bander.Accept(Reg(K % 4, K % 13 + 1, K % 3, K == 7 ? 0 : 2))); }   // 1枚だけ傷んだカード
	for (int K = 0; K < 5; ++K) { EXPECT(Bander.Accept(Reg(0, 1, 2))); }   // 余り
	Bander.Step(0.5f);
	EXPECT(Bander.OutputCount() == 0);   // 帯を掛けている途中
	Bander.Step(4.f);
	EXPECT(Bander.OutputCount() == 1 && Bander.InputCount() == 5);
	Card Set;
	EXPECT(Bander.TakeOutput(Set) && Set.IsBandedSet() && Set.Condition == 0);   // 状態はセットの中でいちばん悪いもの
	// 52枚に足りなければ、いつまでも作らない
	Bander.Step(20.f);
	EXPECT(Bander.OutputCount() == 0 && Bander.InputCount() == 5);
	// ジョーカーなどは素通し
	Card J = Reg(0, 1, 0); J.Kind = 1; J.JokerId = 3;
	EXPECT(Bander.Accept(J) && Bander.OutputCount() == 1);
	// 箱詰め機: 帯付きセット1個が、箱1個になる。ほかは素通し
	ProcessorModel Packer(EProcessor::Packer);
	EXPECT(Packer.Accept(Set) && Packer.Accept(Reg(1, 5, 0)) && Packer.InputCount() == 1 && Packer.OutputCount() == 1);
	Packer.Step(1.f);
	EXPECT(Packer.OutputCount() == 1);
	Packer.Step(1.5f);
	EXPECT(Packer.OutputCount() == 2 && Packer.InputCount() == 0);
	Card Dummy, BoxItem;
	Packer.TakeOutput(Dummy);
	EXPECT(Packer.TakeOutput(BoxItem) && BoxItem.IsBox() && BoxItem.Condition == 0);
	// 帯付け仕分け機: 溜めて、52枚たまるごとに払い出す。ジョーカーは本体に止まる
	ProcessorModel SortB(EProcessor::SortBander);
	for (int K = 0; K < 91; ++K) { EXPECT(SortB.Accept(Reg(K % 4, K % 13 + 1, K % 4, 2))); }
	Card SJ = Reg(0, 1, 0); SJ.Kind = 1; SJ.JokerId = 5;
	SortB.Accept(SJ);
	SortB.Step(0.f, 0.f);
	EXPECT(SortB.OutputCount() == 0 && SortB.InputCount() == 92);   // まだ仕分けていない
	SortB.Step(100.f, 10.f);
	EXPECT(SortB.InputCount() == 0 && SortB.StuckJokers() == 1 && SortB.OutputCount() == 1 && SortB.StackTotal() == 39);
	Card SSet;
	EXPECT(SortB.TakeOutput(SSet) && SSet.IsBandedSet() && SSet.Condition == 2);
	// Lv2 (箱詰め機能) では、帯付きセットの代わりに箱が出る
	ProcessorModel Boxing(EProcessor::SortBander);
	Boxing.SetBoxing(true);
	for (int K = 0; K < 104; ++K) { Boxing.Accept(Reg(0, 1, 0, 1)); }
	Boxing.Step(100.f, 10.f);
	EXPECT(Boxing.OutputCount() == 2);
	Card BoxOut;
	EXPECT(Boxing.TakeOutput(BoxOut) && BoxOut.IsBox() && BoxOut.Condition == 1);
	// 売値: セット額 ($60 x 状態) x 帯 1.3 / 箱 1.8。状態は帯のカードの状態で決まる
	SaleModifiers Mods;
	std::vector<Card> Bag = { SSet };
	const SaleResult SB = SellCards(Bag, 4, Mods);
	EXPECT(SB.BandedSets == 1 && SB.TotalCents == static_cast<int64_t>(std::llround(6000.0 * 1.5 * 1.3)));   // 状態 2 = 美品 x1.5
	Bag = { BoxOut };
	const SaleResult SX = SellCards(Bag, 4, Mods);
	EXPECT(SX.Boxes == 1 && SX.TotalCents == static_cast<int64_t>(std::llround(6000.0 * 1.0 * 1.8)));         // 状態 1 = 普通 x1.0
	// 撤去したとき: 溜まっているカードはバラに、帯・箱は52枚のカードにほどける
	std::vector<Card> Loose;
	SortB.ExpandStacks(Loose);
	EXPECT(Loose.size() == 39);
	std::vector<Card> Spilled;
	ExpandItem(BoxOut, Spilled);
	ExpandItem(Reg(0, 1, 0), Spilled);
	EXPECT(Spilled.size() == 53 && Spilled[0].IsRegular());
}

static void TestRebury()
{
	// 山から出たジョーカーは、別の場所に埋め直せる。そこを掘れば、また出てくる
	PileConfig Cfg;
	Cfg.CellsX = 20; Cfg.CellsY = 20; Cfg.TotalCards = 4000000; Cfg.NumJokers = 3;
	PileModel P;
	P.Build(Cfg);
	const JokerSlot J0 = P.Jokers()[0];
	std::vector<Card> Tmp;
	P.TakeFromCell(J0.Cell, static_cast<int>(P.CellCount(J0.Cell)), Tmp);
	EXPECT(P.Jokers()[0].Spawned);
	EXPECT(P.ReburyJoker(J0.JokerId, 7));
	const JokerSlot N = P.Jokers()[0];
	EXPECT(!N.Spawned && N.JokerId == J0.JokerId);
	std::vector<Card> Dug;
	P.TakeFromCell(N.Cell, static_cast<int>(P.CellCount(N.Cell)), Dug);
	bool bFound = false;
	for (const Card& C : Dug) { if (C.IsJoker() && C.JokerId == J0.JokerId) { bFound = true; } }
	EXPECT(bFound && P.Jokers()[0].Spawned);
	EXPECT(!P.ReburyJoker(99, 1));   // 知らないジョーカーは埋めない
}

static void TestMachines()
{
	// 燃料タンク: 入る枚数に上限、発電した分だけ減る
	FuelTank Tank;
	EXPECT(Tank.Empty() && Tank.RoomCards() == GeneratorHopperCards);
	EXPECT(Tank.Burn(1000) == GeneratorHopperCards && Tank.RoomCards() == 0);
	EXPECT(std::fabs(Tank.Fraction() - 1.f) < 1e-4f);
	EXPECT(std::fabs(Tank.Draw(CardEnergyKws) - CardEnergyKws) < 1e-3f && Tank.RoomCards() == 1);
	EXPECT(Tank.Draw(1.0e9f) > 0.f && Tank.Empty() && Tank.Draw(5.f) == 0.f);

	// 送電: 範囲内の装置だけつながる。足りなければ同じ割合で遅くなる
	std::vector<PowerNode> N(4);
	N[0].bGenerator = true; N[0].CapKw = 10.f; N[0].bHasFuel = true;
	N[1].X = 500.f; N[1].LoadKw = 4.f;
	N[2].X = 800.f; N[2].LoadKw = 6.f;
	N[3].X = 9000.f; N[3].LoadKw = 6.f;   // 遠い
	PowerResult P = SolvePower(N);
	EXPECT(P.Connected[1] && P.Connected[2] && !P.Connected[3]);
	EXPECT(std::fabs(P.Factor[1] - 1.f) < 1e-4f && P.Factor[3] == 0.f);
	EXPECT(std::fabs(P.DrawKw[0] - 10.f) < 1e-3f);
	N[2].LoadKw = 16.f;                   // 合計 20kW > 10kW
	P = SolvePower(N);
	EXPECT(std::fabs(P.Factor[1] - 0.5f) < 1e-4f && std::fabs(P.Factor[2] - 0.5f) < 1e-4f);
	N[0].bHasFuel = false;                // 燃料切れ
	P = SolvePower(N);
	EXPECT(!P.Connected[1] && P.DrawKw[0] == 0.f);
	N[1].LoadKw = 0.f; N[2].LoadKw = 0.f; N[0].bHasFuel = true;
	P = SolvePower(N);
	EXPECT(P.DrawKw[0] == 0.f && P.Factor[1] == 1.f);   // 使っていなければ燃料を減らさない

	// 回収機の範囲・速さ、コンベアの速さ (レベル 0-5)
	EXPECT(std::fabs(CollectorRadiusCm(0) - 120.f) < 1e-3f && std::fabs(CollectorRadiusCm(5) - 270.f) < 1e-3f && CollectorRadiusCm(9) == CollectorRadiusCm(5));
	EXPECT(std::fabs(CollectorCardsPerSec(0) - 25.f) < 1e-3f && std::fabs(CollectorCardsPerSec(5) - 100.f) < 1e-3f);
	EXPECT(std::fabs(ConveyorSpeedCm(0) - 100.f) < 1e-3f && std::fabs(ConveyorSpeedCm(5) - 300.f) < 1e-3f);

	// ドローン: 行動範囲・積載・基地の箱 (レベル 0-5)
	EXPECT(DroneRangeCm(0) == 500.f && DroneRangeCm(5) == 1500.f && DroneRangeCm(9) == 1500.f);
	EXPECT(DroneCapacity(0) == 60 && DroneCapacity(5) == 360);
	EXPECT(DroneBoxCapacity(0) == 300 && DroneBoxCapacity(5) == 1300);
	CardBin Big(10);
	Big.SetCapacity(3);
	EXPECT(Big.Room() == 3);

	// コンベアの長さ: 1/3・2/3・3/3、建設費は長さに比例
	EXPECT(std::fabs(ConveyorLengthForThirds(1) - 100.f) < 1e-3f && std::fabs(ConveyorLengthForThirds(2) - 200.f) < 1e-3f && std::fabs(ConveyorLengthForThirds(3) - 300.f) < 1e-3f);
	EXPECT(ConveyorLengthForThirds(0) == 100.f && ConveyorLengthForThirds(9) == 300.f);
	EXPECT(ConveyorCostCents(300.f) == 3000 && ConveyorCostCents(100.f) == 1000);
	EXPECT(MachineCostCents(EMachine::Collector, 0, 300.f) == 15000 && MachineCostCents(EMachine::Collector, 1, 300.f) == 17300 && MachineCostCents(EMachine::Collector, 10, 300.f) > 50000);   // 台数で上がる
	EXPECT(MachineCostCents(EMachine::Conveyor, 0, 300.f) == 3000 && MachineCostCents(EMachine::Conveyor, 10, 300.f) == 3000);
	{ SkillTree Pr; EXPECT(Pr.NextPrice(ESkill::Collector) == 5000 && Pr.NextPrice(ESkill::Stack5) == 6000 && Pr.NextPrice(ESkill::CollectorRange) == 10000 && Pr.NextPrice(ESkill::SortBander) == 250000 * 2); }   // 1列目はそのまま / 本人はそのまま / 列が進むほど高い

	// 回収機の箱: ジョーカーは箱に残る
	CardBin Bin(3);
	EXPECT(Bin.Add(MakeCard(0, 0, 5, 0)) == 1);
	EXPECT(Bin.Add(MakeCard(1, 0, 1, 0, 0, 7)) == 1);
	EXPECT(Bin.Add(MakeCard(0, 1, 9, 0)) == 1 && Bin.Add(MakeCard(0, 2, 2, 0)) == 0);
	std::vector<Card> Dst;
	EXPECT(Bin.TakeNonJokers(Dst, 10) == 2 && Dst.size() == 2 && Bin.Count() == 1 && Bin.JokerCount() == 1);

	// 仕分け機: 並べて出す・ジョーカーは本体にたまる・速度のレベル
	EXPECT(std::fabs(SorterCardsPerSec(0) - 4.f) < 1e-4f && std::fabs(SorterCardsPerSec(10) - 24.f) < 1e-4f);
	SorterModel S;
	std::vector<Card> Hand = { MakeCard(0, 3, 12, 1), MakeCard(0, 0, 2, 1), MakeCard(1, 0, 1, 0, 0, 4), MakeCard(0, 1, 5, 0), MakeCard(2, 0, 1, 0, 0, 1) };
	EXPECT(S.DepositFrom(Hand) == 5 && Hand.empty() && S.InputCount() == 5);
	EXPECT(S.Step(0.1f, 4.f) == 0);       // 0.4 枚ぶんではまだ1枚も動かない
	EXPECT(S.Step(10.f, 4.f) == 5);
	EXPECT(S.InputCount() == 0 && S.OutputCount() == 4 && S.StuckJokers() == 1);
	for (size_t I = 1; I < S.Out.size(); ++I) { EXPECT(!SortedBefore(S.Out[I], S.Out[I - 1])); }
	EXPECT(S.Out.front().Back == 0 && S.Out.back().Back == 1);
	Card J;
	EXPECT(S.TakeJoker(J) && J.IsJoker() && J.JokerId == 4 && !S.TakeJoker(J));
	std::vector<Card> Got;
	EXPECT(S.TakeTo(Got, 3) == 3 && S.OutputCount() == 1);
	// 箱は満杯になると入らない
	std::vector<Card> Many(SorterBoxCapacity + 50, MakeCard(0, 0, 3, 0));
	EXPECT(S.DepositFrom(Many) == SorterBoxCapacity - 0 && Many.size() == 50);
}

// 仕様書の出現頻度 (7枚・ワンペアなし) をざっと確認する
static void SimulateFrequencies()
{
	Rng R(12345);
	std::map<EHand, int> Count;
	CardStack S(7);
	const int N = 2000000;
	for (int I = 0; I < N; ++I)
	{
		StackResolve Res = S.Push(C(static_cast<int>(R.Below(4)), 1 + static_cast<int>(R.Below(13))), 1.f);
		if (Res.Hand != EHand::None) { ++Count[Res.Hand]; }
	}
	int Total = 0;
	for (auto& KV : Count) { Total += KV.second; }
	std::printf("  hands per picked card (7-card stack, %d picks): any=1/%.1f\n", N, static_cast<double>(N) / Total);
	for (auto& KV : Count)
	{
		std::printf("    %-16s 1/%.0f\n", HandName(KV.first), static_cast<double>(N) / KV.second);
	}
}

#include "core_properties.inl"
#include "machine_tests.inl"

int main(int Argc, char** Argv)
{
	if (Argc == 2 && std::string_view(Argv[1]) == "--transport") { TestTransport(); return Failures ? 1 : 0; }
	const bool Long = Argc == 2 && std::string_view(Argv[1]) == "--long";
	if (Argc != 1 && !Long) { return 2; }
	TestHands();
	TestStack();
	TestSell();
	TestBuffs();
	TestPile();
	TestPileSnapshot();
	TestSkills();
	TestMachines();
	TestRebury();
	TestProcessors();
	TestTransport();
	TestMachineRegressions();
	SimulateFrequencies();
	TestProperties(Long);
	if (Failures == 0) { std::printf("ALL TESTS PASSED\n"); return 0; }
	std::printf("%d FAILURES\n", Failures);
	return 1;
}
