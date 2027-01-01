#include "Game/JIPDiscardTray.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/TextRenderComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Game/JIPEnvironment.h"
#include "UObject/ConstructorHelpers.h"

AJIPDiscardTray::AJIPDiscardTray()
{
	PrimaryActorTick.bCanEverTick = true;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* Cube = CubeFinder.Object;

	// 緑のフェルトのテーブル (180 x 100 x 90cm)
	Table = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Table"));
	Table->SetupAttachment(Root);
	Table->SetStaticMesh(Cube);
	Table->SetRelativeLocation(FVector(0.f, 0.f, 45.f));
	Table->SetRelativeScale3D(FVector(1.8f, 1.0f, 0.9f));

	// トレイ本体 (40 x 30 x 12cm)
	Tray = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Tray"));
	Tray->SetupAttachment(Root);
	Tray->SetStaticMesh(Cube);
	Tray->SetRelativeLocation(FVector(0.f, 0.f, 96.f));
	Tray->SetRelativeScale3D(FVector(0.4f, 0.3f, 0.12f));
	Tray->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// 投入口 (光る)
	Slot = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Slot"));
	Slot->SetupAttachment(Root);
	Slot->SetStaticMesh(Cube);
	Slot->SetRelativeLocation(FVector(0.f, 0.f, 102.5f));
	Slot->SetRelativeScale3D(FVector(0.3f, 0.08f, 0.01f));
	Slot->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// ---- 細部: 台座・金の帯・柱・フェルト・革のふち・金の線・チップの山・投入口の枠と看板灯 ----
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	UStaticMesh* Cyl = CylFinder.Object;
	auto Part = [this](const TCHAR* Name, UStaticMesh* Mesh, const FVector& Loc, const FVector& SizeCm, const FRotator& Rot = FRotator::ZeroRotator)
	{
		UStaticMeshComponent* P = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		P->SetupAttachment(Root);
		P->SetStaticMesh(Mesh);
		P->SetRelativeLocation(Loc);
		P->SetRelativeRotation(Rot);
		P->SetRelativeScale3D(SizeCm / 100.f);
		P->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		return P;
	};
	Part(TEXT("TBlackPlinth"), Cube, FVector(0.f, 0.f, 4.f), FVector(186.f, 106.f, 8.f));
	Part(TEXT("TGoldBandLow"), Cube, FVector(0.f, 0.f, 14.f), FVector(182.f, 102.f, 3.f));
	Part(TEXT("TGoldBandHigh"), Cube, FVector(0.f, 0.f, 82.f), FVector(182.f, 102.f, 3.f));
	for (int32 I = 0; I < 4; ++I)
	{
		const float SX = (I & 1) ? 1.f : -1.f, SY = (I & 2) ? 1.f : -1.f;
		Part(*FString::Printf(TEXT("TGoldPost%d"), I), Cyl, FVector(SX * 88.f, SY * 48.f, 45.f), FVector(9.f, 9.f, 90.f));
	}
	Part(TEXT("TFelt"), Cube, FVector(0.f, 0.f, 91.f), FVector(176.f, 96.f, 2.f));
	Part(TEXT("TRailL"), Cube, FVector(0.f, -45.5f, 93.f), FVector(180.f, 9.f, 6.f));
	Part(TEXT("TRailR"), Cube, FVector(0.f, 45.5f, 93.f), FVector(180.f, 9.f, 6.f));
	Part(TEXT("TRailA"), Cube, FVector(-85.5f, 0.f, 93.f), FVector(9.f, 82.f, 6.f));
	Part(TEXT("TRailB"), Cube, FVector(85.5f, 0.f, 93.f), FVector(9.f, 82.f, 6.f));
	Part(TEXT("TGoldLineL"), Cube, FVector(0.f, -34.f, 92.2f), FVector(150.f, 0.8f, 0.4f));
	Part(TEXT("TGoldLineR"), Cube, FVector(0.f, 34.f, 92.2f), FVector(150.f, 0.8f, 0.4f));
	Part(TEXT("TGoldLineA"), Cube, FVector(-75.f, 0.f, 92.2f), FVector(0.8f, 68.f, 0.4f));
	Part(TEXT("TGoldLineB"), Cube, FVector(75.f, 0.f, 92.2f), FVector(0.8f, 68.f, 0.4f));
	// チップの山 (赤・青・黒)。縁に白い帯
	struct FStack { float X, Y; int32 Color; float H; };
	const FStack Stacks[] = { {-70.f, -28.f, 0, 5.6f}, {-62.f, -28.f, 0, 4.2f}, {-70.f, -20.f, 1, 4.9f}, {68.f, 26.f, 2, 5.6f}, {60.f, 26.f, 1, 3.5f}, {68.f, 18.f, 0, 4.2f}, {-66.f, 30.f, 2, 3.5f} };
	int32 SI = 0;
	for (const FStack& S : Stacks)
	{
		Part(*FString::Printf(TEXT("TChip%d_%d"), S.Color, SI), Cyl, FVector(S.X, S.Y, 92.f + S.H * 0.5f), FVector(4.2f, 4.2f, S.H));
		Part(*FString::Printf(TEXT("TChipBand%d"), SI), Cyl, FVector(S.X, S.Y, 92.f + S.H * 0.5f), FVector(4.3f, 4.3f, S.H * 0.35f));
		++SI;
	}
	// 投入口の枠 (金) と、後ろの看板灯
	Part(TEXT("TSlotFrameA"), Cube, FVector(0.f, -18.f, 103.5f), FVector(34.f, 2.f, 3.f));
	Part(TEXT("TSlotFrameB"), Cube, FVector(0.f, 18.f, 103.5f), FVector(34.f, 2.f, 3.f));
	Part(TEXT("TSlotFrameC"), Cube, FVector(-18.f, 0.f, 103.5f), FVector(2.f, 38.f, 3.f));
	Part(TEXT("TSlotFrameD"), Cube, FVector(18.f, 0.f, 103.5f), FVector(2.f, 38.f, 3.f));
	Part(TEXT("TLampPost"), Cyl, FVector(-30.f, 0.f, 112.f), FVector(2.5f, 2.5f, 32.f));
	Part(TEXT("TLampBar"), Cube, FVector(-30.f, 0.f, 130.f), FVector(4.f, 44.f, 6.f));

	FlyCards = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("FlyCards"));
	FlyCards->SetupAttachment(Root);
	FlyCards->SetMobility(EComponentMobility::Movable);
	FlyCards->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	FlyCards->SetUsingAbsoluteLocation(true);
	FlyCards->SetUsingAbsoluteRotation(true);
	FlyCards->CastShadow = true;

	Glow = CreateDefaultSubobject<UPointLightComponent>(TEXT("Glow"));
	Glow->SetupAttachment(Root);
	Glow->SetRelativeLocation(FVector(0.f, 0.f, 130.f));
	Glow->SetIntensityUnits(ELightUnits::Candelas);
	Glow->SetIntensity(1.5f);
	Glow->SetLightColor(FLinearColor(0.3f, 1.f, 0.5f));
	Glow->SetAttenuationRadius(250.f);
	Glow->SetCastShadows(false);
}

void AJIPDiscardTray::BeginPlay()
{
	Super::BeginPlay();
	Table->SetMaterial(0, AJIPEnvironment::MakeSolid(this, FLinearColor(0.01f, 0.13f, 0.05f), 0.9f));
	Tray->SetMaterial(0, AJIPEnvironment::MakeSolid(this, FLinearColor(0.03f, 0.03f, 0.03f), 0.35f, 0.6f));
	Slot->SetMaterial(0, AJIPEnvironment::MakeSolid(this, FLinearColor(0.2f, 1.f, 0.4f), 0.4f, 0.f, FLinearColor(0.6f, 3.f, 1.2f)));
	Table->SetMaterial(0, AJIPEnvironment::MakeSolid(this, FLinearColor(0.04f, 0.016f, 0.01f), 0.25f));   // 光沢のある濃い木

	UMaterialInstanceDynamic* Black = AJIPEnvironment::MakeSolid(this, FLinearColor(0.008f, 0.008f, 0.01f), 0.5f);
	UMaterialInstanceDynamic* Gold = AJIPEnvironment::MakeSolid(this, FLinearColor(0.6f, 0.42f, 0.13f), 0.28f, 1.f);
	UMaterialInstanceDynamic* Felt = AJIPEnvironment::MakeSolid(this, FLinearColor(0.008f, 0.1f, 0.04f), 0.95f);
	UMaterialInstanceDynamic* Leather = AJIPEnvironment::MakeSolid(this, FLinearColor(0.025f, 0.012f, 0.008f), 0.35f);
	UMaterialInstanceDynamic* LampMat = AJIPEnvironment::MakeSolid(this, FLinearColor(0.2f, 1.f, 0.4f), 0.4f, 0.f, FLinearColor(0.6f, 3.f, 1.2f));
	UMaterialInstanceDynamic* ChipMat[3] = {
		AJIPEnvironment::MakeSolid(this, FLinearColor(0.5f, 0.02f, 0.02f), 0.35f),
		AJIPEnvironment::MakeSolid(this, FLinearColor(0.03f, 0.08f, 0.5f), 0.35f),
		AJIPEnvironment::MakeSolid(this, FLinearColor(0.015f, 0.015f, 0.018f), 0.35f) };
	UMaterialInstanceDynamic* ChipBand = AJIPEnvironment::MakeSolid(this, FLinearColor(0.8f, 0.8f, 0.75f), 0.4f);
	TInlineComponentArray<UStaticMeshComponent*> Parts;
	GetComponents(Parts);
	for (UStaticMeshComponent* P : Parts)
	{
		const FString N = P->GetName();
		if (!N.StartsWith(TEXT("T")) || N == TEXT("Table") || N == TEXT("Tray")) { continue; }
		if (N.StartsWith(TEXT("TBlack"))) { P->SetMaterial(0, Black); }
		else if (N.StartsWith(TEXT("TGold")) || N.StartsWith(TEXT("TSlotFrame"))) { P->SetMaterial(0, Gold); }
		else if (N == TEXT("TFelt")) { P->SetMaterial(0, Felt); }
		else if (N.StartsWith(TEXT("TRail"))) { P->SetMaterial(0, Leather); }
		else if (N.StartsWith(TEXT("TChipBand"))) { P->SetMaterial(0, ChipBand); }
		else if (N.StartsWith(TEXT("TChip"))) { P->SetMaterial(0, ChipMat[FMath::Clamp(FCString::Atoi(*N.Mid(5, 1)), 0, 2)]); }
		else if (N == TEXT("TLampPost")) { P->SetMaterial(0, Gold); }
		else if (N == TEXT("TLampBar")) { P->SetMaterial(0, LampMat); }
	}
}

void AJIPDiscardTray::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	TickDeposit(DeltaSeconds);
	TickPopups(DeltaSeconds);
	if (PulseTime > 0.f)
	{
		PulseTime = FMath::Max(0.f, PulseTime - DeltaSeconds);
		Glow->SetIntensity(1.5f + 12.f * PulseTime);
	}
}

bool AJIPDiscardTray::IsInReach(const FVector& Location) const
{
	return FVector::Dist2D(Location, GetActorLocation()) < ReachRadius;
}

// 照準だけに使う天板と投入口（縁を含む）。歩行や投げ札の当たりは変えない。
bool AJIPDiscardTray::HitsTop(const FVector& Start, const FVector& End) const
{
	const FTransform& TrayTransform = GetActorTransform();
	const FVector A = TrayTransform.InverseTransformPosition(Start);
	const FVector B = TrayTransform.InverseTransformPosition(End);
	const FBox Top(FVector(-90., -50., 90.), FVector(90., 50., 96.));
	const FBox Inlet(FVector(-20., -19., 90.), FVector(20., 19., 105.));
	return FMath::LineBoxIntersection(Top, A, B, B - A) || FMath::LineBoxIntersection(Inlet, A, B, B - A);
}

FVector AJIPDiscardTray::GetDeliveryPoint() const
{
	return Slot->GetComponentLocation();
}

void AJIPDiscardTray::PlayPayout(int64 Cents)
{
	PulseTime = Cents > 0 ? 1.f : 0.3f;
}

// ============================================================================
// 流し込みの演出
// ============================================================================
void AJIPDiscardTray::PlayDeposit(const FVector& From, const FVector& FromRight, const TArray<jip::Card>& Sample, UStaticMesh* CardMesh, UMaterialInterface* CardMaterial)
{
	if (!CardMesh || Sample.Num() == 0) { return; }
	if (FlyCards->GetStaticMesh() != CardMesh)
	{
		FlyCards->SetStaticMesh(CardMesh);
		FlyCards->SetMaterial(0, CardMaterial);
		FlyCards->SetNumCustomDataFloats(4);
	}
	FlyCards->ClearInstances();
	Flying.Reset();
	FlyTime = 0.f;

	const int32 N = FMath::Min(Sample.Num(), MaxFlyCards);
	const FVector Target = Slot->GetComponentLocation();
	FRandomStream R(static_cast<int32>(FPlatformTime::Cycles()));
	TArray<FTransform> Hidden;
	Hidden.Init(FTransform(FQuat::Identity, Target, FVector(0.001)), N);
	FlyCards->AddInstances(Hidden, false, true);
	for (int32 I = 0; I < N; ++I)
	{
		FFlyCard F;
		// 手元の扇から少しずつずらして出す
		F.Start = From + FromRight * R.FRandRange(-4.f, 4.f) + FVector(0.f, 0.f, R.FRandRange(-2.f, 2.f));
		F.Ctrl = (F.Start + Target) * 0.5f + FVector(0.f, 0.f, 35.f + R.FRandRange(0.f, 15.f));
		F.StartRot = FQuat(FRotator(R.FRandRange(-30.f, 30.f), R.FRandRange(0.f, 360.f), R.FRandRange(-30.f, 30.f)));
		F.Delay = (N > 1) ? FlowSeconds * static_cast<float>(I) / static_cast<float>(N - 1) : 0.f;
		Flying.Add(F);

		const jip::Card& C = Sample[I];
		const float Data[4] = {
			static_cast<float>(jip::AtlasFrontIndex(C)),
			static_cast<float>(jip::AtlasBackIndex(C)),
			C.Condition == 0 ? 1.f : (C.Condition == 1 ? 0.35f : 0.f),
			0.f,
		};
		FlyCards->SetCustomData(I, TArrayView<const float>(Data, 4), true);
	}
}

void AJIPDiscardTray::TickDeposit(float DeltaSeconds)
{
	if (Flying.Num() == 0) { return; }
	FlyTime += DeltaSeconds;

	const FVector Target = Slot->GetComponentLocation();
	// 投入口に縦に差し込む向き (カードの面がトレイの前後を向き、長辺が縦)
	const FVector TX = GetActorForwardVector();
	const FVector TY(0.f, 0.f, 1.f);
	const FVector TZ = FVector::CrossProduct(TX, TY);
	const FQuat EndRot(FMatrix(TX, TY, TZ, FVector::ZeroVector));

	TArray<FTransform> Xf;
	Xf.SetNumUninitialized(Flying.Num());
	bool bAllDone = true;
	for (int32 I = 0; I < Flying.Num(); ++I)
	{
		const FFlyCard& F = Flying[I];
		const float A = FMath::Clamp((FlyTime - F.Delay) / FlightSeconds, 0.f, 1.f);
		if (A < 1.f) { bAllDone = false; }
		if (FlyTime < F.Delay || A >= 1.f)
		{
			Xf[I] = FTransform(FQuat::Identity, Target, FVector(0.001));
			continue;
		}
		const float E = A * A * (3.f - 2.f * A);
		const FVector P1 = FMath::Lerp(F.Start, F.Ctrl, E);
		const FVector P2 = FMath::Lerp(F.Ctrl, Target - FVector(0.f, 0.f, 6.f), E);
		const FVector Pos = FMath::Lerp(P1, P2, E);
		const FQuat Rot = FQuat::Slerp(F.StartRot, EndRot, FMath::Min(1.f, E * 1.3f));
		const float Scale = 1.f - FMath::SmoothStep(0.85f, 1.f, A);
		Xf[I] = FTransform(Rot, Pos, FVector(FMath::Max(Scale, 0.001f)));
	}
	FlyCards->BatchUpdateInstancesTransforms(0, Xf, true, true, false);
	if (bAllDone)
	{
		Flying.Reset();
		FlyCards->ClearInstances();
	}
	else
	{
		PulseTime = FMath::Max(PulseTime, 0.4f);
	}
}

// ============================================================================
// 報酬のポップ
// ============================================================================
void AJIPDiscardTray::PopReward(const FString& Text, const FColor& Color, float HeightOffset)
{
	UTextRenderComponent* C = NewObject<UTextRenderComponent>(this);
	C->SetupAttachment(Root);
	C->RegisterComponent();
	C->SetText(FText::FromString(Text));
	C->SetWorldSize(34.f);
	C->SetHorizontalAlignment(EHTA_Center);
	C->SetTextRenderColor(Color);
	C->SetCastShadow(false);
	C->SetWorldLocation(GetDeliveryPoint() + FVector(0.f, 0.f, 50.f));
	FPopup P;
	P.Text = C;
	P.Offset = HeightOffset;
	Popups.Add(P);
	// 古いものが溜まりすぎないように
	while (Popups.Num() > 8)
	{
		if (Popups[0].Text) { Popups[0].Text->DestroyComponent(); }
		Popups.RemoveAt(0);
	}
}

void AJIPDiscardTray::TickPopups(float DeltaSeconds)
{
	if (Popups.Num() == 0) { return; }
	FVector Eye = FVector::ZeroVector;
	bool bHasEye = false;
	if (const APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		if (const APawn* Pawn = PC->GetPawn()) { Eye = Pawn->GetActorLocation(); bHasEye = true; }
	}
	const float Life = 2.2f;
	for (int32 I = Popups.Num() - 1; I >= 0; --I)
	{
		FPopup& P = Popups[I];
		P.Age += DeltaSeconds;
		if (P.Age >= Life || !P.Text)
		{
			if (P.Text) { P.Text->DestroyComponent(); }
			Popups.RemoveAt(I);
			continue;
		}
		const float A = P.Age / Life;
		const FVector Base = GetDeliveryPoint();
		P.Text->SetWorldLocation(Base + FVector(0.f, 0.f, 50.f + P.Offset + 90.f * (1.f - FMath::Square(1.f - A))));
		if (bHasEye)
		{
			P.Text->SetWorldRotation(FRotator(0.f, (Eye - Base).Rotation().Yaw, 0.f));
		}
		// 最初にぽんと大きくなり、最後に小さくなって消える
		const float Pop = A < 0.1f ? FMath::Lerp(0.6f, 1.2f, A / 0.1f) : (A > 0.7f ? FMath::Lerp(1.f, 0.f, (A - 0.7f) / 0.3f) : 1.f);
		P.Text->SetWorldSize(34.f * Pop);
	}
}
