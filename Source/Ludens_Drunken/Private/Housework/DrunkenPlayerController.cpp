#include "Housework/DrunkenPlayerController.h"

#include "CollisionQueryParams.h"
#include "Components/InputComponent.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Housework/HouseworkNativeBase.h"
#include "InputCoreTypes.h"
#include "TimerManager.h"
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

void ADrunkenPlayerController::SetupInputComponent()
{
    Super::SetupInputComponent();
    if (!InputComponent)
    {
        return;
    }

    FInputKeyBinding& PressedBinding = InputComponent->BindKey(
        EKeys::F, IE_Pressed, this, &ADrunkenPlayerController::HandleSabotagePressed);
    PressedBinding.bConsumeInput = false;

    FInputKeyBinding& ReleasedBinding = InputComponent->BindKey(
        EKeys::F, IE_Released, this, &ADrunkenPlayerController::HandleSabotageReleased);
    ReleasedBinding.bConsumeInput = false;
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
}

void ADrunkenPlayerController::CompleteSabotageHold()
{
    AHouseworkNativeBase* Target = PendingSabotageTarget.Get();
    PendingSabotageTarget.Reset();

    // Looking away during the hold cancels the action instead of sabotaging a
    // stale actor that is no longer the interaction target.
    if (Target && FindCurrentSabotageTarget() == Target)
    {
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
