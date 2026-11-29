#include "Brewing/BrewingStation.h"

#include "BrewingDisplayItem.h"
#include "BrewingInventory.h"
#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Housework/DrunkenPlayerController.h"
#include "Housework/HouseworkNativeBase.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"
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
    static const ConstructorHelpers::FObjectFinder<UStaticMesh> SlotMesh(
        TEXT("/Game/StylizedKitchen/Meshes/SM_Placemat.SM_Placemat"));
    IngredientSlotMesh = SlotMesh.Object;
}

void ABrewingStation::BeginPlay()
{
    Super::BeginPlay();
    if (!IngredientSlotMesh || !FindWorkSurface() || GetNetMode() == NM_DedicatedServer)
    {
        return;
    }

    const FBox Bounds = IngredientSlotMesh->GetBoundingBox();
    const FVector Size = Bounds.GetSize();
    const double Width = FMath::Max(Size.X, Size.Y);
    if (Width <= UE_SMALL_NUMBER)
    {
        return;
    }
    FVector Bottom = Bounds.GetCenter();
    Bottom.Z = Bounds.Min.Z;
    for (int32 Slot = 0; Slot < BrewingIngredientSlotCount; ++Slot)
    {
        FTransform Transform = GetDisplayTransform(Slot);
        Transform.SetScale3D(FVector(30.0 / Width, 30.0 / Width, 0.5 / FMath::Max(Size.Z, 0.5)));
        Transform.AddToTranslation(-Transform.TransformVector(Bottom) - FVector(0, 0, 0.6));

        UStaticMeshComponent* Marker = NewObject<UStaticMeshComponent>(this);
        Marker->SetupAttachment(GetRootComponent());
        Marker->SetAbsolute(false, true, true);
        Marker->SetStaticMesh(IngredientSlotMesh);
        Marker->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Marker->SetCanEverAffectNavigation(false);
        Marker->SetCastShadow(false);
        Marker->SetWorldTransform(Transform);
        Marker->RegisterComponent();
    }
}

bool ABrewingStation::CanUseBrewingStation(AActor* Interactor) const
{
    const APawn* Pawn = Cast<APawn>(Interactor);
    const ADrunkenPlayerController* Controller = Pawn ? Cast<ADrunkenPlayerController>(Pawn->GetController()) : nullptr;
    return Controller && IsInReach(*Pawn) && BrewingInventory::FindComponent(Pawn)
        && (CanOpenBrewingScreen(*Controller) || FindAimedIngredient(*Pawn) != INDEX_NONE);
}

bool ABrewingStation::CanOpenBrewingScreen(const ADrunkenPlayerController& Controller) const
{
    const APawn* Pawn = Controller.GetPawn();
    return Phase != EBrewingPhase::Brewing && AHouseworkNativeBase::IsDrinkerCharacter(Pawn)
        && (!ActivePlayer || ActivePlayer == Controller.PlayerState)
        && (!HasAuthority() || !SessionOwner.IsValid() || SessionOwner.Get() == &Controller);
}

FText ABrewingStation::GetBrewingInteractionText(AActor* Interactor) const
{
    const APawn* Pawn = Cast<APawn>(Interactor);
    const ADrunkenPlayerController* Controller = Pawn ? Cast<ADrunkenPlayerController>(Pawn->GetController()) : nullptr;
    if (!Controller || !IsInReach(*Pawn) || !BrewingInventory::FindComponent(Pawn))
    {
        return FText::GetEmpty();
    }
    const int32 Slot = FindAimedIngredient(*Pawn);
    if (Slot != INDEX_NONE)
    {
        return FText::Format(LOCTEXT("PickUpIngredient", "<Bold>[E]</> {0} 잡기"), StagedIngredientNames[Slot]);
    }
    return CanOpenBrewingScreen(*Controller) ? LOCTEXT("Interact", "<Bold>[E]</> 제조대 사용하기") : FText::GetEmpty();
}

void ABrewingStation::InteractWithBrewingStation(AActor* Interactor)
{
    APawn* Pawn = Cast<APawn>(Interactor);
    ADrunkenPlayerController* Controller = Pawn ? Cast<ADrunkenPlayerController>(Pawn->GetController()) : nullptr;
    UActorComponent* Inventory = BrewingInventory::FindComponent(Pawn);
    if (!HasAuthority() || !Controller || !Inventory || !IsInReach(*Pawn))
    {
        return;
    }

    const int32 Slot = FindAimedIngredient(*Pawn);
    if (Slot != INDEX_NONE)
    {
        const int32 Index = Staged.IndexOfByPredicate([Slot](const FStagedBrewingItem& Item) { return Item.View.Slot == Slot; });
        if (Index != INDEX_NONE)
        {
            if (TryReturnIngredient(*Inventory, Index))
            {
                SendView();
            }
            else if (SessionOwner.Get() == Controller)
            {
                SendView(LOCTEXT("ReturnFull", "인벤토리에 빈 칸이 없어 재료를 회수할 수 없습니다."));
            }
        }
        return;
    }

    if (CanOpenBrewingScreen(*Controller))
    {
        Controller->OpenBrewingStation(*this);
    }
}

bool ABrewingStation::Open(ADrunkenPlayerController& Controller, const int32 Session)
{
    APawn* Pawn = Controller.GetPawn();
    if (!HasAuthority() || SessionOwner.IsValid() || !CanOpenBrewingScreen(Controller)
        || !IsInReach(*Pawn) || !BrewingInventory::FindComponent(Pawn))
    {
        return false;
    }

    SessionOwner = &Controller;
    SessionPawn = Pawn;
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
        && SessionPawn.Get() == Pawn && AHouseworkNativeBase::IsDrinkerCharacter(Pawn) && IsInReach(*Pawn);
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
    constexpr double SlotSpacing = 44.0;
    const double SlotOffset = Slot == INDEX_NONE ? 0.0 : (Slot - (BrewingIngredientSlotCount - 1) * 0.5) * SlotSpacing;
    if (const UStaticMeshComponent* Surface = FindWorkSurface())
    {
        const FBox Bounds = Surface->GetStaticMesh()->GetBoundingBox();
        const FTransform& Transform = Surface->GetComponentTransform();
        FVector Point = Bounds.GetCenter() + FVector(PlacementRowOffset, 0.0);
        Point.Z = Bounds.Max.Z;
        const FVector Row = Transform.TransformVector(FRotator(0, PlacementRowYaw, 0).Vector()).GetSafeNormal();
        return FTransform(FRotator(0, Row.Rotation().Yaw, 0),
            Transform.TransformPosition(Point) + Row * SlotOffset + FVector(0, 0, 1.0));
    }
    return FTransform(GetActorRotation(), GetActorTransform().TransformPositionNoScale(
        FVector(0, SlotOffset, 90)));
}

void ABrewingStation::UpdateIngredientTargets()
{
    // The existing interaction trace reports the station for both the table and its ingredient slots.
    IngredientTargets.SetNum(BrewingIngredientSlotCount);
    for (int32 Slot = 0; Slot < BrewingIngredientSlotCount; ++Slot)
    {
        const bool bOccupied = Phase == EBrewingPhase::Selecting && StagedIngredientNames.IsValidIndex(Slot)
            && !StagedIngredientNames[Slot].IsEmpty();
        UBoxComponent* Target = IngredientTargets[Slot];
        if (!Target && bOccupied)
        {
            Target = NewObject<UBoxComponent>(this);
            IngredientTargets[Slot] = Target;
            Target->SetupAttachment(GetRootComponent());
            Target->SetAbsolute(false, true, true);
            Target->InitBoxExtent(FVector(13.0));
            Target->SetCollisionResponseToAllChannels(ECR_Ignore);
            Target->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
            Target->SetGenerateOverlapEvents(false);
            Target->SetCanEverAffectNavigation(false);
            Target->SetWorldLocation(GetDisplayTransform(Slot).GetLocation() + FVector(0, 0, 13.0));
            Target->RegisterComponent();
        }
        if (Target)
        {
            Target->SetCollisionEnabled(bOccupied ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
        }
    }
}

void ABrewingStation::UpdateStagedIngredientNames()
{
    StagedIngredientNames.Reset();
    StagedIngredientNames.SetNum(Staged.IsEmpty() ? 0 : BrewingIngredientSlotCount);
    for (const FStagedBrewingItem& Ingredient : Staged)
    {
        const FBrewingItemView& Item = Ingredient.View;
        StagedIngredientNames[Item.Slot] = Item.Name.IsEmpty() ? GetRecipeItemName(Item.ItemClass, Item.Id) : Item.Name;
    }
    UpdateIngredientTargets();
    ForceNetUpdate();
}

int32 ABrewingStation::FindAimedIngredient(const APawn& Pawn) const
{
    if (Phase != EBrewingPhase::Selecting || StagedIngredientNames.IsEmpty())
    {
        return INDEX_NONE;
    }

    const UCameraComponent* Camera = Pawn.FindComponentByClass<UCameraComponent>();
    const FVector Start = Camera ? Camera->GetComponentLocation() : Pawn.GetPawnViewLocation();
    const FVector End = Start + Pawn.GetBaseAimRotation().Vector() * InteractionRange;
    FHitResult Hit;
    GetWorld()->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility,
        FCollisionQueryParams(SCENE_QUERY_STAT(BrewingIngredient), false, &Pawn));
    for (int32 Slot = 0; Slot < IngredientTargets.Num(); ++Slot)
    {
        if (IngredientTargets[Slot] && IngredientTargets[Slot] == Hit.GetComponent()
            && StagedIngredientNames.IsValidIndex(Slot) && !StagedIngredientNames[Slot].IsEmpty())
        {
            return Slot;
        }
    }
    return INDEX_NONE;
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
        if (Recipe.ResultClass && Count > 0 && Count <= BrewingIngredientSlotCount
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
    UpdateStagedIngredientNames();
    SendView();
}

bool ABrewingStation::TryReturnIngredient(UActorComponent& Inventory, const int32 Index)
{
    const FStagedBrewingItem& Ingredient = Staged[Index];
    if (!BrewingInventory::AddItem(Inventory, Ingredient.Data))
    {
        return false;
    }
    if (IsValid(Ingredient.Display))
    {
        Ingredient.Display->Destroy();
    }
    Staged.RemoveAt(Index);
    UpdateStagedIngredientNames();
    return true;
}

void ABrewingStation::ReturnIngredient(ADrunkenPlayerController& Controller, const int32 Slot, const FName Id,
    const TSubclassOf<AActor> ItemClass)
{
    UActorComponent* Inventory = BrewingInventory::FindComponent(Controller.GetPawn());
    if (!Inventory || !IsSessionValid(Controller) || Phase != EBrewingPhase::Selecting)
    {
        SendView();
        return;
    }

    const int32 Index = Staged.IndexOfByPredicate([Slot, Id, ItemClass](const FStagedBrewingItem& Item)
    {
        return Item.View.Slot == Slot && Item.View.Id == Id && Item.View.ItemClass == ItemClass;
    });
    if (Index == INDEX_NONE)
    {
        SendView();
        return;
    }
    const bool bReturned = TryReturnIngredient(*Inventory, Index);
    SendView(bReturned ? FText::GetEmpty() : LOCTEXT("ReturnFull", "인벤토리에 빈 칸이 없어 재료를 회수할 수 없습니다."));
}

void ABrewingStation::ReturnIngredients(ADrunkenPlayerController& Controller)
{
    UActorComponent* Inventory = BrewingInventory::FindComponent(Controller.GetPawn());
    if (!Inventory || !IsSessionValid(Controller) || Phase != EBrewingPhase::Selecting)
    {
        SendView();
        return;
    }

    while (!Staged.IsEmpty() && TryReturnIngredient(*Inventory, 0))
    {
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
    if (ACharacter* Character = Cast<ACharacter>(Controller.GetPawn()))
    {
        if (UCharacterMovementComponent* Movement = Character->GetCharacterMovement())
        {
            BrewingMovement = Movement;
            SavedMovementMode = Movement->MovementMode;
            SavedCustomMovementMode = Movement->CustomMovementMode;
            Movement->DisableMovement();
            Character->ForceNetUpdate();
        }
    }
    UpdateStagedIngredientNames();
    const float Duration = Recipes[ActiveRecipe].Duration;
    GetWorldTimerManager().SetTimer(Timer, this, &ABrewingStation::FinishBrewing,
        FMath::IsFinite(Duration) ? FMath::Max(0.1f, Duration) : 5.0f, false);
    SendView();
}

void ABrewingStation::RestoreBrewingMovement()
{
    if (UCharacterMovementComponent* Movement = BrewingMovement.Get(); Movement && Movement->MovementMode == MOVE_None)
    {
        Movement->SetMovementMode(SavedMovementMode, SavedCustomMovementMode);
        Movement->GetOwner()->ForceNetUpdate();
    }
    BrewingMovement.Reset();
}

void ABrewingStation::FinishBrewing()
{
    check(HasAuthority() && Phase == EBrewingPhase::Brewing && Recipes.IsValidIndex(ActiveRecipe));
    RestoreBrewingMovement();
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
        UpdateStagedIngredientNames();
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
    UpdateStagedIngredientNames();
    SendView();
}

void ABrewingStation::OnResultRemoved(AActor* DestroyedActor)
{
    if (Result == DestroyedActor)
    {
        Result = nullptr;
        Phase = EBrewingPhase::Selecting;
        UpdateStagedIngredientNames();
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
            if (!Recipe.ResultClass || Recipe.Ingredients.IsEmpty() || Recipe.Ingredients.Num() > BrewingIngredientSlotCount)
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
        RestoreBrewingMovement();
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
    DOREPLIFETIME(ABrewingStation, StagedIngredientNames);
    DOREPLIFETIME(ABrewingStation, Phase);
}

#undef LOCTEXT_NAMESPACE
