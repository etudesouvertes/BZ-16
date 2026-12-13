// BZ-16: 描いた Rod (Rod shape: Custom) の曲げ・ねじれと計算の状態 (画面とプロセッサーの間で使う。Eigen に依存しない軽いヘッダー)
#pragma once
#include "../../cpp/src/RodCurve.h"
#include <vector>

namespace bz16 {

struct RodStatus {
    bool busy = false;                     // 計算中
    bool ready = false;                    // 1 つでも渡した形がある
    RodCtrl ctrl {};                       // いま鳴っている (渡した) 形
    int targets[3] = {0, 2, 5};            // Low・Mid・High で鳴らすモード (表の番号)
    bool bowable[3] = {true, true, true};  // 弓の簡易な地図で鳴ったか
    double seconds = 0;                    // 直近の計算時間
    std::vector<float> freqs;              // いま鳴っている形の周波数 (Hz、いちばん低いモードを C4 に。使うモードだけ)
};

}  // namespace bz16
