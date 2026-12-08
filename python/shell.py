"""浅いシェル (Marguerre) の固有値解析。

板面の高さ z0(x,y) を双3次ベジェ曲面 (制御点 4x4) で与える。
未知量: 面内変位 u=(u1,u2) [P2ベクトル要素], 面外変位 w [Morley要素]。
  膜ひずみ   ε = sym∇u + sym(∇z0 ⊗ ∇w)
  曲げ       κ = ∇∇w
  ひずみエネルギー = ∫ h C:ε:ε + h^3/12 C:κ:κ,  C は平面応力
  運動エネルギー  = ∫ ρh (|u̇|^2 + ẇ^2)
全周自由端。剛体モードは6個 (並進3 + 回転3)。
"""
import numpy as np
import scipy.sparse as sp
import scipy.sparse.linalg as sla
from skfem import Basis, ElementTriMorley, ElementTriP2, ElementVector, BilinearForm, asm
from skfem.helpers import dd, ddot, grad, sym_grad, trace, eye
from plate import E, NU, RHO, H, mesh_from_outline

INTORDER = 4


def bernstein3(s):
    return np.stack([(1 - s) ** 3, 3 * (1 - s) ** 2 * s, 3 * (1 - s) * s ** 2, s ** 3])


def dbernstein3(s):
    return np.stack([-3 * (1 - s) ** 2, 3 * (1 - s) ** 2 - 6 * (1 - s) * s, 6 * (1 - s) * s - 3 * s ** 2, 3 * s ** 2])


class BezierHeight:
    """bbox 上の双3次ベジェ高さ場。Hc: (4,4) 制御点の高さ [m]。"""

    def __init__(self, Hc, bbox):
        self.Hc = np.asarray(Hc, float)
        (self.x0, self.y0), (self.x1, self.y1) = bbox
        self.Lx, self.Ly = self.x1 - self.x0, self.y1 - self.y0

    def _st(self, x, y):
        return (x - self.x0) / self.Lx, (y - self.y0) / self.Ly

    def z(self, x, y):
        s, t = self._st(x, y)
        return np.einsum("i...,ij,j...->...", bernstein3(s), self.Hc, bernstein3(t))

    def grad(self, x, y):
        s, t = self._st(x, y)
        Bs, Bt, dBs, dBt = bernstein3(s), bernstein3(t), dbernstein3(s), dbernstein3(t)
        gx = np.einsum("i...,ij,j...->...", dBs, self.Hc, Bt) / self.Lx
        gy = np.einsum("i...,ij,j...->...", Bs, self.Hc, dBt) / self.Ly
        return np.stack([gx, gy])

    def scaled(self, k):
        return BezierHeight(self.Hc * k, ((self.x0, self.y0), (self.x1, self.y1)))


def C(T):
    return E / (1 + NU) * (T + NU / (1 - NU) * eye(trace(T), 2))


def shell_modes(poly, height, n_modes=40, max_area=0.06 / 5000, mesh=None):
    m = mesh if mesh is not None else mesh_from_outline(poly, max_area)
    bw = Basis(m, ElementTriMorley(), intorder=INTORDER)
    bu = Basis(m, ElementVector(ElementTriP2()), intorder=INTORDER)

    def eps_w(f, x):
        g = height.grad(x[0], x[1])
        gw = grad(f)
        return 0.5 * (np.einsum("i...,j...->ij...", g, gw) + np.einsum("i...,j...->ij...", gw, g))

    D3 = H ** 3 / 12.0

    @BilinearForm
    def k_bend(u, v, w):
        return D3 * ddot(C(dd(u)), dd(v))

    @BilinearForm
    def k_ww(u, v, w):
        return H * ddot(C(eps_w(u, w.x)), eps_w(v, w.x))

    @BilinearForm
    def k_uw(u, v, w):  # trial: w (Morley), test: u (vector)
        return H * ddot(C(eps_w(u, w.x)), sym_grad(v))

    @BilinearForm
    def k_uu(u, v, w):
        return H * ddot(C(sym_grad(u)), sym_grad(v))

    @BilinearForm
    def m_s(u, v, w):
        return RHO * H * u * v

    @BilinearForm
    def m_v(u, v, w):
        return RHO * H * (u[0] * v[0] + u[1] * v[1])

    Kuu, Kuw = asm(k_uu, bu), asm(k_uw, bw, bu)
    Kww = asm(k_bend, bw) + asm(k_ww, bw)
    K = sp.bmat([[Kuu, Kuw], [Kuw.T, Kww]]).tocsc()
    M = sp.block_diag([asm(m_v, bu), asm(m_s, bw)]).tocsc()
    nu_ = bu.N
    lam, vec = sla.eigsh(K, k=n_modes + 8, M=M, sigma=-(2 * np.pi * 100.0) ** 2, which="LM", tol=1e-10)
    order = np.argsort(lam)
    lam, vec = lam[order], vec[:, order]
    freqs = np.sqrt(np.maximum(lam, 0)) / (2 * np.pi)
    rigid_f = freqs[:6]  # 全周自由端: 剛体モードはちょうど6個
    freqs, vec = freqs[6:6 + n_modes], vec[:, 6:6 + n_modes]
    return dict(mesh=m, basis=bw, freqs=freqs, vecs=vec[nu_:], vecs_u=vec[:nu_], rigid_f=rigid_f,
                n_dof=K.shape[0])
