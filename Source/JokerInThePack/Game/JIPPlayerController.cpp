#include "Game/JIPPlayerController.h"
#include "Cards/JIPCardField.h"

#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Widgets/SWindow.h"
#include "Game/JIPAudio.h"
#include "Game/JIPCharacter.h"
#include "Game/JIPGameMode.h"
#include "Game/JIPHUD.h"
#include "Game/JIPInput.h"
#include "Game/JIPSaveGame.h"
#include "InputCoreTypes.h"
#include "Misc/CommandLine.h"

AJIPPlayerController::AJIPPlayerController()
{
	bShowMouseCursor = false;
}

void AJIPPlayerController::BeginPlay()
{
	Super::BeginPlay();
	FInputModeGameOnly Mode;
	SetInputMode(Mode);
}

// メニュー (ツリー・図鑑・設定・タイトルなど) のあいだのマウスの閉じ込め方。
// ウィンドウとボーダーレス全画面 (仮想フルスクリーン) では、カーソルをウィンドウの外 (別のモニターなど) へ出せる。
// 排他的な全画面のときだけ、画面の中に閉じ込める
EMouseLockMode AJIPPlayerController::WantedCursorLock() const
{
	if (GEngine && GEngine->GameViewport)
	{
		const TSharedPtr<SWindow> Win = GEngine->GameViewport->GetWindow();
		if (Win.IsValid() && Win->GetWindowMode() == EWindowMode::Fullscreen) { return EMouseLockMode::LockAlways; }
	}
	return EMouseLockMode::DoNotLock;
}

void AJIPPlayerController::SetTreeOpen(bool bOpen)
{
	const EMouseLockMode Lock = WantedCursorLock();
	if (bTreeCursor == bOpen && !(bOpen && Lock != TreeCursorLock)) { return; }   // 開いたまま画面モードが変わったら、閉じ込め方だけ付け直す
	const bool bWasOpen = bTreeCursor;
	bTreeCursor = bOpen;
	bShowMouseCursor = bOpen;
	if (bOpen)
	{
		TreeCursorLock = Lock;
		FInputModeGameAndUI Mode;
		Mode.SetHideCursorDuringCapture(false);
		Mode.SetLockMouseToViewportBehavior(Lock);
		SetInputMode(Mode);
		if (!bWasOpen) { if (AJIPHUD* Hud = Cast<AJIPHUD>(GetHUD())) { Hud->ResetTreeCursor(); } }
	}
	else
	{
		FInputModeGameOnly Mode;
		SetInputMode(Mode);
	}
}

void AJIPPlayerController::PlayerTick(float DeltaTime)
{
	struct FExtProf { double T0 = FPlatformTime::Seconds(); ~FExtProf() { GJIPProfExt[3] += (FPlatformTime::Seconds() - T0) * 1000.0; } } ExtProf;
	Super::PlayerTick(DeltaTime);

	AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
	AJIPCharacter* Ch = Cast<AJIPCharacter>(GetPawn());
	if (!GM || !Ch) { return; }

	if (WasInputKeyJustPressed(EKeys::F3)) { bShowDebug = !bShowDebug; }
	AJIPHUD* CapHud = Cast<AJIPHUD>(GetHUD());
	const bool bCapturing = CapHud && CapHud->IsCapturingKey();
#if JIP_DEBUG_TOOLS
	if (!bCapturing && !GM->IsOptionsOpen())
	{
		if (WasInputKeyJustPressed(EKeys::F10) && GM->GetPhase() == EJIPPhase::Playing) { GM->SpawnTestJoker(); }
		if ((GM->GetPhase() == EJIPPhase::Playing || GM->GetPhase() == EJIPPhase::Benchmark)
			&& (FParse::Param(FCommandLine::Get(), TEXT("JIPDev")) || FParse::Param(FCommandLine::Get(), TEXT("JIPAutoTest"))))
		{
			if (WasInputKeyJustPressed(EKeys::F5)) { GM->RestartRun(); return; }
			if (WasInputKeyJustPressed(EKeys::B)) { GM->ToggleBenchmark(); return; }
		}
	}
#endif

	const EJIPPhase Phase = GM->GetPhase();
	const FJIPOptions& Opt = GM->GetOptions();
	auto Key = [&Opt](EJIPAction A) { return JIPInput::GetKey(Opt, A); };
	// ゲームパッド (ボタンは固定): 左スティック=移動 / 右スティック=視点 / A=ジャンプ / X=操作 / Y=めくる / B=壊す / LT=拾う / RT=道具 / LB・RB=ホットバー
	//   L3=走る / R3=しゃがむ / Start=一時停止 / Back=スキルツリー / 十字キー 上=図鑑 下=ヘルプ 左=建設の切り替え 右=電源
	auto Pad = [](EJIPAction A) -> FKey
	{
		switch (A)
		{
		case EJIPAction::Jump: return EKeys::Gamepad_FaceButton_Bottom;
		case EJIPAction::Interact: return EKeys::Gamepad_FaceButton_Left;
		case EJIPAction::Flip: return EKeys::Gamepad_FaceButton_Top;
		case EJIPAction::Demolish: return EKeys::Gamepad_FaceButton_Right;
		case EJIPAction::Sprint: return EKeys::Gamepad_LeftThumbstick;
		case EJIPAction::Crouch: return EKeys::Gamepad_RightThumbstick;
		case EJIPAction::Pause: return EKeys::Gamepad_Special_Right;
		case EJIPAction::SkillTree: return EKeys::Gamepad_Special_Left;
		case EJIPAction::Codex: return EKeys::Gamepad_DPad_Up;
		case EJIPAction::Help: return EKeys::Gamepad_DPad_Down;
		case EJIPAction::BuildCycle: return EKeys::Gamepad_DPad_Left;
		case EJIPAction::TogglePower: return EKeys::Gamepad_DPad_Right;
		case EJIPAction::Pick: return EKeys::Gamepad_LeftTrigger;
		default: return FKey();
		}
	};
	auto Just = [this, &Key, &Pad](EJIPAction A) { const FKey P = Pad(A); return WasInputKeyJustPressed(Key(A)) || (P.IsValid() && WasInputKeyJustPressed(P)); };
	auto Held = [this, &Key, &Pad](EJIPAction A) { const FKey P = Pad(A); return IsInputKeyDown(Key(A)) || (P.IsValid() && IsInputKeyDown(P)); };
	auto Released = [this, &Key, &Pad](EJIPAction A) { const FKey P = Pad(A); return WasInputKeyJustReleased(Key(A)) || (P.IsValid() && WasInputKeyJustReleased(P)); };
	// メニュー用: 十字キーと左スティック、A (決定)、B (戻る)
	auto JustAny = [this](std::initializer_list<FKey> Keys) { for (const FKey& K : Keys) { if (WasInputKeyJustPressed(K)) { return true; } } return false; };
	auto NavUp = [&]() { return JustAny({ EKeys::Up, EKeys::W, EKeys::Gamepad_DPad_Up, EKeys::Gamepad_LeftStick_Up }); };
	auto NavDown = [&]() { return JustAny({ EKeys::Down, EKeys::S, EKeys::Gamepad_DPad_Down, EKeys::Gamepad_LeftStick_Down }); };
	auto NavLeft = [&]() { return JustAny({ EKeys::Left, EKeys::A, EKeys::Gamepad_DPad_Left, EKeys::Gamepad_LeftStick_Left }); };
	auto NavRight = [&]() { return JustAny({ EKeys::Right, EKeys::D, EKeys::Gamepad_DPad_Right, EKeys::Gamepad_LeftStick_Right }); };
	auto NavOk = [&]() { return JustAny({ EKeys::Enter, EKeys::SpaceBar, EKeys::Gamepad_FaceButton_Bottom }); };
	auto NavBack = [&]() { return JustAny({ EKeys::Escape, EKeys::Gamepad_FaceButton_Right }); };
	// ---- オプション画面 (T) ----
	if (!bCapturing && (Phase == EJIPPhase::Playing || Phase == EJIPPhase::Paused) && WasInputKeyJustPressed(Key(EJIPAction::Options)))
	{
		GM->ToggleOptions();
		JIPAudio::Play(this, EJIPSound::UIOpen, 0.6f, GM->IsOptionsOpen() ? 1.f : 0.85f);
		if (!GM->IsOptionsOpen()) { SetTreeOpen(Phase == EJIPPhase::Paused); return; }
	}
	if ((Phase == EJIPPhase::Playing || Phase == EJIPPhase::Paused || Phase == EJIPPhase::Title) && GM->IsOptionsOpen())
	{
		AJIPHUD* Hud = Cast<AJIPHUD>(GetHUD());
		Ch->SetSprintHeld(false);
		if (bCapturing)
		{
			// キー割り当て: 次に押したキーを割り当てる (Esc でやめる。マウスのボタン・ゲームパッドは割り当てない)
			if (NavBack()) { Hud->OptionsCancelCapture(); }
			else
			{
				TArray<FKey> All;
				EKeys::GetAllKeys(All);
				for (const FKey& K : All)
				{
					if (!K.IsValid() || K.IsGamepadKey() || K.IsMouseButton() || K.IsAxis1D() || K.IsAxis2D() || K.IsAxis3D() || K == EKeys::AnyKey) { continue; }
					if (WasInputKeyJustPressed(K)) { Hud->OptionsCaptureKey(K); break; }
				}
			}
			SetTreeOpen(true);
			return;
		}
		if (NavBack())
		{
			GM->ToggleOptions();
			JIPAudio::Play(this, EJIPSound::UIOpen, 0.6f, 0.85f);
		}
		else if (Hud)
		{
			if (NavUp()) { Hud->OptionsMove(-1); }
			if (NavDown()) { Hud->OptionsMove(1); }
			if (JustAny({ EKeys::Q, EKeys::PageUp, EKeys::Gamepad_LeftShoulder })) { Hud->OptionsTab(-1); }
			if (JustAny({ EKeys::E, EKeys::PageDown, EKeys::Gamepad_RightShoulder })) { Hud->OptionsTab(1); }
			if (WasInputKeyJustPressed(EKeys::R)) { Hud->OptionsResetTab(); }
			if (NavOk()) { Hud->OptionsActivate(); }
			if (WasInputKeyJustPressed(EKeys::MouseScrollUp)) { Hud->OptionsWheel(-1); }
			if (WasInputKeyJustPressed(EKeys::MouseScrollDown)) { Hud->OptionsWheel(1); }
			const bool bLeftNow = NavLeft();
			const bool bRightNow = NavRight();
			if (bLeftNow) { Hud->OptionsChange(-1); OptRepeat = 0.4f; }
			else if (bRightNow) { Hud->OptionsChange(1); OptRepeat = 0.4f; }
			else if (Hud->OptionsSelectedIsSlider() && (IsInputKeyDown(EKeys::Left) || IsInputKeyDown(EKeys::A) || IsInputKeyDown(EKeys::Right) || IsInputKeyDown(EKeys::D)))
			{
				// スライダーは押し続けると連続して動く
				OptRepeat -= DeltaTime;
				if (OptRepeat <= 0.f)
				{
					OptRepeat = 0.05f;
					Hud->OptionsChange((IsInputKeyDown(EKeys::Left) || IsInputKeyDown(EKeys::A)) ? -1 : 1);
				}
			}
			Hud->OptionsMouse(WasInputKeyJustPressed(EKeys::LeftMouseButton), IsInputKeyDown(EKeys::LeftMouseButton));
		}
		SetTreeOpen(GM->IsOptionsOpen()); // マウスカーソルを出す (ツリーと同じ入力モード)
		return; // 開いている間は動かない
	}
	// ---- 読み込み画面 ----
	if (Phase == EJIPPhase::Loading)
	{
		SetTreeOpen(false);
		return;
	}
	// ---- タイトル画面: 背景はゲームの部屋。カメラをゆっくり振る ----
	if (Phase == EJIPPhase::Title)
	{
		Ch->SetSprintHeld(false);
		const double T = GetWorld()->GetTimeSeconds();
		FRotator R = GM->GetStartRotation();
		R.Yaw += 14.f * static_cast<float>(FMath::Sin(T * 0.15));
		R.Pitch += 2.f * static_cast<float>(FMath::Sin(T * 0.11));
		SetControlRotation(R);
		SetTreeOpen(true);   // マウスカーソルを出す
		if (AJIPHUD* Hud = Cast<AJIPHUD>(GetHUD()))
		{
			if (NavUp()) { Hud->UiNav(-1); }
			if (NavDown()) { Hud->UiNav(1); }
			if (NavLeft()) { Hud->UiAdjust(-1); }
			if (NavRight()) { Hud->UiAdjust(1); }
			if (NavOk()) { Hud->UiConfirm(); }
			if (NavBack()) { Hud->UiBack(); }
			Hud->UiMouse(WasInputKeyJustPressed(EKeys::LeftMouseButton));
		}
		return;
	}
	// ---- ジョーカーの拡大表示 (スロットマシンの画面をクリックで開く) ----
	if (Phase == EJIPPhase::Playing && GM->IsInspectOpen())
	{
		Ch->SetSprintHeld(false);
		if (NavBack() || WasInputKeyJustPressed(EKeys::LeftMouseButton) || WasInputKeyJustPressed(EKeys::Enter) || WasInputKeyJustPressed(EKeys::SpaceBar) || Just(EJIPAction::Interact))
		{
			GM->CloseInspect();
			JIPAudio::Play(this, EJIPSound::UIOpen, 0.6f, 0.85f);
		}
		else if (NavLeft() || WasInputKeyJustPressed(EKeys::MouseScrollUp)) { GM->InspectStep(-1); }
		else if (NavRight() || WasInputKeyJustPressed(EKeys::MouseScrollDown)) { GM->InspectStep(1); }
		SetTreeOpen(GM->IsInspectOpen());
		return;
	}
	// ---- スキルツリー (Tab) ----
	if (Phase == EJIPPhase::Playing && GM->IsTreeOpen())
	{
		AJIPHUD* Hud = Cast<AJIPHUD>(GetHUD());
		Ch->SetSprintHeld(false);
		if (Just(EJIPAction::SkillTree) || NavBack())
		{
			GM->ToggleTree();
			JIPAudio::Play(this, EJIPSound::UIOpen, 0.6f, 0.85f);
		}
		else if (WasInputKeyJustPressed(Key(EJIPAction::Codex)))
		{
			GM->ToggleCodex();
			JIPAudio::Play(this, EJIPSound::UIOpen, 0.6f);
		}
		else if (Hud)
		{
			if (NavUp()) { Hud->TreeMove(0, -1); }
			if (NavDown()) { Hud->TreeMove(0, 1); }
			if (NavLeft()) { Hud->TreeMove(-1, 0); }
			if (NavRight()) { Hud->TreeMove(1, 0); }
#if JIP_DEBUG_TOOLS
			if (WasInputKeyJustPressed(EKeys::F9)) { GM->GrantTestChips(); }
#endif
			if (NavOk())
			{
				GM->TryBuySkill(static_cast<jip::ESkill>(Hud->GetTreeSelection()));
			}
			if (WasInputKeyJustPressed(EKeys::LeftMouseButton))
			{
				const int32 Under = Hud->GetTreeSkillUnderMouse();
				if (Under >= 0) { GM->TryBuySkill(static_cast<jip::ESkill>(Under)); }
#if JIP_DEBUG_TOOLS
				else if (Under == -100) { GM->GrantTestChips(); }   // テスト用ボタン
				else if (Under == -101) { GM->SpawnTestJoker(); }
#endif
			}
		}
		SetTreeOpen(GM->IsTreeOpen());
		return; // ツリーを見ている間は動かない (時間は進む)
	}
	if (Phase != EJIPPhase::Paused) { SetTreeOpen(false); }

	if (Phase == EJIPPhase::Benchmark)
	{
		return; // 計測中は触らない
	}
	if (Phase == EJIPPhase::Results)
	{
		// リセットはタイトルの「最初から」でできるので、ここはプレイに戻るだけ
		if (JustAny({ EKeys::Enter, EKeys::SpaceBar, EKeys::Escape, EKeys::Gamepad_FaceButton_Bottom, EKeys::Gamepad_FaceButton_Right })) { GM->ResumeAfterResults(); }
		return;
	}
	// ---- 一時停止 (P / Esc) とメニュー ----
	if (Phase == EJIPPhase::Playing && (Just(EJIPAction::Pause) || WasInputKeyJustPressed(EKeys::Escape)))
	{
		GM->TogglePause();
		return;
	}
	if (Phase == EJIPPhase::Paused)
	{
		SetTreeOpen(true);   // マウスカーソルを出す
		AJIPHUD* Hud = Cast<AJIPHUD>(GetHUD());
		if (Just(EJIPAction::Pause))
		{
			if (GM->GetSave()) { GM->GetSave()->Save(); }
			GM->TogglePause();
			return;
		}
		if (Hud)
		{
			if (NavUp()) { Hud->UiNav(-1); }
			if (NavDown()) { Hud->UiNav(1); }
			if (NavLeft()) { Hud->UiAdjust(-1); }
			if (NavRight()) { Hud->UiAdjust(1); }
			if (NavOk()) { Hud->UiConfirm(); }
			if (NavBack()) { Hud->UiBack(); }
			Hud->UiMouse(WasInputKeyJustPressed(EKeys::LeftMouseButton));
		}
		return;
	}

	// ---- 視点 ----
	float MX = 0.f, MY = 0.f;
	GetInputMouseDelta(MX, MY);
	FRotator R = GetControlRotation();
	// コンベアは始点と終点で向きが決まるので、回さない (左クリックは「続けて置くのを終わる」)
	const bool bRotatingBuild = Ch->IsBuildSelected() && !Ch->IsConveyorSelected() && (IsInputKeyDown(EKeys::LeftMouseButton) || IsInputKeyDown(EKeys::Gamepad_LeftTrigger));
	const float Sens = MouseSensitivity * Opt.MouseSens;
	const float SignX = Opt.bInvertX ? -1.f : 1.f;
	const float SignY = Opt.bInvertY ? -1.f : 1.f;
	if (bRotatingBuild) { Ch->RotateBuildBy(MX * Sens * SignX); }   // 視点は回さず、置く向きをまわす
	else { R.Yaw += MX * Sens * SignX; }
	// 右スティック (1秒に 150 度 x 感度)
	const float PadX = GetInputAnalogKeyState(EKeys::Gamepad_RightX), PadY = GetInputAnalogKeyState(EKeys::Gamepad_RightY);
	const float PadRate = 150.f * DeltaTime * Opt.MouseSens;
	if (FMath::Abs(PadX) > 0.15f) { if (bRotatingBuild) { Ch->RotateBuildBy(PadX * PadRate * 0.3f * SignX); } else { R.Yaw += PadX * PadRate * SignX; } }
	if (FMath::Abs(PadY) > 0.15f) { R.Pitch += PadY * PadRate * SignY * -1.f; }
	R.Pitch = FMath::ClampAngle(R.Pitch + MY * Sens * SignY, -89.5f, 89.5f);
	R.Roll = 0.f;
	SetControlRotation(R);

	// ---- 移動 ----
	const FRotator YawRot(0.f, R.Yaw, 0.f);
	const FVector Fwd = FRotationMatrix(YawRot).GetUnitAxis(EAxis::X);
	const FVector Right = FRotationMatrix(YawRot).GetUnitAxis(EAxis::Y);
	float F = 0.f, S = 0.f;
	if (IsInputKeyDown(Key(EJIPAction::MoveForward))) { F += 1.f; }
	if (IsInputKeyDown(Key(EJIPAction::MoveBack))) { F -= 1.f; }
	if (IsInputKeyDown(Key(EJIPAction::MoveRight))) { S += 1.f; }
	if (IsInputKeyDown(Key(EJIPAction::MoveLeft))) { S -= 1.f; }
	{
		const float LX = GetInputAnalogKeyState(EKeys::Gamepad_LeftX), LY = GetInputAnalogKeyState(EKeys::Gamepad_LeftY);
		if (FMath::Abs(LY) > 0.2f) { F += LY; }
		if (FMath::Abs(LX) > 0.2f) { S += LX; }
		F = FMath::Clamp(F, -1.f, 1.f);
		S = FMath::Clamp(S, -1.f, 1.f);
	}
	if (F != 0.f) { Ch->AddMovementInput(Fwd, F); }
	if (S != 0.f) { Ch->AddMovementInput(Right, S); }

	if (Opt.bToggleSprint)
	{
		if (Just(EJIPAction::Sprint)) { bSprintToggled = !bSprintToggled; }
		if (F == 0.f && S == 0.f) { bSprintToggled = false; }   // 止まったら、走るのをやめる
		Ch->SetSprintHeld(bSprintToggled);
	}
	else { bSprintToggled = false; Ch->SetSprintHeld(Held(EJIPAction::Sprint)); }
	if (Opt.bToggleCrouch)
	{
		if (Just(EJIPAction::Crouch)) { bCrouchToggled = !bCrouchToggled; }
		Ch->SetCrouchHeld(bCrouchToggled);
	}
	else { bCrouchToggled = false; Ch->SetCrouchHeld(Held(EJIPAction::Crouch)); }
	if (Just(EJIPAction::Jump)) { Ch->Jump(); }
	if (Released(EJIPAction::Jump)) { Ch->StopJumping(); }

	// ---- カード ----
	// 右クリック長押し: 掘る / 左クリック・E: 拾う (長押しで連続) / F: めくる
	// 右クリック: ホットバーで選んでいる道具を使う
	if (WasInputKeyJustPressed(EKeys::RightMouseButton) || WasInputKeyJustPressed(EKeys::Gamepad_RightTrigger)) { Ch->UseHeld(DeltaTime, true); }
	else if (IsInputKeyDown(EKeys::RightMouseButton) || IsInputKeyDown(EKeys::Gamepad_RightTrigger)) { Ch->UseHeld(DeltaTime, false); }
	if (Just(EJIPAction::Flip)) { Ch->FlipAimed(); }
	// 建設中は、左クリックを押したままマウスを左右に動かすと置く向きがまわる (カードは E で拾う)
	const bool bBuilding = Ch->IsBuildSelected();
	if (bBuilding && Ch->IsConveyorChaining() && (WasInputKeyJustPressed(EKeys::LeftMouseButton) || WasInputKeyJustPressed(EKeys::Gamepad_LeftTrigger))) { Ch->EndConveyorChain(); }
	// スロットマシンの画面 (飾ったジョーカー) をクリックしたら、拡大表示を開く
	if (!bBuilding && WasInputKeyJustPressed(EKeys::LeftMouseButton))
	{
		if (GM->TryInspectJokerInView(Ch->GetViewLocation(), Ch->GetViewDirection()))
		{
			SetTreeOpen(true);
			return;
		}
	}
	// 建設中は左クリックの長押しが回転なので、スロットマシンを短くクリックして離したときだけ開く
	if (bBuilding && !Ch->IsConveyorChaining() && !Ch->GetMovingMachine())
	{
		const double Now = GetWorld()->GetRealTimeSeconds();
		if (WasInputKeyJustPressed(EKeys::LeftMouseButton) && GM->GetJokerScreenInView(Ch->GetViewLocation(), Ch->GetViewDirection()) >= 0) { InspectClickTime = Now; }
		if (WasInputKeyJustReleased(EKeys::LeftMouseButton) && InspectClickTime >= 0.0 && Now - InspectClickTime < 0.3)
		{
			InspectClickTime = -1.0;
			if (GM->TryInspectJokerInView(Ch->GetViewLocation(), Ch->GetViewDirection()))
			{
				SetTreeOpen(true);
				return;
			}
		}
		if (!IsInputKeyDown(EKeys::LeftMouseButton)) { InspectClickTime = -1.0; }
	}
	else { InspectClickTime = -1.0; }
	const bool bPickPressed = (!bBuilding && WasInputKeyJustPressed(EKeys::LeftMouseButton)) || Just(EJIPAction::Pick);
	const bool bPickHeld = (!bBuilding && IsInputKeyDown(EKeys::LeftMouseButton)) || Held(EJIPAction::Pick);
	if (bPickPressed)
	{
		Ch->PickAimed();
		PickRepeat = 0.25f;
	}
	else if (bPickHeld)
	{
		PickRepeat -= DeltaTime;
		if (PickRepeat <= 0.f)
		{
			Ch->PickAimed();
			PickRepeat += 1.f / GM->GetSkills().PickRate();   // 余りを持ち越して、フレームが粗くても平均の速さを保つ
			if (PickRepeat < -0.05f) { PickRepeat = 0.f; }
		}
	}
	// Q: 近くの装置 (発電機・回収機・仕分け機) を操作する。何も無ければディスカードトレイ
	if (Just(EJIPAction::Interact))
	{
		if (!GM->InteractMachines(Ch->GetActorLocation())) { GM->SellHeldAtTray(Ch->GetActorLocation()); }
	}
	if (Just(EJIPAction::Demolish)) { Ch->DemolishAimed(); }
	if (Just(EJIPAction::ConveyorLen)) { Ch->ToggleConveyorSnap(); }
	if (Just(EJIPAction::TogglePower)) { Ch->ToggleAimedMachine(); }
	if (Just(EJIPAction::Help))
	{
		if (AJIPHUD* Hud = Cast<AJIPHUD>(GetHUD())) { Hud->ToggleHelp(); }
	}
	if (Just(EJIPAction::BuildCycle))
	{
		if (Ch->IsBuildSelected()) { Ch->CycleBuildChoice(); }
		else if (Ch->IsHotbarSlotAvailable(AJIPCharacter::SlotBuild)) { GM->AddToast(jip::IsJapanese() ? TEXT("装置を置くには [5] 建設 を選ぼう") : TEXT("Select [5] Build to place machines."), FLinearColor(0.8f, 0.8f, 0.8f), 2.5f); }
		else { GM->AddToast(jip::IsJapanese() ? TEXT("発電機・回収機・仕分け機はスキルツリー [Tab] で開放") : TEXT("Unlock generators, collectors and sorters in the skill tree [Tab]."), FLinearColor(0.8f, 0.8f, 0.8f), 2.5f); }
	}

	// ---- ホットバー・図鑑 ----
	for (int32 I = 0; I < 9; ++I)
	{
		if (WasInputKeyJustPressed(Key(static_cast<EJIPAction>(static_cast<int32>(EJIPAction::Hotbar1) + I)))) { Ch->SelectHotbar(I); }
	}
	// ホイール: 建設中は、置く装置・移動・撤去を順に選ぶ (一覧の端を越えると、となりの道具へ)
	if (WasInputKeyJustPressed(EKeys::MouseScrollUp)) { Ch->WheelBuild(-1); }
	if (WasInputKeyJustPressed(EKeys::MouseScrollDown)) { Ch->WheelBuild(1); }
	if (WasInputKeyJustPressed(EKeys::Gamepad_LeftShoulder)) { Ch->CycleHotbar(-1); }
	if (WasInputKeyJustPressed(EKeys::Gamepad_RightShoulder)) { Ch->CycleHotbar(1); }
	if (Just(EJIPAction::SkillTree))
	{
		GM->ToggleTree();
		JIPAudio::Play(this, EJIPSound::UIOpen, 0.6f);
		SetTreeOpen(GM->IsTreeOpen());
	}
	if (Just(EJIPAction::Codex))
	{
		GM->ToggleCodex();
		JIPAudio::Play(this, EJIPSound::UIOpen, 0.6f, GM->IsCodexOpen() ? 1.f : 0.85f);
	}
}
