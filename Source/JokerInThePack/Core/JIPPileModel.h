// Joker in the Pack - 仮想の山 (Unreal 非依存)
//
// 山の「中身」は全カードをデータとして持たない。床をセルに区切り、
// セルごとに「最初に何枚あったか」と「上から何枚取ったか」だけを持つ。
// 取った k 枚目のカードは (シード, セル, k) から決定的に生成するので、
// 同じシード・同じ掘り方なら誰が遊んでも同じカードが出る。
// 一度地上に出てから山に戻されたカード (表層の間引き) だけはセルごとに実データで保持する。
#pragma once

#include "JIPCoreTypes.h"
#include "JIPMachines.h"

#include <cstdint>
#include <unordered_map>
#include <cstddef>
#include <vector>

namespace jip
{
	struct PileConfig
	{
		// 山を置く床の範囲 (cm, ワールド座標)
		float OriginX = -800.f;
		float OriginY = -800.f;
		int CellsX = 80;
		int CellsY = 80;
		float CellSize = 20.f;
		float FloorZ = 0.f;

		int64_t TotalCards = 20000000;
		// 1セル・高さ1cmあたりの枚数 (ばらけて積もった密度)
		float CardsPerCellPerCm = 40.f;
		uint64_t Seed = 1;
		int NumBacks = 4;
		int NumJokers = 10;
		// 偽ジョーカー(広告カード等)の出現率
		float FakeJokerRate = 1.0f / 3000.f;
		// 山の形 (未使用。以前のガウス山の数)
		int MoundCount = 5;
		// 山の中腹の傾き (tan)。1.0 = 45度。頂上付近が一番急で、すそ野はなだらか
		float PeakSlope = 1.3f;
		// 安息角 (tan)。隣のセルとの段差がこれより急だと崩れる。1.33 = 約53度
		float ReposeSlope = 1.33f;
	};

	// 崩れて地上に転がり出たカード (演出用・ジョーカー)
	struct SpilledCard
	{
		int From = 0;  // 崩れたセル
		int To = 0;    // 崩れ落ちた先のセル
		Card C;
		Pack Contents;
	};

	struct JokerSlot
	{
		int JokerId = 0;      // 1..20
		int Cell = 0;
		int64_t Depth = 0;    // セルの上から何枚目か (0 = 一番上)
		bool Spawned = false; // 山から出てきた
		float X = 0.f, Y = 0.f, Z = 0.f; // 埋まっている位置 (Spawned 前のみ有効)
	};

	// オートセーブ用: 山の「掘った跡」だけ (山の形・カードの中身はシードから作り直せる)
	struct PileSnapshot
	{
		std::vector<int64_t> Taken;                        // セルごとに上から取った枚数
		std::vector<int> ReturnedCells;                    // 戻されたカードがあるセル
		std::vector<std::vector<Card>> ReturnedCards;      // その中身 (ReturnedCells と同じ並び)
		std::vector<JokerSlot> Jokers;
		std::unordered_map<int, Packages> ReturnedPacks; // 再埋設の一時コピー用。保存しない
	};

	class PileModel
	{
	public:
		void ExportState(PileSnapshot& Out, bool IncludePacks = true) const;
		// Build した直後に呼ぶ。セルの数・ジョーカーの数が合わなければ false (何も変えない)
		bool ImportState(const PileSnapshot& In);

		void Build(const PileConfig& InConfig);

		const PileConfig& Config() const { return Cfg; }
		int NumCells() const { return Cfg.CellsX * Cfg.CellsY; }

		bool WorldToCell(float X, float Y, int& OutCX, int& OutCY) const;
		int CellIndex(int CX, int CY) const { return CY * Cfg.CellsX + CX; }
		void CellCenter(int Cell, float& OutX, float& OutY) const;

		// セルの中に残っている枚数
		int64_t CellCount(int Cell) const;
		// セル上面の高さ (cm, ワールドZ)。空のセルは FloorZ
		float CellTopZ(int Cell) const;
		// 山の上面の高さ (描画メッシュと同じ三角形で補間。床より下にはならない)
		float HeightAt(float X, float Y) const;
		// メッシュの頂点の高さ (空のセルは床より EmptyCellDrop 下)
		float SurfaceVertexZ(int Cell) const;
		// 表面の高さと傾き (dZ/dX, dZ/dY)。山の範囲外なら false
		bool SurfaceAt(float X, float Y, float& OutZ, float& OutSlopeX, float& OutSlopeY) const;
		static constexpr float EmptyCellDrop = 3.f;
		// 山の上面の法線 (おおよそ)
		void NormalAt(float X, float Y, float& OutNX, float& OutNY, float& OutNZ) const;

		// セルの上から最大 MaxCount 枚取り出す。取り出せた枚数を返す。
		int TakeFromCell(int Cell, int MaxCount, std::vector<Card>& Out, Packages* OutPacks = nullptr);
		// 地上のカードを山に戻す (一番上に積む)
		void ReturnToCell(int Cell, const Card& InCard, const Pack& Contents = {});

		// 安息角より急な段差を崩す (掘って変化したセルから順に調べる)。
		// 最大 MaxMoves 枚を高いセルから低いセルへ移す。そのうち最大 MaxSpill 枚 (とジョーカー全部) は
		// 山に戻さず Spilled に入れる (呼び出し側が地上のカードとして転がす)。
		// 低くなったセルを Lowered に入れる。動かした枚数を返す
		int Relax(int MaxMoves, int MaxSpill, std::vector<SpilledCard>& Spilled, std::vector<int>& Lowered);
		bool HasPendingRelax() const { return RelaxHead < RelaxQueue.size(); }
		// 全セルを崩れチェックの対象にする (テスト用)
		void QueueAllForRelax();

		int64_t RemainingCards() const { return Remaining; }
		int64_t InitialCards() const { return Cfg.TotalCards; }

		const std::vector<JokerSlot>& Jokers() const { return JokerSlots; }
		// 山から出たジョーカーを、山の中のランダムな場所 (表面すぐは避けて、中ほど) へ埋め直す。ロストはさせない。成功したら true
		bool ReburyJoker(int JokerId, uint64_t Seed);
		// まだ出ていないジョーカーを1枚、このセルの一番上から取り出す (元の場所からは消える)。取り出せたら true
		// PreferId: このジョーカーがまだ出ていなければ、それを選ぶ (無ければ、まだ出ていないどれか)
		bool SurfaceJoker(int Cell, Card& Out, int PreferId = -1);

		// 変更されたセル (メッシュ更新用)。呼ぶとクリアされる
		void ConsumeDirtyCells(std::vector<int>& Out);

		// 山の中の最大の高さ (天井の高さ決めに使う)
		float MaxTopZ() const;

		// (シード, セル, 深さ) からカードを生成する。テスト用に公開
		Card GenerateCard(int Cell, int64_t Depth) const;

	private:
		PileConfig Cfg;
		std::vector<int64_t> Initial; // セルごとの初期枚数
		std::vector<int64_t> Taken;   // セルごとに上から取った枚数
		std::vector<int64_t> ReturnCounts; // 高さの補間でセルごとの表引きを避ける
		std::unordered_map<int, Packages> ReturnedPacks; // 完成品のあるセルだけ。保存対象外
		std::unordered_map<int, std::vector<Card>> Returned; // 戻されたカード (上に積まれる)
		std::unordered_map<uint64_t, int> JokerLookup; // key(Cell, Depth) -> JokerSlots の添字
		std::vector<JokerSlot> JokerSlots;
		std::vector<uint8_t> DirtyFlags;
		std::vector<int> DirtyList;
		std::vector<int> RelaxQueue;
		std::vector<uint8_t> RelaxFlags;
		size_t RelaxHead = 0;
		int64_t Remaining = 0;
		void QueueRelax(int Cell);

		static uint64_t JokerKey(int Cell, int64_t Depth)
		{
			return (static_cast<uint64_t>(Cell) << 40) ^ static_cast<uint64_t>(Depth);
		}
		void MarkDirty(int Cell);
		void PlaceJokers();
	};
}
