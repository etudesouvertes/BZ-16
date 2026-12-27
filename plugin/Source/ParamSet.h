#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

namespace bz16 {

// 画面・プリセットからパラメーターを 1 回だけ変える (norm は 0〜1)。DAW に 1 つの操作として伝わる
inline void setParamNorm(juce::RangedAudioParameter& p, float norm)
{
    p.beginChangeGesture();
    p.setValueNotifyingHost(norm);
    p.endChangeGesture();
}

}  // namespace bz16
