# R10 데이터 주도 생태 밸런스 프로필 및 7,200초 장기 검증 (2026-12-03)

이 문서는 R10 단독 시연([EcoR10DemoSubsystem.cpp](../../Source/AdaptiveEcosystem/AI/Policy/R10/EcoR10DemoSubsystem.cpp))에 추가된 opt-in **생태 밸런스 JSON 프로필(`-EcoR10EcoProfile=` / `eco.R10Demo.EcoProfile`)**, 최대 **100배속(`eco.R10Demo.Speed`) 장기 실행 지원**, 그리고 **7,200초(시뮬레이션 2시간 · 27,000결정) 무보충(`-EcoR10NoRespawn`)** 대조 실험 결과를 기록합니다.

- **RL 계약 보존**: [EcoR10Core.h](../../Source/AdaptiveEcosystem/AI/Policy/R10/EcoR10Core.h), [species.txt](../../EcoBrains/R10/species.txt), `.r10brain` 가중치, `herbivore_rl/` 코드는 수정하지 않았습니다(`test_r10_base.py` + `test_r10_world.py` **26/26 통과**, 전체 UE 자동화 **432/432 통과**).
- 상위 기준 문서: [확장 섬 운영·계약·검증 기준서](EXPANSION_ISLAND_OPERATIONS_AND_CONTRACTS_20261203.md), [최종 통합 및 검증 보고서](FINAL_VERIFICATION_REPORT_20261203.md)

---

## 1. 기존 균등 스폰(`8,12`)과 1,900초 한계의 원인

기존 R10 기본 설정(`eco.R10Demo.PerSpecies = "8,12"`)은 16종을 영양단계 구분 없이 일괄 `8`마리씩 스폰해 300m×300m 구역에 포식자 5종(`mink`, `fox`, `golden_eagle`, `wolf`, `leopard`) **40마리**가 과밀 배치되었습니다.
- `species.txt`는 Kleiber's Law($M^{-0.25}$) 기반 `drain_per_step`을 이미 적용하고 있어, 소형 육식종(`mink` `1.0 kg`, `drain=0.001546`)이 대형 포식자(`leopard` `60 kg`, `drain=0.000556`)보다 에너지 소모가 ~2.8배 빠릅니다.
- 또한 `EcoR10Core.h`의 초기 성별 배정이 난수 50%(`Sex[i] = (Rng->Random() < 0.5) ? 1 : 0`)이고 포식자와 초식자가 동일한 번식 기준(`MateEMin = 0.6`, `BirthEMin = 0.4`, `BirthCost = 0.3`)을 사용합니다.

---

## 2. 문헌 기반 데이터 주도 프로필 구조

하드코딩 분기 없이 외부 JSON 파일(`schema_version: 1` 및 `schema_version: 2`)로 종별 초기 로스터, 종별 생리/포획 보정(`species_overrides`), 암수 균형 초기화(`balanced_sex`), 제한된 세계 규칙(`EcoR10::FRules`)을 opt-in 주입합니다.

### 2.1 근거 생태학 문헌
1. **Kleiber, M. (1932)**. *Body size and metabolism.* Hilgardia 6:315–353 — 체질량 $M$에 따른 기초대사량 $M^{0.75}$ (체중당 $M^{-0.25}$) 스케일링.
2. **Damuth, J. (1981)**. *Population density and body size in mammals.* **Nature** 290:699–700 — 포유류 개체군 밀도 $D \propto M^{-0.75}$ (소형종일수록 높은 개체수, 대형종일수록 적은 개체수).
3. **Carbone, C. & Gittleman, J. L. (2002)**. *A common rule for the scaling of carnivore density.* **Science** 295:2273–2276 — 육식동물 밀도는 먹이 생물량에 구속됨 (~먹이 `10,000 kg`당 포식자 `~90 kg`).
4. **Carbone, C. et al. (2007)**. *The costs of carnivory.* **PLoS Biology** 5(2):e22 — 육식 채집 비용·소형/대형 사냥꾼 에너지 수지 차이.
5. **Hatton, I. A. et al. (2015)**. *The predator-prey power law: Biomass scaling across terrestrial and aquatic biomes.* **Science** 349(6252):aac6284 — 육상·수생 생태계 보편 포식자-피식자 생물량 지수 $B_{\text{pred}} \propto B_{\text{prey}}^{0.73}$.

### 2.2 구현 사양 ([EcoR10DemoSubsystem.cpp](../../Source/AdaptiveEcosystem/AI/Policy/R10/EcoR10DemoSubsystem.cpp))
- **CVar / CLI**:
  - `eco.R10Demo.EcoProfile` (기본 `""`, 비면 기존 균등 `8,12` 및 기본 `FRules` 유지)
  - `-EcoR10EcoProfile=<경로>`: 절대 경로 → `<Dir>/<경로>` → `<Dir>/profiles/<경로>` → `<ProjectDir>/<경로>` 순으로 탐색. 미존재·JSON 오류·`schema_version` 미지원(`1` 또는 `2` 외) 시 실패 종료.
  - `eco.R10Demo.Speed` 상한: 기존 `20.0` → **`100.0`** (기본 `1.0` 유지). 프레임당 결정 예산도 `MaxSteps = Clamp(Ceil(Speed * 0.5), 6, 40)`로 확장해 `Speed <= 12`는 기존과 동일하고 `60~100`배속에서 다시간 시뮬레이션을 프레임 드롭 없이 진행.
  - 결정론적 로깅: `NextSimLogAt = 1800.0` (`시뮬 주기`) 추가 — FPS/월클럭 변동과 무관하게 매 1,800 시뮬초(`1800s`, `3600s`, `5400s`, `7200s`) 스냅샷을 로그에 기록.
- **지원 `rules_overrides` 키 및 클램프 범위**:
  `mate_e_min`(`[0.20, 0.95]`), `birth_e_min`(`[0.15, 0.90]`), `birth_cost`(`[0.05, 0.60]`), `carcass_meat_per_kg`(`[0.20, 1.50]`), `carcass_life_s`(`[60.0, 1200.0]`), `carcass_slots`(`[8, 128]`), `approach_min_mps`(`[0.05, 1.00]`), `bite_damage_k`(`[0.20, 1.50]`), `bite_cone_cos`(`[0.00, 0.95]`), `dive_contact_k`(`[0.50, 12.00]`), `reserve_refill`(`[0.05, 0.80]`), `reserve_draw_below`(`[0.05, 0.80]`).
- **지원 `schema_version: 2` 확장 필드**:
  - `balanced_sex` (`bool`): `S.World.Init` 직후 각 종의 초기 생존 슬롯 성별을 `0, 1, 0, 1...`로 균형 배치해 소수 종의 동성 편중 방지.
  - `species_overrides` (`<species_id> -> { ... }`, `Cfg.Species` 사본에만 적용해 `species.txt` 원본 및 Python 파리티 보존):
    `drain_scale`(`[0.10, 3.00]`), `run_cost_scale`(`[0.20, 2.00]`), `reach_m`(`[0.20, 4.00]`), `kill_mass_ratio`(`[0.00, 5.00]`), `swim_mps`(`[0.00, 5.00]`, `SwimMps`/`SwimFastMps` 동시 반영), `diet_forage_fallback`(`[0.00, 1.00]`, `Diet[4]` 최소치 상향), `reserve_days`(`[1.00, 30.00]`).

### 2.3 제공 프로필 3종 (`AdaptiveEcosystem/EcoBrains/R10/profiles/`)
- [ecological_pyramid.json](../../EcoBrains/R10/profiles/ecological_pyramid.json) (`schema_version: 1`, `TotalStart=144`, `RulesOverrides=0`): 피식/소형잡식·대형초식 피라미드(125마리) 대 포식자 5종(19마리: `mink` 6/10, `fox` 4/8, `golden_eagle` 3/6, `wolf` 4/8, `leopard` 2/5). `FRules` 변경 없음.
- [ecological_longterm.json](../../EcoBrains/R10/profiles/ecological_longterm.json) (`schema_version: 1`, `TotalStart=144`, `RulesOverrides=6`): 위 피라미드 로스터 + 사체 고기/수명(`carcass_meat_per_kg=0.75`, `carcass_life_s=450.0`), 번식 문턱/비용 완화(`mate_e_min=0.50`, `birth_e_min=0.35`, `birth_cost=0.22`), 소형 포식자 추격 접근(`approach_min_mps=0.25`).
- [ecological_sustainable_v2.json](../../EcoBrains/R10/profiles/ecological_sustainable_v2.json) (`schema_version: 2`, `TotalStart=170`, `RosterOverrides=16`, `SpeciesParamOverrides=5`, `RulesOverrides=11`, `BalancedSex=true`): 피라미드 로스터 + 암수 균형 배치 + 육식 5종(`mink`, `golden_eagle`, `wolf`, `leopard`, `fox`) 대사/주행 소모·`reach_m`·비축(`reserve_days`, `reserve_refill=0.45`, `reserve_draw_below=0.35`)·사체 수명(`carcass_life_s=900.0`, `carcass_meat_per_kg=1.00`)·늑대 계절성 보조섭식(`diet_forage_fallback=0.35`)·밍크 수중/지상 포획 보정.

---

## 3. 7,200초(시뮬 2시간 · 27,000결정) 무보충 비교 결과

실행 조건: `/Game/Map/LV_IslandExpansion_WP -game -unattended -NullRHI -nosteam -EcoR10Exclusive -EcoR10NoRespawn -EcoR10Area=300 -benchmark -fps=60 -EcoR10ExitAtSim=7200 "-ExecCmds=eco.R10Demo.Speed 80"`

| 실행 조건 | `t=1800s` | `t=3600s` | `t=5400s` | `t=7200s` 최종 생존 | 총 출생 (`남`) | 총 사냥 (`물기`) | 최종 멸종 종 (`alive=0`) |
| --- | --- | --- | --- | --- | --- | --- | --- |
| **Baseline** (`8,12` 균등, Seed 1) | `89`마리 (`14/16`종) | `80`마리 (`13/16`종) | `83`마리 (`12/16`종) | **`84`마리 (`12/16`종)** | `26` | `41` (`leopard` 41) | `golden_eagle`, `leopard`, `mink`, `wolf` |
| **ecological_pyramid** (Seed 1) | `145`마리 (`12/16`종) | `148`마리 (`12/16`종) | `151`마리 (`12/16`종) | **`149`마리 (`12/16`종)** | `32` | `7` (`leopard` 5, `fox` 2) | `golden_eagle`, `leopard`, `mink`, `wolf` |
| **ecological_pyramid** (Seed 2) | `142`마리 (`13/16`종) | `141`마리 (`12/16`종) | `141`마리 (`12/16`종) | **`139`마리 (`12/16`종)** | `27` | `21` (`leopard` 17, `wolf` 2, `fox` 2) | `golden_eagle`, `leopard`, `mink`, `wolf` |
| **ecological_longterm** (Seed 1) | `141`마리 (`13/16`종) | `139`마리 (`12/16`종) | `139`마리 (`12/16`종) | **`139`마리 (`12/16`종)** | `26` | `14` (`leopard` 13, `wolf` 1) | `golden_eagle`, `leopard`, `mink`, `wolf` |
| **ecological_longterm** (Seed 2) | `152`마리 (`13/16`종) | `156`마리 (`12/16`종) | `156`마리 (`12/16`종) | **`156`마리 (`12/16`종)** | `33` | `5` (`wolf` 3, `leopard` 2) | `golden_eagle`, `leopard`, `mink`, `wolf` |
| **ecological_sustainable_v2** (Seed 1) | `167`마리 (`16/16`종) | `150`마리 (`16/16`종) | `142`마리 (`15/16`종) | **`136`마리 (`15/16`종)** | `64` | `101` (`leopard` 81, `wolf` 19, `fox` 1) | `wolf` 1종 (`출생 4·물기 19` 후 `p5/s5` 소멸) |
| **ecological_sustainable_v2** (Seed 2) | `168`마리 (`16/16`종) | `148`마리 (`16/16`종) | `146`마리 (`16/16`종) | **`137`마리 (`16/16`종)** | `48` | `115` (`leopard` 58, `wolf` 57) | **없음 (`16/16` 전원 생존)** |

### 7,200초 관찰을 통해 밝혀진 핵심 사실
1. **1,900초 vs 7,200초의 차이**: Baseline에서는 `1,800s` 시점에 살아남았던 `leopard`(`3`마리, 출생 `4`)와 `golden_eagle`(`8`마리, 출생 `4`)가 `3,600s~5,400s` 구간에서 전원 아사해 `7,200s`에는 결국 **`12/16`종**으로 수렴했습니다. 즉 **1,900초 테스트만으로는 장기 군락 붕괴를 전부 관측하지 못함**을 확인했습니다.
2. **`v1` 로스터-only 한계 vs `v2` 종별 보정 + 암수 균형 효과**:
   - `v1`(`ecological_pyramid`, `ecological_longterm`)은 피식·초식/잡식 수용량을 `84`마리 → **`139~156`마리**로 안정화하고 `mink` 피식 사망(`물림`)을 `3→0`으로 줄였으나, 육식 4종 전멸(`12/16`종)은 피하지 못했습니다.
   - `v2`(`ecological_sustainable_v2.json`)에서는 `balanced_sex`·`species_overrides`·`reserve_refill/carcass_life_s` 조합으로 **Seed 1 `15/16`종 (`136`마리, 출생 `64`, 사냥 `101`, `3,600s`까지 `16/16`)**, **Seed 2 `16/16`종 전원 생존 (`137`마리, `wolf 6(사냥 57·출생 4)`, `golden_eagle 6(출생 3)`, `leopard 1(사냥 58)`, `mink 1`, `fox 1`)**을 달성했습니다.
3. **남은 RL 경계 과제**:
   - Seed 1에서는 `wolf`가 `1,800s`까지 `출생 4·사냥 19`로 번성했으나 이후 상위 포식(`leopard` 81회 물기)·아사 경합으로 `5,400s`에 소멸했습니다.
   - `mink`는 여전히 두 시드 모두 `물기 0회`로 보조 먹이·낮은 대사로 버티는 상태이며, `mink`·`golden_eagle`의 적극적 포획 행동 자체는 향후 RL 두뇌(`herbivore_rl/` 재학습) 개선 영역입니다.

---

## 4. 재현 및 검증 명령 (저장소 루트 PowerShell)

```powershell
# 1) R10 생태 프로필(v2) 적용 7,200초 무보충(80배속) 장기 시연
$ue = 'C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$project = (Resolve-Path 'AdaptiveEcosystem/AdaptiveEcosystem.uproject').Path
$brains = (Resolve-Path 'AdaptiveEcosystem/EcoBrains/R10').Path
& $ue $project /Game/Map/LV_IslandExpansion_WP -game -unattended -NullRHI -nosteam `
  "-EcoR10Demo=$brains" -EcoR10Exclusive -EcoR10NoRespawn -EcoR10Area=300 -EcoR10Seed=2 `
  -benchmark -fps=60 -EcoR10ExitAtSim=7200 '-ExecCmds=eco.R10Demo.Speed 80' `
  -EcoR10EcoProfile=ecological_sustainable_v2.json
```

- 검증 산출물(`AdaptiveEcosystem/Saved/FinalVerification_20261203/`):
  - `ubt_ecoprofile_v2.log` (`UBT_EXIT=0`, 8.72초), `AutomationEcoProfileV2/index.json` (**432/432, 0 실패**), `r10_pytest_ecoprofile_v2.log` (**26/26 통과**)
  - `r10_7200s_baseline_seed1.log`, `r10_7200s_pyramid_seed{1,2}.log`, `r10_7200s_longterm_seed{1,2}.log`, `r10_7200s_sustainable_v2_seed{1,2}.log`
