#pragma once

#include "CoreMinimal.h"
#include "BrewingTypes.generated.h"

class AActor;
class UStaticMesh;
class UTexture2D;
class UUserWidget;

inline constexpr int32 BrewingIngredientSlotCount = 3;

UENUM()
enum class EBrewingPhase : uint8
{
    Selecting,
    Brewing,
    Ready
};

UENUM()
enum class EBrewingAction : uint8
{
    Place,
    Return,
    Start,
    Close,
    Collect,
    ReturnIngredient
};

USTRUCT(BlueprintType)
struct FBrewingScreenClasses
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, Category = "Brewing")
    TSubclassOf<UUserWidget> Craft;

    UPROPERTY(EditAnywhere, Category = "Brewing")
    TSubclassOf<UUserWidget> Result;

    UPROPERTY(EditAnywhere, Category = "Brewing")
    TSubclassOf<UUserWidget> InventorySlot;
};

USTRUCT()
struct FBrewingItemView
{
    GENERATED_BODY()

    UPROPERTY()
    int32 Slot = INDEX_NONE;

    UPROPERTY()
    FName Id;

    UPROPERTY()
    TSubclassOf<AActor> ItemClass;

    UPROPERTY()
    FText Name;

    UPROPERTY()
    TObjectPtr<UTexture2D> Icon;
};

USTRUCT(BlueprintType)
struct FBrewingIngredient
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Brewing")
    TSubclassOf<AActor> ItemClass;

    // Leave empty to accept any item ID of the specified class.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Brewing")
    FName ItemId;

    // Optional when the item's class already supplies a static mesh.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Brewing")
    TObjectPtr<UStaticMesh> DisplayMesh;

    bool Matches(const FBrewingItemView& Item) const;
};

USTRUCT(BlueprintType)
struct FBrewingRecipe
{
    GENERATED_BODY()

    // Add an entry for each unit required. Ingredient order does not matter.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Brewing")
    TArray<FBrewingIngredient> Ingredients;

    // Use a BP_Item subclass with its own inventory data and normal pickup behavior.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Brewing")
    TSubclassOf<AActor> ResultClass;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Brewing", meta = (ClampMin = "0.1"))
    float Duration = 5.0f;
};

USTRUCT()
struct FBrewingView
{
    GENERATED_BODY()

    UPROPERTY()
    int32 Session = 0;

    UPROPERTY()
    EBrewingPhase Phase = EBrewingPhase::Selecting;

    UPROPERTY()
    TArray<FBrewingItemView> Inventory;

    UPROPERTY()
    TArray<FBrewingItemView> Ingredients;

    UPROPERTY()
    FBrewingItemView Result;

    UPROPERTY()
    FText Status;

    UPROPERTY()
    FText RecipeHint;

    UPROPERTY()
    float TimeRemaining = 0.0f;

    UPROPERTY()
    bool bCanStart = false;
};
