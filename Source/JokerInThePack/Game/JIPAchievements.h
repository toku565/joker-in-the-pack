#pragma once

#include "CoreMinimal.h"

/**
 * 実績。ゲームの中で「解除」を記録して (プロフィールに残る)、Steam が使えるときは、Steam にも送る。
 * Api は Steamworks の管理画面に登録する名前。Steam に登録されていなければ、Steam への送信は黙って無視される。
 */
struct FJIPAchievementDef
{
	const TCHAR* Api;
	const TCHAR* TitleEn;
	const TCHAR* TitleJa;
	const TCHAR* DescEn;
	const TCHAR* DescJa;
};

namespace JIPAch
{
	enum EId : int32
	{
		FirstCard, FirstSale, FirstSkill, Blower, FirstMachine, Conveyor, Sorter, Drone, BoxPacker,
		FirstJoker, Jokers5, JokersAll, Flush, FullHouse, FourKind, RoyalFlush,
		Chips1K, Chips100K, Chips1M, AllMissions, CardsSold100K, Play1h, Play10h, Play100h,
		// ---- あとから足した (山の大きさ・ポーカー役・ジョーカー・工場・お金) ----
		Clear2M, Clear20M, Clear200M, FastClear, StraightFlush, Hands100, Hands1000, AllHands,
		Dealer, LuckyStart, Machines10, Generator, Collector, Vacuum, RoomMax,
		Cards1M, Chips10M, Cpm10K, Belt100, BoxSold, FakeJoker, JokerCollector,
		Count
	};

	const FJIPAchievementDef& Get(int32 Index);
}
