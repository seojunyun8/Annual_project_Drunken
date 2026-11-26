#include "Brewing/BrewingStation.h"

#include "BrewingDisplayItem.h"
#include "BrewingInventory.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Housework/DrunkenPlayerController.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "BrewingStation"

namespace
{
    FText GetRecipeItemName(const TSubclassOf<AActor> ItemClass, const FName ItemId = NAME_None)
    {
        const AActor* Defaults = ItemClass.GetDefaultObject();
        const FBrewingItemView Item = Defaults ? BrewingInventory::ReadWorldItem(*Defaults) : FBrewingItemView{};
        if (!ItemId.IsNone() && ItemId != Item.Id)
        {
            return FText::FromName(ItemId);
        }
        return Item.Name.IsEmpty() ? FText::FromName(Item.Id) : Item.Name;
    }

    const UStaticMeshComponent* FindItemMesh(const TSubclassOf<AActor> Class)
    {
        TArray<const UStaticMeshComponent*> Meshes;
        AActor::GetActorClassDefaultComponents(Class, Meshes);
        for (const UStaticMeshComponent* Mesh : Meshes)
        {
            if (Mesh->GetStaticMesh())
            {
                return Mesh;
            }
        }
        return nullptr;
    }

    bool MatchIngredients(const TArray<FBrewingIngredient>& IngredientRules,
        const TArray<const FBrewingItemView*, TInlineAllocator<3>>& Items, const int32 ItemIndex,
        const uint8 UsedRules, UStaticMesh** NextDisplayMesh)
    {
        if (ItemIndex == Items.Num())
        {
            return true;
        }

        for (int32 Rule = 0; Rule < IngredientRules.Num(); ++Rule)
        {
            const uint8 RuleBit = 1 << Rule;
            if ((UsedRules & RuleBit) == 0 && IngredientRules[Rule].Matches(*Items[ItemIndex])
                && MatchIngredients(IngredientRules, Items, ItemIndex + 1, UsedRules | RuleBit, NextDisplayMesh))
            {
                if (NextDisplayMesh && ItemIndex == Items.Num() - 1)
                {
                    *NextDisplayMesh = IngredientRules[Rule].DisplayMesh;
                }
                return true;
            }
        }
        return false;
    }
}

bool FBrewingIngredient::Matches(const FBrewingItemView& Item) const
{
    return ItemClass && Item.ItemClass == ItemClass && (ItemId.IsNone() || Item.Id == ItemId);
}

ABrewingStation::ABrewingStation()
{
    bReplicates = true;
}

bool ABrewingStation::CanUseBrewingStation(AActor* Interactor) const
{
    const APawn* Pawn = Cast<APawn>(Interactor);
    const ADrunkenPlayerController* Controller = Pawn ? Cast<ADrunkenPlayerController>(Pawn->GetController()) : nullptr;
    return Controller && (!ActivePlayer || ActivePlayer == Controller->PlayerState)
        && (!HasAuthority() || !SessionOwner.IsValid() || SessionOwner.Get() == Controller)
        && IsInReach(*Pawn) && BrewingInventory::FindComponent(Pawn) != nullptr;
}

FText ABrewingStation::GetBrewingInteractionText(AActor* Interactor) const
{
    return CanUseBrewingStation(Interactor) ? LOCTEXT("Interact", "<Bold>[E]</> 제조대 사용하기") : FText::GetEmpty();
}

void ABrewingStation::InteractWithBrewingStation(AActor* Interactor)
{
    if (HasAuthority() && CanUseBrewingStation(Interactor))
    {
        APawn* Pawn = CastChecked<APawn>(Interactor);
        CastChecked<ADrunkenPlayerController>(Pawn->GetController())->OpenBrewingStation(*this);
    }
}

bool ABrewingStation::Open(ADrunkenPlayerController& Controller, const int32 Session)
{
    if (!HasAuthority() || SessionOwner.IsValid() || !CanUseBrewingStation(Controller.GetPawn()))
    {
        return false;
    }

    SessionOwner = &Controller;
    SessionPawn = Controller.GetPawn();
    ActivePlayer = Controller.PlayerState;
    ActiveSession = Session;
    ForceNetUpdate();
    SendView();
    return true;
}

bool ABrewingStation::IsSessionValid(const ADrunkenPlayerController& Controller) const
{
    const APawn* Pawn = Controller.GetPawn();
    return HasAuthority() && SessionOwner.Get() == &Controller && IsValid(Pawn)
        && SessionPawn.Get() == Pawn && IsInReach(*Pawn);
}

void ABrewingStation::Release(const ADrunkenPlayerController& Controller)
{
    if (!SessionOwner.IsValid() || SessionOwner.Get() == &Controller)
    {
        SessionOwner.Reset();
        SessionPawn.Reset();
        ActivePlayer = nullptr;
        ActiveSession = 0;
        ForceNetUpdate();
    }
}

bool ABrewingStation::IsInReach(const APawn& Pawn) const
{
    const UStaticMeshComponent* Surface = FindWorkSurface();
    const FBox Bounds = Surface ? Surface->Bounds.GetBox() : GetComponentsBoundingBox();
    return Bounds.IsValid && Pawn.GetWorld() == GetWorld()
        && Bounds.ComputeSquaredDistanceToPoint(Pawn.GetPawnViewLocation()) <= FMath::Square(InteractionRange);
}

UStaticMeshComponent* ABrewingStation::FindWorkSurface() const
{
    TInlineComponentArray<UStaticMeshComponent*> Meshes(this);
    for (UStaticMeshComponent* Mesh : Meshes)
    {
        if (Mesh->GetFName() == WorkSurfaceComponent && Mesh->GetStaticMesh())
        {
            return Mesh;
        }
    }
    return nullptr;
}

FTransform ABrewingStation::GetDisplayTransform(const int32 Slot) const
{
    if (const UStaticMeshComponent* Surface = FindWorkSurface())
    {
        const FBox Bounds = Surface->GetStaticMesh()->GetBoundingBox();
        const FTransform Transform = Surface->GetComponentTransform();
        FVector Point = Bounds.GetCenter();
        Point.Z = Bounds.Max.Z;
        if (Slot != INDEX_NONE)
        {
            const FVector Extent = Bounds.GetExtent();
            const FVector WorldExtent = Extent * Transform.GetScale3D().GetAbs();
            const int32 Axis = WorldExtent.X >= WorldExtent.Y ? 0 : 1;
            Point[Axis] += (Slot - 1) * Extent[Axis] * 0.55;
        }
        return FTransform(FRotator(0, GetActorRotation().Yaw, 0),
            Transform.TransformPosition(Point) + FVector(0, 0, 2.0));
    }
    return FTransform(GetActorRotation(), GetActorLocation() + FVector(0, Slot == INDEX_NONE ? 0 : 24 * (Slot - 1), 90));
}

int32 ABrewingStation::FindRecipe(const FBrewingItemView* NextItem, const bool bExact) const
{
    TArray<const FBrewingItemView*, TInlineAllocator<3>> Items;
    for (const FStagedBrewingItem& Ingredient : Staged)
    {
        Items.Add(&Ingredient.View);
    }
    if (NextItem)
    {
        Items.Add(NextItem);
    }

    for (int32 Index = 0; Index < Recipes.Num(); ++Index)
    {
        const FBrewingRecipe& Recipe = Recipes[Index];
        const int32 Count = Recipe.Ingredients.Num();
        if (Recipe.ResultClass && Count > 0 && Count <= MaxIngredients
            && (bExact ? Count == Items.Num() : Count >= Items.Num())
            && MatchIngredients(Recipe.Ingredients, Items, 0, 0, nullptr))
        {
            return Index;
        }
    }
    return INDEX_NONE;
}

void ABrewingStation::PlaceIngredient(ADrunkenPlayerController& Controller, const int32 Slot, const FName Id,
    const TSubclassOf<AActor> ItemClass)
{
    if (!IsSessionValid(Controller) || Phase != EBrewingPhase::Selecting)
    {
        SendView();
        return;
    }

    UActorComponent* Inventory = BrewingInventory::FindComponent(Controller.GetPawn());
    FStagedBrewingItem Ingredient;
    if (!Inventory || !BrewingInventory::ReadSlot(*Inventory, Slot, Ingredient.View, &Ingredient.Data)
        || Ingredient.View.Id != Id || Ingredient.View.ItemClass != ItemClass)
    {
        SendView(LOCTEXT("SlotChanged", "인벤토리가 바뀌었습니다. 재료를 다시 선택해 주세요."));
        return;
    }

    const int32 RecipeIndex = FindRecipe(&Ingredient.View, false);
    if (RecipeIndex == INDEX_NONE)
    {
        SendView(LOCTEXT("NoMatch", "이 아이템은 현재 조합에 넣을 수 없습니다."));
        return;
    }

    TArray<const FBrewingItemView*, TInlineAllocator<3>> Items;
    for (const FStagedBrewingItem& Entry : Staged)
    {
        Items.Add(&Entry.View);
    }
    Items.Add(&Ingredient.View);
    UStaticMesh* Mesh = nullptr;
    MatchIngredients(Recipes[RecipeIndex].Ingredients, Items, 0, 0, &Mesh);
    if (!Mesh)
    {
        const UStaticMeshComponent* Template = FindItemMesh(ItemClass);
        Mesh = Template ? Template->GetStaticMesh() : nullptr;
    }

    int32 DisplaySlot = 0;
    while (Staged.ContainsByPredicate([DisplaySlot](const FStagedBrewingItem& Entry) { return Entry.View.Slot == DisplaySlot; }))
    {
        ++DisplaySlot;
    }
    Ingredient.View.Slot = DisplaySlot;
    Ingredient.Display = Mesh ? ABrewingDisplayItem::Spawn(*this, *Mesh, GetDisplayTransform(DisplaySlot)) : nullptr;
    if (!IsValid(Ingredient.Display))
    {
        SendView(LOCTEXT("DisplayFailed", "제조대에 재료를 올릴 수 없습니다."));
        return;
    }
    if (!BrewingInventory::RemoveItem(*Inventory, Slot))
    {
        Ingredient.Display->Destroy();
        SendView(LOCTEXT("RemoveFailed", "인벤토리에서 재료를 꺼낼 수 없습니다."));
        return;
    }

    Staged.Add(MoveTemp(Ingredient));
    SendView();
}

void ABrewingStation::ReturnIngredients(ADrunkenPlayerController& Controller)
{
    UActorComponent* Inventory = BrewingInventory::FindComponent(Controller.GetPawn());
    if (!Inventory || !IsSessionValid(Controller) || Phase != EBrewingPhase::Selecting)
    {
        SendView();
        return;
    }

    for (int32 Index = 0; Index < Staged.Num();)
    {
        const FStagedBrewingItem& Ingredient = Staged[Index];
        if (!BrewingInventory::AddItem(*Inventory, Ingredient.Data))
        {
            break;
        }
        if (IsValid(Ingredient.Display))
        {
            Ingredient.Display->Destroy();
        }
        Staged.RemoveAt(Index);
    }
    SendView(Staged.IsEmpty() ? FText::GetEmpty() : LOCTEXT("InventoryFull", "남은 재료는 제조대에 있습니다. 인벤토리 공간을 비워 주세요."));
}

void ABrewingStation::StartBrewing(ADrunkenPlayerController& Controller)
{
    if (!IsSessionValid(Controller) || Phase != EBrewingPhase::Selecting)
    {
        SendView();
        return;
    }

    ActiveRecipe = FindRecipe(nullptr, true);
    if (ActiveRecipe == INDEX_NONE)
    {
        SendView(LOCTEXT("NeedIngredients", "레시피에 필요한 재료를 모두 올려 주세요."));
        return;
    }

    Phase = EBrewingPhase::Brewing;
    const float Duration = Recipes[ActiveRecipe].Duration;
    GetWorldTimerManager().SetTimer(Timer, this, &ABrewingStation::FinishBrewing,
        FMath::IsFinite(Duration) ? FMath::Max(0.1f, Duration) : 5.0f, false);
    SendView();
}

void ABrewingStation::FinishBrewing()
{
    check(HasAuthority() && Phase == EBrewingPhase::Brewing && Recipes.IsValidIndex(ActiveRecipe));
    const FBrewingRecipe& Recipe = Recipes[ActiveRecipe];
    const AActor* Defaults = Recipe.ResultClass.GetDefaultObject();
    const FBrewingItemView ResultView = Defaults ? BrewingInventory::ReadWorldItem(*Defaults) : FBrewingItemView{};
    const UStaticMeshComponent* Template = Defaults ? FindItemMesh(Recipe.ResultClass) : nullptr;

    if (ResultView.ItemClass && Template)
    {
        FTransform Transform = GetDisplayTransform(INDEX_NONE);
        const FBox LocalBounds = Template->GetStaticMesh()->GetBoundingBox();
        const FBox ActorBounds = LocalBounds.TransformBy(Template->GetRelativeTransform());
        FVector Bottom = ActorBounds.GetCenter();
        Bottom.Z = ActorBounds.Min.Z;
        Transform.AddToTranslation(-Transform.TransformVector(Bottom));

        FActorSpawnParameters Params;
        Params.OverrideLevel = GetLevel();
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        Result = GetWorld()->SpawnActor<AActor>(Recipe.ResultClass, Transform, Params);
    }
    ActiveRecipe = INDEX_NONE;
    if (!IsValid(Result))
    {
        Phase = EBrewingPhase::Selecting;
        SendView(LOCTEXT("SpawnFailed", "결과물을 놓을 수 없습니다. 재료는 제조대에 남아 있습니다."));
        return;
    }

    Result->SetReplicates(true);
    Result->OnDestroyed.AddDynamic(this, &ABrewingStation::OnResultRemoved);
    for (const FStagedBrewingItem& Ingredient : Staged)
    {
        if (IsValid(Ingredient.Display))
        {
            Ingredient.Display->Destroy();
        }
    }
    Staged.Reset();
    Phase = EBrewingPhase::Ready;
    SendView();
}

void ABrewingStation::OnResultRemoved(AActor* DestroyedActor)
{
    if (Result == DestroyedActor)
    {
        Result = nullptr;
        Phase = EBrewingPhase::Selecting;
        SendView();
    }
}

void ABrewingStation::CollectResult(ADrunkenPlayerController& Controller)
{
    if (!IsSessionValid(Controller) || Phase != EBrewingPhase::Ready || !IsValid(Result))
    {
        SendView();
        return;
    }

    APawn* Pawn = Controller.GetPawn();
    UFunction* Pickup = Result->FindFunction(TEXT("Interact"));
    const FObjectProperty* Interactor = Pickup ? FindFProperty<FObjectProperty>(Pickup, TEXT("Interactor")) : nullptr;
    if (!Interactor || !Pawn->IsA(Interactor->PropertyClass))
    {
        SendView(LOCTEXT("CannotCollect", "완성된 술을 획득할 수 없습니다."));
        return;
    }

    // Use the same Blueprint inventory and pickup logic as the world interaction key.
    FStructOnScope Parameters(Pickup);
    Interactor->SetObjectPropertyValue_InContainer(Parameters.GetStructMemory(), Pawn);
    Result->ProcessEvent(Pickup, Parameters.GetStructMemory());
    if (Phase == EBrewingPhase::Ready)
    {
        SendView(LOCTEXT("PickupFailed", "완성된 술을 획득하지 못했습니다. 인벤토리에 빈 칸이 있는지 확인하세요."));
    }
}

void ABrewingStation::SendView(const FText& Status)
{
    ADrunkenPlayerController* Controller = SessionOwner.Get();
    if (!Controller || !IsSessionValid(*Controller))
    {
        return;
    }

    FBrewingView View;
    View.Session = ActiveSession;
    View.Phase = Phase;
    View.Status = Status;
    if (Phase == EBrewingPhase::Selecting)
    {
        if (const UActorComponent* Inventory = BrewingInventory::FindComponent(Controller->GetPawn()))
        {
            for (const FBrewingItemView& Item : BrewingInventory::ReadSlots(*Inventory))
            {
                if (FindRecipe(&Item, false) != INDEX_NONE)
                {
                    View.Inventory.Add(Item);
                }
            }
        }
        TArray<FText> RecipeLines;
        for (const FBrewingRecipe& Recipe : Recipes)
        {
            if (!Recipe.ResultClass || Recipe.Ingredients.IsEmpty() || Recipe.Ingredients.Num() > MaxIngredients)
            {
                continue;
            }
            TArray<FText> IngredientNames;
            IngredientNames.Reserve(Recipe.Ingredients.Num());
            for (const FBrewingIngredient& Ingredient : Recipe.Ingredients)
            {
                IngredientNames.Add(GetRecipeItemName(Ingredient.ItemClass, Ingredient.ItemId));
            }
            RecipeLines.Add(FText::Format(LOCTEXT("Recipe", "{0} → {1}"),
                FText::Join(LOCTEXT("IngredientSeparator", " + "), IngredientNames),
                GetRecipeItemName(Recipe.ResultClass)));
        }
        View.RecipeHint = FText::Join(FText::FromString(TEXT("\n")), RecipeLines);
        View.bCanStart = FindRecipe(nullptr, true) != INDEX_NONE;
    }
    else if (Phase == EBrewingPhase::Brewing)
    {
        View.TimeRemaining = FMath::Max(GetWorldTimerManager().GetTimerRemaining(Timer), 0.0f);
    }
    else if (IsValid(Result))
    {
        View.Result = BrewingInventory::ReadWorldItem(*Result);
    }
    for (const FStagedBrewingItem& Ingredient : Staged)
    {
        View.Ingredients.Add(Ingredient.View);
    }
    Controller->ClientShowBrewingView(View);
}

void ABrewingStation::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (HasAuthority())
    {
        GetWorldTimerManager().ClearTimer(Timer);
        if (ADrunkenPlayerController* Controller = SessionOwner.Get())
        {
            Controller->CloseBrewingStation();
        }
        if (IsValid(Result))
        {
            Result->OnDestroyed.RemoveDynamic(this, &ABrewingStation::OnResultRemoved);
        }
        for (const FStagedBrewingItem& Ingredient : Staged)
        {
            if (IsValid(Ingredient.Display))
            {
                Ingredient.Display->Destroy();
            }
        }
    }
    Super::EndPlay(EndPlayReason);
}

void ABrewingStation::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(ABrewingStation, ActivePlayer);
}

#undef LOCTEXT_NAMESPACE
