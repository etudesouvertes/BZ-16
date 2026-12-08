"""変形中も弓が狙ったモードを鳴らし続けるかを調べる (ステップ0の3の追加実験)。

条件: bowexp2.py の動作点 (343Hz: 弓圧1.1・弓速0.15, 1227Hz: 弓圧4・弓速0.17)、種まきあり、
弓速の PI 制御なし/あり。各条件で弓圧・弓速 ±30% と立ち上がり 0.1〜0.4 秒の36通り。
形: 平板のまま (k=0)、曲面のまま (k=1)、1〜3秒で平板→曲面に変形 (計4秒)。
成功: 最後の0.1秒で、狙ったモード (追跡済みの番号) がエネルギーの80%以上。
"""
import itertools
import time
import numpy as np
import reference as R

PERT = list(itertools.product([0.7, 1.0, 1.4], [0.7, 1.0, 1.4], [0.1, 0.2, 0.3, 0.4]))
POINTS = [(1, 1.1, 0.15), (7, 4.0, 0.17)]
DUR = 4.0


_SB = {}


def rate(tab, axis, kfun, T, Fb, vb, pi, key):
    if (axis, key) not in _SB:
        _SB[(axis, key)] = R.shape_blocks(tab, axis, kfun, int(DUR * R.SRS))
    ok = 0
    lost = set()
    for fk, vk, rp in PERT:
        _, _, E = R.run_case(tab, axis, kfun, DUR, Fb_level=Fb * fk, vb_level=vb * vk, ramp=rp,
                             target=T, seed_amp=0.05, pi=pi, sb=_SB[(axis, key)])
        i, frac, tot = R.classify(E)
        if tot > 1e-6 and i == T and frac > 0.8:
            ok += 1
        else:
            lost.add(i)
    return ok / len(PERT), sorted(lost)


def main():
    tab = R.Tables()
    t0 = time.time()
    for T, Fb, vb in POINTS:
        for pi in [False, True]:
            f0 = tab.freqs("dome", 0)[T]
            s0, _ = rate(tab, "dome", lambda t: 0.0, T, Fb, vb, pi, "k0")
            print(f"--- {f0:.0f}Hz Fb={Fb} vb={vb} PI={pi}: 平板のまま {s0*100:.0f}%")
            for axis in tab.meta["axes"]:
                f1 = tab.freqs(axis, 1)[T]
                s1, l1 = rate(tab, axis, lambda t: 1.0, T, Fb, vb, pi, "k1")
                sm, lm = rate(tab, axis, R.morph_k(1.0, 3.0), T, Fb, vb, pi, "morph")
                print(f"   {axis:7s} →{f1:6.0f}Hz  曲面のまま {s1*100:3.0f}%  変形中 {sm*100:3.0f}%"
                      f"  (外れたモード {lm})  {time.time()-t0:.0f}s")


if __name__ == "__main__":
    main()
