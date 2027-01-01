#pragma once

#include "CoreMinimal.h"
#include "Cards/JIPCardField.h"
#include "Core/JIPMachines.h"
#include "GameFramework/Actor.h"
#include "JIPMachine.generated.h"

class AJIPCardField;
class AJIPGameMode;
class AJIPSorter;
class UMaterialInstanceDynamic;
class UPointLightComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UProceduralMeshComponent;
class UInstancedStaticMeshComponent;
class UTextRenderComponent;
struct FJIPConveyorSeg;

/**
 * 建設して置く装置の共通の土台。電力の状態・操作 (Q)・HUD に出す文字を持つ。
 * GameMode が全装置を固定刻みで進め、各装置の Tick で描画する。
 */
UCLASS(Abstract)
class JOKERINTHEPACK_API AJIPMachine : public AActor
{
	GENERATED_BODY()

public:
	AJIPMachine();

	virtual void Tick(float DeltaSeconds) override;
	virtual void StepMachine(float DeltaSeconds) {}
	bool OverlapsCapsule(const FVector& LocalCenter, float Radius, float HalfHeight, float BeltLength) const;
	jip::EMachine GetKind() const { return Kind; }
	// 種類から、その装置のクラス (建てるとき・置く場所の立体の見本に使う)
	static UClass* ClassForKind(jip::EMachine InKind);
	virtual void BeginPlay() override;
	// 電力が要る装置か (発電機・コンベアは要らない)
	bool NeedsPower() const { return Kind != jip::EMachine::Generator && Kind != jip::EMachine::Conveyor; }
	// いま使いたい電力 (動いていなければ 0)
	virtual float GetLoadKw() const { return 0.f; }
	virtual int32 GetHeldJokers() const { return 0; }
	// 発電機だけ: 燃料があるか・燃料から電力量を引く
	virtual bool IsGenerator() const { return false; }
	virtual bool HasFuel() const { return false; }
	virtual float GetCapKw() const { return 0.f; }
	virtual void ApplyDraw(float DrawKw, float DeltaSeconds) {}

	// GameMode が配る電力の状態
	void SetPower(bool bConnected, float Factor) { bPowered = bConnected; PowerFactor = Factor; }
	bool IsPowered() const { return bPowered; }
	bool IsEnabled() const { return bEnabled; }
	void SetEnabled(bool bOn) { bEnabled = bOn; }
	float GetPowerFactor() const { return PowerFactor; }

	// Q: 近くにいるときの操作。やったら true
	virtual bool Interact(AJIPGameMode* GM, const FVector& PlayerLocation) { return false; }
	// Q の案内。操作できないときは空
	virtual FString GetPrompt(const AJIPGameMode* GM, const FVector& PlayerLocation) const { return FString(); }
	// 状態の1行 (照準を向けたとき・近くにいるとき)
	virtual FString GetStatus() const { return FString(); }
	// 中にカードや燃料が残っているか (撤去できない)
	virtual bool HasContents() const { return false; }
	// コンベアでつなぐ: 出口からカードを1枚取り出す / 入口へカードを1枚受け取る (できたら true)
	virtual const jip::Card* NextOutput() const { return nullptr; }
	virtual bool TakeOutput(jip::Card& Out, jip::Pack& Contents) { return false; }
	virtual bool AcceptInput(const jip::Card& C, const jip::Pack& Contents) { return false; }
	// 撤去するとき、中のカードをすべて取り出す (その場に散らばらせる)
	virtual void DrainCards(TArray<jip::Card>& Out) {}
	// 中のカードを取り出さずに数える (オートセーブ用)
	virtual void PeekCards(TArray<jip::Card>& Out) const {}
	// 保存時は PeekCards と対にする。再開時は LoadExtra → ExpandSavedCards → SpillCards
	void SaveExtra(TArray<uint8>& Out) const;
	void LoadExtra(const TArray<uint8>& Bytes);
	void ExpandSavedCards(TArray<jip::Card>& Cards);
	// カードがぶつかる形 (地上のカードの物理に渡す)
	virtual void AppendObstacles(TArray<FJIPObstacle>& Out) const {}
	// 接続部 (ボール) の世界座標。コンベアの端の接続部が重なると、そこへ送る / そこから受け取る
	virtual void GetInputPorts(TArray<FVector>& Out) const {}    // ここへ送れる (仕分け機の IN、コンベアの手前の端)
	virtual void GetOutputPorts(TArray<FVector>& Out) const {}   // ここから出る (回収機の出口、仕分け機の OUT、コンベアの奥の端)
	// 近くにいるか (操作できる距離)
	virtual bool IsInReach(const FVector& PlayerLocation) const;

	float GetFootprint() const { return jip::GetMachineDef(Kind).FootprintCm; }
	// 建設費 (コンベアは長さで変わる)
	virtual int64 GetCostCents() const { return PaidCents >= 0 ? PaidCents : jip::GetMachineDef(Kind).CostCents; }
	void SetPaidCents(int64 C) { PaidCents = C; }
	int64 PaidCents = -1;   // 建てたときに払った額 (台数で上がる。撤去の払い戻しはこの額)
	FString GetDisplayName() const;

	UPROPERTY(EditAnywhere, Category = "Machine")
	float ReachCm = 230.f;

protected:
	struct FBodyPart { FVector Center; FVector Half; FRotator Rotation; bool bRound; };
	TArray<FBodyPart> BodyParts;
	jip::Packages LoadedPacks;
	virtual void GatherPacks(jip::Packages& Out) const {}
	void DrainPackedCards(TArray<jip::Card>& Out) const;

	AJIPGameMode* GetGM() const;
	AJIPCardField* GetField() const;
	// 電力の状態の言葉 (電力なし / 電力不足 60% / 稼働中)。Demand: いま電力を使いたいか
	FString PowerStateText() const;
	// 装置の向きに合わせた障害物 (長方形 / 円)。LocalCenter は装置の座標、Height は床からの高さ
	FJIPObstacle BoxObstacle(const FVector& LocalCenter, float HalfX, float HalfY, float Height) const;
	FJIPObstacle RoundObstacle(const FVector& LocalCenter, float Radius, float Height) const;
	UStaticMeshComponent* MakePart(const TCHAR* Name, USceneComponent* Parent, UStaticMesh* Mesh, const FVector& Loc, const FVector& Scale, const FRotator& Rot = FRotator::ZeroRotator, bool bCollide = true);
	// ---- 見た目の細部 (ボルト・通気口・フランジなど。コンストラクタから呼ぶ。影は落とさない) ----
	// 円周上に小さなボルト (球) を並べる (XY 平面)
	void AddBolts(const TCHAR* Prefix, USceneComponent* Parent, const FVector& Center, float Radius, int32 Count, float BoltRadius = 2.f);
	void AddBolt(const TCHAR* Name, USceneComponent* Parent, const FVector& Loc, float BoltRadius = 2.f);
	// 通気口のスリット (細い板) を Step ずつずらして Count 本
	void AddLouvers(const TCHAR* Prefix, USceneComponent* Parent, const FVector& First, const FVector& Step, int32 Count, const FVector& SizeCm);
	// 黄と黒の警告縞を Step ずつずらして Count 本
	void AddHazardStrip(const TCHAR* Prefix, USceneComponent* Parent, const FVector& First, const FVector& Step, int32 Count, const FVector& SizeCm);
	// パイプなどの継ぎ目のフランジ (薄い円盤)。Rot で向きを変える
	void AddFlange(const TCHAR* Name, USceneComponent* Parent, const FVector& Loc, float DiameterCm, float HeightCm, const FRotator& Rot = FRotator::ZeroRotator);
	// 名前 (Bolt / Flange / Louver / Haz / Roller / Antenna / Dial / Lens) で、細部の色を決める
	void ApplyDetailStyle();

	UMaterialInstanceDynamic* Paint(UStaticMeshComponent* Part, const FLinearColor& Color, float Roughness = 0.6f, float Metallic = 0.f, const FLinearColor& Emissive = FLinearColor::Black);
	static void SetEmissive(UMaterialInstanceDynamic* Mat, const FLinearColor& Emissive);

	jip::EMachine Kind = jip::EMachine::Generator;
	bool bPowered = false;
	bool bEnabled = true;
	float PowerFactor = 0.f;
	int32 LastPowerLabel = -3;   // -2: OFF、-1: 電力なし、0以上: 供給率 (%)

	UPROPERTY(Transient) TObjectPtr<UStaticMesh> CubeMesh;
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> CylinderMesh;
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> SphereMesh;
	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Root;
	// 電源 (ON/OFF)。OFF の間は動かず、電力も使わない
	// (protected の bEnabled)
	// 電力が足りないとき装置の上に出る文字 (プレイヤーの方を向く)
	UPROPERTY(VisibleAnywhere) TObjectPtr<UTextRenderComponent> PowerLabel;
};

// ---- 発電機 (置いたら常に範囲内へ電力を送る。燃料は要らない) ----
UCLASS()
class JOKERINTHEPACK_API AJIPGenerator : public AJIPMachine
{
	GENERATED_BODY()

public:
	AJIPGenerator();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	virtual bool IsGenerator() const override { return true; }
	virtual bool HasFuel() const override { return true; }
	virtual float GetCapKw() const override { return jip::GeneratorOutputKw; }
	virtual void ApplyDraw(float InDrawKw, float DeltaSeconds) override { DrawKw = InDrawKw; }
	virtual FString GetPrompt(const AJIPGameMode* GM, const FVector& PlayerLocation) const override;
	virtual FString GetStatus() const override;
	virtual void AppendObstacles(TArray<FJIPObstacle>& Out) const override;

private:
	float DrawKw = 0.f;
	float Shake = 0.f;

	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Body;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Engine;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Hopper;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Pipe;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Lamp;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Gauge;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPointLightComponent> Glow;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> LampMat;
};

// ---- 据え置き回収機: 下 (床すれすれ) から吸い込み、上の黄色いパイプから出す。パイプの先の接続部にコンベアを重ねてつなぐ。つながないと内部の箱にたまる ----
UCLASS()
class JOKERINTHEPACK_API AJIPCollector : public AJIPMachine
{
	GENERATED_BODY()

public:
	AJIPCollector();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void StepMachine(float DeltaSeconds) override;

	virtual float GetLoadKw() const override { return (bEnabled && bWantsWork) ? jip::GetMachineDef(Kind).LoadKw : 0.f; }
	virtual bool Interact(AJIPGameMode* GM, const FVector& PlayerLocation) override;
	virtual FString GetPrompt(const AJIPGameMode* GM, const FVector& PlayerLocation) const override;
	virtual FString GetStatus() const override;
	virtual bool HasContents() const override { return Bin.Count() > 0; }
	// 帯付き・箱は、詰めた時の 52 枚に戻して出す
	virtual void DrainCards(TArray<jip::Card>& Out) override { TArray<jip::Card> Items; PeekCards(Items); ExpandSavedCards(Items); Out.Append(Items); Bin.Cards.clear(); }
	virtual void PeekCards(TArray<jip::Card>& Out) const override { for (const jip::Card& C : Bin.Cards) { Out.Add(C); } }
	virtual void AppendObstacles(TArray<FJIPObstacle>& Out) const override;
	virtual void GetOutputPorts(TArray<FVector>& Out) const override;
	virtual const jip::Card* NextOutput() const override { return Bin.Cards.empty() ? nullptr : &Bin.Cards.front(); }
	virtual bool TakeOutput(jip::Card& Out, jip::Pack& Contents) override;

	// 吸い込む範囲の半径 (cm)。スキル (回収機範囲) で広がる
	float GetRangeCm() const;

private:
	virtual void GatherPacks(jip::Packages& Out) const override { Out.Append(LoadedPacks, 0); }
	jip::CardBin Bin;
	TArray<jip::Card> VacuumOutput;
	float Accum = 0.f;
	float TargetTimer = 0.f;
	FVector Target = FVector::ZeroVector;
	bool bHasTarget = false;
	bool bWantsWork = false;
	float FanAngle = 0.f;
	float FanSpeed = 0.f;

	FVector GetIntake() const;

	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Base;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Body;
	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> FanRoot;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> BladeA;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> BladeB;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> PipeUp;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> PipeAcross;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> PipeDown;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> PortBall;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Lamp;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Lamp2;   // 目は2つ (顔)
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Gauge;   // 口 (箱の量)
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> LampMat;
};

// ---- コンベア (電力は要らない・幅は細め): 両端が接続部 (覆い) になっている。
//      手前の端の接続部が回収機のパイプの先・仕分け機の OUT・前のコンベアの端に、奥の端の接続部が仕分け機の IN・次のコンベアの手前の端に重なるとつながる。
//      カードは実際にベルトに載って運ばれる (裏向き。ジョーカーも他と同じに見える) ----
UCLASS()
class JOKERINTHEPACK_API AJIPConveyor : public AJIPMachine
{
	GENERATED_BODY()

public:
	AJIPConveyor();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	virtual FString GetStatus() const override;
	virtual int64 GetCostCents() const override { return PaidCents >= 0 ? PaidCents : jip::ConveyorCostCents(LengthCm); }
	virtual bool HasContents() const override { return Items.Num() > 0; }
	virtual void DrainCards(TArray<jip::Card>& Out) override;
	virtual void PeekCards(TArray<jip::Card>& Out) const override { for (const FItem& It : Items) { Out.Add(It.Card); } }
	virtual void AppendObstacles(TArray<FJIPObstacle>& Out) const override;
	virtual void GetInputPorts(TArray<FVector>& Out) const override;
	virtual void GetOutputPorts(TArray<FVector>& Out) const override;
	// 前のコンベアが奥の端まで運んだカードを受け取る (手前の端に空きがあれば)
	virtual bool AcceptInput(const jip::Card& C, const jip::Pack& Contents) override;
	void Advance(float Speed);
	void PassEnd(AJIPGameMode& GM);
	void FeedStart(float Speed, int32 SpeedLevel);

	FVector GetStartPort() const;
	FVector GetEndPort() const;
	// 長さ (cm)。60〜300。長い区間は何本かに分けて置く (置いたあとは変えない)
	void SetLengthCm(float InLengthCm);
	float GetLengthCm() const { return LengthCm; }
	int32 NumItems() const { return Items.Num(); }
	float GetCardsPerSecond() const;
	bool IsOutputBlocked() const { return BlockedSteps >= 2 * jip::MachineStepsPerSecond; }
	// 配置が変わったら、全ベルトの送り先を決めてから入口を調べる
	void RefreshSink();
	void RefreshSource();
	const AJIPMachine* GetSource() const { return Source.Get(); }
	const AJIPMachine* GetSink() const { return Sink.Get(); }

private:
	using FItem = jip::BeltItem;
	jip::BeltFeed Feed;
	int32 BlockedSteps = 0;
	jip::Packages Packs;
	virtual void GatherPacks(jip::Packages& Out) const override { Out.Append(Packs, 0); }
	TArray<FItem> Items;
	TArray<FItem> DisplayedItems;
	uint32 BeltCheckTick = 0;
	TArray<FTransform> BeltBatch;
	TArray<FVector> PortScratch;
	float LengthCm = jip::ConveyorLengthCm;
	TWeakObjectPtr<AJIPMachine> Source;
	TWeakObjectPtr<AJIPMachine> Sink;
	bool bSinkIsTray = false;
	int32 LinkVisual = -1;   // 両端の接続部の色 (bit0 = 手前がつながっている / bit1 = 奥がつながっている)
	float StripePhase = 0.f;
	float StripeSpeed = 0.f;
	bool bInstancesReady = false;
	bool bItemsChanged = true;
	bool bItemsMoved = false;
	void UpdateCardInstances();

	static constexpr int32 NumStripes = 8;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Belt;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Lid;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> RailL;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> RailR;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> FrameL;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> FrameR;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> FrameX[3];
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> CollarStart;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> CollarEnd;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Stripes[NumStripes];
	UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> CardInstances;
	// 帯付きセット (白い束 + 赤い帯) と紙箱は、カードとは別の見た目で運ばれる
	UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> BandInstances;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> StrapInstances;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> BoxInstances;
};

// ---- カード仕分け機 (丸い IN の箱・浮いた本体・丸い OUT の箱) ----
UCLASS()
class JOKERINTHEPACK_API AJIPSorter : public AJIPMachine
{
	GENERATED_BODY()

public:
	AJIPSorter();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void StepMachine(float DeltaSeconds) override;

	virtual float GetLoadKw() const override { return (bEnabled && Model.HasWork()) ? jip::GetMachineDef(Kind).LoadKw : 0.f; }
	virtual bool Interact(AJIPGameMode* GM, const FVector& PlayerLocation) override;
	virtual FString GetPrompt(const AJIPGameMode* GM, const FVector& PlayerLocation) const override;
	virtual FString GetStatus() const override;
	virtual int32 GetHeldJokers() const override { return Model.StuckJokers(); }
	virtual bool HasContents() const override { return Model.InputCount() + Model.OutputCount() + Model.StuckJokers() > 0; }
	virtual void DrainCards(TArray<jip::Card>& Out) override;
	virtual void PeekCards(TArray<jip::Card>& Out) const override
	{
		for (const jip::Card& C : Model.In) { Out.Add(C); }
		for (const jip::Card& C : Model.Out) { Out.Add(C); }
		for (const jip::Card& C : Model.Stuck) { Out.Add(C); }
	}
	virtual bool IsInReach(const FVector& PlayerLocation) const override;
	virtual void AppendObstacles(TArray<FJIPObstacle>& Out) const override;
	virtual void GetInputPorts(TArray<FVector>& Out) const override;
	virtual void GetOutputPorts(TArray<FVector>& Out) const override;
	virtual bool AcceptInput(const jip::Card& C, const jip::Pack& Contents) override { return Model.Accept(C, Contents); }
	virtual const jip::Card* NextOutput() const override { return Model.Out.empty() ? nullptr : &Model.Out.front(); }
	virtual bool TakeOutput(jip::Card& Out, jip::Pack& Contents) override;

	// コンベアで送られてくるカード (ジョーカーも含む)。入った枚数を返す
	int ReceiveCard(const jip::Card& C);
	int InputRoom() const { return FMath::Max(0, jip::SorterBoxCapacity - Model.InputCount()); }

	static constexpr float BinOffsetCm = 37.5f;    // 本体の中心から箱の中心まで (2つの箱はほぼくっついている。本体はその上に浮いている)
	static constexpr float BinRadiusCm = 35.f;     // 丸い箱 (樽) の半径
	static constexpr float BinHeightCm = 26.f;     // 樽の高さ

private:
	virtual void GatherPacks(jip::Packages& Out) const override { Out.Append(Model.InPacks, 0); Out.Append(Model.OutPacks, Model.InputCount()); }
	jip::SorterModel Model;
	float BeaconAngle = 0.f;
	float AlarmTimer = 0.f;
	float Working = 0.f;

	enum class EPart : uint8 { None, Input, Machine, Output };
	EPart NearestPart(const FVector& PlayerLocation) const;
	FVector PartLocation(EPart Part) const;

	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> InBin;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> InFill;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> OutBin;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> OutFill;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Machine;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Hover;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Panel;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> PipeInV;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> PipeOutV;
	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> BeaconRoot;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> BeaconDome;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> BeaconBar;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPointLightComponent> BeaconLight;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UTextRenderComponent> InLabel;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UTextRenderComponent> OutLabel;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> PanelMat;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> DomeMat;
};

// ---- ドローン基地 (拠点): 離着陸台と箱。ドローンが飛び立って、持てるだけ (または範囲内のカードが無くなるまで) 集めて戻り、箱に入れる。
//      箱が満タンなら飛び立たない。箱のカードはコンベアで外へ出す (つながないと箱にたまる) ----
UCLASS()
class JOKERINTHEPACK_API AJIPDroneBase : public AJIPMachine
{
	GENERATED_BODY()

public:
	AJIPDroneBase();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void StepMachine(float DeltaSeconds) override;

	virtual float GetLoadKw() const override { return (bEnabled && State != EState::Docked) ? jip::GetMachineDef(Kind).LoadKw : 0.f; }
	virtual bool Interact(AJIPGameMode* GM, const FVector& PlayerLocation) override;
	virtual FString GetPrompt(const AJIPGameMode* GM, const FVector& PlayerLocation) const override;
	virtual FString GetStatus() const override;
	virtual bool HasContents() const override { return Bin.Count() + Cargo.Num() > 0; }
	virtual void DrainCards(TArray<jip::Card>& Out) override;
	virtual void PeekCards(TArray<jip::Card>& Out) const override;
	virtual void AppendObstacles(TArray<FJIPObstacle>& Out) const override;
	virtual void GetOutputPorts(TArray<FVector>& Out) const override;
	virtual const jip::Card* NextOutput() const override { return Bin.Cards.empty() ? nullptr : &Bin.Cards.front(); }
	virtual bool TakeOutput(jip::Card& Out, jip::Pack& Contents) override;
	void Recall();

	// 行動範囲の半径 (cm)。スキル (ドローン範囲) で広がる
	float GetRangeCm() const;

private:
	virtual void GatherPacks(jip::Packages& Out) const override { Out.Append(LoadedPacks, 0); }
	enum class EState : uint8 { Docked, TakingOff, ToTarget, Collecting, Returning, Landing };
	EState State = EState::Docked;
	jip::CardBin Bin;
	TArray<jip::Card> VacuumOutput;
	TArray<jip::Card> Cargo;      // ドローンが持っているカード
	FVector DronePos = FVector::ZeroVector;
	FVector Target = FVector::ZeroVector;
	float CheckTimer = 0.f;
	float RetargetTimer = 0.f;
	float IdleCollect = 0.f;
	float Accum = 0.f;
	float UnloadAccum = 0.f;
	float RotorSpeed = 0.f;
	float RotorAngle = 0.f;
	float HumTimer = 0.f;

	FVector PadPos() const;
	int32 CargoCap() const;
	FString StateText() const;

	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Pad;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> PadRing;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> BoxBody;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> BoxLid;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> PortBall;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Lamp;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Gauge;
	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> DroneRoot;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> DroneBody;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> ArmA;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> ArmB;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Rotors[4];
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPointLightComponent> DroneLight;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> LampMat;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> EyeMat;
};

// ---- 帯掛け機・箱詰め機 (丸い IN の樽・浮いた本体・丸い OUT の樽。仕分け機と同じ形) ----
//   帯掛け機: IN のバラのカードから 52枚セットを作り、帯付きセット1個にして OUT へ出す (同じ裏柄を優先)
//   箱詰め機: IN の帯付きセットを1個ずつ紙箱に詰めて OUT へ出す
//   扱えないものは OUT へ素通し。コンベアで IN へ送り、OUT から次のコンベアへ出す
UCLASS()
class JOKERINTHEPACK_API AJIPProcessor : public AJIPMachine
{
	GENERATED_BODY()

public:
	AJIPProcessor();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void StepMachine(float DeltaSeconds) override;

	virtual float GetLoadKw() const override { return (bEnabled && Model.HasWork()) ? jip::GetMachineDef(Kind).LoadKw : 0.f; }
	virtual bool Interact(AJIPGameMode* GM, const FVector& PlayerLocation) override;
	virtual FString GetPrompt(const AJIPGameMode* GM, const FVector& PlayerLocation) const override;
	virtual FString GetStatus() const override;
	virtual int32 GetHeldJokers() const override { return IsSortBander() ? Model.StuckJokers() : 0; }
	virtual bool HasContents() const override { return Model.InputCount() + Model.OutputCount() + Model.StuckJokers() + Model.StackTotal() > 0; }
	virtual void DrainCards(TArray<jip::Card>& Out) override;
	virtual void PeekCards(TArray<jip::Card>& Out) const override;
	virtual void AppendObstacles(TArray<FJIPObstacle>& Out) const override;
	virtual void GetInputPorts(TArray<FVector>& Out) const override;
	virtual void GetOutputPorts(TArray<FVector>& Out) const override;
	virtual bool AcceptInput(const jip::Card& C, const jip::Pack& Contents) override { return Model.Accept(C, Contents); }
	virtual const jip::Card* NextOutput() const override { return Model.Out.empty() ? nullptr : &Model.Out.front(); }
	virtual bool TakeOutput(jip::Card& Out, jip::Pack& Contents) override { return Model.TakeOutput(Out, &Contents); }
	virtual bool IsInReach(const FVector& PlayerLocation) const override;

protected:
	// 帯掛け機か箱詰め機かを決める (子クラスのコンストラクタから)
	void Setup(jip::EMachine InKind);

private:
	virtual void GatherPacks(jip::Packages& Out) const override { Out.Append(Model.InPacks, 0); Out.Append(Model.OutPacks, Model.InputCount()); }
	jip::ProcessorModel Model;
	float Working = 0.f;
	float BeaconAngle = 0.f;
	float AlarmTimer = 0.f;
	int32 LastLit = -1;
	int32 Level() const;

	enum class EPart : uint8 { None, Input, Machine, Output };
	EPart NearestPart(const FVector& PlayerLocation) const;
	FVector PartLocation(EPart Part) const;
	bool IsBander() const { return Kind == jip::EMachine::Bander; }
	bool IsSortBander() const { return Kind == jip::EMachine::SortBander || Kind == jip::EMachine::Packer; }   // 帯掛け仕分け機と、箱詰め仕分け機
	bool IsBoxing() const { return Kind == jip::EMachine::Packer; }   // 箱詰め仕分け機 (帯掛けのあと、箱に詰める)

	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> InBin;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> InFill;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> OutBin;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> OutFill;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Machine;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Hover;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Panel;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Mark;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> PipeInV;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> PipeOutV;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UTextRenderComponent> InLabel;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UTextRenderComponent> OutLabel;
	// 帯付け仕分け機: 裏柄ごとの、52枚への進み具合の棒 (そろうと緑) と、ジョーカーのパトランプ
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Bars[16];
	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> BeaconRoot;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> BeaconDome;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> BeaconBar;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPointLightComponent> BeaconLight;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> PanelMat;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> DomeMat;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> BarMat;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> BarFullMat;
};

UCLASS()
class JOKERINTHEPACK_API AJIPBander : public AJIPProcessor
{
	GENERATED_BODY()

public:
	AJIPBander();
};

UCLASS()
class JOKERINTHEPACK_API AJIPPacker : public AJIPProcessor
{
	GENERATED_BODY()

public:
	AJIPPacker();
};

// 帯付け仕分け機 (仕分け機 + 帯付け。Lv2 から箱詰めも)
UCLASS()
class JOKERINTHEPACK_API AJIPSortBander : public AJIPProcessor
{
	GENERATED_BODY()

public:
	AJIPSortBander();
};

// ---- 置く場所の目印: 装置の輪郭 (緑 = 置ける、赤 = 置けない) と、正面を示す矢印。ShowRing: 範囲の輪 (回収範囲・電力範囲) ----
UCLASS()
class JOKERINTHEPACK_API AJIPBuildGhost : public AActor
{
	GENERATED_BODY()

public:
	AJIPBuildGhost();
	virtual void BeginPlay() override;

	void Show(jip::EMachine Kind, const FVector& Location, float YawDeg, bool bValid, float LengthCm = jip::ConveyorLengthCm);
	// 床に半径 Radius の輪を出す。bPower = 電力範囲 (黄)、そうでなければ回収範囲 (水色)
	void ShowRing(const FVector& Center, float Radius, bool bPower);
	// コンベアの区間: 始点の印と、置く予定の何本かのコンベア (Segs が空なら始点の印だけ)。bSnap* = 接続部に吸着している (二重の輪)
	void ShowConveyorRun(const FVector& Start, const TArray<FJIPConveyorSeg>& Segs, bool bValid, bool bSnapStart, bool bSnapEnd);
	void Hide();

private:
	UPROPERTY(Transient) TArray<TObjectPtr<AJIPMachine>> RunPreviews;
	TArray<bool> RunPreviewValid;
	struct FRunPart { FVector Start; float Yaw, Length; };
	TArray<FRunPart> LastRun;
	FVector LastRunStart = FVector::ZeroVector;
	bool bLastSnapStart = false, bLastSnapEnd = false;
	void MakeRunOutline(const FVector& Start, const TArray<FJIPConveyorSeg>& Segs, bool bSnapStart, bool bSnapEnd);
	TArray<FVector> OutlineVertices;
	TArray<int32> OutlineTriangles;
	void HideRunPreviews(int32 From = 0);
	AJIPMachine* SpawnPreviewActor(jip::EMachine Kind, const FTransform& T);
	void ApplyGhostTo(AJIPMachine* Target, bool bValid);
	// 置く場所の立体の見本 (本物の装置を、動かさず・当たり判定なしで、半透明の緑/赤で出す)
	UPROPERTY(Transient) TObjectPtr<AJIPMachine> Preview;
	jip::EMachine PreviewKind = jip::EMachine::Generator;
	float PreviewLength = 0.f;
	bool bPreviewValid = false;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> GhostGreen;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> GhostRed;
	void UpdatePreview(jip::EMachine Kind, const FVector& Location, float YawDeg, bool bValid, float LengthCm);
	void ApplyGhostMaterials(bool bValid);
	// 輪郭・輪は、細長い板をまとめた 1 つのメッシュで描く (線1本ごとに部品を作らない。部品が多いと影の処理が重くなる)
	struct FSeg { FVector2D A; FVector2D B; float Thickness; };
	TArray<FSeg> SegList;
	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UProceduralMeshComponent> Mesh;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPointLightComponent> Light;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> Green;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> Red;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> Cyan;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> Amber;
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> CubeMesh;
	int32 LastKind = -1;
	float LastLength = 0.f;
	bool bLastValid = false;
	int32 UsedSegments = 0;
	float LastRingRadius = -1.f;
	bool bLastRingPower = false;

	void ClearSegments();
	void RebuildMesh(bool bCheckOnly = false);
	void SetAllMaterial(UMaterialInterface* M);
	// 床の上の線分 (装置の座標) を1本足す
	void AddSegment(const FVector2D& A, const FVector2D& B, float Thickness);
	void AddRect(const FVector2D& Center, const FVector2D& Size);
	void AddCircle(const FVector2D& Center, float Radius, int32 NumSides = 24, float Thickness = 3.f);
	void AddArrow(const FVector2D& From, float Length);
	void AddArrowTo(const FVector2D& From, const FVector2D& To);
};
