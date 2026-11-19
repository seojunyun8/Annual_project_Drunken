#if WITH_EDITOR

#include "SecretPassage/SecretPassage.h"

#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "GameFramework/Character.h"
#include "HAL/IConsoleManager.h"
#include "K2Node_CallFunction.h"
#include "K2Node_Event.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_FunctionResult.h"
#include "K2Node_CustomEvent.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "KismetCompiler.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/SavePackage.h"

namespace SecretPassageBlueprintFactory
{
static UEdGraph* FindGraph(UBlueprint* Blueprint, FName Name)
{
    TArray<UEdGraph*> Graphs;
    Blueprint->GetAllGraphs(Graphs);
    for (UEdGraph* Graph : Graphs)
    {
        if (Graph && Graph->GetFName() == Name)
        {
            return Graph;
        }
    }
    return nullptr;
}

static bool Connect(UEdGraphNode* From, FName Output, UEdGraphNode* To, FName Input)
{
    UEdGraphPin* OutPin = From ? From->FindPin(Output, EGPD_Output) : nullptr;
    UEdGraphPin* InPin = To ? To->FindPin(Input, EGPD_Input) : nullptr;
    const bool bConnected = OutPin && InPin
        && GetDefault<UEdGraphSchema_K2>()->TryCreateConnection(OutPin, InPin);
    if (!bConnected)
    {
        UE_LOG(LogTemp, Error, TEXT("SECRET_PASSAGE|Connection failed: %s.%s -> %s.%s"),
            *GetNameSafe(From), *Output.ToString(), *GetNameSafe(To), *Input.ToString());
    }
    return bConnected;
}

static UK2Node_CallFunction* AddCall(UEdGraph* Graph, FName Function, int32 X, int32 Y)
{
    UFunction* NativeFunction = ASecretPassage::StaticClass()->FindFunctionByName(Function);
    if (!NativeFunction)
    {
        return nullptr;
    }
    FGraphNodeCreator<UK2Node_CallFunction> Creator(*Graph);
    UK2Node_CallFunction* Call = Creator.CreateNode();
    Call->SetFromFunction(NativeFunction);
    Creator.Finalize();
    Call->NodePosX = X;
    Call->NodePosY = Y;
    return Call;
}

static bool BuildQueryAdapter(UBlueprint* Blueprint, FName GraphName, FName Function, FName ResultPin)
{
    UEdGraph* Graph = FindGraph(Blueprint, GraphName);
    if (!Graph)
    {
        return false;
    }
    UK2Node_FunctionEntry* Entry = nullptr;
    UK2Node_FunctionResult* Result = nullptr;
    const auto Nodes = Graph->Nodes;
    for (UEdGraphNode* Node : Nodes)
    {
        if (auto* EntryCandidate = Cast<UK2Node_FunctionEntry>(Node))
        {
            Entry = EntryCandidate;
            Entry->BreakAllNodeLinks();
            Entry->NodePosX = 0;
            Entry->NodePosY = 0;
        }
        else if (auto* ResultCandidate = Cast<UK2Node_FunctionResult>(Node))
        {
            Result = ResultCandidate;
            Result->BreakAllNodeLinks();
            Result->NodePosX = 640;
            Result->NodePosY = 0;
        }
        else if (Node)
        {
            Node->DestroyNode();
        }
    }
    UK2Node_CallFunction* Call = AddCall(Graph, Function, 280, 120);
    return Connect(Entry, TEXT("then"), Result, TEXT("execute"))
        && Connect(Entry, TEXT("Interactor"), Call, TEXT("Interactor"))
        && Connect(Call, TEXT("ReturnValue"), Result, ResultPin);
}

static void CreateBlueprint()
{
    constexpr const TCHAR* PackageName = TEXT("/Game/Blueprints/Interactables/BP_SecretPassage");
    constexpr const TCHAR* ObjectPath =
        TEXT("/Game/Blueprints/Interactables/BP_SecretPassage.BP_SecretPassage");
    UClass* InterfaceClass = LoadClass<UInterface>(nullptr,
        TEXT("/Game/Blueprints/Interface/BPI_Interactable.BPI_Interactable_C"));
    UClass* DrinkerClass = LoadClass<ACharacter>(nullptr,
        TEXT("/Game/FirstPerson/Blueprints/BP_DrinkerCharacter.BP_DrinkerCharacter_C"));
    if (!InterfaceClass || !DrinkerClass)
    {
        UE_LOG(LogTemp, Error, TEXT("SECRET_PASSAGE|Existing interface or Drinker class could not be loaded."));
        return;
    }

    UBlueprint* Blueprint = LoadObject<UBlueprint>(nullptr, ObjectPath);
    if (!Blueprint)
    {
        Blueprint = FKismetEditorUtilities::CreateBlueprint(ASecretPassage::StaticClass(),
            CreatePackage(PackageName), TEXT("BP_SecretPassage"), BPTYPE_Normal,
            UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
    }
    if (!Blueprint || Blueprint->ParentClass != ASecretPassage::StaticClass())
    {
        UE_LOG(LogTemp, Error, TEXT("SECRET_PASSAGE|Unexpected Blueprint parent; asset was not changed."));
        return;
    }

    Blueprint->Modify();
    if (!Blueprint->ImplementedInterfaces.ContainsByPredicate(
        [InterfaceClass](const FBPInterfaceDescription& Item) { return Item.Interface == InterfaceClass; }))
    {
        if (!FBlueprintEditorUtils::ImplementNewInterface(Blueprint, InterfaceClass->GetClassPathName()))
        {
            UE_LOG(LogTemp, Error, TEXT("SECRET_PASSAGE|Could not implement BPI_Interactable."));
            return;
        }
    }

    bool bGood = BuildQueryAdapter(Blueprint, TEXT("CanInteract"),
        TEXT("CanPassageInteract"), TEXT("CanInteract"));
    bGood &= BuildQueryAdapter(Blueprint, TEXT("GetInteractionText"),
        TEXT("GetPassageInteractionText"), TEXT("InteractionText"));

    UEdGraph* EventGraph = FindGraph(Blueprint, TEXT("EventGraph"));
    if (!EventGraph)
    {
        EventGraph = FBlueprintEditorUtils::CreateNewGraph(Blueprint, TEXT("EventGraph"),
            UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
        FBlueprintEditorUtils::AddUbergraphPage(Blueprint, EventGraph);
    }
    UK2Node_Event* InteractEvent = nullptr;
    for (UEdGraphNode* Node : EventGraph->Nodes)
    {
        auto* Event = Cast<UK2Node_Event>(Node);
        if (Event && Event->EventReference.GetMemberName() == TEXT("Interact"))
        {
            InteractEvent = Event;
            break;
        }
    }
    if (!InteractEvent)
    {
        int32 Y = 0;
        InteractEvent = FKismetEditorUtilities::AddDefaultEventNode(
            Blueprint, EventGraph, TEXT("Interact"), InterfaceClass, Y);
    }
    if (!InteractEvent)
    {
        UE_LOG(LogTemp, Error, TEXT("SECRET_PASSAGE|Could not create Interact event."));
        return;
    }
    // Re-running the explicit factory command replaces only this event's generated bridge.
    auto* ExistingCall = InteractEvent->FindPin(TEXT("then"), EGPD_Output);
    if (ExistingCall)
    {
        const auto Links = ExistingCall->LinkedTo;
        for (UEdGraphPin* Link : Links)
        {
            auto* Call = Cast<UK2Node_CallFunction>(Link->GetOwningNode());
            if (Call && Call->FunctionReference.GetMemberName() == TEXT("TryUsePassage"))
            {
                Call->DestroyNode();
            }
        }
    }
    auto* Call = AddCall(EventGraph, TEXT("TryUsePassage"),
        InteractEvent->NodePosX + 360, InteractEvent->NodePosY);
    bGood &= Connect(InteractEvent, TEXT("then"), Call, TEXT("execute"));
    bGood &= Connect(InteractEvent, TEXT("Interactor"), Call, TEXT("Interactor"));
    if (!bGood)
    {
        return;
    }

    FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
    FCompilerResultsLog Results;
    FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::SkipSave, &Results);
    UE_LOG(LogTemp, Display, TEXT("SECRET_PASSAGE|Compile errors=%d warnings=%d"),
        Results.NumErrors, Results.NumWarnings);
    if (Results.NumErrors || Blueprint->Status == BS_Error)
    {
        return;
    }
    auto* Defaults = CastChecked<ASecretPassage>(Blueprint->GeneratedClass->GetDefaultObject());
    Defaults->DrinkerCharacterClass = DrinkerClass;
    Blueprint->BlueprintDescription =
        TEXT("Ray/key interaction via BPI_Interactable. Drinker only. Link two instances reciprocally; shared 30s cooldown.");
    Blueprint->MarkPackageDirty();
    FSavePackageArgs SaveArgs;
    SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
    SaveArgs.SaveFlags = SAVE_NoError;
    const FString Filename = FPackageName::LongPackageNameToFilename(
        PackageName, FPackageName::GetAssetPackageExtension());
    const bool bSaved = UPackage::SavePackage(Blueprint->GetOutermost(), Blueprint, *Filename, SaveArgs);
    UE_LOG(LogTemp, Display, TEXT("SECRET_PASSAGE|Saved=%d Asset=%s"), bSaved, *Blueprint->GetPathName());
}

/** Read-only dump of existing character interaction graphs, including pin connections. */
static void InspectInteraction()
{
    UBlueprint* Blueprint = LoadObject<UBlueprint>(nullptr,
        TEXT("/Game/FirstPerson/Blueprints/BP_FirstPersonCharacter.BP_FirstPersonCharacter"));
    if (!Blueprint)
    {
        return;
    }
    FString Output;
    TArray<UEdGraph*> Graphs;
    Blueprint->GetAllGraphs(Graphs);
    for (UEdGraph* Graph : Graphs)
    {
        if (!Graph || (!Graph->GetName().Contains(TEXT("Interact")) && Graph->GetName() != TEXT("EventGraph")))
        {
            continue;
        }
        Output += FString::Printf(TEXT("GRAPH %s\n"), *Graph->GetName());
        for (UEdGraphNode* Node : Graph->Nodes)
        {
            Output += FString::Printf(TEXT(" NODE %s %s\n"), *Node->GetName(),
                *Node->GetNodeTitle(ENodeTitleType::ListView).ToString().Replace(TEXT("\n"), TEXT(" ")));
            if (auto* Event = Cast<UK2Node_CustomEvent>(Node))
            {
                Output += FString::Printf(TEXT("  FLAGS %u\n"), Event->FunctionFlags);
            }
            for (UEdGraphPin* Pin : Node->Pins)
            {
                Output += FString::Printf(TEXT("  %s %s default=%s\n"),
                    Pin->Direction == EGPD_Input ? TEXT("IN") : TEXT("OUT"),
                    *Pin->PinName.ToString(), *Pin->DefaultValue);
                for (UEdGraphPin* Link : Pin->LinkedTo)
                {
                    Output += FString::Printf(TEXT("   -> %s.%s\n"),
                        *Link->GetOwningNode()->GetName(), *Link->PinName.ToString());
                }
            }
        }
    }
    const FString Filename = FPaths::ProjectSavedDir() / TEXT("CodexSecretPassage/interaction.txt");
    FFileHelper::SaveStringToFile(Output, *Filename);
    UE_LOG(LogTemp, Display, TEXT("SECRET_PASSAGE|Existing interaction dump: %s"), *Filename);
}

static FAutoConsoleCommand CreateCommand(TEXT("Drunken.CreateSecretPassageBlueprint"),
    TEXT("Create BP_SecretPassage and connect the existing BPI_Interactable functions."),
    FConsoleCommandDelegate::CreateStatic(&CreateBlueprint));

static FAutoConsoleCommand InspectCommand(TEXT("Drunken.InspectSecretPassageInteraction"),
    TEXT("Read-only dump of the character's existing Ray interaction flow."),
    FConsoleCommandDelegate::CreateStatic(&InspectInteraction));
}

#endif
