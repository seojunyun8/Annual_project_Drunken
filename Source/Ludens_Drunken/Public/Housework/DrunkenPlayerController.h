#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "DrunkenPlayerController.generated.h"

class AHouseworkNativeBase;

/**
 * Native owner for the Drinker sabotage input and server RPC.
 *
 * The PlayerController is client-owned, so it is the correct place to forward
 * an F-hold request to the server. Housework actors are owned by the Blocker
 * after completion and cannot receive an RPC from the Drinker client directly.
 */
UCLASS(Blueprintable)
class LUDENS_DRUNKEN_API ADrunkenPlayerController : public APlayerController
{
    GENERATED_BODY()

protected:
    virtual void SetupInputComponent() override;

private:
    void HandleSabotagePressed();
    void HandleSabotageReleased();
    void CompleteSabotageHold();

    AHouseworkNativeBase* FindCurrentSabotageTarget() const;
    bool IsDrinkerPawn(const APawn* CandidatePawn) const;
    bool IsServerSabotageRequestValid(AHouseworkNativeBase* Target, APawn* RequestingPawn) const;

    UFUNCTION(Server, Reliable)
    void ServerSabotageHousework(AHouseworkNativeBase* Target);

    TWeakObjectPtr<AHouseworkNativeBase> PendingSabotageTarget;
    FTimerHandle SabotageHoldTimer;

    static constexpr float SabotageHoldDuration = 2.0f;
    static constexpr float SabotageTraceDistance = 300.0f;
    static constexpr float SabotageDistanceLeeway = 150.0f;
};
