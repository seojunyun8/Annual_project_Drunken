#include "Housework/HouseworkNativeBase.h"

#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Housework/DrunkenPlayerController.h"
#include "Housework/HouseworkWidgetBase.h"
#include "UObject/StructOnScope.h"
#include "UObject/TopLevelAssetPath.h"
#include "UObject/UnrealType.h"

DEFINE_LOG_CATEGORY_STATIC(LogHouseworkNative, Log, All);

namespace HouseworkNative
{
const FTopLevelAssetPath BlockerClassPath(
    TEXT("/Game/FirstPerson/Blueprints/BP_BlockerCharacter"), TEXT("BP_BlockerCharacter_C"));
const FTopLevelAssetPath DrinkerClassPath(
    TEXT("/Game/FirstPerson/Blueprints/BP_DrinkerCharacter"), TEXT("BP_DrinkerCharacter_C"));

bool IsCharacterOfClass(const AActor* Actor, const FTopLevelAssetPath& BlueprintClassPath)
{
    for (const UClass* Class = IsValid(Actor) ? Actor->GetClass() : nullptr;
        Class; Class = Class->GetSuperClass())
    {
        if (Class->GetClassPathName() == BlueprintClassPath)
        {
            return true;
        }
    }
    return false;
}

bool GetBool(const UObject* Object, const FName Name, const bool Fallback = false)
{
    if (const FBoolProperty* Property = Object ? FindFProperty<FBoolProperty>(Object->GetClass(), Name) : nullptr)
    {
        return Property->GetPropertyValue_InContainer(Object);
    }
    return Fallback;
}

void SetBool(UObject* Object, const FName Name, const bool Value)
{
    if (FBoolProperty* Property = Object ? FindFProperty<FBoolProperty>(Object->GetClass(), Name) : nullptr)
    {
        Property->SetPropertyValue_InContainer(Object, Value);
    }
}

UObject* GetObject(const UObject* Object, const FName Name)
{
    if (const FObjectPropertyBase* Property = Object ? FindFProperty<FObjectPropertyBase>(Object->GetClass(), Name) : nullptr)
    {
        return Property->GetObjectPropertyValue_InContainer(Object);
    }
    return nullptr;
}

void SetObject(UObject* Object, const FName Name, UObject* Value)
{
    if (FObjectPropertyBase* Property = Object ? FindFProperty<FObjectPropertyBase>(Object->GetClass(), Name) : nullptr)
    {
        Property->SetObjectPropertyValue_InContainer(Object, Value);
    }
}

FText GetText(const UObject* Object, const FName Name)
{
    if (const FTextProperty* Property = Object ? FindFProperty<FTextProperty>(Object->GetClass(), Name) : nullptr)
    {
        return Property->GetPropertyValue_InContainer(Object);
    }
    return FText::GetEmpty();
}

void SetFunctionObjectParameter(UFunction* Function, uint8* Params, const FName Name, UObject* Value)
{
    if (FObjectPropertyBase* Property = Function ? FindFProperty<FObjectPropertyBase>(Function, Name) : nullptr)
    {
        Property->SetObjectPropertyValue_InContainer(Params, Value);
    }
}

bool SetFunctionNumberParameter(UFunction* Function, uint8* Params, const FName Name, const double Value)
{
    if (FDoubleProperty* Property = Function ? FindFProperty<FDoubleProperty>(Function, Name) : nullptr)
    {
        Property->SetPropertyValue_InContainer(Params, Value);
        return true;
    }
    if (FFloatProperty* Property = Function ? FindFProperty<FFloatProperty>(Function, Name) : nullptr)
    {
        Property->SetPropertyValue_InContainer(Params, static_cast<float>(Value));
        return true;
    }
    return false;
}

void InvokeNoArgs(UObject* Target, const FName FunctionName)
{
    if (UFunction* Function = Target ? Target->FindFunction(FunctionName) : nullptr)
    {
        Target->ProcessEvent(Function, nullptr);
    }
}
}

AHouseworkNativeBase::AHouseworkNativeBase()
{
    PrimaryActorTick.bCanEverTick = false;
    bReplicates = true;
}

void AHouseworkNativeBase::BeginPlay()
{
    Super::BeginPlay();

    static const FName SphereHandle(TEXT("GizmoSphereHandle"));
    static const FName BoxHandle(TEXT("GizmoBoxHandle"));
    constexpr double MinimumInteractionExtent = 30.0;

    TInlineComponentArray<UStaticMeshComponent*> MeshComponents(this);
    for (UStaticMeshComponent* MeshComponent : MeshComponents)
    {
        const UStaticMesh* Mesh = MeshComponent->GetStaticMesh();
        if (!Mesh || !MeshComponent->IsVisible() || !MeshComponent->IsQueryCollisionEnabled()
            || (Mesh->GetFName() != SphereHandle && Mesh->GetFName() != BoxHandle)
            || MeshComponent->GetCollisionResponseToChannel(ECC_Visibility) != ECR_Block)
        {
            continue;
        }

        // Keep the interaction volume reachable above the floor even for very small placeholders.
        const FBoxSphereBounds Bounds = MeshComponent->Bounds;
        const FVector InteractionExtent = Bounds.BoxExtent.ComponentMax(FVector(MinimumInteractionExtent));
        const FVector Center = Bounds.Origin + FVector(0.0, 0.0, InteractionExtent.Z - Bounds.BoxExtent.Z);
        UBoxComponent* InteractionBox = NewObject<UBoxComponent>(this);
        AddInstanceComponent(InteractionBox);
        InteractionBox->SetupAttachment(MeshComponent);
        InteractionBox->SetAbsolute(false, true, true);
        InteractionBox->SetWorldLocation(Center);
        InteractionBox->InitBoxExtent(InteractionExtent);
        InteractionBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
        InteractionBox->SetCollisionResponseToAllChannels(ECR_Ignore);
        InteractionBox->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
        InteractionBox->SetGenerateOverlapEvents(false);
        InteractionBox->SetCanEverAffectNavigation(false);
        InteractionBox->RegisterComponent();
    }
}

bool AHouseworkNativeBase::IsBlockerCharacter(const AActor* Actor)
{
    return HouseworkNative::IsCharacterOfClass(Actor, HouseworkNative::BlockerClassPath);
}

bool AHouseworkNativeBase::IsDrinkerCharacter(const AActor* Actor)
{
    return HouseworkNative::IsCharacterOfClass(Actor, HouseworkNative::DrinkerClassPath);
}

bool AHouseworkNativeBase::CanHouseworkInteract(AActor* Interactor) const
{
    return IsBlockerCharacter(Interactor)
        && !HouseworkNative::GetBool(this, TEXT("Completed"))
        && !HouseworkNative::GetBool(this, TEXT("InProgress"));
}

FText AHouseworkNativeBase::GetHouseworkInteractionText(AActor* Interactor) const
{
    if (!CanHouseworkInteract(Interactor))
    {
        return FText::GetEmpty();
    }

    const FText InteractionText = HouseworkNative::GetText(this, TEXT("InteractionText"));
    return InteractionText.IsEmpty()
        ? NSLOCTEXT("Housework", "StartPrompt", "[E] 집안일 시작")
        : InteractionText;
}

void AHouseworkNativeBase::HandleHouseworkInteract(AActor* Interacter)
{
    StartHouseWork(Interacter);
}

void AHouseworkNativeBase::StartHouseWork(AActor* Interacter)
{
    if (!HasAuthority() || !CanHouseworkInteract(Interacter))
    {
        return;
    }

    APawn* Pawn = Cast<APawn>(Interacter);
    APlayerController* Controller = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
    if (!Controller)
    {
        return;
    }

    HouseworkNative::SetBool(this, TEXT("InProgress"), true);
    HouseworkNative::SetObject(this, TEXT("CurrentInteracter"), Interacter);
    HouseworkNative::SetObject(this, TEXT("CurrentController"), Controller);
    NativeCurrentInteracter = Interacter;
    NativeCurrentController = Controller;
    SetOwner(Controller);
    ForceNetUpdate();
    UE_LOG(LogHouseworkNative, Display,
        TEXT("Start %s by %s on %s; owner=%s"),
        *GetName(), *GetNameSafe(Interacter),
        HasAuthority() ? TEXT("server") : TEXT("client"), *GetNameSafe(GetOwner()));
    RequestOpenHouseworkUI(Controller);
}

void AHouseworkNativeBase::RequestOpenHouseworkUI(APlayerController* Controller)
{
    UClass* WidgetClass = Cast<UClass>(HouseworkNative::GetObject(this, TEXT("HouseworkWidghtClass")));
    if (!Controller || !WidgetClass)
    {
        HouseworkNative::SetBool(this, TEXT("InProgress"), false);
        return;
    }

    if (UFunction* Function = Controller->FindFunction(TEXT("Server_RequestStartHousework")))
    {
        FStructOnScope Parameters(Function);
        uint8* Memory = Parameters.GetStructMemory();
        HouseworkNative::SetFunctionObjectParameter(Function, Memory, TEXT("HouseworkOwner"), this);
        HouseworkNative::SetFunctionObjectParameter(Function, Memory, TEXT("WidgetClass"), WidgetClass);
        Controller->ProcessEvent(Function, Memory);
        return;
    }

    UUserWidget* Widget = CreateWidget<UUserWidget>(Controller, WidgetClass);
    if (!Widget)
    {
        HouseworkNative::SetBool(this, TEXT("InProgress"), false);
        return;
    }
    HouseworkNative::SetObject(Widget, TEXT("OwningHousework"), this);
    Widget->AddToViewport();
    Controller->bShowMouseCursor = true;
    UWidgetBlueprintLibrary::SetInputMode_GameAndUIEx(Controller, Widget, EMouseLockMode::DoNotLock, false, true);
    Controller->SetIgnoreMoveInput(true);
    Controller->SetIgnoreLookInput(true);
    if (UHouseworkWidgetBase* HouseworkWidget = Cast<UHouseworkWidgetBase>(Widget))
    {
        RegisterActiveWidget(HouseworkWidget);
    }
}

void AHouseworkNativeBase::RegisterActiveWidget(UHouseworkWidgetBase* Widget)
{
    NativeActiveWidget = Widget;
    HouseworkNative::SetObject(this, TEXT("ActiveWidget"), Widget);
    if (!NativeCurrentController.IsValid())
    {
        NativeCurrentController = Cast<APlayerController>(HouseworkNative::GetObject(this, TEXT("CurrentController")));
    }
}

void AHouseworkNativeBase::LockPlayerForHousework()
{
    APlayerController* Controller = NativeCurrentController.Get();
    if (!Controller)
    {
        Controller = Cast<APlayerController>(HouseworkNative::GetObject(this, TEXT("CurrentController")));
    }
    if (!Controller)
    {
        return;
    }

    Controller->SetIgnoreMoveInput(true);
    Controller->SetIgnoreLookInput(true);
    Controller->bShowMouseCursor = true;
    UWidgetBlueprintLibrary::SetInputMode_GameAndUIEx(Controller, NativeActiveWidget.Get(), EMouseLockMode::DoNotLock, false, true);
}

void AHouseworkNativeBase::HandleHouseworkCompleted()
{
    CompleteHousework();
}

void AHouseworkNativeBase::HandleHouseworkCancelled()
{
    CancelHousework();
}

void AHouseworkNativeBase::ApplySpeedDelta(APlayerController* Controller, const double Delta)
{
    if (!Controller)
    {
        return;
    }

    APawn* Pawn = Controller->GetPawn();
    ACharacter* Character = Cast<ACharacter>(Pawn);
    UCharacterMovementComponent* Movement = Character ? Character->GetCharacterMovement() : nullptr;
    if (!Movement)
    {
        UE_LOG(LogHouseworkNative, Warning,
            TEXT("Speed delta %.1f skipped for %s: no character movement"),
            Delta, *GetNameSafe(Pawn));
        return;
    }

    const float PreviousSpeed = Movement->MaxWalkSpeed;
    const float NewSpeed = FMath::Max(600.0f, Movement->MaxWalkSpeed + static_cast<float>(Delta));
    Movement->MaxWalkSpeed = NewSpeed;

    if (HasAuthority())
    {
        SetOwner(Controller);
        ClientApplyHouseworkSpeed(Character, NewSpeed);

        // The existing speed widget listens to this Blueprint function. Movement is
        // applied natively above; this call only keeps the cached/displayed value in sync.
        if (UFunction* BroadcastFunction = Controller->FindFunction(TEXT("BroadcastBlockerSpeed")))
        {
            FStructOnScope Parameters(BroadcastFunction);
            HouseworkNative::SetFunctionNumberParameter(
                BroadcastFunction, Parameters.GetStructMemory(), TEXT("NewSpeed"), NewSpeed);
            Controller->ProcessEvent(BroadcastFunction, Parameters.GetStructMemory());
        }
    }

    UE_LOG(LogHouseworkNative, Display,
        TEXT("Speed %s: %.1f -> %.1f (delta %.1f, authority=%d)"),
        *GetNameSafe(Character), PreviousSpeed, NewSpeed, Delta, HasAuthority() ? 1 : 0);
}

void AHouseworkNativeBase::ClientApplyHouseworkSpeed_Implementation(ACharacter* Character, const float NewSpeed)
{
    if (!Character)
    {
        const APlayerController* OwningController = Cast<APlayerController>(GetOwner());
        Character = OwningController ? Cast<ACharacter>(OwningController->GetPawn()) : nullptr;
    }

    if (UCharacterMovementComponent* Movement = Character ? Character->GetCharacterMovement() : nullptr)
    {
        Movement->MaxWalkSpeed = NewSpeed;
        UE_LOG(LogHouseworkNative, Display,
            TEXT("Client speed applied to %s: %.1f"), *GetNameSafe(Character), NewSpeed);
    }
}

void AHouseworkNativeBase::CompleteHousework()
{
    if (!HasAuthority())
    {
        UE_LOG(LogHouseworkNative, Display,
            TEXT("Requesting server completion for %s; owner=%s"),
            *GetName(), *GetNameSafe(GetOwner()));
        ServerCompleteHousework();
        return;
    }

    if (!HouseworkNative::GetBool(this, TEXT("InProgress")))
    {
        return;
    }

    HouseworkNative::SetBool(this, TEXT("Completed"), true);
    HouseworkNative::SetBool(this, TEXT("InProgress"), false);

    AActor* Interacter = NativeCurrentInteracter.Get();
    if (!Interacter)
    {
        Interacter = Cast<AActor>(HouseworkNative::GetObject(this, TEXT("CurrentInteracter")));
    }
    APawn* Pawn = Cast<APawn>(Interacter);
    APlayerController* Controller = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
    if (Controller && IsBlockerCharacter(Pawn))
    {
        HouseworkNative::SetObject(this, TEXT("RewardedBlockerController"), Controller);
        ApplySpeedDelta(Controller, 60.0);
        if (ADrunkenPlayerController* DrunkenController = Cast<ADrunkenPlayerController>(Controller))
        {
            DrunkenController->AdjustCompletedHouseworkCount(1);
        }
    }

    ForceNetUpdate();
    EndHouseworkSession();
    OnHouseworkCompletedInternal();
}

void AHouseworkNativeBase::ServerCompleteHousework_Implementation()
{
    if (!HasAuthority())
    {
        return;
    }

    UE_LOG(LogHouseworkNative, Display,
        TEXT("Server received completion for %s from owner=%s"),
        *GetName(), *GetNameSafe(GetOwner()));
    CompleteHousework();
}

void AHouseworkNativeBase::CancelHousework()
{
    if (!HasAuthority())
    {
        ServerCancelHousework();
        return;
    }

    if (!HouseworkNative::GetBool(this, TEXT("InProgress")))
    {
        return;
    }
    HouseworkNative::SetBool(this, TEXT("InProgress"), false);
    EndHouseworkSession();
}

void AHouseworkNativeBase::ServerCancelHousework_Implementation()
{
    if (HasAuthority())
    {
        CancelHousework();
    }
}

void AHouseworkNativeBase::EndHouseworkSession()
{
    APlayerController* Controller = NativeCurrentController.Get();
    if (!Controller)
    {
        Controller = Cast<APlayerController>(HouseworkNative::GetObject(this, TEXT("CurrentController")));
    }

    if (Controller && Controller->FindFunction(TEXT("CloseHouseworkUI")))
    {
        HouseworkNative::InvokeNoArgs(Controller, TEXT("CloseHouseworkUI"));
    }
    else
    {
        if (UUserWidget* Widget = NativeActiveWidget.Get())
        {
            Widget->RemoveFromParent();
        }
        if (Controller)
        {
            UWidgetBlueprintLibrary::SetInputMode_GameOnly(Controller, false);
            Controller->bShowMouseCursor = false;
            Controller->SetIgnoreMoveInput(false);
            Controller->SetIgnoreLookInput(false);
        }
    }

    NativeActiveWidget.Reset();
    HouseworkNative::SetObject(this, TEXT("ActiveWidget"), nullptr);
}

bool AHouseworkNativeBase::CanSabotageHousework(AActor* Saboteur) const
{
    return IsDrinkerCharacter(Saboteur)
        && HouseworkNative::GetBool(this, TEXT("Completed"))
        && !HouseworkNative::GetBool(this, TEXT("InProgress"));
}

bool AHouseworkNativeBase::TrySabotageHousework(AActor* Saboteur)
{
    if (!HasAuthority() || !CanSabotageHousework(Saboteur))
    {
        return false;
    }

    APlayerController* RewardedController = Cast<APlayerController>(
        HouseworkNative::GetObject(this, TEXT("RewardedBlockerController")));
    HouseworkNative::SetBool(this, TEXT("Completed"), false);
    HouseworkNative::SetBool(this, TEXT("InProgress"), false);
    if (IsValid(RewardedController))
    {
        ApplySpeedDelta(RewardedController, -60.0);
        if (ADrunkenPlayerController* DrunkenController = Cast<ADrunkenPlayerController>(RewardedController))
        {
            DrunkenController->AdjustCompletedHouseworkCount(-1);
        }
    }
    HouseworkNative::SetObject(this, TEXT("RewardedBlockerController"), nullptr);
    ForceNetUpdate();
    return true;
}

void AHouseworkNativeBase::OnRep_Completed()
{
}

void AHouseworkNativeBase::OnHouseworkCompletedInternal_Implementation()
{
}
