# 🎮 BattlegroundClone

<img width="1119" height="599" alt="image" src="https://github.com/user-attachments/assets/55f59346-cfb5-4445-b24a-cc269d3d9090" />


## Gameplay

[![Watch on YouTube](https://img.shields.io/badge/YouTube-Watch%20Gameplay-FF0000?logo=youtube&logoColor=white)](https://youtu.be/a0FPOMAMtws)

---

<p>
  <img src="https://img.shields.io/badge/Unreal%20Engine-5.8-0E1128?logo=unrealengine&logoColor=white" alt="Unreal Engine 5.8" />
  <img src="https://img.shields.io/badge/Genre-Battle%20Royale-F9A825" alt="Battle Royale" />
  <img src="https://img.shields.io/badge/Multiplayer-Online-2E8B57" alt="Multiplayer" />
  <img src="https://img.shields.io/badge/Status-In%20Development-0366D6" alt="Status: In Development" />
</p>

배틀그라운드 고유의 분위기를 담아낸 멀티플레이 슈팅게임 프로젝트입니다.

---

## System Architecture

<img width="5140" height="3302" alt="Game_Network_Architecture (1)" src="https://github.com/user-attachments/assets/53deff77-4fec-42a2-8cc0-e7291717ce03" />

1. 모든 PC는 **Tailscale VPN** 망 안에서 연결됩니다.
2. 방을 만든 호스트가 **리슨 서버**가 되어, 자기 IP를 **세션 서버(Spring Boot)** 에 HTTP로 등록합니다.
3. 클라이언트는 세션 서버에서 방 목록을 받아온 뒤, 선택한 호스트 IP로 직접 접속합니다.
4. 이후 게임 동기화는 **언리얼 리플리케이션(UDP 7777)** 으로 처리됩니다.

| 구분 | 구조 | 접속 범위 |
|---|---|---|
| Tailscale 이전 | LAN + 리슨 서버 | 같은 공유기 안에서만 |
| Tailscale 이후 | 가상 LAN(Tailscale) + 리슨 서버 | 서로 다른 공유기 간에도 가능 |

> Tailscale로 같은 공유기에서만 접속되던 LAN의 한계를 극복했고, 호스트 IP 자동 조회는 Spring Boot 세션 서버가 담당합니다.
> 다만 이것도 가상 LAN이므로 참가자 전원이 Tailscale에 가입해 있어야 하며, 일반 인터넷 사용자가 바로 접속하는 구조는 아닙니다.

### 확장 계획

- **데디케이티드 서버 전환**: 리슨 서버를 언리얼 데디케이티드 서버로 분리해 AWS EC2에 배포하면, 호스트 PC 없이 공인 IP로 접속할 수 있습니다.
- **세션 서버 클라우드 이전**: Spring Boot 세션 서버도 EC2에 배포해 특정 PC에 의존하지 않고 방 목록을 상시 제공합니다.
- **보류 사유**: 두 구성 모두 Tailscale 없이 일반 인터넷 접속이 가능해지지만, 현재는 운영 비용을 고려해 보류했습니다.

---


## 주요 게임 특징

- **비행기 탑승 및 낙하 시퀀스**
  - 상공을 가르는 비행기에서 자유낙하와 낙하산 개방을 거쳐 전장에 착지하는 배틀로얄의 상징적인 시작을 구현했습니다.
- **파밍 및 무기 인벤토리**
  - 필드 곳곳의 상자와 아이템을 뒤져 주무기와 보조무기를 획득하고 슬롯에 장착하여 실시간으로 전황에 맞는 장비를 갖출 수 있습니다.
- **멀티플레이 생존**
  - 멀티플레이어 환경 속에서 유저와 항로를 공유하며 전략적인 FPS 생존플레이가 가능합니다.

---

## 🛠️ 핵심 기술 및 트러블슈팅

| 분야 | 문제 → 해결 | 기록 |
|---|---|---|
| 네트워크 판정 | 큰 맵에서 클라이언트 AWP가 안 맞음 → 서버가 화면 밖 캐릭터의 뼈를 갱신하지 않아 총구가 땅속에 있던 것을 로그로 확정, `AlwaysTickPoseAndRefreshBones`로 해결 (총구 오차 457cm → 80cm 내외) | [#21](https://github.com/BattleRoyale1M/BattlegroundClone-Client/issues/21) |
| 랙 보상 | 핑 120ms에서 화면상 명중의 서버 인정률 약 20% → 서버가 판정 부위를 0.4초 분량 기록해두고 클라이언트가 본 시각으로 **되감아 재검증**(Server-Side Rewind), 발사 기록 대조로 조작된 명중 보고 차단 (인정률 88%, 지연 0ms 수준) | [#23](https://github.com/BattleRoyale1M/BattlegroundClone-Client/issues/23) |
| 네트워크 동기화 | 비행기 지터 → 과거 값으로 되돌리던 보간 구조를 **서버 시각 기반 결정론적 이동**으로 교체, 위치 리플리케이션 없이 모든 클라이언트 동기화 | [#2](https://github.com/BattleRoyale1M/BattlegroundClone-Client/issues/2) |
| 이동 동기화 | 낙하 중 러버밴딩 → CMC 예측 범위 밖에서 `Velocity`를 덮어쓰던 원인 분석 | [#14](https://github.com/BattleRoyale1M/BattlegroundClone-Client/issues/14) |
| 오브젝트 풀링 | 동시 교전 시 데미지 증발 → 재사용 총알에 이전 발사자의 충돌 무시 목록이 남던 풀 오염 수정, 파괴된 총알 자동 제거 | [#15](https://github.com/BattleRoyale1M/BattlegroundClone-Client/issues/15) · [#19](https://github.com/BattleRoyale1M/BattlegroundClone-Client/issues/19) |
| 전투 설계 | 반동을 무기(수치)와 캐릭터(누적·회복)로 책임 분리, Multicast에서 로컬 플레이어만 적용 | [#5](https://github.com/BattleRoyale1M/BattlegroundClone-Client/issues/5) |
| 구조 개선 | 무기 → 캐릭터 역방향 의존을 인터페이스로 끊어 AI 등 다른 폰에서도 무기 재사용 | [#6](https://github.com/BattleRoyale1M/BattlegroundClone-Client/issues/6) |
| 로딩 최적화 | 로비 → 매치맵 20초 프리즈 → Seamless Travel·PSO 캐시 적용 (쿡 빌드 0.25초), QA 맵 액터 13,442 → 2,975 | [#22](https://github.com/BattleRoyale1M/BattlegroundClone-Client/issues/22) |
| 프로젝트 구조 | Content와 Source를 기능 단위(`Character`, `Weapon`, `Zone`, `UI/HUD` 등)로 1:1 대응시켜 코드와 에셋 위치 통일 | - |


---
