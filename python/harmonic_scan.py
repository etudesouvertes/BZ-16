# 弓の倍音をモードにそろえられるかの下調べ (2026-12-15)
# 計算済みの表 (data/tables*, 各軸 11 段) で、Morph を 0〜1 に動かしたとき、弓で鳴らすモード (Low・Mid・High) の
# 2・3・4 倍にいちばん近いモードとのずれ (セント) を k ごとに出す。段の間は周波数を直線で補間して細かく見る
import json, os, sys
import numpy as np

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def load(folder):
    d = json.load(open(os.path.join(REPO, "data", folder, "tables.json"), encoding="utf-8"))
    S, M = d["n_steps"], d["n_modes"]
    out = {}
    for name in d["axes"]:
        raw = np.fromfile(os.path.join(REPO, "data", folder, name + ".bin"), dtype="<f4")
        out[name] = raw[:S * M].reshape(S, M)
    return np.array(d["k"]), out


def scan(folder, targets, label):
    ks, axes = load(folder)
    fine = np.linspace(0, 1, 201)
    print(f"== {label} ({folder}) targets {targets}")
    for name, F in axes.items():
        Fi = np.array([[np.interp(k, ks, F[:, m]) for m in range(F.shape[1])] for k in fine])
        for ti, t in enumerate(targets):
            for h in (2, 3, 4):
                want = h * Fi[:, t]
                others = np.delete(Fi, t, axis=1)
                c = 1200 * np.log2(others / want[:, None])
                j = np.abs(c).argmin(axis=1)
                best = c[np.arange(len(fine)), j]
                i = np.abs(best).argmin()
                hits = fine[np.abs(best) < 10]
                print(f"  {name:8s} {['Low','Mid','High'][ti]:4s} x{h}: 最も近い {best[i]:+6.1f} ct (k={fine[i]:.3f})"
                      + (f"  ±10ct 以内の k: {hits.min():.3f}〜{hits.max():.3f} ({len(hits)} 点)" if len(hits) else ""))


scan("tables", [1, 7, 11], "Plate Free edge")
scan("tables_clamped", [0, 3, 13], "Plate Clamped / Drum")
