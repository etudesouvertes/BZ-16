// BZ-16: 描いた形の高さと計算の状態 (画面とプロセッサーの間で使う。Eigen に依存しない軽いヘッダー)
#pragma once
#include <array>
#include <cmath>

namespace bz16 {

using CustomHeights = std::array<double, 16>;  // Hc[i][j] (i が x 方向)、-1〜1

struct CustomStatus {
    bool busy = false;                     // 計算中 (待ちを含む)
    float progress = 0.f;                  // 0〜1
    bool ready = false;                    // 1つでも計算が終わった形がある
    bool bowable[3] = {true, true, true};  // Low・Mid・High が全部の変形量で鳴るか
    CustomHeights heights {};              // いま鳴っている (渡した) 形
    double seconds = 0;                    // 直近の計算時間
};

// 全部の高さがほぼ 0 なら平板
inline bool isFlatHeights(const CustomHeights& h)
{
    for (double x : h)
        if (std::abs(x) > 1e-6) return false;
    return true;
}

}  // namespace bz16
