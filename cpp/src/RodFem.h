// 曲がった丸い棒の有限要素法 (python/rod/rodfem.py の C++ 版)。3 次元の梁の要素 (Euler–Bernoulli、1 節点 6 自由度)、両端自由。
// 鋼、長さ 0.6m、直径 8mm、200 要素。断面は 0.3% だけ楕円 (まっすぐな棒の曲げの対の縮退を解く。export_rod_tables.py と同じ)。
// 固有値は Spectra の shift-invert (剛体モード 6 個は個数で除く)。照合は cpp/tools/rodcheck。
#pragma once
#include "RodCurve.h"
#include <Eigen/Sparse>
#include <Eigen/SparseCholesky>
#include <Spectra/MatOp/SparseSymMatProd.h>
#include <Spectra/SymGEigsShiftSolver.h>
#include <random>
#include <stdexcept>

namespace bz16::rodfem {

constexpr double kD = 0.008, kE = 200e9, kRho = 7850, kNu = 0.29, kEllip = 0.003;
constexpr int kElems = 200, kRigid = 6;
constexpr double kC4 = 261.63, kUnusedF = 1e6;
// 打点・弓の向き (局所軸 T・N・B の係数。export_rod_tables.py の ROD_DIR)
constexpr double kDir[3] = {0, 0.6, 0.8};

using rodcurve::V3;
using rodcurve::Frame;
using SpMat = Eigen::SparseMatrix<double>;

struct Geo {
    std::vector<V3> nodes;
    std::vector<Frame> frames;
    double ds = kRodLength / kElems;
    std::vector<double> sn;  // 節点の長さの位置 (ds を順に足したもの。numpy の cumsum と同じ丸め)
};

inline Geo makeGeo(const std::vector<double>& k, const std::vector<double>& t)
{
    Geo g;
    g.ds = kRodLength / double(k.size());
    rodcurve::integrate(k, t, g.ds, g.nodes, g.frames);
    g.sn.assign(k.size() + 1, 0.0);
    for (size_t i = 0; i < k.size(); ++i) g.sn[i + 1] = g.sn[i] + g.ds;
    return g;
}

struct Modes {
    std::vector<double> f;  // Hz (剛体モードを除いて低い順)
    Eigen::MatrixXd X;      // 質量正規化した固有ベクトル (列がモード)
};

inline Modes solve(const Geo& g, int nModes)
{
    const int ne = int(g.frames.size()), N = (ne + 1) * 6;
    const double G = kE / (2 * (1 + kNu)), r = kD / 2, A = 3.14159265358979323846 * r * r, I = 3.14159265358979323846 * r * r * r * r / 4;
    const double Iy = I * (1 + kEllip), Iz = I * (1 - kEllip), J = 2 * I, Ip = 2 * I;
    std::vector<Eigen::Triplet<double>> tk, tm;
    tk.reserve(size_t(ne) * 144);
    tm.reserve(size_t(ne) * 144);
    for (int e = 0; e < ne; ++e) {
        V3 d;
        for (int i = 0; i < 3; ++i) d[size_t(i)] = g.nodes[size_t(e + 1)][size_t(i)] - g.nodes[size_t(e)][size_t(i)];
        const double L = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        Eigen::Matrix<double, 12, 12> K = Eigen::Matrix<double, 12, 12>::Zero(), M = Eigen::Matrix<double, 12, 12>::Zero();
        // 伸び・ねじれ
        const int ax[2] = {0, 6}, tw[2] = {3, 9};
        for (int a = 0; a < 2; ++a)
            for (int b = 0; b < 2; ++b) {
                const double s = a == b ? 1 : -1, m = a == b ? 2 : 1;
                K(ax[a], ax[b]) += s * kE * A / L;
                M(ax[a], ax[b]) += kRho * A * L / 6 * m;
                K(tw[a], tw[b]) += s * G * J / L;
                M(tw[a], tw[b]) += kRho * Ip * L / 6 * m;
            }
        const double kb[4][4] = {{12, 6 * L, -12, 6 * L}, {6 * L, 4 * L * L, -6 * L, 2 * L * L},
                                 {-12, -6 * L, 12, -6 * L}, {6 * L, 2 * L * L, -6 * L, 4 * L * L}};
        const double mb[4][4] = {{156, 22 * L, 54, -13 * L}, {22 * L, 4 * L * L, 13 * L, -3 * L * L},
                                 {54, 13 * L, 156, -22 * L}, {-13 * L, -3 * L * L, -22 * L, 4 * L * L}};
        const double L3 = L * L * L, mf = kRho * A * L / 420;
        const int iv[4] = {1, 5, 7, 11}, iw[4] = {2, 4, 8, 10};
        const double S[4] = {1, -1, 1, -1};  // xz 面の曲げは θy = −dw/dx
        for (int a = 0; a < 4; ++a)
            for (int b = 0; b < 4; ++b) {
                K(iv[a], iv[b]) += kE * Iz * kb[a][b] / L3;
                M(iv[a], iv[b]) += mf * mb[a][b];
                K(iw[a], iw[b]) += kE * Iy * S[a] * kb[a][b] * S[b] / L3;
                M(iw[a], iw[b]) += mf * S[a] * mb[a][b] * S[b];
            }
        Eigen::Matrix<double, 12, 12> T = Eigen::Matrix<double, 12, 12>::Zero();
        for (int blk = 0; blk < 4; ++blk)
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j) T(3 * blk + i, 3 * blk + j) = g.frames[size_t(e)][size_t(i)][size_t(j)];
        const Eigen::Matrix<double, 12, 12> Kg = T.transpose() * K * T, Mg = T.transpose() * M * T;
        for (int i = 0; i < 12; ++i)
            for (int j = 0; j < 12; ++j) {
                tk.emplace_back(6 * e + i, 6 * e + j, Kg(i, j));
                tm.emplace_back(6 * e + i, 6 * e + j, Mg(i, j));
            }
    }
    SpMat Kk(N, N), Mm(N, N);
    Kk.setFromTriplets(tk.begin(), tk.end());
    Mm.setFromTriplets(tm.begin(), tm.end());

    struct Op {
        using Scalar = double;
        const SpMat& K;
        const SpMat& M;
        Eigen::SimplicialLDLT<SpMat, Eigen::Lower> ldlt;
        Eigen::Index rows() const { return K.rows(); }
        Eigen::Index cols() const { return K.cols(); }
        void set_shift(double sigma)
        {
            const SpMat Asg = K - sigma * M;
            ldlt.compute(Asg);
            if (ldlt.info() != Eigen::Success) throw std::runtime_error("LDLT failed");
        }
        void perform_op(const double* x, double* y) const
        {
            Eigen::Map<const Eigen::VectorXd> xi(x, K.rows());
            Eigen::Map<Eigen::VectorXd> yo(y, K.rows());
            yo.noalias() = ldlt.solve(xi);
        }
    } op {Kk, Mm, {}};
    Spectra::SparseSymMatProd<double> bop(Mm);
    const int nev = nModes + kRigid;
    const int ncv = std::min(N - 1, 2 * nev + 1);
    const double shift = -(2 * 3.14159265358979323846 * 5.0) * (2 * 3.14159265358979323846 * 5.0);
    Spectra::SymGEigsShiftSolver<Op, Spectra::SparseSymMatProd<double>, Spectra::GEigsMode::ShiftInvert> geigs(op, bop, nev, ncv, shift);
    geigs.init();
    geigs.compute(Spectra::SortRule::LargestMagn, 1000, 1e-10);
    if (geigs.info() != Spectra::CompInfo::Successful) throw std::runtime_error("rod eigen solver did not converge");
    const Eigen::VectorXd lam = geigs.eigenvalues();
    const Eigen::MatrixXd vec = geigs.eigenvectors();
    std::vector<int> order(size_t(lam.size()));
    for (int i = 0; i < int(order.size()); ++i) order[size_t(i)] = i;
    std::sort(order.begin(), order.end(), [&](int a, int b) { return lam[a] < lam[b]; });
    Modes out;
    out.X.resize(N, nModes);
    for (int i = 0; i < nModes; ++i) {
        const int o = order[size_t(i + kRigid)];
        out.f.push_back(std::sqrt(std::max(0.0, lam[o])) / (2 * 3.14159265358979323846));
        out.X.col(i) = vec.col(o);
    }
    return out;
}

// 長さの位置 s の要素 (rodfem.point_value と同じ: 節点ちょうどなら手前の要素)
inline int elemAt(const Geo& g, double s, double& a)
{
    const int n = int(g.frames.size());
    const int e = std::clamp(int(std::lower_bound(g.sn.begin(), g.sn.end(), s) - g.sn.begin()) - 1, 0, n - 1);
    a = (s - g.sn[size_t(e)]) / (g.sn[size_t(e + 1)] - g.sn[size_t(e)]);
    return e;
}

// 棒に沿った nx 点の i 番目の長さの位置 (export_rod_tables.py の np.linspace(0, 節点の最後の位置, nx) と同じ値)
inline double linspaceAt(const Geo& g, int i, int nx) { const double L = g.sn.back(); return i == nx - 1 ? L : double(i) * (L / double(nx - 1)); }

// 局所軸の係数 c の大域の向き (要素 e)
inline V3 localDir(const Geo& g, double s, const double (&c)[3])
{
    double a;
    const auto& F = g.frames[size_t(elemAt(g, s, a))];
    V3 v {0, 0, 0};
    for (int r = 0; r < 3; ++r)
        for (int i = 0; i < 3; ++i) v[size_t(i)] += c[r] * F[size_t(r)][size_t(i)];
    const double l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    return {v[0] / l, v[1] / l, v[2] / l};
}

// 位置 s の変位 (3 成分) [モード]
inline Eigen::MatrixXd pointDisp(const Geo& g, const Modes& m, double s)
{
    double a;
    const int e = elemAt(g, s, a);
    return (1 - a) * m.X.block(6 * e, 0, 3, m.X.cols()) + a * m.X.block(6 * (e + 1), 0, 3, m.X.cols());
}

// 表の 1 軸 (data/tables_rod と同じ形式)。行 0 = 打点・弓の向き、行 1・2 = 収音点 L・R の向き (pickRows で後から入れる)
struct Axis {
    int nSteps = 11, nModes = 40, nx = 121, ny = 3;
    std::vector<int> keep;          // 表のモード → 解いたモードの番号
    std::vector<double> freqs;      // 表のモードの Hz (いちばん低いモードを C4 に)
    Eigen::MatrixXd row0;           // [nx][表のモード] 打点・弓の向きの値
    std::vector<float> raw;         // ShapeTable::addAxis の並び (全段同じ)
};

// 解いたモードから行 0 を作る (その向きで動かないモードは除く。rod_axis と同じ)
inline Axis makeAxis(const Geo& g, const Modes& m, int nSteps, int nModes, int nx, int ny)
{
    Axis ax;
    ax.nSteps = nSteps; ax.nModes = nModes; ax.nx = nx; ax.ny = ny;
    const int nm = int(m.f.size());
    Eigen::MatrixXd vals(nx, nm);
    for (int i = 0; i < nx; ++i) {
        const double s = linspaceAt(g, i, nx);
        const V3 d = localDir(g, s, kDir);
        const Eigen::MatrixXd U = pointDisp(g, m, s);
        for (int j = 0; j < nm; ++j) vals(i, j) = d[0] * U(0, j) + d[1] * U(1, j) + d[2] * U(2, j);
    }
    const Eigen::VectorXd amp = vals.cwiseAbs().colwise().maxCoeff();
    const double mx = amp.maxCoeff();
    for (int j = 0; j < nm && int(ax.keep.size()) < nModes; ++j)
        if (amp[j] > 1e-3 * mx) ax.keep.push_back(j);
    const int used = int(ax.keep.size());
    ax.row0.resize(nx, used);
    for (int j = 0; j < used; ++j) {
        ax.row0.col(j) = vals.col(ax.keep[size_t(j)]);
        ax.freqs.push_back(m.f[size_t(ax.keep[size_t(j)])] * kC4 / m.f[size_t(ax.keep[0])]);
    }
    const size_t SM = size_t(nSteps) * nModes;
    ax.raw.assign(2 * SM + SM * size_t(nx) * ny, 0.f);
    for (int s = 0; s < nSteps; ++s)
        for (int i = 0; i < nModes; ++i) {
            const double F = i < used ? ax.freqs[size_t(i)] : kUnusedF;
            ax.raw[size_t(s) * nModes + i] = float(F);
            const double Fc = std::min(F, 1e5);
            ax.raw[SM + size_t(s) * nModes + i] = float(1.2 + 1.75e-6 * Fc * Fc);
        }
    for (int s = 0; s < nSteps; ++s)
        for (int y = 0; y < ny; ++y)
            for (int i = 0; i < nx; ++i)
                for (int j = 0; j < used; ++j)
                    ax.raw[2 * SM + ((size_t(s) * ny + y) * nx + i) * nModes + j] = float(ax.row0(i, j));
    return ax;
}

// 収音点の向き (pickup_dir と同じ考え方): 位置 s で、モード want (表の番号) の値の、行 0 の棒全体の最大に対する比の
// 最小が最大になる向き (乱数の 4000 方向から)。行 0 の向きより 0.05 以上よくならなければ行 0 の向き
inline V3 pickupDir(const Geo& g, const Modes& m, const Axis& ax, double s, const std::vector<int>& want, double* minRatio = nullptr)
{
    const Eigen::MatrixXd U = pointDisp(g, m, s);
    std::vector<double> ref;
    for (int w : want) ref.push_back(ax.row0.col(w).cwiseAbs().maxCoeff());
    auto score = [&](const V3& d) {
        double mn = 1e9;
        for (size_t i = 0; i < want.size(); ++i) {
            const int j = ax.keep[size_t(want[i])];
            mn = std::min(mn, std::abs(d[0] * U(0, j) + d[1] * U(1, j) + d[2] * U(2, j)) / ref[i]);
        }
        return mn;
    };
    const V3 d0 = localDir(g, s, kDir);
    const double s0 = score(d0);
    std::mt19937 rng(12345);
    std::normal_distribution<double> nd;
    V3 best = d0;
    double bs = -1;
    for (int i = 0; i < 4000; ++i) {
        V3 d {nd(rng), nd(rng), nd(rng)};
        const double l = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        for (auto& x : d) x /= l;
        const double sc = score(d);
        if (sc > bs) { bs = sc; best = d; }
    }
    if (bs > s0 + 0.05) {
        if (minRatio) *minRatio = bs;
        return best;
    }
    if (minRatio) *minRatio = s0;
    return d0;
}

// 行 row (1 = 収音点 L、2 = 収音点 R) を向き d の値で埋める
inline void fillRow(Axis& ax, const Geo& g, const Modes& m, int row, const V3& d)
{
    const size_t SM = size_t(ax.nSteps) * ax.nModes;
    for (int i = 0; i < ax.nx; ++i) {
        const Eigen::MatrixXd U = pointDisp(g, m, linspaceAt(g, i, ax.nx));
        for (size_t jj = 0; jj < ax.keep.size(); ++jj) {
            const int j = ax.keep[jj];
            const float v = float(d[0] * U(0, j) + d[1] * U(1, j) + d[2] * U(2, j));
            for (int s = 0; s < ax.nSteps; ++s) ax.raw[2 * SM + ((size_t(s) * ax.ny + row) * ax.nx + i) * ax.nModes + jj] = v;
        }
    }
}

}  // namespace bz16::rodfem
