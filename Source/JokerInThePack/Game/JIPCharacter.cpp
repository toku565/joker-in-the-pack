#include "Game/JIPCharacter.h"

#include "Camera/CameraComponent.h"
#include "Cards/JIPCardField.h"
#include "Components/CapsuleComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Core/JIPSkills.h"
#include "Game/JIPDiscardTray.h"
#include "Game/JIPEnvironment.h"
#include "Game/JIPAudio.h"
#include "Game/JIPGameMode.h"
#include "Game/JIPMachine.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	UStaticMeshComponent* MakePart(AActor* Owner, const TCHAR* Name, USceneComponent* Parent, UStaticMesh* Mesh, const FVector& Loc, const FVector& Scale, const FRotator& Rot = FRotator::ZeroRotator)
	{
		UStaticMeshComponent* C = Owner->CreateDefaultSubobject<UStaticMeshComponent>(Name);
		C->SetupAttachment(Parent);
		C->SetStaticMesh(Mesh);
		C->SetRelativeLocation(Loc);
		C->SetRelativeRotation(Rot);
		C->SetRelativeScale3D(Scale);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->CastShadow = false;
		return C;
	}
}

AJIPCharacter::AJIPCharacter()
{
	PrimaryActorTick.bCanEverTick = true;

	GetCapsuleComponent()->InitCapsuleSize(34.f, 90.f);
	bUseControllerRotationYaw = true;
	bUseControllerRotationPitch = false;
	bUseControllerRotationRoll = false;

	UCharacterMovementComponent* Move = GetCharacterMovement();
	Move->MaxWalkSpeed = WalkSpeed;
	Move->MaxWalkSpeedCrouched = 160.f;
	Move->JumpZVelocity = 380.f;
	Move->AirControl = 0.3f;
	Move->GetNavAgentPropertiesRef().bCanCrouch = true;
	Move->SetCrouchedHalfHeight(55.f);
	// 山のすそ野 (なだらか) は歩けるが、中腹から上の急斜面は登れない (掘って崩して進む)
	Move->SetWalkableFloorAngle(38.f);
	Move->MaxStepHeight = 30.f;

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(GetCapsuleComponent());
	Camera->SetRelativeLocation(FVector(0.f, 0.f, 64.f));
	Camera->bUsePawnControlRotation = true;
	Camera->SetFieldOfView(90.f);

	// 右手: スタックのカード
	HandCards = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("HandCards"));
	HandCards->SetupAttachment(Camera);
	HandCards->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	HandCards->CastShadow = false;
	HandCards->SetMobility(EComponentMobility::Movable);

	// 左手: コウモリのぬいぐるみ (仮の形。本番モデルは後で差し替え)
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereFinder(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> ConeFinder(TEXT("/Engine/BasicShapes/Cone.Cone"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));

	// 左手: カードブロワー (スキルツリーで開放。仮の形: 本体 + 前に伸びる筒)
	BlowerRoot = CreateDefaultSubobject<USceneComponent>(TEXT("BlowerRoot"));
	BlowerRoot->SetupAttachment(Camera);
	BlowerRoot->SetRelativeLocation(FVector(38.f, -24.f, -28.f));
	BlowerRoot->SetRelativeRotation(FRotator(-6.f, 10.f, 0.f));
	BlowerBody = MakePart(this, TEXT("BlowerBody"), BlowerRoot, CubeFinder.Object, FVector(-6.f, -3.f, -2.f), FVector(0.12f, 0.08f, 0.09f));
	BlowerTube = MakePart(this, TEXT("BlowerTube"), BlowerRoot, CylinderFinder.Object, FVector(24.f, 0.f, 0.f), FVector(0.04f, 0.04f, 0.5f), FRotator(-90.f, 0.f, 0.f));
	BlowerNozzle = MakePart(this, TEXT("BlowerNozzle"), BlowerRoot, CylinderFinder.Object, FVector(49.f, 0.f, 0.f), FVector(0.055f, 0.055f, 0.05f), FRotator(-90.f, 0.f, 0.f));

	// 左手: 業務用掃除機 (仮の形: 円筒の本体 + まっすぐなパイプ + 先端のT字の吸い込み口)
	// パイプは画面中央 (クロスヘア) の先 2m ほどを向くように、取り付け位置から角度を決める
	VacuumRoot = CreateDefaultSubobject<USceneComponent>(TEXT("VacuumRoot"));
	VacuumRoot->SetupAttachment(Camera);
	{
		const FVector Mount(30.f, -18.f, -15.f);
		const FVector Aim(200.f, 0.f, 0.f);
		VacuumRoot->SetRelativeLocation(Mount);
		VacuumRoot->SetRelativeRotation((Aim - Mount).Rotation());
	}
	// 本体は画面の外 (手元より後ろ) に置き、パイプは画面の端の外から伸びてくるように長くする (途中で切れて見えないように)
	VacuumBody = MakePart(this, TEXT("VacuumBody"), VacuumRoot, CylinderFinder.Object, FVector(-40.f, -6.f, -8.f), FVector(0.11f, 0.11f, 0.16f), FRotator(-90.f, 0.f, 0.f));
	VacuumTube = MakePart(this, TEXT("VacuumTube"), VacuumRoot, CylinderFinder.Object, FVector(8.f, 0.f, 0.f), FVector(0.03f, 0.03f, 0.74f), FRotator(-90.f, 0.f, 0.f));
	// T字の吸い込み口 (パイプの先に直角に付いた横長の平たい口)
	VacuumNozzle = MakePart(this, TEXT("VacuumNozzle"), VacuumRoot, CubeFinder.Object, FVector(45.f, 0.f, 0.f), FVector(0.05f, 0.3f, 0.028f));

	LeftHand = CreateDefaultSubobject<USceneComponent>(TEXT("LeftHand"));
	LeftHand->SetupAttachment(Camera);
	LeftHand->SetRelativeLocation(FVector(42.f, -24.f, -21.f));
	LeftHand->SetRelativeScale3D(FVector(0.7f));
	LeftHand->SetRelativeRotation(FRotator(0.f, 160.f, 0.f));

	BatBody = MakePart(this, TEXT("BatBody"), LeftHand, SphereFinder.Object, FVector::ZeroVector, FVector(0.085f));
	BatEarL = MakePart(this, TEXT("BatEarL"), LeftHand, ConeFinder.Object, FVector(0.f, -2.6f, 4.6f), FVector(0.025f, 0.025f, 0.04f));
	BatEarR = MakePart(this, TEXT("BatEarR"), LeftHand, ConeFinder.Object, FVector(0.f, 2.6f, 4.6f), FVector(0.025f, 0.025f, 0.04f));
	BatWingL = MakePart(this, TEXT("BatWingL"), LeftHand, CubeFinder.Object, FVector(-1.f, -6.5f, 0.5f), FVector(0.012f, 0.07f, 0.045f), FRotator(0.f, 0.f, -20.f));
	BatWingR = MakePart(this, TEXT("BatWingR"), LeftHand, CubeFinder.Object, FVector(-1.f, 6.5f, 0.5f), FVector(0.012f, 0.07f, 0.045f), FRotator(0.f, 0.f, 20.f));
	BatEyeL = MakePart(this, TEXT("BatEyeL"), LeftHand, SphereFinder.Object, FVector(3.7f, -1.5f, 1.3f), FVector(0.014f));
	BatEyeR = MakePart(this, TEXT("BatEyeR"), LeftHand, SphereFinder.Object, FVector(3.7f, 1.5f, 1.3f), FVector(0.014f));

	BatGlow = CreateDefaultSubobject<UPointLightComponent>(TEXT("BatGlow"));
	BatGlow->SetupAttachment(LeftHand);
	BatGlow->SetRelativeLocation(FVector(7.f, 0.f, 1.5f));
	BatGlow->SetIntensityUnits(ELightUnits::Candelas);
	BatGlow->SetIntensity(0.f);
	BatGlow->SetLightColor(FLinearColor(1.f, 0.25f, 0.1f));
	BatGlow->SetAttenuationRadius(120.f);
	BatGlow->SetCastShadows(false);
}

void AJIPCharacter::BeginPlay()
{
	Super::BeginPlay();
	HandCards->SetNumCustomDataFloats(4);
	SetupBatMaterials();
	SelectHotbar(0);
}

void AJIPCharacter::SetupBatMaterials()
{
	UMaterialInstanceDynamic* Fur = AJIPEnvironment::MakeSolid(this, FLinearColor(0.035f, 0.03f, 0.04f), 0.95f);
	UMaterialInstanceDynamic* Inner = AJIPEnvironment::MakeSolid(this, FLinearColor(0.12f, 0.05f, 0.07f), 0.9f);
	EyeMaterial = AJIPEnvironment::MakeSolid(this, FLinearColor(0.15f, 0.02f, 0.02f), 0.2f);
	BatBody->SetMaterial(0, Fur);
	BatEarL->SetMaterial(0, Inner);
	BatEarR->SetMaterial(0, Inner);
	BatWingL->SetMaterial(0, Fur);
	BatWingR->SetMaterial(0, Fur);
	BatEyeL->SetMaterial(0, EyeMaterial);
	BatEyeR->SetMaterial(0, EyeMaterial);

	UMaterialInstanceDynamic* Orange = AJIPEnvironment::MakeSolid(this, FLinearColor(0.8f, 0.25f, 0.03f), 0.45f);
	UMaterialInstanceDynamic* Tube = AJIPEnvironment::MakeSolid(this, FLinearColor(0.12f, 0.12f, 0.13f), 0.6f);
	UMaterialInstanceDynamic* Black = AJIPEnvironment::MakeSolid(this, FLinearColor(0.03f, 0.03f, 0.03f), 0.8f);
	BlowerBody->SetMaterial(0, Orange);
	BlowerTube->SetMaterial(0, Tube);
	BlowerNozzle->SetMaterial(0, Black);

	UMaterialInstanceDynamic* Steel = AJIPEnvironment::MakeSolid(this, FLinearColor(0.45f, 0.47f, 0.5f), 0.3f);
	VacuumBody->SetMaterial(0, Steel);
	VacuumTube->SetMaterial(0, Steel);
	VacuumNozzle->SetMaterial(0, Black);
}

AJIPGameMode* AJIPCharacter::GetGM() const
{
	return GetWorld() ? GetWorld()->GetAuthGameMode<AJIPGameMode>() : nullptr;
}

AJIPCardField* AJIPCharacter::GetField() const
{
	const AJIPGameMode* GM = GetGM();
	return GM ? GM->GetField() : nullptr;
}

FVector AJIPCharacter::GetViewLocation() const
{
	return Camera->GetComponentLocation();
}

FVector AJIPCharacter::GetViewDirection() const
{
	return Camera->GetForwardVector();
}

FVector AJIPCharacter::GetRightHandLocation() const
{
	return Camera->GetComponentTransform().TransformPosition(FVector(31.f, 15.f, -14.5f));
}

FVector AJIPCharacter::GetViewRight() const
{
	return Camera->GetRightVector();
}

bool AJIPCharacter::IsDigging() const
{
	return GetWorld() && GetWorld()->GetTimeSeconds() - LastDigTime < 0.15;
}

FString AJIPCharacter::GetHotbarName(int32 Slot) const
{
	const AJIPGameMode* GM = GetGM();
	const bool bJa = jip::IsJapanese();
	switch (Slot)
	{
	case SlotThrow: return bJa ? TEXT("投げる") : TEXT("Throw");
	case SlotBlower:
		if (!IsHotbarSlotAvailable(SlotBlower)) { return FString(); }
		return bJa ? FString::Printf(TEXT("ブロアー Lv%d"), GM->GetSkills().BlowerLevel()) : FString::Printf(TEXT("Blower Lv%d"), GM->GetSkills().BlowerLevel());
	case SlotBat: return IsHotbarSlotAvailable(SlotBat) ? (bJa ? TEXT("コウモリ") : TEXT("Bat Plush")) : FString();
	case SlotVacuum: return IsHotbarSlotAvailable(SlotVacuum) ? (bJa ? TEXT("掃除機") : TEXT("Vacuum")) : FString();
	case SlotBuild: return IsHotbarSlotAvailable(SlotBuild) ? (bJa ? TEXT("建設") : TEXT("Build")) : FString();
	default: return FString();
	}
}

bool AJIPCharacter::IsHotbarSlotAvailable(int32 Slot) const
{
	const AJIPGameMode* GM = GetGM();
	if (Slot == SlotThrow) { return true; }
	if (Slot == SlotBlower) { return GM && GM->GetSkills().Has(jip::ESkill::LeafBlower); }
	if (Slot == SlotBat) { return GM && GM->GetSkills().Has(jip::ESkill::BatPlush); }
	if (Slot == SlotVacuum) { return GM && GM->GetSkills().Has(jip::ESkill::Vacuum); }
	if (Slot == SlotBuild) { return GM && GM->GetBuildableMachines().Num() > 0; }
	return false;
}

// ============================================================================
// Tick
// ============================================================================
void AJIPCharacter::Tick(float DeltaSeconds)
{
	struct FExtProf { double T0 = FPlatformTime::Seconds(); ~FExtProf() { GJIPProfExt[0] += (FPlatformTime::Seconds() - T0) * 1000.0; } } ExtProf;
	Super::Tick(DeltaSeconds);

	// しゃがみ・立ち上がりの視点をなめらかに動かす
	const float TargetZ = bIsCrouched ? CrouchedCameraZ : StandCameraZ;
	if (!FMath::IsNearlyEqual(CameraZ, TargetZ, 0.01f))
	{
		CameraZ = FMath::FInterpTo(CameraZ, TargetZ, DeltaSeconds, CrouchCameraSpeed);
		Camera->SetRelativeLocation(FVector(0.f, 0.f, CameraZ));
	}

	// 開放していない枠を持っていたら素手に戻す (ランのやり直しなど)。スコップを買ったら見た目も変える
	if (!IsHotbarSlotAvailable(HotbarSlot)) { HotbarSlot = 0; }
	UpdateLeftHandVisibility();

	UpdateMovement(DeltaSeconds);
	UpdateFootsteps(DeltaSeconds);
	UpdateAim();
	UpdateAimedMachine();
	UpdateBuildPreview();
	UpdateRangeRing();
	UpdateBat(DeltaSeconds);
	UpdateHands();

	// 走っているときだけ足元のカードを蹴散らす (歩きでは散らさない)
	if (AJIPCardField* Field = GetField())
	{
		const FVector V = GetVelocity();
		if (bIsSprinting && V.Size2D() > 200.f)
		{
			const FVector Feet = GetActorLocation() - FVector(0.f, 0.f, GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
			Field->KickAround(Feet, 32.f, V, DeltaSeconds);
		}
	}
}

void AJIPCharacter::UpdateMovement(float DeltaSeconds)
{
	const AJIPGameMode* GM = GetGM();
	const float SpeedBuff = GM ? GM->GetBuffs().MoveSpeed : 1.f;
	const bool bMoving = GetVelocity().Size2D() > 10.f;
	const bool bSprinting = bSprintHeld && !bExhausted && bMoving && !bIsCrouched;

	if (bSprinting)
	{
		Stamina -= 0.22f * DeltaSeconds * (GetGM() ? GetGM()->GetSkills().StaminaDrain() : 1.f);
		if (Stamina <= 0.f)
		{
			Stamina = 0.f;
			bExhausted = true; // 尽きたら少し回復するまで走れない
		}
	}
	else
	{
		Stamina = FMath::Min(1.f, Stamina + 0.18f * DeltaSeconds * (GM ? GM->GetSkills().StaminaRegen() : 1.f));
		if (bExhausted && Stamina >= 0.3f) { bExhausted = false; }
	}

	bIsSprinting = bSprinting;
	const float SkillSpeed = GM ? GM->GetSkills().MoveSpeed() : 1.f;
	GetCharacterMovement()->MaxWalkSpeed = WalkSpeed * SpeedBuff * SkillSpeed * (bSprinting ? SprintMultiplier : 1.f);
	GetCharacterMovement()->MaxWalkSpeedCrouched = 160.f * SpeedBuff * SkillSpeed;
	GetCharacterMovement()->JumpZVelocity = 380.f * (GM ? GM->GetSkills().JumpPower() : 1.f);
}

void AJIPCharacter::UpdateFootsteps(float DeltaSeconds)
{
	// コツコツという足音。歩幅ごとに鳴らす (走ると広く強く、しゃがむと狭く小さく)
	if (!bFootstepsEnabled) { return; }
	const UCharacterMovementComponent* Move = GetCharacterMovement();
	const float Stride = bIsCrouched ? 55.f : (bIsSprinting ? 105.f : 72.f);
	const float Speed = static_cast<float>(GetVelocity().Size2D());
	if (!Move || !Move->IsMovingOnGround() || Speed < 40.f)
	{
		// 歩き出してすぐ1歩目が鳴るように、止まっている間は半歩分ためておく
		StepDistance = Stride * 0.6f;
		return;
	}
	StepDistance += Speed * DeltaSeconds;
	if (StepDistance < Stride) { return; }
	StepDistance = FMath::Fmod(StepDistance, Stride);

	// 同じ音が続かないように4種から選ぶ
	int32 Pick = FMath::RandRange(0, 3);
	if (Pick == LastStepSound) { Pick = (Pick + 1 + FMath::RandRange(0, 2)) % 4; }
	LastStepSound = Pick;
	const float Volume = bIsCrouched ? 0.22f : (bIsSprinting ? 0.62f : 0.42f);
	const float Pitch = FMath::FRandRange(0.94f, 1.06f) * (bIsSprinting ? 1.04f : 1.f);
	JIPAudio::Play(this, static_cast<EJIPSound>(static_cast<int32>(EJIPSound::Step1) + Pick), Volume, Pitch);
}

void AJIPCharacter::OnStartCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust)
{
	Super::OnStartCrouch(HalfHeightAdjust, ScaledHalfHeightAdjust);
	// カプセルが縮んで中心が下がった分、カメラを持ち上げて一瞬で落ちないようにする (あとは Tick でゆっくり下げる)
	CameraZ += ScaledHalfHeightAdjust;
	Camera->SetRelativeLocation(FVector(0.f, 0.f, CameraZ));
}

void AJIPCharacter::OnEndCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust)
{
	Super::OnEndCrouch(HalfHeightAdjust, ScaledHalfHeightAdjust);
	CameraZ -= ScaledHalfHeightAdjust;
	Camera->SetRelativeLocation(FVector(0.f, 0.f, CameraZ));
}

void AJIPCharacter::SetCrouchHeld(bool bHeld)
{
	if (bHeld && !bIsCrouched) { Crouch(); }
	else if (!bHeld && bIsCrouched) { UnCrouch(); }
}

void AJIPCharacter::UpdateAim()
{
	AJIPCardField* Field = GetField();
	const AJIPGameMode* GM = GetGM();
	if (!Field || !GM || GM->GetPhase() != EJIPPhase::Playing)
	{
		AimedCard = INDEX_NONE;
		if (Field) { Field->SetHighlighted(INDEX_NONE); }
		return;
	}

	const float R = Reach * GM->GetBuffs().PickRange;
	const FVector O = GetViewLocation();
	const FVector D = GetViewDirection();
	int32 Card = Field->FindAimedCard(O, D, R, 4.5f);
	if (Card != INDEX_NONE)
	{
		// 塊の向こう側のカードは拾えない
		FVector Hit;
		if (Field->TraceSurface(O, D, R, Hit))
		{
			const double CardT = FVector::DotProduct(Field->GetLiveCardLocation(Card) - O, D);
			if (CardT > FVector::Dist(O, Hit) + 6.0) { Card = INDEX_NONE; }
		}
	}
	AimedCard = Card;
	Field->SetHighlighted(AimedCard);
}

// ============================================================================
// 操作
// ============================================================================
void AJIPCharacter::UseHeld(float DeltaSeconds, bool bJustPressed)
{
	const AJIPGameMode* GM = GetGM();
	if (!GM || GM->GetPhase() != EJIPPhase::Playing) { return; }
	switch (HotbarSlot)
	{
	case SlotThrow:
	{
		// 押した瞬間に1枚。押し続けると少し間をあけて続けて投げる
		const double Now = GetWorld()->GetTimeSeconds();
		if (bJustPressed || Now - LastThrowTime > 0.22)
		{
			LastThrowTime = Now;
			ThrowStackCard();
		}
		break;
	}
	case SlotBlower:
		Blow(DeltaSeconds);
		break;
	case SlotVacuum:
		Vacuum(DeltaSeconds);
		break;
	case SlotBuild:
		if (bJustPressed) { PlaceMachine(); }
		break;
	default:
		break; // コウモリは持っているだけで効く
	}
}

void AJIPCharacter::Blow(float DeltaSeconds)
{
	AJIPCardField* Field = GetField();
	const AJIPGameMode* GM = GetGM();
	if (!Field || !GM || GM->GetSkills().BlowerLevel() <= 0) { return; }

	FVector Hit;
	if (Field->TraceSurface(GetViewLocation(), GetViewDirection(), Reach, Hit))
	{
		// 吹き飛ばす速さ・範囲はカードブロワーのレベルで決まる (Lv2 = 以前の素手で掘る速さ)
		const float Speed = GM->GetBuffs().DigSpeed * GM->GetSkills().DigSpeedPassive() * GM->GetSkills().BlowerPower();
		Field->DigAt(Hit, GetViewDirection(), DeltaSeconds, Speed, GM->GetSkills().BlowerRadius() * GM->GetBuffs().ToolRange, true);
		GetGM()->MissionEvent(EMissionKind::UseBlower, 0, FMath::RoundToInt(DeltaSeconds * 1000.f));   // ミッション: 吹き飛ばした時間 (ミリ秒)
		// ブロアーは風の音だけ鳴らす (カードがガサッと飛ぶ音は鳴らさない)
		LastDigTime = GetWorld()->GetTimeSeconds();
	}
	// 風の音 (当たる所が無くても鳴る。短い音を重ねて途切れなく)
	const double Now = GetWorld()->GetTimeSeconds();
	if (Now - LastBlowSoundTime > 0.2)
	{
		LastBlowSoundTime = Now;
		JIPAudio::Play(this, EJIPSound::Blower, 0.32f, FMath::FRandRange(0.97f, 1.03f) * (0.9f + 0.05f * static_cast<float>(GM->GetSkills().BlowerLevel())));
	}
}

void AJIPCharacter::Vacuum(float DeltaSeconds)
{
	AJIPCardField* Field = GetField();
	AJIPGameMode* GM = GetGM();
	if (!Field || !GM || !GM->GetSkills().Has(jip::ESkill::Vacuum)) { return; }
	const double Now = GetWorld()->GetTimeSeconds();

	// 所持 (箱) がいっぱいなら吸えない
	const int32 Room = GM->GetVacuumRoom();
	if (Room <= 0)
	{
		if (Now - LastVacuumFullTime > 2.0)
		{
			LastVacuumFullTime = Now;
			JIPAudio::Play(this, EJIPSound::Error, 0.35f);
			GM->AddToast(jip::IsJapanese() ? TEXT("箱がいっぱいで吸い込めない。ディスカードトレイで降ろそう [Q]")
				: TEXT("Your box is full. Drop cards at the Discard Tray [Q]."), FLinearColor(1.f, 0.6f, 0.4f), 2.5f);
		}
		return;
	}

	// 照準が当たった所の周りを吸う (何にも当たらなければ、飛んでいるカードだけ吸い続ける)
	const FVector Dir = GetViewDirection();
	FVector Hit;
	const bool bHit = Field->TraceSurface(GetViewLocation(), Dir, Reach, Hit);
	if (!bHit) { Hit = GetViewLocation() + Dir * Reach; }
	const FVector Nozzle = VacuumNozzle->GetComponentLocation() + Dir * 4.f;
	TArray<jip::Card> Sucked;
	Field->VacuumAt(Hit, Nozzle, DeltaSeconds, VacuumRate * GM->GetSkills().VacuumRateMul(), VacuumRadius * GM->GetSkills().VacuumRadiusMul() * GM->GetBuffs().ToolRange, Room, Sucked);
	if (Sucked.Num() > 0) { GM->AddVacuumedCards(Sucked); }
	if (bHit) { LastDigTime = Now; }

	// モーターの音 (短い音を重ねて途切れなく)
	if (Now - LastVacuumSoundTime > 0.2)
	{
		LastVacuumSoundTime = Now;
		JIPAudio::Play(this, EJIPSound::Vacuum, 0.34f, FMath::FRandRange(0.98f, 1.02f));
	}
}

void AJIPCharacter::ThrowStackCard()
{
	AJIPCardField* Field = GetField();
	AJIPGameMode* GM = GetGM();
	if (!Field || !GM) { return; }
	jip::Card Card;
	if (!GM->TakeCardToThrow(Card))
	{
		JIPAudio::Play(this, EJIPSound::Error, 0.35f);
		return;
	}
	// 右手から、カードを水平に寝かせて回転させながら投げる (フリスビーのように滑空する)
	// 手は照準より右下にあるので、真っすぐ視線の向きに投げると、照準より下に飛んで見える。
	// 視線の先 (約4.5m) の点に向けて投げて、照準の位置を通るようにする
	const FVector ViewDir = GetViewDirection();
	const FVector Up = Camera->GetUpVector();
	const FVector Hand = GetRightHandLocation();
	const FVector AimPoint = GetViewLocation() + ViewDir * 450.f;
	const FVector Dir = (AimPoint - Hand).GetSafeNormal();
	const FVector Pos = Hand + Dir * 10.f;
	const FVector Vel = Dir * ThrowSpeed + FVector(0.f, 0.f, 25.f) + GetVelocity() * 0.5f;
	const FQuat Rot = FRotationMatrix::MakeFromZX(Up, Dir).ToQuat(); // 表を上、長い辺を進む向きに
	const FVector Spin = Up * ThrowSpin * FMath::FRandRange(0.9f, 1.1f);
	Field->ThrowCard(Card, Pos, Vel, Rot, Spin);
	JIPAudio::Play(this, EJIPSound::Throw, 0.55f, FMath::FRandRange(0.92f, 1.08f));
}

void AJIPCharacter::PickAimed()
{
	AJIPGameMode* GM = GetGM();
	if (GM && AimedCard != INDEX_NONE)
	{
		GM->TryPickCard(AimedCard);
		AimedCard = INDEX_NONE;
	}
}

void AJIPCharacter::FlipAimed()
{
	if (AimedCard != INDEX_NONE) { JIPAudio::Play(this, EJIPSound::Flip, 0.7f, FMath::FRandRange(0.92f, 1.08f)); }
	if (AJIPCardField* Field = GetField())
	{
		Field->FlipLiveCard(AimedCard);
	}
}

void AJIPCharacter::SelectHotbar(int32 Slot)
{
	Slot = FMath::Clamp(Slot, 0, HotbarSlots - 1);
	if (!IsHotbarSlotAvailable(Slot)) { return; } // まだ開放していない道具
	if (Slot == SlotBuild && HotbarSlot == SlotBuild) { CycleBuildChoice(); return; } // 建設中にもう一度 5 を押すと、置く装置が切り替わる
	HotbarSlot = Slot;
	UpdateLeftHandVisibility();
}

// コウモリのぬいぐるみを使っているか。The Seer があれば、ほかの道具を持っていても使える
bool AJIPCharacter::IsBatActive() const
{
	if (HotbarSlot == SlotBat) { return true; }
	const AJIPGameMode* GM = GetGM();
	return GM && GM->GetBuffs().BatAlways && GM->GetSkills().Has(jip::ESkill::BatPlush) && HotbarSlot != SlotBuild;
}

void AJIPCharacter::UpdateLeftHandVisibility()
{
	const bool bBatActive = IsBatActive();
	LeftHand->SetVisibility(bBatActive, true);
	// ほかの道具と一緒に持つときは、少し上・左にずらして、重ならないようにする
	const bool bCompanion = bBatActive && HotbarSlot != SlotBat;
	LeftHand->SetRelativeLocation(bCompanion ? FVector(44.f, -37.f, -9.f) : FVector(42.f, -24.f, -21.f));
	BlowerRoot->SetVisibility(HotbarSlot == SlotBlower, true);
	VacuumRoot->SetVisibility(HotbarSlot == SlotVacuum, true);
}

bool AJIPCharacter::GetBuildChoice(jip::EMachine& Out) const
{
	const AJIPGameMode* GM = GetGM();
	if (!GM) { return false; }
	const TArray<jip::EMachine> List = GM->GetBuildableMachines();
	if (List.Num() == 0) { return false; }
	Out = List[((BuildChoice % List.Num()) + List.Num()) % List.Num()];
	return true;
}

void AJIPCharacter::CycleBuildChoice()
{
	const AJIPGameMode* GM = GetGM();
	if (!GM || HotbarSlot != SlotBuild) { return; }
	const int32 N = GM->GetBuildableMachines().Num();
	if (N > 0) { BuildChoice = (BuildChoice + 1) % N; bYawLocked = false; JIPAudio::Play(this, EJIPSound::UIMove, 0.5f); }
}

// 照準の線に一番近い装置 (装置の上を通る線は床には当たらず奥の床に当たるので、中心との距離で選ぶ)。建設中でなくても調べる
void AJIPCharacter::UpdateAimedMachine()
{
	AimedMachine = nullptr;
	bAimedTray = false;
	const AJIPGameMode* GM = GetGM();
	if (!GM || GM->GetPhase() != EJIPPhase::Playing) { return; }
	const FVector O = GetViewLocation();
	const FVector D = GetViewDirection();
	float BestD = TNumericLimits<float>::Max();
	for (AJIPMachine* M : GM->GetMachines())
	{
		if (!M) { continue; }
		const bool bBelt = M->GetKind() == jip::EMachine::Conveyor;
		// コンベアは手前の端が原点なので、真ん中を狙う
		const AJIPConveyor* Belt = Cast<AJIPConveyor>(M);
		const FVector C = M->GetActorLocation() + FVector(0.f, 0.f, bBelt ? 10.f : 40.f)
			+ (Belt ? M->GetActorForwardVector() * (Belt->GetLengthCm() * 0.5f) : FVector::ZeroVector);
		const float T = static_cast<float>(FVector::DotProduct(C - O, D));
		if (T < 0.f || T > Reach * 2.5f) { continue; }
		const float Off = static_cast<float>(FVector::Dist(O + D * T, C));
		const float Limit = bBelt ? 60.f : FMath::Min(M->GetFootprint(), 90.f);
		if (Off < Limit && Off < BestD) { BestD = Off; AimedMachine = M; }
	}
	if (AimedMachine)
	{
		GetGM()->ShowHint(4, TEXT("Aimed at a machine: G toggles power, V removes it, Q takes out what is inside."), TEXT("装置に照準を向けているとき: G で電源の ON/OFF、V で撤去、Q で中身を取り出す。"));
	}
	// 納品ボックス: 台の中心を狙っているか (装置のほうが近ければそちらを優先)
	if (!AimedMachine && GM->GetTray())
	{
		const FVector C = GM->GetTray()->GetActorLocation() + FVector(0.f, 0.f, 60.f);
		const float T = static_cast<float>(FVector::DotProduct(C - O, D));
		if (T > 0.f && T < Reach * 2.5f && FVector::Dist(O + D * T, C) < 100.f) { bAimedTray = true; }
	}
}

// 範囲の輪: 回収機を置くとき・回収機に照準を向けたとき = 回収範囲 (水色)、発電機に照準を向けたとき = 電力範囲 (黄)
void AJIPCharacter::UpdateRangeRing()
{
	AJIPGameMode* GM = GetGM();
	if (!GM) { return; }
	jip::EMachine Kind;
	if (HotbarSlot == SlotBuild && bHasBuildLoc && GetBuildChoice(Kind) && Kind == jip::EMachine::Collector)
	{
		GM->ShowRangeRing(BuildLoc + FVector(0.f, 0.f, 1.f), jip::CollectorRadiusCm(GM->GetSkills().Level(jip::ESkill::CollectorRange)), false);
		return;
	}
	if (HotbarSlot == SlotBuild && bHasBuildLoc && GetBuildChoice(Kind) && Kind == jip::EMachine::Generator)
	{
		GM->ShowRangeRing(BuildLoc + FVector(0.f, 0.f, 1.f), jip::PowerRadiusCm, true);   // 電力の届く範囲 (黄)
		return;
	}
	if (HotbarSlot == SlotBuild && bHasBuildLoc && GetBuildChoice(Kind) && Kind == jip::EMachine::DroneBase)
	{
		GM->ShowRangeRing(BuildLoc + FVector(0.f, 0.f, 1.f), jip::DroneRangeCm(GM->GetSkills().Level(jip::ESkill::DroneRange)), false);
		return;
	}
	if (const AJIPDroneBase* Base = Cast<AJIPDroneBase>(AimedMachine))
	{
		GM->ShowRangeRing(Base->GetActorLocation() + FVector(0.f, 0.f, 1.f), Base->GetRangeCm(), false);
		return;
	}
	if (const AJIPCollector* Col = Cast<AJIPCollector>(AimedMachine))
	{
		GM->ShowRangeRing(Col->GetActorLocation() + FVector(0.f, 0.f, 1.f), Col->GetRangeCm(), false);
		return;
	}
	if (AimedMachine && AimedMachine->IsGenerator())
	{
		GM->ShowRangeRing(AimedMachine->GetActorLocation() + FVector(0.f, 0.f, 1.f), jip::PowerRadiusCm, true);
		return;
	}
	GM->HideRangeRing();
}

void AJIPCharacter::UpdateBuildPreview()
{
	AJIPGameMode* GM = GetGM();
	AJIPCardField* Field = GetField();
	jip::EMachine Kind;
	if (!GM || !Field || HotbarSlot != SlotBuild || GM->GetPhase() != EJIPPhase::Playing || !GetBuildChoice(Kind))
	{
		if (GM) { GM->HideBuildGhost(); }
		bBuildLocValid = false;
		bHasBuildLoc = false;
		bYawLocked = false;
		return;
	}
	FVector Hit;
	const FVector O = GetViewLocation();
	const FVector D = GetViewDirection();
	if (!Field->TraceSurface(O, D, Reach * 1.6f, Hit))
	{
		GM->HideBuildGhost();
		bBuildLocValid = false;
		bHasBuildLoc = false;
		return;
	}
	BuildLoc = FVector(Hit.X, Hit.Y, Field->GetGroundHeight(static_cast<float>(Hit.X), static_cast<float>(Hit.Y)));
	// 装置の正面がこちらを向く。コンベアだけは、見ている向きへのびる
	BuildYaw = bYawLocked ? LockedYaw : GetControlRotation().Yaw + (Kind == jip::EMachine::Conveyor ? 0.f : 180.f);
	bBuildNoPower = Kind != jip::EMachine::Generator && Kind != jip::EMachine::Conveyor && !GM->IsInPowerRange(BuildLoc);
	bHasBuildLoc = true;
	// 地上のカードを数える確認は少し重いので、1秒に20回まで
	const double Now = GetWorld()->GetTimeSeconds();
	if (Now - LastBuildCheck > 0.05)
	{
		LastBuildCheck = Now;
		BuildReason.Reset();
		bBuildLocValid = GM->CanBuildAt(Kind, BuildLoc, BuildYaw, BuildReason, GetConveyorLengthCm());
	}
	GM->ShowBuildGhost(Kind, BuildLoc, BuildYaw, bBuildLocValid, GetConveyorLengthCm());
}

void AJIPCharacter::PlaceMachine()
{
	AJIPGameMode* GM = GetGM();
	jip::EMachine Kind;
	if (!GM || !GetBuildChoice(Kind)) { return; }
	if (!bHasBuildLoc)
	{
		JIPAudio::Play(this, EJIPSound::Error, 0.5f);
		return;
	}
	GM->TryBuildMachine(Kind, BuildLoc, BuildYaw, GetConveyorLengthCm());   // 置けなければ理由をトーストで出す
	LastBuildCheck = -10.0;
}

void AJIPCharacter::ToggleAimedMachine()
{
	AJIPGameMode* GM = GetGM();
	if (GM && AimedMachine) { GM->ToggleMachineEnabled(AimedMachine); }
}

void AJIPCharacter::CycleConveyorLength()
{
	jip::EMachine Kind;
	if (HotbarSlot != SlotBuild || !GetBuildChoice(Kind) || Kind != jip::EMachine::Conveyor) { return; }
	BuildConveyorThirds = BuildConveyorThirds % 3 + 1;
	LastBuildCheck = -10.0;
	JIPAudio::Play(this, EJIPSound::UIMove, 0.5f);
}

void AJIPCharacter::RotateBuildBy(float DeltaDegrees)
{
	if (HotbarSlot != SlotBuild || FMath::IsNearlyZero(DeltaDegrees)) { return; }
	if (!bYawLocked) { bYawLocked = true; LockedYaw = BuildYaw; }
	LockedYaw = FRotator::NormalizeAxis(LockedYaw + DeltaDegrees);
	BuildYaw = LockedYaw;
	LastBuildCheck = -10.0;
}

void AJIPCharacter::DemolishAimed()
{
	AJIPGameMode* GM = GetGM();
	if (!GM || HotbarSlot != SlotBuild || !AimedMachine) { return; }
	GM->TryDemolish(AimedMachine);
	AimedMachine = nullptr;
}

void AJIPCharacter::CycleHotbar(int32 Delta)
{
	// 開放済みの枠だけを順にまわる
	for (int32 Step = 1; Step <= HotbarSlots; ++Step)
	{
		const int32 Slot = ((HotbarSlot + Delta * Step) % HotbarSlots + HotbarSlots) % HotbarSlots;
		if (IsHotbarSlotAvailable(Slot)) { SelectHotbar(Slot); return; }
	}
}

// ============================================================================
// コウモリのぬいぐるみ (ジョーカー探知)
// ============================================================================
void AJIPCharacter::UpdateBat(float DeltaSeconds)
{
	float Target = 0.f;
	AJIPCardField* Field = GetField();
	const AJIPGameMode* GM = GetGM();
	FQuat EarTarget = FQuat::Identity;
	if (IsBatActive() && Field)
	{
		FVector Pos;
		float Dist = 0.f;
		const float Range = GM ? GM->GetSkills().BatRange() : BatRange;
		if (Field->FindNearestJoker(BatBody->GetComponentLocation(), Range, Pos, Dist))
		{
			Target = 1.f - Dist / Range;
			// コウモリの耳 (スキル): 耳がいちばん近いジョーカーの方 (地中なら下向き) を向く
			if (GM && GM->GetSkills().Has(jip::ESkill::BatEars))
			{
				const FVector WorldDir = (Pos - BatBody->GetComponentLocation()).GetSafeNormal();
				const FVector LocalDir = LeftHand->GetComponentTransform().InverseTransformVectorNoScale(WorldDir);
				EarTarget = FQuat::FindBetweenNormals(FVector::UpVector, LocalDir);
			}
		}
	}
	// 耳スキルを持っているときだけ耳を動かす (持っていないときは毎フレーム触らない)
	if (GM && GM->GetSkills().Has(jip::ESkill::BatEars))
	{
		EarQuat = FQuat::Slerp(EarQuat, EarTarget, FMath::Clamp(DeltaSeconds * 8.f, 0.f, 1.f)).GetNormalized();
		BatEarL->SetRelativeRotation(EarQuat);
		BatEarR->SetRelativeRotation(EarQuat);
	}
	BatSignal = FMath::FInterpTo(BatSignal, Target, DeltaSeconds, 6.f);

	// 近いほど強く・速く点滅する。距離の数字は出さない
	BatPhase += DeltaSeconds * (1.2f + 9.f * BatSignal);
	const float Blink = 0.5f + 0.5f * FMath::Sin(BatPhase * 2.f * PI);
	const float Intensity = BatSignal > 0.01f ? BatSignal * (0.35f + 0.65f * Blink) : 0.f;
	if (EyeMaterial)
	{
		EyeMaterial->SetVectorParameterValue(TEXT("Emissive"), FLinearColor(40.f, 5.f, 1.5f) * Intensity);
	}
	BatGlow->SetIntensity(4.f * Intensity);
}

// ============================================================================
// 右手のカード
// ============================================================================
void AJIPCharacter::UpdateHands()
{
	const AJIPGameMode* GM = GetGM();
	AJIPCardField* Field = GetField();
	if (!GM || !Field) { return; }

	if (!bHandMeshReady && Field->GetCardMesh())
	{
		HandCards->SetStaticMesh(Field->GetCardMesh());
		HandCards->SetMaterial(0, Field->GetCardMaterial());
		bHandMeshReady = true;
		HandHash = 0xFFFFFFFFu;
	}
	if (!bHandMeshReady) { return; }

	const std::vector<jip::Card>& Cards = GM->GetStack().Cards();
	uint32 Hash = static_cast<uint32>(Cards.size()) * 2654435761u;
	for (const jip::Card& C : Cards)
	{
		Hash = HashCombineFast(Hash, (static_cast<uint32>(C.Kind) << 24) | (static_cast<uint32>(C.Suit) << 16) | (static_cast<uint32>(C.Rank) << 8) | C.Back);
		Hash = HashCombineFast(Hash, C.Condition);
	}
	if (Hash == HandHash) { return; }
	HandHash = Hash;

	HandCards->ClearInstances();
	// カメラ空間で: カードの X(幅) -> 左, Y(長さ) -> 上, Z(表) -> 手前
	const FQuat Base(FMatrix(FVector(0.f, -1.f, 0.f), FVector(0.f, 0.f, 1.f), FVector(-1.f, 0.f, 0.f), FVector::ZeroVector));
	const int32 N = static_cast<int32>(Cards.size());
	for (int32 K = 0; K < N; ++K)
	{
		const float Off = static_cast<float>(K) - 0.5f * static_cast<float>(N - 1);
		const FQuat Fan(FVector(1.f, 0.f, 0.f), FMath::DegreesToRadians(Off * 7.f));
		const FVector Loc(31.f - 0.06f * static_cast<float>(K), 15.f + Off * 1.9f, -14.5f - FMath::Abs(Off) * 0.3f);
		const int32 Inst = HandCards->AddInstance(FTransform(Fan * Base, Loc), false);
		const float Data[4] = {
			static_cast<float>(jip::AtlasFrontIndex(Cards[K])),
			static_cast<float>(jip::AtlasBackIndex(Cards[K])),
			Cards[K].Condition == 0 ? 1.f : (Cards[K].Condition == 1 ? 0.35f : 0.f),
			0.f,
		};
		HandCards->SetCustomData(Inst, TArrayView<const float>(Data, 4), false);
	}
	HandCards->MarkRenderStateDirty();
}
