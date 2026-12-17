# 랙 보상(서버 되감기) 인수인계 (2026-12-16)

다른 PC나 다른 세션에서 MCP로 이어서 작업하기 위한 정리입니다. 4단계까지의 코드는 전부 `main`에 푸시되어 있습니다.

---

## 1. 목표와 배경

- **문제**: 지금 사격은 서버가 쏘는 풀링 투사체(800m/s, 중력 0.5)라서, 판정이 항상 **서버의 현재 시점** 기준입니다. 핑이 있으면 클라이언트가 보고 쏜 적은 서버에선 이미 다른 위치라 빗나갑니다.
- **목표 구조**: 클라이언트가 직접 판정하고 "서버 시각 T에 이 부위를 맞혔다"고 보고하면, 서버가 그 캐릭터를 T 시각으로 되감아 같은 탄도로 다시 검사합니다.
- **포폴 의도**: 서버 직군 공고의 "동시성 이슈 해결" 항목에 대응하는 사례. "문제 측정 → 해결 → 결과 수치" 흐름으로 정리할 것.

## 2. 단계별 진행 상황

| 단계 | 내용 | 상태 | 커밋 |
|---|---|---|---|
| 0 | 지연 재현 + 기준 명중률 측정 | ✅ | `d3747cfc`, `2fad2c9a` |
| 1 | 서버 시간 동기화 | ✅ | `ade6c57b`, `b81a84de` |
| 2+3 | 판정 부위 프레임 기록 | ✅ | `49595abf` |
| 4 | 기록 프레임 보간 + 디버그 드로우 | ✅ (Simulate로 눈으로 확인) | `375d10a4` |
| 5 | 서버 되감기 판정(`ServerScoreRequest`) | ✅ (PIE 검증) | `0602d99e` |
| 6 | 클라 판정으로 사격 흐름 변경 | ✅ (PIE 검증) | `0602d99e` |
| 7 | 치트 검증 + 결과 측정 | ✅ (인정률 약 20% → 88%) | 2026-12-17 커밋 |

### 0단계 측정 결과 (K447 단발 30발, 좌우 왕복 더미)

| 조건 | 명중 | 명중률 |
|---|---|---|
| 지연 0ms | 13 / 30 | 43% |
| RTT ≈ 100ms (In/Out 50) | 8 / 30 | 27% |

> 이 0단계 수치는 서버 투사체가 **캐릭터 캡슐**에 맞던 시절 값이라 아래 결과와 직접 비교하면 안 됩니다.

### 7단계 측정 결과 (2026-12-17, K447 단발 각 30발, 판정 = 피직스 바디)

측정 전에 서버 투사체가 캡슐을 무시하고 메시에만 맞도록 수정(`45cb8269`). 조준 실력의 영향을 빼기 위해 **"내 화면에서 맞은 탄 중 서버가 인정한 비율"**을 핵심 지표로 씁니다(`LagComp Client hit` 로그 vs `LagTest Hit`/`Score confirmed`).

| 조건 | 화면 명중 | 서버 인정 | 인정률 |
|---|---|---|---|
| 지연 0ms (기준) | 6 | 5 | **83%** |
| RTT ≈ 120ms, 랙 보상 OFF | 7 | 1~2 | **약 20%** |
| RTT ≈ 120ms, 랙 보상 ON | 8 | 7 | **88%** |
| (참고) 1차 ON 측정 | 9 | 7 | 78% |

- OFF는 클라와 서버가 따로 쏘므로 시간(서버 명중이 클라 명중 후 ~50~100ms 내)으로 짝지어 셌습니다. 짝이 애매한 1발이 있어 1~2로 표기.
- 0ms에서도 100%가 아닌 이유: 기록용 클라 총알과 실제 서버 총알의 조준·총구 위치가 미세하게 달라서 생기는 기본 오차.
- 결론: 지연이 있으면 화면에서 맞힌 탄의 약 20%만 인정되던 것이, 랙 보상 후 **88%로 지연 없는 수준(83%)까지 회복**.
- 되감기 시간 평균 약 120ms(113~135ms), 거부(`rejected`) 0건.
- 단순 명중률(맞은 수/30)은 23%·17%·20%로 표본이 작아 오차(±8%p)에 묻힙니다. 포트폴리오에는 인정률을 쓸 것.

## 3. 구현된 코드

### 1단계: `ADropPlayerController` (`Source/BattlegroundClone/Core/DropPlayerController.*`)
- `ReceivedPlayer()`에서 원격 클라이언트만 즉시 1회 + `TimeSyncInterval`(5초)마다 동기화.
- `ServerRequestServerTime(ClientTime)` → `ClientReportServerTime(ClientTime, ServerTime)`.
- 클라: `RTT = Now - ClientTime`, `SingleTripTime = RTT/2`, `ClientServerDelta = ServerTime + RTT/2 - Now`.
- `GetServerTime()`: 서버는 자기 시각, 클라는 `Now + ClientServerDelta`. `GetSingleTripTime()`은 5·7단계 검증용.
- 로그 `TimeSync RTT ..ms Delta ..s`. In/Out 50 설정에서 RTT 112~126ms, Delta 흔들림 ±4ms 확인.
- 선택 과제: 지연이 튀면(333ms 사례) Delta가 0.13초 틀어짐 → 최근 샘플 중 **최소 RTT 샘플의 Delta 채택**으로 보정 가능.

### 2+3단계: `ULagCompensationComponent` (`Source/BattlegroundClone/Combat/LagCompensationComponent.*`)
- **설계 결정**: 뼈마다 `UBoxComponent` 히트박스를 따로 붙이는 방식은 폐기했습니다. 캐릭터 메시가 이미 `PA_QuantumCharacter` 피직스 에셋으로 뼈별 충돌체(메시는 `ECC_Pawn`, QueryOnly)를 갖고 있고, 서버도 `AlwaysTickPoseAndRefreshBones`로 뼈를 갱신하므로 **그 충돌체를 그대로 기록**합니다. 실제 판정과 항상 일치하고 컴포넌트 17개를 줄였습니다.
- 서버에서만 Tick(`TG_PostUpdateWork`). `PhysicsAsset->SkeletalBodySetups` 순서대로 16개 뼈의 월드 트랜스폼을 매 프레임 `TDoubleLinkedList<FLagCompFrame>`에 기록(앞이 최신), `MaxRecordTime`(0.4초) 지나면 삭제.
- `ADropCharacter::LagCompensation`으로 부착됨. 로그 `LagComp <이름>: recording 16 bodies`.
- `AlwaysTickPoseAndRefreshBones`는 계속 필요합니다(서버가 뼈 위치를 기록해야 하므로).

### 4단계: 같은 컴포넌트
- `GetFrameAt(Time, OutFrame)`: 앞뒤 프레임을 찾아 위치 Lerp, 회전 Slerp. 최신보다 미래면 최신 프레임, **가장 오래된 기록보다 과거면 `false`**(되감기 거부, 7단계 치트 방지에 사용).
- 디버그: `bDrawDebug`(현재 판정 = 주황), `DebugRewindDelay`(N초 전 판정 = 하늘). TestMap의 `BP_LagTestDummy`에는 켜진 채로 저장되어 있습니다.
- `DrawFrame()`은 AggGeom의 캡슐·구·박스를 기록된 뼈 트랜스폼 위에 그립니다. 5단계 판정도 같은 방식으로 모양을 얹으면 됩니다.

## 4. 테스트 환경

- **맵**: `/Game/BattlegroundClone/Core/Maps/TestMap` (게임모드 `BP_DropGameMode_WeaponTest`)
- **더미**: `/Game/BattlegroundClone/AI/BP_LagTestDummy` (부모 `BP_AICharacter`, 컨트롤러 `ALagTestAIController`). (1500, 800)에 배치. 좌우 4m씩 왕복, 피격 시 `LagTest Hit #N (-대미지)` 로그 후 풀피 회복. 한 방에 죽는 AWP 헤드샷은 측정 불가 → K447 몸통 단발로 측정.
- TestMap에는 반격하는 `BP_AICharacter`도 하나 있음(980, -20). 측정 중 시야에 넣지 말 것.
- **PIE 설정**: Net Mode `Play As Client`, 플레이어 2명. Network Emulation 켜고 대상 `Server Only`, Incoming·Outgoing Latency Min/Max 각각 50 → RTT 약 100ms. 에디터 재시작하면 꺼질 수 있으니 확인.
- **디버그 드로우는 Simulate(Alt+S)에서만 보입니다.** Play As Client에서는 데디 서버 월드에만 그려져서 클라 창에 안 보입니다.
- 로그 위치: `Saved/Logs/BattlegroundClone.log` (`LagTest Hit`, `TimeSync`, `LagComp` 검색).

## 5. 다음 작업: 5단계 설계

1. `ADropCharacter`(또는 무기)에 `UFUNCTION(Server, Reliable) ServerScoreRequest(ADropCharacter* HitCharacter, FVector_NetQuantize TraceStart, FVector_NetQuantize100 InitialVelocity, double HitTime)` 추가.
2. 서버 처리
   - `HitCharacter->LagCompensation->GetFrameAt(HitTime, Frame)`. `false`면 거부.
   - `UGameplayStatics::PredictProjectilePath`로 같은 탄도(속도·중력 0.5)를 짧은 구간 선분들로 만든다. 이때 월드 충돌은 끄거나 별도로 처리.
   - 각 선분을 **기록된 뼈 트랜스폼 + AggGeom 모양**(캡슐 위주)과 직접 교차 검사. `head` 부위를 먼저 검사하고, 아니면 나머지 부위.
   - 명중 시 `FHitResult.BoneName`에 부위 이름을 넣어 기존 `UGameplayStatics::ApplyPointDamage`로 전달 → `ADropCharacter::TakeDamage`의 헤드샷·방어구 로직을 그대로 재사용.
3. 디버그 토글을 **CVar(`LagComp.DrawDebug`, `LagComp.DebugRewindDelay`)로 바꾸는 것도 이때 같이 할 것.** 이유는 아래 MCP 주의사항 참고.
4. 6단계: 연사 타이머를 클라로 옮기고 한 발마다 서버 RPC(발사 간격·탄약 검증), 클라는 복제 안 하는 로컬 투사체로 판정 후 `ServerScoreRequest`. 서버 투사체는 보여주기 용도만 남기고 대미지 끔(이중 대미지 방지).
5. 7단계: 되감기 최대 0.3초 제한, 시작점이 총구 근처인지, 속도가 무기 초속과 같은지, 명중 요청 수 ≤ 실제 발사 수 검증. 그 뒤 0단계와 같은 조건으로 명중률 재측정.

## 5-1. 5~7단계 구현 결과 (2026-12-17)

설계와 달라진 점: RPC는 `ADropCharacter`가 아니라 **`AWeaponBase`**에 넣었습니다(무기가 `ADropCharacter`를 모르는 구조 유지, 대상은 `ACharacter*` + `FindComponentByClass`).

### 5단계: `ULagCompensationComponent::ConfirmHit`
- 탄도를 0.01초 간격 선분으로 직접 계산(`P += (V + V') / 2 · dt`, 중력 = 월드 중력 × 투사체 `ProjectileGravityScale`). 월드 충돌은 검사하지 않음.
- 선분마다 `head` 먼저, 그다음 나머지 부위를 AggGeom(캡슐: 선분-선분 거리, 구: 점-선분 거리, 박스: 로컬 공간 `LineBoxIntersection`)과 검사. 판정 반경 = 모양 반경 + 총알 `CollisionComp` 반경.
- 명중 시 `FHitResult.BoneName`을 채워 `ApplyPointDamage` → 기존 헤드샷·방어구 로직 재사용. DamageCauser는 무기(킬 피드도 무기 이름 표시하도록 `HandleDeath` 수정).
- **CVar**: `LagComp.Enabled`(기본 1), `LagComp.DrawDebug`, `LagComp.DebugRewindDelay`. 기존 `bDrawDebug`/`DebugRewindDelay` UPROPERTY는 제거(BP_LagTestDummy에 저장된 값은 무시됨). DrawDebug 켜면 확인 시 되감은 부위(하늘)·탄도(빨강)·명중점(초록)을 3초 그림.

### 6단계: 사격 흐름 (`AWeaponBase`)
- 조건 `UsesClientSideHit()`: `LagComp.Enabled` && 총 && 원격 클라의 로컬 조종 폰. 호스트·AI는 기존 서버 투사체 경로 그대로.
- 클라: 연사 타이머를 클라로(`LocalFireTimerHandle`), 한 발마다 `ServerFire(Start, Velocity)`. 탄약은 클라에서 미리 차감(복제값이 덮어씀). 연사 속도도 클라에서 지킴.
- 클라 로컬 총알(`FLocalBullet`, 액터 아님)을 무기 Tick에서 직접 적분 + 구 스윕(WorldStatic/Dynamic/Pawn/PhysicsBody). 캐릭터 **캡슐은 건너뛰고** 메시에 맞으면 `ServerScoreRequest(대상, 시작점, 초기속도, GetServerTime() - SingleTripTime)`.
- 서버: `ServerFire`가 대미지 0짜리 풀 투사체를 보여주기용으로 발사(`AProjectileBullet::OnHit`는 Damage > 0일 때만 대미지).

### 7단계: 서버 검증
- `ServerFire`: 장전 중/탄약 0, 발사 간격 < `Interval × FireIntervalTolerance(0.5)`, 시작점이 서버 총구에서 `MaxMuzzleOffset(300)` 초과, 속도가 투사체 초속 ±2% 밖이면 거부.
- 승인된 발사는 `PendingShots`에 기록. `ServerScoreRequest`는 **시작점·속도가 일치하는 기록을 하나 소비**해야 통과 → 명중 요청 수 ≤ 실제 발사 수, 조작된 탄도 차단. 기록은 사거리 비행시간 + 1.3초 후 폐기.
- 되감기 `Now - HitTime > MaxRewindTime(0.3)` 또는 미래 시각이면 거부, `GetFrameAt` 실패도 거부.
- 로그: `LagComp Score confirmed/miss/rejected`, `LagComp Fire rejected (이유)`.

### 남은 일
1. ~~PIE 동작 확인~~ 완료 (2026-12-17).
2. ~~측정~~ 완료 (2절 7단계 측정 결과). 표본을 늘리려면 같은 조건으로 반복 측정해 합산.
3. 알려진 한계: 원격 클라 본인에게 보이는 총알·반동·FX는 여전히 서버 멀티캐스트라 RTT만큼 늦음(이전과 동일). 클라에서 장전 후 자동 연사 재개는 안 됨(버튼 다시 눌러야 함).

## 6. 작업 방식·주의사항

- **빌드**: 새 UCLASS나 UPROPERTY를 추가하면 Live Coding 대신 **에디터를 끄고** 빌드.
  ```
  "C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" BattlegroundCloneEditor Win64 Development "-Project=<프로젝트경로>\BattlegroundClone.uproject" -WaitMutex
  ```
- **MCP 주의**
  - 12-16 세션에서 `ObjectTools.set_properties`가 `module 'unreal' has no attribute 'InterchangeEditorScriptLibrary'` 오류로 실패했습니다(읽기는 정상). 에디터 재시작 후 재시도해 볼 것.
  - 에디터 콘솔의 `set` 명령은 "Set commands not allowed in the editor"로 막혀 있습니다.
  - 그래서 디버그 토글은 CVar로 바꾸는 게 좋습니다.
  - 에디터 설정(PIE·에뮬레이션 등)은 바꾸기 전에 사용자에게 먼저 물어볼 것.
- **코드 컨벤션**: 기본은 주석 없이. 사용자가 요청할 때만 함수 위 `/* 한국어 설명 */` 블록 형식.
- **커밋**: `main`에 직접, gitmoji + 한국어 메시지 (예: `:sparkles: Feat : ...`).
