#include "Game/JIPInput.h"

#include "Game/JIPSaveGame.h"

FKey JIPInput::DefaultKey(EJIPAction A)
{
	switch (A)
	{
	case EJIPAction::MoveForward: return EKeys::W;
	case EJIPAction::MoveBack: return EKeys::S;
	case EJIPAction::MoveLeft: return EKeys::A;
	case EJIPAction::MoveRight: return EKeys::D;
	case EJIPAction::Jump: return EKeys::SpaceBar;
	case EJIPAction::Sprint: return EKeys::LeftShift;
	case EJIPAction::Crouch: return EKeys::LeftControl;
	case EJIPAction::Pick: return EKeys::E;
	case EJIPAction::Flip: return EKeys::F;
	case EJIPAction::Interact: return EKeys::Q;
	case EJIPAction::TogglePower: return EKeys::G;
	case EJIPAction::Demolish: return EKeys::V;
	case EJIPAction::ConveyorLen: return EKeys::C;
	case EJIPAction::BuildCycle: return EKeys::R;
	case EJIPAction::SkillTree: return EKeys::Tab;
	case EJIPAction::Codex: return EKeys::X;
	case EJIPAction::Options: return EKeys::T;
	case EJIPAction::Pause: return EKeys::P;
	case EJIPAction::Help: return EKeys::H;   // F1 はエディタが奪う (ワイヤーフレーム表示になる)
	case EJIPAction::Hotbar1: return EKeys::One;
	case EJIPAction::Hotbar2: return EKeys::Two;
	case EJIPAction::Hotbar3: return EKeys::Three;
	case EJIPAction::Hotbar4: return EKeys::Four;
	case EJIPAction::Hotbar5: return EKeys::Five;
	case EJIPAction::Hotbar6: return EKeys::Six;
	case EJIPAction::Hotbar7: return EKeys::Seven;
	case EJIPAction::Hotbar8: return EKeys::Eight;
	case EJIPAction::Hotbar9: return EKeys::Nine;
	default: return EKeys::Invalid;
	}
}

// キーボードの直接入力とパッドで選べる候補をそろえる
bool JIPInput::IsBindingKey(const FKey& K)
{
	if (!K.IsValid() || K == EKeys::AnyKey || K == EKeys::Escape || K == EKeys::F3) { return false; }
#if !UE_BUILD_SHIPPING
	if (K == EKeys::F10) { return false; }
#endif
	return K.GetMenuCategory() == EKeys::NAME_KeyboardCategory && K.IsDigital() && K.IsBindableToActions()
		&& !K.IsTouch() && !K.IsGesture() && !K.IsDeprecated() && K != EKeys::MouseScrollUp && K != EKeys::MouseScrollDown;
}

FKey JIPInput::GetKey(const FJIPOptions& O, EJIPAction A)
{
	const int32 I = static_cast<int32>(A);
	if (O.Keys.IsValidIndex(I) && !O.Keys[I].IsNone())
	{
		const FKey K(O.Keys[I]);
		if (K.IsValid()) { return K; }
	}
	return DefaultKey(A);
}

void JIPInput::SetKey(FJIPOptions& O, EJIPAction A, const FKey& K)
{
	if (!K.IsValid()) { return; }
	while (O.Keys.Num() < NumActions) { O.Keys.Add(NAME_None); }
	const FKey Old = GetKey(O, A);
	for (int32 I = 0; I < NumActions; ++I)
	{
		if (I != static_cast<int32>(A) && GetKey(O, static_cast<EJIPAction>(I)) == K)
		{
			O.Keys[I] = Old.GetFName();   // 入れ替え
		}
	}
	O.Keys[static_cast<int32>(A)] = K.GetFName();
}

FString JIPInput::ActionName(EJIPAction A, bool bJa)
{
	struct FN { const TCHAR* En; const TCHAR* Ja; };
	static const FN Names[] = {
		{ TEXT("Move forward"), TEXT("前進") }, { TEXT("Move back"), TEXT("後退") }, { TEXT("Move left"), TEXT("左") }, { TEXT("Move right"), TEXT("右") },
		{ TEXT("Jump"), TEXT("ジャンプ") }, { TEXT("Sprint"), TEXT("ダッシュ") }, { TEXT("Crouch"), TEXT("しゃがむ") },
		{ TEXT("Pick up a card"), TEXT("カードを拾う") }, { TEXT("Flip a card"), TEXT("カードをめくる") },
		{ TEXT("Use machines / Delivery Box"), TEXT("装置・納品ボックスを操作") }, { TEXT("Machine power ON/OFF"), TEXT("装置の電源 ON/OFF") },
		{ TEXT("Remove a machine"), TEXT("装置を撤去") }, { TEXT("Conveyor snap ON/OFF"), TEXT("コンベアの吸着 ON/OFF") }, { TEXT("Next machine (build)"), TEXT("装置の切り替え (建設)") },
		{ TEXT("Skill tree"), TEXT("スキルツリー") }, { TEXT("Joker codex"), TEXT("ジョーカー図鑑") }, { TEXT("Options"), TEXT("設定") },
		{ TEXT("Pause"), TEXT("一時停止") }, { TEXT("Command list"), TEXT("コマンド一覧の表示切り替え") },
		{ TEXT("Hotbar slot 1"), TEXT("ホットバー 1") }, { TEXT("Hotbar slot 2"), TEXT("ホットバー 2") }, { TEXT("Hotbar slot 3"), TEXT("ホットバー 3") },
		{ TEXT("Hotbar slot 4"), TEXT("ホットバー 4") }, { TEXT("Hotbar slot 5"), TEXT("ホットバー 5") }, { TEXT("Hotbar slot 6"), TEXT("ホットバー 6") },
		{ TEXT("Hotbar slot 7"), TEXT("ホットバー 7") }, { TEXT("Hotbar slot 8"), TEXT("ホットバー 8") }, { TEXT("Hotbar slot 9"), TEXT("ホットバー 9") },
	};
	static_assert(UE_ARRAY_COUNT(Names) == NumActions, "JIPInput::ActionName: the table must have one row per action");
	const FN& N = Names[FMath::Clamp(static_cast<int32>(A), 0, NumActions - 1)];
	return bJa ? N.Ja : N.En;
}

FString JIPInput::KeyText(const FKey& K)
{
	if (K == EKeys::SpaceBar) { return TEXT("Space"); }
	if (K == EKeys::LeftControl) { return TEXT("L-Ctrl"); }
	if (K == EKeys::RightControl) { return TEXT("R-Ctrl"); }
	if (K == EKeys::LeftShift) { return TEXT("L-Shift"); }
	if (K == EKeys::RightShift) { return TEXT("R-Shift"); }
	if (K == EKeys::LeftAlt) { return TEXT("L-Alt"); }
	if (K == EKeys::RightAlt) { return TEXT("R-Alt"); }
	return K.GetDisplayName(false).ToString();
}
