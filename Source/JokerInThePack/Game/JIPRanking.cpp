#include "Game/JIPRanking.h"

#include "Game/JIPFormat.h"
#include "Misc/DateTime.h"

namespace
{
	const JIPRanking::FCat RankCats[JIPRanking::NumCats] = {
		{ TEXT("peak_chips"), TEXT("Peak chips"), TEXT("最高所持金"), true, false, JIPRanking::EFormat::Money },
		{ TEXT("total_income"), TEXT("Total income"), TEXT("総収入"), true, false, JIPRanking::EFormat::Money },
		{ TEXT("chips_per_min"), TEXT("Chips per min"), TEXT("チップ毎分"), true, false, JIPRanking::EFormat::Money },
		{ TEXT("cards_sold"), TEXT("Cards sold"), TEXT("納品したカード"), true, false, JIPRanking::EFormat::Count },
		{ TEXT("cards_per_min"), TEXT("Cards per min"), TEXT("カード毎分"), true, false, JIPRanking::EFormat::Count },
		{ TEXT("jokers"), TEXT("Jokers found"), TEXT("ジョーカー"), true, false, JIPRanking::EFormat::Count },
		{ TEXT("belt_items"), TEXT("Items on belts"), TEXT("コンベア上の数"), true, false, JIPRanking::EFormat::Count },
		{ TEXT("fastest"), TEXT("Fastest (all Jokers)"), TEXT("最速（全ジョーカー）"), false, true, JIPRanking::EFormat::Clock },
		{ TEXT("builds"), TEXT("Buildings"), TEXT("建設数"), true, false, JIPRanking::EFormat::Count },
		{ TEXT("play_time"), TEXT("Play time"), TEXT("プレイ時間"), true, true, JIPRanking::EFormat::Clock },
	};
}

const JIPRanking::FCat& JIPRanking::Cat(int32 Index) { return RankCats[FMath::Clamp(Index, 0, NumCats - 1)]; }

FString JIPRanking::PeriodName(int32 Period, bool bJapanese)
{
	switch (Period)
	{
	case 0: return bJapanese ? TEXT("日間") : TEXT("Daily");
	case 1: return bJapanese ? TEXT("週間") : TEXT("Weekly");
	case 2: return bJapanese ? TEXT("月間") : TEXT("Monthly");
	default: return bJapanese ? TEXT("総合") : TEXT("All time");
	}
}

int32 JIPRanking::SizeIndexFromCards(int64 Cards)
{
	if (Cards <= 2000000) { return 0; }
	if (Cards >= 200000000) { return 2; }
	return StandardSize;
}

FString JIPRanking::SizeName(int32 Size, bool bJapanese)
{
	switch (Size)
	{
	case 0: return bJapanese ? TEXT("200万枚") : TEXT("2M");
	case 2: return bJapanese ? TEXT("2億枚") : TEXT("200M");
	default: return bJapanese ? TEXT("2000万枚") : TEXT("20M");
	}
}

FString JIPRanking::BoardName(int32 CatIndex, int32 Period, int32 Size)
{
	return BoardNameForKey(CatIndex, Period, Size, PeriodKey(Period, FDateTime::UtcNow()));
}

int32 JIPRanking::PeriodKey(int32 Period, const FDateTime& Now)
{
	switch (Period)
	{
	case 0: return Now.GetYear() * 10000 + Now.GetMonth() * 100 + Now.GetDay();
	case 1: return (Now - FDateTime(2000, 1, 3)).GetDays() / 7;   // 2000-01-03 は月曜日
	case 2: return Now.GetYear() * 100 + Now.GetMonth();
	default: return 0;
	}
}

FString JIPRanking::BoardNameForKey(int32 CatIndex, int32 Period, int32 Size, int32 Key)
{
	FString Suffix;
	switch (Period)
	{
	case 0: Suffix = FString::Printf(TEXT("d%08d"), Key); break;
	case 1: Suffix = FString::Printf(TEXT("w%d"), Key); break;
	case 2: Suffix = FString::Printf(TEXT("m%06d"), Key); break;
	default: Suffix = TEXT("all"); break;
	}
	// 標準 (2000万枚) は今までと同じ名前。200万・2億枚は、名前の最後に大きさを付けて別のボードにする
	const TCHAR* SizeTag = Size == 0 ? TEXT("_s2m") : (Size == 2 ? TEXT("_s200m") : TEXT(""));
	return FString::Printf(TEXT("jip_%s_%s%s"), Cat(CatIndex).Id, *Suffix, SizeTag);
}

FString JIPRanking::FormatValue(int32 CatIndex, int64 Value)
{
	switch (Cat(CatIndex).Format)
	{
	case EFormat::Money: return TEXT("$") + FText::AsNumber(Value).ToString();
	case EFormat::Clock: return JIPFormat::Clock(static_cast<float>(Value));
	default: return FText::AsNumber(Value).ToString();
	}
}
