#include "Game/JIPCharacter.h"

#include "Camera/CameraComponent.h"
#include "Camera/CameraTypes.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Cards/JIPCardField.h"
#include "Game/JIPBlowFx.h"
#include "Components/CapsuleComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "CollisionQueryParams.h"
#include "Engine/HitResult.h"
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
	const FVector BatMount(46., -25., -9.);
	const FVector BatSense(42., -24., -21.);   // 探知の起点 (カメラから)。見た目の持ち位置を変えても、探知の範囲は変えない
	const FVector BatSenseCompanion(44., -37., -9.);   // ほかの道具を持っているときの探知の起点
	const FVector BatFly(56., -37., -6.);              // The Seer: 横を飛ぶときの真ん中の位置
	const FVector BatShoulder(-1.5, 3.9, 0.3);         // 大きな羽の付け根 (右)
	const FVector BlowerMount(40., -25., -21.);
	const FRotator BlowerAngle(-6., 10., 0.);
	const FVector VacuumMount(30., -18., -15.);
	const FRotator VacuumAngle = (FVector(200., 0., 0.) - VacuumMount).Rotation();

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
		C->LightingChannels.bChannel1 = true;   // 手元の明かり (HandLight) も受ける
		return C;
	}

	// Blender で作ったモデル (Tools/models)
	UStaticMesh* FindModel(const TCHAR* Model, const TCHAR* Part)
	{
		const FString Asset = FString::Printf(TEXT("SM_%s_%s"), Model, Part);
		const ConstructorHelpers::FObjectFinder<UStaticMesh> Finder(*FString::Printf(TEXT("/Game/JokerInThePack/Models/%s/%s.%s"), Model, *Asset, *Asset));
		return Finder.Object;
	}

	constexpr float BlowerScale = 0.62f;     // 画面に収まる大きさ。筒の先は BlowerRoot から 52cm のまま
	const FVector VacuumTip(45., 0., 0.);   // T字の吸い込み口の中心 (VacuumRoot から)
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

	// 左手: カードブロワー (スキルツリーで開放)
	BlowerRoot = CreateDefaultSubobject<USceneComponent>(TEXT("BlowerRoot"));
	BlowerRoot->SetupAttachment(Camera);
	BlowerRoot->SetRelativeLocationAndRotation(BlowerMount, BlowerAngle);
	BlowerBody = MakePart(this, TEXT("BlowerBody"), BlowerRoot, FindModel(TEXT("Blower"), TEXT("Body")), FVector(52.f * (1.f - BlowerScale), 0.f, 0.f), FVector(BlowerScale));

	BlowFx = CreateDefaultSubobject<UJIPBlowFx>(TEXT("BlowFx"));
	BlowFx->SetupAttachment(GetCapsuleComponent());

	// 左手: 業務用掃除機 (まっすぐな管 + 先端のT字の吸い込み口)
	// 管は画面中央 (クロスヘア) の先 2m ほどを向くように、取り付け位置から角度を決める
	VacuumRoot = CreateDefaultSubobject<USceneComponent>(TEXT("VacuumRoot"));
	VacuumRoot->SetupAttachment(Camera);
	VacuumRoot->SetRelativeLocationAndRotation(VacuumMount, VacuumAngle);
	VacuumBody = MakePart(this, TEXT("VacuumBody"), VacuumRoot, FindModel(TEXT("Vacuum"), TEXT("Body")), FVector::ZeroVector, FVector::OneVector);

	// 左手: コウモリのぬいぐるみ
	LeftHand = CreateDefaultSubobject<USceneComponent>(TEXT("LeftHand"));
	LeftHand->SetupAttachment(Camera);
	LeftHand->SetRelativeLocation(BatMount);
	LeftHand->SetRelativeScale3D(FVector(0.95f));
	LeftHand->SetRelativeRotation(FRotator(0.f, 160.f, 0.f));

	auto Bat = [this](const TCHAR* Name, USceneComponent* Parent, const TCHAR* Part, const FVector& Loc)
	{
		return MakePart(this, Name, Parent, FindModel(TEXT("Bat"), Part), Loc, FVector::OneVector);
	};
	BatBody = Bat(TEXT("BatBody"), LeftHand, TEXT("Body"), FVector::ZeroVector);
	BatEarL = Bat(TEXT("BatEarL"), LeftHand, TEXT("EarL"), FVector(0.f, -2.75f, 3.3f));
	BatEarR = Bat(TEXT("BatEarR"), LeftHand, TEXT("EarR"), FVector(0.f, 2.75f, 3.3f));
	BatEyes = Bat(TEXT("BatEyes"), LeftHand, TEXT("Eyes"), FVector::ZeroVector);
	BatWings = Bat(TEXT("BatWings"), LeftHand, TEXT("Wings"), FVector::ZeroVector);
	// The Seer を取ると、この大きな羽に替わって飛ぶ (Tools/models/batwings.py)
	BatWingL = MakePart(this, TEXT("BatWingL"), LeftHand, FindModel(TEXT("BatWings"), TEXT("L")), FVector(BatShoulder.X, -BatShoulder.Y, BatShoulder.Z), FVector::OneVector);
	BatWingR = MakePart(this, TEXT("BatWingR"), LeftHand, FindModel(TEXT("BatWings"), TEXT("R")), BatShoulder, FVector::OneVector);
	// 光の輪: 目の前に 2 つ、体の後ろに大きいのを 1 つ (M_FxHalo)
	static ConstructorHelpers::FObjectFinder<UStaticMesh> HaloQuad(TEXT("/Game/JokerInThePack/Models/Fx/SM_Fx_Quad.SM_Fx_Quad"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> HaloMat(TEXT("/Game/JokerInThePack/Materials/M_FxHalo.M_FxHalo"));
	for (int32 I = 0; I < 3; ++I)
	{
		BatHalo[I] = MakePart(this, *FString::Printf(TEXT("BatHalo%d"), I), LeftHand, HaloQuad.Object, FVector::ZeroVector, FVector::OneVector);
		BatHalo[I]->SetMaterial(0, HaloMat.Object);
		BatHalo[I]->SetUsingAbsoluteRotation(true);
	}
	// 下から支える、革手袋と長袖の左手 (Tools/models/hand.py)
	BatHand = MakePart(this, TEXT("BatHand"), LeftHand, FindModel(TEXT("Hand"), TEXT("Body")), FVector::ZeroVector, FVector::OneVector);

	// 手に持つ物だけを照らす明かり (部屋やカードは照らさない)。カメラのすぐ前は暗く、形が見えないため
	HandLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("HandLight"));
	HandLight->SetupAttachment(Camera);
	HandLight->SetRelativeLocation(FVector(12.f, 8.f, 22.f));
	HandLight->SetIntensityUnits(ELightUnits::Candelas);
	HandLight->SetIntensity(16.f);
	HandLight->SetLightColor(FLinearColor(1.f, 0.9f, 0.76f));
	HandLight->SetAttenuationRadius(160.f);
	HandLight->SetSourceRadius(6.f);
	HandLight->SetCastShadows(false);
	HandLight->SetVolumetricScatteringIntensity(0.f);   // 部屋の霧と透明な物は照らさない
	HandLight->SetAffectTranslucentLighting(false);
	HandLight->LightingChannels.bChannel0 = false;
	HandLight->LightingChannels.bChannel1 = true;

	BatGlow = CreateDefaultSubobject<UPointLightComponent>(TEXT("BatGlow"));
	BatGlow->SetupAttachment(LeftHand);
	BatGlow->SetRelativeLocation(FVector(7.f, 0.f, 1.5f));
	BatGlow->SetIntensityUnits(ELightUnits::Candelas);
	BatGlow->SetIntensity(0.f);
	BatGlow->SetLightColor(FLinearColor(1.f, 0.5f, 0.15f));
	BatGlow->SetAttenuationRadius(120.f);
	BatGlow->SetCastShadows(false);
}

void AJIPCharacter::BeginPlay()
{
	Super::BeginPlay();
	HandCards->SetNumCustomDataFloats(4);
	SetupBatMaterials();
	bDisableToolMotion = JIPLaunch::IsAutoTest() && !FParse::Param(JIPLaunch::DebugArgs(), TEXT("JIPToolShots"));
	PreviousView = GetControlRotation();
	SelectHotbar(0);
}

void AJIPCharacter::SetupBatMaterials()
{
	WingMaterial = BatWingL->CreateDynamicMaterialInstance(0);
	BatWingR->SetMaterial(0, WingMaterial);
	for (int32 I = 0; I < 3; ++I) { HaloMaterial[I] = BatHalo[I]->CreateDynamicMaterialInstance(0); }
	EyeMaterial = BatEyes->CreateDynamicMaterialInstance(0);   // 刺しゅうの目。琥珀色の所が光る (M_Plush の Glow)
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
	return (HotbarSlot == SlotBlower || HotbarSlot == SlotVacuum) && GetWorld() && GetWorld()->GetTimeSeconds() - LastDigTime < 0.15;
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
	}
	// 床のカードや山の段差を上り下りすると、体は1フレームで数cm跳ねる。視点はその差を残して、なめらかに追いつかせる
	{
		const UCharacterMovementComponent* Move = GetCharacterMovement();
		const bool bOnGround = Move && Move->IsMovingOnGround();
		const double Z = GetActorLocation().Z;
		if (bOnGround && bLastOnGround)
		{
			const float Dz = static_cast<float>(Z - LastGroundZ);
			if (FMath::Abs(Dz) > 0.3f && FMath::Abs(Dz) < 40.f) { StepOffsetZ = FMath::Clamp(StepOffsetZ - Dz, -24.f, 24.f); }
		}
		else { StepOffsetZ = 0.f; }
		LastGroundZ = Z;
		bLastOnGround = bOnGround;
		StepOffsetZ = FMath::FInterpTo(StepOffsetZ, 0.f, DeltaSeconds, 12.f);
		if (FMath::Abs(StepOffsetZ) < 0.01f) { StepOffsetZ = 0.f; }
	}
	Camera->SetRelativeLocation(FVector(0.f, 0.f, CameraZ + StepOffsetZ));

	// 開放していない枠を持っていたら素手に戻す (ランのやり直しなど)。スコップを買ったら見た目も変える
	if (!IsHotbarSlotAvailable(HotbarSlot)) { SelectHotbar(SlotThrow); }
	UpdateLeftHandVisibility();

	UpdateMovement(DeltaSeconds);
	UpdateFootsteps(DeltaSeconds);
	UpdateAim();
	UpdateAimedMachine(false);
	UpdateBuildPreview();
	UpdateRangeRing();
	UpdateBat(DeltaSeconds);
	UpdateToolMotion(DeltaSeconds);
	UpdateBatFlight(DeltaSeconds);
	UpdateBatHalo(BatShine);   // 位置が決まってから重ねる
	UpdateBlowFx(DeltaSeconds);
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
	LastGroundZ = GetActorLocation().Z;   // しゃがみでカプセルが下がった分は、段差として数えない
	Camera->SetRelativeLocation(FVector(0.f, 0.f, CameraZ + StepOffsetZ));
}

void AJIPCharacter::OnEndCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust)
{
	Super::OnEndCrouch(HalfHeightAdjust, ScaledHalfHeightAdjust);
	CameraZ -= ScaledHalfHeightAdjust;
	LastGroundZ = GetActorLocation().Z;
	Camera->SetRelativeLocation(FVector(0.f, 0.f, CameraZ + StepOffsetZ));
}

void AJIPCharacter::SetCrouchHeld(bool bHeld)
{
	if (bHeld && !bIsCrouched) { Crouch(); }
	else if (!bHeld && bIsCrouched) { UnCrouch(); }
}

void AJIPCharacter::UpdateAim()
{
	AimedScreen = INDEX_NONE;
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
	// カメラの回転が反映される前でも、入力後の視線で判定する。
	const FVector D = GetViewRotation().Vector();
	AimedScreen = GM->GetJokerScreenInView(O, D);
	float PickDistance = R;
	if (AimedScreen != INDEX_NONE && !IsBuildSelected())
	{
		// 拡大用の判定箱は天板より大きい。札の交差判定は実際の筐体まで。
		FHitResult Hit;
		if (GetWorld()->LineTraceSingleByChannel(Hit, O, O + D * R, ECC_Visibility, FCollisionQueryParams(NAME_None, false, this)))
		{
			PickDistance = Hit.Distance;
		}
	}
	int32 Card = Field->FindAimedCard(O, D, PickDistance, 4.5f);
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
	if (Card != INDEX_NONE && !IsBuildSelected()) { AimedScreen = INDEX_NONE; }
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
	bBlowHit = Field->TraceSurface(GetViewLocation(), GetViewDirection(), Reach, Hit);
	if (bBlowHit)
	{
		BlowHit = Hit;
		// 吹き飛ばす速さ・範囲はカードブロワーのレベルで決まる (Lv2 = 以前の素手で掘る速さ)
		const float Speed = GM->GetBuffs().DigSpeed * GM->GetSkills().DigSpeedPassive() * GM->GetSkills().BlowerPower();
		Field->DigAt(Hit, GetViewDirection(), DeltaSeconds, Speed, GM->GetSkills().BlowerRadius() * GM->GetBuffs().ToolRange, true);
		// ブロアーは風の音だけ鳴らす (カードがガサッと飛ぶ音は鳴らさない)
	}
	// 風の音 (当たる所が無くても鳴る。短い音を重ねて途切れなく)
	const double Now = GetWorld()->GetTimeSeconds();
	LastDigTime = Now;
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
			GM->AddToast(jip::IsJapanese() ? TEXT("所持が満杯。納品ボックスで売ろう [Q]")
				: TEXT("Full. Sell at the Delivery Box [Q]."), FLinearColor(1.f, 0.6f, 0.4f), 2.5f);
		}
		return;
	}

	// 照準が当たった所の周りを吸う (何にも当たらなければ、飛んでいるカードだけ吸い続ける)
	const FVector Dir = GetViewDirection();
	FVector Hit;
	const bool bHit = Field->TraceSurface(GetViewLocation(), Dir, Reach, Hit);
	if (!bHit) { Hit = GetViewLocation() + Dir * Reach; }
	// 吸引の終点は見た目の揺れを除いた位置
	const FVector Tip = VacuumMount + VacuumAngle.RotateVector(VacuumTip);
	const FVector Nozzle = (bDisableToolMotion ? VacuumRoot->GetComponentTransform().TransformPosition(VacuumTip) : Camera->GetComponentTransform().TransformPosition(Tip)) + Dir * 4.f;
	if (DeltaSeconds > 0.f)
	{
		Field->AimVacuum(Hit, Nozzle, VacuumRate * GM->GetSkills().VacuumRateMul(), VacuumRadius * GM->GetSkills().VacuumRadiusMul() * GM->GetBuffs().ToolRange);
	}
	LastDigTime = Now;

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
	jip::Pack Contents;
	if (!GM->TakeCardToThrow(Card, Contents))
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
	Field->ThrowCard(Card, Pos, Vel, Rot, Spin, Contents);
	JIPAudio::Play(this, EJIPSound::Throw, 0.55f, FMath::FRandRange(0.92f, 1.08f));
}

bool AJIPCharacter::PickAimed()
{
	UpdateAim();
	AJIPGameMode* GM = GetGM();
	if (!GM || AimedCard == INDEX_NONE) { return false; }
	const int32 CardIndex = AimedCard;
	AimedCard = INDEX_NONE;
	return GM->TryPickCard(CardIndex);
}

void AJIPCharacter::FlipAimed()
{
	UpdateAim();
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
	if (Slot != HotbarSlot)
	{
		if (AJIPCardField* Field = GetField()) { Field->ClearHandInput(); }
		LastDigTime = -10.0;
		EndConveyorChain(false);
		CancelMove(false);
	}
	HotbarSlot = Slot;
	if (AJIPGameMode* GM = GetGM()) { GM->ClearNewToolSlot(Slot); }   // 新しく使えるようになった道具を持ったら、ホットバーの光を消す
	UpdateLeftHandVisibility();
}

// コウモリのぬいぐるみを使っているか。The Seer があれば、ほかの道具を持っていても使える
bool AJIPCharacter::IsBatActive() const
{
	if (HotbarSlot == SlotBat) { return true; }
	const AJIPGameMode* GM = GetGM();
	return GM && GM->GetBuffs().BatAlways && GM->GetSkills().Has(jip::ESkill::BatPlush) && HotbarSlot != SlotBuild;
}

// 設定画面では Tick が止まるので、OFF にした時点で姿勢を戻す
void AJIPCharacter::ResetToolMotion()
{
	ToolLag = FVector::ZeroVector;
	BlowKick = 0.f;
	BlowerRoot->SetRelativeLocationAndRotation(BlowerMount, BlowerAngle);
	VacuumRoot->SetRelativeLocationAndRotation(VacuumMount, VacuumAngle);
	UpdateLeftHandVisibility();
}

void AJIPCharacter::UpdateToolMotion(float DeltaSeconds)
{
	const AJIPGameMode* GM = GetGM();
	const bool bPlaying = GM && GM->GetPhase() == EJIPPhase::Playing;
	const bool bBlowing = bPlaying && HotbarSlot == SlotBlower && IsDigging();
	const FRotator View = GetControlRotation();
	const FRotator Turn = (View - PreviousView).GetNormalized();
	PreviousView = View;
	if (!bDisableToolMotion)
	{
		const bool bMotion = !GM || !GM->GetSave() || GM->GetSave()->Options.bScreenShake;
		const FVector Walk = View.UnrotateVector(GetVelocity()) * -0.002;
		const double Rate = 0.008 / FMath::Max(0.001f, DeltaSeconds);
		const FVector Target = (Walk - FVector(0., Turn.Yaw, Turn.Pitch) * Rate).GetClampedToMaxSize(2.);
		ToolLag = bMotion && bPlaying ? FMath::VInterpTo(ToolLag, Target, DeltaSeconds, 11.f) : FVector::ZeroVector;
		const FRotator Tilt(ToolLag.Z, ToolLag.Y, 0.);
		// 吹いている間は、手元へ少し押し戻されるだけ。画面も道具も震わせない (うるさいと言われたのでやめた)
		BlowKick = bMotion ? FMath::FInterpTo(BlowKick, bBlowing ? -1.2f : 0.f, DeltaSeconds, 14.f) : 0.f;
		const FVector Kick(BlowKick, 0.f, 0.f);
		BlowerRoot->SetRelativeLocationAndRotation(BlowerMount + ToolLag + Kick, BlowerAngle + Tilt);
		VacuumRoot->SetRelativeLocationAndRotation(VacuumMount + ToolLag, VacuumAngle + Tilt);
		// 探知を済ませてから、ぬいぐるみの表示だけをずらす
		if (LeftHand->IsVisible())
		{
			LeftHand->SetRelativeLocationAndRotation(LeftHand->GetRelativeLocation() + ToolLag, FRotator(0., 160., 0.) + Tilt);
		}
	}
}

bool AJIPCharacter::IsBatFlying() const
{
	const AJIPGameMode* GM = GetGM();
	return IsBatActive() && GM && GM->GetBuffs().BatAlways;
}

// 目と体のまわりの光の輪。カメラの方を向けて、目は手前に、大きい輪は体の後ろに置く
void AJIPCharacter::UpdateBatHalo(float Intensity)
{
	const bool bOn = Intensity > 0.01f && LeftHand->IsVisible();
	const FVector Eye = GetViewLocation();
	const FTransform& Hand = LeftHand->GetComponentTransform();
	for (int32 I = 0; I < 3; ++I)
	{
		if (BatHalo[I]->IsVisible() != bOn) { BatHalo[I]->SetVisibility(bOn); }
		if (!bOn || !HaloMaterial[I]) { continue; }
		const bool bBack = I == 2;
		const FVector Center = Hand.TransformPosition(bBack ? FVector(0., 0., 0.6) : FVector(4.4, I == 0 ? -2.02 : 2.02, 0.1));
		const FVector ToEye = (Eye - Center).GetSafeNormal();
		BatHalo[I]->SetWorldLocationAndRotation(Center + ToEye * (bBack ? -9.f : 1.6f), ToEye.Rotation());
		const float Size = bBack ? 44.f + 20.f * Intensity : 5.5f + 5.f * Intensity;
		BatHalo[I]->SetWorldScale3D(FVector(1.f, Size, Size));
		HaloMaterial[I]->SetScalarParameterValue(TEXT("Strength"), (bBack ? 28.f : 34.f) * Intensity);
	}
}

// The Seer のコウモリ: 羽ばたきながら、横でゆっくり浮き沈みする (動くのはコウモリだけ。画面は動かさない)
void AJIPCharacter::UpdateBatFlight(float DeltaSeconds)
{
	if (!IsBatFlying()) { return; }
	const AJIPGameMode* GM = GetGM();
	// 近くにジョーカーがいると、少し早く羽ばたく
	BatFlap = FMath::Fmod(BatFlap + DeltaSeconds * (2.1f + 1.6f * BatSignal), 1.f);
	BatHover = FMath::Fmod(BatHover + DeltaSeconds, 200.f * PI);   // 下の速さはどれも 0.01 の倍数なので、ここで戻っても跳ねない
	// 打ち下ろしは速く、持ち上げはゆっくり
	const float Phase = 2.f * PI * BatFlap;
	const float Beat = FMath::Sin(Phase + 0.45f * FMath::Sin(Phase));
	const float Lift = 8.f + 30.f * Beat;
	const float Twist = 12.f * FMath::Cos(Phase);
	BatWingL->SetRelativeRotation(FRotator(Twist, 0.f, Lift));
	BatWingR->SetRelativeRotation(FRotator(Twist, 0.f, -Lift));

	// 設定「道具の揺れ」が OFF なら、羽ばたくだけで位置は動かさない
	if (GM->GetSave() && !GM->GetSave()->Options.bScreenShake) { return; }
	const float T = BatHover;
	const FVector Float(0.9f * FMath::Sin(T * 0.83f), 1.5f * FMath::Sin(T * 1.07f), 1.7f * FMath::Sin(T * 1.9f) - 0.45f * Beat);
	const FRotator Sway(3.f * FMath::Sin(T * 1.31f), 9.f * FMath::Sin(T * 0.71f), 5.f * FMath::Sin(T * 1.07f + 0.6f));
	LeftHand->AddRelativeLocation(Float);
	LeftHand->AddRelativeRotation(Sway);
}

// ブロアーの風の見た目 (画面に描くのではなく、空間の中に出す)
void AJIPCharacter::UpdateBlowFx(float DeltaSeconds)
{
	const AJIPGameMode* GM = GetGM();
	UJIPBlowFx::FState State;
	State.bBlowing = GM && GM->GetPhase() == EJIPPhase::Playing && HotbarSlot == SlotBlower && IsDigging();
	State.Tip = BlowerRoot->GetComponentTransform().TransformPosition(FVector(52., 0., 0.));
	State.Camera = GetViewLocation();
	State.bHit = bBlowHit;
	State.End = bBlowHit ? BlowHit : GetViewLocation() + GetViewDirection() * 230.;
	if (const AJIPCardField* Field = GetField(); Field && bBlowHit)
	{
		constexpr float D = 30.f;
		const float X = static_cast<float>(BlowHit.X), Y = static_cast<float>(BlowHit.Y);
		State.Normal = FVector(Field->GetGroundHeight(X - D, Y) - Field->GetGroundHeight(X + D, Y), Field->GetGroundHeight(X, Y - D) - Field->GetGroundHeight(X, Y + D), 2.f * D).GetSafeNormal();
	}
	if (GM)
	{
		State.Radius = GM->GetSkills().BlowerRadius() * GM->GetBuffs().ToolRange;
		State.Power = FMath::Clamp(GM->GetSkills().BlowerLevel() / 5.f, 0.f, 1.f);
	}
	if (HotbarSlot != SlotBlower) { BlowFx->Cut(); }
	BlowFx->Advance(DeltaSeconds, State);
}

void AJIPCharacter::UpdateLeftHandVisibility()
{
	const bool bBatActive = IsBatActive();
	// 変わったときだけ切り替える (毎フレーム呼ぶと、子の部品まで描き直しの対象になる)
	if (LeftHand->IsVisible() != bBatActive) { LeftHand->SetVisibility(bBatActive, true); }
	// The Seer を取ると、大きな羽で横を飛ぶ (どの道具を持っていても)。取るまでは、左手に乗せて持つ
	const bool bFly = IsBatFlying();
	LeftHand->SetRelativeLocationAndRotation(bFly ? BatFly : BatMount, FRotator(0., 160., 0.));
	LeftHand->SetRelativeScale3D(FVector(bFly ? 0.85f : 0.95f));
	auto Show = [](UStaticMeshComponent* C, bool bOn) { if (C->IsVisible() != bOn) { C->SetVisibility(bOn); } };
	Show(BatHand, bBatActive && !bFly);
	Show(BatWings, bBatActive && !bFly);
	Show(BatWingL, bFly);
	Show(BatWingR, bFly);
	const bool bShowBlower = HotbarSlot == SlotBlower;
	BlowerRoot->SetVisibility(bShowBlower);
	BlowerBody->SetVisibility(bShowBlower);
	const bool bShowVacuum = HotbarSlot == SlotVacuum;
	if (VacuumRoot->IsVisible() != bShowVacuum) { VacuumRoot->SetVisibility(bShowVacuum, true); }
	HandLight->SetVisibility(bBatActive || bShowBlower || bShowVacuum);
}

bool AJIPCharacter::GetBuildChoice(jip::EMachine& Out) const
{
	const AJIPGameMode* GM = GetGM();
	if (!GM || BuildTool != EBuildTool::Place) { return false; }
	const TArray<jip::EMachine> List = GM->GetBuildableMachines();
	if (List.Num() == 0) { return false; }
	Out = List[((BuildChoice % List.Num()) + List.Num()) % List.Num()];
	return true;
}

bool AJIPCharacter::GetPlacingKind(jip::EMachine& Out, float& OutLengthCm) const
{
	OutLengthCm = GetConveyorLengthCm();
	if (BuildTool == EBuildTool::Move)
	{
		const AJIPMachine* M = MovingMachine.Get();
		if (!M) { return false; }
		Out = M->GetKind();
		if (const AJIPConveyor* Cv = Cast<AJIPConveyor>(M)) { OutLengthCm = Cv->GetLengthCm(); }
		return true;
	}
	return GetBuildChoice(Out);
}

// 一覧の並び: 開放した装置 (0..N-1) → 移動 (N) → 撤去 (N+1)
void AJIPCharacter::CycleBuildChoice(int32 Dir)
{
	const AJIPGameMode* GM = GetGM();
	if (!GM || HotbarSlot != SlotBuild) { return; }
	const int32 N = GM->GetBuildableMachines().Num();
	if (N <= 0) { return; }
	const int32 Total = N + 2;
	int32 Pos = BuildTool == EBuildTool::Move ? N : BuildTool == EBuildTool::Demolish ? N + 1 : ((BuildChoice % N) + N) % N;
	Pos = ((Pos + Dir) % Total + Total) % Total;
	EndConveyorChain(false);
	CancelMove(false);
	if (Pos < N) { BuildTool = EBuildTool::Place; BuildChoice = Pos; }
	else { BuildTool = Pos == N ? EBuildTool::Move : EBuildTool::Demolish; }
	bYawLocked = false;
	LastBuildCheck = -10.0;
	JIPAudio::Play(this, EJIPSound::UIMove, 0.5f);
}

void AJIPCharacter::WheelBuild(int32 Dir)
{
	const AJIPGameMode* GM = GetGM();
	if (!GM || HotbarSlot != SlotBuild) { CycleHotbar(Dir); return; }
	const int32 N = GM->GetBuildableMachines().Num();
	const int32 Pos = BuildTool == EBuildTool::Move ? N : BuildTool == EBuildTool::Demolish ? N + 1 : FMath::Clamp(((BuildChoice % FMath::Max(N, 1)) + FMath::Max(N, 1)) % FMath::Max(N, 1), 0, N);
	// 一覧の端を越えたら、となりの道具へ (建設から抜けられるように)
	if (N <= 0 || (Dir < 0 && Pos == 0) || (Dir > 0 && Pos == N + 1)) { CycleHotbar(Dir); return; }
	CycleBuildChoice(Dir);
}

void AJIPCharacter::CancelMove(bool bSound)
{
	const bool bHad = MovingMachine.IsValid();
	MovingMachine.Reset();
	if (!bHad) { return; }
	bYawLocked = false;
	LastBuildCheck = -10.0;
	if (bSound) { JIPAudio::Play(this, EJIPSound::UIMove, 0.5f, 0.8f); }
}

// 移動: 照準を向けた装置を持ち上げる (置き直すまで、元の場所で動き続ける)
void AJIPCharacter::MoveAimed()
{
	AJIPGameMode* GM = GetGM();
	if (!GM) { return; }
	if (!AimedMachine)
	{
		JIPAudio::Play(this, EJIPSound::Error, 0.5f);
		GM->AddToast(jip::IsJapanese() ? TEXT("移動する装置に照準を向けよう") : TEXT("Aim at the machine you want to move."), FLinearColor(1.f, 0.6f, 0.4f), 2.f);
		return;
	}
	MovingMachine = AimedMachine;
	bYawLocked = true;
	LockedYaw = static_cast<float>(AimedMachine->GetActorRotation().Yaw);
	BuildYaw = LockedYaw;
	LastBuildCheck = -10.0;
	JIPAudio::Play(this, EJIPSound::UIMove, 0.6f, 1.15f);
}

bool AJIPCharacter::IsConveyorSelected() const
{
	jip::EMachine Kind;
	return HotbarSlot == SlotBuild && GetBuildChoice(Kind) && Kind == jip::EMachine::Conveyor;
}

void AJIPCharacter::EndConveyorChain(bool bSound)
{
	if (!bConvChain) { return; }
	bConvChain = false;
	bConvHasPrevYaw = false;
	LastBuildCheck = -10.0;
	if (bSound) { JIPAudio::Play(this, EJIPSound::UIMove, 0.5f, 0.8f); }
}

void AJIPCharacter::ToggleConveyorSnap()
{
	const bool bMovingBelt = BuildTool == EBuildTool::Move && Cast<AJIPConveyor>(MovingMachine.Get()) != nullptr;
	if (!IsConveyorSelected() && !bMovingBelt) { return; }
	bConvSnap = !bConvSnap;
	LastBuildCheck = -10.0;
	JIPAudio::Play(this, EJIPSound::UIMove, 0.5f, bConvSnap ? 1.2f : 0.85f);
	if (AJIPGameMode* GM = GetGM())
	{
		GM->AddToast(jip::IsJapanese() ? (bConvSnap ? TEXT("コンベアの吸着: ON (接続部にくっつく・45度刻み)") : TEXT("コンベアの吸着: OFF (自由に置ける)"))
			: (bConvSnap ? TEXT("Conveyor snap: ON (sticks to ports, 45-degree steps)") : TEXT("Conveyor snap: OFF (free placement)")), FLinearColor(0.7f, 0.92f, 1.f), 2.f);
	}
}

// 装置の説明は照準が落ち着いてから出す
AJIPMachine* AJIPCharacter::GetInspectedMachine() const
{
	return GetWorld()->GetTimeSeconds() - AimStartTime >= 0.15 ? InspectTarget.Get() : nullptr;
}

void AJIPCharacter::UpdateAimedMachine(bool bForInput)
{
	AimedMachine = nullptr;
	bAimedTray = false;
	const AJIPGameMode* GM = GetGM();
	if (!GM || GM->GetPhase() != EJIPPhase::Playing) { InspectTarget.Reset(); return; }
	const FVector O = GetViewLocation();
	const FVector D = GetViewRotation().Vector();
	const float MaxDistance = Reach * 2.5f;
	const FVector End = O + D * MaxDistance;
	FCollisionQueryParams Query(NAME_None, false, this);
	FHitResult Hit;
	const bool bHit = GetWorld()->LineTraceSingleByChannel(Hit, O, End, ECC_Visibility, Query);
	AActor* Direct = bHit ? Hit.GetActor() : nullptr;
	const AJIPDiscardTray* Tray = GM->GetTray();
	bAimedTray = Tray && (Direct == Tray || Tray->HitsTop(O, bHit ? O + D * Hit.Distance : End));
	AimedMachine = bAimedTray ? nullptr : Cast<AJIPMachine>(Direct);
	if (!AimedMachine && !bAimedTray)
	{
		// 台は実際に当たったときだけ優先。装置の照準補助も遮蔽物の手前まで。
		float BestOffset = TNumericLimits<float>::Max();
		const float LimitT = bHit ? Hit.Distance : MaxDistance;
		for (AJIPMachine* M : GM->GetMachines())
		{
			if (!M) { continue; }
			const AJIPConveyor* Belt = Cast<AJIPConveyor>(M);
			const FVector Center = M->GetActorLocation() + FVector(0.f, 0.f, Belt ? 10.f : 40.f)
				+ (Belt ? M->GetActorForwardVector() * (Belt->GetLengthCm() * 0.5f) : FVector::ZeroVector);
			const float T = static_cast<float>(FVector::DotProduct(Center - O, D));
			if (T < 0.f || T > LimitT) { continue; }
			const float Off = static_cast<float>(FVector::Dist(O + D * T, Center));
			const float Limit = Belt ? 60.f : FMath::Min(M->GetFootprint(), 90.f);
			if (Off < Limit && Off < BestOffset) { BestOffset = Off; AimedMachine = M; }
		}
	}
	if (bForInput) { return; }

	// ベルト越しの本体は説明だけ。建設中は移動・撤去する装置を表示する。
	AJIPMachine* Inspected = AimedMachine.Get();
	if (!IsBuildSelected() && !bAimedTray && Cast<AJIPConveyor>(Direct))
	{
		for (const AJIPMachine* Machine : GM->GetMachines())
		{
			if (Machine && Machine->GetKind() == jip::EMachine::Conveyor) { Query.AddIgnoredActor(Machine); }
		}
		if (GetWorld()->LineTraceSingleByChannel(Hit, O, End, ECC_Visibility, Query))
		{
			if (AJIPMachine* Behind = Cast<AJIPMachine>(Hit.GetActor())) { Inspected = Behind; }
		}
	}
	if (InspectTarget.Get() != Inspected)
	{
		InspectTarget = Inspected;
		AimStartTime = GetWorld()->GetTimeSeconds();
	}
	if (GetInspectedMachine() && Inspected == AimedMachine.Get() && !IsDigging())
	{
		GetGM()->ShowHint(4, TEXT("Aim to switch power [G]. Use [Q] nearby. Remove in Build mode [V]."), TEXT("照準を合わせて [G] 電源、近くで [Q] 操作。建設中は [V] で撤去。"));
	}
}

// 範囲の輪: 回収機を置くとき・回収機に照準を向けたとき = 回収範囲 (水色)、発電機に照準を向けたとき = 電力範囲 (黄)
void AJIPCharacter::UpdateRangeRing()
{
	AJIPGameMode* GM = GetGM();
	if (!GM) { return; }
	jip::EMachine Kind = jip::EMachine::Generator;
	float PlacingLen = 0.f;
	const bool bPlacing = HotbarSlot == SlotBuild && bHasBuildLoc && GetPlacingKind(Kind, PlacingLen);
	const bool bPreview = bPlacing && Kind == jip::EMachine::Collector;
	const AJIPCollector* Inspected = !IsBuildSelected() ? Cast<AJIPCollector>(GetInspectedMachine()) : nullptr;
	const float SampleRadius = jip::CollectorRadiusCm(GM->GetSkills().Level(jip::ESkill::CollectorRange));
	// 実機と同じ検索を、回転や設置可否の再判定とは別に間引く
	const double Now = GetWorld()->GetTimeSeconds();
	if (!bPreview && !Inspected) { bCollectorSample = false; }
	else
	{
		const FVector Center = bPreview ? BuildLoc : Inspected->GetActorLocation();
		if (Now - LastCollectorCheck >= 0.25)
		{
			LastCollectorCheck = Now;
			CollectorSampleLocation = Center;
			FVector Target;
			const AJIPCardField* Field = GetField();
			bCollectorSample = Field != nullptr;
			bCollectorTarget = Field && Field->FindCollectPoint(Center, SampleRadius, Target);
		}
		else if (FVector::Dist2D(Center, CollectorSampleLocation) > SampleRadius * 0.25) { bCollectorSample = false; }
	}
	if (bPreview)
	{
		GM->ShowRangeRing(BuildLoc + FVector(0.f, 0.f, 1.f), SampleRadius, false);
		return;
	}
	if (bPlacing && Kind == jip::EMachine::Generator)
	{
		GM->ShowRangeRing(BuildLoc + FVector(0.f, 0.f, 1.f), jip::PowerRadiusCm, true);   // 電力の届く範囲 (黄)
		return;
	}
	if (bPlacing && Kind == jip::EMachine::DroneBase)
	{
		GM->ShowRangeRing(BuildLoc + FVector(0.f, 0.f, 1.f), jip::DroneRangeCm(GM->GetSkills().Level(jip::ESkill::DroneRange)), false);
		return;
	}
	const AJIPMachine* RangeTarget = InspectTarget.Get();
	if (const AJIPDroneBase* Base = Cast<AJIPDroneBase>(RangeTarget))
	{
		GM->ShowRangeRing(Base->GetActorLocation() + FVector(0.f, 0.f, 1.f), Base->GetRangeCm(), false);
		return;
	}
	if (const AJIPCollector* Col = Cast<AJIPCollector>(RangeTarget))
	{
		GM->ShowRangeRing(Col->GetActorLocation() + FVector(0.f, 0.f, 1.f), Col->GetRangeCm(), false);
		return;
	}
	if (RangeTarget && RangeTarget->IsGenerator())
	{
		GM->ShowRangeRing(RangeTarget->GetActorLocation() + FVector(0.f, 0.f, 1.f), jip::PowerRadiusCm, true);
		return;
	}
	GM->HideRangeRing();
}

void AJIPCharacter::UpdateBuildPreview()
{
	AJIPGameMode* GM = GetGM();
	AJIPCardField* Field = GetField();
	jip::EMachine Kind;
	float PlaceLen = GetConveyorLengthCm();
	if (BuildTool == EBuildTool::Move && MovingMachine.IsStale()) { MovingMachine.Reset(); }
	if (!GM || !Field || HotbarSlot != SlotBuild || GM->GetPhase() != EJIPPhase::Playing || !GetPlacingKind(Kind, PlaceLen))
	{
		if (GM) { GM->HideBuildGhost(); }
		bBuildLocValid = false;
		bHasBuildLoc = false;
		bYawLocked = false;
		bConvChain = false;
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
	if (AJIPMachine* Moving = MovingMachine.Get())
	{
		// 移動: 持ち上げた装置を照準の所へ。向きは元のまま (左クリック長押し + マウスで回す)。
		// コンベアは真ん中を照準に合わせ、吸着が ON なら手前の端を近くの出口にくっつける
		BuildYaw = bYawLocked ? LockedYaw : static_cast<float>(Moving->GetActorRotation().Yaw);
		bHasBuildLoc = true;
		bBuildNoPower = false;
		if (Kind == jip::EMachine::Conveyor)
		{
			const FVector Fwd = FRotator(0.f, BuildYaw, 0.f).Vector();
			FVector S = BuildLoc - Fwd * (PlaceLen * 0.5f);
			S.Z = Field->GetPile().Config().FloorZ;
			FVector P;
			if (bConvSnap && GM->FindConveyorSnap(S, true, S, P, Moving)) { S = FVector(P.X, P.Y, S.Z); }
			BuildLoc = S;
		}
		else
		{
			bBuildNoPower = Kind != jip::EMachine::Generator && !GM->IsInPowerRange(BuildLoc);
		}
		const double Now = GetWorld()->GetTimeSeconds();
		if (Now - LastBuildCheck > 0.05)
		{
			LastBuildCheck = Now;
			BuildReason.Reset();
			bBuildLocValid = GM->CanBuildAt(Kind, BuildLoc, BuildYaw, BuildReason, PlaceLen, false, Moving);
		}
		GM->ShowBuildGhost(Kind, BuildLoc, BuildYaw, bBuildLocValid, PlaceLen);
		return;
	}
	if (Kind == jip::EMachine::Conveyor)
	{
		bHasBuildLoc = true;
		bBuildNoPower = false;
		UpdateConveyorPreview(GM, Field);
		return;
	}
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

void AJIPCharacter::UpdateConveyorPreview(AJIPGameMode* GM, AJIPCardField* Field)
{
	const float FloorZ = Field->GetPile().Config().FloorZ;
	const FVector Aim(BuildLoc.X, BuildLoc.Y, FloorZ);
	const double Now = GetWorld()->GetTimeSeconds();
	const bool bCheck = Now - LastBuildCheck > 0.05;
	if (!bConvChain)
	{
		// 始点を選ぶ: 吸着が ON なら、近くの出口 (回収機・ドローン基地・仕分け機の OUT・コンベアの奥の端) にくっつく
		FVector P = Aim;
		bConvStartSnap = bConvSnap && GM->FindConveyorSnap(Aim, true, Aim, P);
		P.Z = FloorZ;
		ConvStartCandidate = P;
		if (bCheck)
		{
			LastBuildCheck = Now;
			BuildReason.Reset();
			bBuildLocValid = GM->CanStartConveyorAt(P, BuildReason);
		}
		ConvRunLen = 0.f;
		ConvRunCost = 0;
		GM->ShowConveyorGhost(P, nullptr, bBuildLocValid, bConvStartSnap, false);
		return;
	}
	// 終点を選ぶ: 吸着が ON なら、近くの入口 (仕分け機の IN・コンベアの手前の端・納品ボックス) にくっつく。無ければ向きを45度刻みにする
	FVector E = Aim;
	bConvEndSnap = bConvSnap && GM->FindConveyorSnap(Aim, false, ConvStart, E);
	if (bConvSnap && !bConvEndSnap)
	{
		const FVector2D D(Aim.X - ConvStart.X, Aim.Y - ConvStart.Y);
		const float Len = static_cast<float>(D.Size());
		if (Len > 1.f)
		{
			const float Base = bConvHasPrevYaw ? ConvPrevYaw : 0.f;
			float Yaw = FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(D.Y), static_cast<float>(D.X)));
			Yaw = Base + FMath::RoundToFloat(FRotator::NormalizeAxis(Yaw - Base) / 45.f) * 45.f;
			E = ConvStart + FRotator(0.f, Yaw, 0.f).Vector() * Len;
		}
	}
	E.Z = FloorZ;
	ConvEnd = E;
	ConvRunLen = static_cast<float>(FVector::Dist2D(ConvStart, E));
	if (bCheck)
	{
		LastBuildCheck = Now;
		BuildReason.Reset();
		bBuildLocValid = GM->CanBuildConveyorRun(ConvStart, E, BuildReason, ConvRunCost);
	}
	GM->ShowConveyorGhost(ConvStart, &E, bBuildLocValid, bConvStartSnap, bConvEndSnap);
}

void AJIPCharacter::PlaceMachine()
{
	AJIPGameMode* GM = GetGM();
	if (!GM) { return; }
	// 撤去: 照準を向けた装置を撤去する
	if (BuildTool == EBuildTool::Demolish)
	{
		if (AimedMachine) { DemolishAimed(); }
		else
		{
			JIPAudio::Play(this, EJIPSound::Error, 0.5f);
			GM->AddToast(jip::IsJapanese() ? TEXT("撤去する装置に照準を向けよう") : TEXT("Aim at the machine you want to remove."), FLinearColor(1.f, 0.6f, 0.4f), 2.f);
		}
		return;
	}
	// 移動: 1回目で持ち上げ、2回目でそこへ置き直す
	if (BuildTool == EBuildTool::Move)
	{
		AJIPMachine* Moving = MovingMachine.Get();
		if (!Moving) { MoveAimed(); return; }
		if (!bHasBuildLoc) { JIPAudio::Play(this, EJIPSound::Error, 0.5f); return; }
		if (GM->TryMoveMachine(Moving, BuildLoc, BuildYaw))
		{
			MovingMachine.Reset();
			bYawLocked = false;
		}
		LastBuildCheck = -10.0;
		return;
	}
	jip::EMachine Kind;
	if (!GetBuildChoice(Kind)) { return; }
	if (!bHasBuildLoc)
	{
		JIPAudio::Play(this, EJIPSound::Error, 0.5f);
		return;
	}
	if (Kind == jip::EMachine::Conveyor)
	{
		if (!bConvChain)
		{
			// 1回目の右クリック: 始点を決める (まだ置かない・お金もかからない)
			if (!bBuildLocValid)
			{
				JIPAudio::Play(this, EJIPSound::Error, 0.5f);
				if (!BuildReason.IsEmpty()) { GM->AddToast(BuildReason, FLinearColor(1.f, 0.6f, 0.4f), 2.5f); }
				return;
			}
			bConvChain = true;
			bConvHasPrevYaw = false;
			ConvStart = ConvStartCandidate;
			JIPAudio::Play(this, EJIPSound::UIMove, 0.6f, 1.15f);
			LastBuildCheck = -10.0;
			return;
		}
		// 2回目からの右クリック: 終点まで置いて、そこから続ける (入口にくっついたら、そこで終わる)
		const FVector From = ConvStart;
		if (GM->TryBuildConveyorRun(From, ConvEnd))
		{
			ConvPrevYaw = FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(ConvEnd.Y - From.Y), static_cast<float>(ConvEnd.X - From.X)));
			bConvHasPrevYaw = true;
			ConvStart = ConvEnd;
			bConvStartSnap = true;
			if (bConvEndSnap) { EndConveyorChain(false); }
		}
		LastBuildCheck = -10.0;
		return;
	}
	GM->TryBuildMachine(Kind, BuildLoc, BuildYaw, GetConveyorLengthCm());   // 置けなければ理由をトーストで出す
	LastBuildCheck = -10.0;
}

AJIPMachine* AJIPCharacter::GetInteractionMachine(const FVector& PlayerLocation) const
{
	const AJIPGameMode* GM = GetGM();
	if (!GM) { return nullptr; }
	const AJIPDiscardTray* Tray = GM->GetTray();
	const bool bNearTray = Tray && Tray->IsInReach(PlayerLocation);
	if (bNearTray && bAimedTray) { return nullptr; }

	// 売る札がないときは、近くの回収操作を妨げない。
	const bool bCanSell = bNearTray && (!GM->GetHeld().empty()
		|| (GM->GetSave() && GM->GetSave()->bDepositHandCards && !GM->GetStack().Cards().empty()));
	double BestDistance = bCanSell ? FVector::DistSquared2D(PlayerLocation, Tray->GetActorLocation()) : TNumericLimits<double>::Max();
	AJIPMachine* Best = nullptr;
	for (AJIPMachine* Machine : GM->GetMachines())
	{
		if (!Machine || Machine->IsGenerator() || Machine->GetKind() == jip::EMachine::Conveyor || !Machine->IsInReach(PlayerLocation)) { continue; }
		if (Machine == AimedMachine.Get()) { return Machine; }
		const double Distance = FVector::DistSquared2D(PlayerLocation, Machine->GetActorLocation());
		if (Distance < BestDistance || (Distance == BestDistance && Machine->GetHeldJokers() > 0))
		{
			BestDistance = Distance;
			Best = Machine;
		}
	}
	return Best;
}

void AJIPCharacter::ToggleAimedMachine()
{
	AJIPGameMode* GM = GetGM();
	if (GM && AimedMachine) { GM->ToggleMachineEnabled(AimedMachine); }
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
	if (!GM || HotbarSlot != SlotBuild) { return; }
	if (MovingMachine.IsValid()) { CancelMove(); return; }   // 移動中の V は「やめる」
	if (!AimedMachine) { return; }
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
		const float Range = GM ? GM->GetSkills().BatRange() + GM->GetBuffs().BatRange : BatRange;
		const FVector Sense = Camera->GetComponentTransform().TransformPosition(HotbarSlot == SlotBat ? BatSense : BatSenseCompanion);
		if (Field->FindNearestJoker(Sense, Range, Pos, Dist))
		{
			Target = 1.f - Dist / Range;
			// コウモリの耳 (スキル): 耳がいちばん近いジョーカーの方 (地中なら下向き) を向く
			if (GM && GM->GetSkills().Has(jip::ESkill::BatEars))
			{
				const FVector WorldDir = (Pos - Sense).GetSafeNormal();
				const FVector LocalDir = LeftHand->GetComponentTransform().InverseTransformVectorNoScale(WorldDir);
				// 耳が頭に埋まらないよう、倒す角度は 3 割にする (向きと、深いほど大きく倒れることは同じ)
				EarTarget = FQuat::Slerp(FQuat::Identity, FQuat::FindBetweenNormals(FVector::UpVector, LocalDir), 0.3f);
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
	if (TestBatSignal >= 0.f) { Target = TestBatSignal; }
	BatSignal = FMath::FInterpTo(BatSignal, Target, DeltaSeconds, 6.f);

	// 近いほど強く・速く点滅する。距離の数字は出さない
	BatPhase += DeltaSeconds * (1.2f + 9.f * BatSignal);
	const float Blink = GM && GM->GetSave() && GM->GetSave()->Options.bReduceFlashing ? 0.5f : 0.5f + 0.5f * FMath::Sin(BatPhase * 2.f * PI);
	// 範囲に入ったら、端でもはっきり分かる強さから始める (弱すぎると、光っているのに気づけない)
	const float Near = BatSignal > 0.01f ? FMath::SmoothStep(0.f, 0.06f, BatSignal) * (0.45f + 0.55f * BatSignal) : 0.f;
	const float Intensity = Near * (0.30f + 0.70f * Blink);
	if (EyeMaterial)
	{
		EyeMaterial->SetScalarParameterValue(TEXT("Glow"), 750.f * Intensity);
	}
	BatGlow->SetIntensity(0.5f * Intensity);
	if (WingMaterial) { WingMaterial->SetScalarParameterValue(TEXT("Glow"), 6.f + 260.f * Intensity); }   // 羽の下の縁。ふだんもうっすら光る
	BatShine = Intensity;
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
