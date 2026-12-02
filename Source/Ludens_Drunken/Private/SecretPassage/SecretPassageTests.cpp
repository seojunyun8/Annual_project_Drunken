#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "SecretPassage/SecretPassage.h"

#include "Camera/CameraComponent.h"
#include "Components/ArrowComponent.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Blueprint.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "KismetCompiler.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "TimerManager.h"
#include "UObject/StructOnScope.h"
#include "UObject/Script.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSecretPassageInteractionTest,
    "Project.SecretPassage.ExistingInterfaceAndPairBehavior",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSecretPassageInteractionTest::RunTest(const FString& Parameters)
{
    UBlueprint* Blueprint = LoadObject<UBlueprint>(nullptr,
        TEXT("/Game/Blueprints/Interactables/BP_SecretPassage.BP_SecretPassage"));
    UClass* Interface = LoadClass<UInterface>(nullptr,
        TEXT("/Game/Blueprints/Interface/BPI_Interactable.BPI_Interactable_C"));
    UClass* Drinker = LoadClass<ACharacter>(nullptr,
        TEXT("/Game/FirstPerson/Blueprints/BP_DrinkerCharacter.BP_DrinkerCharacter_C"));
    UClass* Blocker = LoadClass<ACharacter>(nullptr,
        TEXT("/Game/FirstPerson/Blueprints/BP_BlockerCharacter.BP_BlockerCharacter_C"));
    if (!TestNotNull(TEXT("Saved BP_SecretPassage exists"), Blueprint)
        || !TestNotNull(TEXT("Existing interface loads"), Interface)
        || !TestNotNull(TEXT("Existing Drinker loads"), Drinker)
        || !TestNotNull(TEXT("Existing Blocker loads"), Blocker))
    {
        return false;
    }
    FCompilerResultsLog CompileResults;
    FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::SkipSave, &CompileResults);
    TestEqual(TEXT("Saved Blueprint compiles without errors"), CompileResults.NumErrors, 0);
    TestEqual(TEXT("Saved Blueprint compiles without warnings"), CompileResults.NumWarnings, 0);
    UClass* PassageClass = Blueprint->GeneratedClass;
    if (!TestNotNull(TEXT("Blueprint generated class"), PassageClass))
    {
        return false;
    }
    TestTrue(TEXT("Implements the project's original BPI_Interactable"), PassageClass->ImplementsInterface(Interface));

    UWorld::InitializationValues Values;
    Values.AllowAudioPlayback(false).CreatePhysicsScene(true).ShouldSimulatePhysics(false)
        .EnableTraceCollision(true).CreateNavigation(false).CreateAISystem(false);
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, FName(TEXT("SecretPassageTest")),
        nullptr, true, ERHIFeatureLevel::Num, &Values);
    if (!TestNotNull(TEXT("Isolated test world"), World))
    {
        return false;
    }
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    // Run Blueprint events in this isolated world without starting the unrelated game mode/UI.
    FEditorScriptExecutionGuard ScriptGuard;
    ON_SCOPE_EXIT
    {
        GEngine->DestroyWorldContext(World);
        World->DestroyWorld(false);
    };
    AGameStateBase* GameState = World->SpawnActor<AGameStateBase>();
    World->SetGameState(GameState);
    FActorSpawnParameters Spawn;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    auto SpawnPassage = [&](const FVector& Location, float Yaw = 0.0f)
    {
        return World->SpawnActor<ASecretPassage>(PassageClass, Location, FRotator(0, Yaw, 0), Spawn);
    };
    ASecretPassage* A = SpawnPassage(FVector::ZeroVector);
    ASecretPassage* B = SpawnPassage(FVector(2000, 0, 0), 90.0f);
    ASecretPassage* C = SpawnPassage(FVector(6000, 0, 0));
    ASecretPassage* D = SpawnPassage(FVector(8000, 0, 0));
    ACharacter* Player = World->SpawnActor<ACharacter>(Drinker, FVector(-180, 0, 100), FRotator::ZeroRotator, Spawn);
    ACharacter* OtherPlayer = World->SpawnActor<ACharacter>(Drinker, FVector(-400, -400, 100), FRotator::ZeroRotator, Spawn);
    ACharacter* BlockerPlayer = World->SpawnActor<ACharacter>(Blocker, FVector(-400, 400, 100), FRotator::ZeroRotator, Spawn);
    if (!TestTrue(TEXT("All four endpoints and real character Blueprints spawn"),
        A && B && C && D && Player && OtherPlayer && BlockerPlayer))
    {
        return false;
    }
    APlayerController* Controller = World->SpawnActor<APlayerController>();
    Controller->Possess(Player);

    auto Invoke = [&](ASecretPassage* Passage, const TCHAR* FunctionName, AActor* Interactor,
        bool* OutCanInteract = nullptr, FText* OutText = nullptr)
    {
        UFunction* Function = Passage->FindFunction(FName(FunctionName));
        if (!TestNotNull(FString::Printf(TEXT("Interface function %s"), FunctionName), Function))
        {
            return;
        }
        FStructOnScope Params(Function);
        FObjectPropertyBase* InteractorProperty = FindFProperty<FObjectPropertyBase>(Function, TEXT("Interactor"));
        if (!TestNotNull(TEXT("Original interface Interactor parameter"), InteractorProperty))
        {
            return;
        }
        InteractorProperty->SetObjectPropertyValue_InContainer(Params.GetStructMemory(), Interactor);
        Passage->ProcessEvent(Function, Params.GetStructMemory());
        if (OutCanInteract)
        {
            FBoolProperty* Property = FindFProperty<FBoolProperty>(Function, TEXT("CanInteract"));
            if (TestNotNull(TEXT("Original interface boolean output"), Property))
            {
                *OutCanInteract = Property->GetPropertyValue_InContainer(Params.GetStructMemory());
            }
        }
        if (OutText)
        {
            FTextProperty* Property = FindFProperty<FTextProperty>(Function, TEXT("InteractionText"));
            if (TestNotNull(TEXT("Original interface text output"), Property))
            {
                *OutText = Property->GetPropertyValue_InContainer(Params.GetStructMemory());
            }
        }
    };
    auto CanInteract = [&](ASecretPassage* Passage, AActor* Interactor)
    {
        bool bCanInteract = false;
        Invoke(Passage, TEXT("CanInteract"), Interactor, &bCanInteract);
        return bCanInteract;
    };

    TestEqual(TEXT("Default cooldown is 30 seconds"), A->CooldownSeconds, 30.0f);
    TestTrue(TEXT("Saved Blueprint defaults reference the actual Drinker class"), A->DrinkerCharacterClass == Drinker);
    if (!TestNotNull(TEXT("Inherited PortalEffect component"), A->PortalEffect.Get())
        || !TestNotNull(TEXT("PortalEffect has a Niagara system"), A->PortalEffect->GetAsset()))
    {
        return false;
    }
    TestEqual(TEXT("Uses the project's portal system"), A->PortalEffect->GetAsset()->GetPathName(),
        FString(TEXT("/Game/Portal/Effects/NS_Portal.NS_Portal")));
    auto TickEffectTimers = [&]()
    {
        ++GFrameCounter;
        World->GetTimerManager().Tick(0.2f);
    };
    A->DispatchBeginPlay();
    TestFalse(TEXT("Unlinked passage effect starts hidden"), A->PortalEffect->IsVisible());
    TestFalse(TEXT("Unlinked passage is disabled"), CanInteract(A, Player));
    A->LinkedPassage = A;
    TestFalse(TEXT("Self link is disabled"), CanInteract(A, Player));
    A->LinkedPassage = B;
    TestFalse(TEXT("One-way link is disabled"), CanInteract(A, Player));
    B->LinkedPassage = A;
    C->LinkedPassage = D;
    D->LinkedPassage = C;
    B->DispatchBeginPlay();
    C->DispatchBeginPlay();
    D->DispatchBeginPlay();
    TickEffectTimers();
    TickEffectTimers();
    TestTrue(TEXT("Both ends show their effect once the pair is ready"),
        A->PortalEffect->IsVisible() && B->PortalEffect->IsVisible());
    TestTrue(TEXT("Native eligibility accepts paired Drinker"), A->CanPassageInteract(Player));
    TestTrue(TEXT("Paired passage initially usable by Drinker"), CanInteract(A, Player));
    TestFalse(TEXT("Blocker cannot use the passage"), CanInteract(A, BlockerPlayer));
    TestFalse(TEXT("Null interactor is rejected"), CanInteract(A, nullptr));
    FText Prompt;
    Invoke(A, TEXT("GetInteractionText"), Player, nullptr, &Prompt);
    TestEqual(TEXT("Available passage uses the existing Bold rich text style"),
        Prompt.ToString(), FString(TEXT("<Bold>[E]</> 비밀통로 사용하기")));
    Invoke(A, TEXT("GetInteractionText"), BlockerPlayer, nullptr, &Prompt);
    TestTrue(TEXT("Blocker receives no use prompt"), Prompt.IsEmpty());

    FHitResult Hit;
    FCollisionQueryParams Query;
    Query.AddIgnoredActor(Player);
    const bool bHit = World->LineTraceSingleByChannel(Hit,
        FVector(-250, 0, 100), FVector(0, 0, 100), ECC_Visibility, Query);
    TestTrue(TEXT("Existing Visibility Ray hits the Cube's owning passage"), bHit && Hit.GetActor() == A);
    TestFalse(TEXT("Passage does not use overlap events"), A->Cube->GetGenerateOverlapEvents());
    if (UCameraComponent* Camera = Player->FindComponentByClass<UCameraComponent>())
    {
        Camera->SetWorldLocationAndRotation(FVector(-180, 0, 100), FRotator::ZeroRotator);
    }
    UFunction* FindInteraction = Player->FindFunction(TEXT("FindInteractableActor"));
    if (TestNotNull(TEXT("Existing character Ray function"), FindInteraction))
    {
        FStructOnScope Params(FindInteraction);
        Player->ProcessEvent(FindInteraction, Params.GetStructMemory());
        auto* FoundProperty = FindFProperty<FObjectPropertyBase>(FindInteraction, TEXT("InteractableActor"));
        if (TestNotNull(TEXT("Existing Ray function output"), FoundProperty))
        {
            TestTrue(TEXT("Unmodified character Ray resolves BP_SecretPassage via original interface"),
                FoundProperty->GetObjectPropertyValue_InContainer(Params.GetStructMemory()) == A);
        }
    }

    const FVector OriginalLocation = Player->GetActorLocation();
    const FVector BlockerLocation = BlockerPlayer->GetActorLocation();
    A->SetRole(ROLE_SimulatedProxy);
    Invoke(A, TEXT("Interact"), Player);
    TestTrue(TEXT("Client-side interface invocation cannot teleport"), Player->GetActorLocation().Equals(OriginalLocation));
    TestEqual(TEXT("Client-side invocation cannot start cooldown"), A->GetRemainingCooldown(), 0.0f);
    A->SetRole(ROLE_Authority);
    Invoke(A, TEXT("Interact"), BlockerPlayer);
    TestTrue(TEXT("Calling Interact directly cannot move Blocker"), BlockerPlayer->GetActorLocation().Equals(BlockerLocation));
    Player->GetCharacterMovement()->Velocity = FVector(400, 0, 0);
    UFunction* ServerInteract = Player->FindFunction(TEXT("Server_TryInteract"));
    if (TestNotNull(TEXT("Existing character interaction RPC"), ServerInteract))
    {
        TestTrue(TEXT("Existing interaction is a server RPC"), ServerInteract->HasAllFunctionFlags(FUNC_Net | FUNC_NetServer));
        FStructOnScope Params(ServerInteract);
        auto* Target = FindFProperty<FObjectPropertyBase>(ServerInteract, TEXT("TargetActor"));
        if (TestNotNull(TEXT("Existing RPC target parameter"), Target))
        {
            Target->SetObjectPropertyValue_InContainer(Params.GetStructMemory(), A);
            Player->ProcessEvent(ServerInteract, Params.GetStructMemory());
        }
    }
    TestTrue(TEXT("Existing Interact event teleports Drinker to partner ExitPoint"),
        Player->GetActorLocation().Equals(B->ExitPoint->GetComponentLocation(), 0.1));
    TestTrue(TEXT("Character faces the destination arrow"),
        FMath::IsNearlyEqual(Player->GetActorRotation().Yaw, 90.0, 0.1));
    TestTrue(TEXT("Owning controller faces the destination arrow"),
        FMath::IsNearlyEqual(Controller->GetControlRotation().Yaw, 90.0, 0.1));
    TestTrue(TEXT("Previous movement velocity is cleared"), Player->GetVelocity().IsNearlyZero());
    TestTrue(TEXT("Both endpoints enter the full 30-second cooldown"),
        FMath::IsNearlyEqual(A->GetRemainingCooldown(), 30.0f, 0.01f)
        && FMath::IsNearlyEqual(B->GetRemainingCooldown(), 30.0f, 0.01f));
    TestFalse(TEXT("Successful interaction immediately hides both effects"),
        A->PortalEffect->IsVisible() || B->PortalEffect->IsVisible());
    TestTrue(TEXT("An unrelated ready pair keeps its effect"),
        C->PortalEffect->IsVisible() && D->PortalEffect->IsVisible());
    const FVector ArrivedLocation = Player->GetActorLocation();
    Invoke(B, TEXT("Interact"), Player);
    TestTrue(TEXT("Reverse use during cooldown cannot move the player"), Player->GetActorLocation().Equals(ArrivedLocation));
    TestFalse(TEXT("Cooldown is shared with another Drinker"), CanInteract(A, OtherPlayer));
    TestTrue(TEXT("An unrelated passage pair remains available"), CanInteract(C, OtherPlayer));
    Invoke(A, TEXT("GetInteractionText"), Player, nullptr, &Prompt);
    TestTrue(TEXT("Cooldown hides the interaction prompt"), Prompt.IsEmpty());

    for (int32 Step = 0; Step < 299; ++Step)
    {
        World->Tick(LEVELTICK_TimeOnly, 0.1f);
    }
    TestFalse(TEXT("Still locked before 30 seconds"), CanInteract(B, Player));
    TickEffectTimers();
    TestFalse(TEXT("Both effects stay off before cooldown expiry"),
        A->PortalEffect->IsVisible() || B->PortalEffect->IsVisible());
    World->Tick(LEVELTICK_TimeOnly, 0.2f);
    TickEffectTimers();
    TestTrue(TEXT("Unlocks after 30 seconds"), CanInteract(B, Player));
    TestTrue(TEXT("Both effects return after cooldown expiry"),
        A->PortalEffect->IsVisible() && B->PortalEffect->IsVisible());
    Invoke(B, TEXT("Interact"), Player);
    TestTrue(TEXT("Reverse direction returns to the first endpoint's ExitPoint"),
        Player->GetActorLocation().Equals(A->ExitPoint->GetComponentLocation(), 0.1));

    AActor* Obstacle = World->SpawnActor<AActor>();
    UBoxComponent* Box = NewObject<UBoxComponent>(Obstacle);
    Obstacle->SetRootComponent(Box);
    Box->InitBoxExtent(FVector(1000.0));
    Box->SetCollisionProfileName(TEXT("BlockAll"));
    Box->RegisterComponent();
    Obstacle->SetActorLocation(D->ExitPoint->GetComponentLocation());
    TestTrue(TEXT("Blocking test fixture intersects the destination capsule"), World->EncroachingBlockingGeometry(
        Player, D->ExitPoint->GetComponentLocation(), FRotator::ZeroRotator));
    Player->SetActorLocation(OriginalLocation);
    Invoke(C, TEXT("Interact"), Player);
    TestTrue(TEXT("Blocked exit leaves player in place"), Player->GetActorLocation().Equals(OriginalLocation));
    TestEqual(TEXT("Blocked exit consumes no cooldown"), C->GetRemainingCooldown(), 0.0f);
    TestTrue(TEXT("Failed teleport leaves both effects ready"),
        C->PortalEffect->IsVisible() && D->PortalEffect->IsVisible());
    const FVector ExitLocation = D->ExitPoint->GetComponentLocation();
    Box->SetBoxExtent(FVector(25.0, 25.0, 100.0));
    Obstacle->SetActorLocation(ExitLocation + FVector(0.0, 45.0, 0.0));
    TestTrue(TEXT("Smaller obstacle still overlaps the destination capsule"),
        World->EncroachingBlockingGeometry(Player, ExitLocation, FRotator::ZeroRotator));
    C->CooldownSeconds = 45.0f;
    Invoke(C, TEXT("Interact"), Player);
    const FVector AdjustedLocation = Player->GetActorLocation();
    TestTrue(TEXT("A shallow overlap moves the player to a nearby spot beside the obstacle"),
        !AdjustedLocation.Equals(ExitLocation, 0.1) && FVector::Dist(AdjustedLocation, ExitLocation) < 50.0);
    TestFalse(TEXT("The adjusted arrival is clear of blocking geometry"),
        World->EncroachingBlockingGeometry(Player, AdjustedLocation, FRotator::ZeroRotator));
    TestTrue(TEXT("Differing endpoint durations still produce one shared cooldown"),
        FMath::IsNearlyEqual(C->GetRemainingCooldown(), 45.0f)
        && FMath::IsNearlyEqual(D->GetRemainingCooldown(), 45.0f));
    TestTrue(TEXT("Endpoint actor replicates"), A->GetIsReplicated());
    B->Destroy();
    TestFalse(TEXT("Destroyed partner disables the passage safely"), CanInteract(A, Player));
    return true;
}

#endif
