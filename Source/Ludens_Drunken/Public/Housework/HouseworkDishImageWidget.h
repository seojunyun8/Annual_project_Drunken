#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Styling/SlateBrush.h"
#include "HouseworkDishImageWidget.generated.h"

class UTexture2D;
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

    void SetDirtPattern(int32 DishIndex);
    void ScrubAtScreenPosition(const FVector2D& ScreenPosition);
    bool IsDishCleared() const { return bNativeDishCleared; }

    FHouseworkDishClearedNative OnDishClearedNative;

protected:
    virtual void NativeConstruct() override;
    virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
        const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
        int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
    struct FDirtSpot
    {
        FVector2D Center;
        FVector2D Radius;
        double Remaining = 1.0;
    };

    void UpdateDishProgress();

    bool bNativeScrubbing = false;
    bool bNativeDishCleared = false;
    TOptional<FVector2D> PreviousBrushUV;
    TArray<FDirtSpot> DirtSpots;

    UPROPERTY(Transient)
    TObjectPtr<UTexture2D> DirtTexture;
    FSlateBrush DirtBrush;
};
