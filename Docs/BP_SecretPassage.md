# BP_SecretPassage

에셋: `/Game/Blueprints/Interactables/BP_SecretPassage`

기존 `BP_FirstPersonCharacter`의 Ray 탐색 → `Server_TryInteract` → `BPI_Interactable` 호출을 사용한다. 통로마다 키 입력이나 Overlap 이벤트를 추가하지 않는다. 추가 BP 종류는 하나다.

## 레벨 배치

1. `BP_SecretPassage`를 두 개 배치한다.
2. A의 **Linked Passage**를 B로, B의 **Linked Passage**를 A로 지정한다. 양쪽 모두 지정해야 사용할 수 있다.
3. 각 통로의 **ExitPoint**를 도착할 캐릭터의 캡슐 중심 위치에 맞춘다. 초록색 화살표가 도착 시 바라보는 방향이다. Cube와 벽 밖의 빈 공간에 둔다.

다른 쌍도 같은 BP를 두 개씩 배치하고 서로 연결한다. 레벨 블루프린트와 별도 매니저는 필요하지 않다. 현재 게임 레벨에는 배치 위치를 임의로 추가하지 않았다.

기본 Cube는 높이 200cm이고 바닥 기준으로 배치된다. 기본 ExitPoint는 통로 앞 180cm, 바닥 위 100cm이다. BP의 컴포넌트 또는 배치한 인스턴스에서 출구 위치를 조정할 수 있다. 통로 액터의 스케일을 바꾸면 출구 오프셋도 함께 변하므로 확인한다.

## 사용 조건과 쿨타임

- `BP_DrinkerCharacter` 및 파생 클래스만 사용할 수 있다. Blocker는 안내 문구와 사용이 모두 차단된다.
- 한 번 이동하면 해당 쌍의 양쪽 통로가 **30초** 동안 잠긴다. 같은 쌍은 다른 Drinker도 사용할 수 없고, 다른 쌍은 영향을 받지 않는다.
- **Cooldown Seconds**로 시간을 변경할 수 있다. 양쪽 값이 다르면 큰 값을 사용한다.
- 쿨타임 중에는 기존 `CanInteract` 필터를 통해 사용 안내가 숨겨진다. 별도 카운트다운 UI는 추가하지 않았다.
- `PortalEffect`는 기존 `NS_Portal`을 사용한다. 연결된 쌍이 준비되면 양쪽에 표시되고, 이동이 성공하면 꺼진 뒤 쿨타임이 끝날 때 다시 표시된다. 위치와 크기는 컴포넌트에서 조정할 수 있다.
- 출구가 막혀 이동에 실패하면 쿨타임을 소모하지 않는다.
- 연결 누락, 자기 자신 연결, 서로 맞지 않는 연결, 제거된 상대 통로는 사용할 수 없다.

## 기존 인터페이스 연결

| BPI_Interactable | 네이티브 구현 |
|---|---|
| `CanInteract(Interactor)` | `CanPassageInteract`: 역할, 짝 연결, 공유 쿨타임 검사 |
| `GetInteractionText(Interactor)` | `GetPassageInteractionText`: 사용 가능하면 `<Bold>[E]</> 비밀통로 사용하기` 반환 |
| `Interact(Interactor)` | `TryUsePassage`: 서버에서 조건 재검사 후 이동 |

부모 C++ 클래스는 `ASecretPassage`이다. 프로젝트의 기존 Housework 구조처럼 BP가 기존 인터페이스를 구현하고 C++이 동작을 담당한다. 서버가 이동과 쿨타임을 처리하며 연결 참조와 재사용 가능 시각은 복제된다. 이동 시 속도를 초기화하고 캐릭터 및 소유 컨트롤러의 방향을 출구에 맞춘다.

## 검증

UE Automation 테스트: `Project.SecretPassage.ExistingInterfaceAndPairBehavior`

저장된 BP의 재컴파일, 기존 캐릭터 Ray 탐색 및 서버 RPC 연결, 역할 제한, 양방향 이동, 30초 전후 쿨타임, 다른 쌍의 독립성, 막힌 출구 재시도를 검사한다. 별도 네트워크 프로세스를 띄운 멀티플레이 검증은 포함하지 않는다.

에디터 콘솔에서 `Automation RunTests Project.SecretPassage`로 다시 실행할 수 있다. 에셋을 다시 생성해야 할 때는 `Drunken.CreateSecretPassageBlueprint`를 실행한다. 이 생성 명령은 생성된 인터페이스 연결을 재구성하므로 BP 그래프를 직접 수정한 뒤에는 주의한다.
