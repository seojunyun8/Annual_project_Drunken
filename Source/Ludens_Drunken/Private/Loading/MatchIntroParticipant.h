#pragma once

#include "GameFramework/Info.h"
#include "MatchIntroParticipant.generated.h"

class APlayerController;

UENUM()
enum class EMatchIntroResult : uint8
{
    Watching,
    Watched,
    Skipped
};

// One replicated record per player. Only its owning connection can submit the result.
UCLASS(Transient)
class AMatchIntroParticipant : public AInfo
{
    GENERATED_BODY()

public:
    AMatchIntroParticipant();
    static AMatchIntroParticipant* FindFor(const APlayerController& Player);
    static AMatchIntroParticipant* FindOrCreateFor(APlayerController& Player);

    UFUNCTION(Server, Reliable)
    void ServerFinishIntro(bool bSkipped);
    UFUNCTION(Server, Reliable)
    void ServerDismissRoleGuide();

    EMatchIntroResult GetResult() const { return Result; }
    bool IsInWaitingArea() const { return bInWaitingArea; }
    bool HasDismissedRoleGuide() const { return bRoleGuideDismissed; }
    void SetInWaitingArea(bool bInArea);
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
    UPROPERTY(Replicated)
    EMatchIntroResult Result = EMatchIntroResult::Watching;
    UPROPERTY(Replicated)
    bool bInWaitingArea = false;
    UPROPERTY(Replicated)
    bool bRoleGuideDismissed = false;
};
