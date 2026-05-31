// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "DrunkenCharacter.generated.h"

UCLASS()
class LUDENS_DRUNKEN_API ADrunkenCharacter : public ACharacter
{
    GENERATED_BODY()

public:
    // Sets default values for this character's properties
    ADrunkenCharacter();

protected:
    // ⭐️ 중요: 동기화 변수를 세팅하기 위한 필수 함수.
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

    // ---------------------------------------------------
    // [1] 네트워크 변수
    // ---------------------------------------------------
    // 현재 들고 있는 술병. 이 값이 변하면 OnRep_HeldBottle 함수가 모든 클라이언트에서 자동 실행됨.
    UPROPERTY(ReplicatedUsing = OnRep_HeldBottle, BlueprintReadOnly, Category = "Network")
    AActor* HeldBottle;

    // 클라이언트의 화면을 갱신해 주는 RepNotify 함수
    UFUNCTION()
    void OnRep_HeldBottle();

    // ---------------------------------------------------
    // [2] 서버 통신 (RPC)
    // ---------------------------------------------------
    // 클라이언트가 라인 트레이스 성공 후 "이 술병 잡을게요/놓을게요"라고 서버에 요청하는 함수
    UFUNCTION(Server, Reliable, BlueprintCallable, Category = "Network")
    void Server_SetHeldBottle(AActor* InBottle);

    // ---------------------------------------------------
    // [3] 블루프린트 연결 고리
    // ---------------------------------------------------
    // C++에서 동기화가 완료되면 이 이벤트를 호출함. 
    // BP에서 이 이벤트를 받아 실제로 손 뼈(Socket)에 붙이거나 바닥에 떨어뜨리는 로직을 연결하면 돼!
    UFUNCTION(BlueprintImplementableEvent, Category = "Network")
    void OnBottleStateChanged(AActor* TargetBottle, bool bIsHolding);

};