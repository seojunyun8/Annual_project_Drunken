#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "HouseworkClothWidget.generated.h"

class UHouseworkWidgetBase;

/** Native drag behavior for one laundry item. */
UCLASS(Blueprintable)
class LUDENS_DRUNKEN_API UHouseworkClothWidget : public UUserWidget
{
    GENERATED_BODY()

public:
    void SetLaundryOwner(UHouseworkWidgetBase* InOwner);
    void SetInserted(bool bInserted);
    bool IsInserted() const { return bNativeInserted; }

protected:
    virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
    virtual FReply NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
    virtual FReply NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

private:
    bool bNativeDragging = false;
    bool bNativeInserted = false;
    FVector2D NativeDragOffset = FVector2D::ZeroVector;
    TWeakObjectPtr<UHouseworkWidgetBase> NativeLaundryOwner;
};
