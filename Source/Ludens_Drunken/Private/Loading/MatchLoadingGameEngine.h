#pragma once

#include "Engine/GameEngine.h"
#include "MatchLoadingGameEngine.generated.h"

UCLASS()
class UMatchLoadingGameEngine : public UGameEngine
{
    GENERATED_BODY()

public:
    static constexpr const TCHAR* LoadingMovieName = TEXT("StartScene");

    virtual bool IsRenderingSuspended() const override;
};
