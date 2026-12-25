// Shape ページで Body が Comb のときの図 (見るだけ)。左: 櫛 (歯の長さとおもり)、右: 倍音の比と説明
#pragma once
#include "PluginProcessor.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace combdraw {
// 櫛を下から見た図。note: 明るくする歯 (-1 でなし)、k: Morph
void comb(juce::Graphics&, juce::Rectangle<float>, int note, float k);
// 1 本の歯を横から見た図 (S: 弾く所)
void tooth(juce::Graphics&, juce::Rectangle<float>, float weight);
}

class CombView : public juce::Component, private juce::Timer {
public:
    explicit CombView(BZ16Processor&);
    ~CombView() override { stopTimer(); }
    void paint(juce::Graphics&) override;
    void resized() override;
    void applyLanguage();

private:
    void timerCallback() override;
    BZ16Processor& proc;
    int note = -1, box = -1;
    float k = -1;
    juce::Rectangle<int> picture, numbers;
    juce::Label desc;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CombView)
};
