#include "BrewingDisplayItem.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"

ABrewingDisplayItem::ABrewingDisplayItem()
{
    bReplicates = true;
    SetReplicateMovement(true);
    Display = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Display"));
    SetRootComponent(Display);
    Display->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Display->SetGenerateOverlapEvents(false);
}

ABrewingDisplayItem* ABrewingDisplayItem::Spawn(AActor& Station, UStaticMesh& Mesh, const FTransform& SurfaceTransform)
{
    const FBox Bounds = Mesh.GetBoundingBox();
    const double MaxDimension = Bounds.GetSize().GetMax();
    if (MaxDimension <= UE_SMALL_NUMBER)
    {
        return nullptr;
    }

    constexpr double DisplaySize = 24.0;
    const double Scale = DisplaySize / MaxDimension;
    FVector MeshBottom = Bounds.GetCenter();
    MeshBottom.Z = Bounds.Min.Z;
    FTransform Transform = SurfaceTransform;
    Transform.SetScale3D(FVector(Scale));
    Transform.AddToTranslation(-Transform.TransformVector(MeshBottom));

    ABrewingDisplayItem* Item = Station.GetWorld()->SpawnActorDeferred<ABrewingDisplayItem>(
        StaticClass(), Transform, &Station, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
    if (Item)
    {
        Item->Mesh = &Mesh;
        Item->OnRep_Mesh();
        Item->FinishSpawning(Transform);
    }
    return Item;
}

void ABrewingDisplayItem::OnRep_Mesh()
{
    Display->SetStaticMesh(Mesh);
}

void ABrewingDisplayItem::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(ABrewingDisplayItem, Mesh);
}
