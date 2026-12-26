"""C++ の束 (bundlecheck) と Python の照合 -> out/rebar_cpp/"""
import subprocess, sys
from concurrent.futures import ThreadPoolExecutor, ProcessPoolExecutor
import numpy as np
from light import B, feats, SR
from bundle import simulate
from pathlib import Path
ROOT = Path(__file__).resolve().parents[2]
OUT, EXE = ROOT / "out" / "rebar_cpp", ROOT / "build" / "tools" / "Release" / "bundlecheck.exe"


def one(j):
    seed, sr = j
    f = OUT / f"b{seed}_{sr}.bin"
    o, i = simulate(19, "ground", 0.0, 4.0, secs=1.0, seed=seed, **dict(B, npt=7, sr=sr, dump=str(f)))
    t = subprocess.run([str(EXE), str(f), str(f.with_suffix(".f32")), str(sr), "1", "4"], capture_output=True, text=True, check=True).stdout
    c = np.fromfile(f.with_suffix(".f32"), np.float32).reshape(-1, 3)
    n = min(len(o), len(c)); e = [np.abs(o[:k] - c[:k, :2]).max() / np.abs(o[:k]).max() for k in (44, 88, 220, 441)]
    return e, feats(c[:, :2]) - feats(o), t.strip(), abs(i["ground"][:88] - c[:88, 2]).max() / i["ground"][:88].max(), np.isfinite(c).all()


if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    jobs = [(s, sr) for sr in (44100, 88200) for s in range(1, 9)]
    with ProcessPoolExecutor(8) as ex: res = list(ex.map(one, jobs))
    for k, sr in enumerate((44100, 88200)):
        r = res[8 * k:8 * k + 8]
        print(sr, "relative difference at 1/2/5/10 ms, per seed; ground 2 ms; finite")
        for x in r: print("  ", " ".join(f"{e:.1e}" for e in x[0]), f"{x[3]:.1e}", x[4], x[2])
        d = np.array([x[1] for x in r]); print(" band level difference, mean\n", d.mean(0).round(1), "\n std\n", d.std(0).round(1))
