"""丸い板 (disc.py) の表を data/gong/disc.bin に書き出す。C++ (cpp/src/GongVoice.h) が読む。約 1 分。
半径 1 m・正規化 ∫φ² dS = 1 の値なので、半径 a では 値 ×1/a、傾き ×1/a²、周波数 ×1/a²。

形式 (little endian): "GNG1"、int32 M・P・R (モード・非線形の点・打点と収音点の数)、
float32 λ[M]、周波数[M] (Hz、半径 1 m)、面積[P]、値[M][R]、傾き[M][2P] (x, y の順に交互)"""
import os
import numpy as np
import plate_vk as R, plate_lite as Q, disc
DIR = os.path.join(os.path.dirname(__file__), "..", "..", "data", "gong")
STRIKE, PICKS = (0.30, 0.10), ((-.45, .35), (-.2, -.72), (.5, .3), (.62, -.45))   # L L R R
P, RING, RR = 24, Q.BEST["ring"], Q.BEST["rr"]


def points():
    r, th = 0.97 * np.sqrt((np.arange(P) + 0.5) / P), (np.arange(P) + 0.5) * 2.399963
    x, y = r * np.cos(th), r * np.sin(th)
    near = np.hypot(x - STRIKE[0], y - STRIKE[1]) > 2 * RR
    x, y, a0 = x[near], y[near], np.pi * (2 * RR) ** 2
    t = 2 * np.pi * (np.arange(RING) + 0.3) / RING
    area = np.concatenate([np.full(len(x), (np.pi - a0) / len(x)), np.full(RING, a0 / RING)])
    return np.append(x, STRIKE[0] + RR * np.cos(t)), np.append(y, STRIKE[1] + RR * np.sin(t)), area


def load():
    b = open(os.path.join(DIR, "disc.bin"), "rb").read()
    M, Np, Nr = np.frombuffer(b, np.int32, 3, 4)
    v = np.frombuffer(b, np.float32, -1, 16); o = [0]
    def take(*s):
        k = int(np.prod(s)); o[0] += k; return v[o[0] - k:o[0]].reshape(s).astype(float)
    return dict(l=take(M), f=take(M), area=take(Np), F=take(M, Nr), G=take(M, 2 * Np))


def pick(M, N, full):
    """plate_lite.thin と同じ区切り。区切りの中の番号は黄金比の列で決める (C++ と同じになるように)"""
    if M <= N: return np.arange(M), np.ones(M)
    e = np.unique(np.floor(np.geomspace(full, M, N - full + 1) + 0.5).astype(int))
    while len(e) - 1 < N - full:
        g = np.diff(e); i = np.argmax(g); e = np.sort(np.append(e, e[i] + g[i] // 2))
    g = np.diff(e)
    u = (np.arange(len(g)) * 0.6180339887498949) % 1.0
    return np.concatenate([np.arange(full), e[:-1] + (u * g).astype(int)]), np.concatenate([np.ones(full), np.sqrt(g)])


def voice(T, a, N=504, full=150, sr=R.SR, fmax=R.FMAX):
    """plate_lite.run に渡す表 (C++ の GongVoice::start と同じ)"""
    M = int(np.sum(T["f"] / a**2 <= min(fmax, 0.45 * sr)))
    i, w = pick(M, N, full)
    l = T["l"][i]
    s = w / np.sqrt(1 + (l / Q.BEST["k0"]) ** (2 * Q.BEST["order"])) / a**2
    F = T["F"][i] / a * w[:, None]
    return dict(f=T["f"][i] / a**2, w=w, X=(T["G"][i, 0::2] * s[:, None]).T, Y=(T["G"][i, 1::2] * s[:, None]).T,
                K=Q.BEST["scale"] * R.E * R.H / 8 * T["area"] * a * a, sr=sr,
                ps=F[:, 0] * np.exp(-0.5 * (l * R.PATCH) ** 2 / a), pp=F[:, 1:].T)


if __name__ == "__main__":
    LMAX = 190.0                                 # 直径 2.8 m (C1) で 11 kHz まで
    rng, n, l, p, f = np.random.default_rng(1), [], [], [], []
    for a, b in disc.roots(LMAX):
        f0, ph = R.KAPPA * b * b / (2 * np.pi), rng.uniform(0, 2 * np.pi)
        e = disc.SPLIT * rng.uniform(0.3, 1.0) if a else 0.0
        for q, s in (((0.0, 0),) if a == 0 else ((ph, -1), (ph + np.pi / 2, 1))):
            n.append(a); l.append(b); p.append(q); f.append(f0 * (1 + s * e))
    o = np.argsort(f, kind="stable")
    n, l, p, f = (np.array(v)[o] for v in (n, l, p, f))
    x, y, area = points()
    W, X, Y = disc.shapes(n, l, p, np.append(x, [STRIKE[0]] + [q[0] for q in PICKS]), np.append(y, [STRIKE[1]] + [q[1] for q in PICKS]), 1.0)
    k = len(x)
    G = np.empty((len(n), 2 * k)); G[:, 0::2], G[:, 1::2] = X[:k].T, Y[:k].T
    os.makedirs(DIR, exist_ok=True)
    with open(os.path.join(DIR, "disc.bin"), "wb") as h:
        h.write(b"GNG1" + np.array([len(n), k, 1 + len(PICKS)], np.int32).tobytes())
        for v in (l, f, area, W[k:].T, G): h.write(np.ascontiguousarray(v, np.float32).tobytes())
    print("modes", len(n), "points", k, "fmax at 1 m", f[-1].round(), "finite", np.isfinite(G).all() and np.isfinite(W).all(), "max", np.abs(W).max().round(2))
