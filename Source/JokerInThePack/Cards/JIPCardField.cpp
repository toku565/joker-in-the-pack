#include "Cards/JIPCardField.h"

#include "Algo/IsSorted.h"
#include <algorithm>
#include "Async/ParallelFor.h"
#include "Cards/JIPCardMesh.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Game/JIPAutoSave.h"
#include "Game/JIPGameMode.h"
#include "JokerInThePack.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/Texture2D.h"
#include "PhysicsEngine/BodySetup.h"
#include "ProceduralMeshComponent.h"

namespace
{
	const TCHAR* CardMaterialPath = TEXT("/Game/JokerInThePack/Materials/M_Card.M_Card");
	const TCHAR* PileMaterialPath = TEXT("/Game/JokerInThePack/Materials/M_Pile.M_Pile");
	const TCHAR* FieldFallbackMaterialPath = TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial");

	float CardRadiusSquared(float HT)
	{
		return FMath::Square(JIPCardMesh::HalfWidth) + FMath::Square(JIPCardMesh::HalfLength) + HT * HT;
	}

	FVector3f CardExtent(const FQuat4f& Q, float HT)
	{
		return Q.GetAxisX().GetAbs() * JIPCardMesh::HalfWidth + Q.GetAxisY().GetAbs() * JIPCardMesh::HalfLength + Q.GetAxisZ().GetAbs() * HT;
	}

	// 自分の投影に相手の外接球を足す。格子の端に近いときだけ2マス先に届く。
	struct FCardContactRange
	{
		int32 X0, X1, Y0, Y1;
		float Reach2;
		FVector3f Limit;

		FCardContactRange(const FVector3f& P, const FQuat4f& Q, float HT, const FVector2f& Origin, float Cell, int32 NX, int32 NY)
		{
			const float R2 = CardRadiusSquared(HT);
			Reach2 = 4.f * R2;
			Limit = CardExtent(Q, HT) + FVector3f(FMath::Sqrt(R2));
			X0 = FMath::Clamp(FMath::FloorToInt((P.X - Limit.X - Origin.X) / Cell), 0, NX - 1);
			X1 = FMath::Clamp(FMath::FloorToInt((P.X + Limit.X - Origin.X) / Cell), 0, NX - 1);
			Y0 = FMath::Clamp(FMath::FloorToInt((P.Y - Limit.Y - Origin.Y) / Cell), 0, NY - 1);
			Y1 = FMath::Clamp(FMath::FloorToInt((P.Y + Limit.Y - Origin.Y) / Cell), 0, NY - 1);
		}

		bool TooFar(const FVector3f& D) const
		{
			return D.SizeSquared() > Reach2 || FMath::Abs(D.Z) > Limit.Z || FMath::Abs(D.X) > Limit.X || FMath::Abs(D.Y) > Limit.Y;
		}
	};

	float WearOf(const jip::Card& C)
	{
		switch (static_cast<jip::ECondition>(C.Condition))
		{
		case jip::ECondition::Mint: return 0.f;
		case jip::ECondition::Normal: return 0.35f;
		default: return 1.f;
		}
	}
}

double GJIPProfExt[4] = {};

namespace JIPPerf
{
	bool bEnabled = false;
	double CheckSeconds = 0.0;
	struct FStats
	{
		double Total = 0.0, Peak = 0.0;
		int64 Calls = 0, Samples = 0, Checks = 0, Errors = 0;
	};
	static FStats Stats[Count];
	static int32 Frames = 0;

	struct FIdleCounts
	{
		int32 Samples = 0;
		int64 Placed = 0, Returned = 0, Woken = 0, Rollbacks = 0, Passes = 0;
	};
	static FIdleCounts Idle;
	static FVector ViewAnchor = FVector::ZeroVector;
	static FRotator RotationAnchor = FRotator::ZeroRotator;
	static double StillSeconds = -1.0;
	static bool bIdle = false;

	static void SampleIdle(const APlayerController* PC, bool bAsleep, float DeltaSeconds)
	{
		bIdle = false;
		if (!PC || !bAsleep) { StillSeconds = -1.0; return; }
		FVector Eye;
		FRotator Aim;
		PC->GetPlayerViewPoint(Eye, Aim);
		if (StillSeconds < 0.0 || !Eye.Equals(ViewAnchor, 0.01) || !Aim.Equals(RotationAnchor, 0.01))
		{
			ViewAnchor = Eye;
			RotationAnchor = Aim;
			StillSeconds = 0.0;
			return;
		}
		StillSeconds += DeltaSeconds;
		bIdle = StillSeconds >= 2.0;
		if (bIdle) { ++Idle.Samples; }
	}

	bool Sample(ESection Section, int32 Interval)
	{
		return bEnabled && Stats[Section].Samples++ % Interval == 0;
	}

	void Check(ESection Section, int32 Errors)
	{
		++Stats[Section].Checks;
		Stats[Section].Errors += Errors;
	}

	void Record(ESection Section, double Start)
	{
		FStats& S = Stats[Section];
		const double Ms = (FPlatformTime::Seconds() - CheckSeconds - Start) * 1000.0;
		S.Total += Ms;
		S.Peak = FMath::Max(S.Peak, Ms);
		++S.Calls;
	}

	static void Report(bool bEnd)
	{
		if (!bEnabled || (!bEnd && ++Frames < 300)) { return; }
		const TCHAR* Names[Count] = { TEXT("local"), TEXT("place"), TEXT("dig"), TEXT("vacuum"), TEXT("refill"), TEXT("absorb"), TEXT("avalanche"), TEXT("grid"), TEXT("sim"),
			TEXT("mesh"), TEXT("chunk"), TEXT("submit"), TEXT("sync"), TEXT("shadow"), TEXT("belt"), TEXT("ghost") };
		for (int32 I = 0; I < Count; ++I)
		{
			FStats& S = Stats[I];
			if (S.Calls == 0) { continue; }
			const FString FrameMax = I == Absorb ? FString::Printf(TEXT(" frame_max_ms=%.4f"), S.Peak) : FString();
			UE_LOG(LogJIP, Log, TEXT("JIPPerfCheck %s calls=%lld avg_ms=%.4f max_ms=%.4f checks=%lld mismatches=%lld%s"),
				Names[I], S.Calls, S.Total / static_cast<double>(S.Calls), S.Peak, S.Checks, S.Errors, *FrameMax);
			S = FStats{};
		}
		UE_LOG(LogJIP, Log, TEXT("JIPPerfCheck idle frames=%d placed=%lld returned=%lld woken=%lld rollbacks=%lld place_passes=%lld end=%d"),
			Idle.Samples, Idle.Placed, Idle.Returned, Idle.Woken, Idle.Rollbacks, Idle.Passes, bEnd ? 1 : 0);
		Idle = FIdleCounts{};
		if (bEnd) { StillSeconds = -1.0; bIdle = false; }
		Frames = 0;
	}
}

namespace
{
	// スコープの間の時間を ProfMs に足す
	struct FProfScope
	{
		double& Acc;
		double T0;
		explicit FProfScope(double& InAcc) : Acc(InAcc), T0(FPlatformTime::Seconds()) {}
		~FProfScope() { Acc += (FPlatformTime::Seconds() - T0) * 1000.0; }
	};
}

AJIPCardField::AJIPCardField()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	CardInstances = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("CardInstances"));
	CardInstances->SetupAttachment(Root);
	CardInstances->SetMobility(EComponentMobility::Movable);
	CardInstances->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	CardInstances->SetCanEverAffectNavigation(false);
	CardInstances->CastShadow = false; // 影は ShadowInstances (近くのカードだけ) が落とす
	CardInstances->bAffectDistanceFieldLighting = false;

	ShadowInstances = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("ShadowInstances"));
	ShadowInstances->SetupAttachment(Root);
	ShadowInstances->SetMobility(EComponentMobility::Movable);
	ShadowInstances->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ShadowInstances->SetCanEverAffectNavigation(false);
	ShadowInstances->SetRemoveSwap(); // 削除は末尾からだけ
	ShadowInstances->CastShadow = true;
	ShadowInstances->bAffectDistanceFieldLighting = false;
	ShadowInstances->SetRenderInMainPass(false);  // 画面には描かず、影だけ
	ShadowInstances->SetRenderInDepthPass(false);

	bGridCheck = FParse::Param(JIPLaunch::DebugArgs(), TEXT("JIPGridCheck"));
	bOverlapFix = !FParse::Param(JIPLaunch::DebugArgs(), TEXT("JIPNoOverlapFix"));
	bShellClearFix = !FParse::Param(JIPLaunch::DebugArgs(), TEXT("JIPNoShellClear"));
	FParse::Value(JIPLaunch::DebugArgs(), TEXT("JIPShadowScale="), ShadowProxyScale);   // テスト用
	FParse::Value(JIPLaunch::DebugArgs(), TEXT("JIPShadowLift="), ShadowProxyLift);
	PileMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("PileMesh"));
	PileMesh->SetupAttachment(Root);
	PileMesh->bUseAsyncCooking = true;
	PileMesh->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	PileMesh->CastShadow = true;
	// 塊のメッシュは表面のカードより少しだけ下に置く (傾いたカードが突き刺さって欠けて見えないように)
	// 塊のメッシュはカードの層より 4cm 下に描く (見えない下側にカードを何層も足せるように)
	PileMesh->SetRelativeLocation(FVector(0.0, 0.0, -4.0));

	Random.Initialize(0x51DE);
}

void AJIPCardField::BeginPlay()
{
	Super::BeginPlay();
	// 入力 → 装置・手持ち・物理 → 描画更新の順にする。
	if (AGameModeBase* Mode = GetWorld()->GetAuthGameMode())
	{
		Mode->AddTickPrerequisiteActor(GetWorld()->GetFirstPlayerController());
		AddTickPrerequisiteActor(Mode);
	}
	JIPPerf::bEnabled = FParse::Param(JIPLaunch::DebugArgs(), TEXT("JIPPerfCheck"));
	EnsureAssets();
}

void AJIPCardField::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (bGridCheck)
	{
		if (GridMismatchCount > 0)
		{
			UE_LOG(LogJIP, Warning, TEXT("JIPGridCheck total: mismatches=%lld checks=%lld"), GridMismatchCount, GridCheckCount);
		}
		else
		{
			UE_LOG(LogJIP, Log, TEXT("JIPGridCheck total: mismatches=0 checks=%lld"), GridCheckCount);
		}
	}
	JIPPerf::Report(true);
	Super::EndPlay(EndPlayReason);
}

void AJIPCardField::EnsureAssets()
{
	if (CardMesh)
	{
		return;
	}
	UMaterialInterface* Fallback = LoadObject<UMaterialInterface>(nullptr, FieldFallbackMaterialPath);
	CardMaterial = LoadObject<UMaterialInterface>(nullptr, CardMaterialPath);
	PileMaterial = LoadObject<UMaterialInterface>(nullptr, PileMaterialPath);
	if (!CardMaterial)
	{
		UE_LOG(LogJIP, Warning, TEXT("M_Card が見つかりません。Content/Python/init_unreal.py を実行してアセットを作ってください。仮マテリアルで続行します。"));
		CardMaterial = Fallback;
	}
	if (!PileMaterial)
	{
		PileMaterial = Fallback;
	}
	// 山のメッシュのマテリアルはインスタンスにして、カードで覆っていない所を明るくするマスクを渡せるようにする
	PileMID = UMaterialInstanceDynamic::Create(PileMaterial, this);
	if (PileMID) { PileMaterial = PileMID; }

	// エディタで作った Nanite 付きのカード (SM_Card) があればそれを使う。無ければ実行時に作る
	CardMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/JokerInThePack/Meshes/SM_Card.SM_Card"));
	if (!CardMesh)
	{
		CardMesh = JIPCardMesh::CreateCardMesh(this, CardMaterial);
	}
	UE_LOG(LogJIP, Log, TEXT("Card mesh: %s (Nanite=%d)"), *CardMesh->GetPathName(), CardMesh->HasValidNaniteData() ? 1 : 0);
	CardInstances->SetStaticMesh(CardMesh);
	CardInstances->SetMaterial(0, CardMaterial);
	CardInstances->SetNumCustomDataFloats(4);
	// 影を落とすカードは、2 三角形の板にする (影の形に角の丸みや厚みは要らない。80 三角形のカードを数万枚も影に出さない)
	ShadowMesh = JIPCardMesh::CreateShadowMesh(this, CardMaterial);
	ShadowInstances->SetStaticMesh(ShadowMesh ? ShadowMesh : CardMesh);
	ShadowInstances->SetMaterial(0, CardMaterial);
	ShadowInstances->SetNumCustomDataFloats(4);
	// 前フレームの位置を持たせて動きベクトルを出す (TSR の残像・半透明に見える問題の対策)
	CardInstances->SetHasPerInstancePrevTransforms(true);
}

// ============================================================================
// 初期化
// ============================================================================
void AJIPCardField::UpdateBounds()
{
	ResetLocalCover();
	const jip::PileConfig& Config = Pile.Config();
	const float W = static_cast<float>(Config.CellsX) * Config.CellSize;
	const float H = static_cast<float>(Config.CellsY) * Config.CellSize;
	const float Margin = RoomMargin;
	FieldBounds = FBox(
		FVector(Config.OriginX - Margin, Config.OriginY - Margin, Config.FloorZ - 50.f),
		FVector(Config.OriginX + W + Margin, Config.OriginY + H + Margin, Config.FloorZ + Pile.MaxTopZ() + 2000.f));

	GridOrigin = FVector2f(static_cast<float>(FieldBounds.Min.X), static_cast<float>(FieldBounds.Min.Y));
	GridX = FMath::CeilToInt(static_cast<float>(FieldBounds.GetSize().X) / GridCell);
	GridY = FMath::CeilToInt(static_cast<float>(FieldBounds.GetSize().Y) / GridCell);
	GridHead.SetNumUninitialized(GridX * GridY);
	for (int32& V : GridHead) { V = INDEX_NONE; }
	bBoundsReady = true;
}

void AJIPCardField::PrepareInitialView(const FVector& Location, float YawDeg)
{
	FocusPoint = Location;
	bHasFocus = true;
	FocusYawDeg = YawDeg;
	LastCoverYaw = YawDeg;
	FocusForward = FVector2D(FMath::Cos(FMath::DegreesToRadians(YawDeg)), FMath::Sin(FMath::DegreesToRadians(YawDeg)));
}

void AJIPCardField::SetRoomMargin(float InMargin)
{
	if (FMath::IsNearlyEqual(RoomMargin, InMargin, 0.5f)) { return; }
	RoomMargin = InMargin;
	if (!bBoundsReady) { return; }   // InitField がこれから使う
	UpdateBounds();
	for (int32 I = 0; I < Live.Num(); ++I) { GridLink(I); }   // 地上のカードの格子を作り直す
}

void AJIPCardField::InitField(const jip::PileConfig& Config, int32 InitialSurfaceCards, const FJIPFieldSnapshot* Snapshot)
{
	EnsureAssets();
	if (JIPPerf::bEnabled) { JIPPerf::StillSeconds = -1.0; JIPPerf::bIdle = false; }

	bAbsorbing = false;
	Live.Reset();
	LivePacks = {};
	AwakeList.Reset();
	MovedThisFrame.Reset();
	SettledMoved.Reset();
	CardInstances->ClearInstances();
	ShadowInstances->ClearInstances();
	ShadowSlots.Reset();
	LiveJokers.Reset();
	PrevSynced.Reset();
	ResetLocalCover();
	InstanceCapacity = 0;
	bShellAllDirty = true;
	bShellIncremental = !FParse::Param(JIPLaunch::DebugArgs(), TEXT("ShellFull"));
	HighlightedIndex = INDEX_NONE;
	DigAccumulator = 0.f;
	ToolClock = {};
	ToolSimMs = 0.0;
	HandInput = {};
	bStepped = false;
	VacuumAccumulator = 0.f;

	Pile.Build(Config);
	EnsureShellBlocks();
	ShellNoRoomUntil.Reset();
	ShellNoUnderUntil.Reset();
	RetryOnSleep.Reset();
	StillBlocked.Reset();
	RangeScale = 1.f;
	Maintenance = jip::ShellMaintenance{};
	if (Snapshot && !Pile.ImportState(Snapshot->Pile))
	{
		UE_LOG(LogJIP, Warning, TEXT("CardField: the saved pile does not match this pile. Starting from a fresh pile."));
		Snapshot = nullptr;
	}
	Random.Initialize(static_cast<int32>(Config.Seed & 0x7FFFFFFF));

	UpdateBounds();

	UpdatePileMeshOffset(); // 層の深さ (起動オプションで変えた分も含む) に合わせてメッシュを下げる
	InitFarMask();
	PileMesh->ClearAllMeshSections();
	for (UProceduralMeshComponent* C : PileChunks) { if (C) { C->DestroyComponent(); } }
	PileChunks.Reset();
	ChunksX = FMath::DivideAndRoundUp(Config.CellsX, ChunkCells);
	ChunksY = FMath::DivideAndRoundUp(Config.CellsY, ChunkCells);
	PileChunks.SetNum(ChunksX * ChunksY);
	DirtyChunks.Reset();
	UpdatePileMesh(true);
	std::vector<int> Ignore;
	Pile.ConsumeDirtyCells(Ignore);

	// 山の表面をすべて本物のカードで覆い、追加で散らばったカードも置く
	CellDigTime.Init(-100.f, Pile.NumCells());
	if (Snapshot)
	{
		// オートセーブの地上のカードを戻す。そのあと、覆われていない所があれば埋める
		// 低い順に戻し、先に戻したカードと同じ高さで重なる・面が交わるものは少し持ち上げる。
		// 直らないもの (前の版で床すれすれに何枚も詰めて置かれたカードなど。ちらつく) は山に戻す
		const int32 NumRec = Snapshot->Live.Num();
		TArray<int32> Ord;
		Ord.Reserve(NumRec);
		for (int32 K = 0; K < NumRec; ++K) { Ord.Add(K); }
		if (bShellClearFix) { Ord.Sort([Snapshot](int32 A, int32 B) { return Snapshot->Live[A].Pos.Z < Snapshot->Live[B].Pos.Z; }); }
		int32 Lifted = 0, Returned = 0;
		const double T0 = FPlatformTime::Seconds();
		for (int32 K : Ord)
		{
			const FJIPLiveRec& R = Snapshot->Live[K];
			FVector3f P = R.Pos;
			bool bRestoreAwake = R.bAwake;
			if (bShellClearFix && !R.bAwake)
			{
				bool bOk = false;
				for (int32 Iter = 0; Iter < 4; ++Iter)
				{
					const float M = ShellClearance(P, R.Rot, false);
					if (M <= 0.f) { bOk = true; break; }
					P.Z += M + 0.01f;
					if (P.Z - R.Pos.Z > 0.6f) { break; }
				}
				if (!bOk)
				{
					int32 CX = 0, CY = 0;
					if (!R.Data.IsJoker() && Pile.WorldToCell(R.Pos.X, R.Pos.Y, CX, CY))
					{
						Pile.ReturnToCell(Pile.CellIndex(CX, CY), R.Data);
						++Returned;
						continue;
					}
					P = R.Pos;
					bRestoreAwake = R.Data.IsJoker(); // 案内の札は地上で重なりを解く
				}
				else if (P.Z != R.Pos.Z) { ++Lifted; }
			}
			AddLiveCard(R.Data, P, R.Vel, R.Rot, R.Ang, bRestoreAwake);
		}
		UE_LOG(LogJIP, Log, TEXT("CardField: restored %d cards (lifted %d, returned %d to the pile because they overlapped others) in %.0f ms"),
			NumRec - Returned, Lifted, Returned, (FPlatformTime::Seconds() - T0) * 1000.0);
	}
	RebuildShell();
	if (!Snapshot && InitialSurfaceCards > 0)
	{
		SpawnSurfaceCards(InitialSurfaceCards, false);
	}

	UE_LOG(LogJIP, Log, TEXT("CardField: %lld cards, %dx%d cells, max height %.0fcm, %d jokers, %d on surface"),
		static_cast<long long>(Pile.InitialCards()), Config.CellsX, Config.CellsY, Pile.MaxTopZ(),
		static_cast<int32>(Pile.Jokers().size()), Live.Num());
}

// ============================================================================
// Tick
// ============================================================================
void AJIPCardField::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (JIPPerf::bEnabled) { JIPPerf::SampleIdle(GetWorld()->GetFirstPlayerController(), AwakeList.IsEmpty(), DeltaSeconds); }

	FProfScope ProfAll(ProfMs[ProfSim]);
	const double T0 = FPlatformTime::Seconds();
	// 設定画面など、装置が止まっている間も同じ時計で札だけ動かす。
	if (!bStepped)
	{
		HandInput = {};
		ToolClock.Advance(DeltaSeconds, [](){}, [](){}, [this]() { AdvancePhysics(jip::MachineStepSeconds); });
	}
	bStepped = false;
	MovedThisFrame.Append(AwakeList);   // 刻みのあとで蹴られた札も、このコマで描画に送る (重複は SyncInstances が除く)
	const double T1 = FPlatformTime::Seconds();
	++ProfFrames;
	AwakeAccum += AwakeList.Num();
	{ FProfScope P(ProfMs[ProfSync]); SyncInstances(); }
	{ FProfScope P(ProfMs[ProfShadow]); UpdateShadowCasters(DeltaSeconds); }
	const double T2 = FPlatformTime::Seconds();
	ProfMs[ProfSim] += ToolSimMs;
	LastSimMs = static_cast<float>((T1 - T0) * 1000.0 + ToolSimMs);
	ToolSimMs = 0.0;
	LastSyncMs = static_cast<float>((T2 - T1) * 1000.0);

	// 初回の非同期生成が終わった区画だけ、通常の更新待ちに合流させる。
	for (int32 I = WaitingForCook.Num() - 1; I >= 0; --I)
	{
		const int32 Section = WaitingForCook[I];
		if (PileChunks[Section]->GetBodySetup()->TriMeshGeometries.IsEmpty()) { continue; }
		if (PendingChunks.IsEmpty())
		{
			PendingSince = FPlatformTime::Seconds();
			PendingFrames = 0;
		}
		PendingChunks.AddUnique(Section);
		WaitingForCook.RemoveAtSwap(I, EAllowShrinking::No);
	}
	MeshTimer += DeltaSeconds;
	if (MeshTimer >= 0.1f || !PendingChunks.IsEmpty())
	{
		JIPPerf::FScope Perf(JIPPerf::Mesh);
		FProfScope P(ProfMs[ProfPileMesh]);
		if (!PendingChunks.IsEmpty()) { FlushChunks(MeshTimer >= 0.1f); }
		if (MeshTimer >= 0.1f)
		{
			MeshTimer = 0.f;
			UpdatePileMesh(false);
		}
	}

	UpdateFocus();
	AbsorbTimer += DeltaSeconds;
	if (bAbsorbing || AbsorbTimer >= 0.5f)
	{
		if (!bAbsorbing) { AbsorbTimer = 0.f; }
		if (bAutoAbsorb)
		{
			FProfScope P(ProfMs[ProfAbsorb]);
			AbsorbFarCards();
		}
	}

	if (bAutoAbsorb) // ベンチマーク中は止める
	{
		FProfScope P(ProfMs[ProfAvalanche]);
		UpdateAvalanche();
	}

	ShellTimer += DeltaSeconds;
	if (ShellTimer >= 0.15f || bShellBacklog)
	{
		ShellTimer = 0.f;
		bShellBacklog = false;
		if (bAutoAbsorb) // ベンチマーク中は止める
		{
			FProfScope P(ProfMs[ProfRefill]);
			RefillShell();
		}
	}
	JIPPerf::Report(false);
}

// ============================================================================
// シミュレーション
// ============================================================================
void AJIPCardField::SettleOnSleep(int32 I, int32 Depth)
{
	FJIPLiveCard& C = Live[I];
	TArray<TPair<int32, float>, TInlineAllocator<4>> LiftLater;
	const float HT = CollisionHalfThickness;
	const float HW = JIPCardMesh::HalfWidth;
	const float HL = JIPCardMesh::HalfLength;
	const float Want = 2.f * HT;
	const FVector3f N = C.Rot.GetAxisZ();
	const FVector3f IX = C.Rot.GetAxisX();
	const FVector3f IY = C.Rot.GetAxisY();
	const FCardContactRange Range(C.Pos, C.Rot, HT, GridOrigin, GridCell, GridX, GridY);
	for (int32 Iter = 0; Iter < 4; ++Iter)
	{
		float Lift = 0.f;
		for (int32 Y = Range.Y0; Y <= Range.Y1; ++Y)
		{
			for (int32 X = Range.X0; X <= Range.X1; ++X)
			{
				for (int32 J = GridHead[Y * GridX + X]; J != INDEX_NONE; J = GridNext[J])
				{
					if (J == I) { continue; }
					const FJIPLiveCard& O = Live[J];
					if (O.bAwake) { continue; }
					const FVector3f D = C.Pos - O.Pos;
					if (Range.TooFar(D)) { continue; }
					FVector3f NJ = O.Rot.GetAxisZ();
					if (FMath::Abs(FVector3f::DotProduct(N, NJ)) < 0.9f) { continue; }
					if (NJ.Z < 0.f) { NJ = -NJ; }
					if (NJ.Z < 0.5f) { continue; }   // 立っているカードは扱わない
					const float Dz = FVector3f::DotProduct(D, NJ);
					if (Dz <= -Want * 0.9f || Dz >= Want * 0.9f) { continue; }   // もう十分離れている
					const FVector3f OX = O.Rot.GetAxisX();
					const FVector3f OY = O.Rot.GetAxisY();
					// 面の中で重なっているか (分離軸。端が少し触れているだけなら重なりとみなさない)
					auto Apart = [&](const FVector3f& Ax)
					{
						const float Dist = FMath::Abs(FVector3f::DotProduct(D, Ax));
						const float RI = HW * FMath::Abs(FVector3f::DotProduct(IX, Ax)) + HL * FMath::Abs(FVector3f::DotProduct(IY, Ax));
						const float RO = HW * FMath::Abs(FVector3f::DotProduct(OX, Ax)) + HL * FMath::Abs(FVector3f::DotProduct(OY, Ax));
						return Dist >= RI + RO - 0.1f;
					};
					if (Apart(OX) || Apart(OY) || Apart(IX) || Apart(IY)) { continue; }
					if (Dz < -0.5f * HT)
					{
						// 相手が少しだけ上に乗っている: 相手を持ち上げる (こちらは下へは動かせない)
						if (Depth < 2) { LiftLater.Add(TPair<int32, float>(J, O.Pos.Z + (Want + Dz) / NJ.Z)); }
						continue;
					}
					Lift = FMath::Max(Lift, (Want - Dz) / NJ.Z);
				}
			}
		}
		if (Lift <= 0.f) { break; }
		C.Pos.Z += FMath::Min(Lift, 1.f);
		LiftLater.Reset(); // 自分を上げる前の押し上げ量は使わない
	}
	for (const TPair<int32, float>& L : LiftLater)
	{
		FJIPLiveCard& O = Live[L.Key];
		// 別の札から既に押し上げられた分を二重に足さない。
		if (O.bAwake || O.Pos.Z >= L.Value) { continue; }
		if (bAbsorbing) { ForgetAbsorbCard(L.Key); }
		O.bShadowMoved = true;
		O.Pos.Z = FMath::Min(L.Value, O.Pos.Z + 1.f);
		InvalidateLocal(O.Pos);
		MarkShellBlocksAt(O.Pos.X, O.Pos.Y, 10.f);
		SettledMoved.Add(L.Key);   // 描画の位置も直す
		SettleOnSleep(L.Key, Depth + 1);   // 持ち上げた先で、さらに上のカードと重ならないように
	}
}

int32 AJIPCardField::GridIndexOf(const FVector3f& P) const
{
	const int32 X = FMath::Clamp(FMath::FloorToInt((P.X - GridOrigin.X) / GridCell), 0, GridX - 1);
	const int32 Y = FMath::Clamp(FMath::FloorToInt((P.Y - GridOrigin.Y) / GridCell), 0, GridY - 1);
	return Y * GridX + X;
}

namespace
{
	enum class EJIPGridHit : uint8 { None, Candidate, Absorb, Steer };
}

template <typename VisitType>
void AJIPCardField::VisitGridCards(const TCHAR* Operation, const FVector3f& A, const FVector3f& B, float Radius, VisitType Visit) const
{
	JIPPerf::FScope Perf(JIPPerf::Grid);
	auto ScanAll = [&]()
	{
		for (int32 I = 0; I < Live.Num(); ++I) { Visit(I, true); }
	};
	if (GridHead.IsEmpty() || CardCell.Num() < Live.Num())
	{
		ScanAll();
		return;
	}

	// 線分の両端と半径を覆い、境界の丸めに備えて1マス広げる
	const float Margin = FMath::Abs(Radius) + GridCell;
	const int32 First = GridIndexOf(FVector3f(FMath::Min(A.X, B.X) - Margin, FMath::Min(A.Y, B.Y) - Margin, 0.f));
	const int32 Last = GridIndexOf(FVector3f(FMath::Max(A.X, B.X) + Margin, FMath::Max(A.Y, B.Y) + Margin, 0.f));
	const int32 X0 = First % GridX, X1 = Last % GridX;
	const int32 Y0 = First / GridX, Y1 = Last / GridX;
	if ((X1 - X0 + 1) * (Y1 - Y0 + 1) >= Live.Num())
	{
		ScanAll();
		return;
	}

	TArray<int32>& Candidates = GridCandidates;
	Candidates.Reset();
	const int32 SortLimit = Live.Num() / 4;
	for (int32 Y = Y0; Y <= Y1; ++Y)
	{
		for (int32 X = X0; X <= X1; ++X)
		{
			for (int32 I = GridHead[Y * GridX + X]; I != INDEX_NONE; I = GridNext[I])
			{
				// 密集していて並べ替えが重いときも全走査に戻す
				if (Candidates.Num() >= SortLimit) { ScanAll(); return; }
				Candidates.Add(I);
			}
		}
	}
	Candidates.Sort();

	// 精密判定を通る番号・処理・順番を、乱数やカードの状態を変えずに照合する
	const bool bPerfGrid = JIPPerf::Sample(JIPPerf::Grid, 60);
	if (bGridCheck || bPerfGrid)
	{
		JIPPerf::FComparison ComparePerf;
		++GridCheckCount;
		TArray<TPair<int32, EJIPGridHit>> Hits;
		for (int32 I : Candidates)
		{
			const EJIPGridHit Hit = Visit(I, false);
			if (Hit != EJIPGridHit::None) { Hits.Emplace(I, Hit); }
		}
		int32 K = 0;
		int32 Expected = INDEX_NONE;
		for (int32 I = 0; I < Live.Num(); ++I)
		{
			const EJIPGridHit Hit = Visit(I, false);
			if (Hit == EJIPGridHit::None) { continue; }
			if (!Hits.IsValidIndex(K) || Hits[K].Key != I || Hits[K].Value != Hit)
			{
				Expected = I;
				break;
			}
			++K;
		}
		const bool bMismatch = Expected != INDEX_NONE || K != Hits.Num();
		if (bPerfGrid) { JIPPerf::Check(JIPPerf::Grid, bMismatch ? 1 : 0); }
		if (bMismatch)
		{
			if (++GridMismatchCount <= 20)
			{
				UE_LOG(LogJIP, Warning, TEXT("JIPGridCheck %s: hit=%d grid=%d full=%d live=%d candidates=%d"),
					Operation, K, Hits.IsValidIndex(K) ? Hits[K].Key : INDEX_NONE, Expected, Live.Num(), Candidates.Num());
			}
			ScanAll();
			return;
		}
	}
	for (int32 I : Candidates) { Visit(I, true); }
}

void AJIPCardField::GridEnsure()
{
	if (GridNext.Num() >= Live.Num()) { return; }
	const int32 N = Live.Num() + 4096;
	GridNext.SetNumUninitialized(N);
	GridPrev.SetNumUninitialized(N);
	CardCell.SetNumUninitialized(N);
}

void AJIPCardField::GridLink(int32 I)
{
	if (GridHead.Num() == 0) { return; }
	GridEnsure();
	const int32 G = GridIndexOf(Live[I].Pos);
	CardCell[I] = G;
	GridPrev[I] = INDEX_NONE;
	GridNext[I] = GridHead[G];
	if (GridHead[G] != INDEX_NONE) { GridPrev[GridHead[G]] = I; }
	GridHead[G] = I;
}

void AJIPCardField::GridUnlink(int32 I)
{
	if (GridHead.Num() == 0 || !CardCell.IsValidIndex(I)) { return; }
	const int32 P = GridPrev[I];
	const int32 N = GridNext[I];
	if (P != INDEX_NONE) { GridNext[P] = N; } else { GridHead[CardCell[I]] = N; }
	if (N != INDEX_NONE) { GridPrev[N] = P; }
}

int32 AJIPCardField::GridValidate() const
{
	int32 Counted = 0;
	int32 Bad = 0;
	for (int32 G = 0; G < GridHead.Num(); ++G)
	{
		for (int32 J = GridHead[G]; J != INDEX_NONE; J = GridNext[J])
		{
			if (!Live.IsValidIndex(J) || CardCell[J] != G || GridIndexOf(Live[J].Pos) != G) { ++Bad; }
			if (++Counted > Live.Num() + 1) { return Bad + 1000000; } // 輪になっている
		}
	}
	return Bad + FMath::Abs(Counted - Live.Num());
}

void AJIPCardField::BuildGrid()
{
	if (GridHead.Num() == 0) { return; }
	for (int32& V : GridHead) { V = INDEX_NONE; }
	GridNext.SetNumUninitialized(Live.Num());
	for (int32 I = 0; I < Live.Num(); ++I)
	{
		const int32 G = GridIndexOf(Live[I].Pos);
		GridNext[I] = GridHead[G];
		GridHead[G] = I;
	}
}

void AJIPCardField::SetRoomCollision(float InCeilingZ, const TArray<FBox>& InCabinets)
{
	CeilingZ = InCeilingZ;
	float Front = 1.0e9f;
	for (const FBox& Box : InCabinets) { Front = FMath::Min(Front, static_cast<float>(Box.Min.X)); }
	if (Front != CabinetMinX && !CabinetSolids.IsEmpty())
	{
		// 部屋の拡張で台が移動したら、元の台の上の札を落とす。
		for (int32 I = 0; I < Live.Num(); ++I)
		{
			const FVector3f& P = Live[I].Pos;
			if (Live[I].bAwake || P.X < CabinetMinX - 6.f) { continue; }
			for (const FBox& Box : CabinetSolids)
			{
				if (Box.ExpandBy(6.0).IsInside(FVector(P))) { WakeCard(I); break; }
			}
		}
	}
	CabinetMinX = Front;
	CabinetSolids = InCabinets;
}

bool AJIPCardField::SweepCabinet(const FVector3f& Start, const FVector3f& End, const FVector3f& Extent, FVector3f& OutHit, FVector3f& OutNormal) const
{
	// 薄い天板やくぼみの側面も飛び越さないよう、移動中に最初に当たる面を探す。
	float First = 2.f;
	const float Y0 = FMath::Min(Start.Y, End.Y) - Extent.Y;
	const float Y1 = FMath::Max(Start.Y, End.Y) + Extent.Y;
	for (const FBox& Box : CabinetSolids)
	{
		if (Y0 > Box.Max.Y || Y1 < Box.Min.Y) { continue; }
		FVector At, Face;
		float Time = 0.f;
		if (!FMath::LineExtentBoxIntersection(Box, FVector(Start), FVector(End), FVector(Extent), At, Face, Time) || Time >= First) { continue; }
		if (Time == 0.f)
		{
			// 回転や手元からの投げ出しで既に中にいるときは最寄りの面に戻す。
			const FBox Expanded = Box.ExpandBy(FVector(Extent));
			double Depth = 1.0e9;
			for (int32 Axis = 0; Axis < 3; ++Axis)
			{
				const double Low = Start[Axis] - Expanded.Min[Axis];
				const double High = Expanded.Max[Axis] - Start[Axis];
				const bool bLow = Low < High && (Axis != 2 || Box.Min.Z > 0.0);
				const double Distance = bLow ? Low : High;
				if (Distance >= Depth) { continue; }
				Depth = Distance;
				Face = FVector::ZeroVector;
				Face[Axis] = bLow ? -1.0 : 1.0;
			}
			At = FVector(Start) + Face * Depth;
			if (FVector::DotProduct(FVector(End) - At, Face) > 0.0) { continue; }
		}
		First = Time;
		OutHit = FVector3f(At);
		OutNormal = FVector3f(Face);
	}
	return First <= 1.f;
}

void AJIPCardField::AdvanceCards(float DeltaSeconds, AJIPGameMode& Game, TFunctionRef<void()> StepMachines)
{
	bStepped = true;
	if (Game.GetPhase() != EJIPPhase::Playing || Game.IsOptionsOpen() || Game.IsTreeOpen() || Game.IsCodexOpen() || Game.IsInspectOpen())
	{
		ClearHandInput();
	}
	int32 BlowerSteps = 0;
	TArray<jip::Card> Sucked;
	jip::Packages SuckedPacks;
	const int32 Steps = ToolClock.Advance(DeltaSeconds, StepMachines, [&]()
	{
		if (HandInput.Rate <= 0.f) { return; }
		if (HandInput.bBlow)
		{
			DigStep(HandInput.Point, HandInput.Direction, jip::MachineStepSeconds, HandInput.Rate, HandInput.Radius, true);
			++BlowerSteps;
			return;
		}
		const int32 Room = Game.GetVacuumRoom() - Sucked.Num();
		if (Room > 0)
		{
			VacuumAt(HandInput.Point, HandInput.Direction, jip::MachineStepSeconds, HandInput.Rate, HandInput.Radius, Room, Sucked, SuckedPacks, nullptr);
		}
	}, [this, &Game]()
	{
		FProfScope P(ToolSimMs);
		AdvancePhysics(jip::MachineStepSeconds, &Game);
	}, HandInput.bCarried);
	// 押し続けていれば次の入力で上書き。離していれば次の1刻みだけ使う。
	if (Steps == 0 && HandInput.Rate > 0.f) { HandInput.bCarried = true; }
	else { ClearHandInput(); }
	if (BlowerSteps > 0) { Game.MissionEvent(EMissionKind::UseBlower, 0, ToolClock.BlowerMilliseconds(BlowerSteps)); }
	if (Sucked.Num() > 0) { Game.AddVacuumedCards(Sucked, SuckedPacks); }
}

void AJIPCardField::AdvancePhysics(float Dt, AJIPGameMode* Game)
{
	if (AwakeList.IsEmpty()) { return; }
	// 吸引の途中で眠った札も、次の描画更新まで残す。
	MovedThisFrame.Append(AwakeList);
	Maintenance.RequestSweep();
	StillBlocked.Reset();
	bShellDirty = true;
	const int32 Steps = AwakeList.Num() > 30000 ? 1 : FMath::Clamp(FMath::CeilToInt(Dt * 120.f), 1, 2);
	for (int32 S = 0; S < Steps; ++S)
	{
		SimStep(Dt / static_cast<float>(Steps));
		if (Game) { Game->CollectTrayCards(); }
	}
}

void AJIPCardField::SimStep(float H)
{
	JIPPerf::FScope Perf(JIPPerf::Sim);
	if (AwakeList.Num() == 0) { return; }
	FProfScope ProfStep(ProfMs[ProfSimStep]);
	const double TS0 = FPlatformTime::Seconds();

	const int32 NumAwake = AwakeList.Num();
	StepScratch.SetNumUninitialized(NumAwake, EAllowShrinking::No);

	const float HT = CollisionHalfThickness;
	const float HW = JIPCardMesh::HalfWidth;
	const float HL = JIPCardMesh::HalfLength;
	const float OR2 = OverlapRadius * OverlapRadius;
	const float G = Gravity;
	const float FloorZ = Pile.Config().FloorZ;
	const FBox B = FieldBounds;
	const float StaticCos = FMath::Cos(FMath::DegreesToRadians(StaticFrictionAngle)); // カードは引っかかり合うので急な斜面でも止まる
	// 動いている枚数が多すぎるときは眠りやすくする (ブロアーで同じ所を吹き続けたときなどに重くなりすぎないように)
	const float Overload = AwakeSoftCap > 0 ? FMath::Clamp(static_cast<float>(NumAwake - AwakeSoftCap) / static_cast<float>(AwakeSoftCap), 0.f, 1.f) : 0.f;
	const float EffSleepSpeed = SleepSpeed * FMath::Lerp(1.f, OverloadSleepBoost, Overload);
	const float EffSleepTime = SleepTime * FMath::Lerp(1.f, 0.4f, Overload);
	const float EffJitterTime = JitterSleepTime * FMath::Lerp(1.f, 0.4f, Overload);

	ParallelFor(NumAwake, [this, H, HT, HW, HL, OR2, G, FloorZ, B, StaticCos, EffSleepSpeed, EffSleepTime, EffJitterTime](int32 K)
	{
		const int32 I = AwakeList[K];
		const FJIPLiveCard& C = Live[I];

		FVector3f P = C.Pos;
		FVector3f V = C.Vel;
		FQuat4f Q = C.Rot;
		FVector3f W = C.AngVel;

		// ---- 力 ----
		V.Z -= G * H;
		const FVector3f N0 = Q.GetAxisZ();
		const float Vn = FVector3f::DotProduct(V, N0);
		V -= N0 * (Vn * FMath::Min(1.f, FlutterDrag * H)); // 面に垂直な動きは空気に止められる
		V *= FMath::Max(0.f, 1.f - AirDrag * H);
		P += V * H;

		const float WLen = W.Size();
		if (WLen > 1e-4f)
		{
			Q = FQuat4f(W / WLen, WLen * H) * Q;
			Q.Normalize();
		}
		W *= FMath::Max(0.f, 1.f - 1.5f * H);

		// ---- 当たり ----
		FVector3f Support = FVector3f::ZeroVector;
		bool bContact = false;
		bool bOnFloor = false;
		bool bCardContact = false; // 他のカードに支えられている

		// 床・山の塊
		{
			const FVector3f AX = Q.GetAxisX();
			const FVector3f AY = Q.GetAxisY();
			const FVector3f AZ = Q.GetAxisZ();
			const float PileZ = Pile.HeightAt(P.X, P.Y);
			// 中心と四隅で、その真下の地面 (斜面) との食い込みを調べる。
			// 中心の高さだけで平らな地面とみなすと、斜面に沿ったカードは数cm持ち上げられて跳ねる
			const float HTz = FMath::Abs(AZ.Z) * HT;
			auto GroundAt = [this, FloorZ](float X, float Y)
			{
				// 少しだけ浮かせて山のメッシュにめり込まないようにする
				return FMath::Max(FloorZ, Pile.HeightAt(X, Y)) + 0.2f;
			};
			float Lift = FMath::Max(FloorZ, PileZ) + 0.2f - (P.Z - HTz);
			for (int32 Corner = 0; Corner < 4; ++Corner)
			{
				const FVector3f Cn = P + AX * (((Corner & 1) ? 1.f : -1.f) * HW) + AY * (((Corner & 2) ? 1.f : -1.f) * HL);
				Lift = FMath::Max(Lift, GroundAt(Cn.X, Cn.Y) - (Cn.Z - HTz));
			}
			if (Lift >= 0.f)
			{
				P.Z += Lift;
				bContact = true;
				FVector3f GN(0.f, 0.f, 1.f);
				bOnFloor = PileZ <= FloorZ + 0.5f;
				if (!bOnFloor)
				{
					float NX, NY, NZ;
					Pile.NormalAt(P.X, P.Y, NX, NY, NZ);
					GN = FVector3f(NX, NY, NZ);
				}
				Support += GN;
			}
		}

		// 装置 (障害物): 上面に乗る / 横からぶつかったら押し出す
		for (const FJIPObstacle& Ob : Obstacles)
		{
			const float DX = P.X - Ob.X;
			const float DY = P.Y - Ob.Y;
			const float Margin = 3.f; // カードの端まで
			if (P.Z - HT > Ob.Top + 8.f) { continue; } // 上面よりずっと上
			if (P.Z + HT < Ob.Bottom) { continue; }    // 下のすき間 (回収機の下から吸い込まれるカード)
			float PushX = 0.f, PushY = 0.f; // 押し出す向き (ワールドXY、単位ベクトル)
			float Depth = 0.f;              // 押し出す距離
			if (Ob.bRound)
			{
				const float D = FMath::Sqrt(DX * DX + DY * DY);
				const float Lim = Ob.HalfX + Margin;
				if (D >= Lim) { continue; }
				Depth = Lim - D;
				PushX = D > 1e-3f ? DX / D : 1.f;
				PushY = D > 1e-3f ? DY / D : 0.f;
			}
			else
			{
				const float LX = DX * Ob.CosYaw + DY * Ob.SinYaw;
				const float LY = -DX * Ob.SinYaw + DY * Ob.CosYaw;
				const float PX = Ob.HalfX + Margin - FMath::Abs(LX);
				const float PY = Ob.HalfY + Margin - FMath::Abs(LY);
				if (PX <= 0.f || PY <= 0.f) { continue; }
				float LPx = 0.f, LPy = 0.f;
				if (PX < PY) { Depth = PX; LPx = LX >= 0.f ? 1.f : -1.f; }
				else { Depth = PY; LPy = LY >= 0.f ? 1.f : -1.f; }
				PushX = LPx * Ob.CosYaw - LPy * Ob.SinYaw;
				PushY = LPx * Ob.SinYaw + LPy * Ob.CosYaw;
			}
			if (P.Z - HT >= Ob.Top - 5.f)
			{
				// 上面に乗る (落ちてきて上面付近にいるカード)
				const float Lift = Ob.Top + 0.2f - (P.Z - HT);
				if (Lift > 0.f) { P.Z += Lift; }
				bContact = true;
				Support += FVector3f(0.f, 0.f, 1.f);
			}
			else
			{
				// 横から: 外へ押し出して、ぶつかる向きの速さを減らす
				P.X += PushX * Depth;
				P.Y += PushY * Depth;
				const float Vin = V.X * PushX + V.Y * PushY;
				if (Vin < 0.f) { V.X -= PushX * Vin * Ob.Bounce; V.Y -= PushY * Vin * Ob.Bounce; }
			}
		}

		// 他のカード
		FVector3f Corr = FVector3f::ZeroVector;
		{
			const FVector3f AXa = Q.GetAxisX() * HW;
			const FVector3f AYa = Q.GetAxisY() * HL;
			// 自分の高さ方向の広がり (傾いたカードほど縦に広がる)。相手との高さの差がこれ以下のカードだけを調べる
			const float EZi = FMath::Abs(AXa.Z) + FMath::Abs(AYa.Z) + HT * FMath::Abs(Q.GetAxisZ().Z) + 0.3f;
			const FCardContactRange Range(P, Q, HT, GridOrigin, GridCell, GridX, GridY);
			for (int32 Y = Range.Y0; Y <= Range.Y1; ++Y)
			{
				for (int32 X = Range.X0; X <= Range.X1; ++X)
				{
					for (int32 J = GridHead[Y * GridX + X]; J != INDEX_NONE; J = GridNext[J])
					{
						if (J == I) { continue; }
						const FJIPLiveCard& O = Live[J];
						const FVector3f D = P - O.Pos;
						if (Range.TooFar(D)) { continue; }
						// 相手の高さ方向の広がり (クォータニオンから軸の Z 成分だけを出す)。上下に離れていれば重ならないので飛ばす
						const float OXz = 2.f * (O.Rot.X * O.Rot.Z - O.Rot.W * O.Rot.Y);
						const float OYz = 2.f * (O.Rot.Y * O.Rot.Z + O.Rot.W * O.Rot.X);
						const float ONz = 1.f - 2.f * (O.Rot.X * O.Rot.X + O.Rot.Y * O.Rot.Y);
						if (FMath::Abs(D.Z) > EZi + HW * FMath::Abs(OXz) + HL * FMath::Abs(OYz) + HT * FMath::Abs(ONz)) { continue; }
						const FVector3f NJ = O.Rot.GetAxisZ();
						const float Dz = FVector3f::DotProduct(D, NJ);
						float S = (Dz >= 0.f) ? 1.f : -1.f;
						// ほぼ同じ高さで重なったとき: 止まっている相手には上に乗る (下へ押すと床に押し返されて、同じ高さのまま止まり、重なった所がちらつく)
						if (!bOverlapFix) { if (FMath::Abs(Dz) < 1e-4f) { S = (I > J) ? 1.f : -1.f; } }   // 比べる用 (-JIPNoOverlapFix): 前の動き
						else if (FMath::Abs(Dz) < 0.5f * HT) { S = !O.bAwake ? (NJ.Z >= 0.f ? 1.f : -1.f) : ((I > J) ? 1.f : -1.f); }

						const FVector3f OX = O.Rot.GetAxisX();
						const FVector3f OY = O.Rot.GetAxisY();
						// 中心どうしが近いとき
						float Pen = 0.f;
						const FVector3f Dh = D - NJ * Dz;
						if (FMath::Abs(Dz) < 2.f * HT && Dh.SizeSquared() < OR2) { Pen = 2.f * HT - FMath::Abs(Dz); }
						else if (bOverlapFix && FMath::Abs(Dz) < 2.f * HT && FMath::Abs(FVector3f::DotProduct(Q.GetAxisZ(), NJ)) > 0.9f)
						{
							// ほぼ平行なカードどうしが面の中で重なっているか (分離軸)。
							// 端どうしが十字に重なると、角の判定では見つからず、同じ高さのまま止まってちらつく
							const FVector3f IX = Q.GetAxisX();
							const FVector3f IY = Q.GetAxisY();
							auto Apart = [&](const FVector3f& Ax)
							{
								const float Dist = FMath::Abs(FVector3f::DotProduct(D, Ax));
								const float RI = FMath::Abs(FVector3f::DotProduct(AXa, Ax)) + FMath::Abs(FVector3f::DotProduct(AYa, Ax));
								const float RO = HW * FMath::Abs(FVector3f::DotProduct(OX, Ax)) + HL * FMath::Abs(FVector3f::DotProduct(OY, Ax));
								return Dist >= RI + RO;
							};
							if (!Apart(OX) && !Apart(OY) && !Apart(IX) && !Apart(IY)) { Pen = 2.f * HT - FMath::Abs(Dz); }
						}
						// 傾いたカードの角が相手の面に刺さっていないか (刺さると重なった所がちらつく)
						for (int32 Corner = 0; Corner < 4; ++Corner)
						{
							const FVector3f Cn = D + AXa * ((Corner & 1) ? 1.f : -1.f) + AYa * ((Corner & 2) ? 1.f : -1.f);
							if (FMath::Abs(FVector3f::DotProduct(Cn, OX)) > HW || FMath::Abs(FVector3f::DotProduct(Cn, OY)) > HL) { continue; }
							const float Dc = FVector3f::DotProduct(Cn, NJ) * S;
							if (Dc < 2.f * HT) { Pen = FMath::Max(Pen, FMath::Min(2.f * HT - Dc, 0.6f)); }
						}
						// 逆向き: 相手の角が自分の面に刺さっていないか (傾いて乗ったカードに下のカードの角が突き抜けるのを防ぐ)
						float PenRev = 0.f;
						float SI = 0.f;
						{
							const FVector3f NI = Q.GetAxisZ();
							const FVector3f AXu = Q.GetAxisX();
							const FVector3f AYu = Q.GetAxisY();
							SI = (FVector3f::DotProduct(-D, NI) >= 0.f) ? 1.f : -1.f; // 相手の中心は自分の面のどちら側か
							const FVector3f OXa = OX * HW;
							const FVector3f OYa = OY * HL;
							for (int32 Corner = 0; Corner < 4; ++Corner)
							{
								const FVector3f Rc = -D + OXa * ((Corner & 1) ? 1.f : -1.f) + OYa * ((Corner & 2) ? 1.f : -1.f);
								if (FMath::Abs(FVector3f::DotProduct(Rc, AXu)) > HW || FMath::Abs(FVector3f::DotProduct(Rc, AYu)) > HL) { continue; }
								const float Dc = FVector3f::DotProduct(Rc, NI) * SI; // 相手の側に何cm離れているか
								if (Dc < 2.f * HT) { PenRev = FMath::Max(PenRev, FMath::Min(2.f * HT - Dc, 0.6f)); }
							}
						}
						if (Pen <= 0.f && PenRev <= 0.f) { continue; }
						const float Share = O.bAwake ? 0.5f : 1.f;
						if (PenRev > Pen)
						{
							// 自分の面を相手から離す向きに押す
							const FVector3f PushRev = Q.GetAxisZ() * -SI;
							Corr += PushRev * (PenRev * Share);
							if (PushRev.Z > 0.3f) { Support += PushRev; bContact = true; bCardContact = true; }
							continue;
						}
						const FVector3f Push = NJ * S;
						Corr += Push * (Pen * Share);
						if (Push.Z > 0.3f)
						{
							Support += Push;
							bContact = true;
							bCardContact = true;
						}
					}
				}
			}
		}
		const float CorrLen = Corr.Size();
		if (CorrLen > 1.f) { Corr *= 1.f / CorrLen; }
		P += Corr;
		if (FMath::Max(C.Pos.X, P.X) >= CabinetMinX - 6.f)
		{
			const FVector3f Extent = CardExtent(Q, HT);
			FVector3f From = C.Pos;
			// 床を滑った先で奥や側面にも当たる。各軸で1回まで。
			for (int32 Pass = 0; Pass < 3; ++Pass)
			{
				FVector3f Hit, Normal;
				if (!SweepCabinet(From, P, Extent, Hit, Normal)) { break; }
				From = Hit + Normal * 0.01f;
				P += Normal * FVector3f::DotProduct(From - P, Normal);
				const float Vin = FVector3f::DotProduct(V, Normal);
				if (Vin < 0.f) { V -= Normal * (Vin * (Normal.Z > 0.f ? 1.f : 1.2f)); }
				if (Normal.Z > 0.f) { bContact = true; Support += Normal; }
				if ((P - From).SizeSquared() < 1.e-6f) { break; }
			}
		}

		// ---- 接触の応答 ----
		// 寝かせる途中 (接触面に対して傾いたまま) で眠ると、床に刺さったように見えるので、傾きを覚えておく
		float AlignDot = 1.f;
		bool bFloorRest = false;
		FVector3f RestNormal(0.f, 0.f, 1.f);
		if (bContact)
		{
			const FVector3f Ns = Support.GetSafeNormal(1e-6f, FVector3f(0.f, 0.f, 1.f));
			const float Vin = FVector3f::DotProduct(V, Ns);
			if (Vin < 0.f) { V -= Ns * Vin; }
			const FVector3f Vt = V - Ns * FVector3f::DotProduct(V, Ns);
			// 静止摩擦: ゆるい斜面でゆっくりなら止める。床 (じゅうたん) はよく止まる
			const float VtLen = Vt.Size();
			if (bOnFloor && Ns.Z > 0.9f)
			{
				if (VtLen < 45.f) { V -= Vt; }
				else { V -= Vt * FMath::Min(1.f, FloorFriction * H); }
			}
			else if (Ns.Z > StaticCos && VtLen < StaticFrictionSpeed)
			{
				V -= Vt;
			}
			else
			{
				V -= Vt * FMath::Min(1.f, Friction * H);
			}

			// 面を接触面にそろえる (表裏は保つ)
			const FVector3f Nc = Q.GetAxisZ();
			const FVector3f Target = (FVector3f::DotProduct(Nc, Ns) >= 0.f) ? Ns : -Ns;
			const FQuat4f Delta = FQuat4f::FindBetweenNormals(Nc, Target);
			Q = FQuat4f::Slerp(FQuat4f::Identity, Delta, FMath::Min(1.f, AlignRate * H)) * Q;
			Q.Normalize();
			W *= FMath::Max(0.f, 1.f - 10.f * H);
			AlignDot = FMath::Abs(FVector3f::DotProduct(Q.GetAxisZ(), Ns));
			bFloorRest = bOnFloor && Ns.Z > 0.9f;
			RestNormal = Ns;
		}

		// ---- 部屋の壁 ----
		const float MinX = static_cast<float>(B.Min.X) + 5.f;
		const float MaxX = static_cast<float>(B.Max.X) - 5.f;
		const float MinY = static_cast<float>(B.Min.Y) + 5.f;
		const float MaxY = static_cast<float>(B.Max.Y) - 5.f;
		if (P.X < MinX) { P.X = MinX; V.X = FMath::Abs(V.X) * 0.2f; }
		if (P.X > MaxX) { P.X = MaxX; V.X = -FMath::Abs(V.X) * 0.2f; }
		if (P.Y < MinY) { P.Y = MinY; V.Y = FMath::Abs(V.Y) * 0.2f; }
		if (P.Y > MaxY) { P.Y = MaxY; V.Y = -FMath::Abs(V.Y) * 0.2f; }
		if (P.Z < FloorZ - 20.f) { P.Z = FloorZ + 1.f; V = FVector3f::ZeroVector; }

		if (P.Z >= CeilingZ - 6.f)
		{
			const float MaxZ = CeilingZ - CardExtent(Q, HT).Z;
			if (P.Z > MaxZ)
			{
				P.Z = MaxZ;
				if (V.Z > 0.f) { V.Z *= -0.2f; }
			}
		}

		// ---- 眠り ----
		float Rest = C.RestTime;
		if (bContact && V.SizeSquared() < EffSleepSpeed * EffSleepSpeed && W.Size() < 0.8f)
		{
			Rest += H;
		}
		else
		{
			Rest = 0.f;
		}

		// ---- ちらつき止め ----
		// 重なりの押し戻しや接触の出入りで速さが毎回少し出てしまい、眠れずにその場で震え続けるカードがある。
		// 同じ所 (JitterRadius 以内) に居続けている時間を数え、長くなったら眠らせる
		FVector3f Anchor = C.JitterAnchor;
		float Jitter = C.JitterTime;
		if (FVector3f::DistSquared(P, Anchor) < JitterRadius * JitterRadius)
		{
			Jitter += H;
		}
		else
		{
			Anchor = P;
			Jitter = 0.f;
		}

		FJIPStepOut& Out = StepScratch[K];
		Out.Pos = P;
		Out.Vel = V;
		Out.Rot = Q;
		Out.AngVel = W;
		Out.RestTime = Rest;
		Out.JitterAnchor = Anchor;
		Out.JitterTime = Jitter;
		// 眠れるのは接触面に寝そべってから (約10度以内)。ただし、いつまでも傾いたまま震えるカードは長めに待ってから止める
		const bool bFlat = AlignDot > 0.985f;
		Out.bSleep = (bFlat && (Rest > EffSleepTime || Jitter > EffJitterTime)) || Jitter > EffJitterTime * 3.f;
		if (Out.bSleep && bFloorRest && !bFlat)
		{
			// 床の上で傾いたまま止めるときは、床に寝かせてから止める (床に刺さって見えないように)
			const FVector3f Nc = Q.GetAxisZ();
			const FVector3f Target = (FVector3f::DotProduct(Nc, RestNormal) >= 0.f) ? RestNormal : -RestNormal;
			Q = FQuat4f::FindBetweenNormals(Nc, Target) * Q;
			Q.Normalize();
			Out.Rot = Q;
			// 床だけに乗っているなら床の高さに下ろす (ほかのカードに乗っているなら高さはそのまま)
			if (!bCardContact) { Out.Pos.Z = FloorZ + 0.2f + HT; }
		}
	});

	const double WB0 = FPlatformTime::Seconds();
	ProfMs[ProfSimCompute] += (WB0 - TS0) * 1000.0;
	// 書き戻し
	// 動いている枚数が多いときは、動き続けられる時間を短くする
	const float AwakeLimit = FMath::Lerp(MaxAwakeSeconds, 0.8f, FMath::Clamp(static_cast<float>(NumAwake - AwakeCrowdCap) / 1500.f, 0.f, 1.f));
	TArray<int32>& Expired = ExpiredScratch;
	Expired.Reset();
	int32 Write = 0;
	for (int32 K = 0; K < NumAwake; ++K)
	{
		const int32 I = AwakeList[K];
		FJIPLiveCard& C = Live[I];
		const FJIPStepOut& Out = StepScratch[K];
		MarkShellBlocksAt(C.Pos.X, C.Pos.Y, 10.f); // 動く前の場所
		if (C.Vel.SizeSquared() <= 900.f) { InvalidateLocal(C.Pos); }
		if (Out.bSleep || Out.Vel.SizeSquared() <= 900.f) { InvalidateLocal(Out.Pos); }
		C.Origin |= 2;
		C.Pos = Out.Pos;
		C.Rot = Out.Rot;
		C.bShadowMoved = true;
		if (CardCell[I] != GridIndexOf(C.Pos)) { GridUnlink(I); GridLink(I); }
		MarkShellBlocksAt(C.Pos.X, C.Pos.Y, 10.f); // 動いた先
		C.RestTime = Out.RestTime;
		C.JitterAnchor = Out.JitterAnchor;
		C.JitterTime = Out.JitterTime;
		if (Out.bSleep)
		{
			C.bAwake = false;
			C.AwakeAge = 0.f;
			C.JitterTime = 0.f; // 次に起こされたときは数え直す
			C.Vel = FVector3f::ZeroVector;
			C.AngVel = FVector3f::ZeroVector;
			if (bOverlapFix) { SettleOnSleep(I); }
		}
		else
		{
			C.Vel = Out.Vel;
			C.AngVel = Out.AngVel;
			C.AwakeAge += H;
			if (C.AwakeAge > AwakeLimit && !C.Data.IsJoker())
			{
				// 低い所 (山の表面の近く) を滑り続けているカードはすぐ戻す。空高く飛んでいるカードは着地まで待つ (最大 +2 秒)
				const bool bLow = C.Pos.Z - Pile.HeightAt(C.Pos.X, C.Pos.Y) < 40.f;
				if (bLow || C.AwakeAge > AwakeLimit + 2.f) { Expired.Add(I); }
			}
			AwakeList[Write++] = I;
		}
	}
	AwakeList.SetNum(Write, EAllowShrinking::No);
	// 動き続けた時間が長すぎるカードは山に戻す (着地して止まっていれば、ここには来ない)
	if (Expired.Num() > 0)
	{
		TArray<int32>& Gone = GoneScratch;
		Gone.Reset();
		for (int32 I : Expired)
		{
			int32 CX = 0, CY = 0;
			if (!Pile.WorldToCell(Live[I].Pos.X, Live[I].Pos.Y, CX, CY)) { continue; }
			Pile.ReturnToCell(Pile.CellIndex(CX, CY), Live[I].Data, LivePacks.At(I));
			Gone.Add(I);
		}
		if (JIPPerf::bEnabled && JIPPerf::bIdle) { JIPPerf::Idle.Returned += Gone.Num(); }
		ExpiredAwakeTotal += Gone.Num();
		RemoveLiveCards(Gone);
	}
	ProfMs[ProfSimWriteBack] += (FPlatformTime::Seconds() - WB0) * 1000.0;
}

FTransform AJIPCardField::MakeInstanceTransform(const FJIPLiveCard& C) const
{
	return FTransform(FQuat(C.Rot), FVector(C.Pos), FVector::OneVector);
}

void AJIPCardField::SyncInstances()
{
	JIPPerf::FScope Perf(JIPPerf::Sync);
	// 動いたカードと、前フレームに動いていたカード (止まった瞬間に前位置=現在位置にそろえる) を更新する。
	// 前フレームの位置を明示的に渡さないと動きベクトルが出ず、TSR で残像・半透明になる。
	if (SettledMoved.Num() > 0) { MovedThisFrame.Append(SettledMoved); SettledMoved.Reset(); }   // 止まるときに持ち上げたカード
	const bool bCheckSync = JIPPerf::Sample(JIPPerf::Sync, 120);
	if (!bCheckSync && MovedThisFrame.Num() == 0 && PrevSynced.Num() == 0)
	{
		return;
	}
	const int32 Num = Live.Num();
	if (++SyncFrame == 0) { SyncStamp.Reset(); ++SyncFrame; }
	if (SyncStamp.Num() < Num) { SyncStamp.SetNumZeroed(Num); }

	TArray<int32>& ToUpdate = SyncIndices;
	ToUpdate.Reset(MovedThisFrame.Num() + PrevSynced.Num());
	auto AddUnique = [this, Num, &ToUpdate](int32 I)
	{
		if (I >= 0 && I < Num && SyncStamp[I] != SyncFrame)
		{
			SyncStamp[I] = SyncFrame;
			ToUpdate.Add(I);
		}
	};
	for (int32 I : MovedThisFrame) { AddUnique(I); }
	for (int32 I : PrevSynced) { AddUnique(I); }

	auto PrevTransform = [](const FJIPLiveCard& C)
	{
		return FTransform(FQuat(C.PrevRot), FVector(C.PrevPos), FVector::OneVector);
	};

	// 密なときは印を順に読み、疎なときは並んでいる範囲だけまとめる。
	if (ToUpdate.Num() > Num / 3)
	{
		ToUpdate.Reset();
		for (int32 I = 0; I < Num; ++I) { if (SyncStamp[I] == SyncFrame) { ToUpdate.Add(I); } }
	}
	for (int32 K = 0; K < ToUpdate.Num(); )
	{
		const int32 First = ToUpdate[K++];
		int32 Len = 1;
		while (K < ToUpdate.Num() && ToUpdate[K] == First + Len) { ++K; ++Len; }
		SyncCurrent.SetNumUninitialized(Len, EAllowShrinking::No);
		SyncPrevious.SetNumUninitialized(Len, EAllowShrinking::No);
		auto Prepare = [this, First, &PrevTransform](int32 Offset)
		{
			const FJIPLiveCard& C = Live[First + Offset];
			SyncCurrent[Offset] = MakeInstanceTransform(C);
			SyncPrevious[Offset] = PrevTransform(C);
		};
		if (Len >= 2048) { ParallelFor(Len, Prepare); }
		else { for (int32 J = 0; J < Len; ++J) { Prepare(J); } }
		// UE 5.8 は現在・前位置とも TransformChanged で送る。
		CardInstances->BatchUpdateInstancesTransforms(First, SyncCurrent, SyncPrevious, false, false, false);
	}
	if (bCheckSync)
	{
		JIPPerf::FComparison ComparePerf;
		int32 Errors = 0, JokerIndex = 0;
		for (int32 I = 0; I < Num; ++I)
		{
			if (Live[I].Data.IsJoker())
			{
				if (!LiveJokers.IsValidIndex(JokerIndex) || LiveJokers[JokerIndex] != I) { ++Errors; }
				++JokerIndex;
			}
			const int32 Highlight = I * 4 + 3;
			if (!CardInstances->PerInstanceSMCustomData.IsValidIndex(Highlight)
				|| CardInstances->PerInstanceSMCustomData[Highlight] != (I == HighlightedIndex ? 1.f : 0.f)
				|| !CardInstances->PerInstanceSMData.IsValidIndex(I) || !CardInstances->PerInstancePrevTransform.IsValidIndex(I)
				|| !CardInstances->PerInstanceSMData[I].Transform.Equals(MakeInstanceTransform(Live[I]).ToMatrixWithScale(), 1.e-6)
				|| !CardInstances->PerInstancePrevTransform[I].Equals(PrevTransform(Live[I]).ToMatrixWithScale(), 1.e-6)) { ++Errors; }
		}
		JIPPerf::Check(JIPPerf::Sync, Errors + FMath::Abs(JokerIndex - LiveJokers.Num()));
	}
	for (int32 I : ToUpdate)
	{
		Live[I].PrevPos = Live[I].Pos;
		Live[I].PrevRot = Live[I].Rot;
	}

	if (ToUpdate.Num() > 0) { bShadowDirty = true; }
	PrevSynced.Reset();
	for (int32 I : MovedThisFrame)
	{
		if (I >= 0 && I < Num) { PrevSynced.Add(I); }
	}
	MovedThisFrame.Reset();
}

// ============================================================================
// カードの追加・削除
// ============================================================================
void AJIPCardField::SetInstanceCustomData(int32 Index)
{
	const FJIPLiveCard& C = Live[Index];
	const float Data[4] = {
		static_cast<float>(jip::AtlasFrontIndex(C.Data)),
		static_cast<float>(jip::AtlasBackIndex(C.Data)),
		WearOf(C.Data),
		Index == HighlightedIndex ? 1.f : 0.f,
	};
	CardInstances->SetCustomData(Index, TArrayView<const float>(Data, 4), false);
}

FQuat4f AJIPCardField::RandomCardRotation(bool bFaceUp, float MaxTiltDeg)
{
	const FQuat4f Yaw(FVector3f(0.f, 0.f, 1.f), Random.FRandRange(0.f, 2.f * PI));
	const FVector3f TiltAxis = FVector3f(Random.FRandRange(-1.f, 1.f), Random.FRandRange(-1.f, 1.f), 0.f).GetSafeNormal(1e-6f, FVector3f(1.f, 0.f, 0.f));
	const FQuat4f Tilt(TiltAxis, FMath::DegreesToRadians(Random.FRandRange(0.f, MaxTiltDeg)));
	FQuat4f Q = Tilt * Yaw;
	if (!bFaceUp)
	{
		Q = Q * FQuat4f(FVector3f(1.f, 0.f, 0.f), PI);
	}
	return Q;
}

FTransform AJIPCardField::HiddenTransform() const
{
	// 床下に極小で隠しておく (部屋の範囲内に置いて描画範囲を広げない)
	const FVector C = FieldBounds.GetCenter();
	return FTransform(FQuat::Identity, FVector(C.X, C.Y, -300.0), FVector(0.001));
}

void AJIPCardField::EnsureInstanceCapacity(int32 Needed)
{
	if (Needed <= InstanceCapacity) { return; }
	const int32 Grow = FMath::Max(Needed - InstanceCapacity, 4096);
	TArray<FTransform> Hidden;
	Hidden.Init(HiddenTransform(), Grow);
	CardInstances->AddInstances(Hidden, false, false);
	InstanceCapacity += Grow;
}

int32 AJIPCardField::AddLiveCard(const jip::Card& Data, const FVector3f& Pos, const FVector3f& Vel, const FQuat4f& Rot, const FVector3f& AngVel, bool bAwake, const jip::Pack& Contents)
{
	FJIPLiveCard C;
	C.Data = Data;
	C.Pos = Pos;
	C.Vel = Vel;
	C.Rot = Rot;
	C.AngVel = AngVel;
	C.bAwake = bAwake;
	C.PrevPos = Pos;
	C.PrevRot = Rot;
	EnsureInstanceCapacity(Live.Num() + 1);
	C.ShadowId = ++NextShadowId;
	const int32 Index = Live.Add(C);
	if (!Contents.empty()) { LivePacks.Insert(Index, Contents); }
	if (JIPPerf::bEnabled && JIPPerf::bIdle) { ++JIPPerf::Idle.Placed; }
	if (C.Data.IsJoker()) { LiveJokers.Add(Index); }
	GridLink(Index);
	InvalidateLocal(Pos);
	MarkShellBlocksAt(Pos.X, Pos.Y, 10.f);
	bShellDirty = true;
	bShadowDirty = true;
	SingleTransform.Reset(1);
	SingleTransform.Add(MakeInstanceTransform(C));
	CardInstances->BatchUpdateInstancesTransforms(Index, SingleTransform, SingleTransform, false, false, true);
	SetInstanceCustomData(Index);
	if (bAwake)
	{
		AwakeList.Add(Index);
	}
	return Index;
}

void AJIPCardField::RemoveLiveCards(TArray<int32>& Indices)
{
	if (Indices.Num() == 0) { return; }
	StillBlocked.Reset();
	bShellDirty = true;
	bShadowDirty = true;
	SetHighlighted(INDEX_NONE); // 末尾の札を移す前に強調を消す
	Indices.Sort([](int32 A, int32 B) { return A > B; });
	int32 Prev = INDEX_NONE;
	for (int32 I : Indices)
	{
		if (I == Prev || !Live.IsValidIndex(I)) { continue; }
		Prev = I;
		const int32 Last = Live.Num() - 1;
		if (bAbsorbing)
		{
			if (&Indices != &FarScratch) { ForgetAbsorbCard(I); }
			AbsorbOrder.RemoveSwap(I, Last);
		}
		MarkShellBlocksAt(Live[I].Pos.X, Live[I].Pos.Y, 10.f);
		InvalidateLocal(Live[I].Pos);
		if (Live[I].Data.IsJoker() || Live[Last].Data.IsJoker())
		{
			for (int32 K = LiveJokers.Num() - 1; K >= 0; --K)
			{
				if (LiveJokers[K] == I) { LiveJokers.RemoveAt(K, 1, EAllowShrinking::No); }
				else if (LiveJokers[K] == Last) { LiveJokers[K] = I; }
			}
			LiveJokers.Sort();
		}
		GridUnlink(I);
		if (I != Last)
		{
			GridUnlink(Last);
			// 起きたカードが眠ったカードの枠に移るときだけ、番号を足す
			if (Live[Last].bAwake && !Live[I].bAwake) { AwakeList.Add(I); }
			Live[I] = Live[Last];
			GridLink(I);
			Live[I].PrevPos = Live[I].Pos;
			Live[I].PrevRot = Live[I].Rot;
			SingleTransform.Reset(1);
			SingleTransform.Add(MakeInstanceTransform(Live[I]));
			CardInstances->BatchUpdateInstancesTransforms(I, SingleTransform, SingleTransform, false, false, true);
			SetInstanceCustomData(I);
		}
		CardInstances->UpdateInstanceTransform(Last, HiddenTransform(), false, false, true);
		LivePacks.RemoveSwap(I, Last);
		Live.Pop(EAllowShrinking::No);
	}
	// 消えた末尾と眠った枠を除き、回収・物理更新の順を従来の再構築とそろえる
	AwakeList.RemoveAll([this](int32 I) { return !Live.IsValidIndex(I) || !Live[I].bAwake; });
	if (!AwakeList.IsEmpty() && !Algo::IsSorted(AwakeList)) { AwakeList.Sort(); }
}

void AJIPCardField::RebuildAwakeList()
{
	AwakeList.Reset();
	for (int32 I = 0; I < Live.Num(); ++I)
	{
		if (Live[I].bAwake) { AwakeList.Add(I); }
	}
}

void AJIPCardField::WakeCard(int32 Index)
{
	FJIPLiveCard& C = Live[Index];
	InvalidateLocal(C.Pos);
	C.bShadowMoved = true;
	C.RestTime = 0.f;
	C.JitterAnchor = C.Pos;
	C.JitterTime = 0.f;
	if (!C.bAwake)
	{
		if (JIPPerf::bEnabled && JIPPerf::bIdle) { ++JIPPerf::Idle.Woken; }
		if (bAbsorbing) { ForgetAbsorbCard(Index); }
		C.bAwake = true;
		C.AwakeAge = 0.f;
		AwakeList.Add(Index);
	}
}

void AJIPCardField::WakeRegion(const FVector& Center, float Radius)
{
	const float R2 = Radius * Radius;
	const FVector3f C3(Center);
	for (int32 I = 0; I < Live.Num(); ++I)
	{
		const FVector3f D = Live[I].Pos - C3;
		// 上に積まれているカードも起こす (高さ方向は広めに)
		if (D.X * D.X + D.Y * D.Y < R2 && D.Z > -Radius && D.Z < Radius * 3.f)
		{
			// 下に敷いてあるカードは起こさない (起こすと表面まで押し上げられて上のカードと入れ替わる)
			const FJIPLiveCard& C = Live[I];
			if (!C.bAwake && IsReserveCard(C, Pile.HeightAt(C.Pos.X, C.Pos.Y))) { continue; }
			WakeCard(I);
		}
	}
}

// ============================================================================
// プレイヤーの操作
// ============================================================================
float AJIPCardField::GetGroundHeight(float X, float Y) const
{
	return FMath::Max(Pile.Config().FloorZ, Pile.HeightAt(X, Y));
}

float AJIPCardField::CardGroundPenetration(const FVector3f& Pos, const FQuat4f& Rot) const
{
	// 四隅それぞれで、床より何cm下にあるか。一番深いものを返す (0以下ならもぐっていない)
	const FVector3f AX = Rot.GetAxisX() * JIPCardMesh::HalfWidth;
	const FVector3f AY = Rot.GetAxisY() * JIPCardMesh::HalfLength;
	const float HTz = FMath::Abs(Rot.GetAxisZ().Z) * CollisionHalfThickness;
	const float FloorZ = Pile.Config().FloorZ;
	float Worst = -1.0e9f;
	for (int32 Corner = 0; Corner < 4; ++Corner)
	{
		const FVector3f Cn = Pos + AX * ((Corner & 1) ? 1.f : -1.f) + AY * ((Corner & 2) ? 1.f : -1.f);
		Worst = FMath::Max(Worst, FloorZ + 0.15f - (Cn.Z - HTz));
	}
	return Worst;
}

void AJIPCardField::KeepCardAboveGround(FVector3f& Pos, FQuat4f& Rot, bool bAllowLift) const
{
	if (CardGroundPenetration(Pos, Rot) <= 0.f) { return; }
	// 傾きを少しずつ水平に戻して、もぐらなくなる所を探す (表裏と向きは保つ)
	const FVector3f N = Rot.GetAxisZ();
	const FVector3f Up = N.Z >= 0.f ? FVector3f(0.f, 0.f, 1.f) : FVector3f(0.f, 0.f, -1.f);
	const FQuat4f ToFlat = FQuat4f::FindBetweenNormals(N, Up);
	FQuat4f Best = Rot;
	for (int32 Step = 1; Step <= 4; ++Step)
	{
		FQuat4f Try = FQuat4f::Slerp(FQuat4f::Identity, ToFlat, 0.25f * static_cast<float>(Step)) * Rot;
		Try.Normalize();
		Best = Try;
		if (CardGroundPenetration(Pos, Try) <= 0.f) { break; }
	}
	Rot = Best;
	// それでもまだもぐっている分は持ち上げる
	if (!bAllowLift) { return; }
	const float Need = CardGroundPenetration(Pos, Rot);
	if (Need > 0.f) { Pos.Z += Need; }
}

void AJIPCardField::UpdateFocus()
{
	bHasFocus = false;
	if (const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr)
	{
		if (const APawn* Pawn = PC->GetPawn())
		{
			FocusPoint = Pawn->GetActorLocation();
			bHasFocus = true;
			const float Yaw = PC->GetControlRotation().Yaw;
			FocusYawDeg = Yaw;
			FocusForward = FVector2D(FMath::Cos(FMath::DegreesToRadians(Yaw)), FMath::Sin(FMath::DegreesToRadians(Yaw)));
		}
	}
	// 歩いて新しい場所に来たら、その周りを2枚重ねにする
	if (bHasFocus && FVector::DistSquared2D(FocusPoint, LastFillFocus) > 60.f * 60.f)
	{
		LastFillFocus = FocusPoint;
		StillBlocked.Reset();
		bShellDirty = true;
	}
}

bool AJIPCardField::InDepthZone(float X, float Y) const
{
	if (!bHasFocus || ShellDepthNear <= 1) { return false; }
	const float DX = X - static_cast<float>(FocusPoint.X);
	const float DY = Y - static_cast<float>(FocusPoint.Y);
	return DX * DX + DY * DY < ShellDepthRadius * ShellDepthRadius;
}

bool AJIPCardField::IsReserveCard(const FJIPLiveCard& C, float PileZ) const
{
	if (PileZ <= Pile.Config().FloorZ + 0.5f) { return false; }
	return C.Pos.Z - PileZ < 0.2f;
}

void AJIPCardField::ThrowCard(const jip::Card& Data, const FVector& Pos, const FVector& Vel, const FQuat& Rot, const FVector& AngVel, const jip::Pack& Contents)
{
	AddLiveCard(Data, FVector3f(Pos), FVector3f(Vel), FQuat4f(Rot), FVector3f(AngVel), true, Contents);
}

void AJIPCardField::DigAt(const FVector& Point, const FVector& ViewDir, float DeltaSeconds, float DigSpeedMultiplier, float Radius, bool bBlow)
{
	if (!bBlow) { DigStep(Point, ViewDir, DeltaSeconds, DigSpeedMultiplier, Radius, false); return; }
	if (DeltaSeconds > 0.f) { HandInput = { Point, ViewDir, DigSpeedMultiplier, Radius, true }; }
}

void AJIPCardField::DigStep(const FVector& Point, const FVector& ViewDir, float DeltaSeconds, float DigSpeedMultiplier, float Radius, bool bBlow)
{
	JIPPerf::FScope Perf(JIPPerf::Dig);
	FProfScope Prof(ProfMs[ProfDig]);
	const FVector3f P3(Point);
	const FVector3f Fwd = FVector3f(ViewDir).GetSafeNormal();
	const float R = Radius > 0.f ? Radius : HandRadius;
	const jip::PileConfig& Cfg = Pile.Config();

	// 掘る速さ (枚/秒) の分だけ、手の下の一番上のカードから順に放り投げる。
	// 投げてできたすき間は、その場で山の中から次のカードを敷いて埋める (塊の表面を見せない)
	DigAccumulator += BaseDigRate * DigSpeedMultiplier * DeltaSeconds;
	int32 Budget = FMath::FloorToInt(DigAccumulator);
	DigAccumulator -= static_cast<float>(Budget);
	Budget = FMath::Min(Budget, 64);

	auto Launch = [this, &P3, &Fwd, bBlow](FJIPLiveCard& C)
	{
		FVector3f Out(C.Pos.X - P3.X, C.Pos.Y - P3.Y, 0.f);
		Out = Out.GetSafeNormal(1e-4f, FVector3f(Random.FRandRange(-1.f, 1.f), Random.FRandRange(-1.f, 1.f), 0.f).GetSafeNormal());
		if (bBlow)
		{
			// カードブロワー: 風の向き (視線の向こう) へ吹き飛ばし、少し舞い上げる
			const FVector3f Away = FVector3f(Fwd.X, Fwd.Y, 0.f).GetSafeNormal(1e-4f, Out);
			C.Vel = Away * Random.FRandRange(220.f, 420.f)
				+ Out * Random.FRandRange(40.f, 130.f)
				+ FVector3f(0.f, 0.f, Random.FRandRange(120.f, 260.f));
		}
		else
		{
			C.Vel = Out * Random.FRandRange(60.f, 180.f)
				+ FVector3f(0.f, 0.f, Random.FRandRange(180.f, 330.f))
				- FVector3f(Fwd.X, Fwd.Y, 0.f) * Random.FRandRange(20.f, 80.f);
		}
		C.AngVel = FVector3f(Random.FRandRange(-8.f, 8.f), Random.FRandRange(-8.f, 8.f), Random.FRandRange(-4.f, 4.f));
		C.Pos.Z += 0.5f;
	};

	// ---- 1) 手の下のカードを上から順に投げる ----
	struct FCand { int32 Index; float Score; };
	TArray<FCand, TInlineAllocator<512>> Cands;
	const float R2 = R * R;
	VisitGridCards(TEXT("DigAt"), P3, P3, R, [&](int32 I, bool bApply)
	{
		FJIPLiveCard& C = Live[I];
		const float DX = C.Pos.X - P3.X;
		const float DY = C.Pos.Y - P3.Y;
		const float D2 = DX * DX + DY * DY;
		if (D2 >= R2) { return EJIPGridHit::None; }
		const float DZ = C.Pos.Z - P3.Z;
		if (DZ < -40.f || DZ > 60.f) { return EJIPGridHit::None; }
		if (C.bAwake && C.Vel.SizeSquared() > 60.f * 60.f) { return EJIPGridHit::None; } // もう飛んでいる
		if (!bApply) { return EJIPGridHit::Candidate; }
		// 山の表面より浮いて眠っているカード (下を掘られた) は落とす
		const float Above = C.Pos.Z - Pile.HeightAt(C.Pos.X, C.Pos.Y);
		if (!C.bAwake && Above > 4.f) { WakeCard(I); }
		// 「その場で一番上」を選ぶ (高さそのものだと急斜面では上のほうのカードばかり選ばれ、照準より上を掘ってしまう)
		Cands.Add({ I, FMath::Min(Above, 6.f) - 0.25f * FMath::Sqrt(D2) });
		return EJIPGridHit::Candidate;
	});
	Cands.Sort([](const FCand& A, const FCand& B) { return A.Score > B.Score; });
	int32 Thrown = 0;
	for (const FCand& K : Cands)
	{
		if (Thrown >= Budget) { break; }
		Launch(Live[K.Index]);
		WakeCard(K.Index);
		++Thrown;
	}

	// ---- 2) 投げるカードが足りなければ、山の中から直接掘り出す ----
	const float CoreTop = Pile.HeightAt(static_cast<float>(Point.X), static_cast<float>(Point.Y));
	const bool bCoreInReach = CoreTop > Cfg.FloorZ + 0.1f && static_cast<float>(Point.Z) - CoreTop <= 18.f;
	int32 CX = 0, CY = 0;
	const bool bInPile = Pile.WorldToCell(static_cast<float>(Point.X), static_cast<float>(Point.Y), CX, CY);
	if (bCoreInReach && bInPile && Thrown < Budget)
	{
		float AimZ = 0.f, AimSlopeX = 0.f, AimSlopeY = 0.f;
		Pile.SurfaceAt(static_cast<float>(Point.X), static_cast<float>(Point.Y), AimZ, AimSlopeX, AimSlopeY);
		const int32 Reach = FMath::Max(1, FMath::CeilToInt(R * 0.8f / Cfg.CellSize));
		auto& Taken = TakeScratch;
		for (int32 N = Thrown; N < Budget; ++N)
		{
			// 照準の真下のセルを優先して掘る。周りのセルは、穴の壁が急 (照準からの距離より高く突き出す) なときだけ削る
			int32 BestCell = INDEX_NONE;
			float BestScore = -1.0e9f;
			for (int32 Y = FMath::Max(0, CY - Reach); Y <= FMath::Min(Cfg.CellsY - 1, CY + Reach); ++Y)
			{
				for (int32 X = FMath::Max(0, CX - Reach); X <= FMath::Min(Cfg.CellsX - 1, CX + Reach); ++X)
				{
					const int32 Cell = Pile.CellIndex(X, Y);
					if (Pile.CellCount(Cell) <= 0) { continue; }
					float CXW, CYW;
					Pile.CellCenter(Cell, CXW, CYW);
					const float OffX = CXW - static_cast<float>(Point.X);
					const float OffY = CYW - static_cast<float>(Point.Y);
					const float Dist = FMath::Sqrt(OffX * OffX + OffY * OffY);
					// 照準の真下を優先。周りのセルは、斜面の面 (照準の位置の傾き) より突き出しているときだけ削る
					const float PlaneZ = AimZ + AimSlopeX * OffX + AimSlopeY * OffY;
					const float Score = (Pile.CellTopZ(Cell) - PlaneZ) - 1.1f * Dist;
					if (Score > BestScore) { BestScore = Score; BestCell = Cell; }
				}
			}
			if (BestCell == INDEX_NONE) { break; }
			Taken.clear();
			jip::Packages DrawnPacks;
			if (Pile.TakeFromCell(BestCell, 1, Taken, &DrawnPacks) == 0) { break; }
			float X0, Y0;
			Pile.CellCenter(BestCell, X0, Y0);
			const float Half = Cfg.CellSize * 0.5f;
			FJIPLiveCard Tmp;
			Tmp.Pos = FVector3f(X0 + Random.FRandRange(-Half, Half), Y0 + Random.FRandRange(-Half, Half), Pile.CellTopZ(BestCell) + 1.f);
			Launch(Tmp);
			AddLiveCard(Taken[0], Tmp.Pos, Tmp.Vel, RandomCardRotation(Taken[0].FaceUp != 0, 30.f), Tmp.AngVel, true, DrawnPacks.Front());
		}
	}
	if (!bCoreInReach && Thrown == 0) { DigAccumulator = 0.f; }

	// ---- 3) 手の下にできたすき間をすぐ埋める (掘った穴の底も本物のカードで見せる) ----
	if (bInPile)
	{
		// 掘った穴の底も2枚重ねにしておく (掘ったあとすぐ拾っても、下のカードが最初から見えるように)
		FillShellLocal(Point, R + 6.f, true);
	}
	MarkShellRegion(Point, R + 10.f, true);

}

static int64 GVacDbgCands = 0, GVacDbgLifted = 0, GVacDbgAbsorbed = 0, GVacDbgCalls = 0;

void AJIPCardField::AimVacuum(const FVector& Point, const FVector& Nozzle, float Rate, float Radius)
{
	HandInput = { Point, Nozzle, Rate, Radius, false };
}

void AJIPCardField::VacuumAt(const FVector& Point, const FVector& Nozzle, float DeltaSeconds, float Rate, float Radius, int32 MaxAbsorb, TArray<jip::Card>& OutSucked, jip::Packages& OutPacks, const FJIPVacuumOptions* Options)
{
	JIPPerf::FScope Perf(JIPPerf::Vacuum);
	const bool bAllowJokers = Options && Options->bAllowJokers;
	const float PullScale = Options ? Options->PullScale : 1.f;
	const float TubeMin = Options ? Options->TubeMin : 22.f;
	const bool bLift = !Options || Options->bLift;
	float* AccumOverride = Options ? Options->Accum : nullptr;
	const FVector3f P3(Point);
	const FVector3f N3(Nozzle);
	const float R = FMath::Max(Radius, 10.f);
	const float R2 = R * R;
	const float AbsorbR = (Options && Options->AbsorbRadius > 0.f) ? Options->AbsorbRadius : VacuumAbsorbRadius;
	const float Absorb2 = AbsorbR * AbsorbR;
	const jip::PileConfig& Cfg = Pile.Config();
	auto IsJokerLike = [bAllowJokers](const jip::Card& D) { return !bAllowJokers && (D.IsJoker() || D.IsFakeJoker()); };

	// 吸い始める枚数 (枚/秒)。飛んでいる途中のカードは数に入れずに吸い続ける
	float& Accum = AccumOverride ? *AccumOverride : VacuumAccumulator;
	Accum += Rate * DeltaSeconds;
	int32 Budget = FMath::FloorToInt(Accum);
	Accum -= static_cast<float>(Budget);
	Budget = FMath::Min(Budget, 64);

	// ノズルへ向かう速度にする (少し揺らして、全部が一直線に並ばないように)
	auto Steer = [this, &N3, PullScale, bLift](FJIPLiveCard& C, float Blend)
	{
		const FVector3f To = N3 - C.Pos;
		const float Dist = To.Size();
		const FVector3f Dir = Dist > 1e-3f ? To / Dist : FVector3f(0.f, 0.f, 1.f);
		const FVector3f Want = Dir * VacuumPullSpeed * PullScale * FMath::Clamp(Dist / 40.f, 0.6f, 1.f)
			+ FVector3f(Random.FRandRange(-40.f, 40.f), Random.FRandRange(-40.f, 40.f), bLift ? Random.FRandRange(-20.f, 40.f) : 0.f);
		C.Vel = FMath::Lerp(C.Vel, Want, Blend);
		if (C.AngVel.SizeSquared() < 16.f)
		{
			C.AngVel = FVector3f(Random.FRandRange(-10.f, 10.f), Random.FRandRange(-10.f, 10.f), Random.FRandRange(-6.f, 6.f));
		}
	};

	// 照準からノズルへの線分 (吸い込みの通り道)
	const FVector3f Seg = N3 - P3;
	const float SegLen2 = FMath::Max(Seg.SizeSquared(), 1.f);

	TArray<int32>& Absorbed = AbsorbedScratch;
	Absorbed.Reset();
	struct FCand { int32 Index; float Score; };
	TArray<FCand, TInlineAllocator<512>> Cands;
	const float QueryRadius = FMath::Max3(R, FMath::Abs(TubeMin), FMath::Abs(AbsorbR));
	VisitGridCards(TEXT("VacuumAt"), P3, N3, QueryRadius, [&](int32 I, bool bApply)
	{
		FJIPLiveCard& C = Live[I];
		if (IsJokerLike(C.Data)) { return EJIPGridHit::None; } // ジョーカーはノズルに入らない
		// ノズルまで届いたカードを回収
		if (FVector3f::DistSquared(C.Pos, N3) < Absorb2)
		{
			if (bApply && Absorbed.Num() < MaxAbsorb) { Absorbed.Add(I); }
			return EJIPGridHit::Absorb;
		}
		// 通り道を飛んでいるカードは吸い続ける
		if (C.bAwake)
		{
			const float T = FMath::Clamp(FVector3f::DotProduct(C.Pos - P3, Seg) / SegLen2, 0.f, 1.f);
			const FVector3f Closest = P3 + Seg * T;
			const float Tube = FMath::Lerp(R, TubeMin, T); // 照準側は広く、ノズル側は細く
			if (FVector3f::DistSquared(C.Pos, Closest) < Tube * Tube && (T > 0.02f || !bLift))   // 装置 (浮かせない) は、狙った点の奥側のカードも引き続ける
			{
				if (bApply)
			{
				const bool bCovered = C.Vel.SizeSquared() <= 900.f;
				Steer(C, 0.35f);
				if (bCovered != (C.Vel.SizeSquared() <= 900.f)) { InvalidateLocal(C.Pos); }
			}
				return EJIPGridHit::Steer;
			}
		}
		// 照準の周りで止まっているカード: 上のものから順に吸い上げる
		const float DX = C.Pos.X - P3.X;
		const float DY = C.Pos.Y - P3.Y;
		const float D2 = DX * DX + DY * DY;
		if (D2 >= R2) { return EJIPGridHit::None; }
		const float DZ = C.Pos.Z - P3.Z;
		if (DZ < -40.f || DZ > 60.f) { return EJIPGridHit::None; }
		if (!bApply) { return EJIPGridHit::Candidate; }
		const float Above = C.Pos.Z - Pile.HeightAt(C.Pos.X, C.Pos.Y);
		Cands.Add({ I, FMath::Min(Above, 6.f) - 0.25f * FMath::Sqrt(D2) });
		return EJIPGridHit::Candidate;
	});
	Cands.Sort([](const FCand& A, const FCand& B) { return A.Score > B.Score; });
	int32 Lifted = 0;
	for (const FCand& K : Cands)
	{
		if (Lifted >= Budget) { break; }
		FJIPLiveCard& C = Live[K.Index];
		C.Pos.Z += 0.5f;
		Steer(C, 1.f);
		if (bLift) { C.Vel.Z = FMath::Max(C.Vel.Z, 150.f); } // まず浮かせる (装置は床のまま滑らせる)
		WakeCard(K.Index);
		++Lifted;
	}

	if (Options && Options->bAllowJokers) { ++GVacDbgCalls; GVacDbgCands += Cands.Num(); GVacDbgLifted += Lifted; GVacDbgAbsorbed += Absorbed.Num(); }
	// 地上のカードが足りなければ、照準の下の塊から直接吸い出す
	const float CoreTop = Pile.HeightAt(static_cast<float>(Point.X), static_cast<float>(Point.Y));
	const bool bCoreInReach = CoreTop > Cfg.FloorZ + 0.1f && static_cast<float>(Point.Z) - CoreTop <= 18.f;
	int32 CX = 0, CY = 0;
	const bool bInPile = Pile.WorldToCell(static_cast<float>(Point.X), static_cast<float>(Point.Y), CX, CY);
	if (bCoreInReach && bInPile && Lifted < Budget)
	{
		const int32 Reach = FMath::Max(1, FMath::CeilToInt(R * 0.8f / Cfg.CellSize));
		auto& Taken = TakeScratch;
		for (int32 N = Lifted; N < Budget; ++N)
		{
			// 照準の近くで一番高いセルから吸う
			int32 BestCell = INDEX_NONE;
			float BestScore = -1.0e9f;
			for (int32 Y = FMath::Max(0, CY - Reach); Y <= FMath::Min(Cfg.CellsY - 1, CY + Reach); ++Y)
			{
				for (int32 X = FMath::Max(0, CX - Reach); X <= FMath::Min(Cfg.CellsX - 1, CX + Reach); ++X)
				{
					const int32 Cell = Pile.CellIndex(X, Y);
					if (Pile.CellCount(Cell) <= 0) { continue; }
					float CXW, CYW;
					Pile.CellCenter(Cell, CXW, CYW);
					const float Dist = FMath::Sqrt(FMath::Square(CXW - static_cast<float>(Point.X)) + FMath::Square(CYW - static_cast<float>(Point.Y)));
					const float Score = Pile.CellTopZ(Cell) - 1.1f * Dist;
					if (Score > BestScore) { BestScore = Score; BestCell = Cell; }
				}
			}
			if (BestCell == INDEX_NONE) { break; }
			Taken.clear();
			jip::Packages DrawnPacks;
			if (Pile.TakeFromCell(BestCell, 1, Taken, &DrawnPacks) == 0) { break; }
			float X0, Y0;
			Pile.CellCenter(BestCell, X0, Y0);
			const float Half = Cfg.CellSize * 0.5f;
			const FVector3f Pos(X0 + Random.FRandRange(-Half, Half), Y0 + Random.FRandRange(-Half, Half), Pile.CellTopZ(BestCell) + 1.f);
			if (IsJokerLike(Taken[0]))
			{
				// ジョーカーは吸わずに、その場に転がしておく
				AddLiveCard(Taken[0], Pos, FVector3f(0.f, 0.f, 30.f), RandomCardRotation(Taken[0].FaceUp != 0, 20.f), FVector3f::ZeroVector, true);
				continue;
			}
			FJIPLiveCard Tmp;
			Tmp.Pos = Pos;
			Steer(Tmp, 1.f);
			if (bLift) { Tmp.Vel.Z = FMath::Max(Tmp.Vel.Z, 150.f); }
			AddLiveCard(Taken[0], Tmp.Pos, Tmp.Vel, RandomCardRotation(Taken[0].FaceUp != 0, 30.f), Tmp.AngVel, true, DrawnPacks.Front());
		}
	}
	// 吸うものが何も無いときだけ、貯めた分を捨てる (カードがあるのに捨てると、1フレームで1枚に届かない速さ (毎秒25枚など) のとき、いつまでも吸い始められない)
	if (!bCoreInReach && Cands.Num() == 0) { Accum = 0.f; }

	// 回収 (添字が変わるので最後にまとめて消す)
	if (Absorbed.Num() > 0)
	{
		for (int32 I : Absorbed)
		{
			const int32 Slot = OutSucked.Add(Live[I].Data);
			if (Live[I].Data.IsBandedSet() || Live[I].Data.IsBox()) { OutPacks.Insert(Slot, LivePacks.At(I)); }
		}
		Maintenance.RequestSweep();
		RemoveLiveCards(Absorbed);
	}

	// 吸ってできたすき間を埋める (掘った穴の底も本物のカードで見せる)
	if (bInPile)
	{
		FillShellLocal(Point, R + 6.f, true);
	}
	MarkShellRegion(Point, R + 10.f, true);
}

int32 AJIPCardField::TakeAwakeCardsOverBox(const FVector& Center, float HalfX, float HalfY, float YawRad, float ZMin, float ZMax, int32 MaxCards, TArray<jip::Card>& OutCards)
{
	const float Cs = FMath::Cos(YawRad), Sn = FMath::Sin(YawRad);
	TArray<int32>& Hit = HitScratch;
	Hit.Reset();
	for (int32 I : AwakeList)
	{
		if (Hit.Num() >= MaxCards) { break; }
		const FJIPLiveCard& C = Live[I];
		if (C.Data.IsJoker()) { continue; }
		if (C.Pos.Z < ZMin || C.Pos.Z > ZMax) { continue; }
		const float DX = C.Pos.X - static_cast<float>(Center.X);
		const float DY = C.Pos.Y - static_cast<float>(Center.Y);
		const float LX = DX * Cs + DY * Sn;
		const float LY = -DX * Sn + DY * Cs;
		if (FMath::Abs(LX) > HalfX || FMath::Abs(LY) > HalfY) { continue; }
		Hit.Add(I);
	}
	for (int32 I : Hit) { OutCards.Add(Live[I].Data); }
	if (Hit.Num() > 0) { RemoveLiveCards(Hit); }
	return OutCards.Num();
}

int32 AJIPCardField::TakeAwakeCardsInZone(const FVector& Center, float Radius, float ZMin, float ZMax, int32 MaxCards, TArray<jip::Card>& OutCards)
{
	const float R2 = Radius * Radius;
	TArray<int32>& Hit = HitScratch;
	Hit.Reset();
	for (int32 I : AwakeList)
	{
		if (Hit.Num() >= MaxCards) { break; }
		const FJIPLiveCard& C = Live[I];
		if (C.Data.IsJoker()) { continue; }
		const float DX = C.Pos.X - static_cast<float>(Center.X);
		const float DY = C.Pos.Y - static_cast<float>(Center.Y);
		if (DX * DX + DY * DY > R2 || C.Pos.Z < ZMin || C.Pos.Z > ZMax) { continue; }
		Hit.Add(I);
	}
	for (int32 I : Hit) { OutCards.Add(Live[I].Data); }
	if (Hit.Num() > 0) { RemoveLiveCards(Hit); }
	return OutCards.Num();
}

bool AJIPCardField::IsAreaBare(const FVector& Center, float Radius, float BoundsMargin, bool bCheckLoose) const
{
	const float Margin = BoundsMargin < 0.f ? Radius : BoundsMargin;
	const jip::PileConfig& Cfg = Pile.Config();
	if (!FieldBounds.IsValid) { return false; }
	const FBox Inner = FieldBounds.ExpandBy(FVector(-Margin, -Margin, 0.f));
	if (Center.X < Inner.Min.X || Center.X > Inner.Max.X || Center.Y < Inner.Min.Y || Center.Y > Inner.Max.Y) { return false; }
	// 山: 半径の中を 20cm おきに調べて、床より高い所があれば置けない
	for (float DX = -Radius; DX <= Radius; DX += 20.f)
	{
		for (float DY = -Radius; DY <= Radius; DY += 20.f)
		{
			if (DX * DX + DY * DY > Radius * Radius) { continue; }
			if (Pile.HeightAt(static_cast<float>(Center.X) + DX, static_cast<float>(Center.Y) + DY) > Cfg.FloorZ + 0.3f) { return false; }
		}
	}
	// 地上のカード
	if (!bCheckLoose) { return true; }
	const float R2 = (Radius + 6.f) * (Radius + 6.f);
	for (const FJIPLiveCard& C : Live)
	{
		const float DX = C.Pos.X - static_cast<float>(Center.X);
		const float DY = C.Pos.Y - static_cast<float>(Center.Y);
		if (DX * DX + DY * DY < R2 && C.Pos.Z < Cfg.FloorZ + 200.f) { return false; }
	}
	return true;
}

void AJIPCardField::ClearLooseCards(const FVector& Center, float Radius)
{
	const float Floor = Pile.Config().FloorZ;
	const float R2 = Radius * Radius;
	for (int32 I = 0; I < Live.Num(); ++I)
	{
		FJIPLiveCard& C = Live[I];
		const float DX = C.Pos.X - static_cast<float>(Center.X);
		const float DY = C.Pos.Y - static_cast<float>(Center.Y);
		if (DX * DX + DY * DY >= R2 || C.Pos.Z > Floor + 200.f) { continue; }
		const FVector3f Out = FVector3f(DX, DY, 0.f).GetSafeNormal(1e-4f, FVector3f(Random.FRandRange(-1.f, 1.f), Random.FRandRange(-1.f, 1.f), 0.f).GetSafeNormal());
		const float Dist = Radius + Random.FRandRange(6.f, 18.f);
		const float NX = static_cast<float>(Center.X) + Out.X * Dist;
		const float NY = static_cast<float>(Center.Y) + Out.Y * Dist;
		InvalidateLocal(C.Pos);
		MarkShellBlocksAt(C.Pos.X, C.Pos.Y, 10.f);
		C.Pos = FVector3f(NX, NY, FMath::Max(GetGroundHeight(NX, NY), Floor) + 2.f);
		if (CardCell[I] != GridIndexOf(C.Pos)) { GridUnlink(I); GridLink(I); }
		MarkShellBlocksAt(C.Pos.X, C.Pos.Y, 10.f);
		C.Vel = Out * Random.FRandRange(20.f, 60.f) + FVector3f(0.f, 0.f, Random.FRandRange(20.f, 60.f));
		WakeCard(I);
	}
}

bool AJIPCardField::FindCollectPoint(const FVector& Center, float Radius, FVector& OutPoint) const
{
	// 地上のカード: 40cm 四方の升目に分けて、中心 (装置) にいちばん近い升目を狙う。遠くの密集より足元の重なりを先に吸う
	constexpr float CellCm = 40.f;
	const int32 N = FMath::Max(1, FMath::CeilToInt(Radius / CellCm));
	const int32 W = 2 * N + 1;
	TArray<FCollectBin>& Bins = CollectBins;
	Bins.Reset(W * W);
	Bins.SetNum(W * W);
	const float R2 = Radius * Radius;
	const FVector3f C3(Center);
	VisitGridCards(TEXT("FindCollectPoint"), C3, C3, Radius, [&](int32 I, bool bApply)
	{
		const FJIPLiveCard& C = Live[I];
		const float DX = C.Pos.X - static_cast<float>(Center.X);
		const float DY = C.Pos.Y - static_cast<float>(Center.Y);
		if (DX * DX + DY * DY >= R2) { return EJIPGridHit::None; }
		if (!bApply) { return EJIPGridHit::Candidate; }
		const int32 BX = FMath::Clamp(FMath::FloorToInt((DX + CellCm * 0.5f) / CellCm) + N, 0, W - 1);
		const int32 BY = FMath::Clamp(FMath::FloorToInt((DY + CellCm * 0.5f) / CellCm) + N, 0, W - 1);
		FCollectBin& B = Bins[BY * W + BX];
		++B.Count;
		B.SX += C.Pos.X;
		B.SY += C.Pos.Y;
		B.MaxZ = FMath::Max(B.MaxZ, C.Pos.Z);
		return EJIPGridHit::Candidate;
	});
	int32 Best = INDEX_NONE;
	float BestD2 = TNumericLimits<float>::Max();
	for (int32 I = 0; I < Bins.Num(); ++I)
	{
		if (Bins[I].Count <= 0) { continue; }
		const float DX = Bins[I].SX / Bins[I].Count - static_cast<float>(Center.X);
		const float DY = Bins[I].SY / Bins[I].Count - static_cast<float>(Center.Y);
		const float D2 = DX * DX + DY * DY;
		if (D2 < BestD2) { BestD2 = D2; Best = I; }
	}
	if (Best != INDEX_NONE)
	{
		const FCollectBin& B = Bins[Best];
		OutPoint = FVector(B.SX / B.Count, B.SY / B.Count, B.MaxZ);
		return true;
	}
	// 地上に無ければ、山のいちばん近い所 (半径を内側から外へ、12方向)
	const float Floor = Pile.Config().FloorZ;
	for (int32 Ring = 1; Ring <= 6; ++Ring)
	{
		bool bFound = false;
		float BestH = Floor + 0.5f;
		for (int32 K = 0; K < 12; ++K)
		{
			const float A = 2.f * PI * static_cast<float>(K) / 12.f;
			const float X = static_cast<float>(Center.X) + FMath::Cos(A) * Radius * Ring / 6.f;
			const float Y = static_cast<float>(Center.Y) + FMath::Sin(A) * Radius * Ring / 6.f;
			const float H = Pile.HeightAt(X, Y);
			if (H > BestH) { BestH = H; OutPoint = FVector(X, Y, H + 2.f); bFound = true; }
		}
		if (bFound) { return true; }
	}
	return false;
}

FString AJIPCardField::DebugCollectInfo(const FVector& Center, float Radius) const
{
	int32 N = 0, Awake = 0;
	float MinD = 1e9f, MaxD = 0.f, MaxZ = -1e9f, MinZ = 1e9f;
	for (const FJIPLiveCard& C : Live)
	{
		const float D = FMath::Sqrt(FMath::Square(C.Pos.X - static_cast<float>(Center.X)) + FMath::Square(C.Pos.Y - static_cast<float>(Center.Y)));
		if (D >= Radius) { continue; }
		++N;
		if (C.bAwake) { ++Awake; }
		MinD = FMath::Min(MinD, D); MaxD = FMath::Max(MaxD, D);
		MaxZ = FMath::Max(MaxZ, C.Pos.Z); MinZ = FMath::Min(MinZ, C.Pos.Z);
	}
	FVector T;
	const bool bFound = FindCollectPoint(Center, Radius, T);
	int32 Near = 0, Asleep = 0;
	if (bFound)
	{
		for (const FJIPLiveCard& C : Live)
		{
			if (FMath::Square(C.Pos.X - static_cast<float>(T.X)) + FMath::Square(C.Pos.Y - static_cast<float>(T.Y)) < 55.f * 55.f)
			{
				++Near;
				if (!C.bAwake) { ++Asleep; }
			}
		}
	}
	const FString Dbg = FString::Printf(TEXT(" vac(calls=%lld cands=%lld lifted=%lld absorbed=%lld)"), GVacDbgCalls, GVacDbgCands, GVacDbgLifted, GVacDbgAbsorbed);
	return Dbg + FString::Printf(TEXT(" live=%d awake=%d dist=%.0f..%.0f z=%.1f..%.1f target=%d at (%.0f,%.0f,%.0f) d=%.0f near=%d asleep=%d"), N, Awake, N ? MinD : 0.f, MaxD, N ? MinZ : 0.f, N ? MaxZ : 0.f,
		bFound ? 1 : 0, T.X - Center.X, T.Y - Center.Y, T.Z, FMath::Sqrt(FMath::Square(T.X - Center.X) + FMath::Square(T.Y - Center.Y)), Near, Asleep);
}

void AJIPCardField::PushAround(const FVector& Center, float Radius, const FVector& Velocity)
{
	const float R2 = Radius * Radius;
	const FVector3f C3(Center);
	const FVector3f V3(Velocity);
	for (int32 I = 0; I < Live.Num(); ++I)
	{
		FJIPLiveCard& C = Live[I];
		const FVector3f D = C.Pos - C3;
		if (D.X * D.X + D.Y * D.Y >= R2 || FMath::Abs(D.Z) > 40.f) { continue; }
		const FVector3f Out = FVector3f(D.X, D.Y, 0.f).GetSafeNormal(1e-4f, FVector3f(1.f, 0.f, 0.f));
		C.Vel += Out * 80.f + V3 * 0.6f + FVector3f(0.f, 0.f, 40.f);
		WakeCard(I);
	}
	// 蹴散らした跡は、足を止めてから埋め直す
	MarkShellRegion(Center, Radius + 10.f, true);
}

void AJIPCardField::KickAround(const FVector& Feet, float Radius, const FVector& Velocity, float DeltaSeconds)
{
	KickAccumulator += KickRate * DeltaSeconds;
	int32 Budget = FMath::FloorToInt(KickAccumulator);
	KickAccumulator -= static_cast<float>(Budget);
	Budget = FMath::Min(Budget, 48);

	const FVector3f F3(Feet);
	const FVector3f Dir = FVector3f(static_cast<float>(Velocity.X), static_cast<float>(Velocity.Y), 0.f).GetSafeNormal();
	const float Speed = static_cast<float>(Velocity.Size2D());
	const float R2 = Radius * Radius;
	struct FCand { int32 Index; float Score; };
	TArray<FCand, TInlineAllocator<256>> Cands;
	VisitGridCards(TEXT("KickAround"), F3, F3, Radius, [&](int32 I, bool bApply)
	{
		const FJIPLiveCard& C = Live[I];
		const float DX = C.Pos.X - F3.X;
		const float DY = C.Pos.Y - F3.Y;
		const float D2 = DX * DX + DY * DY;
		if (D2 >= R2) { return EJIPGridHit::None; }
		const float DZ = C.Pos.Z - F3.Z;
		if (DZ < -25.f || DZ > 25.f) { return EJIPGridHit::None; }
		if (C.bAwake && C.Vel.SizeSquared() > 80.f * 80.f) { return EJIPGridHit::None; }
		if (!bApply) { return EJIPGridHit::Candidate; }
		// 進む方向の前にあるカードを優先
		const float Ahead = (DX * Dir.X + DY * Dir.Y) / Radius;
		const float Above = C.Pos.Z - Pile.HeightAt(C.Pos.X, C.Pos.Y);
		Cands.Add({ I, FMath::Min(Above, 6.f) + 3.f * Ahead });
		return EJIPGridHit::Candidate;
	});
	Cands.Sort([](const FCand& A, const FCand& B) { return A.Score > B.Score; });
	int32 Kicked = 0;
	for (const FCand& K : Cands)
	{
		if (Kicked >= Budget) { break; }
		FJIPLiveCard& C = Live[K.Index];
		const FVector3f Out = FVector3f(C.Pos.X - F3.X, C.Pos.Y - F3.Y, 0.f).GetSafeNormal(1e-4f, Dir);
		C.Vel = Dir * (Speed * Random.FRandRange(0.4f, 0.9f)) + Out * Random.FRandRange(60.f, 160.f) + FVector3f(0.f, 0.f, Random.FRandRange(90.f, 220.f));
		C.AngVel = FVector3f(Random.FRandRange(-8.f, 8.f), Random.FRandRange(-8.f, 8.f), Random.FRandRange(-4.f, 4.f));
		C.Pos.Z += 0.5f;
		WakeCard(K.Index);
		++Kicked;
	}
	// 蹴ってできたすき間は、すぐ下の層のカードで埋める (塊の表面を見せない)
	FillShellLocal(Feet, Radius + 8.f);
}

bool AJIPCardField::TraceSurface(const FVector& Origin, const FVector& Dir, float MaxDist, FVector& OutHit) const
{
	const FVector D = Dir.GetSafeNormal();
	float Best = MaxDist;
	bool bHit = false;

	// 塊と床 (粗く進んでから二分探索)
	const float Step = 3.f;
	for (float T = 0.f; T <= MaxDist; T += Step)
	{
		const FVector P = Origin + D * T;
		if (P.Z <= GetGroundHeight(static_cast<float>(P.X), static_cast<float>(P.Y)))
		{
			float Lo = FMath::Max(0.f, T - Step);
			float Hi = T;
			for (int32 It = 0; It < 6; ++It)
			{
				const float Mid = 0.5f * (Lo + Hi);
				const FVector M = Origin + D * Mid;
				if (M.Z <= GetGroundHeight(static_cast<float>(M.X), static_cast<float>(M.Y))) { Hi = Mid; } else { Lo = Mid; }
			}
			Best = Hi;
			bHit = true;
			break;
		}
	}

	const int32 Card = FindAimedCard(Origin, D, Best, 4.5f);
	if (Card != INDEX_NONE)
	{
		const float T = FVector::DotProduct(FVector(Live[Card].Pos) - Origin, D);
		if (T < Best) { Best = T; bHit = true; }
	}
	OutHit = Origin + D * Best;
	return bHit;
}

int32 AJIPCardField::FindAimedCard(const FVector& Origin, const FVector& Dir, float MaxDist, float PickRadius) const
{
	// 1) 視線とカードの長方形の交差を調べ、一番手前 (= 一番上) のカードを選ぶ
	// 2) どれにも当たらなければ、視線の中心に一番近いカードを選ぶ (PickRadius 以内)
	const FVector3f O(Origin);
	const FVector3f D = FVector3f(Dir).GetSafeNormal();
	const float HW = JIPCardMesh::HalfWidth * 1.05f;
	const float HL = JIPCardMesh::HalfLength * 1.05f;
	const float Coarse2 = FMath::Square(HL + 1.f);
	const float Pick2 = PickRadius * PickRadius;

	float BestHitT = MaxDist;
	int32 BestHit = INDEX_NONE;
	float BestNearPerp2 = Pick2;
	float BestNearT = MaxDist;
	int32 BestNear = INDEX_NONE;

	auto Consider = [&](int32 I)
	{
		const FJIPLiveCard& C = Live[I];
		const FVector3f V = C.Pos - O;
		const float T = FVector3f::DotProduct(V, D);
		if (T < 0.f || T > MaxDist + 5.f) { return; }
		const float Perp2 = V.SizeSquared() - T * T;
		if (Perp2 > Coarse2) { return; }

		// 長方形との交差
		const FVector3f N = C.Rot.GetAxisZ();
		const float Den = FVector3f::DotProduct(D, N);
		if (FMath::Abs(Den) > 1e-4f)
		{
			const float HitT = FVector3f::DotProduct(V, N) / Den;
			if (HitT > 0.f && HitT < BestHitT)
			{
				const FVector3f Local = O + D * HitT - C.Pos;
				if (FMath::Abs(FVector3f::DotProduct(Local, C.Rot.GetAxisX())) <= HW &&
					FMath::Abs(FVector3f::DotProduct(Local, C.Rot.GetAxisY())) <= HL)
				{
					BestHitT = HitT;
					BestHit = I;
				}
			}
		}
		// 中心が視線に近いカード (予備)
		if (T <= MaxDist && (Perp2 < BestNearPerp2 || (Perp2 < Pick2 && FMath::IsNearlyEqual(Perp2, BestNearPerp2, 1.f) && T < BestNearT)))
		{
			BestNearPerp2 = Perp2;
			BestNearT = T;
			BestNear = I;
		}
		};
	if (GridHead.Num() > 0 && Live.Num() > 2000)
	{
		// 視線に沿って、通るセルとその隣だけを調べる (全カードを走査しない)
		const float Step = GridCell * 0.75f;
		const int32 Steps = FMath::CeilToInt((MaxDist + 5.f) / Step);
		for (int32 S = 0; S <= Steps; ++S)
		{
			const FVector3f P = O + D * (Step * static_cast<float>(S));
			const int32 CX = FMath::Clamp(FMath::FloorToInt((P.X - GridOrigin.X) / GridCell), 0, GridX - 1);
			const int32 CY = FMath::Clamp(FMath::FloorToInt((P.Y - GridOrigin.Y) / GridCell), 0, GridY - 1);
			for (int32 Y = FMath::Max(0, CY - 1); Y <= FMath::Min(GridY - 1, CY + 1); ++Y)
			{
				for (int32 X = FMath::Max(0, CX - 1); X <= FMath::Min(GridX - 1, CX + 1); ++X)
				{
					for (int32 J = GridHead[Y * GridX + X]; J != INDEX_NONE; J = GridNext[J]) { Consider(J); }
				}
			}
		}
	}
	else
	{
		for (int32 I = 0; I < Live.Num(); ++I) { Consider(I); }
	}

	return BestHit != INDEX_NONE ? BestHit : BestNear;
}

bool AJIPCardField::TakeLiveCard(int32 Index, jip::Card& OutCard, jip::Pack& Contents)
{
	if (!Live.IsValidIndex(Index)) { return false; }
	Maintenance.RequestSweep();
	OutCard = Live[Index].Data;
	Contents = LivePacks.At(Index);
	const FJIPLiveCard Taken = Live[Index];
	const FVector Where(Taken.Pos);
	// このカードの上に乗っていたカードだけを起こす (周りをまとめて起こすと、ずれたり跳ねたりして目立つ)
	TArray<int32, TInlineAllocator<16>> Resting;
	{
		const FVector3f AX = Taken.Rot.GetAxisX();
		const FVector3f AY = Taken.Rot.GetAxisY();
		const FVector3f AZ = Taken.Rot.GetAxisZ();
		const float HW = JIPCardMesh::HalfWidth + 0.5f;
		const float HL = JIPCardMesh::HalfLength + 0.5f;
		VisitGridCards(TEXT("TakeLiveCard"), Taken.Pos, Taken.Pos, 12.f, [&](int32 I, bool bApply)
		{
			if (I == Index) { return EJIPGridHit::None; }
			const FVector3f D = Live[I].Pos - Taken.Pos;
			if (FMath::Abs(D.X) > 12.f || FMath::Abs(D.Y) > 12.f) { return EJIPGridHit::None; }
			const float Up = FVector3f::DotProduct(D, AZ);
			if (Up < 0.05f || Up > 6.f) { return EJIPGridHit::None; }
			if (FMath::Abs(FVector3f::DotProduct(D, AX)) > HW || FMath::Abs(FVector3f::DotProduct(D, AY)) > HL) { return EJIPGridHit::None; }
			if (bApply) { Resting.Add(I); }
			return EJIPGridHit::Candidate;
		});
	}
	TArray<int32>& One = HitScratch;
	One.Reset(1);
	One.Add(Index);
	// 消すと最後のカードが Index に移るので、起こす相手の添字を合わせる
	const int32 Last = Live.Num() - 1;
	RemoveLiveCards(One);
	for (int32 I : Resting)
	{
		const int32 J = (I == Last) ? Index : I;
		if (Live.IsValidIndex(J)) { WakeCard(J); }
	}
	// 下のカードが見えるようになった分、見えない一番下に同じフレームで足しておく (新しいカードが湧いて見えないように)
	// 診断: 穴ができる直前の、全体の被覆 (ShellCount) を控えておく
	TArray<uint8> GlobalBefore;
	int32 DX0 = 0, DY0 = 0, DX1 = -1, DY1 = -1;
	if (SubX > 0 && ShellCount.Num() == SubX * SubY)
	{
		const jip::PileConfig& Cfg = Pile.Config();
		const float Sz = Cfg.CellSize / static_cast<float>(ShellSub);
		const float Rr = JIPCardMesh::HalfLength * 2.f + 2.f;
		DX0 = FMath::Max(0, FMath::FloorToInt((static_cast<float>(Where.X) - Rr - Cfg.OriginX) / Sz));
		DX1 = FMath::Min(SubX - 1, FMath::FloorToInt((static_cast<float>(Where.X) + Rr - Cfg.OriginX) / Sz));
		DY0 = FMath::Max(0, FMath::FloorToInt((static_cast<float>(Where.Y) - Rr - Cfg.OriginY) / Sz));
		DY1 = FMath::Min(SubY - 1, FMath::FloorToInt((static_cast<float>(Where.Y) + Rr - Cfg.OriginY) / Sz));
		for (int32 GY = DY0; GY <= DY1; ++GY) { for (int32 GX = DX0; GX <= DX1; ++GX) { GlobalBefore.Add(ShellCount[GY * SubX + GX]); } }
	}
	const int32 PopsBefore = VisiblePops;
	FillShellLocal(Where, JIPCardMesh::HalfLength * 2.f + 2.f, true);
	++PickCount;
	if (VisiblePops > PopsBefore)
	{
		++PickPopCount;
		if (PickPopCount <= 20)
		{
			const float Above = Taken.Pos.Z - Pile.HeightAt(Taken.Pos.X, Taken.Pos.Y);
			PickDiag += FString::Printf(TEXT("  pop: above=%.2f awake=%d vel=%.0f holes=%d near=%d\n"), Above, Taken.bAwake ? 1 : 0,
				Taken.Vel.Size(), VisiblePops - PopsBefore, InDepthZone(Taken.Pos.X, Taken.Pos.Y) ? 1 : 0);
			// 穴になった小区画の、拾う前の全体の枚数 (2以上なら全体の数え方がずれている)
			if (LastPopIdx.Num() > 0 && GlobalBefore.Num() > 0)
			{
				FString G;
				for (int32 Idx : LastPopIdx)
				{
					const int32 GX = Idx % SubX, GY = Idx / SubX;
					if (GX >= DX0 && GX <= DX1 && GY >= DY0 && GY <= DY1) { G += FString::Printf(TEXT("%d "), GlobalBefore[(GY - DY0) * (DX1 - DX0 + 1) + (GX - DX0)]); }
				}
				PickDiag += FString::Printf(TEXT("    global count before: %s\n"), *G);
			}
		}
	}
	MarkShellRegion(Where, 1.f, false);
	return true;
}

void AJIPCardField::FlipLiveCard(int32 Index)
{
	if (!Live.IsValidIndex(Index)) { return; }
	FJIPLiveCard& C = Live[Index];
	C.Vel += FVector3f(0.f, 0.f, 260.f);
	const FVector3f Axis = C.Rot.GetAxisX();
	C.AngVel = Axis * 14.f;
	WakeCard(Index);
}

void AJIPCardField::SetHighlighted(int32 Index)
{
	if (Index == HighlightedIndex) { return; }
	const int32 Old = HighlightedIndex;
	HighlightedIndex = Index;
	if (Live.IsValidIndex(Old))
	{
		CardInstances->SetCustomDataValue(Old, 3, 0.f, false);
	}
	if (Live.IsValidIndex(Index))
	{
		CardInstances->SetCustomDataValue(Index, 3, 1.f, false);
	}
}

FVector AJIPCardField::GetLiveCardLocation(int32 Index) const
{
	return Live.IsValidIndex(Index) ? FVector(Live[Index].Pos) : FVector::ZeroVector;
}

const jip::Card* AJIPCardField::GetLiveCardData(int32 Index) const
{
	return Live.IsValidIndex(Index) ? &Live[Index].Data : nullptr;
}

bool AJIPCardField::DropTestJoker(const FVector& From, const FVector2D& Dir, FVector& OutPos)
{
	return DropJokerOnPile(From, Dir, -1, OutPos);
}

bool AJIPCardField::FindLiveJoker(FVector& OutPos) const
{
	if (LiveJokers.IsEmpty()) { return false; }
	OutPos = FVector(Live[LiveJokers[0]].Pos);
	return true;
}

bool AJIPCardField::HasLiveJoker() const
{
	return !LiveJokers.IsEmpty();
}

bool AJIPCardField::DropJokerOnPile(const FVector& From, const FVector2D& Dir, int32 PreferId, FVector& OutPos)
{
	const FVector2D D = Dir.GetSafeNormal();
	for (float Dist = 250.f; Dist <= 1500.f; Dist += 50.f)
	{
		const float X = static_cast<float>(From.X + D.X * Dist);
		const float Y = static_cast<float>(From.Y + D.Y * Dist);
		int32 CX = 0, CY = 0;
		if (!Pile.WorldToCell(X, Y, CX, CY)) { continue; }
		const int32 Cell = Pile.CellIndex(CX, CY);
		if (Pile.CellCount(Cell) < 400) { continue; }   // 山の上 (薄いすそ野は避ける)
		jip::Card C;
		if (!Pile.SurfaceJoker(Cell, C, PreferId)) { continue; }
		C.FaceUp = 1;
		const float Z = Pile.HeightAt(X, Y) + 30.f;
		OutPos = FVector(X, Y, Z);
		ThrowCard(C, OutPos, FVector::ZeroVector, FQuat(FVector(0.f, 0.f, 1.f), Random.FRandRange(0.f, 2.f * PI)), FVector::ZeroVector);
		MarkShellRegion(OutPos, 40.f, false);
		return true;
	}
	return false;
}

bool AJIPCardField::ReburyJoker(int32 JokerId)
{
	return Pile.ReburyJoker(JokerId, static_cast<uint64_t>(FPlatformTime::Cycles64()));
}

bool AJIPCardField::FindNearestJoker(const FVector& From, float MaxDist, FVector& OutPos, float& OutDist) const
{
	float Best = MaxDist;
	bool bFound = false;
	for (const jip::JokerSlot& S : Pile.Jokers())
	{
		if (S.Spawned) { continue; }
		const FVector P(S.X, S.Y, S.Z);
		const float D = static_cast<float>(FVector::Dist(P, From));
		if (D < Best) { Best = D; OutPos = P; bFound = true; }
	}
	for (int32 I : LiveJokers)
	{
		const FJIPLiveCard& C = Live[I];
		const FVector P(C.Pos);
		const float D = static_cast<float>(FVector::Dist(P, From));
		if (D < Best) { Best = D; OutPos = P; bFound = true; }
	}
	OutDist = Best;
	return bFound;
}

// ============================================================================
// 表層の間引き (遠くで眠っているカードを山に戻す)
// ============================================================================
void AJIPCardField::AbsorbFarCards()
{
	JIPPerf::FScope Perf(JIPPerf::Absorb);
	const FVector Viewer = bHasFocus ? FocusPoint : FieldBounds.GetCenter();
	// 削除・描画更新の余裕を残し、集計と返却を合わせて1フレームに1回まで。
	const double Deadline = FPlatformTime::Seconds() + 0.00115;
	const auto& Cfg = Pile.Config();
	if (!bAbsorbing)
	{
		// 描画距離の調整でリセットされる LastCoverView とは別に、実際の移動を測る。
		if (FVector::DistSquared(Viewer, LastAbsorbView) > 40.f * 40.f
			|| (CoverFront != CoverBack && FMath::Abs(FMath::FindDeltaAngleDegrees(FocusYawDeg, LastAbsorbYaw)) > 6.f))
		{
			LastAbsorbView = Viewer;
			LastAbsorbYaw = FocusYawDeg;
			Maintenance.RequestSweep();
		}
		// 地上のカードが上限を超えたら、カードを描く距離を縮める。余裕ができたら少しずつ戻す
		{
			const float Prev = RangeScale;
			if (Live.Num() > LiveBudget) { RangeScale = FMath::Max(0.3f, RangeScale * 0.9f); }
			else if (Maintenance.CanExpand && Live.Num() < static_cast<int32>(static_cast<float>(LiveBudget) * 0.8f)) { RangeScale = FMath::Min(1.f, RangeScale * 1.04f); }
			if (RangeScale != Prev)
			{
				LastCoverView = FVector(1.0e9);
				bShellDirty = true;
				if (!CoverActive()) { ShellBlockFill.Init(1, ShellBlockFill.Num()); }
			}
			if (!Maintenance.BeginSweep(NextShadowId, RangeScale < Prev)) { return; }
		}
		bAbsorbing = true;
		AbsorbScan = AbsorbRead = AbsorbReturned = 0;
		AbsorbOrder.Begin(Live.Num());
		AbsorbCells.SetNumUninitialized(Live.Num(), EAllowShrinking::No);
		CellCardCount.Init(0, Pile.NumCells());
	}

	// 先に全セルの密度を数える。負の値は集計対象外の札を区別する。
	while (AbsorbScan < AbsorbOrder.Size())
	{
		if ((AbsorbScan & 127) == 0 && FPlatformTime::Seconds() >= Deadline) { return; }
		const int32 Rank = AbsorbScan++;
		const int32 I = AbsorbOrder.Index(Rank);
		AbsorbCells[Rank] = INDEX_NONE;
		if (I == INDEX_NONE) { continue; }
		const FJIPLiveCard& C = Live[I];
		int32 CX, CY;
		if (C.bAwake || !Pile.WorldToCell(C.Pos.X, C.Pos.Y, CX, CY)) { continue; }
		const int32 Cell = Pile.CellIndex(CX, CY);
		if (C.Pos.Z - Pile.HeightAt(C.Pos.X, C.Pos.Y) < 25.f)
		{
			++CellCardCount[Cell];
			AbsorbCells[Rank] = Cell;
		}
		else { AbsorbCells[Rank] = -2; }
	}
	const int32 Keep = ShellKeepPerCell;
	const int32 MinKeep = FMath::Max(1, ShellKeepPerCell / 2);
	const float Far2 = AbsorbDistance * AbsorbDistance;
	// 2枚重ねの範囲から十分離れた所の、下に敷いたカード (見えていない) は山に戻す
	const float ReserveFar2 = FMath::Square(ShellDepthRadius + 350.f);
	const float SubSize = Cfg.CellSize / static_cast<float>(ShellSub);
	const bool bCountValid = SubX > 0 && ShellCount.Num() == SubX * SubY;
	TArray<int32>& Remove = FarScratch;
	Remove.Reset();
	auto ReturnCard = [&](int32 Index, int32 Cell)
	{
		Pile.ReturnToCell(Cell, Live[Index].Data, LivePacks.At(Index));
		Remove.Add(Index);
		++AbsorbReturned;
	};
	while (AbsorbRead < AbsorbOrder.Size() && AbsorbReturned < 4000)
	{
		if (Remove.Num() >= 96 || ((AbsorbRead & 63) == 0 && FPlatformTime::Seconds() >= Deadline)) { break; }
		const int32 Rank = AbsorbRead++;
		const int32 I = AbsorbOrder.Index(Rank);
		if (I == INDEX_NONE || AbsorbCells[Rank] == INDEX_NONE) { continue; }
		const FJIPLiveCard& C = Live[I];
		int32 CX, CY;
		if (C.bAwake || C.Data.IsJoker() || !Maintenance.Eligible(C.ShadowId)
			|| !Pile.WorldToCell(C.Pos.X, C.Pos.Y, CX, CY)) { continue; }
		const int32 Cell = Pile.CellIndex(CX, CY);
		// 前フレームや直前の返却で隣のセルの補間も変わる。
		const float PileZ = Pile.HeightAt(C.Pos.X, C.Pos.Y);
		const float DX = C.Pos.X - static_cast<float>(Viewer.X);
		const float DY = C.Pos.Y - static_cast<float>(Viewer.Y);
		if (bCountValid && DebrisHideDepth > 0.f)
		{
			// 瓦礫 (表面より上に積もったカード) のうち、上に何層もかぶさって見えないものは山に戻す
			const float Above = C.Pos.Z - PileZ;
			if (Above > 1.0f && Above < 25.f)
			{
				const int32 DGX = FMath::FloorToInt((C.Pos.X - Cfg.OriginX) / SubSize);
				const int32 DGY = FMath::FloorToInt((C.Pos.Y - Cfg.OriginY) / SubSize);
				if (DGX >= 0 && DGX < SubX && DGY >= 0 && DGY < SubY && ShellCount[DGY * SubX + DGX] >= 3
					&& ShellTop[DGY * SubX + DGX] - Above > DebrisHideDepth)
				{
					ReturnCard(I, Cell);
					++BuriedDebrisTotal;
					continue;
				}
			}
		}
		if (CoverActive() && bHasFocus)
		{
			// カードで覆う範囲 (前方は遠く、背後は近く) の外に出たカードは、山に戻す
			const float DZ = C.Pos.Z - static_cast<float>(Viewer.Z);
			const float R = CoverRadiusAt(DX, DY) + 250.f;
			if (DX * DX + DY * DY + DZ * DZ > R * R)
			{
				ReturnCard(I, Cell);
				continue;
			}
		}
		if (bCountValid && DX * DX + DY * DY > ReserveFar2 && IsReserveCard(C, PileZ))
		{
			const int32 GX = FMath::FloorToInt((C.Pos.X - Cfg.OriginX) / SubSize);
			const int32 GY = FMath::FloorToInt((C.Pos.Y - Cfg.OriginY) / SubSize);
			// 上にまだ別のカードが重なっている (2枚以上で覆われている) ものだけ
			if (GX >= 0 && GX < SubX && GY >= 0 && GY < SubY && ShellCount[GY * SubX + GX] >= 2)
			{
				ReturnCard(I, Cell);
				continue;
			}
		}
		if (DX * DX + DY * DY < Far2) { continue; }
		const bool bLoose = C.Pos.Z - PileZ >= 25.f;
		if (!bLoose && !jip::ShellMaintenance::CanThinCell(CellCardCount[Cell], Keep, MinKeep, Live.Num(), Remove.Num(), LiveBudget)) { continue; }
		if (!bLoose) { --CellCardCount[Cell]; }
		ReturnCard(I, Cell);
	}
	if (JIPPerf::bEnabled && JIPPerf::bIdle) { JIPPerf::Idle.Returned += Remove.Num(); }
	CoverRemovedTotal += Remove.Num();
	RemoveLiveCards(Remove);
	if (AbsorbRead == AbsorbOrder.Size() || AbsorbReturned >= 4000)
	{
		bAbsorbing = false;
		Maintenance.More = AbsorbRead < AbsorbOrder.Size();
	}
}

// ============================================================================
// 山の塊のメッシュ
// ============================================================================
void AJIPCardField::UpdatePileMesh(bool bForceAll)
{
	const jip::PileConfig& Cfg = Pile.Config();
	if (bForceAll)
	{
		PendingChunks.Reset();
		WaitingForCook.Reset();
		ChunkGroup.SetNumUninitialized(ChunksX * ChunksY);
		MeshPoints.SetNumUninitialized(Pile.NumCells());
		for (int32 C = 0; C < Pile.NumCells(); ++C)
		{
			float WX, WY;
			Pile.CellCenter(C, WX, WY);
			MeshPoints[C] = FVector(WX, WY, Pile.SurfaceVertexZ(C));
		}
		for (int32 Y = 0; Y < ChunksY; ++Y)
		{
			for (int32 X = 0; X < ChunksX; ++X)
			{
				BuildChunk(X, Y, true);
			}
		}
		MeshBuiltCount.SetNumUninitialized(Pile.NumCells());
		for (int32 C = 0; C < Pile.NumCells(); ++C) { MeshBuiltCount[C] = Pile.CellCount(C); }
		ShellSeenCount = MeshBuiltCount;
		return;
	}

	Pile.ConsumeDirtyCells(MeshChanges);
	if (MeshChanges.empty()) { return; }
	for (int32 I = 0; I < ChunkGroup.Num(); ++I) { ChunkGroup[I] = I; }
	const int64 Thresh = static_cast<int64>(Cfg.CardsPerCellPerCm * 1.0f);
	auto NeedsUpdate = [Thresh](int64 Now, int64 Built)
	{
		return Now != Built && (Now == 0 || Built == 0 || FMath::Abs(Now - Built) >= Thresh);
	};
	for (int Cell : MeshChanges)
	{
		const int32 CX = Cell % Cfg.CellsX;
		const int32 CY = Cell / Cfg.CellsX;
		// 置けず同じセルに戻しただけでも dirty になる。高さが変わったときだけ補充へ渡す。
		const int64 Now = Pile.CellCount(Cell);
		if (jip::ShellMaintenance::HeightChanged(ShellSeenCount[Cell], Now))
		{
			float MX, MY;
			Pile.CellCenter(Cell, MX, MY);
			MarkShellBlocksAt(MX, MY, Cfg.CellSize);
		}
		// 表面の高さが 1cm も変わっていなければ、メッシュは作り直さない (遠くのカードを山に戻すたびに、何千ものメッシュを作り直して重くなっていた)
		if (!NeedsUpdate(Now, MeshBuiltCount[Cell])) { continue; }
		// 閾値未満の高さが片側の区画だけに混ざらないよう、送る高さをここで確定する。
		MeshBuiltCount[Cell] = Now;
		MeshPoints[Cell].Z = Pile.SurfaceVertexZ(Cell);
		// 境界の頂点は両側で共有し、その法線はさらに1セル先を参照する。
		const int32 X0 = FMath::Max(0, CX - 2) / ChunkCells;
		const int32 Y0 = FMath::Max(0, CY - 2) / ChunkCells;
		const int32 X1 = FMath::Min(Cfg.CellsX - 1, CX + 1) / ChunkCells;
		const int32 Y1 = FMath::Min(Cfg.CellsY - 1, CY + 1) / ChunkCells;
		for (int32 Y = Y0; Y <= Y1; ++Y)
		{
			for (int32 X = X0; X <= X1; ++X)
			{
				const int32 Section = Y * ChunksX + X;
				DirtyChunks.Add(Section);
				// 同じ変更が境界にかかるブロックは一緒に送る。
				const int32 From = ChunkGroup[Section], To = ChunkGroup[Y0 * ChunksX + X0];
				if (From != To)
				{
					for (int32& Group : ChunkGroup) { if (Group == From) { Group = To; } }
				}
			}
		}
	}
	if (JIPPerf::Sample(JIPPerf::Mesh, 10))
	{
		JIPPerf::FComparison ComparePerf;
		int32 Errors = 0;
		for (int32 I = 0; I < Pile.NumCells(); ++I)
		{
			const int64 Built = MeshBuiltCount[I];
			const float Z = Built > 0 ? Cfg.FloorZ + static_cast<float>(Built) / Cfg.CardsPerCellPerCm : Cfg.FloorZ - jip::PileModel::EmptyCellDrop;
			const int64 Current = Pile.CellCount(I);
			if (MeshPoints[I].Z != Z || NeedsUpdate(Current, Built)
				|| (Current == Built && MeshPoints[I].Z != Pile.SurfaceVertexZ(I))) { ++Errors; }
		}
		JIPPerf::Check(JIPPerf::Mesh, Errors);
	}
	if (DirtyChunks.Num() == 0) { return; }
	for (int32 Section : DirtyChunks) { PendingChunks.Add(Section); }
	DirtyChunks.Reset();
	PendingSince = FPlatformTime::Seconds();
	PendingFrames = 0;
	FlushChunks(false);
}

void AJIPCardField::FlushChunks(bool bDrain)
{
	// 遠方は残りの回に均等配分。3フレーム後、50ms経過、次の高さ取得のうち最初のTickで完了。
	const int32 Budget = FMath::DivideAndRoundUp(PendingChunks.Num(), FMath::Max(1, 4 - PendingFrames));
	bDrain |= PendingFrames++ >= 3 || FPlatformTime::Seconds() - PendingSince >= 0.05;
	FVector Viewer = FocusPoint;
	if (const APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		if (const APawn* Pawn = PC->GetPawn()) { Viewer = Pawn->GetActorLocation(); }
	}
	const auto& Cfg = Pile.Config();
	int32 Sent = 0;
	while (!PendingChunks.IsEmpty())
	{
		double Best = TNumericLimits<double>::Max();
		int32 NextGroup = INDEX_NONE;
		for (int32 Section : PendingChunks)
		{
			const int32 X = (Section % ChunksX) * ChunkCells;
			const int32 Y = (Section / ChunksX) * ChunkCells;
			const FVector& Lo = MeshPoints[Pile.CellIndex(X, Y)];
			const FVector& Hi = MeshPoints[Pile.CellIndex(FMath::Min(X + ChunkCells, Cfg.CellsX - 1), FMath::Min(Y + ChunkCells, Cfg.CellsY - 1))];
			const double D2 = FMath::Square(Viewer.X - FMath::Clamp(Viewer.X, Lo.X, Hi.X))
				+ FMath::Square(Viewer.Y - FMath::Clamp(Viewer.Y, Lo.Y, Hi.Y));
			if (NextGroup == INDEX_NONE || D2 < Best) { Best = D2; NextGroup = ChunkGroup[Section]; }
		}
		if (!bDrain && Sent >= Budget && Best > 200.0 * 200.0) { break; }
		for (int32 I = PendingChunks.Num() - 1; I >= 0; --I)
		{
			const int32 Section = PendingChunks[I];
			if (!bDrain && ChunkGroup[Section] != NextGroup) { continue; }
			BuildChunk(Section % ChunksX, Section / ChunksX, false);
			PendingChunks.RemoveAtSwap(I, 1, EAllowShrinking::No);
			++Sent;
		}
	}
}

void AJIPCardField::BuildChunk(int32 ChunkX, int32 ChunkY, bool bCreate)
{
	JIPPerf::FScope Perf(JIPPerf::Chunk);
	const jip::PileConfig& Cfg = Pile.Config();
	const int32 X0 = ChunkX * ChunkCells;
	const int32 Y0 = ChunkY * ChunkCells;
	const int32 X1 = FMath::Min(X0 + ChunkCells, Cfg.CellsX - 1);
	const int32 Y1 = FMath::Min(Y0 + ChunkCells, Cfg.CellsY - 1);
	const int32 NX = X1 - X0 + 1;
	const int32 NY = Y1 - Y0 + 1;
	if (NX < 2 || NY < 2) { return; }

	auto VertexZ = [this, &Cfg](int32 X, int32 Y)
	{
		X = FMath::Clamp(X, 0, Cfg.CellsX - 1);
		Y = FMath::Clamp(Y, 0, Cfg.CellsY - 1);
		// 空のセルは床より少し下に沈めて、床が見えるようにする (カードの当たり判定と同じ値)
		return static_cast<float>(MeshPoints[Pile.CellIndex(X, Y)].Z);
	};

	const int32 Section = ChunkY * ChunksX + ChunkX;
	if (!PileChunks.IsValidIndex(Section)) { return; }
	UProceduralMeshComponent* Comp = PileChunks[Section];
	bCreate |= !Comp;
	auto& Verts = ChunkVertices;
	auto& Normals = ChunkNormals;
	auto& UV0 = ChunkUV;
	Verts.Reset(NX * NY);
	Normals.Reset(NX * NY);
	UV0.Reset(NX * NY);
	for (int32 Y = Y0; Y <= Y1; ++Y)
	{
		for (int32 X = X0; X <= X1; ++X)
		{
			const FVector& Point = MeshPoints[Pile.CellIndex(X, Y)];
			Verts.Add(Point);
			const float DZX = VertexZ(X + 1, Y) - VertexZ(X - 1, Y);
			const float DZY = VertexZ(X, Y + 1) - VertexZ(X, Y - 1);
			Normals.Add(FVector(-DZX, -DZY, 2.f * Cfg.CellSize).GetSafeNormal());
			if (bCreate) { UV0.Add(FVector2D(static_cast<float>(Point.X) / 100.f, static_cast<float>(Point.Y) / 100.f)); }
		}
	}

	if (!Comp)
	{
		Comp = NewObject<UProceduralMeshComponent>(this);
		Comp->bUseAsyncCooking = true;
		Comp->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
		Comp->CastShadow = PileMesh->CastShadow;
		Comp->SetVisibility(PileMesh->IsVisible());
		Comp->SetupAttachment(PileMesh);
		Comp->RegisterComponent();
		PileChunks[Section] = Comp;
	}
	if (bCreate)
	{
		auto& Tris = ChunkTriangles;
		Tris.Reset((NX - 1) * (NY - 1) * 6);
		for (int32 Y = 0; Y < NY - 1; ++Y)
		{
			for (int32 X = 0; X < NX - 1; ++X)
			{
				const int32 V00 = Y * NX + X;
				const int32 V10 = V00 + 1;
				const int32 V01 = V00 + NX;
				const int32 V11 = V01 + 1;
				Tris.Append({ V00, V01, V11, V00, V11, V10 });
			}
		}
		Comp->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, UV0, TArray<FLinearColor>(), TArray<FProcMeshTangent>(), true);
		Comp->SetMaterial(0, PileMaterial);
	}
	else
	{
		// 生成中の頂点更新は、初回の形状が取り付けられると失われる。
		if (Comp->GetBodySetup()->TriMeshGeometries.IsEmpty()) { WaitingForCook.AddUnique(Section); }
		// 空のUV配列なら既存のUVを保持する。衝突と描画は同じ呼び出しで更新。
		JIPPerf::FScope SubmitPerf(JIPPerf::Submit);
		Comp->UpdateMeshSection_LinearColor(0, Verts, Normals, UV0, TArray<FLinearColor>(), TArray<FProcMeshTangent>());
	}
	if (JIPPerf::Sample(JIPPerf::Chunk, 8))
	{
		JIPPerf::FComparison ComparePerf;
		const FProcMeshSection* Data = Comp->GetProcMeshSection(0);
		int32 Errors = 0;
		if (!Data || Data->ProcVertexBuffer.Num() != NX * NY) { ++Errors; }
		else
		{
			for (int32 K = 0; K < NX * NY; ++K)
			{
				const auto& V = Data->ProcVertexBuffer[K];
				if (V.Position != Verts[K] || V.Normal != Normals[K]) { ++Errors; }
			}
		}
		JIPPerf::Check(JIPPerf::Chunk, Errors);
	}
}

// ============================================================================
// ベンチマーク
// ============================================================================
void AJIPCardField::ClearLive()
{
	StillBlocked.Reset();
	RetryOnSleep.Reset();
	Maintenance.RequestSweep();
	for (int32 I = 0; I < Live.Num(); ++I)
	{
		const FJIPLiveCard& C = Live[I];
		int32 CX = 0, CY = 0;
		if (Pile.WorldToCell(C.Pos.X, C.Pos.Y, CX, CY))
		{
			if (JIPPerf::bEnabled && JIPPerf::bIdle) { ++JIPPerf::Idle.Returned; }
			Pile.ReturnToCell(Pile.CellIndex(CX, CY), C.Data, LivePacks.At(I));
		}
	}
	bAbsorbing = false;
	Live.Reset();
	LivePacks = {};
	AwakeList.Reset();
	MovedThisFrame.Reset();
	HighlightedIndex = INDEX_NONE;
	CardInstances->ClearInstances();
	ShadowInstances->ClearInstances();
	ShadowSlots.Reset();
	LiveJokers.Reset();
	PrevSynced.Reset();
	ResetLocalCover();
	bShadowDirty = true;
	InstanceCapacity = 0;
	for (int32& V : GridHead) { V = INDEX_NONE; }
}

int32 AJIPCardField::SpawnSurfaceCards(int32 Count, bool bAwake)
{
	TArray<int32> Cells;
	for (int32 C = 0; C < Pile.NumCells(); ++C)
	{
		if (Pile.CellCount(C) > 0) { Cells.Add(C); }
	}
	if (Cells.Num() == 0) { return 0; }
	TArray<int32> Picks;
	Picks.Reserve(Count);
	for (int32 I = 0; I < Count; ++I)
	{
		Picks.Add(Cells[Random.RandRange(0, Cells.Num() - 1)]);
	}
	return SpawnOnCells(Picks, bAwake);
}

int32 AJIPCardField::SpawnOnCells(const TArray<int32>& Picks, bool bAwake)
{
	const jip::PileConfig& Cfg = Pile.Config();
	// 細かい升目ごとに積み上げて、同じ高さで重ならないようにする (重なるとちらつく)
	TMap<uint64, int32> Stack;
	const float Fine = 5.f;
	const float HT = CollisionHalfThickness;

	TArray<FTransform> Transforms;
	Transforms.Reserve(Picks.Num());
	const int32 FirstIndex = Live.Num();
	auto& Taken = TakeScratch;
	for (int32 Cell : Picks)
	{
		Taken.clear();
		jip::Packages DrawnPacks;
		if (Pile.TakeFromCell(Cell, 1, Taken, &DrawnPacks) == 0) { continue; }
		float X0, Y0;
		Pile.CellCenter(Cell, X0, Y0);
		const float Half = Cfg.CellSize * 0.5f;
		const float X = X0 + Random.FRandRange(-Half, Half);
		const float Y = Y0 + Random.FRandRange(-Half, Half);
		const uint64 Key = (static_cast<uint64>(static_cast<uint32>(FMath::FloorToInt(X / Fine))) << 32) | static_cast<uint64>(static_cast<uint32>(FMath::FloorToInt(Y / Fine)));
		int32& Height = Stack.FindOrAdd(Key);
		const float Z = GetGroundHeight(X, Y) + 0.2f + HT + static_cast<float>(Height) * 2.1f * HT + Random.FRandRange(0.f, 0.08f);
		++Height;

		// 山の斜面に沿わせる
		float NX, NY, NZ;
		Pile.NormalAt(X, Y, NX, NY, NZ);
		const FQuat4f Slope = FQuat4f::FindBetweenNormals(FVector3f(0.f, 0.f, 1.f), FVector3f(NX, NY, NZ));

		FJIPLiveCard C;
		C.Data = Taken[0];
		C.Pos = FVector3f(X, Y, Z);
		C.Rot = Slope * RandomCardRotation(C.Data.FaceUp != 0, 6.f);
		KeepCardAboveGround(C.Pos, C.Rot);
		C.PrevPos = C.Pos;
		C.PrevRot = C.Rot;
		C.bAwake = bAwake;
		if (bAwake)
		{
			C.Vel = FVector3f(Random.FRandRange(-50.f, 50.f), Random.FRandRange(-50.f, 50.f), Random.FRandRange(0.f, 100.f));
		}
		C.ShadowId = ++NextShadowId;
		LivePacks.Append(DrawnPacks, Live.Num());
		Live.Add(C);
		if (C.Data.IsJoker()) { LiveJokers.Add(Live.Num() - 1); }
		GridLink(Live.Num() - 1);
		InvalidateLocal(C.Pos);
		Transforms.Add(MakeInstanceTransform(C));
	}
	if (Transforms.Num() == 0) { return 0; }
	if (JIPPerf::bEnabled && JIPPerf::bIdle) { JIPPerf::Idle.Placed += Transforms.Num(); }

	EnsureInstanceCapacity(FirstIndex + Transforms.Num());
	CardInstances->BatchUpdateInstancesTransforms(FirstIndex, Transforms, Transforms, false, false, true);
	bShadowDirty = true;
	for (int32 I = FirstIndex; I < Live.Num(); ++I)
	{
		SetInstanceCustomData(I);
	}
	if (bAwake) { RebuildAwakeList(); }
	return Transforms.Num();
}

// ============================================================================
// 山の表面を本物のカードで覆う (塊のメッシュが見えないようにする)
// ============================================================================
void AJIPCardField::ForgetAbsorbCard(int32 Index)
{
	const int32 Rank = AbsorbOrder.RankOf(Index);
	if (Rank == INDEX_NONE || Rank >= AbsorbScan) { return; }
	const int32 Cell = AbsorbCells[Rank];
	if (Cell >= 0) { --CellCardCount[Cell]; }
	AbsorbCells[Rank] = INDEX_NONE;
}

void AJIPCardField::RebuildShell()
{
	// 被覆を調べ、どのカードにも覆われていない小区画が無くなるまで敷き詰める
	ComputeShellCoverage();
	const int32 N = FillShellGaps(MAX_int32, true);
	UE_LOG(LogJIP, Log, TEXT("Shell: %d cards spread over the pile surface"), N);
}

void AJIPCardField::MarkShellRegion(const FVector& Center, float Radius, bool bDigging)
{
	// 掘ったり蹴散らしたりした場所は、手を止めてから少し待って埋め直す
	bShellDirty = true;
	MarkShellBlocksAt(static_cast<float>(Center.X), static_cast<float>(Center.Y), Radius + 12.f);
	if (!bDigging) { return; }
	const jip::PileConfig& Cfg = Pile.Config();
	int32 CX = 0, CY = 0;
	if (!Pile.WorldToCell(static_cast<float>(Center.X), static_cast<float>(Center.Y), CX, CY)) { return; }
	const int32 R = FMath::CeilToInt(Radius / Cfg.CellSize);
	const float Now = GetWorld()->GetTimeSeconds();
	if (CellDigTime.Num() != Pile.NumCells()) { CellDigTime.Init(-100.f, Pile.NumCells()); }
	for (int32 Y = FMath::Max(0, CY - R); Y <= FMath::Min(Cfg.CellsY - 1, CY + R); ++Y)
	{
		for (int32 X = FMath::Max(0, CX - R); X <= FMath::Min(Cfg.CellsX - 1, CX + R); ++X)
		{
			CellDigTime[Pile.CellIndex(X, Y)] = Now;
		}
	}
}

void AJIPCardField::UpdateAvalanche()
{
	if (!Pile.HasPendingRelax()) { return; }
	JIPPerf::FScope Perf(JIPPerf::Avalanche);
	auto& Spilled = SpillScratch;
	auto& Lowered = LoweredScratch;
	Spilled.clear();
	Lowered.clear();
	// 1フレームに動かす枚数を抑えて、何フレームかかけて崩れていくようにする
	const int32 Moved = Pile.Relax(6000, 50, Spilled, Lowered);
	if (Moved <= 0) { return; }
	StillBlocked.Reset();
	const jip::PileConfig& Cfg = Pile.Config();

	// 転がり出るカード (本物のカードとして斜面を滑り落ちる)
	for (const jip::SpilledCard& S : Spilled)
	{
		float FX, FY, TX, TY;
		Pile.CellCenter(S.From, FX, FY);
		Pile.CellCenter(S.To, TX, TY);
		const float Half = Cfg.CellSize * 0.5f;
		const float X = FX + Random.FRandRange(-Half, Half);
		const float Y = FY + Random.FRandRange(-Half, Half);
		// 斜面にそって、表面のカードより少し上から滑り出す (斜面に刺さるとちらつく)
		float NX, NY, NZ;
		Pile.NormalAt(X, Y, NX, NY, NZ);
		const FVector3f N(NX, NY, NZ);
		const FVector3f Pos = FVector3f(X, Y, Pile.HeightAt(X, Y)) + N * 3.f;
		const FQuat4f Slope = FQuat4f::FindBetweenNormals(FVector3f(0.f, 0.f, 1.f), N);
		FVector3f Down = FVector3f(TX - FX, TY - FY, 0.f).GetSafeNormal();
		Down = (Down - N * FVector3f::DotProduct(Down, N)).GetSafeNormal();
		const FVector3f Vel = Down * Random.FRandRange(60.f, 160.f) + N * Random.FRandRange(10.f, 40.f);
		const FVector3f Ang = N * Random.FRandRange(-3.f, 3.f);
		AddLiveCard(S.C, Pos, Vel, Slope * RandomCardRotation(S.C.FaceUp != 0, 6.f), Ang, true, S.Contents);
	}

	// 低くなったセルの上で眠っていたカードを起こす (支えを失って滑り落ちる)
	if (Lowered.size() > 0)
	{
		if (LoweredFlags.Num() != Pile.NumCells()) { LoweredFlags.Init(0, Pile.NumCells()); }
		FVector3f Lo, Hi;
		Pile.CellCenter(Lowered.front(), Lo.X, Lo.Y);
		Lo.Z = 0.f;
		Hi = Lo;
		for (int Cell : Lowered)
		{
			LoweredFlags[Cell] = 1;
			float WX, WY;
			Pile.CellCenter(Cell, WX, WY);
			Lo.X = FMath::Min(Lo.X, WX);
			Lo.Y = FMath::Min(Lo.Y, WY);
			Hi.X = FMath::Max(Hi.X, WX);
			Hi.Y = FMath::Max(Hi.Y, WY);
		}
		VisitGridCards(TEXT("UpdateAvalanche"), Lo, Hi, Cfg.CellSize * 0.5f, [&](int32 I, bool bApply)
		{
			const FJIPLiveCard& C = Live[I];
			int32 CX = 0, CY = 0;
			if (C.bAwake || !Pile.WorldToCell(C.Pos.X, C.Pos.Y, CX, CY) || !LoweredFlags[Pile.CellIndex(CX, CY)]) { return EJIPGridHit::None; }
			if (bApply) { WakeCard(I); }
			return EJIPGridHit::Candidate;
		});
		for (int C : Lowered) { LoweredFlags[C] = 0; }
	}
	bShellDirty = true;
}

// ブロックの矩形 (ワールド座標)。プレイヤーとの距離の最小・最大を出す
struct FJIPBlockRect
{
	float X0 = 0.f, X1 = 0.f, Y0 = 0.f, Y1 = 0.f;
	float MinDist(float X, float Y) const
	{
		const float DX = FMath::Max(FMath::Max(X0 - X, X - X1), 0.f);
		const float DY = FMath::Max(FMath::Max(Y0 - Y, Y - Y1), 0.f);
		return FMath::Sqrt(DX * DX + DY * DY);
	}
	float MaxDist(float X, float Y) const
	{
		const float DX = FMath::Max(FMath::Abs(X - X0), FMath::Abs(X - X1));
		const float DY = FMath::Max(FMath::Abs(Y - Y0), FMath::Abs(Y - Y1));
		return FMath::Sqrt(DX * DX + DY * DY);
	}
};

bool AJIPCardField::CoverViewChanged() const
{
	return LastCoverView.X > 1.0e8 || FVector::DistSquared(FocusPoint, LastCoverView) > 40.f * 40.f
		|| (CoverFront != CoverBack && FMath::Abs(FMath::FindDeltaAngleDegrees(FocusYawDeg, LastCoverYaw)) > 6.f);
}

void AJIPCardField::RefillShell()
{
	JIPPerf::FScope Perf(JIPPerf::Refill);
	// 動作中の待ち時間で見送った穴を、静止した状態で一度だけ確認する。
	if (AwakeList.IsEmpty() && RetryOnSleep.Num() > 0)
	{
		for (int32 B : RetryOnSleep) { ShellBlockDirty[B] = 1; }
		RetryOnSleep.Reset();
		bShellDirty = true;
	}
	// 静止中の振り向きも補充の周期で調べる。
	if (!bShellDirty && !bShellAllDirty && !(CoverActive() && bHasFocus && CoverViewChanged())) { LastShellSpawned = 0; return; }
	if (bShellIncremental && !bShellAllDirty && SubX > 0 && ShellTop.Num() == SubX * SubY)
	{
		RefillShellBlocks();
		return;
	}
	bShellAllDirty = false;
	if (ShellBlockDirty.Num() > 0) { FMemory::Memzero(ShellBlockDirty.GetData(), ShellBlockDirty.Num()); }
	RefillShellFull();
	ShellBlockFill.Init(LastShellSpawned >= ShellMaxSpawnPerPass ? 1 : 0, ShellBlockFill.Num());
	if (bHasFocus) { LastCoverView = FocusPoint; LastCoverYaw = FocusYawDeg; }
}

void AJIPCardField::SetCoverRange(float Front, float Back)
{
	const bool bNew = Front < 3600.f || Back < 3600.f;
	if (bNew == bCoverCull && FMath::IsNearlyEqual(Front, CoverFront, 1.f) && FMath::IsNearlyEqual(Back, CoverBack, 1.f)) { return; }
	Maintenance.RequestSweep();
	StillBlocked.Reset();
	bCoverCull = bNew;
	CoverFront = Front;
	CoverBack = Back;
	// 範囲が変わったので、全ブロックを埋め直しの対象にする (広がった分を敷く)
	LastCoverView = FVector(1.0e9);
	if (ShellBlockFill.Num() > 0) { FMemory::Memset(ShellBlockFill.GetData(), 1, ShellBlockFill.Num()); }
	bShellDirty = true;
}

float AJIPCardField::CoverRadiusAt(float Dx, float Dy) const
{
	// 視線の向きとの角度で、前方 (60 度以内) は CoverFront、背後 (120 度以上) は CoverBack、その間はなめらかにつなぐ
	const float H = FMath::Sqrt(Dx * Dx + Dy * Dy);
	const float CosT = H > 1.f ? (Dx * static_cast<float>(FocusForward.X) + Dy * static_cast<float>(FocusForward.Y)) / H : 1.f;
	const float T = FMath::Clamp(0.5f - CosT, 0.f, 1.f);
	const float S = T * T * (3.f - 2.f * T);
	// すぐ近く (3.5m) は、どちらを向いていても必ずカードで覆う
	return FMath::Max(350.f, FMath::Lerp(CoverFront, CoverBack, S) * RangeScale);
}

bool AJIPCardField::CellRequired(int32 Cell) const
{
	if (!CoverActive()) { return true; }
	if (!bHasFocus) { return false; }
	float X = 0.f, Y = 0.f;
	Pile.CellCenter(Cell, X, Y);
	const float Dx = X - static_cast<float>(FocusPoint.X);
	const float Dy = Y - static_cast<float>(FocusPoint.Y);
	const float R = CoverRadiusAt(Dx, Dy);
	if (Dx * Dx + Dy * Dy > R * R) { return false; }
	const float Dz = Pile.CellTopZ(Cell) - static_cast<float>(FocusPoint.Z);
	return Dx * Dx + Dy * Dy + Dz * Dz <= R * R;
}

void AJIPCardField::InitFarMask()
{
	const jip::PileConfig& Cfg = Pile.Config();
	const int32 W = Cfg.CellsX;
	const int32 H = Cfg.CellsY;
	FarMaskData.Init(0, W * H);
	if (!FarMaskTex || FarMaskTex->GetSizeX() != W || FarMaskTex->GetSizeY() != H)
	{
		FarMaskTex = UTexture2D::CreateTransient(W, H, PF_B8G8R8A8);
		if (FarMaskTex)
		{
			FarMaskTex->Filter = TF_Bilinear;
			FarMaskTex->AddressX = TA_Clamp;
			FarMaskTex->AddressY = TA_Clamp;
			FarMaskTex->SRGB = false;
			FarMaskTex->UpdateResource();
		}
	}
	if (PileMID && FarMaskTex)
	{
		PileMID->SetTextureParameterValue(TEXT("FarMask"), FarMaskTex);
		PileMID->SetVectorParameterValue(TEXT("MaskOrigin"), FLinearColor(Cfg.OriginX, Cfg.OriginY, 0.f, 1.f));
		PileMID->SetVectorParameterValue(TEXT("MaskScale"), FLinearColor(1.f / (static_cast<float>(W) * Cfg.CellSize), 1.f / (static_cast<float>(H) * Cfg.CellSize), 0.f, 1.f));
	}
	bFarMaskDirty = true;
	UploadFarMask();
}

void AJIPCardField::UpdateFarMaskForBlock(int32 Block)
{
	// ブロックの各セルで、カードに覆われていない小区画の割合を求める (0 = 全部覆われている、1 = 1枚も無い)
	const jip::PileConfig& Cfg = Pile.Config();
	if (FarMaskData.Num() != Cfg.CellsX * Cfg.CellsY || ShellCount.Num() != SubX * SubY) { return; }
	const int32 BX = Block % ShellBlocksX;
	const int32 BY = Block / ShellBlocksX;
	const int32 CX0 = BX * ShellBlockCells;
	const int32 CY0 = BY * ShellBlockCells;
	for (int32 CY = CY0; CY < FMath::Min(Cfg.CellsY, CY0 + ShellBlockCells); ++CY)
	{
		for (int32 CX = CX0; CX < FMath::Min(Cfg.CellsX, CX0 + ShellBlockCells); ++CX)
		{
			int32 Bare = 0;
			for (int32 SY = 0; SY < ShellSub; ++SY)
			{
				for (int32 SX = 0; SX < ShellSub; ++SX)
				{
					if (ShellCount[(CY * ShellSub + SY) * SubX + CX * ShellSub + SX] == 0) { ++Bare; }
				}
			}
			const uint8 V = static_cast<uint8>((Bare * 255) / (ShellSub * ShellSub));
			uint8& Dst = FarMaskData[CY * Cfg.CellsX + CX];
			if (Dst != V) { Dst = V; bFarMaskDirty = true; }
		}
	}
}

void AJIPCardField::UploadFarMask()
{
	if (!bFarMaskDirty || !FarMaskTex || !FarMaskTex->GetPlatformData() || FarMaskTex->GetPlatformData()->Mips.Num() == 0) { return; }
	bFarMaskDirty = false;
	FTexture2DMipMap& Mip = FarMaskTex->GetPlatformData()->Mips[0];
	uint8* Dst = static_cast<uint8*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
	const int32 N = FMath::Min(FarMaskData.Num(), FarMaskTex->GetSizeX() * FarMaskTex->GetSizeY());
	for (int32 I = 0; I < N; ++I)
	{
		const uint8 V = FarMaskData[I];
		Dst[I * 4 + 0] = V; Dst[I * 4 + 1] = V; Dst[I * 4 + 2] = V; Dst[I * 4 + 3] = 255;
	}
	Mip.BulkData.Unlock();
	FarMaskTex->UpdateResource();
}

void AJIPCardField::EnsureShellBlocks()
{
	const jip::PileConfig& Cfg = Pile.Config();
	ShellBlocksX = FMath::DivideAndRoundUp(Cfg.CellsX, ShellBlockCells);
	ShellBlocksY = FMath::DivideAndRoundUp(Cfg.CellsY, ShellBlockCells);
	if (ShellBlockDirty.Num() != ShellBlocksX * ShellBlocksY)
	{
		ShellBlockDirty.Init(1, ShellBlocksX * ShellBlocksY);
		ShellBlockWork.Init(0, ShellBlocksX * ShellBlocksY);
		ShellBlockFill.Init(1, ShellBlocksX * ShellBlocksY);
		ShellSkipped.Init(0, ShellBlocksX * ShellBlocksY);
	}
}

void AJIPCardField::MarkShellBlocksAt(float X, float Y, float Margin)
{
	const jip::PileConfig& Cfg = Pile.Config();
	if (ShellBlockDirty.Num() == 0) { EnsureShellBlocks(); }
	const float BlockSize = Cfg.CellSize * static_cast<float>(ShellBlockCells);
	const int32 BX0 = FMath::Clamp(FMath::FloorToInt((X - Margin - Cfg.OriginX) / BlockSize), 0, ShellBlocksX - 1);
	const int32 BX1 = FMath::Clamp(FMath::FloorToInt((X + Margin - Cfg.OriginX) / BlockSize), 0, ShellBlocksX - 1);
	const int32 BY0 = FMath::Clamp(FMath::FloorToInt((Y - Margin - Cfg.OriginY) / BlockSize), 0, ShellBlocksY - 1);
	const int32 BY1 = FMath::Clamp(FMath::FloorToInt((Y + Margin - Cfg.OriginY) / BlockSize), 0, ShellBlocksY - 1);
	for (int32 BY = BY0; BY <= BY1; ++BY)
	{
		for (int32 BX = BX0; BX <= BX1; ++BX) { ShellBlockDirty[BY * ShellBlocksX + BX] = 1; }
	}
	bShellDirty = true;
}

void AJIPCardField::ComputeShellBlock(int32 Block, TArray<int32>& OutBuried)
{
	const jip::PileConfig& Cfg = Pile.Config();
	const float S = Cfg.CellSize / static_cast<float>(ShellSub);
	const int32 SubPerBlock = ShellBlockCells * ShellSub;
	const int32 BX = Block % ShellBlocksX;
	const int32 BY = Block / ShellBlocksX;
	const int32 GX0 = BX * SubPerBlock;
	const int32 GX1 = FMath::Min(SubX - 1, GX0 + SubPerBlock - 1);
	const int32 GY0 = BY * SubPerBlock;
	const int32 GY1 = FMath::Min(SubY - 1, GY0 + SubPerBlock - 1);
	if (!LocalCover.IsEmpty())
	{
		for (int32 Y = GY0 / ShellSub; Y <= GY1 / ShellSub; ++Y)
		{
			for (int32 X = GX0 / ShellSub; X <= GX1 / ShellSub; ++X) { LocalCover[Pile.CellIndex(X, Y)].Depth = 0; }
		}
	}
	for (int32 GY = GY0; GY <= GY1; ++GY)
	{
		for (int32 GX = GX0; GX <= GX1; ++GX)
		{
			const int32 Idx = GY * SubX + GX;
			ShellTop[Idx] = NoCover;
			ShellBottom[Idx] = NoBottom;
			ShellCount[Idx] = 0;
		}
	}
	// ブロックにかかるカードを近傍グリッドから集める (カードの大きさの分だけ外側も見る)
	const float Margin = JIPCardMesh::HalfLength + 2.f;
	const float BX0w = Cfg.OriginX + static_cast<float>(GX0) * S;
	const float BX1w = Cfg.OriginX + static_cast<float>(GX1 + 1) * S;
	const float BY0w = Cfg.OriginY + static_cast<float>(GY0) * S;
	const float BY1w = Cfg.OriginY + static_cast<float>(GY1 + 1) * S;
	const int32 CX0 = FMath::Clamp(FMath::FloorToInt((BX0w - Margin - GridOrigin.X) / GridCell), 0, GridX - 1);
	const int32 CX1 = FMath::Clamp(FMath::FloorToInt((BX1w + Margin - GridOrigin.X) / GridCell), 0, GridX - 1);
	const int32 CY0 = FMath::Clamp(FMath::FloorToInt((BY0w - Margin - GridOrigin.Y) / GridCell), 0, GridY - 1);
	const int32 CY1 = FMath::Clamp(FMath::FloorToInt((BY1w + Margin - GridOrigin.Y) / GridCell), 0, GridY - 1);
	for (int32 Y = CY0; Y <= CY1; ++Y)
	{
		for (int32 X = CX0; X <= CX1; ++X)
		{
			for (int32 J = GridHead[Y * GridX + X]; J != INDEX_NONE; J = GridNext[J])
			{
				const FJIPLiveCard& C = Live[J];
				// ほぼ止まっているカードは覆いに数える (全体の被覆計算と同じ条件)
				if (C.bAwake && C.Vel.SizeSquared() > 30.f * 30.f) { continue; }
				const float Above = C.Pos.Z - Pile.HeightAt(C.Pos.X, C.Pos.Y);
				if (Above < ShellFloorLayer - 1.6f && !C.bAwake)
				{
					// 崩れて上に積もった分の下に埋もれた (ブロックの中のカードだけ数える。外側のカードは隣のブロックの担当)
					if (C.Pos.X >= BX0w && C.Pos.X < BX1w && C.Pos.Y >= BY0w && C.Pos.Y < BY1w) { OutBuried.Add(J); }
					continue;
				}
				if (Above < ShellFloorLayer - 0.6f || Above > 20.f) { continue; }
				FJIPShellStamp St;
				if (!MakeShellStamp(C.Pos, C.Rot, St)) { continue; }
				SetStampLayers(St, C.Pos, C.Rot, Above);
				ApplyShellStamp(St, GY0, GY1, GX0, GX1);
			}
		}
	}
}

void AJIPCardField::RefillShellBlocks()
{
	const double T0 = FPlatformTime::Seconds();
	EnsureShellBlocks();
	const int32 NumBlocks = ShellBlocksX * ShellBlocksY;

	// 歩いて新しい場所に来たら、2枚重ねにする範囲のブロックを調べ直す
	if (bHasFocus && FVector::DistSquared2D(FocusPoint, LastShellBlockFocus) > 40.f * 40.f)
	{
		// 範囲の縁 (出入りする帯) にかかるブロックだけ調べ直す。範囲の内側のブロックは変わらない
		const jip::PileConfig& BCfg = Pile.Config();
		const float BlockSize = BCfg.CellSize * static_cast<float>(ShellBlockCells);
		const bool bFirst = LastShellBlockFocus.X > 1.0e8;
		const float Moved = bFirst ? 0.f : static_cast<float>(FVector::Dist2D(FocusPoint, LastShellBlockFocus));
		const float R = ShellDepthRadius;
		const float Band = Moved + JIPCardMesh::HalfLength + 4.f;
		auto BandHit = [&](const FVector& F, const FJIPBlockRect& Rc) -> bool
		{
			const float MinD = Rc.MinDist(static_cast<float>(F.X), static_cast<float>(F.Y));
			const float MaxD = Rc.MaxDist(static_cast<float>(F.X), static_cast<float>(F.Y));
			return bFirst ? (MinD <= R + Band) : (MinD <= R + Band && MaxD >= R - Band);
		};
		for (int32 BY = 0; BY < ShellBlocksY; ++BY)
		{
			for (int32 BX = 0; BX < ShellBlocksX; ++BX)
			{
				FJIPBlockRect Rc;
				Rc.X0 = BCfg.OriginX + static_cast<float>(BX) * BlockSize;
				Rc.X1 = Rc.X0 + BlockSize;
				Rc.Y0 = BCfg.OriginY + static_cast<float>(BY) * BlockSize;
				Rc.Y1 = Rc.Y0 + BlockSize;
				if (BandHit(FocusPoint, Rc) || (!bFirst && BandHit(LastShellBlockFocus, Rc)))
				{
					ShellBlockDirty[BY * ShellBlocksX + BX] = 1;
					bShellDirty = true;
				}
			}
		}
		LastShellBlockFocus = FocusPoint;
	}
	// カードで覆う範囲が変わった (歩いた・向きを変えた) ら、新しく範囲に入ったブロックだけ埋め直す。被覆の計算し直しは要らない
	if (CoverActive() && bHasFocus && CoverViewChanged())
	{
		LastCoverView = FocusPoint;
		LastCoverYaw = FocusYawDeg;
		// 前回飛ばしたセルが1つでも入れば、そのブロックを補充する。
		const auto& Cfg = Pile.Config();
		const float BlockSize = Cfg.CellSize * ShellBlockCells;
		const float MaxRange = FMath::Max(350.f, FMath::Max(CoverFront, CoverBack) * RangeScale);
		const float Limit2 = FMath::Square(MaxRange + BlockSize);
		for (int32 B = 0; B < NumBlocks; ++B)
		{
			uint32 Bits = ShellSkipped[B];
			if (!Bits || ShellBlockDirty[B] || ShellBlockFill[B]) { continue; }
			const int32 BX = B % ShellBlocksX, BY = B / ShellBlocksX;
			const float DX = Cfg.OriginX + (BX + 0.5f) * BlockSize - static_cast<float>(FocusPoint.X);
			const float DY = Cfg.OriginY + (BY + 0.5f) * BlockSize - static_cast<float>(FocusPoint.Y);
			if (DX * DX + DY * DY > Limit2) { continue; }
			while (Bits)
			{
				const int32 Bit = static_cast<int32>(FMath::CountTrailingZeros(Bits));
				const int32 X = BX * ShellBlockCells + Bit % ShellBlockCells;
				const int32 Y = BY * ShellBlockCells + Bit / ShellBlockCells;
				if (CellRequired(Pile.CellIndex(X, Y))) { ShellBlockFill[B] = 1; break; }
				Bits &= Bits - 1;
			}
		}
	}

	// 被覆を計算し直すブロック (BlockList) と、埋めるブロック (ShellBlockWork = 計算し直す + 範囲が広がった)
	BlockList.Reset();
	for (int32 B = 0; B < NumBlocks; ++B)
	{
		if (ShellBlockDirty[B]) { BlockList.Add(B); }
		ShellBlockWork[B] = (ShellBlockDirty[B] || ShellBlockFill[B]) ? 1 : 0;
	}
	bShellDirty = false;
	FMemory::Memzero(ShellBlockDirty.GetData(), ShellBlockDirty.Num());
	FMemory::Memzero(ShellBlockFill.GetData(), ShellBlockFill.Num());

	TSet<int32> BuriedSet;
	{
		FProfScope P(ProfMs[ProfShellCompute]);
		ProfMs[ProfShellBlocks] += static_cast<double>(BlockList.Num());
		if (BlockBuried.Num() < BlockList.Num()) { BlockBuried.SetNum(BlockList.Num()); }
		ParallelFor(BlockList.Num(), [this](int32 K)
		{
			BlockBuried[K].Reset();
			ComputeShellBlock(BlockList[K], BlockBuried[K]);
		});
		for (int32 K = 0; K < BlockList.Num(); ++K)
		{
			for (int32 I : BlockBuried[K]) { BuriedSet.Add(I); }
		}
	}
	// 崩れて上に積もった分の下に埋もれたカードは山に戻す (見えないので)
	if (BuriedSet.Num() > 0)
	{
		TArray<int32> Buried;
		for (int32 I : BuriedSet)
		{
			if (!Live.IsValidIndex(I)) { continue; }
			if (Live[I].Data.IsJoker()) { WakeCard(I); continue; } // ジョーカーは表に押し出す
			int32 CX = 0, CY = 0;
			if (!Pile.WorldToCell(Live[I].Pos.X, Live[I].Pos.Y, CX, CY)) { continue; }
			Pile.ReturnToCell(Pile.CellIndex(CX, CY), Live[I].Data, LivePacks.At(I));
			Buried.Add(I);
		}
		if (Buried.Num() > 0)
		{
			if (JIPPerf::bEnabled && JIPPerf::bIdle) { JIPPerf::Idle.Returned += Buried.Num(); }
			RemoveLiveCards(Buried); // 取り除いた場所のブロックは「変化あり」になる
			TArray<int32> Ignore;
			for (int32 B = 0; B < NumBlocks; ++B)
			{
				if (ShellBlockDirty[B]) { ComputeShellBlock(B, Ignore); ShellBlockWork[B] = 1; ShellBlockDirty[B] = 0; }
			}
		}
	}

	{
		FProfScope P(ProfMs[ProfShellFill]);
		LastShellSpawned = FillShellGaps(ShellMaxSpawnPerFrame, false, true);
	}
	// 1回で出し切れなかったときは、対象のブロックを次回も調べる (被覆は変わっていないので埋め直しだけ)
	if (LastShellSpawned >= ShellMaxSpawnPerFrame)
	{
		for (int32 B = 0; B < NumBlocks; ++B) { if (ShellBlockWork[B]) { ShellBlockFill[B] = 1; } }
		bShellDirty = true;
		bShellBacklog = true;   // 残りは、次のコマですぐ続ける (急に向きを変えても、1 コマに固まらないように)
	}
	// 山のメッシュのマスク: カードで覆っていない所を明るく描くため、触ったブロックの覆い具合を書き直す
	for (int32 B = 0; B < NumBlocks; ++B) { if (ShellBlockWork[B]) { UpdateFarMaskForBlock(B); } }
	UploadFarMask();
	LastShellMs = static_cast<float>((FPlatformTime::Seconds() - T0) * 1000.0);
}

void AJIPCardField::RefillShellFull()
{
	bShellDirty = false;
	const double T0 = FPlatformTime::Seconds();
	ComputeShellCoverage();
	// 崩れて上に積もった分の下に埋もれたカードは山に戻す (見えないので)
	{
		TArray<int32> Buried;
		for (int32 I = 0; I < ShellStamps.Num() && I < Live.Num(); ++I)
		{
			if (!ShellStamps[I].bBuried) { continue; }
			if (Live[I].Data.IsJoker()) { WakeCard(I); continue; } // ジョーカーは表に押し出す
			int32 CX = 0, CY = 0;
			if (!Pile.WorldToCell(Live[I].Pos.X, Live[I].Pos.Y, CX, CY)) { continue; }
			Pile.ReturnToCell(Pile.CellIndex(CX, CY), Live[I].Data, LivePacks.At(I));
			Buried.Add(I);
		}
		if (Buried.Num() > 0)
		{
			if (JIPPerf::bEnabled && JIPPerf::bIdle) { JIPPerf::Idle.Returned += Buried.Num(); }
			RemoveLiveCards(Buried);
			ComputeShellCoverage();
		}
	}
	LastShellSpawned = FillShellGaps(ShellMaxSpawnPerPass, false);
	EnsureShellBlocks();
	for (int32 B = 0; B < ShellBlocksX * ShellBlocksY; ++B) { UpdateFarMaskForBlock(B); }
	UploadFarMask();
	LastShellMs = static_cast<float>((FPlatformTime::Seconds() - T0) * 1000.0);
}

bool AJIPCardField::MakeShellStamp(const FVector3f& Pos, const FQuat4f& Rot, FJIPShellStamp& Out) const
{
	// カードを真上から見た平行四辺形の中にある小区画の中心を「覆われている」とする
	const FVector3f AX = Rot.GetAxisX();
	const FVector3f AY = Rot.GetAxisY();
	const float Det = AX.X * AY.Y - AX.Y * AY.X;
	if (FMath::Abs(Det) < 0.35f) { return false; } // 立っているカードは覆いにならない
	const float HW = JIPCardMesh::HalfWidth * 0.94f;
	const float HL = JIPCardMesh::HalfLength * 0.94f;
	const float ExtX = HW * FMath::Abs(AX.X) + HL * FMath::Abs(AY.X);
	const float ExtY = HW * FMath::Abs(AX.Y) + HL * FMath::Abs(AY.Y);
	const jip::PileConfig& Cfg = Pile.Config();
	const float S = Cfg.CellSize / static_cast<float>(ShellSub);
	Out.X = Pos.X; Out.Y = Pos.Y; Out.Z = Pos.Z;
	Out.AXx = AX.X; Out.AXy = AX.Y; Out.AYx = AY.X; Out.AYy = AY.Y;
	Out.InvDet = 1.f / Det;
	Out.GX0 = FMath::Max(0, FMath::FloorToInt((Pos.X - ExtX - Cfg.OriginX) / S));
	Out.GX1 = FMath::Min(SubX - 1, FMath::FloorToInt((Pos.X + ExtX - Cfg.OriginX) / S));
	Out.GY0 = FMath::Max(0, FMath::FloorToInt((Pos.Y - ExtY - Cfg.OriginY) / S));
	Out.GY1 = FMath::Min(SubY - 1, FMath::FloorToInt((Pos.Y + ExtY - Cfg.OriginY) / S));
	return Out.GX0 <= Out.GX1 && Out.GY0 <= Out.GY1;
}

static bool ShellStampCovers(const FJIPShellStamp& St, float DX, float DY)
{
	const float U = (DX * St.AYy - DY * St.AYx) * St.InvDet;
	const float V = (St.AXx * DY - St.AXy * DX) * St.InvDet;
	return FMath::Abs(U) <= JIPCardMesh::HalfWidth * 0.94f && FMath::Abs(V) <= JIPCardMesh::HalfLength * 0.94f;
}

void AJIPCardField::ApplyShellStamp(const FJIPShellStamp& St, int32 RowMin, int32 RowMax, int32 ColMin, int32 ColMax)
{
	const jip::PileConfig& Cfg = Pile.Config();
	const float S = Cfg.CellSize / static_cast<float>(ShellSub);
	const int32 Y0 = FMath::Max(St.GY0, RowMin);
	const int32 Y1 = FMath::Min(St.GY1, RowMax);
	for (int32 GY = Y0; GY <= Y1; ++GY)
	{
		const float DY = Cfg.OriginY + (static_cast<float>(GY) + 0.5f) * S - St.Y;
		for (int32 GX = FMath::Max(St.GX0, ColMin); GX <= FMath::Min(St.GX1, ColMax); ++GX)
		{
			const float DX = Cfg.OriginX + (static_cast<float>(GX) + 0.5f) * S - St.X;
			if (!ShellStampCovers(St, DX, DY)) { continue; }
			const int32 Idx = GY * SubX + GX;
			ShellTop[Idx] = FMath::Max(ShellTop[Idx], St.ZHigh);
			ShellBottom[Idx] = FMath::Min(ShellBottom[Idx], St.ZLow);
			if (ShellCount[Idx] < 255) { ++ShellCount[Idx]; }
		}
	}
}

void AJIPCardField::SetStampLayers(FJIPShellStamp& St, const FVector3f& Pos, const FQuat4f& Rot, float Above) const
{
	float NX, NY, NZ;
	Pile.NormalAt(Pos.X, Pos.Y, NX, NY, NZ);
	const FVector3f N(NX, NY, NZ);
	// 斜面に対して傾いている分、角が面から離れる距離 (鉛直方向に直す)
	const float Dev = (JIPCardMesh::HalfWidth * FMath::Abs(FVector3f::DotProduct(Rot.GetAxisX(), N))
		+ JIPCardMesh::HalfLength * FMath::Abs(FVector3f::DotProduct(Rot.GetAxisY(), N))) / FMath::Max(NZ, 0.45f);
	St.Z = Above;
	St.ZLow = Above - Dev;
	St.ZHigh = Above + Dev;
}

bool AJIPCardField::StampPlacement(const FVector3f& Pos, const FQuat4f& Rot, int32 GX, int32 GY)
{
	// 次の被覆計算でも残る札だけ採用する。補正後の高さと投影で判定する。
	const float Above = Pos.Z - Pile.HeightAt(Pos.X, Pos.Y);
	FJIPShellStamp St;
	if (Above < ShellFloorLayer - 0.6f || Above > 20.f || !MakeShellStamp(Pos, Rot, St)) { return false; }
	if (GX < St.GX0 || GX > St.GX1 || GY < St.GY0 || GY > St.GY1) { return false; }
	const auto& Cfg = Pile.Config();
	const float S = Cfg.CellSize / static_cast<float>(ShellSub);
	const float DX = Cfg.OriginX + (static_cast<float>(GX) + 0.5f) * S - St.X;
	const float DY = Cfg.OriginY + (static_cast<float>(GY) + 0.5f) * S - St.Y;
	if (!ShellStampCovers(St, DX, DY)) { return false; }
	SetStampLayers(St, Pos, Rot, Above);
	ApplyShellStamp(St, 0, SubY - 1);
	return true;
}

float AJIPCardField::MaxCoverTop(float X, float Y, float Radius) const
{
	const jip::PileConfig& Cfg = Pile.Config();
	const float S = Cfg.CellSize / static_cast<float>(ShellSub);
	const int32 X0 = FMath::Max(0, FMath::FloorToInt((X - Radius - Cfg.OriginX) / S));
	const int32 X1 = FMath::Min(SubX - 1, FMath::FloorToInt((X + Radius - Cfg.OriginX) / S));
	const int32 Y0 = FMath::Max(0, FMath::FloorToInt((Y - Radius - Cfg.OriginY) / S));
	const int32 Y1 = FMath::Min(SubY - 1, FMath::FloorToInt((Y + Radius - Cfg.OriginY) / S));
	float Best = NoCover;
	for (int32 GY = Y0; GY <= Y1; ++GY)
	{
		for (int32 GX = X0; GX <= X1; ++GX)
		{
			Best = FMath::Max(Best, ShellTop[GY * SubX + GX]);
		}
	}
	return Best;
}

void AJIPCardField::FootprintLayers(float X, float Y, const FQuat4f& Rot, float Dilate, float& OutTop, float& OutBottom) const
{
	OutTop = NoCover;
	OutBottom = NoBottom;
	const jip::PileConfig& Cfg = Pile.Config();
	const float S = Cfg.CellSize / static_cast<float>(ShellSub);
	const FVector3f AX = Rot.GetAxisX();
	const FVector3f AY = Rot.GetAxisY();
	const float Det = AX.X * AY.Y - AX.Y * AY.X;
	if (FMath::Abs(Det) < 1e-3f) { return; }
	const float InvDet = 1.f / Det;
	const float HW = JIPCardMesh::HalfWidth + Dilate;
	const float HL = JIPCardMesh::HalfLength + Dilate;
	const float ExtX = HW * FMath::Abs(AX.X) + HL * FMath::Abs(AY.X);
	const float ExtY = HW * FMath::Abs(AX.Y) + HL * FMath::Abs(AY.Y);
	const int32 X0 = FMath::Max(0, FMath::FloorToInt((X - ExtX - Cfg.OriginX) / S));
	const int32 X1 = FMath::Min(SubX - 1, FMath::FloorToInt((X + ExtX - Cfg.OriginX) / S));
	const int32 Y0 = FMath::Max(0, FMath::FloorToInt((Y - ExtY - Cfg.OriginY) / S));
	const int32 Y1 = FMath::Min(SubY - 1, FMath::FloorToInt((Y + ExtY - Cfg.OriginY) / S));
	for (int32 GY = Y0; GY <= Y1; ++GY)
	{
		const float DY = Cfg.OriginY + (static_cast<float>(GY) + 0.5f) * S - Y;
		for (int32 GX = X0; GX <= X1; ++GX)
		{
			const float DX = Cfg.OriginX + (static_cast<float>(GX) + 0.5f) * S - X;
			const float U = (DX * AY.Y - DY * AY.X) * InvDet;
			const float V = (AX.X * DY - AX.Y * DX) * InvDet;
			if (FMath::Abs(U) > HW || FMath::Abs(V) > HL) { continue; }
			const int32 Idx = GY * SubX + GX;
			if (ShellCount[Idx] == 0) { continue; }
			OutTop = FMath::Max(OutTop, ShellTop[Idx]);
			OutBottom = FMath::Min(OutBottom, ShellBottom[Idx]);
		}
	}
}

float AJIPCardField::MinCoverBottom(float X, float Y, float Radius) const
{
	const jip::PileConfig& Cfg = Pile.Config();
	const float S = Cfg.CellSize / static_cast<float>(ShellSub);
	const int32 X0 = FMath::Max(0, FMath::FloorToInt((X - Radius - Cfg.OriginX) / S));
	const int32 X1 = FMath::Min(SubX - 1, FMath::FloorToInt((X + Radius - Cfg.OriginX) / S));
	const int32 Y0 = FMath::Max(0, FMath::FloorToInt((Y - Radius - Cfg.OriginY) / S));
	const int32 Y1 = FMath::Min(SubY - 1, FMath::FloorToInt((Y + Radius - Cfg.OriginY) / S));
	float Best = NoBottom;
	for (int32 GY = Y0; GY <= Y1; ++GY)
	{
		for (int32 GX = X0; GX <= X1; ++GX)
		{
			Best = FMath::Min(Best, ShellBottom[GY * SubX + GX]);
		}
	}
	return Best;
}

void AJIPCardField::ComputeShellCoverage()
{
	const jip::PileConfig& Cfg = Pile.Config();
	SubX = Cfg.CellsX * ShellSub;
	SubY = Cfg.CellsY * ShellSub;
	ShellTop.Init(NoCover, SubX * SubY);
	ShellBottom.Init(NoBottom, SubX * SubY);
	ShellCount.Init(0, SubX * SubY);
	ResetLocalCover();

	// 1) 眠っている表面近くのカードを、真上から見た形に変換 (並列)
	const int32 N = Live.Num();
	ShellStamps.SetNumUninitialized(N, EAllowShrinking::No);
	ParallelFor(TEXT("JIPShellStamp"), N, 2048, [this](int32 I)
	{
		const FJIPLiveCard& C = Live[I];
		FJIPShellStamp& St = ShellStamps[I];
		St.GX0 = 0; St.GX1 = -1; St.bBuried = false;
		// ほぼ止まっているカードは覆いに数える
		if (C.bAwake && C.Vel.SizeSquared() > 30.f * 30.f) { return; }
		const float Above = C.Pos.Z - Pile.HeightAt(C.Pos.X, C.Pos.Y);
		// 下に足したカードは ShellFloorLayer (-3.4cm) まであるので、それより下だけを埋もれたとみなす
		if (Above < ShellFloorLayer - 1.6f && !C.bAwake) { St.bBuried = true; return; }
		if (Above < ShellFloorLayer - 0.6f || Above > 20.f) { St.GX1 = -1; return; }
		if (!MakeShellStamp(C.Pos, C.Rot, St)) { St.GX0 = 0; St.GX1 = -1; return; }
		SetStampLayers(St, C.Pos, C.Rot, Above); // 被覆には「表面からの高さ (層)」を記録する
	});

	// 2) 小区画を横帯に分け、帯ごとに並列で書き込む (同じ場所に同時に書かない)
	const int32 Bands = 64;
	const int32 RowsPerBand = FMath::DivideAndRoundUp(SubY, Bands);
	ParallelFor(TEXT("JIPShellApply"), Bands, 1, [this, RowsPerBand, N](int32 B)
	{
		const int32 R0 = B * RowsPerBand;
		const int32 R1 = FMath::Min(SubY - 1, R0 + RowsPerBand - 1);
		if (R0 > R1) { return; }
		for (int32 I = 0; I < N; ++I)
		{
			const FJIPShellStamp& St = ShellStamps[I];
			if (St.GX1 < St.GX0 || St.GY1 < R0 || St.GY0 > R1) { continue; }
			ApplyShellStamp(St, R0, R1);
		}
	});
}

int32 AJIPCardField::ShellSourceCell(int32 GX, int32 GY) const
{
	const jip::PileConfig& Cfg = Pile.Config();
	const int32 CX = GX / ShellSub;
	const int32 CY = GY / ShellSub;
	const int32 Own = Pile.CellIndex(CX, CY);
	if (Pile.CellCount(Own) > 0) { return Own; }
	// 空のセル: 塊のメッシュがこの小区画で床より上に出ているか
	const float S = Cfg.CellSize / static_cast<float>(ShellSub);
	const float WX = Cfg.OriginX + (static_cast<float>(GX) + 0.5f) * S;
	const float WY = Cfg.OriginY + (static_cast<float>(GY) + 0.5f) * S;
	if (Pile.HeightAt(WX, WY) <= Cfg.FloorZ + 0.25f) { return INDEX_NONE; }
	// 一番カードの多い隣のセルから取る
	int32 Best = INDEX_NONE;
	int32 BestCount = 0;
	for (int32 Y = FMath::Max(0, CY - 1); Y <= FMath::Min(Cfg.CellsY - 1, CY + 1); ++Y)
	{
		for (int32 X = FMath::Max(0, CX - 1); X <= FMath::Min(Cfg.CellsX - 1, CX + 1); ++X)
		{
			const int32 N = Pile.CellIndex(X, Y);
			const int32 Count = static_cast<int32>(FMath::Min<int64>(Pile.CellCount(N), MAX_int32));
			if (Count > BestCount) { BestCount = Count; Best = N; }
		}
	}
	return Best;
}

int32 AJIPCardField::FillShellGaps(int32 MaxSpawn, bool bIgnoreDigTime, bool bBlocksOnly)
{
	if (SubX <= 0 || ShellTop.Num() != SubX * SubY) { return 0; }
	const jip::PileConfig& Cfg = Pile.Config();
	const float Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;

	// 覆われていない小区画を集める
	TArray<int32>& Gaps = RefillGaps;
	Gaps.Reset();
	auto CollectGaps = [&](int32 Cell, int32 CellBlock)
	{
		if (!CellRequired(Cell))
		{
			static_assert(ShellBlockCells * ShellBlockCells <= 32);
			const int32 Col = (Cell % Cfg.CellsX) % ShellBlockCells;
			const int32 Row = (Cell / Cfg.CellsX) % ShellBlockCells;
			ShellSkipped[CellBlock] |= 1u << (Row * ShellBlockCells + Col);
			return;
		}
		if (Pile.CellCount(Cell) <= 0)
		{
			// 空のセルでも、隣の山の斜面がはみ出している小区画は埋める
			const int32 ECX = Cell % Cfg.CellsX;
			const int32 ECY = Cell / Cfg.CellsX;
			for (int32 SY = 0; SY < ShellSub; ++SY)
			{
				for (int32 SX = 0; SX < ShellSub; ++SX)
				{
					const int32 GX = ECX * ShellSub + SX;
					const int32 GY = ECY * ShellSub + SY;
					const int32 Idx = GY * SubX + GX;
					if (ShellCount[Idx] < 1 && ShellSourceCell(GX, GY) != INDEX_NONE) { Gaps.Add(Idx); }
				}
			}
			return;
		}
		// 掘っている最中の手の下だけは、手元で埋める (FillShellLocal) ので全体の補充では触らない
		if (!bIgnoreDigTime && CellDigTime.IsValidIndex(Cell) && Now - CellDigTime[Cell] < 0.12f) { bShellDirty = true; if (bBlocksOnly) { ShellBlockDirty[CellBlock] = 1; } return; }
		const int32 CX = Cell % Cfg.CellsX;
		const int32 CY = Cell / Cfg.CellsX;
		float WX, WY;
		Pile.CellCenter(Cell, WX, WY);
		// プレイヤーの近くは2枚重ねまで
		const int32 Need = InDepthZone(WX, WY) ? FMath::Clamp(ShellDepthNear, 1, 255) : 1;
		for (int32 SY = 0; SY < ShellSub; ++SY)
		{
			for (int32 SX = 0; SX < ShellSub; ++SX)
			{
				const int32 Idx = (CY * ShellSub + SY) * SubX + (CX * ShellSub + SX);
				if (ShellCount[Idx] < Need) { Gaps.Add(Idx); }
			}
		}
	};
	if (bBlocksOnly)
	{
		// 混ぜる前の順を全走査とそろえるため、対象ブロックを横一行ずつたどる
		TArray<int32, TInlineAllocator<64>> Columns;
		for (int32 BY = 0; BY < ShellBlocksY; ++BY)
		{
			Columns.Reset();
			for (int32 BX = 0; BX < ShellBlocksX; ++BX)
			{
				const int32 B = BY * ShellBlocksX + BX;
				if (ShellBlockWork[B]) { Columns.Add(BX); ShellSkipped[B] = 0; }
			}
			if (Columns.IsEmpty()) { continue; }
			const int32 EndY = FMath::Min((BY + 1) * ShellBlockCells, Cfg.CellsY);
			for (int32 Y = BY * ShellBlockCells; Y < EndY; ++Y)
			{
				for (int32 BX : Columns)
				{
					const int32 EndX = FMath::Min((BX + 1) * ShellBlockCells, Cfg.CellsX);
					for (int32 X = BX * ShellBlockCells; X < EndX; ++X)
					{
						CollectGaps(Pile.CellIndex(X, Y), BY * ShellBlocksX + BX);
					}
				}
			}
		}
	}
	else
	{
		ShellSkipped.Init(0, ShellBlocksX * ShellBlocksY);
		for (int32 Cell = 0; Cell < Pile.NumCells(); ++Cell)
		{
			const int32 BX = (Cell % Cfg.CellsX) / ShellBlockCells;
			const int32 BY = (Cell / Cfg.CellsX) / ShellBlockCells;
			CollectGaps(Cell, BY * ShellBlocksX + BX);
		}
	}
	return PlaceShellCards(Gaps, MaxSpawn, true);
}

void AJIPCardField::ResetLocalCover()
{
	LocalCover.Reset();
	LocalHeights.Reset();
}

void AJIPCardField::InvalidateLocal(const FVector3f& Pos)
{
	if (LocalCover.IsEmpty()) { return; }
	const auto& Cfg = Pile.Config();
	// カードの対角の半分より広く取る。
	const int32 X0 = FMath::Max(0, FMath::FloorToInt((Pos.X - 8.f - Cfg.OriginX) / Cfg.CellSize));
	const int32 X1 = FMath::Min(Cfg.CellsX - 1, FMath::FloorToInt((Pos.X + 8.f - Cfg.OriginX) / Cfg.CellSize));
	const int32 Y0 = FMath::Max(0, FMath::FloorToInt((Pos.Y - 8.f - Cfg.OriginY) / Cfg.CellSize));
	const int32 Y1 = FMath::Min(Cfg.CellsY - 1, FMath::FloorToInt((Pos.Y + 8.f - Cfg.OriginY) / Cfg.CellSize));
	for (int32 Y = Y0; Y <= Y1; ++Y)
	{
		for (int32 X = X0; X <= X1; ++X) { LocalCover[Pile.CellIndex(X, Y)].Depth = 0; }
	}
}

void AJIPCardField::FillShellLocal(const FVector& Center, float Radius, bool bDepth)
{
	JIPPerf::FScope Perf(JIPPerf::Local);
	if (SubX <= 0 || ShellTop.Num() != SubX * SubY) { return; }
	FProfScope Prof(ProfMs[ProfFillLocal]);
	const jip::PileConfig& Cfg = Pile.Config();
	const float S = Cfg.CellSize / static_cast<float>(ShellSub);
	const float CXw = static_cast<float>(Center.X);
	const float CYw = static_cast<float>(Center.Y);
	const int32 X0 = FMath::Max(0, FMath::FloorToInt((CXw - Radius - Cfg.OriginX) / S));
	const int32 X1 = FMath::Min(SubX - 1, FMath::FloorToInt((CXw + Radius - Cfg.OriginX) / S));
	const int32 Y0 = FMath::Max(0, FMath::FloorToInt((CYw - Radius - Cfg.OriginY) / S));
	const int32 Y1 = FMath::Min(SubY - 1, FMath::FloorToInt((CYw + Radius - Cfg.OriginY) / S));
	if (X0 > X1 || Y0 > Y1) { return; }

	const float Margin = Radius + JIPCardMesh::HalfLength + 1.f;
	auto Recompute = [&](int32 RX0, int32 RY0, int32 RX1, int32 RY1)
	{
		// この範囲だけ被覆を調べ直す
		for (int32 GY = RY0; GY <= RY1; ++GY)
		{
			for (int32 GX = RX0; GX <= RX1; ++GX)
			{
				const int32 Idx = GY * SubX + GX;
				ShellTop[Idx] = NoCover;
				ShellBottom[Idx] = NoBottom;
				ShellCount[Idx] = 0;
			}
		}
		auto Consider = [&](const FJIPLiveCard& C)
		{
			if (FMath::Abs(C.Pos.X - CXw) > Margin || FMath::Abs(C.Pos.Y - CYw) > Margin) { return; }
			if (C.bAwake && C.Vel.SizeSquared() > 30.f * 30.f) { return; }
			const float Above = C.Pos.Z - Pile.HeightAt(C.Pos.X, C.Pos.Y);
			if (Above < ShellFloorLayer - 0.6f || Above > 20.f) { return; }
			FJIPShellStamp St;
			if (MakeShellStamp(C.Pos, C.Rot, St)) { SetStampLayers(St, C.Pos, C.Rot, Above); ApplyShellStamp(St, RY0, RY1, RX0, RX1); } // 範囲外の枚数を二重に数えない
		};
		if (GridHead.Num() > 0)
		{
			// 近傍グリッドから、手元のセルだけを引く (毎フレーム全カードを走査しない)
			int32 GX0 = FMath::Clamp(FMath::FloorToInt((CXw - Margin - GridOrigin.X) / GridCell), 0, GridX - 1);
			int32 GX1 = FMath::Clamp(FMath::FloorToInt((CXw + Margin - GridOrigin.X) / GridCell), 0, GridX - 1);
			int32 GY0 = FMath::Clamp(FMath::FloorToInt((CYw - Margin - GridOrigin.Y) / GridCell), 0, GridY - 1);
			int32 GY1 = FMath::Clamp(FMath::FloorToInt((CYw + Margin - GridOrigin.Y) / GridCell), 0, GridY - 1);
			if (RX0 != X0 || RX1 != X1 || RY0 != Y0 || RY1 != Y1)
			{
				const int32 First = GridIndexOf(FVector3f(Cfg.OriginX + RX0 * S - 8.f, Cfg.OriginY + RY0 * S - 8.f, 0.f));
				const int32 Last = GridIndexOf(FVector3f(Cfg.OriginX + (RX1 + 1) * S + 8.f, Cfg.OriginY + (RY1 + 1) * S + 8.f, 0.f));
				GX0 = FMath::Max(GX0, First % GridX);
				GY0 = FMath::Max(GY0, First / GridX);
				GX1 = FMath::Min(GX1, Last % GridX);
				GY1 = FMath::Min(GY1, Last / GridX);
			}
			for (int32 GY = GY0; GY <= GY1; ++GY)
			{
				for (int32 GX = GX0; GX <= GX1; ++GX)
				{
					for (int32 J = GridHead[GY * GridX + GX]; J != INDEX_NONE; J = GridNext[J]) { Consider(Live[J]); }
				}
			}
		}
		else
		{
			for (const FJIPLiveCard& C : Live) { Consider(C); }
		}
	};

	const int32 Left = X0 / ShellSub, Right = X1 / ShellSub;
	const int32 Top = Y0 / ShellSub, Bottom = Y1 / ShellSub;
	// 深さの範囲から完全に離れているときは、薄い区画を列挙しない。
	const float Reach = FMath::Abs(ShellDepthRadius) + Radius + S;
	const bool bMayNeedDepth = bDepth && bHasFocus && FMath::Abs(CXw - static_cast<float>(FocusPoint.X)) <= Reach
		&& FMath::Abs(CYw - static_cast<float>(FocusPoint.Y)) <= Reach;
	const int32 Depth = bMayNeedDepth ? FMath::Clamp(ShellDepthNear, 1, 255) : 1;
	if (LocalCover.IsEmpty())
	{
		LocalCover.SetNum(Pile.NumCells());
		LocalHeights.Init(-1, Pile.NumCells());
	}

	// 高さ・法線はセル中心間の補間。崩れ先や空セルの供給元も含めて調べる。
	const int32 Halo = FMath::CeilToInt(0.5f + 8.f / Cfg.CellSize);
	for (int32 Y = FMath::Max(0, Top - Halo); Y <= FMath::Min(Cfg.CellsY - 1, Bottom + Halo); ++Y)
	{
		for (int32 X = FMath::Max(0, Left - Halo); X <= FMath::Min(Cfg.CellsX - 1, Right + Halo); ++X)
		{
			const int32 Cell = Pile.CellIndex(X, Y);
			const int64 N = Pile.CellCount(Cell);
			if (LocalHeights[Cell] == N) { continue; }
			LocalHeights[Cell] = N;
			for (int32 J = FMath::Max(0, Y - Halo); J <= FMath::Min(Cfg.CellsY - 1, Y + Halo); ++J)
			{
				for (int32 I = FMath::Max(0, X - Halo); I <= FMath::Min(Cfg.CellsX - 1, X + Halo); ++I)
				{
					LocalCover[Pile.CellIndex(I, J)].Depth = 0;
				}
			}
		}
	}

	// 端は範囲で切られるので、同じ照準のときだけ共有する。
	int32 Dirty = 0;
	for (int32 Y = Top; Y <= Bottom; ++Y)
	{
		for (int32 X = Left; X <= Right; ++X)
		{
			FLocalCover& Entry = LocalCover[Pile.CellIndex(X, Y)];
			const bool bInner = X > Left && X < Right && Y > Top && Y < Bottom && S >= 3.f;
			const float Key = bInner ? -1.f : Radius;
			if (Entry.Depth != Depth || Entry.RadiusKey != Key || (!bInner && (Entry.X != CXw || Entry.Y != CYw)))
			{
				Entry = { 0, 0, CXw, CYw, Key, 0 };
				++Dirty;
			}
		}
	}
	const bool bFull = Dirty * 2 >= (Right - Left + 1) * (Bottom - Top + 1);
	if (bFull) { Recompute(X0, Y0, X1, Y1); }
	LocalGaps.Reset();
	static_assert(ShellSub * ShellSub <= 64);
	for (int32 Y = Top; Y <= Bottom; ++Y)
	{
		const int32 FirstRow = FMath::Max(Y0, Y * ShellSub);
		const int32 LastRow = FMath::Min(Y1, (Y + 1) * ShellSub - 1);
		for (int32 X = Left; X <= Right; )
		{
			if (LocalCover[Pile.CellIndex(X, Y)].Depth != 0) { ++X; continue; }
			const int32 FirstCol = FMath::Max(X0, X * ShellSub);
			do { ++X; } while (X <= Right && LocalCover[Pile.CellIndex(X, Y)].Depth == 0);
			const int32 LastCol = FMath::Min(X1, X * ShellSub - 1);
			if (!bFull) { Recompute(FirstCol, FirstRow, LastCol, LastRow); }
			for (int32 GY = FirstRow; GY <= LastRow; ++GY)
			{
				for (int32 GX = FirstCol; GX <= LastCol; ++GX)
				{
					FLocalCover& Entry = LocalCover[Pile.CellIndex(GX / ShellSub, Y)];
					Entry.Depth = Depth;
					const int32 Have = ShellCount[GY * SubX + GX];
					if (Have >= Depth || ShellSourceCell(GX, GY) == INDEX_NONE) { continue; }
					const uint64 Bit = uint64(1) << ((GY % ShellSub) * ShellSub + GX % ShellSub);
					if (Have == 0) { Entry.Bare |= Bit; } else { Entry.Thin |= Bit; }
				}
			}
		}
		// 視点は動くので薄い場所だけ深さを再判定。乱数に渡す順は行優先。
		for (int32 GY = FirstRow; GY <= LastRow; ++GY)
		{
			const int32 Shift = (GY % ShellSub) * ShellSub;
			constexpr uint64 RowMask = (uint64(1) << ShellSub) - 1;
			for (int32 X = Left; X <= Right; ++X)
			{
				const FLocalCover& Entry = LocalCover[Pile.CellIndex(X, Y)];
				uint64 Bits = ((Entry.Bare | Entry.Thin) >> Shift) & RowMask;
				while (Bits)
				{
					const int32 Col = static_cast<int32>(FMath::CountTrailingZeros64(Bits));
					Bits &= Bits - 1;
					const int32 GX = X * ShellSub + Col;
					if ((Entry.Bare & (uint64(1) << (Shift + Col))) ||
						InDepthZone(Cfg.OriginX + (static_cast<float>(GX) + 0.5f) * S, Cfg.OriginY + (static_cast<float>(GY) + 0.5f) * S))
					{
						LocalGaps.Add(GY * SubX + GX);
					}
				}
			}
		}
	}

	if (JIPPerf::Sample(JIPPerf::Local, 60))
	{
		JIPPerf::FComparison ComparePerf;
		TArray<float> Tops, Bottoms;
		TArray<uint8> Counts;
		for (int32 Y = Y0; Y <= Y1; ++Y)
		{
			const int32 Start = Y * SubX + X0;
			Tops.Append(ShellTop.GetData() + Start, X1 - X0 + 1);
			Bottoms.Append(ShellBottom.GetData() + Start, X1 - X0 + 1);
			Counts.Append(ShellCount.GetData() + Start, X1 - X0 + 1);
		}
		Recompute(X0, Y0, X1, Y1);
		int32 Errors = 0;
		TArray<int32> Gaps;
		for (int32 GY = Y0; GY <= Y1; ++GY)
		{
			for (int32 GX = X0; GX <= X1; ++GX)
			{
				const int32 Idx = GY * SubX + GX;
				const int32 K = (GY - Y0) * (X1 - X0 + 1) + GX - X0;
				if (Tops[K] != ShellTop[Idx] || Bottoms[K] != ShellBottom[Idx] || Counts[K] != ShellCount[Idx]) { ++Errors; }
				int32 Need = 1;
				if (bDepth)
				{
					const float WX = Cfg.OriginX + (static_cast<float>(GX) + 0.5f) * S;
					const float WY = Cfg.OriginY + (static_cast<float>(GY) + 0.5f) * S;
					if (InDepthZone(WX, WY)) { Need = FMath::Clamp(ShellDepthNear, 1, 255); }
				}
				if (ShellCount[Idx] >= Need) { continue; }
				if (ShellSourceCell(GX, GY) == INDEX_NONE) { continue; }
				Gaps.Add(Idx);
			}
		}
		if (LocalGaps != Gaps) { ++Errors; }
		JIPPerf::Check(JIPPerf::Local, Errors);
		if (Errors) { LocalGaps = MoveTemp(Gaps); ResetLocalCover(); }
	}
	PlaceShellCards(LocalGaps, 400, bDepth);
}

float AJIPCardField::ShellClearance(const FVector3f& Pos, const FQuat4f& Rot, bool bUnder, float* Spacing) const
{
	if (Spacing) { *Spacing = 0.f; }
	if (GridHead.Num() == 0) { return 0.f; }
	const float HW = JIPCardMesh::HalfWidth;
	const float HL = JIPCardMesh::HalfLength;
	const float Clear = 2.f * CollisionHalfThickness;
	FVector3f N = Rot.GetAxisZ();
	if (N.Z < 0.f) { N = -N; }
	const FVector3f IX = Rot.GetAxisX();
	const FVector3f IY = Rot.GetAxisY();
	float Move = 0.f; // 上へ (+) / 下へ (-)
	const FCardContactRange Range(Pos, Rot, CollisionHalfThickness, GridOrigin, GridCell, GridX, GridY);
	for (int32 Y = Range.Y0; Y <= Range.Y1; ++Y)
	{
		for (int32 X = Range.X0; X <= Range.X1; ++X)
		{
			for (int32 J = GridHead[Y * GridX + X]; J != INDEX_NONE; J = GridNext[J])
			{
				const FJIPLiveCard& O = Live[J];
				if (O.bAwake) { continue; }
				const FVector3f D = Pos - O.Pos;
				if (Range.TooFar(D)) { continue; }
				FVector3f NJ = O.Rot.GetAxisZ();
				if (NJ.Z < 0.f) { NJ = -NJ; }
				const float Alignment = FVector3f::DotProduct(N, NJ);
				if (NJ.Z < 0.3f || Alignment < 0.8f) { continue; }
				const FVector3f OX = O.Rot.GetAxisX();
				const FVector3f OY = O.Rot.GetAxisY();
				const float Dz = FVector3f::DotProduct(D, NJ);
				const float Ext = HW * FMath::Abs(FVector3f::DotProduct(IX, NJ)) + HL * FMath::Abs(FVector3f::DotProduct(IY, NJ));
				// どちらかの面で厚みの分だけ離れていれば補正しない。
				const bool bCorners = Spacing && N.Z >= 0.35f && Alignment >= 0.85f;
				float CornerMove = 0.f, CornerGap = 0.f;
				if (bCorners)
				{
					const float OtherExt = HW * FMath::Abs(FVector3f::DotProduct(OX, N)) + HL * FMath::Abs(FVector3f::DotProduct(OY, N));
					CornerMove = jip::CornerClearance(Dz, FVector3f::DotProduct(D, N), Ext + Clear, OtherExt + Clear, NJ.Z, N.Z, bUnder, &CornerGap);
					if (CornerMove == 0.f && CornerGap == 0.f) { continue; }
				}
				else if (FMath::Abs(Dz) >= Ext + Clear) { continue; }
				// 平面の中で重ならない相手も除く (分離軸)
				{
					auto Apart = [&](const FVector3f& Ax)
					{
						const float Dist = FMath::Abs(FVector3f::DotProduct(D, Ax));
						const float RI = HW * FMath::Abs(FVector3f::DotProduct(IX, Ax)) + HL * FMath::Abs(FVector3f::DotProduct(IY, Ax));
						const float RO = HW * FMath::Abs(FVector3f::DotProduct(OX, Ax)) + HL * FMath::Abs(FVector3f::DotProduct(OY, Ax));
						return Dist >= RI + RO;
					};
					if (Apart(OX) || Apart(OY) || Apart(IX) || Apart(IY)) { continue; }
				}
				if (bCorners)
				{
					// 中点が両面に載る組と、ほぼ同じ平面にある組は四隅で離す。
					auto AtMiddle = [&](const FVector3f& AxisX, const FVector3f& AxisY, const FVector3f& Normal)
					{
						const FVector3f V(D.X, D.Y, -(Normal.X * D.X + Normal.Y * D.Y) / Normal.Z);
						return FMath::Abs(FVector3f::DotProduct(V, AxisX)) <= 2.f * HW
							&& FMath::Abs(FVector3f::DotProduct(V, AxisY)) <= 2.f * HL;
					};
					const bool bSamePlane = Alignment >= 0.97f
						&& FMath::Min(FMath::Abs(Dz), FMath::Abs(FVector3f::DotProduct(D, N))) < 0.2f;
					if (bSamePlane || (AtMiddle(IX, IY, N) && AtMiddle(OX, OY, NJ)))
					{
						Move = bUnder ? FMath::Min(Move, CornerMove) : FMath::Max(Move, CornerMove);
						*Spacing = bUnder ? FMath::Min(*Spacing, CornerGap) : FMath::Max(*Spacing, CornerGap);
						continue;
					}
					if (CornerMove == 0.f) { continue; }
				}
				// 重なっている所だけで、このカードが相手の面からどれだけ上 (+) / 下 (-) にあるかを調べる
				// (このカードの上の点を相手の面に、相手の上の点をこのカードの面に、5x5 ずつ当てる)
				float Lo = 1.0e9f, Hi = -1.0e9f;
				for (int32 SY = 0; SY < 5; ++SY)
				{
					const float V = HL * (static_cast<float>(SY) * 0.5f - 1.f);
					for (int32 SX = 0; SX < 5; ++SX)
					{
						const float U = HW * (static_cast<float>(SX) * 0.5f - 1.f);
						{
							const FVector3f L = D + IX * U + IY * V; // このカードの点 (相手の中心から)
							if (FMath::Abs(FVector3f::DotProduct(L, OX)) <= HW && FMath::Abs(FVector3f::DotProduct(L, OY)) <= HL)
							{
								const float H = FVector3f::DotProduct(L, NJ);
								Lo = FMath::Min(Lo, H); Hi = FMath::Max(Hi, H);
							}
						}
						{
							const FVector3f L = OX * U + OY * V - D; // 相手の点 (このカードの中心から)
							if (FMath::Abs(FVector3f::DotProduct(L, IX)) <= HW && FMath::Abs(FVector3f::DotProduct(L, IY)) <= HL)
							{
								const float H = -FVector3f::DotProduct(L, N);
								Lo = FMath::Min(Lo, H); Hi = FMath::Max(Hi, H);
							}
						}
					}
				}
				if (Lo > Hi) { continue; } // 重なっていない
				if (bUnder)
				{
					// 相手がこのカードよりはっきり下にある (もう下に重なっている) なら関係ない
					if (Lo >= Clear) { continue; }
					if (Hi > -Clear) { Move = FMath::Min(Move, -(Hi + Clear) / NJ.Z); }
				}
				else
				{
					if (Hi <= -Clear) { continue; } // 相手が上に乗っている
					if (Lo < Clear) { Move = FMath::Max(Move, (Clear - Lo) / NJ.Z); }
				}
			}
		}
	}
	return Move;
}

int32 AJIPCardField::PlaceShellCards(TArray<int32>& Gaps, int32 MaxSpawn, bool bDepth)
{
	JIPPerf::FScope Perf(JIPPerf::Place);
	if (JIPPerf::bEnabled && JIPPerf::bIdle) { ++JIPPerf::Idle.Passes; }
	if (Gaps.Num() == 0) { return 0; }
	const jip::PileConfig& Cfg = Pile.Config();
	const float S = Cfg.CellSize / static_cast<float>(ShellSub);
	const float HT = CollisionHalfThickness;
	// 順番に敷くと模様が揃ってしまうので混ぜる
	for (int32 I = Gaps.Num() - 1; I > 0; --I)
	{
		Gaps.Swap(I, Random.RandRange(0, I));
	}
	// 見えている穴 (まったく覆われていない所) を先に埋め、2枚目 (見えない下側) はあと
	{
		int32 Front = 0;
		for (int32 I = 0; I < Gaps.Num(); ++I)
		{
			if (ShellCount[Gaps[I]] == 0) { Gaps.Swap(I, Front++); }
		}
	}

	const bool bStill = AwakeList.IsEmpty();
	const float NowSec = bStill ? 0.f : static_cast<float>(FPlatformTime::Seconds() - ShellClockBase);
	TArray<FTransform>& Transforms = PlacementTransforms;
	Transforms.Reset();
	const int32 FirstIndex = Live.Num();
	auto& Taken = TakeScratch;
	LastPopIdx.Reset();
	for (int32 Idx : Gaps)
	{
		if (Transforms.Num() >= MaxSpawn) { bShellDirty = true; break; }
		const int32 GX = Idx % SubX;
		const int32 GY = Idx / SubX;
		const float X = Cfg.OriginX + (static_cast<float>(GX) + 0.5f + Random.FRandRange(-0.4f, 0.4f)) * S;
		const float Y = Cfg.OriginY + (static_cast<float>(GY) + 0.5f + Random.FRandRange(-0.4f, 0.4f)) * S;
		// 動いている間だけ時刻で間引く。静止中は隣の補充や時間経過では再試行しない。
		const int32 Have = ShellCount[Idx];
		const int32 BlockedKey = Have == 0 ? Idx : ~Idx;
		auto RetryVisible = [&]()
		{
			if (Have == 0) { RetryOnSleep.Add((GY / ShellSub / ShellBlockCells) * ShellBlocksX + GX / ShellSub / ShellBlockCells); }
		};
		if (bStill)
		{
			if (StillBlocked.Contains(BlockedKey)) { continue; }
		}
		else if (TArray<float>& Wait = Have == 0 ? ShellNoRoomUntil : ShellNoUnderUntil; bShellClearFix && Wait.IsValidIndex(Idx) && Wait[Idx] > NowSec)
		{
			RetryVisible();
			continue;
		}
		int32 Need = (bDepth && InDepthZone(X, Y)) ? FMath::Clamp(ShellDepthNear, 1, 255) : 1;
		{
			// 山が床すれすれ (薄い所) では、下に重ねる余地が無い。層を詰め込まず、入る枚数までにする
			const float Space = GetGroundHeight(X, Y) - Cfg.FloorZ;
			const int32 Fit = 1 + FMath::Max(0, FMath::FloorToInt((Space - 0.3f) / 0.3f));
			Need = FMath::Min(Need, Fit);
		}
		if (Have >= Need) { continue; } // 先に置いたカードで覆われた

		// 層を決める。斜面に沿った「層」で比べ、重なる相手とは必ず一段ずらす
		// (同じ層だと斜面上で同じ平面に並んでしまい、重なった所がちらつく)
		// 基本は周りのカードの「下」にもぐらせる。拾った穴に新しいカードが上から湧くと不自然なため、
		// もともと下にあったカードのように見せる (2枚目は上のカードに隠れて見えない)
		const int32 Cell = ShellSourceCell(GX, GY); // 空のセルの縁なら隣のセルから取る
		if (Cell == INDEX_NONE) { continue; }
		Taken.clear();
		jip::Packages DrawnPacks;
		if (Pile.TakeFromCell(Cell, 1, Taken, &DrawnPacks) == 0) { continue; }
		float NX, NY, NZ;
		Pile.NormalAt(X, Y, NX, NY, NZ);
		const FQuat4f Slope = FQuat4f::FindBetweenNormals(FVector3f(0.f, 0.f, 1.f), FVector3f(NX, NY, NZ));
		// 斜面にぴったり沿わせる。下にもぐらせるカードは層の間隔が狭いので傾きの揺らぎを付けない (刺さらないように)
		FQuat4f Rot = Slope * RandomCardRotation(Taken[0].FaceUp != 0, 0.f);

		const float Ground = GetGroundHeight(X, Y);
		const float InvNZ = 1.f / FMath::Max(NZ, 0.45f);
		const float Gap = 2.4f * HT * InvNZ;        // 面に垂直な向きで 0.29cm 離す
		const float UnderGap = ShellUnderGap * InvNZ; // 下にもぐらせるときは詰める
		const float Base = (0.2f + HT) * InvNZ;
		const float FloorLayer = FMath::Max(ShellFloorLayer, Cfg.FloorZ + 0.15f - Ground);
		// このカードが実際に重なる所 (少し広げる) の一番上・一番下の層
		// (小区画の間隔は約3.3cm なので、取りこぼさないよう半区画分広げる)
		float FootTop, Lowest;
		FootprintLayers(X, Y, Rot, 1.7f, FootTop, Lowest);
		// 上に重ねるときは従来どおり広めの四角で調べる
		const float Neighbor = FMath::Max(FootTop, MaxCoverTop(X, Y, JIPCardMesh::HalfLength + 1.f));
		const bool bNear = InDepthZone(X, Y);
		float Layer = Base;
		if (Neighbor > NoCover)
		{
			const float Under = Lowest - UnderGap;
			if (Have > 0)
			{
				// 2枚目: 見えない一番下に足す。余地が無ければ足さない (もう1枚は覆っている)
				if (Lowest >= NoBottom)
				{
					if (bStill) { StillBlocked.Add(BlockedKey); }
					if (JIPPerf::bEnabled && JIPPerf::bIdle) { ++JIPPerf::Idle.Rollbacks; }
					Pile.ReturnToCell(Cell, Taken[0], DrawnPacks.Front());
					continue;
				}
				// 余地が尽きたら一番下に置く (上のカードに隠れて見えない。ごくわずかに高さをずらしてちらつかないようにする)
				Layer = Under >= FloorLayer ? Under : FloorLayer + Random.FRandRange(0.f, 0.015f);
			}
			else if (bNear && Lowest < NoBottom)
			{
				// プレイヤーの近くで開いた穴: 周りのカードの下から見えるように置く (余地が無ければ一番下)
				Layer = FMath::Max(Under, FloorLayer);
			}
			else if (Neighbor < 4.f)
			{
				// 遠くの穴・最初に敷くとき: これまでどおり周りの縁に重ねる (下の余地を2枚目のために残す)
				Layer = FMath::Max(Base, Neighbor + Gap);
			}
		}
		if (Layer >= Base)
		{
			Rot = Slope * RandomCardRotation(Taken[0].FaceUp != 0, 0.8f); // 上に置くカードは従来どおり少し傾ける
		}
		const float Z = Ground + Layer + (Layer < Base ? 0.f : Random.FRandRange(0.f, 0.03f));

		FJIPLiveCard C;
		C.Data = Taken[0];
		C.Pos = FVector3f(X, Y, Z);
		C.Rot = Rot;
		// 山のすそで外側の角が床にもぐらないようにする。
		// 下にもぐらせるカードは持ち上げると上のカードを突き抜けるので、傾きを直すだけにする
		KeepCardAboveGround(C.Pos, C.Rot, Layer >= Base);
		// 交わらない位置を残し、余裕があれば両面から見て角が離れる位置を優先する。
		FJIPLiveCard ClearSpot;
		bool bHasClearSpot = false;
		auto PlacementMove = [&](bool bPlaceUnder)
		{
			float Spacing = 0.f;
			const float Required = ShellClearance(C.Pos, C.Rot, bPlaceUnder, &Spacing);
			if (Required != 0.f || Spacing == 0.f) { return Required; }
			if (!bHasClearSpot || (!ClearSpot.bCentered && C.bCentered))
			{
				ClearSpot = C;
				bHasClearSpot = true;
			}
			return Spacing;
		};
		bool bOk = !bShellClearFix;
		if (bShellClearFix)
		{
			// 近くのカードと面どうしで交わっていたらずらす (交わった所は視点を動かすとちらつく)
			const float MinZ = FMath::Max(Ground + ShellFloorLayer - 0.5f, Cfg.FloorZ + 0.15f);
			bool bUnder = Layer < Base;
			for (int32 Pass = 0; Pass < 2 && !bOk; ++Pass)
			{
				const FVector3f Start = C.Pos;
				float Total = 0.f;
				// 最大6回ずらし、最後に到達した位置も判定する。
				for (int32 Iter = 0; Iter <= 6; ++Iter)
				{
					const float M = PlacementMove(bUnder);
					if (M == 0.f) { bOk = true; C.bLastCorrection = Iter == 6; break; }
					if (Iter == 6) { break; }
					Total += FMath::Abs(M);
					C.Pos.Z += M + (M > 0.f ? 0.01f : -0.01f);
					if (Total > 2.f || C.Pos.Z < MinZ) { break; }
				}
				if (!bOk)
				{
					// 下に入らなければ上に、上に乗せられなければ置かない
					C.Pos = Start;
					if (!bUnder || Have > 0) { break; } // 見えない2枚目は上に出さない
					bUnder = false;
					C.Pos.Z = Ground + FMath::Max(Base, Neighbor + Gap);
				}
			}
		}
		bool bPlaced = bOk && StampPlacement(C.Pos, C.Rot, GX, GY);
		if (!bPlaced && Have == 0)
		{
			C.bCentered = true;
			// 見える穴だけ、中心に寄せてもう一度。接触判定を通らなければ重ねない。
			const float MidX = Cfg.OriginX + (static_cast<float>(GX) + 0.5f) * S;
			const float MidY = Cfg.OriginY + (static_cast<float>(GY) + 0.5f) * S;
			Pile.NormalAt(MidX, MidY, NX, NY, NZ);
			const FQuat4f MidSlope = FQuat4f::FindBetweenNormals(FVector3f(0.f, 0.f, 1.f), FVector3f(NX, NY, NZ));
			C.Rot = MidSlope * RandomCardRotation(C.Data.FaceUp != 0, 0.f);
			const float MidGround = GetGroundHeight(MidX, MidY);
			const float MidBase = (0.2f + HT) / FMath::Max(NZ, 0.45f);
			C.Pos = FVector3f(MidX, MidY, MidGround + MidBase);
			KeepCardAboveGround(C.Pos, C.Rot, true);
			// 混み合う所では、静止後に足元の札の上端からも試す。
			for (int32 Pass = 0; Pass < (bStill ? 2 : 1) && !bPlaced; ++Pass)
			{
				if (Pass == 1)
				{
					FootprintLayers(MidX, MidY, C.Rot, 1.7f, FootTop, Lowest);
					const float OnTop = MidGround + FootTop + 2.4f * HT / FMath::Max(NZ, 0.45f);
					C.Pos.Z = FMath::Max(C.Pos.Z, OnTop);
					if (C.Pos.Z > MidGround + 20.f) { break; }
				}
				const float StartZ = C.Pos.Z;
				for (int32 Iter = 0; Iter <= 6; ++Iter)
				{
					const float M = bShellClearFix ? PlacementMove(false) : 0.f;
					if (M == 0.f)
					{
						C.bLastCorrection = Iter == 6;
						bPlaced = StampPlacement(C.Pos, C.Rot, GX, GY);
						break;
					}
					if (Iter == 6) { break; }
					C.Pos.Z += M + 0.01f;
					if (C.Pos.Z > StartZ + 2.f) { break; }
				}
			}
		}
		if (!bPlaced && bHasClearSpot && StampPlacement(ClearSpot.Pos, ClearSpot.Rot, GX, GY))
		{
			C = ClearSpot;
			bPlaced = true;
		}
		if (!bPlaced)
		{
			if (JIPPerf::bEnabled && JIPPerf::bIdle) { ++JIPPerf::Idle.Rollbacks; }
			Pile.ReturnToCell(Cell, Taken[0], DrawnPacks.Front());
			if (bStill) { StillBlocked.Add(BlockedKey); }
			else
			{
				RetryVisible();
				// 見える穴と、見えない下敷きの待ちは分ける (下敷きを置けなかっただけで、表の穴まで待たせない)
				TArray<float>& Wait = Have > 0 ? ShellNoUnderUntil : ShellNoRoomUntil;
				if (Wait.Num() != SubX * SubY) { Wait.Init(0.f, SubX * SubY); }
				Wait[Idx] = NowSec + (Have > 0 ? 6.f : 0.15f);
			}
			if (Have > 0) { ++ShellUnderKept; } else { ++ShellRejected; }
			continue;
		}
		if (bDepth && Have == 0 && bNear) { ++VisiblePops; LastPopIdx.Add(Idx); }
		C.PrevPos = C.Pos;
		C.PrevRot = C.Rot;
		C.bAwake = false;
		C.Origin = 1;
		C.ShadowId = ++NextShadowId;
		LivePacks.Append(DrawnPacks, Live.Num());
		Live.Add(C);
		if (C.Data.IsJoker()) { LiveJokers.Add(Live.Num() - 1); }
		GridLink(Live.Num() - 1);
		InvalidateLocal(C.Pos);
		Transforms.Add(MakeInstanceTransform(C));
	}
	if (Transforms.Num() == 0) { return 0; }
	if (JIPPerf::bEnabled && JIPPerf::bIdle) { JIPPerf::Idle.Placed += Transforms.Num(); }

	EnsureInstanceCapacity(FirstIndex + Transforms.Num());
	CardInstances->BatchUpdateInstancesTransforms(FirstIndex, Transforms, Transforms, false, false, true);
	bShadowDirty = true;
	for (int32 I = FirstIndex; I < Live.Num(); ++I)
	{
		SetInstanceCustomData(I);
	}
	return Transforms.Num();
}

void AJIPCardField::DebugSetCardsVisible(bool bVisible) { CardInstances->SetVisibility(bVisible); }
void AJIPCardField::DebugSetCardShadows(bool bCast) { ShadowInstances->SetVisibility(bCast); }
void AJIPCardField::DebugSetPileShadow(bool bCast)
{
	PileMesh->SetCastShadow(bCast);
	for (UProceduralMeshComponent* C : PileChunks) { if (C) { C->SetCastShadow(bCast); } }
}
void AJIPCardField::DebugSetShadowLimits(float Radius, int32 MaxCards) { ShadowRadius = Radius; ShadowMaxCards = MaxCards; bShadowDirty = true; }

void AJIPCardField::UpdateShadowCasters(float DeltaSeconds)
{
	// 変化が無ければ何もしない (影は前のフレームのものが使い回される)
	ShadowTimer += DeltaSeconds;
	const bool bMoved = bHasFocus && FVector::DistSquared2D(FocusPoint, LastShadowFocus) > 50.f * 50.f;
	if (!bShadowDirty && !bMoved) { return; }
	if (ShadowTimer < ShadowUpdateInterval) { return; } // 毎フレームは作り直さない
	JIPPerf::FScope Perf(JIPPerf::Shadow);
	ShadowTimer = 0.f;
	bShadowDirty = false;
	if (bHasFocus) { LastShadowFocus = FocusPoint; }

	const float FX = static_cast<float>(FocusPoint.X);
	const float FY = static_cast<float>(FocusPoint.Y);
	const float R2 = ShadowRadius * ShadowRadius;
	auto& Near = ShadowNear;
	Near.Reset();
	// 数万枚なら Live の順に一度で読む。巨大な山では従来の近傍走査を使う。
	auto CollectShadow = [&](int32 Index)
	{
		const FJIPLiveCard& C = Live[Index];
		const float DX = C.Pos.X - FX;
		const float DY = C.Pos.Y - FY;
		const float D2 = DX * DX + DY * DY;
		if (!bHasFocus || D2 < R2) { Near.Add({ Index, D2, C.ShadowId, C.ShadowSlot, C.bShadowMoved }); }
	};
	if (bHasFocus && GridHead.Num() > 0 && Live.Num() > 65536)
	{
		// 近傍グリッドから、プレイヤーの周りのセルだけを引く (全カードを走査しない)
		const int32 X0 = FMath::Clamp(FMath::FloorToInt((FX - ShadowRadius - GridOrigin.X) / GridCell), 0, GridX - 1);
		const int32 X1 = FMath::Clamp(FMath::FloorToInt((FX + ShadowRadius - GridOrigin.X) / GridCell), 0, GridX - 1);
		const int32 Y0 = FMath::Clamp(FMath::FloorToInt((FY - ShadowRadius - GridOrigin.Y) / GridCell), 0, GridY - 1);
		const int32 Y1 = FMath::Clamp(FMath::FloorToInt((FY + ShadowRadius - GridOrigin.Y) / GridCell), 0, GridY - 1);
		for (int32 Y = Y0; Y <= Y1; ++Y)
		{
			for (int32 X = X0; X <= X1; ++X)
			{
				for (int32 J = GridHead[Y * GridX + X]; J != INDEX_NONE; J = GridNext[J])
				{
					CollectShadow(J);
				}
			}
		}
	}
	else
	{
		for (int32 I = 0; I < Live.Num(); ++I)
		{
			CollectShadow(I);
		}
	}
	// 同距離は生成順で決める。Live の末尾交換があっても変わらない。
	auto Closer = [](const FShadowCandidate& A, const FShadowCandidate& B)
	{
		return A.Distance2 == B.Distance2 ? A.Id < B.Id : A.Distance2 < B.Distance2;
	};
	const int32 Limit = FMath::Max(0, ShadowMaxCards);
	if (Near.Num() > Limit)
	{
		std::nth_element(Near.GetData(), Near.GetData() + Limit, Near.GetData() + Near.Num(), Closer);
		Near.SetNum(Limit, EAllowShrinking::No);
	}
	auto TransformOf = [this](const FJIPLiveCard& C)
	{
		FTransform Xf = MakeInstanceTransform(C);
		Xf.SetScale3D(FVector(ShadowProxyScale, ShadowProxyScale, 1.0));
		Xf.AddToTranslation(Xf.GetRotation().GetAxisZ() * static_cast<double>(ShadowProxyLift));
		return Xf;
	};

	const int32 OldNum = ShadowSlots.Num();
	const int32 NewNum = Near.Num();
	if (OldNum > NewNum)
	{
		ShadowRemove.Reset(OldNum - NewNum);
		for (int32 I = OldNum - 1; I >= NewNum; --I) { ShadowRemove.Add(I); }
		ShadowInstances->RemoveInstances(ShadowRemove, true);
	}
	ShadowSlots.SetNum(NewNum, EAllowShrinking::No);
	// 既存の枠を予約し、入れ替わる札だけを残す。更新不要な枠では Live を再読しない。
	constexpr int32 Unchanged = -2;
	ShadowRemove.Reset();
	for (const FShadowCandidate& Item : Near)
	{
		if (ShadowSlots.IsValidIndex(Item.Slot) && ShadowSlots[Item.Slot].Id == Item.Id)
		{
			ShadowSlots[Item.Slot].Index = Item.bMoved ? Item.Index : Unchanged;
		}
		else { ShadowRemove.Add(Item.Index); }
	}
	int32 FreeSlot = 0;
	for (int32 Index : ShadowRemove)
	{
		while (ShadowSlots[FreeSlot].Index != INDEX_NONE) { ++FreeSlot; }
		Live[Index].ShadowSlot = FreeSlot;
		ShadowSlots[FreeSlot++].Index = Index;
	}

	const int32 Existing = FMath::Min(OldNum, NewNum);
	auto FlushBatch = [&](int32 End)
	{
		if (ShadowBatch.IsEmpty()) { return; }
		ShadowInstances->BatchUpdateInstancesTransforms(End - ShadowBatch.Num(), ShadowBatch, false, false, true);
		ShadowBatch.Reset();
	};
	ShadowBatch.Reset();
	for (int32 I = 0; I < NewNum; ++I)
	{
		if (I == Existing) { FlushBatch(I); }
		FShadowSlot& Slot = ShadowSlots[I];
		const int32 Index = Slot.Index;
		Slot.Index = INDEX_NONE;
		if (Index == Unchanged)
		{
			FlushBatch(I);
			continue;
		}
		FJIPLiveCard& C = Live[Index];
		C.bShadowMoved = false;
		Slot.Id = C.ShadowId;
		ShadowBatch.Add(TransformOf(C));
	}
	if (NewNum > OldNum) { ShadowInstances->AddInstances(ShadowBatch, false, false); }
	else { FlushBatch(NewNum); }

	if (JIPPerf::Sample(JIPPerf::Shadow, 10))
	{
		JIPPerf::FComparison ComparePerf;
		TArray<FShadowCandidate> Full;
		for (int32 I = 0; I < Live.Num(); ++I)
		{
			const float D2 = FMath::Square(Live[I].Pos.X - FX) + FMath::Square(Live[I].Pos.Y - FY);
			if (!bHasFocus || D2 < R2) { Full.Add({ I, D2, Live[I].ShadowId }); }
		}
		Full.Sort(Closer);
		const int32 Expected = FMath::Min(Full.Num(), Limit);
		int32 Errors = FMath::Abs(ShadowInstances->GetInstanceCount() - Expected);
		for (int32 K = 0; K < Expected; ++K)
		{
			const FJIPLiveCard& C = Live[Full[K].Index];
			const int32 I = C.ShadowSlot;
			if (!ShadowSlots.IsValidIndex(I) || ShadowSlots[I].Id != C.ShadowId || !ShadowInstances->PerInstanceSMData.IsValidIndex(I)
				|| !ShadowInstances->PerInstanceSMData[I].Transform.Equals(TransformOf(C).ToMatrixWithScale(), 1.e-6)) { ++Errors; }
		}
		JIPPerf::Check(JIPPerf::Shadow, Errors);
	}
}

void AJIPCardField::DebugSetPileVisible(bool bVisible) { PileMesh->SetVisibility(bVisible, true); }

void AJIPCardField::UpdatePileMeshOffset()
{
	// 最下層のカード (中心が ShellFloorLayer) の下側のすき間を 2cm 取る (従来: 層 -3.4cm に対してメッシュ -4cm)
	const float Floor = FMath::Min(ShellFloorLayer, -3.4f);
	PileMesh->SetRelativeLocation(FVector(0.0, 0.0, static_cast<double>(Floor - 2.f)));
}

void AJIPCardField::SetShellLayers(int32 NumLayers)
{
	const int32 Count = FMath::Clamp(NumLayers, 1, 12);
	if (Count == ShellDepthNear) { return; }
	ResetLocalCover();
	Maintenance.RequestSweep();
	StillBlocked.Reset();
	ShellDepthNear = Count;
	ShellFloorLayer = -(static_cast<float>(Count) + 2.f); // 層3 = -5cm, 層6 = -8cm
	UpdatePileMeshOffset();
	bShellAllDirty = true; // 全体を調べ直す (層が増えた分を敷く)
	bShellDirty = true;
}

FString AJIPCardField::DebugOverlapStats(const FVector& Center, float Radius, int32* OutCoplanar) const
{
	const float HW = JIPCardMesh::HalfWidth;
	const float HL = JIPCardMesh::HalfLength;
	TArray<int32> Ids;
	for (int32 I = 0; I < Live.Num(); ++I)
	{
		if (FVector::DistSquared2D(FVector(Live[I].Pos), Center) < Radius * Radius) { Ids.Add(I); }
	}
	int32 Pairs = 0, Coplanar = 0, Thin = 0, AwakePairs = 0, Tilted = 0;
	float MinSep = 1.0e9f;
	const float Reach2 = 4.f * CardRadiusSquared(CollisionHalfThickness);
	for (int32 A = 0; A < Ids.Num(); ++A)
	{
		const FJIPLiveCard& CA = Live[Ids[A]];
		const FVector3f NA = CA.Rot.GetAxisZ();
		const FVector3f A1 = CA.Rot.GetAxisX(), A2 = CA.Rot.GetAxisY();
		for (int32 B = A + 1; B < Ids.Num(); ++B)
		{
			const FJIPLiveCard& CB = Live[Ids[B]];
			const FVector3f D = CB.Pos - CA.Pos;
			if (D.SizeSquared() > Reach2) { continue; }
			const FVector3f NB = CB.Rot.GetAxisZ();
			if (FMath::Abs(FVector3f::DotProduct(NA, NB)) < 0.97f) { continue; }
			const FVector3f B1 = CB.Rot.GetAxisX(), B2 = CB.Rot.GetAxisY();
			// 面の中での重なり (分離軸)。3mm 以上重なっている組だけ
			auto Apart = [&](const FVector3f& Ax)
			{
				const float Dist = FMath::Abs(FVector3f::DotProduct(D, Ax));
				const float RA = HW * FMath::Abs(FVector3f::DotProduct(A1, Ax)) + HL * FMath::Abs(FVector3f::DotProduct(A2, Ax));
				const float RB = HW * FMath::Abs(FVector3f::DotProduct(B1, Ax)) + HL * FMath::Abs(FVector3f::DotProduct(B2, Ax));
				return Dist > RA + RB - 0.3f;
			};
			if (Apart(A1) || Apart(A2) || Apart(B1) || Apart(B2)) { continue; }
			++Pairs;
			const float Sep = FMath::Abs(FVector3f::DotProduct(D, NA));
			MinSep = FMath::Min(MinSep, Sep);
			if (Sep < 0.05f) { ++Coplanar; }
			else if (Sep < 0.2f) { ++Thin; }
			if (CA.bAwake || CB.bAwake) { ++AwakePairs; }
			if (FMath::Abs(NA.Z) < 0.9f) { ++Tilted; }
		}
	}
	if (OutCoplanar) { *OutCoplanar = Coplanar; }
	// 見えている (上に別のカードが無い) 交差・すれすれの組を、カードの出どころ別に数える
	const float FloorZ = Pile.Config().FloorZ;
	int32 Exposed = 0, ExposedFloor = 0;
	int32 CenteredPairs = 0, LastCorrectionPairs = 0;
	TMap<FString, int32> ByOrigin;
	FString Samples;
	for (int32 A = 0; A < Ids.Num(); ++A)
	{
		const FJIPLiveCard& CA = Live[Ids[A]];
		const FVector3f NA = CA.Rot.GetAxisZ();
		const FVector3f A1 = CA.Rot.GetAxisX(), A2 = CA.Rot.GetAxisY();
		for (int32 B = A + 1; B < Ids.Num(); ++B)
		{
			const FJIPLiveCard& CB = Live[Ids[B]];
			const FVector3f D = CB.Pos - CA.Pos;
			if (D.SizeSquared() > Reach2) { continue; }
			const FVector3f NB = CB.Rot.GetAxisZ();
			if (FMath::Abs(FVector3f::DotProduct(NA, NB)) < 0.85f) { continue; }
			const FVector3f B1 = CB.Rot.GetAxisX(), B2 = CB.Rot.GetAxisY();
			auto Apart = [&](const FVector3f& Ax)
			{
				const float Dist = FMath::Abs(FVector3f::DotProduct(D, Ax));
				const float RA = HW * FMath::Abs(FVector3f::DotProduct(A1, Ax)) + HL * FMath::Abs(FVector3f::DotProduct(A2, Ax));
				const float RB = HW * FMath::Abs(FVector3f::DotProduct(B1, Ax)) + HL * FMath::Abs(FVector3f::DotProduct(B2, Ax));
				return Dist > RA + RB - 0.3f;
			};
			if (Apart(A1) || Apart(A2) || Apart(B1) || Apart(B2)) { continue; }
			// B の面から見た A の四隅の高さ: 符号が混ざれば面が交差している。どれかが 0.2cm 未満ならすれすれ
			const float SB = FMath::Sign(FVector3f::DotProduct(NB, FVector3f(0, 0, 1)) + 1e-6f);
			float Lo = 1e9f, Hi = -1e9f;
			for (int32 Cn = 0; Cn < 4; ++Cn)
			{
				const FVector3f P = CA.Pos + A1 * ((Cn & 1) ? HW : -HW) + A2 * ((Cn & 2) ? HL : -HL);
				const float H = FVector3f::DotProduct(P - CB.Pos, NB) * SB;
				Lo = FMath::Min(Lo, H); Hi = FMath::Max(Hi, H);
			}
			const bool bCross = Lo < 0.f && Hi > 0.f;
			const float Near = FMath::Min(FMath::Abs(Lo), FMath::Abs(Hi));
			if (!bCross && Near > 0.2f && FMath::Abs(FVector3f::DotProduct(D, NA)) > 0.2f) { continue; }
			// 上に覆うカードがあるか: 2枚の中点を真上から見て、その点での各カードの面の高さを比べる
			auto SurfZ = [&](const FJIPLiveCard& CK, float X, float Y, float& OutZ)
			{
				const FVector3f NK = CK.Rot.GetAxisZ();
				if (FMath::Abs(NK.Z) < 0.2f) { return false; }
				const float Z = CK.Pos.Z - (NK.X * (X - CK.Pos.X) + NK.Y * (Y - CK.Pos.Y)) / NK.Z;
				const FVector3f DK = FVector3f(X, Y, Z) - CK.Pos;
				if (FMath::Abs(FVector3f::DotProduct(DK, CK.Rot.GetAxisX())) > HW || FMath::Abs(FVector3f::DotProduct(DK, CK.Rot.GetAxisY())) > HL) { return false; }
				OutZ = Z;
				return true;
			};
			const FVector3f M = (CA.Pos + CB.Pos) * 0.5f;
			float ZA = 0.f, ZB = 0.f;
			if (!SurfZ(CA, M.X, M.Y, ZA) || !SurfZ(CB, M.X, M.Y, ZB)) { continue; } // 中点が重なりの外
			const float TopZ = FMath::Max(ZA, ZB);
			bool bCovered = false;
			for (int32 K = 0; K < Ids.Num() && !bCovered; ++K)
			{
				if (K == A || K == B) { continue; }
				float ZK;
				if (SurfZ(Live[Ids[K]], M.X, M.Y, ZK) && ZK > TopZ + 0.05f) { bCovered = true; }
			}
			if (bCovered) { continue; }
			const bool bFloorArea = Pile.HeightAt(M.X, M.Y) - FloorZ < 5.f;
			if (bFloorArea) { ++ExposedFloor; }
			++Exposed;
			if (CA.Origin == 1 && CB.Origin == 1)
			{
				if (CA.bCentered || CB.bCentered) { ++CenteredPairs; }
				if (CA.bLastCorrection || CB.bLastCorrection) { ++LastCorrectionPairs; }
			}
			const uint8 OA = FMath::Min(CA.Origin, CB.Origin), OB = FMath::Max(CA.Origin, CB.Origin);
			ByOrigin.FindOrAdd(FString::Printf(TEXT("%d+%d%s"), OA, OB, bCross ? TEXT("x") : TEXT("")))++;
			if (Samples.Len() < 2400 && (bFloorArea || Samples.Len() < 600))
			{
				Samples += FString::Printf(TEXT("\n    pair o=%d/%d awake=%d/%d z-floor=%.2f/%.2f ground-floor=%.2f nz=%.3f/%.3f lo=%.2f hi=%.2f"),
					CA.Origin, CB.Origin, CA.bAwake ? 1 : 0, CB.bAwake ? 1 : 0, CA.Pos.Z - FloorZ, CB.Pos.Z - FloorZ,
					Pile.HeightAt(M.X, M.Y) - FloorZ, FMath::Abs(NA.Z), FMath::Abs(NB.Z), Lo, Hi);
			}
		}
	}
	FString OriginStr;
	for (const TPair<FString, int32>& P : ByOrigin) { OriginStr += FString::Printf(TEXT(" %s:%d"), *P.Key, P.Value); }
	OriginStr += FString::Printf(TEXT(" centered_pairs=%d last_correction_pairs=%d"), CenteredPairs, LastCorrectionPairs);
	return FString::Printf(TEXT("cards=%d overlap_pairs=%d coplanar(<0.5mm)=%d thin(0.5-2mm)=%d awake_pairs=%d tilted=%d min_sep=%.3fcm | shell_rejected(top)=%d no_room(under)=%d exposed_conflicts=%d (floor area %d) [origin a+b, x=planes cross]%s%s"),
		Ids.Num(), Pairs, Coplanar, Thin, AwakePairs, Tilted, Pairs > 0 ? MinSep : 0.f, ShellRejected, ShellUnderKept, Exposed, ExposedFloor, *OriginStr, *Samples);
}

FString AJIPCardField::DebugClassifyLive() const
{
	int32 Awake = 0, Surface = 0, Reserve = 0, Stacked = 0, Floor = 0, NearPlayer = 0;
	for (const FJIPLiveCard& C : Live)
	{
		if (bHasFocus)
		{
			const float DX = C.Pos.X - static_cast<float>(FocusPoint.X);
			const float DY = C.Pos.Y - static_cast<float>(FocusPoint.Y);
			if (DX * DX + DY * DY < 600.f * 600.f) { ++NearPlayer; }
		}
		if (C.bAwake) { ++Awake; continue; }
		const float PileZ = Pile.HeightAt(C.Pos.X, C.Pos.Y);
		const float Above = C.Pos.Z - PileZ;
		if (PileZ <= Pile.Config().FloorZ + 0.5f) { ++Floor; }
		else if (Above < 0.2f) { ++Reserve; }
		else if (Above < 2.5f) { ++Surface; }
		else { ++Stacked; }
	}
	return FString::Printf(TEXT("  live breakdown: awake=%d surface=%d under-surface=%d stacked(>2.5cm above)=%d on-floor=%d | within 6m of player=%d\n"), Awake, Surface, Reserve, Stacked, Floor, NearPlayer);
}

FString AJIPCardField::ConsumeProfReport()
{
	static const TCHAR* Names[ProfCount] = { TEXT("fieldTick"), TEXT("sync"), TEXT("shadow"), TEXT("pilemesh"), TEXT("absorb"), TEXT("avalanche"), TEXT("focus"), TEXT("refill"), TEXT("dig"), TEXT("filllocal"), TEXT("shellCompute"), TEXT("shellFill"), TEXT("blocks(count)"), TEXT("simStep"), TEXT("simCompute"), TEXT("simWriteBack") };
	FString Out = TEXT("  prof(ms/frame):");
	const double N = FMath::Max(1, ProfFrames);
	for (int32 I = 0; I < ProfCount; ++I)
	{
		Out += FString::Printf(TEXT(" %s=%.2f"), Names[I], ProfMs[I] / N);
		ProfMs[I] = 0.0;
	}
	ProfFrames = 0;
	static const TCHAR* ExtNames[4] = { TEXT("character"), TEXT("gamemode"), TEXT("hud"), TEXT("controller") };
	for (int32 I = 0; I < 4; ++I)
	{
		Out += FString::Printf(TEXT(" %s=%.2f"), ExtNames[I], GJIPProfExt[I] / N);
		GJIPProfExt[I] = 0.0;
	}
	Out += FString::Printf(TEXT(" culledByRange=%d expiredAwake=%d awakeAvg=%.0f debrisHidden=%d"), CoverRemovedTotal, ExpiredAwakeTotal, AwakeAccum / N, BuriedDebrisTotal);
	AwakeAccum = 0.0;
	return Out + TEXT("\n");
}

void AJIPCardField::BuildSpike(int64 Count)
{
	if (Count <= 0 || !CardMesh) { return; }
	const double T0 = FPlatformTime::Seconds();
	if (!SpikeInstances)
	{
		SpikeInstances = NewObject<UInstancedStaticMeshComponent>(this, TEXT("SpikeInstances"));
		SpikeInstances->SetMobility(EComponentMobility::Movable);
		SpikeInstances->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		SpikeInstances->SetCanEverAffectNavigation(false);
		SpikeInstances->CastShadow = false;
		SpikeInstances->bAffectDistanceFieldLighting = false;
		SpikeInstances->SetStaticMesh(CardMesh);
		SpikeInstances->SetMaterial(0, CardMaterial);
		SpikeInstances->SetNumCustomDataFloats(0);
		SpikeInstances->SetupAttachment(Root);
		SpikeInstances->RegisterComponent();
	}
	const jip::PileConfig& Cfg = Pile.Config();
	const int32 NumCells = Pile.NumCells();
	FRandomStream Rnd(777);
	const int64 Chunk = 500000;
	TArray<FTransform> Xf;
	int64 Done = 0;
	while (Done < Count)
	{
		const int64 N = FMath::Min(Chunk, Count - Done);
		Xf.Reset();
		Xf.Reserve(static_cast<int32>(N));
		for (int64 K = 0; K < N; ++K)
		{
			const int64 I = Done + K;
			const int32 Cell = static_cast<int32>(I % NumCells);
			const int64 Depth = I / NumCells;
			float CX, CY;
			Pile.CellCenter(Cell, CX, CY);
			const float X = CX + Rnd.FRandRange(-0.5f, 0.5f) * Cfg.CellSize;
			const float Y = CY + Rnd.FRandRange(-0.5f, 0.5f) * Cfg.CellSize;
			// 表面より下に、1cm あたり 40 枚の密度で積む (見えない内部の枚数を稼ぐ)
			const float Z = Pile.HeightAt(X, Y) - 5.f - static_cast<float>(Depth) / Cfg.CardsPerCellPerCm;
			const FQuat Rot = FQuat(FVector::UpVector, Rnd.FRandRange(0.f, TWO_PI)) * FQuat(FVector::RightVector, Rnd.FRandRange(-0.2f, 0.2f));
			Xf.Add(FTransform(Rot, FVector(X, Y, FMath::Max(Z, Cfg.FloorZ + 0.3f))));
		}
		SpikeInstances->AddInstances(Xf, false, false);
		Done += N;
	}
	UE_LOG(LogJIP, Log, TEXT("Spike: %lld instances built in %.2f s"), static_cast<long long>(Count), FPlatformTime::Seconds() - T0);
}
bool AJIPCardField::DebugIsNanite() const { return CardMesh && CardMesh->HasValidNaniteData(); }

void AJIPCardField::StirAll(float Strength)
{
	bAbsorbing = false;
	ResetLocalCover();
	for (FJIPLiveCard& C : Live)
	{
		const FVector3f Dir = FVector3f(Random.FRandRange(-1.f, 1.f), Random.FRandRange(-1.f, 1.f), Random.FRandRange(0.3f, 1.f)).GetSafeNormal();
		C.Vel = Dir * Strength * Random.FRandRange(0.3f, 1.f);
		C.AngVel = FVector3f(Random.FRandRange(-6.f, 6.f), Random.FRandRange(-6.f, 6.f), Random.FRandRange(-6.f, 6.f));
		if (JIPPerf::bEnabled && JIPPerf::bIdle && !C.bAwake) { ++JIPPerf::Idle.Woken; }
		C.bAwake = true;
		C.RestTime = 0.f;
	}
	RebuildAwakeList();
}

FJIPFieldStats AJIPCardField::GetStats(bool bDetailed) const
{
	FJIPFieldStats S;
	S.LiveCards = Live.Num();
	S.AwakeCards = AwakeList.Num();
	S.RemainingCards = Pile.RemainingCards() + Live.Num();
	S.SimMs = LastSimMs;
	S.RenderSyncMs = LastSyncMs;
	S.ShellMs = LastShellMs;
	S.ShellSpawned = LastShellSpawned;
	S.Picks = PickCount;
	S.PickPops = PickPopCount;
	if (bDetailed && bHasFocus && SubX > 0 && ShellCount.Num() == SubX * SubY)
	{
		const jip::PileConfig& Cfg = Pile.Config();
		const float Sz = Cfg.CellSize / static_cast<float>(ShellSub);
		for (int32 GY = 0; GY < SubY; ++GY)
		{
			for (int32 GX = 0; GX < SubX; ++GX)
			{
				const float X = Cfg.OriginX + (static_cast<float>(GX) + 0.5f) * Sz;
				const float Y = Cfg.OriginY + (static_cast<float>(GY) + 0.5f) * Sz;
				if (!InDepthZone(X, Y) || Pile.CellCount(Pile.CellIndex(GX / ShellSub, GY / ShellSub)) <= 0) { continue; }
				++S.NearSubs;
				const uint8 N = ShellCount[GY * SubX + GX];
				if (N == 0) { ++S.NearBare; }
				else if (N < ShellDepthNear) { ++S.NearThin; }
			}
		}
	}
	return S;
}


// ============================================================================
// オートセーブ
// ============================================================================
void AJIPCardField::ExportSnapshot(FJIPFieldSnapshot& Out) const
{
	Pile.ExportState(Out.Pile, false);
	Out.Live.Reset();
	Out.Live.Reserve(Live.Num());
	for (const FJIPLiveCard& C : Live)
	{
		FJIPLiveRec R;
		R.Data = C.Data;
		R.Pos = C.Pos;
		R.Rot = C.Rot;
		R.bAwake = C.bAwake;
		R.Vel = C.Vel;
		R.Ang = C.AngVel;
		Out.Live.Add(R);
	}
}

void FJIPFieldSnapshot::Write(FArchive& Ar) const
{
	FJIPFieldSnapshot& S = const_cast<FJIPFieldSnapshot&>(*this);   // 書くだけ
	int32 NT = static_cast<int32>(S.Pile.Taken.size());
	Ar << NT;
	for (int64& T : S.Pile.Taken) { Ar << T; }
	int32 NR = static_cast<int32>(S.Pile.ReturnedCells.size());
	Ar << NR;
	for (int32 I = 0; I < NR; ++I)
	{
		int32 Cell = S.Pile.ReturnedCells[I];
		int32 N = static_cast<int32>(S.Pile.ReturnedCards[I].size());
		Ar << Cell << N;
		for (jip::Card& C : S.Pile.ReturnedCards[I]) { JIPSerCard(Ar, C, true); }
	}
	int32 NJ = static_cast<int32>(S.Pile.Jokers.size());
	Ar << NJ;
	for (jip::JokerSlot& J : S.Pile.Jokers)
	{
		int32 Id = J.JokerId, Cell = J.Cell;
		uint8 Spawned = J.Spawned ? 1 : 0;
		Ar << Id << Cell << J.Depth << Spawned << J.X << J.Y << J.Z;
	}
	int32 NL = S.Live.Num();
	Ar << NL;
	for (FJIPLiveRec& R : S.Live)
	{
		JIPSerCard(Ar, R.Data, true);
		Ar << R.Pos << R.Rot;
		uint8 Awake = R.bAwake ? 1 : 0;
		Ar << Awake;
		if (Awake) { Ar << R.Vel << R.Ang; }
	}
}

bool FJIPFieldSnapshot::Read(FArchive& Ar, uint32 Version)
{
	constexpr int32 Limit = 8000000;
	int32 NT = 0;
	Ar << NT;
	if (Ar.IsError() || NT < 0 || NT > Limit) { return false; }
	Pile.ReturnedPacks.clear();
	Pile.Taken.assign(static_cast<size_t>(NT), 0);
	for (int64& T : Pile.Taken) { Ar << T; }
	int32 NR = 0;
	Ar << NR;
	if (Ar.IsError() || NR < 0 || NR > Limit) { return false; }
	Pile.ReturnedCells.assign(static_cast<size_t>(NR), 0);
	Pile.ReturnedCards.assign(static_cast<size_t>(NR), std::vector<jip::Card>());
	for (int32 I = 0; I < NR; ++I)
	{
		int32 Cell = 0, N = 0;
		Ar << Cell << N;
		if (Ar.IsError() || N < 0 || N > Limit) { return false; }
		Pile.ReturnedCells[I] = Cell;
		Pile.ReturnedCards[I].assign(static_cast<size_t>(N), jip::Card());
		for (jip::Card& C : Pile.ReturnedCards[I]) { JIPSerCard(Ar, C, Version >= 6); }
	}
	int32 NJ = 0;
	Ar << NJ;
	if (Ar.IsError() || NJ < 0 || NJ > 100) { return false; }
	Pile.Jokers.assign(static_cast<size_t>(NJ), jip::JokerSlot());
	for (jip::JokerSlot& J : Pile.Jokers)
	{
		int32 Id = 0, Cell = 0;
		uint8 Spawned = 0;
		Ar << Id << Cell << J.Depth << Spawned << J.X << J.Y << J.Z;
		J.JokerId = Id;
		J.Cell = Cell;
		J.Spawned = Spawned != 0;
	}
	int32 NL = 0;
	Ar << NL;
	if (Ar.IsError() || NL < 0 || NL > Limit) { return false; }
	Live.SetNum(NL);
	for (FJIPLiveRec& R : Live)
	{
		JIPSerCard(Ar, R.Data, Version >= 6);
		Ar << R.Pos << R.Rot;
		uint8 Awake = 0;
		Ar << Awake;
		R.bAwake = Awake != 0;
		if (R.bAwake) { Ar << R.Vel << R.Ang; }
	}
	return !Ar.IsError();
}
