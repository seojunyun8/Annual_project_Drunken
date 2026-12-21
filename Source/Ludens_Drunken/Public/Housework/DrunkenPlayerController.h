#pragma once

#include "CoreMinimal.h"
#include "Brewing/BrewingTypes.h"
#include "Engine/NetSerialization.h"
#include "GameFramework/PlayerController.h"
#include "DrunkenPlayerController.generated.h"

class AHouseworkNativeBase;
class ABrewingStation;
class UBrewingWidget;
class UTextBlock;
class UUserWidget;
class APlayerState;

/**
 * Native owner for the Drinker sabotage input and server RPC.
 *
 * The PlayerController is client-owned, so it is the correct place to forward
 * an E-hold request to the server. Housework actors are owned by the Blocker
 * after completion and cannot receive an RPC from the Drinker client directly.
 */
UCLASS(Blueprintable)
class LUDENS_DRUNKEN_API ADrunkenPlayerController : public APlayerController
{
    GENERATED_BODY()

public:
    ADrunkenPlayerController();

    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

    void AdjustCompletedHouseworkCount(int32 Delta);

    UFUNCTION(Server, Reliable)
    void ServerCancelActiveHousework(AHouseworkNativeBase* Housework);

    void OpenBrewingStation(ABrewingStation& Station);
    void CloseBrewingStation();
    void RequestBrewingAction(int32 Session, EBrewingAction Action, const FBrewingItemView& Item = {});
    const FBrewingScreenClasses& GetBrewingScreens() const { return BrewingScreens; }

    UFUNCTION(Client, Reliable)
    void ClientShowBrewingView(const FBrewingView& View);

    UFUNCTION(BlueprintCallable, Category = "Brewing")
    void CloseBrewingForMatchEnd();

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    virtual void OnUnPossess() override;
    virtual void PlayerTick(float DeltaSeconds) override;
    virtual bool InputKey(const FInputKeyEventArgs& Params) override;
    virtual void FlushPressedKeys() override;

private:
    void BindHouseworkCountToSpeedWidget();

    UFUNCTION()
    void OnRep_CompletedHouseworkCount();

    UPROPERTY(ReplicatedUsing = OnRep_CompletedHouseworkCount)
    int32 CompletedHouseworkCount = 0;

    TWeakObjectPtr<UUserWidget> HouseworkCountSpeedWidget;
    TWeakObjectPtr<UTextBlock> HouseworkCountText;

    UFUNCTION(Server, Reliable)
    void ServerBrewingAction(int32 Session, EBrewingAction Action, int32 Slot, FName Id, TSubclassOf<AActor> ItemClass);

    UFUNCTION(Client, Reliable)
    void ClientCloseBrewingView(int32 Session);

    void ValidateBrewingSession();
    void UpdateDynamicInteractionPrompt();
    void UpdateDrunkGaugeHUD(float DeltaSeconds);
    APlayerState* FindDrinkerGaugePlayerState();
    void RemoveBrewingWidget(bool bRestoreInput);

    UPROPERTY(EditDefaultsOnly, Category = "Brewing")
    FBrewingScreenClasses BrewingScreens;

    UPROPERTY(Transient)
    TObjectPtr<UBrewingWidget> BrewingWidget;

    TWeakObjectPtr<ABrewingStation> ActiveBrewingStation;
    FText DynamicInteractionPrompt;
    TWeakObjectPtr<APlayerState> DrinkerGaugePlayerState;
    float DrunkGaugeHUDUpdateTime = 0.0f;
    int32 BrewingSession = 0;
    int32 LastClosedBrewingSession = 0;
    bool bPreviousBrewingMouseCursor = false;
    bool bBrewingMatchEnded = false;

    bool TryBeginSabotageHold();
    void CancelSabotageHold();
    void CompleteSabotageHold();
    void EnsureSabotagePromptWidget();
    void UpdateHouseworkInteractionPrompt();
    void UpdateSabotagePrompt();
    void SetSabotagePromptVisible(bool bVisible);

    AHouseworkNativeBase* FindCurrentSabotageTarget(FHitResult* OutHit = nullptr) const;
    bool IsServerSabotageRequestValid(AHouseworkNativeBase* Target, APawn* RequestingPawn, const FVector& HitLocation) const;

    UFUNCTION(Server, Reliable)
    void ServerSabotageHousework(AHouseworkNativeBase* Target, FVector_NetQuantize HitLocation);

    UPROPERTY(EditDefaultsOnly, Category = "Housework|Sabotage")
    TSubclassOf<UUserWidget> SabotagePromptWidgetClass;

    UPROPERTY(Transient)
    TObjectPtr<UUserWidget> SabotagePromptWidget;

    UPROPERTY(Transient)
    TObjectPtr<UTextBlock> SabotagePromptText;

    TWeakObjectPtr<AHouseworkNativeBase> PendingSabotageTarget;
    FTimerHandle SabotageHoldTimer;
    bool bSabotageKeyCaptured = false;
    double SabotagePromptSuppressedUntil = 0.0;

    static constexpr float SabotageHoldDuration = 2.0f;
    static constexpr float SabotageTraceDistance = 300.0f;
    static constexpr float SabotageDistanceLeeway = 150.0f;
};
