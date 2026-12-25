"""ゴングの軽い近似 (実時間で動かす候補)。plate_vk.py と同じ板・同じ叩き方。

- モードは低い方を全部、高い方は間引いて N 個 (残したモードは、間引いた分だけ重くする)。
- 非線形は板の上の P 点だけで計算する: 傾きの 4 乗のエネルギー (その場の伸びによる硬さ)。
  全部のモードが P 点を通してつながり、強く叩くほどエネルギーが高い音へ移る。計算量は 1 サンプルあたり 約 4·P·N 回の積和。
- 時間の進め方は基準と同じ (線形は厳密、非線形は SAV)。
"""
import numpy as np
from numba import njit
import plate_vk as R


BEST = dict(scale=0.3, k0=18, order=1.5, ring=4, rr=0.18)   # fit.py で基準に合わせた値 (半径 1 m)


def thin(M, N, full, rng):
    """周波数順の M 個から N 個を残す番号と重み。低い full 個は全部、上は番号の対数で等間隔"""
    if N >= M:
        return np.arange(M), np.ones(M)
    e = np.unique(np.round(np.geomspace(full, M, N - full + 1)).astype(int))
    while len(e) - 1 < N - full:                 # 丸めで重なった分を詰める
        gaps = np.diff(e); i = np.argmax(gaps); e = np.sort(np.append(e, e[i] + gaps[i] // 2))
    idx = [rng.integers(a, b) for a, b in zip(e[:-1], e[1:])]
    return np.concatenate([np.arange(full), idx]).astype(int), np.concatenate([np.ones(full), np.sqrt(np.diff(e))])


def make_disc(a=1.0, N=500, full=150, P=24, seed=1, strike=(0.30, 0.10), picks=((-.45, .35), (-.2, -.72), (.5, .3), (.62, -.45)),
              scale=0.3, k0=18, order=1.5, ring=4, rr=0.18, sr=R.SR):
    """丸い板 (半径 a m、縁は自由)。strike・picks は半径に対する比。大きさを変えても無次元では同じ板なので、k0・rr は半径に合わせる"""
    import disc
    rng = np.random.default_rng(seed)
    n, l, p, f = disc.all_modes(a, min(R.FMAX, 0.45 * sr), rng)
    keep, w = thin(len(f), N, full, rng)
    n, l, p, f = n[keep], l[keep], p[keep], f[keep]
    g = np.arange(P) + rng.uniform()             # 黄金角で均等に散らす
    r_, th = 0.97 * np.sqrt((np.arange(P) + 0.5) / P), g * 2.399963
    px, py = r_ * np.cos(th), r_ * np.sin(th)
    near = np.hypot(px - strike[0], py - strike[1]) > 2 * rr
    px, py, a0 = px[near], py[near], np.pi * (2 * rr) ** 2
    t = 2 * np.pi * (np.arange(ring) + 0.3) / ring
    area = np.concatenate([np.full(len(px), (np.pi - a0) / len(px)), np.full(ring, a0 / ring)]) * a * a
    px, py = np.append(px, strike[0] + rr * np.cos(t)), np.append(py, strike[1] + rr * np.sin(t))
    _, X, Y = disc.shapes(n, l, p, px * a, py * a, a)
    k = l / a
    s = w / np.sqrt(1 + (k * a / k0) ** (2 * order))
    F = disc.shapes(n, l, p, np.array([strike[0]] + [q[0] for q in picks]) * a, np.array([strike[1]] + [q[1] for q in picks]) * a, a)[0]
    ps = F[0] * w * np.exp(-0.5 * (k * R.PATCH * np.sqrt(a)) ** 2)
    return dict(f=f, w=w, X=X * s, Y=Y * s, K=scale * R.E * R.H / 8 * area, sr=sr, ps=ps, pp=F[1:] * w)


def pick_modes(N, full, rng):
    m, n, k2, f, ok = R.modes()
    m, n, k2, f = m[ok], n[ok], k2[ok], f[ok]
    o = np.argsort(f)
    m, n, k2, f = m[o], n[o], k2[o], f[o]
    keep, w = thin(len(f), N, full, rng)
    return m[keep], n[keep], k2[keep], f[keep], w


@njit(fastmath=True, cache=True)
def sim(a1, a2, dg, fs, F, X, Y, pp, K, relax):  # K: 点ごとの強さ
    N, P, nt = len(a1), X.shape[0], len(F)
    # 位置 q と 1 サンプルの差 d を持つ (q と前の q を持つと、単精度の丸めが高い音の雑音になる)
    q, d, d2, g = np.zeros(N, np.float32), np.zeros(N, np.float32), np.zeros(N, np.float32), np.zeros(N, np.float32)
    out = np.zeros((pp.shape[0], nt), np.float32)
    psi = 0.0
    for t in range(nt):
        g[:] = 0
        V = 0.0
        if K[0] > 0:
            for p in range(P):
                sx = np.float32(0); sy = np.float32(0)
                xp, yp = X[p], Y[p]
                for i in range(N):
                    sx += xp[i] * q[i]; sy += yp[i] * q[i]
                s2 = sx * sx + sy * sy
                V += K[p] * s2 * s2
                cx, cy = np.float32(4 * K[p] * s2 * sx), np.float32(4 * K[p] * s2 * sy)
                for i in range(N):
                    g[i] += cx * xp[i] + cy * yp[i]
        r = np.sqrt(2 * V + 1e-12)
        ir = np.float32(1 / r)
        psi += relax * (r - psi)
        Gm = np.float32(0); gu = np.float32(0); gb = np.float32(0)
        Ft = np.float32(F[t])
        for i in range(N):
            g[i] *= ir
            d2[i] = a2[i] * d[i] - a1[i] * q[i] + fs[i] * Ft
            Gm += g[i] * g[i] * dg[i]; gu += g[i] * d[i]; gb += g[i] * d2[i]
        # s = g・(次の q − 前の q) = g・(d2 + d)
        s = (gb + gu - Gm * psi) / (1 + Gm / 4)
        pn = psi + 0.5 * s
        h = np.float32(0.5 * (pn + psi))
        psi = pn
        for i in range(N):
            d2[i] -= dg[i] * g[i] * h
        for j in range(pp.shape[0]):
            a = np.float32(0)
            for i in range(N):
                a += pp[j, i] * (d2[i] - d[i])
            out[j, t] = a
        for i in range(N):
            d[i] = d2[i]
            q[i] += d2[i]
    return out


def make(N=500, full=150, P=24, seed=1, scale=1.0, k0=1e9, order=2.0, ring=0, rr=0.12, sr=R.SR):
    """モードと点の表を作る。scale: 非線形の強さの倍率、
    k0・order: 点の力を滑らかにする (波数 k0 より上を (k/k0)^-order で弱める)。どちらも基準に合わせる"""
    rng = np.random.default_rng(seed)
    m, n, k2, f, w = pick_modes(N, full, rng)
    px, py = rng.uniform(0.04, 0.96, P) * R.A, rng.uniform(0.04, 0.96, P) * R.B
    area = np.full(P, R.A * R.B / P)
    if ring:                                     # 叩く場所の周りの点 (へこみの傾きを見て、叩いた瞬間の硬さを出す)
        near = np.hypot(px - R.STRIKE[0], py - R.STRIKE[1]) > 2 * rr
        px, py = px[near], py[near]
        a0 = np.pi * (2 * rr) ** 2
        th = 2 * np.pi * (np.arange(ring) + 0.3) / ring
        area = np.concatenate([np.full(len(px), (R.A * R.B - a0) / len(px)), np.full(ring, a0 / ring)])
        px, py = np.append(px, R.STRIKE[0] + rr * np.cos(th)), np.append(py, R.STRIKE[1] + rr * np.sin(th))
    c = 2 / np.sqrt(R.A * R.B)
    kx, ky = m * np.pi / R.A, n * np.pi / R.B
    X = c * kx * np.cos(np.outer(px, kx)) * np.sin(np.outer(py, ky)) * w
    Y = c * ky * np.sin(np.outer(px, kx)) * np.cos(np.outer(py, ky)) * w
    s = 1 / np.sqrt(1 + (np.sqrt(k2) / k0) ** (2 * order))
    X, Y = X * s, Y * s
    return dict(m=m, n=n, k2=k2, f=f, w=w, X=X, Y=Y, K=scale * R.E * R.H / 8 * area, sr=sr)


def run(T, strikes, sec, linear=False, relax=0.002):
    f, w, sr = T["f"], T["w"], T["sr"]
    dt = 1 / sr
    w0, sg = 2 * np.pi * f, R.sigma(f)
    a2 = np.exp(-2 * sg * dt)
    e = np.exp(-sg * dt)
    a1 = (1 - e) ** 2 + 4 * e * np.sin(np.sqrt(np.maximum(w0**2 - sg**2, 0)) * dt / 2) ** 2  # 1 + a2 − 2 e cos
    dg = np.full(len(f), dt * dt / (R.RHO * R.H))
    ps = T["ps"] if "ps" in T else R.phi(T["m"], T["n"], *R.STRIKE) * np.exp(-0.5 * T["k2"] * R.PATCH**2) * w
    pp = T["pp"] if "pp" in T else np.array([R.phi(T["m"], T["n"], *p) for p in R.PICKS]) * w
    F = np.zeros(int(sec * sr))
    for t, J, ms in strikes:
        p = R.pulse(J, ms)
        F[int(t * sr):int(t * sr) + len(p)] += p
    g = lambda a: np.ascontiguousarray(a, np.float32)
    v = sim(g(a1), g(a2), g(dg), g(dg * ps), F, g(T["X"]), g(T["Y"]), g(pp), (0.0 if linear else 1.0) * T["K"], relax)
    return v.astype(float) * sr * sr  # 加速度
