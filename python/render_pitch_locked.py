"""ピーナッツ変形の「音程固定」版 (morph_pitch_locked.wav) を生成する。"""
import numpy as np
from scipy.optimize import linear_sum_assignment
from matplotlib.path import Path
import synth as S

steps = np.linspace(0, 1, 25)
grid = np.stack(np.meshgrid(np.linspace(-0.3, 0.3, 61), np.linspace(-0.15, 0.15, 31)), -1).reshape(-1, 2)
polys = [S.outline(S.peanut(p)) for p in steps]
inside = np.all([Path(p).contains_points(grid) for p in polys], axis=0)
probe = np.vstack([grid[inside], S.STRIKE, S.PICKUP])
F, AS, AP, PH = [], [], [], []
for poly in polys:
    r = S.modes(poly, S.N_MODES, S.MAX_AREA)
    v = S.mode_values(r, probe)
    F.append(r["freqs"]); PH.append(v[:-2]); AS.append(v[-2]); AP.append(v[-1])
F, AS, AP = map(np.array, (F, AS, AP))
Ft, ASt, APt, prev = [F[0]], [AS[0]], [AP[0]], PH[0]
for k in range(1, len(steps)):
    cur = PH[k]
    mac = (prev.T @ cur) ** 2 / np.outer((prev ** 2).sum(0), (cur ** 2).sum(0))
    cost = (1 - mac) + 2 * np.abs(np.log(Ft[-1][:, None] / F[k][None, :]))
    _, col = linear_sum_assignment(cost)
    Ft.append(F[k][col]); ASt.append(AS[k][col]); APt.append(AP[k][col]); prev = cur[:, col]
F, AS, AP = map(np.array, (Ft, ASt, APt))
Fs = F * (S.BASE_F / F[:, :1])  # 各時点で最低モードを C4 に固定
ctrl_t = np.r_[np.linspace(0.3, 2.3, 25), np.linspace(2.3, 4.3, 25)[1:]]
seq = lambda A: np.vstack([A, A[::-1][1:]])
S.save("morph_pitch_locked", S.render_morph(ctrl_t, seq(Fs), seq(AS), seq(AP), 6.5, [(0.05, 1.0)]))
