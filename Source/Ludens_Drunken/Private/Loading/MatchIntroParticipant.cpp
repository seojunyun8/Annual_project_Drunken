#include "Loading/MatchIntroParticipant.h"

#include "Net/UnrealNetwork.h"

AMatchIntroParticipant::AMatchIntroParticipant()
{
    bReplicates = true;
    bAlwaysRelevant = true;
    SetNetUpdateFrequency(10.0f);
}

void AMatchIntroParticipant::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(AMatchIntroParticipant, Result);
}

void AMatchIntroParticipant::ServerFinishIntro_Implementation(bool bSkipped)
{
    if (Result == EMatchIntroResult::Watching)
    {
        Result = bSkipped ? EMatchIntroResult::Skipped : EMatchIntroResult::Watched;
        ForceNetUpdate();
    }
}
