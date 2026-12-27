// 膜のまわりの空気の影響 (ドラムヘッドの Air、2026-12-12)。
// 板が大きな板 (バッフル) にはめ込まれていると見なし、レイリー積分でモードごとの放射インピーダンスを求める:
//   Z_m = jωρ0 ∫∫ φ(x) φ(x') e^{-jkr} / (2πr) dA dA'   (片面。両面なので 2 倍)
//   空気の質量 Δm = Im(Z)/ω = ρ0 ∫∫ φφ' cos(kr)/(2πr)、放射の抵抗 R = Re(Z) = ρ0 ω ∫∫ φφ' sin(kr)/(2πr)
// 近似: 縁を回り込む空気・モードどうしの結び付き (Z の非対角) は無視する。胴 (ケトル) もない。
// 積分は表の 1cm 格子の輪郭の内側の点で行う (自分の升は 1/r の升の平均で置き換える)。
// 表のモード値は 4mm のアルミの板で質量正規化 (∫ρh φ² dA = 1) してある。Air = 1 は膜の面密度を
// 太鼓の膜 (厚さ 0.25mm の樹脂、約 0.35 kg/m²) にしたものとして、質量比 kMassRatio をかける。
// 周波数は C4 に合わせた値 (表の scale 込み) で計算する (どの音域でも同じ比で効く)。
#pragma once
#include "Common.h"
#include "OutlineGeom.h"
#include "ShapeTable.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <thread>
#include <vector>

namespace bz16 {
namespace air {

constexpr double kRho0 = 1.2;   // 空気の密度 (kg/m³)
constexpr double kC = 343.0;    // 音速 (m/s)
constexpr double kMassRatio = 2700.0 * 0.004 / 0.35;  // アルミ 4mm の面密度 / 膜の面密度 (約 31)
constexpr double kSides = 2.0;  // 両面

// レイリー積分の 2 重和 (片面、dA² 込み): re = ∫∫ φφ' sin(kr)/r、im = ∫∫ φφ' cos(kr)/r。
// 片面の放射インピーダンスは Z = ωρ0/(2π)·re + j·ωρ0/(2π)·im。自分の升の 1/r は升の平均 (単位の正方形で 2.9732)
inline void rayleigh(const std::vector<double>& x, const std::vector<double>& y, const double* v, size_t stride, double k, double h,
                     double& re, double& im)
{
    const size_t G = x.size();
    const double self = 2.9732 / h;
    re = 0; im = 0;
    for (size_t i = 0; i < G; ++i) {
        const double vi = v[i * stride];
        if (vi == 0) continue;
        im += vi * vi * self;
        re += vi * vi * k;
        double ai = 0, bi = 0;
        for (size_t j = i + 1; j < G; ++j) {
            const double dx = x[i] - x[j], dy = y[i] - y[j];
            const double r = std::sqrt(dx * dx + dy * dy);
            const double vj = v[j * stride];
            ai += vj * std::sin(k * r) / r;
            bi += vj * std::cos(k * r) / r;
        }
        re += 2 * vi * ai;
        im += 2 * vi * bi;
    }
    const double dA2 = h * h * h * h;
    re *= dA2;
    im *= dA2;
}

// 格子の点 (x, y) と、モード値 v[点][モード] から、モードごとの μ (空気の質量 / 膜の質量、Air = 1) と
// s (放射の減衰 R/(2m)、1/秒、Air = 1、空気の質量を足す前) を求める。f は各モードの周波数 (Hz)。h は格子の間隔
inline void modeImpedance(const std::vector<double>& x, const std::vector<double>& y, const std::vector<double>& v, int M,
                          const double* f, double h, double* mu, double* s)
{
    for (int m = 0; m < M; ++m) {
        const double w = 2 * 3.141592653589793 * f[m], k = w / kC;
        double re, im;
        rayleigh(x, y, v.data() + m, size_t(M), k, h, re, im);
        const double dm = kSides * kRho0 * im / (2 * 3.141592653589793);     // 空気の質量 (モードの質量 1 に対して)
        const double R = kSides * kRho0 * w * re / (2 * 3.141592653589793);  // 放射の抵抗
        mu[m] = dm * kMassRatio;
        s[m] = 0.5 * R * kMassRatio;
    }
}

// 表 t の軸 axis の全段について、μ と s を求める。並びは [μ: 段][モード] のあと [s: 段][モード]。
// poly は表の格子の輪郭 (内側の点だけで積分する)
inline std::vector<float> axisAir(const ShapeTable& t, const std::string& axis, const std::vector<Vec2>& poly, int nThreads = 4)
{
    const int S = t.nSteps, M = t.modes(axis);
    std::vector<int> pts;
    std::vector<double> x, y;
    for (int iy = 0; iy < t.ny; ++iy)
        for (int ix = 0; ix < t.nx; ++ix) {
            const double px = t.x0 + ix * t.dx, py = t.y0 + iy * t.dx;
            if (!outline::inside(poly, {px, py})) continue;
            pts.push_back(iy * t.nx + ix);
            x.push_back(px);
            y.push_back(py);
        }
    std::vector<float> out(size_t(2) * S * M, 0.f);
    std::vector<double> fAll(size_t(S) * M);
    t.stepFreqs(axis, fAll.data());
    auto work = [&](int s0) {
        for (int s = s0; s < S; s += nThreads) {
            std::vector<double> v(pts.size() * size_t(M)), mu(static_cast<size_t>(M)), sg(static_cast<size_t>(M));
            for (size_t g = 0; g < pts.size(); ++g) {
                const float* gv = t.gridValues(axis, s, pts[g] % t.nx, pts[g] / t.nx);
                for (int m = 0; m < M; ++m) v[g * size_t(M) + size_t(m)] = gv[m];
            }
            const double* f = fAll.data() + size_t(s) * M;
            modeImpedance(x, y, v, M, f, t.dx, mu.data(), sg.data());
            for (int m = 0; m < M; ++m) {
                out[size_t(s) * M + size_t(m)] = float(mu[size_t(m)]);
                out[size_t(S) * M + size_t(s) * M + size_t(m)] = float(sg[size_t(m)]);
            }
        }
    };
    std::vector<std::thread> th;
    for (int i = 0; i < nThreads; ++i) th.emplace_back(work, i);
    for (auto& x_ : th) x_.join();
    return out;
}

// ---- 胴の中の空気 (ドラムヘッドの Kettle、2026-12-12) ----
// 閉じた胴 (体積 V) の中の空気が、膜の押しのけた体積 ΔV = Σ q_m x_m に比例して押し返す (圧力 p = −ρ0 c² ΔV / V)。
// モード m への力は p·q_m (q_m = ∫φ_m dA)。全モードを結ぶ階数 1 の剛性 K_mn = (ρ0 c²/V)·q_m·q_n になる。
// 面全体が同じ向きに動くモード (q ≠ 0) だけが上がり、節で打ち消し合うモード (q = 0) は変わらない。
// 近似: 胴の中の空気の圧力は一様 (胴の中の空気の共鳴は無視)。胴の側の放射 (片面だけ外に出る) は Air のまま両面。
constexpr double kArea = kPlateArea;         // 板・膜の面積 (m²、輪郭によらず正規化してある)
constexpr double kKettleDepth = 0.1;   // Kettle = 1 の胴の深さ (m)。Kettle は 1/V に比例 (0.25 で深さ 0.4m)

// 表 t の軸 axis の全段の結合ベクトル p_m = √(ρ0c²/V1 · kMassRatio)·q_m [段][モード] (V1 = 面積 × kKettleDepth)。
// Kettle = K のとき、C4 に合わせた板のモードの ω² (rad²/s²) に K·p_m·p_n が加わる。poly は内側の点を選ぶ輪郭
inline std::vector<float> axisKettle(const ShapeTable& t, const std::string& axis, const std::vector<Vec2>& poly)
{
    const int S = t.nSteps, M = t.modes(axis);
    const double c = std::sqrt(kRho0 * kC * kC / (kArea * kKettleDepth) * kMassRatio) * t.dx * t.dx;
    std::vector<double> acc(size_t(S) * M, 0.0);
    for (int iy = 0; iy < t.ny; ++iy)
        for (int ix = 0; ix < t.nx; ++ix) {
            if (!outline::inside(poly, {t.x0 + ix * t.dx, t.y0 + iy * t.dx})) continue;
            for (int s = 0; s < S; ++s) {
                const float* gv = t.gridValues(axis, s, ix, iy);
                for (int m = 0; m < M; ++m) acc[size_t(s) * M + size_t(m)] += gv[m];
            }
        }
    std::vector<float> out(acc.size());
    for (size_t i = 0; i < acc.size(); ++i) out[i] = float(c * acc[i]);
    return out;
}

// 対角 d (ω²) に階数 1 の p pᵀ を足した行列の固有値のうち、モード m に対応するもの (ω²)。
// 固有値は d の間に 1 つずつ入る (d_1 ≤ λ_1 ≤ d_2 ≤ …)。p_m がほぼ 0 のモードは結合しないので d_m のまま。
// それ以外は、結合するモードだけを小さい順に並べ、m の番号 j の区間 (d_j, d_{j+1}) で永年方程式 1 + Σ p²/(d − λ) = 0 を二分法で解く
inline double coupledOmega2(const double* d, const double* p, int M, int m)
{
    double pmax = 0;
    for (int i = 0; i < M; ++i) pmax = std::max(pmax, p[i] * p[i]);
    const double tiny = 1e-9 * pmax;
    if (p[m] * p[m] <= tiny) return d[m];
    double lo = d[m], hi = d[m], sumP = 0;
    bool haveNext = false;
    for (int i = 0; i < M; ++i) {
        if (p[i] * p[i] <= tiny) continue;
        sumP += p[i] * p[i];
        if (i != m && (d[i] > d[m] || (d[i] == d[m] && i > m)) && (!haveNext || d[i] < hi)) { hi = d[i]; haveNext = true; }
    }
    if (!haveNext) hi = d[m] + sumP;
    if (hi <= lo) return lo;
    for (int it = 0; it < 80; ++it) {
        const double x = 0.5 * (lo + hi);
        double f = 1;
        for (int i = 0; i < M; ++i)
            if (p[i] * p[i] > tiny) f += p[i] * p[i] / (d[i] - x);
        if (f < 0) lo = x; else hi = x;  // (d_j, d_{j+1}) の中で f は −∞ から +∞ へ増える
    }
    return 0.5 * (lo + hi);
}

}  // namespace air
}  // namespace bz16
