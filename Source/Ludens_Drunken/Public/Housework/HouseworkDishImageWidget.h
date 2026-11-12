#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "HouseworkDishImageWidget.generated.h"

class UMaterialInstanceDynamic;
class UTextureRenderTarget2D;
class UHouseworkDishImageWidget;

DECLARE_MULTICAST_DELEGATE_OneParam(FHouseworkDishClearedNative, UHouseworkDishImageWidget*);

/** Native scrub/clean logic for one dish. */
UCLASS(Blueprintable)
class LUDENS_DRUNKEN_API UHouseworkDishImageWidget : public UUserWidget
{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintCallable, Category = "Housework|Dishwashing")
    void SetScrubbing(bool bNewScrubbing);

    UFUNCTION(BlueprintCallable, Category = "Housework|Dishwashing")
    void DrawBrushAtPosition(FVector2D BrushUV);

    bool IsDishCleared() const { return bNativeDishCleared; }

    FHouseworkDishClearedNative OnDishClearedNative;

protected:
    virtual void NativeConstruct() override;
    virtual FReply NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

private:
    void InitializeCleanGrid();
    void MarkCleanedCells(const FVector2D& BrushUV);

    bool bNativeScrubbing = false;
    bool bNativeDishCleared = false;
    int32 GridSize = 32;
    int32 ValidCellCount = 0;
    int32 CleanedCellCount = 0;
    double BrushSize = 0.06;
    double ClearThreshold = 0.70;
    double DishRadiusUV = 0.48;
    TArray<bool> ValidCells;
    TArray<bool> CleanedCells;

    UPROPERTY(Transient)
    TObjectPtr<UTextureRenderTarget2D> NativeRenderTargetA;

    UPROPERTY(Transient)
    TObjectPtr<UTextureRenderTarget2D> NativeRenderTargetB;

    UPROPERTY(Transient)
    TObjectPtr<UTextureRenderTarget2D> NativePreviousRenderTarget;

    UPROPERTY(Transient)
    TObjectPtr<UTextureRenderTarget2D> NativeCurrentRenderTarget;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> NativeDisplayMaterial;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> NativeDrawMaterial;
};
