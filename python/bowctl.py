"""弓の制御実験用シミュレータ。

sustain.bow_sim を拡張:
  - seed:   開始時に各モードへ与える初速度 (狙ったモードを「種まき」する)
  - touch:  板の1点に触れる粘性ダンパー  F_t = -c(t) v(x_t)   (節線に置けば狙ったモードは減衰しない)
  - 閉ループ: 狙ったモードの振幅を目標値に保つよう、ブロックごとに弓圧の倍率を PI 制御
出力: 収音点の速度, ブロックごとのモーダルエネルギー, 実際に使った弓圧
"""
import numpy as np
from numba import njit


@njit(cache=True)
def bow_sim2(w, sig, phb, php, pht, Fb, vb, c_touch, seed, sr, a,
             target, setpoint, kp, ki, fb_min, fb_max, block, ctrl_vb):
    nm = w.size
    n = Fb.size
    dt = 1.0 / sr
    q = np.zeros(nm)
    v = seed.copy()
    out = np.zeros(n)
    nblk = n // block
    E = np.zeros((nblk, nm))
    fb_used = np.zeros(n)
    den = 1.0 + sig * dt
    s2a = np.sqrt(2 * a)
    vr = 0.0
    mult = 1.0
    integ = 0.0
    vt = np.empty(nm)
    for t in range(n):
        # 触れている点のダンパー (前サンプルの速度で陽的に)
        vtouch = 0.0
        for i in range(nm):
            vtouch += pht[i] * v[i]
        Ft = -c_touch[t] * vtouch
        vfree = 0.0
        g = 0.0
        for i in range(nm):
            vt[i] = (v[i] * (1 - sig[i] * dt) - w[i] * w[i] * dt * q[i] + pht[i] * Ft * dt) / den[i]
            vfree += phb[i] * vt[i]
            g += phb[i] * phb[i] * dt / den[i]
        if ctrl_vb:
            fb = Fb[t]
            vbt = vb[t] * mult
        else:
            fb = Fb[t] * mult
            if fb > fb_max:
                fb = fb_max
            vbt = vb[t]
        fb_used[t] = fb if not ctrl_vb else vbt
        c = vfree - vbt
        k = g * fb
        for it in range(30):
            e = np.exp(-a * vr * vr + 0.5)
            G = vr - c + k * s2a * vr * e
            dG = 1 + k * s2a * e * (1 - 2 * a * vr * vr)
            st = G / dG
            vr -= st
            if abs(st) < 1e-12:
                break
        F = -fb * s2a * vr * np.exp(-a * vr * vr + 0.5)
        y = 0.0
        for i in range(nm):
            v[i] = vt[i] + phb[i] * F * dt / den[i]
            q[i] += dt * v[i]
            y += php[i] * v[i]
        out[t] = y
        if (t + 1) % block == 0:
            b = (t + 1) // block - 1
            for i in range(nm):
                E[b, i] = 0.5 * (v[i] * v[i] + w[i] * w[i] * q[i] * q[i])
            if target >= 0 and Fb[t] > 0:
                amp = np.sqrt(2 * E[b, target])
                err = np.log((setpoint + 1e-12) / (amp + 1e-12))
                integ += err * block * dt
                lm = kp * err + ki * integ
                if lm > 3.0:
                    lm = 3.0
                if lm < -3.0:
                    lm = -3.0
                mult = np.exp(lm)
                if ctrl_vb:
                    if mult < fb_min:
                        mult = fb_min
                    if mult > fb_max:
                        mult = fb_max
                elif Fb[t] * mult < fb_min:
                    mult = fb_min / Fb[t]
    return out, E, fb_used
