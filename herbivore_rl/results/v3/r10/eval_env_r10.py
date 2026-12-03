"""R10 환경 바뀜 점검 — 같은 점검 맵에 환경(r10/envs.py)을 덧씌우고 두뇌 묶음을 잰다 (12 주차 적응 시연).

    python -X utf8 results/v3/r10/eval_env_r10.py --env drought --set pick --seeds 60000 60008 --out x.json
    --set: rule(모두 규칙 두뇌) · base(이어 학습 전 stage3) · pick(고른 21h) · 폴더 경로(종_결정.npz 가운데 가장 새 것)
    --brain 종=npz 로 몇 종만 바꿔 끼울 수 있다(나머지는 --set).

- 점검 시드(60000~60999)만. 되살리기 없음(train=False). 결과 json 꼴은 eval_r10.py 와 같다(+ env).
"""

from __future__ import annotations

import argparse
import json
import os
import sys
from collections import Counter, defaultdict
from pathlib import Path

for _v in ("OMP_NUM_THREADS", "MKL_NUM_THREADS", "OPENBLAS_NUM_THREADS"):
    os.environ.setdefault(_v, "1")
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(HERE))

import numpy as np  # noqa: E402

from r10 import contract as C  # noqa: E402
from r10 import envs as E  # noqa: E402
from r10 import mapgen as G  # noqa: E402
from r10 import policy as P  # noqa: E402
from r10 import rule_brain as RB  # noqa: E402
from r10 import senses as O  # noqa: E402
from r10 import species as S  # noqa: E402
from r10 import world as W  # noqa: E402
from run_stage_r10 import latest_npz  # noqa: E402


def brain_set(name: str, ids) -> dict:
    if name == "rule":
        return {}
    if name == "pick":
        pk = json.loads((ROOT / "ckpt/r10/cont1/pick.json").read_text(encoding="utf-8"))
        sl = next(x for x in pk["slices"] if x["label"] == pk["chosen"])
        return {s: sl["picks"][s] for s in ids if s in sl["picks"]}
    folder = ROOT / ("ckpt/r10/stage3" if name == "base" else name)
    out = {}
    for s in ids:
        p = latest_npz(folder, s)
        if p:
            out[s] = str(p)
    return out


def run(cards, brains, seeds, decisions, n_each, env, world_seed, sample=True) -> dict:
    ids = [s for s in sorted(cards) if E.count_mult(cards[s], env) > 0]   # 사냥꾼 사라짐(peace) 은 그 종을 빼고 잰다
    maps = [E.apply_map(G.make_map(s, "check"), env) for s in seeds]
    ents = [(cards[s], n_each * E.count_mult(cards[s], env), n_each * E.count_mult(cards[s], env)) for s in ids]
    slots = sum(e[2] for e in ents)
    ros = [W.Roster(list(ents)) for _ in maps]
    w = W.World(maps, ros, slots=slots, seed=world_seed, train=False)
    E.apply_world(w, env)
    o = O.observe(w)
    rng = np.random.default_rng(world_seed + 1)
    alive_dec, eat_dec, e_sum = Counter(), Counter(), defaultdict(float)
    acts = defaultdict(Counter)   # 종마다 행동 갈래 (먹기 · 걷기 · 뛰기 · 숨기 · 살피기 · 위아래 · 덮치기)
    start = Counter(ids[w.sp[i]] for i in np.nonzero(w.alive)[0])
    for _ in range(decisions):
        a = np.full(w.N, C.A_WATCH, np.int64)
        for si, sid in enumerate(ids):
            idx = np.nonzero(w.alive & (w.sp == si))[0]
            if len(idx) == 0:
                continue
            wts = brains.get(sid)
            a[idx] = (P.sample_np(wts, o[idx], rng) if sample else P.act_np(wts, o[idx])) if wts is not None else RB.decide(o[idx])
            alive_dec[sid] += len(idx)
            ai = a[idx]
            acts[sid].update({"eat": int((ai == C.A_EAT).sum()), "walk": int(((ai >= 1) & (ai <= 8)).sum()), "run": int(((ai >= 9) & (ai <= 16)).sum()),
                              "hide": int((ai == 17).sum()), "watch": int((ai == 18).sum()), "updown": int(((ai >= 19) & (ai <= 21)).sum()),
                              "burst": int((ai == 22).sum())})
            eat_dec[sid] += int((a[idx] == C.A_EAT).sum())
            e_sum[sid] += float(w.E[idx].sum())
        w.step(a)
        o = O.observe(w)
    deaths = defaultdict(Counter)
    for d in w.events["deaths"]:
        deaths[ids[d[3]]][d[4]] += 1
    out = {}
    for sid in ids:
        n = max(alive_dec[sid], 1)
        out[sid] = {"start": start[sid], "end": int((w.alive & (w.sp == ids.index(sid))).sum()), "animal_decisions": alive_dec[sid],
                    "bitten": deaths[sid]["bitten"], "starved": deaths[sid]["starved"], "water": deaths[sid]["out_of_water"],
                    "mean_E": round(e_sum[sid] / n, 3), "eat_share": round(eat_dec[sid] / n, 3),
                    "acts": {k: round(v / n, 4) for k, v in acts[sid].items()}}
    return out


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--env", default="normal", choices=E.ENVS)
    ap.add_argument("--set", default="pick")
    ap.add_argument("--brain", nargs="*", default=[], help="종=npz (몇 종만 바꿔 끼움)")
    ap.add_argument("--learned", default=None, help="이 폴더에 npz 가 있는 종은 가장 새 두뇌로 (환경 이어 학습 폴더)")
    ap.add_argument("--upto", type=int, default=None, help="--learned 에서 이 결정 수 이하 가운데 가장 새 것")
    ap.add_argument("--seeds", type=int, nargs=2, default=[60000, 60008])
    ap.add_argument("--decisions", type=int, default=1350)
    ap.add_argument("--n-each", type=int, default=6)
    ap.add_argument("--world-seed", type=int, default=7)
    ap.add_argument("--out", required=True)
    a = ap.parse_args(argv)
    cards = S.load_all(str(S.SPECIES_DIR))
    paths = brain_set(a.set, sorted(cards))
    if a.learned:
        for s in sorted(cards):
            got = sorted((int(f.stem.rpartition("_")[2]), f) for f in Path(a.learned).glob(f"{s}_*.npz") if f.stem.rpartition("_")[2].isdigit())
            if a.upto is not None:
                got = [g for g in got if g[0] <= a.upto]
            if got:
                paths[s] = str(got[-1][1])
    for spec in a.brain:
        sid, _, p = spec.partition("=")
        paths[sid] = p
    brains = {s: P.load_brain(p) for s, p in paths.items()}
    res = run(cards, brains, list(range(*a.seeds)), a.decisions, a.n_each, a.env, a.world_seed)
    surv = {s: r["end"] / r["start"] if r["start"] else 0.0 for s, r in res.items()}
    score = 100 * sum(min(v, 1.0) for v in surv.values()) / len(surv)
    Path(a.out).write_text(json.dumps({"args": vars(a), "env": a.env, "brains": paths, "score": round(score, 2), "result": res},
                                      ensure_ascii=False, indent=1), encoding="utf-8")
    print(f"{a.env} {a.set} 점수 {score:.1f} · " + " ".join(f"{s}:{100 * v:.0f}" for s, v in surv.items()))
    return 0


if __name__ == "__main__":
    sys.exit(main())
