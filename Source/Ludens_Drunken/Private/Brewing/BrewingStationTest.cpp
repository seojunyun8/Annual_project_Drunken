#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Brewing/BrewingStation.h"

#include "BrewingDisplayItem.h"
#include "BrewingInventory.h"
#include "Components/ActorComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Housework/DrunkenPlayerController.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "TimerManager.h"
#include "UObject/Script.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBrewingStationTest, "Project.Brewing.StationCompletesAndReleasesResult",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBrewingStationTest::RunTest(const FString& Parameters)
{
    UClass* TableClass = LoadClass<ABrewingStation>(nullptr,
        TEXT("/Game/Blueprints/Interactables/BP_BarTable.BP_BarTable_C"));
    UClass* PawnClass = LoadClass<APawn>(nullptr,
        TEXT("/Game/FirstPerson/Blueprints/BP_DrinkerCharacter.BP_DrinkerCharacter_C"));
    UClass* Interface = LoadClass<UInterface>(nullptr,
        TEXT("/Game/Blueprints/Interface/BPI_Interactable.BPI_Interactable_C"));
    if (!TestTrue(TEXT("Saved station implements the existing interaction interface"),
        TableClass && Interface && TableClass->ImplementsInterface(Interface) && PawnClass))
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
    APawn* Pawn = World->SpawnActor<APawn>(PawnClass, FVector(150.0, 0.0, 0.0), FRotator::ZeroRotator);
    if (!TestTrue(TEXT("Station and test player spawn"), Table && Controller && Pawn))
    {
        return false;
    }

    UActorComponent* Inventory = BrewingInventory::FindComponent(Pawn);
    if (!TestNotNull(TEXT("Drinker has the game inventory Blueprint"), Inventory))
    {
        return false;
    }
    Controller->Possess(Pawn);
    if (!TestTrue(TEXT("Station can be reserved with the real inventory component"), Table->Open(*Controller, 1))
        || !TestTrue(TEXT("Station replicates"), Table->GetIsReplicated())
        || !TestTrue(TEXT("Work surface and default recipe exist"),
            Table->FindWorkSurface() && Table->Recipes.IsValidIndex(0) && Table->Recipes[0].Ingredients.Num() == 2))
    {
        return false;
    }

    const FBrewingRecipe& Recipe = Table->Recipes[0];
    const FArrayProperty* Slots = FindFProperty<FArrayProperty>(Inventory->GetClass(), TEXT("InventorySlots"));
    if (!TestNotNull(TEXT("Inventory has its Blueprint slot array"), Slots))
    {
        return false;
    }
    // This test world does not run the inventory's BeginPlay slot initialization.
    FScriptArrayHelper SlotArray(Slots, Slots->ContainerPtrToValuePtr<void>(Inventory));
    SlotArray.Resize(3);
    for (const int32 RecipeIndex : { 1, 1, 0 })
    {
        const AActor* Defaults = Recipe.Ingredients[RecipeIndex].ItemClass.GetDefaultObject();
        const FStructProperty* Item = Defaults
            ? FindFProperty<FStructProperty>(Defaults->GetClass(), TEXT("ItemData")) : nullptr;
        if (!TestNotNull(TEXT("Ingredient Blueprint has item data"), Item))
        {
            return false;
        }
        FInstancedStruct Data;
        Data.InitializeAs(Item->Struct, Item->ContainerPtrToValuePtr<uint8>(Defaults));
        if (!TestTrue(TEXT("Blueprint AddItem seeds an ingredient"), BrewingInventory::AddItem(*Inventory, Data)))
        {
            return false;
        }
    }

    const TArray<FBrewingItemView> InitialItems = BrewingInventory::ReadSlots(*Inventory);
    if (!TestEqual(TEXT("Inventory has two identical bottles and a lemon"), InitialItems.Num(), 3))
    {
        return false;
    }
    const FBrewingItemView& Bottle = InitialItems[1];
    const FBrewingItemView& Lemon = InitialItems[2];
    TestEqual(TEXT("Bottle item ID"), Bottle.Id, FName(TEXT("Bottle")));
    TestEqual(TEXT("Lemon item ID"), Lemon.Id, FName(TEXT("Lemon")));
    Table->PlaceIngredient(*Controller, Bottle.Slot, Lemon.Id, Bottle.ItemClass);
    TestTrue(TEXT("A stale selection leaves the inventory and table intact"),
        Table->Staged.IsEmpty() && BrewingInventory::ReadSlots(*Inventory).Num() == 3);

    Table->PlaceIngredient(*Controller, Bottle.Slot, Bottle.Id, Bottle.ItemClass);
    FBrewingItemView RemainingItem;
    if (!TestTrue(TEXT("RemoveItem clears the clicked slot and keeps the identical bottle in the other slot"),
        Table->Staged.Num() == 1 && !BrewingInventory::ReadSlot(*Inventory, Bottle.Slot, RemainingItem)
        && BrewingInventory::ReadSlot(*Inventory, InitialItems[0].Slot, RemainingItem)
        && RemainingItem.Id == Bottle.Id))
    {
        return false;
    }
    Table->StartBrewing(*Controller);
    TestTrue(TEXT("A single ingredient cannot start the lemon recipe"), Table->Phase == EBrewingPhase::Selecting);
    Table->ReturnIngredients(*Controller);
    TestTrue(TEXT("Reset returns the original item data through AddItem"),
        Table->Staged.IsEmpty() && BrewingInventory::ReadSlot(*Inventory, Bottle.Slot, RemainingItem)
        && RemainingItem.Id == Bottle.Id);

    Table->PlaceIngredient(*Controller, Bottle.Slot, Bottle.Id, Bottle.ItemClass);
    Table->PlaceIngredient(*Controller, Lemon.Slot, Lemon.Id, Lemon.ItemClass);
    if (!TestEqual(TEXT("Both ingredients stage successfully"), Table->Staged.Num(), 2))
    {
        return false;
    }
    TArray<TWeakObjectPtr<ABrewingDisplayItem>> Displays;
    for (const FStagedBrewingItem& Ingredient : Table->Staged)
    {
        TestNotNull(TEXT("Ingredient display spawns on the table"), Ingredient.Display.Get());
        Displays.Add(Ingredient.Display.Get());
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
    const TWeakObjectPtr<AActor> ReadyResult = Table->Result.Get();
    FBrewingItemView SpareBottle;
    FInstancedStruct SpareBottleData;
    if (!TestTrue(TEXT("Result is available after reopening with a full inventory"),
        BrewingInventory::ReadSlot(*Inventory, InitialItems[0].Slot, SpareBottle, &SpareBottleData)
        && BrewingInventory::AddItem(*Inventory, SpareBottleData)
        && BrewingInventory::AddItem(*Inventory, SpareBottleData)
        && Table->Open(*Controller, 2)))
    {
        return false;
    }
    Table->CollectResult(*Controller);
    TestTrue(TEXT("A full inventory leaves the same result on the table"),
        ReadyResult.IsValid() && Table->Result == ReadyResult.Get() && Table->Phase == EBrewingPhase::Ready);

    TestTrue(TEXT("A slot becomes available for collection"), BrewingInventory::RemoveItem(*Inventory, Bottle.Slot));
    Table->CollectResult(*Controller);
    TestFalse(TEXT("Collect removes the world item"), ReadyResult.IsValid());
    TestTrue(TEXT("Collect resets the station"), Table->Phase == EBrewingPhase::Selecting && !Table->Result);
    Table->CollectResult(*Controller);
    const TArray<FBrewingItemView> FinalItems = BrewingInventory::ReadSlots(*Inventory);
    TestEqual(TEXT("The result is awarded once"), FinalItems.FilterByPredicate([](const FBrewingItemView& Item)
    {
        return Item.Id == FName(TEXT("BrewedAlcohol"));
    }).Num(), 1);
    return true;
}

#endif
