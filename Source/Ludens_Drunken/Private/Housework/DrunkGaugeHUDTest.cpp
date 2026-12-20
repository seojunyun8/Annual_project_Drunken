#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Blueprint/WidgetTree.h"
#include "Blueprint/UserWidget.h"
#include "Components/ProgressBar.h"
#include "GameFramework/PlayerState.h"
#include "Misc/AutomationTest.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDrunkGaugeHUDTest, "Project.UI.DrunkGaugeHUDAssets",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDrunkGaugeHUDTest::RunTest(const FString& Parameters)
{
    UClass* StateClass = LoadClass<APlayerState>(nullptr,
        TEXT("/Game/Blueprints/BP_PlayerState.BP_PlayerState_C"));
    if (!TestNotNull(TEXT("BP_PlayerState loads"), StateClass))
    {
        return false;
    }

    const FIntProperty* Gauge = FindFProperty<FIntProperty>(StateClass, TEXT("DrunkGauge"));
    if (!TestNotNull(TEXT("DrunkGauge is an integer"), Gauge))
    {
        return false;
    }
    TestTrue(TEXT("DrunkGauge replicates to the Blocker client"), Gauge->HasAnyPropertyFlags(CPF_Net));

    for (const TCHAR* Path : {
        TEXT("/Game/UI/WBP_drinker.WBP_Drinker_C"),
        TEXT("/Game/UI/WBP_blocker.WBP_Blocker_C")})
    {
        UClass* WidgetClass = LoadClass<UUserWidget>(nullptr, Path);
        if (!TestNotNull(FString::Printf(TEXT("HUD loads: %s"), Path), WidgetClass))
        {
            continue;
        }
        const UWidgetBlueprintGeneratedClass* Generated = Cast<UWidgetBlueprintGeneratedClass>(WidgetClass);
        const UWidgetTree* Tree = Generated ? Generated->GetWidgetTreeArchetype() : nullptr;
        TestNotNull(FString::Printf(TEXT("Gauge progress bar exists: %s"), Path),
            Tree ? Cast<UProgressBar>(Tree->FindWidget(TEXT("ProgressBar_1"))) : nullptr);
    }
    return true;
}

#endif
