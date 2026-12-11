// Main ページの板の図 (見るだけ)。今の Surface を Shape＋ホイールの変形量で曲げた形を、上から見て高さで色分けする。
// 色の幅は最大の高低差 (変形量 1 で 15mm) で固定。変形量 0 なら一色の平らな板になる。
// エンベロープと LFO の分は音ごとに違うので入れない。
#pragma once
#include "PluginProcessor.h"
#include <juce_gui_basics/juce_gui_basics.h>

class SurfacePreview : public juce::Component, private juce::Timer {
public:
    explicit SurfacePreview(BZ16Processor&);
    ~SurfacePreview() override;
    void paint(juce::Graphics&) override;
    void resized() override { rebuildField(); }

private:
    void timerCallback() override;
    void rebuildField();   // 輪郭と高さ (変形量 1 で -1〜1) を作り直す
    void rebuildImage();   // 変形量で色を塗り直す

    BZ16Processor& proc;
    int surface = -1;
    bz16::CustomHeights heights {};
    bz16::CustomOutline outline {};
    float amount = -1.f;
    juce::Rectangle<float> plateArea;
    int W = 0, H = 0;
    std::vector<float> field;  // 画素ごとの高さ (-1〜1、外は NaN)
    std::vector<juce::uint8> alpha;  // 輪郭の塗りの濃さ (縁をなめらかに)
    juce::Image picture;
    bool clamped = false;   // Edge が Clamped なら縁を枠として描く
    juce::Path rim;         // 輪郭 (図の画素の座標、W×H)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SurfacePreview)
};
