#include "Housework/HouseworkIngredientWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "UObject/UnrealType.h"

void UHouseworkIngredientWidget::NativeConstruct()
{
    Super::NativeConstruct();

    if (UButton* Button = Cast<UButton>(GetWidgetFromName(TEXT("Button_Ingredient"))))
    {
        Button->OnClicked.RemoveDynamic(this, &UHouseworkIngredientWidget::HandleIngredientClicked);
        Button->OnClicked.AddDynamic(this, &UHouseworkIngredientWidget::HandleIngredientClicked);
    }

    if (const FByteProperty* Property = FindFProperty<FByteProperty>(GetClass(), TEXT("Ingredient")))
    {
        IngredientValue = Property->GetPropertyValue_InContainer(this);
    }
    SetIngredient(IngredientValue);
}

void UHouseworkIngredientWidget::SetIngredient(const uint8 NewIngredient)
{
    IngredientValue = NewIngredient;
    if (FByteProperty* Property = FindFProperty<FByteProperty>(GetClass(), TEXT("Ingredient")))
    {
        Property->SetPropertyValue_InContainer(this, IngredientValue);
    }

    FText IngredientText = FText::AsNumber(IngredientValue + 1);
    if (const UEnum* IngredientEnum = LoadObject<UEnum>(nullptr, TEXT("/Game/HouseWork/Cooking/E_Ingredient.E_Ingredient")))
    {
        IngredientText = IngredientEnum->GetDisplayNameTextByValue(IngredientValue);
    }
    if (UTextBlock* Text = Cast<UTextBlock>(GetWidgetFromName(TEXT("TextBlock_Ingredient"))))
    {
        Text->SetText(IngredientText);
    }
}

void UHouseworkIngredientWidget::HandleIngredientClicked()
{
    OnIngredientSelectedNative.Broadcast(IngredientValue);
}
