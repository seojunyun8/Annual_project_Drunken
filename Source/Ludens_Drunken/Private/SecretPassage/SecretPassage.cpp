#include "SecretPassage/SecretPassage.h"

#include "Components/ArrowComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "Misc/ScopeExit.h"
#include "Net/UnrealNetwork.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

DEFINE_LOG_CATEGORY_STATIC(LogSecretPassage, Log, All);

ASecretPassage::ASecretPassage()
{
    PrimaryActorTick.bCanEverTick = false;
    bReplicates = true;

    SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    SetRootComponent(SceneRoot);

    Cube = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Cube"));
    Cube->SetupAttachment(SceneRoot);
    Cube->SetRelativeLocation(FVector(0.0, 0.0, 100.0));
    Cube->SetRelativeScale3D(FVector(1.0, 1.0, 2.0));
    Cube->SetCollisionProfileName(TEXT("BlockAll"));
    Cube->SetGenerateOverlapEvents(false);
    static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeAsset(TEXT("/Engine/BasicShapes/Cube.Cube"));
    if (CubeAsset.Succeeded())
    {
        Cube->SetStaticMesh(CubeAsset.Object);
    }

    PortalEffect = CreateDefaultSubobject<UNiagaraComponent>(TEXT("PortalEffect"));
    PortalEffect->SetupAttachment(SceneRoot);
    PortalEffect->SetRelativeLocation(FVector(0.0, 0.0, 100.0));
    PortalEffect->SetRelativeScale3D(FVector(0.55, 0.55, 1.0));
    PortalEffect->SetAutoActivate(false);
    PortalEffect->SetVisibility(false);
    static ConstructorHelpers::FObjectFinder<UNiagaraSystem> PortalAsset(
        TEXT("/Game/Portal/Effects/NS_Portal.NS_Portal"));
    if (PortalAsset.Succeeded())
    {
        PortalEffect->SetAsset(PortalAsset.Object);
    }

    ExitPoint = CreateDefaultSubobject<UArrowComponent>(TEXT("ExitPoint"));
    ExitPoint->SetupAttachment(SceneRoot);
    ExitPoint->SetRelativeLocation(FVector(180.0, 0.0, 100.0));
    ExitPoint->ArrowColor = FColor::Green;

    InteractionText = NSLOCTEXT("SecretPassage", "UsePassage", "<Bold>[E]</> 비밀통로 사용하기");
}

void ASecretPassage::BeginPlay()
{
    Super::BeginPlay();
    if (HasAuthority() && !HasValidPair())
    {
        UE_LOG(LogSecretPassage, Warning,
            TEXT("%s is disabled: assign two different passages to each other using LinkedPassage."),
            *GetPathName());
    }
    if (GetNetMode() != NM_DedicatedServer)
    {
        RefreshPortalEffect();
        // Recheck on each client as the partner and cooldown time can replicate independently.
        GetWorldTimerManager().SetTimer(PortalEffectTimer, this, &ASecretPassage::RefreshPortalEffect, 0.1f, true);
    }
}

void ASecretPassage::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    GetWorldTimerManager().ClearTimer(PortalEffectTimer);
    Super::EndPlay(EndPlayReason);
}

void ASecretPassage::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(ASecretPassage, LinkedPassage);
    DOREPLIFETIME(ASecretPassage, NextUsableTime);
}

bool ASecretPassage::HasValidPair() const
{
    return IsValid(LinkedPassage) && LinkedPassage != this
        && !IsActorBeingDestroyed() && !LinkedPassage->IsActorBeingDestroyed()
        && LinkedPassage->GetWorld() == GetWorld() && LinkedPassage->LinkedPassage == this;
}

double ASecretPassage::GetPassageTime() const
{
    const UWorld* World = GetWorld();
    if (const AGameStateBase* GameState = World ? World->GetGameState() : nullptr)
    {
        return GameState->GetServerWorldTimeSeconds();
    }
    return World ? World->GetTimeSeconds() : 0.0;
}

float ASecretPassage::GetRemainingCooldown() const
{
    const double PairReadyTime = HasValidPair()
        ? FMath::Max(NextUsableTime, LinkedPassage->NextUsableTime) : NextUsableTime;
    return static_cast<float>(FMath::Max(0.0, PairReadyTime - GetPassageTime()));
}

bool ASecretPassage::IsPassageReady() const
{
    return DrinkerCharacterClass
        && HasValidPair() && !bTransferInProgress && !LinkedPassage->bTransferInProgress
        && GetRemainingCooldown() <= 0.0f;
}

void ASecretPassage::RefreshPortalEffect()
{
    if (GetNetMode() == NM_DedicatedServer || !PortalEffect->GetAsset())
    {
        return;
    }

    const bool bShouldShow = IsPassageReady();
    if (PortalEffect->GetVisibleFlag() == bShouldShow)
    {
        return;
    }
    PortalEffect->SetVisibility(bShouldShow);
    if (bShouldShow)
    {
        PortalEffect->Activate(true);
    }
    else
    {
        PortalEffect->DeactivateImmediate();
    }
}

bool ASecretPassage::CanPassageInteract(AActor* Interactor) const
{
    return IsValid(Interactor) && Interactor->GetWorld() == GetWorld()
        && IsPassageReady() && Interactor->IsA(DrinkerCharacterClass);
}

FText ASecretPassage::GetPassageInteractionText(AActor* Interactor) const
{
    return CanPassageInteract(Interactor) ? InteractionText : FText::GetEmpty();
}

bool ASecretPassage::TryUsePassage(AActor* Interactor)
{
    // The RPC belongs to the player character. Level actors do not need client ownership.
    if (!HasAuthority() || !CanPassageInteract(Interactor))
    {
        return false;
    }

    ACharacter* Character = Cast<ACharacter>(Interactor);
    ASecretPassage* Destination = LinkedPassage;
    if (!Character || !Destination->ExitPoint)
    {
        return false;
    }

    bTransferInProgress = true;
    Destination->bTransferInProgress = true;
    ON_SCOPE_EXIT
    {
        bTransferInProgress = false;
        Destination->bTransferInProgress = false;
        RefreshPortalEffect();
        Destination->RefreshPortalEffect();
    };

    const FRotator ExitRotation(0.0, Destination->ExitPoint->GetComponentRotation().Yaw, 0.0);
    const FVector ExitLocation = Destination->ExitPoint->GetComponentLocation();
    FVector LandingLocation = ExitLocation;
    constexpr double MaxExitAdjustment = 150.0;
    // Resolve overlaps locally so an obstructed exit cannot move the player far from the passage.
    if (!GetWorld()->FindTeleportSpot(Character, LandingLocation, ExitRotation)
        || FVector::DistSquared(ExitLocation, LandingLocation) > FMath::Square(MaxExitAdjustment)
        || !Character->TeleportTo(LandingLocation, ExitRotation))
    {
        // A blocked exit must not consume the pair's cooldown.
        return false;
    }

    if (UCharacterMovementComponent* Movement = Character->GetCharacterMovement())
    {
        Movement->StopMovementImmediately();
    }
    if (AController* Controller = Character->GetController())
    {
        Controller->SetControlRotation(ExitRotation);
        if (APlayerController* PlayerController = Cast<APlayerController>(Controller))
        {
            PlayerController->ClientSetRotation(ExitRotation, true);
        }
    }

    const double Duration = FMath::Max(0.0f, FMath::Max(CooldownSeconds, Destination->CooldownSeconds));
    NextUsableTime = GetPassageTime() + Duration;
    Destination->NextUsableTime = NextUsableTime;
    ForceNetUpdate();
    Destination->ForceNetUpdate();
    Character->ForceNetUpdate();
    return true;
}
