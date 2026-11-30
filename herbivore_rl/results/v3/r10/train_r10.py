"""R10 한 종 학습 묶음 (0 단계 사양 2 절, R9 train_r9 꼴을 줄임).

    python -X utf8 results/v3/r10/train_r10.py --species deer --decisions 2000000 --out ckpt/r10/small [--init <zip>] [--brains wolf=<npz> ...]

- PPO(SB3) + 감각 마스크 정책(r10.policy) · 망 206 → 128 → 128 → 24 tanh · γ 0.99.
- 판: <out>/<종>_<결정>.zip (SB3, 옵티마이저 포함) · .npz (numpy 가중치 + meta_json: 계약 해시·카드 sha·배운 범위·맵 범위·규칙).
- 상대: --brains 종=npz 가 없으면 공통 규칙 두뇌. 이름 모를 동물은 늘 규칙 두뇌. 상대 두뇌도 확률 뽑기(계약 select).
- 리그: --league-dir 를 주면 --refresh-every 결정마다 그 폴더에서 다른 종의 가장 큰 결정 수 npz 를 다시 읽어 상대로 쓴다
  (여러 종을 같은 폴더로 동시에 학습하면 서로 최신 두뇌를 상대로 함께 는다).
"""

from __future__ import annotations

import argparse
import dataclasses
import hashlib
import json
import os
import subprocess
import sys
import time
from pathlib import Path

for _v in ("OMP_NUM_THREADS", "MKL_NUM_THREADS", "OPENBLAS_NUM_THREADS"):
    os.environ.setdefault(_v, "1")
os.environ.setdefault("KMP_DUPLICATE_LIB_OK", "TRUE")   # anaconda numpy(MKL) 와 torch 가 각자 libiomp5md 를 실음 (상대 두뇌 numpy 행렬곱 + torch)

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

import numpy as np  # noqa: E402

from r10 import contract as C  # noqa: E402
from r10 import mapgen as G  # noqa: E402
from r10 import policy as P  # noqa: E402
from r10 import species as S  # noqa: E402
from r10 import world as W  # noqa: E402
from r10.vec_env import R10VecEnv  # noqa: E402


def sha(obj) -> str:
    return hashlib.sha256(json.dumps(obj, sort_keys=True, default=str).encode()).hexdigest()[:16]


def git_sha() -> str:
    try:
        return subprocess.run(["git", "rev-parse", "--short", "HEAD"], cwd=ROOT, capture_output=True, text=True,
                              creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0)).stdout.strip() or "?"
    except Exception:  # noqa: BLE001
        return "?"


load_brain = P.load_brain


def latest_brains(folder, skip: str, want) -> dict:
    """폴더에서 종마다 가장 큰 결정 수 npz → {종: 경로} (skip 종 제외, want 안의 종만)."""
    best = {}
    for f in Path(folder).glob("*_*.npz"):
        sid, _, n = f.stem.rpartition("_")
        if sid == skip or sid not in want or not n.isdigit():
            continue
        if sid not in best or int(n) > best[sid][0]:
            best[sid] = (int(n), f)
    return {k: v[1] for k, v in best.items()}


def save_brain(path: Path, weights: dict, meta: dict) -> None:
    arrays = dict(weights)
    arrays["meta_json"] = np.array(json.dumps(meta, sort_keys=True, ensure_ascii=True))
    tmp = Path(str(path) + ".part")          # 리그로 다른 프로세스가 읽으므로 다 쓴 뒤 이름을 바꾼다
    with open(tmp, "wb") as fh:
        np.savez(fh, **arrays)
    os.replace(tmp, path)


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--species", required=True)
    ap.add_argument("--cards", default=str(S.SPECIES_DIR), help="종 카드 폴더")
    ap.add_argument("--only", nargs="*", default=None, help="이 종들만 세계에 (기본 카드 폴더 전부)")
    ap.add_argument("--decisions", type=int, required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--init", default=None)
    ap.add_argument("--brains", nargs="*", default=[], help="종=npz (상대 고정 두뇌)")
    ap.add_argument("--worlds", type=int, default=8)
    ap.add_argument("--learner-cap", type=int, default=8)
    ap.add_argument("--n-steps", type=int, default=64)
    ap.add_argument("--batch-size", type=int, default=2048)
    ap.add_argument("--lr", type=float, default=3e-4)
    ap.add_argument("--gamma", type=float, default=0.99)
    ap.add_argument("--seed", type=int, default=0)
    ap.add_argument("--snapshot-every", type=int, default=1_000_000)
    ap.add_argument("--wall-hours", type=float, default=24.0)
    ap.add_argument("--flat", action="store_true", help="작은 확인: 평평하고 물 없는 맵만")
    ap.add_argument("--curriculum", type=int, default=0, help="밀도 단계: 이 결정 수에 걸쳐 작은·빽빽한 맵 → 보통 범위 (0 = 끔)")
    ap.add_argument("--size0", type=int, nargs=2, default=[30, 45], help="밀도 단계 첫 맵 한 변 범위 m")
    ap.add_argument("--prey0", type=int, nargs=2, default=[8, 12], help="밀도 단계 첫 먹잇감 종마다 수 범위")
    ap.add_argument("--league-dir", default=None, help="상대 두뇌를 주기적으로 다시 읽을 폴더 (종_결정.npz)")
    ap.add_argument("--refresh-every", type=int, default=1_000_000)
    ap.add_argument("--env", default="normal", help="환경 바뀜 (r10/envs.py: normal · drought · winter · hunters)")
    a = ap.parse_args(argv)

    import torch
    from stable_baselines3 import PPO
    from stable_baselines3.common.callbacks import BaseCallback

    torch.set_num_threads(1)
    cards = S.load_all(a.cards)
    if a.only:
        cards = {k: v for k, v in cards.items() if k in set(a.only) | {a.species}}
    brains = {}
    for spec in a.brains:
        sid, _, path = spec.partition("=")
        brains[sid] = load_brain(path)
    if a.league_dir:
        for sid, f in latest_brains(a.league_dir, a.species, cards).items():
            if sid not in brains:
                try:
                    brains[sid] = load_brain(f)
                except ValueError as e:   # 계약이 다른 옛 두뇌
                    print(f"리그 건너뜀 {f}: {e}", flush=True)
    overrides = {"shape": "flat", "water": "none"} if a.flat else None
    curriculum = {"decisions": a.curriculum, "size0": a.size0, "prey0": a.prey0} if a.curriculum > 0 else None
    env = R10VecEnv(a.species, cards, n_worlds=a.worlds, learner_cap=a.learner_cap, brains=brains, seed=a.seed,
                    map_overrides=overrides, curriculum=curriculum, env=a.env)
    policy_cls = P.make_sb3_policy()
    if a.init:
        model = PPO.load(a.init, env=env, device="cpu", custom_objects={"policy_class": policy_cls, "learning_rate": a.lr})
    else:
        model = PPO(policy_cls, env, n_steps=a.n_steps, batch_size=a.batch_size, learning_rate=a.lr, gamma=a.gamma,
                    gae_lambda=0.95, ent_coef=0.01, clip_range=0.2, n_epochs=4, seed=a.seed, device="cpu", verbose=0,
                    policy_kwargs=dict(net_arch=dict(pi=list(C.NET["hidden"]), vf=list(C.NET["hidden"])), activation_fn=torch.nn.Tanh))
    out = Path(a.out)
    out.mkdir(parents=True, exist_ok=True)
    card = cards[a.species]
    meta_base = {"format": "r10-brain", "version": 1, "species": a.species, "io_hash": C.io_hash(), "card_sha": sha(card),
                 "trained_range": S.trained_range(card), "map_ranges_sha": sha(G.RANGES), "rules": dataclasses.asdict(W.Rules()),
                 "world_species": sorted(cards), "opponent_brains": sorted(brains), "league_dir": a.league_dir, "flat": a.flat, "git": git_sha(), "seed": a.seed,
                 "curriculum": curriculum, "prey_by_body": sorted(env.prey), "env": a.env}
    log = (out / f"{a.species}.log.jsonl").open("a", encoding="utf-8")
    t0 = time.time()
    n_start = int(model.num_timesteps)      # 이어 학습 시작 결정 수 (dps 는 이번 실행분만)

    def snapshot(tag):
        w = P.extract_sb3(model)
        stem = out / f"{a.species}_{tag}"
        model.save(str(stem) + ".zip")
        save_brain(Path(str(stem) + ".npz"), w, dict(meta_base, decisions=int(model.num_timesteps)))
        return stem

    class Cb(BaseCallback):
        def __init__(self):
            super().__init__()
            n0 = int(model.num_timesteps)           # 이어 학습이면 그 결정 수 다음 칸부터 (한꺼번에 여러 번 찍지 않게)
            self.next_snap = (n0 // a.snapshot_every + 1) * a.snapshot_every
            self.next_refresh = (n0 // a.refresh_every + 1) * a.refresh_every
            self.rets = []

        def _on_step(self):
            for info in self.locals.get("infos", []):
                if "episode" in info:
                    self.rets.append(info["episode"]["r"])
            if self.num_timesteps >= self.next_snap:
                self.next_snap += a.snapshot_every
                snapshot(self.num_timesteps)
            return (time.time() - t0) < a.wall_hours * 3600

        def _on_rollout_end(self):
            if a.league_dir and self.num_timesteps >= self.next_refresh:
                self.next_refresh += a.refresh_every
                got = []
                for sid, f in latest_brains(a.league_dir, a.species, cards).items():
                    try:
                        env.brains[sid] = load_brain(f)
                        got.append(f.stem)
                    except Exception as e:  # noqa: BLE001 — 옛 계약·깨진 파일은 건너뛰고 예전 상대를 그대로
                        print(f"리그 건너뜀 {f}: {e}", flush=True)
                log.write(json.dumps({"t": self.num_timesteps, "league": got}) + "\n")
            w = env.world
            row = {"t": self.num_timesteps, "wall_s": round(time.time() - t0, 1), "cur": round(env.progress(), 3),
                   "dps": round((self.num_timesteps - n_start) / max(time.time() - t0, 1e-6), 1),
                   "ep_ret": round(float(np.mean(self.rets[-200:])), 3) if self.rets else None,
                   "E": round(float(w.E[env.learner_slots][w.alive[env.learner_slots]].mean()), 3) if w.alive[env.learner_slots].any() else None,
                   "deaths": dict(__import__("collections").Counter(d[4] for d in w.events["deaths"]))}
            log.write(json.dumps(row) + "\n")
            log.flush()
            print(json.dumps(row), flush=True)

    model.learn(total_timesteps=a.decisions, callback=Cb(), reset_num_timesteps=a.init is None, progress_bar=False)
    stem = snapshot(model.num_timesteps)
    print(f"끝: {stem}.zip / .npz · {model.num_timesteps:,} 결정 · {time.time() - t0:.0f} s", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
