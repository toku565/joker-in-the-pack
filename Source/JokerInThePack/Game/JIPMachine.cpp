#include "Game/JIPMachine.h"

#include "Cards/JIPCardField.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/LightComponent.h"
#include "Components/PointLightComponent.h"
#include "ProceduralMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/JIPSkills.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Game/JIPAudio.h"
#include "Game/JIPDiscardTray.h"
#include "Game/JIPEnvironment.h"
#include "Game/JIPGameMode.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

// 日本語の文字列 (TEXT("…")) を正しく読めているか確かめる
static_assert(sizeof("あ") == 4, "Source files must be compiled as UTF-8");

namespace
{
	// 英語 / 日本語 (システムの言語で切り替え)
	FString MachineTr(const TCHAR* En, const TCHAR* Ja)
	{
		return jip::IsJapanese() ? FString(Ja) : FString(En);
	}
	FString MachineTr(const char* En, const char* Ja)
	{
		return jip::IsJapanese() ? FString(UTF8_TO_TCHAR(Ja)) : FString(UTF8_TO_TCHAR(En));
	}
}

// ============================================================================
// 共通
// ============================================================================
AJIPMachine::AJIPMachine()
{
	PrimaryActorTick.bCanEverTick = true;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereFinder(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	CubeMesh = CubeFinder.Object;
	CylinderMesh = CylinderFinder.Object;
	SphereMesh = SphereFinder.Object;

	PowerLabel = CreateDefaultSubobject<UTextRenderComponent>(TEXT("PowerLabel"));
	PowerLabel->SetupAttachment(Root);
	PowerLabel->SetRelativeLocation(FVector(0.f, 0.f, 140.f));
	PowerLabel->SetWorldSize(24.f);
	PowerLabel->SetHorizontalAlignment(EHTA_Center);
	PowerLabel->SetVisibility(false);
}

FString AJIPMachine::PowerStateText() const
{
	if (!bEnabled) { return MachineTr("OFF", "停止中 (OFF)"); }
	if (!bPowered) { return MachineTr("no power", "電力なし"); }
	if (GetLoadKw() > 0.01f && PowerFactor < 0.99f)
	{
		return jip::IsJapanese() ? FString::Printf(TEXT("電力不足 %d%%"), FMath::RoundToInt(PowerFactor * 100.f)) : FString::Printf(TEXT("low power %d%%"), FMath::RoundToInt(PowerFactor * 100.f));
	}
	return MachineTr("running", "稼働中");
}

void AJIPMachine::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!NeedsPower()) { return; }
	const bool bLow = bPowered && GetLoadKw() > 0.01f && PowerFactor < 0.99f;
	const bool bVisible = !bEnabled || !bPowered || bLow;
	PowerLabel->SetVisibility(bVisible);
	if (!bVisible) { return; }
	const int32 LabelCode = !bEnabled ? -2 : (!bPowered ? -1 : FMath::RoundToInt(PowerFactor * 100.f));
	if (LastPowerLabel != LabelCode)
	{
		LastPowerLabel = LabelCode;
		const FString LabelText = !bEnabled ? FString(TEXT("OFF")) : (!bPowered ? FString(TEXT("NO POWER")) : FString::Printf(TEXT("LOW POWER %d%%"), LabelCode));
		PowerLabel->SetText(FText::FromString(LabelText));
		PowerLabel->SetTextRenderColor(!bEnabled ? FColor(170, 170, 175) : (!bPowered ? FColor(255, 70, 50) : FColor(255, 190, 40)));
	}
	if (const APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		if (const APawn* Pawn = PC->GetPawn())
		{
			PowerLabel->SetWorldRotation(FRotator(0.f, (Pawn->GetActorLocation() - GetActorLocation()).Rotation().Yaw, 0.f));
		}
	}
}

AJIPGameMode* AJIPMachine::GetGM() const
{
	return GetWorld() ? GetWorld()->GetAuthGameMode<AJIPGameMode>() : nullptr;
}

AJIPCardField* AJIPMachine::GetField() const
{
	const AJIPGameMode* GM = GetGM();
	return GM ? GM->GetField() : nullptr;
}

bool AJIPMachine::IsInReach(const FVector& PlayerLocation) const
{
	return FVector::Dist2D(PlayerLocation, GetActorLocation()) < ReachCm;
}

FString AJIPMachine::GetDisplayName() const
{
	const jip::MachineDef& D = jip::GetMachineDef(Kind);
	return UTF8_TO_TCHAR(jip::IsJapanese() ? D.NameJa : D.NameEn);
}

FJIPObstacle AJIPMachine::BoxObstacle(const FVector& LocalCenter, float HalfX, float HalfY, float Height) const
{
	const FVector W = GetActorTransform().TransformPosition(LocalCenter);
	const float Yaw = FMath::DegreesToRadians(static_cast<float>(GetActorRotation().Yaw));
	FJIPObstacle O;
	O.X = static_cast<float>(W.X); O.Y = static_cast<float>(W.Y);
	O.CosYaw = FMath::Cos(Yaw); O.SinYaw = FMath::Sin(Yaw);
	O.HalfX = HalfX; O.HalfY = HalfY;
	O.Top = static_cast<float>(GetActorLocation().Z) + Height;
	return O;
}

FJIPObstacle AJIPMachine::RoundObstacle(const FVector& LocalCenter, float Radius, float Height) const
{
	FJIPObstacle O = BoxObstacle(LocalCenter, Radius, Radius, Height);
	O.bRound = true;
	return O;
}

UClass* AJIPMachine::ClassForKind(jip::EMachine InKind)
{
	switch (InKind)
	{
	case jip::EMachine::Generator: return AJIPGenerator::StaticClass();
	case jip::EMachine::Collector: return AJIPCollector::StaticClass();
	case jip::EMachine::Conveyor: return AJIPConveyor::StaticClass();
	case jip::EMachine::DroneBase: return AJIPDroneBase::StaticClass();
	case jip::EMachine::Bander: return AJIPBander::StaticClass();
	case jip::EMachine::Packer: return AJIPPacker::StaticClass();
	case jip::EMachine::SortBander: return AJIPSortBander::StaticClass();
	default: return AJIPSorter::StaticClass();
	}
}

void AJIPMachine::BeginPlay()
{
	Super::BeginPlay();
	ApplyDetailStyle();
}

void AJIPMachine::AddBolt(const TCHAR* Name, USceneComponent* Parent, const FVector& Loc, float BoltRadius)
{
	MakePart(Name, Parent, SphereMesh, Loc, FVector(BoltRadius * 2.f / 100.f), FRotator::ZeroRotator, false);
}

void AJIPMachine::AddBolts(const TCHAR* Prefix, USceneComponent* Parent, const FVector& Center, float Radius, int32 Count, float BoltRadius)
{
	for (int32 I = 0; I < Count; ++I)
	{
		const float A = 2.f * PI * I / Count;
		AddBolt(*FString::Printf(TEXT("%sBolt%d"), Prefix, I), Parent, Center + FVector(FMath::Cos(A) * Radius, FMath::Sin(A) * Radius, 0.f), BoltRadius);
	}
}

void AJIPMachine::AddLouvers(const TCHAR* Prefix, USceneComponent* Parent, const FVector& First, const FVector& Step, int32 Count, const FVector& SizeCm)
{
	for (int32 I = 0; I < Count; ++I)
	{
		MakePart(*FString::Printf(TEXT("%sLouver%d"), Prefix, I), Parent, CubeMesh, First + Step * static_cast<float>(I), SizeCm / 100.f, FRotator::ZeroRotator, false);
	}
}

void AJIPMachine::AddHazardStrip(const TCHAR* Prefix, USceneComponent* Parent, const FVector& First, const FVector& Step, int32 Count, const FVector& SizeCm)
{
	for (int32 I = 0; I < Count; ++I)
	{
		MakePart(*FString::Printf(TEXT("%sHaz%c%d"), Prefix, (I % 2 == 0) ? TEXT('A') : TEXT('B'), I), Parent, CubeMesh, First + Step * static_cast<float>(I), SizeCm / 100.f, FRotator::ZeroRotator, false);
	}
}

void AJIPMachine::AddFlange(const TCHAR* Name, USceneComponent* Parent, const FVector& Loc, float DiameterCm, float HeightCm, const FRotator& Rot)
{
	MakePart(*FString::Printf(TEXT("%sFlange"), Name), Parent, CylinderMesh, Loc, FVector(DiameterCm / 100.f, DiameterCm / 100.f, HeightCm / 100.f), Rot, false);
}

void AJIPMachine::ApplyDetailStyle()
{
	TInlineComponentArray<UStaticMeshComponent*> Parts;
	GetComponents(Parts);
	for (UStaticMeshComponent* P : Parts)
	{
		const FString N = P->GetName();
		if (N.Contains(TEXT("Bolt")) || N.Contains(TEXT("Flange")) || N.Contains(TEXT("Roller")) || N.Contains(TEXT("Antenna")))
		{
			Paint(P, FLinearColor(0.5f, 0.5f, 0.54f), 0.35f, 0.9f);
		}
		else if (N.Contains(TEXT("Louver"))) { Paint(P, FLinearColor(0.02f, 0.02f, 0.025f), 0.7f, 0.3f); }
		else if (N.Contains(TEXT("Skid"))) { Paint(P, FLinearColor(0.05f, 0.05f, 0.055f), 0.6f, 0.6f); }
		else if (N.Contains(TEXT("GenFin"))) { Paint(P, FLinearColor(0.16f, 0.16f, 0.18f), 0.4f, 0.8f); }
		else if (N.Contains(TEXT("BoxPost"))) { Paint(P, FLinearColor(0.12f, 0.3f, 0.42f), 0.45f, 0.4f); }
		else if (N.Contains(TEXT("Hinge"))) { Paint(P, FLinearColor(0.5f, 0.5f, 0.54f), 0.35f, 0.9f); }
		else if (N.Contains(TEXT("HazA"))) { Paint(P, FLinearColor(0.9f, 0.62f, 0.02f), 0.5f, 0.1f); }
		else if (N.Contains(TEXT("HazB"))) { Paint(P, FLinearColor(0.03f, 0.03f, 0.03f), 0.6f, 0.1f); }
		else if (N.Contains(TEXT("Dial"))) { Paint(P, FLinearColor::Black, 0.3f, 0.f, FLinearColor(0.5f, 0.8f, 1.f)); }
		else if (N.Contains(TEXT("Lens"))) { Paint(P, FLinearColor::Black, 0.1f, 0.f, FLinearColor(0.2f, 0.8f, 3.f)); }
		else if (N.Contains(TEXT("PadMark"))) { Paint(P, FLinearColor(0.9f, 0.7f, 0.05f), 0.5f, 0.f, FLinearColor(0.5f, 0.35f, 0.f)); }
		else if (N.Contains(TEXT("PadLight"))) { Paint(P, FLinearColor::Black, 0.2f, 0.f, FLinearColor(3.f, 2.2f, 0.4f)); }
	}
}

UStaticMeshComponent* AJIPMachine::MakePart(const TCHAR* Name, USceneComponent* Parent, UStaticMesh* Mesh, const FVector& Loc, const FVector& Scale, const FRotator& Rot, bool bCollide)
{
	UStaticMeshComponent* C = CreateDefaultSubobject<UStaticMeshComponent>(Name);
	C->SetupAttachment(Parent ? Parent : Root.Get());
	C->SetStaticMesh(Mesh);
	C->SetRelativeLocation(Loc);
	C->SetRelativeRotation(Rot);
	C->SetRelativeScale3D(Scale);
	C->SetCollisionEnabled(bCollide ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
	// 置く前の判定には、衝突する部品だけをクラスの既定値に控える
	if (bCollide && HasAnyFlags(RF_ClassDefaultObject))
	{
		BodyParts.Add(FBodyPart{ Loc, Scale * 50.0, Rot, Mesh == CylinderMesh.Get() });
	}
	// 影を落とすのは大きな本体だけ。細かい部品 (パイプ・ランプ・縞・骨組みなど) は落とさない。
	// 非 Nanite のメッシュが仮想シャドウマップを広く覆うと [VSM] の警告が出て重くなるため
	C->CastShadow = bCollide;
	return C;
}

bool AJIPMachine::OverlapsCapsule(const FVector& LocalCenter, float Radius, float HalfHeight, float BeltLength) const
{
	for (FBodyPart Part : BodyParts)
	{
		if (Kind == jip::EMachine::Conveyor) { Part.Half.X = Part.Center.X = BeltLength * 0.5; }
		// 円柱・箱はすべて直立。カプセルの中心線分から部品までの最短距離
		const FVector P = Part.Rotation.UnrotateVector(LocalCenter - Part.Center);
		const double DZ = FMath::Max(0.0, FMath::Abs(P.Z) - (HalfHeight - Radius) - Part.Half.Z);
		if (DZ >= Radius) { continue; }
		const double DX = FMath::Max(0.0, (Part.bRound ? P.Size2D() : FMath::Abs(P.X)) - Part.Half.X);
		const double DY = Part.bRound ? 0.0 : FMath::Max(0.0, FMath::Abs(P.Y) - Part.Half.Y);
		if (DX * DX + DY * DY + DZ * DZ < Radius * Radius) { return true; }
	}
	return false;
}

void AJIPMachine::SaveExtra(TArray<uint8>& Out) const
{
	jip::Packages All;
	GatherPacks(All);
	const auto Bytes = All.Save();
	Out.Reset();
	if (!Bytes.empty()) { Out.Append(Bytes.data(), static_cast<int32>(Bytes.size())); }
}

void AJIPMachine::LoadExtra(const TArray<uint8>& Bytes)
{
	LoadedPacks.Load({ Bytes.GetData(), static_cast<size_t>(Bytes.Num()) });
}

static void ExpandMachineCards(const jip::Packages& All, const TArray<jip::Card>& Cards, TArray<jip::Card>& Out)
{
	std::vector<jip::Card> Expanded;
	All.Expand({ Cards.GetData(), static_cast<size_t>(Cards.Num()) }, Expanded);
	for (jip::Card& C : Expanded) { jip::ClearCollectorMark(C); }
	if (!Expanded.empty()) { Out.Append(Expanded.data(), static_cast<int32>(Expanded.size())); }
}

void AJIPMachine::ExpandSavedCards(TArray<jip::Card>& Cards)
{
	TArray<jip::Card> Expanded;
	ExpandMachineCards(LoadedPacks, Cards, Expanded);
	Cards = MoveTemp(Expanded);
	LoadedPacks = {};
}

void AJIPMachine::DrainPackedCards(TArray<jip::Card>& Out) const
{
	TArray<jip::Card> Cards;
	PeekCards(Cards);
	jip::Packages All;
	GatherPacks(All);
	ExpandMachineCards(All, Cards, Out);
}

UMaterialInstanceDynamic* AJIPMachine::Paint(UStaticMeshComponent* Part, const FLinearColor& Color, float Roughness, float Metallic, const FLinearColor& Emissive)
{
	UMaterialInstanceDynamic* M = AJIPEnvironment::MakeSolid(this, Color, Roughness, Metallic, Emissive);
	if (Part) { Part->SetMaterial(0, M); }
	return M;
}

void AJIPMachine::SetEmissive(UMaterialInstanceDynamic* Mat, const FLinearColor& Emissive)
{
	if (Mat) { Mat->SetVectorParameterValue(TEXT("Emissive"), Emissive); }
}

// ============================================================================
// 発電機
// ============================================================================
AJIPGenerator::AJIPGenerator()
{
	Kind = jip::EMachine::Generator;

	Body = MakePart(TEXT("Body"), Root, CubeMesh, FVector(0.f, 0.f, 36.f), FVector(1.1f, 0.8f, 0.72f));
	Engine = MakePart(TEXT("Engine"), Root, CubeMesh, FVector(-18.f, 0.f, 92.f), FVector(0.55f, 0.62f, 0.4f));
	Hopper = MakePart(TEXT("Hopper"), Root, CubeMesh, FVector(26.f, 0.f, 90.f), FVector(0.4f, 0.5f, 0.36f));
	Pipe = MakePart(TEXT("Pipe"), Root, CylinderMesh, FVector(-40.f, -22.f, 132.f), FVector(0.1f, 0.1f, 0.5f), FRotator::ZeroRotator, false);
	Lamp = MakePart(TEXT("Lamp"), Root, SphereMesh, FVector(57.f, 0.f, 52.f), FVector(0.12f), FRotator::ZeroRotator, false);
	Gauge = MakePart(TEXT("Gauge"), Root, CubeMesh, FVector(56.f, 0.f, 28.f), FVector(0.02f, 0.5f, 0.07f), FRotator::ZeroRotator, false);

	// ---- 細部: 土台・警告縞・通気口・冷却フィン・ボルト・排気口のふた ----
	MakePart(TEXT("GenSkid"), Root, CubeMesh, FVector(0.f, 0.f, 2.5f), FVector(1.2f, 0.9f, 0.05f), FRotator::ZeroRotator, false);
	AddHazardStrip(TEXT("Gen"), Root, FVector(56.4f, -36.f, 9.f), FVector(0.f, 9.f, 0.f), 9, FVector(0.6f, 9.f, 8.f));
	AddLouvers(TEXT("GenL"), Root, FVector(0.f, -40.7f, 26.f), FVector(0.f, 0.f, 6.f), 6, FVector(62.f, 1.2f, 2.2f));
	AddLouvers(TEXT("GenR"), Root, FVector(0.f, 40.7f, 26.f), FVector(0.f, 0.f, 6.f), 6, FVector(62.f, 1.2f, 2.2f));
	AddLouvers(TEXT("GenF"), Root, FVector(55.8f, 0.f, 36.f), FVector(0.f, 0.f, 5.f), 5, FVector(1.2f, 44.f, 2.f));
	for (int32 I = 0; I < 6; ++I)
	{
		MakePart(*FString::Printf(TEXT("GenFin%d"), I), Root, CubeMesh, FVector(-38.f + I * 7.5f, 0.f, 118.f), FVector(0.015f, 0.56f, 0.12f), FRotator::ZeroRotator, false);
	}
	AddFlange(TEXT("GenPipeBase"), Root, FVector(-40.f, -22.f, 108.f), 15.f, 3.f);
	AddFlange(TEXT("GenPipeCap"), Root, FVector(-40.f, -22.f, 158.f), 15.f, 4.f);
	for (float X : { -48.f, 48.f }) { for (float Y : { -34.f, 34.f }) { AddBolt(*FString::Printf(TEXT("GenTop%d%dBolt"), X > 0, Y > 0), Root, FVector(X, Y, 73.f), 2.5f); } }

	Glow = CreateDefaultSubobject<UPointLightComponent>(TEXT("Glow"));
	Glow->SetupAttachment(Root);
	Glow->SetRelativeLocation(FVector(40.f, 0.f, 120.f));
	Glow->SetIntensityUnits(ELightUnits::Candelas);
	Glow->SetIntensity(0.f);
	Glow->SetLightColor(FLinearColor(1.f, 0.6f, 0.2f));
	Glow->SetAttenuationRadius(300.f);
	Glow->SetCastShadows(false);
}

void AJIPGenerator::BeginPlay()
{
	Super::BeginPlay();
	Paint(Body, FLinearColor(0.07f, 0.16f, 0.09f), 0.55f, 0.3f);
	Paint(Engine, FLinearColor(0.22f, 0.22f, 0.24f), 0.4f, 0.7f);
	Paint(Hopper, FLinearColor(0.75f, 0.4f, 0.04f), 0.5f, 0.2f);
	Paint(Pipe, FLinearColor(0.05f, 0.05f, 0.05f), 0.6f, 0.5f);
	LampMat = Paint(Lamp, FLinearColor::Black, 0.3f, 0.f, FLinearColor(0.3f, 3.f, 0.5f));
	Paint(Gauge, FLinearColor::Black, 0.4f, 0.f, FLinearColor(3.f, 1.5f, 0.1f));
}

void AJIPGenerator::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// 電力を使っている間は緑・待機中は暗い緑。ゲージは出力の割合
	const bool bRunning = DrawKw > 0.01f;
	SetEmissive(LampMat, bRunning ? FLinearColor(0.3f, 3.f, 0.5f) : FLinearColor(0.1f, 0.6f, 0.2f));
	const float F = FMath::Clamp(DrawKw / jip::GeneratorOutputKw, 0.f, 1.f);
	Gauge->SetRelativeScale3D(FVector(0.02f, FMath::Max(0.001f, 0.5f * F), 0.07f));
	Gauge->SetRelativeLocation(FVector(56.f, -25.f + 25.f * F, 28.f));

	// 動いているあいだは震える
	Shake = FMath::FInterpTo(Shake, bRunning ? 1.f : 0.f, DeltaSeconds, 4.f);
	const float T = GetWorld()->GetTimeSeconds();
	Engine->SetRelativeLocation(FVector(-18.f + 0.5f * Shake * FMath::Sin(T * 90.f), 0.3f * Shake * FMath::Sin(T * 73.f), 92.f));
	const AJIPGameMode* GM = GetGM();
	const bool bSteady = GM && GM->GetSave() && GM->GetSave()->Options.bReduceFlashing;
	Glow->SetIntensity(bRunning ? (bSteady ? 3.f : 3.f + 0.6f * FMath::Sin(T * 13.f)) : 0.f);
}

FString AJIPGenerator::GetPrompt(const AJIPGameMode* GM, const FVector& PlayerLocation) const
{
	return FString();
}

FString AJIPGenerator::GetStatus() const
{
	return jip::IsJapanese() ? FString::Printf(TEXT("発電機  出力 %.0f / %.0f kW  (半径 %.0f m に電力を送っている)"), DrawKw, jip::GeneratorOutputKw, jip::PowerRadiusCm / 100.f)
		: FString::Printf(TEXT("Generator  output %.0f / %.0f kW  (powers a %.0f m radius)"), DrawKw, jip::GeneratorOutputKw, jip::PowerRadiusCm / 100.f);
}

void AJIPGenerator::AppendObstacles(TArray<FJIPObstacle>& Out) const
{
	Out.Add(BoxObstacle(FVector(0.f, 0.f, 0.f), 55.f, 40.f, 72.f));
	Out.Add(BoxObstacle(FVector(-18.f, 0.f, 0.f), 27.f, 31.f, 112.f));
}

// ============================================================================
// 据え置き回収機 (床すれすれの下から吸い込み、上の黄色いパイプから出す)
// ============================================================================
AJIPCollector::AJIPCollector()
{
	Kind = jip::EMachine::Collector;

	// 本体は4本の脚で床から22cm浮かせて、下から吸い込める隙間を作る
	Base = MakePart(TEXT("Base"), Root, CylinderMesh, FVector(0.f, 0.f, 24.f), FVector(0.9f, 0.9f, 0.04f));
	MakePart(TEXT("LegA"), Root, CubeMesh, FVector(30.f, 30.f, 11.f), FVector(0.08f, 0.08f, 0.22f));
	MakePart(TEXT("LegB"), Root, CubeMesh, FVector(-30.f, 30.f, 11.f), FVector(0.08f, 0.08f, 0.22f));
	MakePart(TEXT("LegC"), Root, CubeMesh, FVector(30.f, -30.f, 11.f), FVector(0.08f, 0.08f, 0.22f));
	MakePart(TEXT("LegD"), Root, CubeMesh, FVector(-30.f, -30.f, 11.f), FVector(0.08f, 0.08f, 0.22f));
	Body = MakePart(TEXT("Body"), Root, CylinderMesh, FVector(0.f, 0.f, 48.f), FVector(0.76f, 0.76f, 0.44f));

	// 下の吸い込みファン (すき間から見える)
	FanRoot = CreateDefaultSubobject<USceneComponent>(TEXT("FanRoot"));
	FanRoot->SetupAttachment(Root);
	FanRoot->SetRelativeLocation(FVector(0.f, 0.f, 8.f));
	BladeA = MakePart(TEXT("BladeA"), FanRoot, CubeMesh, FVector::ZeroVector, FVector(0.7f, 0.06f, 0.02f), FRotator::ZeroRotator, false);
	BladeB = MakePart(TEXT("BladeB"), FanRoot, CubeMesh, FVector::ZeroVector, FVector(0.06f, 0.7f, 0.02f), FRotator::ZeroRotator, false);

	// 上の黄色い出口パイプ: 上へ → 後ろへ → 下へ。先端に接続部のボール (コンベアの端の接続部を重ねる)
	PipeUp = MakePart(TEXT("PipeUp"), Root, CylinderMesh, FVector(0.f, 0.f, 85.f), FVector(0.14f, 0.14f, 0.3f), FRotator::ZeroRotator, false);
	PipeAcross = MakePart(TEXT("PipeAcross"), Root, CylinderMesh, FVector(-30.f, 0.f, 100.f), FVector(0.14f, 0.14f, 0.6f), FRotator(90.f, 0.f, 0.f), false);
	PipeDown = MakePart(TEXT("PipeDown"), Root, CylinderMesh, FVector(-60.f, 0.f, 63.f), FVector(0.14f, 0.14f, 0.74f), FRotator::ZeroRotator, false);
	PortBall = MakePart(TEXT("PortBall"), Root, SphereMesh, FVector(-60.f, 0.f, 24.f), FVector(0.28f), FRotator::ZeroRotator, false);

	// 前面の顔: 目 (ランプ) が2つ、口 (箱の量のゲージ)
	// ---- 細部: 本体のバンド・吸い込み口のふち・パイプのフランジ・圧力計・ボルト ----
	AddFlange(TEXT("ColBandA"), Root, FVector(0.f, 0.f, 32.f), 80.f, 2.5f);
	AddFlange(TEXT("ColBandB"), Root, FVector(0.f, 0.f, 48.f), 80.f, 2.5f);
	AddFlange(TEXT("ColBandC"), Root, FVector(0.f, 0.f, 66.f), 80.f, 2.5f);
	AddFlange(TEXT("ColSkirt"), Root, FVector(0.f, 0.f, 21.f), 100.f, 3.f);
	AddFlange(TEXT("ColPipeA"), Root, FVector(0.f, 0.f, 71.f), 20.f, 3.f);
	AddFlange(TEXT("ColPipeB"), Root, FVector(0.f, 0.f, 99.f), 21.f, 3.f);
	AddFlange(TEXT("ColPipeC"), Root, FVector(-60.f, 0.f, 99.f), 21.f, 3.f);
	AddFlange(TEXT("ColPipeD"), Root, FVector(-60.f, 0.f, 32.f), 21.f, 3.f);
	AddBolts(TEXT("ColBase"), Root, FVector(0.f, 0.f, 27.f), 43.f, 10, 2.f);
	MakePart(TEXT("ColDial"), Root, CylinderMesh, FVector(38.5f, 0.f, 36.f), FVector(0.14f, 0.14f, 0.02f), FRotator(90.f, 0.f, 0.f), false);
	AddFlange(TEXT("ColDialRim"), Root, FVector(37.8f, 0.f, 36.f), 17.f, 1.5f, FRotator(90.f, 0.f, 0.f));

	Lamp = MakePart(TEXT("Lamp"), Root, SphereMesh, FVector(36.f, -13.f, 58.f), FVector(0.1f), FRotator::ZeroRotator, false);
	Lamp2 = MakePart(TEXT("Lamp2"), Root, SphereMesh, FVector(36.f, 13.f, 58.f), FVector(0.1f), FRotator::ZeroRotator, false);
	Gauge = MakePart(TEXT("Gauge"), Root, CubeMesh, FVector(38.f, 0.f, 42.f), FVector(0.02f, 0.4f, 0.05f), FRotator::ZeroRotator, false);
}

void AJIPCollector::BeginPlay()
{
	Super::BeginPlay();
	TInlineComponentArray<UStaticMeshComponent*> Parts;
	GetComponents(Parts);
	for (UStaticMeshComponent* P : Parts)
	{
		if (P->GetName().StartsWith(TEXT("Leg"))) { Paint(P, FLinearColor(0.05f, 0.05f, 0.05f), 0.5f, 0.6f); }
	}
	const FLinearColor Yellow(0.8f, 0.55f, 0.05f);
	Paint(Base, FLinearColor(0.08f, 0.08f, 0.09f), 0.5f, 0.5f);
	Paint(Body, FLinearColor(0.1f, 0.3f, 0.4f), 0.45f, 0.4f);
	Paint(BladeA, FLinearColor(0.6f, 0.6f, 0.62f), 0.3f, 0.8f);
	Paint(BladeB, FLinearColor(0.6f, 0.6f, 0.62f), 0.3f, 0.8f);
	Paint(PipeUp, Yellow, 0.4f, 0.6f);
	Paint(PipeAcross, Yellow, 0.4f, 0.6f);
	Paint(PipeDown, Yellow, 0.4f, 0.6f);
	Paint(PortBall, Yellow, 0.3f, 0.7f, FLinearColor(0.3f, 0.2f, 0.f));
	LampMat = Paint(Lamp, FLinearColor::Black, 0.3f, 0.f, FLinearColor(3.f, 0.2f, 0.1f));
	Lamp2->SetMaterial(0, LampMat);   // 2つの目は同じ色
	Paint(Gauge, FLinearColor::Black, 0.4f, 0.f, FLinearColor(0.4f, 1.5f, 3.f));
}

float AJIPCollector::GetRangeCm() const
{
	const AJIPGameMode* GM = GetGM();
	return jip::CollectorRadiusCm(GM ? GM->GetSkills().Level(jip::ESkill::CollectorRange) : 0);
}

void AJIPCollector::AppendObstacles(TArray<FJIPObstacle>& Out) const
{
	// 床から22cmまでは通り抜けられる (下から吸い込まれるカード)
	FJIPObstacle O = RoundObstacle(FVector::ZeroVector, 36.f, 70.f);
	O.Bottom = 22.f;
	Out.Add(O);
}

void AJIPCollector::GetOutputPorts(TArray<FVector>& Out) const
{
	Out.Add(GetActorTransform().TransformPosition(FVector(-60.f, 0.f, 24.f)));
}

FVector AJIPCollector::GetIntake() const
{
	return GetActorLocation() + FVector(0.f, 0.f, 8.f);
}

bool AJIPCollector::TakeOutput(jip::Card& Out, jip::Pack& Contents)
{
	if (!Bin.TakeOldest(Out)) { Contents.clear(); return false; }
	Contents = LoadedPacks.RemoveFront();
	return true;
}

void AJIPCollector::StepMachine(float DeltaSeconds)
{
	AJIPGameMode* GM = GetGM();
	AJIPCardField* Field = GetField();
	const bool bPlaying = GM && Field && GM->GetPhase() == EJIPPhase::Playing;

	if (!bEnabled) { bWantsWork = false; }
	if (bPlaying && bEnabled)
	{
		const bool bRoom = Bin.Room() > 0;
		if (bRoom && bPowered)
		{
			TargetTimer -= DeltaSeconds;
			if (TargetTimer <= 0.f)
			{
				TargetTimer = 0.25f;
				bHasTarget = Field->FindCollectPoint(GetActorLocation(), GetRangeCm(), Target);
			}
		}
		else if (!bRoom)
		{
			bHasTarget = false;
		}
		bWantsWork = bRoom && bHasTarget;

		if (bWantsWork && bPowered && PowerFactor > 0.01f)
		{
			// 装置の吸い込み: 浮かせず床を滑らせて、強めに引き寄せる (遠くの塊を引きずったり、浮いたカードが本体に押し戻されたりしない)
			FJIPVacuumOptions Opt;
			Opt.bAllowJokers = true;
			Opt.Accum = &Accum;
			Opt.PullScale = 2.2f;
			Opt.AbsorbRadius = 34.f;
			Opt.TubeMin = 45.f;
			Opt.bLift = false;
			const float Rate = jip::CollectorCardsPerSec(GM->GetSkills().Level(jip::ESkill::CollectorSpeed)) * PowerFactor * GM->GetBuffs().MachineSpeed;
			TArray<jip::Card>& Out = VacuumOutput;
			Out.Reset();
			jip::Packages SuckedPacks;
			Field->VacuumAt(Target, GetIntake(), DeltaSeconds, Rate, 55.f, FMath::Min(Bin.Room(), 64), Out, SuckedPacks, &Opt);
			// ロード時の展開後は空。回収中は箱の添字に合わせて使う。
			LoadedPacks.Trim(Bin.Cards.size());
			LoadedPacks.Append(SuckedPacks, Bin.Count());
			for (jip::Card C : Out)
			{
				C.FaceUp = 1;
				Bin.Add(C);
			}
		}
	}
}

void AJIPCollector::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const bool bRunning = bEnabled && bPowered && bWantsWork && PowerFactor > 0.01f;

	FanSpeed = FMath::FInterpTo(FanSpeed, bRunning ? 900.f * PowerFactor : 0.f, DeltaSeconds, 3.f);
	FanAngle = FMath::Fmod(FanAngle + FanSpeed * DeltaSeconds, 360.f);
	FanRoot->SetRelativeRotation(FRotator(0.f, FanAngle, 0.f));

	if (!bEnabled) { SetEmissive(LampMat, FLinearColor(0.15f, 0.15f, 0.16f)); }   // OFF = 消灯
	else if (!bPowered) { SetEmissive(LampMat, FLinearColor(3.f, 0.2f, 0.1f)); }
	else if (Bin.Room() <= 0 || (bWantsWork && PowerFactor < 0.99f)) { SetEmissive(LampMat, FLinearColor(3.f, 1.6f, 0.1f)); }  // 満杯・電力不足 = 黄
	else { SetEmissive(LampMat, bRunning ? FLinearColor(0.3f, 3.f, 0.5f) : FLinearColor(0.2f, 0.8f, 0.3f)); }

	const float F = FMath::Clamp(static_cast<float>(Bin.Count()) / static_cast<float>(FMath::Max(1, Bin.CapacityCards())), 0.f, 1.f);
	Gauge->SetRelativeScale3D(FVector(0.02f, FMath::Max(0.001f, 0.4f * F), 0.05f));
	Gauge->SetRelativeLocation(FVector(38.f, -20.f + 20.f * F, 42.f));
}

bool AJIPCollector::Interact(AJIPGameMode* GM, const FVector& PlayerLocation)
{
	if (!GM || !IsInReach(PlayerLocation)) { return false; }
	if (Bin.Count() <= 0)
	{
		JIPAudio::Play(GM, EJIPSound::Error, 0.4f);
		GM->AddToast(MachineTr("The collector's box is empty.", "回収機の箱は空です"), FLinearColor(0.8f, 0.8f, 0.8f), 2.f);
		return true;
	}
	const int32 Room = GM->GetHeldRoom();
	if (Room <= 0)
	{
		JIPAudio::Play(GM, EJIPSound::Error, 0.4f);
		GM->AddToast(MachineTr("Your box is full. Drop cards at the Discard Tray [Q].", "箱がいっぱい。ディスカードトレイで降ろそう [Q]"), FLinearColor(1.f, 0.6f, 0.4f), 2.5f);
		return true;
	}
	const int32 N = LoadedPacks.TakeNonJokers(Bin, GM->HeldMutable(), GM->HeldPackages(), Room);
	JIPAudio::Play(GM, EJIPSound::Pickup, 0.8f);
	GM->AddToast(jip::IsJapanese() ? FString::Printf(TEXT("回収機の箱から %d枚 取り出した"), N) : FString::Printf(TEXT("Took %d cards from the collector"), N),
		FLinearColor(0.5f, 0.9f, 1.f), 2.f);
	if (N < Room && Bin.Count() > 0)
	{
		// 手では取り出せないカードが残っている = ジョーカー。何かは教えない (コンベアで仕分け機に送ると分かる)
		GM->AddToast(MachineTr("Some cards in the box can't be taken by hand. Send them to a Card Sorter by conveyor.", "箱に手では取り出せないカードが残っている。コンベアで仕分け機に送ると中身が分かる"),
			FLinearColor(1.f, 0.85f, 0.4f), 3.5f);
	}
	return true;
}

FString AJIPCollector::GetPrompt(const AJIPGameMode* GM, const FVector& PlayerLocation) const
{
	if (!GM || !IsInReach(PlayerLocation)) { return FString(); }
	return jip::IsJapanese() ? FString::Printf(TEXT("[Q] 回収機の箱から取り出す  (箱 %d / %d)"), Bin.Count(), Bin.CapacityCards())
		: FString::Printf(TEXT("[Q] Take cards from the collector  (box %d / %d)"), Bin.Count(), Bin.CapacityCards());
}

FString AJIPCollector::GetStatus() const
{
	const FString State = (bPowered && Bin.Room() <= 0) ? MachineTr(TEXT("full"), TEXT("満杯")) : PowerStateText();
	const AJIPGameMode* GM = GetGM();
	const float Rate = jip::CollectorCardsPerSec(GM ? GM->GetSkills().Level(jip::ESkill::CollectorSpeed) : 0);
	return jip::IsJapanese() ? FString::Printf(TEXT("回収機  %s   範囲 %.1f m   速度 %.0f枚/秒   箱 %d / %d"), *State, GetRangeCm() / 100.f, Rate, Bin.Count(), Bin.CapacityCards())
		: FString::Printf(TEXT("Collector  %s   range %.1f m   %.0f/s   box %d / %d"), *State, GetRangeCm() / 100.f, Rate, Bin.Count(), Bin.CapacityCards());
}

// ============================================================================
// コンベア
// ============================================================================
AJIPConveyor::AJIPConveyor()
{
	Kind = jip::EMachine::Conveyor;
	// 最大の長さで部品を作っておき、置くときに SetLengthCm で 1/3・2/3・3/3 に合わせる。幅は細め (ベルト 25cm)
	const float L = jip::ConveyorLengthCm;
	Belt = MakePart(TEXT("Belt"), Root, CubeMesh, FVector(L * 0.5f, 0.f, 6.f), FVector(L / 100.f, 0.25f, 0.12f));
	RailL = MakePart(TEXT("RailL"), Root, CubeMesh, FVector(L * 0.5f, -14.f, 9.f), FVector(L / 100.f, 0.03f, 0.18f), FRotator::ZeroRotator, false);
	RailR = MakePart(TEXT("RailR"), Root, CubeMesh, FVector(L * 0.5f, 14.f, 9.f), FVector(L / 100.f, 0.03f, 0.18f), FRotator::ZeroRotator, false);
	for (int32 I = 0; I < NumStripes; ++I)
	{
		Stripes[I] = MakePart(*FString::Printf(TEXT("Stripe%d"), I), Root, CubeMesh, FVector(L * I / NumStripes, 0.f, 12.1f), FVector(0.05f, 0.23f, 0.01f), FRotator::ZeroRotator, false);
	}
	// ガラスの蓋と骨組み
	Lid = MakePart(TEXT("Lid"), Root, CubeMesh, FVector(L * 0.5f, 0.f, 20.f), FVector(L / 100.f, 0.27f, 0.15f), FRotator::ZeroRotator, false);
	Lid->CastShadow = false;
	FrameL = MakePart(TEXT("FrameL"), Root, CubeMesh, FVector(L * 0.5f, -14.f, 27.f), FVector(L / 100.f, 0.012f, 0.012f), FRotator::ZeroRotator, false);
	FrameR = MakePart(TEXT("FrameR"), Root, CubeMesh, FVector(L * 0.5f, 14.f, 27.f), FVector(L / 100.f, 0.012f, 0.012f), FRotator::ZeroRotator, false);
	for (int32 I = 0; I < 3; ++I)
	{
		FrameX[I] = MakePart(*FString::Printf(TEXT("FrameX%d"), I + 1), Root, CubeMesh, FVector(L * (I + 1) / 4.f, 0.f, 27.f), FVector(0.012f, 0.3f, 0.012f), FRotator::ZeroRotator, false);
	}
	// ---- 細部: 両端のドラム (ローラー)、側面の支柱、ボルト ----
	MakePart(TEXT("ConvRollerA"), Root, CylinderMesh, FVector(18.f, 0.f, 8.f), FVector(0.1f, 0.1f, 0.3f), FRotator(0.f, 0.f, 90.f), false);
	MakePart(TEXT("ConvRollerB"), Root, CylinderMesh, FVector(L - 18.f, 0.f, 8.f), FVector(0.1f, 0.1f, 0.3f), FRotator(0.f, 0.f, 90.f), false);
	for (int32 I = 1; I < 6; ++I)
	{
		AddBolt(*FString::Printf(TEXT("ConvPostL%dBolt"), I), Root, FVector(L * I / 6.f, -15.f, 12.f), 1.8f);
		AddBolt(*FString::Printf(TEXT("ConvPostR%dBolt"), I), Root, FVector(L * I / 6.f, 15.f, 12.f), 1.8f);
	}

	// 両端の接続部 (覆い): 他の機械の接続部と重なるとつながる
	CollarStart = MakePart(TEXT("CollarStart"), Root, CylinderMesh, FVector(8.f, 0.f, 20.f), FVector(0.34f, 0.34f, 0.16f), FRotator(90.f, 0.f, 0.f), false);
	CollarEnd = MakePart(TEXT("CollarEnd"), Root, CylinderMesh, FVector(L - 8.f, 0.f, 20.f), FVector(0.34f, 0.34f, 0.16f), FRotator(90.f, 0.f, 0.f), false);

	CardInstances = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("CardInstances"));
	CardInstances->SetupAttachment(Root);
	CardInstances->SetMobility(EComponentMobility::Movable);
	CardInstances->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	CardInstances->CastShadow = false;
	auto MakeInst = [this](const TCHAR* Name) -> UInstancedStaticMeshComponent*
	{
		UInstancedStaticMeshComponent* I = CreateDefaultSubobject<UInstancedStaticMeshComponent>(Name);
		I->SetupAttachment(Root);
		I->SetMobility(EComponentMobility::Movable);
		I->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		I->CastShadow = false;
		return I;
	};
	BandInstances = MakeInst(TEXT("BandInstances"));
	StrapInstances = MakeInst(TEXT("StrapInstances"));
	BoxInstances = MakeInst(TEXT("BoxInstances"));
}

void AJIPConveyor::SetLengthCm(float InLengthCm)
{
	LengthCm = FMath::Clamp(InLengthCm, 60.f, jip::ConveyorLengthCm);
	const float L = LengthCm;
	Belt->SetRelativeLocation(FVector(L * 0.5f, 0.f, 6.f));
	Belt->SetRelativeScale3D(FVector(L / 100.f, 0.25f, 0.12f));
	RailL->SetRelativeLocation(FVector(L * 0.5f, -14.f, 9.f));
	RailL->SetRelativeScale3D(FVector(L / 100.f, 0.03f, 0.18f));
	RailR->SetRelativeLocation(FVector(L * 0.5f, 14.f, 9.f));
	RailR->SetRelativeScale3D(FVector(L / 100.f, 0.03f, 0.18f));
	Lid->SetRelativeLocation(FVector(L * 0.5f, 0.f, 20.f));
	Lid->SetRelativeScale3D(FVector(L / 100.f, 0.27f, 0.15f));
	FrameL->SetRelativeLocation(FVector(L * 0.5f, -14.f, 27.f));
	FrameL->SetRelativeScale3D(FVector(L / 100.f, 0.012f, 0.012f));
	FrameR->SetRelativeLocation(FVector(L * 0.5f, 14.f, 27.f));
	FrameR->SetRelativeScale3D(FVector(L / 100.f, 0.012f, 0.012f));
	for (int32 I = 0; I < 3; ++I) { FrameX[I]->SetRelativeLocation(FVector(L * (I + 1) / 4.f, 0.f, 27.f)); }
	CollarEnd->SetRelativeLocation(FVector(L - 8.f, 0.f, 20.f));
	for (int32 I = 0; I < NumStripes; ++I) { Stripes[I]->SetRelativeLocation(FVector(L * I / NumStripes, 0.f, 12.1f)); }
	// 奥のローラーと、側面のボルトも長さに合わせる (置いていかない)
	TInlineComponentArray<UStaticMeshComponent*> Detail;
	GetComponents(Detail);
	for (UStaticMeshComponent* P : Detail)
	{
		const FString N = P->GetName();
		FVector Loc = P->GetRelativeLocation();
		if (N == TEXT("ConvRollerB")) { Loc.X = L - 18.f; P->SetRelativeLocation(Loc); }
		else if (N.StartsWith(TEXT("ConvPost")) && N.EndsWith(TEXT("Bolt")))
		{
			const int32 Idx = FCString::Atoi(*N.Mid(9, 1));   // "ConvPostL3Bolt" -> 3
			Loc.X = L * Idx / 6.f;
			P->SetRelativeLocation(Loc);
		}
	}
	// 短くなったぶん、載っているカードを手前へ詰める
	const float Travel = jip::ConveyorTravelCm(L);
	for (FItem& It : Items) { It.S = FMath::Min(It.S, Travel); }
	bItemsChanged = true;
}

void AJIPConveyor::BeginPlay()
{
	Super::BeginPlay();
	Paint(Belt, FLinearColor(0.04f, 0.04f, 0.045f), 0.7f, 0.2f);
	TInlineComponentArray<UStaticMeshComponent*> Parts;
	GetComponents(Parts);
	for (UStaticMeshComponent* P : Parts)
	{
		const FString N = P->GetName();
		if (N.StartsWith(TEXT("Rail"))) { Paint(P, FLinearColor(0.2f, 0.14f, 0.03f), 0.5f, 0.6f); }
		else if (N.StartsWith(TEXT("Stripe"))) { Paint(P, FLinearColor(0.05f, 0.05f, 0.05f), 0.6f, 0.f, FLinearColor(0.18f, 0.13f, 0.015f)); }
		else if (N.StartsWith(TEXT("Frame"))) { Paint(P, FLinearColor(0.6f, 0.6f, 0.62f), 0.3f, 0.8f); }
		else if (N.StartsWith(TEXT("Collar"))) { Paint(P, FLinearColor(0.8f, 0.55f, 0.05f), 0.3f, 0.7f, FLinearColor(0.3f, 0.2f, 0.f)); }
	}
	BandInstances->SetMaterial(0, AJIPEnvironment::MakeSolid(this, FLinearColor(1.f, 0.78f, 0.05f), 0.5f, 0.f, FLinearColor(0.7f, 0.45f, 0.02f)));                                        // 帯付きセットの束
	StrapInstances->SetMaterial(0, AJIPEnvironment::MakeSolid(this, FLinearColor(0.9f, 0.02f, 0.02f), 0.4f, 0.f, FLinearColor(2.5f, 0.05f, 0.05f)));   // 赤い帯
	BoxInstances->SetMaterial(0, AJIPEnvironment::MakeSolid(this, FLinearColor(0.95f, 0.38f, 0.04f), 0.6f, 0.f, FLinearColor(0.9f, 0.3f, 0.02f)));                                           // 紙箱
	if (UMaterialInstanceDynamic* Glass = AJIPEnvironment::MakeGlass(this, FLinearColor(0.6f, 0.85f, 1.f), 0.16f)) { Lid->SetMaterial(0, Glass); }
	else { Lid->SetVisibility(false); }   // M_Glass が無いときは骨組みだけ
}

void AJIPConveyor::AppendObstacles(TArray<FJIPObstacle>& Out) const
{
	// 蓋の上面まで (カードは蓋の上に乗る)
	Out.Add(BoxObstacle(FVector(LengthCm * 0.5f, 0.f, 0.f), LengthCm * 0.5f, 16.f, 28.f));
}

FVector AJIPConveyor::GetStartPort() const
{
	return GetActorTransform().TransformPosition(FVector(8.f, 0.f, 20.f));
}

FVector AJIPConveyor::GetEndPort() const
{
	return GetActorTransform().TransformPosition(FVector(LengthCm - 8.f, 0.f, 20.f));
}

void AJIPConveyor::GetInputPorts(TArray<FVector>& Out) const { Out.Add(GetStartPort()); }
void AJIPConveyor::GetOutputPorts(TArray<FVector>& Out) const { Out.Add(GetEndPort()); }

void AJIPConveyor::DrainCards(TArray<jip::Card>& Out)
{
	DrainPackedCards(Out);
	Items.Reset();
	BlockedSteps = 0;
	Packs = {};
	bItemsChanged = true;
}

bool AJIPConveyor::AcceptInput(const jip::Card& C, const jip::Pack& Contents)
{
	if (!jip::CanEnterBelt({ Items.GetData(), static_cast<size_t>(Items.Num()) }, jip::ConveyorTravelCm(LengthCm), C)) { return false; }
	Packs.Insert(Items.Num(), Contents);
	FItem It;
	It.Card = C;
	Items.Add(It);
	bItemsChanged = true;
	return true;
}

void AJIPConveyor::RefreshSink()
{
	const AJIPMachine* PreviousSink = Sink.Get();
	Sink.Reset();
	bSinkIsTray = false;
	const AJIPGameMode* GM = GetGM();
	if (!GM) { return; }
	const FVector EP = GetEndPort();
	float BestE = jip::ConnectorLinkCm;
	TArray<FVector>& Ports = PortScratch;
	for (AJIPMachine* M : GM->GetMachines())
	{
		if (!M || M == this) { continue; }
		// こちらの奥の端の接続部が、相手の入口の接続部に重なっていれば、そこへ送る
		Ports.Reset();
		M->GetInputPorts(Ports);
		for (const FVector& P : Ports)
		{
			const float D = static_cast<float>(FVector::Dist(P, EP));
			if (D < BestE) { BestE = D; Sink = M; }
		}
	}
	// 納品ボックス: 機械につながっていなければ、奥の端が近いとき納品口になる
	if (!Sink.IsValid() && GM->GetTray())
	{
		bSinkIsTray = FVector::Dist2D(GM->GetTray()->GetDeliveryPoint(), EP) < 160.f;
	}
	if (!Sink.IsValid() || Sink.Get() != PreviousSink) { BlockedSteps = 0; }
}

void AJIPConveyor::RefreshSource()
{
	Source.Reset();
	const AJIPGameMode* GM = GetGM();
	if (!GM) { return; }
	const FVector SP = GetStartPort();
	float BestS = jip::ConnectorLinkCm;
	TArray<FVector>& Ports = PortScratch;
	for (AJIPMachine* M : GM->GetMachines())
	{
		if (!M || M == this) { continue; }
		const AJIPConveyor* Upstream = Cast<AJIPConveyor>(M);
		if (Upstream && Upstream->GetSink() != this) { continue; }
		Ports.Reset();
		M->GetOutputPorts(Ports);
		for (const FVector& P : Ports)
		{
			const float D = static_cast<float>(FVector::Dist(P, SP));
			if (D < BestS) { BestS = D; Source = M; }
		}
	}
	// 両端の接続部の色: つながっていれば緑、つながっていなければ赤 (つないだつもりで離れているのに気づける)
	const int32 Vis = (Source.IsValid() ? 1 : 0) | ((Sink.IsValid() || bSinkIsTray) ? 2 : 0);
	if (Vis != LinkVisual)
	{
		LinkVisual = Vis;
		auto PaintCollar = [this](UStaticMeshComponent* C, bool bOn)
		{
			Paint(C, bOn ? FLinearColor(0.08f, 0.6f, 0.15f) : FLinearColor(0.75f, 0.12f, 0.04f), 0.3f, 0.6f,
				bOn ? FLinearColor(0.f, 0.5f, 0.08f) : FLinearColor(0.9f, 0.1f, 0.f));
		};
		PaintCollar(CollarStart, (Vis & 1) != 0);
		PaintCollar(CollarEnd, (Vis & 2) != 0);
	}
}

void AJIPConveyor::Advance(float Speed)
{
	bItemsMoved |= jip::AdvanceBelt({ Items.GetData(), static_cast<size_t>(Items.Num()) }, jip::ConveyorTravelCm(LengthCm), Speed);
}

void AJIPConveyor::PassEnd(AJIPGameMode& GM)
{
	if (Items.IsEmpty() || !jip::AtBeltEnd(Items[0], jip::ConveyorTravelCm(LengthCm))) { BlockedSteps = 0; return; }
	if (AJIPMachine* Dest = Sink.Get())
	{
		if (!Dest->AcceptInput(Items[0].Card, Packs.Front()))
		{
			// 固定刻みで連続して断られた時間だけ数える。
			if (!IsOutputBlocked()) { ++BlockedSteps; }
			return;
		}
	}
	else if (bSinkIsTray) { GM.DeliverCard(Items[0].Card); }
	else { BlockedSteps = 0; return; }
	BlockedSteps = 0;
	Items.RemoveAt(0, 1, EAllowShrinking::No);
	Packs.RemoveFront();
	bItemsChanged = true;
}

void AJIPConveyor::FeedStart(float Speed, int32 SpeedLevel)
{
	if (!Feed.Step()) { return; }
	AJIPMachine* In = Source.Get();
	const jip::Card* Next = In ? In->NextOutput() : nullptr;
	if (!Next || !jip::CanEnterBelt({ Items.GetData(), static_cast<size_t>(Items.Num()) }, jip::ConveyorTravelCm(LengthCm), *Next)) { return; }
	FItem It;
	jip::Pack Contents;
	if (!In->TakeOutput(It.Card, Contents)) { return; }
	if (In->GetKind() == jip::EMachine::Collector) { jip::MarkCollectorOutput(It.Card); }
	Packs.Insert(Items.Num(), Contents);
	Items.Add(It);
	bItemsChanged = true;
	Feed.Loaded(Speed, SpeedLevel);
}

void AJIPConveyor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const AJIPGameMode* GM = GetGM();
	const float L = LengthCm;
	const float Speed = jip::ConveyorSpeedCm(GM ? GM->GetSkills().Level(jip::ESkill::ConveyorSpeed) : 0) * (GM ? GM->GetBuffs().MachineSpeed : 1.f);

	// ベルトの縞: カードがのっている間だけ流れる
	StripeSpeed = FMath::FInterpTo(StripeSpeed, Items.Num() > 0 ? Speed : 0.f, DeltaSeconds, 4.f);
	StripePhase = FMath::Fmod(StripePhase + StripeSpeed * DeltaSeconds, L / NumStripes);
	for (int32 I = 0; I < NumStripes; ++I)
	{
		Stripes[I]->SetRelativeLocation(FVector(StripePhase + L * I / NumStripes, 0.f, 12.1f));
	}
	UpdateCardInstances();
}

// ベルトに載っているものを描く。カードは裏向きに寝かせる (ジョーカーも他と同じに見える)。
// 帯付きセットは「白い束 + 赤い帯」、箱は「茶色い紙箱」で、一目で区別できる
void AJIPConveyor::UpdateCardInstances()
{
	JIPPerf::FScope Perf(JIPPerf::Belt);
	const bool bCheckBelt = JIPPerf::bEnabled && BeltCheckTick++ % 120 == 0;
	if (bInstancesReady && !bItemsChanged && !bItemsMoved && !bCheckBelt) { return; }
	const AJIPGameMode* GM = GetGM();
	const AJIPCardField* Field = GM ? GM->GetField() : nullptr;
	if (!Field || !Field->GetCardMesh()) { return; }
	const int32 Cap = jip::ConveyorQueueCards;
	const FTransform Hidden(FQuat::Identity, FVector(0.f, 0.f, -500.f), FVector(0.001f));
	if (!bInstancesReady)
	{
		CardInstances->SetStaticMesh(Field->GetCardMesh());
		CardInstances->SetMaterial(0, Field->GetCardMaterial());
		CardInstances->SetNumCustomDataFloats(4);
		TArray<FTransform> Init;
		Init.Init(Hidden, Cap);
		CardInstances->AddInstances(Init, false, false);
		for (UInstancedStaticMeshComponent* I : { BandInstances.Get(), StrapInstances.Get(), BoxInstances.Get() })
		{
			I->SetStaticMesh(CubeMesh);
			I->AddInstances(Init, false, false);
		}
		bInstancesReady = true;
		bItemsChanged = true;
	}

	const FQuat Flip(FVector(1.f, 0.f, 0.f), PI);                      // 裏向き
	const FQuat Yaw(FVector(0.f, 0.f, 1.f), FMath::DegreesToRadians(-90.f)); // カードの長い辺をベルトの向きに
	// バラ・束・帯・箱。空いた枠にも一度だけ隠す変換を送る。
	UInstancedStaticMeshComponent* Parts[] = { CardInstances.Get(), BandInstances.Get(), StrapInstances.Get(), BoxInstances.Get() };
	auto Visible = [](const TArray<FItem>& List, int32 I, int32 Part)
	{
		if (!List.IsValidIndex(I)) { return false; }
		const jip::Card& C = List[I].Card;
		return C.IsBox() ? Part == 3 : (C.IsBandedSet() ? Part == 1 || Part == 2 : Part == 0);
	};
	auto MakeTransform = [&](int32 I, int32 Part)
	{
		const float X = 10.f + Items[I].S;
		if (Part == 3) { return FTransform(FQuat::Identity, FVector(X, 0.f, 15.9f), FVector(0.15f, 0.1f, 0.075f)); }
		if (Part == 1) { return FTransform(FQuat::Identity, FVector(X, 0.f, 13.6f), FVector(0.105f, 0.07f, 0.03f)); }
		if (Part == 2) { return FTransform(FQuat::Identity, FVector(X, 0.f, 13.65f), FVector(0.02f, 0.075f, 0.034f)); }
		const jip::Card& C = Items[I].Card;
		const float Jitter = FMath::DegreesToRadians(static_cast<float>((C.Rank * 7 + C.Suit * 3) % 9) - 4.f);
		return FTransform(FQuat(FVector(0.f, 0.f, 1.f), Jitter) * Yaw * Flip, FVector(X, 0.f, 12.8f));
	};
	const int32 End = FMath::Min(Cap, FMath::Max(Items.Num(), DisplayedItems.Num()));
	int32 Errors = 0;
	for (int32 Part = 0; Part < 4; ++Part)
	{
		UInstancedStaticMeshComponent* Inst = Parts[Part];
		if (bItemsChanged || bItemsMoved)
		{
			for (int32 I = 0; I <= End; ++I)
			{
				const bool bNow = I < End && Visible(Items, I, Part);
				const bool bOld = I < End && Visible(DisplayedItems, I, Part);
				const bool bChanged = bNow != bOld || (bNow && (Items[I].S != DisplayedItems[I].S ||
					(Part == 0 && (Items[I].Card.Rank != DisplayedItems[I].Card.Rank || Items[I].Card.Suit != DisplayedItems[I].Card.Suit))));
				if (bChanged) { BeltBatch.Add(bNow ? MakeTransform(I, Part) : Hidden); }
				else if (!BeltBatch.IsEmpty())
				{
					Inst->BatchUpdateInstancesTransforms(I - BeltBatch.Num(), BeltBatch, false, false, false);
					BeltBatch.Reset();
				}
			}
		}
		if (bCheckBelt)
		{
			JIPPerf::FComparison ComparePerf;
			for (int32 I = 0; I < Cap; ++I)
			{
				const FTransform Expected = Visible(Items, I, Part) ? MakeTransform(I, Part) : Hidden;
				if (!Inst->PerInstanceSMData.IsValidIndex(I) || !Inst->PerInstanceSMData[I].Transform.Equals(Expected.ToMatrixWithScale(), 1.e-6)) { ++Errors; }
			}
		}
	}
	if (bItemsChanged || bCheckBelt)
	{
		for (int32 I = 0; I < Items.Num() && I < Cap; ++I)
		{
			if (!Visible(Items, I, 0)) { continue; }
			const jip::Card& C = Items[I].Card;
			const float Data[4] = {
				static_cast<float>(jip::AtlasFrontIndex(C)),
				static_cast<float>(jip::AtlasBackIndex(C)),
				C.Condition == 0 ? 1.f : (C.Condition == 1 ? 0.35f : 0.f),
				0.f,
			};
			const auto& Actual = CardInstances->PerInstanceSMCustomData;
			if (!Actual.IsValidIndex(I * 4 + 3)) { ++Errors; continue; }
			for (int32 J = 0; J < 4; ++J)
			{
				if (Actual[I * 4 + J] == Data[J]) { continue; }
				if (bItemsChanged) { CardInstances->SetCustomData(I, TArrayView<const float>(Data, 4), false); }
				if (bCheckBelt && Actual[I * 4 + J] != Data[J]) { ++Errors; }
				break;
			}
		}
	}
	if (bCheckBelt) { JIPPerf::Check(JIPPerf::Belt, Errors); }
	if (bItemsChanged || bItemsMoved)
	{
		DisplayedItems.Reset(Items.Num());
		DisplayedItems.Append(Items);
		bItemsChanged = false;
		bItemsMoved = false;
	}
}

float AJIPConveyor::GetCardsPerSecond() const
{
	const AJIPGameMode* GM = GetGM();
	return jip::BeltFeed::CardsPerSecond(GM ? GM->GetSkills().Level(jip::ESkill::ConveyorSpeed) : 0, GM ? GM->GetBuffs().MachineSpeed : 1.f);
}

FString AJIPConveyor::GetStatus() const
{
	const bool bIn = Source.IsValid();
	const bool bOut = Sink.IsValid() || bSinkIsTray;
	const float Rate = GetCardsPerSecond();
	const FString OutName = IsOutputBlocked() ? MachineTr("downstream full", "下流が満杯")
		: bSinkIsTray ? MachineTr("delivery box", "納品ボックス") : MachineTr("linked", "つながっている");
	return jip::IsJapanese() ? FString::Printf(TEXT("コンベア %.1fm  入口 %s   出口 %s   速さ %.1f枚/秒   運搬中 %d枚"), LengthCm / 100.f, bIn ? TEXT("つながっている") : TEXT("なし (赤い印)"), bOut ? *OutName : TEXT("なし (赤い印)"), Rate, Items.Num())
		: FString::Printf(TEXT("Conveyor %.1f m  input %s   output %s   %.1f/s   carrying %d"), LengthCm / 100.f, bIn ? TEXT("linked") : TEXT("none (red mark)"), bOut ? *OutName : TEXT("none (red mark)"), Rate, Items.Num());
}

// ============================================================================
// カード仕分け機 (丸い IN の箱 + 浮いた本体 + 丸い OUT の箱)
// ============================================================================
AJIPSorter::AJIPSorter()
{
	Kind = jip::EMachine::Sorter;

	// 丸い箱: 床の円盤と、円に並べた12枚の壁。中の円柱の高さがカードの量
	auto MakeRoundBin = [this](const TCHAR* Prefix, float Y, UStaticMeshComponent*& OutFloor, UStaticMeshComponent*& OutFill)
	{
		const FString P(Prefix);
		OutFloor = MakePart(*(P + TEXT("Floor")), Root, CylinderMesh, FVector(0.f, Y, 2.f), FVector(BinRadiusCm * 2.f / 100.f, BinRadiusCm * 2.f / 100.f, 0.04f));
		constexpr int32 NumWalls = 12;
		const float WallR = BinRadiusCm - 2.f;
		const float WallW = 2.f * PI * WallR / NumWalls + 1.f;
		for (int32 K = 0; K < NumWalls; ++K)
		{
			const float A = 360.f * K / NumWalls;
			const float R = FMath::DegreesToRadians(A);
			UStaticMeshComponent* Wall = MakePart(*FString::Printf(TEXT("%sWall%d"), Prefix, K), Root, CubeMesh, FVector(FMath::Cos(R) * WallR, Y + FMath::Sin(R) * WallR, BinHeightCm * 0.5f + 2.f), FVector(0.03f, WallW / 100.f, BinHeightCm / 100.f), FRotator(0.f, A, 0.f));
			Wall->CastShadow = false;
		}
		OutFill = MakePart(*(P + TEXT("Fill")), Root, CylinderMesh, FVector(0.f, Y, 4.f), FVector(0.6f, 0.6f, 0.001f), FRotator::ZeroRotator, false);
	};
	{
		UStaticMeshComponent* Floor = nullptr;
		UStaticMeshComponent* Fill = nullptr;
		MakeRoundBin(TEXT("In"), -BinOffsetCm, Floor, Fill);
		InBin = Floor; InFill = Fill;
		MakeRoundBin(TEXT("Out"), BinOffsetCm, Floor, Fill);
		OutBin = Floor; OutFill = Fill;
	}

	// 本体は床から浮いている (下を、カードが通り抜けられる)
	Machine = MakePart(TEXT("Machine"), Root, CubeMesh, FVector(0.f, 0.f, 60.f), FVector(0.76f, 0.8f, 0.36f));
	Hover = MakePart(TEXT("Hover"), Root, CubeMesh, FVector(0.f, 0.f, 41.f), FVector(0.66f, 0.7f, 0.02f), FRotator::ZeroRotator, false);
	Panel = MakePart(TEXT("Panel"), Root, CubeMesh, FVector(39.f, 0.f, 62.f), FVector(0.02f, 0.5f, 0.2f), FRotator::ZeroRotator, false);

	// ---- 細部: 樽のたが・本体の通気口・ボルト・アンテナ・パイプのフランジ ----
	for (float Y : { -BinOffsetCm, BinOffsetCm })
	{
		const int32 Tag = Y < 0.f ? 0 : 1;
		AddFlange(*FString::Printf(TEXT("SortHoopA%d"), Tag), Root, FVector(0.f, Y, 7.f), BinRadiusCm * 2.f + 3.f, 2.2f);
		AddFlange(*FString::Printf(TEXT("SortHoopB%d"), Tag), Root, FVector(0.f, Y, 17.f), BinRadiusCm * 2.f + 3.f, 2.2f);
		AddFlange(*FString::Printf(TEXT("SortRim%d"), Tag), Root, FVector(0.f, Y, BinHeightCm + 2.f), BinRadiusCm * 2.f + 1.f, 2.f);
	}
	AddLouvers(TEXT("SortL"), Root, FVector(0.f, -40.8f, 49.f), FVector(0.f, 0.f, 5.5f), 5, FVector(48.f, 1.2f, 1.8f));
	AddLouvers(TEXT("SortR"), Root, FVector(0.f, 40.8f, 49.f), FVector(0.f, 0.f, 5.5f), 5, FVector(48.f, 1.2f, 1.8f));
	for (float X : { -34.f, 34.f }) { for (float Y : { -37.f, 37.f }) { AddBolt(*FString::Printf(TEXT("SortTop%d%dBolt"), X > 0, Y > 0), Root, FVector(X, Y, 78.5f), 2.2f); } }
	MakePart(TEXT("SortAntenna"), Root, CylinderMesh, FVector(-26.f, 28.f, 87.f), FVector(0.02f, 0.02f, 0.18f), FRotator::ZeroRotator, false);
	AddBolt(TEXT("SortAntennaTipBolt"), Root, FVector(-26.f, 28.f, 96.5f), 2.5f);
	// 素朴な箱型: 前面のセンサーレンズと、屋根の2本の排気筒
	AddFlange(TEXT("SortLensRing"), Root, FVector(39.f, 0.f, 82.f), 13.f, 1.5f, FRotator(90.f, 0.f, 0.f));
	MakePart(TEXT("SortLensEye"), Root, CylinderMesh, FVector(40.f, 0.f, 82.f), FVector(0.09f, 0.09f, 0.015f), FRotator(90.f, 0.f, 0.f), false);
	MakePart(TEXT("SortStackA"), Root, CylinderMesh, FVector(-20.f, -20.f, 88.f), FVector(0.08f, 0.08f, 0.2f), FRotator::ZeroRotator, false);
	MakePart(TEXT("SortStackB"), Root, CylinderMesh, FVector(-20.f, 20.f, 88.f), FVector(0.08f, 0.08f, 0.2f), FRotator::ZeroRotator, false);
	AddFlange(TEXT("SortPipeInTop"), Root, FVector(0.f, -BinOffsetCm, 43.f), 17.f, 2.5f);
	AddFlange(TEXT("SortPipeOutTop"), Root, FVector(0.f, BinOffsetCm, 43.f), 17.f, 2.5f);

	// 本体から、IN の樽と OUT の樽へ短いパイプを下ろす (本体は樽の上に浮いている)
	PipeInV = MakePart(TEXT("PipeInV"), Root, CylinderMesh, FVector(0.f, -BinOffsetCm, 32.f), FVector(0.14f, 0.14f, 0.26f), FRotator::ZeroRotator, false);
	PipeOutV = MakePart(TEXT("PipeOutV"), Root, CylinderMesh, FVector(0.f, BinOffsetCm, 32.f), FVector(0.14f, 0.14f, 0.26f), FRotator::ZeroRotator, false);

	BeaconRoot = CreateDefaultSubobject<USceneComponent>(TEXT("BeaconRoot"));
	BeaconRoot->SetupAttachment(Root);
	BeaconRoot->SetRelativeLocation(FVector(0.f, 0.f, 80.f));
	BeaconDome = MakePart(TEXT("BeaconDome"), BeaconRoot, SphereMesh, FVector(0.f, 0.f, 8.f), FVector(0.24f, 0.24f, 0.24f), FRotator::ZeroRotator, false);
	BeaconBar = MakePart(TEXT("BeaconBar"), BeaconRoot, CubeMesh, FVector(0.f, 0.f, 8.f), FVector(0.45f, 0.05f, 0.05f), FRotator::ZeroRotator, false);

	// 箱の名札 (プレイヤーの方を向く)
	InLabel = CreateDefaultSubobject<UTextRenderComponent>(TEXT("InLabel"));
	InLabel->SetupAttachment(Root);
	InLabel->SetRelativeLocation(FVector(0.f, -BinOffsetCm, 100.f));
	InLabel->SetText(FText::FromString(TEXT("IN")));
	InLabel->SetWorldSize(28.f);
	InLabel->SetHorizontalAlignment(EHTA_Center);
	InLabel->SetTextRenderColor(FColor(255, 170, 40));
	OutLabel = CreateDefaultSubobject<UTextRenderComponent>(TEXT("OutLabel"));
	OutLabel->SetupAttachment(Root);
	OutLabel->SetRelativeLocation(FVector(0.f, BinOffsetCm, 100.f));
	OutLabel->SetText(FText::FromString(TEXT("OUT")));
	OutLabel->SetWorldSize(28.f);
	OutLabel->SetHorizontalAlignment(EHTA_Center);
	OutLabel->SetTextRenderColor(FColor(60, 230, 190));

	BeaconLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("BeaconLight"));
	BeaconLight->SetupAttachment(BeaconRoot);
	BeaconLight->SetRelativeLocation(FVector(0.f, 0.f, 20.f));
	BeaconLight->SetIntensityUnits(ELightUnits::Candelas);
	BeaconLight->SetIntensity(0.f);
	BeaconLight->SetLightColor(FLinearColor(1.f, 0.1f, 0.05f));
	BeaconLight->SetAttenuationRadius(500.f);
	BeaconLight->SetCastShadows(false);
}

void AJIPSorter::BeginPlay()
{
	Super::BeginPlay();
	// 箱の壁・床をまとめて塗る
	TInlineComponentArray<UStaticMeshComponent*> Parts;
	GetComponents(Parts);
	for (UStaticMeshComponent* P : Parts)
	{
		const FString N = P->GetName();
		// 仕分け前の箱 (IN) はオレンジ、仕分け後の箱 (OUT) は青緑
		if (N.Contains(TEXT("Wall")) || N.Contains(TEXT("Floor")))
		{
			Paint(P, N.StartsWith(TEXT("In")) ? FLinearColor(0.55f, 0.25f, 0.03f) : FLinearColor(0.03f, 0.35f, 0.3f), 0.5f, 0.4f);
		}
		else if (N.Contains(TEXT("SortStack"))) { Paint(P, FLinearColor(0.14f, 0.14f, 0.16f), 0.45f, 0.8f); }
	}
	Paint(InFill, FLinearColor(0.75f, 0.72f, 0.62f), 0.8f);
	Paint(OutFill, FLinearColor(0.85f, 0.85f, 0.9f), 0.8f);
	Paint(Machine, FLinearColor(0.32f, 0.22f, 0.4f), 0.45f, 0.5f);
	Paint(Hover, FLinearColor::Black, 0.3f, 0.f, FLinearColor(0.2f, 1.2f, 2.5f));
	Paint(PipeInV, FLinearColor(0.55f, 0.25f, 0.03f), 0.35f, 0.7f);
	Paint(PipeOutV, FLinearColor(0.03f, 0.35f, 0.3f), 0.35f, 0.7f);
	PanelMat = Paint(Panel, FLinearColor::Black, 0.3f, 0.f, FLinearColor(3.f, 0.2f, 0.1f));
	DomeMat = Paint(BeaconDome, FLinearColor(0.1f, 0.f, 0.f), 0.2f, 0.f, FLinearColor::Black);
	Paint(BeaconBar, FLinearColor::Black, 0.3f, 0.f, FLinearColor(40.f, 3.f, 1.f));
	BeaconBar->SetVisibility(false);
}

FVector AJIPSorter::PartLocation(EPart Part) const
{
	switch (Part)
	{
	case EPart::Input: return GetActorTransform().TransformPosition(FVector(0.f, -BinOffsetCm, 0.f));
	case EPart::Output: return GetActorTransform().TransformPosition(FVector(0.f, BinOffsetCm, 0.f));
	default: return GetActorLocation();
	}
}

AJIPSorter::EPart AJIPSorter::NearestPart(const FVector& PlayerLocation) const
{
	// IN と OUT の樽はすぐ隣なので、近い方の樽。本体は、ジョーカーが詰まっているときだけ (本体のすぐ近くにいるとき)
	EPart Best = EPart::None;
	float BestD = 190.f;
	for (EPart P : { EPart::Input, EPart::Output })
	{
		const float D = FVector::Dist2D(PlayerLocation, PartLocation(P));
		if (D < BestD) { BestD = D; Best = P; }
	}
	if (Model.StuckJokers() > 0 && FVector::Dist2D(PlayerLocation, GetActorLocation()) < 230.f)
	{
		Best = EPart::Machine;   // ジョーカーが止まっているときは、本体の近くなら、まずそれを取り出せる
	}
	return Best;
}

bool AJIPSorter::IsInReach(const FVector& PlayerLocation) const
{
	return NearestPart(PlayerLocation) != EPart::None;
}

void AJIPSorter::AppendObstacles(TArray<FJIPObstacle>& Out) const
{
	// 本体は樽の上に浮いているので、床から42cmまでは通り抜けられる (樽は別に当たる)
	FJIPObstacle Body = BoxObstacle(FVector::ZeroVector, 38.f, 40.f, 78.f);
	Body.Bottom = 42.f;
	Out.Add(Body);
	Out.Add(RoundObstacle(FVector(0.f, -BinOffsetCm, 0.f), BinRadiusCm + 2.f, BinHeightCm + 2.f));
	Out.Add(RoundObstacle(FVector(0.f, BinOffsetCm, 0.f), BinRadiusCm + 2.f, BinHeightCm + 2.f));
}

// 接続部は樽そのもの: コンベアの端の接続部が、樽の外側のふちに重なるとつながる
void AJIPSorter::GetInputPorts(TArray<FVector>& Out) const
{
	Out.Add(GetActorTransform().TransformPosition(FVector(0.f, -(BinOffsetCm + BinRadiusCm), 14.f)));
}

void AJIPSorter::GetOutputPorts(TArray<FVector>& Out) const
{
	Out.Add(GetActorTransform().TransformPosition(FVector(0.f, BinOffsetCm + BinRadiusCm, 14.f)));
}

void AJIPSorter::DrainCards(TArray<jip::Card>& Out)
{
	DrainPackedCards(Out);
	Model = jip::SorterModel();
}

bool AJIPSorter::TakeOutput(jip::Card& Out, jip::Pack& Contents)
{
	// 仕分け後の箱の先頭 (並びの小さい順) から1枚
	if (Model.Out.empty()) { return false; }
	Out = Model.Out.front();
	Contents = Model.OutPacks.RemoveFront();
	Model.Out.erase(Model.Out.begin());
	return true;
}

int AJIPSorter::ReceiveCard(const jip::Card& C)
{
	return Model.Accept(C, {}) ? 1 : 0;
}

void AJIPSorter::StepMachine(float DeltaSeconds)
{
	AJIPGameMode* GM = GetGM();
	const bool bPlaying = GM && GM->GetPhase() == EJIPPhase::Playing;

	if (bPlaying && bEnabled && bPowered && PowerFactor > 0.01f && Model.HasWork())
	{
		const float Rate = jip::SorterCardsPerSec(GM->GetSkills().Level(jip::ESkill::SorterSpeed)) * PowerFactor;
		Model.Step(DeltaSeconds, Rate * GM->GetBuffs().MachineSpeed);
	}
}

void AJIPSorter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const bool bWorking = bEnabled && bPowered && PowerFactor > 0.01f && Model.HasWork();

	// 箱の中のカードの量 (円柱の高さ)
	const float FIn = FMath::Clamp(static_cast<float>(Model.InputCount()) / static_cast<float>(jip::SorterBoxCapacity), 0.f, 1.f);
	const float FOut = FMath::Clamp(static_cast<float>(Model.OutputCount()) / static_cast<float>(jip::SorterBoxCapacity), 0.f, 1.f);
	const float FillMax = BinHeightCm - 4.f;
	InFill->SetRelativeScale3D(FVector(0.6f, 0.6f, FMath::Max(0.001f, FillMax / 100.f * FIn)));
	InFill->SetRelativeLocation(FVector(0.f, -BinOffsetCm, 4.f + FillMax * 0.5f * FIn));
	OutFill->SetRelativeScale3D(FVector(0.6f, 0.6f, FMath::Max(0.001f, FillMax / 100.f * FOut)));
	OutFill->SetRelativeLocation(FVector(0.f, BinOffsetCm, 4.f + FillMax * 0.5f * FOut));

	// 名札をプレイヤーの方へ向ける
	if (const APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		if (const APawn* Pawn = PC->GetPawn())
		{
			const float Yaw = (Pawn->GetActorLocation() - GetActorLocation()).Rotation().Yaw;
			InLabel->SetWorldRotation(FRotator(0.f, Yaw, 0.f));
			OutLabel->SetWorldRotation(FRotator(0.f, Yaw, 0.f));
		}
	}

	Working = FMath::FInterpTo(Working, bWorking ? 1.f : 0.f, DeltaSeconds, 5.f);
	const float T = GetWorld()->GetTimeSeconds();
	Machine->SetRelativeLocation(FVector(0.f, 0.f, 60.f + 0.4f * Working * FMath::Sin(T * 60.f)));

	// 表示灯: 電力なし = 赤 / 待機 = 緑 (弱) / 仕分け中 = 緑
	if (!bEnabled) { SetEmissive(PanelMat, FLinearColor(0.15f, 0.15f, 0.16f)); }   // OFF = 消灯
	else if (!bPowered) { SetEmissive(PanelMat, FLinearColor(3.f, 0.2f, 0.1f)); }
	else if (Model.HasWork() && PowerFactor < 0.99f) { SetEmissive(PanelMat, FLinearColor(3.f, 1.6f, 0.1f)); }   // 電力不足 = 黄
	else { SetEmissive(PanelMat, FLinearColor(0.2f, 0.8f, 0.3f) * (1.f + 3.f * Working)); }

	// ジョーカーが見つかったら、パトランプを回して音で知らせる
	const bool bAlarm = Model.StuckJokers() > 0;
	if (bAlarm)
	{
		BeaconAngle = FMath::Fmod(BeaconAngle + 420.f * DeltaSeconds, 360.f);
		BeaconRoot->SetRelativeRotation(FRotator(0.f, BeaconAngle, 0.f));
		BeaconBar->SetVisibility(true);
		SetEmissive(DomeMat, FLinearColor(30.f, 1.5f, 0.5f));
		BeaconLight->SetIntensity(14.f);
		AlarmTimer -= DeltaSeconds;
		if (AlarmTimer <= 0.f)
		{
			AlarmTimer = 1.3f;
			JIPAudio::PlayAt(this, EJIPSound::Hand1, GetActorLocation(), 0.5f, 1.9f, 300.f, 230.f);
		}
	}
	else
	{
		BeaconBar->SetVisibility(false);
		SetEmissive(DomeMat, FLinearColor::Black);
		BeaconLight->SetIntensity(0.f);
		AlarmTimer = 0.f;
	}
}

bool AJIPSorter::Interact(AJIPGameMode* GM, const FVector& PlayerLocation)
{
	if (!GM) { return false; }
	const EPart Part = NearestPart(PlayerLocation);
	switch (Part)
	{
	case EPart::Machine:
	{
		jip::Card J;
		if (!Model.TakeJoker(J)) { return false; }
		GM->ReportJokerFound(J.JokerId);   // 手で取り出したとき、見つけたことになる
		return true;
	}
	case EPart::Input:
	{
		std::vector<jip::Card>& Held = GM->HeldMutable();
		if (Held.empty())
		{
			JIPAudio::Play(GM, EJIPSound::Error, 0.4f);
			GM->AddToast(MachineTr("You're not carrying any cards.", "運ぶカードを持っていない"), FLinearColor(0.8f, 0.8f, 0.8f), 2.f);
			return true;
		}
		const int32 N = Model.DepositFrom(Held, &GM->HeldPackages());
		if (N <= 0)
		{
			JIPAudio::Play(GM, EJIPSound::Error, 0.4f);
			GM->AddToast(MachineTr("The input box is full.", "仕分け前の箱がいっぱい"), FLinearColor(1.f, 0.7f, 0.4f), 2.f);
			return true;
		}
		JIPAudio::Play(GM, EJIPSound::Deposit, 0.6f);
		GM->AddToast(jip::IsJapanese() ? FString::Printf(TEXT("仕分け前の箱に %d枚 入れた"), N) : FString::Printf(TEXT("Put %d cards in the input box"), N), FLinearColor(0.8f, 0.7f, 1.f), 2.f);
		return true;
	}
	case EPart::Output:
	{
		if (Model.OutputCount() <= 0)
		{
			JIPAudio::Play(GM, EJIPSound::Error, 0.4f);
			GM->AddToast(MachineTr("Nothing sorted yet.", "仕分け済みのカードはまだ無い"), FLinearColor(0.8f, 0.8f, 0.8f), 2.f);
			return true;
		}
		const int32 Room = GM->GetHeldRoom();
		if (Room <= 0)
		{
			JIPAudio::Play(GM, EJIPSound::Error, 0.4f);
			GM->AddToast(MachineTr("Your box is full. Drop cards at the Discard Tray [Q].", "箱がいっぱい。ディスカードトレイで降ろそう [Q]"), FLinearColor(1.f, 0.6f, 0.4f), 2.5f);
			return true;
		}
		const int32 N = Model.TakeTo(GM->HeldMutable(), Room, &GM->HeldPackages());
		JIPAudio::Play(GM, EJIPSound::Pickup, 0.8f);
		GM->AddToast(jip::IsJapanese() ? FString::Printf(TEXT("仕分け後の箱から %d枚 取り出した"), N) : FString::Printf(TEXT("Took %d sorted cards"), N), FLinearColor(0.8f, 0.7f, 1.f), 2.f);
		return true;
	}
	default:
		return false;
	}
}

FString AJIPSorter::GetPrompt(const AJIPGameMode* GM, const FVector& PlayerLocation) const
{
	if (!GM) { return FString(); }
	switch (NearestPart(PlayerLocation))
	{
	case EPart::Machine:
		if (Model.StuckJokers() > 0)
		{
			return MachineTr("[Q] A Joker is stuck inside! Take it out", "[Q] 中にジョーカーが詰まっている! 取り出す");
		}
		return GetStatus();
	case EPart::Input:
		return jip::IsJapanese() ? FString::Printf(TEXT("[Q] 持っているカードを IN (仕分け前の箱) に入れる  (%d / %d)"), Model.InputCount(), jip::SorterBoxCapacity)
			: FString::Printf(TEXT("[Q] Put your cards in the input box  (%d / %d)"), Model.InputCount(), jip::SorterBoxCapacity);
	case EPart::Output:
		return jip::IsJapanese() ? FString::Printf(TEXT("[Q] OUT (仕分け後の箱) から取り出す  (%d枚)"), Model.OutputCount())
			: FString::Printf(TEXT("[Q] Take sorted cards  (%d)"), Model.OutputCount());
	default:
		return FString();
	}
}

FString AJIPSorter::GetStatus() const
{
	const AJIPGameMode* GM = GetGM();
	const int32 Lv = GM ? GM->GetSkills().Level(jip::ESkill::SorterSpeed) : 0;
	const float Rate = jip::SorterCardsPerSec(Lv);
	if (Model.StuckJokers() > 0)
	{
		return MachineTr("Card Sorter  JOKER DETECTED!  Stand near it and press [Q] to take it out", "カード仕分け機  ジョーカーを検出!  本体の近くで [Q] を押すと取り出せる");
	}
	const FString State = PowerStateText();
	return jip::IsJapanese() ? FString::Printf(TEXT("カード仕分け機  %s   IN(前) %d  OUT(後) %d   %.0f枚/秒"), *State, Model.InputCount(), Model.OutputCount(), Rate)
		: FString::Printf(TEXT("Card Sorter  %s   in %d  out %d   %.0f/s"), *State, Model.InputCount(), Model.OutputCount(), Rate);
}

// ============================================================================
// ドローン基地
// ============================================================================
AJIPDroneBase::AJIPDroneBase()
	: Bin(jip::DroneBoxCapacity(0))
{
	Kind = jip::EMachine::DroneBase;

	Pad = MakePart(TEXT("Pad"), Root, CylinderMesh, FVector(0.f, 0.f, 5.f), FVector(1.14f, 1.14f, 0.1f));
	PadRing = MakePart(TEXT("PadRing"), Root, CylinderMesh, FVector(0.f, 0.f, 10.5f), FVector(0.8f, 0.8f, 0.01f), FRotator::ZeroRotator, false);
	BoxBody = MakePart(TEXT("BoxBody"), Root, CubeMesh, FVector(-62.f, 0.f, 20.f), FVector(0.5f, 0.5f, 0.4f));
	BoxLid = MakePart(TEXT("BoxLid"), Root, CubeMesh, FVector(-62.f, 0.f, 41.f), FVector(0.54f, 0.54f, 0.04f), FRotator::ZeroRotator, false);
	PortBall = MakePart(TEXT("PortBall"), Root, SphereMesh, FVector(-95.f, 0.f, 20.f), FVector(0.24f), FRotator::ZeroRotator, false);
	Lamp = MakePart(TEXT("Lamp"), Root, SphereMesh, FVector(-36.f, 0.f, 36.f), FVector(0.09f), FRotator::ZeroRotator, false);
	Gauge = MakePart(TEXT("Gauge"), Root, CubeMesh, FVector(-36.f, 0.f, 24.f), FVector(0.02f, 0.4f, 0.05f), FRotator::ZeroRotator, false);

	// ---- 細部: 台のふち・H マーク・着陸灯・箱の補強・ちょうつがい・アンテナ ----
	AddFlange(TEXT("PadRim"), Root, FVector(0.f, 0.f, 10.2f), 118.f, 1.5f);
	MakePart(TEXT("PadMarkA"), Root, CubeMesh, FVector(0.f, -9.f, 10.8f), FVector(0.3f, 0.045f, 0.004f), FRotator::ZeroRotator, false);
	MakePart(TEXT("PadMarkB"), Root, CubeMesh, FVector(0.f, 9.f, 10.8f), FVector(0.3f, 0.045f, 0.004f), FRotator::ZeroRotator, false);
	MakePart(TEXT("PadMarkC"), Root, CubeMesh, FVector(0.f, 0.f, 10.8f), FVector(0.045f, 0.2f, 0.004f), FRotator::ZeroRotator, false);
	for (int32 I = 0; I < 4; ++I)
	{
		const float A = PI * 0.25f + I * PI * 0.5f;
		MakePart(*FString::Printf(TEXT("PadLight%d"), I), Root, SphereMesh, FVector(FMath::Cos(A) * 52.f, FMath::Sin(A) * 52.f, 11.f), FVector(0.05f), FRotator::ZeroRotator, false);
	}
	for (float X : { -86.f, -38.f }) { for (float Y : { -26.f, 26.f }) { MakePart(*FString::Printf(TEXT("BoxPost%d%d"), X > -60.f, Y > 0.f), Root, CubeMesh, FVector(X, Y, 20.f), FVector(0.03f, 0.03f, 0.42f), FRotator::ZeroRotator, false); } }
	MakePart(TEXT("BoxHingeA"), Root, CubeMesh, FVector(-86.f, -14.f, 42.f), FVector(0.03f, 0.06f, 0.03f), FRotator::ZeroRotator, false);
	MakePart(TEXT("BoxHingeB"), Root, CubeMesh, FVector(-86.f, 14.f, 42.f), FVector(0.03f, 0.06f, 0.03f), FRotator::ZeroRotator, false);
	MakePart(TEXT("BaseAntenna"), Root, CylinderMesh, FVector(-50.f, 22.f, 60.f), FVector(0.02f, 0.02f, 0.4f), FRotator::ZeroRotator, false);
	AddBolt(TEXT("BaseAntennaTipBolt"), Root, FVector(-50.f, 22.f, 80.f), 2.8f);

	// ドローン (離着陸台の上。飛ぶときは DroneRoot ごと動かす)
	DroneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("DroneRoot"));
	DroneRoot->SetupAttachment(Root);
	DroneBody = MakePart(TEXT("DroneBody"), DroneRoot, SphereMesh, FVector::ZeroVector, FVector(0.26f, 0.26f, 0.16f), FRotator::ZeroRotator, false);
	ArmA = MakePart(TEXT("ArmA"), DroneRoot, CubeMesh, FVector(0.f, 0.f, 4.f), FVector(0.62f, 0.04f, 0.025f), FRotator(0.f, 45.f, 0.f), false);
	ArmB = MakePart(TEXT("ArmB"), DroneRoot, CubeMesh, FVector(0.f, 0.f, 4.f), FVector(0.62f, 0.04f, 0.025f), FRotator(0.f, -45.f, 0.f), false);
	const FVector RotorPos[4] = { FVector(22.f, 22.f, 7.f), FVector(22.f, -22.f, 7.f), FVector(-22.f, 22.f, 7.f), FVector(-22.f, -22.f, 7.f) };
	for (int32 I = 0; I < 4; ++I)
	{
		// プロペラ: 2枚羽 (細長い板) を回す。腕の先には小さなモーター
		Rotors[I] = MakePart(*FString::Printf(TEXT("Rotor%d"), I), DroneRoot, CubeMesh, RotorPos[I] + FVector(0.f, 0.f, 3.f), FVector(0.3f, 0.025f, 0.006f), FRotator::ZeroRotator, false);
		MakePart(*FString::Printf(TEXT("Motor%d"), I), DroneRoot, CylinderMesh, RotorPos[I], FVector(0.06f, 0.06f, 0.05f), FRotator::ZeroRotator, false);
	}
	// ドローンの細部: 下向きのカメラ (レンズ) と、4本の脚
	MakePart(TEXT("DroneLens"), DroneRoot, SphereMesh, FVector(8.f, 0.f, -3.f), FVector(0.07f), FRotator::ZeroRotator, false);
	for (int32 I = 0; I < 4; ++I)
	{
		const float SX = (I % 2 ? 1.f : -1.f), SY = (I < 2 ? 1.f : -1.f);
		MakePart(*FString::Printf(TEXT("DroneLegAntenna%d"), I), DroneRoot, CylinderMesh, FVector(SX * 14.f, SY * 14.f, -4.f), FVector(0.015f, 0.015f, 0.1f), FRotator::ZeroRotator, false);
	}

	DroneLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("DroneLight"));
	DroneLight->SetupAttachment(DroneRoot);
	DroneLight->SetRelativeLocation(FVector(0.f, 0.f, -12.f));
	DroneLight->SetIntensityUnits(ELightUnits::Candelas);
	DroneLight->SetIntensity(0.f);
	DroneLight->SetLightColor(FLinearColor(0.4f, 0.8f, 1.f));
	DroneLight->SetAttenuationRadius(260.f);
	DroneLight->SetCastShadows(false);
}

void AJIPDroneBase::BeginPlay()
{
	Super::BeginPlay();
	Paint(Pad, FLinearColor(0.1f, 0.1f, 0.12f), 0.5f, 0.5f);
	Paint(PadRing, FLinearColor::Black, 0.4f, 0.f, FLinearColor(0.2f, 0.8f, 1.8f));
	Paint(BoxBody, FLinearColor(0.12f, 0.3f, 0.42f), 0.45f, 0.4f);
	Paint(BoxLid, FLinearColor(0.08f, 0.08f, 0.1f), 0.4f, 0.6f);
	Paint(PortBall, FLinearColor(0.8f, 0.55f, 0.05f), 0.3f, 0.7f, FLinearColor(0.3f, 0.2f, 0.f));
	LampMat = Paint(Lamp, FLinearColor::Black, 0.3f, 0.f, FLinearColor(3.f, 0.2f, 0.1f));
	Paint(Gauge, FLinearColor::Black, 0.4f, 0.f, FLinearColor(0.4f, 1.5f, 3.f));
	Paint(DroneBody, FLinearColor(0.85f, 0.85f, 0.88f), 0.35f, 0.4f);
	Paint(ArmA, FLinearColor(0.1f, 0.1f, 0.1f), 0.5f, 0.5f);
	Paint(ArmB, FLinearColor(0.1f, 0.1f, 0.1f), 0.5f, 0.5f);
	for (int32 I = 0; I < 4; ++I) { Paint(Rotors[I], FLinearColor(0.12f, 0.12f, 0.14f), 0.4f, 0.2f); }
	{
		TInlineComponentArray<UStaticMeshComponent*> Parts;
		GetComponents(Parts);
		for (UStaticMeshComponent* P : Parts) { if (P->GetName().StartsWith(TEXT("Motor"))) { Paint(P, FLinearColor(0.35f, 0.36f, 0.4f), 0.35f, 0.7f); } }
	}
	DronePos = PadPos();
	DroneRoot->SetWorldLocation(DronePos);
}

FVector AJIPDroneBase::PadPos() const
{
	return GetActorLocation() + FVector(0.f, 0.f, 16.f);
}

float AJIPDroneBase::GetRangeCm() const
{
	const AJIPGameMode* GM = GetGM();
	return jip::DroneRangeCm(GM ? GM->GetSkills().Level(jip::ESkill::DroneRange) : 0);
}

int32 AJIPDroneBase::CargoCap() const
{
	const AJIPGameMode* GM = GetGM();
	return jip::DroneCapacity(GM ? GM->GetSkills().Level(jip::ESkill::DroneCap) : 0);
}

void AJIPDroneBase::AppendObstacles(TArray<FJIPObstacle>& Out) const
{
	Out.Add(RoundObstacle(FVector::ZeroVector, jip::DroneBaseRadiusCm, 12.f));
	Out.Add(BoxObstacle(FVector(-62.f, 0.f, 0.f), 27.f, 27.f, 43.f));
}

void AJIPDroneBase::GetOutputPorts(TArray<FVector>& Out) const
{
	Out.Add(GetActorTransform().TransformPosition(FVector(-95.f, 0.f, 20.f)));
}

bool AJIPDroneBase::TakeOutput(jip::Card& Out, jip::Pack& Contents)
{
	if (!Bin.TakeOldest(Out)) { Contents.clear(); return false; }
	Contents = LoadedPacks.RemoveFront();
	return true;
}

void AJIPDroneBase::PeekCards(TArray<jip::Card>& Out) const
{
	for (const jip::Card& C : Bin.Cards) { Out.Add(C); }
	if (LoadedPacks.IsEmpty()) { Out.Append(Cargo); return; }
	// LoadedPacks は箱の後ろに荷下ろし順 (末尾から) で並ぶ
	for (int32 I = Cargo.Num() - 1; I >= 0; --I) { Out.Add(Cargo[I]); }
}

void AJIPDroneBase::DrainCards(TArray<jip::Card>& Out)
{
	if (LoadedPacks.IsEmpty()) { PeekCards(Out); }
	else
	{
		TArray<jip::Card> Items;
		for (const jip::Card& C : Bin.Cards) { Items.Add(C); }
		for (int32 I = Cargo.Num() - 1; I >= 0; --I) { Items.Add(Cargo[I]); }
		ExpandMachineCards(LoadedPacks, Items, Out);
		LoadedPacks = {};
	}
	Bin.Cards.clear();
	Cargo.Reset();
}

FString AJIPDroneBase::StateText() const
{
	switch (State)
	{
	case EState::Docked: return Bin.Room() <= 0 ? MachineTr("box full", "箱が満タン") : MachineTr("standby", "待機中");
	case EState::TakingOff: return MachineTr("taking off", "離陸");
	case EState::ToTarget: return MachineTr("heading out", "回収に向かう");
	case EState::Collecting: return MachineTr("collecting", "回収中");
	case EState::Returning: return MachineTr("returning", "帰還中");
	default: return MachineTr("landing", "着陸");
	}
}

void AJIPDroneBase::Recall()
{
	Target = FVector::ZeroVector;
	if (State == EState::Docked) { DronePos = PadPos(); CheckTimer = 0.f; }
	else { State = EState::Returning; }
}

void AJIPDroneBase::StepMachine(float DeltaSeconds)
{
	AJIPGameMode* GM = GetGM();
	AJIPCardField* Field = GetField();
	const bool bPlaying = GM && Field && GM->GetPhase() == EJIPPhase::Playing;
	Bin.SetCapacity(jip::DroneBoxCapacity(GM ? GM->GetSkills().Level(jip::ESkill::DroneBox) : 0));

	const FVector Pad3 = PadPos();
	const float Range = GetRangeCm();
	const int32 Cap = CargoCap();
	const bool bCanFly = bEnabled && bPowered && PowerFactor > 0.01f;
	// 電力が落ちても、飛んでいるドローンはゆっくり帰ってくる
	const AJIPGameMode* SkGM = GetGM();
	const int32 RangeLv = SkGM ? SkGM->GetSkills().Level(jip::ESkill::DroneRange) : 0;
	const int32 CapLv = SkGM ? SkGM->GetSkills().Level(jip::ESkill::DroneCap) : 0;
	const float Speed = jip::DroneSpeedCm(RangeLv) * FMath::Max(bPowered ? PowerFactor : 0.f, 0.35f);

	if (bPlaying)
	{
		if (!bCanFly && (State == EState::TakingOff || State == EState::ToTarget || State == EState::Collecting)) { Recall(); }
		switch (State)
		{
		case EState::Docked:
			DronePos = Pad3;
			if (Cargo.Num() > 0)
			{
				// 荷下ろし: 箱に空きがある間、毎秒60枚ずつ
				if (Bin.Room() > 0)
				{
					UnloadAccum += 60.f * DeltaSeconds;
					int32 N = FMath::FloorToInt(UnloadAccum);
					UnloadAccum -= static_cast<float>(N);
					while (N > 0 && Cargo.Num() > 0 && Bin.Room() > 0)
					{
						Bin.Add(Cargo.Pop(EAllowShrinking::No));
						--N;
					}
				}
			}
			else if (bCanFly && Bin.Room() > 0)
			{
				// 箱に空きがあって、範囲内にカードがあれば飛び立つ (箱が満タンなら飛び立たない)
				CheckTimer -= DeltaSeconds;
				if (CheckTimer <= 0.f)
				{
					CheckTimer = 0.6f;
					if (Field->FindCollectPoint(GetActorLocation(), Range, Target)) { State = EState::TakingOff; }
				}
			}
			break;

		case EState::TakingOff:
			{
				// 離陸はゆっくり始めて、少しずつ速くなる
				const float Height = static_cast<float>(DronePos.Z - Pad3.Z);
				const float Rise = FMath::Clamp(25.f + Height * 1.1f, 25.f, 150.f);
				DronePos.Z = FMath::FInterpConstantTo(static_cast<float>(DronePos.Z), static_cast<float>(Pad3.Z) + jip::DroneCruiseCm, DeltaSeconds, Rise);
			}
			if (DronePos.Z >= Pad3.Z + jip::DroneCruiseCm - 5.f) { State = EState::ToTarget; }
			break;

		case EState::ToTarget:
		{
			const float D2 = static_cast<float>(FVector::Dist2D(DronePos, Target));
			const float HoverZ = static_cast<float>(Target.Z) + jip::DroneHoverCm;
			const float DesiredZ = D2 > 250.f ? static_cast<float>(Pad3.Z) + jip::DroneCruiseCm : HoverZ;
			DronePos = FMath::VInterpConstantTo(DronePos, FVector(Target.X, Target.Y, DesiredZ), DeltaSeconds, Speed);
			if (D2 < 30.f && FMath::Abs(static_cast<float>(DronePos.Z) - HoverZ) < 20.f)
			{
				State = EState::Collecting;
				RetargetTimer = 0.4f;
				IdleCollect = 0.f;
			}
			break;
		}

		case EState::Collecting:
		{
			DronePos = FMath::VInterpConstantTo(DronePos, FVector(Target.X, Target.Y, static_cast<float>(Target.Z) + jip::DroneHoverCm), DeltaSeconds, Speed * 0.5f);
			// 真下のカードを吸い上げる (ジョーカーも吸う。自動では見つからない)
			FJIPVacuumOptions Opt;
			Opt.bAllowJokers = true;
			Opt.Accum = &Accum;
			Opt.PullScale = 2.2f;
			Opt.AbsorbRadius = 34.f;
			Opt.TubeMin = 45.f;
			Opt.bLift = true;
			TArray<jip::Card>& Out = VacuumOutput;
			Out.Reset();
			jip::Packages SuckedPacks;
			Field->VacuumAt(Target, DronePos - FVector(0.f, 0.f, 12.f), DeltaSeconds, jip::DroneCardsPerSec(CapLv) * (bCanFly ? FMath::Max(PowerFactor, 0.35f) : 0.f), 75.f, FMath::Min(Cap - Cargo.Num(), 32), Out, SuckedPacks, &Opt);
			for (jip::Card C : Out)
			{
				// 箱の後ろに荷降ろし順 (積んだ順の逆) で並べる。
				LoadedPacks.Insert(Bin.Count(), SuckedPacks.RemoveFront());
				C.FaceUp = 1;
				Cargo.Add(C);
			}
			if (Out.Num() > 0) { IdleCollect = 0.f; } else { IdleCollect += DeltaSeconds; }

			RetargetTimer -= DeltaSeconds;
			if (RetargetTimer <= 0.f)
			{
				RetargetTimer = 0.4f;
				FVector NewTarget;
				if (Field->FindCollectPoint(GetActorLocation(), Range, NewTarget))
				{
					Target = NewTarget;
					if (FVector::Dist2D(Target, DronePos) > 140.f) { State = EState::ToTarget; }
				}
				else
				{
					State = EState::Returning;   // 範囲内にカードが無くなった
				}
			}
			if (Cargo.Num() >= Cap || IdleCollect > 3.5f || !bCanFly) { State = EState::Returning; }
			break;
		}

		case EState::Returning:
		{
			{
				// 基地の真上が近づくにつれて、水平の速さを落とす
				const float Near = FMath::Clamp(static_cast<float>(FVector::Dist2D(DronePos, Pad3)) / 220.f, 0.12f, 1.f);
				DronePos = FMath::VInterpConstantTo(DronePos, FVector(Pad3.X, Pad3.Y, static_cast<float>(Pad3.Z) + jip::DroneCruiseCm), DeltaSeconds, Speed * Near);
				if (FVector::Dist2D(DronePos, Pad3) < 8.f) { State = EState::Landing; }
			}
			break;
		}

		case EState::Landing:
			{
				// 着陸は、残りの距離に合わせて徐々に速さを落とす (最後はそっと接地)
				const float Remain = static_cast<float>(FVector::Dist(DronePos, Pad3));
				const float Descend = FMath::Clamp(Remain * 0.7f, 14.f, 150.f);
				DronePos = FMath::VInterpConstantTo(DronePos, Pad3, DeltaSeconds, Descend);
				if (Remain < 1.5f) { State = EState::Docked; DronePos = Pad3; UnloadAccum = 0.f; }
			}
			break;
		}
	}
}

void AJIPDroneBase::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const AJIPGameMode* GM = GetGM();
	const bool bPlaying = GM && GM->GetPhase() == EJIPPhase::Playing;

	// ドローンの見た目: ローターを回し、飛んでいるあいだは音を小さく鳴らす
	const bool bAirborne = State != EState::Docked;
	RotorSpeed = FMath::FInterpTo(RotorSpeed, bAirborne ? 2600.f : 0.f, DeltaSeconds, 4.f);
	RotorAngle = FMath::Fmod(RotorAngle + RotorSpeed * DeltaSeconds, 360.f);
	DroneRoot->SetWorldLocation(DronePos);
	for (int32 I = 0; I < 4; ++I) { Rotors[I]->SetRelativeRotation(FRotator(0.f, (I % 2 ? -1.f : 1.f) * RotorAngle, 0.f)); }
	DroneLight->SetIntensity(State == EState::Collecting ? 6.f : 0.f);
	if (bAirborne && bPlaying)
	{
		HumTimer -= DeltaSeconds;
		if (HumTimer <= 0.f)
		{
			HumTimer = 0.25f;
			JIPAudio::PlayAt(this, EJIPSound::Vacuum, DronePos, 0.16f, 1.5f, 500.f, 150.f);
		}
	}

	// 基地のランプ: OFF = 消灯 / 電力なし = 赤 / 箱が満タン・電力不足 = 黄 / 飛行中 = 緑 / 待機 = 暗い緑
	if (!bEnabled) { SetEmissive(LampMat, FLinearColor(0.15f, 0.15f, 0.16f)); }
	else if (!bPowered) { SetEmissive(LampMat, FLinearColor(3.f, 0.2f, 0.1f)); }
	else if (Bin.Room() <= 0 || (bAirborne && PowerFactor < 0.99f)) { SetEmissive(LampMat, FLinearColor(3.f, 1.6f, 0.1f)); }
	else { SetEmissive(LampMat, bAirborne ? FLinearColor(0.3f, 3.f, 0.5f) : FLinearColor(0.2f, 0.8f, 0.3f)); }
	const float F = FMath::Clamp(static_cast<float>(Bin.Count()) / static_cast<float>(FMath::Max(1, Bin.CapacityCards())), 0.f, 1.f);
	Gauge->SetRelativeScale3D(FVector(0.02f, FMath::Max(0.001f, 0.4f * F), 0.05f));
	Gauge->SetRelativeLocation(FVector(-36.f, -20.f + 20.f * F, 24.f));
}

bool AJIPDroneBase::Interact(AJIPGameMode* GM, const FVector& PlayerLocation)
{
	if (!GM || !IsInReach(PlayerLocation)) { return false; }
	if (Bin.Count() <= 0)
	{
		JIPAudio::Play(GM, EJIPSound::Error, 0.4f);
		GM->AddToast(MachineTr("The base's box is empty.", "基地の箱は空です"), FLinearColor(0.8f, 0.8f, 0.8f), 2.f);
		return true;
	}
	const int32 Room = GM->GetHeldRoom();
	if (Room <= 0)
	{
		JIPAudio::Play(GM, EJIPSound::Error, 0.4f);
		GM->AddToast(MachineTr("Your box is full. Drop cards at the Discard Tray [Q].", "箱がいっぱい。ディスカードトレイで降ろそう [Q]"), FLinearColor(1.f, 0.6f, 0.4f), 2.5f);
		return true;
	}
	const int32 N = LoadedPacks.TakeNonJokers(Bin, GM->HeldMutable(), GM->HeldPackages(), Room);
	JIPAudio::Play(GM, EJIPSound::Pickup, 0.8f);
	GM->AddToast(jip::IsJapanese() ? FString::Printf(TEXT("基地の箱から %d枚 取り出した"), N) : FString::Printf(TEXT("Took %d cards from the drone base"), N), FLinearColor(0.5f, 0.9f, 1.f), 2.f);
	if (N < Room && Bin.Count() > 0)
	{
		GM->AddToast(MachineTr("Some cards in the box can't be taken by hand. Send them to a Card Sorter by conveyor.", "箱に手では取り出せないカードが残っている。コンベアで仕分け機に送ると中身が分かる"), FLinearColor(1.f, 0.85f, 0.4f), 3.5f);
	}
	return true;
}

FString AJIPDroneBase::GetPrompt(const AJIPGameMode* GM, const FVector& PlayerLocation) const
{
	if (!GM || !IsInReach(PlayerLocation)) { return FString(); }
	return jip::IsJapanese() ? FString::Printf(TEXT("[Q] 基地の箱から取り出す  (箱 %d / %d)"), Bin.Count(), Bin.CapacityCards())
		: FString::Printf(TEXT("[Q] Take cards from the drone base  (box %d / %d)"), Bin.Count(), Bin.CapacityCards());
}

FString AJIPDroneBase::GetStatus() const
{
	const FString Power = PowerStateText();
	return jip::IsJapanese() ? FString::Printf(TEXT("ドローン基地  %s / %s   範囲 %.1f m   積載 %d / %d   箱 %d / %d"), *Power, *StateText(), GetRangeCm() / 100.f, Cargo.Num(), CargoCap(), Bin.Count(), Bin.CapacityCards())
		: FString::Printf(TEXT("Drone Base  %s / %s   range %.1f m   cargo %d / %d   box %d / %d"), *Power, *StateText(), GetRangeCm() / 100.f, Cargo.Num(), CargoCap(), Bin.Count(), Bin.CapacityCards());
}

// ============================================================================
// 帯掛け機・箱詰め機
// ============================================================================
AJIPProcessor::AJIPProcessor()
{
	// 丸い箱: 床の円盤と、円に並べた12枚の壁 (仕分け機と同じ)
	auto MakeRoundBin = [this](const TCHAR* Prefix, float Y, UStaticMeshComponent*& OutFloor, UStaticMeshComponent*& OutFill)
	{
		const FString P(Prefix);
		const float R = AJIPSorter::BinRadiusCm;
		OutFloor = MakePart(*(P + TEXT("Floor")), Root, CylinderMesh, FVector(0.f, Y, 2.f), FVector(R * 2.f / 100.f, R * 2.f / 100.f, 0.04f));
		constexpr int32 NumWalls = 12;
		const float WallR = R - 2.f;
		const float WallW = 2.f * PI * WallR / NumWalls + 1.f;
		for (int32 K = 0; K < NumWalls; ++K)
		{
			const float A = 360.f * K / NumWalls;
			const float Rad = FMath::DegreesToRadians(A);
			UStaticMeshComponent* Wall = MakePart(*FString::Printf(TEXT("%sWall%d"), Prefix, K), Root, CubeMesh, FVector(FMath::Cos(Rad) * WallR, Y + FMath::Sin(Rad) * WallR, AJIPSorter::BinHeightCm * 0.5f + 2.f), FVector(0.03f, WallW / 100.f, AJIPSorter::BinHeightCm / 100.f), FRotator(0.f, A, 0.f));
			Wall->CastShadow = false;
		}
		OutFill = MakePart(*(P + TEXT("Fill")), Root, CylinderMesh, FVector(0.f, Y, 4.f), FVector(0.6f, 0.6f, 0.001f), FRotator::ZeroRotator, false);
	};
	{
		const float Off = AJIPSorter::BinOffsetCm;
		UStaticMeshComponent* Floor = nullptr;
		UStaticMeshComponent* Fill = nullptr;
		MakeRoundBin(TEXT("In"), -Off, Floor, Fill);
		InBin = Floor; InFill = Fill;
		MakeRoundBin(TEXT("Out"), Off, Floor, Fill);
		OutBin = Floor; OutFill = Fill;

		Machine = MakePart(TEXT("Machine"), Root, CubeMesh, FVector(0.f, 0.f, 60.f), FVector(0.76f, 0.8f, 0.36f));
		Hover = MakePart(TEXT("Hover"), Root, CubeMesh, FVector(0.f, 0.f, 41.f), FVector(0.66f, 0.7f, 0.02f), FRotator::ZeroRotator, false);
		Panel = MakePart(TEXT("Panel"), Root, CubeMesh, FVector(39.f, 0.f, 62.f), FVector(0.02f, 0.5f, 0.2f), FRotator::ZeroRotator, false);
		Mark = MakePart(TEXT("Mark"), Root, CubeMesh, FVector(0.f, 0.f, 80.f), FVector(0.5f, 0.16f, 0.04f), FRotator::ZeroRotator, false);
		PipeInV = MakePart(TEXT("PipeInV"), Root, CylinderMesh, FVector(0.f, -Off, 32.f), FVector(0.14f, 0.14f, 0.26f), FRotator::ZeroRotator, false);
		PipeOutV = MakePart(TEXT("PipeOutV"), Root, CylinderMesh, FVector(0.f, Off, 32.f), FVector(0.14f, 0.14f, 0.26f), FRotator::ZeroRotator, false);

		// 細部 (仕分け機と同じ作り)
		for (float Y : { -Off, Off })
		{
			const int32 Tag = Y < 0.f ? 0 : 1;
			AddFlange(*FString::Printf(TEXT("ProcHoopA%d"), Tag), Root, FVector(0.f, Y, 7.f), AJIPSorter::BinRadiusCm * 2.f + 3.f, 2.2f);
			AddFlange(*FString::Printf(TEXT("ProcHoopB%d"), Tag), Root, FVector(0.f, Y, 17.f), AJIPSorter::BinRadiusCm * 2.f + 3.f, 2.2f);
			AddFlange(*FString::Printf(TEXT("ProcRim%d"), Tag), Root, FVector(0.f, Y, AJIPSorter::BinHeightCm + 2.f), AJIPSorter::BinRadiusCm * 2.f + 1.f, 2.f);
		}
		AddLouvers(TEXT("ProcL"), Root, FVector(0.f, -40.8f, 49.f), FVector(0.f, 0.f, 5.5f), 5, FVector(48.f, 1.2f, 1.8f));
		AddLouvers(TEXT("ProcR"), Root, FVector(0.f, 40.8f, 49.f), FVector(0.f, 0.f, 5.5f), 5, FVector(48.f, 1.2f, 1.8f));
		for (float X : { -34.f, 34.f }) { for (float Y : { -37.f, 37.f }) { AddBolt(*FString::Printf(TEXT("ProcTop%d%dBolt"), X > 0, Y > 0), Root, FVector(X, Y, 78.5f), 2.2f); } }
		MakePart(TEXT("ProcAntenna"), Root, CylinderMesh, FVector(-26.f, 28.f, 87.f), FVector(0.02f, 0.02f, 0.18f), FRotator::ZeroRotator, false);
		AddBolt(TEXT("ProcAntennaTipBolt"), Root, FVector(-26.f, 28.f, 96.5f), 2.5f);
		AddFlange(TEXT("ProcPipeInTop"), Root, FVector(0.f, -Off, 43.f), 17.f, 2.5f);
		AddFlange(TEXT("ProcPipeOutTop"), Root, FVector(0.f, Off, 43.f), 17.f, 2.5f);

		InLabel = CreateDefaultSubobject<UTextRenderComponent>(TEXT("InLabel"));
		InLabel->SetupAttachment(Root);
		InLabel->SetRelativeLocation(FVector(0.f, -Off, 100.f));
		InLabel->SetText(FText::FromString(TEXT("IN")));
		InLabel->SetWorldSize(28.f);
		InLabel->SetHorizontalAlignment(EHTA_Center);
		InLabel->SetTextRenderColor(FColor(255, 170, 40));
		OutLabel = CreateDefaultSubobject<UTextRenderComponent>(TEXT("OutLabel"));
		OutLabel->SetupAttachment(Root);
		OutLabel->SetRelativeLocation(FVector(0.f, Off, 100.f));
		OutLabel->SetText(FText::FromString(TEXT("OUT")));
		OutLabel->SetWorldSize(28.f);
		OutLabel->SetHorizontalAlignment(EHTA_Center);
		OutLabel->SetTextRenderColor(FColor(60, 230, 190));

		// 帯付け仕分け機: 裏柄ごとの進み具合の棒 (本体の前面) と、ジョーカーを知らせるパトランプ
		for (int32 B = 0; B < 16; ++B)
		{
			Bars[B] = MakePart(*FString::Printf(TEXT("Bar%d"), B), Root, CubeMesh, FVector(39.5f, -34.f + B * 4.5f, 46.f), FVector(0.012f, 0.03f, 0.001f), FRotator::ZeroRotator, false);
			Bars[B]->SetVisibility(false);
		}
		BeaconRoot = CreateDefaultSubobject<USceneComponent>(TEXT("BeaconRoot"));
		BeaconRoot->SetupAttachment(Root);
		BeaconRoot->SetRelativeLocation(FVector(0.f, 0.f, 80.f));
		BeaconDome = MakePart(TEXT("BeaconDome"), BeaconRoot, SphereMesh, FVector(0.f, 0.f, 8.f), FVector(0.24f, 0.24f, 0.24f), FRotator::ZeroRotator, false);
		BeaconBar = MakePart(TEXT("BeaconBar"), BeaconRoot, CubeMesh, FVector(0.f, 0.f, 8.f), FVector(0.45f, 0.05f, 0.05f), FRotator::ZeroRotator, false);
		BeaconDome->SetVisibility(false);
		BeaconBar->SetVisibility(false);
		BeaconLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("BeaconLight"));
		BeaconLight->SetupAttachment(BeaconRoot);
		BeaconLight->SetRelativeLocation(FVector(0.f, 0.f, 20.f));
		BeaconLight->SetIntensityUnits(ELightUnits::Candelas);
		BeaconLight->SetIntensity(0.f);
		BeaconLight->SetLightColor(FLinearColor(1.f, 0.1f, 0.05f));
		BeaconLight->SetAttenuationRadius(500.f);
		BeaconLight->SetCastShadows(false);
	}
}

int32 AJIPProcessor::Level() const
{
	const AJIPGameMode* GM = GetGM();
	return GM ? GM->GetSkills().Level(jip::ESkill::SortBander) : 0;
}

void AJIPProcessor::Setup(jip::EMachine InKind)
{
	Kind = InKind;
	// 箱詰め仕分け機は、帯掛け仕分け機と同じ仕組みで、最後に箱に詰める
	Model = jip::ProcessorModel(InKind == jip::EMachine::Bander ? jip::EProcessor::Bander : jip::EProcessor::SortBander);

	// ---- 見た目の違い (底面は同じ。上に載せる機械部品で区別する) ----
	const float Off = AJIPSorter::BinOffsetCm;
	if (InKind == jip::EMachine::SortBander)
	{
		// 帯掛け仕分け機: OUT の樽の上に門型の帯掛けヘッド、屋根に赤い帯のリール2つ、側面にギア
		for (float X : { -34.f, 34.f }) { MakePart(*FString::Printf(TEXT("RigSteelGantryPost%d"), X > 0), Root, CubeMesh, FVector(X, Off + 18.f, 40.f), FVector(0.05f, 0.05f, 0.76f), FRotator::ZeroRotator, false); }
		MakePart(TEXT("RigSteelGantryBeam"), Root, CubeMesh, FVector(0.f, Off + 18.f, 78.f), FVector(0.76f, 0.07f, 0.06f), FRotator::ZeroRotator, false);
		MakePart(TEXT("RigRedHead"), Root, CubeMesh, FVector(0.f, Off + 18.f, 68.f), FVector(0.26f, 0.12f, 0.14f), FRotator::ZeroRotator, false);
		MakePart(TEXT("RigGlowNozzle"), Root, CylinderMesh, FVector(0.f, Off + 18.f, 56.f), FVector(0.05f, 0.05f, 0.1f), FRotator::ZeroRotator, false);
		for (float X : { -22.f, 22.f })
		{
			MakePart(*FString::Printf(TEXT("RigRedReel%d"), X > 0), Root, CylinderMesh, FVector(X, -24.f, 92.f), FVector(0.3f, 0.3f, 0.09f), FRotator(0.f, 0.f, 90.f), false);
			MakePart(*FString::Printf(TEXT("RigSteelReelHub%d"), X > 0), Root, CylinderMesh, FVector(X, -24.f, 92.f), FVector(0.08f, 0.08f, 0.13f), FRotator(0.f, 0.f, 90.f), false);
		}
		for (int32 K = 0; K < 3; ++K)
		{
			MakePart(*FString::Printf(TEXT("RigSteelGear%d"), K), Root, CylinderMesh, FVector(-42.f, -20.f + K * 20.f, 62.f), FVector(0.16f - 0.02f * K, 0.16f - 0.02f * K, 0.03f), FRotator(90.f, 0.f, 0.f), false);
		}
	}
	else if (InKind == jip::EMachine::Packer)
	{
		// 箱詰め仕分け機: 屋根の箱の積み山、斜めのシュート、OUT の樽の上のプレス機 (ピストン)
		for (float X : { -34.f, 34.f }) { MakePart(*FString::Printf(TEXT("RigSteelPressPost%d"), X > 0), Root, CubeMesh, FVector(X, Off + 18.f, 52.f), FVector(0.05f, 0.05f, 1.0f), FRotator::ZeroRotator, false); }
		MakePart(TEXT("RigBrownPressBody"), Root, CubeMesh, FVector(0.f, Off + 18.f, 100.f), FVector(0.76f, 0.3f, 0.18f), FRotator::ZeroRotator, false);
		MakePart(TEXT("RigSteelPistonRod"), Root, CylinderMesh, FVector(0.f, Off + 18.f, 80.f), FVector(0.09f, 0.09f, 0.26f), FRotator::ZeroRotator, false);
		MakePart(TEXT("RigSteelPressPlate"), Root, CubeMesh, FVector(0.f, Off + 18.f, 64.f), FVector(0.56f, 0.28f, 0.04f), FRotator::ZeroRotator, false);
		MakePart(TEXT("RigBrownChute"), Root, CubeMesh, FVector(0.f, -14.f, 88.f), FVector(0.56f, 0.4f, 0.03f), FRotator(0.f, 0.f, -22.f), false);
		MakePart(TEXT("RigBrownStackA"), Root, CubeMesh, FVector(-18.f, 14.f, 90.f), FVector(0.3f, 0.22f, 0.18f), FRotator::ZeroRotator, false);
		MakePart(TEXT("RigBrownStackB"), Root, CubeMesh, FVector(18.f, 14.f, 86.f), FVector(0.28f, 0.2f, 0.12f), FRotator(0.f, 12.f, 0.f), false);
		MakePart(TEXT("RigGlowTape"), Root, CubeMesh, FVector(-18.f, 14.f, 99.5f), FVector(0.06f, 0.22f, 0.002f), FRotator::ZeroRotator, false);
	}
}

AJIPBander::AJIPBander() { Setup(jip::EMachine::Bander); }
AJIPPacker::AJIPPacker() { Setup(jip::EMachine::Packer); }
AJIPSortBander::AJIPSortBander() { Setup(jip::EMachine::SortBander); }

void AJIPProcessor::BeginPlay()
{
	Super::BeginPlay();
	TInlineComponentArray<UStaticMeshComponent*> Parts;
	GetComponents(Parts);
	for (UStaticMeshComponent* P : Parts)
	{
		const FString N = P->GetName();
		// IN の樽はオレンジ、OUT の樽は青緑
		if (N.Contains(TEXT("Wall")) || N.Contains(TEXT("Floor")))
		{
			Paint(P, N.StartsWith(TEXT("In")) ? FLinearColor(0.55f, 0.25f, 0.03f) : FLinearColor(0.03f, 0.35f, 0.3f), 0.5f, 0.4f);
		}
	}
	Paint(InFill, FLinearColor(0.75f, 0.72f, 0.62f), 0.8f);
	Paint(OutFill, FLinearColor(0.85f, 0.85f, 0.9f), 0.8f);
	// 帯掛け機は赤い本体に赤い帯、箱詰め機は茶色い本体に紙箱色の印
	// 帯掛け機は赤い本体に赤い帯、箱詰め機は茶色い本体に紙箱色の印、帯付け仕分け機は紫の本体 (仕分け機と同じ) に赤い帯の印
	Paint(Machine, IsBander() ? FLinearColor(0.42f, 0.07f, 0.07f) : (IsBoxing() ? FLinearColor(0.42f, 0.3f, 0.09f) : (IsSortBander() ? FLinearColor(0.32f, 0.22f, 0.4f) : FLinearColor(0.32f, 0.2f, 0.08f))), 0.45f, 0.5f);
	Paint(Mark, (IsBander() || IsSortBander()) ? FLinearColor(0.8f, 0.05f, 0.05f) : FLinearColor(0.55f, 0.36f, 0.14f), 0.5f, 0.f, (IsBander() || IsSortBander()) ? FLinearColor(0.8f, 0.03f, 0.03f) : FLinearColor::Black);
	if (IsSortBander())
	{
		Mark->SetVisibility(false);   // 上にはパトランプがある
		BeaconDome->SetVisibility(true);
		DomeMat = Paint(BeaconDome, FLinearColor(0.1f, 0.f, 0.f), 0.2f, 0.f, FLinearColor::Black);
		Paint(BeaconBar, FLinearColor::Black, 0.3f, 0.f, FLinearColor(40.f, 3.f, 1.f));
		BarMat = AJIPEnvironment::MakeSolid(this, FLinearColor(0.5f, 0.35f, 0.02f), 0.4f, 0.f, FLinearColor(2.5f, 1.6f, 0.1f));
		BarFullMat = AJIPEnvironment::MakeSolid(this, FLinearColor(0.02f, 0.4f, 0.1f), 0.4f, 0.f, FLinearColor(0.3f, 3.f, 0.7f));
		for (int32 B = 0; B < 16; ++B) { Bars[B]->SetMaterial(0, BarMat); }
	}
	for (UStaticMeshComponent* P : Parts)
	{
		const FString N = P->GetName();
		if (!N.StartsWith(TEXT("Rig"))) { continue; }
		if (N.StartsWith(TEXT("RigSteel"))) { Paint(P, FLinearColor(0.5f, 0.5f, 0.55f), 0.35f, 0.9f); }
		else if (N.StartsWith(TEXT("RigRed"))) { Paint(P, FLinearColor(0.5f, 0.04f, 0.04f), 0.45f, 0.4f); }
		else if (N.StartsWith(TEXT("RigBrown"))) { Paint(P, FLinearColor(0.5f, 0.33f, 0.13f), 0.7f, 0.05f); }
		else if (N.StartsWith(TEXT("RigGlow"))) { Paint(P, FLinearColor::Black, 0.3f, 0.f, N.Contains(TEXT("Tape")) ? FLinearColor(1.2f, 0.9f, 0.3f) : FLinearColor(3.f, 0.2f, 0.1f)); }
	}
	Paint(Hover, FLinearColor::Black, 0.3f, 0.f, FLinearColor(0.2f, 1.2f, 2.5f));
	Paint(PipeInV, FLinearColor(0.55f, 0.25f, 0.03f), 0.35f, 0.7f);
	Paint(PipeOutV, FLinearColor(0.03f, 0.35f, 0.3f), 0.35f, 0.7f);
	PanelMat = Paint(Panel, FLinearColor::Black, 0.3f, 0.f, FLinearColor(3.f, 0.2f, 0.1f));
}

FVector AJIPProcessor::PartLocation(EPart Part) const
{
	switch (Part)
	{
	case EPart::Input: return GetActorTransform().TransformPosition(FVector(0.f, -AJIPSorter::BinOffsetCm, 0.f));
	case EPart::Output: return GetActorTransform().TransformPosition(FVector(0.f, AJIPSorter::BinOffsetCm, 0.f));
	default: return GetActorLocation();
	}
}

AJIPProcessor::EPart AJIPProcessor::NearestPart(const FVector& PlayerLocation) const
{
	EPart Best = EPart::None;
	float BestD = 190.f;
	for (EPart P : { EPart::Input, EPart::Output })
	{
		const float D = FVector::Dist2D(PlayerLocation, PartLocation(P));
		if (D < BestD) { BestD = D; Best = P; }
	}
	// ジョーカーが本体に止まっているときは、本体の近く (2.3m 以内) なら、まずそれを取り出せる
	if (Model.StuckJokers() > 0 && FVector::Dist2D(PlayerLocation, GetActorLocation()) < 230.f) { Best = EPart::Machine; }
	return Best;
}

bool AJIPProcessor::IsInReach(const FVector& PlayerLocation) const
{
	return NearestPart(PlayerLocation) != EPart::None;
}

void AJIPProcessor::AppendObstacles(TArray<FJIPObstacle>& Out) const
{
	FJIPObstacle Body = BoxObstacle(FVector::ZeroVector, 38.f, 40.f, 78.f);
	Body.Bottom = 42.f;
	Out.Add(Body);
	Out.Add(RoundObstacle(FVector(0.f, -AJIPSorter::BinOffsetCm, 0.f), AJIPSorter::BinRadiusCm + 2.f, AJIPSorter::BinHeightCm + 2.f));
	Out.Add(RoundObstacle(FVector(0.f, AJIPSorter::BinOffsetCm, 0.f), AJIPSorter::BinRadiusCm + 2.f, AJIPSorter::BinHeightCm + 2.f));
}

void AJIPProcessor::GetInputPorts(TArray<FVector>& Out) const
{
	Out.Add(GetActorTransform().TransformPosition(FVector(0.f, -(AJIPSorter::BinOffsetCm + AJIPSorter::BinRadiusCm), 14.f)));
}

void AJIPProcessor::GetOutputPorts(TArray<FVector>& Out) const
{
	Out.Add(GetActorTransform().TransformPosition(FVector(0.f, AJIPSorter::BinOffsetCm + AJIPSorter::BinRadiusCm, 14.f)));
}

void AJIPProcessor::PeekCards(TArray<jip::Card>& Out) const
{
	for (const jip::Card& C : Model.In) { Out.Add(C); }
	for (const jip::Card& C : Model.Out) { Out.Add(C); }
	for (const jip::Card& C : Model.Stuck) { Out.Add(C); }
	std::vector<jip::Card> Stacked;
	Model.ExpandStacks(Stacked);
	for (const jip::Card& C : Stacked) { Out.Add(C); }
}

void AJIPProcessor::DrainCards(TArray<jip::Card>& Out)
{
	DrainPackedCards(Out);
	Model = jip::ProcessorModel(Model.GetKind());   // スタックも空にする
}

void AJIPProcessor::StepMachine(float DeltaSeconds)
{
	AJIPGameMode* GM = GetGM();
	const bool bPlaying = GM && GM->GetPhase() == EJIPPhase::Playing;

	if (IsSortBander()) { Model.SetBoxing(IsBoxing()); }
	if (bPlaying && bEnabled && bPowered && PowerFactor > 0.01f)
	{
		if (IsSortBander())
		{
			// 仕分けの速さは、仕分け速度スキルで上がる (仕分け機と同じ)
			Model.Step(DeltaSeconds, jip::SorterCardsPerSec(GM->GetSkills().Level(jip::ESkill::SorterSpeed)) * PowerFactor * GM->GetBuffs().MachineSpeed);
		}
		else
		{
			Model.Step(DeltaSeconds * PowerFactor * (GM ? GM->GetBuffs().MachineSpeed : 1.f));
		}
	}
}

void AJIPProcessor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const bool bWorking = bEnabled && bPowered && PowerFactor > 0.01f && Model.HasWork();

	// 樽の中の量 (円柱の高さ)。IN は IN に溜まっている数、OUT は OUT に溜まっている数
	const int32 InCap = IsBander() ? jip::ProcessorStockCards : (IsSortBander() ? jip::SorterBoxCapacity : jip::ProcessorInputItems);
	const float FIn = FMath::Clamp(static_cast<float>(Model.InputCount()) / static_cast<float>(InCap), 0.f, 1.f);
	const float FOut = FMath::Clamp(static_cast<float>(Model.OutputCount()) / static_cast<float>(jip::ProcessorOutputItems), 0.f, 1.f);
	const float FillMax = AJIPSorter::BinHeightCm - 4.f;
	InFill->SetRelativeScale3D(FVector(0.6f, 0.6f, FMath::Max(0.001f, FillMax / 100.f * FIn)));
	InFill->SetRelativeLocation(FVector(0.f, -AJIPSorter::BinOffsetCm, 4.f + FillMax * 0.5f * FIn));
	OutFill->SetRelativeScale3D(FVector(0.6f, 0.6f, FMath::Max(0.001f, FillMax / 100.f * FOut)));
	OutFill->SetRelativeLocation(FVector(0.f, AJIPSorter::BinOffsetCm, 4.f + FillMax * 0.5f * FOut));

	if (const APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		if (const APawn* Pawn = PC->GetPawn())
		{
			const float Yaw = (Pawn->GetActorLocation() - GetActorLocation()).Rotation().Yaw;
			InLabel->SetWorldRotation(FRotator(0.f, Yaw, 0.f));
			OutLabel->SetWorldRotation(FRotator(0.f, Yaw, 0.f));
		}
	}

	Working = FMath::FInterpTo(Working, bWorking ? 1.f : 0.f, DeltaSeconds, 5.f);
	const float T = GetWorld()->GetTimeSeconds();
	Machine->SetRelativeLocation(FVector(0.f, 0.f, 60.f + 0.4f * Working * FMath::Sin(T * 60.f)));

	if (!bEnabled) { SetEmissive(PanelMat, FLinearColor(0.15f, 0.15f, 0.16f)); }   // OFF = 消灯
	else if (!bPowered) { SetEmissive(PanelMat, FLinearColor(3.f, 0.2f, 0.1f)); }
	else if (Model.HasWork() && PowerFactor < 0.99f) { SetEmissive(PanelMat, FLinearColor(3.f, 1.6f, 0.1f)); }   // 電力不足 = 黄
	else { SetEmissive(PanelMat, FLinearColor(0.2f, 0.8f, 0.3f) * (1.f + 3.f * Working)); }

	if (!IsSortBander()) { return; }

	// 52枚への進み具合 (13本の棒。1本 = 4枚)。52枚たまると払い出されて、また0から
	const int32 Lit = FMath::Clamp(Model.StackTotal() * 13 / jip::SetCards, 0, 13);
	if (LastLit != Lit)
	{
		LastLit = Lit;
		for (int32 B = 0; B < 16; ++B)
		{
			const bool bShow = B < Lit;
			Bars[B]->SetVisibility(bShow);
			if (!bShow) { continue; }
			Bars[B]->SetRelativeScale3D(FVector(0.012f, 0.03f, 0.2f));
			Bars[B]->SetRelativeLocation(FVector(39.5f, -27.f + B * 4.5f, 56.f));
		}
	}

	// ジョーカーが見つかったら、パトランプを回して音で知らせる (仕分け機と同じ)
	if (Model.StuckJokers() > 0)
	{
		BeaconAngle = FMath::Fmod(BeaconAngle + 420.f * DeltaSeconds, 360.f);
		BeaconRoot->SetRelativeRotation(FRotator(0.f, BeaconAngle, 0.f));
		BeaconBar->SetVisibility(true);
		SetEmissive(DomeMat, FLinearColor(30.f, 1.5f, 0.5f));
		BeaconLight->SetIntensity(14.f);
		AlarmTimer -= DeltaSeconds;
		if (AlarmTimer <= 0.f)
		{
			AlarmTimer = 1.3f;
			JIPAudio::PlayAt(this, EJIPSound::Hand1, GetActorLocation(), 0.5f, 1.9f, 300.f, 230.f);
		}
	}
	else
	{
		BeaconBar->SetVisibility(false);
		SetEmissive(DomeMat, FLinearColor::Black);
		BeaconLight->SetIntensity(0.f);
		AlarmTimer = 0.f;
	}
}

bool AJIPProcessor::Interact(AJIPGameMode* GM, const FVector& PlayerLocation)
{
	if (!GM) { return false; }
	switch (NearestPart(PlayerLocation))
	{
	case EPart::Machine:
	{
		jip::Card J;
		if (!Model.TakeJoker(J)) { return false; }
		GM->ReportJokerFound(J.JokerId);   // 手で取り出したとき、見つけたことになる
		return true;
	}
	case EPart::Input:
	{
		std::vector<jip::Card>& Held = GM->HeldMutable();
		if (Held.empty())
		{
			JIPAudio::Play(GM, EJIPSound::Error, 0.4f);
			GM->AddToast(MachineTr("You're not carrying anything.", "運ぶものを持っていない"), FLinearColor(0.8f, 0.8f, 0.8f), 2.f);
			return true;
		}
		const int32 N = Model.DepositFrom(Held, &GM->HeldPackages());
		if (N <= 0)
		{
			JIPAudio::Play(GM, EJIPSound::Error, 0.4f);
			GM->AddToast(MachineTr("The input box is full.", "IN がいっぱい"), FLinearColor(1.f, 0.7f, 0.4f), 2.f);
			return true;
		}
		JIPAudio::Play(GM, EJIPSound::Deposit, 0.6f);
		GM->AddToast(jip::IsJapanese() ? FString::Printf(TEXT("IN に %d個 入れた"), N) : FString::Printf(TEXT("Put %d items in the input"), N), FLinearColor(0.8f, 0.7f, 1.f), 2.f);
		return true;
	}
	case EPart::Output:
	{
		if (Model.OutputCount() <= 0)
		{
			JIPAudio::Play(GM, EJIPSound::Error, 0.4f);
			GM->AddToast(MachineTr("Nothing finished yet.", "まだ出来上がったものは無い"), FLinearColor(0.8f, 0.8f, 0.8f), 2.f);
			return true;
		}
		const int32 Room = GM->GetHeldRoom();
		if (Room <= 0)
		{
			JIPAudio::Play(GM, EJIPSound::Error, 0.4f);
			GM->AddToast(MachineTr("Your box is full. Drop cards at the Discard Tray [Q].", "箱がいっぱい。ディスカードトレイで降ろそう [Q]"), FLinearColor(1.f, 0.6f, 0.4f), 2.5f);
			return true;
		}
		const int32 N = Model.TakeTo(GM->HeldMutable(), Room, &GM->HeldPackages());
		JIPAudio::Play(GM, EJIPSound::Pickup, 0.8f);
		GM->AddToast(jip::IsJapanese() ? FString::Printf(TEXT("OUT から %d個 取り出した"), N) : FString::Printf(TEXT("Took %d items from the output"), N), FLinearColor(0.8f, 0.7f, 1.f), 2.f);
		return true;
	}
	default:
		return false;
	}
}

FString AJIPProcessor::GetPrompt(const AJIPGameMode* GM, const FVector& PlayerLocation) const
{
	if (!GM) { return FString(); }
	switch (NearestPart(PlayerLocation))
	{
	case EPart::Machine:
		return MachineTr("[Q] A Joker is stuck inside! Take it out", "[Q] 中にジョーカーが詰まっている! 取り出す");
	case EPart::Input:
		return jip::IsJapanese() ? FString::Printf(TEXT("[Q] 持っているものを IN に入れる  (IN %d)"), Model.InputCount())
			: FString::Printf(TEXT("[Q] Put what you carry in the input  (%d)"), Model.InputCount());
	case EPart::Output:
		return jip::IsJapanese() ? FString::Printf(TEXT("[Q] OUT から取り出す  (%d個)"), Model.OutputCount())
			: FString::Printf(TEXT("[Q] Take from the output  (%d)"), Model.OutputCount());
	default:
		return FString();
	}
}

FString AJIPProcessor::GetStatus() const
{
	const FString State = PowerStateText();
	if (IsSortBander())
	{
		if (Model.StuckJokers() > 0) { return MachineTr("Sorter  JOKER DETECTED!  Stand near it and press [Q] to take it out", "仕分け機  ジョーカーを検出!  本体の近くで [Q] を押すと取り出せる"); }
		return jip::IsJapanese()
			? FString::Printf(TEXT("%s  %s   IN %d  OUT %d   たまった数 %d / 52   作った %d"), *GetDisplayName(), *State, Model.InputCount(), Model.OutputCount(), Model.StackTotal(), Model.ProducedCount())
			: FString::Printf(TEXT("%s  %s   in %d  out %d   stacked %d / 52   made %d"), *GetDisplayName(), *State, Model.InputCount(), Model.OutputCount(), Model.StackTotal(), Model.ProducedCount());
	}
	return jip::IsJapanese() ? FString::Printf(TEXT("%s  %s   IN %d  OUT %d   作った数 %d"), *GetDisplayName(), *State, Model.InputCount(), Model.OutputCount(), Model.ProducedCount())
		: FString::Printf(TEXT("%s  %s   in %d  out %d   made %d"), *GetDisplayName(), *State, Model.InputCount(), Model.OutputCount(), Model.ProducedCount());
}

// ============================================================================
// 置く場所の目印 (輪郭) と、範囲の輪
// ============================================================================
AJIPBuildGhost::AJIPBuildGhost()
{
	PrimaryActorTick.bCanEverTick = false;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("OutlineMesh"));
	Mesh->SetupAttachment(Root);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->CastShadow = false;
	Mesh->bUseAsyncCooking = false;

	Light = CreateDefaultSubobject<UPointLightComponent>(TEXT("Light"));
	Light->SetupAttachment(Root);
	Light->SetRelativeLocation(FVector(0.f, 0.f, 90.f));
	Light->SetIntensityUnits(ELightUnits::Candelas);
	Light->SetIntensity(2.f);
	Light->SetAttenuationRadius(250.f);
	Light->SetCastShadows(false);
}

void AJIPBuildGhost::BeginPlay()
{
	Super::BeginPlay();
	Green = AJIPEnvironment::MakeSolid(this, FLinearColor(0.02f, 0.4f, 0.05f), 0.5f, 0.f, FLinearColor(0.2f, 3.f, 0.4f));
	Red = AJIPEnvironment::MakeSolid(this, FLinearColor(0.4f, 0.03f, 0.02f), 0.5f, 0.f, FLinearColor(3.f, 0.2f, 0.1f));
	Cyan = AJIPEnvironment::MakeSolid(this, FLinearColor(0.02f, 0.25f, 0.4f), 0.5f, 0.f, FLinearColor(0.3f, 1.8f, 3.f));
	GhostGreen = AJIPEnvironment::MakeGlass(this, FLinearColor(0.2f, 1.f, 0.35f), 0.42f);
	GhostRed = AJIPEnvironment::MakeGlass(this, FLinearColor(1.f, 0.18f, 0.12f), 0.45f);
	Amber = AJIPEnvironment::MakeSolid(this, FLinearColor(0.4f, 0.25f, 0.02f), 0.5f, 0.f, FLinearColor(3.f, 1.6f, 0.2f));
	SetActorHiddenInGame(true);
}

void AJIPBuildGhost::Hide()
{
	SetActorHiddenInGame(true);
	if (Preview) { Preview->SetActorHiddenInGame(true); }
	HideRunPreviews();
	LastKind = -1;
	LastRingRadius = -1.f;
}

// 置く場所の立体の見本: 本物の装置を1台出して、動かさず・当たり判定なしで、半透明の緑/赤にする
void AJIPBuildGhost::UpdatePreview(jip::EMachine Kind, const FVector& Location, float YawDeg, bool bValid, float LengthCm)
{
	if (!Preview || PreviewKind != Kind)
	{
		if (Preview) { Preview->Destroy(); Preview = nullptr; }
		const FTransform T(FRotator(0.f, YawDeg, 0.f), Location);
		AJIPMachine* M = SpawnPreviewActor(Kind, T);
		if (!M) { return; }
		Preview = M;
		PreviewKind = Kind;
		PreviewLength = 0.f;
		bPreviewValid = !bValid;
	}
	Preview->SetActorLocationAndRotation(Location, FRotator(0.f, YawDeg, 0.f));
	Preview->SetActorHiddenInGame(false);
	if (AJIPConveyor* Cv = Cast<AJIPConveyor>(Preview))
	{
		if (!FMath::IsNearlyEqual(PreviewLength, LengthCm)) { PreviewLength = LengthCm; Cv->SetLengthCm(LengthCm); }
	}
	if (bPreviewValid != bValid)
	{
		bPreviewValid = bValid;
		ApplyGhostMaterials(bValid);
	}
}

AJIPMachine* AJIPBuildGhost::SpawnPreviewActor(jip::EMachine Kind, const FTransform& T)
{
	AJIPMachine* M = GetWorld()->SpawnActorDeferred<AJIPMachine>(AJIPMachine::ClassForKind(Kind), T, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!M) { return nullptr; }
	M->FinishSpawning(T);
	M->SetActorTickEnabled(false);
	TInlineComponentArray<UPrimitiveComponent*> Prims;
	M->GetComponents(Prims);
	for (UPrimitiveComponent* P : Prims)
	{
		P->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		P->SetCastShadow(false);
	}
	TInlineComponentArray<ULightComponent*> Lights;
	M->GetComponents(Lights);
	for (ULightComponent* L : Lights) { L->SetVisibility(false); }
	TInlineComponentArray<UTextRenderComponent*> Texts;
	M->GetComponents(Texts);
	for (UTextRenderComponent* TR : Texts) { TR->SetVisibility(false); }
	return M;
}

void AJIPBuildGhost::ApplyGhostMaterials(bool bValid)
{
	ApplyGhostTo(Preview, bValid);
}

void AJIPBuildGhost::ApplyGhostTo(AJIPMachine* Target, bool bValid)
{
	UMaterialInterface* M = bValid ? GhostGreen.Get() : GhostRed.Get();
	if (!Target || !M) { return; }   // M_Glass が無いときは、輪郭だけ
	TInlineComponentArray<UStaticMeshComponent*> Parts;
	Target->GetComponents(Parts);
	for (UStaticMeshComponent* P : Parts)
	{
		if (!P->IsVisible()) { continue; }
		P->SetMaterial(0, M);
	}
}

void AJIPBuildGhost::HideRunPreviews(int32 From)
{
	for (int32 I = From; I < RunPreviews.Num(); ++I)
	{
		if (RunPreviews[I]) { RunPreviews[I]->SetActorHiddenInGame(true); }
	}
}

void AJIPBuildGhost::MakeRunOutline(const FVector& Start, const TArray<FJIPConveyorSeg>& Segs, bool bSnapStart, bool bSnapEnd)
{
	ClearSegments();
	// 始点の印 (吸着していれば二重の輪)
	const FVector2D S0(Start.X, Start.Y);
	AddCircle(S0, 17.f, 12, 4.f);
	if (bSnapStart) { AddCircle(S0, 28.f, 16, 4.f); }
	FVector2D EndPt = S0;
	for (const FJIPConveyorSeg& S : Segs)
	{
		const FVector2D A(S.Start.X, S.Start.Y);
		const FVector2D D(FMath::Cos(FMath::DegreesToRadians(S.Yaw)), FMath::Sin(FMath::DegreesToRadians(S.Yaw)));
		const FVector2D N(-D.Y, D.X);
		const FVector2D B = A + D * S.Length;
		AddSegment(A + N * 17.f, B + N * 17.f, 3.f);
		AddSegment(A - N * 17.f, B - N * 17.f, 3.f);
		AddSegment(A + N * 17.f, A - N * 17.f, 3.f);
		AddSegment(B + N * 17.f, B - N * 17.f, 3.f);
		const FVector2D Mid = A + D * (S.Length * 0.5f);
		AddArrowTo(Mid - D * 25.f, Mid + D * 25.f);   // 流れる向き
		EndPt = B;
	}
	if (Segs.Num() > 0)
	{
		AddCircle(EndPt, 17.f, 12, 4.f);
		if (bSnapEnd) { AddCircle(EndPt, 28.f, 16, 4.f); }
	}
}

void AJIPBuildGhost::ShowConveyorRun(const FVector& Start, const TArray<FJIPConveyorSeg>& Segs, bool bValid, bool bSnapStart, bool bSnapEnd)
{
	JIPPerf::FScope Perf(JIPPerf::Ghost);
	bool bSame = LastKind == -3 && LastRunStart == Start && bLastSnapStart == bSnapStart && bLastSnapEnd == bSnapEnd
		&& LastRun.Num() == Segs.Num();
	for (int32 I = 0; bSame && I < Segs.Num(); ++I)
	{
		const FRunPart& Old = LastRun[I];
		bSame = Old.Start == Segs[I].Start && Old.Yaw == Segs[I].Yaw && Old.Length == Segs[I].Length;
	}
	if (!bSame)
	{
		if (Preview) { Preview->SetActorHiddenInGame(true); }
		SetActorLocationAndRotation(FVector(0.f, 0.f, Start.Z), FRotator::ZeroRotator);
		LastRunStart = Start;
		bLastSnapStart = bSnapStart;
		bLastSnapEnd = bSnapEnd;
		LastRun.Reset(Segs.Num());
		for (const FJIPConveyorSeg& S : Segs) { LastRun.Add({ S.Start, S.Yaw, S.Length }); }
		LastRingRadius = -1.f;
		MakeRunOutline(Start, Segs, bSnapStart, bSnapEnd);
		RebuildMesh();
		Light->SetIntensity(Segs.Num() > 0 ? 2.f : 0.f);
	}
	if (JIPPerf::Sample(JIPPerf::Ghost, 60))
	{
		JIPPerf::FComparison ComparePerf;
		MakeRunOutline(Start, Segs, bSnapStart, bSnapEnd);
		RebuildMesh(true);
	}
	if (bSame && bLastValid == bValid && RunPreviews.Num() >= Segs.Num()) { return; }
	if (LastKind != -3 || bLastValid != bValid)
	{
		SetAllMaterial(bValid ? Green.Get() : Red.Get());
		bLastValid = bValid;
		Light->SetLightColor(bValid ? FLinearColor(0.2f, 1.f, 0.3f) : FLinearColor(0.2f, 0.2f, 0.1f));
	}
	LastKind = -3;

	// 立体の見本: 1本ずつ、本物のコンベアを半透明で出す
	const int32 Existing = RunPreviews.Num();
	while (RunPreviews.Num() < Segs.Num())
	{
		AJIPMachine* M = SpawnPreviewActor(jip::EMachine::Conveyor, FTransform::Identity);
		if (!M) { break; }
		RunPreviews.Add(M);
		RunPreviewValid.Add(!bValid);
	}
	for (int32 I = 0; I < Segs.Num() && I < RunPreviews.Num(); ++I)
	{
		AJIPMachine* M = RunPreviews[I];
		if (!M) { continue; }
		if (!bSame || I >= Existing)
		{
			M->SetActorLocationAndRotation(Segs[I].Start, FRotator(0.f, Segs[I].Yaw, 0.f));
			if (AJIPConveyor* Cv = Cast<AJIPConveyor>(M))
			{
				if (I >= Existing || Cv->GetLengthCm() != Segs[I].Length) { Cv->SetLengthCm(Segs[I].Length); }
			}
			M->SetActorHiddenInGame(false);
		}
		if (RunPreviewValid[I] != bValid) { RunPreviewValid[I] = bValid; ApplyGhostTo(M, bValid); }
	}
	HideRunPreviews(Segs.Num());
	SetActorHiddenInGame(false);
}

void AJIPBuildGhost::ClearSegments()
{
	SegList.Reset();
	UsedSegments = 0;
}

void AJIPBuildGhost::SetAllMaterial(UMaterialInterface* M)
{
	Mesh->SetMaterial(0, M);
}

void AJIPBuildGhost::AddSegment(const FVector2D& A, const FVector2D& B, float Thickness)
{
	SegList.Add({ A, B, Thickness });
	++UsedSegments;
}

// 溜めた線分を、床の上の細長い板 (上向き) にして 1 つのメッシュにする
void AJIPBuildGhost::RebuildMesh(bool bCheckOnly)
{
	auto& Verts = OutlineVertices;
	auto& Tris = OutlineTriangles;
	Verts.Reset(SegList.Num() * 4);
	Tris.Reset(SegList.Num() * 12);
	constexpr float Z = 2.f;
	for (const FSeg& S : SegList)
	{
		FVector2D D = S.B - S.A;
		const float Len = static_cast<float>(D.Size());
		if (Len < 0.01f) { continue; }
		D /= Len;
		const FVector2D N(-D.Y, D.X);
		const FVector2D Half = N * (S.Thickness * 0.5f);
		const FVector2D Ext = D * (S.Thickness * 0.5f);   // 端も少しのばして、角に隙間ができないように
		const FVector2D P0 = S.A - Ext - Half, P1 = S.B + Ext - Half, P2 = S.B + Ext + Half, P3 = S.A - Ext + Half;
		const int32 Base = Verts.Num();
		Verts.Add(FVector(P0.X, P0.Y, Z)); Verts.Add(FVector(P1.X, P1.Y, Z)); Verts.Add(FVector(P2.X, P2.Y, Z)); Verts.Add(FVector(P3.X, P3.Y, Z));
		// 表と裏の両方 (どちらから見ても見える)
		Tris.Add(Base + 0); Tris.Add(Base + 2); Tris.Add(Base + 1);
		Tris.Add(Base + 0); Tris.Add(Base + 3); Tris.Add(Base + 2);
		Tris.Add(Base + 0); Tris.Add(Base + 1); Tris.Add(Base + 2);
		Tris.Add(Base + 0); Tris.Add(Base + 2); Tris.Add(Base + 3);
	}
	const FProcMeshSection* Old = Mesh->GetProcMeshSection(0);
	if (bCheckOnly)
	{
		int32 Errors = 0;
		if (!Old || Old->ProcVertexBuffer.Num() != Verts.Num() || Old->ProcIndexBuffer.Num() != Tris.Num()) { ++Errors; }
		else
		{
			for (int32 I = 0; I < Verts.Num(); ++I) { if (Old->ProcVertexBuffer[I].Position != Verts[I]) { ++Errors; } }
			for (int32 I = 0; I < Tris.Num(); ++I) { if (Old->ProcIndexBuffer[I] != static_cast<uint32>(Tris[I])) { ++Errors; } }
		}
		JIPPerf::Check(JIPPerf::Ghost, Errors);
		return;
	}
	if (Verts.IsEmpty()) { Mesh->ClearAllMeshSections(); return; }
	// 全線分とも同じ両面の板。頂点数が同じなら位置だけ更新する。
	if (Old && Old->ProcVertexBuffer.Num() == Verts.Num())
	{
		Mesh->UpdateMeshSection(0, Verts, {}, {}, {}, {});
	}
	else
	{
		Mesh->CreateMeshSection(0, Verts, Tris, {}, {}, {}, {}, false);
	}
}

void AJIPBuildGhost::AddRect(const FVector2D& Center, const FVector2D& Size)
{
	const FVector2D H = Size * 0.5;
	const FVector2D P0 = Center + FVector2D(-H.X, -H.Y), P1 = Center + FVector2D(H.X, -H.Y), P2 = Center + FVector2D(H.X, H.Y), P3 = Center + FVector2D(-H.X, H.Y);
	AddSegment(P0, P1, 3.f); AddSegment(P1, P2, 3.f); AddSegment(P2, P3, 3.f); AddSegment(P3, P0, 3.f);
}

void AJIPBuildGhost::AddCircle(const FVector2D& Center, float Radius, int32 NumSides, float Thickness)
{
	for (int32 I = 0; I < NumSides; ++I)
	{
		const float A0 = 2.f * PI * I / NumSides, A1 = 2.f * PI * (I + 1) / NumSides;
		AddSegment(Center + FVector2D(FMath::Cos(A0), FMath::Sin(A0)) * Radius, Center + FVector2D(FMath::Cos(A1), FMath::Sin(A1)) * Radius, Thickness);
	}
}

// From から To へ向かう矢印
void AJIPBuildGhost::AddArrowTo(const FVector2D& From, const FVector2D& To)
{
	const FVector2D D = To - From;
	const float Len = D.Size();
	if (Len < 1.f) { return; }
	const FVector2D U = D / Len;
	const FVector2D N(-U.Y, U.X);
	AddSegment(From, To, 4.f);
	AddSegment(To, To - U * Len * 0.3f + N * Len * 0.22f, 4.f);
	AddSegment(To, To - U * Len * 0.3f - N * Len * 0.22f, 4.f);
}

// 正面 (+X) を向いた矢印
void AJIPBuildGhost::AddArrow(const FVector2D& From, float Length)
{
	const FVector2D Tip = From + FVector2D(Length, 0.f);
	AddSegment(From, Tip, 4.f);
	AddSegment(Tip, Tip + FVector2D(-Length * 0.4f, Length * 0.35f), 4.f);
	AddSegment(Tip, Tip + FVector2D(-Length * 0.4f, -Length * 0.35f), 4.f);
}

void AJIPBuildGhost::ShowRing(const FVector& Center, float Radius, bool bPower)
{
	SetActorLocationAndRotation(Center, FRotator::ZeroRotator);
	if (LastKind != -2 || !FMath::IsNearlyEqual(LastRingRadius, Radius) || bLastRingPower != bPower)
	{
		LastKind = -2;
		LastRingRadius = Radius;
		bLastRingPower = bPower;
		ClearSegments();
		AddCircle(FVector2D::ZeroVector, Radius, 64, Radius > 600.f ? 8.f : 3.f);
		RebuildMesh();
		SetAllMaterial(bPower ? Amber.Get() : Cyan.Get());
		Light->SetIntensity(0.f);
	}
	SetActorHiddenInGame(false);
}

void AJIPBuildGhost::Show(jip::EMachine Kind, const FVector& Location, float YawDeg, bool bValid, float LengthCm)
{
	HideRunPreviews();
	SetActorLocationAndRotation(Location, FRotator(0.f, YawDeg, 0.f));
	if (LastKind != static_cast<int32>(Kind) || (Kind == jip::EMachine::Conveyor && !FMath::IsNearlyEqual(LastLength, LengthCm)))
	{
		LastKind = static_cast<int32>(Kind);
		LastLength = LengthCm;
		bLastValid = !bValid; // 色を付け直す
		ClearSegments();
		Light->SetIntensity(2.f);
		switch (Kind)
		{
		case jip::EMachine::Generator:
			AddRect(FVector2D(0.f, 0.f), FVector2D(110.f, 80.f));   // 向きはないので、矢印は付けない
			break;
		case jip::EMachine::Collector:
			AddCircle(FVector2D(0.f, 0.f), 48.f);
			AddSegment(FVector2D(0.f, 0.f), FVector2D(-60.f, 0.f), 4.f);   // 出口パイプの向き
			AddCircle(FVector2D(-60.f, 0.f), 14.f, 12);                     // 出口の接続部
			AddArrow(FVector2D(-78.f, 0.f), -30.f);                          // 出口の向き (コンベアをつなぐ側)
			AddArrow(FVector2D(80.f, 0.f), -30.f);                           // 吸い込む側 (内向き)
			break;
		case jip::EMachine::Sorter:
		case jip::EMachine::Bander:
		case jip::EMachine::Packer:
		case jip::EMachine::SortBander:
			// 2つの樽 (IN・OUT) と、その上に浮いた本体
			AddRect(FVector2D(0.f, 0.f), FVector2D(76.f, 2.f * (AJIPSorter::BinOffsetCm + AJIPSorter::BinRadiusCm)));
			AddCircle(FVector2D(0.f, -AJIPSorter::BinOffsetCm), AJIPSorter::BinRadiusCm, 20);
			AddCircle(FVector2D(0.f, AJIPSorter::BinOffsetCm), AJIPSorter::BinRadiusCm, 20);
			AddArrowTo(FVector2D(0.f, -AJIPSorter::BinOffsetCm * 0.55f), FVector2D(0.f, AJIPSorter::BinOffsetCm * 0.55f));   // IN の樽から OUT の樽へ
			{
				// 後ろ側の床に「→IN   OUT→」(IN から OUT へ流れる向き。後ろから見て左から右に読める)
				const float Bx = -54.f, Off = AJIPSorter::BinOffsetCm;
				auto Seg = [this, Bx](float U0, float V0, float U1, float V1) { AddSegment(FVector2D(Bx + V0, U0), FVector2D(Bx + V1, U1), 3.f); };   // U: 横 (+Y)、V: 上 (+X)
				auto GlyphI = [&](float U) { Seg(U + 2.f, 0.f, U + 2.f, 16.f); };
				auto GlyphN = [&](float U) { Seg(U, 0.f, U, 16.f); Seg(U + 10.f, 0.f, U + 10.f, 16.f); Seg(U, 16.f, U + 10.f, 0.f); };
				auto GlyphO = [&](float U) { Seg(U, 0.f, U, 16.f); Seg(U + 10.f, 0.f, U + 10.f, 16.f); Seg(U, 0.f, U + 10.f, 0.f); Seg(U, 16.f, U + 10.f, 16.f); };
				auto GlyphU = [&](float U) { Seg(U, 0.f, U, 16.f); Seg(U + 10.f, 0.f, U + 10.f, 16.f); Seg(U, 0.f, U + 10.f, 0.f); };
				auto GlyphT = [&](float U) { Seg(U, 16.f, U + 10.f, 16.f); Seg(U + 5.f, 0.f, U + 5.f, 16.f); };
				auto ArrowY = [&](float U0, float U1) { Seg(U0, 8.f, U1, 8.f); Seg(U1, 8.f, U1 - 7.f, 14.f); Seg(U1, 8.f, U1 - 7.f, 2.f); };   // +Y へ向かう矢印
				// 「→IN」: IN の樽の外側 (-Y 端) から入る
				ArrowY(-Off - 34.f, -Off - 16.f);
				GlyphI(-Off - 10.f);
				GlyphN(-Off - 2.f);
				// 「OUT→」: OUT の樽から外 (+Y) へ出る
				GlyphO(Off - 34.f);
				GlyphU(Off - 20.f);
				GlyphT(Off - 6.f);
				ArrowY(Off + 12.f, Off + 34.f);
			}
			break;
		case jip::EMachine::DroneBase:
			AddCircle(FVector2D(0.f, 0.f), jip::DroneBaseRadiusCm, 24);                 // 離着陸台
			AddRect(FVector2D(-62.f, 0.f), FVector2D(54.f, 54.f));                         // 箱
			AddCircle(FVector2D(-95.f, 0.f), 12.f, 12);                                    // 出口の接続部
			AddArrow(FVector2D(-112.f, 0.f), -30.f);
			break;
		case jip::EMachine::Conveyor:
			AddRect(FVector2D(LengthCm * 0.5f, 0.f), FVector2D(LengthCm, 34.f));
			AddCircle(FVector2D(8.f, 0.f), 17.f, 12);                                   // 両端の接続部
			AddCircle(FVector2D(LengthCm - 8.f, 0.f), 17.f, 12);
			AddArrow(FVector2D(LengthCm * 0.5f - 25.f, 0.f), 50.f);   // 流れる向き
			break;
		default:
			break;
		}
		RebuildMesh();
	}
	if (bLastValid != bValid)
	{
		bLastValid = bValid;
		SetAllMaterial(bValid ? Green.Get() : Red.Get());
		Light->SetLightColor(bValid ? FLinearColor(0.2f, 1.f, 0.3f) : FLinearColor(0.2f, 0.2f, 0.1f));
	}
	UpdatePreview(Kind, Location, YawDeg, bValid, LengthCm);
	SetActorHiddenInGame(false);
}
