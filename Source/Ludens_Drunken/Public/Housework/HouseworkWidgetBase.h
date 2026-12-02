#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "InputCoreTypes.h"
#include "HouseworkWidgetBase.generated.h"

class UButton;
class UCanvasPanel;
class UHorizontalBox;
class UHouseworkClothWidget;
class UHouseworkDishImageWidget;
class UHouseworkIngredientWidget;
class UTextBlock;
class UTexture2D;
class UUniformGridPanel;

/**
 * Native logic shared by the housework UIs.
 * Widget Blueprints derived from WBP_HouseworkBase are now presentation-only.
 */
UCLASS(Blueprintable)
class LUDENS_DRUNKEN_API UHouseworkWidgetBase : public UUserWidget
{
    GENERATED_BODY()

public:
    explicit UHouseworkWidgetBase(const FObjectInitializer& ObjectInitializer);

    UFUNCTION(BlueprintCallable, Category = "Housework")
    void NotifyHouseworkCompleted();

    UFUNCTION(BlueprintCallable, Category = "Housework")
    void NotifyHouseworkCancelled();

    UFUNCTION(BlueprintCallable, Category = "Housework|Laundry")
    void RegisterClothInserted(UUserWidget* ClothItem);

    void CheckLaundryClothInside(UHouseworkClothWidget* Cloth);
    void SetCompletionTarget(UHouseworkWidgetBase* InTarget);
    bool HandleHouseworkExitKey(const FKey& Key, bool bRepeat);

protected:
    virtual void NativeConstruct() override;
    virtual void NativeDestruct() override;
    virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
    virtual FReply NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
    virtual FReply NativeOnPreviewMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
    virtual FReply NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
    virtual FReply NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
    virtual void NativeOnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent) override;

private:
    void RegisterWithOwningHousework();
    void AddExitHint();
    bool BroadcastBlueprintDelegate(FName DelegateName);

    void InitializeCooking();
    void StartCookingRound();
    void ShowCookingRecipe();
    void BeginCookingSelection();
    void SetCookingPanelsVisible(bool bRecipeVisible, bool bSelectionVisible);
    void ShowCookingFeedback(const FText& Message);
    void HandleIngredientSelected(uint8 Ingredient);
    void FinishCookingSuccess();
    UHouseworkIngredientWidget* MakeIngredientWidget(uint8 Ingredient, bool bSelectable);

    void InitializeDishwashing();
    void SetAllDishesScrubbing(bool bScrubbing);
    void ScrubDishesAt(const FVector2D& ScreenPosition);
    void HandleDishCleared(UHouseworkDishImageWidget* Dish);

    void InitializeValve();
    UFUNCTION()
    void StartValveRotation();
    void FinishValveRotation();

    void InitializeLaundry();
    void FinishLaundry();

    // Array entry 0 is for WBP_Cloth1, entry 1 for WBP_Cloth2, and so on.
    UPROPERTY(EditDefaultsOnly, Category = "Housework|Laundry")
    TArray<TObjectPtr<UTexture2D>> LaundryClothTextures;

    bool bNativeInitialized = false;
    bool bExitRequested = false;
    bool bCookingMode = false;
    bool bCookingCanSelect = false;
    bool bCookingCompleting = false;
    int32 CookingInputIndex = 0;
    TArray<uint8> CookingIngredients;
    TArray<uint8> CookingRecipe;
    TArray<uint8> CookingPlayerSequence;
    TSubclassOf<UHouseworkIngredientWidget> IngredientWidgetClass;

    bool bDishwashingMode = false;
    bool bDishwashingCompleted = false;
    bool bDishwashingScrubbing = false;
    int32 CompletedDishCount = 0;
    TArray<TWeakObjectPtr<UHouseworkDishImageWidget>> DishWidgets;

    bool bValveMode = false;
    bool bValveRotating = false;
    bool bValveCompletionQueued = false;
    double ValveCurrentAngle = 0.0;
    double ValveTargetAngle = 90.0;
    TWeakObjectPtr<UHouseworkWidgetBase> CompletionTarget;

    bool bLaundryMode = false;
    bool bLaundryCompleted = false;
    int32 InsertedClothCount = 0;
    TArray<TWeakObjectPtr<UHouseworkClothWidget>> ClothWidgets;

    FTimerHandle CookingMemoryTimer;
    FTimerHandle CookingFeedbackTimer;
    FTimerHandle DishCompletionTimer;
    FTimerHandle ValveCompletionTimer;
};
