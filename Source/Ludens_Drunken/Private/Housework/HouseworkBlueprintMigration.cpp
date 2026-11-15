#if WITH_EDITOR

#include "CoreMinimal.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "HAL/IConsoleManager.h"
#include "Housework/HouseworkClothWidget.h"
#include "Housework/HouseworkDishImageWidget.h"
#include "Housework/DrunkenPlayerController.h"
#include "Housework/HouseworkIngredientWidget.h"
#include "Housework/HouseworkNativeBase.h"
#include "Housework/HouseworkWidgetBase.h"
#include "K2Node_CallFunction.h"
#include "K2Node_Event.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_FunctionResult.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/PackageName.h"
#include "UObject/SavePackage.h"

namespace HouseworkBlueprintMigration
{
UEdGraph* FindGraph(UBlueprint* Blueprint, const FName Name)
{
    TArray<UEdGraph*> Graphs;
    if (Blueprint)
    {
        Blueprint->GetAllGraphs(Graphs);
    }
    for (UEdGraph* Graph : Graphs)
    {
        if (Graph && Graph->GetFName() == Name)
        {
            return Graph;
        }
    }
    return nullptr;
}

UEdGraphPin* FindPin(UEdGraphNode* Node, const FName Name, const EEdGraphPinDirection Direction)
{
    if (!Node)
    {
        return nullptr;
    }
    for (UEdGraphPin* Pin : Node->Pins)
    {
        if (Pin && Pin->PinName == Name && Pin->Direction == Direction)
        {
            return Pin;
        }
    }
    return nullptr;
}

void RemoveFunctionGraphs(UBlueprint* Blueprint, const TArray<FName>& Names)
{
    for (const FName Name : Names)
    {
        if (UEdGraph* Graph = FindGraph(Blueprint, Name))
        {
            FBlueprintEditorUtils::RemoveGraph(
                Blueprint, Graph, EGraphRemoveFlags::MarkTransient);
        }
    }
}

void ClearGraph(UEdGraph* Graph)
{
    if (!Graph)
    {
        return;
    }
    const TArray<TObjectPtr<UEdGraphNode>> Nodes = Graph->Nodes;
    for (UEdGraphNode* Node : Nodes)
    {
        if (Node)
        {
            Node->DestroyNode();
        }
    }
}

UK2Node_CallFunction* AddCall(UEdGraph* Graph, UFunction* Function, const int32 X, const int32 Y)
{
    if (!Graph || !Function)
    {
        return nullptr;
    }
    FGraphNodeCreator<UK2Node_CallFunction> Creator(*Graph);
    UK2Node_CallFunction* Node = Creator.CreateNode();
    Node->SetFromFunction(Function);
    Creator.Finalize();
    Node->NodePosX = X;
    Node->NodePosY = Y;
    return Node;
}

void RebuildPureInterfaceAdapter(
    UBlueprint* Blueprint,
    const FName GraphName,
    UFunction* NativeFunction,
    const FName EntryValuePin,
    const FName NativeValuePin,
    const FName ResultValuePin)
{
    UEdGraph* Graph = FindGraph(Blueprint, GraphName);
    if (!Graph || !NativeFunction)
    {
        return;
    }

    UK2Node_FunctionEntry* Entry = nullptr;
    UK2Node_FunctionResult* Result = nullptr;
    const TArray<TObjectPtr<UEdGraphNode>> Nodes = Graph->Nodes;
    for (UEdGraphNode* Node : Nodes)
    {
        if (UK2Node_FunctionEntry* EntryCandidate = Cast<UK2Node_FunctionEntry>(Node))
        {
            Entry = EntryCandidate;
            EntryCandidate->BreakAllNodeLinks();
        }
        else if (UK2Node_FunctionResult* ResultCandidate = Cast<UK2Node_FunctionResult>(Node))
        {
            Result = ResultCandidate;
            ResultCandidate->BreakAllNodeLinks();
        }
        else if (Node)
        {
            Node->DestroyNode();
        }
    }
    if (!Entry || !Result)
    {
        return;
    }

    const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();
    UK2Node_CallFunction* Call = AddCall(Graph, NativeFunction, 280, 80);
    Schema->TryCreateConnection(
        FindPin(Entry, UEdGraphSchema_K2::PN_Then, EGPD_Output),
        FindPin(Result, UEdGraphSchema_K2::PN_Execute, EGPD_Input));
    Schema->TryCreateConnection(
        FindPin(Entry, EntryValuePin, EGPD_Output),
        FindPin(Call, NativeValuePin, EGPD_Input));
    Schema->TryCreateConnection(
        FindPin(Call, UEdGraphSchema_K2::PN_ReturnValue, EGPD_Output),
        FindPin(Result, ResultValuePin, EGPD_Input));
}

void RebuildActorEventBridge(UBlueprint* Blueprint)
{
    UEdGraph* EventGraph = FindGraph(Blueprint, TEXT("EventGraph"));
    if (!EventGraph)
    {
        return;
    }

    UK2Node_Event* InteractEvent = nullptr;
    const TArray<TObjectPtr<UEdGraphNode>> Nodes = EventGraph->Nodes;
    for (UEdGraphNode* Node : Nodes)
    {
        UK2Node_Event* Event = Cast<UK2Node_Event>(Node);
        if (Event && Event->EventReference.GetMemberName() == TEXT("Interact"))
        {
            InteractEvent = Event;
            Event->BreakAllNodeLinks();
        }
        else if (Node)
        {
            Node->DestroyNode();
        }
    }
    if (!InteractEvent)
    {
        return;
    }

    UK2Node_CallFunction* Call = AddCall(
        EventGraph,
        AHouseworkNativeBase::StaticClass()->FindFunctionByName(TEXT("HandleHouseworkInteract")),
        InteractEvent->NodePosX + 320,
        InteractEvent->NodePosY);
    const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();
    Schema->TryCreateConnection(
        FindPin(InteractEvent, UEdGraphSchema_K2::PN_Then, EGPD_Output),
        FindPin(Call, UEdGraphSchema_K2::PN_Execute, EGPD_Input));
    Schema->TryCreateConnection(
        FindPin(InteractEvent, TEXT("Interactor"), EGPD_Output),
        FindPin(Call, TEXT("Interacter"), EGPD_Input));
}

bool CompileAndSave(UBlueprint* Blueprint)
{
    if (!Blueprint)
    {
        return false;
    }
    FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
    FKismetEditorUtilities::CompileBlueprint(Blueprint);
    if (Blueprint->Status == BS_Error)
    {
        UE_LOG(LogTemp, Error, TEXT("HOUSEWORK_MIGRATION|CompileFailed=%s"), *Blueprint->GetPathName());
        return false;
    }
    Blueprint->MarkPackageDirty();
    UPackage* Package = Blueprint->GetOutermost();
    const FString Filename = FPackageName::LongPackageNameToFilename(
        Package->GetName(), FPackageName::GetAssetPackageExtension());
    FSavePackageArgs SaveArgs;
    SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
    SaveArgs.SaveFlags = SAVE_NoError;
    const bool bSaved = UPackage::SavePackage(Package, Blueprint, *Filename, SaveArgs);
    UE_LOG(LogTemp, Display, TEXT("HOUSEWORK_MIGRATION|Asset=%s|Saved=%s"),
        *Blueprint->GetPathName(), bSaved ? TEXT("true") : TEXT("false"));
    return bSaved;
}

UBlueprint* LoadBlueprint(const TCHAR* Path)
{
    UBlueprint* Blueprint = LoadObject<UBlueprint>(nullptr, Path);
    if (!Blueprint)
    {
        UE_LOG(LogTemp, Error, TEXT("HOUSEWORK_MIGRATION|LoadFailed=%s"), Path);
    }
    return Blueprint;
}

bool MigrateSimple(
    const TCHAR* Path,
    UClass* NewParent,
    const TArray<FName>& FunctionGraphsToRemove,
    const bool bClearEventGraph)
{
    UBlueprint* Blueprint = LoadBlueprint(Path);
    if (!Blueprint)
    {
        return false;
    }
    Blueprint->Modify();
    RemoveFunctionGraphs(Blueprint, FunctionGraphsToRemove);
    if (bClearEventGraph)
    {
        ClearGraph(FindGraph(Blueprint, TEXT("EventGraph")));
    }
    if (NewParent)
    {
        Blueprint->ParentClass = NewParent;
    }
    return CompileAndSave(Blueprint);
}

bool MigrateSabotageController()
{
    // Keep the existing Blueprint functions and UI, but move the F-hold input and
    // authoritative sabotage RPC into a native PlayerController parent.
    return MigrateSimple(
        TEXT("/Game/FirstPerson/Blueprints/BP_FirstPersonPlayerController.BP_FirstPersonPlayerController"),
        ADrunkenPlayerController::StaticClass(), {}, false);
}

void RunSabotageControllerMigration()
{
    const bool bSucceeded = MigrateSabotageController();
    UE_LOG(LogTemp, Display, TEXT("SABOTAGE_CONTROLLER_MIGRATION|Complete=%s"),
        bSucceeded ? TEXT("true") : TEXT("false"));
}

bool RefreshLaundryDropZone()
{
    UBlueprint* Blueprint = LoadBlueprint(
        TEXT("/Game/HouseWork/Laundry/WBP_LaundryDropZone.WBP_LaundryDropZone"));
    if (!Blueprint)
    {
        return false;
    }

    Blueprint->Modify();
    FBlueprintEditorUtils::RefreshAllNodes(Blueprint);
    return CompileAndSave(Blueprint);
}

void RunLaundryDropZoneRefresh()
{
    const bool bSucceeded = RefreshLaundryDropZone();
    UE_LOG(LogTemp, Display, TEXT("LAUNDRY_DROP_ZONE_REFRESH|Complete=%s"),
        bSucceeded ? TEXT("true") : TEXT("false"));
}

void RunMigration()
{
    bool bAllSucceeded = true;

    bAllSucceeded &= MigrateSabotageController();

    UBlueprint* ActorBase = LoadBlueprint(TEXT("/Game/HouseWork/BP_HouseworkBase.BP_HouseworkBase"));
    if (ActorBase)
    {
        ActorBase->Modify();
        RemoveFunctionGraphs(ActorBase, {
            TEXT("StartHouseWork"), TEXT("LockPlayerForHousework"),
            TEXT("HandleHouseworkCompleted"), TEXT("HandleHouseworkCancelled"),
            TEXT("CompleteHousework"), TEXT("OnHouseworkCompletedInternal"),
            TEXT("CancelHousework"), TEXT("EndHouseworkSession"), TEXT("OnRep_Completed")
        });
        ActorBase->ParentClass = AHouseworkNativeBase::StaticClass();
        RebuildActorEventBridge(ActorBase);
        RebuildPureInterfaceAdapter(
            ActorBase, TEXT("CanInteract"),
            AHouseworkNativeBase::StaticClass()->FindFunctionByName(TEXT("CanHouseworkInteract")),
            TEXT("Interactor"), TEXT("Interactor"), TEXT("CanInteract"));
        RebuildPureInterfaceAdapter(
            ActorBase, TEXT("GetInteractionText"),
            AHouseworkNativeBase::StaticClass()->FindFunctionByName(TEXT("GetHouseworkInteractionText")),
            TEXT("Interactor"), TEXT("Interactor"), TEXT("InteractionText"));
        bAllSucceeded &= CompileAndSave(ActorBase);
    }
    else
    {
        bAllSucceeded = false;
    }

    bAllSucceeded &= MigrateSimple(
        TEXT("/Game/HouseWork/WBP_HouseworkBase.WBP_HouseworkBase"),
        UHouseworkWidgetBase::StaticClass(),
        { TEXT("NotifyHouseworkCompleted"), TEXT("NotifyHouseworkCancelled") }, true);

    bAllSucceeded &= MigrateSimple(
        TEXT("/Game/HouseWork/Cooking/WBP_Ingredient.WBP_Ingredient"),
        UHouseworkIngredientWidget::StaticClass(), { TEXT("SetIngredient") }, true);
    bAllSucceeded &= MigrateSimple(
        TEXT("/Game/HouseWork/DishWash/WBP_DishImage.WBP_DishImage"),
        UHouseworkDishImageWidget::StaticClass(),
        { TEXT("SetScrubbing"), TEXT("DrawBrushAtPosition"), TEXT("OnMouseMove"),
          TEXT("InitializeCleanGrid"), TEXT("MarkCleanedCells") }, true);
    bAllSucceeded &= MigrateSimple(
        TEXT("/Game/HouseWork/Laundry/WBP_Cloth.WBP_Cloth"),
        UHouseworkClothWidget::StaticClass(),
        { TEXT("OnMouseButtonDown"), TEXT("OnMouseMove"), TEXT("OnMouseButtonUp") }, true);

    bAllSucceeded &= MigrateSimple(
        TEXT("/Game/HouseWork/Cooking/WBP_Cooking.WBP_Cooking"), nullptr,
        { TEXT("GenerateRecipe"), TEXT("ShowRecipe"), TEXT("CreateIngredientButtons") }, true);
    bAllSucceeded &= MigrateSimple(
        TEXT("/Game/HouseWork/DishWash/WBP_Washdish.WBP_Washdish"), nullptr,
        { TEXT("OnMouseButtonDown"), TEXT("OnMouseButtonUp") }, true);
    bAllSucceeded &= MigrateSimple(
        TEXT("/Game/HouseWork/GasValve/WBP_Valve.WBP_Valve"), nullptr, {}, true);
    bAllSucceeded &= MigrateSimple(
        TEXT("/Game/HouseWork/GasValve/WBP_ValveBackground.WBP_ValveBackground"), nullptr,
        { TEXT("CheckRotateCompleted") }, true);
    bAllSucceeded &= MigrateSimple(
        TEXT("/Game/HouseWork/Laundry/WBP_Laundry.WBP_Laundry"), nullptr,
        { TEXT("CheckClothInside") }, true);
    bAllSucceeded &= RefreshLaundryDropZone();

    bAllSucceeded &= MigrateSimple(
        TEXT("/Game/HouseWork/BP_Washdish.BP_Washdish"), nullptr,
        { TEXT("OnHouseworkCompletedInternal") }, true);
    bAllSucceeded &= MigrateSimple(
        TEXT("/Game/HouseWork/Laundry/BP_Laundry.BP_Laundry"), nullptr,
        { TEXT("GetInteractionText") }, true);
    bAllSucceeded &= MigrateSimple(
        TEXT("/Game/HouseWork/Cooking/BP_Cooking.BP_Cooking"), nullptr,
        { TEXT("GetInteractionText") }, true);
    bAllSucceeded &= MigrateSimple(
        TEXT("/Game/HouseWork/GasValve/BP_GasValve.BP_GasValve"), nullptr,
        { TEXT("GetInteractionText") }, true);

    UE_LOG(LogTemp, Display, TEXT("HOUSEWORK_MIGRATION|Complete=%s"),
        bAllSucceeded ? TEXT("true") : TEXT("false"));
}

FAutoConsoleCommand MigrateHouseworkCommand(
    TEXT("Drunken.MigrateHouseworkToCpp"),
    TEXT("Move housework execution logic into native C++ parents while preserving Blueprint visuals."),
    FConsoleCommandDelegate::CreateStatic(&RunMigration));

FAutoConsoleCommand MigrateSabotageControllerCommand(
    TEXT("Drunken.MigrateSabotageControllerToCpp"),
    TEXT("Reparent the existing PlayerController Blueprint to the native sabotage controller."),
    FConsoleCommandDelegate::CreateStatic(&RunSabotageControllerMigration));

FAutoConsoleCommand RefreshLaundryDropZoneCommand(
    TEXT("Drunken.RefreshLaundryDropZone"),
    TEXT("Refresh the laundry drop zone after restoring its native registration function."),
    FConsoleCommandDelegate::CreateStatic(&RunLaundryDropZoneRefresh));
}

#endif
