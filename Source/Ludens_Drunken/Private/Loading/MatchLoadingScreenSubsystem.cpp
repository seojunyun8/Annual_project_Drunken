#include "Loading/MatchLoadingScreenSubsystem.h"
#include "Loading/MatchIntroParticipant.h"
#include "Loading/MatchLoadingGameEngine.h"

#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "MoviePlayer.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/Images/SThrobber.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Text/STextBlock.h"

DEFINE_LOG_CATEGORY_STATIC(LogMatchLoadingScreen, Log, All);

struct FMatchIntroSkipDisplay
{
    explicit FMatchIntroSkipDisplay(int32 InTotal) : Total(InTotal) {}

    // The loading widget can read this while Slate renders on its loading thread.
    TAtomic<int32> Skipped{0};
    const int32 Total;
};

namespace
{
constexpr int32 MatchPlayerCount = 2;
constexpr const TCHAR* MatchMap = TEXT("Drunken_prototype_stage");

class FMatchIntroInput final : public IInputProcessor
{
public:
    explicit FMatchIntroInput(TFunction<bool()> InTrySkip) : TrySkip(MoveTemp(InTrySkip)) {}

    void Tick(float, FSlateApplication&, TSharedRef<ICursor>) override {}
    bool HandleKeyDownEvent(FSlateApplication&, const FKeyEvent&) override { return TrySkip(); }
    bool HandleMouseButtonDownEvent(FSlateApplication&, const FPointerEvent&) override { return TrySkip(); }

private:
    TFunction<bool()> TrySkip;
};

bool IsIntroPlaying(IGameMoviePlayer* MoviePlayer)
{
    return MoviePlayer && MoviePlayer->IsStartupMoviePlaying()
        && MoviePlayer->GetMovieName() == UMatchLoadingGameEngine::LoadingMovieName;
}

TSharedRef<STextBlock> MakeSkipCountLabel(TSharedRef<FMatchIntroSkipDisplay, ESPMode::ThreadSafe> Display)
{
    return SNew(STextBlock)
        .Text_Lambda([Display]()
        {
            return FText::Format(NSLOCTEXT("MatchLoadingScreen", "SkippedCount", "스킵한 인원 ({0}/{1})"),
                Display->Skipped.Load(), Display->Total);
        })
        .ShadowOffset(FVector2D(1.0, 1.0))
        .ShadowColorAndOpacity(FLinearColor::Black)
        .Visibility(EVisibility::HitTestInvisible);
}
}

void UMatchLoadingScreenSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    FCoreUObjectDelegates::PreLoadMapWithContext.AddUObject(
        this, &UMatchLoadingScreenSubsystem::PrepareMatchLoadingScreen);
    FGameModeEvents::OnGameModePostLoginEvent().AddUObject(
        this, &UMatchLoadingScreenSubsystem::RegisterIntroParticipant);
    FWorldDelegates::OnWorldPostActorTick.AddUObject(this, &UMatchLoadingScreenSubsystem::UpdateIntroDisplay);
}

void UMatchLoadingScreenSubsystem::Deinitialize()
{
    ResetIntroDisplay();
    FCoreUObjectDelegates::PreLoadMapWithContext.RemoveAll(this);
    FGameModeEvents::OnGameModePostLoginEvent().RemoveAll(this);
    FWorldDelegates::OnWorldPostActorTick.RemoveAll(this);
    Super::Deinitialize();
}

void UMatchLoadingScreenSubsystem::ResetIntroDisplay()
{
    if (CounterViewport.IsValid() && ViewportCounter.IsValid())
    {
        CounterViewport->RemoveViewportWidgetContent(ViewportCounter.ToSharedRef());
    }
    CounterViewport.Reset();
    ViewportCounter.Reset();
    if (IntroInput && FSlateApplication::IsInitialized())
    {
        FSlateApplication::Get().UnregisterInputPreProcessor(IntroInput);
    }
    IntroInput.Reset();
    IntroDisplay.Reset();
    bHasIntroMovie = false;
    bLocalSkipped = false;
    bLocalResultSent = false;
}

void UMatchLoadingScreenSubsystem::RegisterIntroParticipant(AGameModeBase* GameMode, APlayerController* Player)
{
    UWorld* World = GameMode->GetWorld();
    if (!World || World->WorldType != EWorldType::Game || World->GetGameInstance() != GetGameInstance()
        || World->GetNetMode() == NM_Standalone || World->GetMapName() != MatchMap)
    {
        return;
    }

    AMatchIntroParticipant::FindOrCreateFor(*Player);
}

bool UMatchLoadingScreenSubsystem::CanShowRoleGuide() const
{
    return !bHasIntroMovie || !IsIntroPlaying(GetMoviePlayer());
}

void UMatchLoadingScreenSubsystem::ReportFinishedIntro(AMatchIntroParticipant& Participant)
{
    if (!bLocalResultSent && CanShowRoleGuide())
    {
        Participant.ServerFinishIntro(bLocalSkipped);
        bLocalResultSent = true;
    }
}

bool UMatchLoadingScreenSubsystem::TrySkipIntro()
{
    if (!IsInGameThread() || !bHasIntroMovie)
    {
        return false;
    }
    IGameMoviePlayer* MoviePlayer = GetMoviePlayer();
    if (!IsIntroPlaying(MoviePlayer) || !MoviePlayer->IsLoadingFinished())
    {
        return false;
    }

    bLocalSkipped = true;
    MoviePlayer->StopMovie();
    return true;
}

void UMatchLoadingScreenSubsystem::UpdateIntroDisplay(UWorld* World, ELevelTick, float)
{
    if (!IntroDisplay || World != GetGameInstance()->GetWorld() || World->GetMapName() != MatchMap)
    {
        return;
    }

    const bool bIntroEnded = !IsIntroPlaying(GetMoviePlayer());
    if (IntroDisplay->Total == 1)
    {
        if (bIntroEnded)
        {
            ResetIntroDisplay();
        }
        return;
    }

    int32 Skipped = 0;
    int32 Finished = 0;
    bool bHasLocalParticipant = false;
    APlayerController* LocalPlayer = GetGameInstance()->GetFirstLocalPlayerController(World);
    for (TActorIterator<AMatchIntroParticipant> It(World); It; ++It)
    {
        if (!IsValid(It->GetOwner()))
        {
            continue;
        }
        EMatchIntroResult Result = It->GetResult();
        if (LocalPlayer && It->GetOwner() == LocalPlayer)
        {
            bHasLocalParticipant = true;
            if (bIntroEnded)
            {
                ReportFinishedIntro(**It);
                Result = bLocalSkipped ? EMatchIntroResult::Skipped : EMatchIntroResult::Watched;
            }
        }
        Skipped += Result == EMatchIntroResult::Skipped;
        Finished += Result != EMatchIntroResult::Watching;
    }
    if (bIntroEnded && !bHasLocalParticipant)
    {
        Skipped += bLocalSkipped;
        ++Finished;
    }
    IntroDisplay->Skipped.Store(FMath::Min(Skipped, IntroDisplay->Total));

    if (bIntroEnded && bLocalResultSent && Finished >= IntroDisplay->Total)
    {
        ResetIntroDisplay();
        return;
    }

    if (bIntroEnded && bHasIntroMovie && !ViewportCounter && Finished < IntroDisplay->Total)
    {
        if (UGameViewportClient* Viewport = GetGameInstance()->GetGameViewportClient())
        {
            CounterViewport = Viewport;
            ViewportCounter = SNew(SBox)
                .Visibility(EVisibility::HitTestInvisible)
                .HAlign(HAlign_Right)
                .VAlign(VAlign_Bottom)
                .Padding(32.0f)
                [
                    MakeSkipCountLabel(IntroDisplay.ToSharedRef())
                ];
            Viewport->AddViewportWidgetContent(ViewportCounter.ToSharedRef(), 100);
        }
    }
}

void UMatchLoadingScreenSubsystem::PrepareMatchLoadingScreen(
    const FWorldContext& WorldContext, const FString& DestinationMap)
{
    if (WorldContext.OwningGameInstance != GetGameInstance())
    {
        return;
    }
    ResetIntroDisplay();
    const UWorld* CurrentWorld = WorldContext.World();
    if (!CurrentWorld || CurrentWorld->IsNetMode(NM_DedicatedServer)
        || CurrentWorld->GetMapName() != TEXT("Drunken_start_stage")
        || FPackageName::GetShortName(DestinationMap) != MatchMap)
    {
        return;
    }

    const bool bNetworkedGame = CurrentWorld->GetNetMode() != NM_Standalone || WorldContext.PendingNetGame != nullptr;
    IntroDisplay = MakeShared<FMatchIntroSkipDisplay, ESPMode::ThreadSafe>(bNetworkedGame ? MatchPlayerCount : 1);
    if (!IsMoviePlayerEnabled())
    {
        return;
    }

    IGameMoviePlayer* MoviePlayer = GetMoviePlayer();
    if (!MoviePlayer || MoviePlayer->IsMovieCurrentlyPlaying())
    {
        return;
    }

    FLoadingScreenAttributes Screen;
    Screen.bAutoCompleteWhenLoadingCompletes = true;
    Screen.bMoviesAreSkippable = false;

#if PLATFORM_WINDOWS
    // WindowsMoviePlayer appends .mp4 and reads from Content/Movies.
    const FString MovieName = UMatchLoadingGameEngine::LoadingMovieName;
    const FString MoviePath = FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Movies"), MovieName + TEXT(".mp4"));
    if (IFileManager::Get().FileExists(*MoviePath))
    {
        Screen.MoviePaths.Add(MovieName);
        Screen.PlaybackType = MT_Normal;
        bHasIntroMovie = true;
        // A listen server must service reconnects during the movie. The custom game engine
        // keeps scene renders out of MoviePlayer's nested ticks.
        Screen.bAllowEngineTick = bNetworkedGame && GEngine->IsA<UMatchLoadingGameEngine>();
        Screen.bAutoCompleteWhenLoadingCompletes = bNetworkedGame && !Screen.bAllowEngineTick;
    }
#endif

    // Route skip through our input processor to distinguish it from a movie finishing on its own.
    if (bHasIntroMovie && FSlateApplication::IsInitialized())
    {
        IntroInput = MakeShared<FMatchIntroInput>([WeakThis = TWeakObjectPtr<UMatchLoadingScreenSubsystem>(this)]()
        {
            if (UMatchLoadingScreenSubsystem* Subsystem = WeakThis.Get())
            {
                return Subsystem->TrySkipIntro();
            }
            return false;
        });
        FSlateApplication::Get().RegisterInputPreProcessor(IntroInput, 0);
    }

    const auto CanSkipMovie = [MoviePlayer, bMovie = bHasIntroMovie]()
    {
        return bMovie && MoviePlayer->IsLoadingFinished();
    };
    const TSharedRef<SWidget> SkipCountLabel = bHasIntroMovie
        ? TSharedRef<SWidget>(MakeSkipCountLabel(IntroDisplay.ToSharedRef()))
        : SNullWidget::NullWidget;
    Screen.WidgetLoadingScreen =
        SNew(SBox)
        .HAlign(HAlign_Right)
        .VAlign(VAlign_Bottom)
        .Padding(32.0f)
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right).Padding(0, 0, 0, 6)
            [
                SkipCountLabel
            ]
            + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right)
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 12, 0)
                [
                    SNew(SCircularThrobber)
                    .Radius(10.0f)
                    .Visibility_Lambda([CanSkipMovie]()
                    {
                        return CanSkipMovie() ? EVisibility::Collapsed : EVisibility::HitTestInvisible;
                    })
                ]
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                [
                    SNew(STextBlock)
                    .Text_Lambda([CanSkipMovie]()
                    {
                        return CanSkipMovie()
                            ? NSLOCTEXT("MatchLoadingScreen", "SkipMovie", "Press any key or click to skip")
                            : NSLOCTEXT("MatchLoadingScreen", "Loading", "Loading...");
                    })
                    .ShadowOffset(FVector2D(1.0, 1.0))
                    .ShadowColorAndOpacity(FLinearColor::Black)
                ]
            ]
        ];

    // MoviePlayer's PreLoadMap callback runs after this context-aware delegate.
    MoviePlayer->SetupLoadingScreen(Screen);
    UE_LOG(LogMatchLoadingScreen, Log, TEXT("Prepared %s loading screen for %s."),
        Screen.MoviePaths.IsEmpty() ? TEXT("fallback") : TEXT("StartScene movie"), *DestinationMap);
}
