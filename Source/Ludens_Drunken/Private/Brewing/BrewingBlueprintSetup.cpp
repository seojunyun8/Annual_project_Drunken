#if WITH_EDITOR

#include "Brewing/BrewingStation.h"

#include "Blueprint/UserWidget.h"
#include "Components/StaticMeshComponent.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "Editor.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/InheritableComponentHandler.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Housework/DrunkenPlayerController.h"
#include "K2Node_CallFunction.h"
#include "K2Node_CustomEvent.h"
#include "K2Node_Event.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_FunctionResult.h"
#include "K2Node_VariableGet.h"
#include "Kismet/KismetMathLibrary.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "KismetCompiler.h"
#include "Misc/PackageName.h"
#include "PhysicsEngine/BodySetup.h"
#include "UObject/SavePackage.h"
#include "UObject/UnrealType.h"

namespace
{
    UEdGraph* FindGraph(UBlueprint& Blueprint, const FName Name)
    {
        TArray<UEdGraph*> Graphs;
        Blueprint.GetAllGraphs(Graphs);
        for (UEdGraph* Graph : Graphs)
        {
            if (Graph->GetFName() == Name)
            {
                return Graph;
            }
        }
        return nullptr;
    }

    bool Connect(UEdGraphNode* From, const FName Output, UEdGraphNode* To, const FName Input)
    {
        UEdGraphPin* OutPin = From ? From->FindPin(Output, EGPD_Output) : nullptr;
        UEdGraphPin* InPin = To ? To->FindPin(Input, EGPD_Input) : nullptr;
        return OutPin && InPin && GetDefault<UEdGraphSchema_K2>()->TryCreateConnection(OutPin, InPin);
    }

    UK2Node_CallFunction* AddCall(UEdGraph& Graph, UClass& Owner, const FName Function, const int32 X, const int32 Y)
    {
        UFunction* NativeFunction = Owner.FindFunctionByName(Function);
        if (!NativeFunction)
        {
            return nullptr;
        }
        FGraphNodeCreator<UK2Node_CallFunction> Creator(Graph);
        UK2Node_CallFunction* Call = Creator.CreateNode();
        Call->SetFromFunction(NativeFunction);
        Creator.Finalize();
        Call->NodePosX = X;
        Call->NodePosY = Y;
        return Call;
    }

    bool Compile(UBlueprint& Blueprint)
    {
        FCompilerResultsLog Results;
        FKismetEditorUtilities::CompileBlueprint(&Blueprint, EBlueprintCompileOptions::SkipSave, &Results);
        UE_LOG(LogTemp, Display, TEXT("BREW_SETUP|%s|Errors=%d|Warnings=%d"), *Blueprint.GetName(), Results.NumErrors, Results.NumWarnings);
        return Results.NumErrors == 0 && Blueprint.Status != BS_Error;
    }

    bool Save(UObject& Asset)
    {
        UPackage* Package = Asset.GetOutermost();
        const FString Path = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
        FSavePackageArgs Args;
        Args.TopLevelFlags = RF_Public | RF_Standalone;
        return UPackage::SavePackage(Package, &Asset, *Path, Args);
    }

    bool AddQuery(UBlueprint& Blueprint, const FName GraphName, const FName Function, const FName OutputParam)
    {
        UEdGraph* Graph = FindGraph(Blueprint, GraphName);
        if (!Graph)
        {
            return false;
        }

        UK2Node_FunctionEntry* Entry = nullptr;
        UK2Node_FunctionResult* Result = nullptr;
        for (UEdGraphNode* Node : Graph->Nodes)
        {
            if (UK2Node_FunctionEntry* Candidate = Cast<UK2Node_FunctionEntry>(Node))
            {
                Entry = Candidate;
            }
            if (UK2Node_FunctionResult* Candidate = Cast<UK2Node_FunctionResult>(Node))
            {
                Result = Candidate;
            }
        }
        if (!Entry || !Result)
        {
            return false;
        }

        Entry->NodePosX = 0;
        Entry->NodePosY = 0;
        Result->NodePosX = 640;
        Result->NodePosY = 0;
        UK2Node_CallFunction* Call = AddCall(*Graph, *ABrewingStation::StaticClass(), Function, 270, 120);
        return Connect(Entry, TEXT("then"), Result, TEXT("execute"))
            && Connect(Entry, TEXT("Interactor"), Call, TEXT("Interactor"))
            && Connect(Call, TEXT("ReturnValue"), Result, OutputParam);
    }

    bool WireStation(UBlueprint& Blueprint, UClass& Interface)
    {
        if (Blueprint.ParentClass == ABrewingStation::StaticClass())
        {
            return Blueprint.GeneratedClass->ImplementsInterface(&Interface);
        }
        if (Blueprint.ParentClass != AActor::StaticClass())
        {
            return false;
        }

        Blueprint.ParentClass = ABrewingStation::StaticClass();
        FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(&Blueprint);
        if (!FBlueprintEditorUtils::ImplementNewInterface(&Blueprint, Interface.GetClassPathName())
            || !AddQuery(Blueprint, TEXT("CanInteract"), TEXT("CanUseBrewingStation"), TEXT("CanInteract"))
            || !AddQuery(Blueprint, TEXT("GetInteractionText"), TEXT("GetBrewingInteractionText"), TEXT("InteractionText")))
        {
            return false;
        }

        UEdGraph* Graph = FindGraph(Blueprint, TEXT("EventGraph"));
        if (!Graph)
        {
            return false;
        }
        int32 Y = 350;
        UK2Node_Event* Event = FKismetEditorUtilities::AddDefaultEventNode(&Blueprint, Graph, TEXT("Interact"), &Interface, Y);
        UK2Node_CallFunction* Call = Event ? AddCall(*Graph, *ABrewingStation::StaticClass(),
            TEXT("InteractWithBrewingStation"), Event->NodePosX + 320, Event->NodePosY) : nullptr;
        return Connect(Event, TEXT("then"), Call, TEXT("execute"))
            && Connect(Event, TEXT("Interactor"), Call, TEXT("Interactor"));
    }

    bool WireMatchEnd(UBlueprint& Blueprint)
    {
        if (!Blueprint.GeneratedClass->FindFunctionByName(TEXT("Client_ShowEndScreen")))
        {
            return true;
        }
        UEdGraph* Graph = FindGraph(Blueprint, TEXT("EventGraph"));
        if (!Graph)
        {
            return false;
        }
        for (UEdGraphNode* Node : Graph->Nodes)
        {
            const UK2Node_CustomEvent* Event = Cast<UK2Node_CustomEvent>(Node);
            if (!Event || Event->CustomFunctionName != TEXT("Client_ShowEndScreen"))
            {
                continue;
            }
            UEdGraphPin* Then = Node->FindPin(TEXT("then"), EGPD_Output);
            if (!Then || Then->LinkedTo.Num() != 1)
            {
                return false;
            }

            UEdGraphPin* Previous = Then->LinkedTo[0];
            const UK2Node_CallFunction* Existing = Cast<UK2Node_CallFunction>(Previous->GetOwningNode());
            if (Existing && Existing->FunctionReference.GetMemberName() == TEXT("CloseBrewingForMatchEnd"))
            {
                return true;
            }

            UK2Node_CallFunction* Close = AddCall(*Graph, *ADrunkenPlayerController::StaticClass(),
                TEXT("CloseBrewingForMatchEnd"), Node->NodePosX + 250, Node->NodePosY - 110);
            if (!Close)
            {
                return false;
            }
            Then->BreakLinkTo(Previous);
            return GetDefault<UEdGraphSchema_K2>()->TryCreateConnection(Close->FindPinChecked(TEXT("then")), Previous)
                && Connect(Node, TEXT("then"), Close, TEXT("execute"));
        }
        return false;
    }

    UEdGraphPin* FindOrCreatePickupResult(UBlueprint& Blueprint, UClass& Interface,
        const FName Function, const FName Output)
    {
        UEdGraph* Graph = FindGraph(Blueprint, Function);
        if (!Graph)
        {
            Graph = FBlueprintEditorUtils::CreateNewGraph(&Blueprint, Function,
                UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
            FBlueprintEditorUtils::AddFunctionGraph(&Blueprint, Graph, false, &Interface);
        }

        for (UEdGraphNode* Node : Graph->Nodes)
        {
            if (UK2Node_FunctionResult* Result = Cast<UK2Node_FunctionResult>(Node))
            {
                return Result->FindPin(Output, EGPD_Input);
            }
        }
        return nullptr;
    }

    bool WirePickupPrompt(UBlueprint& Blueprint, UClass& Interface, const FText& Text, const bool bGuardHeld)
    {
        UEdGraphPin* Prompt = FindOrCreatePickupResult(Blueprint, Interface, TEXT("GetInteractionText"), TEXT("InteractionText"));
        if (!Prompt)
        {
            return false;
        }
        Prompt->DefaultTextValue = Text;
        if (!bGuardHeld)
        {
            return true;
        }

        UEdGraphPin* CanInteract = FindOrCreatePickupResult(Blueprint, Interface, TEXT("CanInteract"), TEXT("CanInteract"));
        const FBoolProperty* Held = FindFProperty<FBoolProperty>(Blueprint.ParentClass, TEXT("bIsHeld"));
        const FObjectPropertyBase* Holder = FindFProperty<FObjectPropertyBase>(Blueprint.ParentClass, TEXT("CurrentHolder"));
        if (!CanInteract || (!Held && !Holder))
        {
            return false;
        }
        if (!CanInteract->LinkedTo.IsEmpty())
        {
            return true;
        }

        UEdGraphNode* Result = CanInteract->GetOwningNode();
        UEdGraph& Graph = *Result->GetGraph();
        Result->NodePosX = Held ? 680 : 910;
        FGraphNodeCreator<UK2Node_VariableGet> Creator(Graph);
        UK2Node_VariableGet* HeldNode = Creator.CreateNode();
        const FProperty* HeldProperty = Held ? static_cast<const FProperty*>(Held) : Holder;
        HeldNode->SetFromProperty(HeldProperty, true, Blueprint.ParentClass);
        Creator.Finalize();
        HeldNode->NodePosX = 190;
        HeldNode->NodePosY = 140;
        UK2Node_CallFunction* NotHeld = AddCall(Graph, *UKismetMathLibrary::StaticClass(), TEXT("Not_PreBool"), Held ? 400 : 630, 140);
        UEdGraphNode* HeldState = HeldNode;
        FName HeldOutput = HeldProperty->GetFName();
        if (!Held)
        {
            UK2Node_CallFunction* IsHeld = AddCall(Graph, *UKismetSystemLibrary::StaticClass(), TEXT("IsValid"), 400, 140);
            if (!Connect(HeldNode, HeldOutput, IsHeld, TEXT("Object")))
            {
                return false;
            }
            HeldState = IsHeld;
            HeldOutput = TEXT("ReturnValue");
        }
        return Connect(HeldState, HeldOutput, NotHeld, TEXT("A"))
            && Connect(NotHeld, TEXT("ReturnValue"), Result, TEXT("CanInteract"));
    }

    UStaticMesh* GetLemonPickupMesh()
    {
        constexpr const TCHAR* PackageName = TEXT("/Game/Blueprints/Interactables/Items/SM_LemonPickup");
        if (UStaticMesh* Existing = LoadObject<UStaticMesh>(nullptr,
            TEXT("/Game/Blueprints/Interactables/Items/SM_LemonPickup.SM_LemonPickup"), nullptr, LOAD_NoWarn))
        {
            return Existing;
        }

        UStaticMesh* Original = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Fab/Lemon/SM_Lemon.SM_Lemon"));
        if (!Original)
        {
            return nullptr;
        }

        // The source prop has no simple collision for the project's interaction trace.
        UStaticMesh* Mesh = DuplicateObject<UStaticMesh>(Original, CreatePackage(PackageName), TEXT("SM_LemonPickup"));
        Mesh->SetFlags(RF_Public | RF_Standalone);
        Mesh->CreateBodySetup();
        UBodySetup* Body = Mesh->GetBodySetup();
        const FBox Bounds = Mesh->GetBoundingBox();
        const FVector Size = Bounds.GetSize();
        FKBoxElem Collision(Size.X, Size.Y, Size.Z);
        Collision.Center = Bounds.GetCenter();
        Body->AggGeom.BoxElems.Add(Collision);
        Body->CollisionTraceFlag = CTF_UseSimpleAndComplex;
        Body->InvalidatePhysicsData();
        Body->CreatePhysicsMeshes();
        return Save(*Mesh) ? Mesh : nullptr;
    }

    UBlueprint* CreateBrewingItem(UClass& BaseClass, UClass& Interface, const TCHAR* Name,
        UStaticMesh* Mesh, const TCHAR* IconPath, const FString& ItemId, const FText& Label,
        const FText& PickupText, const double MaxDimension, const bool bGuardHeld)
    {
        const FString Package = FString(TEXT("/Game/Blueprints/Interactables/Items/")) + Name;
        const FString ObjectPath = Package + TEXT(".") + Name;
        UBlueprint* Blueprint = LoadObject<UBlueprint>(nullptr, *ObjectPath, nullptr, LOAD_NoWarn);
        if (Blueprint && Blueprint->ParentClass != &BaseClass)
        {
            return nullptr;
        }

        UTexture2D* Icon = LoadObject<UTexture2D>(nullptr, IconPath);
        USCS_Node* ItemMesh = nullptr;
        for (UClass* Class = &BaseClass; Class && !ItemMesh; Class = Class->GetSuperClass())
        {
            if (UBlueprint* Parent = Cast<UBlueprint>(Class->ClassGeneratedBy); Parent && Parent->SimpleConstructionScript)
            {
                ItemMesh = Parent->SimpleConstructionScript->FindSCSNode(TEXT("SM_Item"));
            }
        }
        if (!ItemMesh || !Mesh || !Icon)
        {
            return nullptr;
        }

        if (!Blueprint)
        {
            Blueprint = FKismetEditorUtilities::CreateBlueprint(&BaseClass, CreatePackage(*Package),
                FName(Name), BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
        }
        if (!Blueprint)
        {
            return nullptr;
        }

        UInheritableComponentHandler* Handler = Blueprint->GetInheritableComponentHandler(true);
        const FComponentKey Key(ItemMesh);
        UStaticMeshComponent* Template = Cast<UStaticMeshComponent>(Handler->GetOverridenComponentTemplate(Key));
        if (!Template)
        {
            Template = Cast<UStaticMeshComponent>(Handler->CreateOverridenComponentTemplate(Key));
        }
        if (!Template)
        {
            return nullptr;
        }
        Template->SetStaticMesh(Mesh);
        const double Dimension = Mesh->GetBoundingBox().GetSize().GetMax();
        if (Dimension > UE_SMALL_NUMBER)
        {
            Template->SetRelativeScale3D(FVector(MaxDimension / Dimension));
        }

        if (!WirePickupPrompt(*Blueprint, Interface, PickupText, bGuardHeld) || !Compile(*Blueprint))
        {
            return nullptr;
        }

        UObject* Defaults = Blueprint->GeneratedClass->GetDefaultObject();
        const FStructProperty* ItemData = FindFProperty<FStructProperty>(Defaults->GetClass(), TEXT("ItemData"));
        if (!ItemData)
        {
            return nullptr;
        }
        void* Data = ItemData->ContainerPtrToValuePtr<void>(Defaults);
        const FStrProperty* Id = FindFProperty<FStrProperty>(ItemData->Struct, TEXT("ItemID_3_D314A1FD40F2B48808A70C8DA92C918D"));
        const FTextProperty* ItemName = FindFProperty<FTextProperty>(ItemData->Struct, TEXT("ItemName_6_EC7AF05140622BE1B4AB5BB306EA4A7A"));
        const FObjectPropertyBase* ItemIcon = FindFProperty<FObjectPropertyBase>(ItemData->Struct, TEXT("ItemIcon_9_1B583115402CB7C1C2D3D982830C83D8"));
        const FClassProperty* ItemClass = FindFProperty<FClassProperty>(ItemData->Struct, TEXT("ItemClass_16_1648D52D4C693B04D2E8069D2EFD6496"));
        if (!Id || !ItemName || !ItemIcon || !ItemClass)
        {
            return nullptr;
        }
        Id->SetPropertyValue_InContainer(Data, ItemId);
        ItemName->SetPropertyValue_InContainer(Data, Label);
        ItemIcon->SetObjectPropertyValue_InContainer(Data, Icon);
        ItemClass->SetObjectPropertyValue_InContainer(Data, Blueprint->GeneratedClass);
        return Blueprint;
    }

    UClass* FindBottleClass()
    {
        if (UClass* Bottle = LoadClass<AActor>(nullptr,
            TEXT("/Game/Blueprints/Interactables/Items/BP_AlcoholBottle.BP_AlcoholBottle_C"), nullptr, LOAD_NoWarn))
        {
            return Bottle;
        }
        return LoadClass<AActor>(nullptr,
            TEXT("/Game/Blueprints/Interactables/Items/BP_AlchoholBottleTest.BP_AlchoholBottleTest_C"), nullptr, LOAD_NoWarn);
    }

    void ConfigureBrewing()
    {
        UBlueprint* Table = LoadObject<UBlueprint>(nullptr, TEXT("/Game/Blueprints/Interactables/BP_BarTable.BP_BarTable"));
        UBlueprint* Controller = LoadObject<UBlueprint>(nullptr,
            TEXT("/Game/FirstPerson/Blueprints/BP_FirstPersonPlayerController.BP_FirstPersonPlayerController"));
        UClass* Interface = LoadClass<UInterface>(nullptr, TEXT("/Game/Blueprints/Interface/BPI_Interactable.BPI_Interactable_C"));
        UClass* Bottle = FindBottleClass();
        UClass* Item = LoadClass<AActor>(nullptr, TEXT("/Game/Blueprints/Interactables/Items/BP_Item.BP_Item_C"));
        if (!Table || !Controller || !Interface || !Bottle || !Item)
        {
            UE_LOG(LogTemp, Error, TEXT("BREW_SETUP|Existing assets could not be loaded."));
            return;
        }

        UBlueprint* Lemon = CreateBrewingItem(*Item, *Interface, TEXT("BP_LemonIngredient"),
            GetLemonPickupMesh(), TEXT("/Game/UI/InventoryImg/Lemon.Lemon"), TEXT("Lemon"),
            NSLOCTEXT("Brewing", "Lemon", "레몬"), NSLOCTEXT("Brewing", "PickLemon", "<Bold>[E]</> 레몬 획득"), 19.0, true);
        UBlueprint* Result = CreateBrewingItem(*Bottle, *Interface, TEXT("BP_BrewedAlcohol"),
            LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Fab/TripoAI/Beer/SM_Beer.SM_Beer")),
            TEXT("/Game/UI/UI_Images/Beer.Beer"), TEXT("BrewedAlcohol"),
            NSLOCTEXT("Brewing", "LemonAlcohol", "레몬주"), NSLOCTEXT("Brewing", "PickLemonAlcohol", "<Bold>[E]</> 레몬주 획득"), 24.0, true);
        if (!Lemon || !Result || !WireStation(*Table, *Interface) || !Compile(*Table)
            || !WireMatchEnd(*Controller) || !Compile(*Controller))
        {
            UE_LOG(LogTemp, Error, TEXT("BREW_SETUP|Could not build the crafting adapters or result item."));
            return;
        }
        ABrewingStation* Defaults = CastChecked<ABrewingStation>(Table->GeneratedClass->GetDefaultObject());
        Defaults->SetReplicates(true);
        const FArrayProperty* RecipeProperty = FindFProperty<FArrayProperty>(Defaults->GetClass(), TEXT("Recipes"));
        TArray<FBrewingRecipe>* Recipes = RecipeProperty ? RecipeProperty->ContainerPtrToValuePtr<TArray<FBrewingRecipe>>(Defaults) : nullptr;
        if (!Recipes)
        {
            return;
        }
        FBrewingIngredient LemonIngredient;
        LemonIngredient.ItemClass = Lemon->GeneratedClass;
        LemonIngredient.ItemId = TEXT("Lemon");
        FBrewingIngredient BottleIngredient;
        BottleIngredient.ItemClass = Bottle;
        const int32 ExistingRecipe = Recipes->IndexOfByPredicate([Result](const FBrewingRecipe& Recipe)
        {
            return Recipe.ResultClass == Result->GeneratedClass;
        });
        FBrewingRecipe& DefaultRecipe = ExistingRecipe == INDEX_NONE
            ? Recipes->AddDefaulted_GetRef()
            : (*Recipes)[ExistingRecipe];
        DefaultRecipe.Ingredients = { LemonIngredient, BottleIngredient };
        DefaultRecipe.ResultClass = Result->GeneratedClass;

        UObject* ControllerDefaults = Controller->GeneratedClass->GetDefaultObject();
        const FStructProperty* ScreenProperty = FindFProperty<FStructProperty>(ControllerDefaults->GetClass(), TEXT("BrewingScreens"));
        FBrewingScreenClasses* Screens = ScreenProperty ? ScreenProperty->ContainerPtrToValuePtr<FBrewingScreenClasses>(ControllerDefaults) : nullptr;
        if (!Screens)
        {
            return;
        }
        if (!Screens->Craft)
        {
            Screens->Craft = LoadClass<UUserWidget>(nullptr, TEXT("/Game/UI/WBP_Craft.WBP_Craft_C"));
        }
        if (!Screens->Result)
        {
            Screens->Result = LoadClass<UUserWidget>(nullptr, TEXT("/Game/UI/WBP_CraftResult.WBP_CraftResult_C"));
        }
        if (!Screens->InventorySlot)
        {
            Screens->InventorySlot = LoadClass<UUserWidget>(nullptr, TEXT("/Game/UI/WBP_Slot.WBP_Slot_C"));
        }
        if (!Screens->Craft || !Screens->Result || !Screens->InventorySlot)
        {
            UE_LOG(LogTemp, Error, TEXT("BREW_SETUP|Existing manufacturing widgets could not be loaded."));
            return;
        }

        const bool bSaved = Save(*Lemon) && Save(*Result) && Save(*Table) && Save(*Controller);
        UE_LOG(LogTemp, Display, TEXT("BREW_SETUP|Saved=%d"), bSaved);
    }

    FAutoConsoleCommand ConfigureCommand(TEXT("Drunken.ConfigureBrewing"),
        TEXT("Wire the bar table to BPI_Interactable and configure the default brewing recipe."),
        FConsoleCommandDelegate::CreateStatic(&ConfigureBrewing));

    void PlacePrototypeLemon()
    {
        UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
        if (!World || World->GetOutermost()->GetName() != TEXT("/Game/Level/Drunken_prototype_stage"))
        {
            UE_LOG(LogTemp, Error, TEXT("BREW_SETUP|Open Drunken_prototype_stage to place its ingredient pickup."));
            return;
        }
        UClass* LemonClass = LoadClass<AActor>(nullptr,
            TEXT("/Game/Blueprints/Interactables/Items/BP_LemonIngredient.BP_LemonIngredient_C"));
        UClass* BottleClass = FindBottleClass();
        if (!LemonClass || !BottleClass || TActorIterator<AActor>(World, LemonClass))
        {
            return;
        }
        TActorIterator<AActor> Bottle(World, BottleClass);
        if (!Bottle)
        {
            UE_LOG(LogTemp, Error, TEXT("BREW_SETUP|Prototype bottle pickup was not loaded."));
            return;
        }

        FActorSpawnParameters Spawn;
        Spawn.ObjectFlags |= RF_Transactional;
        Spawn.OverrideLevel = World->PersistentLevel;
        Spawn.bCreateActorPackage = true;
        Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        const FVector Position = Bottle->GetActorLocation() + FVector(-26.0, 22.0, 0.0);
        AActor* Lemon = World->SpawnActor<AActor>(LemonClass, Position, FRotator::ZeroRotator, Spawn);
        if (Lemon)
        {
            FVector Center;
            FVector Extent;
            Lemon->GetActorBounds(false, Center, Extent);
            Lemon->AddActorWorldOffset(Position - FVector(Center.X, Center.Y, Center.Z - Extent.Z));
            Lemon->SetActorLabel(TEXT("BP_LemonIngredient"));
            Lemon->SetIsSpatiallyLoaded(false);
            Lemon->MarkPackageDirty();
            UE_LOG(LogTemp, Display, TEXT("BREW_SETUP|Prototype lemon placed at %s"), *Lemon->GetActorLocation().ToString());
        }
    }

    FAutoConsoleCommand PlacementCommand(TEXT("Drunken.PlacePrototypeLemon"),
        TEXT("Place the lemon pickup beside the existing bottle in Drunken_prototype_stage."),
        FConsoleCommandDelegate::CreateStatic(&PlacePrototypeLemon));
}

#endif
