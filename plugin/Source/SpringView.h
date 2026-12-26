// Shape ページで Body が Spring のときの図 (見るだけ)。左: 両端を固定したコイルばねと鉄板、右: 説明
#pragma once
#include "PluginProcessor.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace springdraw {
// 横から見たばね。k: 拾い方 (0 端のコンタクトマイク〜1 鉄板)。大きさはばねごとに図に合わせる
void spring(juce::Graphics&, juce::Rectangle<float>, int shape, float k, bool scrape);
}

class SpringView : public juce::Component, private juce::Timer {
public:
    explicit SpringView(BZ16Processor&);
    ~SpringView() override { stopTimer(); }
    void paint(juce::Graphics&) override;
    void resized() override;
    void applyLanguage();

private:
    void timerCallback() override;
    BZ16Processor& proc;
    int note = -1, shape = -1;  // 最後に叩いた鍵、ばねの番号
    float k = -1;
    bool scrape = false;
    juce::Rectangle<int> picture, numbers;
    juce::Label desc;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SpringView)
};
