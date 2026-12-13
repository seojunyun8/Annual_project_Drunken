#include "Housework/DrunkenPlayerController.h"

#include "Brewing/BrewingStation.h"
#include "BrewingWidget.h"
#include "Match/MatchCountdown.h"

void ADrunkenPlayerController::OpenBrewingStation(ABrewingStation& Station)
{
    if (!HasAuthority() || bBrewingMatchEnded || ActiveBrewingStation.IsValid()
        || UMatchCountdownWorldSubsystem::IsPreparing(GetWorld()))
    {
        return;
    }

    ActiveBrewingStation = &Station;
    if (!Station.Open(*this, ++BrewingSession))
    {
        ActiveBrewingStation.Reset();
    }
}

void ADrunkenPlayerController::CloseBrewingStation()
{
    if (!HasAuthority())
    {
        return;
    }
    if (ABrewingStation* Station = ActiveBrewingStation.Get())
    {
        Station->Release(*this);
    }
    ActiveBrewingStation.Reset();
    ClientCloseBrewingView(BrewingSession);
}

void ADrunkenPlayerController::ValidateBrewingSession()
{
    const ABrewingStation* Station = ActiveBrewingStation.Get();
    if (Station && !Station->IsSessionValid(*this))
    {
        CloseBrewingStation();
    }
}

void ADrunkenPlayerController::RequestBrewingAction(const int32 Session, const EBrewingAction Action,
    const FBrewingItemView& Item)
{
    if (!BrewingWidget || BrewingWidget->GetSession() != Session)
    {
        return;
    }

    if (Action == EBrewingAction::Close)
    {
        ClientCloseBrewingView_Implementation(Session);
    }
    ServerBrewingAction(Session, Action, Item.Slot, Item.Id, Item.ItemClass);
}

void ADrunkenPlayerController::ServerBrewingAction_Implementation(const int32 Session, const EBrewingAction Action,
    const int32 Slot, const FName Id, const TSubclassOf<AActor> ItemClass)
{
    if (Session != BrewingSession)
    {
        return;
    }

    ABrewingStation* Station = ActiveBrewingStation.Get();
    if (!Station || Action == EBrewingAction::Close || !Station->IsSessionValid(*this))
    {
        CloseBrewingStation();
        return;
    }

    switch (Action)
    {
        case EBrewingAction::Place:
            Station->PlaceIngredient(*this, Slot, Id, ItemClass);
            break;
        case EBrewingAction::Return:
            Station->ReturnIngredients(*this);
            break;
        case EBrewingAction::ReturnIngredient:
            Station->ReturnIngredient(*this, Slot, Id, ItemClass);
            break;
        case EBrewingAction::Start:
            Station->StartBrewing(*this);
            break;
        case EBrewingAction::Collect:
            Station->CollectResult(*this);
            break;
        default:
            break;
    }
}

void ADrunkenPlayerController::ClientShowBrewingView_Implementation(const FBrewingView& View)
{
    if (View.Session <= LastClosedBrewingSession || !GetLocalPlayer())
    {
        return;
    }
    if (bBrewingMatchEnded || !BrewingScreens.Craft || !BrewingScreens.Result)
    {
        ServerBrewingAction(View.Session, EBrewingAction::Close, INDEX_NONE, NAME_None, nullptr);
        return;
    }

    if (!BrewingWidget)
    {
        BrewingWidget = CreateWidget<UBrewingWidget>(this);
        if (!BrewingWidget || !BrewingWidget->AddToPlayerScreen(20))
        {
            BrewingWidget = nullptr;
            ServerBrewingAction(View.Session, EBrewingAction::Close, INDEX_NONE, NAME_None, nullptr);
            return;
        }

        SetSabotagePromptVisible(false);
        BrewingWidget->HideGameplayHud();
        bPreviousBrewingMouseCursor = bShowMouseCursor;
        bShowMouseCursor = true;
        SetIgnoreMoveInput(true);
        SetIgnoreLookInput(true);
        FInputModeUIOnly Mode;
        Mode.SetWidgetToFocus(BrewingWidget->TakeWidget());
        SetInputMode(Mode);
        FlushPressedKeys();
    }
    BrewingWidget->ApplyView(View);
}

void ADrunkenPlayerController::ClientCloseBrewingView_Implementation(const int32 Session)
{
    LastClosedBrewingSession = FMath::Max(LastClosedBrewingSession, Session);
    if (BrewingWidget && BrewingWidget->GetSession() <= Session)
    {
        RemoveBrewingWidget(true);
    }
}

void ADrunkenPlayerController::RemoveBrewingWidget(const bool bRestoreInput)
{
    if (!BrewingWidget)
    {
        return;
    }

    BrewingWidget->RestoreGameplayHud();
    BrewingWidget->RemoveFromParent();
    BrewingWidget = nullptr;
    SetIgnoreMoveInput(false);
    SetIgnoreLookInput(false);
    if (bRestoreInput)
    {
        bShowMouseCursor = bPreviousBrewingMouseCursor;
        SetInputMode(FInputModeGameOnly());
        FlushPressedKeys();
    }
}

void ADrunkenPlayerController::CloseBrewingForMatchEnd()
{
    bBrewingMatchEnded = true;
    if (BrewingWidget)
    {
        RequestBrewingAction(BrewingWidget->GetSession(), EBrewingAction::Close);
    }
}

void ADrunkenPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (ABrewingStation* Station = ActiveBrewingStation.Get())
    {
        Station->Release(*this);
    }
    RemoveBrewingWidget(false);
    Super::EndPlay(EndPlayReason);
}

void ADrunkenPlayerController::OnUnPossess()
{
    if (ActiveBrewingStation.IsValid())
    {
        CloseBrewingStation();
    }
    Super::OnUnPossess();
}
