#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ItemSpawnPoint.generated.h"

class UArrowComponent;
class USceneComponent;
class AItemSpawnPoint;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FItemSpawnedSignature,
	AItemSpawnPoint*, SpawnPoint,
	AActor*, SpawnedItem);

/**
 * A single, placeable item spawn location.
 *
 * All enabled ItemSpawnPoint actors with the same SpawnGroup automatically work
 * together. One point coordinates the group, selects random empty points, and
 * maintains the requested initial item count. Destroying a spawned item (the
 * current pickup flow) schedules exactly one replacement.
 */
UCLASS(Blueprintable)
class LUDENS_DRUNKEN_API AItemSpawnPoint : public AActor
{
	GENERATED_BODY()

public:
	AItemSpawnPoint();

	/**
	 * Call this from a pickup Blueprint only when the picked-up actor is kept
	 * alive instead of DestroyActor being called. DestroyActor is detected
	 * automatically, so the existing bottle pickup requires no extra wiring.
	 */
	UFUNCTION(BlueprintCallable, Category = "Item Spawner")
	void NotifyItemPickedUp(AActor* PickedUpItem);

	/** Schedules one new item at a random empty point after RespawnDelaySeconds. */
	UFUNCTION(BlueprintCallable, Category = "Item Spawner")
	void RequestRespawn();

	/** Immediately spawns one item at a random empty point in this group. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Item Spawner")
	bool SpawnOneItemNow();

	UFUNCTION(BlueprintPure, Category = "Item Spawner")
	AActor* GetCurrentItem() const { return CurrentItem.Get(); }

	UFUNCTION(BlueprintPure, Category = "Item Spawner")
	bool IsOccupied() const { return IsValid(CurrentItem); }

	/** Fired on the point that received the newly spawned item. */
	UPROPERTY(BlueprintAssignable, Category = "Item Spawner")
	FItemSpawnedSignature OnItemSpawned;

	/** Class spawned at this group's points. Set once on BP_ItemSpawnPoint. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item Spawner")
	TSubclassOf<AActor> SpawnItemClass;

	/** Number of items randomly distributed across the group at game start. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item Spawner", meta = (ClampMin = "0"))
	int32 InitialSpawnCount = 3;

	/** Seconds from pickup/destruction until its one-for-one replacement. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item Spawner", meta = (ClampMin = "0.0", Units = "s"))
	float RespawnDelaySeconds = 60.0f;

	/** Points with the same group name share one random spawn pool. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item Spawner")
	FName SpawnGroup = TEXT("Bottle");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item Spawner")
	bool bSpawnOnBeginPlay = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item Spawner")
	bool bRespawnWhenItemDestroyed = true;

	/** Disable a placed point without deleting it from the level. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item Spawner")
	bool bSpawnPointEnabled = true;

	/** -1 uses a different random seed each play; non-negative values are repeatable. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item Spawner", AdvancedDisplay)
	int32 RandomSeed = -1;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UPROPERTY(VisibleAnywhere, Category = "Item Spawner")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, Category = "Item Spawner")
	TObjectPtr<UArrowComponent> SpawnDirection;

	UPROPERTY(Transient)
	TObjectPtr<AActor> CurrentItem;

	UPROPERTY(Transient)
	TObjectPtr<AItemSpawnPoint> GroupCoordinator;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AItemSpawnPoint>> GroupPoints;

	FRandomStream SpawnRandomStream;
	int32 PendingRespawnCount = 0;
	bool bGroupInitialized = false;
	bool bEndingPlay = false;

	void InitializeSpawnGroup();
	void SpawnInitialItems();
	bool SpawnAtPoint(AItemSpawnPoint* TargetPoint);
	bool SpawnAtRandomEmptyPoint();
	void ScheduleRespawn();
	void HandleRespawnTimerElapsed();
	AItemSpawnPoint* ResolveCoordinator();
	AItemSpawnPoint* FindPointHoldingItem(const AActor* Item) const;

	UFUNCTION()
	void HandleSpawnedItemDestroyed(AActor* DestroyedActor);
};
