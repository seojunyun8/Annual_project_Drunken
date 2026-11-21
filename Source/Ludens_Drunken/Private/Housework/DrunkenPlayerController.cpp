#include "Housework/DrunkenPlayerController.h"

#include "Blueprint/UserWidget.h"
#include "CollisionQueryParams.h"
#include "Components/TextBlock.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Housework/HouseworkNativeBase.h"
#include "InputCoreTypes.h"
#include "InputKeyEventArgs.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"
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
    if (IsLocalController() && !BrewingWidget)
    {
        UpdateHouseworkInteractionPrompt();
        UpdateSabotagePrompt();
    }
}

bool ADrunkenPlayerController::InputKey(const FInputKeyEventArgs& Params)
{
    if (Params.Key == EKeys::E && IsLocalController())
    {
        if (Params.Event == IE_Released && PendingSabotageTarget.IsValid())
        {
            HandleSabotageReleased();
            return true;
        }

        if ((Params.Event == IE_Pressed && TryBeginSabotageHold())
            || (Params.Event == IE_Repeat && PendingSabotageTarget.IsValid()))
        {
            return true;
        }
    }

    return Super::InputKey(Params);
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

    if (IsDrinkerPawn(ControlledPawn))
    {
        if (InteractWidget->IsVisible())
        {
            InteractWidget->SetVisibility(ESlateVisibility::Hidden);
        }
        return;
    }

    if (!InteractWidget->IsInViewport() && !IsLookInputIgnored()
        && Target->CanHouseworkInteract(ControlledPawn))
    {
        InteractWidget->AddToPlayerScreen();
    }
}

void ADrunkenPlayerController::UpdateSabotagePrompt()
{
    APawn* ControlledPawn = GetPawn();
    if (!IsDrinkerPawn(ControlledPawn))
    {
        SetSabotagePromptVisible(false);
        return;
    }

    AHouseworkNativeBase* CurrentTarget = FindCurrentSabotageTarget();
    if (PendingSabotageTarget.IsValid() && CurrentTarget != PendingSabotageTarget.Get())
    {
        if (GetWorld())
        {
            GetWorld()->GetTimerManager().ClearTimer(SabotageHoldTimer);
        }
        PendingSabotageTarget.Reset();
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

bool ADrunkenPlayerController::IsDrinkerPawn(const APawn* CandidatePawn) const
{
    for (const UClass* Class = CandidatePawn ? CandidatePawn->GetClass() : nullptr;
        Class;
        Class = Class->GetSuperClass())
    {
        if (Class->GetName().Contains(TEXT("BP_DrinkerCharacter")))
        {
            return true;
        }
    }
    return false;
}

AHouseworkNativeBase* ADrunkenPlayerController::FindCurrentSabotageTarget() const
{
    APawn* ControlledPawn = GetPawn();
    if (!IsDrinkerPawn(ControlledPawn))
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
        if (AHouseworkNativeBase* Target = Cast<AHouseworkNativeBase>(Hit.GetActor()))
        {
            return Target->CanSabotageHousework(ControlledPawn) ? Target : nullptr;
        }
    }
    return nullptr;
}

bool ADrunkenPlayerController::TryBeginSabotageHold()
{
    if (PendingSabotageTarget.IsValid())
    {
        return true;
    }

    if (IsPaused() || IsLookInputIgnored())
    {
        return false;
    }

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

void ADrunkenPlayerController::HandleSabotageReleased()
{
    if (GetWorld())
    {
        GetWorld()->GetTimerManager().ClearTimer(SabotageHoldTimer);
    }
    PendingSabotageTarget.Reset();
    UpdateSabotagePrompt();
}

void ADrunkenPlayerController::CompleteSabotageHold()
{
    AHouseworkNativeBase* Target = PendingSabotageTarget.Get();
    PendingSabotageTarget.Reset();

    // Looking away during the hold cancels the action instead of sabotaging a
    // stale actor that is no longer the interaction target.
    if (Target && FindCurrentSabotageTarget() == Target)
    {
        SabotagePromptSuppressedUntil = GetWorld()
            ? GetWorld()->GetTimeSeconds() + 1.0
            : 0.0;
        SetSabotagePromptVisible(false);
        ServerSabotageHousework(Target);
    }
}

bool ADrunkenPlayerController::IsServerSabotageRequestValid(
    AHouseworkNativeBase* Target, APawn* RequestingPawn) const
{
    if (!Target || !IsDrinkerPawn(RequestingPawn)
        || !Target->CanSabotageHousework(RequestingPawn))
    {
        return false;
    }

    const float MaxDistance = SabotageTraceDistance + SabotageDistanceLeeway;
    if (FVector::DistSquared(RequestingPawn->GetActorLocation(), Target->GetActorLocation())
        > FMath::Square(MaxDistance))
    {
        return false;
    }

    FVector ViewLocation;
    FRotator ViewRotation;
    GetPlayerViewPoint(ViewLocation, ViewRotation);
    FHitResult Hit;
    FCollisionQueryParams Params(SCENE_QUERY_STAT(DrunkenSabotageServerTrace), false, RequestingPawn);
    const FVector TraceEnd = ViewLocation + ViewRotation.Vector() * MaxDistance;
    return GetWorld()
        && GetWorld()->LineTraceSingleByChannel(Hit, ViewLocation, TraceEnd, ECC_Visibility, Params)
        && Hit.GetActor() == Target;
}

void ADrunkenPlayerController::ServerSabotageHousework_Implementation(AHouseworkNativeBase* Target)
{
    APawn* RequestingPawn = GetPawn();
    if (!IsServerSabotageRequestValid(Target, RequestingPawn))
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
