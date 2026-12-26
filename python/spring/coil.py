"""コイルばねの固有振動 (試作)。rod/rodfem.py の梁の要素で、巻いた針金を両端固定で解く。
結果 (周波数・叩く点と端のモード値) は out/spring/<名前>.npz に置く。python/ で実行: python spring/coil.py <名前>"""
import os, sys, time
sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "rod"))
import numpy as np
import scipy.sparse.linalg as spla
import rodfem as R

OUT = os.path.join(os.path.dirname(__file__), "..", "..", "out", "spring")
FMAX = 12000.0
PER_TURN = 24
# 名前: (針金の直径 m, コイルの直径 m (針金の中心), 巻き数, ピッチ角 度)
COILS = {"small": (0.0012, 0.012, 90, 10), "medium": (0.003, 0.030, 60, 10), "large": (0.008, 0.080, 25, 8)}


def geometry(d, D, turns, pitch, per_turn=PER_TURN):
    a = np.radians(pitch)
    n = turns * per_turn
    length = turns * np.pi * D / np.cos(a)
    k, t = np.cos(a) ** 2 / (D / 2), np.sin(a) * np.cos(a) / (D / 2)
    nodes, frames = R.curve_frames(np.full(n, k), np.full(n, t), length / n)
    r = d / 2
    I = np.pi * r ** 4 / 4
    return dict(nodes=nodes, frames=frames, sec=np.tile([np.pi * r * r, I, I, 2 * I, 2 * I], (n, 1)), mat=R.STEEL), length


def axial_theory(d, D, turns):
    """両端固定の縦の (伸び縮みの) 最低の高さ。隙間の小さいばねの式。"""
    G = R.STEEL["E"] / (2 * (1 + R.STEEL["nu"]))
    return d / (2 * np.pi * D * D * turns) * np.sqrt(G / (2 * R.STEEL["rho"]))


def analyse(name, fmax=FMAX, per_turn=PER_TURN):
    d, D, turns, pitch = COILS[name]
    geo, length = geometry(d, D, turns, pitch, per_turn)
    K, M = R.assemble(geo["nodes"], geo["frames"], geo["sec"], geo["mat"])
    nd = K.shape[0]
    free = np.arange(6, nd - 6)
    # 必要な数の見積もり: 曲げ 2 向き + ねじれ + 伸び
    c = np.sqrt(R.STEEL["E"] / R.STEEL["rho"])
    count = int(2 * length / np.pi * np.sqrt(2 * np.pi * fmax / (c * d / 4)) + 2 * length * fmax * (1 / c + 1 / (0.62 * c))) + 30 + int(1.7 * turns)  # 巻くとモードが増える (check.py で数を確かめた)
    t0 = time.perf_counter()
    lam, X = spla.eigsh(K[free][:, free], k=count, M=M[free][:, free], sigma=0.0, which="LM", tol=1e-8)
    o = np.argsort(lam)
    f, X = np.sqrt(lam[o]) / (2 * np.pi), X[:, o]
    sec = time.perf_counter() - t0
    keep = f < fmax
    top = f[-1]
    f, X = f[keep], X[:, keep]
    # 端 (固定した所) にかかる力: 接触マイクや、ばねを留めた鉄板に伝わる分
    ends = np.stack([(K[i][:, free] @ X) for i in ([0, 1, 2], [nd - 6, nd - 5, nd - 4])])
    axis = geo["nodes"][-1] - geo["nodes"][0]
    axis /= np.linalg.norm(axis)
    full = np.zeros((nd, X.shape[1]))
    full[free] = X
    disp = full.reshape(-1, 6, X.shape[1])[:, :3]  # 節点 × xyz × モード
    # 軸の向き・径の向きの成分 (径の向き = コイルの外側)
    mid = geo["nodes"]
    N = np.concatenate([geo["frames"][:, 1], geo["frames"][-1:, 1]])
    ax = np.einsum("k,nkm->nm", axis, disp)
    rad = np.einsum("nk,nkm->nm", -N, disp)
    side = np.cross(axis, [0.0, 1.0, 0.0]); side /= np.linalg.norm(side)
    basis = np.stack([axis, side, np.cross(axis, side)])
    ends = np.einsum("ck,ekm->ecm", basis, ends)
    return dict(f=f, ends=ends, ax=ax, rad=rad, disp=disp, length=length, span=np.linalg.norm(mid[-1] - mid[0]), top=top, sec=sec)


def solve(name):
    d, D, turns, pitch = COILS[name]
    r = analyse(name)
    f, ends, ax, rad, disp, length, top, sec = (r[k] for k in ("f", "ends", "ax", "rad", "disp", "length", "top", "sec"))
    os.makedirs(OUT, exist_ok=True)
    np.savez(os.path.join(OUT, name + ".npz"), f=f, ends=ends, ax=ax.astype(np.float32), rad=rad.astype(np.float32), turns=turns)
    # 縦の最低モード: 動きのほとんどが軸の向きのもの
    share = (ax ** 2).sum(0) / (disp ** 2).sum((0, 1))
    i = int(np.argmax(share[:20] > 0.6))
    print(f"{name}: wire {length:.2f} m, coil {r["span"]:.2f} m, {len(f)} modes < {FMAX:.0f} Hz (solved to {top:.0f}), "
          f"{sec:.0f} s; lowest {f[0]:.1f} Hz; axial {f[i]:.2f} Hz (theory {axial_theory(d, D, turns):.2f})", flush=True)


if __name__ == "__main__":
    solve(sys.argv[1])
