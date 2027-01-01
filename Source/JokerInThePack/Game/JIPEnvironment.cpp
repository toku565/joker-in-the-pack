#include "Game/JIPEnvironment.h"

#include "Cards/JIPCardField.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Core/JIPCoreTypes.h"
#include "Core/JIPRules.h"

#include "Components/ExponentialHeightFogComponent.h"
#include "Components/PostProcessComponent.h"
#include "Game/JIPSaveGame.h"
#include "Game/JIPGameMode.h"
#include "Engine/World.h"
#include "Components/RectLightComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

namespace
{
	const TCHAR* SolidMaterialPath = TEXT("/Game/JokerInThePack/Materials/M_Solid.M_Solid");
	const TCHAR* EnvFallbackMaterialPath = TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial");
	const TCHAR* CubePath = TEXT("/Engine/BasicShapes/Cube.Cube");
}

AJIPEnvironment::AJIPEnvironment()
{
	PrimaryActorTick.bCanEverTick = true;   // 画面のカードを回す
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Root->SetMobility(EComponentMobility::Movable);
	SetRootComponent(Root);
}

// 見つけたジョーカーを、スロットマシン風の箱の画面に、取得順に飾る。
// 部屋の中から壁 (+X 側) を見ると、Y が小さい方が左。1枚目をいちばん左の箱に、2枚目をその右の箱に...
void AJIPEnvironment::SetJokerDisplay(const TArray<int32>& FoundJokerIdsInOrder, AJIPCardField* Field)
{
	JokerOrder = FoundJokerIdsInOrder;
	DisplayField = Field;
	if (Field && !CabinetSolids.IsEmpty())
	{
		Field->SetRoomCollision(static_cast<float>(RoomBoundsCache.Max.Z), CabinetSolids);
	}
	RefreshJokerDisplay();
}

void AJIPEnvironment::RefreshJokerDisplay()
{
	AJIPCardField* Field = DisplayField.Get();
	if (!Field || !Field->GetCardMesh() || Cabinets.Num() == 0) { return; }
	const int32 N = Cabinets.Num();
	if (!bJokerCardsReady)
	{
		JokerCards = NewObject<UInstancedStaticMeshComponent>(this);
		JokerCards->SetupAttachment(Root);
		JokerCards->SetMobility(EComponentMobility::Movable);
		JokerCards->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		JokerCards->CastShadow = false;
		JokerCards->SetStaticMesh(Field->GetCardMesh());
		JokerCards->SetMaterial(0, Field->GetCardMaterial());
		JokerCards->SetNumCustomDataFloats(4);
		JokerCards->RegisterComponent();
		TArray<FTransform> Init;
		Init.Init(FTransform(FQuat::Identity, FVector(0.f, 0.f, -500.f), FVector(0.001f)), N);
		JokerCards->AddInstances(Init, false, false, true);
		bJokerCardsReady = true;
	}
	for (int32 I = 0; I < N && I < JokerOrder.Num(); ++I)
	{
		if (!JokerLights.IsValidIndex(I) || !JokerLights[I])
		{
			JokerLights.SetNum(FMath::Max(JokerLights.Num(), I + 1));
			UPointLightComponent* PL = NewObject<UPointLightComponent>(this);
			PL->SetMobility(EComponentMobility::Movable);
			PL->SetupAttachment(Root);
			PL->SetRelativeLocation(Cabinets[I] + FVector(-34.f, 0.f, 14.f));
			PL->SetIntensity(700.f);
			PL->SetLightColor(FLinearColor(1.f, 0.93f, 0.8f));
			PL->SetAttenuationRadius(60.f);
			PL->SetCastShadows(false);
			PL->RegisterComponent();
			JokerLights[I] = PL;
		}
		// 光の柱 (札の色)
		if (!JokerPillars.IsValidIndex(I) || !JokerPillars[I])
		{
			JokerPillars.SetNum(FMath::Max(JokerPillars.Num(), I + 1));
			PillarMats.SetNum(FMath::Max(PillarMats.Num(), I + 1));
			UMaterialInstanceDynamic* Mat = MakeGlass(this, FLinearColor::White, 0.2f);
			UStaticMeshComponent* Pillar = AddPart(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"), Cabinets[I] + FVector(-21.f, 0.f, 300.f), FVector(26.f, 26.f, 100.f), FRotator::ZeroRotator, Mat);
			if (Pillar) { Pillar->SetCastShadow(false); }
			JokerPillars[I] = Pillar;
			PillarMats[I] = Mat;
		}
		if (PillarMats[I])
		{
			const jip::JokerDef* Def = jip::FindJoker(JokerOrder[I]);
			FLinearColor Col(0.9f, 0.9f, 0.95f);
			if (Def)
			{
				switch (Def->Rarity)
				{
				case jip::ERarity::Uncommon: Col = FLinearColor(0.4f, 0.9f, 1.f); break;
				case jip::ERarity::Rare: Col = FLinearColor(0.9f, 0.5f, 1.f); break;
				case jip::ERarity::Legendary: Col = FLinearColor(1.f, 0.78f, 0.15f); break;
				default: break;
				}
			}
			PillarMats[I]->SetVectorParameterValue(TEXT("Color"), Col);
		}
		JokerFoundTime.SetNum(FMath::Max(JokerFoundTime.Num(), I + 1));
		if (I >= PrevJokerCount) { JokerFoundTime[I] = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0; }   // 新しく並んだ台は、柱がすっと伸びる
		jip::Card C;
		C.Kind = static_cast<uint8_t>(jip::ECardKind::Joker);
		C.JokerId = static_cast<uint8_t>(JokerOrder[I]);
		C.FaceUp = 1;
		C.Condition = 2;
		const float Data[4] = { static_cast<float>(jip::AtlasFrontIndex(C)), static_cast<float>(jip::AtlasBackIndex(C)), 0.f, 0.f };
		JokerCards->SetCustomData(I, TArrayView<const float>(Data, 4), false);
	}
	PrevJokerCount = JokerOrder.Num();
	UpdateJokerSpin();
}

// 画面の前に、斜めに立ったカードを、ゆっくり回して見せる (向きは毎フレーム変える)
void AJIPEnvironment::UpdateJokerSpin()
{
	if (!bJokerCardsReady || !JokerCards) { return; }
	const int32 N = Cabinets.Num();
	const double T = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	// カードの面は部屋 (-X) を向く
	const FQuat Facing(FMatrix(FVector(0.f, -1.f, 0.f), FVector(0.f, 0.f, 1.f), FVector(-1.f, 0.f, 0.f), FVector::ZeroVector));
	const FQuat Lean(FVector(1.f, 0.f, 0.f), FMath::DegreesToRadians(-20.f));   // 面の中で斜めに傾ける
	TArray<FTransform>& Xf = JokerTransforms;
	Xf.SetNumUninitialized(N, EAllowShrinking::No);
	for (int32 I = JokerOrder.Num(); I < N; ++I)
	{
		Xf[I] = FTransform(FQuat::Identity, FVector(0.f, 0.f, -500.f), FVector(0.001f));
	}
	for (int32 I = 0; I < N && I < JokerOrder.Num(); ++I)
	{
		const FQuat Rot = Lean * Facing;   // 回さない。斜めのまま、上下にふわふわ
		const float Bob = 4.f * FMath::Sin(static_cast<float>(T) * 1.5f + I * 0.9f);
		Xf[I] = FTransform(Rot, Cabinets[I] + FVector(-21.f, 0.f, Bob), FVector(3.0f));
	}
	JokerCards->BatchUpdateInstancesTransforms(0, Xf, true, false, true);

	// 光の柱: 台の上から天井まで。見つけた直後は、下から伸びる。ゆっくり脈打つ
	const AJIPGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AJIPGameMode>() : nullptr;
	const bool bSteady = GM && GM->GetSave() && GM->GetSave()->Options.bReduceFlashing;
	const float TopZ = static_cast<float>(RoomBoundsCache.Max.Z);
	for (int32 I = 0; I < JokerPillars.Num(); ++I)
	{
		UStaticMeshComponent* Pillar = JokerPillars[I];
		if (!Pillar) { continue; }
		if (I >= JokerOrder.Num() || I >= Cabinets.Num()) { Pillar->SetVisibility(false); continue; }
		const float Grow = FMath::Clamp(static_cast<float>((T - JokerFoundTime.GetData()[I]) / 1.4), 0.f, 1.f);
		const float Ease = 1.f - FMath::Pow(1.f - Grow, 3.f);
		const float BaseZ = 176.f;
		const float Full = FMath::Max(50.f, TopZ - BaseZ);
		const float Hh = Full * Ease;
		Pillar->SetVisibility(Hh > 1.f);
		Pillar->SetRelativeLocation(Cabinets[I] + FVector(-21.f, 0.f, BaseZ - 120.f + Hh * 0.5f));
		Pillar->SetRelativeScale3D(FVector(0.26f, 0.26f, Hh / 100.f));
		if (PillarMats.IsValidIndex(I) && PillarMats[I])
		{
			PillarMats[I]->SetScalarParameterValue(TEXT("Opacity"), bSteady ? 0.16f : 0.16f + 0.08f * FMath::Sin(static_cast<float>(T) * 2.2f + I));
		}
	}
}

void AJIPEnvironment::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (JokerOrder.Num() > 0) { UpdateJokerSpin(); }
}

// 視線 (Origin から Dir) が、ジョーカーを飾った画面に当たっていれば、その画面の番号 (取得順) を返す。なければ -1
int32 AJIPEnvironment::FindJokerScreenUnderRay(const FVector& Origin, const FVector& Dir, float MaxDist) const
{
	int32 Best = -1;
	float BestDist = MaxDist;
	const FVector End = Origin + Dir.GetSafeNormal() * MaxDist;
	for (int32 I = 0; I < Cabinets.Num() && I < JokerOrder.Num(); ++I)
	{
		// 台の正面ぜんたい (幅 84cm・床から 186cm まで)。画面のくぼみだけだと小さくて、台を狙っても外れていた
		const FBox Screen = FBox::BuildAABB(Cabinets[I] + FVector(-28.f, 0.f, -22.f), FVector(20.f, 42.f, 88.f));
		FVector HitLoc, HitNormal;
		float HitTime = 0.f;
		if (FMath::LineExtentBoxIntersection(Screen, Origin, End, FVector::ZeroVector, HitLoc, HitNormal, HitTime))
		{
			const float D = static_cast<float>(FVector::Dist(Origin, HitLoc));
			if (D < BestDist) { BestDist = D; Best = I; }
		}
	}
	return Best;
}

bool AJIPEnvironment::HitsFixture(const FVector2D& P, float Margin) const
{
	for (const FBox2D& B : Fixtures)
	{
		if (P.X > B.Min.X - Margin && P.X < B.Max.X + Margin && P.Y > B.Min.Y - Margin && P.Y < B.Max.Y + Margin) { return true; }
	}
	return false;
}

UMaterialInstanceDynamic* AJIPEnvironment::MakeGlass(UObject* Outer, const FLinearColor& Color, float Opacity)
{
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/JokerInThePack/Materials/M_Glass.M_Glass"));
	if (!Base) { return nullptr; }
	UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Base, Outer);
	MID->SetVectorParameterValue(TEXT("Color"), Color);
	MID->SetScalarParameterValue(TEXT("Opacity"), Opacity);
	return MID;
}

UMaterialInstanceDynamic* AJIPEnvironment::MakeCasinoSurface(UObject* Outer, int32 Mode, const FLinearColor& Fallback)
{
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/JokerInThePack/Materials/M_Casino.M_Casino"));
	if (!Base) { return MakeSolid(Outer, Fallback, 0.8f); }
	UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Base, Outer);
	MID->SetScalarParameterValue(TEXT("Mode"), static_cast<float>(Mode));
	return MID;
}

UMaterialInstanceDynamic* AJIPEnvironment::MakeSolid(UObject* Outer, const FLinearColor& Color, float Roughness, float Metallic, const FLinearColor& Emissive)
{
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, SolidMaterialPath);
	if (!Base)
	{
		Base = LoadObject<UMaterialInterface>(nullptr, EnvFallbackMaterialPath);
	}
	UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Base, Outer);
	MID->SetVectorParameterValue(TEXT("Color"), Color);
	MID->SetScalarParameterValue(TEXT("Roughness"), Roughness);
	MID->SetScalarParameterValue(TEXT("Metallic"), Metallic);
	MID->SetVectorParameterValue(TEXT("Emissive"), Emissive);
	return MID;
}

UStaticMeshComponent* AJIPEnvironment::AddBox(const FVector& Center, const FVector& SizeCm, UMaterialInterface* Material, bool bCollision)
{
	if (!CubeMesh)
	{
		CubeMesh = LoadObject<UStaticMesh>(nullptr, CubePath);
	}
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
	C->SetMobility(EComponentMobility::Movable);
	C->SetStaticMesh(CubeMesh);
	C->SetupAttachment(Root);
	C->SetRelativeLocation(Center);
	C->SetRelativeScale3D(SizeCm / 100.f);
	C->SetMaterial(0, Material);
	C->SetCollisionProfileName(bCollision ? UCollisionProfile::BlockAll_ProfileName : UCollisionProfile::NoCollision_ProfileName);
	C->RegisterComponent();
	AddInstanceComponent(C);
	return C;
}

UStaticMeshComponent* AJIPEnvironment::AddPart(const TCHAR* MeshPath, const FVector& Center, const FVector& SizeCm, const FRotator& Rot, UMaterialInterface* Material)
{
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
	C->SetMobility(EComponentMobility::Movable);
	C->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, MeshPath));
	C->SetupAttachment(Root);
	C->SetRelativeLocation(Center);
	C->SetRelativeRotation(Rot);
	C->SetRelativeScale3D(SizeCm / 100.f);
	C->SetMaterial(0, Material);
	C->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	C->RegisterComponent();
	AddInstanceComponent(C);
	return C;
}

void AJIPEnvironment::BuildCasino(const FBox& RoomBounds)
{
	RoomBoundsCache = RoomBounds;
	Fixtures.Reset();
	Cabinets.Reset();
	CabinetSolids.Reset();
	const FVector Size = RoomBounds.GetSize();
	const FVector Center = RoomBounds.GetCenter();
	const float CeilingZ = static_cast<float>(RoomBounds.Max.Z);
	const float Wall = 40.f;

	UMaterialInstanceDynamic* Carpet = MakeCasinoSurface(this, 0, FLinearColor(0.12f, 0.015f, 0.02f));
	UMaterialInstanceDynamic* WallMat = MakeCasinoSurface(this, 1, FLinearColor(0.05f, 0.04f, 0.035f));
	UMaterialInstanceDynamic* Trim = MakeSolid(this, FLinearColor(0.55f, 0.38f, 0.12f), 0.3f, 1.f);
	UMaterialInstanceDynamic* Ceiling = MakeCasinoSurface(this, 2, FLinearColor(0.02f, 0.02f, 0.025f));
	UMaterialInstanceDynamic* Felt = MakeSolid(this, FLinearColor(0.01f, 0.12f, 0.05f), 0.9f);
	UMaterialInstanceDynamic* Wood = MakeSolid(this, FLinearColor(0.08f, 0.035f, 0.015f), 0.45f);
	UMaterialInstanceDynamic* Lacquer = MakeSolid(this, FLinearColor(0.035f, 0.012f, 0.008f), 0.22f);
	UMaterialInstanceDynamic* Black = MakeSolid(this, FLinearColor(0.008f, 0.008f, 0.01f), 0.5f);
	UMaterialInstanceDynamic* Chrome = MakeSolid(this, FLinearColor(0.75f, 0.76f, 0.8f), 0.18f, 1.f);
	UMaterialInstanceDynamic* Marquee = MakeSolid(this, FLinearColor(0.35f, 0.18f, 0.03f), 0.4f, 0.f, FLinearColor(0.5f, 0.25f, 0.04f));
	UMaterialInstanceDynamic* LeverBall = MakeSolid(this, FLinearColor(0.7f, 0.02f, 0.02f), 0.12f, 0.f, FLinearColor(0.4f, 0.f, 0.f));
	UMaterialInstanceDynamic* ScreenCover = nullptr;   // ガラスを重ねると画面が白っぽく浮くので、付けない
	UMaterialInstanceDynamic* Buttons[5];
	{
		static const FLinearColor Em[5] = { FLinearColor(3.f, 0.2f, 0.15f), FLinearColor(3.f, 2.2f, 0.2f), FLinearColor(0.3f, 3.f, 0.5f), FLinearColor(0.3f, 1.2f, 3.f), FLinearColor(3.f, 0.4f, 2.f) };
		for (int32 B = 0; B < 5; ++B) { Buttons[B] = MakeSolid(this, Em[B] * 0.2f, 0.2f, 0.f, Em[B] * 0.4f); }
	}
	UMaterialInstanceDynamic* LampGlow = MakeSolid(this, FLinearColor(1.f, 0.85f, 0.6f), 0.5f, 0.f, FLinearColor(6.f, 4.6f, 3.0f));
	UMaterialInstanceDynamic* ScreenGlow = MakeSolid(this, FLinearColor(0.02f, 0.03f, 0.08f), 0.2f, 0.f, FLinearColor(0.02f, 0.05f, 0.2f));   // くぼみの奥の壁 (藍色)
	UMaterialInstanceDynamic* StageFloor = MakeSolid(this, FLinearColor(0.03f, 0.04f, 0.08f), 0.15f, 0.2f, FLinearColor(0.02f, 0.07f, 0.2f));   // 小部屋の床 (うっすら青く光る)

	// ---- 床・壁・天井 ----
	AddBox(FVector(Center.X, Center.Y, -10.f), FVector(Size.X + 2.f * Wall, Size.Y + 2.f * Wall, 20.f), Carpet);
	AddBox(FVector(RoomBounds.Min.X - Wall * 0.5f, Center.Y, CeilingZ * 0.5f), FVector(Wall, Size.Y + 2.f * Wall, CeilingZ), WallMat);
	AddBox(FVector(RoomBounds.Max.X + Wall * 0.5f, Center.Y, CeilingZ * 0.5f), FVector(Wall, Size.Y + 2.f * Wall, CeilingZ), WallMat);
	AddBox(FVector(Center.X, RoomBounds.Min.Y - Wall * 0.5f, CeilingZ * 0.5f), FVector(Size.X, Wall, CeilingZ), WallMat);
	AddBox(FVector(Center.X, RoomBounds.Max.Y + Wall * 0.5f, CeilingZ * 0.5f), FVector(Size.X, Wall, CeilingZ), WallMat);
	AddBox(FVector(Center.X, Center.Y, CeilingZ + 10.f), FVector(Size.X + 2.f * Wall, Size.Y + 2.f * Wall, 20.f), Ceiling);

	// 金色の幅木
	AddBox(FVector(RoomBounds.Min.X + 2.f, Center.Y, 6.f), FVector(4.f, Size.Y, 12.f), Trim, false);
	AddBox(FVector(RoomBounds.Max.X - 2.f, Center.Y, 6.f), FVector(4.f, Size.Y, 12.f), Trim, false);
	AddBox(FVector(Center.X, RoomBounds.Min.Y + 2.f, 6.f), FVector(Size.X, 4.f, 12.f), Trim, false);
	AddBox(FVector(Center.X, RoomBounds.Max.Y - 2.f, 6.f), FVector(Size.X, 4.f, 12.f), Trim, false);

	// 天井ぎわの飾り縁 (金)
	const float CrownZ = CeilingZ - 9.f;
	AddBox(FVector(RoomBounds.Min.X + 4.f, Center.Y, CrownZ), FVector(8.f, Size.Y, 18.f), Trim, false);
	AddBox(FVector(RoomBounds.Max.X - 4.f, Center.Y, CrownZ), FVector(8.f, Size.Y, 18.f), Trim, false);
	AddBox(FVector(Center.X, RoomBounds.Min.Y + 4.f, CrownZ), FVector(Size.X, 8.f, 18.f), Trim, false);
	AddBox(FVector(Center.X, RoomBounds.Max.Y - 4.f, CrownZ), FVector(Size.X, 8.f, 18.f), Trim, false);

	// 壁の柱型 (木の柱に金の柱頭と柱脚)。当たり判定なし・奥行き 10cm
	{
		const float PH = CeilingZ - 20.f;
		auto Pilaster = [&](const FVector& At, bool bAlongX)
		{
			// bAlongX: 壁が X 方向にのびている (Y 側の壁) → 柱は X 方向に幅を持つ
			const FVector Shaft = bAlongX ? FVector(30.f, 10.f, PH) : FVector(10.f, 30.f, PH);
			const FVector Cap = bAlongX ? FVector(42.f, 14.f, 12.f) : FVector(14.f, 42.f, 12.f);
			AddBox(FVector(At.X, At.Y, PH * 0.5f + 12.f), Shaft, Wood, false);
			AddBox(FVector(At.X, At.Y, 18.f), Cap, Trim, false);
			AddBox(FVector(At.X, At.Y, CeilingZ - 28.f), Cap, Trim, false);
		};
		const int32 NPx = FMath::Max(2, FMath::RoundToInt(static_cast<float>(Size.X) / 600.f));
		const int32 NPy = FMath::Max(2, FMath::RoundToInt(static_cast<float>(Size.Y) / 600.f));
		for (int32 I = 0; I < NPx; ++I)
		{
			const float X = static_cast<float>(RoomBounds.Min.X) + (I + 0.5f) * static_cast<float>(Size.X) / NPx;
			Pilaster(FVector(X, RoomBounds.Min.Y + 5.f, 0.f), true);
			Pilaster(FVector(X, RoomBounds.Max.Y - 5.f, 0.f), true);
		}
		for (int32 I = 0; I < NPy; ++I)
		{
			Pilaster(FVector(RoomBounds.Min.X + 5.f, static_cast<float>(RoomBounds.Min.Y) + (I + 0.5f) * static_cast<float>(Size.Y) / NPy, 0.f), false);
		}
	}

	// ---- 壁ぎわのスロットマシン風の箱 (光る画面) ----
	// 投げた札には本体、天板、くぼみの内張りを使う。
	auto CabinetBox = [this](const FVector& At, const FVector& Dimensions, UMaterialInterface* Material, bool bSolid = true)
	{
		AddBox(At, Dimensions, Material, bSolid);
		CabinetSolids.Add(FBox::BuildAABB(At, Dimensions * 0.5));
	};
	constexpr int32 Slots = 10;                // ジョーカーは10種類。1台に1枚
	constexpr float CabinetSpacing = 100.f;    // 台と台のあいだは 20cm (台の幅は 80cm)
	for (int32 I = 0; I < Slots; ++I)
	{
		const float Y = static_cast<float>(Center.Y) + (static_cast<float>(I) - (Slots - 1) * 0.5f) * CabinetSpacing;   // 壁の中央に並べる
		const float X = static_cast<float>(RoomBounds.Max.X) - 60.f;
		// 本体: 画面の部分を、奥行き 28cm のくぼみにして、中でカードを浮かせる
		CabinetBox(FVector(X, Y, 48.75f), FVector(70.f, 80.f, 97.5f), Lacquer);          // くぼみの下
		CabinetBox(FVector(X, Y, 156.25f), FVector(70.f, 80.f, 27.5f), Lacquer);         // くぼみの上
		CabinetBox(FVector(X, Y - 35.f, 120.f), FVector(70.f, 10.f, 45.f), Lacquer);     // くぼみの左右
		CabinetBox(FVector(X, Y + 35.f, 120.f), FVector(70.f, 10.f, 45.f), Lacquer);
		CabinetBox(FVector(X + 14.f, Y, 120.f), FVector(42.f, 60.f, 45.f), Lacquer);     // くぼみの奥
		CabinetBox(FVector(X - 21.f, Y, 97.8f), FVector(28.f, 58.f, 0.6f), StageFloor, false);   // くぼみの床 (うっすら光る)
		Fixtures.Add(FBox2D(FVector2D(X - 35.f, Y - 40.f), FVector2D(X + 35.f, Y + 40.f)));
		Cabinets.Add(FVector(X, Y, 120.f));   // 画面の中心 (画面は箱の手前側 X - 36 にある)
		CabinetBox(FVector(X - 7.5f, Y, 120.f), FVector(1.f, 60.f, 45.f), ScreenGlow, false);   // くぼみの奥の壁 (光る)

		// ---- 筐体の細部: 金の枠・ガラス・看板灯・ボタン・レバー・コイン受け ----
		const TCHAR* Cyl = TEXT("/Engine/BasicShapes/Cylinder.Cylinder");
		const TCHAR* Sph = TEXT("/Engine/BasicShapes/Sphere.Sphere");
		const float FX = X - 35.f;   // 正面
		AddBox(FVector(FX - 1.f, Y, 150.f), FVector(4.f, 66.f, 5.f), Trim, false);        // 画面の枠 (上下左右)
		AddBox(FVector(FX - 1.f, Y, 89.f), FVector(4.f, 66.f, 5.f), Trim, false);
		AddBox(FVector(FX - 1.f, Y - 31.f, 120.f), FVector(4.f, 5.f, 66.f), Trim, false);
		AddBox(FVector(FX - 1.f, Y + 31.f, 120.f), FVector(4.f, 5.f, 66.f), Trim, false);
		if (ScreenCover) { AddBox(FVector(FX - 4.5f, Y, 120.f), FVector(0.6f, 59.f, 59.f), ScreenCover, false); }   // ガラス
		AddBox(FVector(FX - 3.f, Y, 166.f), FVector(8.f, 70.f, 16.f), Marquee, false);   // 上の看板灯
		AddBox(FVector(FX - 3.5f, Y, 166.f), FVector(1.f, 64.f, 2.f), Trim, false);
		CabinetBox(FVector(X, Y, 173.f), FVector(76.f, 86.f, 6.f), Trim, false);               // 天板
		AddBox(FVector(FX - 0.5f, Y - 38.f, 85.f), FVector(3.f, 4.f, 160.f), Trim, false); // 正面の縁の金のすじ
		AddBox(FVector(FX - 0.5f, Y + 38.f, 85.f), FVector(3.f, 4.f, 160.f), Trim, false);
		AddBox(FVector(FX - 1.f, Y, 7.f), FVector(3.f, 74.f, 14.f), Trim, false);          // 足もとの板
		// コイン受け (くぼみと受け皿)
		AddBox(FVector(FX - 0.5f, Y, 66.f), FVector(1.f, 34.f, 14.f), Black, false);
		AddBox(FVector(FX - 4.f, Y, 58.f), FVector(8.f, 38.f, 3.f), Chrome, false);
		// ボタンの列
		for (int32 B = 0; B < 5; ++B)
		{
			AddBox(FVector(FX - 2.f, Y + (B - 2) * 11.f, 78.f), FVector(4.f, 9.f, 4.f), Chrome, false);
			AddPart(Cyl, FVector(FX - 4.f, Y + (B - 2) * 11.f, 78.f), FVector(5.f, 5.f, 3.f), FRotator(90.f, 0.f, 0.f), Buttons[B]);
		}
		// 横のレバー (棒と赤い玉)
		AddBox(FVector(X - 12.f, Y + 41.f, 100.f), FVector(8.f, 3.f, 10.f), Chrome, false);
		AddPart(Cyl, FVector(X - 12.f, Y + 46.f, 118.f), FVector(2.6f, 2.6f, 48.f), FRotator(0.f, 0.f, 0.f), Chrome);
		AddPart(Sph, FVector(X - 12.f, Y + 46.f, 144.f), FVector(9.f, 9.f, 9.f), FRotator::ZeroRotator, LeverBall);
	}

	// ---- 天井の照明 (暖色の面光源) ----
	const int32 NX = FMath::Clamp(FMath::RoundToInt(static_cast<float>(Size.X) / 800.f), 2, 4);
	const int32 NY = FMath::Clamp(FMath::RoundToInt(static_cast<float>(Size.Y) / 800.f), 2, 4);
	for (int32 IY = 0; IY < NY; ++IY)
	{
		for (int32 IX = 0; IX < NX; ++IX)
		{
			const FVector P(
				RoomBounds.Min.X + (IX + 0.5) * Size.X / NX,
				RoomBounds.Min.Y + (IY + 0.5) * Size.Y / NY,
				CeilingZ - 12.f);
			URectLightComponent* L = NewObject<URectLightComponent>(this);
			L->SetMobility(EComponentMobility::Movable);
			L->SetupAttachment(Root);
			L->SetRelativeLocation(P);
			L->SetRelativeRotation(FRotator(-90.f, 0.f, 0.f));
			L->SetIntensityUnits(ELightUnits::Candelas);
			L->SetIntensity(520.f);
			L->SetUseTemperature(true);
			L->SetTemperature(3100.f);
			L->SetSourceWidth(180.f);
			L->SetSourceHeight(180.f);
			L->SetAttenuationRadius(FMath::Max(2500.f, CeilingZ * 3.f));
			L->SetCastShadows(true);
			L->RegisterComponent();
			AddInstanceComponent(L);
			CeilingLights.Add(L);

			AddBox(FVector(P.X, P.Y, CeilingZ - 4.f), FVector(190.f, 190.f, 6.f), LampGlow, false);
		}
	}

	// ---- 霧 (タバコの煙っぽいもや) ----
	UExponentialHeightFogComponent* Fog = NewObject<UExponentialHeightFogComponent>(this);
	Fog->SetupAttachment(Root);
	Fog->SetRelativeLocation(FVector(Center.X, Center.Y, 0.f));
	Fog->SetFogDensity(0.012f);
	Fog->SetFogHeightFalloff(0.05f);
	Fog->SetFogInscatteringColor(FLinearColor(0.02f, 0.018f, 0.015f));
	Fog->SetVolumetricFog(true);
	Fog->SetVolumetricFogScatteringDistribution(0.35f);
	Fog->RegisterComponent();
	AddInstanceComponent(Fog);

	// ---- ポストプロセス ----
	UPostProcessComponent* PP = NewObject<UPostProcessComponent>(this);
	PP->SetupAttachment(Root);
	PP->bUnbound = true;
	PP->Settings.bOverride_AutoExposureMinBrightness = true;
	PP->Settings.AutoExposureMinBrightness = 0.5f;
	PP->Settings.bOverride_AutoExposureMaxBrightness = true;
	PP->Settings.AutoExposureMaxBrightness = 6.f;
	PP->Settings.bOverride_AutoExposureBias = true;
	PP->Settings.AutoExposureBias = -0.6f;
	PP->Settings.bOverride_VignetteIntensity = true;
	PP->Settings.VignetteIntensity = 0.45f;
	PP->Settings.bOverride_BloomIntensity = true;
	PP->Settings.BloomIntensity = 0.7f;
	PP->Settings.bOverride_FilmGrainIntensity = true;
	PP->Settings.FilmGrainIntensity = 0.08f;
	PP->RegisterComponent();
	AddInstanceComponent(PP);
	PostProcess = PP;
}

void AJIPEnvironment::ApplyGrading(const FJIPOptions& O)
{
	if (!PostProcess) { return; }
	FPostProcessSettings& S = PostProcess->Settings;
	S.bOverride_AutoExposureBias = true;
	S.AutoExposureBias = O.Brightness;
	// 照明が暖色 (3100K) なので、色温度を下げるほど青く (涼しく) なる
	S.bOverride_WhiteTemp = true;
	S.WhiteTemp = O.Warmth;
	S.bOverride_ColorSaturation = true;
	S.ColorSaturation = FVector4(O.Saturation, O.Saturation, O.Saturation, 1.0);
	S.bOverride_ColorContrast = true;
	S.ColorContrast = FVector4(O.Contrast, O.Contrast, O.Contrast, 1.0);
	S.bOverride_VignetteIntensity = true;
	S.VignetteIntensity = O.Vignette;
	S.bOverride_BloomIntensity = true;
	S.BloomIntensity = O.Bloom;
	S.bOverride_FilmGrainIntensity = true;
	S.FilmGrainIntensity = O.FilmGrain;
	PostProcess->MarkRenderStateDirty();
}

void AJIPEnvironment::SetFillLight(float Strength)
{
	if (!FillLight && Strength > 0.f && RoomBoundsCache.IsValid)
	{
		// 部屋の天井近くに、部屋いっぱいの大きな面光源を 1 つ。影は落とさない (軽い)
		const FVector Size = RoomBoundsCache.GetSize();
		const FVector Center = RoomBoundsCache.GetCenter();
		FillLight = NewObject<URectLightComponent>(this);
		FillLight->SetMobility(EComponentMobility::Movable);
		FillLight->SetupAttachment(Root);
		FillLight->SetRelativeLocation(FVector(Center.X, Center.Y, RoomBoundsCache.Max.Z - 20.f));
		FillLight->SetRelativeRotation(FRotator(-90.f, 0.f, 0.f));
		FillLight->SetIntensityUnits(ELightUnits::Candelas);
		FillLight->SetUseTemperature(true);
		FillLight->SetTemperature(4200.f);
		FillLight->SetSourceWidth(static_cast<float>(Size.X));
		FillLight->SetSourceHeight(static_cast<float>(Size.Y));
		FillLight->SetAttenuationRadius(FMath::Max(2500.f, static_cast<float>(RoomBoundsCache.Max.Z) * 3.f));
		FillLight->SetCastShadows(false);
		FillLight->RegisterComponent();
		AddInstanceComponent(FillLight);
	}
	if (FillLight)
	{
		FillLight->SetIntensity(Strength * 1000.f);
		FillLight->SetVisibility(Strength > 0.f);
	}
}

void AJIPEnvironment::SetLightShadows(bool bCast)
{
	for (URectLightComponent* L : CeilingLights)
	{
		if (L) { L->SetCastShadows(bCast); }
	}
}
