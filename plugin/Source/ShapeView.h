// 描いた形の編集画面 (ステップ5-3b)。板を上から見た図を高さで色分けし、4×4 の制御点を上下ドラッグで動かす。
// 指を離して少し後に計算を頼む。進み具合と、弓で鳴りにくいモードを表示する。
#pragma once
#include "PluginProcessor.h"
#include <juce_gui_basics/juce_gui_basics.h>

class ShapeView : public juce::Component, private juce::Timer {
public:
    explicit ShapeView(BZ16Processor&);
    ~ShapeView() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;

private:
    using Heights = BZ16Processor::Heights;

    void timerCallback() override;
    void setHeights(const Heights& h, bool commitNow);  // 表示を更新し、計算を頼む (commitNow でなければ少し後)
    void rebuildImage();
    juce::Point<float> pointPos(int i, int j) const;    // 制御点 (i が x 方向) の画面上の位置
    int hitPoint(juce::Point<float> p) const;
    void selectCustomSurface();

    BZ16Processor& proc;
    Heights h {};
    double x0 = 0, y0 = 0, x1 = 1, y1 = 1;   // 板の外接矩形 [m]
    juce::Rectangle<float> plate;            // 画面上の外接矩形
    juce::Image mask;                        // 板の内側 (外接矩形と同じ縦横比、白が内側)
    juce::Image picture;                     // 高さで色分けした図
    std::vector<std::array<float, 8>> weights;  // 画素ごとのベジェの重み (x 方向4つ、y 方向4つ)
    std::vector<int> pixels;                    // 内側の画素の番号
    int drag = -1;
    double dragStart = 0;
    float dragY = 0;
    int commitCountdown = 0;   // タイマーの回数 (0 で頼む)
    bool pendingCommit = false;
    bz16::CustomStatus status;

    juce::OwnedArray<juce::TextButton> presets;
    juce::Label hint;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ShapeView)
};
