#include "ItemSpawner/ItemSpawnPoint.h"

#include "Components/ArrowComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogItemSpawnPoint, Log, All);

AItemSpawnPoint::AItemSpawnPoint()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	SpawnDirection = CreateDefaultSubobject<UArrowComponent>(TEXT("SpawnDirection"));
	SpawnDirection->SetupAttachment(SceneRoot);
	SpawnDirection->ArrowColor = FColor(80, 200, 255);
	SpawnDirection->ArrowSize = 1.25f;
	SpawnDirection->SetHiddenInGame(true);
}

void AItemSpawnPoint::BeginPlay()
{
	Super::BeginPlay();

	if (UStaticMeshComponent* MarkerMesh = ResolveSpawnerMesh())
	{
		if (bDisableSpawnerMeshCollision)
		{
			MarkerMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			MarkerMesh->SetGenerateOverlapEvents(false);
		}

		DebugEvent(FString::Printf(
			TEXT("READY | Mesh=%s | Surface=%s | Spawn=%s | Height=%.1f"),
			*MarkerMesh->GetName(),
			*GetSpawnerMeshTopLocation().ToCompactString(),
			*GetItemSpawnTransform().GetLocation().ToCompactString(),
			SpawnHeightAboveMesh));
	}
	else
	{
		UE_LOG(LogItemSpawnPoint, Warning,
			TEXT("[%s] Marker mesh '%s' was not found. Actor pivot fallback will be used."),
			*GetName(), *SpawnerMeshComponentName.ToString());
		DebugEvent(TEXT("WARNING | SpawnerMesh not found"), FColor::Red);
	}

	DrawSpawnDebug(TEXT("READY"), FColor::Cyan);

	if (HasAuthority() && bSpawnPointEnabled)
	{
		GetWorldTimerManager().SetTimerForNextTick(
			FTimerDelegate::CreateUObject(this, &AItemSpawnPoint::InitializeSpawnGroup));
	}
}

void AItemSpawnPoint::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	DebugEvent(FString::Printf(TEXT("END PLAY | Reason=%d"), static_cast<int32>(EndPlayReason)),
		FColor::Silver);
	bEndingPlay = true;
	GetWorldTimerManager().ClearAllTimersForObject(this);

	if (IsValid(CurrentItem))
	{
		CurrentItem->OnDestroyed.RemoveDynamic(this, &AItemSpawnPoint::HandleSpawnedItemDestroyed);
	}

	Super::EndPlay(EndPlayReason);
}

UStaticMeshComponent* AItemSpawnPoint::ResolveSpawnerMesh() const
{
	TInlineComponentArray<UStaticMeshComponent*> MeshComponents;
	GetComponents(MeshComponents);

	for (UStaticMeshComponent* MeshComponent : MeshComponents)
	{
		if (IsValid(MeshComponent) && MeshComponent->GetFName() == SpawnerMeshComponentName)
		{
			return MeshComponent;
		}
	}

	// A single mesh component is still a useful fallback if it was renamed.
	return MeshComponents.Num() == 1 && IsValid(MeshComponents[0]) ? MeshComponents[0] : nullptr;
}

FVector AItemSpawnPoint::GetSpawnerMeshTopLocation() const
{
	if (const UStaticMeshComponent* MarkerMesh = ResolveSpawnerMesh())
	{
		const FTransform ComponentTransform = MarkerMesh->GetComponentTransform();
		if (const UStaticMesh* StaticMesh = MarkerMesh->GetStaticMesh())
		{
			const FBox LocalBounds = StaticMesh->GetBoundingBox();
			FVector LocalTop = LocalBounds.GetCenter();
			LocalTop.Z = LocalBounds.Max.Z;
			return ComponentTransform.TransformPosition(LocalTop);
		}

		return MarkerMesh->Bounds.Origin +
			ComponentTransform.GetUnitAxis(EAxis::Z) * MarkerMesh->Bounds.BoxExtent.Z;
	}

	return GetActorLocation();
}

FTransform AItemSpawnPoint::GetItemSpawnTransform() const
{
	const UStaticMeshComponent* MarkerMesh = ResolveSpawnerMesh();
	const FVector UpVector = MarkerMesh
		? MarkerMesh->GetComponentTransform().GetUnitAxis(EAxis::Z)
		: GetActorUpVector();
	const FQuat SpawnRotation = MarkerMesh
		? MarkerMesh->GetComponentQuat()
		: GetActorQuat();
	const FVector SpawnLocation = GetSpawnerMeshTopLocation() + UpVector * SpawnHeightAboveMesh;

	// Marker scale must never leak into the spawned bottle.
	return FTransform(SpawnRotation, SpawnLocation, FVector::OneVector);
}

FString AItemSpawnPoint::GetDebugState() const
{
	return FString::Printf(
		TEXT("Group=%s | Enabled=%s | Occupied=%s | Item=%s | Pending=%d | Coordinator=%s"),
		*SpawnGroup.ToString(),
		bSpawnPointEnabled ? TEXT("true") : TEXT("false"),
		IsOccupied() ? TEXT("true") : TEXT("false"),
		IsValid(CurrentItem) ? *CurrentItem->GetName() : TEXT("None"),
		PendingRespawnCount,
		IsValid(GroupCoordinator) ? *GroupCoordinator->GetName() : TEXT("None"));
}

void AItemSpawnPoint::DebugEvent(const FString& Message, const FColor&) const
{
	if (!bEnableDebug)
	{
		return;
	}

	const FString FullMessage = FString::Printf(TEXT("[%s] %s"), *GetName(), *Message);
	UE_LOG(LogItemSpawnPoint, Display, TEXT("%s"), *FullMessage);
}

void AItemSpawnPoint::DrawSpawnDebug(const FString& Status, const FColor& Color) const
{
	if (!bEnableDebug || !bDrawDebugSpawnLocation || !GetWorld())
	{
		return;
	}

	const FVector SurfaceLocation = GetSpawnerMeshTopLocation();
	const FVector SpawnLocation = GetItemSpawnTransform().GetLocation();
	const FVector UpVector = (SpawnLocation - SurfaceLocation).GetSafeNormal();
	const FVector LabelLocation = SpawnLocation +
		(UpVector.IsNearlyZero() ? FVector::UpVector : UpVector) * 18.0f;

	DrawDebugLine(GetWorld(), SurfaceLocation, SpawnLocation, Color, false,
		DebugDisplayDuration, 0, 2.5f);
	DrawDebugSphere(GetWorld(), SpawnLocation, 12.0f, 16, Color, false,
		DebugDisplayDuration, 0, 2.0f);
	DrawDebugString(GetWorld(), LabelLocation,
		FString::Printf(TEXT("%s | %s"), *GetName(), *Status),
		nullptr, Color, DebugDisplayDuration, false, 1.1f);
}

void AItemSpawnPoint::InitializeSpawnGroup()
{
	if (!HasAuthority() || !bSpawnPointEnabled || bEndingPlay)
	{
		return;
	}

	TArray<AActor*> FoundActors;
	UGameplayStatics::GetAllActorsOfClass(this, StaticClass(), FoundActors);

	TArray<AItemSpawnPoint*> MatchingPoints;
	for (AActor* FoundActor : FoundActors)
	{
		AItemSpawnPoint* Point = Cast<AItemSpawnPoint>(FoundActor);
		if (IsValid(Point) && Point->bSpawnPointEnabled && Point->SpawnGroup == SpawnGroup)
		{
			MatchingPoints.Add(Point);
		}
	}

	MatchingPoints.Sort([](const AItemSpawnPoint& Left, const AItemSpawnPoint& Right)
	{
		return Left.GetPathName() < Right.GetPathName();
	});

	if (MatchingPoints.IsEmpty())
	{
		return;
	}

	AItemSpawnPoint* Coordinator = MatchingPoints[0];
	for (AItemSpawnPoint* Point : MatchingPoints)
	{
		Point->GroupCoordinator = Coordinator;
	}

	if (Coordinator->bGroupInitialized)
	{
		return;
	}

	Coordinator->GroupPoints.Reset(MatchingPoints.Num());
	for (AItemSpawnPoint* Point : MatchingPoints)
	{
		Coordinator->GroupPoints.Add(Point);
	}

	Coordinator->bGroupInitialized = true;
	Coordinator->SpawnRandomStream.Initialize(
		Coordinator->RandomSeed >= 0 ? Coordinator->RandomSeed : FMath::Rand());
	Coordinator->DebugEvent(FString::Printf(
		TEXT("GROUP INITIALIZED | Group=%s | Points=%d | Initial=%d | Delay=%.1fs | Seed=%d"),
		*Coordinator->SpawnGroup.ToString(), MatchingPoints.Num(),
		Coordinator->InitialSpawnCount, Coordinator->RespawnDelaySeconds,
		Coordinator->SpawnRandomStream.GetInitialSeed()));

	for (AItemSpawnPoint* Point : MatchingPoints)
	{
		if (Point->SpawnItemClass != Coordinator->SpawnItemClass ||
			Point->InitialItemOverrides != Coordinator->InitialItemOverrides ||
			Point->InitialSpawnCount != Coordinator->InitialSpawnCount ||
			!FMath::IsNearlyEqual(Point->RespawnDelaySeconds, Coordinator->RespawnDelaySeconds))
		{
			UE_LOG(LogItemSpawnPoint, Warning,
				TEXT("Item spawn group '%s' has different per-instance settings. "
					 "The coordinator '%s' settings will be used."),
				*SpawnGroup.ToString(), *Coordinator->GetName());
			break;
		}
	}

	Coordinator->ValidateGroupConfiguration();

	if (Coordinator->bSpawnOnBeginPlay)
	{
		Coordinator->SpawnInitialItems();
	}
}

void AItemSpawnPoint::ValidateGroupConfiguration() const
{
	if (!SpawnItemClass)
	{
		UE_LOG(LogItemSpawnPoint, Error,
			TEXT("[%s] SpawnItemClass is empty. No default item can be spawned."), *GetName());
	}

	if (InitialSpawnCount > GroupPoints.Num())
	{
		UE_LOG(LogItemSpawnPoint, Warning,
			TEXT("[%s] InitialSpawnCount=%d exceeds point count=%d. It will be clamped."),
			*GetName(), InitialSpawnCount, GroupPoints.Num());
	}

	for (int32 LeftIndex = 0; LeftIndex < GroupPoints.Num(); ++LeftIndex)
	{
		const AItemSpawnPoint* LeftPoint = GroupPoints[LeftIndex];
		if (!IsValid(LeftPoint))
		{
			continue;
		}

		for (int32 RightIndex = LeftIndex + 1; RightIndex < GroupPoints.Num(); ++RightIndex)
		{
			const AItemSpawnPoint* RightPoint = GroupPoints[RightIndex];
			if (IsValid(RightPoint) && FVector::DistSquared(
				LeftPoint->GetItemSpawnTransform().GetLocation(),
				RightPoint->GetItemSpawnTransform().GetLocation()) < 1.0f)
			{
				UE_LOG(LogItemSpawnPoint, Warning,
					TEXT("Spawn points '%s' and '%s' overlap."),
					*LeftPoint->GetName(), *RightPoint->GetName());
			}
		}
	}
}

void AItemSpawnPoint::SpawnInitialItems()
{
	const int32 SpawnCount = FMath::Clamp(InitialSpawnCount, 0, GroupPoints.Num());
	DebugEvent(FString::Printf(TEXT("INITIAL SPAWN START | Requested=%d | Actual=%d"),
		InitialSpawnCount, SpawnCount));
	int32 SpawnedCount = 0;
	for (int32 Index = 0; Index < SpawnCount; ++Index)
	{
		const TSubclassOf<AActor> ItemClass = InitialItemOverrides.IsValidIndex(Index) && InitialItemOverrides[Index]
			? InitialItemOverrides[Index] : SpawnItemClass;
		if (!SpawnAtRandomEmptyPoint(ItemClass))
		{
			UE_LOG(LogItemSpawnPoint, Error,
				TEXT("[%s] Initial spawn stopped at %d/%d."),
				*GetName(), SpawnedCount, SpawnCount);
			break;
		}
		++SpawnedCount;
	}
	DebugEvent(FString::Printf(TEXT("INITIAL SPAWN COMPLETE | Spawned=%d/%d"),
		SpawnedCount, SpawnCount), SpawnedCount == SpawnCount ? FColor::Green : FColor::Red);
}

bool AItemSpawnPoint::SpawnAtPoint(AItemSpawnPoint* TargetPoint, const TSubclassOf<AActor> ItemClass)
{
	if (!IsValid(TargetPoint))
	{
		UE_LOG(LogItemSpawnPoint, Error, TEXT("[%s] Spawn failed: target point is invalid."), *GetName());
		return false;
	}
	if (TargetPoint->IsOccupied())
	{
		UE_LOG(LogItemSpawnPoint, Warning,
			TEXT("[%s] Spawn skipped: '%s' is occupied by '%s'."),
			*GetName(), *TargetPoint->GetName(),
			*TargetPoint->CurrentItem->GetName());
		return false;
	}
	if (!ItemClass || !GetWorld())
	{
		UE_LOG(LogItemSpawnPoint, Error,
			TEXT("[%s] Spawn failed: ItemClass=%s World=%s."),
			*GetName(), ItemClass ? TEXT("Valid") : TEXT("None"),
			GetWorld() ? TEXT("Valid") : TEXT("None"));
		return false;
	}

	FActorSpawnParameters SpawnParameters;
	SpawnParameters.SpawnCollisionHandlingOverride =
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FTransform SpawnTransform = TargetPoint->GetItemSpawnTransform();
	TargetPoint->DebugEvent(FString::Printf(
		TEXT("SPAWN ATTEMPT | Class=%s | Location=%s"),
		*ItemClass->GetName(), *SpawnTransform.GetLocation().ToCompactString()));

	AActor* SpawnedItem = GetWorld()->SpawnActor<AActor>(
		ItemClass,
		SpawnTransform,
		SpawnParameters);

	if (!IsValid(SpawnedItem))
	{
		UE_LOG(LogItemSpawnPoint, Error, TEXT("Failed to spawn an item at '%s'."), *TargetPoint->GetName());
		TargetPoint->DrawSpawnDebug(TEXT("SPAWN FAILED"), FColor::Red);
		return false;
	}

	TargetPoint->CurrentItem = SpawnedItem;
	SpawnedItem->OnDestroyed.AddDynamic(TargetPoint, &AItemSpawnPoint::HandleSpawnedItemDestroyed);
	TargetPoint->OnItemSpawned.Broadcast(TargetPoint, SpawnedItem);
	TargetPoint->DebugEvent(FString::Printf(
		TEXT("SPAWN SUCCESS | Item=%s | Location=%s | SurfaceOffset=%.1f | ActualOffset=%.1f"),
		*SpawnedItem->GetName(),
		*SpawnedItem->GetActorLocation().ToCompactString(),
		TargetPoint->SpawnHeightAboveMesh,
		FVector::Distance(TargetPoint->GetSpawnerMeshTopLocation(),
			SpawnedItem->GetActorLocation())), FColor::Green);
	TargetPoint->DrawSpawnDebug(TEXT("OCCUPIED"), FColor::Green);
	return true;
}

bool AItemSpawnPoint::SpawnAtRandomEmptyPoint(const TSubclassOf<AActor> ItemClass)
{
	TArray<AItemSpawnPoint*> EmptyPoints;
	for (AItemSpawnPoint* Point : GroupPoints)
	{
		if (IsValid(Point) && Point->bSpawnPointEnabled && !Point->IsOccupied())
		{
			EmptyPoints.Add(Point);
		}
	}

	if (EmptyPoints.IsEmpty())
	{
		DebugEvent(TEXT("NO EMPTY POINT | Spawn deferred"), FColor::Orange);
		return false;
	}

	const int32 RandomIndex = SpawnRandomStream.RandRange(0, EmptyPoints.Num() - 1);
	DebugEvent(FString::Printf(
		TEXT("RANDOM POINT | Empty=%d | Index=%d | Selected=%s"),
		EmptyPoints.Num(), RandomIndex, *EmptyPoints[RandomIndex]->GetName()));
	return SpawnAtPoint(EmptyPoints[RandomIndex], ItemClass);
}

AItemSpawnPoint* AItemSpawnPoint::ResolveCoordinator()
{
	if (!IsValid(GroupCoordinator))
	{
		InitializeSpawnGroup();
	}
	return IsValid(GroupCoordinator) ? GroupCoordinator.Get() : this;
}

bool AItemSpawnPoint::SpawnOneItemNow()
{
	if (!HasAuthority() || bEndingPlay)
	{
		DebugEvent(TEXT("SPAWN NOW REJECTED | Not authority or ending play"), FColor::Red);
		return false;
	}

	AItemSpawnPoint* Coordinator = ResolveCoordinator();
	const bool bSpawned = Coordinator && Coordinator->SpawnAtRandomEmptyPoint(Coordinator->SpawnItemClass);
	DebugEvent(bSpawned ? TEXT("SPAWN NOW SUCCESS") : TEXT("SPAWN NOW FAILED"),
		bSpawned ? FColor::Green : FColor::Red);
	return bSpawned;
}

void AItemSpawnPoint::RequestRespawn()
{
	if (!HasAuthority() || bEndingPlay)
	{
		return;
	}

	if (AItemSpawnPoint* Coordinator = ResolveCoordinator())
	{
		DebugEvent(FString::Printf(TEXT("MANUAL RESPAWN REQUEST | Coordinator=%s"),
			*Coordinator->GetName()), FColor::Orange);
		Coordinator->ScheduleRespawn(Coordinator->SpawnItemClass);
	}
}

void AItemSpawnPoint::ScheduleRespawn(const TSubclassOf<AActor> ItemClass)
{
	if (bEndingPlay || !ItemClass)
	{
		return;
	}

	++PendingRespawnCount;
	DebugEvent(FString::Printf(
		TEXT("RESPAWN SCHEDULED | Delay=%.1fs | Pending=%d"),
		RespawnDelaySeconds, PendingRespawnCount), FColor::Orange);
	FTimerDelegate Respawn = FTimerDelegate::CreateUObject(this, &AItemSpawnPoint::HandleRespawnTimerElapsed, ItemClass);
	if (RespawnDelaySeconds <= 0.0f)
	{
		GetWorldTimerManager().SetTimerForNextTick(MoveTemp(Respawn));
		return;
	}

	FTimerHandle IndependentTimerHandle;
	GetWorldTimerManager().SetTimer(
		IndependentTimerHandle,
		MoveTemp(Respawn),
		RespawnDelaySeconds,
		false);
}

void AItemSpawnPoint::HandleRespawnTimerElapsed(const TSubclassOf<AActor> ItemClass)
{
	PendingRespawnCount = FMath::Max(0, PendingRespawnCount - 1);
	DebugEvent(FString::Printf(TEXT("RESPAWN TIMER ELAPSED | Remaining=%d"),
		PendingRespawnCount), FColor::Yellow);

	if (!SpawnAtRandomEmptyPoint(ItemClass) && !bEndingPlay)
	{
		// A temporary lack of empty points should not lose a queued replacement.
		++PendingRespawnCount;
		DebugEvent(FString::Printf(
			TEXT("RESPAWN RETRY | No empty point, retry in 1s | Pending=%d"),
			PendingRespawnCount), FColor::Red);
		FTimerHandle RetryTimerHandle;
		GetWorldTimerManager().SetTimer(
			RetryTimerHandle,
			FTimerDelegate::CreateUObject(this, &AItemSpawnPoint::HandleRespawnTimerElapsed, ItemClass),
			1.0f,
			false);
	}
}

AItemSpawnPoint* AItemSpawnPoint::FindPointHoldingItem(const AActor* Item) const
{
	if (!Item)
	{
		return nullptr;
	}

	const AItemSpawnPoint* Coordinator = IsValid(GroupCoordinator) ? GroupCoordinator.Get() : this;
	for (AItemSpawnPoint* Point : Coordinator->GroupPoints)
	{
		if (IsValid(Point) && Point->CurrentItem == Item)
		{
			return Point;
		}
	}
	return CurrentItem == Item ? const_cast<AItemSpawnPoint*>(this) : nullptr;
}

void AItemSpawnPoint::NotifyItemPickedUp(AActor* PickedUpItem)
{
	if (!HasAuthority() || !IsValid(PickedUpItem) || bEndingPlay)
	{
		DebugEvent(TEXT("PICKUP NOTIFY REJECTED | Invalid item, not authority, or ending play"),
			FColor::Red);
		return;
	}

	AItemSpawnPoint* Coordinator = ResolveCoordinator();
	AItemSpawnPoint* OccupiedPoint = Coordinator ? Coordinator->FindPointHoldingItem(PickedUpItem) : nullptr;
	if (!OccupiedPoint)
	{
		UE_LOG(LogItemSpawnPoint, Warning,
			TEXT("[%s] Pickup item '%s' does not belong to this spawn group."),
			*GetName(), *PickedUpItem->GetName());
		return;
	}

	PickedUpItem->OnDestroyed.RemoveDynamic(
		OccupiedPoint, &AItemSpawnPoint::HandleSpawnedItemDestroyed);
	OccupiedPoint->CurrentItem = nullptr;
	OccupiedPoint->DebugEvent(FString::Printf(TEXT("PICKED UP | Item=%s"),
		*PickedUpItem->GetName()), FColor::Yellow);
	OccupiedPoint->DrawSpawnDebug(TEXT("EMPTY / PICKED UP"), FColor::Yellow);

	if (Coordinator->bRespawnWhenItemDestroyed)
	{
		Coordinator->ScheduleRespawn(PickedUpItem->GetClass());
	}
}

void AItemSpawnPoint::HandleSpawnedItemDestroyed(AActor* DestroyedActor)
{
	if (bEndingPlay || !DestroyedActor || DestroyedActor != CurrentItem)
	{
		return;
	}

	const FString DestroyedName = DestroyedActor->GetName();
	CurrentItem = nullptr;
	DebugEvent(FString::Printf(TEXT("ITEM DESTROYED / PICKUP DETECTED | Item=%s"),
		*DestroyedName), FColor::Yellow);
	DrawSpawnDebug(TEXT("EMPTY / TIMER START"), FColor::Yellow);
	AItemSpawnPoint* Coordinator = ResolveCoordinator();
	if (Coordinator && Coordinator->bRespawnWhenItemDestroyed)
	{
		Coordinator->ScheduleRespawn(DestroyedActor->GetClass());
	}
}

#if !UE_BUILD_SHIPPING
namespace ItemSpawnPointDebugCommands
{
static TArray<AItemSpawnPoint*> FindPoints(UWorld* World)
{
	TArray<AItemSpawnPoint*> Points;
	if (!World)
	{
		return Points;
	}

	TArray<AActor*> FoundActors;
	UGameplayStatics::GetAllActorsOfClass(World, AItemSpawnPoint::StaticClass(), FoundActors);
	for (AActor* Actor : FoundActors)
	{
		if (AItemSpawnPoint* Point = Cast<AItemSpawnPoint>(Actor))
		{
			Points.Add(Point);
		}
	}
	return Points;
}

static void Dump(UWorld* World)
{
	const TArray<AItemSpawnPoint*> Points = FindPoints(World);
	UE_LOG(LogItemSpawnPoint, Display,
		TEXT("ITEM_SPAWNER_DUMP_BEGIN | World=%s | Points=%d"),
		World ? *World->GetName() : TEXT("None"), Points.Num());

	for (const AItemSpawnPoint* Point : Points)
	{
		UE_LOG(LogItemSpawnPoint, Display,
			TEXT("ITEM_SPAWNER_DUMP | Point=%s | Spawn=%s | %s"),
			*Point->GetName(),
			*Point->GetItemSpawnTransform().GetLocation().ToCompactString(),
			*Point->GetDebugState());
	}
	UE_LOG(LogItemSpawnPoint, Display, TEXT("ITEM_SPAWNER_DUMP_END"));
}

static void SpawnOne(UWorld* World)
{
	const TArray<AItemSpawnPoint*> Points = FindPoints(World);
	if (Points.IsEmpty() || !Points[0]->SpawnOneItemNow())
	{
		UE_LOG(LogItemSpawnPoint, Error,
			TEXT("ITEM_SPAWNER_DEBUG_SPAWN_FAILED | No point or no empty location."));
	}
}

static void TestPickup(const TArray<FString>& Args, UWorld* World)
{
	TArray<AItemSpawnPoint*> Points = FindPoints(World);
	const float TestDelay = Args.IsEmpty() ? 1.0f : FMath::Max(0.0f, FCString::Atof(*Args[0]));

	for (AItemSpawnPoint* Point : Points)
	{
		Point->RespawnDelaySeconds = TestDelay;
	}

	for (AItemSpawnPoint* Point : Points)
	{
		if (AActor* Item = Point->GetCurrentItem())
		{
			UE_LOG(LogItemSpawnPoint, Display,
				TEXT("ITEM_SPAWNER_TEST_PICKUP | Point=%s | Item=%s | Delay=%.2fs"),
				*Point->GetName(), *Item->GetName(), TestDelay);
			Item->Destroy();
			return;
		}
	}

	UE_LOG(LogItemSpawnPoint, Error,
		TEXT("ITEM_SPAWNER_TEST_PICKUP_FAILED | No occupied spawn point."));
}

static FAutoConsoleCommandWithWorld DumpCommand(
	TEXT("Drunken.ItemSpawner.Dump"),
	TEXT("Log every item spawn point, exact spawn position, occupancy, and pending count."),
	FConsoleCommandWithWorldDelegate::CreateStatic(&Dump));

static FAutoConsoleCommandWithWorld SpawnOneCommand(
	TEXT("Drunken.ItemSpawner.SpawnOne"),
	TEXT("Immediately spawn one item at a random empty point."),
	FConsoleCommandWithWorldDelegate::CreateStatic(&SpawnOne));

static FAutoConsoleCommandWithWorldAndArgs TestPickupCommand(
	TEXT("Drunken.ItemSpawner.TestPickup"),
	TEXT("Destroy one spawned item and test one-for-one respawn. Optional delay argument, default 1 second."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&TestPickup));
}
#endif
