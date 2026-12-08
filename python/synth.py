"""形状比較・変形・演奏デモの音を生成する。"""
import json
import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.path import Path
from scipy.io import wavfile
from scipy.optimize import linear_sum_assignment
from plate import smooth_ctrl, bezier_outline, normalize_area, modes, mode_values

SR = 44100
N_MODES = 40
MAX_AREA = 0.06 / 7000
OUT = "out"
BASE_F = 261.63  # 最低モードをC4にそろえる (形状比較用)


# ---------------------------------------------------------------- 形状 (アンカー8点 → 閉ベジェ)
def ring(radii, aspect=1.0, phase=0.0):
    n = len(radii)
    th = np.linspace(0, 2 * np.pi, n, endpoint=False) + phase
    return np.c_[np.cos(th) * radii * aspect, np.sin(th) * radii]


def peanut(pinch):
    # pinch=0 で楕円, 1 でくびれの深いピーナッツ
    r = np.array([1, 1, 1 - 0.75 * pinch, 1, 1, 1, 1 - 0.75 * pinch, 1], float)
    a = ring(r, 2.0)
    return a


SHAPES = {
    "circle": ("円", ring(np.ones(8))),
    "bar": ("細長い楕円 (音板風)", ring(np.ones(8), 3.0)),
    "peanut": ("ピーナッツ", peanut(1.0)),
    "teardrop": ("しずく (非対称)", ring(np.array([1.5, 1.2, 0.8, 0.55, 0.45, 0.55, 0.8, 1.2]))),
    "star": ("5枚の花弁", ring(np.array([1.0, 0.55] * 5))),
}


def outline(anchors):
    n = len(anchors)
    return normalize_area(bezier_outline(smooth_ctrl(anchors), n_per_seg=480 // n))


# ---------------------------------------------------------------- 合成
def mallet_gain(f, tau=0.0012):
    """持続時間 tau のハン窓パルス (マレット接触) のスペクトル振幅。"""
    x = f * tau
    with np.errstate(divide="ignore", invalid="ignore"):
        g = np.sinc(x) / (1 - x ** 2)
    g[np.isclose(x, 1)] = 0.5
    return np.abs(g)


def decay_rate(f, scale=1.0):
    # T60: 約4秒 (262Hz) → 約0.4秒 (3kHz) 程度。σ = a + b f^2
    return (1.2 + 1.75e-6 * f ** 2) * scale


def render_static(freqs, amp_s, amp_p, dur, strikes, sr=SR):
    """固定形状。strikes: [(時刻, 周波数倍率, 強さ)]"""
    n = int(dur * sr)
    t = np.arange(n) / sr
    y = np.zeros(n)
    for t0, ratio, vel in strikes:
        f = freqs * ratio
        ok = f < sr * 0.45
        f, a = f[ok], (amp_s * amp_p)[ok] * mallet_gain(f[ok]) * vel
        i0 = int(t0 * sr)
        tt = t[: n - i0][:, None]
        y[i0:] += (a * np.exp(-decay_rate(f) * tt) * np.sin(2 * np.pi * f * tt)).sum(axis=1)
    return y


def render_morph(ctrl_t, F, AS, AP, dur, strikes, sr=SR, decay_scale=0.35, tau=0.0025):
    """時間変化する形状。ctrl_t: 制御時刻, F/AS/AP: (len(ctrl_t), n_modes) 追跡済み。
    各モードは状態 (位相・包絡) を保ったまま周波数が連続変化する。"""
    n = int(dur * sr)
    t = np.arange(n) / sr
    interp = lambda A: np.stack([np.interp(t, ctrl_t, A[:, i]) for i in range(A.shape[1])], 1)
    f = interp(F)
    ap = interp(AP)
    phase = np.cumsum(2 * np.pi * f / sr, axis=0)
    logenv = -np.cumsum(decay_rate(f, decay_scale) / sr, axis=0)
    y = np.zeros(n)
    for t0, vel in strikes:
        i0 = int(t0 * sr)
        k = np.interp(t0, ctrl_t, np.arange(len(ctrl_t)))
        a_s = np.array([np.interp(k, np.arange(len(ctrl_t)), AS[:, i]) for i in range(AS.shape[1])])
        a = a_s * mallet_gain(f[i0], tau) * vel
        alive = f[i0] < sr * 0.45
        seg = a * np.exp(logenv[i0:] - logenv[i0]) * np.sin(phase[i0:] - phase[i0]) * ap[i0:]
        y[i0:] += seg[:, alive].sum(axis=1)
    return y


def save(name, y, sr=SR):
    import os
    os.makedirs(OUT, exist_ok=True)
    y = y / (np.max(np.abs(y)) + 1e-12) * 0.89
    fade = int(0.02 * sr)
    y[-fade:] *= np.linspace(1, 0, fade)
    wavfile.write(f"{OUT}/{name}.wav", sr, (y * 32767).astype(np.int16))


# 打点・収音点: 重心から少しずらした点 (全形状の内側に入る位置)
STRIKE = np.array([0.10, 0.03])
PICKUP = np.array([-0.08, -0.04])


def analyse(poly):
    r = modes(poly, N_MODES, MAX_AREA)
    v = mode_values(r, [STRIKE, PICKUP])
    return r, v[0], v[1]


def plot_shape(key, label, poly, r, path):
    m = r["mesh"]
    vv = mode_values(r, m.p.T)
    fig, axes = plt.subplots(1, 4, figsize=(10, 2.6))
    ratios = r["freqs"] / r["freqs"][0]
    for j, ax in enumerate(axes):
        ax.set_aspect("equal")
        ax.axis("off")
        if j == 0:
            ax.fill(poly[:, 0], poly[:, 1], color="#d9d4c7", ec="#333", lw=1.2)
            ax.plot(*STRIKE, "o", color="#c0392b", ms=5)
            ax.plot(*PICKUP, "s", color="#2c6fb7", ms=5)
            ax.set_title("形状 (●打点 ■収音)", fontsize=9)
        else:
            z = vv[:, j - 1]
            lim = np.abs(z).max()
            ax.tripcolor(m.p[0], m.p[1], m.t.T, z, cmap="RdBu_r", vmin=-lim, vmax=lim, shading="gouraud")
            ax.tricontour(m.p[0], m.p[1], m.t.T, z, levels=[0], colors="k", linewidths=0.6)
            ax.set_title(f"モード{j}  ×{ratios[j-1]:.2f}", fontsize=9)
    fig.tight_layout()
    fig.savefig(path, dpi=110)
    plt.close(fig)


def main():
    import os
    os.makedirs(OUT, exist_ok=True)
    plt.rcParams["font.family"] = ["Noto Sans CJK JP", "Yu Gothic", "Meiryo", "MS Gothic"]
    info = {}

    # ---- 1. 形状比較 (最低モードをC4にそろえ、音色の違いだけを聴く)
    for key, (label, anchors) in SHAPES.items():
        poly = outline(anchors)
        r, a_s, a_p = analyse(poly)
        scale = BASE_F / r["freqs"][0]
        f = r["freqs"] * scale
        y = render_static(f, a_s, a_p, 4.0, [(0.05, 1.0, 1.0)])
        save(f"shape_{key}", y)
        plot_shape(key, label, poly, r, f"{OUT}/shape_{key}.png")
        info[key] = dict(label=label, ratios=np.round(r["freqs"][:8] / r["freqs"][0], 3).tolist(),
                         raw_f0=float(r["freqs"][0]))
        print(key, info[key])

    # ---- 2. 変形: 楕円 → ピーナッツ (面積一定)。モード追跡あり
    steps = np.linspace(0, 1, 25)
    grid = np.stack(np.meshgrid(np.linspace(-0.3, 0.3, 61), np.linspace(-0.15, 0.15, 31)), -1).reshape(-1, 2)
    polys = [outline(peanut(p)) for p in steps]
    inside = np.all([Path(p).contains_points(grid) for p in polys], axis=0)
    probe = np.vstack([grid[inside], STRIKE, PICKUP])
    F, AS, AP, PH = [], [], [], []
    for poly in polys:
        r = modes(poly, N_MODES, MAX_AREA)
        v = mode_values(r, probe)
        F.append(r["freqs"]); PH.append(v[:-2]); AS.append(v[-2]); AP.append(v[-1])
    F, AS, AP = map(np.array, (F, AS, AP))
    # MAC + 周波数近さでモード対応付け (隣接ステップ間)
    perm = np.arange(N_MODES)
    Ft, ASt, APt = [F[0]], [AS[0]], [AP[0]]
    prev = PH[0]
    for k in range(1, len(steps)):
        cur = PH[k]
        num = (prev.T @ cur) ** 2
        mac = num / np.outer((prev ** 2).sum(0), (cur ** 2).sum(0))
        fdist = np.abs(np.log(Ft[-1][:, None] / F[k][None, :]))
        cost = (1 - mac) + 2.0 * fdist
        _, col = linear_sum_assignment(cost)
        Ft.append(F[k][col]); ASt.append(AS[k][col]); APt.append(AP[k][col])
        prev = cur[:, col]
    F, AS, AP = map(np.array, (Ft, ASt, APt))
    swaps = int(np.sum(np.diff(np.argsort(F, axis=1), axis=0) != 0))
    print("morph f0 range", F[:, 0].min(), F[:, 0].max(), "order changes", swaps)

    scale = BASE_F / F[0, 0]
    Fs = F * scale
    dur = 6.5
    # 2a. 鳴らしっぱなしの1打の最中に変形 (往復)
    ctrl_t = np.r_[np.linspace(0.3, 2.3, 25), np.linspace(2.3, 4.3, 25)[1:]]
    seq = lambda A: np.vstack([A, A[::-1][1:]])
    y = render_morph(ctrl_t, seq(Fs), seq(AS), seq(AP), dur, [(0.05, 1.0)])
    save("morph_one_strike", y)
    # 2b. 変形しながら繰り返し叩く
    y = render_morph(ctrl_t, seq(Fs), seq(AS), seq(AP), dur, [(t, 1.0) for t in np.arange(0.05, 4.4, 0.4)])
    save("morph_repeated", y)
    # 変形の様子の図
    fig, axes = plt.subplots(1, 5, figsize=(10, 1.6))
    for ax, k in zip(axes, [0, 6, 12, 18, 24]):
        p = polys[k]
        ax.fill(p[:, 0], p[:, 1], color="#d9d4c7", ec="#333", lw=1)
        ax.set_aspect("equal"); ax.axis("off")
        ax.set_xlim(-0.33, 0.33); ax.set_ylim(-0.12, 0.12)
    fig.tight_layout(); fig.savefig(f"{OUT}/morph_shapes.png", dpi=110); plt.close(fig)

    # ---- 3. 演奏: ピーナッツ形で短いフレーズ (形の相似スケール = 全モード同率移調)
    poly = outline(SHAPES["peanut"][1])
    r, a_s, a_p = analyse(poly)
    f = r["freqs"] * (BASE_F / r["freqs"][0])
    notes = [0, 4, 7, 12, 11, 7, 4, 2, 0, -5, 0]  # 半音
    times = np.cumsum([0.05] + [0.32] * 7 + [0.32, 0.32, 0.64])[: len(notes)]
    strikes = [(t, 2 ** (n / 12), 0.8 + 0.2 * (i % 2 == 0)) for i, (t, n) in enumerate(zip(times, notes))]
    save("phrase_peanut", render_static(f, a_s, a_p, times[-1] + 3.0, strikes))
    poly = outline(SHAPES["star"][1])
    r, a_s, a_p = analyse(poly)
    f = r["freqs"] * (BASE_F / r["freqs"][0])
    save("phrase_star", render_static(f, a_s, a_p, times[-1] + 3.0, strikes))

    json.dump(info, open(f"{OUT}/info.json", "w"), ensure_ascii=False, indent=1)


if __name__ == "__main__":
    main()
