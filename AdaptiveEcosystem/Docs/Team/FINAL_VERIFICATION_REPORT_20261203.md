# 2026-12-03 최종 통합 및 확장 섬 검증 보고서

- **대상 브랜치**: `codex/social-shelter-handoff` (`25e2d20a`; 원격 통합: `wonkii/jwj_1202` + `origin/Branch_Sinhyeok` 병합 + 구조 개선·패치 반영, 원격 `git push` 미실행)
- **검증 기준 맵**: `/Game/Map/LV_IslandExpansion_WP` (7개 지역, 16종 초기 120마리, 24개 서식지 먹이 패치, `BP_EcoGameMode_Common`, `use_v3_policy=true`, `enable_vegetation=true`, `enable_ecosystem_life=true`, `enable_player_combat=true`, `fauna_food_visit_mode=2`, 런타임 `coat_palette=true`)
- **원본 검증 산출물**: `AdaptiveEcosystem/Saved/FinalVerification_20261203/` (`AutomationPolish3`, `VegNetPolish3`, `expansion_motion_polish.json`, `ubt_polish3.log`, `unreal_mcp_tests.log`) 및 `AdaptiveEcosystem/Saved/RifleValidation/ExpansionPolish2/`
- **상세 운영·계약·CVar·재현 절차**: [확장 섬 운영·계약·검증 기준서](EXPANSION_ISLAND_OPERATIONS_AND_CONTRACTS_20261203.md), [R10 생태 밸런스 프로필 및 7,200초 검증](R10_ECOLOGICAL_BALANCE_PROFILE_20261203.md) (후속 문서 갱신 자체는 새 UBT/PIE를 실행하지 않으며, 모든 수치는 최신 커밋 검증 결과 기준)

---

## 1. 이번 통합에서 반영한 핵심 사항

1. **12월 2일 확장 섬 보행/모듈 변경 커밋 (`5650cc79`)**: `AdaptiveEcosystemEditor` 모듈 `UncookedOnly` 전환, R10 스켈레탈 틱 전 이동·속도 동기화(`HandlePreActorTick`), 수중 카메라/매질 전환 보간 반영.
2. **장원준 님 `wonkii/jwj_1202` (`5e26c4d4` / `578e3646`) 병합**: `1102_Integration_JWJ` 전용 opt-in `AEcoDeerTestRegion` / `EcoTestRegionPolicy`(기본 `eco.TestRegion.Mode=0` 비활성)와 환경음 에셋(LFS) 통합.
3. **권신혁 님 `origin/Branch_Sinhyeok` (`699a5733`, `92092176`, `77af6fde`, `f92f4f7a`) 병합**: 기존 `62ab7413`에 `EcoBrains/R10/env/drought/` 에셋만 반영되고 빠져 있던 `-EcoR10EnvAt`, `-EcoR10Adapt`, `eco.R10Demo.Env`, `SwapBrains` C++ 환경 적응 교체 경로와 `herbivore_rl` 환경 테스트를 보행 동기화 코드와 충돌 없이 통합.
4. **확장 섬 검증 스크립트 확장 (`7918023b` + 후속 수정)**: `run_jwj_rifle_network.ps1 -ExpansionIsland`, `verify_jwj_rifle_network.py`(`ClientTravel` 이후 활성 `EcoWeaponFireComponent` 재바인딩), `check_island_checkpoint_receipts.py --map`, `test_vegetation_network.ps1`, `audit_vegetation_runtime.py`, `audit_vegetation_client.py`, `validate_vegetation_relevance.py`, `audit_expansion_island_verification.py`.
5. **확장 섬 페이싱·표현·전용 서버 안정화 및 MCP read-only 연동**:
   - **Deprecated `StructUtils` 제거**: `AdaptiveEcosystem.uproject`에서 UE 5.8 내장화로 폐기된 `StructUtils` 플러그인 항목 제거 (`ubt_polish3.log` 경고 **0건**).
   - **전용 서버 시각 날씨 BP 정리**: `AEcoCreatureIntegrationSpawner`에서 `NM_DedicatedServer && bEnableVegetation`일 때 `BeginPlay`, `StartAuthority`, `AddOnActorSpawnedHandler`, `FWorldDelegates::LevelAddedToWorld`를 통해 순수 시각 BP(`BP_SHC_RainRegionalWeather`, `BP_SHC_SnowRegionalWeather`, `BP_SnowRegion`) 타이머 해제 및 제거(`EndPlay`에서 핸들 정리). `GetPlayerCameraManager` / `NULL AttachComponent` 경고 **48건 → 0건**.
   - **낮/밤·강우·환경 감시 페이싱 완화 (`!GIsAutomationTesting` 확장 섬 런타임)**: `EcoCreatureSpawning.cpp`(`DaySeconds=300.0`, `NightSeconds=180.0`, `eco.WorldClock.*` CVar), `EcoRegionEnvironmentAdapter` (`RainCycleSeconds=540.0`, `RainTransitionFraction=0.20`, `eco.Environment.RainCycleScale`), `EcoV3EnvWatch.cpp`(`eco.IntegratedV3.EnvRainEpsilon=0.05`, `bWasKnown` 수정으로 불필요한 팀 날씨 변동 로그 억제).
   - **급회전 완화 및 유전색 위장 활성화**: `EcoCreaturePresentation.cpp`(`eco.Creature.SoftenAbruptFacing=1` → `bSoftenAbruptFacing=true`)로 급회전(`>65도/<0.13s`) **168건 → 0건** 해소. `EcoCreatureIntegrationSpawner.cpp`(`eco.Expansion.CoatPalette=1`)에서 `DA_IslandCoatPalette` 런타임 기본 로드로 `coat_palette=true`·`coat_selection=true` 복구.
   - **Unreal MCP read-only 연동 검증**: `AdaptiveEcosystem/Tools/UnrealMcp` 단위 테스트 **6/6 OK**(`unreal_mcp_tests.log`) 및 저장소 `.gemini/settings.json`(gitignored)에 read-only MCP 포트 `8000` 설정 완료.

---

## 2. 빌드·자동화·실행 검증 결과 요약

| 검증 항목 | 조건·맵 | 결과 | 핵심 수치 / 비고 | 원본 산출물 |
| --- | --- | --- | --- | --- |
| **Python R10 계약·세계** | `test_r10_base.py` + `test_r10_world.py` | **PASS** | **26/26 통과** (병합 전·후 동일 통과) | `Saved/FinalVerification_20261203/r10_pytest_after_merge.log` |
| **UE 5.8 직접 UBT (최종)** | `AdaptiveEcosystemEditor Win64 Development` | **PASS** | 종료 코드 0 (`StructUtils` 경고 **0건**) | `Saved/FinalVerification_20261203/ubt_polish3.log` |
| **전체 자동화 회귀 (최종)** | `Automation RunTests AdaptiveEcosystem` | **PASS** | **432건 중 421 성공, 11 경고 포함 성공, 0 실패, 0 미실행** (`17.78초`; 경고: `Predation.SaveLoadGlobalEma` 1 + R9 외부 폴더 미비 10) | `Saved/FinalVerification_20261203/AutomationPolish3/index.json` |
| **Dedicated + 2 Client 사냥·재접속 (최종)** | `/Game/Map/LV_IslandExpansion_WP`, `EcoProtocol=5`, 시드 `20000` | **PASS** | Server·A·B·Late 모두 PASS, 총성 `server=13 clients=0`, 늑대 #49 사냥 사망 1건 (A=60, B=40), 사체 재고 100 일치 | `Saved/RifleValidation/ExpansionPolish2/SharedLedger.json` |
| **체크포인트 저장·복원 왕복 (최종)** | 위 세션 직후 별도 프로세스 복원 | **PASS** | 체크포인트 v24 (`1,555,842 B`), `119` 생존 + 사체 #49(`remaining=100.0`, `unused=100.0`) + 4개 Native 지역 먹이·3개 패치 재고 일치, RestoredClient/Server PASS | `Saved/RifleValidation/ExpansionPolish2/RestoredLedger.json` |
| **체크포인트 규칙 불일치 거절** | `-EcoHeritableMaintenance=1` 변경 로드 | **PASS** | `checkpoint_load_returned=false` (`[EcoCheckpoint] Load rejected`) | `Saved/FinalVerification_20261203/checkpoint_reject.json` |
| **동일 시드 상호작용 3조건** | 시드 `20000`, 240게임초, `-NullRHI` | **PASS** | **무개입**: 105마리(Gen1 5), `fear=0, fam=0, cur=0`<br>**무해 방문**: 106마리(Gen1 7), `fear=0, hostility=0` 유지, **`familiarity=0.9993, curiosity=0.9511`** (9~12마리)<br>**반복 사냥**: 사슴 2마리(#21·#22) 사냥 사망, **`fear=0.0904, hostility=0.0254` 기록 후 점진 감쇠**, 111마리(Gen1 11) | `Saved/FinalVerification_20261203/expansion_*_20000_v2.json` |
| **동일 시드 건조 vs 강우** | 시드 `20000`, 300게임초 (`rainfall=0.0` vs `0.75`) | **PASS** | **건조**: 79마리(Gen1 5, **14/16종** 생존, 물소·쥐 0), `IslandForageNorthForbs=0.03`<br>**강우**: 81마리(Gen1 4, **16/16종** 전원 생존), `IslandForageNorthForbs=9.0` | `Saved/FinalVerification_20261203/expansion_{dry,rain}_20000.json` |
| **R10 가뭄 두뇌 자동 교체** | `-EcoR10Exclusive -EcoR10NoRespawn`, 시드 `1`, 240초 가뭄 전환, 1900초 | **PASS** | **교체 끔(`Adapt=0`)**: 86마리(**13/16종** 생존; 멧돼지·밍크·늑대 0)<br>**교체 켬(`Adapt=1`)**: 시뮬 244초에 `env/drought/` 14종 두뇌 자동 교체 확인, 85마리(**15/16종** 생존; **멧돼지 3·밍크 1 생존**, 늑대 0) | `Saved/FinalVerification_20261203/r10_drought_merged_seed1_adapt{0,1}.log` |
| **WP 식생·네트워크 스트리밍 (최종)** | Dedicated + 2 Client Overlap (`test_vegetation_network.ps1`) | **PASS** | **`VEGETATION_NETWORK_FINISHED` (종료 코드 0)**. ClientA 115표본·ClientB 24표본·4지역 일치·`missing_after_grace=[]`·동시접속(`15표본, 28.41초`)·신생 15마리 중 수신 체격 일치·클라이언트 권위 0 (앞선 `VegNetPolish2`에서는 `-OverlapClients` 부하 중 ClientA `51s, 52s, 86s` 3샘플이 3초 grace보다 1~2초 늦게 도착해 1회 실패 후 재실행 통과). 전용 서버 `GetPlayerCameraManager` / `NULL AttachComponent` / `BP_SHC_*` / `BP_SnowRegion` 경고 **0건**, `DaySeconds=300.0`/`NightSeconds=180.0`, `RainCycleSeconds=540.0`/`RainTransitionFraction=0.20`, `[EcoV3I] 환경 바뀜` **18건**(수정 전 52+건) | `Saved/FinalVerification_20261203_VegNetPolish3/Relevance.json` |
| **보행·뼈 변위 감사 (최종)** | `audit_r10_expansion_motion.py`, `-D3D12 -RenderOffscreen`, 28초 | **PASS** | 8,307표본, 27개 가시 에이전트. **`>65도/<0.13s` 급회전 `0/8,176`** (수정 전 `168/8,563`에서 100% 감소), 40cm/s 이상 무변위 스톨 `7/4,576` (수정 전 `11/4,786`), **`coat_palette=true`·`coat_selection=true`** (`DA_IslandCoatPalette`) | `Saved/FinalVerification_20261203/expansion_motion_polish.json` |
| **Unreal MCP read-only** | `Tools/UnrealMcp` `unittest discover -v` | **PASS** | **6/6 테스트 OK** (`0.873초`), `.gemini/settings.json`에 포트 `8000` read-only MCP 적용 | `Saved/FinalVerification_20261203/unreal_mcp_tests.log` |
| **다중 시드 공존 표본** | 일반 Play(`20000` vs `20017`, 240초)<br>R10 무보충(`Seed 1` vs `2`, 1900초) | **확인** | **일반 Play**: `20000` 105마리(Gen1 5, 16종) / `20017` 106마리(Gen1 8, 16종)<br>**R10 무보충**: `Seed 1` 89마리(14/16종, 밍크·늑대 0) / `Seed 2` 91마리(15/16종, 밍크 0·늑대 1) | `Saved/FinalVerification_20261203/expansion_baseline_20017_v2.json`, `r10_normal_seed2_norespawn.log` |

---

## 3. 26-2 프로젝트 계획서 대비 달성 현황표

| 계획서 항목 | 판정 | 현재 구현·검증 근거 | 남은 한계 / 범위 외 |
| --- | --- | --- | --- |
| **§3 환경과 식생** (비·건조·섭식·외형·장소 선택) | **달성** | 4개 Native 식생 필드(`Snowfield`, `Grassland`, `Riverbank`, `Highland`)와 24개 패치에서 건조/강우/섭식 장부 일치, 클라이언트 4지역 전달(`VEGETATION_NETWORK_FINISHED`), 전용 서버 시각 날씨 BP(`BP_SHC_*`, `BP_SnowRegion`) 정리로 경고 0건, 확장 섬 페이싱(`DaySeconds=300`, `NightSeconds=180`, `RainCycleSeconds=540`) 검증 완료 | 없음 (`BP_SHC_*` 블루프린트 에셋 자체는 팀 에셋 보호를 위해 수정하지 않고 전용 서버 스포너에서 런타임 정리) |
| **§4 기억과 공동 행동** (무해 방문 vs 사냥, 무리·은신처·이주) | **달성** | 동일 시드 240초 대조에서 무해 방문 시 `familiarity=0.9993`·`curiosity=0.9511`(`fear=0`), 반복 사냥 시 `fear=0.0904`·`hostility=0.0254` 기록 확인. `jwj_1202` 경계 학습 실험 병합 완료 | 장시간 반복 사냥 후 지역 회복 및 다중 플레이어 장기 평판 대조는 미실행 |
| **§5 다양성·출생·세대 변화** (체형·성향·조건부 출생) | **달성 (조정 조건 포함)** | 16종 전체 두 부모 출생·골격 분포 체형·3축 기능 형질·일반 Play 다중 시드 출생(`Gen1` 5~8마리) + 확장 섬 런타임 `DA_IslandCoatPalette`(`coat_palette=true`, `coat_selection=true`) 검증 완료 | 기본 R10 무보충은 육식 4종 소멸(`12/16`종)이나 `EcoProfile v2` 적용 시 7,200초 `15~16/16`종 생존; Seed 1 `wolf` 5,400초 소멸 및 `mink` 포획(`물기 0`)은 향후 RL 재학습 과제 |
| **§6 시스템 통합** (단일 권위·R10·StateTree 분리) | **부분 달성 (경계 분리 유지)** | 일반 Play(R7e 사슴+Native 늑대+규칙 14종, M4·유전·저장·멀티)와 R10 16종 학습 두뇌(+가뭄 두뇌 자동 교체)가 동일 확장 섬에서 각각 완결 동작 | R10(206관측/24행동)은 의도적으로 일반 Play 권위 M4·저장·네트워크와 분리된 단독 시연 모드(고정 표현값) |
| **§8 멀티플레이·저장/복원·비교·결과물** | **달성 (패키징 제외)** | 확장 섬 기준 Dedicated + 2 Client + 늦은 재접속, 체크포인트 저장/복원/거절, 동일 시드 3쌍 비교, 자동화 432건 모두 완료 | 배포용 쿠킹/패키징은 계획상 기본 제외(발표 시 에디터/독립 실행 사용 시 선택 검증) |

---

## 4. Open Issues (#20 ~ #25) 현황

- **#20 (팀 섬 지형·보금자리 이식)**: `/Game/Map/LV_IslandExpansion_WP`에서 7개 지역, 24개 패치, 16종 120마리 정상 스폰·권위 실행 확인.
- **#21 (밍크 입수·상륙, 어류 부화)**: 일반 Play 240초 시드 2건에서 밍크 3마리·담수어 3종 생존 및 잉어 자연 출생(`6→7~8마리`) 확인. R10 무보충 7,200초(80배속)에서는 `EcoProfile v2`(`-EcoR10EcoProfile=ecological_sustainable_v2.json`) 도입으로 Baseline `12/16`종(`84`마리) 대비 **Seed 1 `15/16`종 (`136`마리, `mink`·`golden_eagle`·`leopard`·`fox` 생존)** 및 **Seed 2 `16/16`종 전원 생존 (`137`마리, `wolf 6·사냥 57·출생 4`)**을 달성([상세 분석](R10_ECOLOGICAL_BALANCE_PROFILE_20261203.md)). 단, `mink` 포획(`물기 0`) 등 적극적 사냥 전문화는 향후 RL 재학습 과제.
- **#22 (WP 식생 HLOD·재고 복원)**: Dedicated + 2 Client 4개 식생 필드 전달·재고·늦은 접속 신생 개체 체격 복제 **PASS**(`VegNetPolish3/Relevance.json`, `VEGETATION_NETWORK_FINISHED`). Dedicated Server에서 `BP_SHC_*` / `BP_SnowRegion` 타이머 정리·제거로 `GetPlayerCameraManager` / `NULL AttachComponent` 경고 **0건** 확인.
- **#23 (경사 발 관통·급회전·사체 안착)**: `SoftenAbruptFacing` 기본 활성 후 `>65도/<0.13s` 급회전 **168건(8,563쌍) → 0건(8,176쌍)** 해소, 40cm/s 이상 무변위 스톨 `7/4,576`(이전 `11/4,786`).
- **#24 (발소리·사냥·사체 복제 종단)**: 확장 섬 Dedicated + 2 Client + 늦은 재접속 사냥(`server=13 clients=0`, 늑대 #49 사망·사체 100 일치) **완전 통과** (`Saved/RifleValidation/ExpansionPolish2/SharedLedger.json`).
- **#25 (동일 시드 서식지·기아·이주·정책 비교)**: 무개입/무해방문/반복사냥, 건조/강우, R10 가뭄 교체 ON/OFF, 다중 시드(`20000`/`20017`, R10 `1`/`2`) 비교표 완비.

---

## 5. 최종 발표·시연 실행 가이드

1. **시연 A — 일반 Play (서버 권위 16종·유전·기억·멀티플레이·저장)**
   - 맵: `/Game/Map/LV_IslandExpansion_WP` (에디터 기본 시작 맵)
   - 특징: 사슴 R7e + 늑대 Native 규칙 + 14종 규칙형, 유전 체형·성숙, 무해 방문 vs 사냥 기억, Dedicated/Client 복제 및 체크포인트 저장·복원.
2. **시연 B — R10 16종 학습 두뇌 + 가뭄 자동 교체 (`-EcoR10Exclusive`)**
   - 실행 명령(저장소 루트 PowerShell):
     ```powershell
     $ue = 'C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe'
     $project = (Resolve-Path 'AdaptiveEcosystem/AdaptiveEcosystem.uproject').Path
     $brains = (Resolve-Path 'AdaptiveEcosystem/EcoBrains/R10').Path
     & $ue $project /Game/Map/LV_IslandExpansion_WP -game -nosteam `
       "-EcoR10Demo=$brains" -EcoR10Exclusive -EcoR10NoRespawn -EcoR10Area=300 -EcoR10Seed=1 `
       "-EcoR10EnvAt=240,drought" "-ExecCmds=eco.R10Demo.Speed 20"
     ```
   - 확인 포인트: 시뮬 240초에 먹이 20% 가뭄 전환 → 244초에 `env/drought/` 14종 두뇌 자동 교체 HUD/로그 확인.
