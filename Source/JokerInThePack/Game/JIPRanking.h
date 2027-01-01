#pragma once

#include "CoreMinimal.h"

/**
 * ランキング (Steam のリーダーボード)。部門 10 個 x 期間 4 つ (日間・週間・月間・総合)。
 * ボードの名前は "jip_<部門>_<期間>"。期間の名前に日付 (UTC) を入れるので、日・週・月が変わると、自動で新しいボードになる (= リセット)。
 */
namespace JIPRanking
{
	enum class EFormat : uint8 { Money, Count, Clock };

	struct FCat
	{
		const TCHAR* Id;
		const TCHAR* NameEn;
		const TCHAR* NameJa;
		bool bHigherIsBetter;
		bool bTime;
		EFormat Format;
	};

	constexpr int32 NumCats = 10;
	constexpr int32 NumPeriods = 4;   // 0 = 日間 / 1 = 週間 / 2 = 月間 / 3 = 総合
	constexpr int32 NumSizes = 3;     // 0 = 200万枚 / 1 = 2000万枚 (標準。今までのボード) / 2 = 2億枚
	constexpr int32 StandardSize = 1;
	int32 SizeIndexFromCards(int64 Cards);
	FString SizeName(int32 Size, bool bJapanese);

	const FCat& Cat(int32 Index);
	FString PeriodName(int32 Period, bool bJapanese);
	int32 PeriodKey(int32 Period, const FDateTime& Now);
	FString BoardNameForKey(int32 CatIndex, int32 Period, int32 Size, int32 Key);
	FString BoardName(int32 Cat, int32 Period, int32 Size = StandardSize);
	// 値の表示 (Money は 1 = $1)
	FString FormatValue(int32 Cat, int64 Value);
}
