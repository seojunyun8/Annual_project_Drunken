#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Subsystems/WorldSubsystem.h"
#include "TimerManager.h"
#include "MatchCountdown.generated.h"

class AGameModeBase;
class AMatchIntroParticipant;
class APawn;
class APlayerController;
class UBoxComponent;
class URichTextBlock;
class UUserWidget;
struct FInputKeyEventArgs;

UENUM()
enum class EMatchCountdownPhase : uint8
{
    Preparing,
    Inactive,
    Running,
    BlockerWon
};

USTRUCT()
struct FMatchCountdownState
{
    GENERATED_BODY()

    UPROPERTY()
    EMatchCountdownPhase Phase = EMatchCountdownPhase::Preparing;

    UPROPERTY()
    double EndServerSeconds = 0.0;

    UPROPERTY()
    FVector WaitingCenter = FVector::ZeroVector;

    UPROPERTY()
    bool bHasWaitingArea = false;
};

struct FMatchWaitingPlayer
{
    TWeakObjectPtr<APawn> Pawn;
    FTransform OriginalTransform;
    FRotator OriginalView = FRotator::ZeroRotator;
    bool bReturned = false;
};

UCLASS(Config = Game)
class AMatchCountdown : public AActor
{
    GENERATED_BODY()

public:
    AMatchCountdown();
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    bool IsPreparing() const { return State.Phase == EMatchCountdownPhase::Preparing; }

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    void Refresh();
    void UpdateMatch(AGameModeBase& GameMode, double ServerSeconds);
    void UpdateLocalDisplay(APlayerController& Player, double ServerSeconds);
    URichTextBlock* FindCountdownText(APlayerController& Player);
    void UpdateTimeoutEndScreen(APlayerController& Player);
    bool PreparePlayers(AGameModeBase& GameMode);
    bool FindWaitingArea();
    AMatchIntroParticipant* StagePlayer(APlayerController* Player, bool bDrinker, FMatchWaitingPlayer& WaitingPlayer);
    bool ReturnPlayer(APlayerController& Player, FMatchWaitingPlayer& WaitingPlayer);
    void UpdateRoleGuide(APlayerController& Player);
    void ApplyRoleGuideInput(APlayerController& Player);
    void RemoveRoleGuide();

    UFUNCTION()
    void OnRoleGuideClicked();

    UFUNCTION()
    void ApplyWaitingBoundaries();

    UPROPERTY(Config)
    float DurationSeconds = 180.0f;

    UPROPERTY(ReplicatedUsing = ApplyWaitingBoundaries)
    FMatchCountdownState State;

    UPROPERTY()
    TArray<TObjectPtr<UBoxComponent>> WaitingBoundaries;

    UPROPERTY()
    TSubclassOf<UUserWidget> RoleGuideClass;

    UPROPERTY(Transient)
    TObjectPtr<UUserWidget> RoleGuide;

    TWeakObjectPtr<APlayerController> RoleGuideInputPlayer;
    FMatchWaitingPlayer DrinkerWaiting;
    FMatchWaitingPlayer BlockerWaiting;
    bool bLocalGuideDismissed = false;
    bool bHadMouseCursorBeforeGuide = false;

    FTimerHandle RefreshTimer;
    TWeakObjectPtr<UUserWidget> CountdownHUD;
    TWeakObjectPtr<URichTextBlock> CountdownText;
    TWeakObjectPtr<UUserWidget> UpdatedEndScreen;
    int32 LastDisplayedSeconds = INDEX_NONE;
};

UCLASS()
class UMatchCountdownWorldSubsystem : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    static bool IsPreparing(const UWorld* World);
    static bool HandlePreparationInput(APlayerController& Player, const FInputKeyEventArgs& Params);

private:
    friend class AMatchCountdown;

    virtual bool DoesSupportWorldType(EWorldType::Type WorldType) const override;
    virtual void OnWorldBeginPlay(UWorld& World) override;
    TWeakObjectPtr<AMatchCountdown> Countdown;
};
