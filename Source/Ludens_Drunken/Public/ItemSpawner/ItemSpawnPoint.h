#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ItemSpawnPoint.generated.h"

class UArrowComponent;
class USceneComponent;
class UStaticMeshComponent;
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

	/**
	 * Exact transform used when an item is spawned. The location is measured
	 * from the top surface of SpawnerMesh, not from the actor pivot.
	 */
	UFUNCTION(BlueprintPure, Category = "Item Spawner")
	FTransform GetItemSpawnTransform() const;

	/** One-line runtime state for Blueprint breakpoints and watch windows. */
	UFUNCTION(BlueprintPure, Category = "Item Spawner|Debug")
	FString GetDebugState() const;

	/** Fired on the point that received the newly spawned item. */
	UPROPERTY(BlueprintAssignable, Category = "Item Spawner")
	FItemSpawnedSignature OnItemSpawned;

	/** Default item class for this group. Set once on BP_ItemSpawnPoint. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item Spawner")
	TSubclassOf<AActor> SpawnItemClass;

	/** Optional class overrides for the first items in InitialSpawnCount. Locations are still random. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item Spawner")
	TArray<TSubclassOf<AActor>> InitialItemOverrides;

	/** Number of items randomly distributed across the group at game start. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item Spawner", meta = (ClampMin = "0"))
	int32 InitialSpawnCount = 3;

	/** Seconds from pickup/destruction until its one-for-one replacement. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item Spawner", meta = (ClampMin = "0.0", Units = "s"))
	float RespawnDelaySeconds = 60.0f;

	/** Points with the same group name share one random spawn pool. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item Spawner")
	FName SpawnGroup = TEXT("Bottle");

	/** World-space distance above the marker mesh's top surface. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item Spawner", meta = (ClampMin = "0.0", Units = "cm"))
	float SpawnHeightAboveMesh = 20.0f;

	/** Preferred name of the Blueprint mesh component used as the spawn marker. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item Spawner")
	FName SpawnerMeshComponentName = TEXT("SpawnerMesh");

	/** Marker geometry is visual-only and should not push a spawned bottle away. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item Spawner")
	bool bDisableSpawnerMeshCollision = true;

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

	/** Enables detailed LogItemSpawnPoint messages for every lifecycle event. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item Spawner|Debug")
	bool bEnableDebug = true;

	/** Draws the mesh-top-to-spawn offset, spawn sphere, and current state in PIE. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item Spawner|Debug")
	bool bDrawDebugSpawnLocation = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item Spawner|Debug", meta = (ClampMin = "0.0", Units = "s"))
	float DebugDisplayDuration = 10.0f;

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
	bool SpawnAtPoint(AItemSpawnPoint* TargetPoint, TSubclassOf<AActor> ItemClass);
	bool SpawnAtRandomEmptyPoint(TSubclassOf<AActor> ItemClass);
	void ScheduleRespawn(TSubclassOf<AActor> ItemClass);
	void HandleRespawnTimerElapsed(TSubclassOf<AActor> ItemClass);
	AItemSpawnPoint* ResolveCoordinator();
	AItemSpawnPoint* FindPointHoldingItem(const AActor* Item) const;
	UStaticMeshComponent* ResolveSpawnerMesh() const;
	FVector GetSpawnerMeshTopLocation() const;
	void ValidateGroupConfiguration() const;
	void DebugEvent(const FString& Message, const FColor& Color = FColor::Cyan) const;
	void DrawSpawnDebug(const FString& Status, const FColor& Color) const;

	UFUNCTION()
	void HandleSpawnedItemDestroyed(AActor* DestroyedActor);
};
