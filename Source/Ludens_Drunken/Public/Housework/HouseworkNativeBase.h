#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HouseworkNativeBase.generated.h"

class UHouseworkWidgetBase;
class ACharacter;

/**
 * Native owner for every housework actor.
 *
 * The Blueprint child keeps level-facing data (mesh, widget class, labels and IDs),
 * while this class owns the session, completion, reward and sabotage rules.
 */
UCLASS(Blueprintable)
class LUDENS_DRUNKEN_API AHouseworkNativeBase : public AActor
{
    GENERATED_BODY()

public:
    AHouseworkNativeBase();

    UFUNCTION(BlueprintCallable, Category = "Housework")
    void StartHouseWork(AActor* Interacter);

    UFUNCTION(BlueprintCallable, Category = "Housework")
    void LockPlayerForHousework();

    UFUNCTION(BlueprintCallable, Category = "Housework")
    void HandleHouseworkCompleted();

    UFUNCTION(BlueprintCallable, Category = "Housework")
    void HandleHouseworkCancelled();

    UFUNCTION(BlueprintCallable, Category = "Housework")
    void CompleteHousework();

    UFUNCTION(BlueprintCallable, Category = "Housework")
    void CancelHousework();

    UFUNCTION(BlueprintCallable, Category = "Housework")
    void EndHouseworkSession();

    UFUNCTION(BlueprintCallable, Category = "Housework")
    void SabotageHousework();

    UFUNCTION(BlueprintPure, Category = "Housework")
    bool CanSabotageHousework(AActor* Saboteur) const;

    UFUNCTION(BlueprintCallable, Category = "Housework")
    bool TrySabotageHousework(AActor* Saboteur);

    UFUNCTION(BlueprintCallable, Category = "Housework")
    void HandleHouseworkInteract(AActor* Interacter);

    UFUNCTION(BlueprintPure, Category = "Housework")
    bool CanHouseworkInteract(AActor* Interactor) const;

    UFUNCTION(BlueprintPure, Category = "Housework")
    FText GetHouseworkInteractionText(AActor* Interactor) const;

    UFUNCTION()
    void OnRep_Completed();

    UFUNCTION(BlueprintNativeEvent, Category = "Housework")
    void OnHouseworkCompletedInternal();
    virtual void OnHouseworkCompletedInternal_Implementation();

    void RegisterActiveWidget(UHouseworkWidgetBase* Widget);

protected:
    virtual void BeginPlay() override;

private:
    bool IsCharacterKind(const AActor* Actor, const TCHAR* BlueprintClassStem) const;
    bool ApplySabotageState();
    void ApplySpeedDelta(APlayerController* Controller, double Delta);
    void RequestOpenHouseworkUI(APlayerController* Controller);

    UFUNCTION(Client, Reliable)
    void ClientApplyHouseworkSpeed(ACharacter* Character, float NewSpeed);

    UFUNCTION(Server, Reliable)
    void ServerCompleteHousework();

    UFUNCTION(Server, Reliable)
    void ServerCancelHousework();

    TWeakObjectPtr<AActor> NativeCurrentInteracter;
    TWeakObjectPtr<APlayerController> NativeCurrentController;
    TWeakObjectPtr<UHouseworkWidgetBase> NativeActiveWidget;
};
