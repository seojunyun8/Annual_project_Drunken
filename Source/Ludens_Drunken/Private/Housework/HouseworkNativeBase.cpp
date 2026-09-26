#include "Housework/HouseworkNativeBase.h"

#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Housework/HouseworkWidgetBase.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

namespace HouseworkNative
{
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

bool AHouseworkNativeBase::IsCharacterKind(const AActor* Actor, const TCHAR* BlueprintClassStem) const
{
    for (const UClass* Class = Actor ? Actor->GetClass() : nullptr; Class; Class = Class->GetSuperClass())
    {
        if (Class->GetName().Contains(BlueprintClassStem))
        {
            return true;
        }
    }
    return false;
}

bool AHouseworkNativeBase::CanHouseworkInteract(AActor* Interactor) const
{
    const bool bCompleted = HouseworkNative::GetBool(this, TEXT("Completed"));
    if (IsCharacterKind(Interactor, TEXT("BP_BlockerCharacter")))
    {
        return !bCompleted;
    }
    if (IsCharacterKind(Interactor, TEXT("BP_DrinkerCharacter")))
    {
        return bCompleted;
    }
    return false;
}

FText AHouseworkNativeBase::GetHouseworkInteractionText(AActor* Interactor) const
{
    if (HouseworkNative::GetBool(this, TEXT("Completed")))
    {
        return FText::GetEmpty();
    }
    return HouseworkNative::GetText(this, TEXT("InteractionText"));
}

void AHouseworkNativeBase::HandleHouseworkInteract(AActor* Interacter)
{
    if (CanHouseworkInteract(Interacter) && IsCharacterKind(Interacter, TEXT("BP_BlockerCharacter")))
    {
        StartHouseWork(Interacter);
    }
}

void AHouseworkNativeBase::StartHouseWork(AActor* Interacter)
{
    if (!IsValid(Interacter) || HouseworkNative::GetBool(this, TEXT("InProgress")))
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

void AHouseworkNativeBase::ApplySpeedDelta(APlayerController* Controller, const double Delta) const
{
    UFunction* Function = Controller ? Controller->FindFunction(TEXT("ApplyHouseworkSpeedDelta")) : nullptr;
    if (!Function)
    {
        return;
    }
    FStructOnScope Parameters(Function);
    if (FDoubleProperty* DoubleProperty = FindFProperty<FDoubleProperty>(Function, TEXT("Delta")))
    {
        DoubleProperty->SetPropertyValue_InContainer(Parameters.GetStructMemory(), Delta);
    }
    else if (FFloatProperty* FloatProperty = FindFProperty<FFloatProperty>(Function, TEXT("Delta")))
    {
        FloatProperty->SetPropertyValue_InContainer(Parameters.GetStructMemory(), static_cast<float>(Delta));
    }
    Controller->ProcessEvent(Function, Parameters.GetStructMemory());
}

void AHouseworkNativeBase::CompleteHousework()
{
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
    if (IsCharacterKind(Interacter, TEXT("BP_BlockerCharacter")))
    {
        APawn* Pawn = Cast<APawn>(Interacter);
        APlayerController* Controller = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
        if (Controller)
        {
            HouseworkNative::SetObject(this, TEXT("RewardedBlockerController"), Controller);
            ApplySpeedDelta(Controller, 60.0);
        }
    }

    ForceNetUpdate();
    EndHouseworkSession();
    OnHouseworkCompletedInternal();
}

void AHouseworkNativeBase::CancelHousework()
{
    if (!HouseworkNative::GetBool(this, TEXT("InProgress")))
    {
        return;
    }
    HouseworkNative::SetBool(this, TEXT("InProgress"), false);
    EndHouseworkSession();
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

void AHouseworkNativeBase::SabotageHousework()
{
    if (!HasAuthority()
        || !HouseworkNative::GetBool(this, TEXT("Completed"))
        || HouseworkNative::GetBool(this, TEXT("InProgress")))
    {
        return;
    }

    APlayerController* RewardedController = Cast<APlayerController>(
        HouseworkNative::GetObject(this, TEXT("RewardedBlockerController")));
    if (!RewardedController)
    {
        return;
    }

    HouseworkNative::SetBool(this, TEXT("Completed"), false);
    HouseworkNative::SetBool(this, TEXT("InProgress"), false);
    ApplySpeedDelta(RewardedController, -60.0);
    HouseworkNative::SetObject(this, TEXT("RewardedBlockerController"), nullptr);
    ForceNetUpdate();
}

void AHouseworkNativeBase::OnRep_Completed()
{
}

void AHouseworkNativeBase::OnHouseworkCompletedInternal_Implementation()
{
}
