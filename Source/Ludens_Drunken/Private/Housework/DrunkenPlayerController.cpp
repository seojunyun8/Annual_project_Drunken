#include "Housework/DrunkenPlayerController.h"

#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Brewing/BrewingStation.h"
#include "Camera/CameraTypes.h"
#include "CollisionQueryParams.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/TextBlock.h"
#include "Components/ProgressBar.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "Housework/HouseworkNativeBase.h"
#include "Housework/HouseworkWidgetBase.h"
#include "InputCoreTypes.h"
#include "InputKeyEventArgs.h"
#include "Match/MatchCountdown.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"
#include "TrashCan/TrashCan.h"
#include "UObject/ConstructorHelpers.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

DEFINE_LOG_CATEGORY_STATIC(LogDrunkenSabotage, Log, All);

namespace DrunkenSabotage
{
UObject* ReadInteractionProperty(const UObject* Owner, const FName Name)
{
    const FObjectPropertyBase* Property = Owner
        ? FindFProperty<FObjectPropertyBase>(Owner->GetClass(), Name)
        : nullptr;
    return Property ? Property->GetObjectPropertyValue_InContainer(Owner) : nullptr;
}
}

ADrunkenPlayerController::ADrunkenPlayerController()
{
    PrimaryActorTick.bCanEverTick = true;

    static ConstructorHelpers::FClassFinder<UUserWidget> PromptWidgetFinder(
        TEXT("/Game/HouseWork/WBP_SabotagePrompt"));
    if (PromptWidgetFinder.Succeeded())
    {
        SabotagePromptWidgetClass = PromptWidgetFinder.Class;
    }
}

void ADrunkenPlayerController::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME_CONDITION(ADrunkenPlayerController, CompletedHouseworkCount, COND_OwnerOnly);
}

void ADrunkenPlayerController::AdjustCompletedHouseworkCount(const int32 Delta)
{
    if (!HasAuthority())
    {
        return;
    }

    CompletedHouseworkCount = FMath::Max(0, CompletedHouseworkCount + Delta);
    ForceNetUpdate();
    OnRep_CompletedHouseworkCount();
}

void ADrunkenPlayerController::BindHouseworkCountToSpeedWidget()
{
    UUserWidget* SpeedWidget = AHouseworkNativeBase::IsBlockerCharacter(GetPawn())
        ? Cast<UUserWidget>(DrunkenSabotage::ReadInteractionProperty(this, TEXT("BlockerSpeedWidget")))
        : nullptr;
    if (SpeedWidget == HouseworkCountSpeedWidget.Get())
    {
        return;
    }

    if (UTextBlock* PreviousText = HouseworkCountText.Get())
    {
        PreviousText->SetVisibility(ESlateVisibility::Collapsed);
    }

    HouseworkCountSpeedWidget = SpeedWidget;
    HouseworkCountText.Reset();
    if (!SpeedWidget || !SpeedWidget->WidgetTree)
    {
        return;
    }

    static const FName CountTextName(TEXT("TXT_HouseworkCompleted"));
    UTextBlock* CountText = Cast<UTextBlock>(SpeedWidget->GetWidgetFromName(CountTextName));
    if (!CountText)
    {
        const UTextBlock* SpeedText = Cast<UTextBlock>(SpeedWidget->GetWidgetFromName(TEXT("TXT_Speed")));
        UOverlay* SpeedOverlay = SpeedText ? Cast<UOverlay>(SpeedText->GetParent()) : nullptr;
        if (!SpeedOverlay)
        {
            return;
        }

        CountText = SpeedWidget->WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), CountTextName);
        FSlateFontInfo CountFont = SpeedText->GetFont();
        CountFont.Size = 14.0f;
        CountText->SetFont(CountFont);
        CountText->SetColorAndOpacity(SpeedText->GetColorAndOpacity());

        UOverlaySlot* CountSlot = SpeedOverlay->AddChildToOverlay(CountText);
        CountSlot->SetHorizontalAlignment(HAlign_Left);
        CountSlot->SetVerticalAlignment(VAlign_Top);
        const FVector2D SpeedTextOffset = SpeedText->GetRenderTransform().Translation;
        CountSlot->SetPadding(FMargin(SpeedTextOffset.X, SpeedTextOffset.Y + 20.0f, 0.0f, 0.0f));
    }

    HouseworkCountText = CountText;
    OnRep_CompletedHouseworkCount();
    CountText->SetVisibility(ESlateVisibility::HitTestInvisible);
}

void ADrunkenPlayerController::OnRep_CompletedHouseworkCount()
{
    if (UTextBlock* CountText = HouseworkCountText.Get())
    {
        CountText->SetText(FText::Format(
            NSLOCTEXT("Housework", "CompletedHouseworkCount", "{0}개 완료"),
            FText::AsNumber(CompletedHouseworkCount)));
    }
}

void ADrunkenPlayerController::BeginPlay()
{
    Super::BeginPlay();
    if (IsLocalController())
    {
        EnsureSabotagePromptWidget();
    }
}

void ADrunkenPlayerController::PlayerTick(const float DeltaSeconds)
{
    Super::PlayerTick(DeltaSeconds);
    ValidateBrewingSession();
    if (IsLocalController())
    {
        UpdateDrunkGaugeHUD(DeltaSeconds);
    }
    if (IsLocalController() && !UMatchCountdownWorldSubsystem::IsPreparing(GetWorld()))
    {
        BindHouseworkCountToSpeedWidget();
        UpdateDynamicInteractionPrompt();
        if (!BrewingWidget)
        {
            UpdateHouseworkInteractionPrompt();
            UpdateSabotagePrompt();
        }
    }
}

APlayerState* ADrunkenPlayerController::FindDrinkerGaugePlayerState()
{
    if (APlayerState* Cached = DrinkerGaugePlayerState.Get())
    {
        return Cached;
    }

    if (AHouseworkNativeBase::IsDrinkerCharacter(GetPawn()))
    {
        DrinkerGaugePlayerState = GetPlayerState<APlayerState>();
        return DrinkerGaugePlayerState.Get();
    }

    const AGameStateBase* GameState = GetWorld() ? GetWorld()->GetGameState() : nullptr;
    if (GameState)
    {
        for (APlayerState* State : GameState->PlayerArray)
        {
            if (IsValid(State) && AHouseworkNativeBase::IsDrinkerCharacter(State->GetPawn()))
            {
                DrinkerGaugePlayerState = State;
                return State;
            }
        }
    }
    return nullptr;
}

void ADrunkenPlayerController::UpdateDrunkGaugeHUD(const float DeltaSeconds)
{
    DrunkGaugeHUDUpdateTime -= DeltaSeconds;
    if (DrunkGaugeHUDUpdateTime > 0.0f)
    {
        return;
    }
    DrunkGaugeHUDUpdateTime = 0.1f;

    const APlayerState* DrinkerState = FindDrinkerGaugePlayerState();
    const FIntProperty* GaugeProperty = DrinkerState
        ? FindFProperty<FIntProperty>(DrinkerState->GetClass(), TEXT("DrunkGauge")) : nullptr;
    if (!GaugeProperty)
    {
        return;
    }

    const float Percent = FMath::Clamp(GaugeProperty->GetPropertyValue_InContainer(DrinkerState) / 100.0f, 0.0f, 1.0f);
    TArray<UUserWidget*> Widgets;
    UWidgetBlueprintLibrary::GetAllWidgetsOfClass(this, Widgets, UUserWidget::StaticClass(), true);
    for (UUserWidget* Widget : Widgets)
    {
        if (!IsValid(Widget))
        {
            continue;
        }
        const FName ClassName = Widget->GetClass()->GetFName();
        if (ClassName != TEXT("WBP_Drinker_C") && ClassName != TEXT("WBP_Blocker_C"))
        {
            continue;
        }
        if (UProgressBar* Bar = Cast<UProgressBar>(Widget->GetWidgetFromName(TEXT("ProgressBar_1"))))
        {
            Bar->SetPercent(Percent);
        }
    }
}

bool ADrunkenPlayerController::InputKey(const FInputKeyEventArgs& Params)
{
    if (UMatchCountdownWorldSubsystem::HandlePreparationInput(*this, Params))
    {
        return true;
    }
    if (IsLocalController() && (Params.Event == IE_Pressed || Params.Event == IE_Repeat))
    {
        UHouseworkWidgetBase* HouseworkWidget = Cast<UHouseworkWidgetBase>(
            DrunkenSabotage::ReadInteractionProperty(this, TEXT("ActiveHouseworkWidget")));
        if (HouseworkWidget && HouseworkWidget->HandleHouseworkExitKey(Params.Key, Params.Event == IE_Repeat))
        {
            return true;
        }
    }

    if (Params.Key == EKeys::E && IsLocalController())
    {
        if (bSabotageKeyCaptured)
        {
            if (Params.Event == IE_Released)
            {
                bSabotageKeyCaptured = false;
                CancelSabotageHold();
            }
            return true;
        }

        if (Params.Event == IE_Pressed && TryBeginSabotageHold())
        {
            bSabotageKeyCaptured = true;
            return true;
        }
    }

    return Super::InputKey(Params);
}

void ADrunkenPlayerController::ServerCancelActiveHousework_Implementation(AHouseworkNativeBase* Housework)
{
    if (IsValid(Housework) && Housework->GetOwner() == this)
    {
        Housework->CancelHousework();
    }
}

void ADrunkenPlayerController::FlushPressedKeys()
{
    bSabotageKeyCaptured = false;
    CancelSabotageHold();
    Super::FlushPressedKeys();
}

void ADrunkenPlayerController::EnsureSabotagePromptWidget()
{
    if (SabotagePromptWidget || !SabotagePromptWidgetClass || !IsLocalController())
    {
        return;
    }

    SabotagePromptWidget = CreateWidget<UUserWidget>(this, SabotagePromptWidgetClass);
    if (!SabotagePromptWidget)
    {
        UE_LOG(LogDrunkenSabotage, Warning, TEXT("Failed to create sabotage prompt widget."));
        return;
    }

    SabotagePromptText = Cast<UTextBlock>(
        SabotagePromptWidget->GetWidgetFromName(TEXT("TXT_SabotagePromptV2")));
    if (!SabotagePromptText)
    {
        SabotagePromptText = Cast<UTextBlock>(
            SabotagePromptWidget->GetWidgetFromName(TEXT("TXT_SabotagePrompt")));
    }

    if (SabotagePromptText)
    {
        SabotagePromptText->SetText(
            FText::FromString(TEXT("E 키를 2초간 꾹 눌러 집안일 망치기")));
    }
    SabotagePromptWidget->SetVisibility(ESlateVisibility::Hidden);
}

void ADrunkenPlayerController::SetSabotagePromptVisible(const bool bVisible)
{
    if (bVisible)
    {
        EnsureSabotagePromptWidget();
    }
    if (SabotagePromptWidget)
    {
        if (bVisible && !SabotagePromptWidget->IsInViewport())
        {
            SabotagePromptWidget->AddToPlayerScreen(50);
        }
        SabotagePromptWidget->SetVisibility(
            bVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
    }
}

void ADrunkenPlayerController::UpdateDynamicInteractionPrompt()
{
    APawn* ControlledPawn = GetPawn();
    AActor* Target = Cast<AActor>(
        DrunkenSabotage::ReadInteractionProperty(ControlledPawn, TEXT("CurrentInteractActor")));
    FText Prompt;
    if (IsValid(Target) && !BrewingWidget && !IsLookInputIgnored())
    {
        if (const ABrewingStation* Station = Cast<ABrewingStation>(Target))
        {
            Prompt = Station->GetBrewingInteractionText(ControlledPawn);
        }
        else if (const ATrashCan* TrashCan = Cast<ATrashCan>(Target))
        {
            Prompt = TrashCan->GetDiscardInteractionText(ControlledPawn);
        }
    }
    if (DynamicInteractionPrompt.EqualTo(Prompt))
    {
        return;
    }
    DynamicInteractionPrompt = Prompt;
    if (Prompt.IsEmpty())
    {
        return;
    }

    // The focused actor can stay the same when the table slot or selected item changes.
    UFunction* Show = FindFunction(TEXT("ShowInteractUI"));
    const FObjectPropertyBase* ActorParam = Show ? FindFProperty<FObjectPropertyBase>(Show, TEXT("InteractActor")) : nullptr;
    const FTextProperty* TextParam = Show ? FindFProperty<FTextProperty>(Show, TEXT("InteractionText")) : nullptr;
    if (ActorParam && TextParam)
    {
        FStructOnScope Params(Show);
        ActorParam->SetObjectPropertyValue_InContainer(Params.GetStructMemory(), Target);
        TextParam->SetPropertyValue_InContainer(Params.GetStructMemory(), Prompt);
        ProcessEvent(Show, Params.GetStructMemory());
    }
}

void ADrunkenPlayerController::UpdateHouseworkInteractionPrompt()
{
    APawn* ControlledPawn = GetPawn();
    const AHouseworkNativeBase* Target = Cast<AHouseworkNativeBase>(
        DrunkenSabotage::ReadInteractionProperty(ControlledPawn, TEXT("CurrentInteractActor")));
    if (!IsValid(Target))
    {
        return;
    }

    UUserWidget* InteractWidget = Cast<UUserWidget>(
        DrunkenSabotage::ReadInteractionProperty(this, TEXT("InteractWidget")));
    if (!IsValid(InteractWidget))
    {
        return;
    }

    if (!Target->CanHouseworkInteract(ControlledPawn))
    {
        if (InteractWidget->IsInViewport())
        {
            InteractWidget->RemoveFromParent();
        }
        return;
    }

    if (!InteractWidget->IsInViewport() && !IsLookInputIgnored())
    {
        InteractWidget->AddToPlayerScreen();
    }
}

void ADrunkenPlayerController::UpdateSabotagePrompt()
{
    AHouseworkNativeBase* CurrentTarget = FindCurrentSabotageTarget();
    if (PendingSabotageTarget.IsValid() && CurrentTarget != PendingSabotageTarget.Get())
    {
        CancelSabotageHold();
    }

    const double CurrentTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
    if (!CurrentTarget || CurrentTime < SabotagePromptSuppressedUntil)
    {
        SetSabotagePromptVisible(false);
        return;
    }

    SetSabotagePromptVisible(true);
    if (!SabotagePromptText)
    {
        return;
    }

    if (PendingSabotageTarget.IsValid() && GetWorld())
    {
        const float Elapsed = FMath::Max(
            GetWorld()->GetTimerManager().GetTimerElapsed(SabotageHoldTimer), 0.0f);
        const int32 Progress = FMath::Clamp(
            FMath::RoundToInt(Elapsed / SabotageHoldDuration * 100.0f), 0, 100);
        SabotagePromptText->SetText(FText::FromString(
            FString::Printf(TEXT("집안일 망치는 중... %d%%"), Progress)));
    }
    else
    {
        SabotagePromptText->SetText(
            FText::FromString(TEXT("E 키를 2초간 꾹 눌러 집안일 망치기")));
    }
}

AHouseworkNativeBase* ADrunkenPlayerController::FindCurrentSabotageTarget(FHitResult* OutHit) const
{
    APawn* ControlledPawn = GetPawn();
    if (BrewingWidget || bBrewingMatchEnded || IsPaused() || IsLookInputIgnored()
        || !AHouseworkNativeBase::IsDrinkerCharacter(ControlledPawn))
    {
        return nullptr;
    }

    FVector ViewLocation;
    FRotator ViewRotation;
    GetPlayerViewPoint(ViewLocation, ViewRotation);

    FHitResult Hit;
    FCollisionQueryParams Params(SCENE_QUERY_STAT(DrunkenSabotageTrace), false, ControlledPawn);
    const FVector TraceEnd = ViewLocation + ViewRotation.Vector() * SabotageTraceDistance;
    if (GetWorld() && GetWorld()->LineTraceSingleByChannel(
        Hit, ViewLocation, TraceEnd, ECC_Visibility, Params))
    {
        AHouseworkNativeBase* Target = Cast<AHouseworkNativeBase>(Hit.GetActor());
        if (Target && Target->CanSabotageHousework(ControlledPawn))
        {
            if (OutHit)
            {
                *OutHit = Hit;
            }
            return Target;
        }
    }
    return nullptr;
}

bool ADrunkenPlayerController::TryBeginSabotageHold()
{
    AHouseworkNativeBase* Target = FindCurrentSabotageTarget();
    if (!Target || !GetWorld())
    {
        return false;
    }
    PendingSabotageTarget = Target;
    SabotagePromptSuppressedUntil = 0.0;
    GetWorld()->GetTimerManager().SetTimer(
        SabotageHoldTimer,
        this,
        &ADrunkenPlayerController::CompleteSabotageHold,
        SabotageHoldDuration,
        false);
    return true;
}

void ADrunkenPlayerController::CancelSabotageHold()
{
    if (GetWorld())
    {
        GetWorld()->GetTimerManager().ClearTimer(SabotageHoldTimer);
    }
    PendingSabotageTarget.Reset();
}

void ADrunkenPlayerController::CompleteSabotageHold()
{
    AHouseworkNativeBase* Target = PendingSabotageTarget.Get();
    PendingSabotageTarget.Reset();

    // Looking away during the hold cancels the action instead of sabotaging a
    // stale actor that is no longer the interaction target.
    FHitResult Hit;
    if (bSabotageKeyCaptured && Target && FindCurrentSabotageTarget(&Hit) == Target)
    {
        SabotagePromptSuppressedUntil = GetWorld()
            ? GetWorld()->GetTimeSeconds() + 1.0
            : 0.0;
        SetSabotagePromptVisible(false);
        ServerSabotageHousework(Target, Hit.ImpactPoint);
    }
}

bool ADrunkenPlayerController::IsServerSabotageRequestValid(
    AHouseworkNativeBase* Target, APawn* RequestingPawn, const FVector& HitLocation) const
{
    if (!IsValid(Target) || !Target->CanSabotageHousework(RequestingPawn) || !GetWorld())
    {
        return false;
    }

    FMinimalViewInfo PawnView;
    RequestingPawn->CalcCamera(0.0f, PawnView);
    const FVector ViewToHit = HitLocation - PawnView.Location;
    const double Distance = ViewToHit.Size();
    const float MaxDistance = SabotageTraceDistance + SabotageDistanceLeeway;
    if (Distance <= UE_SMALL_NUMBER || Distance > MaxDistance)
    {
        return false;
    }

    const FVector Direction = ViewToHit / Distance;
    constexpr float AimToleranceDegrees = 25.0f;
    if (FVector::DotProduct(GetControlRotation().Vector(), Direction)
        < FMath::Cos(FMath::DegreesToRadians(AimToleranceDegrees)))
    {
        return false;
    }

    FHitResult Hit;
    FCollisionQueryParams Params(SCENE_QUERY_STAT(DrunkenSabotageServerTrace), false, RequestingPawn);
    // Trace just past the quantized point on the visible surface. The actor's pivot
    // can be outside interaction range even when its collision is within reach.
    constexpr float TraceSurfaceMargin = 5.0f;
    const FVector TraceEnd = HitLocation + Direction * TraceSurfaceMargin;
    return GetWorld()->LineTraceSingleByChannel(Hit, PawnView.Location, TraceEnd, ECC_Visibility, Params)
        && Hit.GetActor() == Target;
}

void ADrunkenPlayerController::ServerSabotageHousework_Implementation(
    AHouseworkNativeBase* Target, const FVector_NetQuantize HitLocation)
{
    if (UMatchCountdownWorldSubsystem::IsPreparing(GetWorld()))
    {
        return;
    }
    APawn* RequestingPawn = GetPawn();
    if (!IsServerSabotageRequestValid(Target, RequestingPawn, HitLocation))
    {
        UE_LOG(LogDrunkenSabotage, Warning,
            TEXT("Rejected sabotage request from %s for %s"),
            *GetNameSafe(RequestingPawn), *GetNameSafe(Target));
        return;
    }

    if (Target->TrySabotageHousework(RequestingPawn))
    {
        UE_LOG(LogDrunkenSabotage, Display,
            TEXT("Sabotaged %s by %s"), *GetNameSafe(Target), *GetNameSafe(RequestingPawn));
    }
}
