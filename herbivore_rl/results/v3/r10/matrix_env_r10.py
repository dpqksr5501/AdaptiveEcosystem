"""환경 두뇌 × 환경 표 — 환경마다 이어 학습해 고른 두뇌 묶음을 모든 환경에서 잰다 (12 주차 적응 시연 · 여러 환경).

    python -X utf8 results/v3/r10/matrix_env_r10.py [--envs drought winter ...] [--jobs 8]

- 두뇌 줄: 평소(pick21) + 환경마다 valid_<env>_k<K>.json 의 두뇌(그 환경 이어 학습 폴더에서 곡선으로 고른 시점, 학습 안 한 종은 pick21).
- 환경 칸: normal + 같은 환경들. 맵 60200~60231(곡선 고르기 맵 60000~60015 과 다름), 2,000 결정, 확률 뽑기 — valid_env_r10 과 같음.
- 이미 valid 가 잰 칸(출발 · 그 환경 두뇌 × 평소 · 그 환경)은 그 json 을 그대로 쓰고, 나머지만 ckpt/r10/env_matrix/ 에 잰다.
- 결과 ckpt/r10/env_matrix/matrix.json: cells[두뇌][환경] = 점수(16 종 평균 생존율 %) · 굶음 · 물림 · 산/처음.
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
ENVS = ["drought", "winter", "hunters", "deforest", "plenty", "peace"]


def chosen(env: str):
    """그 환경에서 고른 두뇌 (valid json · 가장 큰 k 가 아니라 그 폴더의 가장 새 valid json)."""
    run = ROOT / "ckpt/r10" / f"env_{env}"
    vs = sorted(run.glob(f"valid_{env}_k*.json"), key=lambda f: f.stat().st_mtime)
    if not vs:
        return None, None
    d = json.loads(vs[-1].read_text(encoding="utf-8"))
    return d, {s: str(run / n) for s, n in d["brains"].items()}


def summarize(f: Path) -> dict:
    d = json.loads(f.read_text(encoding="utf-8"))
    r = d["result"]
    return {"file": str(f.relative_to(ROOT)).replace("\\", "/"), "score": d["score"], "starved": sum(v["starved"] for v in r.values()),
            "bitten": sum(v["bitten"] for v in r.values()), "end": sum(v["end"] for v in r.values()),
            "start": sum(v["start"] for v in r.values()),
            "surv": {s: round(100 * v["end"] / max(1, v["start"]), 1) for s, v in r.items()}}


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--envs", nargs="*", default=ENVS)
    ap.add_argument("--seeds", type=int, nargs=2, default=[60200, 60232])
    ap.add_argument("--decisions", type=int, default=2000)
    ap.add_argument("--jobs", type=int, default=8)
    ap.add_argument("--out", default="ckpt/r10/env_matrix")
    a = ap.parse_args(argv)
    out = ROOT / a.out
    out.mkdir(parents=True, exist_ok=True)
    rows = {"normal": {}}
    ks = {}
    for e in a.envs:
        d, br = chosen(e)
        if br is None:
            print(f"{e}: valid json 없음 — 건너뜀")
            continue
        rows[e] = br
        ks[e] = d["k"]
    cols = ["normal"] + [e for e in a.envs if e in rows]
    cells, jobs = {}, []
    for b, br in rows.items():
        for e in cols:
            # valid 가 이미 잰 칸
            known = None
            if b == "normal":
                for src in [x for x in rows if x != "normal"]:
                    f = ROOT / "ckpt/r10" / f"env_{src}" / "valid" / f"start_{e}_s{a.seeds[0]}.json"
                    if f.exists():
                        known = f
                        break
            elif e in ("normal", b):
                f = ROOT / "ckpt/r10" / f"env_{b}" / "valid" / f"k{ks[b]}_{e}_s{a.seeds[0]}.json"
                known = f if f.exists() else None
            o = known or out / f"{b}_in_{e}_s{a.seeds[0]}.json"
            cells.setdefault(b, {})[e] = o
            if not o.exists():
                cmd = [sys.executable, "-X", "utf8", str(HERE / "eval_env_r10.py"), "--env", e, "--set", "pick", "--seeds", *map(str, a.seeds),
                       "--decisions", str(a.decisions), "--out", str(o)] + (["--brain", *[f"{s}={p}" for s, p in br.items()]] if br else [])
                jobs.append((b, e, o, cmd))
    print(f"잴 칸 {len(jobs)} 개 (이미 있음 {sum(len(v) for v in cells.values()) - len(jobs)})", flush=True)
    running = []
    while jobs or running:
        while jobs and len(running) < a.jobs:
            b, e, o, c = jobs.pop(0)
            running.append((b, e, subprocess.Popen(c, cwd=ROOT, stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT)))
        time.sleep(5)
        done = [(b, e) for b, e, p in running if p.poll() is not None]
        for b, e in done:
            print(f"{time.strftime('%H:%M')} {b} 두뇌 · {e} 환경 끝", flush=True)
        running = [(b, e, p) for b, e, p in running if p.poll() is None]
    table = {b: {e: summarize(f) for e, f in r.items() if f.exists()} for b, r in cells.items()}
    (out / "matrix.json").write_text(json.dumps({"seeds": a.seeds, "decisions": a.decisions, "k": ks, "brains": {b: {s: Path(p).name for s, p in br.items()} for b, br in rows.items()},
                                                 "cells": table}, ensure_ascii=False, indent=1), encoding="utf-8")
    print("두뇌 \\ 환경 " + " ".join(f"{e:>9s}" for e in cols))
    for b in rows:
        print(f"{b:10s} " + " ".join(f"{table[b][e]['score']:9.1f}" if e in table[b] else f"{'-':>9s}" for e in cols))
    return 0


if __name__ == "__main__":
    sys.exit(main())
