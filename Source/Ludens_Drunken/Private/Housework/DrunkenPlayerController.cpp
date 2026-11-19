#include "Housework/DrunkenPlayerController.h"

#include "Blueprint/UserWidget.h"
#include "CollisionQueryParams.h"
#include "Components/InputComponent.h"
#include "Components/TextBlock.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Housework/HouseworkNativeBase.h"
#include "InputCoreTypes.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"
#include "UObject/UnrealType.h"

DEFINE_LOG_CATEGORY_STATIC(LogDrunkenSabotage, Log, All);

namespace DrunkenSabotage
{
AActor* ReadCurrentInteractActor(const APawn* Pawn)
{
    const FObjectPropertyBase* Property = Pawn
        ? FindFProperty<FObjectPropertyBase>(Pawn->GetClass(), TEXT("CurrentInteractActor"))
        : nullptr;
    return Property ? Cast<AActor>(Property->GetObjectPropertyValue_InContainer(Pawn)) : nullptr;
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
    if (IsLocalController())
    {
        UpdateSabotagePrompt();
    }
}

void ADrunkenPlayerController::SetupInputComponent()
{
    Super::SetupInputComponent();
    if (!InputComponent)
    {
        return;
    }

    FInputKeyBinding& PressedBinding = InputComponent->BindKey(
        EKeys::E, IE_Pressed, this, &ADrunkenPlayerController::HandleSabotagePressed);
    PressedBinding.bConsumeInput = false;

    FInputKeyBinding& ReleasedBinding = InputComponent->BindKey(
        EKeys::E, IE_Released, this, &ADrunkenPlayerController::HandleSabotageReleased);
    ReleasedBinding.bConsumeInput = false;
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
    SabotagePromptWidget->AddToViewport(50);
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
        SabotagePromptWidget->SetVisibility(
            bVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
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

    if (AHouseworkNativeBase* Current = Cast<AHouseworkNativeBase>(
        DrunkenSabotage::ReadCurrentInteractActor(ControlledPawn)))
    {
        if (Current->CanSabotageHousework(ControlledPawn))
        {
            return Current;
        }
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

void ADrunkenPlayerController::HandleSabotagePressed()
{
    if (!IsLocalController() || PendingSabotageTarget.IsValid())
    {
        return;
    }

    AHouseworkNativeBase* Target = FindCurrentSabotageTarget();
    if (!Target || !GetWorld())
    {
        return;
    }

    PendingSabotageTarget = Target;
    SabotagePromptSuppressedUntil = 0.0;
    GetWorld()->GetTimerManager().SetTimer(
        SabotageHoldTimer,
        this,
        &ADrunkenPlayerController::CompleteSabotageHold,
        SabotageHoldDuration,
        false);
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
