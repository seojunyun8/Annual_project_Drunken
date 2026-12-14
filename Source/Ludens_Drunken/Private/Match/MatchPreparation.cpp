#include "Match/MatchCountdown.h"

#include "Blueprint/UserWidget.h"
#include "Components/BoxComponent.h"
#include "Components/Button.h"
#include "Components/CapsuleComponent.h"
#include "Components/RichTextBlock.h"
#include "Components/TextBlock.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "Housework/HouseworkNativeBase.h"
#include "InputCoreTypes.h"
#include "InputKeyEventArgs.h"
#include "Loading/MatchIntroParticipant.h"
#include "Loading/MatchLoadingScreenSubsystem.h"
#include "UObject/UnrealType.h"

DEFINE_LOG_CATEGORY_STATIC(LogMatchPreparation, Log, All);

namespace
{
constexpr double WaitingAreaHalfWidth = 500.0;
constexpr double BoundaryHalfThickness = 15.0;
constexpr double BoundaryHalfHeight = 300.0;

APlayerController* FindRoleController(const AGameModeBase& GameMode, const FName PropertyName)
{
    const FObjectPropertyBase* Property = FindFProperty<FObjectPropertyBase>(GameMode.GetClass(), PropertyName);
    return Property ? Cast<APlayerController>(Property->GetObjectPropertyValue_InContainer(&GameMode)) : nullptr;
}

void SetPlayerView(APlayerController& Player, const FRotator& Rotation)
{
    Player.SetControlRotation(Rotation);
    Player.ClientSetRotation(Rotation, true);
}
}

bool AMatchCountdown::FindWaitingArea()
{
    if (State.bHasWaitingArea)
    {
        return true;
    }
    UWorld* World = GetWorld();
    for (TActorIterator<AActor> It(World); It; ++It)
    {
        if (It->GetClass()->GetFName() != TEXT("BP_PlayGround_C"))
        {
            continue;
        }
        FVector Center;
        FVector Extent;
        It->GetActorBounds(false, Center, Extent);
        FHitResult Ground;
        FCollisionQueryParams Query(SCENE_QUERY_STAT(MatchPlaygroundFloor), false, *It);
        if (World->LineTraceSingleByChannel(Ground, Center + FVector(0.0, 0.0, 500.0),
            Center - FVector(0.0, 0.0, 1000.0), ECC_Visibility, Query))
        {
            State.WaitingCenter = Ground.ImpactPoint;
            State.bHasWaitingArea = true;
            ApplyWaitingBoundaries();
            ForceNetUpdate();
            return true;
        }
    }
    return false;
}

void AMatchCountdown::ApplyWaitingBoundaries()
{
    const bool bEnabled = IsPreparing() && State.bHasWaitingArea;
    for (int32 Index = 0; Index < WaitingBoundaries.Num(); ++Index)
    {
        UBoxComponent& Boundary = *WaitingBoundaries[Index];
        if (bEnabled)
        {
            const bool bLimitX = Index < 2;
            const double Offset = Index % 2 == 0 ? -WaitingAreaHalfWidth : WaitingAreaHalfWidth;
            const double LongExtent = WaitingAreaHalfWidth + BoundaryHalfThickness;
            Boundary.SetBoxExtent(bLimitX
                ? FVector(BoundaryHalfThickness, LongExtent, BoundaryHalfHeight)
                : FVector(LongExtent, BoundaryHalfThickness, BoundaryHalfHeight));
            Boundary.SetWorldLocation(State.WaitingCenter + FVector(
                bLimitX ? Offset : 0.0, bLimitX ? 0.0 : Offset, BoundaryHalfHeight));
        }
        Boundary.SetCollisionEnabled(bEnabled ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
    }
}

AMatchIntroParticipant* AMatchCountdown::StagePlayer(APlayerController* Player, const bool bDrinker,
    FMatchWaitingPlayer& WaitingPlayer)
{
    ACharacter* Pawn = IsValid(Player) ? Cast<ACharacter>(Player->GetPawn()) : nullptr;
    if (!Pawn)
    {
        return nullptr;
    }
    AMatchIntroParticipant* Participant = AMatchIntroParticipant::FindOrCreateFor(*Player);
    if (!Participant || WaitingPlayer.Pawn.Get() == Pawn)
    {
        return Participant;
    }

    const FTransform OriginalTransform = Pawn->GetActorTransform();
    const FRotator OriginalView = Player->GetControlRotation();
    const FVector Destination = State.WaitingCenter + FVector(bDrinker ? -185.0 : 185.0, -390.0,
        Pawn->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 3.0);
    const FRotator FacingPlayground(0.0, 90.0, 0.0);
    if (!Pawn->TeleportTo(Destination, FacingPlayground))
    {
        return nullptr;
    }
    Pawn->GetCharacterMovement()->StopMovementImmediately();
    SetPlayerView(*Player, FacingPlayground);
    WaitingPlayer = { Pawn, OriginalTransform, OriginalView, false };
    Participant->SetInWaitingArea(true);
    return Participant;
}

bool AMatchCountdown::ReturnPlayer(APlayerController& Player, FMatchWaitingPlayer& WaitingPlayer)
{
    ACharacter* Pawn = Cast<ACharacter>(WaitingPlayer.Pawn.Get());
    if (!Pawn)
    {
        return false;
    }
    if (!WaitingPlayer.bReturned)
    {
        if (!Pawn->TeleportTo(WaitingPlayer.OriginalTransform.GetLocation(), WaitingPlayer.OriginalTransform.Rotator()))
        {
            UE_LOG(LogMatchPreparation, Verbose, TEXT("%s could not return to %s."),
                *GetNameSafe(Pawn), *WaitingPlayer.OriginalTransform.GetLocation().ToString());
            return false;
        }
        Pawn->GetCharacterMovement()->StopMovementImmediately();
        SetPlayerView(Player, WaitingPlayer.OriginalView);
        WaitingPlayer.bReturned = true;
    }
    return true;
}

bool AMatchCountdown::PreparePlayers(AGameModeBase& GameMode)
{
    if (!FindWaitingArea())
    {
        return false;
    }
    APlayerController* Drinker = FindRoleController(GameMode, TEXT("DrinkerController"));
    APlayerController* Blocker = FindRoleController(GameMode, TEXT("BlockerController"));
    const AMatchIntroParticipant* DrinkerIntro = StagePlayer(Drinker, true, DrinkerWaiting);
    const AMatchIntroParticipant* BlockerIntro = StagePlayer(Blocker, false, BlockerWaiting);
    if (!DrinkerIntro || !BlockerIntro || !DrinkerIntro->HasDismissedRoleGuide() || !BlockerIntro->HasDismissedRoleGuide())
    {
        return false;
    }
    return ReturnPlayer(*Drinker, DrinkerWaiting) && ReturnPlayer(*Blocker, BlockerWaiting);
}

void AMatchCountdown::UpdateRoleGuide(APlayerController& Player)
{
    AMatchIntroParticipant* Participant = AMatchIntroParticipant::FindFor(Player);
    UMatchLoadingScreenSubsystem* Loading = GetGameInstance()->GetSubsystem<UMatchLoadingScreenSubsystem>();
    if (!Participant || !Participant->IsInWaitingArea() || !Player.GetPawn()
        || !Loading || !Loading->CanShowRoleGuide())
    {
        return;
    }

    Loading->ReportFinishedIntro(*Participant);
    if (bLocalGuideDismissed || Participant->HasDismissedRoleGuide())
    {
        RemoveRoleGuide();
        if (URichTextBlock* Text = FindCountdownText(Player))
        {
            const FText Waiting = NSLOCTEXT("MatchPreparation", "Waiting", "상대 플레이어 준비 중");
            if (!Text->GetText().EqualTo(Waiting))
            {
                Text->SetText(Waiting);
            }
        }
        return;
    }
    if (RoleGuide)
    {
        // Match HUD initialization can reset the input mode when the other player joins.
        const UGameViewportClient* Viewport = GetWorld()->GetGameViewport();
        if (!Player.IsLookInputIgnored() || !Player.bShowMouseCursor
            || (Viewport && Viewport->GetMouseCaptureMode() != EMouseCaptureMode::CaptureDuringMouseDown))
        {
            ApplyRoleGuideInput(Player);
        }
        return;
    }
    if (!RoleGuideClass || !State.bHasWaitingArea
        || FVector::DistSquared2D(Player.GetPawn()->GetActorLocation(), State.WaitingCenter)
            > FMath::Square(WaitingAreaHalfWidth * UE_SQRT_2))
    {
        return;
    }

    RoleGuide = CreateWidget<UUserWidget>(&Player, RoleGuideClass);
    if (!RoleGuide)
    {
        return;
    }
    const bool bDrinker = AHouseworkNativeBase::IsDrinkerCharacter(Player.GetPawn());
    if (UTextBlock* Title = Cast<UTextBlock>(RoleGuide->GetWidgetFromName(TEXT("TextBlock_170"))))
    {
        Title->SetText(bDrinker ? NSLOCTEXT("MatchPreparation", "DrinkerTitle", "You're a DRINKER")
            : NSLOCTEXT("MatchPreparation", "BlockerTitle", "You're a BLOCKER"));
    }
    if (UTextBlock* Instructions = Cast<UTextBlock>(RoleGuide->GetWidgetFromName(TEXT("TextBlock"))))
    {
        Instructions->SetAutoWrapText(true);
        Instructions->SetText(bDrinker
            ? NSLOCTEXT("MatchPreparation", "DrinkerInstructions",
                "주어진 시간 내에 술을 마셔 취기 게이지를 채우세요!\n\ntip. 제조대에서 더 효과 좋은 술을 제작할 수 있습니다.")
            : NSLOCTEXT("MatchPreparation", "BlockerInstructions",
                "주어진 시간 동안 Drinker가 취하지 못하도록 하세요!\n\ntip. 집안일을 완료하면 이동 속도가 빨라집니다."));
    }
    UButton* CloseButton = Cast<UButton>(RoleGuide->GetWidgetFromName(TEXT("Btn_Craft")));
    if (!CloseButton || !RoleGuide->AddToPlayerScreen(50))
    {
        RoleGuide = nullptr;
        return;
    }
    CloseButton->OnClicked.AddDynamic(this, &AMatchCountdown::OnRoleGuideClicked);

    RoleGuideInputPlayer = &Player;
    bHadMouseCursorBeforeGuide = Player.bShowMouseCursor;
    Player.SetIgnoreLookInput(true);
    ApplyRoleGuideInput(Player);
}

void AMatchCountdown::ApplyRoleGuideInput(APlayerController& Player)
{
    if (!Player.IsLookInputIgnored())
    {
        Player.SetIgnoreLookInput(true);
    }
    Player.SetShowMouseCursor(true);
    FInputModeGameAndUI InputMode;
    InputMode.SetHideCursorDuringCapture(false);
    if (UButton* CloseButton = Cast<UButton>(RoleGuide->GetWidgetFromName(TEXT("Btn_Craft")));
        CloseButton && CloseButton->GetIsFocusable())
    {
        InputMode.SetWidgetToFocus(CloseButton->TakeWidget());
    }
    Player.SetInputMode(InputMode);
}

void AMatchCountdown::OnRoleGuideClicked()
{
    APlayerController* Player = RoleGuideInputPlayer.Get();
    if (!RoleGuide || !Player || !IsPreparing())
    {
        return;
    }
    AMatchIntroParticipant* Participant = AMatchIntroParticipant::FindFor(*Player);
    if (!Participant)
    {
        return;
    }
    // Run the RPC from the participant's world tick, including when Slate invokes the button.
    GetWorldTimerManager().SetTimerForNextTick(
        FTimerDelegate::CreateUObject(Participant, &AMatchIntroParticipant::ServerDismissRoleGuide));
    bLocalGuideDismissed = true;
    RemoveRoleGuide();
}

void AMatchCountdown::RemoveRoleGuide()
{
    if (RoleGuide)
    {
        RoleGuide->RemoveFromParent();
        RoleGuide = nullptr;
    }
    if (APlayerController* Player = RoleGuideInputPlayer.Get())
    {
        Player->SetIgnoreLookInput(false);
        Player->SetShowMouseCursor(bHadMouseCursorBeforeGuide);
        if (Player->IsLocalController() && !GetWorld()->bIsTearingDown)
        {
            Player->SetInputMode(FInputModeGameOnly());
        }
    }
    RoleGuideInputPlayer.Reset();
}

bool UMatchCountdownWorldSubsystem::HandlePreparationInput(APlayerController& Player, const FInputKeyEventArgs& Params)
{
    UWorld* World = Player.GetWorld();
    if (!Player.IsLocalController() || !IsPreparing(World))
    {
        return false;
    }
    const FKey& Key = Params.Key;
    return Key == EKeys::E || Key == EKeys::LeftMouseButton || Key == EKeys::One || Key == EKeys::Two
        || Key == EKeys::Three || Key == EKeys::Four || Key == EKeys::Five || Key == EKeys::Six;
}
