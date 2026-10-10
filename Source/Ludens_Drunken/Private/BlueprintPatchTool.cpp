#if WITH_EDITOR

#include "CoreMinimal.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "HAL/IConsoleManager.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/TextBlock.h"
#include "K2Node_CallFunction.h"
#include "K2Node_CustomEvent.h"
#include "K2Node_DynamicCast.h"
#include "K2Node_Event.h"
#include "K2Node_ExecutionSequence.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_FunctionResult.h"
#include "K2Node_IfThenElse.h"
#include "K2Node_MacroInstance.h"
#include "K2Node_Variable.h"
#include "K2Node_VariableGet.h"
#include "K2Node_VariableSet.h"
#include "K2Node_InputKey.h"
#include "GameFramework/Character.h"
#include "GameFramework/Controller.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetMathLibrary.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "UObject/SavePackage.h"
#include "WidgetBlueprint.h"

namespace DrunkenBlueprintPatchTool
{
static FString PinDirectionName(const EEdGraphPinDirection Direction)
{
	return Direction == EGPD_Input ? TEXT("IN") : TEXT("OUT");
}

static FString SafeObjectPath(const UObject* Object)
{
	return Object ? Object->GetPathName() : TEXT("None");
}

static void DumpBlueprint(const TCHAR* AssetPath, FString& Output)
{
	UBlueprint* Blueprint = LoadObject<UBlueprint>(nullptr, AssetPath);
	if (!Blueprint)
	{
		Output += FString::Printf(TEXT("ASSET %s LOAD_FAILED\n"), AssetPath);
		return;
	}

	Output += FString::Printf(TEXT("\nASSET %s\nPARENT %s\nGENERATED %s\n"),
		AssetPath,
		*SafeObjectPath(Blueprint->ParentClass),
		*SafeObjectPath(Blueprint->GeneratedClass));

	Output += TEXT("VARIABLES\n");
	for (const FBPVariableDescription& Variable : Blueprint->NewVariables)
	{
		Output += FString::Printf(TEXT("  %s category=%s sub=%s object=%s flags=%llu repnotify=%s\n"),
			*Variable.VarName.ToString(),
			*Variable.VarType.PinCategory.ToString(),
			*Variable.VarType.PinSubCategory.ToString(),
			*SafeObjectPath(Variable.VarType.PinSubCategoryObject.Get()),
			static_cast<unsigned long long>(Variable.PropertyFlags),
			*Variable.RepNotifyFunc.ToString());
		Output += FString::Printf(TEXT("    DEFAULT %s\n"), *Variable.DefaultValue);
	}

	TArray<UEdGraph*> Graphs;
	Blueprint->GetAllGraphs(Graphs);
	for (UEdGraph* Graph : Graphs)
	{
		if (!Graph)
		{
			continue;
		}
		Output += FString::Printf(TEXT("GRAPH %s class=%s nodes=%d\n"),
			*Graph->GetName(), *Graph->GetClass()->GetName(), Graph->Nodes.Num());

		for (UEdGraphNode* Node : Graph->Nodes)
		{
			if (!Node)
			{
				continue;
			}

			FString Detail;
			if (const UK2Node_CallFunction* Call = Cast<UK2Node_CallFunction>(Node))
			{
				Detail = FString::Printf(TEXT(" function=%s owner=%s"),
					*Call->FunctionReference.GetMemberName().ToString(),
					*SafeObjectPath(Call->FunctionReference.GetMemberParentClass()));
			}
			else if (const UK2Node_CustomEvent* CustomEvent = Cast<UK2Node_CustomEvent>(Node))
			{
				Detail = FString::Printf(TEXT(" custom=%s flags=%u"),
					*CustomEvent->CustomFunctionName.ToString(), CustomEvent->FunctionFlags);
			}
			else if (const UK2Node_Event* Event = Cast<UK2Node_Event>(Node))
			{
				Detail = FString::Printf(TEXT(" event=%s owner=%s"),
					*Event->EventReference.GetMemberName().ToString(),
					*SafeObjectPath(Event->EventReference.GetMemberParentClass()));
			}
			else if (const UK2Node_Variable* Variable = Cast<UK2Node_Variable>(Node))
			{
				Detail = FString::Printf(TEXT(" variable=%s owner=%s"),
					*Variable->VariableReference.GetMemberName().ToString(),
					*SafeObjectPath(Variable->VariableReference.GetMemberParentClass()));
			}
			else if (const UK2Node_InputKey* InputKey = Cast<UK2Node_InputKey>(Node))
			{
				Detail = FString::Printf(TEXT(" key=%s"), *InputKey->InputKey.GetFName().ToString());
			}

			Output += FString::Printf(TEXT("  NODE %s %s pos=(%d,%d) title=%s%s\n"),
				*Node->GetClass()->GetName(),
				*Node->GetName(),
				Node->NodePosX,
				Node->NodePosY,
				*Node->GetNodeTitle(ENodeTitleType::ListView).ToString().Replace(TEXT("\n"), TEXT(" ")),
				*Detail);

			for (const UEdGraphPin* Pin : Node->Pins)
			{
				if (!Pin)
				{
					continue;
				}
				FString Links;
				for (const UEdGraphPin* Linked : Pin->LinkedTo)
				{
					if (Linked && Linked->GetOwningNode())
					{
						if (!Links.IsEmpty())
						{
							Links += TEXT(",");
						}
						Links += FString::Printf(TEXT("%s.%s"),
							*Linked->GetOwningNode()->GetName(), *Linked->PinName.ToString());
					}
				}
				Output += FString::Printf(TEXT("    PIN %s %s cat=%s sub=%s object=%s default=%s\n"),
					*PinDirectionName(Pin->Direction),
					*Pin->PinName.ToString(),
					*Pin->PinType.PinCategory.ToString(),
					*Pin->PinType.PinSubCategory.ToString(),
					*SafeObjectPath(Pin->PinType.PinSubCategoryObject.Get()),
					*Pin->DefaultValue.Replace(TEXT("\n"), TEXT("\\n")));
				Output += FString::Printf(TEXT("      LINKS %s\n"), *Links);
			}
		}
	}
}

static void DumpBlueprints()
{
	const TCHAR* Assets[] = {
		TEXT("/Game/FirstPerson/Blueprints/BP_FirstPersonPlayerController.BP_FirstPersonPlayerController"),
		TEXT("/Game/FirstPerson/Blueprints/BP_FirstPersonCharacter.BP_FirstPersonCharacter"),
		TEXT("/Game/FirstPerson/Blueprints/BP_BlockerCharacter.BP_BlockerCharacter"),
		TEXT("/Game/FirstPerson/Blueprints/BP_DrinkerCharacter.BP_DrinkerCharacter"),
		TEXT("/Game/HouseWork/BP_HouseworkBase.BP_HouseworkBase"),
		TEXT("/Game/HouseWork/BP_Washdish.BP_Washdish"),
		TEXT("/Game/HouseWork/Laundry/BP_Laundry.BP_Laundry"),
		TEXT("/Game/HouseWork/WBP_BlockerSpeed.WBP_BlockerSpeed"),
		TEXT("/Game/UI/WBP_interact.WBP_interact")
	};

	FString Output;
	for (const TCHAR* Asset : Assets)
	{
		DumpBlueprint(Asset, Output);
	}

	const FString OutputPath = TEXT("C:/Users/USER/Documents/New project/BlueprintDump.txt");
	FFileHelper::SaveStringToFile(Output, *OutputPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	UE_LOG(LogTemp, Display, TEXT("Drunken blueprint dump written to %s"), *OutputPath);
}

static UEdGraph* FindGraph(UBlueprint* Blueprint, const FName GraphName)
{
	if (!Blueprint)
	{
		return nullptr;
	}
	TArray<UEdGraph*> Graphs;
	Blueprint->GetAllGraphs(Graphs);
	for (UEdGraph* Graph : Graphs)
	{
		if (Graph && Graph->GetFName() == GraphName)
		{
			return Graph;
		}
	}
	return nullptr;
}

static UEdGraphNode* FindNodeByName(UEdGraph* Graph, const FName NodeName)
{
	if (!Graph)
	{
		return nullptr;
	}
	for (UEdGraphNode* Node : Graph->Nodes)
	{
		if (Node && Node->GetFName() == NodeName)
		{
			return Node;
		}
	}
	return nullptr;
}

static UK2Node_CallFunction* SpawnCall(UEdGraph& Graph, UFunction* Function, int32 X, int32 Y)
{
	if (!Function)
	{
		return nullptr;
	}
	FGraphNodeCreator<UK2Node_CallFunction> Creator(Graph);
	UK2Node_CallFunction* Node = Creator.CreateNode(false);
	Node->FunctionReference.SetFromField<UFunction>(Function, false);
	Node->NodePosX = X;
	Node->NodePosY = Y;
	Creator.Finalize();
	return Node;
}

static UK2Node_DynamicCast* SpawnCast(UEdGraph& Graph, UClass* TargetClass, int32 X, int32 Y)
{
	if (!TargetClass)
	{
		return nullptr;
	}
	FGraphNodeCreator<UK2Node_DynamicCast> Creator(Graph);
	UK2Node_DynamicCast* Node = Creator.CreateNode(false);
	Node->TargetType = TargetClass;
	Node->NodePosX = X;
	Node->NodePosY = Y;
	Creator.Finalize();
	return Node;
}

static UK2Node_ExecutionSequence* SpawnSequence(UEdGraph& Graph, int32 X, int32 Y)
{
	FGraphNodeCreator<UK2Node_ExecutionSequence> Creator(Graph);
	UK2Node_ExecutionSequence* Node = Creator.CreateNode(false);
	Node->NodePosX = X;
	Node->NodePosY = Y;
	Creator.Finalize();
	return Node;
}

static UK2Node_VariableSet* SpawnExternalVariableSet(UEdGraph& Graph, FProperty* Property, int32 X, int32 Y)
{
	if (!Property)
	{
		return nullptr;
	}
	FGraphNodeCreator<UK2Node_VariableSet> Creator(Graph);
	UK2Node_VariableSet* Node = Creator.CreateNode(false);
	Node->VariableReference.SetFromField<FProperty>(Property, false);
	Node->NodePosX = X;
	Node->NodePosY = Y;
	Creator.Finalize();
	return Node;
}

static UK2Node_VariableGet* SpawnExternalVariableGet(UEdGraph& Graph, FProperty* Property, int32 X, int32 Y)
{
	if (!Property)
	{
		return nullptr;
	}
	FGraphNodeCreator<UK2Node_VariableGet> Creator(Graph);
	UK2Node_VariableGet* Node = Creator.CreateNode(false);
	Node->VariableReference.SetFromField<FProperty>(Property, false);
	Node->NodePosX = X;
	Node->NodePosY = Y;
	Creator.Finalize();
	return Node;
}

static UK2Node_VariableGet* SpawnMemberVariableGet(UEdGraph& Graph, const FName VariableName, int32 X, int32 Y)
{
	FGraphNodeCreator<UK2Node_VariableGet> Creator(Graph);
	UK2Node_VariableGet* Node = Creator.CreateNode(false);
	Node->VariableReference.SetSelfMember(VariableName);
	Node->NodePosX = X;
	Node->NodePosY = Y;
	Creator.Finalize();
	return Node;
}

static UK2Node_VariableSet* SpawnMemberVariableSet(UEdGraph& Graph, const FName VariableName, int32 X, int32 Y)
{
	FGraphNodeCreator<UK2Node_VariableSet> Creator(Graph);
	UK2Node_VariableSet* Node = Creator.CreateNode(false);
	Node->VariableReference.SetSelfMember(VariableName);
	Node->NodePosX = X;
	Node->NodePosY = Y;
	Creator.Finalize();
	return Node;
}

static UK2Node_IfThenElse* SpawnBranch(UEdGraph& Graph, int32 X, int32 Y)
{
	FGraphNodeCreator<UK2Node_IfThenElse> Creator(Graph);
	UK2Node_IfThenElse* Node = Creator.CreateNode(false);
	Node->NodePosX = X;
	Node->NodePosY = Y;
	Creator.Finalize();
	return Node;
}

static bool Connect(const UEdGraphSchema_K2* Schema, UEdGraphPin* A, UEdGraphPin* B)
{
	return Schema && A && B && Schema->TryCreateConnection(A, B);
}

static bool DirectConnect(UEdGraphPin* A, UEdGraphPin* B)
{
	if (!A || !B)
	{
		return false;
	}
	A->MakeLinkTo(B);
	return true;
}

template <typename NodeType>
static NodeType* FindNodeAt(UEdGraph* Graph, int32 X, int32 Y)
{
	if (!Graph)
	{
		return nullptr;
	}
	for (UEdGraphNode* Node : Graph->Nodes)
	{
		if (Node && Node->NodePosX == X && Node->NodePosY == Y)
		{
			if (NodeType* Typed = Cast<NodeType>(Node))
			{
				return Typed;
			}
		}
	}
	return nullptr;
}

static void SaveBlueprint(UBlueprint* Blueprint)
{
	if (!Blueprint)
	{
		return;
	}
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
	FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::SkipSave);

	UPackage* Package = Blueprint->GetOutermost();
	const FString Filename = FPackageName::LongPackageNameToFilename(
		Package->GetName(), FPackageName::GetAssetPackageExtension());
	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	SaveArgs.SaveFlags = SAVE_NoError;
	UPackage::SavePackage(Package, Blueprint, *Filename, SaveArgs);
}

static UWidgetBlueprint* CreateOrLoadSabotagePromptWidget()
{
	static const TCHAR* WidgetObjectPath =
		TEXT("/Game/HouseWork/WBP_SabotagePrompt.WBP_SabotagePrompt");
	if (UWidgetBlueprint* Existing = LoadObject<UWidgetBlueprint>(nullptr, WidgetObjectPath))
	{
		return Existing;
	}

	UPackage* Package = CreatePackage(TEXT("/Game/HouseWork/WBP_SabotagePrompt"));
	if (!Package)
	{
		return nullptr;
	}

	UWidgetBlueprint* WidgetBlueprint = Cast<UWidgetBlueprint>(FKismetEditorUtilities::CreateBlueprint(
		UUserWidget::StaticClass(), Package, TEXT("WBP_SabotagePrompt"), BPTYPE_Normal,
		UWidgetBlueprint::StaticClass(), UWidgetBlueprintGeneratedClass::StaticClass(),
		TEXT("DrunkenDedicatedSabotagePrompt")));
	if (!WidgetBlueprint || !WidgetBlueprint->WidgetTree)
	{
		return nullptr;
	}

	UCanvasPanel* RootCanvas = WidgetBlueprint->WidgetTree->ConstructWidget<UCanvasPanel>(
		UCanvasPanel::StaticClass(), TEXT("RootCanvas"));
	UBorder* PromptBorder = WidgetBlueprint->WidgetTree->ConstructWidget<UBorder>(
		UBorder::StaticClass(), TEXT("PromptBorder"));
	UTextBlock* PromptText = WidgetBlueprint->WidgetTree->ConstructWidget<UTextBlock>(
		UTextBlock::StaticClass(), TEXT("TXT_SabotagePrompt"));
	if (!RootCanvas || !PromptBorder || !PromptText)
	{
		return nullptr;
	}

	WidgetBlueprint->WidgetTree->RootWidget = RootCanvas;
	UCanvasPanelSlot* BorderSlot = RootCanvas->AddChildToCanvas(PromptBorder);
	BorderSlot->SetAnchors(FAnchors(0.5f, 0.78f));
	BorderSlot->SetAlignment(FVector2D(0.5f, 0.5f));
	BorderSlot->SetPosition(FVector2D::ZeroVector);
	BorderSlot->SetSize(FVector2D(650.0f, 94.0f));
	PromptBorder->SetPadding(FMargin(20.0f, 12.0f));
	PromptBorder->SetBrushColor(FLinearColor(0.025f, 0.025f, 0.025f, 0.92f));
	PromptBorder->SetHorizontalAlignment(HAlign_Center);
	PromptBorder->SetVerticalAlignment(VAlign_Center);
	PromptBorder->SetContent(PromptText);

	PromptText->SetText(FText::FromString(TEXT("F 키를 2초간 꾹 눌러 집안일 망치기")));
	PromptText->SetJustification(ETextJustify::Center);
	PromptText->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.46f, 0.12f, 1.0f)));
	FSlateFontInfo Font = PromptText->GetFont();
	Font.Size = 24;
	PromptText->SetFont(Font);

	SaveBlueprint(WidgetBlueprint);
	return WidgetBlueprint;
}

static UEdGraphNode* DuplicateCreateWidgetNode(
	UEdGraph& Graph, UEdGraphNode* TemplateNode, UClass* WidgetClass, int32 X, int32 Y)
{
	if (!TemplateNode || !WidgetClass)
	{
		return nullptr;
	}
	UEdGraphNode* Node = DuplicateObject<UEdGraphNode>(TemplateNode, &Graph);
	if (!Node)
	{
		return nullptr;
	}
	Node->CreateNewGuid();
	Node->NodePosX = X;
	Node->NodePosY = Y;
	Node->BreakAllNodeLinks();
	Graph.AddNode(Node, true, false);
	if (UEdGraphPin* ClassPin = Node->FindPin(TEXT("Class")))
	{
		const UEdGraphSchema_K2* Schema = CastChecked<UEdGraphSchema_K2>(Graph.GetSchema());
		Schema->TrySetDefaultObject(*ClassPin, WidgetClass);
		Node->PinDefaultValueChanged(ClassPin);
	}
	return Node;
}

static UEdGraphPin* AddAndGetLastSequencePin(UK2Node_ExecutionSequence* Sequence)
{
	if (!Sequence)
	{
		return nullptr;
	}
	Sequence->AddInputPin();
	UEdGraphPin* LastOutput = nullptr;
	for (UEdGraphPin* Pin : Sequence->Pins)
	{
		if (Pin && Pin->Direction == EGPD_Output &&
			Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Exec)
		{
			LastOutput = Pin;
		}
	}
	return LastOutput;
}

static bool PatchDedicatedSabotagePrompt(
	UBlueprint* ControllerBlueprint,
	UBlueprint* DrinkerBlueprint,
	UBlueprint* HouseworkBlueprint,
	UWidgetBlueprint* PromptWidgetBlueprint)
{
	if (!ControllerBlueprint || !DrinkerBlueprint || !HouseworkBlueprint ||
		!PromptWidgetBlueprint || !PromptWidgetBlueprint->GeneratedClass)
	{
		return false;
	}

	static const FName PromptVariableName(TEXT("SabotagePromptWidget"));
	bool bHasVariable = false;
	for (const FBPVariableDescription& Variable : ControllerBlueprint->NewVariables)
	{
		bHasVariable |= Variable.VarName == PromptVariableName;
	}
	if (!bHasVariable)
	{
		FEdGraphPinType PromptType;
		PromptType.PinCategory = UEdGraphSchema_K2::PC_Object;
		PromptType.PinSubCategoryObject = PromptWidgetBlueprint->GeneratedClass;
		if (!FBlueprintEditorUtils::AddMemberVariable(ControllerBlueprint, PromptVariableName, PromptType))
		{
			UE_LOG(LogTemp, Error, TEXT("Could not add SabotagePromptWidget variable."));
			return false;
		}
	}

	UEdGraph* EventGraph = FindGraph(ControllerBlueprint, TEXT("EventGraph"));
	UEdGraph* ShowGraph = FindGraph(ControllerBlueprint, TEXT("ShowInteractUI"));
	UEdGraph* HideGraph = FindGraph(ControllerBlueprint, TEXT("HideInteractUI"));
	if (!EventGraph || !ShowGraph || !HideGraph)
	{
		return false;
	}

	// Create and cache the dedicated prompt once, inside the existing local-player BeginPlay path.
	auto* LocalSequence = Cast<UK2Node_ExecutionSequence>(FindNodeByName(EventGraph, TEXT("K2Node_ExecutionSequence_1")));
	UEdGraphNode* ExistingCreateWidget = FindNodeByName(EventGraph, TEXT("K2Node_CreateWidget_1"));
	if (!LocalSequence || !ExistingCreateWidget)
	{
		return false;
	}
	UEdGraphPin* NewLocalThen = AddAndGetLastSequencePin(LocalSequence);
	UEdGraphNode* CreatePrompt = DuplicateCreateWidgetNode(
		*EventGraph, ExistingCreateWidget, PromptWidgetBlueprint->GeneratedClass, 1168, 1904);
	UK2Node_VariableSet* SetPrompt = SpawnMemberVariableSet(*EventGraph, PromptVariableName, 1512, 1904);
	UK2Node_CallFunction* AddPrompt = SpawnCall(*EventGraph,
		UUserWidget::StaticClass()->FindFunctionByName(TEXT("AddToViewport")), 1792, 1904);
	UK2Node_CallFunction* HidePromptAtStart = SpawnCall(*EventGraph,
		UWidget::StaticClass()->FindFunctionByName(TEXT("SetVisibility")), 2048, 1904);
	if (!NewLocalThen || !CreatePrompt || !SetPrompt || !AddPrompt || !HidePromptAtStart)
	{
		return false;
	}
	const UEdGraphSchema_K2* Schema = CastChecked<UEdGraphSchema_K2>(EventGraph->GetSchema());
	Schema->TrySetDefaultValue(*HidePromptAtStart->FindPinChecked(TEXT("InVisibility")), TEXT("Hidden"));
	Connect(Schema, NewLocalThen, CreatePrompt->FindPinChecked(UEdGraphSchema_K2::PN_Execute));
	Connect(Schema, CreatePrompt->FindPinChecked(UEdGraphSchema_K2::PN_Then), SetPrompt->GetExecPin());
	Connect(Schema, CreatePrompt->FindPinChecked(TEXT("ReturnValue")), SetPrompt->FindPinChecked(PromptVariableName));
	Connect(Schema, SetPrompt->GetThenPin(), AddPrompt->GetExecPin());
	Connect(Schema, SetPrompt->GetValuePin(), AddPrompt->FindPinChecked(UEdGraphSchema_K2::PN_Self));
	Connect(Schema, AddPrompt->GetThenPin(), HidePromptAtStart->GetExecPin());
	Connect(Schema, SetPrompt->GetValuePin(), HidePromptAtStart->FindPinChecked(UEdGraphSchema_K2::PN_Self));

	// Blocker keeps the current E widget. Drinker always hides E and only sees F for
	// a completed BP_HouseworkBase actor.
	Schema = CastChecked<UEdGraphSchema_K2>(ShowGraph->GetSchema());
	auto* ShowEntry = Cast<UK2Node_FunctionEntry>(FindNodeByName(ShowGraph, TEXT("K2Node_FunctionEntry_0")));
	auto* ExistingShowE = Cast<UK2Node_CallFunction>(FindNodeByName(ShowGraph, TEXT("K2Node_CallFunction_0")));
	auto* ExistingInteractWidget = Cast<UK2Node_VariableGet>(FindNodeByName(ShowGraph, TEXT("K2Node_VariableGet_0")));
	if (!ShowEntry || !ExistingShowE || !ExistingInteractWidget)
	{
		return false;
	}
	ShowEntry->FindPinChecked(UEdGraphSchema_K2::PN_Then)->BreakAllPinLinks();
	UK2Node_CallFunction* GetPawn = SpawnCall(*ShowGraph,
		AController::StaticClass()->FindFunctionByName(TEXT("K2_GetPawn")), 208, -320);
	UK2Node_DynamicCast* CastDrinker = SpawnCast(*ShowGraph, DrinkerBlueprint->GeneratedClass, 400, -176);
	UK2Node_VariableGet* PromptGetForBlocker = SpawnMemberVariableGet(*ShowGraph, PromptVariableName, 592, 352);
	UK2Node_CallFunction* HidePromptForBlocker = SpawnCall(*ShowGraph,
		UWidget::StaticClass()->FindFunctionByName(TEXT("SetVisibility")), 656, -64);
	UK2Node_CallFunction* HideGenericE = SpawnCall(*ShowGraph,
		UWidget::StaticClass()->FindFunctionByName(TEXT("SetVisibility")), 656, -400);
	UK2Node_DynamicCast* CastHousework = SpawnCast(*ShowGraph, HouseworkBlueprint->GeneratedClass, 944, -400);
	FProperty* CompletedProperty = FindFProperty<FProperty>(HouseworkBlueprint->GeneratedClass, TEXT("Completed"));
	UK2Node_VariableGet* GetCompleted = SpawnExternalVariableGet(*ShowGraph, CompletedProperty, 1184, -160);
	UK2Node_IfThenElse* CompletedBranch = SpawnBranch(*ShowGraph, 1232, -400);
	UK2Node_VariableGet* PromptGetForDrinker = SpawnMemberVariableGet(*ShowGraph, PromptVariableName, 1424, -144);
	UK2Node_CallFunction* ShowFPrompt = SpawnCall(*ShowGraph,
		UWidget::StaticClass()->FindFunctionByName(TEXT("SetVisibility")), 1536, -448);
	UK2Node_CallFunction* HideFPrompt = SpawnCall(*ShowGraph,
		UWidget::StaticClass()->FindFunctionByName(TEXT("SetVisibility")), 1536, -288);
	if (!GetPawn || !CastDrinker || !PromptGetForBlocker || !HidePromptForBlocker ||
		!HideGenericE || !CastHousework || !GetCompleted || !CompletedBranch ||
		!PromptGetForDrinker || !ShowFPrompt || !HideFPrompt)
	{
		return false;
	}
	Schema->TrySetDefaultValue(*HidePromptForBlocker->FindPinChecked(TEXT("InVisibility")), TEXT("Hidden"));
	Schema->TrySetDefaultValue(*HideGenericE->FindPinChecked(TEXT("InVisibility")), TEXT("Hidden"));
	Schema->TrySetDefaultValue(*ShowFPrompt->FindPinChecked(TEXT("InVisibility")), TEXT("Visible"));
	Schema->TrySetDefaultValue(*HideFPrompt->FindPinChecked(TEXT("InVisibility")), TEXT("Hidden"));
	Connect(Schema, ShowEntry->FindPinChecked(UEdGraphSchema_K2::PN_Then), CastDrinker->GetExecPin());
	Connect(Schema, GetPawn->GetReturnValuePin(), CastDrinker->GetCastSourcePin());
	Connect(Schema, CastDrinker->GetInvalidCastPin(), HidePromptForBlocker->GetExecPin());
	Connect(Schema, PromptGetForBlocker->GetValuePin(), HidePromptForBlocker->FindPinChecked(UEdGraphSchema_K2::PN_Self));
	Connect(Schema, HidePromptForBlocker->GetThenPin(), ExistingShowE->GetExecPin());
	Connect(Schema, CastDrinker->GetValidCastPin(), HideGenericE->GetExecPin());
	Connect(Schema, ExistingInteractWidget->GetValuePin(), HideGenericE->FindPinChecked(UEdGraphSchema_K2::PN_Self));
	Connect(Schema, HideGenericE->GetThenPin(), CastHousework->GetExecPin());
	Connect(Schema, ShowEntry->FindPinChecked(TEXT("InteractActor")), CastHousework->GetCastSourcePin());
	Connect(Schema, CastHousework->GetValidCastPin(), CompletedBranch->GetExecPin());
	Connect(Schema, CastHousework->GetInvalidCastPin(), HideFPrompt->GetExecPin());
	Connect(Schema, CastHousework->GetCastResultPin(), GetCompleted->FindPinChecked(UEdGraphSchema_K2::PN_Self));
	Connect(Schema, GetCompleted->GetValuePin(), CompletedBranch->GetConditionPin());
	Connect(Schema, CompletedBranch->GetThenPin(), ShowFPrompt->GetExecPin());
	Connect(Schema, CompletedBranch->GetElsePin(), HideFPrompt->GetExecPin());
	Connect(Schema, PromptGetForDrinker->GetValuePin(), ShowFPrompt->FindPinChecked(UEdGraphSchema_K2::PN_Self));
	Connect(Schema, PromptGetForDrinker->GetValuePin(), HideFPrompt->FindPinChecked(UEdGraphSchema_K2::PN_Self));

	// Leaving the trace target clears both widget variants.
	Schema = CastChecked<UEdGraphSchema_K2>(HideGraph->GetSchema());
	auto* ExistingHideE = Cast<UK2Node_CallFunction>(FindNodeByName(HideGraph, TEXT("K2Node_CallFunction_0")));
	UK2Node_VariableGet* PromptGetForHide = SpawnMemberVariableGet(*HideGraph, PromptVariableName, 384, 144);
	UK2Node_CallFunction* HidePrompt = SpawnCall(*HideGraph,
		UWidget::StaticClass()->FindFunctionByName(TEXT("SetVisibility")), 544, -16);
	if (!ExistingHideE || !PromptGetForHide || !HidePrompt)
	{
		return false;
	}
	Schema->TrySetDefaultValue(*HidePrompt->FindPinChecked(TEXT("InVisibility")), TEXT("Hidden"));
	Connect(Schema, ExistingHideE->GetThenPin(), HidePrompt->GetExecPin());
	Connect(Schema, PromptGetForHide->GetValuePin(), HidePrompt->FindPinChecked(UEdGraphSchema_K2::PN_Self));
	return true;
}

static void ApplyDedicatedSabotagePrompt()
{
	UWidgetBlueprint* PromptWidget = CreateOrLoadSabotagePromptWidget();
	UBlueprint* Controller = LoadObject<UBlueprint>(nullptr,
		TEXT("/Game/FirstPerson/Blueprints/BP_FirstPersonPlayerController.BP_FirstPersonPlayerController"));
	UBlueprint* Drinker = LoadObject<UBlueprint>(nullptr,
		TEXT("/Game/FirstPerson/Blueprints/BP_DrinkerCharacter.BP_DrinkerCharacter"));
	UBlueprint* Housework = LoadObject<UBlueprint>(nullptr,
		TEXT("/Game/HouseWork/BP_HouseworkBase.BP_HouseworkBase"));
	if (!PromptWidget || !Controller || !Drinker || !Housework)
	{
		UE_LOG(LogTemp, Error, TEXT("Dedicated sabotage prompt prerequisites could not be loaded."));
		return;
	}

	FKismetEditorUtilities::CompileBlueprint(PromptWidget, EBlueprintCompileOptions::SkipSave);
	const bool bChanged = PatchDedicatedSabotagePrompt(Controller, Drinker, Housework, PromptWidget);
	if (bChanged)
	{
		SaveBlueprint(Controller);
		SaveBlueprint(PromptWidget);
	}
	UE_LOG(LogTemp, Display, TEXT("Dedicated sabotage prompt patch complete: %s"),
		bChanged ? TEXT("changed") : TEXT("failed"));
}

static bool PatchServerBlockerLookup(UBlueprint* ControllerBlueprint, UBlueprint* BlockerBlueprint)
{
	UEdGraph* Graph = FindGraph(ControllerBlueprint, TEXT("EventGraph"));
	auto* OldGetPlayerPawn = Cast<UK2Node_CallFunction>(FindNodeByName(Graph, TEXT("K2Node_CallFunction_24")));
	auto* BlockerCast = Cast<UK2Node_DynamicCast>(FindNodeByName(Graph, TEXT("K2Node_DynamicCast_2")));
	auto* AuthorityMacro = Cast<UK2Node_MacroInstance>(FindNodeByName(Graph, TEXT("K2Node_MacroInstance_5")));
	if (!Graph || !OldGetPlayerPawn || !BlockerCast || !AuthorityMacro ||
		OldGetPlayerPawn->FunctionReference.GetMemberName() != TEXT("GetPlayerPawn"))
	{
		UE_LOG(LogTemp, Warning, TEXT("Server blocker lookup was already patched or its expected nodes were not found."));
		return false;
	}

	const UEdGraphSchema_K2* Schema = CastChecked<UEdGraphSchema_K2>(Graph->GetSchema());
	UK2Node_CallFunction* GetBlocker = SpawnCall(*Graph,
		UGameplayStatics::StaticClass()->FindFunctionByName(TEXT("GetActorOfClass")), 112, 3984);
	if (!GetBlocker)
	{
		return false;
	}

	Schema->TrySetDefaultObject(*GetBlocker->FindPinChecked(TEXT("ActorClass")), BlockerBlueprint->GeneratedClass);
	AuthorityMacro->FindPinChecked(TEXT("Authority"))->BreakAllPinLinks();
	BlockerCast->GetExecPin()->BreakAllPinLinks();
	BlockerCast->GetCastSourcePin()->BreakAllPinLinks();

	Connect(Schema, AuthorityMacro->FindPinChecked(TEXT("Authority")), GetBlocker->GetExecPin());
	Connect(Schema, GetBlocker->GetThenPin(), BlockerCast->GetExecPin());
	Connect(Schema, GetBlocker->GetReturnValuePin(), BlockerCast->GetCastSourcePin());
	Graph->RemoveNode(OldGetPlayerPawn);
	return true;
}

static bool PatchClientBlockerMovement(UBlueprint* ControllerBlueprint, UBlueprint* BlockerBlueprint)
{
	UEdGraph* Graph = FindGraph(ControllerBlueprint, TEXT("EventGraph"));
	auto* CacheSpeed = Cast<UK2Node_VariableSet>(FindNodeByName(Graph, TEXT("K2Node_VariableSet_5")));
	auto* WidgetValidity = Cast<UK2Node_MacroInstance>(FindNodeByName(Graph, TEXT("K2Node_MacroInstance_1")));
	auto* ClientEvent = Cast<UK2Node_CustomEvent>(FindNodeByName(Graph, TEXT("K2Node_CustomEvent_7")));
	if (!Graph || !CacheSpeed || !WidgetValidity || !ClientEvent)
	{
		return false;
	}

	CacheSpeed->GetThenPin()->BreakAllPinLinks();

	UK2Node_ExecutionSequence* Sequence = FindNodeAt<UK2Node_ExecutionSequence>(Graph, 256, 3392);
	if (!Sequence)
	{
		Sequence = SpawnSequence(*Graph, 256, 3392);
	}
	UK2Node_CallFunction* GetPawn = FindNodeAt<UK2Node_CallFunction>(Graph, 592, 3664);
	if (!GetPawn)
	{
		GetPawn = SpawnCall(*Graph, AController::StaticClass()->FindFunctionByName(TEXT("K2_GetPawn")), 592, 3664);
	}
	UK2Node_DynamicCast* CastBlocker = FindNodeAt<UK2Node_DynamicCast>(Graph, 784, 3520);
	if (!CastBlocker)
	{
		CastBlocker = SpawnCast(*Graph, BlockerBlueprint->GeneratedClass, 784, 3520);
	}
	UK2Node_CallFunction* ToFloat = FindNodeAt<UK2Node_CallFunction>(Graph, 1056, 3776);
	FProperty* CharacterMovementProperty = FindFProperty<FProperty>(ACharacter::StaticClass(), TEXT("CharacterMovement"));
	UK2Node_VariableGet* GetMovement = FindNodeAt<UK2Node_VariableGet>(Graph, 1072, 3664);
	if (!GetMovement)
	{
		GetMovement = SpawnExternalVariableGet(*Graph, CharacterMovementProperty, 1072, 3664);
	}
	FProperty* MaxWalkSpeedProperty = FindFProperty<FProperty>(UCharacterMovementComponent::StaticClass(), TEXT("MaxWalkSpeed"));
	UK2Node_VariableSet* SetMovementSpeed = FindNodeAt<UK2Node_VariableSet>(Graph, 1376, 3520);
	if (!SetMovementSpeed)
	{
		SetMovementSpeed = SpawnExternalVariableSet(*Graph, MaxWalkSpeedProperty, 1376, 3520);
	}

	if (!Sequence || !GetPawn || !CastBlocker || !GetMovement || !SetMovementSpeed)
	{
		return false;
	}

	Sequence->GetExecPin()->BreakAllPinLinks();
	Sequence->GetThenPinGivenIndex(0)->BreakAllPinLinks();
	Sequence->GetThenPinGivenIndex(1)->BreakAllPinLinks();
	CastBlocker->GetExecPin()->BreakAllPinLinks();
	CastBlocker->GetCastSourcePin()->BreakAllPinLinks();
	SetMovementSpeed->GetExecPin()->BreakAllPinLinks();
	SetMovementSpeed->FindPinChecked(UEdGraphSchema_K2::PN_Self)->BreakAllPinLinks();
	SetMovementSpeed->FindPinChecked(TEXT("MaxWalkSpeed"))->BreakAllPinLinks();
	GetMovement->FindPinChecked(UEdGraphSchema_K2::PN_Self)->BreakAllPinLinks();
	if (ToFloat)
	{
		ToFloat->BreakAllNodeLinks();
	}

	DirectConnect(CacheSpeed->GetThenPin(), Sequence->GetExecPin());
	DirectConnect(Sequence->GetThenPinGivenIndex(0), WidgetValidity->FindPinChecked(TEXT("exec")));
	DirectConnect(Sequence->GetThenPinGivenIndex(1), CastBlocker->GetExecPin());
	DirectConnect(GetPawn->GetReturnValuePin(), CastBlocker->GetCastSourcePin());
	DirectConnect(CastBlocker->GetValidCastPin(), SetMovementSpeed->GetExecPin());
	DirectConnect(CastBlocker->GetCastResultPin(), GetMovement->FindPinChecked(UEdGraphSchema_K2::PN_Self));
	DirectConnect(GetMovement->GetValuePin(), SetMovementSpeed->FindPinChecked(UEdGraphSchema_K2::PN_Self));
	DirectConnect(ClientEvent->FindPinChecked(TEXT("NewSpeed")), SetMovementSpeed->FindPinChecked(TEXT("MaxWalkSpeed")));
	if (ToFloat)
	{
		Graph->RemoveNode(ToFloat);
	}
	return true;
}

static bool PatchHouseworkInteractAndPrompt(UBlueprint* HouseworkBlueprint, UBlueprint* BlockerBlueprint)
{
	bool bChanged = false;
	UEdGraph* EventGraph = FindGraph(HouseworkBlueprint, TEXT("EventGraph"));
	if (EventGraph)
	{
		auto* InteractEvent = Cast<UK2Node_Event>(FindNodeByName(EventGraph, TEXT("K2Node_Event_3")));
		auto* CanInteractCall = Cast<UK2Node_CallFunction>(FindNodeByName(EventGraph, TEXT("K2Node_CallFunction_0")));
		if (InteractEvent && CanInteractCall &&
			InteractEvent->EventReference.GetMemberName() == TEXT("Interact") &&
			CanInteractCall->FunctionReference.GetMemberName() == TEXT("CanInteract"))
		{
			const UEdGraphSchema_K2* Schema = CastChecked<UEdGraphSchema_K2>(EventGraph->GetSchema());
			bool bAlreadyGuarded = false;
			for (UEdGraphPin* Linked : InteractEvent->FindPinChecked(UEdGraphSchema_K2::PN_Then)->LinkedTo)
			{
				bAlreadyGuarded |= Linked && Cast<UK2Node_DynamicCast>(Linked->GetOwningNode());
			}
			if (!bAlreadyGuarded)
			{
				InteractEvent->FindPinChecked(UEdGraphSchema_K2::PN_Then)->BreakAllPinLinks();
				UK2Node_DynamicCast* BlockerOnly = SpawnCast(*EventGraph, BlockerBlueprint->GeneratedClass, 240, 640);
				Connect(Schema, InteractEvent->FindPinChecked(UEdGraphSchema_K2::PN_Then), BlockerOnly->GetExecPin());
				Connect(Schema, InteractEvent->FindPinChecked(TEXT("Interactor")), BlockerOnly->GetCastSourcePin());
				Connect(Schema, BlockerOnly->GetValidCastPin(), CanInteractCall->GetExecPin());
				bChanged = true;
			}
		}
	}

	UEdGraph* TextGraph = FindGraph(HouseworkBlueprint, TEXT("GetInteractionText"));
	if (TextGraph)
	{
		auto* CompletedResult = Cast<UK2Node_FunctionResult>(FindNodeByName(TextGraph, TEXT("K2Node_FunctionResult_1")));
		if (CompletedResult)
		{
			const UEdGraphSchema_K2* Schema = CastChecked<UEdGraphSchema_K2>(TextGraph->GetSchema());
			UEdGraphPin* TextPin = CompletedResult->FindPin(TEXT("InteractionText"));
			if (TextPin)
			{
				Schema->TrySetDefaultText(*TextPin, FText::FromString(TEXT("F 키를 2초간 꾹 눌러 집안일 망치기")));
				bChanged = true;
			}
		}
	}
	return bChanged;
}

static void ApplyControllerHouseworkFixes()
{
	UBlueprint* Controller = LoadObject<UBlueprint>(nullptr,
		TEXT("/Game/FirstPerson/Blueprints/BP_FirstPersonPlayerController.BP_FirstPersonPlayerController"));
	UBlueprint* Blocker = LoadObject<UBlueprint>(nullptr,
		TEXT("/Game/FirstPerson/Blueprints/BP_BlockerCharacter.BP_BlockerCharacter"));
	UBlueprint* Housework = LoadObject<UBlueprint>(nullptr,
		TEXT("/Game/HouseWork/BP_HouseworkBase.BP_HouseworkBase"));
	if (!Controller || !Blocker || !Housework)
	{
		UE_LOG(LogTemp, Error, TEXT("Required Blueprint assets could not be loaded."));
		return;
	}

	bool bControllerChanged = false;
	bControllerChanged |= PatchServerBlockerLookup(Controller, Blocker);
	bControllerChanged |= PatchClientBlockerMovement(Controller, Blocker);
	const bool bHouseworkChanged = PatchHouseworkInteractAndPrompt(Housework, Blocker);

	if (bControllerChanged)
	{
		SaveBlueprint(Controller);
	}
	if (bHouseworkChanged)
	{
		SaveBlueprint(Housework);
	}

	UE_LOG(LogTemp, Display, TEXT("Controller/Housework Blueprint fix complete. Controller=%s Housework=%s"),
		bControllerChanged ? TEXT("changed") : TEXT("unchanged"),
		bHouseworkChanged ? TEXT("changed") : TEXT("unchanged"));
}

static FAutoConsoleCommand DumpBlueprintsCommand(
	TEXT("Drunken.DumpBlueprints"),
	TEXT("Dump relevant Blueprint graphs for the collaboration-safe refactor."),
	FConsoleCommandDelegate::CreateStatic(&DumpBlueprints));

static FAutoConsoleCommand ApplyControllerHouseworkFixesCommand(
	TEXT("Drunken.ApplyControllerHouseworkFixes"),
	TEXT("Move runtime fixes into PlayerController and HouseWork Blueprints without touching the shared character."),
	FConsoleCommandDelegate::CreateStatic(&ApplyControllerHouseworkFixes));

static FAutoConsoleCommand ApplyDedicatedSabotagePromptCommand(
	TEXT("Drunken.ApplyDedicatedSabotagePrompt"),
	TEXT("Give Drinker a dedicated F sabotage prompt while keeping the Blocker E interaction UI."),
	FConsoleCommandDelegate::CreateStatic(&ApplyDedicatedSabotagePrompt));
}

#endif
