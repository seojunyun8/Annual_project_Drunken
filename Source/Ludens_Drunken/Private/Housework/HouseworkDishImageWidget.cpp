#include "Housework/HouseworkDishImageWidget.h"

#include "Components/Image.h"
#include "Engine/Texture2D.h"
#include "Misc/App.h"
#include "Rendering/DrawElements.h"
#include "UObject/UnrealType.h"

namespace
{
void SetDishFlag(UObject* Widget, const FName Name, const bool bValue)
{
    if (FBoolProperty* Property = FindFProperty<FBoolProperty>(Widget->GetClass(), Name))
    {
        Property->SetPropertyValue_InContainer(Widget, bValue);
    }
}

UTexture2D* CreateDirtTexture()
{
    constexpr int32 TextureSize = 48;
    TArray<FColor> Pixels;
    Pixels.Reserve(TextureSize * TextureSize);
    for (int32 Y = 0; Y < TextureSize; ++Y)
    {
        for (int32 X = 0; X < TextureSize; ++X)
        {
            const FVector2D Point(
                (2.0 * X + 1.0) / TextureSize - 1.0,
                (2.0 * Y + 1.0) / TextureSize - 1.0);
            const double Angle = FMath::Atan2(Point.Y, Point.X);
            const double Edge = 0.79 + 0.09 * FMath::Sin(3.0 * Angle) + 0.07 * FMath::Cos(5.0 * Angle);
            const double Radius = Point.Size();
            const double Opacity = FMath::Clamp((Edge - Radius) * 10.0, 0.0, 1.0);
            const double Speckle = (X * 17 + Y * 13 + X * Y * 3) % 23 / 23.0;
            const double Shade = FMath::Clamp(0.7 * Radius + 0.3 * Speckle, 0.0, 1.0);
            Pixels.Emplace(
                static_cast<uint8>(FMath::Lerp(99.0, 162.0, Shade)),
                static_cast<uint8>(FMath::Lerp(48.0, 95.0, Shade)),
                static_cast<uint8>(FMath::Lerp(20.0, 40.0, Shade)),
                static_cast<uint8>(245.0 * Opacity));
        }
    }

    UTexture2D* Texture = UTexture2D::CreateTransient(TextureSize, TextureSize, PF_B8G8R8A8, NAME_None,
        TConstArrayView64<uint8>(reinterpret_cast<const uint8*>(Pixels.GetData()), Pixels.Num() * sizeof(FColor)));
    if (Texture)
    {
        Texture->UpdateResource();
    }
    return Texture;
}
}

void UHouseworkDishImageWidget::NativeConstruct()
{
    Super::NativeConstruct();
    if (!DirtTexture && FApp::CanEverRender())
    {
        DirtTexture = CreateDirtTexture();
        DirtBrush.DrawAs = ESlateBrushDrawType::Image;
        DirtBrush.SetResourceObject(DirtTexture);
    }
    if (DirtSpots.IsEmpty())
    {
        SetDirtPattern(0);
    }
}

void UHouseworkDishImageWidget::SetDirtPattern(const int32 DishIndex)
{
    const FVector2D Positions[] = {{0.32, 0.33}, {0.64, 0.31}, {0.55, 0.68}, {0.32, 0.58}};
    const FVector2D Radii[] = {{0.065, 0.044}, {0.052, 0.056}, {0.069, 0.052}, {0.043, 0.037}};
    const FVector2D Center(0.5, 0.5);
    const double Rotation = 23.0 * DishIndex;

    DirtSpots.Reset();
    for (int32 Index = 0; Index < 3 + DishIndex % 2; ++Index)
    {
        DirtSpots.Add({Center + (Positions[Index] - Center).GetRotated(Rotation), Radii[Index], 1.0});
    }

    bNativeDishCleared = false;
    SetScrubbing(false);
    SetDishFlag(this, TEXT("bDishCleared"), false);
    UpdateDishProgress();
    InvalidateLayoutAndVolatility();
}

int32 UHouseworkDishImageWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
    const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
    const int32 LayerId, const FWidgetStyle& InWidgetStyle, const bool bParentEnabled) const
{
    const int32 BaseLayer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect,
        OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
    if (!DirtTexture || bNativeDishCleared)
    {
        return BaseLayer;
    }

    const UWidget* DishImage = GetWidgetFromName(TEXT("DishImage"));
    const FGeometry& ImageGeometry = DishImage ? DishImage->GetPaintSpaceGeometry() : AllottedGeometry;
    const FVector2D Size = ImageGeometry.GetLocalSize();
    if (Size.X <= 0.0 || Size.Y <= 0.0)
    {
        return BaseLayer;
    }

    const int32 DirtLayer = BaseLayer + 1;
    for (const FDirtSpot& Spot : DirtSpots)
    {
        if (Spot.Remaining <= 0.0)
        {
            continue;
        }

        const FVector2D Radius = Size * Spot.Radius * FMath::Lerp(0.55, 1.0, Spot.Remaining);
        FLinearColor Tint = InWidgetStyle.GetColorAndOpacityTint();
        Tint.A *= static_cast<float>(Spot.Remaining);
        FSlateDrawElement::MakeBox(OutDrawElements, DirtLayer,
            ImageGeometry.ToPaintGeometry(FVector2f(Radius * 2.0),
                FSlateLayoutTransform(FVector2f(Size * Spot.Center - Radius))),
            &DirtBrush, ESlateDrawEffect::None, Tint);
    }
    return DirtLayer;
}

void UHouseworkDishImageWidget::SetScrubbing(const bool bNewScrubbing)
{
    bNativeScrubbing = bNewScrubbing && !bNativeDishCleared;
    PreviousBrushUV.Reset();
    SetDishFlag(this, TEXT("isScrubbing"), bNativeScrubbing);
}

void UHouseworkDishImageWidget::ScrubAtScreenPosition(const FVector2D& ScreenPosition)
{
    if (!bNativeScrubbing)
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

    DrawBrushAtPosition(Local / Size);
}

void UHouseworkDishImageWidget::DrawBrushAtPosition(const FVector2D BrushUV)
{
    if (!bNativeScrubbing)
    {
        return;
    }

    const FVector2D Start = PreviousBrushUV.Get(BrushUV);
    PreviousBrushUV = BrushUV;
    const double Distance = FVector2D::Distance(Start, BrushUV);
    if (Distance <= UE_SMALL_NUMBER)
    {
        return;
    }

    // The sponge only removes dirt it passes over. Distance makes each stroke
    // clean the same amount regardless of how frequently pointer events arrive.
    constexpr double SpongeRadius = 0.055;
    constexpr double DistanceToClean = 0.16;
    const int32 Steps = FMath::Clamp(FMath::CeilToInt(Distance / 0.012), 1, 120);
    const double RemovalPerStep = Distance / (Steps * DistanceToClean);
    bool bChanged = false;
    for (FDirtSpot& Spot : DirtSpots)
    {
        if (Spot.Remaining <= 0.0)
        {
            continue;
        }
        const FVector2D ContactRadius = Spot.Radius + FVector2D(SpongeRadius, SpongeRadius);
        for (int32 Step = 0; Step < Steps && Spot.Remaining > 0.0; ++Step)
        {
            const FVector2D Sample = FMath::Lerp(Start, BrushUV, (Step + 0.5) / Steps);
            if (((Sample - Spot.Center) / ContactRadius).SizeSquared() <= 1.0)
            {
                Spot.Remaining = FMath::Max(0.0, Spot.Remaining - RemovalPerStep);
                bChanged = true;
            }
        }
    }

    if (bChanged)
    {
        UpdateDishProgress();
        InvalidateLayoutAndVolatility();
    }
}

void UHouseworkDishImageWidget::UpdateDishProgress()
{
    double Remaining = 0.0;
    for (const FDirtSpot& Spot : DirtSpots)
    {
        Remaining += Spot.Remaining;
    }

    const double Progress = 1.0 - Remaining / DirtSpots.Num();
    if (FDoubleProperty* Property = FindFProperty<FDoubleProperty>(GetClass(), TEXT("CleanPercent")))
    {
        Property->SetPropertyValue_InContainer(this, Progress);
    }
    else if (FFloatProperty* FloatProperty = FindFProperty<FFloatProperty>(GetClass(), TEXT("CleanPercent")))
    {
        FloatProperty->SetPropertyValue_InContainer(this, static_cast<float>(Progress));
    }

    if (!bNativeDishCleared && Remaining <= 0.0)
    {
        bNativeDishCleared = true;
        SetScrubbing(false);
        SetDishFlag(this, TEXT("bDishCleared"), true);
        OnDishClearedNative.Broadcast(this);
    }
}
