// Fill out your copyright notice in the Description page of Project Settings.


#include "DrunkenCharacter.h"
#include "Net/UnrealNetwork.h"


// Sets default values
ADrunkenCharacter::ADrunkenCharacter()
{
	bReplicates = true;
}

// ⭐️ 동기화 변수 등록 (DOREPLIFETIME)
void ADrunkenCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);

    // HeldBottle 변수를 네트워크를 통해 모든 클라이언트에게 동기화하겠다고 선언
    DOREPLIFETIME(ADrunkenCharacter, HeldBottle);
}

// ⭐️ 클라이언트가 호출하지만, 실제로는 '서버'에서만 실행되는 함수
void ADrunkenCharacter::Server_SetHeldBottle_Implementation(AActor* InBottle)
{
    // 서버가 캐릭터의 HeldBottle 변수를 업데이트함
    HeldBottle = InBottle;

    // [주의] 서버 자신은 변수가 바뀌어도 OnRep 함수가 자동 호출되지 않으므로 직접 호출해 줌
    bool bIsHolding = (HeldBottle != nullptr);
    OnBottleStateChanged(HeldBottle, bIsHolding);
}

// ⭐️ 서버가 HeldBottle 값을 바꾸면, '클라이언트들'에서 자동으로 실행되는 함수
void ADrunkenCharacter::OnRep_HeldBottle()
{
    // 변경된 술병 정보를 바탕으로 블루프린트 이벤트 호출
    bool bIsHolding = (HeldBottle != nullptr);
    OnBottleStateChanged(HeldBottle, bIsHolding);
}

