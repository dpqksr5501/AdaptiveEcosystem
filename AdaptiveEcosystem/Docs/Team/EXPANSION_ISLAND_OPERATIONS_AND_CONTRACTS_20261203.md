# 확장 섬(`/Game/Map/LV_IslandExpansion_WP`) 운영·계약·검증 기준서 (2026-12-03)

> [!NOTE]
> 이 문서는 브랜치 `codex/social-shelter-handoff` 커밋 `25e2d20a`까지 검증된 구현·계약·운영·재현 절차를 집약한 기준서입니다. 후속 문서 갱신 자체로는 새 UBT/PIE 실행을 하지 않았으며, 모든 검증 수치는 `25e2d20a` 및 [최종 통합 및 검증 보고서](FINAL_VERIFICATION_REPORT_20261203.md)의 기록을 따릅니다.

상위 공통 지침은 [AGENTS.md](../../../AGENTS.md)와 [PROJECT_CONTEXT.md](../PROJECT_CONTEXT.md), 12월 2일 R10·보행 기초 기록은 [EXPANSION_ISLAND_RUNTIME_20261202.md](EXPANSION_ISLAND_RUNTIME_20261202.md), R10 생태 밸런스 프로필 및 7,200초 검증은 [R10_ECOLOGICAL_BALANCE_PROFILE_20261203.md](R10_ECOLOGICAL_BALANCE_PROFILE_20261203.md), Unreal MCP 기본 설정은 [UNREAL_MCP_TEAM_PLAN_20261118.md](UNREAL_MCP_TEAM_PLAN_20261118.md)를 함께 참고합니다.

---

## 1. 통합 커밋 계보 및 작업 경계

| 커밋 | 출처 / 범위 | 핵심 내용 |
| --- | --- | --- |
| `5650cc79` | 로컬 베이스라인 | `AdaptiveEcosystemEditor` 모듈 `UncookedOnly` 전환, R10 스켈레탈 틱 전 이동/속도 동기화(`HandlePreActorTick`), 수중 카메라/매질 보간 |
| `e83cf64f` | `wonkii/jwj_1202` (`5e26c4d4` / `578e3646`) 병합 | `1102_Integration_JWJ` 전용 opt-in `AEcoDeerTestRegion` / `EcoTestRegionPolicy`(`eco.TestRegion.Mode=0` 기본 비활성), LFS 환경음 에셋 |
| `7918023b` | 검증 스크립트 확장 | `-ExpansionIsland` 대응 네트워크 사냥·체크포인트·WP 식생 스트리밍·종합 감사 스크립트 추가 |
| `d4d106c7` | `origin/Branch_Sinhyeok` (`699a5733`, `92092176`, `77af6fde`, `f92f4f7a`) 병합 | `EcoR10DemoSubsystem` R10 환경 적응 교체(`-EcoR10EnvAt`, `-EcoR10Adapt`, `SwapBrains`, `env/drought/`)와 보행 동기화 무충돌 통합 |
| `93e5432e` | 최종 검증 보고서 | [FINAL_VERIFICATION_REPORT_20261203.md](FINAL_VERIFICATION_REPORT_20261203.md), `AGENTS.md`, `PROJECT_CONTEXT.md` 갱신 |
| `25e2d20a` | 페이싱·표현·Dedicated 안정화·MCP | `StructUtils` 제거, Dedicated Server 시각 날씨 BP 정리, 낮/밤·강우·환경 감시 페이싱 완화, 급회전 완화(`SoftenAbruptFacing`), `DA_IslandCoatPalette` 런타임 기본 로드, `verify_jwj_rifle_network.py` `bound_fire` 재바인딩 |

- **저장소 상태**: 모든 커밋은 로컬 `codex/social-shelter-handoff`에만 반영되었으며, 원격 `git push`는 수행하지 않았습니다.
- **불변 경계**:
  - 팀 `.umap` / `.uasset` 에셋과 RL 가중치/관측/행동 스키마(`EcoR10Core.h`, `herbivore_rl/`, V1 7관측·4출력, v3 R7e 24관측·5행동·mask5)는 변경하지 않습니다.
  - 다른 UE 프로젝트 빌드와의 충돌 방지를 위해 모든 UE/UBT 실행 전에 관련 프로세스 점유가 0건인지 먼저 확인합니다.

---

## 2. 실행 모드 및 책임 경계

동일한 `/Game/Map/LV_IslandExpansion_WP` 맵 위에서 목적에 따라 세 가지 실행 모드가 분리되어 동작합니다.

| 구분 | 일반 Play (기본 서버 권위 모드) | R10 단독 시연 (`-EcoR10Exclusive`) | 1102 테스트 구역 (`eco.TestRegion.Mode != 0`) |
| --- | --- | --- | --- |
| **활성 조건** | 기본 Play / Dedicated Server + Client | `-EcoR10Demo=<폴더>` + `-EcoR10Exclusive` | `1102_Integration_JWJ` 전용 opt-in (기본 `0` 비활성) |
| **개체·두뇌** | 7개 지역, 16종 초기 `120`마리 (사슴 R7e + 늑대 Native + 규칙 14종) | 16종 R10 학습 두뇌 (`206`관측/`24`행동) + `env/drought/` 14종 가뭄 교체 | `AEcoDeerTestRegion` 경계 학습 실험 (1:R7e, 2:후보, 3:수집, 4:R7e+마스크) |
| **단일 writer / 권위** | M4 생태계·유전·기억·Social·체크포인트 v24·Dedicated 복제 | 단독 시연용 물리·섭식·출생 (`eco.R10Demo.HideOthers=1`로 일반 표현 숨김) | 별도 실험 구역 정책 |
| **표현·형질** | `bEnableFunctionalTraits=true`, 런타임 `DA_IslandCoatPalette`, `bSoftenAbruptFacing=true` | 고정 표현값, `HandlePreActorTick` 보행 동기화 | 테스트 정책에 따름 |
| **금지 사항** | R10 가중치/관측 혼용 금지, Client에 권위/논리 생성 금지 | 일반 Play 체크포인트/M4/네트워크 공유 가정 금지 | 확장 섬 기본 Play에 기본 활성화 금지 |

---

## 3. 런타임 제어 CVar 및 커맨드라인 계약

### 3.1 확장 섬 페이싱·감시·표현 제어 (일반 Play / Dedicated)

| 이름 | 기본값 | 범위 / 의미 | 가드 / 적용 대상 | 구현 위치 |
| --- | --- | --- | --- | --- |
| `eco.WorldClock.ExpansionPacing` | `1` | `0=끔`, `1=켬` (맵 기본 `DaySeconds==60 && NightSeconds==60`일 때 `300.0s / 180.0s` 적용) | `!GIsAutomationTesting` ∧ `/Game/Map/LV_IslandExpansion_WP` | [EcoCreatureSpawning.cpp](../../Source/AdaptiveEcosystem/Creature/Runtime/EcoCreatureSpawning.cpp) |
| `eco.WorldClock.DaySeconds` | `0.0` | `> 0`이면 낮 길이(초) 직접 덮어쓰기 | 위 확장 섬 기본 완화 이후 적용 | [EcoCreatureSpawning.cpp](../../Source/AdaptiveEcosystem/Creature/Runtime/EcoCreatureSpawning.cpp) |
| `eco.WorldClock.NightSeconds` | `0.0` | `> 0`이면 밤 길이(초) 직접 덮어쓰기 | 위 확장 섬 기본 완화 이후 적용 | [EcoCreatureSpawning.cpp](../../Source/AdaptiveEcosystem/Creature/Runtime/EcoCreatureSpawning.cpp) |
| `-EcoDaySeconds=<초>`, `-EcoNightSeconds=<초>` | 미지정 | `>= 1.0`이면 낮/밤 길이 커맨드라인 강제 지정 | CVar 덮어쓰기 이후 최종 우선 적용 | [EcoCreatureSpawning.cpp](../../Source/AdaptiveEcosystem/Creature/Runtime/EcoCreatureSpawning.cpp) |
| `eco.Environment.RainCycleScale` | `1.0` | `0.1 ~ 20.0` 배율 (`RainCycleSeconds`는 `20.0 ~ 86400.0` 클램프). 확장 섬 기본은 `RainCycleSeconds: 180->540.0`, `RainTransitionFraction: 0.1->0.20` | `!GIsAutomationTesting` ∧ `bCycleRainfall` ∧ `/Game/Map/LV_IslandExpansion_WP` | [EcoRegionEnvironmentAdapter.cpp](../../Source/AdaptiveEcosystem/World/EcoRegionEnvironmentAdapter.cpp) |
| `eco.IntegratedV3.EnvRainEpsilon` | `0.05` | `0.0 ~ 1.0`. `team_env` 같은 날씨 종류 연속 램프 중 재적용 최소 강수 변화량 (`0`이면 매 변화 즉시 반영) | Shipping 빌드에서는 `0.05` 고정 | [EcoV3EnvWatch.cpp](../../Source/AdaptiveEcosystem/AI/Policy/EcoV3EnvWatch.cpp) |
| `eco.Creature.SoftenAbruptFacing` | `1` | `0=끔`, `1=켬`. 표현 액터 `bSoftenAbruptFacing = true` 설정 | `bEnableEcosystemLife`가 참일 때 스폰 시 적용 | [EcoCreaturePresentation.cpp](../../Source/AdaptiveEcosystem/Creature/Runtime/EcoCreaturePresentation.cpp) |
| `eco.Expansion.CoatPalette` | `1` | `0=끔`, `1=켬`. 에셋 미지정 시 `/Game/JYU/Ecosystem/IslandCoats/DA_IslandCoatPalette.DA_IslandCoatPalette` 런타임 로드 | `!CoatPalette` ∧ `/Game/Map/LV_IslandExpansion_WP` | [EcoCreatureIntegrationSpawner.cpp](../../Source/AdaptiveEcosystem/Creature/Runtime/EcoCreatureIntegrationSpawner.cpp) |
| `eco.TestRegion.Mode` | `0` | `0=끔`, `1=R7e`, `2=Candidate`, `3=Collect`, `4=R7e+Mask` | Play 시작 전 설정 (`1102_Integration_JWJ` 전용) | [EcoDeerTestRegion.cpp](../../Source/AdaptiveEcosystem/AI/Policy/EcoDeerTestRegion.cpp) |

- **로그 확인 키워드**:
  - `[Eco WorldClock] Map=/Game/Map/LV_IslandExpansion_WP DaySeconds=300.0 NightSeconds=180.0`
  - `[Eco Environment] Adapter=<이름> RainCycleSeconds=540.0 RainTransitionFraction=0.20`
  - `[EcoV3I] 환경 바뀜`: 연속 강수 램프 중 `EnvRainEpsilon=0.05` 및 `bEnvTeamKnown` 초기화 보정으로 불필요한 반복 스팸 감소(`52+건 → 18건`).

### 3.2 R10 단독 시연 및 가뭄 두뇌 교체 (`EcoR10DemoSubsystem`)

| 플래그 / CVar | 기본값 | 설명 |
| --- | --- | --- |
| `-EcoR10Demo=<경로>` / `eco.R10Demo.Dir` | `""` (`Saved/R10Demo`) | `species.txt` + `<종>.r10brain`(+ `env/<환경>/`)가 위치한 폴더 |
| `-EcoR10Exclusive` | off | R10 시연 개체군만 단독 실행 |
| `-EcoR10NoRespawn` | off | 평가용 자동 보충 비활성 |
| `-EcoR10Area=<m>` / `eco.R10Demo.Area` | `300` | `60 ~ 1000` m 정사각 영역 크기 |
| `-EcoR10Seed=<정수>` / `eco.R10Demo.Seed` | `1` | 장면·확률 시드 |
| `-EcoR10EnvAt=<초>,<환경>[;...]` | 없음 | 지정 시뮬 시각에 환경 전환 (`normal`, `drought`, `winter`, `hunters`, `deforest`, `plenty`, `peace`) |
| `-EcoR10Adapt=<0\|1>` | `1` | `0`이면 환경 변화 시에도 두뇌를 교체하지 않음 (`Adapt=0` vs `Adapt=1` 대조용) |
| `eco.R10Demo.Speed` | `1.0` | R10 시뮬레이션 배속 (**`0.0 ~ 100.0`**, 프레임당 최대 결정 예산 연동; 시연 `20`, 장기 시험 `80` 사용) |
| `-EcoR10EcoProfile=<경로>` / `eco.R10Demo.EcoProfile` | `""` (끔) | opt-in 생태 밸런스 JSON 프로필(`ecological_pyramid.json`, `ecological_longterm.json`, `v2` `ecological_sustainable_v2.json` 등) 로드 |
| `eco.R10Demo.Env` | `""` | Play 중 수동 환경 전환 CVar |

---

## 4. Dedicated Server 시각 날씨 BP 정리 계약

- **문제 원인**: 팀 레벨에 배치된 `BP_SHC_RainRegionalWeather_Random_C`, `BP_SHC_SnowRegionalWeather_CycleTest_C`, `BP_SnowRegion_C`는 순수 시각/사운드 BP로 서버 `FRegionEnvironmentState`를 쓰지 않으면서도, Dedicated Server에서 타이머 기반 `UpdateRegionWeather` -> `IsCameraInsideRegion` -> `GetPlayerCameraManager` 및 `SpawnSoundAttached(NULL AttachComponent)` 경고를 반복 발생시켰습니다. World Partition 스트리밍으로 지연 로드되거나 스포너보다 늦게 `BeginPlay`가 도는 액터는 단순 `SetActorTickEnabled(false)`만으로 타이머를 막지 못했습니다.
- **해결 구조** ([EcoCreatureIntegrationSpawner.cpp](../../Source/AdaptiveEcosystem/Creature/Runtime/EcoCreatureIntegrationSpawner.cpp)):
  1. 대상 판별: `GetNetMode() == NM_DedicatedServer && bEnableVegetation`일 때만 동작하며, 클래스명에 `BP_SHC_RainRegionalWeather`, `BP_SHC_SnowRegionalWeather`, `BP_SnowRegion`이 포함된 비-CDO 액터를 대상으로 합니다.
  2. 즉시 정리(`SilenceDedicatedServerVisualWeatherActor`): 틱 비활성화, `SetActorHiddenInGame(true)`, `World->GetTimerManager().ClearAllTimersForObject(Actor)`, `UAudioComponent`/Niagara/Particle 컴포넌트 비활성화 후 `Actor->Destroy()`를 호출합니다.
  3. 4중 시점 포착: `BeginPlay()`, `StartAuthority()` 직전(Habitat 스트리밍 완료 후), `World->AddOnActorSpawnedHandler`, `FWorldDelegates::LevelAddedToWorld`에 연결해 초기 액터·지연 스폰·WP 스트리밍 셀 액터를 모두 정리합니다.
  4. 누수 방지: `EndPlay()`에서 `WeatherLevelAddedHandle`과 `WeatherActorSpawnedHandle`을 반드시 해제·초기화합니다.
- **클라이언트/팀 에셋 보존**: 클라이언트(`NM_Client`) 및 Standalone/일반 PIE에서는 실행되지 않으므로 시각/사운드 표현과 원본 `.umap`/`.uasset`은 손상되지 않습니다.

---

## 5. 빌드·검증 스크립트 카탈로그 및 재현 절차

> [!IMPORTANT]
> 어떤 Unreal/UBT 명령도 실행하기 전에 먼저 실행 중인 프로세스를 점검해 다른 Unreal 작업과 충돌하지 않도록 합니다.
> ```powershell
> Get-Process UnrealEditor,UnrealEditor-Cmd,UnrealBuildTool,dotnet,MSBuild,ShaderCompileWorker,LiveCodingConsole -ErrorAction SilentlyContinue
> ```

| 검증 단계 | 실행 명령 (저장소 루트 PowerShell) | 핵심 통과 기준 | 산출물 위치 |
| --- | --- | --- | --- |
| **1. Python R10 계약** | `python -m pytest AdaptiveEcosystem/herbivore_rl/tests/test_r10_base.py AdaptiveEcosystem/herbivore_rl/tests/test_r10_world.py` | 26/26 통과 | `Saved/FinalVerification_20261203/r10_pytest_after_merge.log` |
| **2. UE 5.8 직접 UBT** | `& 'C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\DotNET\UnrealBuildTool\UnrealBuildTool.exe' AdaptiveEcosystemEditor Win64 Development "-Project=$((Resolve-Path 'AdaptiveEcosystem/AdaptiveEcosystem.uproject').Path)" -WaitMutex -FromMsBuild "-Log=$((Resolve-Path 'AdaptiveEcosystem/Saved/FinalVerification_20261203').Path)\ubt_polish3.log"` | 종료 코드 `0`, `StructUtils` 경고 `0`건 (`AdaptiveEcosystem/AdaptiveEcosystem.uproject` 수정 반영) | `Saved/FinalVerification_20261203/ubt_polish3.log` |
| **3. 전체 자동화 회귀** | `& 'C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe' "$((Resolve-Path 'AdaptiveEcosystem/AdaptiveEcosystem.uproject').Path)" -nullrhi -unattended -nopause -nosplash -NoSound "-ExecCmds=Automation RunTests AdaptiveEcosystem; Quit" "-ReportExportPath=.../AutomationPolish3"` | `432`건 중 `421` 성공, `11` 경고 포함 성공, `0` 실패, `0` 미실행 (`Predation.SaveLoadGlobalEma` 1 + R9 외부 폴더 미비 10) | `Saved/FinalVerification_20261203/AutomationPolish3/index.json` |
| **4. WP 식생·날씨 네트워크** | `powershell -NoProfile -ExecutionPolicy Bypass -File AdaptiveEcosystem/Tools/Editor/test_vegetation_network.ps1 -Map /Game/Map/LV_IslandExpansion_WP -AuthoredWeather -AuditFolder FinalVerification_20261203_VegNetPolish3 -OverlapClients` | `VEGETATION_NETWORK_FINISHED`, ClientA/B `missing_after_grace=[]`, Late Join 체격 일치, Server 로그 `GetPlayerCameraManager=0`, `NULL_AttachComponent=0`, `BP_SHC=0`, `BP_SnowRegion=0` | `Saved/FinalVerification_20261203_VegNetPolish3/Relevance.json` |
| **5. 확장 섬 모션·위장 감사** | `UnrealEditor-Cmd.exe ... /Game/Map/LV_IslandExpansion_WP -unattended -nop4 -nosplash -nosteam -D3D12 -RenderOffscreen -nosound -EnablePlugins=PythonScriptPlugin,EditorScriptingUtilities -EcoMotionAudit=.../expansion_motion_polish.json -EcoMotionSeconds=28 -ExecCmds="py .../audit_r10_expansion_motion.py"` | `>65도/<0.13s` 급회전 `0/8,176`, `coat_palette=true`, `coat_selection=true` | `Saved/FinalVerification_20261203/expansion_motion_polish.json` |
| **6. Dedicated + 2 Client + Late Join + 체크포인트 v24** | `powershell -NoProfile -ExecutionPolicy Bypass -File AdaptiveEcosystem/Tools/Editor/run_jwj_rifle_network.ps1 -ExpansionIsland -SharedTarget -CheckpointRoundTrip -EvidenceTag <FreshTag<=36chars>` | Server·A·B·Late·RestoredServer·RestoredClient 모두 PASS, `RIFLE_ECOLOGY_NOISE server=13 clients=0`, 체크포인트 v24 저장·복원 일치 | `Saved/RifleValidation/ExpansionPolish2/SharedLedger.json`, `RestoredLedger.json` |
| **7. R10 가뭄 자동 교체 대조** | `-EcoR10Exclusive -EcoR10NoRespawn -EcoR10Area=300 -EcoR10Seed=1 "-EcoR10EnvAt=240,drought" -EcoR10Adapt=<0\|1> "-ExecCmds=eco.R10Demo.Speed 20"` | `Adapt=0` (`86`마리, `13/16`종) vs `Adapt=1` (`244s`에 `env/drought/` 14종 교체, `85`마리, `15/16`종) | `Saved/FinalVerification_20261203/r10_drought_merged_seed1_adapt1.log` |
| **8. Unreal MCP 단위 테스트** | `& 'C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\ThirdParty\Python3\Win64\python.exe' -m unittest discover -s AdaptiveEcosystem/Tools/UnrealMcp -v` | `6/6 tests OK` | `Saved/FinalVerification_20261203/unreal_mcp_tests.log` |

- **체크포인트 검증 주의사항**: [run_jwj_rifle_network.ps1](../../Tools/Editor/run_jwj_rifle_network.ps1)은 중복 슬롯 충돌을 막기 위해 **매 실행마다 36자 이하의 새 `-EvidenceTag`**를 요구합니다. 또한 [verify_jwj_rifle_network.py](../../Tools/Editor/verify_jwj_rifle_network.py)는 `ClientTravel` 이후 새 Pawn의 `EcoWeaponFireComponent` 경로(`bound_fire`) 변경 시 콜백을 자동 재바인딩하도록 수정되어 있습니다.

---

## 6. Unreal MCP Read-Only 연동 계약

- **적용 명령** (저장소 루트 기준):
  ```powershell
  $mcpPy = 'C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\ThirdParty\Python3\Win64\python.exe'
  & $mcpPy AdaptiveEcosystem/Tools/UnrealMcp/configure_client.py gemini --workspace repo --apply
  ```
- **로컬 생성 결과**: gitignored `.gemini/settings.json`에 `unreal-mcp` 서버([readonly_server.py](../../Tools/UnrealMcp/readonly_server.py), `--port 8000`)가 등록되었습니다.
- **보안/조회 경계**: 허용 도구는 `get_current_level`, `is_pie_running`, `find_actors_by_label` 3종으로 제한되며 `127.0.0.1` 루프백 리스너만 허용하고 범용 `call_tool`/에셋·맵 변경/일괄 저장/스크립트 실행은 거절합니다. 상세 팀 운영 및 패키지 충돌 검사는 [UNREAL_MCP_TEAM_PLAN_20261118.md](UNREAL_MCP_TEAM_PLAN_20261118.md)를 따릅니다.

---

## 7. 수정 전·후 검증 비교 및 알려진 한계

| 지표 / 항목 | 수정 전 (`93e5432e` 기준) | 수정 후 (`25e2d20a` 기준) | 비고 |
| --- | --- | --- | --- |
| UBT `StructUtils` deprecation 경고 | 발생 | **0건** | `.uproject`에서 제거 |
| 자동화 테스트 (`Automation RunTests AdaptiveEcosystem`) | `432`건 (경고 11, 실패 0) | **`432`건 (경고 11, 실패 0)** | `17.78s` |
| Dedicated Server `BP_SHC_*` / `BP_SnowRegion` 경고 | `48`건 (`VegNet` / `VegNetPolish`) | **0건** (`VegNetPolish2` / `VegNetPolish3`) | `GetPlayerCameraManager=0`, `NULL_AttachComponent=0` |
| WP 식생·네트워크 스트리밍 (`test_vegetation_network.ps1`) | 로그 가드 실패 (`BP_SHC_*` 경고) | **PASS (`VEGETATION_NETWORK_FINISHED`, Exit 0)** | `VegNetPolish2`에서는 `-OverlapClients` 부하 중 ClientA `missing_after_grace` 3건(`51s, 52s, 86s`, 1~2초 지연 도착)으로 1회 실패 후 `VegNetPolish3` 통과 |
| 확장 섬 낮/밤·강우 주기 (`!GIsAutomationTesting`) | `60s / 60s`, `180s / 0.10` | **`300.0s / 180.0s`, `540.0s / 0.20`** | `[Eco WorldClock]`·`[Eco Environment]` 로그 확인 |
| `[EcoV3I] 환경 바뀜` 로그 (125초 세션) | `52+`건 | **`18`건** (`VegNetPolish3`) | `EnvRainEpsilon=0.05` |
| 일반 Play 급회전(`>65도/<0.13s`) | `168/8,563` | **`0/8,176` (100% 감소)** | `SoftenAbruptFacing=1` |
| 일반 Play 무변위 스톨(`>=40cm/s`) | `11/4,786` (동일 플랫 기준) | **`7/4,576`** | `expansion_motion_polish.json` |
| 확장 섬 유전색 위장(`CoatPalette`) | `false / false` | **`true / true`** | 런타임 `DA_IslandCoatPalette` |
| Dedicated + 2 Client + Checkpoint v24 왕복 | PASS (`server=11`) | **PASS (`server=13`, Exit 0)** | `1,555,842 B`, `119` 생존 |
| Unreal MCP 단위 테스트 | 미기록 | **6/6 tests OK (`0.873s`)** | `.gemini/settings.json` 포트 `8000` |

### 알려진 한계 및 범위 외
1. **장기 R10 포식자 공존 (7,200초 무보충 기준)**: 기본 균등 스폰(`8,12`)은 `12/16`종(`84`마리, 육식 4종 전멸)으로 감소했으나, `EcoProfile v2`(`-EcoR10EcoProfile=ecological_sustainable_v2.json`) 적용 시 **Seed 1 `15/16`종(`136`마리)**, **Seed 2 `16/16`종 전원 생존(`137`마리)**으로 개선되었습니다(UBT `0`·자동화 `432/432`·R10 계약 `26/26` 유지). 다만 Seed 1의 `wolf` 장기 경합 이탈(`5,400s` 소멸) 및 `mink` 포획 행동(`물기 0`) 자체의 개선은 RL 재학습 영역입니다([7,200초 검증 기록](R10_ECOLOGICAL_BALANCE_PROFILE_20261203.md)).
2. **체크포인트 바이너리 해시(`runtime_md5`)**: [AGENTS.md](../../../AGENTS.md) §14에 명시된 바와 같이 리빌드 또는 다른 PC 환경에서는 `runtime_md5`가 달라져 이전 체크포인트 자동 로드가 거부될 수 있습니다.
3. **패키징/쿠킹 및 다중 플레이어 장기 평판**: 패키징/쿠킹 빌드 및 여러 플레이어 간 장시간 평판 비교는 이번 검증 범위에 포함되지 않았습니다.
4. **R10↔일반 Play 분리**: R10(`206`관측/`24`행동)은 의도적으로 일반 Play M4/체크포인트/네트워크와 분리된 시연 경로를 유지합니다.
