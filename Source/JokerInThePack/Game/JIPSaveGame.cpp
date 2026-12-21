#include "Game/JIPSaveGame.h"

#include "Kismet/GameplayStatics.h"

UJIPSaveGame* UJIPSaveGame::LoadOrCreate()
{
	if (UGameplayStatics::DoesSaveGameExist(SlotName(), 0))
	{
		if (UJIPSaveGame* Loaded = Cast<UJIPSaveGame>(UGameplayStatics::LoadGameFromSlot(SlotName(), 0)))
		{
			if (Loaded->SaveVersion < 2)
			{
				// 垂直同期の初期値を ON に変えた。前の OFF は選んだものではなく初期値なので、1回だけ ON にする
				Loaded->Options.bVSync = true;
				Loaded->SaveVersion = 2;
			}
			return Loaded;
		}
	}
	return Cast<UJIPSaveGame>(UGameplayStatics::CreateSaveGameObject(UJIPSaveGame::StaticClass()));
}

void UJIPSaveGame::Save()
{
	UGameplayStatics::SaveGameToSlot(this, SlotName(), 0);
}
