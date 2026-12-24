// BZ-16: 描いた Bar (Bar profile: Custom) の削りと計算の状態 (画面とプロセッサーの間で使う。Eigen に依存しない軽いヘッダー)
#pragma once
#include "../../cpp/src/BarProfile.h"
#include <vector>

namespace bz16 {

struct BarStatus {
    bool busy = false;                     // 計算中 (Tune を含む)
    bool tuning = false;                   // 倍音の比から削りを求めている
    bool ready = false;                    // 1 つでも渡した削りがある
    BarCtrl ctrl = barDefaultCtrl();       // いま鳴っている (渡した) 削り
    double r2 = 0, r3 = 0;                 // Morph 1 での 2 番目・3 番目のモードの比 (いちばん低いモードに対して)
    bool bowable[3] = {true, true, true};  // Low・Mid・High が全部の変形量で鳴るか
    double seconds = 0;                    // 直近の計算時間
    // いま鳴っている削りの周波数 (Hz、段ごとにいちばん低いモードを C4 に) [段][モード]、モードは kStatusModes 個
    static constexpr int kStatusModes = 14;
    int nSteps = 0;
    std::vector<float> freqs;
    // Tune の結果 (保存はプロセッサーが BarBuilder::takeTuned で受け取って行う)
    int tuneSerial = 0;
    BarCtrl tunedCtrl = barDefaultCtrl();
    double tunedR2 = 0, tunedR3 = 0;
};

}  // namespace bz16
