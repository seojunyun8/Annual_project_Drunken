#pragma once

#include "GameFramework/Info.h"
#include "MatchIntroParticipant.generated.h"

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

    UFUNCTION(Server, Reliable)
    void ServerFinishIntro(bool bSkipped);

    EMatchIntroResult GetResult() const { return Result; }
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
    UPROPERTY(Replicated)
    EMatchIntroResult Result = EMatchIntroResult::Watching;
};
