// Custom ページで Surface が Bar・Rod のときに出す、見るだけの棒のページ (板の編集の代わり)。
// 左に棒の立体の図 (Bar は直方体の裏を削った形、厚さは 2 倍に強調。Rod は中心線を太い線で)。ドラッグで回す、ホイールで拡大・縮小、
// ダブルクリックで初期の向き。打点・弓・収音点の印も描く。右に倍音の比、弓・フィードバックで鳴らすモード、位置。
#pragma once
#include "PluginProcessor.h"
#include <array>
#include <juce_gui_basics/juce_gui_basics.h>

class RodView : public juce::Component, private juce::Timer {
public:
    explicit RodView(BZ16Processor&);
    ~RodView() override;
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    struct V3 { double x = 0, y = 0, z = 0; };
    using Mat = std::array<double, 9>;  // 行優先 3×3 の回転

    void timerCallback() override;
    int rodAxis() const;  // 0: Bar、1〜5: Rod の形、板なら -1
    float param(const char* id) const;
    V3 rotate(const V3& p) const;
    void resetView();
    void paint3D(juce::Graphics&, juce::Rectangle<float> area, int axis);
    void paintInfo(juce::Graphics&, juce::Rectangle<int> area, int axis);

    BZ16Processor& proc;
    Mat rot {};
    double zoom = 1;
    juce::Point<float> lastDrag;
    juce::Rectangle<float> viewArea;
    juce::String shownKey;  // 表示が変わったか (形・Morph・励振・Bow mode・言語)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RodView)
};
