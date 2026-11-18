#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SecretPassage.generated.h"

class ACharacter;
class UArrowComponent;
class UNiagaraComponent;
class USceneComponent;
class UStaticMeshComponent;

/** Runtime implementation for BP_SecretPassage's existing BPI_Interactable adapters. */
UCLASS(Blueprintable)
class LUDENS_DRUNKEN_API ASecretPassage : public AActor
{
    GENERATED_BODY()

public:
    ASecretPassage();

    UFUNCTION(BlueprintPure, Category = "Secret Passage")
    bool CanPassageInteract(AActor* Interactor) const;

    UFUNCTION(BlueprintPure, Category = "Secret Passage")
    FText GetPassageInteractionText(AActor* Interactor) const;

    /** Called by Interact after the character's existing Server_TryInteract RPC. */
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Secret Passage")
    bool TryUsePassage(AActor* Interactor);

    UFUNCTION(BlueprintPure, Category = "Secret Passage")
    float GetRemainingCooldown() const;

    /** Assign A -> B and B -> A on two placed instances of the same Blueprint. */
    UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Replicated, Category = "Secret Passage")
    TObjectPtr<ASecretPassage> LinkedPassage;

    /** Both endpoints use the larger configured duration, so the pair stays in sync. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Secret Passage", meta = (ClampMin = "0.0", Units = "s"))
    float CooldownSeconds = 30.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Secret Passage")
    TSubclassOf<ACharacter> DrinkerCharacterClass;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Secret Passage")
    FText InteractionText;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Secret Passage|Components")
    TObjectPtr<UStaticMeshComponent> Cube;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Secret Passage|Components")
    TObjectPtr<UNiagaraComponent> PortalEffect;

    /** Arrival position is the character's capsule center, not its feet. Arrow sets facing. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Secret Passage|Components")
    TObjectPtr<UArrowComponent> ExitPoint;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
    UPROPERTY(VisibleAnywhere, Category = "Secret Passage|Components")
    TObjectPtr<USceneComponent> SceneRoot;

    UPROPERTY(Replicated)
    double NextUsableTime = 0.0;

    bool bTransferInProgress = false;
    FTimerHandle PortalEffectTimer;

    bool HasValidPair() const;
    bool IsPassageReady() const;
    double GetPassageTime() const;
    void RefreshPortalEffect();
};
