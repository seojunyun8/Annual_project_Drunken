#include "BrewingInventory.h"

#include "Components/ActorComponent.h"
#include "Engine/Texture2D.h"
#include "GameFramework/Pawn.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

namespace BrewingInventory
{
namespace
{
    const FName SlotsName(TEXT("InventorySlots"));
    const FName DataName(TEXT("ItemData"));

    FBrewingItemView ReadItem(const UStruct& Struct, const void* Data)
    {
        // These are the stable member names serialized by ST_ItemData.
        static const FName IdName(TEXT("ItemID_3_D314A1FD40F2B48808A70C8DA92C918D"));
        static const FName LabelName(TEXT("ItemName_6_EC7AF05140622BE1B4AB5BB306EA4A7A"));
        static const FName IconName(TEXT("ItemIcon_9_1B583115402CB7C1C2D3D982830C83D8"));
        static const FName ClassName(TEXT("ItemClass_16_1648D52D4C693B04D2E8069D2EFD6496"));

        FBrewingItemView View;
        if (const FClassProperty* Class = FindFProperty<FClassProperty>(&Struct, ClassName))
        {
            View.ItemClass = Cast<UClass>(Class->GetObjectPropertyValue_InContainer(Data));
        }
        if (const FStrProperty* Id = FindFProperty<FStrProperty>(&Struct, IdName))
        {
            View.Id = FName(*Id->GetPropertyValue_InContainer(Data));
        }
        if (const FTextProperty* Label = FindFProperty<FTextProperty>(&Struct, LabelName))
        {
            View.Name = Label->GetPropertyValue_InContainer(Data);
        }
        if (const FObjectPropertyBase* Icon = FindFProperty<FObjectPropertyBase>(&Struct, IconName))
        {
            View.Icon = Cast<UTexture2D>(Icon->GetObjectPropertyValue_InContainer(Data));
        }
        return View;
    }

    const FArrayProperty* FindSlots(const UActorComponent& Component)
    {
        return FindFProperty<FArrayProperty>(Component.GetClass(), SlotsName);
    }
}

UActorComponent* FindComponent(const APawn* Pawn)
{
    if (!IsValid(Pawn))
    {
        return nullptr;
    }

    TInlineComponentArray<UActorComponent*> Components(Pawn);
    static const FName InventoryClassName(TEXT("BP_InventoryComponent_C"));
    for (UActorComponent* Component : Components)
    {
        for (const UClass* Class = Component->GetClass(); Class; Class = Class->GetSuperClass())
        {
            if (Class->GetFName() == InventoryClassName)
            {
                return Component;
            }
        }
    }
    return nullptr;
}

bool ReadSlot(const UActorComponent& Component, const int32 Slot, FBrewingItemView& View, FInstancedStruct* Data)
{
    const FArrayProperty* Slots = FindSlots(Component);
    const FStructProperty* Item = Slots ? CastField<FStructProperty>(Slots->Inner) : nullptr;
    if (!Item)
    {
        return false;
    }

    FScriptArrayHelper Array(Slots, Slots->ContainerPtrToValuePtr<void>(&Component));
    if (!Array.IsValidIndex(Slot))
    {
        return false;
    }

    const uint8* Entry = Array.GetRawPtr(Slot);
    View = ReadItem(*Item->Struct, Entry);
    View.Slot = Slot;
    if (!View.ItemClass)
    {
        return false;
    }
    if (Data)
    {
        Data->InitializeAs(Item->Struct, Entry);
    }
    return true;
}

TArray<FBrewingItemView> ReadSlots(const UActorComponent& Component)
{
    TArray<FBrewingItemView> Items;
    if (const FArrayProperty* Slots = FindSlots(Component))
    {
        const FScriptArrayHelper Array(Slots, Slots->ContainerPtrToValuePtr<void>(&Component));
        for (int32 Index = 0; Index < Array.Num(); ++Index)
        {
            FBrewingItemView Item;
            if (ReadSlot(Component, Index, Item))
            {
                Items.Add(MoveTemp(Item));
            }
        }
    }
    return Items;
}

FBrewingItemView ReadWorldItem(const AActor& Item)
{
    const FStructProperty* Data = FindFProperty<FStructProperty>(Item.GetClass(), DataName);
    return Data ? ReadItem(*Data->Struct, Data->ContainerPtrToValuePtr<void>(&Item)) : FBrewingItemView{};
}

bool RemoveItem(UActorComponent& Component, const int32 Slot)
{
    UFunction* Function = Component.FindFunction(TEXT("RemoveItem"));
    const FIntProperty* SlotIndex = Function ? FindFProperty<FIntProperty>(Function, TEXT("SlotIndex")) : nullptr;
    const FBoolProperty* Success = Function ? FindFProperty<FBoolProperty>(Function, TEXT("IsSuccess")) : nullptr;
    if (!SlotIndex || !Success)
    {
        return false;
    }

    FStructOnScope Parameters(Function);
    SlotIndex->SetPropertyValue_InContainer(Parameters.GetStructMemory(), Slot);
    Component.ProcessEvent(Function, Parameters.GetStructMemory());
    return Success->GetPropertyValue_InContainer(Parameters.GetStructMemory());
}

bool AddItem(UActorComponent& Component, const FInstancedStruct& Data)
{
    UFunction* Function = Component.FindFunction(TEXT("AddItem"));
    const FStructProperty* Item = Function ? FindFProperty<FStructProperty>(Function, TEXT("NewItem")) : nullptr;
    const FBoolProperty* Success = Function ? FindFProperty<FBoolProperty>(Function, TEXT("IsSuccess")) : nullptr;
    if (!Item || !Success || !Data.IsValid() || Item->Struct != Data.GetScriptStruct())
    {
        return false;
    }

    FStructOnScope Parameters(Function);
    Item->Struct->CopyScriptStruct(Item->ContainerPtrToValuePtr<void>(Parameters.GetStructMemory()), Data.GetMemory());
    Component.ProcessEvent(Function, Parameters.GetStructMemory());
    return Success->GetPropertyValue_InContainer(Parameters.GetStructMemory());
}
}
