#include "JIPRules.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>

namespace jip
{
	// ======================================================================
	// 役判定
	// ======================================================================
	namespace
	{
		// 整数%の倍率は float の誤差を取り除き、セント未満は合計後に丸める
		double Scale(double Amount, float Multiplier)
		{
			const double Percent = std::round(static_cast<double>(Multiplier) * 100.0);
			if (static_cast<float>(Percent / 100.0) == Multiplier) { return Amount * Percent / 100.0; }
			return Amount * Multiplier;
		}

		int64_t RoundedCents(double Amount)
		{
			if (!(Amount > 0.0)) { return 0; }
			return Amount >= static_cast<double>(INT64_MAX) ? INT64_MAX : std::llround(Amount);
		}

		int RankValue(int Rank) { return Rank == 1 ? 14 : Rank; }

		// RankIdx[r] = ランク r (1..13) のカード添字一覧
		using RankTable = std::array<std::vector<int>, 14>;

		// 一番高いストレートを探す。見つかれば High (5..14) と使うカード添字を返す
		bool FindStraight(const RankTable& RankIdx, int& OutHigh, std::vector<int>& OutUsed)
		{
			for (int High = 14; High >= 5; --High)
			{
				bool Ok = true;
				for (int V = High; V > High - 5; --V)
				{
					const int R = (V == 14 || V == 1) ? 1 : V;
					if (RankIdx[R].empty()) { Ok = false; break; }
				}
				if (Ok)
				{
					OutHigh = High;
					OutUsed.clear();
					for (int V = High; V > High - 5; --V)
					{
						const int R = (V == 14 || V == 1) ? 1 : V;
						OutUsed.push_back(RankIdx[R].front());
					}
					return true;
				}
			}
			return false;
		}

		// ランク値の高い順に並べたランク一覧 (A を先頭に)
		const int RanksHighToLow[13] = { 1, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2 };
	}

	HandResult EvaluateBestHand(const std::vector<Card>& Cards)
	{
		HandResult Result;

		RankTable All;
		std::array<RankTable, 4> BySuit;
		std::array<std::vector<int>, 4> SuitIdx;
		for (int I = 0; I < static_cast<int>(Cards.size()); ++I)
		{
			const Card& C = Cards[I];
			if (!C.IsRegular() || C.Rank < 1 || C.Rank > 13 || C.Suit > 3) { continue; }
			All[C.Rank].push_back(I);
			BySuit[C.Suit][C.Rank].push_back(I);
			SuitIdx[C.Suit].push_back(I);
		}

		// 1) ストレートフラッシュ / ロイヤル
		{
			int BestHigh = 0;
			std::vector<int> BestUsed;
			for (int S = 0; S < 4; ++S)
			{
				int High = 0;
				std::vector<int> Used;
				if (FindStraight(BySuit[S], High, Used) && High > BestHigh)
				{
					BestHigh = High;
					BestUsed = Used;
				}
			}
			if (BestHigh > 0)
			{
				Result.Hand = (BestHigh == 14) ? EHand::RoyalFlush : EHand::StraightFlush;
				Result.Used = BestUsed;
				return Result;
			}
		}

		// 2) フォーカード (同じランク5枚以上でもフォーカード)
		for (int R : RanksHighToLow)
		{
			if (All[R].size() >= 4)
			{
				Result.Hand = EHand::FourOfAKind;
				Result.Used.assign(All[R].begin(), All[R].begin() + 4);
				return Result;
			}
		}

		// 3) フルハウス
		{
			int Trips = 0;
			for (int R : RanksHighToLow)
			{
				if (All[R].size() >= 3) { Trips = R; break; }
			}
			if (Trips != 0)
			{
				for (int R : RanksHighToLow)
				{
					if (R != Trips && All[R].size() >= 2)
					{
						Result.Hand = EHand::FullHouse;
						Result.Used.assign(All[Trips].begin(), All[Trips].begin() + 3);
						Result.Used.insert(Result.Used.end(), All[R].begin(), All[R].begin() + 2);
						return Result;
					}
				}
			}
		}

		// 4) フラッシュ (同じスートで高い順に5枚)
		{
			int BestSuit = -1;
			int BestTop = 0;
			for (int S = 0; S < 4; ++S)
			{
				if (SuitIdx[S].size() >= 5)
				{
					int Top = 0;
					for (int I : SuitIdx[S]) { Top = std::max(Top, RankValue(Cards[I].Rank)); }
					if (Top > BestTop) { BestTop = Top; BestSuit = S; }
				}
			}
			if (BestSuit >= 0)
			{
				std::vector<int> Idx = SuitIdx[BestSuit];
				std::stable_sort(Idx.begin(), Idx.end(), [&Cards](int A, int B)
				{
					return RankValue(Cards[A].Rank) > RankValue(Cards[B].Rank);
				});
				Result.Hand = EHand::Flush;
				Result.Used.assign(Idx.begin(), Idx.begin() + 5);
				return Result;
			}
		}

		// 5) ストレート
		{
			int High = 0;
			std::vector<int> Used;
			if (FindStraight(All, High, Used))
			{
				Result.Hand = EHand::Straight;
				Result.Used = Used;
				return Result;
			}
		}

		// 6) スリーカード
		for (int R : RanksHighToLow)
		{
			if (All[R].size() >= 3)
			{
				Result.Hand = EHand::ThreeOfAKind;
				Result.Used.assign(All[R].begin(), All[R].begin() + 3);
				return Result;
			}
		}

		// 7) ツーペア
		{
			int First = 0;
			for (int R : RanksHighToLow)
			{
				if (All[R].size() >= 2)
				{
					if (First == 0)
					{
						First = R;
					}
					else
					{
						Result.Hand = EHand::TwoPair;
						Result.Used.assign(All[First].begin(), All[First].begin() + 2);
						Result.Used.insert(Result.Used.end(), All[R].begin(), All[R].begin() + 2);
						return Result;
					}
				}
			}
		}

		return Result;
	}

	int64_t HandBonusCents(EHand Hand)
	{
		switch (Hand)
		{
		case EHand::TwoPair: return 100;
		case EHand::ThreeOfAKind: return 200;
		case EHand::Straight: return 300;
		case EHand::Flush: return 400;
		case EHand::FullHouse: return 600;
		case EHand::FourOfAKind: return 1000;
		case EHand::StraightFlush: return 2500;
		case EHand::RoyalFlush: return 5000;
		default: return 0;
		}
	}

	const char* HandName(EHand Hand)
	{
		switch (Hand)
		{
		case EHand::TwoPair: return "Two Pair";
		case EHand::ThreeOfAKind: return "Three of a Kind";
		case EHand::Straight: return "Straight";
		case EHand::Flush: return "Flush";
		case EHand::FullHouse: return "Full House";
		case EHand::FourOfAKind: return "Four of a Kind";
		case EHand::StraightFlush: return "Straight Flush";
		case EHand::RoyalFlush: return "Royal Flush";
		default: return "";
		}
	}

	// ======================================================================
	// スタック
	// ======================================================================
	StackResolve CardStack::Push(const Card& InCard, float BonusMultiplier)
	{
		StackResolve Out;
		// まとめて判定: 満杯になるまで貯めて、満杯になった瞬間に1回だけ判定する (テキサスホールデムと同じ)。
		// 途中で判定しないので、スリーカードより強い役 (フルハウス・フォーカード) が先に消えない
		Items.push_back(InCard);
		if (static_cast<int>(Items.size()) < Capacity)
		{
			return Out;
		}

		Out.Resolved = true;
		const HandResult HR = EvaluateBestHand(Items);
		if (HR.Hand != EHand::None)
		{
			Out.Hand = HR.Hand;
			// 使用済みだけの役も、カードは同じように所持へ移す
			if (std::any_of(HR.Used.begin(), HR.Used.end(), [this](int I) { return !Items[I].HandPaid; }))
			{
				Out.BonusCents = RoundedCents(Scale(static_cast<double>(HandBonusCents(HR.Hand)), BonusMultiplier));
			}
			std::vector<int> Used = HR.Used;
			std::sort(Used.begin(), Used.end(), std::greater<int>());
			// 古い順を保って所持へ
			std::vector<int> Asc(Used.rbegin(), Used.rend());
			for (int I : Asc) { Items[I].HandPaid = 1; Out.ToHeld.push_back(Items[I]); }
			for (int I : Used) { Items.erase(Items.begin() + I); }
		}
		else
		{
			// 役が無ければ、貯めたカードは全部所持へ (右手は空になる)
			Out.ToHeld = Items;
			Items.clear();
		}
		return Out;
	}

	bool CardStack::TakeNewest(Card& Out)
	{
		if (Items.empty()) { return false; }
		Out = Items.back();
		Items.pop_back();
		return true;
	}

	// ======================================================================
	// 売却
	// ======================================================================
	SaleResult SellCards(const std::vector<Card>& Cards, int NumBacks, const SaleModifiers& Mods)
	{
		SaleResult Out;
		(void)NumBacks; // 裏柄の種類数は将来の相場変動で使う
		// バラのカード: 絵柄・数字は問わず、52枚で1セット。同じ裏柄だけで52枚そろえば $120、裏柄が混ざれば $60
		struct Loose { uint8_t Cond; uint8_t Rank; };
		std::vector<std::vector<Loose>> ByBack(MaxBacks);
		double ItemsTotal = 0.0;
		for (const Card& C : Cards)
		{
			// 帯付きセット・紙箱入りセットは、そのままの値段 (同じ裏柄 $120 / 混在 $60) x 状態 x 帯 1.3 / 箱 1.8
			if (C.IsBandedSet() || C.IsBox())
			{
				const double Base = C.Suit != 0 ? Scale(PriceSameBackSetCents, Mods.SameBackSet) : static_cast<double>(PriceMixedSetCents);
				const double Packed = Scale(Scale(Base, ConditionMultiplier(C.Condition)), C.IsBox() ? BoxMultiplier : BandMultiplier);
				ItemsTotal += Scale(Scale(Packed, Mods.SetPrice), Mods.PackedSet);
				if (C.IsBox()) { ++Out.Boxes; } else { ++Out.BandedSets; }
				continue;
			}
			if (!C.IsRegular())
			{
				++Out.JunkCards;
				continue;
			}
			ByBack[C.Back % MaxBacks].push_back({ C.Condition, C.Rank });
		}
		auto BestFirst = [](std::vector<Loose>& V)
		{
			std::stable_sort(V.begin(), V.end(), [](const Loose& A, const Loose& B) { return A.Cond > B.Cond; });
		};

		double Total = ItemsTotal;

		// 1) 同じ裏柄の52枚セット (状態のよいカード同士でまとめる。セットの状態は一番悪いカード)
		std::vector<Loose> Pool;
		for (auto& V : ByBack)
		{
			BestFirst(V);
			size_t Pos = 0;
			while (!Mods.bAutomatic && V.size() - Pos >= 52)
			{
				Total += Scale(Scale(Scale(PriceSameBackSetCents, ConditionMultiplier(V[Pos + 51].Cond)), Mods.SameBackSet), Mods.SetPrice);
				++Out.SameBackSets;
				Pos += 52;
			}
			Pool.insert(Pool.end(), V.begin() + static_cast<std::ptrdiff_t>(Pos), V.end());
		}

		// 2) 裏柄が混ざった52枚セット
		BestFirst(Pool);
		size_t Pos = 0;
		while (!Mods.bAutomatic && Pool.size() - Pos >= 52)
		{
			Total += Scale(Scale(PriceMixedSetCents, ConditionMultiplier(Pool[Pos + 51].Cond)), Mods.SetPrice);
			++Out.MixedSets;
			Pos += 52;
		}

		// 3) 残りはバラ売り
		for (; Pos < Pool.size(); ++Pos)
		{
			const float Face = (Pool[Pos].Rank >= 11) ? Mods.FaceCards : 1.0f;
			Total += Scale(Scale(PriceLooseCents, ConditionMultiplier(Pool[Pos].Cond)), Face);
			++Out.LooseCards;
		}

		Out.TotalCents = RoundedCents(Scale(Scale(Scale(Total, Mods.Haggler), Mods.AllIncome), Mods.Difficulty));
		return Out;
	}

	// ======================================================================
	// ジョーカー
	// ======================================================================
	const std::array<JokerDef, NumJokerTypes>& JokerCatalog()
	{
		static const std::array<JokerDef, NumJokerTypes> Catalog = { {
			{ 1, "The Runner", ERarity::Common, EBuff::MoveSpeed, 0.15f, "Move speed +15%", "移動速度 +15%" },
			{ 2, "The Mole", ERarity::Common, EBuff::DigSpeed, 0.20f, "Dig speed +20%", "掘る速度 +20%" },
			{ 3, "The Hoarder", ERarity::Common, EBuff::HeldCapacity, 0.50f, "Carry capacity +50%", "所持ゲージの上限 +50%" },
			{ 4, "The Magician", ERarity::Common, EBuff::PickRange, 0.25f, "Pick-up range +25%", "カードを拾う範囲 +25%" },
			{ 5, "The Miser", ERarity::Uncommon, EBuff::AllIncome, 0.08f, "All chip income +8%", "すべてのチップ収入 +8%" },
			{ 6, "The Gambler", ERarity::Uncommon, EBuff::HandBonus, 0.50f, "Poker hand bonus +50%", "ポーカー役ボーナス +50%" },
			{ 7, "The Packer", ERarity::Uncommon, EBuff::PackedSetPrice, 0.15f, "Banded / boxed sets sell for +15%", "帯付き・箱入りセットの買取額 +15%" },
			{ 8, "The Foreman", ERarity::Rare, EBuff::MachineSpeed, 0.20f, "Collectors, conveyors and sorters work 20% faster", "回収機・コンベア・仕分け機などの速さ +20%" },
			{ 9, "The Seer", ERarity::Rare, EBuff::BatAlways, 1.0f, "The Bat Plush takes wing at your side. Joker range +1 m", "コウモリが羽を広げて、いつも横を飛ぶ。探知範囲 +1m" },
			{ 10, "The Dealer", ERarity::Legendary, EBuff::ToolBoost, 0.20f, "Vacuum capacity +50%, vacuum and blower range +20%", "掃除機の容量 +50%、掃除機とブロアーの範囲 +20%" },
		} };
		return Catalog;
	}

	const JokerDef* FindJoker(int Id)
	{
		if (Id < 1 || Id > NumJokerTypes) { return nullptr; }
		return &JokerCatalog()[Id - 1];
	}

	const char* RarityName(ERarity R)
	{
		switch (R)
		{
		case ERarity::Uncommon: return "Uncommon";
		case ERarity::Rare: return "Rare";
		case ERarity::Legendary: return "Legendary";
		default: return "Common";
		}
	}

	BuffState ComputeBuffs(const std::vector<int>& FoundJokerIds)
	{
		BuffState B;
		for (int Id : FoundJokerIds)
		{
			const JokerDef* J = FindJoker(Id);
			if (!J) { continue; }
			const float V = J->Value;
			switch (J->Buff)
			{
			case EBuff::MoveSpeed: B.MoveSpeed += V; break;
			case EBuff::DigSpeed: B.DigSpeed += V; break;
			case EBuff::HeldCapacity: B.HeldCapacity += V; break;
			case EBuff::PickRange: B.PickRange += V; break;
			case EBuff::AllIncome: B.AllIncome += Scale(1.0, V); break;
			case EBuff::HandBonus: B.HandBonus += V; break;
			case EBuff::PackedSetPrice: B.PackedSetPrice += V; break;
			case EBuff::MachineSpeed: B.MachineSpeed += V; break;
			case EBuff::BatAlways: B.BatAlways = true; B.BatRange += 100.f * V; break;
			case EBuff::ToolBoost: B.ToolRange += V; B.VacuumCapacity += 0.5f; break;
			}
		}
		return B;
	}

	// ======================================================================
	// ステージと難易度
	// ======================================================================
	const StageDef& GetStage(EStage S)
	{
		static const StageDef Stages[4] = {
			{ EStage::Apartment, "Apartment", 10000000, 2, 1200.f },
			{ EStage::Casino, "Casino", 20000000, 4, 1600.f },
			{ EStage::Factory, "Factory", 50000000, 6, 2400.f },
			{ EStage::Kowloon, "Kowloon", 100000000, 10, 3000.f },
		};
		return Stages[std::clamp(static_cast<int>(S), 0, 3)];
	}

	const DifficultyDef& GetDifficulty(EDifficulty D)
	{
		static const DifficultyDef Diffs[4] = {
			{ EDifficulty::Easy, "Easy", 0.5f, -1, 10, 0.8f },
			{ EDifficulty::Normal, "Normal", 1.0f, 0, 10, 1.0f },
			{ EDifficulty::Hard, "Hard", 2.0f, 2, 10, 1.5f },
			{ EDifficulty::Insane, "Insane", 5.0f, 4, 10, 2.5f },
		};
		return Diffs[std::clamp(static_cast<int>(D), 0, 3)];
	}

	PileConfig MakePileConfig(RunSetup& InOutSetup)
	{
		const StageDef& S = GetStage(InOutSetup.Stage);
		const DifficultyDef& D = GetDifficulty(InOutSetup.Difficulty);
		const int64_t Standard = static_cast<int64_t>(static_cast<double>(S.StandardCards) * D.CardMultiplier);

		if (InOutSetup.TotalCards <= 0)
		{
			InOutSetup.TotalCards = Standard;
		}
		InOutSetup.TotalCards = std::clamp<int64_t>(InOutSetup.TotalCards, 1000, MaxCardsSlider);
		if (!IsRankedCardCount(InOutSetup.TotalCards) && InOutSetup.TotalCards != Standard)
		{
			InOutSetup.Ranked = false; // ニューゲームの3つの大きさ (200万 / 2000万 / 2億) 以外の枚数は対象外
		}
		if (InOutSetup.Seed == 0)
		{
			char Buf[64];
			std::snprintf(Buf, sizeof(Buf), "JIP-v1-%s-%s", S.Name, D.Name);
			InOutSetup.Seed = SeedFromString(Buf);
		}
		else
		{
			InOutSetup.Ranked = false; // 任意シードは対象外 (デイリーは別枠で扱う)
		}

		PileConfig C;
		C.TotalCards = InOutSetup.TotalCards;
		C.Seed = InOutSetup.Seed;
		C.NumBacks = std::clamp(S.StandardBacks + D.BackDelta, 1, MaxBacks);
		C.NumJokers = D.Jokers;
		C.CellSize = 20.f;
		C.CardsPerCellPerCm = 40.f;

		// 枚数が増えたら、高さと広さの両方に振り分ける (体積の立方根で広げる)
		const double Ratio = static_cast<double>(C.TotalCards) / static_cast<double>(S.StandardCards);
		const float Size = S.FloorSizeCm * static_cast<float>(std::max(0.5, std::cbrt(Ratio)));
		C.CellsX = std::max(8, static_cast<int>(std::ceil(Size / C.CellSize)));
		C.CellsY = C.CellsX;
		C.OriginX = -static_cast<float>(C.CellsX) * C.CellSize * 0.5f;
		C.OriginY = -static_cast<float>(C.CellsY) * C.CellSize * 0.5f;
		C.FloorZ = 0.f;
		return C;
	}
}
