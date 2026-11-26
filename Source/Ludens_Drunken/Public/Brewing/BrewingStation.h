#pragma once

#include "CoreMinimal.h"
#include "Brewing/BrewingTypes.h"
#include "GameFramework/Actor.h"
#include "StructUtils/InstancedStruct.h"
#include "BrewingStation.generated.h"

class ABrewingDisplayItem;
class ADrunkenPlayerController;
class APlayerState;
class APawn;
class UStaticMeshComponent;

USTRUCT()
struct FStagedBrewingItem
{
    GENERATED_BODY()

    UPROPERTY()
    FBrewingItemView View;

    UPROPERTY()
    FInstancedStruct Data;

    UPROPERTY()
    TObjectPtr<ABrewingDisplayItem> Display;
};

UCLASS(Blueprintable)
class LUDENS_DRUNKEN_API ABrewingStation : public AActor
{
    GENERATED_BODY()

public:
    ABrewingStation();

    UFUNCTION(BlueprintPure, Category = "Brewing")
    bool CanUseBrewingStation(AActor* Interactor) const;

    UFUNCTION(BlueprintPure, Category = "Brewing")
    FText GetBrewingInteractionText(AActor* Interactor) const;

    UFUNCTION(BlueprintCallable, Category = "Brewing")
    void InteractWithBrewingStation(AActor* Interactor);

    bool Open(ADrunkenPlayerController& Controller, int32 Session);
    bool IsSessionValid(const ADrunkenPlayerController& Controller) const;
    void Release(const ADrunkenPlayerController& Controller);
    void PlaceIngredient(ADrunkenPlayerController& Controller, int32 Slot, FName Id, TSubclassOf<AActor> ItemClass);
    void ReturnIngredients(ADrunkenPlayerController& Controller);
    void StartBrewing(ADrunkenPlayerController& Controller);
    void CollectResult(ADrunkenPlayerController& Controller);

protected:
    void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
#if WITH_DEV_AUTOMATION_TESTS
    friend class FBrewingStationTest;
#endif

    static constexpr int32 MaxIngredients = 3;

    bool IsInReach(const APawn& Pawn) const;
    UStaticMeshComponent* FindWorkSurface() const;
    FTransform GetDisplayTransform(int32 Slot) const;
    int32 FindRecipe(const FBrewingItemView* NextItem, bool bExact) const;
    void SendView(const FText& Status = FText::GetEmpty());
    void FinishBrewing();

    UFUNCTION()
    void OnResultRemoved(AActor* DestroyedActor);

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Brewing", meta = (AllowPrivateAccess = "true"))
    TArray<FBrewingRecipe> Recipes;

    UPROPERTY(EditAnywhere, Category = "Brewing")
    FName WorkSurfaceComponent = TEXT("SM_BarTableTable");

    UPROPERTY(EditAnywhere, Category = "Brewing", meta = (ClampMin = "1.0"))
    float InteractionRange = 330.0f;

    UPROPERTY(Transient)
    TArray<FStagedBrewingItem> Staged;

    UPROPERTY(Transient)
    TObjectPtr<AActor> Result;

    UPROPERTY(Transient, Replicated)
    TObjectPtr<APlayerState> ActivePlayer;

    TWeakObjectPtr<ADrunkenPlayerController> SessionOwner;
    TWeakObjectPtr<APawn> SessionPawn;
    FTimerHandle Timer;
    EBrewingPhase Phase = EBrewingPhase::Selecting;
    int32 ActiveSession = 0;
    int32 ActiveRecipe = INDEX_NONE;

    void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
};
