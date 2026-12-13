"""棒の表を data/tables_rod/ に書き出す (プラグイン・C++ のツール用)。python/ で実行: python rod/export_rod_tables.py

形式は data/tables と同じ (ShapeTable が読む): tables.json と 軸ごとの <軸>.bin
(float32 LE: freqs[S][M]、sigma[S][M]、values[S][G][M]、G = ny × nx)。
- 格子は棒に沿った 3 列 (ny = 3、nx = 121)。x は棒の長さを −0.12〜0.12 m に写した「仮の座標」
  (プラグインの位置の座標の範囲に収めるため)。y は「どの向きの変位か」を選ぶ行 (y = 0, dx, 2·dx):
  行 0 = 打点・弓の向き (Bar は上下、Rod は局所軸 N・B の斜め (0.6, 0.8))、行 1 = 収音点 L の向き、行 2 = 収音点 R の向き。
  収音点の向きと位置は形ごとに選ぶ (PICKUPS。行 0 の向きでは拾いの弱いモードが残る形があるため)。
- 周波数は段ごとに、いちばん低いモードを flat_f0 (= 261.63 Hz、C4) にそろえる (形で音程を変えず、倍音の並びだけ変える。
  ドラムヘッドの張力と同じ扱い)。プラグインの倍率は 1。
- 軸: bar (まっすぐな長方形の棒、Shape = 裏の削り 0〜1、11 段)、straight・fork・triangle・helix・wire
  (丸い棒。形は 1 つなので 11 段とも同じ)。
- その向きで動かないモード (まっすぐな棒の横の曲げ・ねじれ・伸び) は除く。40 個に満たない分は鳴らないモード
  (周波数 1e6 Hz、値 0) で埋める。
- 画面用の形: rod_geom.json (Rod は中心の線の 3 次元の点、Bar は段ごとの厚さの分布)。"""
import json, os, sys, time
sys.path.insert(0, os.path.dirname(__file__))
import numpy as np
import rodfem as R

ROOT = os.path.join(os.path.dirname(__file__), "..", "..")
OUT = os.path.join(ROOT, "data", "tables_rod")
C4 = 261.63
N_MODES = 40
N_STEPS = 11
NX = 121
X0, X1 = -0.12, 0.12
ROD_AXES = [("straight", "straight"), ("fork", "u"), ("triangle", "triangle"), ("helix", "helix"), ("wire", "free")]
ROD_DIR = (0, 0.6, 0.8)
BAR_DIR = (0, 0, 1)
UNUSED_F = 1e6
NY = 3
# 弓・フィードバックで鳴らすモード (表の番号。plugin/Source/Engine.h の kBowModesRod と同じ)。収音点の向きを選ぶ評価に使う
BOW_MODES = {"straight": [0, 2, 5], "fork": [0, 1, 4], "triangle": [0, 3, 5], "helix": [1, 10, 14], "wire": [0, 4, 6]}
# 収音点の位置 (長さの割合)。Engine.h の RodPositions と同じ値にする。Wire の L は端では弱いモードが残るので 0.175
PICKUPS = {"straight": (0.995, 0.005), "fork": (0.995, 0.005), "triangle": (0.995, 0.005), "helix": (0.995, 0.005),
           "wire": (0.175, 0.005)}


def line_values(geo, X, coeff):
    """棒に沿った NX 点の、局所軸の向き coeff のモード値 (NX, モード)。"""
    L = geo["s"][-1]
    out = np.zeros((NX, X.shape[1]))
    for i, s in enumerate(np.linspace(0, L, NX)):
        out[i] = R.point_value(geo, X, s, R.local_dir(geo, s, coeff))
    return out


def bar_axis():
    """裏の削り 0〜1 (深さ 0.65·k、幅 0.8)。上下の曲げのモードだけを、段ごとに低い順に (1 次元なので順番は入れ替わらない)。"""
    F = np.full((N_STEPS, N_MODES), UNUSED_F)
    V = np.zeros((N_STEPS, NY, NX, N_MODES))
    profiles = []
    prev = None
    for si, k in enumerate(np.linspace(0, 1, N_STEPS)):
        geo = R.bar(depth=0.65 * k, width=0.8)
        f, X, M, _ = R.modes(geo, 60)
        # 上下の向きに動くモードだけ (中心線の上の振れで判定。横の曲げ・ねじれ・伸びは 0)
        vals = line_values(geo, X, BAR_DIR)
        amp = np.abs(vals).max(0)
        vert = np.where(amp > 1e-3 * amp.max())[0]
        f, vals = f[vert], vals[:, vert]
        if prev is not None:  # 符号を前の段にそろえる (形が近いので値の内積で)
            m = min(prev.shape[1], vals.shape[1])
            s = np.sign((prev[:, :m] * vals[:, :m]).sum(0))
            s[s == 0] = 1
            vals[:, :m] *= s
        prev = vals
        m = min(N_MODES, len(f))
        scale = C4 / f[0]
        F[si, :m] = f[:m] * scale
        V[si, :, :, :m] = vals[None, :, :m]  # 3 行とも上下の向き
        profiles.append((geo["profile"] / geo["profile"].max()).tolist())
    return F, V, dict(kind="bar", length=0.40, width=0.05, thickness=0.02, profiles=profiles, n_used=int(m))


# 断面の楕円 (0.3%)。1% では、まっすぐな棒の曲げの対が約 17 セント離れ、弓がもう片方に移って音程がずれた (edgecheck rod)
ROD_ELLIP = 0.003


def pickup_dir(geo, X, s, want, ref):
    """位置 s で、モード want の値 (行 0 の向きの棒全体の最大 ref に対する比) の最小が最大になる向き (大域)。
    行 0 の向きとの差が 0.05 未満なら行 0 の向きのまま (変えても得がない形は今の音を保つ)。"""
    U = R.point_value(geo, X, s, np.eye(3))[:, want]
    g = np.random.default_rng(0).normal(size=(4000, 3))
    g /= np.linalg.norm(g, axis=1)[:, None]
    sc = (np.abs(g @ U) / ref).min(1)
    d0 = R.local_dir(geo, s, ROD_DIR)
    s0 = (np.abs(d0 @ U) / ref).min()
    b = int(np.argmax(sc))
    return (g[b], sc[b], s0) if sc[b] > s0 + 0.05 else (d0, s0, s0)


def rod_axis(name, shape):
    geo = R.rod(shape, 1.0, ellip=ROD_ELLIP)
    f, X, M, _ = R.modes(geo, 70)
    vals = line_values(geo, X, ROD_DIR)
    amp = np.abs(vals).max(0)
    keep = np.where(amp > 1e-3 * amp.max())[0][:N_MODES]
    F = np.full((N_STEPS, N_MODES), UNUSED_F)
    V = np.zeros((N_STEPS, NY, NX, N_MODES))
    m = len(keep)
    F[:, :m] = f[keep] * C4 / f[keep][0]
    V[:, 0, :, :m] = vals[:, keep][None]
    want = keep[sorted(set([0] + BOW_MODES[name]))]
    ref = np.abs(vals[:, want]).max(0)
    L = geo["s"][-1]
    picks = {}
    for row, (tag, frac) in enumerate(zip("LR", PICKUPS[name]), 1):
        d, sc, s0 = pickup_dir(geo, X, frac * L, want, ref)
        for i, s in enumerate(np.linspace(0, L, NX)):  # 行全体をその向きで (使うのは収音点の所だけ)
            V[:, row, i, :m] = R.point_value(geo, X, s, d)[keep][None]
        picks[tag] = dict(at=frac, direction=np.round(d, 4).tolist(), min_ratio=round(float(sc), 3), min_ratio_row0=round(float(s0), 3))
    pts = geo["nodes"][::max(1, len(geo["nodes"]) // 80)]
    return F, V, dict(kind="rod", shape=shape, points=np.round(pts - pts.mean(0), 5).tolist(), n_used=int(m),
                      dropped=int(70 - len(np.where(amp > 1e-3 * amp.max())[0])), pickups=picks)


def main():
    os.makedirs(OUT, exist_ok=True)
    t0 = time.time()
    geom = {}
    axes = [("bar", bar_axis)] + [(name, lambda n=name, s=shape: rod_axis(n, s)) for name, shape in ROD_AXES]
    for name, fn in axes:
        F, V, g = fn()
        sigma = 1.2 + 1.75e-6 * np.minimum(F, 1e5) ** 2
        raw = np.concatenate([F.ravel(), sigma.ravel(), V.ravel()]).astype("<f4")
        raw.tofile(os.path.join(OUT, name + ".bin"))
        geom[name] = g
        used = F[0] < UNUSED_F
        print(f"{name:9s} modes {used.sum():2d}  ratios {np.round(F[0, :6] / F[0, 0], 3)}"
              + (f"  (k=1: {np.round(F[-1, :4] / F[-1, 0], 3)})" if name == "bar" else "")
              + "".join(f"  {t} {p['at']} min {p['min_ratio_row0']}->{p['min_ratio']}" for t, p in g.get("pickups", {}).items()))
    head = {
        "kind": "rod",
        "version": 1,
        "n_modes": N_MODES,
        "n_steps": N_STEPS,
        "axes": [a for a, _ in axes],
        "flat_f0": C4,
        "note": "rows along the rod (x: rod length mapped to -0.12..0.12 m; y row 0 = strike/bow direction, 1 = pickup L, 2 = pickup R). See python/rod/export_rod_tables.py",
        "direction": {"bar": BAR_DIR, "rod": ROD_DIR},
        "grid": {"x0": X0, "y0": 0.0, "dx": (X1 - X0) / (NX - 1), "nx": NX, "ny": NY},
    }
    with open(os.path.join(OUT, "tables.json"), "w", encoding="utf-8") as f:
        json.dump(head, f, indent=1)
    with open(os.path.join(OUT, "rod_geom.json"), "w", encoding="utf-8") as f:
        json.dump(geom, f)
    print(f"-> {OUT} ({time.time() - t0:.1f} s)")


if __name__ == "__main__":
    main()
