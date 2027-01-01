#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"

struct FJIPOptions;

/**
 * キー割り当て。行動ごとに、いま使うキーを持つ (設定の「キー」タブで変えられる。セーブに入る)。
 * マウスのボタン (左 = 拾う・回す / 右 = 道具を使う) とホイール、Esc (メニュー) は固定。
 */
enum class EJIPAction : uint8
{
	MoveForward, MoveBack, MoveLeft, MoveRight, Jump, Sprint, Crouch,
	Pick, Flip, Interact, TogglePower, Demolish, ConveyorLen, BuildCycle,
	SkillTree, Codex, Options, Pause, Help,
	Hotbar1, Hotbar2, Hotbar3, Hotbar4, Hotbar5, Hotbar6, Hotbar7, Hotbar8, Hotbar9,
	Count
};

namespace JIPInput
{
	constexpr int32 NumActions = static_cast<int32>(EJIPAction::Count);

	FKey DefaultKey(EJIPAction A);
	bool IsBindingKey(const FKey& K);
	FKey GetKey(const FJIPOptions& O, EJIPAction A);
	// 割り当てる。ほかの行動が同じキーを使っていたら、その行動に元のキーを渡して入れ替える
	void SetKey(FJIPOptions& O, EJIPAction A, const FKey& K);
	FString ActionName(EJIPAction A, bool bJapanese);
	FString KeyText(const FKey& K);
}
