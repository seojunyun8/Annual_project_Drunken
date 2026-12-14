#include "TrashCan/TrashCan.h"

#include "Brewing/BrewingInventory.h"
#include "Camera/CameraComponent.h"
#include "CollisionQueryParams.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/Controller.h"
#include "GameFramework/GameStateBase.h"
#include "Net/UnrealNetwork.h"
#include "UObject/UnrealType.h"

namespace
{
    ACharacter* FindBlocker(AActor* Interactor, const UWorld* World)
    {
        static const TSoftClassPtr<ACharacter> BlockerClass(FSoftObjectPath(
            TEXT("/Game/FirstPerson/Blueprints/BP_BlockerCharacter.BP_BlockerCharacter_C")));

        ACharacter* Character = Cast<ACharacter>(Interactor);
        const UClass* RoleClass = BlockerClass.Get();
        return World && RoleClass && IsValid(Character) && Character->GetWorld() == World && Character->IsA(RoleClass)
            ? Character : nullptr;
    }

    UActorComponent* ReadSelectedItem(const ACharacter& Character, FBrewingItemView& Item)
    {
        UActorComponent* Inventory = BrewingInventory::FindComponent(&Character);
        const FIntProperty* CurrentSlot = Inventory
            ? FindFProperty<FIntProperty>(Inventory->GetClass(), TEXT("CurrentSlotIndex")) : nullptr;
        return CurrentSlot && BrewingInventory::ReadSlot(*Inventory, CurrentSlot->GetPropertyValue_InContainer(Inventory), Item)
            ? Inventory : nullptr;
    }
}

UTrashCanCooldownComponent::UTrashCanCooldownComponent()
{
    SetIsReplicatedByDefault(true);
}

void UTrashCanCooldownComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME_CONDITION(UTrashCanCooldownComponent, ReadyAt, COND_OwnerOnly);
}

double ATrashCan::GetServerTime() const
{
    const UWorld* World = GetWorld();
    const AGameStateBase* GameState = World->GetGameState();
    return GameState ? GameState->GetServerWorldTimeSeconds() : World->GetTimeSeconds();
}

UActorComponent* ATrashCan::FindDiscardableItem(AActor* Interactor, FBrewingItemView& Item) const
{
    const ACharacter* Blocker = FindBlocker(Interactor, GetWorld());
    if (!Blocker)
    {
        return nullptr;
    }

    const UTrashCanCooldownComponent* Cooldown = Blocker->FindComponentByClass<UTrashCanCooldownComponent>();
    if (Cooldown && (Cooldown->bDiscardInProgress || GetServerTime() < Cooldown->ReadyAt))
    {
        return nullptr;
    }
    UActorComponent* Inventory = ReadSelectedItem(*Blocker, Item);
    if (!Inventory)
    {
        return nullptr;
    }

    static const TSoftClassPtr<AActor> BatClass(FSoftObjectPath(
        TEXT("/Game/Blueprints/Interactables/Items/BP_Bat.BP_Bat_C")));
    const UClass* ProtectedClass = BatClass.Get();
    return ProtectedClass && Item.ItemClass->IsChildOf(ProtectedClass) ? nullptr : Inventory;
}

bool ATrashCan::CanDiscardItem(AActor* Interactor) const
{
    FBrewingItemView Item;
    return FindDiscardableItem(Interactor, Item) != nullptr;
}

FText ATrashCan::GetDiscardInteractionText(AActor* Interactor) const
{
    FBrewingItemView Item;
    if (!FindDiscardableItem(Interactor, Item))
    {
        return FText::GetEmpty();
    }

    const FText FallbackName = Item.Id.IsNone() ? NSLOCTEXT("TrashCan", "UnknownItem", "아이템") : FText::FromName(Item.Id);
    const FText& ItemName = Item.Name.IsEmpty() ? FallbackName : Item.Name;
    return FText::Format(NSLOCTEXT("TrashCan", "DiscardItem", "<Bold>[E]</> {0} 버리기"), ItemName);
}

bool ATrashCan::IsInView(const ACharacter& Blocker) const
{
    const UCameraComponent* Camera = Blocker.FindComponentByClass<UCameraComponent>();
    const AController* Controller = Blocker.GetController();
    const FNumericProperty* Range = FindFProperty<FNumericProperty>(Blocker.GetClass(), TEXT("InteractionDistance"));
    if (!Camera || !Controller || !Range || !Range->IsFloatingPoint())
    {
        return false;
    }

    const FVector Start = Camera->GetComponentLocation();
    const FVector End = Start + Controller->GetControlRotation().Vector()
        * Range->GetFloatingPointPropertyValue(Range->ContainerPtrToValuePtr<void>(&Blocker));
    FHitResult Hit;
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(TrashCanDiscard), false, &Blocker);
    return GetWorld()->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Query) && Hit.GetActor() == this;
}

void ATrashCan::TryDiscardItem(AActor* Interactor)
{
    if (!HasAuthority())
    {
        return;
    }

    FBrewingItemView Item;
    UActorComponent* Inventory = FindDiscardableItem(Interactor, Item);
    if (!Inventory)
    {
        return;
    }

    ACharacter& Blocker = *CastChecked<ACharacter>(Interactor);
    if (!Blocker.HasAuthority() || !IsInView(Blocker))
    {
        return;
    }

    UTrashCanCooldownComponent* Cooldown = Blocker.FindComponentByClass<UTrashCanCooldownComponent>();
    if (!Cooldown)
    {
        Cooldown = NewObject<UTrashCanCooldownComponent>(&Blocker);
        Blocker.AddInstanceComponent(Cooldown);
        Cooldown->RegisterComponent();
    }

    TGuardValue<bool> DiscardGuard(Cooldown->bDiscardInProgress, true);
    if (BrewingInventory::RemoveItem(*Inventory, Item.Slot))
    {
        Cooldown->ReadyAt = GetServerTime() + CooldownSeconds;
        Blocker.ForceNetUpdate();
    }
}
