#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "DrunkenPlayerController.generated.h"

class AHouseworkNativeBase;
class UTextBlock;
class UUserWidget;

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

protected:
    virtual void BeginPlay() override;
    virtual void PlayerTick(float DeltaSeconds) override;
    virtual bool InputKey(const FInputKeyEventArgs& Params) override;

private:
    bool TryBeginSabotageHold();
    void HandleSabotageReleased();
    void CompleteSabotageHold();
    void EnsureSabotagePromptWidget();
    void UpdateHouseworkInteractionPrompt();
    void UpdateSabotagePrompt();
    void SetSabotagePromptVisible(bool bVisible);

    AHouseworkNativeBase* FindCurrentSabotageTarget() const;
    bool IsDrinkerPawn(const APawn* CandidatePawn) const;
    bool IsServerSabotageRequestValid(AHouseworkNativeBase* Target, APawn* RequestingPawn) const;

    UFUNCTION(Server, Reliable)
    void ServerSabotageHousework(AHouseworkNativeBase* Target);

    UPROPERTY(EditDefaultsOnly, Category = "Housework|Sabotage")
    TSubclassOf<UUserWidget> SabotagePromptWidgetClass;

    UPROPERTY(Transient)
    TObjectPtr<UUserWidget> SabotagePromptWidget;

    UPROPERTY(Transient)
    TObjectPtr<UTextBlock> SabotagePromptText;

    TWeakObjectPtr<AHouseworkNativeBase> PendingSabotageTarget;
    FTimerHandle SabotageHoldTimer;
    double SabotagePromptSuppressedUntil = 0.0;

    static constexpr float SabotageHoldDuration = 2.0f;
    static constexpr float SabotageTraceDistance = 300.0f;
    static constexpr float SabotageDistanceLeeway = 150.0f;
};
