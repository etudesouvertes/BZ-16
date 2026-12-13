"""棒のモード合成 (試作)。形の変化 (追跡済みのモードの表) に沿って、各モードの状態を保ったまま鳴らす。
励振: マレット (ハン窓の力)、弓 (sustain.py と同じ摩擦曲線と Newton 法)、フィードバック (バンドパス＋tanh)。
内部は 88.2 kHz の半陰的オイラー法 (BZ-16 と同じ)、32 サンプルごとに表を線形補間する。"""
import numpy as np
from numba import njit
from scipy.optimize import linear_sum_assignment
from scipy.signal import resample_poly

SR = 44100
OS = 2
BLOCK = 32


def decay(f):
    return 1.2 + 1.75e-6 * f ** 2  # BZ-16 のアルミと同じ


def track(steps):
    """steps: [(f, X, M), ...] (同じ自由度の並び)。MAC と周波数でモードを前の段に対応させ、符号もそろえる。
    戻り値: 段ごとの並べ替え (n_steps, n_keep)・符号・対応したモードの MAC (n_steps, n_keep)。"""
    n_keep = 40
    f0, X0, M0 = steps[0]
    perm = [np.arange(n_keep)]
    sign = [np.ones(n_keep)]
    minmac = 1.0
    macs = [np.ones(n_keep)]
    prevX = X0[:, :n_keep]
    prevf = f0[:n_keep]
    for f, X, M in steps[1:]:
        G = prevX.T @ (M @ X)
        n1 = np.einsum("ij,ij->j", prevX, M @ prevX)
        n2 = np.einsum("ij,ij->j", X, M @ X)
        mac = G ** 2 / np.outer(n1, n2)
        cost = (1 - mac) + 0.5 * np.abs(np.log(np.outer(prevf, 1 / f)))
        r, c = linear_sum_assignment(cost)
        p = c[np.argsort(r)]
        s = np.sign(G[np.arange(n_keep), p])
        s[s == 0] = 1
        minmac = min(minmac, mac[np.arange(n_keep), p].min())
        macs.append(mac[np.arange(n_keep), p])
        perm.append(p)
        sign.append(s)
        prevX = X[:, p] * s
        prevf = f[p]
    return np.array(perm), np.array(sign), np.array(macs)


@njit(cache=True)
def sim(W, SIG, PS, PB, PP, fstrike, Fb, vb, fbgain, FC, v0, sr, a, Q, vsat):
    nb, m = W.shape
    n = fstrike.size
    dt = 1.0 / sr
    q = np.zeros(m)
    v = v0.copy()
    out = np.zeros(n)
    s2a = np.sqrt(2 * a)
    vr = 0.0
    x1 = x2 = y1 = y2 = 0.0
    vd = 0.0
    vt = np.zeros(m)
    for t in range(n):
        b = min(t // 32, nb - 1)
        w = W[b]; sig = SIG[b]; ps = PS[b]; pb = PB[b]; pp = PP[b]
        # バンドパス (フィードバック)
        F = fstrike[t]
        Ffb = 0.0
        if fbgain[t] != 0.0:
            w0 = 2 * np.pi * FC[b] / sr
            al = np.sin(w0) / (2 * Q)
            a0, a1, a2 = 1 + al, -2 * np.cos(w0), 1 - al
            yb = (al * vd - al * x2 - a1 * y1 - a2 * y2) / a0
            x2, x1 = x1, vd
            y2, y1 = y1, yb
            Ffb = fbgain[t] * np.tanh(yb / vsat)
        vfree = 0.0
        g = 0.0
        for i in range(m):
            if w[i] * dt > 0.3 * 2 * np.pi:
                vt[i] = 0.0
                continue
            den = 1.0 + sig[i] * dt
            vt[i] = (v[i] * (1 - sig[i] * dt) - w[i] * w[i] * dt * q[i] + (ps[i] * F + pb[i] * Ffb) * dt) / den
            vfree += pb[i] * vt[i]
            g += pb[i] * pb[i] * dt / den
        Fbow = 0.0
        if Fb[t] > 0.0:
            c = vfree - vb[t]
            k = g * Fb[t]
            for it in range(40):
                e = np.exp(-a * vr * vr + 0.5)
                G = vr - c + k * s2a * vr * e
                dG = 1 + k * s2a * e * (1 - 2 * a * vr * vr)
                step = G / dG
                vr -= step
                if abs(step) < 1e-12:
                    break
            Fbow = -Fb[t] * s2a * vr * np.exp(-a * vr * vr + 0.5)
        y = 0.0
        vd = 0.0
        for i in range(m):
            if w[i] * dt > 0.3 * 2 * np.pi:
                continue
            v[i] = vt[i] + pb[i] * Fbow * dt / (1.0 + sig[i] * dt)
            q[i] += dt * v[i]
            y += pp[i] * v[i]
            vd += pb[i] * v[i]
        out[t] = y
    return out, q, v


class Table:
    """形の段ごとの周波数 (Hz、物理値) と、打点・弓の点・収音点のモード値 (追跡済み)。"""

    def __init__(self, amounts, F, PS, PB, PP):
        self.amounts = np.asarray(amounts, float)
        self.F, self.PS, self.PB, self.PP = F, PS, PB, PP

    def at(self, amount_per_block):
        k = np.interp(amount_per_block, self.amounts, np.arange(len(self.amounts)))
        i0 = np.clip(np.floor(k).astype(int), 0, len(self.amounts) - 2)
        a = (k - i0)[:, None]
        lerp = lambda A: (1 - a) * A[i0] + a * A[i0 + 1]
        return lerp(self.F), lerp(self.PS), lerp(self.PB), lerp(self.PP)


def render(table, amount, dur, ratio, mallet=None, bow=None, feedback=None, decay_scale=1.0):
    """1 音。amount(t) は秒 → 変形量の関数。ratio は周波数の倍率。
    mallet: (時刻, 強さ, 接触秒)、bow: dict(Fb, vb, target, attack)、feedback: dict(gain, target)。"""
    sr = SR * OS
    n = int(dur * sr)
    nb = (n + BLOCK - 1) // BLOCK
    tb = np.arange(nb) * BLOCK / sr
    amt = np.array([amount(t) for t in tb])
    F, PS, PB, PP = table.at(amt)
    F = F * ratio
    W = 2 * np.pi * F
    SIG = decay(F) * decay_scale
    fstrike = np.zeros(n)
    Fb = np.zeros(n); vbs = np.zeros(n); fbg = np.zeros(n)
    FC = np.zeros(nb)
    v0 = np.zeros(F.shape[1])
    if mallet is not None:
        t0, vel, tau = mallet
        i0 = int(t0 * sr)
        L = max(3, int(tau * sr))
        win = 0.5 - 0.5 * np.cos(2 * np.pi * np.arange(L) / L)
        fstrike[i0:i0 + L] = win / win.sum() * sr * vel  # 力積 = vel
    tt = np.arange(n) / sr
    if bow is not None:
        att = bow.get("attack", 0.2)
        env = np.clip(tt / att, 0, 1)
        rel = bow.get("release", dur)
        env *= np.clip((rel - tt) / 0.03, 0, 1)
        Fb[:] = bow["Fb"] * ratio * (env > 0)
        vbs[:] = bow["vb"] * env
        v0[bow["target"]] = 0.05 * np.sign(PB[0, bow["target"]])
    if feedback is not None:
        rel = feedback.get("release", dur)
        fbg[:] = feedback["gain"] * ratio * (tt < rel)
        FC[:] = F[:, feedback["target"]]
        fstrike[:40] += 1.0
    y, q, v = sim(W, SIG, PS, PB, PP, fstrike, Fb, vbs, fbg, FC, v0, float(sr), 100.0, 30.0, 1e-3)
    energy = 0.5 * (v ** 2 + (W[-1] * q) ** 2)
    return resample_poly(y, 1, OS), energy
