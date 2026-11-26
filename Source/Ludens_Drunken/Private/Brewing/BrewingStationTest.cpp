#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Brewing/BrewingStation.h"

#include "BrewingDisplayItem.h"
#include "BrewingInventory.h"
#include "Components/ActorComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Housework/DrunkenPlayerController.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "TimerManager.h"
#include "UObject/Script.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBrewingStationTest, "Project.Brewing.StationCompletesAndReleasesResult",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBrewingStationTest::RunTest(const FString& Parameters)
{
    UClass* TableClass = LoadClass<ABrewingStation>(nullptr,
        TEXT("/Game/Blueprints/Interactables/BP_BarTable.BP_BarTable_C"));
    UClass* InventoryClass = LoadClass<UActorComponent>(nullptr,
        TEXT("/Game/Blueprints/BP_InventoryComponent.BP_InventoryComponent_C"));
    UClass* Interface = LoadClass<UInterface>(nullptr,
        TEXT("/Game/Blueprints/Interface/BPI_Interactable.BPI_Interactable_C"));
    if (!TestTrue(TEXT("Saved station implements the existing interaction interface"),
        TableClass && Interface && TableClass->ImplementsInterface(Interface) && InventoryClass))
    {
        return false;
    }

    UWorld::InitializationValues Values;
    Values.AllowAudioPlayback(false).CreateNavigation(false).CreateAISystem(false);
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("BrewingStationTest"), nullptr, true,
        ERHIFeatureLevel::Num, &Values);
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    FEditorScriptExecutionGuard ScriptGuard;
    ON_SCOPE_EXIT
    {
        GEngine->DestroyWorldContext(World);
        World->DestroyWorld(false);
    };

    ABrewingStation* Table = World->SpawnActor<ABrewingStation>(TableClass);
    ADrunkenPlayerController* Controller = World->SpawnActor<ADrunkenPlayerController>();
    APawn* Pawn = World->SpawnActor<APawn>();
    if (!TestTrue(TEXT("Station and test player spawn"), Table && Controller && Pawn))
    {
        return false;
    }

    UActorComponent* Inventory = NewObject<UActorComponent>(Pawn, InventoryClass);
    Pawn->AddInstanceComponent(Inventory);
    Inventory->RegisterComponent();
    Controller->Possess(Pawn);
    if (!TestTrue(TEXT("Station can be reserved with the real inventory component"), Table->Open(*Controller, 1))
        || !TestTrue(TEXT("Station replicates"), Table->GetIsReplicated())
        || !TestTrue(TEXT("Work surface and default recipe exist"),
            Table->FindWorkSurface() && Table->Recipes.IsValidIndex(0) && Table->Recipes[0].Ingredients.Num() == 2))
    {
        return false;
    }

    // Seed the station alone so this test does not depend on implementing the inventory's RemoveItem stub.
    const FBrewingRecipe& Recipe = Table->Recipes[0];
    const FName ExpectedIngredients[] = { TEXT("Lemon"), TEXT("Bottle") };
    TArray<TWeakObjectPtr<ABrewingDisplayItem>> Displays;
    for (int32 Index = Recipe.Ingredients.Num() - 1; Index >= 0; --Index)
    {
        const TSubclassOf<AActor> ItemClass = Recipe.Ingredients[Index].ItemClass;
        const UStaticMeshComponent* Mesh = AActor::GetActorClassDefaultComponentByName<UStaticMeshComponent>(
            ItemClass, TEXT("SM_Item"));
        if (!TestTrue(TEXT("Ingredient class has a display mesh"), Mesh && Mesh->GetStaticMesh()))
        {
            return false;
        }
        FStagedBrewingItem& Staged = Table->Staged.AddDefaulted_GetRef();
        Staged.View = BrewingInventory::ReadWorldItem(*ItemClass.GetDefaultObject());
        TestEqual(TEXT("Recipe uses the expected lemon and original bottle item IDs"), Staged.View.Id, ExpectedIngredients[Index]);
        Staged.View.Slot = Index;
        Staged.Display = ABrewingDisplayItem::Spawn(*Table, *Mesh->GetStaticMesh(), Table->GetDisplayTransform(Index));
        if (!TestNotNull(TEXT("Ingredient display spawns on the table"), Staged.Display.Get()))
        {
            return false;
        }
        Displays.Add(Staged.Display.Get());
        if (Table->Staged.Num() == 1)
        {
            Table->StartBrewing(*Controller);
            TestTrue(TEXT("A single ingredient cannot start the lemon recipe"), Table->Phase == EBrewingPhase::Selecting);
        }
    }

    Table->StartBrewing(*Controller);
    if (!TestTrue(TEXT("Recipe starts its timer"), Table->Phase == EBrewingPhase::Brewing
        && World->GetTimerManager().IsTimerActive(Table->Timer)))
    {
        return false;
    }
    Table->Release(*Controller);
    ++GFrameCounter;
    World->GetTimerManager().Tick(0.0f);
    ++GFrameCounter;
    World->GetTimerManager().Tick(Recipe.Duration + 0.1f);

    if (!TestTrue(TEXT("Timer completes after the station UI is closed"), Table->Phase == EBrewingPhase::Ready
        && IsValid(Table->Result) && Table->Result->GetClass() == Recipe.ResultClass))
    {
        return false;
    }
    TestEqual(TEXT("Result preserves its own inventory identity"),
        BrewingInventory::ReadWorldItem(*Table->Result).Id, FName(TEXT("BrewedAlcohol")));
    for (const TWeakObjectPtr<ABrewingDisplayItem>& Display : Displays)
    {
        TestFalse(TEXT("Ingredient display is consumed after result spawns"), Display.IsValid());
    }
    TestTrue(TEXT("Ingredients were cleared"), Table->Staged.IsEmpty());
    Table->Result->Destroy();
    TestTrue(TEXT("Removing the result resets the station"), Table->Phase == EBrewingPhase::Selecting && !Table->Result);
    return true;
}

#endif
