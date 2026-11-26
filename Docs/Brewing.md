# 술 제조대

`BP_BarTable`은 기존 `BPI_Interactable`로 제조 화면을 연다. PlayerController가 장착한 Pawn의 인벤토리를 서버에서 읽어 제조 화면에 표시하고, 조작 요청은 해당 PlayerController에서 서버로 전달한다.

`Drunken_prototype_stage`에 배치돼 있던 `BP_BarTable`과 `BP_BarTable2`를 사용한다. 시작 구역의 기존 술병 옆에 놓인 레몬과 술병을 **E**로 획득하고 제조대를 바라봐 **E**를 누르면 제조 화면이 열린다.

재료를 선택하면 서버가 현재 슬롯과 레시피를 확인한 뒤 기존 `RemoveItem`을 호출한다. 성공한 재료는 탁자에 표시된다. **초기화**는 기존 `AddItem`으로 재료를 돌려준다. 인벤토리가 가득 차면 돌려주지 못한 재료는 제조대에 남는다. 제조 중 화면을 닫아도 타이머는 계속 진행된다.

타이머가 끝나면 서버가 레몬주인 `BP_BrewedAlcohol`을 탁자 위에 배치한다. 결과 생성에 성공한 뒤에 재료를 소비한다. 완료 화면을 확인하고 월드에서 **E**로 결과물을 획득한다.

## 레시피 설정

`BP_BarTable`의 **Class Defaults → Brewing → Recipes**에서 재료, 결과 아이템 클래스, 시간을 설정한다. 기본 레시피는 레몬 1개와 기존 술병 1개를 사용해 5초 후 레몬주 1개를 만든다. 레몬 픽업은 기존 `SM_Lemon`의 메시와 재질을 복제한 `SM_LemonPickup`에 시선 판정용 단순 충돌을 추가하고, 기존 레몬 아이콘과 `BP_Item`의 획득 동작을 사용한다.

- 한 레시피에 재료를 1~3개 지정한다. 같은 재료가 두 개 필요하면 항목을 두 번 넣는다. 선택 순서는 결과에 영향을 주지 않는다.
- 같은 클래스에서 여러 재료를 구별할 때는 `ItemId`로 기존 `ST_ItemData.ItemID`를 지정한다. `DisplayMesh`를 비우면 재료 클래스의 스태틱 메시를 사용한다.
- 결과에는 정상 획득 동작과 `ItemData`가 설정된 `BP_Item` 자식 클래스를 지정한다.

## 박지환 담당 인벤토리 연동

| 항목 | 계약 |
| --- | --- |
| 기존 함수 | `BP_InventoryComponent.RemoveItem` |
| 입력 | `SlotIndex: int`. 제조대가 서버에서 재료의 클래스와 ID를 다시 확인한 슬롯 번호 |
| 출력 | `IsSuccess: bool`. 지정한 슬롯의 아이템을 제거했을 때 `true` |
| 성공 처리 | 지정한 슬롯을 비운다. 제조대는 제거 전에 읽어 둔 `ST_ItemData`를 보관하고, 초기화 시 기존 `AddItem`으로 돌려준다. |
| 실패 처리 | 인벤토리와 손에 든 아이템 상태를 유지한다. |

`main`의 `BP_InventoryComponent`가 서버에서 `RemoveItem`을 처리한다. 제거에 실패하면 제조대는 실패 메시지를 표시하고 임시 월드 표시를 제거한다.

에디터 자동화 테스트 `Project.Brewing.StationCompletesAndReleasesResult`는 실제 인벤토리 Blueprint를 사용해 선택 슬롯 제거, 재료 반환, 타이머, 결과 생성 및 제조대 상태 초기화를 검증한다.
