// 描いた Bar の裏の削り (厚さの分布)。Eigen に頼らない (画面からも使う)。
// 左右対称。制御点 kBarCtrl 個 = 中央から端まで |x|/(L/2) = 0, 0.25, 0.5, 0.75, 1 での厚さの割合 (kBarMinThick〜1)。
// 間は Catmull-Rom (中央は鏡に映した点で傾き 0、端は外へ延ばした点)。Morph k の厚さは 1 − k·(1 − p) (0 は削らない棒)。
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace bz16 {

constexpr int kBarCtrl = 5;
constexpr double kBarMinThick = 0.1;
using BarCtrl = std::array<double, kBarCtrl>;

// a = |x|/(L/2) (0 = 中央、1 = 端) での厚さの割合
inline double barProfileAt(const BarCtrl& c, double a)
{
    a = std::clamp(a, 0.0, 1.0);
    const double f = a * (kBarCtrl - 1);
    const int i = std::min(kBarCtrl - 2, int(f));
    const double t = f - i;
    auto P = [&](int j) {
        if (j < 0) return c[size_t(-j)];                                       // 中央で鏡に映す
        if (j >= kBarCtrl) return 2 * c[kBarCtrl - 1] - c[kBarCtrl - 2];        // 端の外へ延ばす
        return c[size_t(j)];
    };
    const double p0 = P(i - 1), p1 = P(i), p2 = P(i + 1), p3 = P(i + 2);
    const double v = 0.5 * ((2 * p1) + (-p0 + p2) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t * t + (-p0 + 3 * p1 - 3 * p2 + p3) * t * t * t);
    return std::clamp(v, kBarMinThick, 1.0);
}

// 既存の Bar (python/rod/rodfem.py の bar) と同じ形: 中央の幅 width·L の範囲で 1 − depth·(1 − u²)²
inline double barStandardAt(double depth, double width, double a)
{
    const double u = a / width;
    return std::abs(u) < 1 ? 1 - depth * (1 - u * u) * (1 - u * u) : 1.0;
}

// 既存の Bar の Morph 1 の厚さ (a は中央 0 〜 端 1)
inline double barStandard(double a) { return barStandardAt(0.65, 0.8, a); }

// 既存の Bar の Morph 1 を制御点にしたもの (描いた削りの初期値)
inline BarCtrl barDefaultCtrl()
{
    BarCtrl c {};
    for (int i = 0; i < kBarCtrl; ++i) c[size_t(i)] = barStandard(double(i) / (kBarCtrl - 1));
    return c;
}

// 長さ方向 n 点 (0 = 始まりの端 … n−1 = 終わりの端) の、Morph k での厚さの割合
inline std::vector<float> barCustomProfile(const BarCtrl& c, double k, int n = 200)
{
    std::vector<float> out(static_cast<size_t>(std::max(2, n)));
    for (size_t j = 0; j < out.size(); ++j) {
        const double x = double(j) / double(out.size() - 1);  // 0〜1
        const double a = std::abs(2 * x - 1);
        out[j] = float(1 - k * (1 - barProfileAt(c, a)));
    }
    return out;
}

}  // namespace bz16
