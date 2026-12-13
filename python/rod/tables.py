"""形の段ごとにモードを解いて追跡し、rodsim.Table を作る。"""
import os, sys, time
sys.path.insert(0, os.path.dirname(__file__))
import numpy as np
import rodfem as R
import rodsim as S

N_SOLVE = 48


def build(make_geo, amounts, strike, bowpt, pickup):
    """make_geo(amount) → geo。strike・bowpt・pickup: (位置の割合 0〜1, 局所軸の係数 (T, N, B))。
    方向は各段の局所軸で決める (棒を曲げると点の向きも一緒に回る)。"""
    steps = []
    geos = []
    secs = []
    for a in amounts:
        geo = make_geo(a)
        f, X, M, sec = R.modes(geo, N_SOLVE)
        steps.append((f, X, M))
        geos.append(geo)
        secs.append(sec)
    perm, sign, macs = S.track(steps)
    n_keep = perm.shape[1]
    F = np.zeros((len(amounts), n_keep))
    P = {k: np.zeros((len(amounts), n_keep)) for k in ("s", "b", "p")}
    for i, ((f, X, M), geo) in enumerate(zip(steps, geos)):
        Xs = X[:, perm[i]] * sign[i]
        F[i] = f[perm[i]]
        L = geo["s"][-1]
        for key, (pos, coeff) in zip(("s", "b", "p"), (strike, bowpt, pickup)):
            s = pos * L
            P[key][i] = R.point_value(geo, Xs, s, R.local_dir(geo, s, coeff))
    return S.Table(amounts, F, P["s"], P["b"], P["p"]), dict(macs=macs, minmac=macs[:, :20].min(), solve_ms=1000 * np.mean(secs), geos=geos)
