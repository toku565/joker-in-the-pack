#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Templates/Function.h"
#include "Core/JIPCoreTypes.h"
#include "Core/JIPPileModel.h"
#include "Cards/JIPShellMaintenance.h"
#include "Cards/JIPCardToolClock.h"
#include "JIPCardField.generated.h"

class AJIPGameMode;
class UTexture2D;
class UMaterialInstanceDynamic;
class UInstancedStaticMeshComponent;
class UProceduralMeshComponent;
class UStaticMesh;
class UMaterialInterface;

// オートセーブ用: カード1枚の読み書き
inline void JIPSerCard(FArchive& Ar, jip::Card& C, bool bPackHandPaid = false)
{
	// 版6の地上・山だけ、表裏の次のビットに役の支払いを入れる
	uint8 Flags = C.FaceUp;
	if (bPackHandPaid && Ar.IsSaving()) { Flags |= static_cast<uint8>(C.HandPaid << 1); }
	Ar << C.Kind << C.Suit << C.Rank << C.Back << C.Condition << C.JokerId << Flags;
	if (Ar.IsLoading())
	{
		C.FaceUp = bPackHandPaid ? static_cast<uint8>(Flags & 1) : Flags;
		C.HandPaid = bPackHandPaid ? static_cast<uint8>(Flags >> 1) : 0;
	}
}

// オートセーブ用: 地上のカード1枚 (位置・向き。動いている途中なら速さも)
struct FJIPLiveRec
{
	jip::Card Data;
	FVector3f Pos = FVector3f::ZeroVector;
	FQuat4f Rot = FQuat4f::Identity;
	bool bAwake = false;
	FVector3f Vel = FVector3f::ZeroVector;
	FVector3f Ang = FVector3f::ZeroVector;
};

// オートセーブ用: カードの山の状態 (山の掘った跡 + 地上のカード)
struct FJIPFieldSnapshot
{
	jip::PileSnapshot Pile;
	TArray<FJIPLiveRec> Live;
	void Write(FArchive& Ar) const;
	bool Read(FArchive& Ar, uint32 Version);
};

// 地上に出ている (実体化した) カード1枚
struct FJIPLiveCard
{
	FVector3f Pos = FVector3f::ZeroVector;
	FVector3f Vel = FVector3f::ZeroVector;
	FQuat4f Rot = FQuat4f::Identity;
	FVector3f AngVel = FVector3f::ZeroVector;
	float RestTime = 0.f;
	// 起きたまま同じ所で小刻みに動き続けているカードを見つける用 (基準の位置と、その近くに居続けた時間)
	FVector3f JitterAnchor = FVector3f::ZeroVector;
	float JitterTime = 0.f;
	bool bAwake = false;
	float AwakeAge = 0.f; // 起きてから動き続けている時間 (秒)。長すぎると山に戻す
	jip::Card Data;
	// 前回描画に渡した位置 (動きベクトル用)
	FVector3f PrevPos = FVector3f::ZeroVector;
	FQuat4f PrevRot = FQuat4f::Identity;
	uint64 ShadowId = 0;
	int32 ShadowSlot = INDEX_NONE;
	bool bShadowMoved = true;
	// 診断用: 1 = 表面を埋めるために置いたカード, 2 = 一度でも動いた (飛ばされた・投げた) カード
	uint8 Origin = 0;
	bool bCentered = false, bLastCorrection = false; // 交差診断用
};

// 表面の被覆計算用: カード1枚を真上から見た形 (平行四辺形) と、かかる小区画の範囲
struct FJIPShellStamp
{
	float X = 0.f, Y = 0.f, Z = 0.f;
	float ZLow = 0.f, ZHigh = 0.f; // 傾きを含めたカードの一番低い所・高い所の層 (重なり順を決めるのに使う)
	float AXx = 0.f, AXy = 0.f, AYx = 0.f, AYy = 0.f, InvDet = 0.f;
	int32 GX0 = 0, GX1 = -1, GY0 = 0, GY1 = -1; // GX1 < GX0 なら対象外
	bool bBuried = false; // 山の表面より下に埋もれている (崩れて上に積もった)
};

// 吸い込みの調整 (装置 = 回収機が使う)。省略すると手持ちの掃除機と同じ
struct FJIPVacuumOptions
{
	bool bAllowJokers = false;   // ジョーカーも吸う (自動では見つからない)
	float* Accum = nullptr;      // 装置ごとの端数 (省略すると手持ちの掃除機と共用)
	float PullScale = 1.f;       // 吸い寄せる速さの倍率
	float AbsorbRadius = 0.f;    // 吸い込み口に入ったとみなす距離 (0 = 既定)
	float TubeMin = 22.f;        // 吸い込み口のそばでの筒の太さの下限
	bool bLift = true;           // 吸い始めにカードを浮かせる (装置は床のまま滑らせる)
};

// 装置など、カードがぶつかる固定の障害物。XY は向きを持つ長方形か円、高さは床からの上面。カードは上に乗れる
struct FJIPObstacle
{
	float X = 0.f, Y = 0.f;
	float CosYaw = 1.f, SinYaw = 0.f;
	float HalfX = 0.f, HalfY = 0.f;   // 円のときは HalfX が半径
	float Top = 0.f;                   // 上面の高さ (ワールドZ)
	float Bottom = -1.0e9f;            // 下面の高さ。これより下 (すき間) のカードはぶつからない
	bool bRound = false;
	float Bounce = 1.2f;               // 横からぶつかったときの跳ね返り (1.0 = 止まる、2.0 = 同じ速さで跳ね返る)
};

// 1ステップ分の計算結果 (並列計算の書き込み先)
struct FJIPStepOut
{
	FVector3f Pos;
	FVector3f Vel;
	FQuat4f Rot;
	FVector3f AngVel;
	float RestTime;
	FVector3f JitterAnchor;
	float JitterTime;
	bool bSleep;
};

USTRUCT(BlueprintType)
struct FJIPFieldStats
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) int32 LiveCards = 0;
	UPROPERTY(BlueprintReadOnly) int32 AwakeCards = 0;
	UPROPERTY(BlueprintReadOnly) int64 RemainingCards = 0; // 山の中 + 地上
	UPROPERTY(BlueprintReadOnly) float SimMs = 0.f;
	UPROPERTY(BlueprintReadOnly) float RenderSyncMs = 0.f;
	UPROPERTY(BlueprintReadOnly) float ShellMs = 0.f;      // 表面の補充にかかった時間
	UPROPERTY(BlueprintReadOnly) int32 ShellSpawned = 0;   // 前回の補充で出した枚数
	UPROPERTY(BlueprintReadOnly) int32 NearSubs = 0;       // プレイヤーの近く (2枚重ねの範囲) の小区画の数
	UPROPERTY(BlueprintReadOnly) int32 NearBare = 0;       // そのうち覆われていない所
	UPROPERTY(BlueprintReadOnly) int32 NearThin = 0;       // そのうち1枚しか覆っていない所
	UPROPERTY(BlueprintReadOnly) int32 Picks = 0;          // 拾った回数 (累計)
	UPROPERTY(BlueprintReadOnly) int32 PickPops = 0;       // そのうち、拾った跡に見える穴ができて新しいカードを置いた回数 (0 が理想)
};

/**
 * カードの山と、地上に出ているカード全部を管理するアクター。
 *
 * - 山の中身: jip::PileModel (データのみ。見た目は「カードが詰まった塊」のハイトフィールド)
 * - 地上のカード: 自前の軽量物理 (重力・空気抵抗・カード同士の重なり・眠り) + インスタンス描画
 *
 * 仕様書では表層を Chaos で動かす案だったが、数万枚を同時に動かすため M0 では
 * カード専用の軽量シミュレーションにした。ParallelFor で全コアを使う。
 */
// 外部 (キャラクター・ゲームモード・HUD) の Tick 全体の時間 (ms 合計)。計測用
extern JOKERINTHEPACK_API double GJIPProfExt[4]; // 0=Character 1=GameMode 2=HUD 3=Controller

// ゲームスレッド専用。照合と計測は -JIPPerfCheck のときだけ。
namespace JIPPerf
{
	enum ESection { Local, Place, Dig, Vacuum, Refill, Absorb, Avalanche, Grid, Sim, Mesh, Chunk, Submit, Sync, Shadow, Belt, Ghost, Count };
	extern bool bEnabled;
	extern double CheckSeconds;
	struct FComparison
	{
		double Start = FPlatformTime::Seconds();
		~FComparison() { CheckSeconds += FPlatformTime::Seconds() - Start; }
	};
	bool Sample(ESection Section, int32 Interval);
	void Check(ESection Section, int32 Errors);
	void Record(ESection Section, double Start);
	struct FScope
	{
		ESection Section;
		double Start;
		explicit FScope(ESection InSection) : Section(InSection), Start(bEnabled ? FPlatformTime::Seconds() - CheckSeconds : 0.0) {}
		~FScope() { if (bEnabled) { Record(Section, Start); } }
	};
}

UCLASS()
class JOKERINTHEPACK_API AJIPCardField : public AActor
{
	GENERATED_BODY()

public:
	AJIPCardField();

	virtual void Tick(float DeltaSeconds) override;

	// 山を作り直す。InitialSurfaceCards 枚を表層に実体化して置く
	// Snapshot を渡すと、オートセーブの状態から再開する (山の掘った跡と、地上のカードを戻す)
	void InitField(const jip::PileConfig& Config, int32 InitialSurfaceCards, const FJIPFieldSnapshot* Snapshot = nullptr);
	void ExportSnapshot(FJIPFieldSnapshot& Out) const;

	// ---- プレイヤーの操作 ----
	// Point を中心に表層のカードをかき分け、塊が近ければ掘ってカードを出す
	// Radius: 0 なら HandRadius。bBlow: カードブロワー (カードを視線の向こうへ吹き飛ばす)
	void DigAt(const FVector& Point, const FVector& ViewDir, float DeltaSeconds, float DigSpeedMultiplier, float Radius = 0.f, bool bBlow = false);
	void ClearHandInput() { HandInput = {}; }
	void AdvanceCards(float DeltaSeconds, AJIPGameMode& Game, TFunctionRef<void()> StepMachines);
	void AimVacuum(const FVector& Point, const FVector& Nozzle, float Rate, float Radius);
	// 業務用掃除機: Point (照準が当たった所) の周りのカードを吸い上げてノズルへ飛ばし、ノズルまで届いたカードを回収する。
	// 地上のカードが足りなければ山の中から吸い出す。ジョーカー (偽物も) はノズルに入らないので吸わずに残す。
	// 回収したカード (最大 MaxAbsorb 枚) を OutSucked に入れる
	// Options: 装置 (回収機など) の吸い込み方。手持ちは nullptr
	void VacuumAt(const FVector& Point, const FVector& Nozzle, float DeltaSeconds, float Rate, float Radius, int32 MaxAbsorb, TArray<jip::Card>& OutSucked, jip::Packages& OutPacks, const FJIPVacuumOptions* Options);

	// ---- 納品 ----
	// 動いている (飛んでいる) カードのうち、Center から水平 Radius 以内で高さが ZMin..ZMax にあるものを取り除いて OutCards に入れる。
	// 納品ボックスに近づいたカードの納品に使う。本物のジョーカーは取らない
	// 向きのある長方形の真上 (天板など) の飛んでいるカードを取り出す。HalfX/HalfY は中心から端まで (cm)
	int32 TakeAwakeCardsOverBox(const FVector& Center, float HalfX, float HalfY, float YawRad, float ZMin, float ZMax, int32 MaxCards, TArray<jip::Card>& OutCards);
	int32 TakeAwakeCardsInZone(const FVector& Center, float Radius, float ZMin, float ZMax, int32 MaxCards, TArray<jip::Card>& OutCards);

	// ---- 装置の設置・回収機 ----
	// 天井と飾り棚は装置と別に、部屋を作り直したときに差し替える
	void SetRoomCollision(float InCeilingZ, const TArray<FBox>& InCabinets);
	// カードがぶつかる障害物 (装置) を差し替える
	void SetObstacles(const TArray<FJIPObstacle>& InObstacles) { Obstacles = InObstacles; }
	// 半径 Radius の中が床だけ (山のカードも地上のカードも無い) か
	// BoundsMargin: 部屋の壁からこの距離 (cm) までは置ける。省略 (負) なら Radius。壁との細かい確認は呼び出し側で行う
	// bCheckLoose = false なら、地上に散らかったカードは数えない (山だけを見る)
	bool IsAreaBare(const FVector& Center, float Radius, float BoundsMargin = -1.f, bool bCheckLoose = true) const;
	// 装置を置く所に散らかった地上のカードを、半径 Radius の外へよける
	void ClearLooseCards(const FVector& Center, float Radius);
	// Center の周り Radius の中で、カードがいちばん集まっている所 (地上のカードが無ければ山のいちばん高い所)。無ければ false
	bool FindCollectPoint(const FVector& Center, float Radius, FVector& OutPoint) const;
	// 確認用: 範囲内の生きているカードの数・起きている数・床からの高さの最大 / 中心からの距離の最小と最大
	FString DebugCollectInfo(const FVector& Center, float Radius) const;

	UPROPERTY(EditAnywhere, Category = "Cards|Vacuum")
	float VacuumPullSpeed = 650.f;   // 吸い上げたカードがノズルへ飛ぶ速さ (cm/秒)

	UPROPERTY(EditAnywhere, Category = "Cards|Vacuum")
	float VacuumAbsorbRadius = 16.f; // ノズルからこの距離に入ったカードを回収する
	float VacuumAccumulator = 0.f;

	// 投げたカードを地上のカードとして出す (起きた状態で飛ぶ)
	void ThrowCard(const jip::Card& Data, const FVector& Pos, const FVector& Vel, const FQuat& Rot, const FVector& AngVel, const jip::Pack& Contents = {});
	// 歩いているプレイヤーの足元のカードを押しのける
	void PushAround(const FVector& Center, float Radius, const FVector& Velocity);
	// 走っている足元のカードを蹴散らす (毎秒 KickRate 枚まで、上のカードから)。できたすき間はすぐ埋める
	void KickAround(const FVector& Feet, float Radius, const FVector& Velocity, float DeltaSeconds);

	UPROPERTY(EditAnywhere, Category = "Cards|Dig")
	float KickRate = 220.f;
	float KickAccumulator = 0.f;
	// 視線上で一番手前のカード。なければ INDEX_NONE
	int32 FindAimedCard(const FVector& Origin, const FVector& Dir, float MaxDist, float PickRadius) const;
	// 視線と (塊 / 床 / 地上のカード) の交点
	bool TraceSurface(const FVector& Origin, const FVector& Dir, float MaxDist, FVector& OutHit) const;
	bool TakeLiveCard(int32 Index, jip::Card& OutCard, jip::Pack& Contents);
	void FlipLiveCard(int32 Index);
	void SetHighlighted(int32 Index);
	bool IsValidLiveIndex(int32 Index) const { return Live.IsValidIndex(Index); }
	FVector GetLiveCardLocation(int32 Index) const;
	const jip::Card* GetLiveCardData(int32 Index) const;

	// 山から出たジョーカーを、山の中のランダムな場所へ埋め直す (納品ボックスに間違って入れたジョーカーを、ロストさせずに戻す)
	bool ReburyJoker(int32 JokerId);
	// テスト用: まだ出ていないジョーカーを1枚、プレイヤーの前方の山の表面に出す。出した位置を OutPos に返す
	bool DropTestJoker(const FVector& From, const FVector2D& Dir, FVector& OutPos);
	// From から Dir の向きにある山の表面に、ジョーカーを1枚表向きで出す。PreferId のジョーカーがまだ出ていなければそれを出す
	bool DropJokerOnPile(const FVector& From, const FVector2D& Dir, int32 PreferId, FVector& OutPos);
	// 地上に本物のジョーカーが転がっているか
	bool HasLiveJoker() const;
	// 地上の本物のジョーカーの位置 (最初の1枚)
	bool FindLiveJoker(FVector& OutPos) const;

	// まだ見つかっていないジョーカーのうち一番近いもの (山の中・地上の両方)
	bool FindNearestJoker(const FVector& From, float MaxDist, FVector& OutPos, float& OutDist) const;

	// ---- 計測用 (自動テスト) ----
	void DebugSetCardsVisible(bool bVisible);
	void DebugSetCardShadows(bool bCast);
	void DebugSetPileVisible(bool bVisible);
	// 近くで表面の下に敷くカードの層の数 (オプション画面から)。深さは層の数に合わせて決める
	void SetShellLayers(int32 NumLayers);
	// 山のメッシュは、いちばん下のカード層より下に置く。カードがメッシュの中に入ると、
	// 「覆われている」と数えられるのに見えない状態になり、上のカードを吹き飛ばしたとき灰色のメッシュが剥き出しになる
	void UpdatePileMeshOffset();
	// カードで覆う範囲: 前方と背後の距離 (cm)。どちらも大きい (3600 以上) と範囲を限らず全部覆う。
	// 範囲の外は山のメッシュ (カード柄のテクスチャ) だけにして、カードは山に戻す (掘り続けても地上のカードが増え続けないように)
	void SetCoverRange(float Front, float Back);
	int32 GetCoverCulledCards() const { return CoverRemovedTotal; }
	// 地上のカードを種類別に数えた文字列 (計測用): 動いている / 表面 / 表面の下 (予備) / 積もっている / 床の上
	FString DebugClassifyLive() const;
	// 重なったカードの組を数える (計測用): 向きがほぼ同じで面が重なっている組のうち、面どうしの間がほとんどない (ちらつく) 組
	FString DebugOverlapStats(const FVector& Center, float Radius, int32* OutCoplanar = nullptr) const;
	// 地上のカードの上限。超えたらカードを描く距離を自動で縮めて、山に戻す (少なくなったら少しずつ戻す)
	void SetCardBudget(int32 MaxCards)
	{
		const int32 NewBudget = FMath::Max(5000, MaxCards);
		if (LiveBudget != NewBudget) { LiveBudget = NewBudget; Maintenance.RequestSweep(); }
	}
	float GetRangeScale() const { return RangeScale; }
	// 処理ごとの時間 (ms の合計) の計測。ConsumeProfReport で 1フレームあたりの平均を文字列で返してリセットする
	enum EProf { ProfSim, ProfSync, ProfShadow, ProfPileMesh, ProfAbsorb, ProfAvalanche, ProfFocus, ProfRefill, ProfDig, ProfFillLocal, ProfShellCompute, ProfShellFill, ProfShellBlocks, ProfSimStep, ProfSimCompute, ProfSimWriteBack, ProfCount };
	double ProfMs[ProfCount] = {};
	int32 ProfFrames = 0;
	FString ConsumeProfReport();
	// スパイク: 山の内部に静的なカードを N 枚敷き詰めて、全数描画の限界を測る (-Spike=N)
	void BuildSpike(int64 Count);
	TObjectPtr<UInstancedStaticMeshComponent> SpikeInstances;
	void DebugSetPileShadow(bool bCast);
	void DebugSetShadowLimits(float Radius, int32 MaxCards);
	bool DebugIsNanite() const;

	// ---- ベンチマーク用 ----
	void ClearLive();
	int32 SpawnSurfaceCards(int32 Count, bool bAwake);
	// 山の表面全体を本物のカードで覆う (すき間が無くなるまで敷き詰める)
	void RebuildShell();
	void StirAll(float Strength);

	// bDetailed: プレイヤー近くの被覆 (Near*) も数える (重いので自動テストのときだけ)
	FJIPFieldStats GetStats(bool bDetailed = false) const;
	const jip::PileModel& GetPile() const { return Pile; }
	float GetGroundHeight(float X, float Y) const;
	FBox GetFieldBounds() const { return FieldBounds; }
	// 山のまわりの床の余白 (cm)。部屋の広さ。InitField の前に決めておく。あとから変えると、部屋の範囲と地上のカードの格子を作り直す
	void SetRoomMargin(float InMargin);
	// InitField の前に呼ぶ。最初に見る場所と向きを教えて、山全体ではなく、その周りだけをカードで覆わせる (巨大な山で起動直後に重くなるのを防ぐ)
	void PrepareInitialView(const FVector& Location, float YawDeg);
	float GetRoomMargin() const { return RoomMargin; }
	UStaticMesh* GetCardMesh() const { return CardMesh; }
	UMaterialInterface* GetCardMaterial() const { return CardMaterial; }

	// 地上に置いておける枚数の上限。超えたら遠くで眠っているカードを山に戻す
	UPROPERTY(EditAnywhere, Category = "Cards")
	int32 LiveBudget = 200000;

	// 遠くのセルにこれより多く積もったカードは山に戻す (20cm 四方のセルごと)
	UPROPERTY(EditAnywhere, Category = "Cards")
	int32 ShellKeepPerCell = 40;

	// 1回の補充で出す枚数の上限 (0.25 秒ごと)
	UPROPERTY(EditAnywhere, Category = "Cards")
	int32 ShellMaxSpawnPerPass = 6000;

	// 遊んでいる間に 1 コマで敷く枚数の上限。残りは次のコマで続ける (1000 枚で約 4ms)
	UPROPERTY(EditAnywhere, Category = "Cards")
	int32 ShellMaxSpawnPerFrame = 1000;

	UPROPERTY(EditAnywhere, Category = "Cards")
	bool bAutoAbsorb = true;

	// 影を落とすカードの範囲 (プレイヤーからの水平距離 cm) と上限枚数。遠くのカードは影を落とさない (軽量化)
	UPROPERTY(EditAnywhere, Category = "Cards|LOD")
	float ShadowRadius = 300.f;

	UPROPERTY(EditAnywhere, Category = "Cards|LOD")
	int32 ShadowMaxCards = 30000;

	// プレイヤーの近くは表面を2枚重ね (以上) で覆っておく。拾ったときに下のカードが最初から見えるように
	// (拾った穴に新しいカードが湧くと不自然なため。足りなくなった分は見えない一番下に足す)
	UPROPERTY(EditAnywhere, Category = "Cards")
	int32 ShellDepthNear = 3;

	// 2枚重ねにする範囲 (プレイヤーからの水平距離 cm)。手が届く距離 (260cm) より広く
	UPROPERTY(EditAnywhere, Category = "Cards")
	float ShellDepthRadius = 380.f;

	// 下に足すカードを置ける一番低い高さ (山の表面からの高さ cm。塊のメッシュは 1.5cm 下)
	UPROPERTY(EditAnywhere, Category = "Cards")
	float ShellFloorLayer = -5.f;

	// 下にもぐらせるときの層の間隔 (面に垂直な cm)。下のカードは近くでしか見えないので詰めてよい
	// (同じ所で何十枚拾っても、下に足す余地が尽きないように)
	UPROPERTY(EditAnywhere, Category = "Cards")
	float ShellUnderGap = 0.3f; // 以前は 0.02 (ほぼ同じ高さに何枚も詰めていたので、露出すると平らな板のように見えた)

	UPROPERTY(EditAnywhere, Category = "Cards")
	float AbsorbDistance = 700.f;

	// 素手で掘る速さ (枚/秒)
	UPROPERTY(EditAnywhere, Category = "Cards|Dig")
	float BaseDigRate = 200.f;

	UPROPERTY(EditAnywhere, Category = "Cards|Dig")
	float HandRadius = 28.f;

	UPROPERTY(EditAnywhere, Category = "Cards|Dig")
	float HandPushSpeed = 260.f;

	// ---- シミュレーションの調整値 ----
	UPROPERTY(EditAnywhere, Category = "Cards|Sim")
	float Gravity = 980.f;

	// 当たり判定上の厚みの半分 (見た目より厚くして安定させる)
	UPROPERTY(EditAnywhere, Category = "Cards|Sim")
	float CollisionHalfThickness = 0.12f;

	// カード同士が重なっているとみなす中心間の水平距離
	UPROPERTY(EditAnywhere, Category = "Cards|Sim")
	float OverlapRadius = 5.6f;

	// カード同士・山の上で滑るときの摩擦 (大きいほど早く止まる)
	UPROPERTY(EditAnywhere, Category = "Cards|Sim")
	float Friction = 25.f;

	// この速さ (cm/秒) より遅く滑っているカードは、ゆるい斜面ではその場で止める (静止摩擦)
	UPROPERTY(EditAnywhere, Category = "Cards|Sim")
	float StaticFrictionSpeed = 35.f;

	// カード同士・山の上で止まっていられる一番急な斜面 (度)。カードは引っかかり合うので急でも止まる
	UPROPERTY(EditAnywhere, Category = "Cards|Sim")
	float StaticFrictionAngle = 60.f;

	// 床 (じゅうたん) の摩擦。滑らずすぐ止まる
	UPROPERTY(EditAnywhere, Category = "Cards|Sim")
	float FloorFriction = 30.f;

	UPROPERTY(EditAnywhere, Category = "Cards|Sim")
	float AirDrag = 0.25f;

	// カード面に垂直な方向の空気抵抗 (ひらひら落ちる)
	UPROPERTY(EditAnywhere, Category = "Cards|Sim")
	float FlutterDrag = 5.f;

	UPROPERTY(EditAnywhere, Category = "Cards|Sim")
	float AlignRate = 9.f;

	UPROPERTY(EditAnywhere, Category = "Cards|Sim")
	float SleepSpeed = 7.f;

	UPROPERTY(EditAnywhere, Category = "Cards|Sim")
	float SleepTime = 0.3f;

	// ちらつき止め: この半径 (cm) の中に JitterSleepTime 秒とどまり続けたカードは、
	// 速さの条件を満たしていなくても強制的に眠らせる (重なりの押し合いで止まらないカードを止める)
	UPROPERTY(EditAnywhere, Category = "Cards|Sim")
	float JitterRadius = 3.f;

	UPROPERTY(EditAnywhere, Category = "Cards|Sim")
	float JitterSleepTime = 1.2f;

	// 動いているカードがこの枚数を超えたら、眠りやすくして負荷を抑える
	// (超えた分に応じて、眠る速さの条件を最大 OverloadSleepBoost 倍までゆるめ、眠るまでの時間を短くする)
	UPROPERTY(EditAnywhere, Category = "Cards|Sim")
	int32 AwakeSoftCap = 12000;

	// 吹き飛ばされたカードが動き続けられる時間 (秒)。これを過ぎても動いているカードは山に戻す
	// (ブロアーで掘り続けると、動いているカードが何千枚にも増えてシミュレーションが重くなるため)。
	// 動いている枚数が AwakeCrowdCap を超えると、この時間は 0.8 秒まで短くなる。
	// まだ空高く飛んでいるカードは、着地するまで待つ (最大でこの時間 + 2 秒。空中で消えると不自然なため)
	UPROPERTY(EditAnywhere, Category = "Cards|Sim")
	float MaxAwakeSeconds = 1.2f;

	UPROPERTY(EditAnywhere, Category = "Cards|Sim")
	int32 AwakeCrowdCap = 600;

	// 積もったカードのうち、上に何層もかぶさって見えないもの (表面からこの深さ cm より下) は山に戻す。
	// 瓦礫が何層にも積み重なると、動くカード 1 枚あたりの近傍チェックが層の数に比例して重くなる
	UPROPERTY(EditAnywhere, Category = "Cards|Sim")
	float DebrisHideDepth = 1.2f;

	UPROPERTY(EditAnywhere, Category = "Cards|Sim")
	float OverloadSleepBoost = 4.f;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UInstancedStaticMeshComponent> CardInstances;

	// 影だけを落とすカード (プレイヤーの近くのカードの写し。画面には描かない)。
	// 全部のカードに影を落とさせると描画が倍以上重くなる (7万枚で 34fps → 影なしで 66fps) ので、近くだけにする
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UInstancedStaticMeshComponent> ShadowInstances;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UProceduralMeshComponent> PileMesh;   // ブロックの親 (高さの位置合わせ用。これ自体には形を持たせない)

	// 山の塊は 32x32 セルのブロックごとに別のコンポーネントにする。
	// 1つのコンポーネントにまとめると、一部を作り直すたびに山全体の当たり判定 (2億枚で約6万三角形、50〜60ms) を作り直して、カクついていた
	UPROPERTY(Transient)
	TArray<TObjectPtr<UProceduralMeshComponent>> PileChunks;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> CardMesh;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> CardMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> PileMaterial;

private:
	jip::PileModel Pile;
	TArray<FJIPObstacle> Obstacles;
	TArray<FBox> CabinetSolids;
	float CabinetMinX = 1.0e9f;
	float CeilingZ = 1.0e9f;
	bool SweepCabinet(const FVector3f& Start, const FVector3f& End, const FVector3f& Extent, FVector3f& OutHit, FVector3f& OutNormal) const;
	TArray<FJIPLiveCard> Live;
	jip::Packages LivePacks;
	TArray<int32> LiveJokers; // Live の順を保つ
	TArray<int32> AwakeList;
	TArray<int32> MovedThisFrame;
	FRandomStream Random;
	FBox FieldBounds;
	float RoomMargin = 400.f;
	bool bBoundsReady = false;
	void UpdateBounds();
	int32 HighlightedIndex = INDEX_NONE;
	float DigAccumulator = 0.f;
	float AbsorbTimer = 0.f;
	jip::ShellMaintenance Maintenance;
	FVector LastAbsorbView = FVector(1.0e9);
	float LastAbsorbYaw = 0.f;
	float MeshTimer = 0.f;
	float LastSimMs = 0.f;
	float LastSyncMs = 0.f;

	// ---- 近傍探索用の2Dグリッド ----
	float GridCell = 8.f;
	int32 GridX = 0;
	int32 GridY = 0;
	FVector2f GridOrigin = FVector2f::ZeroVector;
	TArray<int32> GridHead;
	TArray<int32> GridNext;
	TArray<int32> GridPrev;  // 双方向リスト (カードがセルをまたいだときだけ付け替える。毎ステップ全カードで作り直さない)
	TArray<int32> CardCell;  // 各カードが今入っているセル

	// ---- 山の塊のメッシュ (32x32 セルごとのブロック。ブロックごとに別のコンポーネントで、当たり判定もブロックごとに作り直す) ----
	static constexpr int32 ChunkCells = 32;
	int32 ChunksX = 0;
	int32 ChunksY = 0;
	TSet<int32> DirtyChunks;
	std::vector<int> MeshChanges;
	TArray<FVector> MeshPoints;
	TArray<FVector> ChunkVertices, ChunkNormals;
	TArray<FVector2D> ChunkUV;
	TArray<int32> ChunkTriangles;
	TArray<int32> PendingChunks, ChunkGroup;
	TArray<int32> WaitingForCook; // 初回の当たり判定を生成中に更新した区画
	int32 PendingFrames = 0;
	double PendingSince = 0.0;
	void FlushChunks(bool bDrain);

	// シミュレーションの作業領域
	TArray<FJIPStepOut> StepScratch;
	TArray<int32> ExpiredScratch, GoneScratch, AbsorbedScratch, FarScratch, HitScratch;
	mutable TArray<int32> GridCandidates;
	struct FCollectBin { int32 Count = 0; float SX = 0.f, SY = 0.f, MaxZ = -1.0e9f; };
	mutable TArray<FCollectBin> CollectBins;
	std::vector<jip::SpilledCard> SpillScratch;
	std::vector<int> LoweredScratch;
	std::vector<jip::Card> TakeScratch;
	TArray<FTransform> SingleTransform;

	void EnsureAssets();
	void BuildGrid();
	void GridEnsure();
	void GridLink(int32 I);
	void GridUnlink(int32 I);
	// 止まったカードが、止まっている他のカードと同じ高さで重なっていたら、上に乗せ直す (重なった所がちらつかないように)
	void SettleOnSleep(int32 I, int32 Depth = 0);
	// 表面に置くカードが、近くの止まっているカードと面どうしで交わらないように、上下にずらす量 (Z, cm) を求める
	// bUnder: 相手の下にもぐらせる (下へずらす) / false: 相手の上に乗せる (上へずらす)。重なる相手が無ければ 0
	float ShellClearance(const FVector3f& Pos, const FQuat4f& Rot, bool bUnder, float* Spacing = nullptr) const;
	bool bShellClearFix = true;
	int32 ShellUnderKept = 0;
	// 小区画ごとに「交わらずに置けなかったので、この時刻まで試し直さない」
	TArray<float> ShellNoRoomUntil;    // 見える穴
	TArray<float> ShellNoUnderUntil;   // 見えない下敷き (2枚目から下)
	TSet<int32> RetryOnSleep; // 動いている間に見える穴が残ったブロック
	TSet<int32> StillBlocked; // 静止中に置けなかった小区画。表と下層は別に扱う
	double ShellClockBase = FPlatformTime::Seconds();
	int32 ShellRejected = 0; // 診断: 交わらずに置けなかった枚数
	bool bOverlapFix = true;   // 重なったカードのちらつき止め (十字の重なりの判定・同じ高さなら上に乗る・止まるときに乗せ直す)。-JIPNoOverlapFix で切って比べられる
	TArray<int32> SettledMoved;   // SettleOnSleep で持ち上げた、止まっているカード (次の描画で位置を直す)
public:
	// 近傍グリッドの整合性検査。食い違いの数を返す (0 なら正常)
	int32 GridValidate() const;
private:
	int32 GridIndexOf(const FVector3f& P) const;
	bool bGridCheck = false;
	mutable int64 GridCheckCount = 0;
	mutable int64 GridMismatchCount = 0;
	template <typename VisitType>
	void VisitGridCards(const TCHAR* Operation, const FVector3f& A, const FVector3f& B, float Radius, VisitType Visit) const;
	jip::CardToolClock ToolClock;
	double ToolSimMs = 0.0;
	bool bStepped = false;
	struct FHandInput
	{
		FVector Point = FVector::ZeroVector, Direction = FVector::ZeroVector;
		float Rate = 0.f, Radius = 0.f;
		bool bBlow = false;
		bool bCarried = false;
	};
	FHandInput HandInput{};
	void AdvancePhysics(float Dt, AJIPGameMode* Game = nullptr);
	void DigStep(const FVector& Point, const FVector& ViewDir, float DeltaSeconds, float DigSpeedMultiplier, float Radius, bool bBlow);
	void SimStep(float H);
	void SyncInstances();
	void UpdatePileMesh(bool bForceAll);
	TArray<int64> ShellSeenCount;   // 補充に通知した枚数。メッシュの更新閾値とは別に持つ
	TArray<int64> MeshBuiltCount;   // 山のメッシュを最後に作ったときの、セルごとの枚数 (カード1枚ぶんの高さの違いでは作り直さない)
	void BuildChunk(int32 ChunkX, int32 ChunkY, bool bCreate);
	void AbsorbFarCards();

	// インスタンスは使い回す (追加・削除をすると描画データが作り直され、前フレームの位置が消えて残像が出るため)
	int32 InstanceCapacity = 0;
	// 表面のカードの補充
	jip::SweepOrder AbsorbOrder;
	int32 AbsorbScan = 0, AbsorbRead = 0, AbsorbReturned = 0;
	bool bAbsorbing = false;
	TArray<int32> AbsorbCells; // 集計済みの札のセル。移動・削除した札は除く
	void ForgetAbsorbCard(int32 Index);
	TArray<int32> CellCardCount;
	TArray<float> CellDigTime;
	float ShellTimer = 0.f;
	bool bShellBacklog = false;   // 前のコマで敷ききれなかった
	void MarkShellRegion(const FVector& Center, float Radius, bool bDigging);
	void RefillShell();
	int32 SpawnOnCells(const TArray<int32>& Picks, bool bAwake);

	// 表面の被覆 (セルを ShellSub x ShellSub の小区画に分け、どのカードにも覆われていない小区画を埋める)
	static constexpr int32 ShellSub = 6; // 20cm / 6 = 約3.3cm
	int32 SubX = 0;
	int32 SubY = 0;
	TArray<float> ShellTop;   // 小区画を覆う一番上のカードの高さ (覆われていなければ NoCover)
	TArray<float> ShellBottom; // 小区画を覆う一番下のカードの高さ (覆われていなければ NoBottom)
	TArray<uint8> ShellCount;  // 小区画を覆っているカードの枚数 (255 で頭打ち)
	static constexpr float NoBottom = 1.0e9f;
	// 2枚重ねにする中心 (プレイヤーの位置)
	FVector FocusPoint = FVector::ZeroVector;
	bool bHasFocus = false;
	FVector LastFillFocus = FVector(1.0e9);
	void UpdateFocus();
	bool InDepthZone(float X, float Y) const;
	// 下に足したカード (表面より低い層で眠っている)。周りを起こすときも動かさない
	bool IsReserveCard(const FJIPLiveCard& C, float PileZ) const;
	static constexpr float NoCover = -1.0e9f;
	float LastShellMs = 0.f;
	int32 LastShellSpawned = 0;
	bool bShellDirty = true;  // 前回の補充から地上のカードに変化があった
	// ---- 見える範囲だけカードで覆う ----
	bool bCoverCull = false;
	float RangeScale = 1.f;    // 上限を超えたときに縮める割合 (1 = そのまま)
	bool CoverActive() const { return bCoverCull || RangeScale < 0.999f; }
	float CoverFront = 4000.f;
	float CoverBack = 4000.f;
	FVector2D FocusForward = FVector2D(1.0, 0.0);
	float FocusYawDeg = 0.f;
	int32 CoverRemovedTotal = 0;
	int32 ExpiredAwakeTotal = 0;
	int32 BuriedDebrisTotal = 0;
	double AwakeAccum = 0.0;
	TArray<uint8> ShellBlockFill;  // 被覆は変わらないが、範囲が変わって埋め直しが要るブロック
	TArray<uint32> ShellSkipped;   // 表示範囲外で飛ばしたセル (ブロックごとのビット列)
	bool CoverViewChanged() const;
	FVector LastCoverView = FVector(1.0e9);
	float LastCoverYaw = 1.0e9f;
	float CoverRadiusAt(float Dx, float Dy) const;
	bool CellRequired(int32 Cell) const;
	// 山のメッシュ用マスク: カードで覆っていない所を 1 (明るく描く)、覆っている所を 0 にした 1 セル 1 画素の画像
	UPROPERTY(Transient) TObjectPtr<UTexture2D> FarMaskTex;
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> ShadowMesh;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> PileMID;
	TArray<uint8> FarMaskData;
	bool bFarMaskDirty = false;
	void InitFarMask();
	void UpdateFarMaskForBlock(int32 Block);
	void UploadFarMask();
	// ---- 補充の差分更新: 4x4 セル (80cm 角) のブロックごとに「変化あり」を持ち、変化したブロックだけ被覆を調べ直して埋める ----
	static constexpr int32 ShellBlockCells = 4;
	int32 ShellBlocksX = 0;
	int32 ShellBlocksY = 0;
	TArray<uint8> ShellBlockDirty;
	bool bShellAllDirty = true;       // 最初の1回は全部調べる
	bool bShellIncremental = true;    // false (-ShellFull) なら従来どおり毎回全部調べる (比較用)
	FVector LastShellBlockFocus = FVector(1.0e9);
	void EnsureShellBlocks();
	void MarkShellBlocksAt(float X, float Y, float Margin);
	void RefillShellFull();
	void RefillShellBlocks();
	void ComputeShellBlock(int32 Block, TArray<int32>& OutBuried); // ブロック同士は独立なので並列に呼べる
	TArray<FJIPShellStamp> ShellStamps;
	void ComputeShellCoverage();
	bool MakeShellStamp(const FVector3f& Pos, const FQuat4f& Rot, FJIPShellStamp& Out) const;
	void ApplyShellStamp(const FJIPShellStamp& S, int32 RowMin, int32 RowMax, int32 ColMin = 0, int32 ColMax = MAX_int32);
	bool StampPlacement(const FVector3f& Pos, const FQuat4f& Rot, int32 GX, int32 GY);
	// 層 (表面からの高さ) を記録する。傾いたカードは角が上下にはみ出すので、その分も
	void SetStampLayers(FJIPShellStamp& St, const FVector3f& Pos, const FQuat4f& Rot, float Above) const;
	float MaxCoverTop(float X, float Y, float Radius) const;
	float MinCoverBottom(float X, float Y, float Radius) const;
	// カードを置いたときに重なる小区画 (少し広げる) の、一番上と一番下の層
	void FootprintLayers(float X, float Y, const FQuat4f& Rot, float Dilate, float& OutTop, float& OutBottom) const;
	int32 FillShellGaps(int32 MaxSpawn, bool bIgnoreDigTime, bool bBlocksOnly = false);
	TArray<uint8> ShellBlockWork; // bBlocksOnly のときに対象にするブロック
	// 手の下など狭い範囲だけ、すき間をすぐ埋める
	// bDepth: プレイヤーの近くは2枚重ねまで埋める (拾った直後に同じフレームで下を足す)
	void FillShellLocal(const FVector& Center, float Radius, bool bDepth = false);
	int32 VisiblePops = 0;
	int32 PickCount = 0;
	int32 PickPopCount = 0;
public:
	// 自動テスト用: 拾った跡に穴ができたときの様子
	FString PickDiag;
private:
	TArray<int32> LastPopIdx;
	TArray<int32> LocalGaps, RefillGaps, BlockList;
	TArray<TArray<int32>> BlockBuried;
	TArray<FTransform> PlacementTransforms;
	// 1セルの6行分。範囲外の被覆は書き換えない。
	struct FLocalCover
	{
		uint64 Bare = 0, Thin = 0;
		float X = 0.f, Y = 0.f, RadiusKey = 0.f;
		int32 Depth = 0;
	};
	TArray<FLocalCover> LocalCover;
	TArray<int64> LocalHeights;
	void InvalidateLocal(const FVector3f& Pos);
	void ResetLocalCover();
	// 影を落とすカードの写しを作り直す (近くのカードが動いた・増減した・プレイヤーが動いたとき)
	bool bShadowDirty = true;
	float ShadowTimer = 0.f;
	// 影を落とすカードの組み直しの間隔 (秒)。短いと GPU の影のページが毎回作り直される
	float ShadowUpdateInterval = 0.2f;
	float ShadowProxyScale = 1.f;   // 影を落とすカードの写しの大きさ (縦横)
	float ShadowProxyLift = 0.f;    // 影を落とすカードの写しを、面の向きにずらす量 (cm)
	FVector LastShadowFocus = FVector(1.0e9);
	struct FShadowCandidate { int32 Index; float Distance2; uint64 Id; int32 Slot = INDEX_NONE; bool bMoved = false; };
	struct FShadowSlot
	{
		uint64 Id = 0;
		int32 Index = INDEX_NONE;
	};
	uint64 NextShadowId = 0;
	TArray<FShadowCandidate> ShadowNear;
	TArray<FShadowSlot> ShadowSlots;
	TArray<int32> ShadowRemove;
	TArray<FTransform> ShadowBatch;
	void UpdateShadowCasters(float DeltaSeconds);
	// bDepth: プレイヤーの近くは ShellDepthNear 枚重ねまで埋める
	int32 PlaceShellCards(TArray<int32>& Gaps, int32 MaxSpawn, bool bDepth);
	// 小区画 (GX, GY) に敷くカードをどのセルから取るか。
	// ふつうはその小区画のセル。空のセルでも、隣のセルから山の斜面 (塊のメッシュ) が床より上に
	// はみ出している所は、隣のセルから取って敷く (掘った穴の縁で塊の暗い面が見えないように)。敷かない所は INDEX_NONE
	int32 ShellSourceCell(int32 GX, int32 GY) const;
	// 崩れ (安息角を超えた段差) の処理
	void UpdateAvalanche();
	TArray<uint8> LoweredFlags;
	TArray<int32> PrevSynced;
	TArray<int32> SyncIndices;
	TArray<FTransform> SyncCurrent;
	TArray<FTransform> SyncPrevious;
	TArray<uint32> SyncStamp;
	uint32 SyncFrame = 0;
	void EnsureInstanceCapacity(int32 Needed);
	FTransform HiddenTransform() const;

	int32 AddLiveCard(const jip::Card& Data, const FVector3f& Pos, const FVector3f& Vel, const FQuat4f& Rot, const FVector3f& AngVel, bool bAwake, const jip::Pack& Contents = {});
	void RemoveLiveCards(TArray<int32>& Indices); // 添字は書き換えられる
	void WakeCard(int32 Index);
	void WakeRegion(const FVector& Center, float Radius);
	void RebuildAwakeList();
	void SetInstanceCustomData(int32 Index);
	FTransform MakeInstanceTransform(const FJIPLiveCard& C) const;
	FQuat4f RandomCardRotation(bool bFaceUp, float MaxTiltDeg);
	// 置くカードの四隅が床より下にもぐらないようにする。
	// 山のすそでは斜面に沿わせると外側の角が床にめり込むので、まず水平に近づけ、それでも足りなければ持ち上げる
	// (山の斜面そのものとの食い込みは見ない。掘った穴の急な壁でカードが水平になってしまうため)
	void KeepCardAboveGround(FVector3f& Pos, FQuat4f& Rot, bool bAllowLift = true) const;
	float CardGroundPenetration(const FVector3f& Pos, const FQuat4f& Rot) const;
};
