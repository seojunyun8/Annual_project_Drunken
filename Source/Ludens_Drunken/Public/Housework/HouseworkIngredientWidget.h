#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "HouseworkIngredientWidget.generated.h"

DECLARE_MULTICAST_DELEGATE_OneParam(FHouseworkIngredientSelectedNative, uint8);

/** Native behavior for WBP_Ingredient; the Blueprint remains the visual skin. */
UCLASS(Blueprintable)
class LUDENS_DRUNKEN_API UHouseworkIngredientWidget : public UUserWidget
{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintCallable, Category = "Housework|Cooking")
    void SetIngredient(uint8 NewIngredient);

    uint8 GetIngredient() const { return IngredientValue; }

    FHouseworkIngredientSelectedNative OnIngredientSelectedNative;

protected:
    virtual void NativeConstruct() override;

private:
    UFUNCTION()
    void HandleIngredientClicked();

    uint8 IngredientValue = 0;
};
