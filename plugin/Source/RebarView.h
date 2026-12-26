// Shape ページで Body が Rebar のときの図 (見るだけ)。左: 角材に置いた束 (長さは最後に叩いた鍵)、右: 説明
#pragma once
#include "PluginProcessor.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace rebardraw {
// 斜め前から見た束。k: 結束のきつさ (針金の輪のゆるみと数)。見やすいよう太さは 2 倍に描く
void bundle(juce::Graphics&, juce::Rectangle<float>, int shape, int note, float k);
}

class RebarView : public juce::Component, private juce::Timer {
public:
    explicit RebarView(BZ16Processor&);
    ~RebarView() override { stopTimer(); }
    void paint(juce::Graphics&) override;
    void resized() override;
    void applyLanguage();

private:
    void timerCallback() override;
    BZ16Processor& proc;
    int note = -1, shape = -1;  // 最後に叩いた鍵、本数の番号
    float k = -1;
    juce::Rectangle<int> picture, numbers;
    juce::Label desc;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RebarView)
};
