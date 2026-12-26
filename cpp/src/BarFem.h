// まっすぐな長方形の棒の、上下の曲げだけの有限要素法 (Euler–Bernoulli、Hermite の 3 次要素、両端自由)。
// python/rod/rodfem.py の bar (3 次元の梁) の上下の曲げのモードと同じもの (data/tables_rod/bar.bin と照合: tools/barcheck)。
// 描いた裏の削り (BarProfile.h) から、棒の表 (data/tables_rod と同じ形式の 1 軸) を作る。倍音の比を指定して削りを求める (tune)。
#pragma once
#include "BarProfile.h"
#include <atomic>
#include <Eigen/Dense>
#include <Eigen/Eigenvalues>
#include <functional>
#include <vector>

namespace bz16::barfem {

constexpr double kL = 0.40, kB = 0.05, kH0 = 0.02, kE = 70e9, kRho = 2700;  // アルミ (rodfem.ALU)
constexpr double kC4 = 261.63, kUnusedF = 1e6;
constexpr int kKeep = 14;  // 鳴らすモードの数 (data/tables_rod/bar.bin と同じ)

struct Modes {
    std::vector<double> f;                 // Hz (剛体の 2 つを除いて低い順)
    std::vector<std::vector<double>> w;    // [モード][節点] 上下の変位 (質量正規化)
};

// 要素ごとの厚さの割合 h (n 要素) の棒のモード
inline Modes solve(const std::vector<double>& h, int nModes)
{
    const int n = int(h.size()), N = 2 * (n + 1);
    const double l = kL / n;
    Eigen::MatrixXd K = Eigen::MatrixXd::Zero(N, N), M = Eigen::MatrixXd::Zero(N, N);
    for (int e = 0; e < n; ++e) {
        const double t = kH0 * h[size_t(e)], A = kB * t, I = kB * t * t * t / 12;
        const double k = kE * I / (l * l * l), m = kRho * A * l / 420;
        const double Ke[4][4] = {{12, 6 * l, -12, 6 * l}, {6 * l, 4 * l * l, -6 * l, 2 * l * l},
                                 {-12, -6 * l, 12, -6 * l}, {6 * l, 2 * l * l, -6 * l, 4 * l * l}};
        const double Me[4][4] = {{156, 22 * l, 54, -13 * l}, {22 * l, 4 * l * l, 13 * l, -3 * l * l},
                                 {54, 13 * l, 156, -22 * l}, {-13 * l, -3 * l * l, -22 * l, 4 * l * l}};
        for (int a = 0; a < 4; ++a)
            for (int b = 0; b < 4; ++b) {
                K(2 * e + a, 2 * e + b) += k * Ke[a][b];
                M(2 * e + a, 2 * e + b) += m * Me[a][b];
            }
    }
    Eigen::GeneralizedSelfAdjointEigenSolver<Eigen::MatrixXd> es(K, M);  // 固有ベクトルは vᵀMv = 1
    Modes out;
    const auto& ev = es.eigenvalues();
    const auto& X = es.eigenvectors();
    for (int i = 2; i < N && int(out.f.size()) < nModes; ++i) {  // 剛体 (並進・回転) の 2 つを除く
        out.f.push_back(std::sqrt(std::max(0.0, ev(i))) / (2 * 3.14159265358979323846));
        std::vector<double> w(static_cast<size_t>(n + 1));
        for (int j = 0; j <= n; ++j) w[size_t(j)] = X(2 * j, i);
        out.w.push_back(std::move(w));
    }
    return out;
}

// 要素の中点での厚さの割合 (Morph k、描いた削り c)
inline std::vector<double> elemProfile(const BarCtrl& c, double k, int n)
{
    std::vector<double> h(static_cast<size_t>(n));
    for (int e = 0; e < n; ++e) {
        const double xm = (e + 0.5) / n;  // 0〜1
        h[size_t(e)] = 1 - k * (1 - barProfileAt(c, std::abs(2 * xm - 1)));
    }
    return h;
}

inline std::vector<double> elemStandard(double depth, double width, int n)
{
    std::vector<double> h(static_cast<size_t>(n));
    for (int e = 0; e < n; ++e) h[size_t(e)] = barStandardAt(depth, width, std::abs(2 * (e + 0.5) / n - 1));
    return h;
}

// 2 番目・3 番目のモードの、いちばん低いモードに対する比
inline std::array<double, 2> ratios(const std::vector<double>& h)
{
    const auto m = solve(h, 3);
    return {m.f[1] / m.f[0], m.f[2] / m.f[0]};
}

// 表 1 軸ぶん (ShapeTable::addAxis の並び: freqs[S][M]、sigma[S][M]、values[S][ny][nx][M])。
// 行 (ny) は全部同じ上下の向き。x は棒の長さを nx 点に (0 = 始まりの端)。段 s の Morph は s/(S−1)。
// 段ごとにいちばん低いモードを C4 に、符号は前の段にそろえる (export_rod_tables.py の bar_axis と同じ)。
inline std::vector<float> buildAxis(const std::function<std::vector<double>(double k)>& profile, int nSteps, int nModes, int nx, int ny,
                                    std::vector<std::array<double, 3>>* ratiosOut = nullptr)
{
    const size_t SM = size_t(nSteps) * nModes;
    std::vector<float> raw(2 * SM + SM * size_t(nx) * ny, 0.f);
    std::vector<std::vector<double>> prev;
    for (int s = 0; s < nSteps; ++s) {
        const double k = nSteps > 1 ? double(s) / (nSteps - 1) : 1.0;
        const auto h = profile(k);
        const int n = int(h.size());
        const int keep = std::min(kKeep, nModes);
        const auto m = solve(h, keep);
        // 長さに沿った nx 点の値 (節点の間は線形。rodfem.point_value と同じ)
        std::vector<std::vector<double>> vals(static_cast<size_t>(keep), std::vector<double>(static_cast<size_t>(nx)));
        for (int i = 0; i < keep; ++i)
            for (int j = 0; j < nx; ++j) {
                const double x = double(j) / (nx - 1) * n;
                const int e = std::min(n - 1, int(x));
                const double a = x - e;
                vals[size_t(i)][size_t(j)] = (1 - a) * m.w[size_t(i)][size_t(e)] + a * m.w[size_t(i)][size_t(e + 1)];
            }
        if (!prev.empty())
            for (int i = 0; i < keep; ++i) {
                double d = 0;
                for (int j = 0; j < nx; ++j) d += prev[size_t(i)][size_t(j)] * vals[size_t(i)][size_t(j)];
                if (d < 0)
                    for (auto& v : vals[size_t(i)]) v = -v;
            }
        prev = vals;
        const double scale = kC4 / m.f[0];
        for (int i = 0; i < nModes; ++i) {
            const double F = i < keep ? m.f[size_t(i)] * scale : kUnusedF;
            raw[size_t(s) * nModes + i] = float(F);
            const double Fc = std::min(F, 1e5);
            raw[SM + size_t(s) * nModes + i] = float(1.2 + 1.75e-6 * Fc * Fc);
        }
        for (int y = 0; y < ny; ++y)
            for (int j = 0; j < nx; ++j)
                for (int i = 0; i < keep; ++i)
                    raw[2 * SM + ((size_t(s) * ny + y) * nx + j) * nModes + i] = float(vals[size_t(i)][size_t(j)]);
        if (ratiosOut) ratiosOut->push_back({1.0, m.f[1] / m.f[0], m.f[2] / m.f[0]});
    }
    return raw;
}

// Nelder–Mead (小さな次元の最小化)
inline std::vector<double> nelderMead(const std::function<double(const std::vector<double>&)>& fn, std::vector<double> x0,
                                      const std::vector<double>& step, int maxEval)
{
    const int d = int(x0.size());
    std::vector<std::vector<double>> P(size_t(d + 1), x0);
    std::vector<double> F(static_cast<size_t>(d + 1));
    for (int i = 0; i < d; ++i) P[size_t(i + 1)][size_t(i)] += step[size_t(i)];
    int evals = 0;
    for (int i = 0; i <= d; ++i) { F[size_t(i)] = fn(P[size_t(i)]); ++evals; }
    while (evals < maxEval) {
        std::vector<int> o(static_cast<size_t>(d + 1));
        for (int i = 0; i <= d; ++i) o[size_t(i)] = i;
        std::sort(o.begin(), o.end(), [&](int a, int b) { return F[size_t(a)] < F[size_t(b)]; });
        const int best = o[0], worst = o[size_t(d)], second = o[size_t(d - 1)];
        if (F[size_t(worst)] - F[size_t(best)] < 1e-12) break;
        std::vector<double> c(size_t(d), 0.0);
        for (int i = 0; i <= d; ++i)
            if (i != worst)
                for (int j = 0; j < d; ++j) c[size_t(j)] += P[size_t(i)][size_t(j)] / d;
        auto along = [&](double t) {
            std::vector<double> x(static_cast<size_t>(d));
            for (int j = 0; j < d; ++j) x[size_t(j)] = c[size_t(j)] + t * (P[size_t(worst)][size_t(j)] - c[size_t(j)]);
            return x;
        };
        const auto xr = along(-1);
        const double fr = fn(xr); ++evals;
        if (fr < F[size_t(best)]) {
            const auto xe = along(-2);
            const double fe = fn(xe); ++evals;
            if (fe < fr) { P[size_t(worst)] = xe; F[size_t(worst)] = fe; } else { P[size_t(worst)] = xr; F[size_t(worst)] = fr; }
        } else if (fr < F[size_t(second)]) {
            P[size_t(worst)] = xr; F[size_t(worst)] = fr;
        } else {
            const auto xc = along(fr < F[size_t(worst)] ? -0.5 : 0.5);
            const double fc = fn(xc); ++evals;
            if (fc < std::min(fr, F[size_t(worst)])) { P[size_t(worst)] = xc; F[size_t(worst)] = fc; }
            else {
                for (int i = 0; i <= d; ++i)
                    if (i != best) {
                        for (int j = 0; j < d; ++j) P[size_t(i)][size_t(j)] = P[size_t(best)][size_t(j)] + 0.5 * (P[size_t(i)][size_t(j)] - P[size_t(best)][size_t(j)]);
                        F[size_t(i)] = fn(P[size_t(i)]); ++evals;
                    }
            }
        }
    }
    int b = 0;
    for (int i = 1; i <= d; ++i) if (F[size_t(i)] < F[size_t(b)]) b = i;
    return P[size_t(b)];
}

// 2 番目・3 番目の倍音の比 (r2, r3) に近づく削りを求める。
// 段階 1: 既存の Bar と同じ形の族 (深さ・幅) で合わせる。段階 2: 制御点 5 つを直接動かして詰める (なめらかさを少し保つ)。
// 戻り値の achieved は細かい要素 (200) で求め直した比。
// stop が立ったら途中でやめて Stopped を投げる (プラグインを閉じるとき)。
struct Stopped {};
inline BarCtrl tune(double r2, double r3, std::array<double, 2>* achieved = nullptr, const std::atomic<bool>* stop = nullptr)
{
    constexpr int n = 80;
    auto err = [&](const std::vector<double>& h) {
        if (stop && stop->load(std::memory_order_relaxed)) throw Stopped {};
        const auto r = ratios(h);
        const double a = std::log(r[0] / r2), b = std::log(r[1] / r3);
        return a * a + b * b;
    };
    auto fam = [&](const std::vector<double>& p) {
        const double d = std::clamp(p[0], 0.0, 1 - kBarMinThick), w = std::clamp(p[1], 0.2, 1.0);
        const double pen = (p[0] - d) * (p[0] - d) + (p[1] - w) * (p[1] - w);
        return err(elemStandard(d, w, n)) + pen;
    };
    const auto p1 = nelderMead(fam, {0.5, 0.7}, {0.2, 0.15}, 120);
    const double d = std::clamp(p1[0], 0.0, 1 - kBarMinThick), w = std::clamp(p1[1], 0.2, 1.0);
    BarCtrl c {};
    for (int i = 0; i < kBarCtrl; ++i) c[size_t(i)] = std::max(kBarMinThick, barStandardAt(d, w, double(i) / (kBarCtrl - 1)));
    auto ctrlOf = [&](const std::vector<double>& x) {
        BarCtrl cc {};
        for (int i = 0; i < kBarCtrl; ++i) cc[size_t(i)] = std::clamp(x[size_t(i)], kBarMinThick, 1.0);
        return cc;
    };
    auto full = [&](const std::vector<double>& x) {
        const auto cc = ctrlOf(x);
        double pen = 0, smooth = 0;
        for (int i = 0; i < kBarCtrl; ++i) pen += std::pow(x[size_t(i)] - cc[size_t(i)], 2);
        for (int i = 1; i + 1 < kBarCtrl; ++i) smooth += std::pow(cc[size_t(i - 1)] - 2 * cc[size_t(i)] + cc[size_t(i + 1)], 2);
        return err(elemProfile(cc, 1.0, n)) + 10 * pen + 1e-3 * smooth;
    };
    std::vector<double> x0(c.begin(), c.end());
    const auto x = nelderMead(full, x0, std::vector<double>(kBarCtrl, 0.05), 400);
    c = ctrlOf(x);
    if (achieved) *achieved = ratios(elemProfile(c, 1.0, 200));
    return c;
}

}  // namespace bz16::barfem
