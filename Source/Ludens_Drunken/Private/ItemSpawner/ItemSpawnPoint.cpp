#include "ItemSpawner/ItemSpawnPoint.h"

#include "Components/ArrowComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "TimerManager.h"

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

	if (HasAuthority() && bSpawnPointEnabled)
	{
		GetWorldTimerManager().SetTimerForNextTick(
			FTimerDelegate::CreateUObject(this, &AItemSpawnPoint::InitializeSpawnGroup));
	}
}

void AItemSpawnPoint::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	bEndingPlay = true;
	GetWorldTimerManager().ClearAllTimersForObject(this);

	if (IsValid(CurrentItem))
	{
		CurrentItem->OnDestroyed.RemoveDynamic(this, &AItemSpawnPoint::HandleSpawnedItemDestroyed);
	}

	Super::EndPlay(EndPlayReason);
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

	for (AItemSpawnPoint* Point : MatchingPoints)
	{
		if (Point->SpawnItemClass != Coordinator->SpawnItemClass ||
			Point->InitialSpawnCount != Coordinator->InitialSpawnCount ||
			!FMath::IsNearlyEqual(Point->RespawnDelaySeconds, Coordinator->RespawnDelaySeconds))
		{
			UE_LOG(LogTemp, Warning,
				TEXT("Item spawn group '%s' has different per-instance settings. "
					 "The coordinator '%s' settings will be used."),
				*SpawnGroup.ToString(), *Coordinator->GetName());
			break;
		}
	}

	if (Coordinator->bSpawnOnBeginPlay)
	{
		Coordinator->SpawnInitialItems();
	}
}

void AItemSpawnPoint::SpawnInitialItems()
{
	const int32 SpawnCount = FMath::Clamp(InitialSpawnCount, 0, GroupPoints.Num());
	for (int32 Index = 0; Index < SpawnCount; ++Index)
	{
		if (!SpawnAtRandomEmptyPoint())
		{
			break;
		}
	}
}

bool AItemSpawnPoint::SpawnAtPoint(AItemSpawnPoint* TargetPoint)
{
	if (!IsValid(TargetPoint) || TargetPoint->IsOccupied() || !SpawnItemClass || !GetWorld())
	{
		return false;
	}

	FActorSpawnParameters SpawnParameters;
	SpawnParameters.SpawnCollisionHandlingOverride =
		ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;

	AActor* SpawnedItem = GetWorld()->SpawnActor<AActor>(
		SpawnItemClass,
		TargetPoint->GetActorTransform(),
		SpawnParameters);

	if (!IsValid(SpawnedItem))
	{
		UE_LOG(LogTemp, Warning, TEXT("Failed to spawn an item at '%s'."), *TargetPoint->GetName());
		return false;
	}

	TargetPoint->CurrentItem = SpawnedItem;
	SpawnedItem->OnDestroyed.AddDynamic(TargetPoint, &AItemSpawnPoint::HandleSpawnedItemDestroyed);
	TargetPoint->OnItemSpawned.Broadcast(TargetPoint, SpawnedItem);
	return true;
}

bool AItemSpawnPoint::SpawnAtRandomEmptyPoint()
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
		return false;
	}

	const int32 RandomIndex = SpawnRandomStream.RandRange(0, EmptyPoints.Num() - 1);
	return SpawnAtPoint(EmptyPoints[RandomIndex]);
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
		return false;
	}

	AItemSpawnPoint* Coordinator = ResolveCoordinator();
	return Coordinator && Coordinator->SpawnAtRandomEmptyPoint();
}

void AItemSpawnPoint::RequestRespawn()
{
	if (!HasAuthority() || bEndingPlay)
	{
		return;
	}

	if (AItemSpawnPoint* Coordinator = ResolveCoordinator())
	{
		Coordinator->ScheduleRespawn();
	}
}

void AItemSpawnPoint::ScheduleRespawn()
{
	if (bEndingPlay)
	{
		return;
	}

	++PendingRespawnCount;
	if (RespawnDelaySeconds <= 0.0f)
	{
		GetWorldTimerManager().SetTimerForNextTick(
			FTimerDelegate::CreateUObject(this, &AItemSpawnPoint::HandleRespawnTimerElapsed));
		return;
	}

	FTimerHandle IndependentTimerHandle;
	GetWorldTimerManager().SetTimer(
		IndependentTimerHandle,
		this,
		&AItemSpawnPoint::HandleRespawnTimerElapsed,
		RespawnDelaySeconds,
		false);
}

void AItemSpawnPoint::HandleRespawnTimerElapsed()
{
	PendingRespawnCount = FMath::Max(0, PendingRespawnCount - 1);

	if (!SpawnAtRandomEmptyPoint() && !bEndingPlay)
	{
		// A temporary lack of empty points should not lose a queued replacement.
		++PendingRespawnCount;
		FTimerHandle RetryTimerHandle;
		GetWorldTimerManager().SetTimer(
			RetryTimerHandle,
			this,
			&AItemSpawnPoint::HandleRespawnTimerElapsed,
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
		return;
	}

	AItemSpawnPoint* Coordinator = ResolveCoordinator();
	AItemSpawnPoint* OccupiedPoint = Coordinator ? Coordinator->FindPointHoldingItem(PickedUpItem) : nullptr;
	if (!OccupiedPoint)
	{
		return;
	}

	PickedUpItem->OnDestroyed.RemoveDynamic(
		OccupiedPoint, &AItemSpawnPoint::HandleSpawnedItemDestroyed);
	OccupiedPoint->CurrentItem = nullptr;

	if (Coordinator->bRespawnWhenItemDestroyed)
	{
		Coordinator->ScheduleRespawn();
	}
}

void AItemSpawnPoint::HandleSpawnedItemDestroyed(AActor* DestroyedActor)
{
	if (bEndingPlay || DestroyedActor != CurrentItem)
	{
		return;
	}

	CurrentItem = nullptr;
	AItemSpawnPoint* Coordinator = ResolveCoordinator();
	if (Coordinator && Coordinator->bRespawnWhenItemDestroyed)
	{
		Coordinator->ScheduleRespawn();
	}
}
