# 2026-12-01 팀 브랜치 통합

`codex/social-shelter-handoff`의 시작 커밋은 `a769a57c`다. 작업 시작 시 로컬과 원격이 일치했고 미커밋 변경은 없었다. 아래 원격 커밋을 현재 브랜치에 차례로 병합했다.

| 원격 브랜치 | 반영한 HEAD | 병합 커밋 | 주요 변경 |
| --- | --- | --- | --- |
| `origin/main` | `11b5ec22` | `c58e0b03` | PR #28 병합 이력과 기존 브랜치의 유전색·사냥 저장 후속 연결 |
| `origin/feat/ecosystem-integration-map` | `9b8b8d89` | `8a8dedb9` | `/Game/Map/LV_IslandExpansion_WP`, 비·적설 환경 참조, 해안·호수·지류·수초, 나무 충돌, 프로젝트의 야간 조명 설정 |
| `wonkii/jwj-1115` | `36f01c29` | `5c31860e` | 1102 클라이언트 거리·표시 진단, 사슴 섭식 전환·내비게이션 재시도, StateTree 선택기, 플레이어 조우·급여 실험, 잉어 군집 유영 명세 |
| `origin/Branch_Sinhyeok` | `fb75fa61` | `2178e8bb` | R10 16종 학습·평가·내보내기, 별도 Unreal 데모 및 섬 복사본 |

`wonkii/jwj-1024`의 `75990a00` 손 먹이·지역 평판은 `jwj-1115`와 갈라진 이전 실험이다. 두 브랜치가 각자 급여와 경험 반영 경로를 추가하므로 최신 `jwj-1115`를 이 통합의 기준으로 삼았다. `wonkii/M3`는 이전 작업 이력이다.

## 실행 경계

- 공용 에디터·게임·서버 시작 맵은 `/Game/JWJ/Integration_JwJ`다. R10 시작 맵 변경은 통합 설정에 적용하지 않았다. R10은 `/Game/EcoTest/Maps/LV_EcoV3_Island`를 직접 열고 `-EcoR10Demo` 또는 `eco.R10Demo 1`로 실행한다. 내보낸 두뇌는 기본적으로 `Saved/R10Demo`에서 읽으며 없는 종은 데모의 규칙 두뇌를 사용한다. [R10 인수와 실행](../../../herbivore_rl/results/v3/r10/README.md)
- 송해찬 브랜치의 원본 섬 외부 액터 갱신과 확장 맵, `DA_IslandHabitat` 추가를 함께 반영했다. JYU 소유 섬 맵과 그 외부 액터 파일은 그대로다. 프로젝트 야간 조명 값은 같은 Sky Presenter를 쓰는 맵에도 적용된다. 확장 맵에는 별도 World Partition 스트리밍·수면·지면·충돌 검증이 필요하다. [JYU 섬 실행과 인계](JYU_ISLAND_ECOSYSTEM_HANDOFF_20261105.md)
- 1102 클라이언트의 맵별 표현 거리 제한은 20,000cm다. 세션 `EcoProtocol=5`를 유지한다. StateTree는 요청 선택만 맡고 기존 Native가 마스크·반사·이동·섭식과 M4 거래를 담당한다. Play 전에 `eco.V3Deer.StateTree 1` 또는 `-EcoDeerDecision=StateTree`로 선택한다. 이 모드의 생태 체크포인트는 거절된다. [1102 StateTree 실행](../Integration/SpeciesAI/JWJ_1102_DEER_STATETREE_PLAY_GUIDE.md) · [클라이언트 표시 확인](../Network/CLIENT_CREATURE_VISIBILITY_PLAY_GUIDE.md)
- 충돌 해결 시 기존 유전 형질의 활동·휴식 대사 배율과 털색 팔레트 적용을 유지했다. 피격은 권위 시간 스냅샷과 기존 목격·사냥 결과 경로를 사용하며, 실제 HP 손실을 활성 사슴 조우 실험에 전달한다. 조우 학습은 개발 빌드의 opt-in이며 기본 모드는 `Off`다. 새 지역 조우 상태는 세션 범위다. 저장 슬롯 비교는 같은 빌드·맵·설정으로 만든 새 슬롯을 사용한다. [조우 실험 조건](../Architecture/DEER_ENCOUNTER_ONLINE_LEARNING_PLAYTEST.md) · [기존 유전 형질 검증](../Architecture/MMORPG_ECOSYSTEM_TRAIT_EVIDENCE_20261122.md)
- V1 7관측·4출력과 통합 v3 기본 R7e 선택 경로를 유지한다. R10의 206관측·24행동은 별도 데모와 학습 계약이다. 1102 실험이 기존 섬에서 기본 활성화된 것으로 간주하지 않는다. 잉어 군집 유영은 브랜치에 추가된 설계 명세다. [잉어 군집 유영 명세](../Architecture/CARP_SCHOOLING_SPEC_20261123.md)
- `jwj-1115`의 Terminal, ModelContextProtocol, EditorToolset, LearningAgents 플러그인 설정을 포함했다. LearningAgents 활성화 이후 첫 에디터 실행에서는 엔진이 프로젝트 `Intermediate/PipInstall`에 학습 도구용 Python 의존성을 설치했다.

## 검증

- UE 5.8 직접 UBT `AdaptiveEcosystemEditor Win64 Development` 완료, 종료 코드 0. 메모리 한계로 중단된 컴파일 작업 하나는 UBT가 같은 빌드에서 재실행해 완료했다. `StructUtils` 사용 중단 예정 경고가 있었다.
- 같은 빌드의 `AdaptiveEcosystem` 자동화 431개 중 일반 성공 420개, 경고 포함 성공 11개, 실패·미실행 0개. 경고는 저장 파일 부재 시험 1개와 로컬 R9 두뇌·장면이 없어 일부 검증을 건너뛴 10개다.
- R10 Python의 `test_r10_base.py`와 `test_r10_world.py` 26개 통과. 같은 코드로 16종 규칙 데모용 종 표를 내보냈다. 훈련과 평가 시드는 변경하지 않았다.
- `-game -NullRHI`로 1102의 `ST_V3Deer` 로딩과 R7e 마스크 고정, `Ready=1 Step=17`까지 실행을 확인했다. `LV_IslandExpansion_WP`도 로딩 후 10초 실행했고 두 프로세스 모두 종료 코드 0이었다.
- R10의 별도 섬에서 기본 300m 범위를 1m 칸으로 읽고, 물 3,249칸과 규칙 두뇌 16종의 초기 개체 126마리를 확인했다. 종료 코드 0이었다. 60m 시험 위치에서는 수역이 잡히지 않아 물고기가 생성되지 않았다. 학습 두뇌 파일을 읽는 실행은 이번 검증에서 제외했다.
- 헤드리스 게임 실행에서 HLOD 설정 클래스 로딩 경고와 신규 에디터 도구의 Python 시작 오류(`AgentSkill`, `PythonTestRunner` 속성 부재)가 관측됐다. 에디터 자동화에서는 두 도구 시작 스크립트가 완료됐다. 화면 검수, World Partition 장거리 스트리밍, 멀티플레이, 새 슬롯의 세션 간 저장 왕복, 쿠킹·패키징은 이번에 다시 실행하지 않았다.
- 원격 재확인에서 위 네 팀 HEAD가 그대로였다. 통합 시 변경된 Git LFS 파일 379개가 작업 폴더에 실제 콘텐츠로 있다. 빌드·자동화·실행 로그는 `AdaptiveEcosystem/Saved/TeamIntegration_20261201`에 보관했다.

## 이전 테스트 레벨 정리

초기 Social 하네스 `Lvl_JYU`, 평면 표현 데모 `L_EcoCreatureDemo`, 평면 M4 통합 시험 `L_EcoCreatureIntegration`, JWJ Mass 복사본 `Integration_Mass_JwJ`를 제거했다. JWJ 복사본의 전용 External Actor 166개와 External Object 13개를 함께 정리했다. 과거 배치는 Git LFS 에셋을 포함한 삭제 전 커밋 `1a3010b5`에서 확인할 수 있다.

삭제 전 UE Asset Registry에서 대상 183개 패키지의 외부 Hard·Soft 참조와 관련 리디렉터가 모두 0개임을 확인했다. 현행 레벨과 자동화가 사용하는 동물 BP, EntityConfig, 공용 지형·HLOD 설정은 보존했다. 두 초기 맵 생성 도구는 재사용 에셋만 작성하도록 정리했다.

삭제 후 Asset Registry를 다시 조회해 네 맵의 등록이 사라졌고 외부 참조와 리디렉터가 0개임을 확인했다. 기존 UE 5.8 바이너리로 자동화 431개를 다시 실행했다. 일반 성공 420개, 경고 포함 성공 11개, 실패·미실행 0개였고 표현 데모 BP 회귀도 통과했다. 조회와 자동화 원본은 `Saved/MapUsageAudit_20261201`에 보관했다.

## 2026-12-02 확장 섬 학습 두뇌 실행

권신혁 님의 `f92f4f7a`에서 [R10 학습 두뇌 묶음](../../EcoBrains/R10/README.md)을 가져왔다. 평상시 두뇌 16개와 가뭄용 14개 모두 원격 파일의 바이트, 종 ID, 입출력 계약, 가중치 SHA-256을 대조했다.

해찬 님의 `/Game/Map/LV_IslandExpansion_WP`(`9b8b8d89`)에서 기존 UE 5.8 바이너리로 `-EcoR10Demo=<EcoBrains/R10의 전체 경로>`를 사용했다. 시드 1과 300m 범위에서 `배운 두뇌 16 종 · 규칙 두뇌 0 종`을 확인했다. 물 3,119칸과 초기 16종 125마리를 확인했으며, 15시뮬레이션초에 행동 결정 56회를 마치고 정상 종료했다. 로그는 `Saved/SHC_R10_LearnedModels_20261202/ExpansionLearned16_142513.log`에 있다.

에디터에서 확장 섬을 연 뒤 Play 전에 `eco.R10Demo.Dir <EcoBrains/R10의 전체 경로>`와 `eco.R10Demo 1`을 입력하면 같은 데모를 시작할 수 있다. 이번 적용 범위는 별도 R10 데모의 평상시 두뇌다. 가뭄용 파일은 무결성을 확인했으며, 자동 교체 동작은 신혁 브랜치의 후속 C++ 경로에서 검증할 항목이다.
