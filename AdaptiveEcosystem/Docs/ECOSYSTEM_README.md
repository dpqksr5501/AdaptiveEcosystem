# AdaptiveEcosystem

**Unreal Engine 5.8 기반 MMORPG용 동적 생태계 프로토타입**

지형과 날씨가 식생과 먹이 분포에 영향을 주고, 동물의 섭식·포식·이주 결과가 다시 지역의 자원과 개체군을 바꾼다. 플레이어도 접근·발소리·급여·사냥으로 이 순환에 영향을 준다. [프로젝트 공통 맥락](PROJECT_CONTEXT.md)

## 생태계 실행 구조

```mermaid
flowchart TD
    Env["송해찬 · 섬 지형과 지역 날씨"] --> Food["먹이와 서식 조건"]
    Food --> Observe["개체별 관측"]
    Player["플레이어 접근·발소리·사냥"] --> Observe
    Observe --> Decide["행동 판단 · 사슴 PPO / 다른 종의 규칙"]
    Train["권신혁 · Python PPO 학습과 검증"] -. 가중치 전달 .-> Decide
    Decide --> Run["서버 실행 · 이동·섭식·포식"]
    Social["조연우 · 무리 경보·은신처·이주"] --> Run
    Mass["장원준 · Mass 청크 처리·공간 격자"] -. 다수 개체 처리 .-> Run
    Run --> Result["지역 자원·개체군 갱신"]
    Result --> Food
    Run --> Client["클라이언트 · 동물 위치와 상태 표현"]
```

사슴이 주변의 먹이와 위협을 감지하면 정책이 행동을 요청한다. 실제로 풀을 먹으면 서버가 해당 지역의 먹이 잔량을 줄이고, 바뀐 먹이 분포는 다음 행동의 조건이 된다. 무리 경보·은신처·이주의 행동 반영은 활성화한 맵과 실행 설정에 따라 달라진다. [통합 맵 실행 설정](Team/JYU_ISLAND_ECOSYSTEM_HANDOFF_20261105.md)

## 핵심 기술

- **강화학습.** Python에서 PPO로 학습한 가중치를 Unreal C++에서 추론한다. 통합 v3의 사슴은 R7e 모델을 공유하며, 개체마다 **24개 관측값**으로 **5개 행동 후보** 중 현재 허용된 행동을 요청한다. 다종 테스트 섬에서 늑대와 나머지 14종은 규칙 기반으로 실행된다. R9 다종 PPO는 별도 학습 실험이다. [R7e 정책 계약](RL_Policy/LIVE_ADAPT_SPEC.md) · [R9 학습 안내](RL_Policy/R9_CLOUD_TRAINING.md)
- **대규모 처리.** MassEntity Fragment에 개체 상태를 저장하고 Processor가 필요한 데이터를 청크 단위로 처리한다. Native 공간 격자는 주변 셀로 탐색 후보를 좁힌다. 서버가 위치와 생태 상태를 계산하며, 클라이언트는 연결별 LOD에 따라 전달된 상태를 시각화한다. [Mass 실행 구조](Mass/MASS_PROCESSOR_ORDER.md) · [연결별 갱신 계약](Roadmap/M4/M4_2_REPLICATION_INTERVAL.md)

## 기여자별 중점 작업

| 기여자 | 주요 기여 |
| --- | --- |
| **송해찬** | World Partition 섬 지형과 숲·초지·고원·수계 구성, 지역별 강우·적설·젖음 구현 |
| **권신혁** | Python PPO 학습·평가·가중치 내보내기, 사슴 R7e의 C++ 추론 연동, R9 다종 학습 실험 |
| **조연우** | 무리 경보·은신처·이주 런타임, 식생·출생·성장·수변 생태와 16종 테스트 섬 통합 |
| **장원준** | 서버 권위 생태계와 Mass 복제, 공간 격자 탐색 최적화, 사슴 조향·회피 계측, 플레이어 사냥 연동 |

[팀 통합과 인수인계](Team/JYU_ISLAND_ECOSYSTEM_HANDOFF_20261105.md) · [다종 생태계 검증 범위](Team/FAUNA_TEAM_HANDOFF.md)

## 검증 결과

| 검증 | 확인 결과 |
| --- | --- |
| 다종 통합 실행 | 섬 테스트 맵에서 **16종·초기 120개체** 구성을 확인 |
| Native 공간 탐색 벤치마크 | **사슴 1,024마리·늑대 65마리**의 분산 배치에서 100스텝 처리 시간 중앙값 **588.18ms → 362.44ms**, **38.4% 감소**. 같은 개체 수의 밀집 배치에서는 **1.4% 증가**. 렌더링을 제외한 별도 C++ 벤치마크 |

[섬 실행 기록](Team/JYU_ISLAND_ECOSYSTEM_HANDOFF_20261105.md) · [공간 탐색 측정 조건](Performance/SPATIAL_SEARCH_20261106.md) · [단계별 측정 결과](Performance/SPATIAL_SEARCH_20261106_RESULTS.md)
