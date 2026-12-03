"""환경 이어 학습 곡선 — 이어 학습 폴더의 시점(1M 결정마다)을 같은 점검 맵 · 같은 환경에서 잰다 (12 주차 적응 시연).

    python -X utf8 results/v3/r10/curve_env_r10.py --run ckpt/r10/env_drought --env drought [--jobs 4]

- 시점 k = 학습 종마다 '출발(pick21) + k × 1M' 이하 가운데 가장 새 npz. k = 0 은 출발 두뇌(바꾸기 전). 학습 안 한 종은 늘 pick21.
- 점검 맵 60000~60015, 2,000 결정(약 2.2 일), 확률 뽑기. 결과 <run>/curve/k<k>_<env>.json · <run>/curve.json(표).
- 이미 있는 json 은 그때 고른 두뇌가 지금과 같을 때만 다시 쓴다(늦게 시작한 종의 새 시점이 생기면 다시 잰다).
"""

from __future__ import annotations

import argparse
import json
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]


def starts(pick: Path) -> dict:
    out = {}
    for f in pick.glob("*.npz"):
        s, _, n = f.stem.rpartition("_")
        if n.isdigit():
            out[s] = int(n)
    return out


def fresh(o: Path, picks: dict) -> bool:
    """이미 잰 json 이 지금 고른 두뇌와 같을 때만 다시 쓰기 (늦게 시작한 종은 나중 시점이 생긴다)."""
    if not o.exists():
        return False
    had = json.loads(o.read_text(encoding="utf-8")).get("brains", {})
    return all(Path(had.get(s, "")).name == Path(p).name for s, p in picks.items())


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--run", required=True)
    ap.add_argument("--env", required=True)
    ap.add_argument("--pick", default="ckpt/r10/pick21")
    ap.add_argument("--seeds", type=int, nargs=2, default=[60000, 60016])
    ap.add_argument("--decisions", type=int, default=2000)
    ap.add_argument("--jobs", type=int, default=4)
    ap.add_argument("--max-k", type=int, default=40)
    a = ap.parse_args(argv)
    run, pick = ROOT / a.run, ROOT / a.pick
    st = starts(pick)
    learned = sorted({f.stem.rpartition("_")[0] for f in run.glob("*.npz")})
    out_dir = run / "curve"
    out_dir.mkdir(exist_ok=True)
    jobs = []
    for k in range(0, a.max_k + 1):
        picks = {}
        for s in learned:
            want = st[s] + k * 1_000_000
            got = sorted((int(f.stem.rpartition("_")[2]), f) for f in run.glob(f"{s}_*.npz") if f.stem.rpartition("_")[2].isdigit())
            got = [g for g in got if g[0] <= want]
            if k > 0 and got:
                picks[s] = str(got[-1][1])
        if k > 0 and (not picks or all(int(Path(p).stem.rpartition("_")[2]) < st[s] + k * 1_000_000 for s, p in picks.items())):
            break   # 이 시점까지 어느 종도 아직 안 감
        o = out_dir / f"k{k}_{a.env}.json"
        cmd = [sys.executable, "-X", "utf8", str(HERE / "eval_env_r10.py"), "--env", a.env, "--set", "pick", "--seeds", *map(str, a.seeds),
               "--decisions", str(a.decisions), "--out", str(o)] + (["--brain", *[f"{s}={p}" for s, p in picks.items()]] if picks else [])
        jobs.append((k, o, cmd, picks))
    running = []
    todo = [j for j in jobs if not fresh(j[1], j[3])]
    while todo or running:
        while todo and len(running) < a.jobs:
            k, o, c, _ = todo.pop(0)
            running.append((k, o, subprocess.Popen(c, cwd=ROOT, stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT)))
        time.sleep(5)
        running = [(k, o, p) for k, o, p in running if p.poll() is None]
    table = {}
    for k, o, _, _ in jobs:
        if o.exists():
            d = json.loads(o.read_text(encoding="utf-8"))
            r = d["result"]
            table[k] = {"score": d["score"], "starved": sum(v["starved"] for v in r.values()), "bitten": sum(v["bitten"] for v in r.values()),
                        "surv": {s: round(100 * v["end"] / max(1, v["start"]), 1) for s, v in r.items()},
                        "brains": {s: Path(p).name for s, p in d["brains"].items() if a.run.replace("/", "\\") in p or a.run in p}}
            print(f"k{k:2d} 점수 {d['score']:5.1f} · 굶음 {table[k]['starved']:3d} · 물림 {table[k]['bitten']:3d}")
    (run / f"curve_{a.env}.json").write_text(json.dumps(table, ensure_ascii=False, indent=1), encoding="utf-8")
    return 0


if __name__ == "__main__":
    sys.exit(main())
