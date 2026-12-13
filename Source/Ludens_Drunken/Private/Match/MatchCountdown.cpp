#include "Match/MatchCountdown.h"

#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Components/BoxComponent.h"
#include "Components/RichTextBlock.h"
#include "Components/SceneComponent.h"
#include "Components/TextBlock.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "UObject/ConstructorHelpers.h"
#include "UObject/UnrealType.h"

DEFINE_LOG_CATEGORY_STATIC(LogMatchCountdown, Log, All);

namespace
{
const FName IsRunningName(TEXT("IsRunning"));
const FName ShowEndScreenName(TEXT("Client_ShowEndScreen"));
const FName CountdownTextName(TEXT("RT_Announce"));
const FName EndScreenRefName(TEXT("EndScreenRef"));
constexpr float RefreshInterval = 0.2f;

bool IsMatchLevel(const UWorld* World)
{
    return World && World->IsGameWorld()
        && UGameplayStatics::GetCurrentLevelName(World) == TEXT("Drunken_prototype_stage");
}
}

AMatchCountdown::AMatchCountdown()
{
    bReplicates = true;
    bAlwaysRelevant = true;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
    for (const FName Name : { FName(TEXT("West")), FName(TEXT("East")), FName(TEXT("South")), FName(TEXT("North")) })
    {
        UBoxComponent* Boundary = CreateDefaultSubobject<UBoxComponent>(Name);
        Boundary->SetupAttachment(GetRootComponent());
        Boundary->SetCollisionResponseToAllChannels(ECR_Ignore);
        Boundary->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
        Boundary->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Boundary->SetGenerateOverlapEvents(false);
        WaitingBoundaries.Add(Boundary);
    }
    static ConstructorHelpers::FClassFinder<UUserWidget> GuideFinder(TEXT("/Game/UI/WBP_Announce"));
    RoleGuideClass = GuideFinder.Class;
}

void AMatchCountdown::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(AMatchCountdown, State);
}

void AMatchCountdown::BeginPlay()
{
    Super::BeginPlay();
    if (UMatchCountdownWorldSubsystem* Subsystem = GetWorld()->GetSubsystem<UMatchCountdownWorldSubsystem>())
    {
        Subsystem->Countdown = this;
    }
    ApplyWaitingBoundaries();
    Refresh();
    GetWorldTimerManager().SetTimer(RefreshTimer, this, &AMatchCountdown::Refresh, RefreshInterval, true);
}

void AMatchCountdown::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    GetWorldTimerManager().ClearTimer(RefreshTimer);
    RemoveRoleGuide();
    Super::EndPlay(EndPlayReason);
}

void AMatchCountdown::Refresh()
{
    UWorld* World = GetWorld();
    const AGameStateBase* GameState = World->GetGameState();
    if (!GameState)
    {
        return;
    }

    const double ServerSeconds = GameState->GetServerWorldTimeSeconds();
    if (AGameModeBase* GameMode = World->GetAuthGameMode())
    {
        UpdateMatch(*GameMode, ServerSeconds);
    }
    if (UGameInstance* GameInstance = World->GetGameInstance())
    {
        if (APlayerController* Player = GameInstance->GetFirstLocalPlayerController(World))
        {
            UpdateLocalDisplay(*Player, ServerSeconds);
        }
    }
}

void AMatchCountdown::UpdateMatch(AGameModeBase& GameMode, const double ServerSeconds)
{
    const FBoolProperty* IsRunning = FindFProperty<FBoolProperty>(GameMode.GetClass(), IsRunningName);
    if (!IsRunning)
    {
        return;
    }

    if (State.Phase == EMatchCountdownPhase::Preparing)
    {
        IsRunning->SetPropertyValue_InContainer(&GameMode, false);
        if (!PreparePlayers(GameMode))
        {
            return;
        }
        IsRunning->SetPropertyValue_InContainer(&GameMode, true);
        State.Phase = EMatchCountdownPhase::Running;
        State.EndServerSeconds = ServerSeconds + FMath::Max(DurationSeconds, 1.0f);
        ApplyWaitingBoundaries();
        ForceNetUpdate();
        UE_LOG(LogMatchCountdown, Log, TEXT("Started match countdown (%.0f seconds)."),
            State.EndServerSeconds - ServerSeconds);
        return;
    }

    if (State.Phase != EMatchCountdownPhase::Running)
    {
        return;
    }
    if (!IsRunning->GetPropertyValue_InContainer(&GameMode))
    {
        State.Phase = EMatchCountdownPhase::Inactive;
        ForceNetUpdate();
        return;
    }
    if (ServerSeconds < State.EndServerSeconds)
    {
        return;
    }

    // CheckEndCondition also clears IsRunning before showing the restart screen.
    IsRunning->SetPropertyValue_InContainer(&GameMode, false);
    State.Phase = EMatchCountdownPhase::BlockerWon;
    ForceNetUpdate();
    UE_LOG(LogMatchCountdown, Log, TEXT("Match time expired. Blocker wins."));

    for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
    {
        if (APlayerController* Player = It->Get())
        {
            UFunction* ShowEndScreen = Player->FindFunction(ShowEndScreenName);
            if (ShowEndScreen && ShowEndScreen->ParmsSize == 0)
            {
                Player->ProcessEvent(ShowEndScreen, nullptr);
            }
        }
    }
}

void AMatchCountdown::UpdateLocalDisplay(APlayerController& Player, const double ServerSeconds)
{
    if (IsPreparing())
    {
        UpdateRoleGuide(Player);
        return;
    }
    RemoveRoleGuide();
    if (State.Phase == EMatchCountdownPhase::Inactive)
    {
        LastDisplayedSeconds = INDEX_NONE;
        return;
    }

    const int32 RemainingSeconds = State.Phase == EMatchCountdownPhase::BlockerWon
        ? 0 : FMath::Max(0, FMath::CeilToInt(State.EndServerSeconds - ServerSeconds));
    if (URichTextBlock* Text = FindCountdownText(Player); Text && RemainingSeconds != LastDisplayedSeconds)
    {
        const FText Time = FText::FromString(FString::Printf(TEXT("%d:%02d"),
            RemainingSeconds / 60, RemainingSeconds % 60));
        Text->SetText(FText::Format(NSLOCTEXT("MatchCountdown", "RemainingTime",
            "남은시간\n<Red_Bigger>{0}</>"), Time));
        if (LastDisplayedSeconds == INDEX_NONE)
        {
            UE_LOG(LogMatchCountdown, Verbose, TEXT("Updated countdown on %s."), *GetNameSafe(CountdownHUD.Get()));
        }
        LastDisplayedSeconds = RemainingSeconds;
    }

    if (State.Phase == EMatchCountdownPhase::BlockerWon)
    {
        UpdateTimeoutEndScreen(Player);
    }
}

URichTextBlock* AMatchCountdown::FindCountdownText(APlayerController& Player)
{
    if (const UUserWidget* HUD = CountdownHUD.Get();
        HUD && HUD->IsInViewport() && HUD->GetOwningPlayer() == &Player && CountdownText.IsValid())
    {
        return CountdownText.Get();
    }

    CountdownHUD.Reset();
    CountdownText.Reset();
    LastDisplayedSeconds = INDEX_NONE;
    TArray<UUserWidget*> Widgets;
    UWidgetBlueprintLibrary::GetAllWidgetsOfClass(&Player, Widgets, UUserWidget::StaticClass(), true);
    for (UUserWidget* Widget : Widgets)
    {
        if (Widget->GetOwningPlayer() == &Player)
        {
            if (URichTextBlock* Text = Cast<URichTextBlock>(Widget->GetWidgetFromName(CountdownTextName)))
            {
                CountdownHUD = Widget;
                CountdownText = Text;
                return Text;
            }
        }
    }
    return nullptr;
}

void AMatchCountdown::UpdateTimeoutEndScreen(APlayerController& Player)
{
    const FObjectPropertyBase* EndScreenProperty =
        FindFProperty<FObjectPropertyBase>(Player.GetClass(), EndScreenRefName);
    UUserWidget* EndScreen = EndScreenProperty
        ? Cast<UUserWidget>(EndScreenProperty->GetObjectPropertyValue_InContainer(&Player)) : nullptr;
    if (!EndScreen || EndScreen == UpdatedEndScreen.Get())
    {
        return;
    }

    // The existing end screen shows Blocker on the left and Drinker on the right.
    if (UTextBlock* BlockerResult = Cast<UTextBlock>(EndScreen->GetWidgetFromName(TEXT("TextBlock"))))
    {
        BlockerResult->SetText(NSLOCTEXT("MatchCountdown", "BlockerWin", "WIN"));
    }
    if (UTextBlock* DrinkerResult = Cast<UTextBlock>(EndScreen->GetWidgetFromName(TEXT("TextBlock_1"))))
    {
        DrinkerResult->SetText(NSLOCTEXT("MatchCountdown", "DrinkerLose", "LOSE"));
    }
    UpdatedEndScreen = EndScreen;
}

bool UMatchCountdownWorldSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
    return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UMatchCountdownWorldSubsystem::OnWorldBeginPlay(UWorld& World)
{
    Super::OnWorldBeginPlay(World);
    const AGameModeBase* GameMode = World.GetAuthGameMode();
    if (IsMatchLevel(&World) && GameMode && GameMode->FindFunction(TEXT("CheckEndCondition"))
        && FindFProperty<FBoolProperty>(GameMode->GetClass(), IsRunningName))
    {
        FActorSpawnParameters Params;
        Params.ObjectFlags |= RF_Transient;
        World.SpawnActor<AMatchCountdown>(Params);
    }
}

bool UMatchCountdownWorldSubsystem::IsPreparing(const UWorld* World)
{
    if (!IsMatchLevel(World))
    {
        return false;
    }
    const UMatchCountdownWorldSubsystem* Subsystem = World->GetSubsystem<UMatchCountdownWorldSubsystem>();
    const AMatchCountdown* Timer = Subsystem ? Subsystem->Countdown.Get() : nullptr;
    return !Timer || Timer->IsPreparing();
}
