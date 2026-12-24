// BZ-16: 描いた形の高さと計算の状態 (画面とプロセッサーの間で使う。Eigen に依存しない軽いヘッダー)
#pragma once
#include "../../cpp/src/OutlineGeom.h"
#include <array>
#include <cmath>

namespace bz16 {

using CustomHeights = std::array<double, 16>;  // Hc[i][j] (i が x 方向)、-1〜1
using CustomOutline = std::array<double, 16>;  // 輪郭のアンカー点 8つ (x0, y0, x1, y1, ...)。大きさと位置は計算時に正規化する

// 今の輪郭 (角の丸い正方形。curved.outline = ring([1, 1.25] * 4))
inline CustomOutline standardOutline()
{
    CustomOutline o {};
    for (int i = 0; i < 8; ++i) {
        const double th = 2 * 3.14159265358979323846 * i / 8, r = (i % 2) ? 1.25 : 1.0;
        o[size_t(2 * i)] = std::cos(th) * r;
        o[size_t(2 * i + 1)] = std::sin(th) * r;
    }
    return o;
}

inline bool isStandardOutline(const CustomOutline& o)
{
    const auto s = standardOutline();
    for (size_t i = 0; i < 16; ++i)
        if (std::abs(o[i] - s[i]) > 1e-6) return false;
    return true;
}

// 輪郭として受け付けるか (メッシュと同じ細かさで自己交差しない・細すぎない。outline::validAnchors)
inline bool isValidOutline(const CustomOutline& o)
{
    outline::Anchors a;
    for (int i = 0; i < outline::kAnchors; ++i) a[size_t(i)] = {o[size_t(2 * i)], o[size_t(2 * i + 1)]};
    return outline::validAnchors(a);
}

struct CustomStatus {
    bool busy = false;                     // 計算中 (待ちを含む)
    float progress = 0.f;                  // 0〜1
    bool ready = false;                    // 1つでも計算が終わった形がある
    bool bowable[3] = {true, true, true};  // Low・Mid・High が全部の変形量で鳴るか
    int targets[3] = {1, 7, 11};           // Low・Mid・High で鳴らすモードの番号 (輪郭を変えると変わる)
    CustomHeights heights {};              // いま鳴っている (渡した) 形
    CustomOutline outline = standardOutline();  // いま鳴っている輪郭
    double seconds = 0;                    // 直近の計算時間
    bool preview = false;                  // いま鳴っている形は試し鳴らし (k=0.5・1 だけ解いて間を補間した表)
    double previewSeconds = 0;             // 試し鳴らしが鳴るまでの時間
    bool bowMapped = true;                 // 弓の地図を作った (false なら bowable は未確認。マレットのときは作らない)
    bool clamped = false;                  // いま鳴っている形は縁を固定した板として計算したもの
    bool drum = false;                     // いま鳴っている形はドラムヘッド (描いた輪郭に張力) として計算したもの
    bool failed = false;                   // 直近の形の計算に失敗した (前の形のまま鳴っている)
};

// 全部の高さがほぼ 0 なら平板
inline bool isFlatHeights(const CustomHeights& h)
{
    for (double x : h)
        if (std::abs(x) > 1e-6) return false;
    return true;
}

}  // namespace bz16
