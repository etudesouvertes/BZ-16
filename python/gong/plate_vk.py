"""2 m のゴングの基準の計算: 大きく揺れる薄い板 (von Karman)。重いので試聴と照合用。

縁を単純支持した長方形の青銅板 (面積は直径 2 m の円と同じ)。モードは sin×sin で厳密に分かるので、
線形の部分は厳密に、非線形 (伸びによる硬化とモードの間のエネルギーの移動) は格子の上で計算する。
時間の進め方は SAV (エネルギーの補助変数) で、強く叩いても発散しない。
  python plate_vk.py <名前> <力積 N·s> <接触 ms> [秒] [linear]   → out/gong/ref_<名前>.npz
"""
import os
for k in ("OPENBLAS_NUM_THREADS", "OMP_NUM_THREADS", "MKL_NUM_THREADS"):
    os.environ.setdefault(k, "2")
import sys
import time
import numpy as np

SR = 44100
E, RHO, NU, H = 110e9, 8700.0, 0.34, 0.0036   # 青銅、厚さ 3.6 mm
A, B = 1.93, np.pi / 1.93                      # 面積 π m²
D = E * H**3 / (12 * (1 - NU**2))
KAPPA = np.sqrt(D / (RHO * H))
FMAX = 11000.0
STRIKE = (0.46 * A, 0.41 * B)                  # 中央の少し外
PATCH = 0.05                                   # ばちの当たる広さ (ガウス分布の半径 m)
PICKS = [(0.23 * A, 0.31 * B), (0.71 * A, 0.24 * B), (0.33 * A, 0.77 * B), (0.83 * A, 0.63 * B)]  # L L R R に使う
OUT = os.path.join(os.path.dirname(__file__), "..", "..", "out", "gong")


def sigma(f):
    """減衰 (仮の値)。T60 は低音で約 45 秒、1 kHz で 15 秒、5 kHz で 4 秒"""
    return 0.15 + 3.1e-4 * f


def modes():
    M = int(np.sqrt(2 * np.pi * FMAX / KAPPA) * A / np.pi) + 1
    N = int(np.sqrt(2 * np.pi * FMAX / KAPPA) * B / np.pi) + 1
    m, n = np.meshgrid(np.arange(1, M + 1), np.arange(1, N + 1), indexing="ij")
    k2 = (m * np.pi / A) ** 2 + (n * np.pi / B) ** 2
    f = KAPPA * k2 / (2 * np.pi)
    return m, n, k2, f, f <= FMAX


def phi(m, n, x, y):
    return 2 / np.sqrt(A * B) * np.sin(m * np.pi * x / A) * np.sin(n * np.pi * y / B)


def pulse(J, ms):
    n = int(ms * 1e-3 * SR)
    w = 0.5 - 0.5 * np.cos(2 * np.pi * (np.arange(n) + 0.5) / n)
    return J * w / w.sum() * SR                # 力 (N)


def run(strikes, sec, linear=False, report=True, energy=None, relax=0.002):
    """strikes: [(秒, 力積, 接触 ms), ...]。収音点の加速度 [点][サンプル] を返す"""
    m, n, k2, f, ok = modes()
    M, N = m.shape
    gx, gy = 3 * M // 2 + 2, 3 * N // 2 + 2
    x, y = (np.arange(gx) + 0.5) / gx * A, (np.arange(gy) + 0.5) / gy * B
    mm, nn = np.arange(1, M + 1), np.arange(1, N + 1)
    Sx, Cx = np.sin(np.outer(x, mm * np.pi / A)), np.cos(np.outer(x, mm * np.pi / A))
    Sy, Cy = np.sin(np.outer(y, nn * np.pi / B)), np.cos(np.outer(y, nn * np.pi / B))
    c = 2 / np.sqrt(A * B)
    kx, ky = mm * np.pi / A, nn * np.pi / B
    dA = A * B / (gx * gy)
    MF, NF = min(M, 36), min(N, 32)            # 面内の応力は波数の 4 乗で小さくなるので低いものだけ
    lam2 = k2[:MF, :NF] ** 2
    dt = 1 / SR
    w0, sg = 2 * np.pi * f, sigma(f)
    a1 = 2 * np.exp(-sg * dt) * np.cos(np.sqrt(np.maximum(w0**2 - sg**2, 0)) * dt) * ok
    a2 = np.exp(-2 * sg * dt) * ok
    dg = dt * dt / (RHO * H) * ok
    ps = phi(m, n, *STRIKE) * np.exp(-0.5 * k2 * PATCH**2)
    pp = np.array([phi(m, n, *p) for p in PICKS]) * ok
    nt = int(sec * SR)
    F = np.zeros(nt)
    for t, J, ms in strikes:
        p = pulse(J, ms)
        i = int(t * SR)
        F[i:i + len(p)] += p
    q, q1 = np.zeros((M, N)), np.zeros((M, N))  # 今・前
    psi = 0.0
    y_ = np.zeros((len(PICKS), nt))
    t0, wmax = time.time(), 0.0
    SxT, CxT = Sx.T, Cx.T
    PF = pp.reshape(len(PICKS), -1)
    v_ = np.zeros((len(PICKS), nt + 1))
    for t in range(nt):
        b = a1 * q - a2 * q1 + dg * ps * F[t]
        if not linear and (t > 0):
            qs = c * q
            wxx = -(Sx @ ((kx**2)[:, None] * qs)) @ Sy.T
            wyy = -(Sx @ (qs * ky**2)) @ Sy.T
            wxy = (Cx @ (kx[:, None] * qs * ky)) @ Cy.T
            L = 2 * (wxx * wyy - wxy * wxy)
            Lj = c * dA * (SxT[:MF] @ L @ Sy[:, :NF])
            V = E * H / 8 * np.sum(Lj * Lj / lam2)
            G = c * (Sx[:, :MF] @ (Lj / lam2)) @ Sy[:, :NF].T
            gr = -(kx**2)[:, None] * (SxT @ (G * wyy) @ Sy) - (SxT @ (G * wxx) @ Sy) * ky**2 \
                 - 2 * kx[:, None] * (CxT @ (G * wxy) @ Cy) * ky
            r = np.sqrt(2 * V + 1e-12)
            g = gr * (c * dA * E * H / 2) * ok / r
            psi += relax * (r - psi)           # 補助変数のずれをゆっくり戻す
            Dg = dg * g
            Gm = np.sum(g * Dg)
            gu = np.sum(g * q1)
            s = (np.sum(g * b) - Gm * (psi - gu / 4)) / (1 + Gm / 4)
            pn = psi + 0.5 * (s - gu)
            q2 = b - Dg * 0.5 * (pn + psi)
            psi = pn
        else:
            q2 = b
        q1, q = q, q2
        v_[:, t + 1] = PF @ (q - q1).ravel() / dt
        if energy is not None and t % 441 == 0:   # (秒, 線形のエネルギー, 非線形のエネルギー, 補助変数のエネルギー) J
            vv = (q - q1) / dt
            energy.append((t / SR, 0.5 * RHO * H * np.sum(ok * (vv**2 + (w0 * 0.5 * (q + q1)) ** 2)), 0 if linear or t == 0 else V, psi**2 / 2))
        if t % 4410 == 0:
            wmax = max(wmax, np.abs((Sx @ (c * q)) @ Sy.T).max())
            if report and t % 44100 == 0:
                print(f"{t / SR:.0f}s wmax {wmax * 1e3:.2f} mm  {time.time() - t0:.0f}s", flush=True)
            if not np.isfinite(wmax):
                raise RuntimeError("diverged")
    return np.diff(v_, axis=1) * SR, wmax


if __name__ == "__main__":
    name, J, ms = sys.argv[1], float(sys.argv[2]), float(sys.argv[3])
    sec = float(sys.argv[4]) if len(sys.argv) > 4 else 8.0
    m, n, k2, f, ok = modes()
    print("modes", ok.sum(), "lowest", np.sort(f[ok])[:5].round(1), "kappa", round(KAPPA, 2))
    y, wmax = run([(0.02, J, ms)], sec, linear="linear" in sys.argv)
    os.makedirs(OUT, exist_ok=True)
    np.savez_compressed(os.path.join(OUT, f"ref_{name}.npz"), y=y.astype(np.float32), sr=SR, J=J, ms=ms, wmax=wmax)
    print("done", name, f"wmax {wmax * 1e3:.2f} mm", "peak acc", np.abs(y).max())
