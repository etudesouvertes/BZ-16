// Shape ページで Body が Gong のときの図 (見るだけ)。左: 正面から見た板、真ん中: 鍵盤ごとの大きさ (同じ縮尺)、右: 説明。
// Gong は形が 1 つ (平らな丸い板) で、大きさは鍵盤で決まる
#pragma once
#include "PluginProcessor.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace gongdraw {
void face(juce::Graphics&, juce::Point<float> centre, float radius, float brightness = 1.f);
juce::String diameter(int note);  // 「200 cm」
}

class GongView : public juce::Component, private juce::Timer {
public:
    explicit GongView(BZ16Processor&);
    ~GongView() override { stopTimer(); }
    void paint(juce::Graphics&) override;
    void resized() override;
    void applyLanguage();

private:
    void timerCallback() override;
    int shownNote() const { return note >= 0 ? note : 48; }
    BZ16Processor& proc;
    int note = -1;  // 最後に叩いた鍵
    juce::Rectangle<int> left, middle;
    juce::Label desc;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GongView)
};
