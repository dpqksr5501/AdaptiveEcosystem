"""R10 환경 바뀜 (12 주차 · 적응 시연) — 학습 때 섞은 범위 밖의 '처음 보는' 환경을 맵 · 종 목록 · 날씨에 덧씌운다.

세계 규칙(world.Rules) · 감각 · 행동 계약은 그대로다. 바뀌는 것은 맵 층(먹이)과 날씨, 종마다 마릿수뿐이라
같은 두뇌 파일을 그대로 넣어 '이 환경에서 지금 두뇌가 어떤가'를 잴 수 있고, 같은 환경에서 이어 학습하면
그 환경에 맞춘 두뇌가 나온다(언리얼 R10 데모가 환경을 알아채면 이 두뇌로 바꿔 끼운다).

  normal   바뀜 없음
  drought  가뭄: 모든 먹이 층의 용량 · 재생 · 처음 양 × 0.2 (학습 범위 food_abundance 0.5~2.0 밖)
  winter   겨울: 눈(속도 × snow_speed) · 기온 낮음 + 먹이 × 0.35 (풀이 마름)
  hunters  사냥꾼 늘어남: 고기를 먹고 물 수 있는 종(늑대 · 표범 · 여우 · 밍크 · 검독수리)의 마릿수 × 3
  deforest 숲이 사라짐: 덤불 · 나무 그늘 · 은신처(cover_sight · cover_body · canopy)가 모두 0 — 숨을 곳이 없다
  plenty   풍년: 모든 먹이 층 × 3 (학습 범위 food_abundance 2.0 밖)
  peace    사냥꾼 사라짐: 사냥꾼 종 마릿수 0 — 먹잇감만 남는다
"""

from __future__ import annotations

import dataclasses

import numpy as np

ENVS = ("normal", "drought", "winter", "hunters", "deforest", "plenty", "peace")
FOOD_SCALE = {"drought": 0.2, "winter": 0.35, "plenty": 3.0}     # 없으면 1
HUNTER_MULT = {"hunters": 3, "peace": 0}                          # 없으면 1 · 0 이면 그 종은 세계에 없음
NO_COVER = ("deforest",)


def check(env: str) -> str:
    if env not in ENVS:
        raise ValueError(f"env {env!r} not in {ENVS}")
    return env


def apply_map(card, env: str):
    """맵 카드에 환경을 덧씌운 새 카드 (원본은 그대로)."""
    k = FOOD_SCALE.get(check(env), 1.0)
    if k != 1.0:
        card = dataclasses.replace(card, food_amount=(card.food_amount * k).astype(card.food_amount.dtype),
                                   food_cap=(card.food_cap * k).astype(card.food_cap.dtype),
                                   food_regen=(card.food_regen * k).astype(card.food_regen.dtype),
                                   food_dry=(card.food_dry * k).astype(card.food_dry.dtype))
    if env in NO_COVER:
        card = dataclasses.replace(card, cover_sight=np.zeros_like(card.cover_sight), cover_body=np.zeros_like(card.cover_body),
                                   canopy=np.zeros_like(card.canopy))
    return card if env == "normal" else dataclasses.replace(card, meta={**card.meta, "env": env})


def is_hunter(card: dict) -> bool:
    return (card.get("diet", {}).get("meat") or 0) > 0 and (card.get("combat", {}).get("kill_mass_ratio") or 0) > 0


def count_mult(card: dict, env: str) -> int:
    return HUNTER_MULT.get(check(env), 1) if is_hunter(card) else 1


def apply_world(world, env: str) -> None:
    """세계를 만든 뒤 날씨를 덮어쓴다 (겨울 = 모든 세계 눈 · 추움)."""
    if check(env) == "winter":
        world.weather[:, 0] = 0.0
        world.weather[:, 1] = 1.0
        world.weather[:, 2] = 0.05
