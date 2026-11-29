#pragma once

#include "Blueprint/UserWidget.h"
#include "Brewing/BrewingTypes.h"
#include "Components/Button.h"
#include "BrewingWidget.generated.h"

class UHorizontalBox;
class UImage;
class ULocalPlayer;
class UTextBlock;
class UVerticalBox;
class UBrewingWidget;

UCLASS()
class UBrewingSlotButton : public UButton
{
    GENERATED_BODY()

public:
    void BindSlot(UBrewingWidget& Widget, EBrewingAction Action, int32 SlotIndex);

private:
    UFUNCTION()
    void ClickSlot();

    TWeakObjectPtr<UBrewingWidget> OwnerWidget;
    EBrewingAction SlotAction = EBrewingAction::Place;
    int32 ItemSlot = INDEX_NONE;
};

UCLASS()
class UBrewingWidget : public UUserWidget
{
    GENERATED_BODY()

public:
    explicit UBrewingWidget(const FObjectInitializer& ObjectInitializer);

    void ApplyView(const FBrewingView& NewView);
    void HideGameplayHud();
    void RestoreGameplayHud();
    void SelectItemSlot(EBrewingAction Action, int32 SlotIndex);
    int32 GetSession() const { return View.Session; }

protected:
    void NativeOnInitialized() override;
    void NativeDestruct() override;
    void NativeTick(const FGeometry& Geometry, float DeltaSeconds) override;
    FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& KeyEvent) override;

private:
    UFUNCTION()
    void Start();

    UFUNCTION()
    void Return();

    UFUNCTION()
    void Collect();

    void Submit(EBrewingAction Action, const FBrewingItemView& Item = {});
    void RefreshButtons();
    void RefreshInventory();
    void RefreshStagedSlots();
    void RefreshCountdown();
    void HideGameplayWidget(UWidget* Widget, ULocalPlayer* Player);

    UPROPERTY()
    TSubclassOf<UUserWidget> InventorySlotClass;

    UPROPERTY(Transient)
    TObjectPtr<UUserWidget> CraftScreen;

    UPROPERTY(Transient)
    TObjectPtr<UUserWidget> ResultScreen;

    UPROPERTY(Transient)
    TObjectPtr<UHorizontalBox> StagedSlots;

    UPROPERTY(Transient)
    TObjectPtr<UHorizontalBox> InventorySlots;

    UPROPERTY(Transient)
    TObjectPtr<UTextBlock> StatusText;

    UPROPERTY(Transient)
    TObjectPtr<UTextBlock> RecipeText;

    UPROPERTY(Transient)
    TObjectPtr<UButton> StartButton;

    UPROPERTY(Transient)
    TObjectPtr<UButton> ReturnButton;

    UPROPERTY(Transient)
    TObjectPtr<UButton> CollectButton;

    UPROPERTY(Transient)
    TObjectPtr<UImage> ResultIcon;

    UPROPERTY(Transient)
    FBrewingView View;

    TMap<TWeakObjectPtr<UUserWidget>, ESlateVisibility> HiddenGameplayWidgets;
    FDelegateHandle GameplayWidgetAddedHandle;
    double LocalFinishTime = 0.0;
    int32 LastShownSeconds = INDEX_NONE;
    bool bRequestPending = false;
};
