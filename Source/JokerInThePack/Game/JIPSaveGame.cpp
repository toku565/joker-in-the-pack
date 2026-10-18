#include "Game/JIPSaveGame.h"

#include "Kismet/GameplayStatics.h"

UJIPSaveGame* UJIPSaveGame::LoadOrCreate()
{
	if (UGameplayStatics::DoesSaveGameExist(SlotName(), 0))
	{
		if (UJIPSaveGame* Loaded = Cast<UJIPSaveGame>(UGameplayStatics::LoadGameFromSlot(SlotName(), 0)))
		{
			return Loaded;
		}
	}
	return Cast<UJIPSaveGame>(UGameplayStatics::CreateSaveGameObject(UJIPSaveGame::StaticClass()));
}

void UJIPSaveGame::Save()
{
	UGameplayStatics::SaveGameToSlot(this, SlotName(), 0);
}
