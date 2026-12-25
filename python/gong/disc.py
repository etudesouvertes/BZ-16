"""丸い板 (縁は自由) のモード。ベッセル関数で厳密。実物の銅鑼に近い形で、大きさ (半径) を変えられる。
同じ高さの対 (向きだけ違う 2 つ) は、槌目のむらの代わりに SPLIT だけ高さをずらす (うなりが出る)。"""
import numpy as np
from scipy.special import jv, jvp, ive, ivp, iv
from functools import lru_cache
import plate_vk as R
NU, SPLIT = R.NU, 0.003


def _J(n, l):
    J, D = jv(n, l), jvp(n, l)
    return l**2 * J + (1 - NU) * (l * D - n * n * J), l**3 * D + (1 - NU) * n * n * (l * D - J)


def _I(n, l):  # exp(-l) を掛けた値
    I, D = ive(n, l), 0.5 * (ive(n - 1, l) + ive(n + 1, l))
    return l**2 * I - (1 - NU) * (l * D - n * n * I), l**3 * D - (1 - NU) * n * n * (l * D - I)


@lru_cache(None)
def roots(lmax=134.0):
    """(n, λ) を λ の順に。角周波数 = κ (λ / 半径)²"""
    out = []
    for n in range(int(lmax) + 2):
        l = np.arange(max(0.5, 0.7 * n), lmax + 0.05, 0.05)
        def g(l):
            a, b = _J(n, l); c, d = _I(n, l)
            s = np.hypot(c, d)
            return a * d / s - b * c / s if s.ndim == 0 else (a * d - b * c) / np.maximum(s, 1e-300)
        v = g(l)
        i = np.where((v[:-1] * v[1:] < 0) & np.isfinite(v[:-1] * v[1:]))[0]
        lo, hi, vl = l[i], l[i + 1], v[i]
        for _ in range(40):
            m = 0.5 * (lo + hi); vm = g(m); s = vm * vl > 0
            lo, hi = np.where(s, m, lo), np.where(s, hi, m)
        out += [(n, x) for x in 0.5 * (lo + hi)]
    out.sort(key=lambda x: x[1])
    return out


def shapes(n, l, ang, px, py, a, grad=True):
    """点 (半径 a の板の上の座標 px, py) での値と傾き。∫φ² dS = 1 に正規化。[点][モード]"""
    r, th = np.hypot(px, py) / a, np.arctan2(py, px)
    gr, gw = np.polynomial.legendre.leggauss(600)
    gr, gw = 0.5 * (gr + 1), 0.5 * gw
    F, X, Y = (np.zeros((len(r), len(n))) for _ in range(3))
    for i in range(len(n)):
        N, L, p = n[i], l[i], ang[i]
        C = _J(N, L)[0] / _I(N, L)[0]            # I の項の係数 (exp(-λ) を掛けた値に対して)
        w = lambda x: jv(N, L * x) + C * ive(N, L * x) * np.exp(L * (x - 1))
        d = lambda x: L * (jvp(N, L * x) + C * 0.5 * (ive(N - 1, L * x) + ive(N + 1, L * x)) * np.exp(L * (x - 1)))
        c = 1 / np.sqrt(np.sum(gw * gr * w(gr) ** 2) * a * a * np.pi * (2 if N == 0 else 1))
        ct, st = np.cos(N * th - p), np.sin(N * th - p)
        W, Dr, Dt = c * w(r), c * d(r) / a, c * w(r) / np.maximum(r * a, 1e-6)
        F[:, i] = W * ct
        fr, ft = Dr * ct, -N * Dt * st
        X[:, i], Y[:, i] = fr * np.cos(th) - ft * np.sin(th), fr * np.sin(th) + ft * np.cos(th)
    return F, X, Y


def all_modes(a, fmax, rng):
    """半径 a の板の fmax までの (n, λ, 向き, 周波数)"""
    lmax = min(134.0, a * np.sqrt(2 * np.pi * fmax / R.KAPPA))
    o = []
    for n, l in roots():
        if l > lmax: break
        f, p = R.KAPPA * (l / a) ** 2 / (2 * np.pi), rng.uniform(0, 2 * np.pi)
        if n == 0: o.append((n, l, 0.0, f))
        else:
            e = SPLIT * rng.uniform(0.3, 1.0)
            o += [(n, l, p, f * (1 - e)), (n, l, p + np.pi / 2, f * (1 + e))]
    n, l, p, f = map(np.array, zip(*sorted(o, key=lambda x: x[3])))
    return n, l, p, f


if __name__ == "__main__":
    print("lam^2:", [(n, round(l * l, 3)) for n, l in roots()[:8]], "(Leissa nu .33: 5.253 9.084 12.23 20.52 21.6)", len(roots()))
