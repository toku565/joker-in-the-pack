#include "Game/JIPAchievements.h"

namespace
{
	const FJIPAchievementDef AchDefs[] = {
		{ TEXT("ACH_FIRST_CARD"), TEXT("First Card"), TEXT("はじめの一枚"), TEXT("Pick up your first card."), TEXT("最初のカードを拾う。") },
		{ TEXT("ACH_FIRST_SALE"), TEXT("First Sale"), TEXT("はじめての納品"), TEXT("Sell cards at the Discard Tray."), TEXT("納品ボックスでカードを売る。") },
		{ TEXT("ACH_FIRST_SKILL"), TEXT("Learning the Ropes"), TEXT("最初のスキル"), TEXT("Unlock your first skill."), TEXT("最初のスキルを開放する。") },
		{ TEXT("ACH_BLOWER"), TEXT("Blow It Away"), TEXT("山を吹き飛ばせ"), TEXT("Blow the pile away with the Card Blower."), TEXT("カードブロワーでカードを吹き飛ばす。") },
		{ TEXT("ACH_FIRST_MACHINE"), TEXT("The Machine Age"), TEXT("機械の時代"), TEXT("Build your first machine."), TEXT("最初の機械を建てる。") },
		{ TEXT("ACH_CONVEYOR"), TEXT("Assembly Line"), TEXT("流れ作業"), TEXT("Build a conveyor."), TEXT("コンベアを建てる。") },
		{ TEXT("ACH_SORTER"), TEXT("Sorting Hat"), TEXT("仕分け職人"), TEXT("Build a card sorter."), TEXT("カード仕分け機を建てる。") },
		{ TEXT("ACH_DRONE"), TEXT("Up in the Air"), TEXT("空飛ぶ回収屋"), TEXT("Build a drone base."), TEXT("ドローン基地を建てる。") },
		{ TEXT("ACH_BOX_PACKER"), TEXT("Boxed Set"), TEXT("梱包の達人"), TEXT("Build a sorter that packs boxes."), TEXT("箱詰めもする仕分け機を建てる。") },
		{ TEXT("ACH_FIRST_JOKER"), TEXT("Found One!"), TEXT("ジョーカー発見!"), TEXT("Find your first Joker."), TEXT("最初のジョーカーを見つける。") },
		{ TEXT("ACH_JOKERS_5"), TEXT("Halfway There"), TEXT("折り返し"), TEXT("Find 5 Jokers in one run."), TEXT("1回のランで、ジョーカーを5枚見つける。") },
		{ TEXT("ACH_JOKERS_ALL"), TEXT("Full Set"), TEXT("ぜんぶ見つけた"), TEXT("Find all 10 Jokers in one run."), TEXT("1回のランで、10枚のジョーカーを全部見つける。") },
		{ TEXT("ACH_FLUSH"), TEXT("Flush!"), TEXT("フラッシュ!"), TEXT("Make a flush with the cards in your hand."), TEXT("右手のカードで、フラッシュを作る。") },
		{ TEXT("ACH_FULL_HOUSE"), TEXT("Full House"), TEXT("フルハウス"), TEXT("Make a full house with the cards in your hand."), TEXT("右手のカードで、フルハウスを作る。") },
		{ TEXT("ACH_FOUR_KIND"), TEXT("Four of a Kind"), TEXT("フォーカード"), TEXT("Make four of a kind with the cards in your hand."), TEXT("右手のカードで、フォーカードを作る。") },
		{ TEXT("ACH_ROYAL"), TEXT("Royal Flush"), TEXT("ロイヤルストレートフラッシュ"), TEXT("Make a royal flush. Wow."), TEXT("ロイヤルストレートフラッシュを作る。") },
		{ TEXT("ACH_CHIPS_1K"), TEXT("Pocket Money"), TEXT("おこづかい"), TEXT("Hold $1,000 at once."), TEXT("所持金が$1,000になる。") },
		{ TEXT("ACH_CHIPS_100K"), TEXT("High Roller"), TEXT("ハイローラー"), TEXT("Hold $100,000 at once."), TEXT("所持金が$100,000になる。") },
		{ TEXT("ACH_CHIPS_1M"), TEXT("Millionaire"), TEXT("ミリオネア"), TEXT("Hold $1,000,000 at once."), TEXT("所持金が$1,000,000になる。") },
		{ TEXT("ACH_ALL_MISSIONS"), TEXT("Job Well Done"), TEXT("依頼完了"), TEXT("Complete every mission."), TEXT("ミッションをすべて達成する。") },
		{ TEXT("ACH_CARDS_100K"), TEXT("Card Dealer"), TEXT("カード商人"), TEXT("Sell 100,000 cards in one run."), TEXT("1回のランで、カードを10万枚納品する。") },
		{ TEXT("ACH_PLAY_1H"), TEXT("Settling In"), TEXT("腰を据えて"), TEXT("Play for 1 hour in one run."), TEXT("1回のランで、1時間遊ぶ。") },
		{ TEXT("ACH_PLAY_10H"), TEXT("In It for the Long Haul"), TEXT("長い付き合い"), TEXT("Play for 10 hours in one run."), TEXT("1回のランで、10時間遊ぶ。") },
		{ TEXT("ACH_PLAY_100H"), TEXT("A Hundred Hours Deep"), TEXT("百時間の探索"), TEXT("Play for 100 hours in one run."), TEXT("1回のランで、100時間遊ぶ。") },
		// ---- 山の大きさ ----
		{ TEXT("ACH_CLEAR_2M"), TEXT("Short and Sweet"), TEXT("さくっと完走"), TEXT("Find all 10 Jokers in a 2,000,000-card pile."), TEXT("200万枚の山で、10枚のジョーカーを全部見つける。") },
		{ TEXT("ACH_CLEAR_20M"), TEXT("The Standard Hunt"), TEXT("王道の探索"), TEXT("Find all 10 Jokers in a 20,000,000-card pile."), TEXT("2000万枚の山で、10枚のジョーカーを全部見つける。") },
		{ TEXT("ACH_CLEAR_200M"), TEXT("Moving Mountains"), TEXT("山を動かす者"), TEXT("Find all 10 Jokers in a 200,000,000-card pile."), TEXT("2億枚の山で、10枚のジョーカーを全部見つける。") },
		{ TEXT("ACH_FAST_CLEAR"), TEXT("Speed Hunter"), TEXT("スピードハンター"), TEXT("Find all 10 Jokers in a 20,000,000-card pile within 30 minutes."), TEXT("2000万枚の山で、30分以内に10枚のジョーカーを全部見つける。") },
		// ---- ポーカー役 ----
		{ TEXT("ACH_STRAIGHT_FLUSH"), TEXT("Straight Flush"), TEXT("ストレートフラッシュ"), TEXT("Make a straight flush."), TEXT("ストレートフラッシュを作る。") },
		{ TEXT("ACH_HANDS_100"), TEXT("Poker Face"), TEXT("ポーカーフェイス"), TEXT("Make 100 poker hands in total."), TEXT("ポーカー役を、通算100回作る。") },
		{ TEXT("ACH_HANDS_1000"), TEXT("Card Shark"), TEXT("カードの鬼"), TEXT("Make 1,000 poker hands in total."), TEXT("ポーカー役を、通算1000回作る。") },
		{ TEXT("ACH_ALL_HANDS"), TEXT("The Whole Book"), TEXT("役ぞろえ"), TEXT("Make every kind of poker hand at least once."), TEXT("ポーカー役の8種類を、それぞれ1回以上作る。") },
		// ---- ジョーカー ----
		{ TEXT("ACH_DEALER"), TEXT("The Dealer Deals"), TEXT("配り手の登場"), TEXT("Find The Dealer, the legendary Joker."), TEXT("伝説のジョーカー、The Dealer を見つける。") },
		{ TEXT("ACH_LUCKY_START"), TEXT("Beginner's Luck"), TEXT("ビギナーズラック"), TEXT("Find a Joker within 3 minutes of starting a run."), TEXT("ランを始めて3分以内に、ジョーカーを見つける。") },
		{ TEXT("ACH_FAKE_JOKER"), TEXT("Nice Try"), TEXT("惜しい!"), TEXT("Pick up a fake Joker card."), TEXT("偽ジョーカー (広告カードなど) を拾う。") },
		{ TEXT("ACH_JOKER_COLLECTOR"), TEXT("Joker Collector"), TEXT("ジョーカーコレクター"), TEXT("Find every one of the 10 Jokers at least once, across all your runs."), TEXT("10種類のジョーカーを、これまでのランをあわせて、全部見つける。") },
		// ---- 工場・道具 ----
		{ TEXT("ACH_MACHINES_10"), TEXT("Factory Floor"), TEXT("工場の完成"), TEXT("Build 10 machines in one run."), TEXT("1回のランで、機械を10台建てる。") },
		{ TEXT("ACH_GENERATOR"), TEXT("Let There Be Light"), TEXT("電気がきた"), TEXT("Build a generator."), TEXT("発電機を建てる。") },
		{ TEXT("ACH_COLLECTOR"), TEXT("Hands-Free"), TEXT("手放し回収"), TEXT("Build a collector."), TEXT("回収機を建てる。") },
		{ TEXT("ACH_VACUUM"), TEXT("Suck It Up"), TEXT("吸い込み屋"), TEXT("Suck up cards with the Industrial Vacuum."), TEXT("業務用掃除機でカードを吸い込む。") },
		{ TEXT("ACH_ROOM_MAX"), TEXT("Room to Grow"), TEXT("広い部屋へ"), TEXT("Expand the room to its maximum size."), TEXT("部屋を最大まで広げる。") },
		{ TEXT("ACH_BELT_100"), TEXT("Traffic Jam"), TEXT("渋滞発生"), TEXT("Have 100 cards on the conveyors at once."), TEXT("コンベアの上に、同時に100枚のカードを載せる。") },
		// ---- お金・納品 ----
		{ TEXT("ACH_CARDS_1M"), TEXT("Card Mogul"), TEXT("カード大富豪"), TEXT("Sell 1,000,000 cards in one run."), TEXT("1回のランで、カードを100万枚納品する。") },
		{ TEXT("ACH_CHIPS_10M"), TEXT("Tycoon"), TEXT("大富豪"), TEXT("Hold $10,000,000 at once."), TEXT("所持金が$10,000,000になる。") },
		{ TEXT("ACH_CPM_10K"), TEXT("Money Machine"), TEXT("稼ぐ機械"), TEXT("Earn $10,000 per minute."), TEXT("1分あたり$10,000を稼ぐ。") },
		{ TEXT("ACH_BOX_SOLD"), TEXT("Special Delivery"), TEXT("箱入り納品"), TEXT("Sell a boxed set of 52 cards."), TEXT("箱に詰めた52枚セットを納品する。") },
	};
	static_assert(UE_ARRAY_COUNT(AchDefs) == JIPAch::Count, "JIPAch: the table must have one row per achievement");
}

const FJIPAchievementDef& JIPAch::Get(int32 Index)
{
	return AchDefs[FMath::Clamp(Index, 0, Count - 1)];
}
