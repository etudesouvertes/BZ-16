"""C++ 版で読む形状テーブルを書き出す (ステップ0の2)。

輪郭は curved.py と共通の角の丸い四角。曲面4種 (ドーム・鞍形・樋・自由曲面) それぞれについて、
平板 (k=0) から曲面 (k=1) までを N_STEPS 段で解析し、MAC でモードを追跡して並べる。
平板は全軸で共通なので、モード番号 i は全軸の k=0 で同じモードを指す。

出力 (../data/tables/):
  tables.json   説明 (寸法・格子・輪郭・各軸の k・データの位置)
  <axis>.bin    little-endian float32。軸ごとに
                freqs [S][M] (Hz, 物理値), sigma [S][M] (1/s, 仮の減衰), values [S][G][M]
                S=段数, M=モード数, G=格子点数 (行優先: y が外側, x が内側)
  格子点の値は質量正規化したモード形状。輪郭の外の格子点には、最寄りの輪郭上の点を
  少し内側へ寄せた位置の値を入れる (C++ で輪郭付近を補間できるように)。
"""
import json
import os
import time
import numpy as np
from matplotlib.path import Path
from scipy.optimize import linear_sum_assignment
import curved as C
from shell import shell_modes
from plate import mode_values
from synth import decay_rate

OUT = os.path.join("..", "data", "tables")
N = 40            # 書き出すモード数
N_EXTRA = 8       # 追跡用の予備 (曲面化で上から入ってくるモードを拾う)
N_STEPS = 11      # k = 0, 0.1, ..., 1
SPACING = 0.01    # 格子間隔 1cm (最高モードの曲げ波長 約7cm に対し約7点)
INSET = 0.001     # 輪郭の外の格子点を内側へ寄せる量
MAX_AREA = 0.06 / 5000
AXES = ["dome", "saddle", "gutter", "free"]


def make_grid(outline):
    lo, hi = outline.min(0), outline.max(0)
    xs = np.arange(lo[0] - SPACING, hi[0] + 2 * SPACING, SPACING)
    ys = np.arange(lo[1] - SPACING, hi[1] + 2 * SPACING, SPACING)
    pts = np.stack(np.meshgrid(xs, ys), -1).reshape(-1, 2)
    inside = Path(outline).contains_points(pts, radius=-INSET)
    probe = pts.copy()
    cen = outline.mean(0)
    for i in np.where(~inside)[0]:
        q = outline[np.argmin(((outline - pts[i]) ** 2).sum(1))]
        d = cen - q
        probe[i] = q + d / np.linalg.norm(d) * INSET
    return xs, ys, pts, inside, probe


def track(F, V):
    """F: [S][N+E], V: [S][G][N+E]。k=0 の先頭 N モードを各段で MAC と周波数で追う。"""
    idx = [np.arange(N)]
    min_mac = [np.ones(N)]
    prev_v, prev_f = V[0][:, :N], F[0][:N]
    for s in range(1, len(F)):
        cur_v, cur_f = V[s], F[s]
        mac = (prev_v.T @ cur_v) ** 2 / np.outer((prev_v ** 2).sum(0), (cur_v ** 2).sum(0))
        cost = (1 - mac) + 2.0 * np.abs(np.log(prev_f[:, None] / cur_f[None, :]))
        _, col = linear_sum_assignment(cost)
        idx.append(col)
        min_mac.append(mac[np.arange(N), col])
        prev_v, prev_f = cur_v[:, col], cur_f[col]
    return np.array(idx), np.array(min_mac)


def main():
    os.makedirs(OUT, exist_ok=True)
    outline = C.outline
    xs, ys, pts, inside, probe = make_grid(outline)
    ks = np.linspace(0, 1, N_STEPS)
    t0 = time.time()

    flat = shell_modes(outline, C.height(C.PATTERNS["flat"][1]), N + N_EXTRA, max_area=MAX_AREA)
    flat_v = mode_values(flat, probe)
    print(f"flat f0 {flat['freqs'][0]:.2f} Hz  grid {len(xs)}x{len(ys)} ({inside.sum()} inside)  {time.time()-t0:.0f}s")

    meta = dict(
        version=1, n_modes=N, n_steps=N_STEPS, k=ks.round(6).tolist(),
        material=dict(E=70e9, rho=2700.0, nu=0.33, thickness=0.004, area=0.06, rise=C.RISE),
        flat_f0=float(flat["freqs"][0]),
        sigma_note="sigma = 1.2 + 1.75e-6 f^2 (仮の値, synth.decay_rate)",
        grid=dict(x0=float(xs[0]), y0=float(ys[0]), dx=SPACING, nx=len(xs), ny=len(ys),
                  inside=np.where(inside)[0].tolist()),
        outline=outline[::4].round(5).tolist(),
        layout="float32 LE: freqs[S][M], sigma[S][M], values[S][G][M]; G = ny*nx, x が内側",
        axes={},
    )
    for name in AXES:
        label, Hc = C.PATTERNS[name]
        target = C.height(Hc)
        F, V = [flat["freqs"]], [flat_v]
        for k in ks[1:]:
            r = shell_modes(outline, target.scaled(k), N + N_EXTRA, max_area=MAX_AREA)
            F.append(r["freqs"]); V.append(mode_values(r, probe))
        F, V = np.array(F), np.array(V)
        idx, mac = track(F, V)
        S = np.arange(N_STEPS)[:, None]
        Ft = F[S, idx]                       # [S][N]
        Vt = V[np.arange(N_STEPS)[:, None, None], np.arange(len(pts))[None, :, None], idx[:, None, :]]
        # 符号をそろえる (補間で打ち消し合わないよう、前の段と同じ向きにする)
        for s in range(1, N_STEPS):
            sign = np.sign((Vt[s - 1] * Vt[s]).sum(0))
            Vt[s] *= np.where(sign == 0, 1, sign)
        sig = decay_rate(Ft)
        blob = np.concatenate([Ft.ravel(), sig.ravel(), Vt.ravel()]).astype("<f4")
        blob.tofile(os.path.join(OUT, f"{name}.bin"))
        weak = [(int(s), int(m), round(float(mac[s, m]), 3))
                for s, m in zip(*np.where(mac < 0.5))]
        meta["axes"][name] = dict(
            label=label, file=f"{name}.bin", heights=(target.Hc).round(6).tolist(),
            f_low_k0=Ft[0, :8].round(1).tolist(), f_low_k1=Ft[-1, :8].round(1).tolist(),
            min_mac=round(float(mac[1:].min()), 3), weak_tracking=weak[:50],
            from_extra=int((idx >= N).sum()),
        )
        print(f"{name:7s} k1 f {Ft[-1, :6].round(1)}  minMAC {mac[1:].min():.2f}"
              f"  weak {len(weak)}  extra {(idx >= N).sum()}  {time.time()-t0:.0f}s")

    json.dump(meta, open(os.path.join(OUT, "tables.json"), "w", encoding="utf-8"), ensure_ascii=False, indent=1)
    size = sum(os.path.getsize(os.path.join(OUT, f)) for f in os.listdir(OUT))
    print(f"done {size/1e6:.1f} MB  {time.time()-t0:.0f}s")


if __name__ == "__main__":
    main()
