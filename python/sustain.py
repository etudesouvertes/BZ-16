"""持続励振: 摩擦弓とフィードバック駆動 (E-bow 式)。モード系を時間領域で解く。

各モード:  q̈ + 2σ q̇ + ω² q = φ(x_b) F
弓:  F = -Fb Φ(v_c - v_bow),  Φ(x) = √(2a) x exp(-a x² + 1/2)  (Bilbao の滑らかな摩擦曲線)
     接点速度 v_c は F に線形に依存するので、各サンプルでスカラーの Newton 法で解く。
フィードバック: 駆動点の速度をバンドパスして飽和させ、同じ点に力として戻す。
"""
import numpy as np
from numba import njit
from scipy.signal import resample_poly


@njit(cache=True)
def bow_sim(w, sig, phb, php, Fb, vb, sr, a):
    n_modes = w.size
    n = Fb.size
    dt = 1.0 / sr
    q = np.zeros(n_modes)
    v = np.zeros(n_modes)
    out = np.zeros(n)
    den = 1.0 + sig * dt
    g = 0.0
    for i in range(n_modes):
        g += phb[i] * phb[i] * dt / den[i]
    s2a = np.sqrt(2 * a)
    vr = 0.0
    for t in range(n):
        vfree = 0.0
        vt = np.empty(n_modes)
        for i in range(n_modes):
            vt[i] = (v[i] * (1 - sig[i] * dt) - w[i] * w[i] * dt * q[i]) / den[i]
            vfree += phb[i] * vt[i]
        c = vfree - vb[t]
        k = g * Fb[t]
        for it in range(30):  # Newton: vr - c + k Φ(vr) = 0
            e = np.exp(-a * vr * vr + 0.5)
            G = vr - c + k * s2a * vr * e
            dG = 1 + k * s2a * e * (1 - 2 * a * vr * vr)
            step = G / dG
            vr -= step
            if abs(step) < 1e-12:
                break
        F = -Fb[t] * s2a * vr * np.exp(-a * vr * vr + 0.5)
        y = 0.0
        for i in range(n_modes):
            v[i] = vt[i] + phb[i] * F * dt / den[i]
            q[i] += dt * v[i]
            y += php[i] * v[i]
        out[t] = y
    return out


@njit(cache=True)
def feedback_sim(w, sig, phd, php, gain, fc, Q, sr, vsat, kick):
    n_modes = w.size
    n = gain.size
    dt = 1.0 / sr
    q = np.zeros(n_modes)
    v = np.zeros(n_modes)
    out = np.zeros(n)
    x1 = x2 = y1 = y2 = 0.0
    vd = 0.0
    for t in range(n):
        # バンドパス (RBJ, 0dB peak) の係数をサンプルごとに更新 (中心周波数が動くため)
        w0 = 2 * np.pi * fc[t] / sr
        al = np.sin(w0) / (2 * Q)
        b0, a0, a1, a2 = al, 1 + al, -2 * np.cos(w0), 1 - al
        yb = (b0 * vd - al * x2 - a1 * y1 - a2 * y2) / a0
        x2, x1 = x1, vd
        y2, y1 = y1, yb
        F = gain[t] * np.tanh(yb / vsat) + kick[t]
        vd = 0.0
        y = 0.0
        for i in range(n_modes):
            v[i] = (v[i] * (1 - sig[i] * dt) - w[i] * w[i] * dt * q[i] + phd[i] * F * dt) / (1 + sig[i] * dt)
            q[i] += dt * v[i]
            vd += phd[i] * v[i]
            y += php[i] * v[i]
        out[t] = y
    return out


def run_bow(freqs, sigma, phb, php, Fb, vb, sr=44100, os=2, a=100.0):
    w = 2 * np.pi * np.asarray(freqs, float)
    keep = freqs < sr * os * 0.3
    rep = lambda x: np.repeat(x, os)
    y = bow_sim(w[keep], sigma[keep], phb[keep], php[keep], rep(Fb), rep(vb), float(sr * os), a)
    return resample_poly(y, 1, os)


def run_feedback(freqs, sigma, phd, php, gain, fc, sr=44100, os=2, Q=8.0, vsat=1e-3):
    w = 2 * np.pi * np.asarray(freqs, float)
    keep = freqs < sr * os * 0.3
    rep = lambda x: np.repeat(x, os)
    kick = np.zeros(len(gain) * os)
    kick[:40] = 1.0  # 最初に軽く触れて発振のきっかけを作る
    y = feedback_sim(w[keep], sigma[keep], phd[keep], php[keep], rep(gain), rep(fc), Q, float(sr * os), vsat, kick)
    return resample_poly(y, 1, os)
