"""束ねた鉄筋をハンマーで叩く音の試作。

鉄筋 = 両端自由の丸棒 (曲げ 2 方向 + 剛体の動き)。隣り合う鉄筋は、長さに沿った点で「押すときだけ」ぶつかる。
点ごとの力はヘルツ接触 (丸い鋼どうし、F = K δ^1.5)、すき間は乱数 (鉄筋の反りと節の分)。結束は束の中心へ引く力 (tie) で表す。置いた束は下の鉄筋が地面とも当たる。
音は、棒の各部分から出る双極子の音をマイク 2 本の位置で足したもの (モードごとの伝わり方を先に計算する)。
値 (すき間・摩擦・減衰・地面) は仮で、実物とは比べていない。
"""
import math
import numpy as np
from numba import njit

E, RHO, NU = 200e9, 7850.0, 0.3
SR = 88200


def betas(n):
    b = [(2 * k + 1) * math.pi / 2 for k in range(1, n + 1)]
    b[0] = 4.730040745
    return np.array(b)


def shapes(x, n):
    """x: 0..1。剛体 2 つ + 曲げ n 個 (二乗平均が 1)"""
    out = [np.ones_like(x), math.sqrt(3) * (2 * x - 1)]
    for b in betas(n):
        s = (np.cosh(b) - np.cos(b)) / (np.sinh(b) - np.sin(b)) if b < 30 else 1.0
        # cosh - s sinh を桁落ちしない形で
        out.append(0.5 * (1 - s) * np.exp(np.minimum(b * x, 700)) * (b < 30) + 0.5 * (1 + s) * np.exp(-b * x) + np.cos(b * x) - s * np.sin(b * x)
                   + (0 if b < 30 else (-1.0) ** (round(b / math.pi - 0.5) + 1) * np.exp(-b * (1 - x))))
    return np.array(out).T


def freqs(n, L, d):
    k = betas(n) / L
    r = d / 4
    G = E / (2 * (1 + NU))
    return k**2 * r * math.sqrt(E / RHO) / np.sqrt(1 + (k * r) ** 2 * (1 + E / (0.9 * G))) / (2 * math.pi)


def packing(n, d):
    if n == 1:
        return np.zeros((1, 2))
    if n == 3:
        return d * np.array([[-0.5, 0], [0.5, 0], [0, math.sqrt(3) / 2]])
    if n == 12:  # 台形に積む (下から 5・4・3 本)
        return d * np.array([(a - (4 - b) / 2, b * math.sqrt(3) / 2) for b in range(3) for a in range(5 - b)])
    # 六角に積む (7・19・37 本)。中心、上の段の中央の順に並べ替えなくてよいよう、叩く鉄筋は simulate で選ぶ
    ring = {7: 1, 19: 2, 37: 3}[n]
    pts = [(a + b / 2, b * math.sqrt(3) / 2) for b in range(-ring, ring + 1) for a in range(-ring, ring + 1) if abs(a + b) <= ring]
    return d * np.array(pts)


@njit(fastmath=True, cache=True)
def run(steps, c, s, w, sig0, q, v, Phi, pairs, nrm, gap, Kc, beta, mu, ground, ggap, Kg, bg, grav,
        tieP, rad, kt, ct, preload, slack, vs, hit, m_h, v_h, K_h, dt, HL, HR, invm, every, extra):
    R, D, M = q.shape
    P = Phi.shape[0]
    out = np.zeros((steps // every, 2))
    energy = np.zeros(steps // every)
    gf = np.zeros(steps // every); rattle = np.zeros(steps // every)
    u = np.zeros((R, D, P)); du = np.zeros((R, D, P)); F = np.zeros((R, D, P))
    zh, vh, struck, imp = 0.0, -v_h, 0, 0.0
    hr, hp = hit
    fo = 0; last = 0
    if v_h > 0:
        for m in range(M): zh += Phi[hp, m] * q[hr, 1, m]
    mean = np.zeros(2); mvel = np.zeros(2)
    dmp = math.exp(-extra * dt)
    nc = 0; prev = np.zeros(P * len(pairs), np.uint8); pf = 0.0
    for n in range(steps):
        for r in range(R):
            for d in range(D):
                for m in range(M):
                    a, b = q[r, d, m], v[r, d, m]
                    if m < 2:
                        q[r, d, m] = a + dt * b; v[r, d, m] = b * dmp * sig0
                    else:
                        q[r, d, m] = c[r, d, m] * a + s[r, d, m] * b / w[r, d, m]
                        v[r, d, m] = (c[r, d, m] * b - s[r, d, m] * w[r, d, m] * a) * dmp
                for p in range(P):
                    x = 0.0; y = 0.0
                    for m in range(M):
                        x += Phi[p, m] * q[r, d, m]; y += Phi[p, m] * v[r, d, m]
                    u[r, d, p] = x; du[r, d, p] = y; F[r, d, p] = 0
        # 鉄筋どうし
        for k in range(len(pairs)):
            i, j = pairs[k]; ny, nz = nrm[k]
            for p in range(P):
                de = (u[i, 0, p] - u[j, 0, p]) * ny + (u[i, 1, p] - u[j, 1, p]) * nz - gap[k, p]
                if de > 0:
                    if not prev[k * P + p]: nc += 1; prev[k * P + p] = 1
                    a = du[i, 0, p] - du[j, 0, p]; b = du[i, 1, p] - du[j, 1, p]
                    vn = a * ny + b * nz
                    if prev[k * P + p] == 1:
                        prev[k * P + p] = 2
                        if vn > 0.03: rattle[min(n // every, len(rattle) - 1)] += vn * vn
                    vt = -a * nz + b * ny
                    f = Kc * de * math.sqrt(de) * max(0.0, 1 + beta * vn)
                    ft = mu * f * vt / (abs(vt) + vs)
                    fy = f * ny - ft * nz; fz = f * nz + ft * ny
                    F[i, 0, p] -= fy; F[i, 1, p] -= fz; F[j, 0, p] += fy; F[j, 1, p] += fz
                else: prev[k * P + p] = 0
        # 地面 (z の下向き)
        for g in range(len(ground)):
            r = ground[g]
            for p in range(P):
                de = -u[r, 1, p] - ggap[g, p]
                if de > 0:
                    f = Kg * de * max(0.0, 1 - bg * du[r, 1, p])
                    F[r, 1, p] += f; gf[min(n // every, len(gf) - 1)] += f / every
                    F[r, 0, p] -= 0.5 * f * du[r, 0, p] / (abs(du[r, 0, p]) + vs)
        # 結束
        if R > 1:
            for t in range(len(tieP)):
                p = tieP[t]
                for d in range(2):
                    cu = 0.0; cv = 0.0
                    for r in range(R): cu += u[r, d, p]; cv += du[r, d, p]
                    cu /= R; cv /= R
                    if slack <= 0:
                        for r in range(R):
                            F[r, d, p] -= kt * (u[r, d, p] - cu) + ct * (du[r, d, p] - cv) + preload * rad[r, d]
                    else: mean[d] = cu; mvel[d] = cv
                if slack > 0:  # たるんだ結束: 外へ slack より広がったときだけ引く
                    sy = 0.0; sz = 0.0  # 引いた力の和 (反作用を全部の鉄筋に分ける)
                    for r in range(R):
                        x = (u[r, 0, p] - mean[0]) * rad[r, 0] + (u[r, 1, p] - mean[1]) * rad[r, 1] - slack
                        if x > 0:
                            f = max(0.0, kt * x + ct * ((du[r, 0, p] - mvel[0]) * rad[r, 0] + (du[r, 1, p] - mvel[1]) * rad[r, 1]))
                            F[r, 0, p] -= f * rad[r, 0]; F[r, 1, p] -= f * rad[r, 1]
                            sy += f * rad[r, 0]; sz += f * rad[r, 1]
                    for r in range(R): F[r, 0, p] += sy / R; F[r, 1, p] += sz / R
        # ハンマー (上から)
        if v_h > 0 and struck < 2:
            zh += dt * vh
            de = u[hr, 1, hp] - zh
            if de > 0:
                f = K_h * de ** 1.5 * max(0.0, 1 + 0.15 * (du[hr, 1, hp] - vh))
                F[hr, 1, hp] -= f; F[hr, 0, hp] += 0.15 * f
                vh += dt * f / m_h; struck = 1; imp += f * dt; pf = max(pf, f); last = n
            elif struck and n - last > 0.01 / dt: struck = 2  # 離れて 10ms たったらハンマーを引く
        for r in range(R):
            for d in range(D):
                for p in range(P):
                    f = F[r, d, p] * invm * dt
                    if f != 0:
                        for m in range(M): v[r, d, m] += Phi[p, m] * f
                if d == 1: v[r, d, 0] -= grav * dt
        if n % every == 0 and fo < len(out):
            l = 0.0; rr = 0.0; e = 0.0
            for r in range(R):
                for d in range(D):
                    for m in range(2, M):
                        a = v[r, d, m]; b = w[r, d, m] * q[r, d, m]
                        l += HL[r, d, m].real * a + HL[r, d, m].imag * b
                        rr += HR[r, d, m].real * a + HR[r, d, m].imag * b
                        e += a * a + b * b
            out[fo, 0] = l; out[fo, 1] = rr; energy[fo] = 0.5 * e / invm; fo += 1
    return out, energy, imp, pf, nc, gf, rattle


def simulate(nrod=7, mount="hung", tight=0.0, vel=3.0, L=2.0, d=0.016, secs=5.0, hammer=0.5, seed=1,
             npt=13, fmax=18000.0, eta=3e-4, Kc=9e9, beta=1.0, mu=0.25, slack=0.0, gapmax=None, timber=False, vs=0.02, fan=0.0, sr=SR, dump=None, mics=((-0.7, -1.0, 0.8), (0.7, -1.0, 0.8))):
    rng = np.random.default_rng(seed)
    f = freqs(80, L, d); nm = int(np.sum(f < fmax)); f = f[:nm]
    mass = RHO * math.pi * d * d / 4 * L
    xp = (np.arange(npt) + 0.5) / npt + rng.uniform(-0.2, 0.2, npt) / npt
    xp[0], xp[-1] = 0.012, 0.985
    Phi = shapes(xp, nm)
    # 鉄筋ごと・向きごとの少しの違い (切り口の長さ、節で断面がわずかに楕円)
    scale = (1 + rng.normal(0, 0.004, (nrod, 1))) * (1 + np.array([[-0.002, 0.002]]))
    fr = np.concatenate([np.zeros((nrod, 2, 2)), scale[:, :, None] * f], axis=2)
    w = 2 * math.pi * fr
    sig = 0.5 + math.pi * eta * fr + 1.2e-7 * fr**2
    dt = 1 / sr
    e = np.exp(-sig * dt)
    c, s = e * np.cos(w * dt), e * np.sin(w * dt)
    pos = packing(nrod, d)
    pairs = [(i, j) for i in range(nrod) for j in range(i + 1, nrod) if np.linalg.norm(pos[i] - pos[j]) < 1.01 * d]
    nrm = np.array([(pos[j] - pos[i]) / d for i, j in pairs]).reshape(-1, 2)
    pairs = np.array(pairs, np.int64).reshape(-1, 2)
    gmax = 0.6e-3 * (1 - tight) + 0.06e-3 * tight          # 点ごとのすき間
    if gapmax is not None: gmax = gapmax
    gap = rng.uniform(0, gmax, (len(pairs), npt)) * (1 + fan * (2 * xp - 1) ** 2)  # fan: 端ほどばらける
    low = np.where(pos[:, 1] < pos[:, 1].min() + 0.1 * d)[0] if mount == "ground" else np.zeros(0, np.int64)
    ggap = rng.uniform(0, 1e-3, (len(low), npt)) if len(low) else np.zeros((0, npt))
    if timber:  # 角材 2 本の上: 両端寄りの 2 か所ずつでだけ支える
        ggap[:, (xp < 0.1) | ((xp > 0.3) & (xp < 0.7)) | (xp > 0.9)] = 1.0
    cen = pos - pos.mean(0)
    rad = cen / (np.linalg.norm(cen, axis=1, keepdims=True) + 1e-9) * (np.linalg.norm(cen, axis=1, keepdims=True) > 1e-6)
    ties = np.array([2, npt // 2, npt - 3]) if tight > 0.5 else np.array([2, npt - 3])
    kt, preload, ct = 10 ** (4 + 2.3 * tight), 6 * 70**tight, 10 * 20**tight
    if slack > 0: kt, ct = 2e5, 60.0
    # 音の伝わり方
    xs = np.linspace(0, 1, 400); Ph = shapes(xs, nm)
    H = []
    for mx, my, mz in mics:
        h = np.zeros((nrod, 2, nm + 2), complex)
        for r in range(nrod):
            dx, dy, dz = mx - (xs - 0.5) * L, my - pos[r, 0], mz - pos[r, 1]
            R = np.sqrt(dx**2 + dy**2 + dz**2)
            for m in range(2, nm + 2):
                for dd, comp in ((0, dy), (1, dz)):
                    k = w[r, dd, m] / 343.0
                    g = (d / 2) ** 2 * k**2 / (1 + (k * d / 2) ** 2) * comp / R**2 * np.exp(-1j * k * (R - R.min()))
                    h[r, dd, m] = np.mean(g * Ph[:, m]) * L
        H.append(h)
    q = np.zeros((nrod, 2, nm + 2)); v = np.zeros_like(q)
    top = pos[:, 1].max()                                   # 上の段の、中央にいちばん近い鉄筋
    hr = int(np.argmin(abs(pos[:, 0] - 0.3 * d) + 1e3 * (top - pos[:, 1])))
    hp = int(np.argmin(abs(xp - 0.36)))
    grav = 9.81 if mount == "ground" else 0.0
    rig = math.exp(-1.0 * dt)
    args = lambda st, vh, ex: run(st, c, s, np.maximum(w, 1e-9), rig, q, v, Phi, pairs, nrm, gap, Kc, beta, mu, low.astype(np.int64), ggap, 2e7, 3.0,
                                  grav, ties, rad, kt, ct, preload, slack, vs, (hr, hp), hammer, vh, 2e9, dt, H[0], H[1], 1 / mass, round(sr / 44100), ex)
    if nrod > 1 or mount == "ground":
        args(int((1.0 if slack else 0.6) * sr), 0.0, 40.0)                      # 落ち着かせる
        args(int(0.2 * sr), 0.0, 400.0)
        v[:] = 0
    if dump:  # C++ (cpp/src/BundleVoice.h) に渡す: 落ち着いた束と、その値の全部
        with open(dump, "wb") as fh:
            fh.write(b"RBR1" + np.array([nrod, nm + 2, npt, len(pairs), len(low), len(ties), hr, hp], np.int32).tobytes())
            for a in ([mass, kt, ct, slack, mu, vs, Kc, beta, hammer], w, sig, H[0].real, H[0].imag, H[1].real, H[1].imag, q, Phi, pairs, nrm, gap, low, ggap, ties, rad):
                fh.write(np.asarray(a, np.float32).tobytes())
    out, en, imp, pf, nc, gf, rat = args(int(secs * sr), vel, 0.0)
    return out, dict(energy=en, impulse=imp, peak=pf, contacts=nc, ground=gf, rattle=rat, modes=nm, f0=f[0], E0=0.5 * hammer * vel**2)
