"""棒の有限要素法 (試作)。3 次元の梁の要素 (Euler–Bernoulli、1 節点 6 自由度) で、まっすぐな棒・曲がった棒の
固有振動を求める。両端は自由 (剛体モード 6 個は個数で除く)。

棒の形:
- まっすぐな棒 (`bar`): 長方形の断面。厚さを場所で変えられる (裏の削り)。
- 曲がった棒 (`rod`): 丸い断面。中心の線を曲率 κ(s) と捩率 τ(s) で決める (Frenet の式を積分)。
  変形量 t で κ・τ を t 倍にすると、長さを保ったまま「まっすぐ → 曲げた形」と連続に動く (針金を曲げるのと同じ)。
"""
import time
import numpy as np
import scipy.sparse as sp
import scipy.sparse.linalg as spla
from scipy.spatial.transform import Rotation

STEEL = dict(E=200e9, rho=7850.0, nu=0.29)
ALU = dict(E=70e9, rho=2700.0, nu=0.33)
N_RIGID = 6


# ---------------------------------------------------------------- 要素
def local_matrices(L, E, G, rho, A, Iy, Iz, J, Ip):
    """局所座標の要素の剛性・質量 (12×12)。自由度の順: 節点ごとに u v w θx θy θz。
    v (y 方向) は Iz、w (z 方向) は Iy で曲がる。"""
    K = np.zeros((12, 12))
    M = np.zeros((12, 12))
    # 伸び
    for (a, b), s in zip([(0, 0), (0, 6), (6, 0), (6, 6)], [1, -1, -1, 1]):
        K[a, b] += s * E * A / L
        M[a, b] += rho * A * L / 6 * (2 if a == b else 1)
    # ねじれ
    for (a, b), s in zip([(3, 3), (3, 9), (9, 3), (9, 9)], [1, -1, -1, 1]):
        K[a, b] += s * G * J / L
        M[a, b] += rho * Ip * L / 6 * (2 if a == b else 1)
    kb = np.array([[12, 6 * L, -12, 6 * L], [6 * L, 4 * L * L, -6 * L, 2 * L * L],
                   [-12, -6 * L, 12, -6 * L], [6 * L, 2 * L * L, -6 * L, 4 * L * L]]) / L ** 3
    mb = np.array([[156, 22 * L, 54, -13 * L], [22 * L, 4 * L * L, 13 * L, -3 * L * L],
                   [54, 13 * L, 156, -22 * L], [-13 * L, -3 * L * L, -22 * L, 4 * L * L]]) * rho * A * L / 420
    # xy 面の曲げ (v, θz)
    ix = [1, 5, 7, 11]
    K[np.ix_(ix, ix)] += E * Iz * kb
    M[np.ix_(ix, ix)] += mb
    # xz 面の曲げ (w, θy)。θy = −dw/dx なので回転の符号を反転
    ix = [2, 4, 8, 10]
    S = np.diag([1, -1, 1, -1])
    K[np.ix_(ix, ix)] += E * Iy * S @ kb @ S
    M[np.ix_(ix, ix)] += S @ mb @ S
    return K, M


def assemble(nodes, frames, sec, mat):
    """nodes: (n+1, 3)、frames: 要素ごとの局所軸 (n, 3, 3) の行 = ex, ey, ez、sec: 要素ごとの (A, Iy, Iz, J, Ip)。"""
    E, rho, nu = mat["E"], mat["rho"], mat["nu"]
    G = E / (2 * (1 + nu))
    ne = len(frames)
    ndof = (ne + 1) * 6
    rows, cols, kv, mv = [], [], [], []
    for e in range(ne):
        L = np.linalg.norm(nodes[e + 1] - nodes[e])
        Kl, Ml = local_matrices(L, E, G, rho, *sec[e])
        T = np.kron(np.eye(4), frames[e])
        Kg = T.T @ Kl @ T
        Mg = T.T @ Ml @ T
        idx = np.r_[e * 6:e * 6 + 12]
        r, c = np.meshgrid(idx, idx, indexing="ij")
        rows.append(r.ravel()); cols.append(c.ravel()); kv.append(Kg.ravel()); mv.append(Mg.ravel())
    rows, cols = np.concatenate(rows), np.concatenate(cols)
    K = sp.csc_matrix((np.concatenate(kv), (rows, cols)), shape=(ndof, ndof))
    M = sp.csc_matrix((np.concatenate(mv), (rows, cols)), shape=(ndof, ndof))
    return K, M


def solve(K, M, n_modes=40):
    """弾性モード n_modes 個 (剛体モード 6 個を除く)。固有ベクトルは質量正規化。"""
    k = n_modes + N_RIGID
    lam, X = spla.eigsh(K, k=k, M=M, sigma=-(2 * np.pi * 5.0) ** 2, which="LM", tol=1e-10)
    o = np.argsort(lam)
    lam, X = lam[o][N_RIGID:], X[:, o][:, N_RIGID:]
    return np.sqrt(np.maximum(lam, 0)) / (2 * np.pi), X


# ---------------------------------------------------------------- 形
def bar(L=0.40, b=0.05, h0=0.02, n=200, depth=0.0, width=0.6, mat=ALU):
    """まっすぐな長方形の棒。裏の削り: 中央の幅 width·L の範囲で厚さを h0·(1 − depth·(1 − u²)²) に (u は −1〜1)。"""
    xs = np.linspace(0, L, n + 1)
    nodes = np.c_[xs, np.zeros(n + 1), np.zeros(n + 1)]
    xm = (xs[:-1] + xs[1:]) / 2
    u = (xm - L / 2) / (width * L / 2)
    h = h0 * (1 - depth * np.where(np.abs(u) < 1, (1 - u * u) ** 2, 0))
    frames = np.repeat(np.eye(3)[None], n, axis=0)  # ex = 長さ、ey = 幅、ez = 厚さ (上)
    sec = []
    for hh in h:
        A = b * hh
        Iy = b * hh ** 3 / 12  # z 方向 (上下) の曲げ
        Iz = hh * b ** 3 / 12  # y 方向 (左右) の曲げ
        s, l = min(b, hh), max(b, hh)
        J = s ** 3 * l * (1 / 3 - 0.21 * s / l * (1 - s ** 4 / (12 * l ** 4)))
        sec.append((A, Iy, Iz, J, Iy + Iz))
    return dict(nodes=nodes, frames=frames, sec=np.array(sec), mat=mat, s=np.r_[0, np.cumsum(np.diff(xs))], profile=h)


def curve_frames(kappa, tau, ds, F0=None):
    """曲率・捩率 (要素ごと) から中心の線と局所軸を作る。局所軸の行: T (接線)、N、B。"""
    n = len(kappa)
    F = np.eye(3) if F0 is None else F0.copy()  # 行: T, N, B
    frames = np.zeros((n, 3, 3))
    nodes = np.zeros((n + 1, 3))
    for e in range(n):
        # 要素の半分だけ回してから要素の向きにし、残り半分を回す (中点の向き)
        w = tau[e] * F[0] + kappa[e] * F[2]  # Darboux ベクトル (大域座標)
        R = Rotation.from_rotvec(w * ds / 2).as_matrix()
        Fm = F @ R.T
        frames[e] = Fm
        nodes[e + 1] = nodes[e] + Fm[0] * ds
        F = Fm @ R.T
    return nodes, frames


def bump(s, s0, w):
    """s0 を中心、幅 w の滑らかな山 (面積 1)。"""
    u = (s - s0) / (w / 2)
    return np.where(np.abs(u) < 1, (1 + np.cos(np.pi * u)) / w, 0.0)


ROD_SHAPES = {
    # 名前: (説明, κ(s)・τ(s) を返す関数 (s は 0〜L))
    "straight": "まっすぐ",
    "u": "U 字 (音叉)",
    "triangle": "三角 (2 か所で 120° 曲げる)",
    "helix": "らせん (3 巻き)",
    "free": "自由な曲線",
}


def rod_curvature(name, s, L):
    z = np.zeros_like(s)
    if name == "straight":
        return z, z
    if name == "u":  # 中央の 30% で 180° 曲げる
        return np.pi * bump(s, L / 2, 0.3 * L), z
    if name == "triangle":  # 1/3・2/3 で 120° ずつ (角の丸み 3 cm)
        w = 0.03
        return (2 * np.pi / 3) * (bump(s, L / 3, w) + bump(s, 2 * L / 3, w)), z
    if name == "helix":  # 3 巻き、ピッチ角 15°
        turns, pitch = 3, np.radians(15)
        R = L * np.cos(pitch) / (2 * np.pi * turns)
        k = np.cos(pitch) ** 2 / R
        t = np.sin(pitch) * np.cos(pitch) / R
        return k + z, t + z
    if name == "free":  # 決まった乱数の滑らかな曲線
        rng = np.random.default_rng(7)
        k = z.copy(); t = z.copy()
        for _ in range(4):
            k += rng.uniform(1, 4) * np.pi * bump(s, rng.uniform(0.15, 0.85) * L, rng.uniform(0.1, 0.25) * L) * rng.choice([-1, 1])
            t += rng.uniform(2, 8) * bump(s, rng.uniform(0.15, 0.85) * L, rng.uniform(0.1, 0.3) * L) * rng.choice([-1, 1])
        return k, t
    raise ValueError(name)


def rod(name="straight", amount=1.0, L=0.60, d=0.008, n=200, mat=STEEL, ellip=0.01):
    """丸い断面の棒。amount (0〜1) で曲率・捩率を縮める (0 = まっすぐ)。
    ellip: 断面を少しだけ楕円に (Iy/Iz = (1+e)/(1−e))。まっすぐな丸い棒の 2 方向の曲げのモードの縮退を解き、追跡を安定させる。"""
    ds = L / n
    sm = (np.arange(n) + 0.5) * ds
    k, t = rod_curvature(name, sm, L)
    F0 = np.array([[1, 0, 0], [0, 1, 0], [0, 0, 1.0]])
    nodes, frames = curve_frames(k * amount, t * amount, ds, F0)
    r = d / 2
    A = np.pi * r * r
    I = np.pi * r ** 4 / 4
    sec = np.tile([A, I * (1 + ellip), I * (1 - ellip), 2 * I, 2 * I], (n, 1))
    return dict(nodes=nodes, frames=frames, sec=sec, mat=mat, s=np.r_[0, np.cumsum(np.full(n, ds))])


def modes(geo, n_modes=40):
    K, M = assemble(geo["nodes"], geo["frames"], geo["sec"], geo["mat"])
    t0 = time.perf_counter()
    f, X = solve(K, M, n_modes)
    return f, X, M, time.perf_counter() - t0


def point_value(geo, X, s, direction):
    """長さの位置 s の点の、方向 direction (大域の単位ベクトル、または 'N'/'B'/'T' などの局所軸の組み合わせ) の
    モード値 (変位)。節点の間は線形補間。"""
    sn = geo["s"]
    e = int(np.clip(np.searchsorted(sn, s) - 1, 0, len(sn) - 2))
    a = (s - sn[e]) / (sn[e + 1] - sn[e])
    d = np.asarray(direction, float)
    if d.shape == (3,) and np.isclose(np.linalg.norm(d), 1):
        pass
    U0 = X[e * 6:e * 6 + 3]
    U1 = X[(e + 1) * 6:(e + 1) * 6 + 3]
    U = (1 - a) * U0 + a * U1  # (3, n_modes)
    return d @ U


def local_dir(geo, s, coeff):
    """局所軸 (T, N, B) の係数から大域の方向 (正規化)。"""
    sn = geo["s"]
    e = int(np.clip(np.searchsorted(sn, s) - 1, 0, len(sn) - 2))
    v = np.asarray(coeff, float) @ geo["frames"][e]
    return v / np.linalg.norm(v)
