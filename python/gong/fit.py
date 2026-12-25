"""近似の非線形の強さ・滑らかさを、基準 (弱・中・強・最強) の帯域ごとの時間変化に合わせる"""
import sys, itertools
from concurrent.futures import ProcessPoolExecutor
import numpy as np
import plate_vk as R, plate_lite as Q, compare as C
S = {"soft": (1, 14), "mid": (5, 11), "strong": (20, 8), "ff": (45, 7)}

def ref(nm):
    return C.table(np.load(f"../out/gong/ref_{nm}.npz")["y"][:, :8 * R.SR])

def job(a):
    kw, refs = a
    e, tabs = [], {}
    for nm, r in refs.items():
        t = C.table(Q.run(Q.make(**kw), [(0.02, *S[nm])], 8)); tabs[nm] = t
        lo = r.max(0) - 55                       # その時刻のいちばん強い帯域から -55 dB より下は聞こえないとみなす
        e.append(np.maximum(t, lo) - np.maximum(r, lo))
    return np.sqrt(np.mean(np.square(e))), kw, tabs

if __name__ == "__main__":
    import os
    refs = {k: ref(k) for k in S if os.path.exists(f"../out/gong/ref_{k}.npz")}
    grid = [dict(scale=s, k0=k, order=o) for s, k, o in itertools.product([.05, .1, .2, .4, .8, 1.6], [6, 12, 25, 50], [1, 2, 3])]
    with ProcessPoolExecutor(8) as ex: res = sorted(ex.map(job, [(g, refs) for g in grid]), key=lambda x: x[0])
    for r in res[:10]: print(f"{r[0]:.1f} dB", r[1])
    for nm in refs: C.show(f"best {nm}", res[0][2][nm], refs[nm])
