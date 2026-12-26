"""置いた束を軽くする: 負荷 (1 スレッド、numba) と音の差、聴き比べ -> out/rebar4/"""
import sys, time
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path
import numpy as np
from scipy.io import wavfile
sys.path.insert(0, str(Path(__file__).parent))
import render_pile as rp
from bundle import simulate
OUT = Path(__file__).resolve().parents[2] / "out" / "rebar4"
SR = 44100
B = dict(**rp.THICK, **rp.LOOSE)
CASES = [("1_19rods_full", 19, dict(B)),
         ("2_19rods_7points", 19, dict(B, npt=7)),
         ("3_19rods_7points_10k", 19, dict(B, npt=7, fmax=10000.0)),
         ("4_19rods_7points_44k", 19, dict(B, npt=7, sr=44100)),
         ("5_12rods_7points", 12, dict(B, npt=7)),
         ("6_7rods_7points", 7, dict(B, npt=7))]
BANDS = [(60, 300), (300, 1000), (1000, 3000), (3000, 6000), (6000, 10000), (10000, 18000)]


def feats(o):
    h = o - o[0]; r = []
    for a, b in ((0, .1), (.1, .3), (.3, .8)):
        y = h[int(a * SR):int(b * SR)]; X = (abs(np.fft.rfft(y, axis=0)) ** 2).sum(1) / len(y) ** 2; f = np.fft.rfftfreq(len(y), 1 / SR)
        r.append([10 * np.log10(X[(f >= l) & (f < u)].sum() + 1e-30) for l, u in BANDS])
    return np.array(r)


def job(j):
    k, seed = j
    o, i = simulate(CASES[k][1], "ground", 0.0, 4.0, secs=2.5, seed=seed, **CASES[k][2])
    return feats(o), i["energy"].max() / i["E0"], i["modes"]


if __name__ == "__main__":
    if sys.argv[1:] == ["time"]:                           # ほかに何も動かさずに測る
        for name, n, kw in CASES:
            simulate(n, "ground", 0.0, 4.0, secs=0.01, **kw)
            t = []
            for secs in (0.5, 2.5):
                t0 = time.perf_counter(); simulate(n, "ground", 0.0, 4.0, secs=secs, **kw); t.append(time.perf_counter() - t0)
            print(f"{name:24} {100 * (t[1] - t[0]) / 2:.0f}% of one core")
        sys.exit()
    OUT.mkdir(parents=True, exist_ok=True)
    seeds = range(1, 5)
    with ProcessPoolExecutor(8) as ex:
        a = list(ex.map(job, [(k, s) for k in range(len(CASES)) for s in seeds]))
        res = list(ex.map(rp.one, [(n, k, kw, v) for n, k, kw in CASES for v in (0.5, 1.5, 4.0)]))
    f = np.array([x[0] for x in a]).reshape(len(CASES), 4, 3, len(BANDS))
    print("seed spread of case 1 (std dB)\n", f[0].std(0).round(1))
    for k, (name, *_) in enumerate(CASES):
        print(name, "modes", a[4 * k][2], "Emax/E0", max(x[1] for x in a[4 * k:4 * k + 4]).round(2))
        print((f[k].mean(0) - f[0].mean(0)).round(1))
        r = res[3 * k:3 * k + 3]; g = 0.6 * abs(r[2][0]).max() / abs(r[2][1]).max()
        x = np.vstack([np.zeros((SR // 5, 2))] + [p + g * q[:, None] for p, q, *_ in r])
        wavfile.write(OUT / f"{name}.wav", SR, (x / abs(x).max() * 0.7 * 32767).astype(np.int16))
