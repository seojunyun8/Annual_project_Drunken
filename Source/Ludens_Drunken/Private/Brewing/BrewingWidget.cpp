#include "BrewingWidget.h"

#include "Blueprint/GameViewportSubsystem.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/World.h"
#include "Housework/DrunkenPlayerController.h"
#include "Styling/CoreStyle.h"

#define LOCTEXT_NAMESPACE "BrewingWidget"

namespace
{
    UTextBlock* MakeLabel(UWidgetTree& Tree, const FText& Text, const int32 FontSize)
    {
        UTextBlock* Label = Tree.ConstructWidget<UTextBlock>();
        Label->SetText(Text);
        Label->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), FontSize));
        Label->SetJustification(ETextJustify::Center);
        return Label;
    }

    void SetIcon(UImage* Image, UTexture2D* Texture)
    {
        if (Image)
        {
            // Keep the slot's designer layout even when no item is present.
            Image->SetBrushFromTexture(Texture);
            Image->SetVisibility(Texture ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
        }
    }
}

void UBrewingSlotButton::BindSlot(UBrewingWidget& Widget, const EBrewingAction Action, const int32 SlotIndex)
{
    OwnerWidget = &Widget;
    SlotAction = Action;
    ItemSlot = SlotIndex;
    InitIsFocusable(false);
    OnClicked.AddDynamic(this, &UBrewingSlotButton::ClickSlot);
}

void UBrewingSlotButton::ClickSlot()
{
    if (UBrewingWidget* Widget = OwnerWidget.Get())
    {
        Widget->SelectItemSlot(SlotAction, ItemSlot);
    }
}

UBrewingWidget::UBrewingWidget(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer)
{
    SetIsFocusable(true);
}

void UBrewingWidget::NativeOnInitialized()
{
    Super::NativeOnInitialized();
    ADrunkenPlayerController* Controller = GetOwningPlayer<ADrunkenPlayerController>();
    if (!Controller)
    {
        return;
    }
    UOverlay* Root = WidgetTree->ConstructWidget<UOverlay>();
    WidgetTree->RootWidget = Root;

    const FBrewingScreenClasses& Screens = Controller->GetBrewingScreens();
    if (Screens.Craft)
    {
        CraftScreen = CreateWidget<UUserWidget>(Controller, Screens.Craft);
    }
    if (Screens.Result)
    {
        ResultScreen = CreateWidget<UUserWidget>(Controller, Screens.Result);
    }
    InventorySlotClass = Screens.InventorySlot;
    for (UUserWidget* Screen : { CraftScreen.Get(), ResultScreen.Get() })
    {
        if (Screen)
        {
            UOverlaySlot* ScreenSlot = Root->AddChildToOverlay(Screen);
            ScreenSlot->SetHorizontalAlignment(HAlign_Fill);
            ScreenSlot->SetVerticalAlignment(VAlign_Fill);
        }
    }

    if (CraftScreen)
    {
        if (UWidget* LegacyInstruction = CraftScreen->GetWidgetFromName(TEXT("TextBlock_155")))
        {
            LegacyInstruction->SetVisibility(ESlateVisibility::Collapsed);
        }
        StartButton = Cast<UButton>(CraftScreen->GetWidgetFromName(TEXT("Btn_Craft")));
        ReturnButton = Cast<UButton>(CraftScreen->GetWidgetFromName(TEXT("Btn_Clear")));
        if (StartButton)
        {
            StartButton->OnClicked.AddDynamic(this, &UBrewingWidget::Start);
        }
        if (ReturnButton)
        {
            ReturnButton->OnClicked.AddDynamic(this, &UBrewingWidget::Return);
        }
        for (const FName Name : { FName(TEXT("WBP_CraftSlot")), FName(TEXT("WBP_CraftSlot_1")), FName(TEXT("WBP_CraftSlot_2")) })
        {
            if (UWidget* CraftSlot = CraftScreen->GetWidgetFromName(Name))
            {
                CraftSlot->SetVisibility(ESlateVisibility::Collapsed);
            }
        }
    }
    if (ResultScreen)
    {
        ResultIcon = Cast<UImage>(ResultScreen->GetWidgetFromName(TEXT("Img_Result")));
        if (UWidget* Confirm = ResultScreen->GetWidgetFromName(TEXT("Btn_OK")))
        {
            Confirm->SetVisibility(ESlateVisibility::Collapsed);
        }
    }

    UBorder* Footer = WidgetTree->ConstructWidget<UBorder>();
    Footer->SetBrushColor(FLinearColor(0.045f, 0.025f, 0.025f, 1.0f));
    Footer->SetPadding(FMargin(22, 12));
    UOverlaySlot* FooterSlot = Root->AddChildToOverlay(Footer);
    FooterSlot->SetHorizontalAlignment(HAlign_Center);
    FooterSlot->SetVerticalAlignment(VAlign_Bottom);
    FooterSlot->SetPadding(FMargin(16, 0, 16, 42));

    UVerticalBox* Controls = WidgetTree->ConstructWidget<UVerticalBox>();
    USizeBox* PanelSize = WidgetTree->ConstructWidget<USizeBox>();
    PanelSize->SetMinDesiredWidth(340);
    PanelSize->SetMaxDesiredWidth(640);
    PanelSize->AddChild(Controls);
    Footer->AddChild(PanelSize);

    RecipeText = MakeLabel(*WidgetTree, FText::GetEmpty(), 24);
    RecipeText->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.81f, 0.53f)));
    RecipeText->SetAutoWrapText(true);
    Controls->AddChildToVerticalBox(RecipeText)->SetPadding(FMargin(0, 0, 0, 6));
    StagedSlots = WidgetTree->ConstructWidget<UHorizontalBox>();
    UVerticalBoxSlot* StagedRow = Controls->AddChildToVerticalBox(StagedSlots);
    StagedRow->SetHorizontalAlignment(HAlign_Center);
    StagedRow->SetPadding(FMargin(0, 0, 0, 8));
    StatusText = MakeLabel(*WidgetTree, FText::GetEmpty(), 18);
    StatusText->SetAutoWrapText(true);
    Controls->AddChildToVerticalBox(StatusText);

    UScrollBox* Scroll = WidgetTree->ConstructWidget<UScrollBox>();
    Scroll->SetOrientation(Orient_Horizontal);
    USizeBox* InventorySize = WidgetTree->ConstructWidget<USizeBox>();
    InventorySize->SetMaxDesiredWidth(640);
    InventorySize->AddChild(Scroll);
    Controls->AddChildToVerticalBox(InventorySize)->SetPadding(FMargin(0, 8, 0, 0));
    InventorySlots = WidgetTree->ConstructWidget<UHorizontalBox>();
    Scroll->AddChild(InventorySlots);

    CollectButton = WidgetTree->ConstructWidget<UButton>();
    CollectButton->AddChild(MakeLabel(*WidgetTree, LOCTEXT("Collect", "완성된 술 받기"), 18));
    CollectButton->OnClicked.AddDynamic(this, &UBrewingWidget::Collect);
    UVerticalBoxSlot* CollectSlot = Controls->AddChildToVerticalBox(CollectButton);
    CollectSlot->SetHorizontalAlignment(HAlign_Center);
    CollectSlot->SetPadding(FMargin(0, 8, 0, 0));

    UTextBlock* CloseHint = MakeLabel(*WidgetTree, LOCTEXT("CloseHint", "E · 닫기"), 15);
    CloseHint->SetVisibility(ESlateVisibility::HitTestInvisible);
    Controls->AddChildToVerticalBox(CloseHint)->SetPadding(FMargin(0, 8, 0, 0));
}

void UBrewingWidget::HideGameplayHud()
{
    TArray<UUserWidget*> ViewportWidgets;
    UWidgetBlueprintLibrary::GetAllWidgetsOfClass(this, ViewportWidgets, UUserWidget::StaticClass());
    for (UUserWidget* Widget : ViewportWidgets)
    {
        HideGameplayWidget(Widget, nullptr);
    }
    if (UGameViewportSubsystem* Viewport = UGameViewportSubsystem::Get(GetWorld()))
    {
        GameplayWidgetAddedHandle = Viewport->OnWidgetAdded.AddUObject(this, &UBrewingWidget::HideGameplayWidget);
    }
}

void UBrewingWidget::HideGameplayWidget(UWidget* Widget, ULocalPlayer* Player)
{
    UUserWidget* Hud = Cast<UUserWidget>(Widget);
    if (!Hud || (Player && Player != GetOwningLocalPlayer()) || Hud->GetOwningPlayer() != GetOwningPlayer())
    {
        return;
    }

    static const FName InventoryClassName(TEXT("WBP_Inventory_C"));
    static const FName InteractClassName(TEXT("WBP_Interact_C"));
    for (const UClass* Class = Hud->GetClass(); Class; Class = Class->GetSuperClass())
    {
        if (Class->GetFName() == InventoryClassName || Class->GetFName() == InteractClassName)
        {
            const TWeakObjectPtr<UUserWidget> Key(Hud);
            HiddenGameplayWidgets.FindOrAdd(Key, Hud->GetVisibility());
            Hud->SetVisibility(ESlateVisibility::Collapsed);
            return;
        }
    }
}

void UBrewingWidget::RestoreGameplayHud()
{
    if (GameplayWidgetAddedHandle.IsValid())
    {
        if (UGameViewportSubsystem* Viewport = UGameViewportSubsystem::Get(GetWorld()))
        {
            Viewport->OnWidgetAdded.Remove(GameplayWidgetAddedHandle);
        }
        GameplayWidgetAddedHandle.Reset();
    }
    for (const auto& Entry : HiddenGameplayWidgets)
    {
        if (UUserWidget* Hud = Entry.Key.Get(); Hud && Hud->GetVisibility() == ESlateVisibility::Collapsed)
        {
            Hud->SetVisibility(Entry.Value);
        }
    }
    HiddenGameplayWidgets.Reset();
}

void UBrewingWidget::NativeDestruct()
{
    RestoreGameplayHud();
    Super::NativeDestruct();
}

void UBrewingWidget::ApplyView(const FBrewingView& NewView)
{
    View = NewView;
    bRequestPending = false;
    LastShownSeconds = INDEX_NONE;
    LocalFinishTime = GetWorld()->GetTimeSeconds() + View.TimeRemaining;

    RecipeText->SetText(View.RecipeHint);
    RecipeText->SetVisibility(View.RecipeHint.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
    if (CraftScreen)
    {
        CraftScreen->SetVisibility(View.Phase != EBrewingPhase::Ready ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
    }
    if (ResultScreen)
    {
        ResultScreen->SetVisibility(View.Phase == EBrewingPhase::Ready ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
    }

    RefreshStagedSlots();
    SetIcon(ResultIcon, View.Result.Icon);
    RefreshInventory();
    RefreshButtons();

    if (View.Phase == EBrewingPhase::Brewing)
    {
        RefreshCountdown();
    }
    else if (!View.Status.IsEmpty())
    {
        StatusText->SetText(View.Status);
    }
    else if (View.Phase == EBrewingPhase::Ready)
    {
        StatusText->SetText(LOCTEXT("Finished", "제조가 끝났습니다."));
    }
    else if (View.Inventory.IsEmpty() && !View.bCanStart)
    {
        StatusText->SetText(LOCTEXT("Empty", "올릴 수 있는 재료가 없습니다. 조합에 필요한 재료를 가져오세요."));
    }
    else
    {
        StatusText->SetText(View.bCanStart ? LOCTEXT("CanStart", "제조를 시작할 수 있습니다.")
            : LOCTEXT("Pick", "제조대에 올릴 재료를 누르세요."));
    }
}

void UBrewingWidget::RefreshInventory()
{
    InventorySlots->ClearChildren();
    for (int32 Index = 0; Index < View.Inventory.Num(); ++Index)
    {
        const FBrewingItemView& Item = View.Inventory[Index];
        UBrewingSlotButton* Button = WidgetTree->ConstructWidget<UBrewingSlotButton>();
        Button->BindSlot(*this, EBrewingAction::Place, Item.Slot);
        Button->SetToolTipText(Item.Name);

        UVerticalBox* ItemBox = WidgetTree->ConstructWidget<UVerticalBox>();
        Button->AddChild(ItemBox);
        if (Item.Icon && InventorySlotClass)
        {
            UUserWidget* ItemSlot = CreateWidget<UUserWidget>(GetOwningPlayer(), InventorySlotClass);
            SetIcon(Cast<UImage>(ItemSlot->GetWidgetFromName(TEXT("Img_Slot"))), Item.Icon);
            ItemSlot->SetVisibility(ESlateVisibility::HitTestInvisible);
            USizeBox* Size = WidgetTree->ConstructWidget<USizeBox>();
            Size->SetWidthOverride(46);
            Size->SetHeightOverride(46);
            Size->AddChild(ItemSlot);
            ItemBox->AddChildToVerticalBox(Size)->SetHorizontalAlignment(HAlign_Center);
        }
        const FText Label = Item.Name.IsEmpty() ? FText::AsNumber(Item.Slot + 1) : Item.Name;
        ItemBox->AddChildToVerticalBox(MakeLabel(*WidgetTree, Label, 16));
        InventorySlots->AddChildToHorizontalBox(Button)->SetPadding(FMargin(4, 0));
    }
    InventorySlots->SetVisibility(View.Inventory.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
}

void UBrewingWidget::RefreshStagedSlots()
{
    StagedSlots->ClearChildren();
    const bool bShowSlots = View.Phase != EBrewingPhase::Ready;
    StagedSlots->SetVisibility(bShowSlots ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
    if (!bShowSlots)
    {
        return;
    }

    for (int32 SlotIndex = 0; SlotIndex < BrewingIngredientSlotCount; ++SlotIndex)
    {
        const FBrewingItemView* Item = View.Ingredients.FindByPredicate(
            [SlotIndex](const FBrewingItemView& Entry) { return Entry.Slot == SlotIndex; });
        UBorder* Card = WidgetTree->ConstructWidget<UBorder>();
        Card->SetBrushColor(Item ? FLinearColor(0.22f, 0.11f, 0.04f, 1.0f) : FLinearColor(0.085f, 0.055f, 0.04f, 1.0f));
        Card->SetPadding(FMargin(8, 4));

        UVerticalBox* Content = WidgetTree->ConstructWidget<UVerticalBox>();
        Card->AddChild(Content);
        USizeBox* IconSize = WidgetTree->ConstructWidget<USizeBox>();
        IconSize->SetWidthOverride(44);
        IconSize->SetHeightOverride(44);
        UImage* Icon = WidgetTree->ConstructWidget<UImage>();
        Icon->SetColorAndOpacity(FLinearColor::White);
        SetIcon(Icon, Item ? Item->Icon.Get() : nullptr);
        IconSize->AddChild(Icon);
        Content->AddChildToVerticalBox(IconSize)->SetHorizontalAlignment(HAlign_Center);
        const FText Label = Item ? Item->Name
            : FText::Format(LOCTEXT("EmptySlot", "재료 칸 {0}"), FText::AsNumber(SlotIndex + 1));
        Content->AddChildToVerticalBox(MakeLabel(*WidgetTree, Label, 15));

        USizeBox* CardSize = WidgetTree->ConstructWidget<USizeBox>();
        CardSize->SetWidthOverride(98);
        if (Item && View.Phase == EBrewingPhase::Selecting)
        {
            UBrewingSlotButton* Button = WidgetTree->ConstructWidget<UBrewingSlotButton>();
            Button->BindSlot(*this, EBrewingAction::ReturnIngredient, SlotIndex);
            Button->SetToolTipText(LOCTEXT("ReturnIngredient", "이 재료를 인벤토리로 회수"));
            Button->AddChild(Card);
            CardSize->AddChild(Button);
        }
        else
        {
            CardSize->AddChild(Card);
        }
        StagedSlots->AddChildToHorizontalBox(CardSize)->SetPadding(FMargin(4, 0));
    }
}

void UBrewingWidget::RefreshButtons()
{
    const bool bSelecting = !bRequestPending && View.Phase == EBrewingPhase::Selecting;
    const bool bReady = View.Phase == EBrewingPhase::Ready;
    InventorySlots->SetIsEnabled(bSelecting);
    if (View.Phase != EBrewingPhase::Ready)
    {
        StagedSlots->SetVisibility(bSelecting ? ESlateVisibility::Visible : ESlateVisibility::HitTestInvisible);
    }
    CollectButton->SetVisibility(bReady ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
    CollectButton->SetIsEnabled(bReady && !bRequestPending);
    if (StartButton)
    {
        StartButton->SetIsEnabled(bSelecting && View.bCanStart);
    }
    if (ReturnButton)
    {
        ReturnButton->SetIsEnabled(bSelecting && !View.Ingredients.IsEmpty());
    }
}

void UBrewingWidget::RefreshCountdown()
{
    const int32 Seconds = FMath::CeilToInt(FMath::Max(0.0, LocalFinishTime - GetWorld()->GetTimeSeconds()));
    if (Seconds != LastShownSeconds)
    {
        LastShownSeconds = Seconds;
        StatusText->SetText(FText::Format(LOCTEXT("Countdown", "제조 중 · {0}초"), FText::AsNumber(Seconds)));
    }
}

void UBrewingWidget::NativeTick(const FGeometry& Geometry, const float DeltaSeconds)
{
    Super::NativeTick(Geometry, DeltaSeconds);
    for (const auto& Entry : HiddenGameplayWidgets)
    {
        if (UUserWidget* Hud = Entry.Key.Get(); Hud && Hud->GetVisibility() != ESlateVisibility::Collapsed)
        {
            Hud->SetVisibility(ESlateVisibility::Collapsed);
        }
    }
    if (View.Phase == EBrewingPhase::Brewing)
    {
        RefreshCountdown();
    }
}

FReply UBrewingWidget::NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& KeyEvent)
{
    if (KeyEvent.GetKey() == EKeys::E || KeyEvent.GetKey() == EKeys::Escape)
    {
        if (!KeyEvent.IsRepeat())
        {
            Submit(EBrewingAction::Close);
        }
        return FReply::Handled();
    }
    return Super::NativeOnPreviewKeyDown(Geometry, KeyEvent);
}

void UBrewingWidget::SelectItemSlot(const EBrewingAction Action, const int32 SlotIndex)
{
    if (View.Phase != EBrewingPhase::Selecting)
    {
        return;
    }
    const TArray<FBrewingItemView>& Items = Action == EBrewingAction::Place ? View.Inventory : View.Ingredients;
    if (const FBrewingItemView* Item = Items.FindByPredicate(
        [SlotIndex](const FBrewingItemView& Entry) { return Entry.Slot == SlotIndex; }))
    {
        Submit(Action, *Item);
    }
}

void UBrewingWidget::Start()
{
    Submit(EBrewingAction::Start);
}

void UBrewingWidget::Return()
{
    Submit(EBrewingAction::Return);
}

void UBrewingWidget::Collect()
{
    if (View.Phase == EBrewingPhase::Ready)
    {
        Submit(EBrewingAction::Collect);
    }
}

void UBrewingWidget::Submit(const EBrewingAction Action, const FBrewingItemView& Item)
{
    ADrunkenPlayerController* Controller = Cast<ADrunkenPlayerController>(GetOwningPlayer());
    if (Controller && (!bRequestPending || Action == EBrewingAction::Close))
    {
        bRequestPending = true;
        RefreshButtons();
        Controller->RequestBrewingAction(View.Session, Action, Item);
    }
}

#undef LOCTEXT_NAMESPACE
