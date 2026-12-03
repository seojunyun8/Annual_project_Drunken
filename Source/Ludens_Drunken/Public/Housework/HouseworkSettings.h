#pragma once

#include "Engine/DeveloperSettings.h"
#include "InputCoreTypes.h"
#include "HouseworkSettings.generated.h"

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Housework"))
class LUDENS_DRUNKEN_API UHouseworkSettings : public UDeveloperSettings
{
    GENERATED_BODY()

public:
    UPROPERTY(Config, EditAnywhere, Category = "Input")
    FKey ExitKey = EKeys::Escape;
};
