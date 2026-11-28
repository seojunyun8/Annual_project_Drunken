#include "Housework/HouseworkWidgetBase.h"

#include "Blueprint/WidgetLayoutLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/TextBlock.h"
#include "Components/UniformGridPanel.h"
#include "GameFramework/PlayerController.h"
#include "Housework/HouseworkClothWidget.h"
#include "Housework/HouseworkDishImageWidget.h"
#include "Housework/HouseworkIngredientWidget.h"
#include "Housework/HouseworkNativeBase.h"
#include "InputCoreTypes.h"
#include "TimerManager.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

namespace HouseworkWidgetNative
{
bool ReadBool(const UObject* Object, const FName Name, const bool Fallback = false)
{
    if (const FBoolProperty* Property = Object ? FindFProperty<FBoolProperty>(Object->GetClass(), Name) : nullptr)
    {
        return Property->GetPropertyValue_InContainer(Object);
    }
    return Fallback;
}

double ReadNumber(const UObject* Object, const FName Name, const double Fallback)
{
    if (const FDoubleProperty* DoubleProperty = Object ? FindFProperty<FDoubleProperty>(Object->GetClass(), Name) : nullptr)
    {
        const double Value = DoubleProperty->GetPropertyValue_InContainer(Object);
        return Value > 0.0 ? Value : Fallback;
    }
    if (const FFloatProperty* FloatProperty = Object ? FindFProperty<FFloatProperty>(Object->GetClass(), Name) : nullptr)
    {
        const double Value = FloatProperty->GetPropertyValue_InContainer(Object);
        return Value > 0.0 ? Value : Fallback;
    }
    return Fallback;
}

int32 ReadInt(const UObject* Object, const FName Name, const int32 Fallback)
{
    if (const FIntProperty* Property = Object ? FindFProperty<FIntProperty>(Object->GetClass(), Name) : nullptr)
    {
        const int32 Value = Property->GetPropertyValue_InContainer(Object);
        return Value > 0 ? Value : Fallback;
    }
    return Fallback;
}

UObject* ReadObject(const UObject* Object, const FName Name)
{
    if (const FObjectPropertyBase* Property = Object ? FindFProperty<FObjectPropertyBase>(Object->GetClass(), Name) : nullptr)
    {
        return Property->GetObjectPropertyValue_InContainer(Object);
    }
    return nullptr;
}

void WriteBool(UObject* Object, const FName Name, const bool Value)
{
    if (FBoolProperty* Property = Object ? FindFProperty<FBoolProperty>(Object->GetClass(), Name) : nullptr)
    {
        Property->SetPropertyValue_InContainer(Object, Value);
    }
}

void WriteInt(UObject* Object, const FName Name, const int32 Value)
{
    if (FIntProperty* Property = Object ? FindFProperty<FIntProperty>(Object->GetClass(), Name) : nullptr)
    {
        Property->SetPropertyValue_InContainer(Object, Value);
    }
}

void WriteNumber(UObject* Object, const FName Name, const double Value)
{
    if (FDoubleProperty* DoubleProperty = Object ? FindFProperty<FDoubleProperty>(Object->GetClass(), Name) : nullptr)
    {
        DoubleProperty->SetPropertyValue_InContainer(Object, Value);
    }
    else if (FFloatProperty* FloatProperty = Object ? FindFProperty<FFloatProperty>(Object->GetClass(), Name) : nullptr)
    {
        FloatProperty->SetPropertyValue_InContainer(Object, static_cast<float>(Value));
    }
}

void SetFunctionObjectParameter(UFunction* Function, uint8* Params, const FName Name, UObject* Value)
{
    if (FObjectPropertyBase* Property = Function ? FindFProperty<FObjectPropertyBase>(Function, Name) : nullptr)
    {
        Property->SetObjectPropertyValue_InContainer(Params, Value);
    }
}
}

void UHouseworkWidgetBase::NativeConstruct()
{
    Super::NativeConstruct();
    RegisterWithOwningHousework();

    if (bNativeInitialized)
    {
        return;
    }
    bNativeInitialized = true;

    InitializeCooking();
    InitializeDishwashing();
    InitializeValve();
    InitializeLaundry();
}

void UHouseworkWidgetBase::NativeDestruct()
{
    if (bDishwashingScrubbing)
    {
        SetAllDishesScrubbing(false);
    }
    if (UWorld* World = GetWorld())
    {
        World->GetTimerManager().ClearTimer(CookingMemoryTimer);
        World->GetTimerManager().ClearTimer(CookingFeedbackTimer);
        World->GetTimerManager().ClearTimer(ValveCompletionTimer);
    }
    Super::NativeDestruct();
}

void UHouseworkWidgetBase::RegisterWithOwningHousework()
{
    if (AHouseworkNativeBase* Owner = Cast<AHouseworkNativeBase>(
        HouseworkWidgetNative::ReadObject(this, TEXT("OwningHousework"))))
    {
        Owner->RegisterActiveWidget(this);
    }
}

bool UHouseworkWidgetBase::BroadcastBlueprintDelegate(const FName DelegateName)
{
    const FMulticastDelegateProperty* Property = FindFProperty<FMulticastDelegateProperty>(GetClass(), DelegateName);
    if (!Property)
    {
        return false;
    }
    const void* ValueAddress = Property->ContainerPtrToValuePtr<void>(this);
    const FMulticastScriptDelegate* Delegate = Property->GetMulticastDelegate(ValueAddress);
    if (!Delegate || !Delegate->IsBound())
    {
        return false;
    }
    Delegate->ProcessMulticastDelegate<UObject>(nullptr);
    return true;
}

void UHouseworkWidgetBase::NotifyHouseworkCompleted()
{
    if (BroadcastBlueprintDelegate(TEXT("OnHouseworkCompleted")))
    {
        return;
    }

    AHouseworkNativeBase* Owner = Cast<AHouseworkNativeBase>(
        HouseworkWidgetNative::ReadObject(this, TEXT("OwningHousework")));
    APlayerController* Controller = GetOwningPlayer();
    if (Owner && Controller)
    {
        if (UFunction* Function = Controller->FindFunction(TEXT("Server_CompleteHousework")))
        {
            FStructOnScope Parameters(Function);
            HouseworkWidgetNative::SetFunctionObjectParameter(
                Function, Parameters.GetStructMemory(), TEXT("HouseworkOwner"), Owner);
            Controller->ProcessEvent(Function, Parameters.GetStructMemory());
            return;
        }
    }
    if (Owner)
    {
        Owner->CompleteHousework();
    }
}

void UHouseworkWidgetBase::NotifyHouseworkCancelled()
{
    AHouseworkNativeBase* Owner = Cast<AHouseworkNativeBase>(
        HouseworkWidgetNative::ReadObject(this, TEXT("OwningHousework")));
    const bool bHandledByBlueprint = BroadcastBlueprintDelegate(TEXT("OnHouseworkCancelled"));
    if (Owner)
    {
        Owner->CancelHousework();
    }
    else if (!bHandledByBlueprint)
    {
        RemoveFromParent();
    }
}

void UHouseworkWidgetBase::InitializeCooking()
{
    UUniformGridPanel* SelectionGrid = Cast<UUniformGridPanel>(GetWidgetFromName(TEXT("UniformGridPanel_Selection")));
    UHorizontalBox* RecipeBox = Cast<UHorizontalBox>(GetWidgetFromName(TEXT("HorizontalBox_recipe")));
    if (!SelectionGrid || !RecipeBox)
    {
        return;
    }

    bCookingMode = true;
    IngredientWidgetClass = LoadClass<UHouseworkIngredientWidget>(
        nullptr, TEXT("/Game/HouseWork/Cooking/WBP_Ingredient.WBP_Ingredient_C"));
    if (!IngredientWidgetClass)
    {
        return;
    }

    CookingIngredients.Reset();
    if (const UEnum* IngredientEnum = LoadObject<UEnum>(
        nullptr, TEXT("/Game/HouseWork/Cooking/E_Ingredient.E_Ingredient")))
    {
        for (int32 Index = 0; Index < IngredientEnum->NumEnums(); ++Index)
        {
            const int64 Value = IngredientEnum->GetValueByIndex(Index);
            const FString Name = IngredientEnum->GetNameStringByIndex(Index);
            if (Value >= 0 && Value <= MAX_uint8 && !Name.EndsWith(TEXT("MAX")) && !Name.EndsWith(TEXT("_MAX")))
            {
                CookingIngredients.Add(static_cast<uint8>(Value));
            }
        }
    }
    if (CookingIngredients.Num() == 0)
    {
        for (uint8 Index = 0; Index < 10; ++Index)
        {
            CookingIngredients.Add(Index);
        }
    }

    SelectionGrid->ClearChildren();
    for (int32 Index = 0; Index < CookingIngredients.Num(); ++Index)
    {
        if (UHouseworkIngredientWidget* Ingredient = MakeIngredientWidget(CookingIngredients[Index], true))
        {
            SelectionGrid->AddChildToUniformGrid(Ingredient, Index / 5, Index % 5);
        }
    }
    StartCookingRound();
}

UHouseworkIngredientWidget* UHouseworkWidgetBase::MakeIngredientWidget(
    const uint8 Ingredient, const bool bSelectable)
{
    UHouseworkIngredientWidget* Widget = IngredientWidgetClass
        ? CreateWidget<UHouseworkIngredientWidget>(GetOwningPlayer(), IngredientWidgetClass)
        : nullptr;
    if (!Widget)
    {
        return nullptr;
    }
    Widget->SetIngredient(Ingredient);
    Widget->SetIsEnabled(bSelectable);
    if (bSelectable)
    {
        Widget->OnIngredientSelectedNative.AddUObject(this, &UHouseworkWidgetBase::HandleIngredientSelected);
    }
    return Widget;
}

void UHouseworkWidgetBase::StartCookingRound()
{
    if (!bCookingMode || CookingIngredients.Num() == 0)
    {
        return;
    }
    if (UWorld* World = GetWorld())
    {
        World->GetTimerManager().ClearTimer(CookingMemoryTimer);
        World->GetTimerManager().ClearTimer(CookingFeedbackTimer);
    }

    CookingRecipe = CookingIngredients;
    for (int32 Index = CookingRecipe.Num() - 1; Index > 0; --Index)
    {
        CookingRecipe.Swap(Index, FMath::RandRange(0, Index));
    }
    const int32 RecipeLength = FMath::Clamp(
        HouseworkWidgetNative::ReadInt(this, TEXT("RecipeLength"), 4), 1, CookingRecipe.Num());
    CookingRecipe.SetNum(RecipeLength);
    CookingPlayerSequence.Reset();
    CookingInputIndex = 0;
    bCookingCanSelect = false;
    bCookingCompleting = false;
    HouseworkWidgetNative::WriteInt(this, TEXT("CurrentInputIndex"), 0);
    HouseworkWidgetNative::WriteBool(this, TEXT("bCanSelect"), false);

    if (UHorizontalBox* RecipeBox = Cast<UHorizontalBox>(GetWidgetFromName(TEXT("HorizontalBox_recipe"))))
    {
        RecipeBox->ClearChildren();
        RecipeBox->SetVisibility(ESlateVisibility::Visible);
        for (const uint8 Ingredient : CookingRecipe)
        {
            if (UHouseworkIngredientWidget* Widget = MakeIngredientWidget(Ingredient, false))
            {
                RecipeBox->AddChild(Widget);
            }
        }
    }
    if (UHorizontalBox* PlayerBox = Cast<UHorizontalBox>(GetWidgetFromName(TEXT("HorizontalBox_PlayerSelction"))))
    {
        PlayerBox->ClearChildren();
    }
    if (UCanvasPanel* Selection = Cast<UCanvasPanel>(GetWidgetFromName(TEXT("CanvasPanel_Selection"))))
    {
        Selection->SetVisibility(ESlateVisibility::Collapsed);
        Selection->SetIsEnabled(false);
    }
    if (UTextBlock* Result = Cast<UTextBlock>(GetWidgetFromName(TEXT("TextBlock_Result"))))
    {
        Result->SetVisibility(ESlateVisibility::Collapsed);
    }

    if (UWorld* World = GetWorld())
    {
        const float ShowTime = static_cast<float>(
            HouseworkWidgetNative::ReadNumber(this, TEXT("RecipeShowTime"), 5.0));
        World->GetTimerManager().SetTimer(
            CookingMemoryTimer, this, &UHouseworkWidgetBase::BeginCookingSelection, ShowTime, false);
    }
}

void UHouseworkWidgetBase::BeginCookingSelection()
{
    if (UHorizontalBox* RecipeBox = Cast<UHorizontalBox>(GetWidgetFromName(TEXT("HorizontalBox_recipe"))))
    {
        RecipeBox->SetVisibility(ESlateVisibility::Collapsed);
    }
    if (UCanvasPanel* Selection = Cast<UCanvasPanel>(GetWidgetFromName(TEXT("CanvasPanel_Selection"))))
    {
        Selection->SetVisibility(ESlateVisibility::Visible);
        Selection->SetIsEnabled(true);
    }
    bCookingCanSelect = true;
    HouseworkWidgetNative::WriteBool(this, TEXT("bCanSelect"), true);
}

void UHouseworkWidgetBase::HandleIngredientSelected(const uint8 Ingredient)
{
    if (!bCookingCanSelect || bCookingCompleting || !CookingRecipe.IsValidIndex(CookingInputIndex))
    {
        return;
    }

    UTextBlock* Result = Cast<UTextBlock>(GetWidgetFromName(TEXT("TextBlock_Result")));
    UCanvasPanel* Selection = Cast<UCanvasPanel>(GetWidgetFromName(TEXT("CanvasPanel_Selection")));
    if (Ingredient != CookingRecipe[CookingInputIndex])
    {
        bCookingCanSelect = false;
        HouseworkWidgetNative::WriteBool(this, TEXT("bCanSelect"), false);
        if (Selection)
        {
            Selection->SetIsEnabled(false);
        }
        if (Result)
        {
            Result->SetText(FText::FromString(TEXT("틀렸습니다. 다시 선택하세요.")));
            Result->SetVisibility(ESlateVisibility::Visible);
        }
        if (UWorld* World = GetWorld())
        {
            World->GetTimerManager().SetTimer(
                CookingFeedbackTimer, this, &UHouseworkWidgetBase::ResetCookingAfterFailure, 1.0f, false);
        }
        return;
    }

    CookingPlayerSequence.Add(Ingredient);
    ++CookingInputIndex;
    HouseworkWidgetNative::WriteInt(this, TEXT("CurrentInputIndex"), CookingInputIndex);
    if (UHorizontalBox* PlayerBox = Cast<UHorizontalBox>(GetWidgetFromName(TEXT("HorizontalBox_PlayerSelction"))))
    {
        if (UHouseworkIngredientWidget* Widget = MakeIngredientWidget(Ingredient, false))
        {
            PlayerBox->AddChild(Widget);
        }
    }

    if (CookingInputIndex >= CookingRecipe.Num())
    {
        bCookingCanSelect = false;
        bCookingCompleting = true;
        HouseworkWidgetNative::WriteBool(this, TEXT("bCanSelect"), false);
        if (Selection)
        {
            Selection->SetIsEnabled(false);
        }
        if (Result)
        {
            Result->SetText(FText::FromString(TEXT("성공!")));
            Result->SetVisibility(ESlateVisibility::Visible);
        }
        if (UWorld* World = GetWorld())
        {
            World->GetTimerManager().SetTimer(
                CookingFeedbackTimer, this, &UHouseworkWidgetBase::FinishCookingSuccess, 1.0f, false);
        }
    }
}

void UHouseworkWidgetBase::ResetCookingAfterFailure()
{
    CookingPlayerSequence.Reset();
    CookingInputIndex = 0;
    bCookingCanSelect = true;
    HouseworkWidgetNative::WriteInt(this, TEXT("CurrentInputIndex"), 0);
    HouseworkWidgetNative::WriteBool(this, TEXT("bCanSelect"), true);
    if (UHorizontalBox* PlayerBox = Cast<UHorizontalBox>(GetWidgetFromName(TEXT("HorizontalBox_PlayerSelction"))))
    {
        PlayerBox->ClearChildren();
    }
    if (UCanvasPanel* Selection = Cast<UCanvasPanel>(GetWidgetFromName(TEXT("CanvasPanel_Selection"))))
    {
        Selection->SetIsEnabled(true);
    }
    if (UTextBlock* Result = Cast<UTextBlock>(GetWidgetFromName(TEXT("TextBlock_Result"))))
    {
        Result->SetVisibility(ESlateVisibility::Collapsed);
    }
}

void UHouseworkWidgetBase::FinishCookingSuccess()
{
    NotifyHouseworkCompleted();
}

void UHouseworkWidgetBase::InitializeDishwashing()
{
    TArray<UWidget*> Widgets;
    WidgetTree->GetAllWidgets(Widgets);
    for (UWidget* Widget : Widgets)
    {
        if (UHouseworkDishImageWidget* Dish = Cast<UHouseworkDishImageWidget>(Widget))
        {
            DishWidgets.Add(Dish);
            Dish->OnDishClearedNative.AddUObject(this, &UHouseworkWidgetBase::HandleDishCleared);
        }
    }
    if (DishWidgets.Num() == 0)
    {
        return;
    }
    bDishwashingMode = true;
    if (UWidget* Scrubber = GetWidgetFromName(TEXT("Scrubber")))
    {
        Scrubber->SetVisibility(ESlateVisibility::HitTestInvisible);
    }
    CompletedDishCount = 0;
    HouseworkWidgetNative::WriteInt(this, TEXT("CompletedDishCount"), 0);
    HouseworkWidgetNative::WriteInt(this, TEXT("TotalDishCount"), DishWidgets.Num());
}

void UHouseworkWidgetBase::SetAllDishesScrubbing(const bool bScrubbing)
{
    bDishwashingScrubbing = bScrubbing;
    for (const TWeakObjectPtr<UHouseworkDishImageWidget>& Dish : DishWidgets)
    {
        if (Dish.IsValid())
        {
            Dish->SetScrubbing(bScrubbing);
        }
    }
    HouseworkWidgetNative::WriteBool(this, TEXT("IsScrubbing"), bScrubbing);
}

void UHouseworkWidgetBase::ScrubDishesAt(const FVector2D& ScreenPosition)
{
    for (const TWeakObjectPtr<UHouseworkDishImageWidget>& Entry : DishWidgets)
    {
        if (UHouseworkDishImageWidget* Dish = Entry.Get())
        {
            Dish->ScrubAtScreenPosition(ScreenPosition);
        }
    }
}

void UHouseworkWidgetBase::HandleDishCleared(UHouseworkDishImageWidget* Dish)
{
    ++CompletedDishCount;
    HouseworkWidgetNative::WriteInt(this, TEXT("CompletedDishCount"), CompletedDishCount);
    if (!bDishwashingCompleted && CompletedDishCount >= DishWidgets.Num())
    {
        bDishwashingCompleted = true;
        SetAllDishesScrubbing(false);
        // Finish on the owning world tick after Slate delivers the final stroke.
        if (UWorld* World = GetWorld())
        {
            World->GetTimerManager().SetTimerForNextTick(this, &UHouseworkWidgetBase::NotifyHouseworkCompleted);
        }
    }
}

void UHouseworkWidgetBase::InitializeValve()
{
    if (UButton* ValveButton = Cast<UButton>(GetWidgetFromName(TEXT("Button_Valve"))))
    {
        bValveMode = true;
        ValveCurrentAngle = HouseworkWidgetNative::ReadNumber(this, TEXT("CurrentAngle"), 0.0);
        ValveTargetAngle = HouseworkWidgetNative::ReadNumber(this, TEXT("TargertAngle"), 90.0);
        ValveButton->SetRenderTransformAngle(static_cast<float>(ValveCurrentAngle));
        ValveButton->OnClicked.RemoveDynamic(this, &UHouseworkWidgetBase::StartValveRotation);
        ValveButton->OnClicked.AddDynamic(this, &UHouseworkWidgetBase::StartValveRotation);
    }

    if (UHouseworkWidgetBase* Valve = Cast<UHouseworkWidgetBase>(GetWidgetFromName(TEXT("WBP_Valve"))))
    {
        Valve->SetCompletionTarget(this);
    }
}

void UHouseworkWidgetBase::SetCompletionTarget(UHouseworkWidgetBase* InTarget)
{
    CompletionTarget = InTarget;
}

void UHouseworkWidgetBase::StartValveRotation()
{
    if (bValveMode && !bValveCompletionQueued)
    {
        bValveRotating = true;
        HouseworkWidgetNative::WriteBool(this, TEXT("IsRotating"), true);
    }
}

void UHouseworkWidgetBase::FinishValveRotation()
{
    HouseworkWidgetNative::WriteBool(this, TEXT("RotatedComplete"), true);
    if (CompletionTarget.IsValid())
    {
        CompletionTarget->NotifyHouseworkCompleted();
    }
    else
    {
        NotifyHouseworkCompleted();
    }
}

void UHouseworkWidgetBase::InitializeLaundry()
{
    ClothWidgets.Reset();
    for (int32 Index = 1; Index <= 8; ++Index)
    {
        const FName WidgetName(*FString::Printf(TEXT("WBP_Cloth%d"), Index));
        if (UHouseworkClothWidget* Cloth = Cast<UHouseworkClothWidget>(GetWidgetFromName(WidgetName)))
        {
            ClothWidgets.Add(Cloth);
            Cloth->SetLaundryOwner(this);
        }
    }
    if (ClothWidgets.Num() > 0 && GetWidgetFromName(TEXT("WashingMachineCircle")))
    {
        bLaundryMode = true;
        InsertedClothCount = 0;
        HouseworkWidgetNative::WriteInt(this, TEXT("InsertedCount"), 0);
        if (UWidget* ClearText = GetWidgetFromName(TEXT("TextBlock_Clear")))
        {
            ClearText->SetVisibility(ESlateVisibility::Collapsed);
        }
    }
}

void UHouseworkWidgetBase::RegisterClothInserted(UUserWidget* ClothItem)
{
    if (bLaundryCompleted || !IsValid(ClothItem)
        || HouseworkWidgetNative::ReadBool(ClothItem, TEXT("bInserted")))
    {
        return;
    }

    int32 RequiredClothCount = 0;
    if (WidgetTree)
    {
        TArray<UWidget*> AllWidgets;
        WidgetTree->GetAllWidgets(AllWidgets);
        for (const UWidget* Widget : AllWidgets)
        {
            if (Widget && Widget->GetClass()->GetName().Contains(TEXT("WBP_LaundryItem")))
            {
                ++RequiredClothCount;
            }
        }
    }
    if (RequiredClothCount <= 0)
    {
        RequiredClothCount = ClothWidgets.Num();
    }
    if (RequiredClothCount <= 0)
    {
        RequiredClothCount = HouseworkWidgetNative::ReadInt(
            this, TEXT("RequiredClothCount"), 8);
    }

    HouseworkWidgetNative::WriteBool(ClothItem, TEXT("bInserted"), true);
    ClothItem->SetIsEnabled(false);
    ClothItem->SetVisibility(ESlateVisibility::Collapsed);

    ++InsertedClothCount;
    HouseworkWidgetNative::WriteInt(this, TEXT("InsertedCount"), InsertedClothCount);
    if (InsertedClothCount >= RequiredClothCount)
    {
        FinishLaundry();
    }
}

void UHouseworkWidgetBase::FinishLaundry()
{
    if (bLaundryCompleted)
    {
        return;
    }

    bLaundryCompleted = true;
    if (UWidget* ClearText = GetWidgetFromName(TEXT("TextBlock_Clear")))
    {
        ClearText->SetVisibility(ESlateVisibility::Visible);
    }
    NotifyHouseworkCompleted();
}

void UHouseworkWidgetBase::CheckLaundryClothInside(UHouseworkClothWidget* Cloth)
{
    if (!bLaundryMode || bLaundryCompleted || !Cloth || Cloth->IsInserted())
    {
        return;
    }

    UWidget* Machine = GetWidgetFromName(TEXT("WashingMachineCircle"));
    UCanvasPanelSlot* MachineSlot = Machine ? Cast<UCanvasPanelSlot>(Machine->Slot) : nullptr;
    UCanvasPanelSlot* ClothSlot = Cast<UCanvasPanelSlot>(Cloth->Slot);
    if (!MachineSlot || !ClothSlot)
    {
        return;
    }

    FVector2D MachineSize = MachineSlot->GetSize();
    FVector2D ClothSize = ClothSlot->GetSize();
    if (MachineSize.IsNearlyZero())
    {
        MachineSize = Machine->GetCachedGeometry().GetLocalSize();
    }
    if (ClothSize.IsNearlyZero())
    {
        ClothSize = Cloth->GetCachedGeometry().GetLocalSize();
    }
    const FVector2D MachineCenter = MachineSlot->GetPosition() + MachineSize * 0.5;
    const FVector2D ClothCenter = ClothSlot->GetPosition() + ClothSize * 0.5;
    // The original Blueprint used a fixed 200-unit acceptance distance. Using the
    // rendered machine radius here made the valid drop area vary with DPI/layout.
    constexpr double LaundryInsertionDistance = 200.0;
    if (FVector2D::Distance(MachineCenter, ClothCenter) > LaundryInsertionDistance)
    {
        return;
    }

    Cloth->SetInserted(true);
    ClothSlot->SetPosition(MachineCenter - ClothSize * 0.5);
    ++InsertedClothCount;
    HouseworkWidgetNative::WriteInt(this, TEXT("InsertedCount"), InsertedClothCount);
    if (InsertedClothCount >= ClothWidgets.Num())
    {
        FinishLaundry();
    }
}

FReply UHouseworkWidgetBase::NativeOnPreviewMouseButtonDown(
    const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
    if (bDishwashingMode && !bDishwashingCompleted && InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
    {
        SetAllDishesScrubbing(true);
        ScrubDishesAt(InMouseEvent.GetScreenSpacePosition());
        return FReply::Handled().CaptureMouse(TakeWidget());
    }
    return Super::NativeOnPreviewMouseButtonDown(InGeometry, InMouseEvent);
}

FReply UHouseworkWidgetBase::NativeOnMouseButtonUp(
    const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
    if (bDishwashingScrubbing && InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
    {
        SetAllDishesScrubbing(false);
        return FReply::Handled().ReleaseMouseCapture();
    }
    return Super::NativeOnMouseButtonUp(InGeometry, InMouseEvent);
}

FReply UHouseworkWidgetBase::NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
    if (bDishwashingScrubbing)
    {
        // Slate delivers drag events to the widget that captured the mouse.
        ScrubDishesAt(InMouseEvent.GetScreenSpacePosition());
        return FReply::Handled();
    }
    return Super::NativeOnMouseMove(InGeometry, InMouseEvent);
}

void UHouseworkWidgetBase::NativeOnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent)
{
    if (bDishwashingScrubbing)
    {
        SetAllDishesScrubbing(false);
    }
    Super::NativeOnMouseCaptureLost(CaptureLostEvent);
}

void UHouseworkWidgetBase::NativeTick(const FGeometry& MyGeometry, const float InDeltaTime)
{
    Super::NativeTick(MyGeometry, InDeltaTime);

    if (bDishwashingMode)
    {
        UWidget* Scrubber = GetWidgetFromName(TEXT("Scrubber"));
        UCanvasPanelSlot* ScrubberSlot = Scrubber ? Cast<UCanvasPanelSlot>(Scrubber->Slot) : nullptr;
        if (ScrubberSlot && Scrubber->GetParent())
        {
            const FGeometry& CanvasGeometry = Scrubber->GetParent()->GetCachedGeometry();
            const FVector2D CursorPosition = CanvasGeometry.AbsoluteToLocal(UWidgetLayoutLibrary::GetMousePositionOnPlatform());
            ScrubberSlot->SetPosition(CursorPosition - CanvasGeometry.GetLocalSize() * ScrubberSlot->GetAnchors().Minimum);
        }
    }

    if (bValveMode && bValveRotating)
    {
        ValveCurrentAngle = FMath::FInterpTo(
            ValveCurrentAngle, ValveTargetAngle, InDeltaTime, 6.0);
        HouseworkWidgetNative::WriteNumber(this, TEXT("CurrentAngle"), ValveCurrentAngle);
        if (UButton* ValveButton = Cast<UButton>(GetWidgetFromName(TEXT("Button_Valve"))))
        {
            ValveButton->SetRenderTransformAngle(static_cast<float>(ValveCurrentAngle));
        }
        if (FMath::IsNearlyEqual(ValveCurrentAngle, ValveTargetAngle, 0.05))
        {
            ValveCurrentAngle = ValveTargetAngle;
            bValveRotating = false;
            bValveCompletionQueued = true;
            HouseworkWidgetNative::WriteNumber(this, TEXT("CurrentAngle"), ValveTargetAngle);
            HouseworkWidgetNative::WriteBool(this, TEXT("IsRotating"), false);
            if (UWorld* World = GetWorld())
            {
                World->GetTimerManager().SetTimer(
                    ValveCompletionTimer, this, &UHouseworkWidgetBase::FinishValveRotation, 1.5f, false);
            }
        }
    }
}
