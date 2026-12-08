"""ベジェ輪郭の自由平板 → FEM固有値解析 → モード合成 の最小プロトタイプ。

板曲げ: Kirchhoff板, Morley要素 (scikit-fem)。境界条件は全周自由 (吊り下げた板を叩くイメージ)。
"""
import numpy as np
import scipy.sparse.linalg as sla
import triangle
from skfem import MeshTri, Basis, ElementTriMorley, BilinearForm, asm
from skfem.helpers import dd, ddot, trace, eye

# 材質: アルミ板
E, NU, RHO, H = 70e9, 0.33, 2700.0, 0.004


# ---------------------------------------------------------------- 形状
def bezier_outline(ctrl, n_per_seg=60):
    """閉じた3次ベジェ曲線列。ctrl は (3*nseg, 2): [P0, C1, C2, P1, C1, C2, P2, ...] の循環列。"""
    ctrl = np.asarray(ctrl, float)
    nseg = len(ctrl) // 3
    t = np.linspace(0, 1, n_per_seg, endpoint=False)[:, None]
    pts = []
    for s in range(nseg):
        p0, c1, c2 = ctrl[3 * s], ctrl[3 * s + 1], ctrl[3 * s + 2]
        p1 = ctrl[(3 * s + 3) % len(ctrl)]
        pts.append((1 - t) ** 3 * p0 + 3 * (1 - t) ** 2 * t * c1 + 3 * (1 - t) * t ** 2 * c2 + t ** 3 * p1)
    return np.vstack(pts)


def smooth_ctrl(anchors, tangent_scale=0.36):
    """アンカー点列からC1連続な閉ベジェ制御点列を作る (Catmull-Rom 的)。"""
    a = np.asarray(anchors, float)
    n = len(a)
    ctrl = []
    for i in range(n):
        p_prev, p, p_next, p_next2 = a[i - 1], a[i], a[(i + 1) % n], a[(i + 2) % n]
        tan0 = (p_next - p_prev) * tangent_scale / 2
        tan1 = (p_next2 - p) * tangent_scale / 2
        ctrl += [p, p + tan0, p_next - tan1]
    return np.array(ctrl)


def mesh_from_outline(poly, max_area):
    n = len(poly)
    seg = np.c_[np.arange(n), (np.arange(n) + 1) % n]
    tri = triangle.triangulate({"vertices": poly, "segments": seg}, f"pq30a{max_area:.12f}")
    return MeshTri(tri["vertices"].T, tri["triangles"].T)


def normalize_area(poly, area=0.06):
    """面積をそろえて重心を原点へ (形の違いだけを比べるため)。"""
    x, y = poly[:, 0], poly[:, 1]
    a = 0.5 * np.sum(x * np.roll(y, -1) - np.roll(x, -1) * y)
    poly = poly * np.sqrt(area / abs(a))
    return poly - poly.mean(axis=0)


# ---------------------------------------------------------------- FEM
def modes(poly, n_modes=40, max_area=None):
    if max_area is None:
        max_area = 0.06 / 3000
    m = mesh_from_outline(poly, max_area)
    basis = Basis(m, ElementTriMorley())
    D3 = H ** 3 / 12.0

    def C(T):
        return E / (1 + NU) * (T + NU / (1 - NU) * eye(trace(T), 2))

    @BilinearForm
    def stiff(u, v, w):
        return D3 * ddot(C(dd(u)), dd(v))

    @BilinearForm
    def mass(u, v, w):
        return RHO * H * u * v

    K, M = asm(stiff, basis), asm(mass, basis)
    # 自由境界なので剛体モード3つ (λ≈0) を含む。shift-invert で低い方から取る
    lam, vec = sla.eigsh(K, k=n_modes + 3, M=M, sigma=-(2 * np.pi * 100.0) ** 2, which="LM", tol=1e-10)
    order = np.argsort(lam)
    lam, vec = lam[order][3:], vec[:, order][:, 3:]
    freqs = np.sqrt(np.maximum(lam, 0)) / (2 * np.pi)
    # 質量正規化されたモードを返す
    return dict(mesh=m, basis=basis, freqs=freqs, vecs=vec)


def mode_values(res, pts):
    """任意の点でのモード形状値 (len(pts), n_modes)。"""
    P = res["basis"].probes(np.asarray(pts, float).T)
    return np.asarray(P @ res["vecs"])
