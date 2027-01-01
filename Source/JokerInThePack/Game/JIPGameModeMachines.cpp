// AJIPGameMode のうち、装置 (発電機・回収機・仕分け機) の建設・電力・操作の部分
#include "JokerInThePack.h"
#include "Game/JIPGameMode.h"
#include <algorithm>

#include "Cards/JIPCardField.h"
#include "Components/AudioComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "Game/JIPAchievements.h"
#include "Game/JIPAudio.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Game/JIPCharacter.h"
#include "Game/JIPDiscardTray.h"
#include "Game/JIPEnvironment.h"
#include "Game/JIPFormat.h"
#include "Game/JIPHUD.h"
#include "Game/JIPMachine.h"
#include "JokerInThePack.h"

using JIPFormat::Money;

namespace
{
	FString BuildTr(const TCHAR* En, const TCHAR* Ja)
	{
		return jip::IsJapanese() ? FString(Ja) : FString(En);
	}
	FString BuildTr(const char* En, const char* Ja)
	{
		return jip::IsJapanese() ? FString(UTF8_TO_TCHAR(Ja)) : FString(UTF8_TO_TCHAR(En));
	}

	// 装置の外形を調べる点 (床の座標)。壁・家具にめり込まないかの確認に使う
	void MachinePoints(jip::EMachine Kind, const FVector& Loc, float YawDeg, float LengthCm, TArray<FVector2D>& Out)
	{
		const float Y = FMath::DegreesToRadians(YawDeg);
		const float C = FMath::Cos(Y), S = FMath::Sin(Y);
		auto Add = [&](float X, float Yl) { Out.Add(FVector2D(Loc.X + X * C - Yl * S, Loc.Y + X * S + Yl * C)); };
		switch (Kind)
		{
		case jip::EMachine::Generator:
			for (float X : { -55.f, 0.f, 55.f }) { for (float Yl : { -40.f, 0.f, 40.f }) { Add(X, Yl); } }
			break;
		case jip::EMachine::Collector:
			for (int32 K = 0; K < 8; ++K) { Add(50.f * FMath::Cos(K * PI / 4.f), 50.f * FMath::Sin(K * PI / 4.f)); }
			Add(0.f, 0.f);
			Add(-74.f, 0.f);   // 出口の接続部
			break;
		case jip::EMachine::Sorter:
		case jip::EMachine::Bander:
		case jip::EMachine::Packer:
		case jip::EMachine::SortBander:
			for (float X : { -38.f, 0.f, 38.f }) { for (float Yl : { -72.f, -36.f, 0.f, 36.f, 72.f }) { Add(X, Yl); } }
			break;
		case jip::EMachine::DroneBase:
			for (int32 K = 0; K < 8; ++K) { Add(60.f * FMath::Cos(K * PI / 4.f), 60.f * FMath::Sin(K * PI / 4.f)); }
			Add(0.f, 0.f);
			for (float X : { -89.f, -62.f, -35.f }) { for (float Yl : { -27.f, 0.f, 27.f }) { Add(X, Yl); } }
			Add(-107.f, 0.f);   // 出口の接続部
			break;
		case jip::EMachine::Conveyor:
			for (int32 K = 0; K <= 4; ++K) { for (float Yl : { -17.f, 0.f, 17.f }) { Add(LengthCm * K / 4.f, Yl); } }
			break;
		default:
			break;
		}
	}

	jip::ESkill SkillFor(jip::EMachine Kind)
	{
		switch (Kind)
		{
		case jip::EMachine::Generator: return jip::ESkill::Generator;
		case jip::EMachine::Collector: return jip::ESkill::Collector;
		case jip::EMachine::Conveyor: return jip::ESkill::Conveyor;
		case jip::EMachine::DroneBase: return jip::ESkill::Drone;
		case jip::EMachine::Bander: return jip::ESkill::Bander;   // 廃止 (どちらも建てられない)
		case jip::EMachine::Packer: return jip::ESkill::BoxPacker;
		case jip::EMachine::SortBander: return jip::ESkill::SortBander;
		default: return jip::ESkill::Sorter;
		}
	}

	UClass* ClassFor(jip::EMachine Kind)
	{
		switch (Kind)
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

	void ClearMachineSite(AJIPCardField* Field, jip::EMachine Kind, const FVector& Location, float YawDeg, float LengthCm)
	{
		if (!Field) { return; }
		if (Kind == jip::EMachine::Conveyor)
		{
			const FVector Dir = FRotator(0.f, YawDeg, 0.f).Vector();
			for (float T = 0.f; T <= LengthCm + 1.f; T += 25.f) { Field->ClearLooseCards(Location + Dir * FMath::Min(T, LengthCm), 22.f); }
		}
		else { Field->ClearLooseCards(Location, jip::GetMachineDef(Kind).FootprintCm + 10.f); }
	}
}

jip::Packages& AJIPGameMode::HeldPackages()
{
	return HeldPacks;
}

void AJIPGameMode::ClearMachines()
{
	for (AJIPMachine* M : Machines)
	{
		if (M) { M->Destroy(); }
	}
	Machines.Reset();
	MachineTime = {};
	DroppedGuideId = 0;   // 前のランで搬送中の案内札を忘れる
	DistributePower(0.f);
	HideBuildGhost();
	HideRangeRing();
	RefreshObstacles();
}

// 装置の形を、地上のカードの物理に渡す (カードが装置に当たる・上に乗る)
void AJIPGameMode::RefreshObstacles()
{
	if (!Field) { return; }
	TArray<FJIPObstacle> Obstacles;
	for (AJIPMachine* M : Machines)
	{
		if (M) { M->AppendObstacles(Obstacles); }
		if (AJIPConveyor* Belt = Cast<AJIPConveyor>(M)) { Belt->RefreshSink(); }
	}
	for (AJIPMachine* M : Machines)
	{
		if (AJIPConveyor* Belt = Cast<AJIPConveyor>(M)) { Belt->RefreshSource(); }
	}
	// 納品ボックスの台 (180 x 100)。横から投げ込まれたカードは、勢いよく跳ね返す
	if (Tray)
	{
		const float Yaw = FMath::DegreesToRadians(static_cast<float>(Tray->GetActorRotation().Yaw));
		FJIPObstacle O;
		O.X = static_cast<float>(Tray->GetActorLocation().X); O.Y = static_cast<float>(Tray->GetActorLocation().Y);
		O.CosYaw = FMath::Cos(Yaw); O.SinYaw = FMath::Sin(Yaw);
		O.HalfX = 90.f; O.HalfY = 50.f;
		O.Top = static_cast<float>(Tray->GetActorLocation().Z) + 99.f;
		O.Bounce = 1.9f;
		Obstacles.Add(O);
	}
	Field->SetObstacles(Obstacles);
}

bool AJIPGameMode::GetHeldJokerAlert(int32& OutCount, float& OutMeters) const
{
	OutCount = HeldJokerCount;
	OutMeters = NearestJokerMeters;
	return OutCount > 0;
}

void AJIPGameMode::GetPowerSummary(float& OutDemandKW, float& OutSupplyKW) const
{
	OutDemandKW = DemandKW;
	OutSupplyKW = SupplyKW;
}

// 電力・装置・搬送を同じ刻みで進める。描画は各アクターの Tick で1回だけ
void AJIPGameMode::UpdateMachinePower(float DeltaSeconds)
{
	if (!Field) { return; }
	const int32 SpeedLevel = Skills.Level(jip::ESkill::ConveyorSpeed);
	TArray<AJIPConveyor*, TInlineAllocator<32>> Belts;
	bool bFirstStep = true;
	Field->AdvanceCards(DeltaSeconds, *this, [&]()
	{
		if (Machines.IsEmpty()) { DistributePower(0.f); return; }
		if (bFirstStep)
		{
			for (AJIPMachine* M : Machines)
			{
				if (AJIPConveyor* Belt = Cast<AJIPConveyor>(M)) { Belts.Add(Belt); }
			}
			bFirstStep = false;
		}
		const float Speed = jip::ConveyorSpeedCm(SpeedLevel) * Buffs.MachineSpeed;
		DistributePower(jip::MachineStepSeconds);
		for (AJIPMachine* M : Machines) { if (M->NeedsPower()) { M->StepMachine(jip::MachineStepSeconds); } }
		for (AJIPConveyor* Belt : Belts) { Belt->Advance(Speed); }
		for (AJIPConveyor* Belt : Belts) { Belt->PassEnd(*this); }
		for (AJIPConveyor* Belt : Belts) { Belt->FeedStart(Speed, SpeedLevel); }
	});
}

void AJIPGameMode::DistributePower(float DeltaSeconds)
{
	DemandKW = 0.f;
	SupplyKW = 0.f;
	HeldJokerCount = 0;
	NearestJokerMeters = 0.f;
	const int32 N = Machines.Num();
	if (N == 0) { return; }
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	std::vector<jip::PowerNode> Nodes(N);
	for (int32 I = 0; I < N; ++I)
	{
		const AJIPMachine* M = Machines[I];
		jip::PowerNode& Nd = Nodes[I];
		Nd.X = static_cast<float>(M->GetActorLocation().X);
		Nd.Y = static_cast<float>(M->GetActorLocation().Y);
		Nd.bGenerator = M->IsGenerator();
		Nd.bEnabled = M->IsEnabled();
		Nd.bConveyor = M->GetKind() == jip::EMachine::Conveyor;
		Nd.CapKw = M->GetCapKw();
		Nd.bHasFuel = M->HasFuel();
		Nd.LoadKw = M->IsGenerator() ? 0.f : M->GetLoadKw();
		DemandKW += Nd.LoadKw;
		if (Nd.bGenerator && Nd.bHasFuel) { SupplyKW += Nd.CapKw; }
		const int32 Stuck = M->GetHeldJokers();
		if (Stuck > 0)
		{
			const float Meters = Pawn ? static_cast<float>(FVector::Dist2D(Pawn->GetActorLocation(), M->GetActorLocation()) * 0.01) : 0.f;
			if (HeldJokerCount == 0 || Meters < NearestJokerMeters) { NearestJokerMeters = Meters; }
			HeldJokerCount += Stuck;
		}
	}
	const jip::PowerResult R = jip::SolvePower(Nodes);
	float Supplied = 0.f;
	bool bShort = false;
	for (int32 I = 0; I < N; ++I)
	{
		AJIPMachine* M = Machines[I];
		if (M->IsGenerator())
		{
			M->ApplyDraw(R.DrawKw[I], DeltaSeconds);
			Supplied += R.DrawKw[I];
		}
		else if (!Nodes[I].bConveyor)
		{
			M->SetPower(R.Connected[I] != 0, R.Factor[I]);
			bShort |= Nodes[I].LoadKw > 0.f && R.Factor[I] < 1.f;
		}
	}
	// 不足時は届いた電力を出す。別系統の余力で赤表示を消さない
	if (bShort) { SupplyKW = Supplied; }
}

TArray<jip::EMachine> AJIPGameMode::GetBuildableMachines() const
{
	TArray<jip::EMachine> Out;
	for (int32 I = 0; I < jip::NumBuildable; ++I)
	{
		const jip::EMachine Kind = jip::BuildOrder[I];
		if (Skills.Has(SkillFor(Kind))) { Out.Add(Kind); }
	}
	return Out;
}

int64 AJIPGameMode::BuildCostFor(jip::EMachine Kind, float LengthCm) const
{
	int32 Owned = 0;
	for (const AJIPMachine* M : Machines) { if (M && M->GetKind() == Kind) { ++Owned; } }
	return jip::MachineCostCents(Kind, Owned, LengthCm);
}

bool AJIPGameMode::CanBuildAt(jip::EMachine Kind, const FVector& Location, float YawDeg, FString& OutReason, float LengthCm, bool bCheckCost, const AJIPMachine* Ignore) const
{
	const jip::MachineDef& Def = jip::GetMachineDef(Kind);
	const int64 Cost = BuildCostFor(Kind, LengthCm);
	if (!Field) { return false; }
	if (!Skills.Has(SkillFor(Kind)))
	{
		OutReason = BuildTr("Unlock it in the skill tree first.", "先にスキルツリーで開放しよう");
		return false;
	}
	if (bCheckCost && ChipsCents < Cost)
	{
		OutReason = jip::IsJapanese() ? FString::Printf(TEXT("チップが足りない (%s)"), *Money(Cost)) : FString::Printf(TEXT("Not enough chips (%s)"), *Money(Cost));
		return false;
	}
	// 壁・壁ぎわの家具にめり込まない (装置の外形の点がすべて部屋の中にあること)。壁にはぴったり寄せて置ける
	{
		TArray<FVector2D> Pts;
		MachinePoints(Kind, Location, YawDeg, LengthCm, Pts);
		const FBox RoomBox = Field->GetFieldBounds();
		constexpr float WallGap = 4.f;
		for (const FVector2D& P : Pts)
		{
			if (P.X < RoomBox.Min.X + WallGap || P.X > RoomBox.Max.X - WallGap || P.Y < RoomBox.Min.Y + WallGap || P.Y > RoomBox.Max.Y - WallGap)
			{
				OutReason = BuildTr("It would go through the wall.", "壁にめり込む");
				return false;
			}
			if (Environment && Environment->HitsFixture(P, 3.f))
			{
				OutReason = BuildTr("It would overlap the cabinets along the wall.", "壁ぎわの箱に重なる");
				return false;
			}
		}
	}
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	// コンベアは低くてまたげるので、線の上に立っていても引ける
	if (const AJIPCharacter* Player = PC && Kind != jip::EMachine::Conveyor ? Cast<AJIPCharacter>(PC->GetPawn()) : nullptr)
	{
		const UCapsuleComponent* Capsule = Player->GetCapsuleComponent();
		float Radius, HalfHeight;
		Capsule->GetScaledCapsuleSize(Radius, HalfHeight);
		const FVector Local = FRotator(0.f, YawDeg, 0.f).UnrotateVector(Capsule->GetComponentLocation() - Location);
		if (GetDefault<AJIPMachine>(ClassFor(Kind))->OverlapsCapsule(Local, Radius, HalfHeight, LengthCm))
		{
			OutReason = BuildTr("You're standing in the way. Step aside.", "自分に重なる。少し離れよう");
			return false;
		}
	}
	if (Kind == jip::EMachine::Conveyor)
	{
		const FVector Dir = FRotator(0.f, YawDeg, 0.f).Vector();
		if (jip::BeltHitsPile(Field->GetPile(), Location.X, Location.Y, Dir.X, Dir.Y, LengthCm))
		{
			OutReason = BuildTr("Not on the pile. Blow the pile away first.", "山の上には置けない。先に山を崩そう");
			return false;
		}
		const FVector Midpoint = Location + Dir * (LengthCm * 0.5f);
		for (const AJIPMachine* M : Machines)
		{
			if (!M || M == Ignore || !M->IsGenerator()) { continue; }
			// 以前から置けた端の配置は残す。旧判定の内側だけ底面で確かめる。
			if (FVector::Dist2D(M->GetActorLocation(), Midpoint) >= LengthCm * 0.5f + 50.f) { continue; }
			const FRotator GeneratorRotation = M->GetActorRotation();
			const FVector LocalMid = GeneratorRotation.UnrotateVector(Midpoint - M->GetActorLocation());
			const FVector LocalDir = GeneratorRotation.UnrotateVector(Dir);
			if (jip::BeltHitsGenerator(LocalMid.X, LocalMid.Y, LocalDir.X, LocalDir.Y, LengthCm))
			{
				OutReason = BuildTr("Too close to a generator.", "発電機に近すぎる");
				return false;
			}
		}
		return true;
	}
	if (!Field->IsAreaBare(Location, Def.FootprintCm, 0.f, false))
	{
		OutReason = BuildTr("Not on the pile. Blow the pile away first.", "山の上には置けない。先に山を崩そう");
		return false;
	}
	for (const AJIPMachine* M : Machines)
	{
		if (!M || M == Ignore || M->GetKind() == jip::EMachine::Conveyor) { continue; }
		// 装置どうしは、外形の半径の 6 割ずつまで近づけて置ける (ぴったり並べてもよい)
		if (FVector::Dist2D(M->GetActorLocation(), Location) < (Def.FootprintCm + M->GetFootprint()) * 0.6f)
		{
			OutReason = BuildTr("Too close to another machine.", "ほかの装置に近すぎる");
			return false;
		}
	}
	if (Tray && FVector::Dist2D(Tray->GetActorLocation(), Location) < Def.FootprintCm + 90.f)
	{
		OutReason = BuildTr("Too close to the Discard Tray.", "ディスカードトレイに近すぎる");
		return false;
	}
	return true;
}

bool AJIPGameMode::IsInPowerRange(const FVector& Location) const
{
	for (const AJIPMachine* M : Machines)
	{
		if (M && M->IsGenerator() && FVector::Dist2D(M->GetActorLocation(), Location) <= jip::PowerRadiusCm) { return true; }
	}
	return false;
}

bool AJIPGameMode::TryBuildMachine(jip::EMachine Kind, const FVector& Location, float YawDeg, float LengthCm)
{
	if (Phase != EJIPPhase::Playing) { return false; }
	FString Reason;
	if (!CanBuildAt(Kind, Location, YawDeg, Reason, LengthCm))
	{
		JIPAudio::Play(this, EJIPSound::Error, 0.6f);
		if (!Reason.IsEmpty()) { AddToast(Reason, FLinearColor(1.f, 0.6f, 0.4f), 2.5f); }
		return false;
	}
	const int64 PaidNow = BuildCostFor(Kind, LengthCm);   // 追加する前の台数で決める
	AJIPMachine* M = SpawnBuiltMachine(Kind, Location, YawDeg, LengthCm, PaidNow);
	if (!M) { return false; }
	ClearMachineSite(Field, Kind, Location, YawDeg, LengthCm);
	RefreshObstacles();
	RequestAutoSave();
	NoteBuilt(Kind);
	const int64 Cost = M->GetCostCents();
	ChipsCents -= Cost;
	JIPAudio::Play(this, EJIPSound::Buy);
	AddToast(jip::IsJapanese() ? FString::Printf(TEXT("建設: %s (%s)"), *M->GetDisplayName(), *Money(Cost))
		: FString::Printf(TEXT("Built: %s (%s)"), *M->GetDisplayName(), *Money(Cost)), FLinearColor(1.f, 0.85f, 0.4f), 2.f);
	return true;
}

AJIPMachine* AJIPGameMode::SpawnBuiltMachine(jip::EMachine Kind, const FVector& Location, float YawDeg, float LengthCm, int64 Cost)
{
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AJIPMachine* M = GetWorld()->SpawnActor<AJIPMachine>(ClassFor(Kind), Location, FRotator(0.f, YawDeg, 0.f), P);
	if (!M) { return nullptr; }
	if (AJIPConveyor* Cv = Cast<AJIPConveyor>(M)) { Cv->SetLengthCm(LengthCm); }
	M->SetPaidCents(Cost);
	Machines.Add(M);
	return M;
}

void AJIPGameMode::NoteBuilt(jip::EMachine Kind)
{
	MissionEvent(EMissionKind::BuildMachine, static_cast<int32>(Kind));
	++Stats.Builds;
	if (Stats.Builds >= 10) { UnlockAchievement(JIPAch::Machines10); }
	UnlockAchievement(JIPAch::FirstMachine);
	switch (Kind)
	{
	case jip::EMachine::Conveyor: UnlockAchievement(JIPAch::Conveyor); break;
	case jip::EMachine::Generator: UnlockAchievement(JIPAch::Generator); break;
	case jip::EMachine::Collector: UnlockAchievement(JIPAch::Collector); break;
	case jip::EMachine::Sorter: UnlockAchievement(JIPAch::Sorter); break;
	case jip::EMachine::SortBander:
		UnlockAchievement(JIPAch::Sorter);
		break;
	case jip::EMachine::Packer:
		UnlockAchievement(JIPAch::Sorter);
		UnlockAchievement(JIPAch::BoxPacker);   // 箱詰め仕分け機を建てた
		break;
	case jip::EMachine::DroneBase: UnlockAchievement(JIPAch::Drone); break;
	default: break;
	}
}

// ---- コンベア: 始点から終点まで ----
void AJIPGameMode::PlanConveyorRun(const FVector& A, const FVector& B, TArray<FJIPConveyorSeg>& Out) const
{
	Out.Reset();
	const FVector D(B.X - A.X, B.Y - A.Y, 0.f);
	const float Len = static_cast<float>(D.Size());
	if (Len < 1.f) { return; }
	const FVector Dir = D / Len;
	const int32 N = FMath::Max(1, FMath::CeilToInt(Len / jip::ConveyorLengthCm - 0.001f));
	const float SegLen = Len / static_cast<float>(N);
	const float Yaw = static_cast<float>(Dir.Rotation().Yaw);
	for (int32 I = 0; I < N; ++I)
	{
		FJIPConveyorSeg S;
		S.Start = FVector(A.X, A.Y, A.Z) + Dir * (SegLen * static_cast<float>(I));
		S.Yaw = Yaw;
		S.Length = SegLen;
		Out.Add(S);
	}
}

bool AJIPGameMode::CanStartConveyorAt(const FVector& Point, FString& OutReason) const
{
	if (!Field) { return false; }
	if (!Skills.Has(jip::ESkill::Conveyor))
	{
		OutReason = BuildTr("Unlock the Collector in the skill tree first.", "先にスキルツリーで回収機を開放しよう");
		return false;
	}
	const FBox RoomBox = Field->GetFieldBounds();
	if (Point.X < RoomBox.Min.X + 20.f || Point.X > RoomBox.Max.X - 20.f || Point.Y < RoomBox.Min.Y + 20.f || Point.Y > RoomBox.Max.Y - 20.f)
	{
		OutReason = BuildTr("It would go through the wall.", "壁にめり込む");
		return false;
	}
	const jip::PileModel& Pile = Field->GetPile();
	if (Pile.HeightAt(static_cast<float>(Point.X), static_cast<float>(Point.Y)) > Pile.Config().FloorZ + 0.3f)
	{
		OutReason = BuildTr("Not on the pile. Blow the pile away first.", "山の上には置けない。先に山を崩そう");
		return false;
	}
	return true;
}

bool AJIPGameMode::CanBuildConveyorRun(const FVector& A, const FVector& B, FString& OutReason, int64& OutCost) const
{
	OutCost = 0;
	TArray<FJIPConveyorSeg> Segs;
	PlanConveyorRun(A, B, Segs);
	const float Len = static_cast<float>(FVector::Dist2D(A, B));
	if (Segs.Num() == 0 || Len < jip::ConveyorMinLengthCm)
	{
		OutReason = BuildTr("Too short. Move the aim farther from the start.", "短すぎる。照準を始点から離そう");
		return false;
	}
	int32 Owned = 0;
	for (const AJIPMachine* M : Machines) { if (M && M->GetKind() == jip::EMachine::Conveyor) { ++Owned; } }
	for (int32 I = 0; I < Segs.Num(); ++I) { OutCost += jip::MachineCostCents(jip::EMachine::Conveyor, Owned + I, Segs[I].Length); }
	for (const FJIPConveyorSeg& S : Segs)
	{
		// 費用は全体で確かめるので、1本ずつの確認では費用を見ない
		FString Reason;
		if (!CanBuildAt(jip::EMachine::Conveyor, S.Start, S.Yaw, Reason, S.Length, false))
		{
			OutReason = Reason;
			return false;
		}
	}
	if (ChipsCents < OutCost)
	{
		OutReason = jip::IsJapanese() ? FString::Printf(TEXT("チップが足りない (%s)"), *Money(OutCost)) : FString::Printf(TEXT("Not enough chips (%s)"), *Money(OutCost));
		return false;
	}
	return true;
}

bool AJIPGameMode::TryBuildConveyorRun(const FVector& A, const FVector& B)
{
	if (Phase != EJIPPhase::Playing) { return false; }
	FString Reason;
	int64 Cost = 0;
	if (!CanBuildConveyorRun(A, B, Reason, Cost))
	{
		JIPAudio::Play(this, EJIPSound::Error, 0.6f);
		if (!Reason.IsEmpty()) { AddToast(Reason, FLinearColor(1.f, 0.6f, 0.4f), 2.5f); }
		return false;
	}
	TArray<FJIPConveyorSeg> Segs;
	PlanConveyorRun(A, B, Segs);
	const int32 OriginalCount = Machines.Num();
	int64 Paid = 0;
	for (const FJIPConveyorSeg& S : Segs)
	{
		const int64 C = BuildCostFor(jip::EMachine::Conveyor, S.Length);
		if (!SpawnBuiltMachine(jip::EMachine::Conveyor, S.Start, S.Yaw, S.Length, C))
		{
			while (Machines.Num() > OriginalCount) { Machines.Pop(EAllowShrinking::No)->Destroy(); }
			JIPAudio::Play(this, EJIPSound::Error, 0.6f);
			AddToast(BuildTr("Couldn't build the conveyor.", "コンベアを建設できなかった"), FLinearColor(1.f, 0.6f, 0.4f), 2.5f);
			return false;
		}
		Paid += C;
	}
	// 全区間を作れたときだけ、床の札をよけて精算する
	for (const FJIPConveyorSeg& S : Segs) { ClearMachineSite(Field, jip::EMachine::Conveyor, S.Start, S.Yaw, S.Length); }
	ChipsCents -= Paid;
	RefreshObstacles();
	RequestAutoSave();
	NoteBuilt(jip::EMachine::Conveyor);
	JIPAudio::Play(this, EJIPSound::Buy);
	const float Meters = static_cast<float>(FVector::Dist2D(A, B)) / 100.f;
	AddToast(jip::IsJapanese() ? FString::Printf(TEXT("建設: コンベア %.1fm (%s)"), Meters, *Money(Paid))
		: FString::Printf(TEXT("Built: Conveyor %.1f m (%s)"), Meters, *Money(Paid)), FLinearColor(1.f, 0.85f, 0.4f), 2.f);
	return true;
}

bool AJIPGameMode::FindConveyorSnap(const FVector& Aim, bool bStart, const FVector& From, FVector& OutPoint, const AJIPMachine* Ignore) const
{
	constexpr float SnapCm = 70.f;
	float Best = SnapCm;
	bool bFound = false;
	TArray<FVector> Ports;
	for (const AJIPMachine* M : Machines)
	{
		if (!M || M == Ignore) { continue; }
		const AJIPConveyor* Cv = Cast<AJIPConveyor>(M);
		FVector P;
		if (Cv)
		{
			// コンベア: 始点なら奥の端の先、終点なら手前の端 (つなぎ目がぴったり重なる)
			P = bStart ? Cv->GetActorLocation() + Cv->GetActorForwardVector() * Cv->GetLengthCm() : Cv->GetActorLocation();
			const float D = static_cast<float>(FVector::Dist2D(P, Aim));
			if (bStart && Cv->GetSink() && Cv->GetSink() != Ignore) { continue; }
			if (D < Best) { Best = D; OutPoint = FVector(P.X, P.Y, Aim.Z); bFound = true; }
			continue;
		}
		Ports.Reset();
		if (bStart) { M->GetOutputPorts(Ports); } else { M->GetInputPorts(Ports); }
		for (const FVector& Pt : Ports)
		{
			const float D = static_cast<float>(FVector::Dist2D(Pt, Aim));
			if (D >= Best) { continue; }
			if (bStart && Machines.ContainsByPredicate([M, Ignore](const TObjectPtr<AJIPMachine>& Other)
			{
				const AJIPConveyor* Belt = Cast<AJIPConveyor>(Other.Get());
				return Belt && Belt != Ignore && Belt->GetSource() == M;
			})) { continue; }
			Best = D; OutPoint = FVector(Pt.X, Pt.Y, Aim.Z); bFound = true;
		}
	}
	// 終点: 納品ボックス (台の縁に、始点の側から入る)
	if (!bStart && !bFound && Tray)
	{
		const FVector T = Tray->GetDeliveryPoint();
		if (FVector::Dist2D(T, Aim) < 160.f)
		{
			FVector Dir(From.X - T.X, From.Y - T.Y, 0.f);
			if (Dir.SizeSquared() < 1.f) { Dir = FVector(Aim.X - T.X, Aim.Y - T.Y, 0.f); }
			Dir = Dir.GetSafeNormal();
			OutPoint = FVector(T.X + Dir.X * 70.f, T.Y + Dir.Y * 70.f, Aim.Z);
			bFound = true;
		}
	}
	return bFound;
}

void AJIPGameMode::ShowConveyorGhost(const FVector& A, const FVector* B, bool bValid, bool bSnapA, bool bSnapB)
{
	if (!BuildGhost) { return; }
	TArray<FJIPConveyorSeg> Segs;
	if (B) { PlanConveyorRun(A, *B, Segs); }
	BuildGhost->ShowConveyorRun(A, Segs, bValid, bSnapA, bSnapB);
}

bool AJIPGameMode::TryDemolish(AJIPMachine* Machine)
{
	if (Phase != EJIPPhase::Playing || !Machine) { return false; }
	// 撤去すると、建てたときに払った額を全額返す (置き直しで損をしない)
	const int64 Refund = Machine->GetCostCents();
	ChipsCents += Refund;

	// 中のカード (回収機の箱・ベルトの上・仕分け機の樽など) は、その場に散らばる。帯付きセット・箱は52枚にほどけて散らばる
	TArray<jip::Card> Spill;
	Machine->DrainCards(Spill);
	const int32 NumSpilled = SpillCards(Spill, Machine->GetActorLocation(), FMath::Max(40.f, Machine->GetFootprint() * 0.6f));
	AddToast(jip::IsJapanese() ? FString::Printf(TEXT("撤去: %s (+%s)%s"), *Machine->GetDisplayName(), *Money(Refund), NumSpilled > 0 ? *FString::Printf(TEXT("  カード %d枚が散らばった"), NumSpilled) : TEXT(""))
		: FString::Printf(TEXT("Removed: %s (+%s)%s"), *Machine->GetDisplayName(), *Money(Refund), NumSpilled > 0 ? *FString::Printf(TEXT("  %d cards spilled"), NumSpilled) : TEXT("")), FLinearColor(0.8f, 0.8f, 0.8f), 2.5f);
	Machines.Remove(Machine);
	Machine->Destroy();
	RefreshObstacles();
	RequestAutoSave();
	JIPAudio::Play(this, EJIPSound::Chip, 0.6f);
	return true;
}

bool AJIPGameMode::TryMoveMachine(AJIPMachine* Machine, const FVector& Location, float YawDeg)
{
	if (Phase != EJIPPhase::Playing || !Machine) { return false; }
	const AJIPConveyor* Cv = Cast<AJIPConveyor>(Machine);
	const float Len = Cv ? Cv->GetLengthCm() : jip::ConveyorLengthCm;
	FString Reason;
	if (!CanBuildAt(Machine->GetKind(), Location, YawDeg, Reason, Len, false, Machine))
	{
		JIPAudio::Play(this, EJIPSound::Error, 0.6f);
		if (!Reason.IsEmpty()) { AddToast(Reason, FLinearColor(1.f, 0.6f, 0.4f), 2.5f); }
		return false;
	}
	if (!Machine->SetActorLocationAndRotation(Location, FRotator(0.f, YawDeg, 0.f), false, nullptr, ETeleportType::TeleportPhysics)) { return false; }
	if (AJIPDroneBase* Base = Cast<AJIPDroneBase>(Machine)) { Base->Recall(); }
	ClearMachineSite(Field, Machine->GetKind(), Location, YawDeg, Len);
	RefreshObstacles();
	RequestAutoSave();
	JIPAudio::Play(this, EJIPSound::UIMove, 0.7f, 1.1f);
	AddToast(jip::IsJapanese() ? FString::Printf(TEXT("移動: %s"), *Machine->GetDisplayName()) : FString::Printf(TEXT("Moved: %s"), *Machine->GetDisplayName()), FLinearColor(0.7f, 0.92f, 1.f), 2.f);
	return true;
}

AJIPMachine* AJIPGameMode::FindMachineAt(const FVector& Point, float Margin) const
{
	AJIPMachine* Best = nullptr;
	float BestD = TNumericLimits<float>::Max();
	for (AJIPMachine* M : Machines)
	{
		if (!M) { continue; }
		const float D = static_cast<float>(FVector::Dist2D(M->GetActorLocation(), Point));
		if (D < M->GetFootprint() + Margin && D < BestD) { BestD = D; Best = M; }
	}
	return Best;
}

bool AJIPGameMode::InteractMachines(const FVector& PlayerLocation)
{
	if (Phase != EJIPPhase::Playing) { return false; }
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	const AJIPCharacter* Ch = PC ? Cast<AJIPCharacter>(PC->GetPawn()) : nullptr;
	AJIPMachine* Target = Ch ? Ch->GetInteractionMachine(PlayerLocation) : nullptr;
	return Target && Target->Interact(this, PlayerLocation);
}

FString AJIPGameMode::GetMachinePrompt(const FVector& PlayerLocation) const
{
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	const AJIPCharacter* Ch = PC ? Cast<AJIPCharacter>(PC->GetPawn()) : nullptr;
	const AJIPMachine* Target = Ch ? Ch->GetInteractionMachine(PlayerLocation) : nullptr;
	return Target ? Target->GetPrompt(this, PlayerLocation) : FString();
}

void AJIPGameMode::ShowBuildGhost(jip::EMachine Kind, const FVector& Location, float YawDeg, bool bValid, float LengthCm)
{
	if (BuildGhost) { BuildGhost->Show(Kind, Location, YawDeg, bValid, LengthCm); }
}

void AJIPGameMode::ShowRangeRing(const FVector& Center, float Radius, bool bPower)
{
	if (RangeRing) { RangeRing->ShowRing(Center, Radius, bPower); }
}

void AJIPGameMode::HideRangeRing()
{
	if (RangeRing) { RangeRing->Hide(); }
}

void AJIPGameMode::HideBuildGhost()
{
	if (BuildGhost) { BuildGhost->Hide(); }
}

// ---- 納品ボックスへの自動納品 ----
void AJIPGameMode::DeliverCard(const jip::Card& C, bool bByMachine)
{
	if (C.IsJoker())
	{
		// 間違って納品ボックスに入ったジョーカーは売らない。ロストさせず、山の中のランダムな場所へ戻す (まだ見つけたことにはならない)
		// Field の実体は書き込み可能だが、山の取得口は const だけ
		if (Field && (Field->ReburyJoker(C.JokerId)
			|| jip::ReburyRemaining(const_cast<jip::PileModel&>(Field->GetPile()), C.JokerId, FPlatformTime::Cycles64())))
		{
			// 別の地上札に目印を移せなければ、案内をやり直す。
			if (bGuideJokerChecked && FoundJokers.IsEmpty() && (DroppedGuideId == 0 || DroppedGuideId == C.JokerId))
			{
				DroppedGuideId = 0;
				bGuideJokerChecked = Field->FindLiveJoker(GuideJokerPos);
				bGuideRetry = !bGuideJokerChecked;
				GuideJokerTimer = 0.f;
			}
			AddToast(jip::IsJapanese() ? TEXT("ジョーカーが紛れ込んでいた! 山の中のどこかへ戻った") : TEXT("A Joker slipped in! It went back into the pile."), FLinearColor(1.f, 0.7f, 0.3f), 3.5f);
		}
		else
		{
			OnJokerFound(C.JokerId);   // 山へ戻せなかったときは、ロストさせず見つけたことにする
		}
		return;
	}
	(bByMachine ? PendingMachine : PendingManual).push_back(C);
}

bool AJIPGameMode::ToggleMachineEnabled(AJIPMachine* Machine)
{
	if (Phase != EJIPPhase::Playing || !Machine || !Machine->NeedsPower()) { return false; }
	Machine->SetEnabled(!Machine->IsEnabled());
	if (!Machine->IsEnabled())
	{
		if (AJIPDroneBase* Base = Cast<AJIPDroneBase>(Machine)) { Base->Recall(); }
	}
	JIPAudio::Play(this, EJIPSound::UIMove, 0.6f, Machine->IsEnabled() ? 1.2f : 0.8f);
	AddToast(jip::IsJapanese() ? FString::Printf(TEXT("%s: %s"), *Machine->GetDisplayName(), Machine->IsEnabled() ? TEXT("ON") : TEXT("OFF"))
		: FString::Printf(TEXT("%s: %s"), *Machine->GetDisplayName(), Machine->IsEnabled() ? TEXT("ON") : TEXT("OFF")), Machine->IsEnabled() ? FLinearColor(0.5f, 1.f, 0.6f) : FLinearColor(0.8f, 0.8f, 0.8f), 1.5f);
	return true;
}

bool AJIPGameMode::ShouldMuteChipTick() const
{
	if (!Tray || Elapsed - LastMachineDeliveryTime > 3.0) { return false; }
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	return !Pawn || !Tray->IsInReach(Pawn->GetActorLocation());
}

void AJIPGameMode::CollectTrayCards()
{
	if (!Tray || !Field) { return; }
	// 天板の真上だけ。横や下から当たった札は台に跳ね返される。
	const FVector P = Tray->GetDeliveryPoint();
	TArray<jip::Card> Near;
	Field->TakeAwakeCardsOverBox(Tray->GetActorLocation(), 91.f, 51.f, FMath::DegreesToRadians(static_cast<float>(Tray->GetActorRotation().Yaw)),
		static_cast<float>(P.Z) - 12.f, static_cast<float>(P.Z) + 150.f, 64, Near);
	for (const jip::Card& C : Near) { DeliverCard(C, false); }
}

void AJIPGameMode::TickDeliveries(float DeltaSeconds)
{
	if (!Tray || !Field) { return; }
	// 納品の音は、納品ボックスの範囲 (黄色い輪) から出たら、鳴っている途中でも止める
	if (DeliverySound.IsValid())
	{
		const APlayerController* SoundPC = GetWorld()->GetFirstPlayerController();
		const APawn* SoundPawn = SoundPC ? SoundPC->GetPawn() : nullptr;
		if (!SoundPawn || !Tray->IsInReach(SoundPawn->GetActorLocation())) { DeliverySound->Stop(); DeliverySound.Reset(); }
	}

	// 0.6秒ごとにまとめて売る。機械 (コンベア) と手持ち・投げたぶんは、文字の色を変える
	if (Phase != EJIPPhase::Playing || bShowOptions) { return; }
	// 空転中の待ち時間は1回分まで。精算時は端数を次へ回す
	DeliveryTimer = FMath::Min(DeliveryTimer, 0.6f) + DeltaSeconds;
	if (DeliveryTimer + 1.e-6f < 0.6f || (PendingMachine.empty() && PendingManual.empty())) { return; }
	DeliveryTimer = FMath::Max(0.f, DeliveryTimer - 0.6f);
	auto Flush = [this](std::vector<jip::Card>& List, const FColor& Color, float HeightOffset, bool bFromMachine)
	{
		if (List.empty()) { return; }
		const bool bCollectorSale = bFromMachine && std::any_of(List.begin(), List.end(), jip::FromCollector);
		const jip::SaleResult S = SellAndCredit(List, bFromMachine);
		List.clear();
		const int64 Got = S.TotalCents;
		MissionEvent(EMissionKind::Deliver);
		if (bCollectorSale && Got > 0) { MissionEvent(EMissionKind::ConveyorDeliver); }
		UnlockAchievement(JIPAch::FirstSale);
		NoteCardsSold(S.LooseCards + (S.MixedSets + S.SameBackSets + S.BandedSets + S.Boxes) * 52);
		if (S.Boxes > 0) { UnlockAchievement(JIPAch::BoxSold); }
		Tray->PlayPayout(Got);
		if (bFromMachine) { LastMachineDeliveryTime = Elapsed; }
		// 音は、納品ボックスの黄色い範囲 (Q で操作できる範囲) の中にいるときだけ。外に出たら無音
		{
			const APlayerController* SoundPC = GetWorld()->GetFirstPlayerController();
			const APawn* SoundPawn = SoundPC ? SoundPC->GetPawn() : nullptr;
			if (SoundPawn && Tray->IsInReach(SoundPawn->GetActorLocation())) { DeliverySound = JIPAudio::PlayStoppable(this, EJIPSound::Chip, 0.4f); }
		}
		Tray->PopReward(FString::Printf(TEXT("+%s"), *Money(Got)), Color, HeightOffset);
	};
	Flush(PendingMachine, FColor(90, 200, 255), 0.f, true);   // 機械・コンベアからの納品 = 水色
	Flush(PendingManual, FColor(255, 215, 90), 28.f, false);   // 投げた・手持ちからの納品 = 金色
}

bool AJIPGameMode::TryInspectJokerInView(const FVector& Origin, const FVector& Dir)
{
	const int32 I = GetJokerScreenInView(Origin, Dir);
	if (I < 0) { return false; }
	InspectIndex = I;
	bShowInspect = true;
	bShowTree = false;
	bShowCodex = false;
	InspectOpenTime = static_cast<float>(FPlatformTime::Seconds());
	JIPAudio::Play(this, EJIPSound::UIOpen, 0.8f, 1.1f);
	return true;
}

int32 AJIPGameMode::GetJokerScreenInView(const FVector& Origin, const FVector& Dir) const
{
	if (Phase != EJIPPhase::Playing || !Environment || FoundJokers.Num() == 0) { return -1; }
	const int32 I = Environment->FindJokerScreenUnderRay(Origin, Dir, 1200.f);
	return (I >= 0 && I < FoundJokers.Num()) ? I : -1;
}

void AJIPGameMode::InspectStep(int32 Dir)
{
	const int32 N = FoundJokers.Num();
	if (N <= 1) { return; }
	InspectIndex = (InspectIndex + Dir + N) % N;
	InspectOpenTime = static_cast<float>(FPlatformTime::Seconds());
	JIPAudio::Play(this, EJIPSound::UIMove, 0.6f);
}

void AJIPGameMode::SpawnTestJoker()
{
	UE_LOG(LogJIP, Log, TEXT("SpawnTestJoker: phase=%d"), static_cast<int>(Phase));
	if (Phase != EJIPPhase::Playing || !Field) { return; }
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	const AJIPCharacter* Ch = PC ? Cast<AJIPCharacter>(PC->GetPawn()) : nullptr;
	if (!Ch) { return; }
	const FVector Dir = Ch->GetViewDirection();
	FVector Pos;
	bTestBeacon = true;   // 目印は出しっぱなし (ジョーカーを見つけるまで)
	if (Field->DropTestJoker(Ch->GetActorLocation(), FVector2D(Dir.X, Dir.Y), Pos))
	{
		UE_LOG(LogJIP, Log, TEXT("SpawnTestJoker: dropped at %s"), *Pos.ToString());
		AddToast(jip::IsJapanese() ? TEXT("[テスト] ジョーカーを前方の山の上に出した") : TEXT("[TEST] A Joker was dropped on the pile ahead."), FLinearColor(1.f, 0.85f, 0.3f), 3.f);
	}
	else
	{
		AddToast(jip::IsJapanese() ? TEXT("[テスト] 出せるジョーカーが残っていない (目印だけ出す)") : TEXT("[TEST] No Joker left to drop (beacon only)."), FLinearColor(1.f, 0.6f, 0.4f), 3.f);
	}
	JIPAudio::Play(this, EJIPSound::Chip, 0.7f);
}

bool AJIPGameMode::GetTestBeacon(FVector& Out) const
{
	if (!bTestBeacon || !Field) { return false; }
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!Pawn) { return false; }
	float Dist = 0.f;
	return Field->FindNearestJoker(Pawn->GetActorLocation(), 1.0e7f, Out, Dist);
}

void AJIPGameMode::GrantTestChips()
{
	if (Phase != EJIPPhase::Playing) { return; }
	ChipsCents += 10000000;   // $100,000
	JIPAudio::Play(this, EJIPSound::Chip, 0.7f);
}

// ---- 見た目の確認用: 全部の装置を並べて、近くから撮影する ----
void AJIPGameMode::TickShowcase(float DeltaSeconds, APlayerController* PC, AJIPCharacter* Ch)
{
	ShowcaseTime += DeltaSeconds;
	if (!bShowcaseSpawned)
	{
		if (ShowcaseTime < 2.f) { return; }
		bShowcaseSpawned = true;
		ShowcaseTime = 0.f;
		const FBox B = Field->GetFieldBounds();
		const float X = static_cast<float>(B.Min.X) + 320.f;
		struct FSpec { jip::EMachine Kind; float Y; float Yaw; const TCHAR* Name; };
		const FSpec Specs[] = {
			{ jip::EMachine::Generator, -900.f, 0.f, TEXT("Generator") },
			{ jip::EMachine::Collector, -700.f, 0.f, TEXT("Collector") },
			{ jip::EMachine::Sorter, -450.f, 0.f, TEXT("Sorter") },
			{ jip::EMachine::Bander, -200.f, 0.f, TEXT("Bander") },
			{ jip::EMachine::Packer, 50.f, 0.f, TEXT("Packer") },
			{ jip::EMachine::SortBander, 300.f, 0.f, TEXT("SortBander") },
			{ jip::EMachine::DroneBase, 560.f, 0.f, TEXT("DroneBase") },
		};
		FActorSpawnParameters P;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		for (const FSpec& Sp : Specs)
		{
			const FVector Loc(X, Sp.Y, 0.f);
			AJIPMachine* M = GetWorld()->SpawnActor<AJIPMachine>(ClassFor(Sp.Kind), Loc, FRotator(0.f, Sp.Yaw, 0.f), P);
			if (M)
			{
				Machines.Add(M);
				// 樽の中身と、止まったジョーカーの見え方も撮る
				for (int32 I = 0; I < 400; ++I)
				{
					jip::Card C;
					C.Suit = static_cast<uint8>(I % 4); C.Rank = static_cast<uint8>(1 + I % 13); C.Back = static_cast<uint8>(I % 4);
					if (I < 2) { C.Kind = static_cast<uint8>(jip::ECardKind::Joker); C.JokerId = static_cast<uint8>(1 + I * 4); }
					M->AcceptInput(C, {});
				}
			}
			ShowViews.Add({ FString(Sp.Name) + TEXT("_front"), Loc + FVector(330.f, 0.f, 150.f), Loc + FVector(0.f, 0.f, 45.f) });
			ShowViews.Add({ FString(Sp.Name) + TEXT("_angle"), Loc + FVector(230.f, 250.f, 130.f), Loc + FVector(0.f, 0.f, 45.f) });
			if (Sp.Kind == jip::EMachine::Sorter || Sp.Kind == jip::EMachine::SortBander) { ShowViews.Add({ FString(Sp.Name) + TEXT("_close"), Loc + FVector(125.f, -60.f, 125.f), Loc + FVector(0.f, -18.f, 42.f) }); }
		}
		const FVector ConvLoc(X, 760.f, 0.f);
		if (AJIPMachine* Cv = GetWorld()->SpawnActor<AJIPMachine>(ClassFor(jip::EMachine::Conveyor), ConvLoc, FRotator(0.f, 90.f, 0.f), P)) { Machines.Add(Cv); }
		ShowViews.Add({ TEXT("Conveyor_side"), ConvLoc + FVector(190.f, 110.f, 120.f), ConvLoc + FVector(0.f, 120.f, 15.f) });
		ShowViews.Add({ TEXT("Conveyor_end"), ConvLoc + FVector(70.f, -70.f, 90.f), ConvLoc + FVector(0.f, 60.f, 15.f) });
		if (Tray)
		{
			const FVector T = Tray->GetActorLocation();
			const FVector Dir = (FVector(B.GetCenter().X, B.GetCenter().Y, 0.f) - FVector(T.X, T.Y, 0.f)).GetSafeNormal();
			const FVector Rt(-Dir.Y, Dir.X, 0.f);
			ShowViews.Add({ TEXT("Tray_angle"), T + Dir * 190.f + Rt * 130.f + FVector(0.f, 0.f, 160.f), T + FVector(0.f, 0.f, 80.f) });
			ShowViews.Add({ TEXT("Tray_top"), T + Dir * 120.f + FVector(0.f, 0.f, 200.f), T + FVector(0.f, 0.f, 92.f) });
		}
		if (Environment && Environment->GetCabinets().Num() > 0)
		{
			const FVector Cb = Environment->GetCabinets()[0];
			ShowViews.Add({ TEXT("Cabinet_front"), Cb + FVector(-190.f, 0.f, 20.f), Cb + FVector(0.f, 0.f, 20.f) });
			ShowViews.Add({ TEXT("Cabinet_angle"), Cb + FVector(-170.f, -120.f, 40.f), Cb + FVector(0.f, 10.f, 10.f) });
		}
		RefreshObstacles();
		return;
	}
	const float Slot = 1.4f;
	const int32 Shot = static_cast<int32>(ShowcaseTime / Slot);
	const float InSlot = ShowcaseTime - Shot * Slot;
	if (Shot >= ShowViews.Num())
	{
		AutoTestFinish();
		return;
	}
	if (ShowcaseTeleported != Shot)
	{
		ShowcaseTeleported = Shot;
		const FShowView& V = ShowViews[Shot];
		Ch->SetActorLocation(V.Cam - FVector(0.f, 0.f, 64.f), false, nullptr, ETeleportType::TeleportPhysics);
		PC->SetControlRotation((V.Target - V.Cam).Rotation());
	}
	if (InSlot > 1.0f && ShowcaseShot != Shot)
	{
		ShowcaseShot = Shot;
		AutoTestShot(TEXT("show_") + ShowViews[Shot].Name);
	}
}

// ---- ストア用の画像・トレーラー用の映像: 約60秒の流れ (時間で駆動。-benchmark -fps=30 -dumpmovie と組み合わせると固定フレームで連番が取れる) ----
void AJIPGameMode::TickStoreShots(float DeltaSeconds, APlayerController* PC, AJIPCharacter* Ch)
{
	StoreTime += DeltaSeconds;
	const float T = StoreTime - 3.f;   // 読み込みの落ち着きを待つ
	if (T < 0.f || !SaveData) { return; }

	// 区間 [A,B] のなかの 0..1
	auto Seg = [T](float A, float B) { return FMath::Clamp((T - A) / (B - A), 0.f, 1.f); };
	auto Smooth = [](float X) { return X * X * (3.f - 2.f * X); };
	auto SetCam = [PC, Ch](const FVector& Pos, const FVector& Target)
	{
		Ch->SetActorLocation(Pos - FVector(0.f, 0.f, 64.f), false, nullptr, ETeleportType::TeleportPhysics);
		PC->SetControlRotation((Target - Pos).Rotation());
	};
	// 指定の時刻をまたいだ瞬間に 1 回だけ撮る
	auto ShotAt = [this, T, DeltaSeconds](float At, const TCHAR* Name)
	{
		if (T >= At && T - DeltaSeconds < At) { AutoTestShot(Name); }
	};
	auto Scene = [this, T](float A, float B, int32 Id) { const bool bIn = T >= A && T < B; if (bIn && StoreScene < Id) { StoreScene = Id; } return bIn; };

	const FBox FB = Field->GetFieldBounds();
	const FVector C = FB.GetCenter();
	const float Top = Field->GetPile().MaxTopZ();
	const float EdgeX = PileCfg.OriginX + static_cast<float>(PileCfg.CellsX) * PileCfg.CellSize * 0.2f;
	const float OX = PileCfg.OriginX;

	// A: 山の全景 (HUD なし)
	if (Scene(0.f, 8.f, 0))
	{
		SaveData->Options.bHideHud = true;
		const float K = Smooth(Seg(0.f, 8.f));
		SetCam(FVector(OX - 150.f, FMath::Lerp(-90.f, 90.f, K), FMath::Lerp(120.f, 190.f, K)), FVector(C.X, C.Y, Top * 0.45f));
		ShotAt(3.f, TEXT("01_mountain"));
	}
	// B: 山の表面へ近づく
	else if (Scene(8.f, 15.f, 1))
	{
		const float K = Smooth(Seg(8.f, 15.f));
		const float X = FMath::Lerp(EdgeX - 250.f, EdgeX, K);
		const float Y = FMath::Lerp(-70.f, 70.f, K);
		SetCam(FVector(X, Y, Field->GetGroundHeight(X, Y) + 100.f), FVector(EdgeX + 150.f, 0.f, Field->GetGroundHeight(EdgeX + 150.f, 0.f)));
		ShotAt(13.f, TEXT("02_close_up"));
	}
	// C: ブロワーで吹き飛ばす (HUD あり)
	else if (Scene(15.f, 23.f, 2))
	{
		SaveData->Options.bHideHud = false;
		if (StoreScene == 2 && T - DeltaSeconds < 15.f) { Ch->SelectHotbar(AJIPCharacter::SlotBlower); }
		const float Sweep = FMath::Sin(Seg(15.f, 23.f) * 6.2832f * 1.5f) * 70.f;
		SetCam(FVector(EdgeX, 0.f, Field->GetGroundHeight(EdgeX, 0.f) + 100.f), FVector(EdgeX + 150.f, Sweep, Field->GetGroundHeight(EdgeX + 150.f, Sweep) - 10.f));
		Ch->UseHeld(DeltaSeconds, false);
		ShotAt(20.f, TEXT("03_blow"));
	}
	// D: 掃除機で吸い込む
	else if (Scene(23.f, 29.f, 3))
	{
		if (T - DeltaSeconds < 23.f) { Ch->SelectHotbar(AJIPCharacter::SlotVacuum); }
		const float Sweep = FMath::Sin(Seg(23.f, 29.f) * 6.2832f) * 60.f;
		SetCam(FVector(EdgeX, 0.f, Field->GetGroundHeight(EdgeX, 0.f) + 100.f), FVector(EdgeX + 120.f, Sweep, Field->GetGroundHeight(EdgeX + 120.f, Sweep)));
		Ch->UseHeld(DeltaSeconds, false);
		ShotAt(27.f, TEXT("04_vacuum"));
	}
	// E: 納品ボックスで売る
	else if (Scene(29.f, 36.f, 4))
	{
		if (Tray)
		{
			const FVector Tp = Tray->GetActorLocation();
			const float K = Smooth(Seg(29.f, 36.f));
			SetCam(Tp + FVector(FMath::Lerp(200.f, 150.f, K), FMath::Lerp(-40.f, 40.f, K), 150.f), Tp + FVector(0.f, 0.f, 80.f));
			if (T >= 31.f && T - DeltaSeconds < 31.f) { SellHeldAtTray(Ch->GetActorLocation()); }
			ShotAt(33.f, TEXT("05_selling"));
		}
	}
	// F: 工場 (機械を並べて、横へゆっくり移動)
	else if (Scene(36.f, 44.f, 5))
	{
		SaveData->Options.bHideHud = true;
		if (T - DeltaSeconds < 36.f) { Ch->SelectHotbar(AJIPCharacter::SlotThrow); }   // 手に持つ道具を、カードだけにする
		if (!bStoreMachinesSpawned)
		{
			bStoreMachinesSpawned = true;
			const float X = static_cast<float>(FB.Min.X) + 320.f;
			struct FSpec { jip::EMachine Kind; float Y; };
			const FSpec Specs[] = {
				{ jip::EMachine::Generator, -900.f }, { jip::EMachine::Collector, -700.f }, { jip::EMachine::Sorter, -450.f },
				{ jip::EMachine::SortBander, -200.f }, { jip::EMachine::Packer, 50.f }, { jip::EMachine::DroneBase, 330.f },
			};
			FActorSpawnParameters P;
			P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			for (const FSpec& Sp : Specs)
			{
				if (AJIPMachine* M = GetWorld()->SpawnActor<AJIPMachine>(ClassFor(Sp.Kind), FVector(X, Sp.Y, 0.f), FRotator::ZeroRotator, P)) { Machines.Add(M); }
			}
			RefreshObstacles();
		}
		const float X = static_cast<float>(FB.Min.X) + 320.f;
		const float K = Smooth(Seg(36.f, 44.f));
		const float Y = FMath::Lerp(-1050.f, 450.f, K);
		SetCam(FVector(X + 420.f, Y - 120.f, 170.f), FVector(X, Y + 260.f, 50.f));
		ShotAt(40.f, TEXT("06_factory"));
	}
	// G: スロットマシンに飾られたジョーカー → 拡大
	else if (Scene(44.f, 52.f, 6))
	{
		if (Environment && Environment->GetCabinets().Num() > 3)
		{
			if (T - DeltaSeconds < 44.f)
			{
				FoundJokers = { 4, 10, 6, 9, 1, 2, 3, 5, 7, 8 };
				Environment->SetJokerDisplay(FoundJokers, Field);
			}
			const TArray<FVector>& Cabs = Environment->GetCabinets();
			const FVector Cab = Cabs[1];
			if (T < 48.f)
			{
				const float K = Smooth(Seg(44.f, 48.f));
				const FVector A = Cabs[0], B = Cabs.Last();
				const FVector Mid = FMath::Lerp(A, B, K);
				SetCam(Mid + FVector(-330.f, 0.f, -10.f), Mid + FVector(-40.f, 0.f, 0.f));
				ShotAt(46.f, TEXT("07_slot_machines"));
			}
			else
			{
				SetCam(Cab + FVector(-330.f, 40.f, -20.f), Cab + FVector(-40.f, 0.f, 0.f));
				if (T >= 48.6f && T - DeltaSeconds < 48.6f) { TryInspectJokerInView(Ch->GetViewLocation(), Ch->GetViewDirection()); }
				if (T >= 50.4f && T - DeltaSeconds < 50.4f) { InspectStep(1); }
				ShotAt(50.f, TEXT("08_joker_inspect"));
				ShotAt(51.8f, TEXT("08b_joker_inspect"));
			}
		}
	}
	// H: スキルツリー
	else if (Scene(52.f, 56.f, 7))
	{
		if (T - DeltaSeconds < 52.f) { CloseInspect(); ChipsCents = 100000; ToggleTree(); }
		ShotAt(54.f, TEXT("09_skill_tree"));
	}
	// I: 図鑑
	else if (Scene(56.f, 60.f, 8))
	{
		if (T - DeltaSeconds < 56.f) { ToggleTree(); ToggleCodex(); }
		ShotAt(58.f, TEXT("10_codex"));
	}
	else if (T >= 60.f && StoreScene < 99)
	{
		StoreScene = 99;
		AutoTestFinish();
	}
}

// ---- 自動テスト (-JIPAutoTest -JIPBuildTest) ----
void AJIPGameMode::TickSmoothTest(float DeltaSeconds, APlayerController* PC, AJIPCharacter* Ch)
{
	const float T = AutoTestTime;
	auto Log = [this](const FString& S) { UE_LOG(LogJIP, Log, TEXT("SmoothTest: %s"), *S); AutoTestReport += S + TEXT("\n"); };
	const FVector PileC(PileCfg.OriginX + PileCfg.CellsX * PileCfg.CellSize * 0.5f, PileCfg.OriginY + PileCfg.CellsY * PileCfg.CellSize * 0.5f, PileCfg.FloorZ);
	if (Phase != EJIPPhase::Playing) { AutoTestTime = 0.f; return; }   // セーブを読んでいるあいだは数えない
	if (T < 3.f) { return; }
	if (SmoothPrev.IsZero())
	{
		// 山から離れた床に立って、山の真ん中へ向かって歩く (-JIPLoadSave のときは、セーブの立ち位置から歩く)
		const FVector From = Tray ? FVector(Tray->GetActorLocation().X, Tray->GetActorLocation().Y + 150.f, 120.f) : PileC + FVector(-900.f, 0.f, 120.f);
		if (!bLoadedRun) { Ch->SetActorLocation(From, false, nullptr, ETeleportType::TeleportPhysics); }
		SmoothPrev = Ch->GetViewLocation();
		return;
	}
	const FVector Cam = Ch->GetViewLocation();
	const FVector ToPile = (PileC - Cam).GetSafeNormal2D();
	// 向き: 山の方を中心に、左右へゆっくり振る (1秒に約40度)
	FRotator R = ToPile.Rotation();
	R.Yaw += 35.f * FMath::Sin((T - 3.f) * 1.1f);
	R.Pitch = -10.f;
	PC->SetControlRotation(R);
	if (FParse::Param(FCommandLine::Get(), TEXT("JIPSaveShots")))
	{
		// セーブの場所を歩いた様子を 2 秒ごとに撮り、覆われていない小区画も記録する (save_*)
		static int32 Shot = 0;
		if (T >= 4.f + 2.f * Shot && Shot < 7)
		{
			const FJIPFieldStats St = Field->GetStats(true);
			Log(FString::Printf(TEXT("save_%d t=%.1f near=%d bare=%d thin=%d awake=%d at=%s"), Shot, T, St.NearSubs, St.NearBare, St.NearThin, St.AwakeCards, *Cam.ToCompactString()));
			AutoTestShot(FString::Printf(TEXT("save_%d"), Shot));
			++Shot;
		}
	}
	if (T < 17.f) { Ch->AddMovementInput(ToPile, 1.f); }
	if (T > 3.5f && T < 17.f && DeltaSeconds > 0.f && SmoothPrevDt > 0.f)
	{
		SmoothDt.Add(DeltaSeconds);
		SmoothSpeed.Add(static_cast<float>(FVector::Dist2D(Cam, SmoothPrev)) / SmoothPrevDt);
		SmoothDz.Add(static_cast<float>(Cam.Z - SmoothPrev.Z));
		SmoothThreads.Add(FVector3f(FPlatformTime::ToMilliseconds(GGameThreadTime), FPlatformTime::ToMilliseconds(GRenderThreadTime), FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles())));
	}
	SmoothPrev = Cam;
	SmoothPrevDt = DeltaSeconds;
	if (T >= 17.2f && SmoothDt.Num() > 0)
	{
		TArray<float> D = SmoothDt;
		D.Sort();
		auto Pct = [&D](float P) { return D[FMath::Clamp(static_cast<int32>(P * (D.Num() - 1)), 0, D.Num() - 1)] * 1000.f; };
		const float Med = Pct(0.5f);
		int32 Hitch = 0;
		for (float X : SmoothDt) { if (X * 1000.f > Med * 2.f) { ++Hitch; } }
		// 歩く速さのばらつき (となりのフレームとの差)
		int32 SpeedJump = 0, BigDz = 0;
		float MaxDz = 0.f;
		for (int32 I = 1; I < SmoothSpeed.Num(); ++I)
		{
			const float A = SmoothSpeed[I - 1], B = SmoothSpeed[I];
			if (FMath::Max(A, B) > 50.f && FMath::Abs(A - B) > 0.25f * FMath::Max(A, B)) { ++SpeedJump; }
		}
		for (float Z : SmoothDz) { if (FMath::Abs(Z) > 1.5f) { ++BigDz; } MaxDz = FMath::Max(MaxDz, FMath::Abs(Z)); }
		int32 Moving = 0;
		for (float V : SmoothSpeed) { if (V > 50.f) { ++Moving; } }
		Log(FString::Printf(TEXT("moving_frames=%d"), Moving));
		Log(FString::Printf(TEXT("frames=%d dt ms p50=%.2f p95=%.2f p99=%.2f max=%.2f  hitches(>2x p50)=%d  speed_jumps(>25%%)=%d  cam_z_jumps(>1.5cm/frame)=%d max_dz=%.1fcm  end=%s"),
			SmoothDt.Num(), Med, Pct(0.95f), Pct(0.99f), Pct(1.f), Hitch, SpeedJump, BigDz, MaxDz, *Ch->GetActorLocation().ToString()));
		{
			// どこが重いか: ゲームスレッド・描画スレッド・GPU の時間 (ms, p50 / p99 / max)
			TArray<float> G, Rn, Gp;
			for (const FVector3f& V : SmoothThreads) { G.Add(V.X); Rn.Add(V.Y); Gp.Add(V.Z); }
			auto P3 = [](TArray<float>& A) { A.Sort(); if (A.Num() == 0) { return FString(); } auto At = [&A](float P) { return A[FMath::Clamp(static_cast<int32>(P * (A.Num() - 1)), 0, A.Num() - 1)]; }; return FString::Printf(TEXT("%.2f/%.2f/%.2f"), At(0.5f), At(0.99f), At(1.f)); };
			Log(FString::Printf(TEXT("threads ms p50/p99/max  game=%s  render=%s  gpu=%s  loaded_save=%d cards=%lld machines=%d"), *P3(G), *P3(Rn), *P3(Gp), bLoadedRun ? 1 : 0, static_cast<long long>(PileCfg.TotalCards), Machines.Num()));
		}
		FString Csv = TEXT("dt_ms,speed,dz\n");
		for (int32 I = 0; I < SmoothDt.Num(); ++I) { Csv += FString::Printf(TEXT("%.3f,%.1f,%.2f\n"), SmoothDt[I] * 1000.f, SmoothSpeed[I], SmoothDz[I]); }
		FFileHelper::SaveStringToFile(Csv, *(FPaths::ProjectSavedDir() / TEXT("AutoTest") / TEXT("smooth.csv")));
		AutoTestLogState(TEXT("end"));
		AutoTestFinish();
		SmoothDt.Reset();
	}
}

void AJIPGameMode::TickOverlapTest(float DeltaSeconds, APlayerController* PC, AJIPCharacter* Ch)
{
	const float T = AutoTestTime;
	auto Log = [this](const FString& S) { UE_LOG(LogJIP, Log, TEXT("OverlapTest: %s"), *S); AutoTestReport += S + TEXT("\n"); };
	auto Once = [T, DeltaSeconds](float At) { return T >= At && T - DeltaSeconds < At; };
	if (!Field || !Tray) { AutoTestFinish(); return; }
	const float Floor = PileCfg.FloorZ;
	if (OverlapSpot.IsZero() && !FParse::Param(FCommandLine::Get(), TEXT("JIPOverlapBlow")))
	{
		// 納品ボックスの横の床 (山から離れた所) に、ブロアーで飛ばされたようにカードをばらまく
		OverlapSpot = FVector(Tray->GetActorLocation().X, Tray->GetActorLocation().Y + 320.f, Floor);
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("JIPOverlapScan")))
	{
		// 置いてある機械のまわり (半径2.5m) で、見えている重なりを数える (セーブを読み込んで使う)
		if (Once(6.f))
		{
			int32 Total = 0, FloorTotal = 0;
			for (const TObjectPtr<AJIPMachine>& M : Machines)
			{
				if (!M) { continue; }
				const FString S = Field->DebugOverlapStats(M->GetActorLocation(), 250.f);
				int32 E = 0, F = 0;
				const int32 At = S.Find(TEXT("exposed_conflicts="));
				if (At != INDEX_NONE) { FParse::Value(*S.Mid(At), TEXT("exposed_conflicts="), E); }
				const int32 AtF = S.Find(TEXT("(floor area "));
				if (AtF != INDEX_NONE) { FParse::Value(*S.Mid(AtF), TEXT("(floor area "), F); }
				Total += E; FloorTotal += F;
				int32 Cut = S.Find(TEXT("\n"));
				Log(FString::Printf(TEXT("scan %s at %s: %s"), *M->GetName(), *M->GetActorLocation().ToCompactString(), *(Cut == INDEX_NONE ? S : S.Left(Cut))));
			}
			Log(FString::Printf(TEXT("scan total exposed=%d floor=%d machines=%d"), Total, FloorTotal, Machines.Num()));
			AutoTestLogState(TEXT("end"));
			AutoTestFinish();
		}
		return;
	}
	const bool bBlow = FParse::Param(FCommandLine::Get(), TEXT("JIPOverlapBlow"));
	if (bBlow)
	{
		// ブロアーで山のふもとを吹いて、飛んだカードを床と山の上に積もらせる
		const FVector PileC(PileCfg.OriginX + PileCfg.CellsX * PileCfg.CellSize * 0.5f, PileCfg.OriginY + PileCfg.CellsY * PileCfg.CellSize * 0.5f, Floor);
		if (Once(0.5f))
		{
			const FVector Out = (Tray->GetActorLocation() - PileC).GetSafeNormal2D();
			FVector Edge = PileC;
			for (float D = 0.f; D < 5000.f; D += 10.f)
			{
				Edge = PileC + Out * D;
				if (Field->GetPile().HeightAt(Edge.X, Edge.Y) < Floor + 15.f) { break; }
			}
			OverlapSpot = FVector(Edge.X, Edge.Y, Floor) + Out * 150.f;   // ここに立って、山の方を吹く
			Log(FString::Printf(TEXT("blow from %s (edge %s)"), *OverlapSpot.ToString(), *Edge.ToString()));
		}
		if (T < 0.6f) { return; }
		const FVector Stand = OverlapSpot;
		if (T < 5.f)
		{
			Ch->SetActorLocation(FVector(Stand.X, Stand.Y, Floor + 100.f), false, nullptr, ETeleportType::TeleportPhysics);
			FRotator R = (PileC - Stand).Rotation();
			R.Pitch = -22.f;
			R.Yaw += 25.f * FMath::Sin(T * 1.3f);
			PC->SetControlRotation(R);
		}
		else
		{
			// 吹いたあと: 吹いた所 (山の斜面) を近くから見る
			const FVector Look = BuildTestMoveTo;
			Ch->SetActorLocation(FVector(Stand.X, Stand.Y, Floor + 100.f) + (Look - Stand).GetSafeNormal2D() * 60.f, false, nullptr, ETeleportType::TeleportPhysics);
			PC->SetControlRotation((Look - Ch->GetViewLocation()).Rotation());
		}
		if (T > 1.f && T < 5.f)
		{
			FVector Hit;
			if (Field->TraceSurface(Ch->GetViewLocation(), Ch->GetViewDirection(), 600.f, Hit))
			{
				if (FMath::Abs(T - 3.f) < 0.05f) { BuildTestMoveTo = Hit; }   // 吹いた所 (あとで近くから見る)
				const float Speed = GetBuffs().DigSpeed * GetSkills().DigSpeedPassive() * GetSkills().BlowerPower();
				Field->DigAt(Hit, Ch->GetViewDirection(), DeltaSeconds, Speed, GetSkills().BlowerRadius() * GetBuffs().ToolRange, true);
			}
		}
		const FVector C = BuildTestMoveTo.IsZero() ? Stand : BuildTestMoveTo;
		if (Once(5.f)) { Log(TEXT("t=5  ") + Field->DebugOverlapStats(C, 80.f)); }
		if (Once(10.f)) { Log(TEXT("t=10  ") + Field->DebugOverlapStats(C, 80.f)); }
		if (Once(10.1f)) { Log(TEXT("t=10 r200  ") + Field->DebugOverlapStats(C, 200.f)); }
		if (Once(10.2f)) { AutoTestShot(TEXT("overlap_a")); }
		if (Once(10.6f)) { AutoTestShot(TEXT("overlap_b")); }
		if (Once(11.0f)) { AutoTestShot(TEXT("overlap_c")); }
		if (Once(11.5f))
		{
			Log(TEXT("t=11.5  ") + Field->DebugOverlapStats(C, 80.f));
			AutoTestLogState(TEXT("end"));
			AutoTestFinish();
		}
		return;
	}
	const FVector S = OverlapSpot;
	// カメラ: 斜め上から見下ろす
	const FVector Eye = S + FVector(-75.f, -20.f, 0.f);
	Ch->SetActorLocation(FVector(Eye.X, Eye.Y, Floor + 100.f), false, nullptr, ETeleportType::TeleportPhysics);
	{
		FRotator R = (S - Ch->GetViewLocation()).Rotation();
		if (FParse::Param(FCommandLine::Get(), TEXT("JIPOverlapMotion")) && T >= 8.f)
		{
			// 視点を一定の速さ (1フレームに 0.02度) でゆっくり振りながら、3フレームごとに撮る (動いているときのちらつきを見る)
			++OverlapMotionFrame;
			R.Yaw += 0.02f * static_cast<float>(OverlapMotionFrame);
			if (OverlapMotionFrame % 3 == 0 && OverlapMotionFrame / 3 <= 12)
			{
				AutoTestShot(FString::Printf(TEXT("overlap_m%02d"), OverlapMotionFrame / 3));
			}
			if (OverlapMotionFrame > 40) { AutoTestLogState(TEXT("end")); AutoTestFinish(); }
		}
		PC->SetControlRotation(R);
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("JIPOverlapMotion")) && T >= 8.f) { return; }
	int32 Count = 400;
	FParse::Value(FCommandLine::Get(), TEXT("JIPOverlapCards="), Count);
	if (Once(1.f))
	{
		FRandomStream R(1234);
		for (int32 I = 0; I < Count; ++I)
		{
			jip::Card C;
			C.Suit = static_cast<uint8_t>(R.RandRange(0, 3));
			C.Rank = static_cast<uint8_t>(R.RandRange(1, 13));
			C.Back = static_cast<uint8_t>(R.RandRange(0, 15));
			C.FaceUp = static_cast<uint8_t>(R.RandRange(0, 1));
			const FVector P = S + FVector(R.FRandRange(-70.f, 70.f), R.FRandRange(-70.f, 70.f), R.FRandRange(20.f, 140.f));
			const FVector V(R.FRandRange(-180.f, 180.f), R.FRandRange(-180.f, 180.f), R.FRandRange(-50.f, 150.f));
			const FQuat Q = FRotator(R.FRandRange(-180.f, 180.f), R.FRandRange(-180.f, 180.f), R.FRandRange(-180.f, 180.f)).Quaternion();
			const FVector W(R.FRandRange(-12.f, 12.f), R.FRandRange(-12.f, 12.f), R.FRandRange(-12.f, 12.f));
			Field->ThrowCard(C, P, V, Q, W);
		}
		Log(FString::Printf(TEXT("thrown=%d at %s"), Count, *S.ToString()));
	}
	if (Once(4.f)) { Log(TEXT("t=4  ") + Field->DebugOverlapStats(S, 250.f)); }
	if (Once(8.f)) { Log(TEXT("t=8  ") + Field->DebugOverlapStats(S, 250.f)); }
	// 止まったあと、続けて3枚撮る (ちらつく所は1枚ごとに変わる)
	if (Once(8.2f)) { AutoTestShot(TEXT("overlap_a")); }
	if (Once(8.6f)) { AutoTestShot(TEXT("overlap_b")); }
	if (Once(9.0f)) { AutoTestShot(TEXT("overlap_c")); }
	if (Once(9.5f))
	{
		Log(TEXT("t=9.5  ") + Field->DebugOverlapStats(S, 250.f));
		AutoTestLogState(TEXT("end"));
		AutoTestFinish();
	}
}

void AJIPGameMode::TickBuildTest(float DeltaSeconds, APlayerController* PC, AJIPCharacter* Ch)
{
	BuildTestTime += DeltaSeconds;
	const float T = BuildTestTime;
	auto Log = [this](const FString& S) { UE_LOG(LogJIP, Log, TEXT("BuildTest: %s"), *S); AutoTestReport += S + TEXT("\n"); };
	auto Once = [T, DeltaSeconds](float At) { return T >= At && T - DeltaSeconds < At; };
	if (!Tray || !Field) { AutoTestFinish(); return; }
	const float Floor = PileCfg.FloorZ;
	const FVector TP(Tray->GetActorLocation().X, Tray->GetActorLocation().Y, Floor);
	const FVector PileC(PileCfg.OriginX + PileCfg.CellsX * PileCfg.CellSize * 0.5f, PileCfg.OriginY + PileCfg.CellsY * PileCfg.CellSize * 0.5f, Floor);
	const FVector Out = FVector(TP.X - PileC.X, TP.Y - PileC.Y, 0.f).GetSafeNormal();
	const FVector Side(-Out.Y, Out.X, 0.f);
	// カメラ: 決めた位置から見る (毎フレーム)
	if (!BuildTestCam.IsZero())
	{
		Ch->SetActorLocation(BuildTestCam - FVector(0.f, 0.f, 64.f), false, nullptr, ETeleportType::TeleportPhysics);
		PC->SetControlRotation((BuildTestLook - BuildTestCam).Rotation());
	}

	if (Once(3.f))
	{
		ChipsCents = 10000000;
		TryBuySkill(jip::ESkill::Collector);
		Log(FString::Printf(TEXT("collector bought: conveyor=%d newtool=%d buildable=%d"), Skills.Has(jip::ESkill::Conveyor) ? 1 : 0, NewToolSlot, GetBuildableMachines().Num()));
		TryBuySkill(jip::ESkill::Generator);
		FString Missions;
		for (int32 I = 0; I < NumMissions(); ++I) { Missions += FString::Printf(TEXT("%d:%s "), I, GetMissionDef(I).TitleEn); }
		Log(TEXT("missions: ") + Missions);
		// 納品ボックスの横で、回収機と発電機を置ける所を探す
		bool bFound = false;
		for (float A : { 420.f, 520.f, 620.f, 750.f })
		{
			for (float Sg : { 1.f, -1.f })
			{
				for (float B : { 0.f, -150.f, -300.f })
				{
					if (bFound) { break; }
					const FVector P = TP + Side * (Sg * A) + Out * B;
					const FVector G = P + Side * (Sg * 230.f);
					FString R1, R2;
					const float Yaw = static_cast<float>((P - TP).Rotation().Yaw);
					if (CanBuildAt(jip::EMachine::Collector, P, Yaw, R1) && CanBuildAt(jip::EMachine::Generator, G, 0.f, R2))
					{
						BuildTestCol = P; BuildTestGen = G; bFound = true;
					}
				}
			}
		}
		Log(FString::Printf(TEXT("site found=%d col=%s"), bFound ? 1 : 0, *BuildTestCol.ToString()));
		// 置く所にカードを散らかしておく (散らかったカードを無視して置けるか)
		for (int32 K = 0; K < 40; ++K)
		{
			jip::Card C;
			C.Rank = static_cast<uint8>(1 + K % 13);
			C.Suit = static_cast<uint8>(K % 4);
			C.FaceUp = 1;
			const FVector P = BuildTestCol + FVector(FMath::FRandRange(-45.f, 45.f), FMath::FRandRange(-45.f, 45.f), 20.f);
			Field->ThrowCard(C, P, FVector::ZeroVector, FQuat::Identity, FVector::ZeroVector);
		}
		BuildTestCam = BuildTestCol - Out * 250.f + Side * 300.f + FVector(0.f, 0.f, 230.f);
		BuildTestLook = BuildTestCol;
	}
	if (Once(5.f))
	{
		const float Foot = jip::GetMachineDef(jip::EMachine::Collector).FootprintCm;
		const bool bLooseBefore = !Field->IsAreaBare(BuildTestCol, Foot, 0.f, true);
		const bool bOk = TryBuildMachine(jip::EMachine::Collector, BuildTestCol, static_cast<float>((BuildTestCol - TP).Rotation().Yaw));
		const bool bLooseAfter = !Field->IsAreaBare(BuildTestCol, Foot - 5.f, 0.f, true);
		Log(FString::Printf(TEXT("collector on loose cards: loose_before=%d built=%d loose_after=%d"), bLooseBefore ? 1 : 0, bOk ? 1 : 0, bLooseAfter ? 1 : 0));
		TryBuildMachine(jip::EMachine::Generator, BuildTestGen, 0.f);
	}
	if (Once(6.f))
	{
		// コンベア: 回収機の出口から、曲げて納品ボックスへ
		TArray<FVector> Ports;
		for (AJIPMachine* M : Machines) { if (M && M->GetKind() == jip::EMachine::Collector) { M->GetOutputPorts(Ports); } }
		FVector S = Ports.Num() > 0 ? FVector(Ports[0].X, Ports[0].Y, Floor) : BuildTestCol;
		const bool bSnapS = FindConveyorSnap(S + FVector(25.f, -20.f, 0.f), true, S, S);
		const FVector D = TP - S;
		FVector Mid = S + Side * static_cast<float>(FVector::DotProduct(D, Side));
		Mid.Z = Floor;
		FVector E = TP;
		const bool bSnapE = FindConveyorSnap(TP + Out * 40.f, false, Mid, E);
		FString R1, R2;
		int64 C1 = 0, C2 = 0;
		const bool bCan1 = CanBuildConveyorRun(S, Mid, R1, C1);
		const bool bCan2 = CanBuildConveyorRun(Mid, E, R2, C2);
		const int64 Before = ChipsCents;
		const bool b1 = TryBuildConveyorRun(S, Mid);
		const bool b2 = TryBuildConveyorRun(Mid, E);
		int32 NumBelts = 0;
		for (AJIPMachine* M : Machines) { if (M && M->GetKind() == jip::EMachine::Conveyor) { ++NumBelts; } }
		Log(FString::Printf(TEXT("conveyor run: snapS=%d snapE=%d can1=%d(%s) can2=%d(%s) built=%d/%d cost=%lld+%lld paid=%lld belts=%d len1=%.0f len2=%.0f"),
			bSnapS ? 1 : 0, bSnapE ? 1 : 0, bCan1 ? 1 : 0, *R1, bCan2 ? 1 : 0, *R2, b1 ? 1 : 0, b2 ? 1 : 0, C1, C2, Before - ChipsCents, NumBelts,
			FVector::Dist2D(S, Mid), FVector::Dist2D(Mid, E)));
		BuildTestStart = S; BuildTestMid = Mid; BuildTestEnd = E;
		BuildTestCam = (S + E) * 0.5f - Out * 380.f + Side * 60.f + FVector(0.f, 0.f, 250.f);
		BuildTestLook = (S + Mid + E) / 3.f;
	}
	if (Once(9.f))
	{
		for (AJIPMachine* M : Machines) { if (M) { Log(TEXT("  ") + M->GetStatus()); } }
		AutoTestShot(TEXT("build_overview"));
	}
	if (Once(10.f))
	{
		// 撤去: 払った額が全額戻るか
		for (AJIPMachine* M : Machines)
		{
			if (M && M->GetKind() == jip::EMachine::Generator)
			{
				const int64 Cost = M->GetCostCents();
				const int64 Before = ChipsCents;
				TryDemolish(M);
				Log(FString::Printf(TEXT("demolish generator: cost=%lld refund=%lld"), Cost, ChipsCents - Before));
				break;
			}
		}
		TryBuildMachine(jip::EMachine::Generator, BuildTestGen, 0.f);
	}
	if (Once(11.f))
	{
		// コンベアの置き方の見本 (始点を決めたところ)
		BuildTestCam = BuildTestMid - Out * 260.f + FVector(0.f, 0.f, 150.f);
		BuildTestLook = BuildTestMid - Out * 120.f;
		Ch->SelectHotbar(AJIPCharacter::SlotBuild);
		for (int32 K = 0; K < 12 && !Ch->IsConveyorSelected(); ++K) { Ch->CycleBuildChoice(); }
	}
	if (Once(12.f)) { Ch->UseHeld(0.f, true); }
	if (Once(12.5f))
	{
		BuildTestLook = BuildTestMid - Out * 120.f + Side * 160.f;
	}
	if (Once(13.5f)) { AutoTestShot(TEXT("build_conveyor_ghost")); Log(FString::Printf(TEXT("chain=%d len=%.0f cost=%lld valid=%d reason=%s"), Ch->IsConveyorChaining() ? 1 : 0, Ch->GetConveyorRunLengthCm(), Ch->GetConveyorRunCost(), Ch->IsBuildLocValid() ? 1 : 0, *Ch->GetBuildReason())); }
	if (Once(14.f))
	{
		Ch->EndConveyorChain();
		Ch->SelectHotbar(AJIPCharacter::SlotThrow);
		// 役の大きな表示
		HandRevealHand = jip::EHand::Flush;
		HandRevealCards.Reset();
		for (int32 K = 0; K < 5; ++K) { jip::Card C; C.Suit = 1; C.Rank = static_cast<uint8>(2 + K * 2); C.FaceUp = 1; C.Condition = 2; HandRevealCards.Add(C); }
		HandRevealBonus = 400;
		bHandRevealFirstEver = true;
		HandRevealTime = HandRevealSeconds;
		BuildTestCam = FVector(TP.X, TP.Y, Floor) + Out * -300.f + FVector(0.f, 0.f, 170.f);
		BuildTestLook = PileC + FVector(0.f, 0.f, 100.f);
	}
	if (Once(15.f)) { AutoTestShot(TEXT("hand_reveal")); }
	if (Once(16.f))
	{
		HandRevealTime = 0.f;
		ChipsCents = 10000000;
		TryBuySkill(jip::ESkill::Vacuum);
		Log(FString::Printf(TEXT("vacuum bought: newtool=%d"), NewToolSlot));
	}
	if (Once(17.f)) { AutoTestShot(TEXT("new_tool")); }
	if (Once(18.f))
	{
		// スキルツリー: ミッションのスキルを目立たせる (手札5枚)
		MissionIndex = 3;
		MissionProgress = 0;
		ToggleTree();
		if (AJIPHUD* Hud = Cast<AJIPHUD>(PC->GetHUD())) { Hud->ResetTreeCursor(); }
	}
	if (Once(19.f)) { AutoTestShot(TEXT("tree_mission")); }
	if (Once(19.5f))
	{
		ToggleTree();
		// 最後のミッション: 確定ジョーカー
		MissionIndex = NumMissions() - 1;
		MissionProgress = 0;
		bGuideJokerChecked = false;
		bGuideRetry = false;
		GuideJokerTimer = 0.f;
		BuildTestCam = FVector::ZeroVector;
	}
	if (Once(22.f))
	{
		Log(FString::Printf(TEXT("guide joker: live=%d pos=%s"), Field->HasLiveJoker() ? 1 : 0, *GuideJokerPos.ToString()));
		if (!GuideJokerPos.IsZero())
		{
			const FVector Dir = (GuideJokerPos - TP).GetSafeNormal2D();
			BuildTestCam = GuideJokerPos - Dir * 420.f + FVector(0.f, 0.f, 60.f);
			BuildTestCam.Z = FMath::Max(static_cast<float>(BuildTestCam.Z), Field->GetGroundHeight(static_cast<float>(BuildTestCam.X), static_cast<float>(BuildTestCam.Y)) + 160.f);
			BuildTestLook = GuideJokerPos;
		}
	}
	if (Once(23.f)) { AutoTestShot(TEXT("guide_joker")); }
	// ---- 初めてのジョーカー: スロットマシンを狙って拡大表示できるか (台のいろいろな所を狙う) ----
	if (Once(23.4f) && Environment && Environment->GetCabinets().Num() > 0)
	{
		if (FoundJokers.Num() == 0) { OnJokerFound(1); }
		const FVector Cab = Environment->GetCabinets()[0];
		const FVector Eye = FVector(Cab.X - 260.f, Cab.Y + 40.f, 160.f);   // 台の前に立った目の高さ
		struct FAim { const TCHAR* Name; FVector P; };
		const FAim Aims[] = {
			{ TEXT("card"), Cab + FVector(-21.f, 0.f, 0.f) }, { TEXT("screen_edge"), Cab + FVector(-36.f, 28.f, 20.f) },
			{ TEXT("top"), FVector(Cab.X - 36.f, Cab.Y, 165.f) }, { TEXT("lower_body"), FVector(Cab.X - 36.f, Cab.Y, 45.f) },
			{ TEXT("side"), FVector(Cab.X - 36.f, Cab.Y - 36.f, 120.f) }, { TEXT("next_cabinet(no joker)"), Cab + FVector(-36.f, 100.f, 0.f) },
		};
		FString Res;
		for (const FAim& A : Aims) { Res += FString::Printf(TEXT(" %s=%d"), A.Name, GetJokerScreenInView(Eye, (A.P - Eye).GetSafeNormal())); }
		Log(FString::Printf(TEXT("first joker inspect: found=%d hits:%s"), FoundJokers.Num(), *Res));
		BuildTestCam = Eye;
		BuildTestLook = FVector(Cab.X - 36.f, Cab.Y, 160.f);
	}
	if (Once(23.7f)) { AutoTestShot(TEXT("inspect_prompt")); }
	if (Once(23.8f))
	{
		const bool bOpen = TryInspectJokerInView(BuildTestCam, (BuildTestLook - BuildTestCam).GetSafeNormal());
		Log(FString::Printf(TEXT("first joker inspect: open=%d"), bOpen ? 1 : 0));
	}
	if (Once(23.95f)) { AutoTestShot(TEXT("inspect_open")); }
	if (Once(23.99f)) { CloseInspect(); }
	// ---- 建設の一覧: ホイール・移動・撤去 ----
	auto ToolName = [Ch]() -> FString
	{
		if (!Ch->IsBuildSelected()) { return FString::Printf(TEXT("slot%d"), Ch->GetHotbarSlot()); }
		if (Ch->GetBuildTool() == AJIPCharacter::EBuildTool::Move) { return TEXT("Move"); }
		if (Ch->GetBuildTool() == AJIPCharacter::EBuildTool::Demolish) { return TEXT("Remove"); }
		jip::EMachine K;
		return Ch->GetBuildChoice(K) ? FString(UTF8_TO_TCHAR(jip::GetMachineDef(K).NameEn)) : FString(TEXT("?"));
	};
	auto FindKind = [this](jip::EMachine Kind) -> AJIPMachine* { for (AJIPMachine* M : Machines) { if (M && M->GetKind() == Kind) { return M; } } return nullptr; };
	auto BeltStatus = [this]() { FString S; for (AJIPMachine* M : Machines) { if (M && M->GetKind() == jip::EMachine::Conveyor) { S += TEXT(" | ") + M->GetStatus(); } } return S; };
	if (Once(24.f))
	{
		BuildTestCam = BuildTestCol - Out * 250.f + Side * 300.f + FVector(0.f, 0.f, 230.f);
		BuildTestLook = BuildTestCol + FVector(0.f, 0.f, 40.f);
		Ch->SelectHotbar(AJIPCharacter::SlotThrow);
		Ch->SelectHotbar(AJIPCharacter::SlotBuild);
		FString Seq = ToolName();
		for (int32 K = 0; K < 12; ++K) { Ch->WheelBuild(1); Seq += TEXT(" > ") + ToolName(); if (!Ch->IsBuildSelected()) { break; } }
		Ch->SelectHotbar(AJIPCharacter::SlotBuild);
		Seq += TEXT(" || up: ") + ToolName();
		for (int32 K = 0; K < 3; ++K) { Ch->WheelBuild(-1); Seq += TEXT(" < ") + ToolName(); }
		Log(TEXT("wheel: ") + Seq);
		for (int32 K = 0; K < 12 && Ch->GetBuildTool() != AJIPCharacter::EBuildTool::Move; ++K) { Ch->CycleBuildChoice(1); }
		Log(TEXT("tool now: ") + ToolName());
	}
	if (Once(25.f))
	{
		AJIPMachine* Aimed = Ch->GetAimedMachine();
		Log(FString::Printf(TEXT("move: aimed=%s"), Aimed ? *Aimed->GetDisplayName() : TEXT("none")));
		Ch->UseHeld(0.f, true);
		Log(FString::Printf(TEXT("move: picked=%s"), Ch->GetMovingMachine() ? *Ch->GetMovingMachine()->GetDisplayName() : TEXT("none")));
		AutoTestShot(TEXT("move_pick"));
		// 置き直す先を探す
		AJIPMachine* Col = FindKind(jip::EMachine::Collector);
		BuildTestColYaw = Col ? static_cast<float>(Col->GetActorRotation().Yaw) : 0.f;
		BuildTestMoveTo = FVector::ZeroVector;
		for (float A : { 160.f, 220.f, 280.f })
		{
			for (const FVector& Dv : { -Out, Side, -Side, Out })
			{
				const FVector P = BuildTestCol + Dv * A;
				FString R;
				if (BuildTestMoveTo.IsZero() && Col && CanBuildAt(jip::EMachine::Collector, P, BuildTestColYaw, R, jip::ConveyorLengthCm, false, Col)) { BuildTestMoveTo = P; }
			}
		}
		Log(FString::Printf(TEXT("move: target=%s"), *BuildTestMoveTo.ToString()));
		if (!BuildTestMoveTo.IsZero()) { BuildTestLook = FVector(BuildTestMoveTo.X, BuildTestMoveTo.Y, Floor); }
	}
	if (Once(27.f))
	{
		AutoTestShot(TEXT("move_ghost"));
		Log(FString::Printf(TEXT("move ghost: valid=%d reason=%s"), Ch->IsBuildLocValid() ? 1 : 0, *Ch->GetBuildReason()));
	}
	if (Once(27.5f))
	{
		const int64 Before = ChipsCents;
		Ch->UseHeld(0.f, true);
		AJIPMachine* Col = FindKind(jip::EMachine::Collector);
		Log(FString::Printf(TEXT("move placed: moving=%d dist_to_target=%.0f chips_delta=%lld"), Ch->GetMovingMachine() ? 1 : 0,
			Col ? FVector::Dist2D(Col->GetActorLocation(), BuildTestMoveTo) : -1.0, ChipsCents - Before));
	}
	if (Once(28.5f))
	{
		Log(TEXT("belts after move:") + BeltStatus());
		AJIPMachine* Col = FindKind(jip::EMachine::Collector);
		const bool bBack = TryMoveMachine(Col, BuildTestCol, BuildTestColYaw);
		Log(FString::Printf(TEXT("move back: ok=%d"), bBack ? 1 : 0));
	}
	if (Once(29.5f))
	{
		Log(TEXT("belts after moving back:") + BeltStatus());
		Ch->CycleBuildChoice(1);   // 移動 → 撤去
		Log(TEXT("tool now: ") + ToolName());
		const FVector G = FindKind(jip::EMachine::Generator) ? FindKind(jip::EMachine::Generator)->GetActorLocation() : BuildTestGen;
		BuildTestCam = G - Out * 250.f + Side * 200.f + FVector(0.f, 0.f, 200.f);
		BuildTestLook = G + FVector(0.f, 0.f, 40.f);
	}
	if (Once(30.5f))
	{
		AutoTestShot(TEXT("demolish_tool"));
		AJIPMachine* Aimed = Ch->GetAimedMachine();
		const int32 Before = Machines.Num();
		Ch->UseHeld(0.f, true);
		Log(FString::Printf(TEXT("demolish tool: aimed=%s machines %d->%d"), Aimed ? *Aimed->GetDisplayName() : TEXT("none"), Before, Machines.Num()));
	}
	if (Once(31.f))
	{
		Ch->WheelBuild(1);
		Log(TEXT("wheel past the end: ") + ToolName());
	}
	// ---- BGM: 何曲かを順番に流す ----
	if (Once(3.5f)) { Log(FString::Printf(TEXT("music: track=%d"), JIPAudio::GetGameMusicTrack())); JIPAudio::SkipGameMusicTrack(); }
	if (Once(9.5f)) { Log(FString::Printf(TEXT("music: after skip + gap, track=%d"), JIPAudio::GetGameMusicTrack())); JIPAudio::SkipGameMusicTrack(); }
	if (Once(15.5f)) { Log(FString::Printf(TEXT("music: track=%d"), JIPAudio::GetGameMusicTrack())); JIPAudio::SkipGameMusicTrack(); }
	if (Once(21.5f)) { Log(FString::Printf(TEXT("music: track=%d"), JIPAudio::GetGameMusicTrack())); JIPAudio::SkipGameMusicTrack(); }
	if (Once(27.5f)) { Log(FString::Printf(TEXT("music: track=%d (back to the first after all 4)"), JIPAudio::GetGameMusicTrack())); }
	if (Once(32.f))
	{
		AutoTestLogState(TEXT("end"));
		AutoTestFinish();
	}
}
