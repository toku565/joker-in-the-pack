#pragma once

#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING
#include "Core/JIPRules.h"
#include "Core/JIPSkills.h"

class AJIPGameMode;
class AJIPCharacter;
class APlayerController;

// -JIPAutoTest -JIPBot。ランを読み直しても、支出と検査の記録は引き継ぐ。
class FJIPPlayBot
{
public:
	bool Initialize(jip::RunSetup& Requested, const FString& Output);
	void BeforeLoadCollection(const AJIPGameMode& Game);
	void BeforeDelivery(const std::vector<jip::Card>& Automatic, const std::vector<jip::Card>& Manual);
	void Tick(AJIPGameMode& Game, float DeltaSeconds, bool bQueueEmpty);
	void Fail(const TCHAR* Reason) { Finish(false, Reason); }

private:
	bool Check(const AJIPGameMode& Game, const TCHAR* Label);
	void Observe(const AJIPGameMode& Game);
	void Play(AJIPGameMode& Game, APlayerController& PC, AJIPCharacter& Player, float Dt);
	void Gather(AJIPGameMode& Game, APlayerController& PC, AJIPCharacter& Player, float Dt, bool bVacuum);
	void Sell(AJIPGameMode& Game, APlayerController& PC, AJIPCharacter& Player);
	void Buy(AJIPGameMode& Game, jip::ESkill Skill);
	void Build(AJIPGameMode& Game, APlayerController& PC, AJIPCharacter& Player, float Dt);
	bool Walk(AJIPCharacter& Player, const FVector& Destination, double Radius);
	void Event(const FString& Name, int64 Value = 0);
	void Screenshot();
	void Finish(bool bPass, const TCHAR* Reason);

	double StartReal = 0.0;
	float Duration = 1200.f;
	float Speed = 1.f;
	float Dilation = 1.f;
	float Now = 0.f;
	float NextCheck = 0.f;
	float NextMinute = 60.f;
	float LastProgress = 0.f;
	int32 Mission = 0;
	int32 Progress = 0;
	int64 Income = 0;
	int64 PreviousIncome = 0;
	int64 Spent = 0;
	int64 Refunded = 0;
	int64 Junk = 0;
	int32 PendingJunk = 0;
	bool bMachinePending = false;
	bool bDelivered = false;
	bool bJoker = false;
	bool bStarted = false;
	bool bRestoring = false;
	int32 RestoredManual = INDEX_NONE;
	bool bRestored = false;
	bool bFinished = false;
	uint64 Seed = 0;
	int64 Initial = 0;
	int32 InitialIds = 0;
	FString Balance;
	FString Directory;
	FString RunId;
	TArray<FString> Events;
	TArray<FString> Checks;
	TArray<FString> Shots;
	int32 NextShot = 0;
	double ShotTime = 0.0;
	bool bWaitingShot = false;

	FVector Goal = FVector::ZeroVector;
	FVector Detour = FVector::ZeroVector;
	double BestDistance = 0.0;
	float WalkTime = 0.f;
	float DetourUntil = 0.f;
	int32 Blocked = 0;
	float NextPick = 0.f;
	float PauseUntil = 0.f;
	float LastGather = 0.f;
	int32 LastHeld = 0;
	int32 Lane = 0;
	bool bSelling = false;
	bool bMoved = false;
	bool bRemoved = false;
	bool bRebuilt = false;
	bool bBlew = false;
};

#endif
