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
#include "Game/JIPMachine.h"
#include "Game/JIPSaveGame.h"
#include "InputCoreTypes.h"
#include "InputKeyEventArgs.h"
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
	LastCursor = FVector2D(-1., -1.);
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

bool AJIPPlayerController::InputKey(const FInputKeyEventArgs& Params)
{
	// スティックは操作に使った値で判定する。方向ボタンも XInput が生値から合成する。
	if (Params.Event == IE_Pressed || Params.Event == IE_DoubleClick)
	{
		const FKey& K = Params.Key;
		const bool bLeftDirection = K == EKeys::Gamepad_LeftStick_Left || K == EKeys::Gamepad_LeftStick_Right
			|| K == EKeys::Gamepad_LeftStick_Up || K == EKeys::Gamepad_LeftStick_Down;
		const bool bRightDirection = K == EKeys::Gamepad_RightStick_Left || K == EKeys::Gamepad_RightStick_Right
			|| K == EKeys::Gamepad_RightStick_Up || K == EKeys::Gamepad_RightStick_Down;
		if (!bRightDirection && (!bLeftDirection || bTreeCursor)) { bUsingGamepad = Params.IsGamepad(); }
	}
	else if (Params.Event == IE_Axis && !Params.IsGamepad() && FMath::Abs(Params.AmountDepressed) > 0.01f) { bUsingGamepad = false; }
	return Super::InputKey(Params);
}

void AJIPPlayerController::FlushPressedKeys()
{
	// フォーカス喪失で UE が生成する解放を短押しにしない。
	InspectMouseTime = InspectTriggerTime = -1.0;
	bKeysFlushed = true;
	OptDirection = 0;
	Super::FlushPressedKeys();
}

int32 AJIPPlayerController::OptionStep(float DeltaTime, bool bCapture, bool bSlider)
{
	// 設定内で新しく押したキーだけを、そのキーが離されるまで繰り返す。
	for (const FKey& K : { EKeys::Left, EKeys::A, EKeys::Gamepad_DPad_Left, EKeys::Gamepad_LeftStick_Left,
		EKeys::Right, EKeys::D, EKeys::Gamepad_DPad_Right, EKeys::Gamepad_LeftStick_Right })
	{
		if ((bCapture && !K.IsGamepadKey()) || !WasInputKeyJustPressed(K)) { continue; }
		const int32 Step = (K == EKeys::Left || K == EKeys::A || K == EKeys::Gamepad_DPad_Left || K == EKeys::Gamepad_LeftStick_Left) ? -1 : 1;
		OptRepeatKey = K;
		OptDirection = bCapture || bSlider ? Step : 0;
		bRepeatCapture = bCapture;
		OptRepeat = 0.4f;
		return Step;
	}
	if (!OptDirection || bCapture != bRepeatCapture || (!bCapture && !bSlider) || !IsInputKeyDown(OptRepeatKey))
	{
		OptDirection = 0;
		return 0;
	}
	OptRepeat -= DeltaTime;
	if (OptRepeat > 0.f) { return 0; }
	OptRepeat = bCapture ? 0.09f : 0.05f;
	return OptDirection;
}

void AJIPPlayerController::PlayerTick(float DeltaTime)
{
	struct FExtProf { double T0 = FPlatformTime::Seconds(); ~FExtProf() { GJIPProfExt[3] += (FPlatformTime::Seconds() - T0) * 1000.0; } } ExtProf;
	Super::PlayerTick(DeltaTime);
	const bool bIgnoreTap = bKeysFlushed;
	bKeysFlushed = false;
	FVector2D Cursor;
	if (bTreeCursor && GetMousePosition(Cursor.X, Cursor.Y))
	{
		if (LastCursor.X >= 0. && !Cursor.Equals(LastCursor, 0.5)) { bUsingGamepad = false; }
		LastCursor = Cursor;
	}

	AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
	AJIPCharacter* Ch = Cast<AJIPCharacter>(GetPawn());
	if (!GM || !Ch) { return; }

	AJIPHUD* CapHud = Cast<AJIPHUD>(GetHUD());
	const bool bCapturing = CapHud && CapHud->IsCapturingKey();
	if (!bCapturing && WasInputKeyJustPressed(EKeys::F3)) { bShowDebug = !bShowDebug; }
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
	// 画面を閉じたとき、押しっぱなしのボタンで拾ったり投げたりしない
	if (Phase != EJIPPhase::Playing || GM->IsOptionsOpen() || GM->IsTreeOpen() || GM->IsCodexOpen() || GM->IsInspectOpen())
	{
		bPicking = false;
		UseSlot = INDEX_NONE;
		InspectMouseTime = InspectTriggerTime = -1.0;
	}
	if (!GM->IsOptionsOpen()) { OptDirection = 0; }
	const FJIPOptions& Opt = GM->GetOptions();
	auto Key = [&Opt](EJIPAction A) { return JIPInput::GetKey(Opt, A); };
	// ゲームパッド (ボタンは固定): 左スティック=移動 / 右スティック=視点 / A=ジャンプ / X=操作 / Y=めくる / B=壊す / LT=拾う / RT=道具 / LB・RB=ホットバー
	//   L3=走る / R3=しゃがむ / Start=一時停止 / Back=スキルツリー / 十字キー 上=図鑑 下=ヘルプ 左=建設の切り替え 右=電源
	const bool bBuilding = Ch->IsBuildSelected();
	const bool bSnap = bBuilding && (Ch->IsConveyorSelected() || (Ch->GetMovingMachine() && Ch->GetMovingMachine()->GetKind() == jip::EMachine::Conveyor));
	auto Pad = [bBuilding, bSnap](EJIPAction A) -> FKey
	{
		switch (A)
		{
		case EJIPAction::Jump: return EKeys::Gamepad_FaceButton_Bottom;
		case EJIPAction::Interact: return EKeys::Gamepad_FaceButton_Left;
		case EJIPAction::Flip: return bSnap ? EKeys::Invalid : EKeys::Gamepad_FaceButton_Top;
		case EJIPAction::ConveyorLen: return bSnap ? EKeys::Gamepad_FaceButton_Top : EKeys::Invalid;
		case EJIPAction::Demolish: return EKeys::Gamepad_FaceButton_Right;
		case EJIPAction::Sprint: return EKeys::Gamepad_LeftThumbstick;
		case EJIPAction::Crouch: return EKeys::Gamepad_RightThumbstick;
		case EJIPAction::Pause: return EKeys::Gamepad_Special_Right;
		case EJIPAction::SkillTree: return EKeys::Gamepad_Special_Left;
		case EJIPAction::Codex: return EKeys::Gamepad_DPad_Up;
		case EJIPAction::Help: return EKeys::Gamepad_DPad_Down;
		case EJIPAction::BuildCycle: return EKeys::Gamepad_DPad_Left;
		case EJIPAction::TogglePower: return EKeys::Gamepad_DPad_Right;
		case EJIPAction::Pick: return bBuilding ? EKeys::Invalid : EKeys::Gamepad_LeftTrigger;
		default: return FKey();
		}
	};
	auto Just = [this, &Key, &Pad](EJIPAction A) { const FKey P = Pad(A); return WasInputKeyJustPressed(Key(A)) || (P.IsValid() && WasInputKeyJustPressed(P)); };
	auto Held = [this, &Key, &Pad](EJIPAction A) { const FKey P = Pad(A); return IsInputKeyDown(Key(A)) || (P.IsValid() && IsInputKeyDown(P)); };
	auto Released = [this, &Key, &Pad](EJIPAction A) { const FKey P = Pad(A); return WasInputKeyJustReleased(Key(A)) || (P.IsValid() && WasInputKeyJustReleased(P)); };
	// メニュー用: 十字キーと左スティック、A (決定)、B (戻る)
	auto JustAny = [this](std::initializer_list<FKey> Keys) { for (const FKey& K : Keys) { if (WasInputKeyJustPressed(K)) { return true; } } return false; };
	if (Released(EJIPAction::Jump)) { Ch->StopJumping(); }
	auto NavUp = [&]() { return JustAny({ EKeys::Up, EKeys::W, EKeys::Gamepad_DPad_Up, EKeys::Gamepad_LeftStick_Up }); };
	auto NavDown = [&]() { return JustAny({ EKeys::Down, EKeys::S, EKeys::Gamepad_DPad_Down, EKeys::Gamepad_LeftStick_Down }); };
	auto NavLeft = [&]() { return JustAny({ EKeys::Left, EKeys::A, EKeys::Gamepad_DPad_Left, EKeys::Gamepad_LeftStick_Left }); };
	auto NavRight = [&]() { return JustAny({ EKeys::Right, EKeys::D, EKeys::Gamepad_DPad_Right, EKeys::Gamepad_LeftStick_Right }); };
	auto NavOk = [&]() { return JustAny({ EKeys::Enter, EKeys::SpaceBar, EKeys::Gamepad_FaceButton_Bottom }); };
	auto NavBack = [&]() { return JustAny({ EKeys::Escape, EKeys::Gamepad_FaceButton_Right }); };
	// ---- オプション画面 (T) ----
	const bool bMenuKey = NavUp() || NavDown() || NavLeft() || NavRight() || NavOk() || NavBack();
	const bool bOptionsShortcut = !bCapturing && WasInputKeyJustPressed(Key(EJIPAction::Options));
	if (bOptionsShortcut && (Phase == EJIPPhase::Playing || Phase == EJIPPhase::Paused)
		&& !GM->IsInspectOpen() && !GM->IsTreeOpen() && !GM->IsCodexOpen()
		&& (Phase != EJIPPhase::Paused || !bMenuKey)
		&& (!GM->IsOptionsOpen() || (!bMenuKey && !JustAny({ EKeys::Q, EKeys::E, EKeys::PageUp, EKeys::PageDown, EKeys::R }))))
	{
		OptDirection = 0;
		GM->ToggleOptions();
		JIPAudio::Play(this, EJIPSound::UIOpen, 0.6f, GM->IsOptionsOpen() ? 1.f : 0.85f);
		Ch->SetSprintHeld(false);
		SetTreeOpen(GM->IsOptionsOpen() || Phase == EJIPPhase::Paused);
		return;
	}
	if ((Phase == EJIPPhase::Playing || Phase == EJIPPhase::Paused || Phase == EJIPPhase::Title) && GM->IsOptionsOpen())
	{
		AJIPHUD* Hud = Cast<AJIPHUD>(GetHUD());
		Ch->SetSprintHeld(false);
		if (bCapturing && Hud)
		{
			// キー割り当て: 次に押したキーを割り当てる (Esc でやめる。マウスのボタン・ゲームパッドは割り当てない)
			const int32 Step = OptionStep(DeltaTime, true, false);
			if (NavBack()) { Hud->OptionsCancelCapture(); }
			else if (WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Bottom)) { Hud->OptionsConfirmCandidate(); }
			else if (Step) { Hud->OptionsCycleCandidate(Step); }
			else
			{
				TArray<FKey> All;
				EKeys::GetAllKeys(All);
				for (const FKey& K : All)
				{
					if (JIPInput::IsBindingKey(K) && WasInputKeyJustPressed(K)) { Hud->OptionsCaptureKey(K); break; }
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
			if (JustAny({ EKeys::R, EKeys::Gamepad_FaceButton_Top })) { Hud->OptionsResetTab(); }
			if (NavOk()) { Hud->OptionsActivate(); }
			if (WasInputKeyJustPressed(EKeys::MouseScrollUp)) { Hud->OptionsWheel(-1); }
			if (WasInputKeyJustPressed(EKeys::MouseScrollDown)) { Hud->OptionsWheel(1); }
			const int32 Step = OptionStep(DeltaTime, false, Hud->OptionsSelectedIsSlider());
			if (Step) { Hud->OptionsChange(Step); }
			Hud->OptionsMouse(WasInputKeyJustPressed(EKeys::LeftMouseButton), IsInputKeyDown(EKeys::LeftMouseButton));
		}
		SetTreeOpen(GM->IsOptionsOpen() || Phase != EJIPPhase::Playing); // マウスカーソルを出す (ツリーと同じ入力モード)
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
		if (Opt.bScreenShake)
		{
			R.Yaw += 14.f * static_cast<float>(FMath::Sin(T * 0.15));
			R.Pitch += 2.f * static_cast<float>(FMath::Sin(T * 0.11));
		}
		SetControlRotation(R);
		SetTreeOpen(true);   // マウスカーソルを出す
		if (AJIPHUD* Hud = Cast<AJIPHUD>(GetHUD()))
		{
			if (NavUp()) { Hud->UiNav(-1); }
			else if (NavDown()) { Hud->UiNav(1); }
			else if (NavLeft()) { Hud->UiAdjust(-1); }
			else if (NavRight()) { Hud->UiAdjust(1); }
			if (NavOk()) { Hud->UiConfirm(); }
			else if (NavBack()) { Hud->UiBack(); }
			Hud->UiMouse(WasInputKeyJustPressed(EKeys::LeftMouseButton));
		}
		return;
	}
	// ---- ジョーカーの拡大表示 (スロットマシンの画面をクリックで開く) ----
	if (Phase == EJIPPhase::Playing && GM->IsInspectOpen())
	{
		Ch->SetSprintHeld(false);
		if (NavBack() || NavOk() || WasInputKeyJustPressed(EKeys::LeftMouseButton) || (!bMenuKey && Just(EJIPAction::Interact)))
		{
			GM->CloseInspect();
			JIPAudio::Play(this, EJIPSound::UIOpen, 0.6f, 0.85f);
		}
		else if (NavLeft() || WasInputKeyJustPressed(EKeys::MouseScrollUp)) { GM->InspectStep(-1); }
		else if (NavRight() || WasInputKeyJustPressed(EKeys::MouseScrollDown)) { GM->InspectStep(1); }
		SetTreeOpen(GM->IsInspectOpen());
		return;
	}
	// 図鑑を閉じる操作は、背後の建設や移動には渡さない
	if (Phase == EJIPPhase::Playing && GM->IsCodexOpen())
	{
		Ch->SetSprintHeld(false);
		if (NavBack() || Just(EJIPAction::Codex)) { GM->ToggleCodex(); }
		else if (Just(EJIPAction::SkillTree)) { GM->ToggleTree(); }
		else if (Just(EJIPAction::Pause)) { GM->ToggleCodex(); GM->TogglePause(); }
		SetTreeOpen(GM->IsTreeOpen());
		return;
	}
	// ---- スキルツリー (Tab) ----
	if (Phase == EJIPPhase::Playing && GM->IsTreeOpen())
	{
		AJIPHUD* Hud = Cast<AJIPHUD>(GetHUD());
		Ch->SetSprintHeld(false);
		if ((!bMenuKey && Just(EJIPAction::SkillTree)) || NavBack())
		{
			GM->ToggleTree();
			JIPAudio::Play(this, EJIPSound::UIOpen, 0.6f, 0.85f);
		}
		else if ((!bMenuKey && WasInputKeyJustPressed(Key(EJIPAction::Codex))) || WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Top))
		{
			GM->ToggleCodex();
			JIPAudio::Play(this, EJIPSound::UIOpen, 0.6f);
		}
		else if (Hud)
		{
			if (NavUp()) { Hud->TreeMove(0, -1); }
			else if (NavDown()) { Hud->TreeMove(0, 1); }
			else if (NavLeft()) { Hud->TreeMove(-1, 0); }
			else if (NavRight()) { Hud->TreeMove(1, 0); }
#if JIP_DEBUG_TOOLS
			if (WasInputKeyJustPressed(EKeys::F9)) { GM->GrantTestChips(); }
#endif
			if (NavOk() && !Hud->IsTreeAnimating())
			{
				GM->TryBuySkill(static_cast<jip::ESkill>(Hud->GetTreeSelection()));
			}
			else if (WasInputKeyJustPressed(EKeys::LeftMouseButton) && !Hud->IsTreeAnimating())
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
		if (!bMenuKey && Just(EJIPAction::Pause))
		{
			if (GM->GetSave()) { GM->GetSave()->Save(); }
			GM->TogglePause();
			SetTreeOpen(false);
			return;
		}
		if (Hud)
		{
			if (NavUp()) { Hud->UiNav(-1); }
			else if (NavDown()) { Hud->UiNav(1); }
			else if (NavLeft()) { Hud->UiAdjust(-1); }
			else if (NavRight()) { Hud->UiAdjust(1); }
			if (NavOk()) { Hud->UiConfirm(); }
			else if (NavBack()) { Hud->UiBack(); }
			Hud->UiMouse(WasInputKeyJustPressed(EKeys::LeftMouseButton));
		}
		SetTreeOpen(GM->GetPhase() != EJIPPhase::Playing || GM->IsOptionsOpen());
		return;
	}

	// 開いたフレームの入力も、移動や道具に渡さない
	if (Just(EJIPAction::SkillTree) || Just(EJIPAction::Codex))
	{
		Ch->SetSprintHeld(false);
		if (Just(EJIPAction::SkillTree)) { GM->ToggleTree(); }
		else { GM->ToggleCodex(); }
		JIPAudio::Play(this, EJIPSound::UIOpen, 0.6f);
		SetTreeOpen(GM->IsTreeOpen());
		return;
	}

	// ---- 視点 ----
	float MX = 0.f, MY = 0.f;
	GetInputMouseDelta(MX, MY);
	FRotator R = GetControlRotation();
	// コンベアは始点と終点で向きが決まるので、回さない (左クリックは「続けて置くのを終わる」)
	const bool bLeftPress = JustAny({ EKeys::LeftMouseButton, EKeys::Gamepad_LeftTrigger });
	const bool bLeftHold = IsInputKeyDown(EKeys::LeftMouseButton) || IsInputKeyDown(EKeys::Gamepad_LeftTrigger);
	const bool bRotatingBuild = bBuilding && !Ch->IsConveyorSelected() && bLeftHold
		&& (Ch->GetBuildTool() == AJIPCharacter::EBuildTool::Place || Ch->GetMovingMachine());
	const float Sens = MouseSensitivity * Opt.MouseSens;
	const float SignX = Opt.bInvertX ? -1.f : 1.f;
	const float SignY = Opt.bInvertY ? -1.f : 1.f;
	if (bRotatingBuild) { Ch->RotateBuildBy(MX * Sens * SignX); }   // 視点は回さず、置く向きをまわす
	else { R.Yaw += MX * Sens * SignX; }
	// 右スティック (1秒に 150 度 x 感度)
	const float PadX = GetInputAnalogKeyState(EKeys::Gamepad_RightX), PadY = GetInputAnalogKeyState(EKeys::Gamepad_RightY);
	const float PadRate = 150.f * DeltaTime * Opt.MouseSens;
	if (FMath::Abs(PadX) > 0.15f) { bUsingGamepad = true; if (bRotatingBuild) { Ch->RotateBuildBy(PadX * PadRate * 0.3f * SignX); } else { R.Yaw += PadX * PadRate * SignX; } }
	if (FMath::Abs(PadY) > 0.15f) { bUsingGamepad = true; R.Pitch += PadY * PadRate * SignY * -1.f; }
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
		if (FMath::Abs(LY) > 0.2f) { bUsingGamepad = true; F += LY; }
		if (FMath::Abs(LX) > 0.2f) { bUsingGamepad = true; S += LX; }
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

	// ---- カード ----
	// 右クリック長押し: 掘る / 左クリック・E: 拾う (長押しで連続) / F: めくる
	// 右クリック: ホットバーで選んでいる道具を使う
	const bool bUsePressed = JustAny({ EKeys::RightMouseButton, EKeys::Gamepad_RightTrigger });
	const bool bSelectMachine = bUsePressed && bBuilding && Ch->GetBuildTool() != AJIPCharacter::EBuildTool::Place && !Ch->GetMovingMachine();
	if (bSelectMachine) { Ch->UpdateAimedMachine(true); }
	if (bUsePressed) { UseSlot = Ch->GetHotbarSlot(); }
	else if (!IsInputKeyDown(EKeys::RightMouseButton) && !IsInputKeyDown(EKeys::Gamepad_RightTrigger)) { UseSlot = INDEX_NONE; }
	if (UseSlot == Ch->GetHotbarSlot()) { Ch->UseHeld(DeltaTime, bUsePressed); }
	else { UseSlot = INDEX_NONE; }
	if (Just(EJIPAction::Flip)) { Ch->FlipAimed(); }
	// 建設中は、左クリックを押したままマウスを左右に動かすと置く向きがまわる (カードは E で拾う)
	const bool bFinishChain = bBuilding && Ch->IsConveyorChaining() && bLeftPress;
	if (bFinishChain) { Ch->EndConveyorChain(); }
	// 建設中は左クリックの長押しが回転なので、スロットマシンを短くクリックして離したときだけ開く
	if (bBuilding && !bIgnoreTap && !bFinishChain && !Ch->IsConveyorChaining() && !Ch->GetMovingMachine()
		&& !(bRotatingBuild && (FMath::Abs(MX) > 0.01f || FMath::Abs(PadX) > 0.15f)))
	{
		const double Now = GetWorld()->GetRealTimeSeconds();
		const bool bOverScreen = bLeftPress && GM->GetJokerScreenInView(Ch->GetViewLocation(), Ch->GetViewRotation().Vector()) != INDEX_NONE;
		auto Tapped = [&](const FKey& Button, double& PressTime)
		{
			if (WasInputKeyJustPressed(Button)) { PressTime = bOverScreen ? Now : -1.0; }
			const bool bReleased = WasInputKeyJustReleased(Button);
			const bool bTap = bReleased && PressTime >= 0.0 && Now - PressTime < 0.3;
			if (bReleased || !IsInputKeyDown(Button)) { PressTime = -1.0; }
			return bTap;
		};
		const bool bMouseTap = Tapped(EKeys::LeftMouseButton, InspectMouseTime);
		const bool bTriggerTap = Tapped(EKeys::Gamepad_LeftTrigger, InspectTriggerTime);
		if ((bMouseTap || bTriggerTap) && GM->TryInspectJokerInView(Ch->GetViewLocation(), Ch->GetViewRotation().Vector()))
		{
			InspectMouseTime = InspectTriggerTime = -1.0;
			SetTreeOpen(true);
			return;
		}
	}
	else { InspectMouseTime = InspectTriggerTime = -1.0; }
	const bool bPickPressed = (!bBuilding && WasInputKeyJustPressed(EKeys::LeftMouseButton)) || Just(EJIPAction::Pick);
	const bool bPickHeld = (!bBuilding && IsInputKeyDown(EKeys::LeftMouseButton)) || Held(EJIPAction::Pick);
	bPicking = bPickPressed || (bPicking && bPickHeld);
	if (bPickPressed)
	{
		// 拾える札と飾り棚は PickAimed で更新した同じ照準を使う。
		Ch->PickAimed();
		if (!bBuilding && bLeftPress && Ch->GetAimedScreen() != INDEX_NONE
			&& GM->TryInspectJokerInView(Ch->GetViewLocation(), Ch->GetViewRotation().Vector()))
		{
			bPicking = false;
			SetTreeOpen(true);
			return;
		}
		PickRepeat = 0.25f;
	}
	else if (bPicking)
	{
		const float Interval = 1.f / GM->GetSkills().PickRate();
		constexpr int32 MaxPicksPerFrame = 5;
		// 長い停止のぶんは次のフレームまで貯め込まない。
		PickRepeat = FMath::Max(PickRepeat - DeltaTime, -(MaxPicksPerFrame - 1) * Interval);
		for (int32 I = 0; I < MaxPicksPerFrame && PickRepeat <= 0.f; ++I)
		{
			const auto Before = GM->GetStack().Cards().size();
			const int32 JokersBefore = GM->GetFoundJokers().Num();
			if (!Ch->PickAimed())
			{
				PickRepeat = Interval;
				break;
			}
			PickRepeat += Interval;
			// 満杯なら打ち切り。役判定・ジョーカー発見の続きは次のフレームへ。
			if (GM->GetHeldRoom() == 0) { PickRepeat = Interval; break; }
			if (GM->GetStack().Cards().size() < Before || GM->GetFoundJokers().Num() != JokersBefore) { break; }
		}
	}
	const bool bInteract = Just(EJIPAction::Interact);
	const bool bDemolish = Just(EJIPAction::Demolish);
	const bool bPower = Just(EJIPAction::TogglePower);
	// 右クリックと V が同時でも、撤去した装置の奥を取り直さない。
	if (!bSelectMachine && (bInteract || bDemolish || bPower)) { Ch->UpdateAimedMachine(true); }
	if (bInteract)
	{
		if (!GM->InteractMachines(Ch->GetActorLocation())) { GM->SellHeldAtTray(Ch->GetActorLocation()); }
	}
	if (bDemolish) { Ch->DemolishAimed(); }
	if (Just(EJIPAction::ConveyorLen)) { Ch->ToggleConveyorSnap(); }
	if (bPower) { Ch->ToggleAimedMachine(); }
	if (Just(EJIPAction::Help))
	{
		if (AJIPHUD* Hud = Cast<AJIPHUD>(GetHUD())) { Hud->ToggleHelp(); }
	}
	if (Just(EJIPAction::BuildCycle))
	{
		if (Ch->IsBuildSelected()) { Ch->CycleBuildChoice(); }
		else if (Ch->IsHotbarSlotAvailable(AJIPCharacter::SlotBuild)) { GM->AddToast(jip::IsJapanese() ? TEXT("[5] 建設で装置を置こう") : TEXT("Select [5] Build to place machines."), FLinearColor(0.8f, 0.8f, 0.8f), 2.5f); }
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
}
