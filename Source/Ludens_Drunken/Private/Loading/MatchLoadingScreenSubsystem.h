#pragma once

#include "Engine/EngineBaseTypes.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "MatchLoadingScreenSubsystem.generated.h"

struct FWorldContext;
struct FMatchIntroSkipDisplay;
class AGameModeBase;
class AMatchIntroParticipant;
class APlayerController;
class IInputProcessor;
class SWidget;
class UGameViewportClient;

UCLASS()
class UMatchLoadingScreenSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()

public:
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;
    bool CanShowRoleGuide() const;
    void ReportFinishedIntro(AMatchIntroParticipant& Participant);

private:
    void PrepareMatchLoadingScreen(const FWorldContext& WorldContext, const FString& DestinationMap);
    void RegisterIntroParticipant(AGameModeBase* GameMode, APlayerController* Player);
    void UpdateIntroDisplay(UWorld* World, ELevelTick TickType, float DeltaSeconds);
    bool TrySkipIntro();
    void ResetIntroDisplay();

    TSharedPtr<FMatchIntroSkipDisplay, ESPMode::ThreadSafe> IntroDisplay;
    TSharedPtr<IInputProcessor> IntroInput;
    TSharedPtr<SWidget> ViewportCounter;
    TWeakObjectPtr<UGameViewportClient> CounterViewport;
    bool bHasIntroMovie = false;
    bool bLocalSkipped = false;
    bool bLocalResultSent = false;
};
