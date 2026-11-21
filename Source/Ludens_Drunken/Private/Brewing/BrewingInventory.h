#pragma once

#include "Brewing/BrewingTypes.h"
#include "StructUtils/InstancedStruct.h"

class APawn;
class UActorComponent;

namespace BrewingInventory
{
    UActorComponent* FindComponent(const APawn* Pawn);
    bool ReadSlot(const UActorComponent& Component, int32 Slot, FBrewingItemView& View, FInstancedStruct* Data = nullptr);
    TArray<FBrewingItemView> ReadSlots(const UActorComponent& Component);
    FBrewingItemView ReadWorldItem(const AActor& Item);
    bool RemoveItem(UActorComponent& Component, const FInstancedStruct& Data);
    bool AddItem(UActorComponent& Component, const FInstancedStruct& Data);
}
