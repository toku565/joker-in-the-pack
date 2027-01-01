#pragma once

#include "CoreMinimal.h"
#include "Core/JIPMachines.h"
#include "GameFramework/Character.h"
#include "JIPCharacter.generated.h"

class AJIPCardField;
class AJIPGameMode;
class AJIPMachine;
class UCameraComponent;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UPointLightComponent;
class UStaticMeshComponent;

/**
 * 一人称のプレイヤー。
 * 右手: スタックのカード (7枚) を広げて持つ。左手: 道具 (M1 ではコウモリのぬいぐるみ)。
 */
UCLASS()
class JOKERINTHEPACK_API AJIPCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	AJIPCharacter();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void OnStartCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust) override;
	virtual void OnEndCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust) override;

	// ---- PlayerController から呼ばれる ----
	void SetSprintHeld(bool bHeld) { bSprintHeld = bHeld; }
	void SetCrouchHeld(bool bHeld);
	// 右クリック: ホットバーで選んでいる道具を使う (投げる / カードブロワー)
	void UseHeld(float DeltaSeconds, bool bJustPressed);
	bool PickAimed();
	int32 GetAimedScreen() const { return AimedScreen; }
	void FlipAimed();
	void SelectHotbar(int32 Slot);
	void CycleHotbar(int32 Delta);
	// 建設: R で置く装置を切り替える / 右クリックで置く / V で、照準を向けた装置を撤去する
	void CycleBuildChoice(int32 Dir = 1);
	// ホイール: 建設中は一覧 (装置… → 移動 → 撤去) を順に選ぶ。一覧の端を越えたら、となりの道具へ持ち替える
	void WheelBuild(int32 Dir);
	void DemolishAimed();
	// 建設の一覧の下にある道具: 置く (装置を選ぶ) / 移動 (置いた装置を持ち上げて置き直す) / 撤去
	enum class EBuildTool : uint8 { Place, Move, Demolish };
	EBuildTool GetBuildTool() const { return BuildTool; }
	// 移動中 (持ち上げている装置)。無ければ null
	AJIPMachine* GetMovingMachine() const { return MovingMachine.Get(); }
	// 持ち上げるのをやめる (装置は元の場所のまま)
	void CancelMove(bool bSound = true);
	// 左クリックを押したままマウスを左右に動かすと、置く向きがなめらかにまわる (まわすと、視点を動かしても向きは変わらない)
	void RotateBuildBy(float DeltaDegrees);
	// コンベア: 右クリックで始点 → もう一度右クリックで終点まで置く (そこから続けて曲げられる)。左クリックで終わる。C で吸着の ON/OFF
	void ToggleConveyorSnap();
	void EndConveyorChain(bool bSound = true);
	bool IsConveyorSelected() const;
	bool IsConveyorChaining() const { return bConvChain; }
	bool IsConveyorSnapOn() const { return bConvSnap; }
	float GetConveyorRunLengthCm() const { return ConvRunLen; }
	int64 GetConveyorRunCost() const { return ConvRunCost; }
	// G: 照準を向けた装置 (回収機・仕分け機・ドローン基地) の電源を ON/OFF
	void ToggleAimedMachine();
	void ResetToolMotion();
	// 押した瞬間は操作先だけ、Tick では説明用の照準も更新する。
	void UpdateAimedMachine(bool bForInput);
	// Q の操作先。装置が選ばれなければ納品ボックス。
	AJIPMachine* GetInteractionMachine(const FVector& PlayerLocation) const;
	float GetConveyorLengthCm() const { return jip::ConveyorLengthCm; }
	bool IsBuildSelected() const { return HotbarSlot == SlotBuild; }
	// いま選んでいる装置 (無ければ false)
	bool GetBuildChoice(jip::EMachine& Out) const;
	AJIPMachine* GetAimedMachine() const { return AimedMachine; }
	// 照準が納品ボックス (ディスカードトレイ) を向いているか (装置を向いていないとき)
	bool IsAimingTray() const { return bAimedTray; }
	bool IsBuildLocValid() const { return bBuildLocValid; }
	bool HasCollectorSample() const { return bCollectorSample; }
	bool HasCollectorTarget() const { return bCollectorTarget; }
	bool HasBuildLoc() const { return bHasBuildLoc; }
	const FString& GetBuildReason() const { return BuildReason; }
	// 電力の届かない所に置こうとしているか (置けるが、電力なしで動かない)
	bool IsBuildOutOfPower() const { return bBuildNoPower; }

	// ---- HUD 用 ----
	int32 GetHotbarSlot() const { return HotbarSlot; }
	float GetStamina01() const { return Stamina; }
	bool IsExhausted() const { return bExhausted; }
	int32 GetAimedCard() const { return AimedCard; }
	bool IsDigging() const;
	AJIPMachine* GetInspectedMachine() const;
	float GetBatSignal01() const { return BatSignal; }
	float TestBatSignal = -1.f;   // 自動テストの撮影用: 0 以上なら、ジョーカーの近さをこの値とみなす
	FVector GetViewLocation() const;
	FVector GetViewDirection() const;
	// 右手 (カードの扇) のワールド位置と右方向
	FVector GetRightHandLocation() const;
	FVector GetViewRight() const;
	// ホットバーの中身 (スキルツリーで開放した道具だけ並ぶ)。空き枠は空文字
	FString GetHotbarName(int32 Slot) const;
	bool IsHotbarSlotAvailable(int32 Slot) const;

	// 手が届く距離 (cm)
	UPROPERTY(EditAnywhere, Category = "Player")
	float Reach = 260.f;

	UPROPERTY(EditAnywhere, Category = "Player")
	float WalkSpeed = 380.f;

	UPROPERTY(EditAnywhere, Category = "Player")
	float SprintMultiplier = 1.75f;

	// 目の高さ (カプセル中心からの高さ)。しゃがむと CrouchedCameraZ へゆっくり下がる
	UPROPERTY(EditAnywhere, Category = "Player")
	float StandCameraZ = 64.f;

	UPROPERTY(EditAnywhere, Category = "Player")
	float CrouchedCameraZ = 52.f;

	// しゃがむ・立つときの視点の動きの速さ (大きいほど速い)
	UPROPERTY(EditAnywhere, Category = "Player")
	float CrouchCameraSpeed = 5.f;

	// コウモリのぬいぐるみの探知半径 (Lv1 = 1m)
	UPROPERTY(EditAnywhere, Category = "Player")
	float BatRange = 100.f;

	static constexpr int32 HotbarSlots = 9;
	// ホットバーの並び: 1=投げる (最初から) / 2=カードブロワー / 3=コウモリのぬいぐるみ / 4=業務用掃除機
	static constexpr int32 SlotThrow = 0;
	static constexpr int32 SlotBlower = 1;
	static constexpr int32 SlotBat = 2;
	static constexpr int32 SlotVacuum = 3;
	// 5=建設 (スキルツリーで発電機・回収機・仕分け機のどれかを開放すると並ぶ)。R で置く装置を切り替える
	static constexpr int32 SlotBuild = 4;

	// 業務用掃除機: 吸い始める速さ (枚/秒) と、照準の周りの吸い込む範囲 (cm)
	UPROPERTY(EditAnywhere, Category = "Player")
	float VacuumRate = 180.f;

	UPROPERTY(EditAnywhere, Category = "Player")
	float VacuumRadius = 40.f;

	// 投げる速さ (cm/秒) と、回転の速さ (rad/秒)
	UPROPERTY(EditAnywhere, Category = "Player")
	float ThrowSpeed = 1100.f;

	UPROPERTY(EditAnywhere, Category = "Player")
	float ThrowSpin = 32.f;

	// 足音を鳴らすか (一旦オフ。音を作り直したら戻す)
	UPROPERTY(EditAnywhere, Category = "Player")
	bool bFootstepsEnabled = false;

protected:
	UPROPERTY(VisibleAnywhere) TObjectPtr<UCameraComponent> Camera;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> HandCards;
	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> LeftHand;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> BatBody;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> BatEarL;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> BatEarR;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> BatEyes;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> BatHand;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> BatWings;   // 小さな羽 (手に持つとき)
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> BatWingL;   // 大きな羽 (飛ぶとき)
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> BatWingR;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> BatHalo[3];   // 0, 1 = 目、2 = 体の後ろ
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> HaloMaterial[3];
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> WingMaterial;
	void UpdateBatHalo(float Intensity);
	float BatShine = 0.f;
	float BatFlap = 0.f;
	float BatHover = 0.f;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPointLightComponent> BatGlow;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPointLightComponent> HandLight;
	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> BlowerRoot;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> BlowerBody;
	UPROPERTY(VisibleAnywhere) TObjectPtr<class UJIPBlowFx> BlowFx;
	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> VacuumRoot;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> VacuumBody;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> EyeMaterial;

private:
	bool bSprintHeld = false;
	bool bExhausted = false;
	bool bIsSprinting = false; // 今まさに走っている (足元のカードを蹴散らす)
	float CameraZ = 64.f;      // 今の目の高さ (しゃがみの切り替えをなめらかにする)
	float StepOffsetZ = 0.f;   // カードや段差を上り下りしたとき、視点が一瞬で跳ねないように残す差 (すぐ 0 へ戻る)
	double LastGroundZ = 0.0;
	bool bLastOnGround = false;
	float Stamina = 1.f;
	int32 HotbarSlot = 0;
	int32 AimedCard = INDEX_NONE;
	int32 AimedScreen = INDEX_NONE;
	double LastDigTime = -10.0;
	double AimStartTime = 0.0;
	bool bDisableToolMotion = false;
	FRotator PreviousView = FRotator::ZeroRotator;
	FVector ToolLag = FVector::ZeroVector;
	float BlowKick = 0.f;
	void UpdateToolMotion(float DeltaSeconds);
	float BatSignal = 0.f;
	float BatPhase = 0.f;
	FQuat EarQuat = FQuat::Identity;   // コウモリの耳の向き (耳スキルのとき、いちばん近いジョーカーを向く)
	uint32 HandHash = 0;
	bool bHandMeshReady = false;

	AJIPCardField* GetField() const;
	AJIPGameMode* GetGM() const;
	void UpdateAim();
	void UpdateMovement(float DeltaSeconds);
	void UpdateBat(float DeltaSeconds);
	void UpdateLeftHandVisibility();
	bool IsBatFlying() const;
	void UpdateBatFlight(float DeltaSeconds);
	void UpdateBlowFx(float DeltaSeconds);
	bool IsBatActive() const;
	double LastBlowSoundTime = -10.0;
	bool bBlowHit = false;                    // 風がカードや床に当たっているか
	FVector BlowHit = FVector::ZeroVector;    // その場所
	double LastThrowTime = -10.0;
	void Blow(float DeltaSeconds);
	void Vacuum(float DeltaSeconds);
	TWeakObjectPtr<AJIPMachine> InspectTarget;
	bool bAimedTray = false;
	void UpdateBuildPreview();
	void UpdateRangeRing();
	void PlaceMachine();
	int32 BuildChoice = 0;
	EBuildTool BuildTool = EBuildTool::Place;
	TWeakObjectPtr<AJIPMachine> MovingMachine;
	// 置く場所に出す装置の種類 (置く: 選んだ装置 / 移動: 持ち上げている装置)
	bool GetPlacingKind(jip::EMachine& Out, float& OutLengthCm) const;
	void MoveAimed();
	// コンベアを続けて置いている途中か / 始点 / 前の区間の向き / 吸着
	bool bConvChain = false;
	FVector ConvStart = FVector::ZeroVector;
	FVector ConvStartCandidate = FVector::ZeroVector;
	FVector ConvEnd = FVector::ZeroVector;
	bool bConvStartSnap = false;
	bool bConvEndSnap = false;
	bool bConvHasPrevYaw = false;
	float ConvPrevYaw = 0.f;
	bool bConvSnap = true;
	float ConvRunLen = 0.f;
	int64 ConvRunCost = 0;
	void UpdateConveyorPreview(AJIPGameMode* GM, AJIPCardField* Field);
	bool bBuildLocValid = false;
	bool bHasBuildLoc = false;
	bool bYawLocked = false;
	float LockedYaw = 0.f;
	FString BuildReason;
	bool bBuildNoPower = false;
	FVector CollectorSampleLocation = FVector::ZeroVector;
	double LastCollectorCheck = -1.0;
	bool bCollectorSample = false;
	bool bCollectorTarget = false;
	double LastBuildCheck = -10.0;
	FVector BuildLoc = FVector::ZeroVector;
	float BuildYaw = 0.f;
	UPROPERTY(Transient) TObjectPtr<AJIPMachine> AimedMachine;
	double LastVacuumSoundTime = -10.0;
	double LastVacuumFullTime = -10.0;
	void ThrowStackCard();
	// 足音: 歩いた距離が歩幅に達するたびに鳴らす
	float StepDistance = 0.f;
	int32 LastStepSound = -1;
	void UpdateFootsteps(float DeltaSeconds);
	void UpdateHands();
	void SetupBatMaterials();
};
