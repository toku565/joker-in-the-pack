#pragma once

#include "CoreMinimal.h"
#include "Core/JIPMachines.h"
#include "Core/JIPRules.h"
#include "Game/JIPAutoSave.h"
#include "Core/JIPSkills.h"
#include "Game/JIPSaveGame.h"
#include "GameFramework/GameModeBase.h"
#include "JIPGameMode.generated.h"

class AJIPBuildGhost;
class AJIPCardField;
class AJIPCharacter;
class AJIPDiscardTray;
class AJIPEnvironment;
class AJIPMachine;
class AJIPSorter;
class APlayerStart;
class UJIPSaveGame;
class UGameViewportClient;

// ランキング・実績用の、そのランの記録
struct FJIPRunStats
{
	int64 PeakChips = 0;       // 持っていたチップの最大 (セント)
	int64 TotalIncome = 0;     // 稼いだ総額 (セント。ミッションの報酬も入る)
	int64 CardsSold = 0;       // 納品したカードの枚数
	int64 BestCpm = 0;         // 毎分の稼ぎの最大 (セント)
	int32 Builds = 0;          // 建てた装置の数
	int32 BeltMax = 0;         // コンベアの上にあったものの最大数
	int32 BestCardsPm = 0;     // 毎分の納品枚数の最大
};

UENUM()
// ミッション (画面左上のカード)。1つずつ達成すると、チップがもらえる
enum class EMissionKind : uint8 { PickCards, Deliver, BuySkill, UseBlower, BuildMachine, FindJoker, ConveyorDeliver, UseVacuum };

struct FMissionDef
{
	EMissionKind Kind;
	int32 Param;          // BuySkill = ESkill の番号 / BuildMachine = EMachine の番号
	int32 Target;         // 何回・何枚・何ミリ秒 (UseBlower) で達成か
	int64 RewardCents;
	const TCHAR* TitleEn;
	const TCHAR* TitleJa;
	const TCHAR* DescEn;
	const TCHAR* DescJa;
};

enum class EJIPPhase : uint8
{
	Playing,
	Paused,
	Results,
	Benchmark,
	Title,     // タイトル画面 (背景はゲームの部屋)
	Loading,   // ニューゲームの読み込み画面 (ゲームの目的を表示)
};

struct FJIPToast
{
	FString Text;
	FLinearColor Color = FLinearColor::White;
	float TimeLeft = 3.f;
	bool bBig = false;
};

// コンベアの1本 (始点から Yaw の向きへ Length cm)。長い区間は何本かに分けて置く
struct FJIPConveyorSeg
{
	FVector Start = FVector::ZeroVector;
	float Yaw = 0.f;
	float Length = 0.f;
};

// ベンチマーク1段階分の結果
struct FJIPBenchRow
{
	int32 Cards = 0;
	float StaticFps = 0.f;
	float StaticP95Ms = 0.f;
	float MovingFps = 0.f;
	float MovingP95Ms = 0.f;
	float SimMs = 0.f;
	float SyncMs = 0.f;
};

/**
 * 1ラン = 1ステージ の進行役。
 * 起動オプション (コマンドライン): -Stage=Casino -Difficulty=Normal -Cards=20000000 -Seed=123 -Surface=10000
 */
UCLASS()
class JOKERINTHEPACK_API AJIPGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AJIPGameMode();

	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual AActor* ChoosePlayerStart_Implementation(AController* Player) override;
	virtual void StartPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	// ---- プレイヤーの操作 ----
	bool TryPickCard(int32 LiveIndex);
	// 投げる: 右手の手札から一番新しいカードを取り出す。手札が空なら所持 (箱) から取り出す
	bool TakeCardToThrow(jip::Card& OutCard, jip::Pack& Contents);
	// 掃除機で吸ったカードを所持 (箱) に直接入れる (右手の手札・役判定は通さない)
	void AddVacuumedCards(const TArray<jip::Card>& Cards, const jip::Packages& Contents);
	// 所持 (箱) にあと何枚入るか
	int32 GetHeldRoom() const { return FMath::Max(0, GetHeldCapacity() - static_cast<int32>(Held.size())); }
	// 掃除機で吸い込める残り (The Dealer で、所持の容量より多く入る)
	int32 GetVacuumRoom() const { return FMath::Max(0, FMath::RoundToInt(static_cast<float>(GetHeldCapacity()) * Buffs.VacuumCapacity) - static_cast<int32>(Held.size())); }
	// 残り枚数 (山の中 + 地上 + 右手の手札 + 所持)。手で持っているカードは納品するまで減らない
	int64 GetRemainingCards() const;

	// テスト用: ランを始めたときのチップ (セント)。本番では 0 に戻す
	static constexpr int64 TestStartChipsCents = 0; // 初期所持金はゼロ
	void SellHeldAtTray(const FVector& PlayerLocation);
	void TogglePause();
	void EndRun();      // 撤収
	// ---- タイトル・メニュー ----
	void StartNewGame(bool bDiscardSave = false);   // タイトルから: 読み込み画面を出して、ランを始める。セーブがあるときは消す (確認はメニューでする)
	void SetNewGameCards(int64 Cards);   // ニューゲームの山の枚数 (200万 / 2000万 / 2億)
	void StartContinue();          // タイトルから: オートセーブを読み込んで、続きから始める
	// ---- 実績とランキング ----
	void UnlockAchievement(int32 Index);   // JIPAch::EId。解除済みなら何もしない
	bool HasAchievement(int32 Index) const;
	const FJIPRunStats& GetRunStats() const { return Stats; }
#if !UE_BUILD_SHIPPING
	void GetBotSnapshot(FJIPRunSave& Out) const { BuildRunSave(Out); }
	float GetBotCeiling() const { return BuiltCeiling; }
	int32 GetBotBlowerMs() const { return BlowerMs; }
#endif
	void NoteCardsSold(int32 Count);
	void UploadRankings(bool bFinal);      // Steam のリーダーボードに、いまの記録を送る (間隔を空ける。bFinal = 必ず送る)
	// ---- ミッションとヒント ----
	static int32 NumMissions();
	static const FMissionDef& GetMissionDef(int32 Index);
	int32 GetMissionIndex() const { return MissionIndex; }
	int32 GetMissionProgress() const { return MissionProgress; }
	float GetMissionFlash() const { return MissionFlash; }
	void MissionEvent(EMissionKind Kind, int32 Param = 0, int32 Amount = 1);
	// 1回きりのヒント。Bit ごとに、プロフィールに「見せた」と残す
	void ShowHint(int32 Bit, const TCHAR* En, const TCHAR* Ja);
	// ---- オートセーブ ----
	void RequestAutoSave();        // 少しあとに保存する (続けて呼ばれても1回にまとめる)
	bool DoAutoSave(bool bSync);   // 同期保存で書き込みに失敗したら false
	const JIPAutoSave::FSummary& GetContinueSummary() const { return ContinueSummary; }
	float GetAutoSaveFlash() const { return AutoSaveFlash; }
	void ReturnToTitle();          // 今のランを記録して、タイトルへ戻る
	void QuitToDesktop();          // 記録して、ゲームを終了する
	void SetLanguage(int32 Index);
	static void ApplyLanguageIndex(int32 Index); // 0 = 日本語 / 1 = English。保存する
	bool HasContinue() const { return ContinueSummary.bValid || (!bAutoTest && ContinueSummary.Issue == JIPAutoSave::EReadIssue::Unavailable); }
	bool IsNoSaveRun() const { return bNoRunSave; }
	float GetLoadingProgress() const { return FMath::Clamp(LoadingTime / MinLoadingSeconds, 0.f, 1.f); }
	int32 GetRunCounter() const { return RunCounter; }
	FRotator GetStartRotation() const { return StartRotation; }
	void RestartRun();
	void ResumeAfterResults();     // リザルトから、プレイに戻る (山が空のときは、もう一度リザルトに入らない)
	void ToggleCodex() { bShowCodex = !bShowCodex; if (bShowCodex) { bShowTree = false; if (bShowOptions) { ToggleOptions(); } } }
	void ToggleTree() { bShowTree = !bShowTree; if (bShowTree) { bShowCodex = false; if (bShowOptions) { ToggleOptions(); } } }
	// オプション画面 (T)。開いている間はラン時間が止まる。閉じるときに保存する
	void ToggleOptions();
	bool IsOptionsOpen() const { return bShowOptions; }
	// 画面の所持金が増えるときの「カチカチ」音を消すか。機械 (コンベア) からの納品で増えていて、納品ボックスの範囲の外にいるとき
	bool ShouldMuteChipTick() const;
	FJIPOptions& GetOptions();
	// 設定を画面・描画に反映する。bDisplay=true でウィンドウの大きさ・モードも更新する
	void ApplyOptions(bool bDisplay);
	// スキルツリーで開放する。買えなければ理由をトーストで出して false
	bool TryBuySkill(jip::ESkill Skill);
	void ToggleBenchmark();

	// ---- 装置 (発電機・回収機・仕分け機) ----
	// 装置が所持 (箱) のカードを出し入れする
	std::vector<jip::Card>& HeldMutable() { return Held; }
	jip::Packages& HeldPackages();
	// 仕分け機などが手で取り出したジョーカーを見つけたことにする
	void ReportJokerFound(int32 JokerId) { OnJokerFound(JokerId); }
	const TArray<TObjectPtr<AJIPMachine>>& GetMachines() const { return Machines; }
	// スキルツリーで開放済みの装置
	TArray<jip::EMachine> GetBuildableMachines() const;
	// Location に建てられるか。建てられなければ理由を OutReason に入れる
	// いまその機械を建てるのにかかる費用 (同じ機械を持っている台数で上がる)
	int64 BuildCostFor(jip::EMachine Kind, float LengthCm = jip::ConveyorLengthCm) const;
	// Ignore: 移動中の装置 (自分には重ならない扱い)
	bool CanBuildAt(jip::EMachine Kind, const FVector& Location, float YawDeg, FString& OutReason, float LengthCm = jip::ConveyorLengthCm, bool bCheckCost = true, const AJIPMachine* Ignore = nullptr) const;
	// 発電機の電力が届く範囲か (範囲外にも置けるが、電力が無いので動かない)
	bool IsInPowerRange(const FVector& Location) const;
	bool TryBuildMachine(jip::EMachine Kind, const FVector& Location, float YawDeg, float LengthCm = jip::ConveyorLengthCm);
	// ---- コンベア: 始点 A から終点 B まで、300cm 以下の本数に分けて置く ----
	void PlanConveyorRun(const FVector& A, const FVector& B, TArray<FJIPConveyorSeg>& Out) const;
	bool CanBuildConveyorRun(const FVector& A, const FVector& B, FString& OutReason, int64& OutCost) const;
	bool TryBuildConveyorRun(const FVector& A, const FVector& B);
	// 始点を置ける所か (山の上・壁の外は不可)
	bool CanStartConveyorAt(const FVector& Point, FString& OutReason) const;
	// 吸着: Aim の近くの接続部を探す。bStart = 始点 (装置の出口・コンベアの奥の端) / 終点 (装置の入口・コンベアの手前の端・納品ボックス)。
	// From は終点を探すときの始点 (納品ボックスへの向きに使う)。見つかったら OutPoint (床の高さ) を返す
	bool FindConveyorSnap(const FVector& Aim, bool bStart, const FVector& From, FVector& OutPoint, const AJIPMachine* Ignore = nullptr) const;
	void ShowConveyorGhost(const FVector& A, const FVector* B, bool bValid, bool bSnapA, bool bSnapB);
	// 装置を撤去して、建設費を全額返す
	bool TryDemolish(AJIPMachine* Machine);
	// 置いた装置を、別の場所・向きへ置き直す (無料。中のカードはそのまま)
	bool TryMoveMachine(AJIPMachine* Machine, const FVector& Location, float YawDeg);
	// Point の近くにある装置 (撤去・状態の表示に使う)
	AJIPMachine* FindMachineAt(const FVector& Point, float Margin = 30.f) const;
	// Q: 近くの装置を操作する。何かしたら true
	bool InteractMachines(const FVector& PlayerLocation);
	FString GetMachinePrompt(const FVector& PlayerLocation) const;
	void ShowBuildGhost(jip::EMachine Kind, const FVector& Location, float YawDeg, bool bValid, float LengthCm = jip::ConveyorLengthCm);
	void HideBuildGhost();
	// 回収機の回収範囲・発電機の電力範囲の輪 (置くとき・照準を向けたとき)
	void ShowRangeRing(const FVector& Center, float Radius, bool bPower);
	void HideRangeRing();
	// 納品ボックスへの自動納品 (コンベアの終点・近づいたカード)。まとめて売って、チップにする
	void CollectTrayCards();
	// bByMachine: コンベアなど機械からの納品 = true / 投げた・手持ちの納品 = false (ポップの文字色が変わる)
	void DeliverCard(const jip::Card& C, bool bByMachine = true);
	// テスト用: スキルツリーのボタンで、押すたびに $100,000 もらえる
	void GrantTestChips();
	// ---- ジョーカーの拡大表示 (スロットマシンの画面をクリック) ----
	bool TryInspectJokerInView(const FVector& Origin, const FVector& Dir);
	// 視線の先にある、ジョーカーを飾ったスロットマシンの番号 (取得順)。無ければ -1 (照準の案内に使う)
	int32 GetJokerScreenInView(const FVector& Origin, const FVector& Dir) const;
	void CloseInspect() { bShowInspect = false; }
	void InspectStep(int32 Dir);
	bool IsInspectOpen() const { return bShowInspect; }
	int32 GetInspectIndex() const { return InspectIndex; }
	float GetInspectOpenTime() const { return InspectOpenTime; }
	void SpawnTestJoker();                 // テスト用: ジョーカーを目の前の山の表面に出して、目印を出す (F10)
	bool GetTestBeacon(FVector& Out) const;   // 目印を出しているとき、いちばん近いジョーカーの位置
	// 見つけたジョーカーの演出 (大きくカードを見せる)。Id = 0 / 残り 0 なら出さない
	int32 GetJokerRevealId() const { return JokerRevealId; }
	float GetJokerRevealTimeLeft() const { return JokerRevealTime; }
	// 役ができたときの大きな表示 (その役を初めて作ったとき・大きな役のとき)
	static constexpr float HandRevealSeconds = 4.5f;
	float GetHandRevealTimeLeft() const { return HandRevealTime; }
	jip::EHand GetHandRevealHand() const { return HandRevealHand; }
	const TArray<jip::Card>& GetHandRevealCards() const { return HandRevealCards; }
	int64 GetHandRevealBonus() const { return HandRevealBonus; }
	bool IsHandRevealFirstEver() const { return bHandRevealFirstEver; }
	// スキルツリーで新しく使えるようになった道具のホットバーの枠 (持ち替えるまで光らせる。無ければ -1)
	int32 GetNewToolSlot() const { return NewToolSlot; }
	float GetNewToolAge() const { return NewToolAge; }
	void ClearNewToolSlot(int32 Slot) { if (Slot == NewToolSlot) { NewToolSlot = -1; } }
	// いまのミッションが開放するスキル (スキルツリーで目立たせる。無ければ -1)
	int32 GetMissionSkill() const;
	// 最後のミッションで表に出したジョーカーの位置 (まだ拾っていなければ。HUD で目印を出す)
	bool GetGuideJokerTarget(FVector& Out) const;
	// 照準を向けた装置の電源を入れる・切る (回収機・仕分け機・ドローン基地)
	bool ToggleMachineEnabled(AJIPMachine* Machine);
	void AddToast(const FString& Text, const FLinearColor& Color = FLinearColor::White, float Seconds = 3.f, bool bBig = false);

	// ---- HUD 用 ----
	EJIPPhase GetPhase() const { return Phase; }
	AJIPCardField* GetField() const { return Field; }
	AJIPDiscardTray* GetTray() const { return Tray; }
	const jip::RunSetup& GetSetup() const { return Setup; }
	const jip::CardStack& GetStack() const { return Stack; }
	const std::vector<jip::Card>& GetHeld() const { return Held; }
	int32 GetHeldCapacity() const;
	const jip::BuffState& GetBuffs() const { return Buffs; }
	int64 GetChipsCents() const { return ChipsCents; }
	float GetElapsedSeconds() const { return static_cast<float>(Elapsed); }
	float GetSpeedRecordSeconds() const { return static_cast<float>(SpeedRecord); }
	int64 GetCentsPerMinute() const;
	double GetAutoCentsPerMinute() const;
	bool GetHeldJokerAlert(int32& OutCount, float& OutMeters) const;
	void GetPowerSummary(float& OutDemandKW, float& OutSupplyKW) const;
	const TArray<int32>& GetFoundJokers() const { return FoundJokers; }
	int32 GetJokersTotal() const;
	const TArray<FJIPToast>& GetToasts() const { return Toasts; }
	TArrayView<FJIPToast> GetSaveNotices() { return SaveNotices; }
	bool IsCodexOpen() const { return bShowCodex; }
	bool IsTreeOpen() const { return bShowTree; }
	const jip::SkillTree& GetSkills() const { return Skills; }
	float GetSeerTimeLeft() const { return SeerTime; }
	bool GetSeerTarget(FVector& Out) const;
	UJIPSaveGame* GetSave() const { return SaveData; }
	FString GetRecordKey() const;
	const TArray<FJIPBenchRow>& GetBenchRows() const { return BenchRows; }
	FString GetBenchStatus() const;
	FString GetBenchCsvPath() const { return BenchCsvPath; }
	bool IsRanked() const { return Setup.Ranked && !bBenchmarkUsed; }

	// 山の表面を覆うカードとは別に、開始時に散らばらせておく枚数
	UPROPERTY(EditAnywhere, Category = "Run")
	int32 InitialSurfaceCards = 0;

protected:
	UPROPERTY(Transient) TObjectPtr<AJIPCardField> Field;
	UPROPERTY(Transient) TObjectPtr<AJIPDiscardTray> Tray;
	UPROPERTY(Transient) TArray<TObjectPtr<AJIPMachine>> Machines;
	UPROPERTY(Transient) TObjectPtr<AJIPBuildGhost> BuildGhost;
	UPROPERTY(Transient) TObjectPtr<AJIPBuildGhost> RangeRing;
	UPROPERTY(Transient) TObjectPtr<AJIPEnvironment> Environment;
	UPROPERTY(Transient) TObjectPtr<APlayerStart> StartSpot;
	UPROPERTY(Transient) TObjectPtr<UJIPSaveGame> SaveData;

private:
	jip::RunSetup Setup;
	jip::RunSetup RequestedSetup;
	jip::PileConfig PileCfg;
	EJIPPhase Phase = EJIPPhase::Playing;

	jip::CardStack Stack{ 7 };
	std::vector<jip::Card> Held;
	jip::Packages HeldPacks;
	jip::BuffState Buffs;
	TArray<int32> FoundJokers;
	int64 ChipsCents = 0;
	double Elapsed = 0.0;
	double SpeedRecord = -1.0;
	TArray<FJIPEarning> Earnings;
	int64 AutoCentsLastMinute = 0;
	float DemandKW = 0.f;
	float SupplyKW = 0.f;
	int32 HeldJokerCount = 0;
	float NearestJokerMeters = 0.f;
	TArray<FJIPToast> Toasts;
	// 通常の通知で押し出されないようにし、同じ種類の失敗はまとめる
	enum ESaveNotice { RunWriteNotice, ProfileNotice, RunStatusNotice, LoadHintNotice, NumSaveNotices };
	FJIPToast SaveNotices[NumSaveNotices];
	bool bShowCodex = false;
	bool bShowTree = false;
	bool bShowOptions = false;
	FJIPOptions FallbackOptions; // セーブが無いとき用
	jip::SkillTree Skills;
	int32 JokerRevealId = 0;
	float JokerRevealTime = 0.f;
	float HandRevealTime = 0.f;
	jip::EHand HandRevealHand = jip::EHand::None;
	TArray<jip::Card> HandRevealCards;
	int64 HandRevealBonus = 0;
	bool bHandRevealFirstEver = false;
	int32 NewToolSlot = -1;
	float NewToolAge = 0.f;
	void NoteNewTool(jip::ESkill Skill, bool bHadBuild);
	// 最後のミッション (ジョーカーを見つけよう) では、決まったジョーカーを1枚、山の表面に出す
	bool bGuideJokerChecked = false;
	int32 DroppedGuideId = 0;   // 既に地上にある札を案内するときは0
	float GuideJokerTimer = 0.f;
	bool bGuideRetry = false;
	FVector GuideAttemptFrom = FVector::ZeroVector;
	FVector GuideJokerPos = FVector::ZeroVector;
	// 自動テスト (-JIPAutoTest -JIPBuildTest): 建設・コンベア・撤去・役の表示・新しい道具・ツリー・確定ジョーカーを順に試して撮影する
	float BuildTestTime = 0.f;
	FVector BuildTestCol = FVector::ZeroVector;
	FVector BuildTestGen = FVector::ZeroVector;
	FVector BuildTestMoveTo = FVector::ZeroVector;
	float BuildTestColYaw = 0.f;
	FVector BuildTestStart = FVector::ZeroVector;
	FVector BuildTestMid = FVector::ZeroVector;
	FVector BuildTestEnd = FVector::ZeroVector;
	FVector BuildTestCam = FVector::ZeroVector;
	FVector BuildTestLook = FVector::ZeroVector;
	void TickBuildTest(float DeltaSeconds, APlayerController* PC, AJIPCharacter* Ch);
	// 自動テスト (-JIPAutoTest -JIPSmoothTest): 床から山へ歩きながら向きを変え、フレームの時間とカメラの動きのなめらかさを測る
	void TickSmoothTest(float DeltaSeconds, APlayerController* PC, AJIPCharacter* Ch);
	// 自動テスト (-JIPAutoTest -JIPOverlapTest): 床にカードをばらまいて、止まったあとに重なってちらつく組を数える
	void TickOverlapTest(float DeltaSeconds, APlayerController* PC, AJIPCharacter* Ch);
	FVector OverlapSpot = FVector::ZeroVector;
	int32 OverlapMotionFrame = 0;
	TArray<float> SmoothDt, SmoothSpeed, SmoothDz;
	FVector SmoothPrev = FVector::ZeroVector;
	TArray<FVector3f> SmoothThreads;   // ゲームスレッド・描画スレッド・GPU の ms
	float SmoothPrevDt = 0.f;   // ゲームモードの Tick は体の移動より先に来るので、いま見える動きは前のフレームの時間で進んだ分
	void TickGuideJoker(float DeltaSeconds);
	// 装置を1台置く (確認と支払いは呼ぶ側)。置いた装置を返す
	AJIPMachine* SpawnBuiltMachine(jip::EMachine Kind, const FVector& Location, float YawDeg, float LengthCm, int64 Cost);
	void NoteBuilt(jip::EMachine Kind);
	std::vector<jip::Card> PendingMachine;   // 機械からの納品 (まとめて売る)
	std::vector<jip::Card> PendingManual;    // 投げた・手持ちからの納品
	float DeliveryTimer = 0.f;
	bool bPileEmptyAcknowledged = false;   // 山が空になったあと、リザルトから戻ってきた
	bool bDevCardsFromCommandLine = false;   // -JIPDev -Cards=N のとき、タイトルで選んだ山の大きさより優先する
	double LastMachineDeliveryTime = -100.0;   // コンベアなど機械からの納品があったラン時刻
	TWeakObjectPtr<class UAudioComponent> DeliverySound;   // 納品の音 (納品ボックスの範囲を出たら止める)
	float SeerTime = 0.f;
	bool bBenchmarkUsed = false;
	FRandomStream LuckRandom;

	void BuildRoom(bool bForce = false);
	float DesiredRoomMargin() const;   // 山のまわりの床の余白 (cm): 基本 + 山が大きいぶん + 部屋拡張スキル
	float BuiltWidth = 0.f;
	bool bRoomBuilt = false;
	int32 BuiltCells = 0;
	float BuiltCeiling = 0.f;
	bool bTestBeacon = false;
	bool bShowInspect = false;
	int32 InspectIndex = 0;
	float InspectOpenTime = 0.f;   // 開いた時刻 (実時間。演出用)
	FVector StartLocation = FVector::ZeroVector;
	FRotator StartRotation = FRotator::ZeroRotator;

	// ---- ベンチマーク ----
	enum class EBenchStage : uint8 { Idle, Warmup, MeasureStatic, Stir, MeasureMoving };
	EBenchStage BenchStage = EBenchStage::Idle;
	int32 BenchStep = 0;
	float BenchTimer = 0.f;
	float BenchStirTimer = 0.f;
	TArray<float> BenchFrames;
	double BenchSimAcc = 0.0;
	double BenchSyncAcc = 0.0;
	FJIPBenchRow BenchCurrent;
	TArray<FJIPBenchRow> BenchRows;
	FString BenchCsvPath;

	void ParseOptions(const FString& Options);
	void ShowRunStartToasts();
	int32 MissionIndex = 0;
	int32 MissionProgress = 0;
	int32 VacuumCards = 0;
	bool bConveyorDelivered = false;
	FJIPRunStats Stats;
	TArray<TPair<double, int32>> CardEvents;   // (時刻, 納品枚数)。毎分の枚数用
	float StatsTimer = 0.f;
	double LastRankUpload = -1000.0;
	int32 BlowerMs = 0;
	float MissionFlash = 0.f;
	float HintCheckTimer = 0.f;
	bool MissionAlreadyDone(const FMissionDef& D) const;
	void CompleteMission();
	void BuildRunSave(FJIPRunSave& Out) const;
	void RestoreMachines(const FJIPRunSave& Save);
	void PlacePlayerFromSave(const FJIPRunSave& Save);
	int32 SpillCards(const TArray<jip::Card>& In, const FVector& Base, float Spread);   // 箱詰め・帯付きはほどいて、その場に散らばらせる。散らばした枚数を返す
	JIPAutoSave::FSummary ContinueSummary;
	bool bNoRunSave = false;   // 退避できず、保存なしでの開始を確認したラン
	float AutoSaveTimer = 0.f;
	// ウィンドウモード・解像度の変更は、少し待ってから (連続して切り替えたときに暗転して戻らなくなるのを避ける)、変わったときだけ 1 回で反映する
	bool bWinPending = false;
	float WinApplyDelay = 0.f;
	int32 WinPendingMode = 0;
	FIntPoint WinPendingRes = FIntPoint(1920, 1080);
	int32 WinAppliedMode = -1;
	FIntPoint WinAppliedRes = FIntPoint::ZeroValue;
	void ApplyWindowNow();
	float AutoSaveDelay = -1.f;
	float AutoSaveFlash = 0.f;
	bool bLoadPending = false;
	bool bLoadedRun = false;
	void ShowLoadFailure();
	bool SaveBeforeExit(bool bCanPrompt);
	void ShowDeleteFailure();
	bool bExitSaveStarted = false;
	TWeakObjectPtr<UGameViewportClient> ExitViewport;
	FDelegateHandle CloseRequestHandle;
	void PlacePlayerAtStart();
	static constexpr float MinLoadingSeconds = 4.f;
	float LoadingTime = 0.f;
	int32 LoadingFrames = 0;
	int32 RunCounter = 0;
	bool bRunDirty = false;     // タイトルへ戻った後など、山を作り直す必要がある
	// -JIPMenuShots: タイトル・メニューの画面を順に撮影して終わる (見た目の確認用)
	float MenuShotTime = 0.f;
	int32 MenuShotStep = 0;
	void TickMenuShots(float DeltaSeconds);
	// -JIPSaveTest: 状態を作って保存 → タイトルへ戻る → つづきから、で同じ状態に戻るか確かめる
	float SaveTestTime = 0.f;
	int32 SaveTestStep = 0;
	FString SaveTestBefore;
	FString SaveTestState() const;
	void TickSaveTest(float DeltaSeconds);
	void BeginRun(const FJIPRunSave* Load = nullptr);
	void ClearMachines();
	void RefreshObstacles();
	void TickDeliveries(float DeltaSeconds);
	void CollectWithoutPayout();
	jip::MachineClock MachineTime;
	void DistributePower(float DeltaSeconds);
	void UpdateMachinePower(float DeltaSeconds);
	void AddIncome(int64 Cents);
	void CreditIncome(int64 Final, bool bMachine);
	jip::SaleResult SellAndCredit(const std::vector<jip::Card>& Cards, bool bMachine);
	void OnJokerFound(int32 JokerId);
	void TickBenchmark(float DeltaSeconds);

	// ---- 自動テスト (-JIPAutoTest -JIPOutDir=...) ----
	// 決まった操作を自動で行い、スクリーンショット・ログ・ベンチ結果を OutDir にコピーして終了する
	bool bAutoTest = false;
	bool bBotRequested = false;
#if !UE_BUILD_SHIPPING
	TSharedPtr<class FJIPPlayBot> PlayBot;
#endif
	float AutoTestTime = 0.f;
	int32 AutoTestStep = 0;
	int32 AutoTestPicks = 0;
	double AutoTestFpsAcc = 0.0;
	int32 AutoTestFrames = 0;
	// 1フレームの内訳 (ゲームスレッド・描画スレッド・GPU) の合計。どこが重いかを見る
	double AutoTestGameMs = 0.0;
	double AutoTestRenderMs = 0.0;
	double AutoTestGpuMs = 0.0;
	int32 AutoTestPerfTrial = 0;
	int32 BlowDiagLastSlot = 0;
	bool bAutoVacuumStarted = false;
	float AutoVacuumStartTime = 0.f;
	int32 AutoVacuumHeldBefore = 0;
	int64 AutoVacuumRemainBefore = 0;
	FString AutoTestOutDir;
	float AutoTestSkirtRadius = 500.f;
	FString AutoTestReport; // 各段階の状態 (autotest.txt に書き出す。game.log は書き込み中でコピーできないことがある)
	void TickAutoTest(float DeltaSeconds);
	// 見た目の確認用 (-JIPAutoTest -JIPShowcase): 全部の装置を並べて、近くから撮影して終わる
	struct FShowView { FString Name; FVector Cam; FVector Target; };
	TArray<FShowView> ShowViews;
	float ShowcaseTime = 0.f;
	bool bShowcaseSpawned = false;
	int32 ShowcaseTeleported = -1;
	int32 ShowcaseShot = -1;
	void TickShowcase(float DeltaSeconds, APlayerController* PC, AJIPCharacter* Ch);
	// ストア用の画像・トレーラー用の映像 (-JIPAutoTest -JIPStoreShots): 約60秒の決まった流れ。-JIPLang=en/ja/zh で言語を指定
	float StoreTime = 0.f;
	int32 StoreScene = -1;
	int32 StoreShotsDone = 0;
	bool bStoreMachinesSpawned = false;
	void TickStoreShots(float DeltaSeconds, APlayerController* PC, AJIPCharacter* Ch);
	void AutoTestShot(const FString& Name);
	void AutoTestLogState(const TCHAR* Label);
	void AutoTestFinish();
	void FinishBenchmark(bool bCompleted);
	void PlacePlayerForBenchmark();
	void SaveRecords(bool bIncludeChips);
	static void ComputeFrameStats(const TArray<float>& Frames, float& OutFps, float& OutP95Ms);
};
