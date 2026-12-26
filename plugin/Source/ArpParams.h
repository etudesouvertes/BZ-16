// アルペジエーターのパラメーターの名前。ステップごとの値は 4 段 × 32 ステップ (ID = "arpv1" 〜 "arps32")
#pragma once
#include "Arpeggiator.h"
#include <juce_core/juce_core.h>

namespace bz16::arpid {
constexpr int kSteps = Arpeggiator::kSteps;
enum Lane { velocity, gate, octave, play, kLanes };

inline juce::String step(int lane, int k)
{
    static const char* prefix[] {"arpv", "arpg", "arpo", "arps"};
    return prefix[lane] + juce::String(k + 1);
}
inline const juce::StringArray& modeNames()
{
    static const juce::StringArray n {"Up", "Down", "Up/Down", "Played", "Random", "Chord"};
    return n;
}
inline const juce::StringArray& rateNames()
{
    static const juce::StringArray n {"1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32"};
    return n;
}
// 1 ステップの長さ (四分音符 = 1)
inline double rateBeats(int i)
{
    static constexpr double beats[] {1.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125};
    return beats[juce::jlimit(0, 5, i)];
}
// 音の長さの文字。いちばん長いとき (100%) は Tie (次のステップとつなぐ)
inline juce::String gateText(float v) { return v >= 99.5f ? juce::String("Tie") : juce::String(juce::roundToInt(v)) + "%"; }
inline float gateFromText(const juce::String& t) { return t.trim().equalsIgnoreCase("tie") ? 100.f : t.getFloatValue(); }
}  // namespace bz16::arpid
