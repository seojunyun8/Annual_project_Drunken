#if WITH_EDITOR

#include "ItemSpawner/ItemSpawnPoint.h"

#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "HAL/IConsoleManager.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/PackageName.h"
#include "UObject/SavePackage.h"

namespace ItemSpawnPointBlueprintFactory
{
static void CreateOrUpdateBlueprint()
{
	static const TCHAR* PackageName = TEXT("/Game/Blueprints/Spawners/BP_ItemSpawnPoint");
	static const TCHAR* ObjectPath =
		TEXT("/Game/Blueprints/Spawners/BP_ItemSpawnPoint.BP_ItemSpawnPoint");

	UBlueprint* Blueprint = LoadObject<UBlueprint>(nullptr, ObjectPath);
	if (!Blueprint)
	{
		UPackage* Package = CreatePackage(PackageName);
		Blueprint = Cast<UBlueprint>(FKismetEditorUtilities::CreateBlueprint(
			AItemSpawnPoint::StaticClass(),
			Package,
			TEXT("BP_ItemSpawnPoint"),
			BPTYPE_Normal,
			UBlueprint::StaticClass(),
			UBlueprintGeneratedClass::StaticClass(),
			TEXT("CreateItemSpawnPointBlueprint")));
	}

	if (!Blueprint)
	{
		UE_LOG(LogTemp, Error, TEXT("ITEM_SPAWNER|Could not create BP_ItemSpawnPoint."));
		return;
	}

	if (Blueprint->ParentClass != AItemSpawnPoint::StaticClass())
	{
		UE_LOG(LogTemp, Error,
			TEXT("ITEM_SPAWNER|BP_ItemSpawnPoint exists with a different parent class."));
		return;
	}

	FKismetEditorUtilities::CompileBlueprint(Blueprint);
	AItemSpawnPoint* Defaults = Cast<AItemSpawnPoint>(Blueprint->GeneratedClass->GetDefaultObject());
	if (!Defaults)
	{
		UE_LOG(LogTemp, Error, TEXT("ITEM_SPAWNER|Could not access Blueprint defaults."));
		return;
	}

	UClass* BottleClass = LoadClass<AActor>(nullptr,
		TEXT("/Game/Blueprints/Interactables/Items/"
			 "BP_AlchoholBottleTest.BP_AlchoholBottleTest_C"));
	Defaults->SpawnItemClass = BottleClass;
	Defaults->InitialSpawnCount = 3;
	Defaults->RespawnDelaySeconds = 60.0f;
	Defaults->SpawnGroup = TEXT("Bottle");
	Defaults->SpawnHeightAboveMesh = 20.0f;
	Defaults->SpawnerMeshComponentName = TEXT("SpawnerMesh");
	Defaults->bDisableSpawnerMeshCollision = true;
	Defaults->bSpawnOnBeginPlay = true;
	Defaults->bRespawnWhenItemDestroyed = true;
	Defaults->bSpawnPointEnabled = true;
	Defaults->bEnableDebug = true;
	Defaults->bDrawDebugSpawnLocation = true;
	Defaults->bPrintDebugToScreen = true;

	Blueprint->MarkPackageDirty();
	UPackage* Package = Blueprint->GetOutermost();
	const FString Filename = FPackageName::LongPackageNameToFilename(
		Package->GetName(), FPackageName::GetAssetPackageExtension());

	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	SaveArgs.SaveFlags = SAVE_NoError;
	const bool bSaved = UPackage::SavePackage(Package, Blueprint, *Filename, SaveArgs);

	UE_LOG(LogTemp, Display,
		TEXT("ITEM_SPAWNER|Blueprint=%s|BottleClass=%s|Saved=%s"),
		*Blueprint->GetPathName(),
		BottleClass ? *BottleClass->GetPathName() : TEXT("None"),
		bSaved ? TEXT("true") : TEXT("false"));
}

static FAutoConsoleCommand CreateBlueprintCommand(
	TEXT("Drunken.CreateItemSpawnPointBlueprint"),
	TEXT("Create or update BP_ItemSpawnPoint with bottle respawn defaults."),
	FConsoleCommandDelegate::CreateStatic(&CreateOrUpdateBlueprint));
}

#endif
