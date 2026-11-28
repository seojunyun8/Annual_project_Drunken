#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "BrewingDisplayItem.generated.h"

class UStaticMesh;
class UStaticMeshComponent;

/** Table visual for a staged inventory entry. The entry is held by the station until returned or consumed. */
UCLASS(NotPlaceable)
class ABrewingDisplayItem : public AActor
{
    GENERATED_BODY()

public:
    ABrewingDisplayItem();

    static ABrewingDisplayItem* Spawn(AActor& Station, UStaticMesh& Mesh, const FTransform& SurfaceTransform);

private:
    UFUNCTION()
    void OnRep_Mesh();

    void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

    UPROPERTY()
    TObjectPtr<UStaticMeshComponent> Display;

    UPROPERTY(ReplicatedUsing = OnRep_Mesh)
    TObjectPtr<UStaticMesh> Mesh;
};
