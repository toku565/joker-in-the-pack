#pragma once

#include <cstdint>
#include <numeric>
#include <vector>

namespace jip
{
	// 両方の法線で四隅の高さを比べ、上下に離すのに必要な鉛直移動を求める。
	inline float CornerClearance(float D1, float D2, float Span1, float Span2, float Nz1, float Nz2, bool Under, float* Spacing = nullptr)
	{
		const bool Above = D1 >= Span1 || D2 >= Span2;
		const bool Below = D1 <= -Span1 || D2 <= -Span2;
		if (Spacing) { *Spacing = 0.f; }
		if (Above || Below)
		{
			if (!Spacing || (Under ? Above : Below)) { return 0.f; }
			if ((D1 >= Span1 && D2 >= Span2) || (D1 <= -Span1 && D2 <= -Span2)) { return 0.f; }
		}
		const float A = ((Under ? -Span1 : Span1) - D1) / Nz1;
		const float B = ((Under ? -Span2 : Span2) - D2) / Nz2;
		const float Move = Under ? (A < B ? A : B) : (A > B ? A : B);
		if (!Above && !Below) { return Move; }
		// 片面だけで分離済み。逆から見た角の余白は配置の必須条件にしない。
		if (Spacing && Move >= -2.f && Move <= 2.f) { *Spacing = Move; }
		return 0.f;
	}

	// 走査開始時の順番を保ち、末尾交換だけ追跡する。途中で増えた札には順番を割り当てない。
	class SweepOrder
	{
	public:
		void Begin(int Count)
		{
			Current.resize(Count);
			std::iota(Current.begin(), Current.end(), 0);
			Original = Current;
		}

		int Size() const { return static_cast<int>(Current.size()); }
		int Index(int Rank) const { return Current[Rank]; }
		int RankOf(int IndexNow) const { return IndexNow < static_cast<int>(Original.size()) ? Original[IndexNow] : -1; }

		void RemoveSwap(int Removed, int Last)
		{
			const int Old = RankOf(Removed);
			if (Old >= 0) { Current[Old] = -1; }
			if (Removed != Last && Removed < static_cast<int>(Original.size()))
			{
				const int Moved = RankOf(Last);
				Original[Removed] = Moved;
				if (Moved >= 0) { Current[Moved] = Removed; }
			}
			if (Last < static_cast<int>(Original.size())) { Original.pop_back(); }
		}

	private:
		std::vector<int> Current;
		std::vector<int> Original;
	};

	// 同じ視点で補充と間引きが互いの仕事を作らないようにする。
	struct ShellMaintenance
	{
		template<class Count>
		static bool HeightChanged(Count& Seen, Count Current)
		{
			if (Seen == Current) { return false; }
			Seen = Current;
			return true;
		}

		// 走査中の上限変更と、この一括処理で返却が決まった枚数を反映する。
		static bool CanThinCell(int Count, int Keep, int MinKeep, int Live, int Pending, int Budget)
		{
			return Count > MinKeep && (Count > Keep || Live - Pending > Budget);
		}

		void RequestSweep()
		{
			Requested = true;
			CanExpand = true;
		}

		bool BeginSweep(std::uint64_t LastId, bool Shrunk)
		{
			if (Shrunk) { CanExpand = false; } // 同じ条件で縮小と拡大を繰り返さない
			if (Requested || Shrunk)
			{
				Requested = false;
				ThroughId = LastId;
			}
			else if (!More) { return false; }
			More = false;
			return true;
		}

		// 枚数制限で次回に続くときも、途中で補充した札は対象にしない。
		bool Eligible(std::uint64_t Id) const { return Id <= ThroughId; }
		bool CanExpand = true;
		bool More = false;

	private:
		bool Requested = true;
		std::uint64_t ThroughId = 0;
	};
}
