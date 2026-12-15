# 패키지 트리 재통일안 (2026-12-15)

기준: 노션 "패키지트리 컨벤션" — `Content/BattlegroundClone/<Feature>` ↔ `Source/BattlegroundClone/<Feature>` 1:1 대응.

## 1. 공통 기능 트리

```txt
BattlegroundClone/
├─ Core/          GameMode·GameState·PlayerController·PlayerState, Network, Enums, Maps
├─ Character/     DropCharacter, CMC, 애니·발소리
├─ AI/
├─ Combat/        Health·Armor·Projectile
├─ Weapon/
├─ Interaction/   Interactable, Item(픽업·DT_Items), LootContainer
├─ Inventory/
├─ Drop/          AirPlane·낙하산
├─ Zone/          ★신규 (ZoneWall을 Drop에서 분리)
├─ Input/
├─ UI/            HUD / Map / Menu / Inventory / Weapon / Common
└─ Audio/         Music (Source 대응 없음, 공용 BGM)
```

에셋 하위폴더 규칙: 에셋이 적으면 기능 폴더에 평탄하게, 많거나 종류가 섞이면 `Meshes / Materials / Textures / Animations / Audio / FX / Data`만 사용.

## 2. Source 변경 (include 경로만 바뀜, BP 참조는 /Script 경로라 영향 없음)

| 현재 | 변경 |
| --- | --- |
| Drop/ZoneWall.* | Zone/ZoneWall.* |
| UI/DropHUDWidget, DynamicCrosshairWidget, MatchResultWidget | UI/HUD/ |
| UI/DropMapLabelWidget, MapGridWidget, ZoneMapWidget | UI/Map/ |
| UI/MainMenuWidget, LobbyCountdownWidget | UI/Menu/ |
| UI/WeaponPreviewSubsystem | UI/Weapon/ |
| 나머지 (AI, Character, Combat, Core, Input, Interaction, Inventory, Weapon) | 유지 |

## 3. Content 이동 (`/Game/X` → `/Game/BattlegroundClone/Y`)

| 현재 | 이동 위치 |
| --- | --- |
| Blueprints/Core/* | Core/GameModes/ |
| Blueprints/Drop/BP_DropPlayerController | Core/ |
| Maps/* | Core/Maps/ |
| Materials/M_Invisible, M_LobbyGround | Core/Materials/ |
| Physics/PhysicalMaterials/* | Core/PhysicalMaterials/ |
| Blueprints/Character/BP_DropCharacter | Character/ |
| Characters/Mannequins/CustomAnims/* (루트: 낙하·리타겟) | Character/Animations/Falling/ |
| CustomAnims/Consumables/Dive, Drink, Prone | Character/Animations/Dive, Consumable, Prone |
| Sounds/Steps/* | Character/Audio/Footstep/ |
| Blueprints/Character/BP_AICharacter | AI/ |
| Blueprints/Combat/* | Combat/ |
| Niagara/Projectiles/* | Combat/FX/ |
| Blueprints/Weapons/BP_* | Weapon/ (픽업 BP는 Weapon/Pickups/) |
| Blueprints/Weapons/Materials, Meshes | Weapon/Scope/ |
| Item/Meshes/* | Weapon/Pickups/Meshes/ |
| Item/Texture/* | Weapon/Icons/ |
| Sounds/Weapons/* | Weapon/Audio/ |
| Niagara/Weapons/* | Weapon/FX/ |
| Blueprints/Interaction/BP_LootContainer | Interaction/ |
| Items/BluePrints/BP_ItemPickup | Interaction/Item/ |
| Items/Meshes/* | Interaction/Item/Meshes/ |
| Data/DT_Items | Interaction/Item/ |
| Blueprints/Drop/BP_AirPlane | Drop/ |
| Sounds/Music/BGM_Propeller, SA_Propeller, BGM_Falling, BGM_VerticalDive, BGM_PUBG_ParachuteLanding | Drop/Audio/ |
| Blueprints/Zone/*, Materials/Zone/* | Zone/ |
| Input/* | Input/ |
| UI/WBP_DropHUD, HealthBar, DynamicCrosshair, CenterNotification, InteractPrompt, ParachutePrompt, ItemUseProgress, GameOver, Victory + M_Compass*, M_RadialProgress, crosshairs_AR4, bullets | UI/HUD/ |
| UI/WBP_WorldMap, MapLabel, MapMarker, Map/DT_MapLocations, M_FlightArrow, M_FlightPathLine, M_FOVWedge, RT/T_MinimapA, T_MapPin | UI/Map/ |
| UI/WBP_MainMenu, WBP_Lobby | UI/Menu/ |
| UI/WBP_Inventory, EquipSlot, LootItemRow, ItemContextMenu, AttachmentSlot, BP_BagItemDragOp | UI/Inventory/ |
| UI/WBP_WeaponSlot, WeaponTooltip, ScopeOverlay, SniperScope, SniperCrossHair, BP_WeaponSlotDragOp, M_CharacterPreview | UI/Weapon/ |
| UI/Fonts/* | UI/Common/Fonts/ |
| Sounds/Music/ 나머지 (Victory, AllGuns, Dungeons) | Audio/Music/ |

정리 후 삭제(빈 폴더): Blueprints, Data, Item, Items, Maps, Materials, Niagara, Physics, Sounds, UI(루트)

## 4. 루트에 그대로 둠 (외부·템플릿 팩)

BattleRoyaleStarterKit(보류), Fab, StarterContent, LevelPrototyping, ThirdParty, Characters/Mannequins(템플릿 리그·애니), Collections, Developers

## 5. 같이 고칠 하드코딩 경로

- C++: DropPlayerController.cpp(L_MainMenu), MainMenuWidget.cpp(L_Lobby), ZoneWall.h(M_ZoneWall), WeaponPreviewSubsystem.cpp(M_CharacterPreview)
- Config: DefaultEngine.ini(기본맵 2곳), DefaultGame.ini(맵 3곳 + Materials/Zone 쿠킹 경로)
- Tools/ 파이썬 스크립트 내 /Game 경로

## 6. 실행 메모

- 에셋 이동은 MCP `AssetTools.move`, 이동 스크립트는 `Tools/restructure_content.py`(ProgrammaticToolset용)
- C++/Config가 참조하는 에셋(맵 4개, M_ZoneWall, M_CharacterPreview)은 경로 문자열을 먼저 바꾸고 리빌드·재시작한 뒤에야 이동됨. `Saved/Config/WindowsEditor/EditorPerProjectUserSettings.ini`의 뷰포트/MRU 맵 경로도 같이 바꿔야 함
- Map_BattleRoyale(WP)은 일반 이동 시 로드된 외부 액터 20개만 따라감 → `WorldPartitionRenameDuplicateBuilder -Rename` 커맨드렛으로 3131개 전부 이동
- 발소리 SoundWave 4개는 재저장 시 원본 PCM이 압축돼 파일이 작아짐(내보낸 WAV 원본과 바이트 동일 확인)
- 남은 리다이렉터 17개(Blueprints/Data/Items/UI): BattleRoyaleStarterKit의 Map_a_WP 외부 액터·월드세팅만 참조 → 보류 폴더라 미정리
- `SC_StickHit_1`의 `/Game/Assets/...` 깨진 참조는 기존부터 있던 문제

## 7. 진행 순서

1. Source 이동 + include 수정 → 빌드
2. 에디터에서 MCP로 Content 이동(리다이렉터 생성) → Fix Up Redirectors
3. C++/Config 경로 갱신 → 빌드 → PIE(메인메뉴→로비→매치) 확인
4. 단계별 커밋
