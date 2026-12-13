#include "Loading/MatchIntroParticipant.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Net/UnrealNetwork.h"

DEFINE_LOG_CATEGORY_STATIC(LogMatchIntroParticipant, Log, All);

AMatchIntroParticipant::AMatchIntroParticipant()
{
    bReplicates = true;
    bAlwaysRelevant = true;
    SetNetUpdateFrequency(10.0f);
}

AMatchIntroParticipant* AMatchIntroParticipant::FindFor(const APlayerController& Player)
{
    for (TActorIterator<AMatchIntroParticipant> It(Player.GetWorld()); It; ++It)
    {
        if (It->GetOwner() == &Player)
        {
            return *It;
        }
    }
    return nullptr;
}

AMatchIntroParticipant* AMatchIntroParticipant::FindOrCreateFor(APlayerController& Player)
{
    if (AMatchIntroParticipant* Participant = FindFor(Player))
    {
        return Participant;
    }
    FActorSpawnParameters Params;
    Params.Owner = &Player;
    return Player.GetWorld()->SpawnActor<AMatchIntroParticipant>(Params);
}

void AMatchIntroParticipant::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(AMatchIntroParticipant, Result);
    DOREPLIFETIME(AMatchIntroParticipant, bInWaitingArea);
    DOREPLIFETIME(AMatchIntroParticipant, bRoleGuideDismissed);
}

void AMatchIntroParticipant::ServerFinishIntro_Implementation(bool bSkipped)
{
    if (Result == EMatchIntroResult::Watching)
    {
        Result = bSkipped ? EMatchIntroResult::Skipped : EMatchIntroResult::Watched;
        UE_LOG(LogMatchIntroParticipant, Verbose, TEXT("%s finished the intro (skipped=%d)."),
            *GetNameSafe(GetOwner()), bSkipped);
        ForceNetUpdate();
    }
}

void AMatchIntroParticipant::SetInWaitingArea(const bool bInArea)
{
    bInWaitingArea = bInArea;
    ForceNetUpdate();
}

void AMatchIntroParticipant::ServerDismissRoleGuide_Implementation()
{
    if (bInWaitingArea && Result != EMatchIntroResult::Watching && !bRoleGuideDismissed)
    {
        bRoleGuideDismissed = true;
        UE_LOG(LogMatchIntroParticipant, Verbose, TEXT("%s dismissed the role guide."), *GetNameSafe(GetOwner()));
        ForceNetUpdate();
    }
}
