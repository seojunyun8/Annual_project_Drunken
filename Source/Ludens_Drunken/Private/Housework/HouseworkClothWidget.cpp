#include "Housework/HouseworkClothWidget.h"

#include "Components/CanvasPanelSlot.h"
#include "Components/PanelWidget.h"
#include "Housework/HouseworkWidgetBase.h"
#include "InputCoreTypes.h"
#include "UObject/UnrealType.h"

namespace ClothNative
{
void WriteBool(UObject* Object, const FName Name, const bool Value)
{
    if (FBoolProperty* Property = Object ? FindFProperty<FBoolProperty>(Object->GetClass(), Name) : nullptr)
    {
        Property->SetPropertyValue_InContainer(Object, Value);
    }
}

void WriteVector(UObject* Object, const FName Name, const FVector2D& Value)
{
    if (FStructProperty* Property = Object ? FindFProperty<FStructProperty>(Object->GetClass(), Name) : nullptr)
    {
        if (Property->Struct == TBaseStructure<FVector2D>::Get())
        {
            *Property->ContainerPtrToValuePtr<FVector2D>(Object) = Value;
        }
    }
}

void WriteObject(UObject* Object, const FName Name, UObject* Value)
{
    if (FObjectPropertyBase* Property = Object ? FindFProperty<FObjectPropertyBase>(Object->GetClass(), Name) : nullptr)
    {
        Property->SetObjectPropertyValue_InContainer(Object, Value);
    }
}
}

void UHouseworkClothWidget::SetLaundryOwner(UHouseworkWidgetBase* InOwner)
{
    NativeLaundryOwner = InOwner;
    ClothNative::WriteObject(this, TEXT("LaundryOwner"), InOwner);
}

void UHouseworkClothWidget::SetInserted(const bool bInserted)
{
    bNativeInserted = bInserted;
    bNativeDragging = false;
    SetIsEnabled(!bInserted);
    ClothNative::WriteBool(this, TEXT("IsInserted"), bInserted);
    ClothNative::WriteBool(this, TEXT("IsDragging"), false);
}

FReply UHouseworkClothWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
    if (InMouseEvent.GetEffectingButton() != EKeys::LeftMouseButton || bNativeInserted)
    {
        return Super::NativeOnMouseButtonDown(InGeometry, InMouseEvent);
    }

    UPanelWidget* Parent = GetParent();
    UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(Slot);
    if (!Parent || !CanvasSlot)
    {
        return FReply::Unhandled();
    }

    const FVector2D PointerInParent = Parent->GetCachedGeometry().AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition());
    NativeDragOffset = PointerInParent - CanvasSlot->GetPosition();
    bNativeDragging = true;
    ClothNative::WriteVector(this, TEXT("DragOffset"), NativeDragOffset);
    ClothNative::WriteBool(this, TEXT("IsDragging"), true);
    return FReply::Handled().CaptureMouse(TakeWidget());
}

FReply UHouseworkClothWidget::NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
    if (!bNativeDragging)
    {
        return Super::NativeOnMouseMove(InGeometry, InMouseEvent);
    }

    UPanelWidget* Parent = GetParent();
    UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(Slot);
    if (!Parent || !CanvasSlot)
    {
        return FReply::Unhandled();
    }
    const FVector2D PointerInParent = Parent->GetCachedGeometry().AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition());
    CanvasSlot->SetPosition(PointerInParent - NativeDragOffset);
    return FReply::Handled();
}

FReply UHouseworkClothWidget::NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
    if (!bNativeDragging)
    {
        return Super::NativeOnMouseButtonUp(InGeometry, InMouseEvent);
    }

    bNativeDragging = false;
    ClothNative::WriteBool(this, TEXT("IsDragging"), false);
    if (UHouseworkWidgetBase* Owner = NativeLaundryOwner.Get())
    {
        Owner->CheckLaundryClothInside(this);
    }
    return FReply::Handled().ReleaseMouseCapture();
}
