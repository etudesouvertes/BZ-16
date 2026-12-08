"""曲面 (浅いシェル) の音を生成する。輪郭は共通 (角の丸い四角)、面の高さだけを変える。"""
import json
import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.path import Path
from scipy.optimize import linear_sum_assignment
import synth as S
from shell import shell_modes, BezierHeight
from plate import mode_values

OUT = "out"
RISE = 0.015  # 面の高低差 15mm (一辺約25cmに対して浅い)
N = 40
STRIKE = np.array([0.06, 0.035])
PICKUP = np.array([-0.05, -0.045])

outline = S.outline(S.ring(np.array([1, 1.25] * 4)))
bbox = (tuple(outline.min(0)), tuple(outline.max(0)))
g = np.linspace(0, 1, 4)
PATTERNS = {
    "flat": ("平板", np.zeros((4, 4))),
    "dome": ("ドーム", np.pad(np.ones((2, 2)), 1)),
    "saddle": ("鞍形", np.outer(1 - 2 * g, 1 - 2 * g)),
    "gutter": ("樋（円筒状）", np.outer([1, -1 / 3, -1 / 3, 1], np.ones(4))),
    "free": ("自由に彫った面", np.array([[0, 1, -1, 0], [1, -1, 1, -1], [-1, 1, -0.5, 1], [0, -1, 1, 0.5]], float)),
}
GRID = np.stack(np.meshgrid(np.linspace(bbox[0][0], bbox[1][0], 90), np.linspace(bbox[0][1], bbox[1][1], 90)), -1).reshape(-1, 2)
INSIDE = GRID[Path(outline).contains_points(GRID)]


def height(Hc, rise=RISE):
    h = BezierHeight(Hc, bbox)
    z = h.z(INSIDE[:, 0], INSIDE[:, 1])
    span = z.max() - z.min()
    return h if span == 0 else h.scaled(rise / span)


def analyse(h):
    r = shell_modes(outline, h, N, max_area=0.06 / 5000)
    v = mode_values(r, [STRIKE, PICKUP])
    return r, v[0], v[1]


def plot(label, h, r, path):
    m = r["mesh"]
    vv = mode_values(r, m.p.T)
    ratios = r["freqs"] / r["freqs"][0]
    fig, axes = plt.subplots(1, 4, figsize=(10, 2.7))
    for j, ax in enumerate(axes):
        ax.set_aspect("equal"); ax.axis("off")
        if j == 0:
            z = h.z(m.p[0], m.p[1]) * 1000
            tc = ax.tripcolor(m.p[0], m.p[1], m.t.T, z, cmap="cividis", shading="gouraud")
            if np.ptp(z) > 0:
                ax.tricontour(m.p[0], m.p[1], m.t.T, z, levels=7, colors="w", linewidths=0.4)
            ax.plot(*STRIKE, "o", color="#c0392b", ms=5); ax.plot(*PICKUP, "s", color="#2c6fb7", ms=5)
            ax.set_title("高さ (明るいほど高い)", fontsize=9)
        else:
            z = vv[:, j - 1]; lim = np.abs(z).max()
            ax.tripcolor(m.p[0], m.p[1], m.t.T, z, cmap="RdBu_r", vmin=-lim, vmax=lim, shading="gouraud")
            ax.tricontour(m.p[0], m.p[1], m.t.T, z, levels=[0], colors="k", linewidths=0.6)
            ax.set_title(f"モード{j}  ×{ratios[j-1]:.2f}", fontsize=9)
    fig.tight_layout(); fig.savefig(path, dpi=110); plt.close(fig)


def main():
    import os
    os.makedirs(OUT, exist_ok=True)
    plt.rcParams["font.family"] = ["Noto Sans CJK JP", "Yu Gothic", "Meiryo", "MS Gothic"]
    info = {}
    ref_f0 = None
    for key, (label, Hc) in PATTERNS.items():
        h = height(Hc)
        r, a_s, a_p = analyse(h)
        if ref_f0 is None:
            ref_f0 = r["freqs"][0]
        # 平板の最低モードを C4 とし、曲面でも同じ倍率を使う (曲率による音程変化も聴こえる)
        f = r["freqs"] * (S.BASE_F / ref_f0)
        S.save(f"curve_{key}", S.render_static(f, a_s, a_p, 4.0, [(0.05, 1.0, 1.0)]))
        plot(label, h, r, f"{OUT}/curve_{key}.png")
        info[key] = dict(label=label, f=np.round(f[:8], 1).tolist(),
                         ratios=np.round(r["freqs"][:8] / r["freqs"][0], 3).tolist())
        print(key, info[key])

    # 平板 → ドーム → 平板 (鳴らしたまま板を膨らませる)
    steps = np.linspace(0, 1, 21)
    dome = height(PATTERNS["dome"][1])
    probe = np.vstack([INSIDE[::3], STRIKE, PICKUP])
    F, AS, AP, PH = [], [], [], []
    for k in steps:
        r = shell_modes(outline, dome.scaled(k), N, max_area=0.06 / 5000)
        v = mode_values(r, probe)
        F.append(r["freqs"]); PH.append(v[:-2]); AS.append(v[-2]); AP.append(v[-1])
    F, AS, AP = map(np.array, (F, AS, AP))
    Ft, ASt, APt, prev = [F[0]], [AS[0]], [AP[0]], PH[0]
    for k in range(1, len(steps)):
        cur = PH[k]
        mac = (prev.T @ cur) ** 2 / np.outer((prev ** 2).sum(0), (cur ** 2).sum(0))
        cost = (1 - mac) + 2.0 * np.abs(np.log(Ft[-1][:, None] / F[k][None, :]))
        _, col = linear_sum_assignment(cost)
        Ft.append(F[k][col]); ASt.append(AS[k][col]); APt.append(AP[k][col]); prev = cur[:, col]
    F, AS, AP = map(np.array, (Ft, ASt, APt))
    Fs = F * (S.BASE_F / F[0, 0])
    ctrl_t = np.r_[np.linspace(0.3, 2.3, 21), np.linspace(2.3, 4.3, 21)[1:]]
    seq = lambda A: np.vstack([A, A[::-1][1:]])
    S.save("curve_morph_one_strike", S.render_morph(ctrl_t, seq(Fs), seq(AS), seq(AP), 6.5, [(0.05, 1.0)]))
    S.save("curve_morph_repeated", S.render_morph(ctrl_t, seq(Fs), seq(AS), seq(AP), 6.5,
                                                  [(t, 1.0) for t in np.arange(0.05, 4.4, 0.4)]))
    info["morph"] = dict(f_low_flat=np.round(Fs[0, :6], 1).tolist(), f_low_dome=np.round(Fs[-1, :6], 1).tolist())
    print("morph", info["morph"])
    json.dump(info, open(f"{OUT}/curve_info.json", "w"), ensure_ascii=False, indent=1)


if __name__ == "__main__":
    main()
