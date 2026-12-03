#pragma once

#include "Components/ActorComponent.h"
#include "GameFramework/Actor.h"
#include "TrashCan.generated.h"

class ACharacter;
struct FBrewingItemView;

UCLASS(NotBlueprintable)
class UTrashCanCooldownComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    UTrashCanCooldownComponent();

private:
    friend class ATrashCan;

    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

    UPROPERTY(Replicated)
    double ReadyAt = 0.0;

    bool bDiscardInProgress = false;
};

/** Item disposal for the existing BP_TrashCan interaction. */
UCLASS(Abstract, Blueprintable)
class LUDENS_DRUNKEN_API ATrashCan : public AActor
{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintPure, Category = "Trash Can")
    bool CanDiscardItem(AActor* Interactor) const;

    UFUNCTION(BlueprintPure, Category = "Trash Can")
    FText GetDiscardInteractionText(AActor* Interactor) const;

    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Trash Can")
    void TryDiscardItem(AActor* Interactor);

private:
    UActorComponent* FindDiscardableItem(AActor* Interactor, FBrewingItemView& Item) const;
    double GetServerTime() const;
    bool IsInView(const ACharacter& Blocker) const;

    UPROPERTY(EditDefaultsOnly, Category = "Trash Can", meta = (ClampMin = "0.0", Units = "s"))
    float CooldownSeconds = 60.0f;
};
