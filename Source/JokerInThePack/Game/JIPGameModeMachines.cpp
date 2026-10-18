// AJIPGameMode のうち、装置 (発電機・回収機・仕分け機) の建設・電力・操作の部分
#include "JokerInThePack.h"
#include "Game/JIPGameMode.h"

#include "Cards/JIPCardField.h"
#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "Game/JIPAchievements.h"
#include "Game/JIPAudio.h"
#include "Game/JIPCharacter.h"
#include "Game/JIPDiscardTray.h"
#include "Game/JIPEnvironment.h"
#include "Game/JIPFormat.h"
#include "Game/JIPMachine.h"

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
}

void AJIPGameMode::ClearMachines()
{
	for (AJIPMachine* M : Machines)
	{
		if (M) { M->Destroy(); }
	}
	Machines.Reset();
	HideBuildGhost();
	HideRangeRing();
	RefreshObstacles();
}

// 装置の形を、地上のカードの物理に渡す (カードが装置に当たる・上に乗る)
void AJIPGameMode::RefreshObstacles()
{
	if (!Field) { return; }
	TArray<FJIPObstacle> Obstacles;
	for (const AJIPMachine* M : Machines)
	{
		if (M) { M->AppendObstacles(Obstacles); }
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

// ---- 電力: 燃料のある発電機の範囲にいる装置へ、出力を分ける ----
void AJIPGameMode::UpdateMachinePower(float DeltaSeconds)
{
	const int32 N = Machines.Num();
	if (N == 0) { return; }
	std::vector<jip::PowerNode> Nodes(N);
	for (int32 I = 0; I < N; ++I)
	{
		const AJIPMachine* M = Machines[I];
		jip::PowerNode& Nd = Nodes[I];
		Nd.X = static_cast<float>(M->GetActorLocation().X);
		Nd.Y = static_cast<float>(M->GetActorLocation().Y);
		Nd.bGenerator = M->IsGenerator();
		Nd.CapKw = M->GetCapKw();
		Nd.bHasFuel = M->HasFuel();
		Nd.LoadKw = M->IsGenerator() ? 0.f : M->GetLoadKw();
	}
	const jip::PowerResult R = jip::SolvePower(Nodes);
	for (int32 I = 0; I < N; ++I)
	{
		AJIPMachine* M = Machines[I];
		if (M->IsGenerator()) { M->ApplyDraw(R.DrawKw[I], DeltaSeconds); }
		else { M->SetPower(R.Connected[I] != 0, R.Factor[I]); }
	}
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

bool AJIPGameMode::CanBuildAt(jip::EMachine Kind, const FVector& Location, float YawDeg, FString& OutReason, float LengthCm) const
{
	const jip::MachineDef& Def = jip::GetMachineDef(Kind);
	const int64 Cost = BuildCostFor(Kind, LengthCm);
	if (!Field) { return false; }
	if (!Skills.Has(SkillFor(Kind)))
	{
		OutReason = BuildTr("Unlock it in the skill tree first.", "先にスキルツリーで開放しよう");
		return false;
	}
	if (ChipsCents < Cost)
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
	if (Kind == jip::EMachine::Conveyor)
	{
		// 細長いので、手前・中ほど・奥の3か所の床を調べる。コンベアは回収機・仕分け機・ほかのコンベアにくっつけて置く
		const FVector Dir = FRotator(0.f, YawDeg, 0.f).Vector();
		bool bBare = true;
		for (float T : { 0.f, 0.5f, 1.f })
		{
			bBare = bBare && Field->IsAreaBare(Location + Dir * (LengthCm * T), 24.f, 0.f);
		}
		if (!bBare)
		{
			OutReason = BuildTr("Only on bare floor. Blow the cards away first.", "床が見えている所にだけ置ける。先にカードを吹き飛ばそう");
			return false;
		}
		for (const AJIPMachine* M : Machines)
		{
			if (M && M->IsGenerator() && FVector::Dist2D(M->GetActorLocation(), Location + Dir * (LengthCm * 0.5f)) < LengthCm * 0.5f + 50.f)
			{
				OutReason = BuildTr("Too close to a generator.", "発電機に近すぎる");
				return false;
			}
		}
		return true;
	}
	if (!Field->IsAreaBare(Location, Def.FootprintCm, 0.f))
	{
		OutReason = BuildTr("Only on bare floor. Blow the cards away first.", "床が見えている所にだけ置ける。先にカードを吹き飛ばそう");
		return false;
	}
	for (const AJIPMachine* M : Machines)
	{
		if (!M || M->GetKind() == jip::EMachine::Conveyor) { continue; }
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
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AJIPMachine* M = GetWorld()->SpawnActor<AJIPMachine>(ClassFor(Kind), Location, FRotator(0.f, YawDeg, 0.f), P);
	if (!M) { return false; }
	if (AJIPConveyor* Cv = Cast<AJIPConveyor>(M)) { Cv->SetLengthCm(LengthCm); }
	const int64 PaidNow = BuildCostFor(Kind, LengthCm);   // 追加する前の台数で決める
	M->SetPaidCents(PaidNow);
	Machines.Add(M);
	RefreshObstacles();
	RequestAutoSave();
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
	const int64 Cost = M->GetCostCents();
	ChipsCents -= Cost;
	JIPAudio::Play(this, EJIPSound::Buy);
	AddToast(jip::IsJapanese() ? FString::Printf(TEXT("建設: %s (%s)"), *M->GetDisplayName(), *Money(Cost))
		: FString::Printf(TEXT("Built: %s (%s)"), *M->GetDisplayName(), *Money(Cost)), FLinearColor(1.f, 0.85f, 0.4f), 2.f);
	return true;
}

bool AJIPGameMode::TryDemolish(AJIPMachine* Machine)
{
	if (Phase != EJIPPhase::Playing || !Machine) { return false; }
	// ジョーカーを1枚でも見つけたら、撤去の買い取りは100% (損失なし)。それまでは半額
	const bool bFullRefund = FoundJokers.Num() >= 1;
	const int64 Refund = bFullRefund ? Machine->GetCostCents() : Machine->GetCostCents() / 2;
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
	TArray<AJIPMachine*> Near;
	for (AJIPMachine* M : Machines)
	{
		if (M && M->IsInReach(PlayerLocation)) { Near.Add(M); }
	}
	Near.Sort([&PlayerLocation](const AJIPMachine& A, const AJIPMachine& B)
	{
		return FVector::DistSquared2D(A.GetActorLocation(), PlayerLocation) < FVector::DistSquared2D(B.GetActorLocation(), PlayerLocation);
	});
	for (AJIPMachine* M : Near)
	{
		if (M->Interact(this, PlayerLocation)) { return true; }
	}
	return false;
}

FString AJIPGameMode::GetMachinePrompt(const FVector& PlayerLocation) const
{
	float BestD = TNumericLimits<float>::Max();
	FString Text;
	for (const AJIPMachine* M : Machines)
	{
		if (!M || !M->IsInReach(PlayerLocation)) { continue; }
		const FString P = M->GetPrompt(this, PlayerLocation);
		const float D = static_cast<float>(FVector::DistSquared2D(M->GetActorLocation(), PlayerLocation));
		if (!P.IsEmpty() && D < BestD) { BestD = D; Text = P; }
	}
	return Text;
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
		if (Field && Field->ReburyJoker(C.JokerId))
		{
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
	JIPAudio::Play(this, EJIPSound::UIMove, 0.6f, Machine->IsEnabled() ? 1.2f : 0.8f);
	AddToast(jip::IsJapanese() ? FString::Printf(TEXT("%s: %s"), *Machine->GetDisplayName(), Machine->IsEnabled() ? TEXT("ON") : TEXT("OFF"))
		: FString::Printf(TEXT("%s: %s"), *Machine->GetDisplayName(), Machine->IsEnabled() ? TEXT("ON") : TEXT("OFF")), Machine->IsEnabled() ? FLinearColor(0.5f, 1.f, 0.6f) : FLinearColor(0.8f, 0.8f, 0.8f), 1.5f);
	return true;
}

bool AJIPGameMode::ShouldMuteChipTick() const
{
	if (!Tray || GetWorld()->GetTimeSeconds() - LastMachineDeliveryTime > 3.0) { return false; }
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	return !Pawn || !Tray->IsInReach(Pawn->GetActorLocation());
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
	// 納品ボックスに近づいた (飛んでいる) カードは納品される (投げたカードなど)
	{
		// 判定は台の上の緑の天板の真上だけ。横や下から当たったカードは、台に跳ね返される (RefreshObstacles)
		const FVector P = Tray->GetDeliveryPoint();
		TArray<jip::Card> Near;
		Field->TakeAwakeCardsOverBox(Tray->GetActorLocation(), 91.f, 51.f, FMath::DegreesToRadians(static_cast<float>(Tray->GetActorRotation().Yaw)),
			static_cast<float>(P.Z) - 12.f, static_cast<float>(P.Z) + 150.f, 64, Near);
		for (const jip::Card& C : Near) { DeliverCard(C, false); }
	}

	// 0.6秒ごとにまとめて売る。機械 (コンベア) と手持ち・投げたぶんは、文字の色を変える
	DeliveryTimer += DeltaSeconds;
	if (DeliveryTimer < 0.6f || (PendingMachine.empty() && PendingManual.empty())) { return; }
	DeliveryTimer = 0.f;
	auto Flush = [this](std::vector<jip::Card>& List, const FColor& Color, float HeightOffset, bool bFromMachine)
	{
		if (List.empty()) { return; }
		jip::SaleModifiers M;
		M.SameBackSet = Buffs.SameBackSetPrice;
		M.FaceCards = Buffs.FaceCardPrice;
		M.PackedSet = Buffs.PackedSetPrice;
		const jip::SaleResult S = jip::SellCards(List, PileCfg.NumBacks, M);
		const int64 Before = ChipsCents;
		AddIncome(static_cast<int64>(FMath::RoundToDouble(static_cast<double>(S.TotalCents) * Skills.SellPrice())));
		List.clear();
		const int64 Got = ChipsCents - Before;
		MissionEvent(EMissionKind::Deliver);
		if (bFromMachine) { MissionEvent(EMissionKind::ConveyorDeliver); }
		UnlockAchievement(JIPAch::FirstSale);
		NoteCardsSold(S.LooseCards + (S.MixedSets + S.SameBackSets + S.BandedSets + S.Boxes) * 52);
		if (S.Boxes > 0) { UnlockAchievement(JIPAch::BoxSold); }
		Tray->PlayPayout(Got);
		if (bFromMachine) { LastMachineDeliveryTime = GetWorld()->GetTimeSeconds(); }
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
	if (Phase != EJIPPhase::Playing || !Environment || FoundJokers.Num() == 0) { return false; }
	const int32 I = Environment->FindJokerScreenUnderRay(Origin, Dir, 1200.f);
	if (I < 0 || I >= FoundJokers.Num()) { return false; }
	InspectIndex = I;
	bShowInspect = true;
	bShowTree = false;
	bShowCodex = false;
	InspectOpenTime = static_cast<float>(FPlatformTime::Seconds());
	JIPAudio::Play(this, EJIPSound::UIOpen, 0.8f, 1.1f);
	return true;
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
			if (M) { Machines.Add(M); }
			ShowViews.Add({ FString(Sp.Name) + TEXT("_front"), Loc + FVector(330.f, 0.f, 150.f), Loc + FVector(0.f, 0.f, 45.f) });
			ShowViews.Add({ FString(Sp.Name) + TEXT("_angle"), Loc + FVector(230.f, 250.f, 130.f), Loc + FVector(0.f, 0.f, 45.f) });
		}
		// コンベアは長いので、横から
		const FVector ConvLoc(X + 450.f, -300.f, 0.f);
		if (AJIPMachine* Cv = GetWorld()->SpawnActor<AJIPMachine>(ClassFor(jip::EMachine::Conveyor), ConvLoc, FRotator(0.f, 90.f, 0.f), P)) { Machines.Add(Cv); }
		ShowViews.Add({ TEXT("Conveyor_side"), ConvLoc + FVector(-260.f, 150.f, 110.f), ConvLoc + FVector(0.f, 150.f, 15.f) });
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
