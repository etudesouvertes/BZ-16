// 描いた Rod (Rod shape: Custom) の形。Eigen に頼らない (画面からも使う)。
// 棒 (鋼、長さ 0.6m) の中心の線を、長さに沿った曲率 κ(s) と捩率 τ(s) で決める (python/rod/rodfem.py の curve_frames と同じ積分)。
// κ・τ は長さを kRodCtrl − 1 等分した点 (両端を含む kRodCtrl 個) の値で、間は Catmull-Rom (端は同じ値で延ばす)。
// 長さは形によらず保たれる (針金を曲げるのと同じ)。
#pragma once
#include <algorithm>
#include <array>
#include <initializer_list>
#include <cmath>
#include <vector>

namespace bz16 {

constexpr int kRodCtrl = 13;
constexpr double kRodLength = 0.60;
constexpr double kRodKappaMax = 100.0;  // 1/m (曲げの半径 10mm まで)
constexpr double kRodTauMax = 60.0;     // 1/m
struct RodCtrl {
    std::array<double, kRodCtrl> kappa {}, tau {};
    bool operator==(const RodCtrl& o) const { return kappa == o.kappa && tau == o.tau; }
    bool operator!=(const RodCtrl& o) const { return !(*this == o); }
};

namespace rodcurve {

// 制御点の値 c の、長さの割合 u (0〜1) での値
inline double at(const std::array<double, kRodCtrl>& c, double u)
{
    const double f = std::clamp(u, 0.0, 1.0) * (kRodCtrl - 1);
    const int i = std::min(kRodCtrl - 2, int(f));
    const double t = f - i;
    auto P = [&](int j) { return c[size_t(std::clamp(j, 0, kRodCtrl - 1))]; };
    const double p0 = P(i - 1), p1 = P(i), p2 = P(i + 1), p3 = P(i + 2);
    return 0.5 * ((2 * p1) + (-p0 + p2) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t * t + (-p0 + 3 * p1 - 3 * p2 + p3) * t * t * t);
}

// 要素 n 個の中点での κ・τ
inline void elems(const RodCtrl& c, int n, std::vector<double>& k, std::vector<double>& t)
{
    k.resize(size_t(n));
    t.resize(size_t(n));
    for (int e = 0; e < n; ++e) {
        const double u = (e + 0.5) / n;
        k[size_t(e)] = at(c.kappa, u);
        t[size_t(e)] = at(c.tau, u);
    }
}

using V3 = std::array<double, 3>;
using Frame = std::array<V3, 3>;  // 行: T (接線)、N、B

// ベクトル v を軸 w (回転ベクトル、長さ = 角度) のまわりに回す (Rodrigues)
inline V3 rotate(const V3& v, const V3& w)
{
    const double th = std::sqrt(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]);
    if (th < 1e-15) return v;
    const V3 a {w[0] / th, w[1] / th, w[2] / th};
    const double c = std::cos(th), s = std::sin(th), d = a[0] * v[0] + a[1] * v[1] + a[2] * v[2];
    const V3 x {a[1] * v[2] - a[2] * v[1], a[2] * v[0] - a[0] * v[2], a[0] * v[1] - a[1] * v[0]};
    return {v[0] * c + x[0] * s + a[0] * d * (1 - c), v[1] * c + x[1] * s + a[1] * d * (1 - c), v[2] * c + x[2] * s + a[2] * d * (1 - c)};
}

// κ・τ (要素ごと) から節点 (n+1) と要素の向き (n、中点の向き)。最初の向きは T = x、N = y、B = z
inline void integrate(const std::vector<double>& k, const std::vector<double>& t, double ds, std::vector<V3>& nodes, std::vector<Frame>& frames)
{
    const size_t n = k.size();
    Frame F {V3 {1, 0, 0}, V3 {0, 1, 0}, V3 {0, 0, 1}};
    nodes.assign(n + 1, V3 {0, 0, 0});
    frames.resize(n);
    for (size_t e = 0; e < n; ++e) {
        // 要素の半分だけ回して要素の向きにし、残り半分を回す (Darboux ベクトル w = τT + κB)
        V3 w;
        for (int i = 0; i < 3; ++i) w[size_t(i)] = (t[e] * F[0][size_t(i)] + k[e] * F[2][size_t(i)]) * ds / 2;
        Frame Fm;
        for (int r = 0; r < 3; ++r) Fm[size_t(r)] = rotate(F[size_t(r)], w);
        frames[e] = Fm;
        for (int i = 0; i < 3; ++i) nodes[e + 1][size_t(i)] = nodes[e][size_t(i)] + Fm[0][size_t(i)] * ds;
        for (int r = 0; r < 3; ++r) F[size_t(r)] = rotate(Fm[size_t(r)], w);
    }
}

// 画面用の中心の線 (npts 点、重心が原点)
inline std::vector<std::array<float, 3>> centreline(const RodCtrl& c, int npts = 101)
{
    const int n = 2 * (npts - 1);
    std::vector<double> k, t;
    elems(c, n, k, t);
    std::vector<V3> nodes;
    std::vector<Frame> frames;
    integrate(k, t, kRodLength / n, nodes, frames);
    V3 m {0, 0, 0};
    for (int i = 0; i < npts; ++i)
        for (int j = 0; j < 3; ++j) m[size_t(j)] += nodes[size_t(2 * i)][size_t(j)] / npts;
    std::vector<std::array<float, 3>> out(static_cast<size_t>(npts));
    for (int i = 0; i < npts; ++i)
        for (int j = 0; j < 3; ++j) out[size_t(i)][size_t(j)] = float(nodes[size_t(2 * i)][size_t(j)] - m[size_t(j)]);
    return out;
}

// 形の初期値 (Rod shape の形を制御点に写した近似。cpp/tools/rodcheck fit / eval で確かめた値)。
// Fork・Helix は元の形とほぼ同じ倍音の比、Triangle は角が丸くなり 4 番目の比が約 5% 低い。
// Wire は 13 点では表せないので、代わりに範囲内で作った自由な曲線 (Free)。
enum class Preset { Straight = 0, Fork, Triangle, Helix, Free };
constexpr int kNumRodPresets = 5;
inline const char* presetName(Preset p)
{
    static const char* n[] = {"Straight", "Fork", "Triangle", "Helix", "Free"};
    return n[int(p)];
}
inline RodCtrl preset(Preset p)
{
    RodCtrl c;
    auto set = [](std::array<double, kRodCtrl>& a, std::initializer_list<double> v) {
        size_t i = 0;
        for (double x : v) a[i++] = x;
    };
    switch (p) {
    case Preset::Straight: break;
    case Preset::Fork: set(c.kappa, {0, 0, 0, 0, 0, 13.3, 36.23, 13.3, 0, 0, 0, 0, 0}); break;
    case Preset::Triangle:
        set(c.kappa, {2.06, -2.26, 4.38, -7.74, 51.74, -9.10, 8.05, -9.11, 51.77, -7.80, 4.50, -2.48, 3.59});
        break;
    case Preset::Helix: c.kappa.fill(30.35); c.tau.fill(8.13); break;
    case Preset::Free:
        set(c.kappa, {0, 10, 25, 10, -15, -30, -10, 20, 35, 15, -5, -20, 0});
        set(c.tau, {0, 5, 15, 20, 5, -10, -25, -10, 10, 25, 15, 0, -5});
        break;
    }
    return c;
}

}  // namespace rodcurve
}  // namespace bz16
