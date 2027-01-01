# Steam で出すための準備メモ

## 1. 本物のアプリを作る
1. Steamworks パートナー登録 (開発者登録料 $100)。
2. アプリを作って、AppID を取る (Steamworks → Create new app)。
3. 開発用 AppID は `480`。本番移行時に `Config/DefaultEngine.ini` の `SteamDevAppId` を見直す。UE 5.8 の Shipping では Steam 再起動判定に `UE_PROJECT_STEAMSHIPPINGID` を使う。発売前にゲームターゲットの定義と実際の AppID を照合し、Steam 経由と直接起動を両方試す。
4. `PackageGame.bat`（既定 Shipping）で作成。出力先は構成別。指定構成のフォルダーがあれば停止するので、フォルダーごと退避して再実行する。PDB はビルド番号と対応させて非公開で保管する。
5. デポには `C:\Dev\Package\Shipping\Windows` の中身を、Engine と JokerInThePack の両フォルダーを含めて入れる。起動先はデポ直下の `JokerInThePack.exe`。PDB・`steam_appid.txt`・開発用ファイルがデポにないことを確認する。

## 2. 実績の登録 (Steamworks → Stats & Achievements)
ApiName は、下の表のとおりにする (コードの `JIPAchievements.cpp` と同じ)。登録するまでは、解除しても Steam には反映されない (ゲーム側には記録される)。アイコンは、解除前・解除後の 2 枚 (256x256 PNG)。`RawAssets/Achievements/<ApiName>.png` (解除後) と `<ApiName>_locked.png` (解除前) を、`python Tools/make_achievement_icons.py` で作ってある (一覧は `_preview.png`)。

| ApiName | 名前 (EN) | 名前 (JA) | 説明 (EN) | 説明 (JA) |
|---|---|---|---|---|
| ACH_FIRST_CARD | First Card | はじめの一枚 | Pick up your first card. | 最初のカードを拾う。 |
| ACH_FIRST_SALE | First Sale | はじめての納品 | Sell cards at the Discard Tray. | 納品ボックスでカードを売る。 |
| ACH_FIRST_SKILL | Learning the Ropes | 最初のスキル | Unlock your first skill. | 最初のスキルを開放する。 |
| ACH_BLOWER | Blow It Away | 山を吹き飛ばせ | Blow the pile away with the Card Blower. | カードブロワーでカードを吹き飛ばす。 |
| ACH_FIRST_MACHINE | The Machine Age | 機械の時代 | Build your first machine. | 最初の機械を建てる。 |
| ACH_CONVEYOR | Assembly Line | 流れ作業 | Build a conveyor. | コンベアを建てる。 |
| ACH_SORTER | Sorting Hat | 仕分け職人 | Build a card sorter. | カード仕分け機を建てる。 |
| ACH_DRONE | Up in the Air | 空飛ぶ回収屋 | Build a drone base. | ドローン基地を建てる。 |
| ACH_BOX_PACKER | Boxed Set | 梱包の達人 | Build a sorter that packs boxes. | 箱詰めもする仕分け機を建てる。 |
| ACH_FIRST_JOKER | Found One! | ジョーカー発見! | Find your first Joker. | 最初のジョーカーを見つける。 |
| ACH_JOKERS_5 | Halfway There | 折り返し | Find 5 Jokers in one run. | 1回のランで、ジョーカーを5枚見つける。 |
| ACH_JOKERS_ALL | Full Set | ぜんぶ見つけた | Find all 10 Jokers in one run. | 1回のランで、10枚のジョーカーを全部見つける。 |
| ACH_FLUSH | Flush! | フラッシュ! | Make a flush with the cards in your hand. | 右手のカードで、フラッシュを作る。 |
| ACH_FULL_HOUSE | Full House | フルハウス | Make a full house with the cards in your hand. | 右手のカードで、フルハウスを作る。 |
| ACH_FOUR_KIND | Four of a Kind | フォーカード | Make four of a kind with the cards in your hand. | 右手のカードで、フォーカードを作る。 |
| ACH_ROYAL | Royal Flush | ロイヤルストレートフラッシュ | Make a royal flush. Wow. | ロイヤルストレートフラッシュを作る。 |
| ACH_CHIPS_1K | Pocket Money | おこづかい | Hold $1,000 at once. | 所持金が$1,000になる。 |
| ACH_CHIPS_100K | High Roller | ハイローラー | Hold $100,000 at once. | 所持金が$100,000になる。 |
| ACH_CHIPS_1M | Millionaire | ミリオネア | Hold $1,000,000 at once. | 所持金が$1,000,000になる。 |
| ACH_ALL_MISSIONS | Job Well Done | 依頼完了 | Complete every mission. | ミッションをすべて達成する。 |
| ACH_CARDS_100K | Card Dealer | カード商人 | Sell 100,000 cards in one run. | 1回のランで、カードを10万枚納品する。 |
| ACH_PLAY_1H | Settling In | 腰を据えて | Play for 1 hour in one run. | 1回のランで、1時間遊ぶ。 |
| ACH_PLAY_10H | In It for the Long Haul | 長い付き合い | Play for 10 hours in one run. | 1回のランで、10時間遊ぶ。 |
| ACH_PLAY_100H | A Hundred Hours Deep | 百時間の探索 | Play for 100 hours in one run. | 1回のランで、100時間遊ぶ。 |
| ACH_CLEAR_2M | Short and Sweet | さくっと完走 | Find all 10 Jokers in a 2,000,000-card pile. | 200万枚の山で、10枚のジョーカーを全部見つける。 |
| ACH_CLEAR_20M | The Standard Hunt | 王道の探索 | Find all 10 Jokers in a 20,000,000-card pile. | 2000万枚の山で、10枚のジョーカーを全部見つける。 |
| ACH_CLEAR_200M | Moving Mountains | 山を動かす者 | Find all 10 Jokers in a 200,000,000-card pile. | 2億枚の山で、10枚のジョーカーを全部見つける。 |
| ACH_FAST_CLEAR | Speed Hunter | スピードハンター | Find all 10 Jokers in a 20,000,000-card pile within 30 minutes. | 2000万枚の山で、30分以内に10枚のジョーカーを全部見つける。 |
| ACH_STRAIGHT_FLUSH | Straight Flush | ストレートフラッシュ | Make a straight flush. | ストレートフラッシュを作る。 |
| ACH_HANDS_100 | Poker Face | ポーカーフェイス | Make 100 poker hands in total. | ポーカー役を、通算100回作る。 |
| ACH_HANDS_1000 | Card Shark | カードの鬼 | Make 1,000 poker hands in total. | ポーカー役を、通算1000回作る。 |
| ACH_ALL_HANDS | The Whole Book | 役ぞろえ | Make every kind of poker hand at least once. | ポーカー役の8種類を、それぞれ1回以上作る。 |
| ACH_DEALER | The Dealer Deals | 配り手の登場 | Find The Dealer, the legendary Joker. | 伝説のジョーカー、The Dealer を見つける。 |
| ACH_LUCKY_START | Beginner's Luck | ビギナーズラック | Find a Joker within 3 minutes of starting a run. | ランを始めて3分以内に、ジョーカーを見つける。 |
| ACH_FAKE_JOKER | Nice Try | 惜しい! | Pick up a fake Joker card. | 偽ジョーカー (広告カードなど) を拾う。 |
| ACH_JOKER_COLLECTOR | Joker Collector | ジョーカーコレクター | Find every one of the 10 Jokers at least once, across all your runs. | 10種類のジョーカーを、これまでのランをあわせて、全部見つける。 |
| ACH_MACHINES_10 | Factory Floor | 工場の完成 | Build 10 machines in one run. | 1回のランで、機械を10台建てる。 |
| ACH_GENERATOR | Let There Be Light | 電気がきた | Build a generator. | 発電機を建てる。 |
| ACH_COLLECTOR | Hands-Free | 手放し回収 | Build a collector. | 回収機を建てる。 |
| ACH_VACUUM | Suck It Up | 吸い込み屋 | Suck up cards with the Industrial Vacuum. | 業務用掃除機でカードを吸い込む。 |
| ACH_ROOM_MAX | Room to Grow | 広い部屋へ | Expand the room to its maximum size. | 部屋を最大まで広げる。 |
| ACH_BELT_100 | Traffic Jam | 渋滞発生 | Have 100 cards on the conveyors at once. | コンベアの上に、同時に100枚のカードを載せる。 |
| ACH_CARDS_1M | Card Mogul | カード大富豪 | Sell 1,000,000 cards in one run. | 1回のランで、カードを100万枚納品する。 |
| ACH_CHIPS_10M | Tycoon | 大富豪 | Hold $10,000,000 at once. | 所持金が$10,000,000になる。 |
| ACH_CPM_10K | Money Machine | 稼ぐ機械 | Earn $10,000 per minute. | 1分あたり$10,000を稼ぐ。 |
| ACH_BOX_SOLD | Special Delivery | 箱入り納品 | Sell a boxed set of 52 cards. | 箱に詰めた52枚セットを納品する。 |

## 3. リーダーボード
コードが、初めて送るときに、自動で作る (`jip_<部門>_<期間>`。期間は日付つき)。Steamworks の管理画面で、並べ方 (大きい順・小さい順) と表示 (数字・時間) を確認する。日間・週間・月間のボードは、日付ごとに別のボードになるので、古いものは、増えていく (月に一度ほど、管理画面で整理する)。

## 4. ストアページの下書き
- 短い説明 (EN): Dig through a mountain of used playing cards (2 million, 20 million, or 200 million of them), sell them, build machines, and find the 10 hidden Jokers.
- 短い説明 (JA): 200万・2000万・2億枚から選べる中古トランプの山を掘って、売って、機械に任せて、紛れ込んだ10枚のジョーカーを探し出そう。
- 短い説明 (ZH): 挖开旧扑克牌堆（可选两百万、两千万或两亿张），出售卡牌、建造机器，找出混在其中的10张小丑牌。
- 特徴: 山を掘る / 山の大きさを3種から選べる / 手・掃除機・ドローン・機械で集める / 仕分けて帯を掛けて箱に詰めて売る / 5系統のスキルツリー / ジョーカー10枚と効果、スロットマシンに飾って拡大して見られる / 山の大きさごとの日・週・月・総合のランキング / 46個の実績 / ゲームパッド対応 / 日本語・英語・簡体字中国語
- 必要スペック (目安): Windows 10/11 64bit、GPU は DX12 対応 (カード2000万枚以上の表示は、軽くはない。2億枚は特に重い。GeForce RTX 4060 Ti 8GB で動作確認済み)。メモリ 8GB 以上。

## 5. ストア画像 (Steamworks の指定)
ヘッダーカプセル 920x430 / 小カプセル 462x174 / メインカプセル 1232x706 / 縦カプセル 748x896 / ライブラリのヒーロー 3840x1240 / ライブラリのロゴ (透過) / ページ背景 1438x810 / スクリーンショット 1920x1080 を 5 枚以上。開発版の自動テストの `-JIPShowcase` でも画像を撮れる。

## 6. 公開前に確認すること
- 最終デポの DLL・フォントと第三者ライセンス文書を照合する。Ogg / Vorbis は同梱版に対応する表記と本文を配布資料に含め、oneTBB・ONNX Runtime なども確認する。
- 初回起動の所要時間、再頒布ランタイム、日本語のユーザー名、保存先への書き込み拒否、クラッシュ時の案内と復旧、対応 PDB での解析を確認する。
- Auto-Cloud を試す場合はまずラン本体 JIPAutoSave.bin だけを指定。PC 固有設定を含む JIPProfile.sav、Config、退避・一時ファイルは除外。別端末での削除と古い .bak からの復活、競合解決、共有 PC のアカウント切り替えを検証してから有効化する。
- 版6のランには Steam ID の照合用ハッシュを保存する。ラン本体だけを移し、同じアカウントではランキングとラン進行の実績が送られ、別アカウントでは送られないことを確認する。所有者のないセーブでローカルの控えとも照合できなければ、再開後に新たに達成した実績を受け付け、ランキングは送らない。
- 送信待ちの `Saved/SteamQueue` は端末とアカウントごとに管理し、同期対象から外す。実績の保存失敗と応答前の終了を試し、再送後に Steam 側の解除を確認する。
- Steam Deck は Proton で 1280×800 の表示・パッド操作・スリープ復帰を確認する。
- パッケージしたゲームを、Steam を閉じて起動する (実績・ランキングは、黙って無効になること)。
- Steam を開いて起動する (実績が登録された状態で、解除が反映されること)。
- 最初の言語選択 → ニューゲーム → ミッション → 終了 → つづきから、を一周する。
- 画面サイズ・全画面・ゲームパッド・Esc の動き。
- 年齢区分・ストアの審査 (最低 3〜5 営業日。余裕をもって出す)。

## 7. パッケージの結果 (Development 構成で確認)
- `PackageGame.bat` の Development 指定で、Win64 のパッケージができる (約1GB)。ビルドは通り、起動して、タイトル・メニュー・ゲームの画面は、エディターと同じように出た。
- 直したこと: ゲーム用のビルドでだけ、`FStaticMaterial` の呼び出し (JIPCardMesh.cpp) がコンパイルできなかった。
- Steam が起動していないとき、ゲームは「Steam: not available (offline mode)」とログに出して、そのまま遊べる (実績・ランキングは無効)。Steam を起動した状態でのパッケージの確認は、まだ。
- 現行ソースの Shipping と最終デポでの確認は別途行う。
