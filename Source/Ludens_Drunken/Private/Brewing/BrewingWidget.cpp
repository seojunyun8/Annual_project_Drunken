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

void UBrewingSlotButton::BindSlot(UBrewingWidget& Widget, const int32 Index)
{
    OwnerWidget = &Widget;
    SlotIndex = Index;
    OnClicked.AddDynamic(this, &UBrewingSlotButton::ClickSlot);
}

void UBrewingSlotButton::ClickSlot()
{
    if (UBrewingWidget* Widget = OwnerWidget.Get())
    {
        Widget->PlaceInventoryItem(SlotIndex);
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
            const UUserWidget* CraftSlot = Cast<UUserWidget>(CraftScreen->GetWidgetFromName(Name));
            StagedIcons.Add(CraftSlot ? Cast<UImage>(CraftSlot->GetWidgetFromName(TEXT("Img_Slot"))) : nullptr);
        }
    }
    if (ResultScreen)
    {
        ResultIcon = Cast<UImage>(ResultScreen->GetWidgetFromName(TEXT("Img_Result")));
        if (UButton* Confirm = Cast<UButton>(ResultScreen->GetWidgetFromName(TEXT("Btn_OK"))))
        {
            Confirm->OnClicked.AddDynamic(this, &UBrewingWidget::Close);
        }
    }

    UButton* CloseButton = WidgetTree->ConstructWidget<UButton>();
    CloseButton->AddChild(MakeLabel(*WidgetTree, LOCTEXT("Close", "닫기"), 20));
    CloseButton->OnClicked.AddDynamic(this, &UBrewingWidget::Close);
    UOverlaySlot* CloseSlot = Root->AddChildToOverlay(CloseButton);
    CloseSlot->SetHorizontalAlignment(HAlign_Right);
    CloseSlot->SetVerticalAlignment(VAlign_Top);
    CloseSlot->SetPadding(FMargin(24));

    UBorder* Footer = WidgetTree->ConstructWidget<UBorder>();
    Footer->SetBrushColor(FLinearColor(0.045f, 0.025f, 0.025f, 0.96f));
    Footer->SetPadding(FMargin(22, 12));
    UOverlaySlot* FooterSlot = Root->AddChildToOverlay(Footer);
    FooterSlot->SetHorizontalAlignment(HAlign_Center);
    FooterSlot->SetVerticalAlignment(VAlign_Bottom);
    FooterSlot->SetPadding(FMargin(16, 0, 16, 42));

    Controls = WidgetTree->ConstructWidget<UVerticalBox>();
    USizeBox* PanelSize = WidgetTree->ConstructWidget<USizeBox>();
    PanelSize->SetMinDesiredWidth(340);
    PanelSize->SetMaxDesiredWidth(640);
    PanelSize->AddChild(Controls);
    Footer->AddChild(PanelSize);

    RecipeText = MakeLabel(*WidgetTree, FText::GetEmpty(), 24);
    RecipeText->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.81f, 0.53f)));
    RecipeText->SetAutoWrapText(true);
    Controls->AddChildToVerticalBox(RecipeText)->SetPadding(FMargin(0, 0, 0, 6));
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

    for (UImage* Icon : StagedIcons)
    {
        SetIcon(Icon, nullptr);
    }
    for (const FBrewingItemView& Item : View.Ingredients)
    {
        if (StagedIcons.IsValidIndex(Item.Slot))
        {
            SetIcon(StagedIcons[Item.Slot], Item.Icon);
        }
    }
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
        Button->BindSlot(*this, Index);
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

void UBrewingWidget::RefreshButtons()
{
    const bool bSelecting = !bRequestPending && View.Phase == EBrewingPhase::Selecting;
    const bool bReady = View.Phase == EBrewingPhase::Ready;
    InventorySlots->SetIsEnabled(bSelecting);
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
    if (KeyEvent.GetKey() == EKeys::Escape)
    {
        Close();
        return FReply::Handled();
    }
    return Super::NativeOnPreviewKeyDown(Geometry, KeyEvent);
}

void UBrewingWidget::PlaceInventoryItem(const int32 Index)
{
    if (View.Inventory.IsValidIndex(Index))
    {
        Submit(EBrewingAction::Place, View.Inventory[Index]);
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

void UBrewingWidget::Close()
{
    Submit(EBrewingAction::Close);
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
