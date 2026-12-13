"""棒の有限要素法の照合。python/ で実行: python rod/verify_rod.py"""
import os, sys
sys.path.insert(0, os.path.dirname(__file__))
import numpy as np
import rodfem as R


def classify(geo, X):
    """モードの種類 (まっすぐな棒): 変位・回転のエネルギーの割合で、上下・左右の曲げ・ねじれ・伸び。"""
    n = X.shape[0] // 6
    Y = X.reshape(n, 6, -1)
    out = []
    for i in range(X.shape[1]):
        e = (Y[:, :, i] ** 2).sum(0)
        u, v, w, tx = e[0], e[1], e[2], e[3]
        trans = u + v + w
        if tx * 1e-4 > trans:  # 回転だけ大きい → ねじれ
            out.append("tors")
        else:
            out.append(["axial", "bend-y", "bend-z"][int(np.argmax([u, v, w]))])
    return out


def main():
    beta = np.array([4.7300, 7.8532, 10.9956, 14.1372, 17.2788])  # 両端自由の梁
    print("== まっすぐな丸い棒 (鋼、0.6 m、直径 8 mm、楕円 0)")
    for n in (50, 100, 200, 400):
        geo = R.rod("straight", L=0.6, d=0.008, n=n, ellip=0.0)
        f, X, M, sec = R.modes(geo, 40)
        kinds = classify(geo, X)
        fb = [x for x, k in zip(f, kinds) if k == "bend-z"][:5]
        E, rho = R.STEEL["E"], R.STEEL["rho"]
        r = 0.004; A = np.pi * r * r; I = np.pi * r ** 4 / 4
        th = beta ** 2 / (2 * np.pi * 0.6 ** 2) * np.sqrt(E * I / (rho * A))
        err = (np.array(fb) / th - 1) * 100
        print(f"  n={n:3d}  曲げ {np.round(fb, 1)} Hz  理論との差 % {np.round(err, 3)}  ({sec * 1000:.0f} ms)")
    geo = R.rod("straight", L=0.6, d=0.008, n=200, ellip=0.0)
    f, X, M, _ = R.modes(geo, 60)
    kinds = classify(geo, X)
    G = R.STEEL["E"] / (2 * (1 + R.STEEL["nu"]))
    ft = [x for x, k in zip(f, kinds) if k == "tors"][:2]
    fa = [x for x, k in zip(f, kinds) if k == "axial"][:2]
    print(f"  ねじれ {np.round(ft, 1)}  理論 {np.round([k / 1.2 * np.sqrt(G / R.STEEL['rho']) for k in (1, 2)], 1)}")
    print(f"  伸び   {np.round(fa, 1)}  理論 {np.round([k / 1.2 * np.sqrt(R.STEEL['E'] / R.STEEL['rho']) for k in (1, 2)], 1)}")

    print("== 円い輪 (曲率一定で 360°、鋼、周長 0.6 m)")
    # 輪は両端が自由な開いた輪 (1 周の曲線の端がつながっていない) になるので、閉じた輪の理論とは比べられない。
    # 代わりに、閉じた輪を作るため両端の 6 自由度を結ぶ (同じ点・同じ向き)。
    n = 240
    L = 0.6
    ds = L / n
    k = np.full(n, 2 * np.pi / L)
    nodes, frames = R.curve_frames(k, np.zeros(n), ds)
    r = 0.004; A = np.pi * r * r; I = np.pi * r ** 4 / 4
    geo = dict(nodes=nodes, frames=frames, sec=np.tile([A, I, I, 2 * I, 2 * I], (n, 1)), mat=R.STEEL)
    K, M = R.assemble(nodes, frames, geo["sec"], R.STEEL)
    # 最後の節点の自由度を最初の節点に重ねる
    ndof = K.shape[0]
    P = np.zeros((ndof, ndof - 6))
    P[: ndof - 6, :] = np.eye(ndof - 6)
    P[ndof - 6:, :6] = np.eye(6)
    import scipy.sparse as sp
    P = sp.csc_matrix(P)
    f, X = R.solve(P.T @ K @ P, P.T @ M @ P, 16)
    Rr = L / (2 * np.pi)
    E, rho, nu = R.STEEL["E"], R.STEEL["rho"], R.STEEL["nu"]
    c = np.sqrt(E * I / (rho * A * Rr ** 4)) / (2 * np.pi)
    ns = np.arange(2, 7)
    inplane = c * ns * (ns ** 2 - 1) / np.sqrt(ns ** 2 + 1)
    outplane = c * ns * (ns ** 2 - 1) / np.sqrt(ns ** 2 + 1 + nu)
    th = np.sort(np.r_[inplane, outplane])
    th2 = np.repeat(th, 2)  # どちらも縮退した対
    print("  FEM ", np.round(f[:12], 1))
    print("  理論", np.round(th2[:12], 1))
    print("  差 %", np.round((f[:12] / th2[:12] - 1) * 100, 2))

    print("== 形ごとの計算時間・最低の 6 モード (鋼 0.6 m、直径 8 mm、200 要素)")
    for name in R.ROD_SHAPES:
        geo = R.rod(name, 1.0)
        span = geo["nodes"].max(0) - geo["nodes"].min(0)
        f, X, M, sec = R.modes(geo, 40)
        print(f"  {name:9s} 外形 {np.round(span * 100, 1)} cm  {sec * 1000:5.0f} ms  比 {np.round(f[:6] / f[0], 3)}  f1 {f[0]:.1f} Hz")

    print("== まっすぐな長方形の棒 (アルミ 0.4×0.05×0.02 m) の上下の曲げの比、裏の削り")
    for depth in (0.0, 0.3, 0.5, 0.7):
        geo = R.bar(depth=depth)
        f, X, M, sec = R.modes(geo, 30)
        kinds = classify(geo, X)
        fz = np.array([x for x, k in zip(f, kinds) if k == "bend-z"][:4])
        print(f"  depth {depth:.1f}  比 {np.round(fz / fz[0], 3)}  f1 {fz[0]:.1f} Hz")


if __name__ == "__main__":
    main()
