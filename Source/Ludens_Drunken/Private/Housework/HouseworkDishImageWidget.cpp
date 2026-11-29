#include "Housework/HouseworkDishImageWidget.h"

#include "Components/Image.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "UObject/UnrealType.h"

namespace DishNative
{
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

void WriteBool(UObject* Object, const FName Name, const bool Value)
{
    if (FBoolProperty* Property = Object ? FindFProperty<FBoolProperty>(Object->GetClass(), Name) : nullptr)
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

void WriteInt(UObject* Object, const FName Name, const int32 Value)
{
    if (FIntProperty* Property = Object ? FindFProperty<FIntProperty>(Object->GetClass(), Name) : nullptr)
    {
        Property->SetPropertyValue_InContainer(Object, Value);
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

void UHouseworkDishImageWidget::NativeConstruct()
{
    Super::NativeConstruct();

    GridSize = DishNative::ReadInt(this, TEXT("GridSize"), 32);
    BrushSize = DishNative::ReadNumber(this, TEXT("BrushSize"), 0.06);
    ClearThreshold = DishNative::ReadNumber(this, TEXT("ClearThreshold"), 0.70);
    DishRadiusUV = DishNative::ReadNumber(this, TEXT("DishRadiusUV"), 0.48);

    NativeRenderTargetA = UKismetRenderingLibrary::CreateRenderTarget2D(
        this, 512, 512, ETextureRenderTargetFormat::RTF_RGBA16f, FLinearColor::Black, false, false);
    NativeRenderTargetB = UKismetRenderingLibrary::CreateRenderTarget2D(
        this, 512, 512, ETextureRenderTargetFormat::RTF_RGBA16f, FLinearColor::Black, false, false);
    if (NativeRenderTargetA)
    {
        UKismetRenderingLibrary::ClearRenderTarget2D(this, NativeRenderTargetA, FLinearColor::Black);
    }
    if (NativeRenderTargetB)
    {
        UKismetRenderingLibrary::ClearRenderTarget2D(this, NativeRenderTargetB, FLinearColor::Black);
    }
    NativePreviousRenderTarget = NativeRenderTargetA;
    NativeCurrentRenderTarget = NativeRenderTargetB;

    UMaterialInterface* DisplayParent = LoadObject<UMaterialInterface>(
        nullptr, TEXT("/Game/HouseWork/DishWash/M_DishDisplay.M_DishDisplay"));
    UMaterialInterface* DrawParent = LoadObject<UMaterialInterface>(
        nullptr, TEXT("/Game/HouseWork/DishWash/M_BrushDraw.M_BrushDraw"));
    if (DisplayParent)
    {
        NativeDisplayMaterial = UKismetMaterialLibrary::CreateDynamicMaterialInstance(this, DisplayParent);
        NativeDisplayMaterial->SetTextureParameterValue(TEXT("MaskTexture"), NativePreviousRenderTarget);
        if (UImage* DishImage = Cast<UImage>(GetWidgetFromName(TEXT("DishImage"))))
        {
            DishImage->SetBrushFromMaterial(NativeDisplayMaterial);
        }
    }
    if (DrawParent)
    {
        NativeDrawMaterial = UKismetMaterialLibrary::CreateDynamicMaterialInstance(this, DrawParent);
    }

    DishNative::WriteObject(this, TEXT("RT_A"), NativeRenderTargetA);
    DishNative::WriteObject(this, TEXT("RT_B"), NativeRenderTargetB);
    DishNative::WriteObject(this, TEXT("PreviousRT"), NativePreviousRenderTarget);
    DishNative::WriteObject(this, TEXT("CurrentRt"), NativeCurrentRenderTarget);
    DishNative::WriteObject(this, TEXT("DisplayMaterial"), NativeDisplayMaterial);
    DishNative::WriteObject(this, TEXT("DrawMaterial"), NativeDrawMaterial);
    InitializeCleanGrid();
}

void UHouseworkDishImageWidget::SetScrubbing(const bool bNewScrubbing)
{
    bNativeScrubbing = bNewScrubbing && !bNativeDishCleared;
    PreviousBrushUV.Reset();
    DishNative::WriteBool(this, TEXT("isScrubbing"), bNativeScrubbing);
}

void UHouseworkDishImageWidget::ScrubAtScreenPosition(const FVector2D& ScreenPosition)
{
    if (!bNativeScrubbing || bNativeDishCleared)
    {
        return;
    }

    const UWidget* DishImage = GetWidgetFromName(TEXT("DishImage"));
    const FGeometry& Geometry = DishImage ? DishImage->GetCachedGeometry() : GetCachedGeometry();
    const FVector2D Local = Geometry.AbsoluteToLocal(ScreenPosition);
    const FVector2D Size = Geometry.GetLocalSize();
    if (Size.X <= 0.0 || Size.Y <= 0.0 || Local.X < 0.0 || Local.Y < 0.0 || Local.X > Size.X || Local.Y > Size.Y)
    {
        PreviousBrushUV.Reset();
        return;
    }

    const FVector2D UV = Local / Size;
    const FVector2D Start = PreviousBrushUV.Get(UV);
    PreviousBrushUV = UV;
    const int32 Steps = FMath::Clamp(FMath::CeilToInt(FVector2D::Distance(Start, UV) / BrushSize), 1, 32);
    for (int32 Step = 1; Step <= Steps && bNativeScrubbing; ++Step)
    {
        DrawBrushAtPosition(FMath::Lerp(Start, UV, static_cast<double>(Step) / Steps));
    }
}

void UHouseworkDishImageWidget::DrawBrushAtPosition(const FVector2D BrushUV)
{
    if (!bNativeScrubbing || bNativeDishCleared)
    {
        return;
    }

    if (NativeDrawMaterial && NativePreviousRenderTarget && NativeCurrentRenderTarget)
    {
        NativeDrawMaterial->SetTextureParameterValue(TEXT("PreviousMask"), NativePreviousRenderTarget);
        NativeDrawMaterial->SetVectorParameterValue(
            TEXT("BrushPosition"), FLinearColor(BrushUV.X, BrushUV.Y, 0.0f, 1.0f));
        NativeDrawMaterial->SetScalarParameterValue(TEXT("BrushSize"), static_cast<float>(BrushSize));
        UKismetRenderingLibrary::DrawMaterialToRenderTarget(this, NativeCurrentRenderTarget, NativeDrawMaterial);
        if (NativeDisplayMaterial)
        {
            NativeDisplayMaterial->SetTextureParameterValue(TEXT("MaskTexture"), NativeCurrentRenderTarget);
        }
        Swap(NativePreviousRenderTarget, NativeCurrentRenderTarget);
        DishNative::WriteObject(this, TEXT("PreviousRT"), NativePreviousRenderTarget);
        DishNative::WriteObject(this, TEXT("CurrentRt"), NativeCurrentRenderTarget);
    }

    MarkCleanedCells(BrushUV);
}

void UHouseworkDishImageWidget::InitializeCleanGrid()
{
    const int32 CellCount = GridSize * GridSize;
    ValidCells.Init(false, CellCount);
    CleanedCells.Init(false, CellCount);
    ValidCellCount = 0;
    CleanedCellCount = 0;
    bNativeDishCleared = false;

    for (int32 Index = 0; Index < CellCount; ++Index)
    {
        const int32 X = Index % GridSize;
        const int32 Y = Index / GridSize;
        const FVector2D CellUV(
            (static_cast<double>(X) + 0.5) / GridSize,
            (static_cast<double>(Y) + 0.5) / GridSize);
        const bool bValid = FVector2D::Distance(CellUV, FVector2D(0.5, 0.5)) <= DishRadiusUV;
        ValidCells[Index] = bValid;
        ValidCellCount += bValid ? 1 : 0;
    }

    DishNative::WriteInt(this, TEXT("ValidCellCount"), ValidCellCount);
    DishNative::WriteInt(this, TEXT("CleanedCellCount"), 0);
    DishNative::WriteNumber(this, TEXT("CleanPercent"), 0.0);
    DishNative::WriteBool(this, TEXT("bDishCleared"), false);
}

void UHouseworkDishImageWidget::MarkCleanedCells(const FVector2D& BrushUV)
{
    for (int32 Index = 0; Index < CleanedCells.Num(); ++Index)
    {
        if (!ValidCells[Index] || CleanedCells[Index])
        {
            continue;
        }
        const int32 X = Index % GridSize;
        const int32 Y = Index / GridSize;
        const FVector2D CellUV(
            (static_cast<double>(X) + 0.5) / GridSize,
            (static_cast<double>(Y) + 0.5) / GridSize);
        if (FVector2D::Distance(CellUV, BrushUV) <= BrushSize)
        {
            CleanedCells[Index] = true;
            ++CleanedCellCount;
        }
    }

    const double CleanPercent = ValidCellCount > 0
        ? static_cast<double>(CleanedCellCount) / static_cast<double>(ValidCellCount)
        : 0.0;
    DishNative::WriteInt(this, TEXT("CleanedCellCount"), CleanedCellCount);
    DishNative::WriteNumber(this, TEXT("CleanPercent"), CleanPercent);

    if (!bNativeDishCleared && CleanPercent >= ClearThreshold)
    {
        bNativeDishCleared = true;
        bNativeScrubbing = false;
        DishNative::WriteBool(this, TEXT("bDishCleared"), true);
        DishNative::WriteBool(this, TEXT("isScrubbing"), false);
        OnDishClearedNative.Broadcast(this);
    }
}
