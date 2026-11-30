"""환경 이어 학습 확인 — 고른 시점을 '고를 때 안 쓴' 점검 맵에서 출발 두뇌(pick21)와 견준다 (12 주차 적응 시연).

    python -X utf8 results/v3/r10/valid_env_r10.py --run ckpt/r10/env_drought --env drought --k 4 [--jobs 4]

- 시점 k 는 curve_env_r10.py 와 같다(학습 종마다 '출발 + k × 1M' 이하 가운데 가장 새 npz). --k last 는 가장 새 것(다시 돌리려면 valid/klast_* 를 지운다).
- 네 번 잰다: (출발 · k) × (평소 · --env). 점검 맵 60200~60231(곡선은 60000~60015 로 골랐다), 2,000 결정.
- 결과 <run>/valid/<이름>_<환경>.json · <run>/valid_<env>_k<k>.json(요약). 이미 있는 json 은 다시 돌리지 않는다.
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
sys.path.insert(0, str(HERE))
from curve_env_r10 import starts  # noqa: E402


def pick_k(run: Path, st: dict, k: str) -> dict:
    out = {}
    for s in sorted({f.stem.rpartition("_")[0] for f in run.glob("*.npz")}):
        got = sorted((int(f.stem.rpartition("_")[2]), f) for f in run.glob(f"{s}_*.npz") if f.stem.rpartition("_")[2].isdigit())
        if k != "last":
            got = [g for g in got if g[0] <= st[s] + int(k) * 1_000_000]
        if got:
            out[s] = str(got[-1][1])
    return out


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--run", required=True)
    ap.add_argument("--env", required=True)
    ap.add_argument("--k", required=True)
    ap.add_argument("--pick", default="ckpt/r10/pick21")
    ap.add_argument("--seeds", type=int, nargs=2, default=[60200, 60232])
    ap.add_argument("--decisions", type=int, default=2000)
    ap.add_argument("--jobs", type=int, default=4)
    a = ap.parse_args(argv)
    run = ROOT / a.run
    picks = pick_k(run, starts(ROOT / a.pick), a.k)
    tag = f"k{a.k}"
    out_dir = run / "valid"
    out_dir.mkdir(exist_ok=True)
    jobs = []
    for name, brains in (("start", {}), (tag, picks)):
        for env in ("normal", a.env):
            o = out_dir / f"{name}_{env}_s{a.seeds[0]}.json"
            cmd = [sys.executable, "-X", "utf8", str(HERE / "eval_env_r10.py"), "--env", env, "--set", "pick", "--seeds", *map(str, a.seeds),
                   "--decisions", str(a.decisions), "--out", str(o)] + (["--brain", *[f"{s}={p}" for s, p in brains.items()]] if brains else [])
            jobs.append((name, env, o, cmd))
    todo = [j for j in jobs if not j[2].exists()]
    running = []
    while todo or running:
        while todo and len(running) < a.jobs:
            n, e, o, c = todo.pop(0)
            running.append((o, subprocess.Popen(c, cwd=ROOT, stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT)))
        time.sleep(5)
        running = [(o, p) for o, p in running if p.poll() is None]
    summ = {"k": a.k, "seeds": a.seeds, "decisions": a.decisions, "brains": {s: Path(p).name for s, p in picks.items()}, "table": {}}
    for n, e, o, _ in jobs:
        d = json.loads(o.read_text(encoding="utf-8"))
        r = d["result"]
        summ["table"][f"{'start' if n == 'start' else 'tuned'}|{e}"] = {
            "file": str(o.relative_to(ROOT)).replace("\\", "/"), "score": d["score"],
            "starved": sum(v["starved"] for v in r.values()), "bitten": sum(v["bitten"] for v in r.values()),
            "end": sum(v["end"] for v in r.values()), "start": sum(v["start"] for v in r.values())}
        t = summ["table"][f"{'start' if n == 'start' else 'tuned'}|{e}"]
        print(f"{'출발' if n == 'start' else n:6s} {e:8s} 점수 {t['score']:5.1f} · 굶음 {t['starved']:4d} · 물림 {t['bitten']:4d} · 산 {t['end']}/{t['start']}")
    (run / f"valid_{a.env}_k{a.k}.json").write_text(json.dumps(summ, ensure_ascii=False, indent=1), encoding="utf-8")
    return 0


if __name__ == "__main__":
    sys.exit(main())
