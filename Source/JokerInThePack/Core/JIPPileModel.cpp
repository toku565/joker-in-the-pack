#include "JIPPileModel.h"

#include <algorithm>
#include <cmath>

namespace jip
{
	void PileModel::Build(const PileConfig& InConfig)
	{
		Cfg = InConfig;
		// JokerKey の上位24ビットがセル、下位40ビットが深さ
		if (Cfg.CellsX <= 0 || Cfg.CellsY <= 0 || static_cast<int64_t>(Cfg.CellsX) * Cfg.CellsY > (1LL << 24)
			|| Cfg.TotalCards < 0 || Cfg.TotalCards >= (1LL << 40) || !std::isfinite(Cfg.CellSize) || Cfg.CellSize <= 0.f
			|| !std::isfinite(Cfg.CardsPerCellPerCm) || Cfg.CardsPerCellPerCm <= 0.f)
		{
			Cfg = PileConfig{};
			Cfg.TotalCards = 0;
		}
		if (Cfg.NumBacks < 1) { Cfg.NumBacks = 1; }
		if (Cfg.NumBacks > MaxBacks) { Cfg.NumBacks = MaxBacks; }
		if (Cfg.NumJokers < 0) { Cfg.NumJokers = 0; }
		if (Cfg.NumJokers > 10) { Cfg.NumJokers = 10; }

		const int N = NumCells();
		Initial.assign(N, 0);
		Taken.assign(N, 0);
		Returned.clear();
		ReturnedPacks.clear();
		ReturnCounts.assign(N, 0);
		JokerLookup.clear();
		JokerSlots.clear();
		DirtyFlags.assign(N, 0);
		DirtyList.clear();
		RelaxQueue.clear();
		RelaxFlags.assign(N, 0);
		RelaxHead = 0;

		Remaining = 0;
		if (Cfg.TotalCards == 0) { return; }

		// ---- 山の形: 天井近くまで積み上がった急な円すい (頂上が一番急で、すそ野はなだらか) ----
		//   高さ h(r) = H * (1 - r/R)^1.25。体積 V = 0.8593 * H * R^2、頂上付近の傾き = 1.25 * H / R
		//   傾き PeakSlope になるように R を決める (H は枚数から自動で決まる)
		Rng R(HashCombine(Cfg.Seed, 0x5A17ull));
		const float W = static_cast<float>(Cfg.CellsX) * Cfg.CellSize;
		const float H = static_cast<float>(Cfg.CellsY) * Cfg.CellSize;
		const float Cx = Cfg.OriginX + W * 0.5f;
		const float Cy = Cfg.OriginY + H * 0.5f;
		const double Volume = static_cast<double>(Cfg.TotalCards) / Cfg.CardsPerCellPerCm * Cfg.CellSize * Cfg.CellSize;
		// 標準 (2000万枚) より大きな山は、頂上の傾きを少し緩める (安息角ぎりぎりだと、起動後に山の上から延々と崩れ続けて重くなる)
		const double Slope = std::max(0.2, std::min(static_cast<double>(Cfg.PeakSlope), Cfg.TotalCards > 22000000 ? 1.12 : 100.0));
		double Radius = std::cbrt(Volume / (0.8593 * 0.8 * Slope));
		Radius = std::min(Radius, 0.46 * std::min(W, H));
		// 頂上を少しずらし、すそ野をいびつにする (毎回まったく同じ円すいにならないように)
		const float PeakX = Cx + R.Range(-0.03f, 0.03f) * W;
		const float PeakY = Cy + R.Range(-0.03f, 0.03f) * H;
		const double Ph = static_cast<double>(Cfg.Seed % 1000) * 0.01;
		// うねりの傾きは (振幅 x 高さ) に比例する。標準 (2000万枚、高さ約630cm) より高い山では、振幅を下げて傾きを揃える
		// (そうしないと安息角を超えた所が、起動後に山の上から延々と崩れ続ける)
		const double HeightEst = Slope * Radius / 1.25;
		const double UndulationAmp = 0.04 * std::min(1.0, 640.0 / std::max(HeightEst, 1.0));

		std::vector<double> Weights(N, 0.0);
		double Sum = 0.0;
		for (int CY = 0; CY < Cfg.CellsY; ++CY)
		{
			for (int CX = 0; CX < Cfg.CellsX; ++CX)
			{
				const int C = CellIndex(CX, CY);
				float X, Y;
				CellCenter(C, X, Y);
				const double DX = X - PeakX;
				const double DY = Y - PeakY;
				const double Ang = std::atan2(DY, DX);
				// 方角によってすそ野の広さを ±8% 変える
				const double Rr = Radius * (1.0 + 0.05 * std::sin(Ang * 3.0 + Ph) + 0.03 * std::cos(Ang * 5.0 - Ph * 2.0));
				const double U = std::sqrt(DX * DX + DY * DY) / Rr;
				if (U >= 1.0) { continue; }
				double Wt = std::pow(1.0 - U, 1.25);
				// なだらかなうねり
				Wt *= 1.0 + UndulationAmp * std::sin(X * 0.011 + Ph) * std::cos(Y * 0.013 - Ph);
				Weights[C] = Wt;
			}
		}
		// 3x3 の平均を2回かけて表面をならす
		for (int Pass = 0; Pass < 2; ++Pass)
		{
			std::vector<double> Tmp(Weights);
			for (int CY = 0; CY < Cfg.CellsY; ++CY)
			{
				for (int CX = 0; CX < Cfg.CellsX; ++CX)
				{
					double Acc = 0.0;
					int Cnt = 0;
					for (int DY = -1; DY <= 1; ++DY)
					{
						for (int DX = -1; DX <= 1; ++DX)
						{
							const int NX = CX + DX;
							const int NY = CY + DY;
							if (NX < 0 || NY < 0 || NX >= Cfg.CellsX || NY >= Cfg.CellsY) { continue; }
							Acc += Tmp[CellIndex(NX, NY)];
							++Cnt;
						}
					}
					Weights[CellIndex(CX, CY)] = Acc / Cnt;
				}
			}
		}
		for (int C = 0; C < N; ++C)
		{
			if (Weights[C] < 0.004) { Weights[C] = 0.0; }
			Sum += Weights[C];
		}

		// ---- 合計がちょうど TotalCards になるように配分 ----
		int64_t Assigned = 0;
		if (Sum > 0.0)
		{
			for (int C = 0; C < N; ++C)
			{
				Initial[C] = static_cast<int64_t>(std::floor(static_cast<double>(Cfg.TotalCards) * Weights[C] / Sum));
				Assigned += Initial[C];
			}
			int64_t Rest = Cfg.TotalCards - Assigned;
			int Guard = 0;
			while (Rest > 0 && Guard < N * 4)
			{
				const int C = static_cast<int>(R.Below(static_cast<uint64_t>(N)));
				if (Weights[C] > 0.0)
				{
					++Initial[C];
					--Rest;
				}
				++Guard;
			}
			// 念のため (重みがほぼ0のとき)
			for (int C = 0; Rest > 0 && C < N; ++C)
			{
				if (Weights[C] > 0.0) { ++Initial[C]; --Rest; }
			}
		}
		else
		{
			// 小さい山がセルの中心に届かない場合
			Initial[CellIndex(Cfg.CellsX / 2, Cfg.CellsY / 2)] = Cfg.TotalCards;
		}
		for (int C = 0; C < N; ++C) { Remaining += Initial[C]; }

		PlaceJokers();
	}

	bool PileModel::ReburyJoker(int JokerId, uint64_t Seed)
	{
		int Idx = -1;
		for (size_t I = 0; I < JokerSlots.size(); ++I)
		{
			if (JokerSlots[I].JokerId == JokerId) { Idx = static_cast<int>(I); break; }
		}
		const int N = NumCells();
		if (Idx < 0 || !JokerSlots[Idx].Spawned || N <= 0) { return false; }
		Rng R(HashCombine(Cfg.Seed ^ Seed, 0xB0B1ull + static_cast<uint64_t>(JokerId)));
		for (int Try = 0; Try < 4000; ++Try)
		{
			const int Cell = static_cast<int>(R.Below(static_cast<uint64_t>(N)));
			const int64_t Rem = Initial[Cell] - Taken[Cell];
			if (Rem < 20) { continue; }
			// 取り残された元のカードの、表面すぐ (上 10%) を避けた中ほどの深さ
			const int64_t MinDepth = Taken[Cell] + Rem / 10;
			const int64_t Depth = MinDepth + static_cast<int64_t>(R.Below(static_cast<uint64_t>(Initial[Cell] - MinDepth)));
			const uint64_t Key = JokerKey(Cell, Depth);
			if (JokerLookup.count(Key)) { continue; }
			// 埋める位置にあった札を表面に戻す
			ReturnToCell(Cell, GenerateCard(Cell, Depth));
			JokerSlot& S = JokerSlots[Idx];
			auto Old = JokerLookup.find(JokerKey(S.Cell, S.Depth));
			if (Old != JokerLookup.end() && Old->second == Idx) { JokerLookup.erase(Old); }
			S.Cell = Cell;
			S.Depth = Depth;
			S.Spawned = false;
			CellCenter(Cell, S.X, S.Y);
			S.Z = Cfg.FloorZ + static_cast<float>(Initial[Cell] - Depth) / Cfg.CardsPerCellPerCm;
			JokerLookup[Key] = Idx;
			return true;
		}
		return false;
	}

	bool PileModel::SurfaceJoker(int Cell, Card& Out, int PreferId)
	{
		if (Cell < 0 || Cell >= NumCells() || Taken[Cell] >= Initial[Cell]) { return false; }
		const uint64_t NewKey = JokerKey(Cell, Taken[Cell]);
		if (JokerLookup.count(NewKey)) { return false; }
		int Idx = -1;
		for (size_t I = 0; I < JokerSlots.size(); ++I)
		{
			if (!JokerSlots[I].Spawned && JokerSlots[I].JokerId == PreferId) { Idx = static_cast<int>(I); break; }
		}
		for (size_t I = 0; I < JokerSlots.size() && Idx < 0; ++I)
		{
			if (!JokerSlots[I].Spawned) { Idx = static_cast<int>(I); break; }
		}
		if (Idx < 0) { return false; }
		JokerSlot& S = JokerSlots[Idx];
		auto Old = JokerLookup.find(JokerKey(S.Cell, S.Depth));
		if (Old != JokerLookup.end() && Old->second == Idx) { JokerLookup.erase(Old); }
		S.Cell = Cell;
		S.Depth = Taken[Cell];
		JokerLookup[NewKey] = Idx;
		// 上に戻した札を残し、元の山から1枚だけ取り出す
		Out = GenerateCard(Cell, S.Depth);
		S.Spawned = true;
		++Taken[Cell];
		--Remaining;
		MarkDirty(Cell);
		return true;
	}

	void PileModel::PlaceJokers()
	{
		if (Remaining <= 0 || Cfg.NumJokers <= 0) { return; }

		Rng R(HashCombine(Cfg.Seed, 0x10CEull));
		// 1ランの中で同じ種類は出ない: 1..10 をシャッフルして先頭 NumJokers 個
		std::vector<int> Ids;
		for (int I = 1; I <= 10; ++I) { Ids.push_back(I); }
		for (int I = 9; I > 0; --I)
		{
			const int J = static_cast<int>(R.Below(static_cast<uint64_t>(I + 1)));
			std::swap(Ids[I], Ids[J]);
		}

		// 累積和でセルを重み付き抽選
		const int N = NumCells();
		std::vector<int64_t> Cum(N, 0);
		int64_t Acc = 0;
		for (int C = 0; C < N; ++C) { Acc += Initial[C]; Cum[C] = Acc; }

		int Placed = 0;
		int Guard = 0;
		auto Place = [&](int Cell, int64_t Depth)
		{
			const uint64_t Key = JokerKey(Cell, Depth);
			if (JokerLookup.count(Key)) { return; }
			JokerSlot S;
			S.JokerId = Ids[Placed++];
			S.Cell = Cell;
			S.Depth = Depth;
			CellCenter(Cell, S.X, S.Y);
			S.Z = Cfg.FloorZ + static_cast<float>(Initial[Cell] - Depth) / Cfg.CardsPerCellPerCm;
			JokerLookup[Key] = static_cast<int>(JokerSlots.size());
			JokerSlots.push_back(S);
		};
		const int Target = static_cast<int>(std::min<int64_t>(Cfg.NumJokers, Remaining));
		while (Placed < Target && Guard < 10000)
		{
			++Guard;
			const int64_t Pick = static_cast<int64_t>(R.Below(static_cast<uint64_t>(Acc)));
			const int Cell = static_cast<int>(std::upper_bound(Cum.begin(), Cum.end(), Pick) - Cum.begin());
			if (Cell < 0 || Cell >= N || Initial[Cell] < 10) { continue; }
			// 表面すぐには置かない (上 10% は避ける)
			const int64_t MinDepth = Initial[Cell] / 10;
			const int64_t Depth = MinDepth + static_cast<int64_t>(R.Below(static_cast<uint64_t>(Initial[Cell] - MinDepth)));
			Place(Cell, Depth);
		}
		// ごく小さな山では、浅いセルも使って残りを置く
		for (int Cell = 0; Placed < Target && Cell < N; ++Cell)
		{
			for (int64_t Depth = Initial[Cell]; Placed < Target && Depth > 0; ) { Place(Cell, --Depth); }
		}
	}

	bool PileModel::WorldToCell(float X, float Y, int& OutCX, int& OutCY) const
	{
		const float FX = (X - Cfg.OriginX) / Cfg.CellSize;
		const float FY = (Y - Cfg.OriginY) / Cfg.CellSize;
		if (!(FX >= 0.f && FY >= 0.f && FX < static_cast<float>(Cfg.CellsX) && FY < static_cast<float>(Cfg.CellsY))) { return false; }
		OutCX = static_cast<int>(FX);
		OutCY = static_cast<int>(FY);
		return OutCX < Cfg.CellsX && OutCY < Cfg.CellsY;
	}

	void PileModel::CellCenter(int Cell, float& OutX, float& OutY) const
	{
		const int CX = Cell % Cfg.CellsX;
		const int CY = Cell / Cfg.CellsX;
		OutX = Cfg.OriginX + (static_cast<float>(CX) + 0.5f) * Cfg.CellSize;
		OutY = Cfg.OriginY + (static_cast<float>(CY) + 0.5f) * Cfg.CellSize;
	}

	void PileModel::ExportState(PileSnapshot& Out, bool IncludePacks) const
	{
		Out.Taken = Taken;
		Out.ReturnedCells.clear();
		Out.ReturnedCards.clear();
		for (const auto& KV : Returned)
		{
			Out.ReturnedCells.push_back(KV.first);
			Out.ReturnedCards.push_back(KV.second);
		}
		Out.Jokers = JokerSlots;
		if (IncludePacks) { Out.ReturnedPacks = ReturnedPacks; }
		else { Out.ReturnedPacks.clear(); }
	}

	bool PileModel::ImportState(const PileSnapshot& In)
	{
		const int N = NumCells();
		if (static_cast<int>(In.Taken.size()) != N || In.Jokers.size() != JokerSlots.size() || In.ReturnedCells.size() != In.ReturnedCards.size()) { return false; }
		for (int C = 0; C < N; ++C)
		{
			if (In.Taken[C] < 0 || In.Taken[C] > Initial[C]) { return false; }
		}
		// 検証中に失敗しても元の山は変えない
		decltype(Returned) NewReturned;
		for (size_t I = 0; I < In.ReturnedCells.size(); ++I)
		{
			if (In.ReturnedCells[I] < 0 || In.ReturnedCells[I] >= N) { return false; }
			if (!NewReturned.emplace(In.ReturnedCells[I], In.ReturnedCards[I]).second) { return false; }
		}
		decltype(JokerLookup) NewLookup;
		bool Seen[11] = {};
		for (size_t I = 0; I < In.Jokers.size(); ++I)
		{
			const JokerSlot& J = In.Jokers[I];
			if (J.Cell < 0 || J.Cell >= N || J.Depth < 0 || J.Depth >= Initial[J.Cell]
				|| J.Spawned != (J.Depth < In.Taken[J.Cell]) || J.JokerId < 1 || J.JokerId > 10 || Seen[J.JokerId]
				|| !std::isfinite(J.X) || !std::isfinite(J.Y) || !std::isfinite(J.Z)) { return false; }
			Seen[J.JokerId] = true;
			if (!NewLookup.emplace(JokerKey(J.Cell, J.Depth), static_cast<int>(I)).second) { return false; }
		}
		Taken = In.Taken;
		Returned.swap(NewReturned);
		ReturnedPacks = In.ReturnedPacks;
		ReturnCounts.assign(N, 0);
		for (const auto& KV : Returned) { ReturnCounts[KV.first] = static_cast<int64_t>(KV.second.size()); }
		JokerSlots = In.Jokers;
		JokerLookup.swap(NewLookup);
		Remaining = 0;
		for (int C = 0; C < N; ++C)
		{
			Remaining += CellCount(C);
			MarkDirty(C);
		}
		return true;
	}

	int64_t PileModel::CellCount(int Cell) const
	{
		if (Cell < 0 || Cell >= NumCells()) { return 0; }
		return Initial[Cell] - Taken[Cell] + ReturnCounts[Cell];
	}

	float PileModel::CellTopZ(int Cell) const
	{
		return Cfg.FloorZ + static_cast<float>(CellCount(Cell)) / Cfg.CardsPerCellPerCm;
	}

	float PileModel::SurfaceVertexZ(int Cell) const
	{
		// 空のセルは床より少し下 (メッシュと同じ値)
		const int64_t Count = CellCount(Cell);
		return Count > 0 ? Cfg.FloorZ + static_cast<float>(Count) / Cfg.CardsPerCellPerCm : Cfg.FloorZ - EmptyCellDrop;
	}

	bool PileModel::SurfaceAt(float X, float Y, float& OutZ, float& OutSlopeX, float& OutSlopeY) const
	{
		// 描画メッシュと同じ三角形分割 (対角線 V00-V11) で補間する。
		// 双線形だとメッシュとずれて、カードが山の表面にめり込み半透明に見える。
		const float FX = (X - Cfg.OriginX) / Cfg.CellSize - 0.5f;
		const float FY = (Y - Cfg.OriginY) / Cfg.CellSize - 0.5f;
		if (!std::isfinite(FX) || !std::isfinite(FY) || FX < 0.f || FY < 0.f || FX > static_cast<float>(Cfg.CellsX - 1) || FY > static_cast<float>(Cfg.CellsY - 1))
		{
			OutZ = Cfg.FloorZ - EmptyCellDrop;
			OutSlopeX = 0.f;
			OutSlopeY = 0.f;
			return false;
		}
		const int X0 = std::min(static_cast<int>(FX), Cfg.CellsX - 2);
		const int Y0 = std::min(static_cast<int>(FY), Cfg.CellsY - 2);
		const float TX = std::clamp(FX - static_cast<float>(X0), 0.f, 1.f);
		const float TY = std::clamp(FY - static_cast<float>(Y0), 0.f, 1.f);
		const float H00 = SurfaceVertexZ(CellIndex(X0, Y0));
		const float H10 = SurfaceVertexZ(CellIndex(X0 + 1, Y0));
		const float H01 = SurfaceVertexZ(CellIndex(X0, Y0 + 1));
		const float H11 = SurfaceVertexZ(CellIndex(X0 + 1, Y0 + 1));
		float A, B;
		if (TY >= TX) { A = H11 - H01; B = H01 - H00; }
		else { A = H10 - H00; B = H11 - H10; }
		OutZ = H00 + A * TX + B * TY;
		OutSlopeX = A / Cfg.CellSize;
		OutSlopeY = B / Cfg.CellSize;
		return true;
	}

	float PileModel::HeightAt(float X, float Y) const
	{
		float Z, SX, SY;
		SurfaceAt(X, Y, Z, SX, SY);
		return std::max(Z, Cfg.FloorZ);
	}

	void PileModel::NormalAt(float X, float Y, float& OutNX, float& OutNY, float& OutNZ) const
	{
		float Z, SX, SY;
		SurfaceAt(X, Y, Z, SX, SY);
		const float Len = std::sqrt(SX * SX + SY * SY + 1.f);
		OutNX = -SX / Len;
		OutNY = -SY / Len;
		OutNZ = 1.f / Len;
	}

	Card PileModel::GenerateCard(int Cell, int64_t Depth) const
	{
		Card C;
		auto It = JokerLookup.find(JokerKey(Cell, Depth));
		const uint64_t H = HashCombine(Cfg.Seed, JokerKey(Cell, Depth));
		C.Back = static_cast<uint8_t>((H >> 16) % static_cast<uint64_t>(Cfg.NumBacks));
		C.FaceUp = static_cast<uint8_t>((H >> 24) & 1ull);
		C.Condition = static_cast<uint8_t>(ECondition::Damaged);
		if (It != JokerLookup.end())
		{
			C.Kind = static_cast<uint8_t>(ECardKind::Joker);
			C.JokerId = static_cast<uint8_t>(JokerSlots[It->second].JokerId);
			return C;
		}
		const double Fake = static_cast<double>((H >> 32) & 0xFFFFFFull) / static_cast<double>(0x1000000);
		if (Fake < Cfg.FakeJokerRate)
		{
			C.Kind = static_cast<uint8_t>(ECardKind::FakeJoker);
			C.JokerId = static_cast<uint8_t>(1 + (H >> 56) % 3);
			return C;
		}
		C.Kind = static_cast<uint8_t>(ECardKind::Regular);
		C.Suit = static_cast<uint8_t>(H % 4);
		C.Rank = static_cast<uint8_t>(1 + (H >> 8) % 13);
		return C;
	}

	int PileModel::TakeFromCell(int Cell, int MaxCount, std::vector<Card>& Out, Packages* OutPacks)
	{
		if (Cell < 0 || Cell >= NumCells() || MaxCount <= 0) { return 0; }
		int Got = 0;
		auto It = Returned.find(Cell);
		while (Got < MaxCount && It != Returned.end() && !It->second.empty())
		{
			const Card& Top = It->second.back();
			if (Top.IsBandedSet() || Top.IsBox())
			{
				auto Packs = ReturnedPacks.find(Cell);
				if (Packs != ReturnedPacks.end())
				{
					const int Index = static_cast<int>(It->second.size() - 1);
					if (OutPacks) { OutPacks->Insert(static_cast<int>(Out.size()), Packs->second.At(Index)); }
					Packs->second.Trim(Index);
					if (Packs->second.IsEmpty()) { ReturnedPacks.erase(Packs); }
				}
			}
			Out.push_back(Top);
			It->second.pop_back();
			--ReturnCounts[Cell];
			++Got;
		}
		if (It != Returned.end() && It->second.empty()) { Returned.erase(It); }

		while (Got < MaxCount && Taken[Cell] < Initial[Cell])
		{
			const int64_t Depth = Taken[Cell];
			Out.push_back(GenerateCard(Cell, Depth));
			auto JIt = JokerLookup.find(JokerKey(Cell, Depth));
			if (JIt != JokerLookup.end())
			{
				JokerSlots[JIt->second].Spawned = true;
			}
			++Taken[Cell];
			++Got;
		}
		Remaining -= Got;
		if (Got > 0) { MarkDirty(Cell); }
		return Got;
	}

	void PileModel::ReturnToCell(int Cell, const Card& InCard, const Pack& Contents)
	{
		if (Cell < 0 || Cell >= NumCells()) { return; }
		if (!Contents.empty() && (InCard.IsBandedSet() || InCard.IsBox()))
		{
			ReturnedPacks[Cell].Insert(static_cast<int>(ReturnCounts[Cell]), Contents);
		}
		Returned[Cell].push_back(InCard);
		++ReturnCounts[Cell];
		++Remaining;
		MarkDirty(Cell);
	}

	void PileModel::MarkDirty(int Cell)
	{
		if (!DirtyFlags[Cell])
		{
			DirtyFlags[Cell] = 1;
			DirtyList.push_back(Cell);
		}
		// 低くなったセルの隣 (上の段) が崩れるかもしれないので、隣も調べる
		QueueRelax(Cell);
		const int CX = Cell % Cfg.CellsX;
		const int CY = Cell / Cfg.CellsX;
		if (CX > 0) { QueueRelax(Cell - 1); }
		if (CX + 1 < Cfg.CellsX) { QueueRelax(Cell + 1); }
		if (CY > 0) { QueueRelax(Cell - Cfg.CellsX); }
		if (CY + 1 < Cfg.CellsY) { QueueRelax(Cell + Cfg.CellsX); }
	}

	void PileModel::QueueRelax(int Cell)
	{
		if (!RelaxFlags[Cell])
		{
			RelaxFlags[Cell] = 1;
			RelaxQueue.push_back(Cell);
		}
	}

	void PileModel::QueueAllForRelax()
	{
		for (int C = 0; C < NumCells(); ++C) { QueueRelax(C); }
	}

	int PileModel::Relax(int MaxMoves, int MaxSpill, std::vector<SpilledCard>& Spilled, std::vector<int>& Lowered)
	{
		const int64_t Limit = std::max<int64_t>(1, static_cast<int64_t>(Cfg.ReposeSlope * Cfg.CellSize * Cfg.CardsPerCellPerCm));
		static const int DX[4] = { 1, -1, 0, 0 };
		static const int DY[4] = { 0, 0, 1, -1 };
		int Moves = 0;
		int Spills = 0;
		std::vector<Card> Tmp;
		while (RelaxHead < RelaxQueue.size() && Moves < MaxMoves)
		{
			const int C = RelaxQueue[RelaxHead++];
			RelaxFlags[C] = 0;
			const int CX = C % Cfg.CellsX;
			const int CY = C / Cfg.CellsX;
			int64_t HC = CellCount(C);
			if (HC <= 0) { continue; }
			// 一番低い隣へ崩す (段差が大きい順に)
			for (int Pass = 0; Pass < 4 && Moves < MaxMoves; ++Pass)
			{
				int Best = -1;
				int64_t BestDiff = Limit;
				for (int K = 0; K < 4; ++K)
				{
					const int NX = CX + DX[K];
					const int NY = CY + DY[K];
					if (NX < 0 || NY < 0 || NX >= Cfg.CellsX || NY >= Cfg.CellsY) { continue; }
					const int Nb = CellIndex(NX, NY);
					const int64_t D = HC - CellCount(Nb);
					if (D > BestDiff) { BestDiff = D; Best = Nb; }
				}
				if (Best < 0) { break; }
				const int64_t Want = std::min<int64_t>((BestDiff - Limit) / 2 + 1, static_cast<int64_t>(MaxMoves - Moves));
				Tmp.clear();
				Packages Moving;
				const int Got = TakeFromCell(C, static_cast<int>(Want), Tmp, &Moving);
				for (int I = 0; I < Got; ++I)
				{
					const Card& X = Tmp[I];
					if (X.IsJoker() || Spills < MaxSpill)
					{
						Spilled.push_back({ C, Best, X, Moving.At(I) });
						++Spills;
					}
					else
					{
						ReturnToCell(Best, X, Moving.At(I));
					}
				}
				Moves += Got;
				HC -= Got;
				Lowered.push_back(C);
				// 崩れた所の周り (上の段が支えを失ったかもしれない) も調べ直す
				for (int K = 0; K < 4; ++K)
				{
					const int NX = CX + DX[K];
					const int NY = CY + DY[K];
					if (NX < 0 || NY < 0 || NX >= Cfg.CellsX || NY >= Cfg.CellsY) { continue; }
					QueueRelax(CellIndex(NX, NY));
				}
				QueueRelax(C);
				if (Got <= 0) { break; }
			}
		}
		if (RelaxHead >= RelaxQueue.size())
		{
			RelaxQueue.clear();
			RelaxHead = 0;
		}
		else if (RelaxHead > 65536)
		{
			RelaxQueue.erase(RelaxQueue.begin(), RelaxQueue.begin() + static_cast<std::ptrdiff_t>(RelaxHead));
			RelaxHead = 0;
		}
		return Moves;
	}

	void PileModel::ConsumeDirtyCells(std::vector<int>& Out)
	{
		Out.clear();
		Out.swap(DirtyList);
		for (int C : Out) { DirtyFlags[C] = 0; }
	}

	float PileModel::MaxTopZ() const
	{
		float M = Cfg.FloorZ;
		for (int C = 0; C < NumCells(); ++C) { M = std::max(M, CellTopZ(C)); }
		return M;
	}
}
