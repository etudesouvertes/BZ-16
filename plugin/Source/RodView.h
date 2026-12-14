// Shape ページで Surface が Bar・Rod のときに出す、見るだけの棒のページ (板の編集の代わり)。
// 左に棒の立体の図 (Bar は直方体の裏を削った形、厚さは 2 倍に強調。Rod は中心線を太い線で)。ドラッグで回す、ホイールで拡大・縮小、
// ダブルクリックで初期の向き。打点・弓・収音点の印も描く。右に倍音の比、弓・フィードバックで鳴らすモード、位置。
// Bar では真ん中に裏の削りのエディター (Bar profile: Custom): 横から見た棒に制御点 5 つ (中央〜端、左右対称) を上下にドラッグ、
// ダブルクリックで初期値。倍音の比 (1 : r2 : r3) を指定して削りを求める (Tune、マリンバ・シロフォンの初期値)。
// Rod では真ん中に曲げ・ねじれのエディター (Rod shape: Custom): 長さに沿った曲げ (κ) とねじれ (τ) のグラフに制御点 13 個ずつを
// 上下にドラッグ、ダブルクリックで 0。初期値は既存の形の近似 (Straight・Fork・Triangle・Helix) と自由な曲線 (Free)。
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
    void mouseUp(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void resized() override;

private:
    struct V3 { double x = 0, y = 0, z = 0; };
    using Mat = std::array<double, 9>;  // 行優先 3×3 の回転

    void timerCallback() override;
    int rodAxis() const;  // 0: Bar、1〜5: Rod の形、kRodCustomAxis: 描いた Rod、板なら -1
    float param(const char* id) const;
    V3 rotate(const V3& p) const;
    void resetView();
    void paint3D(juce::Graphics&, juce::Rectangle<float> area, int axis);
    void paintInfo(juce::Graphics&, juce::Rectangle<int> area, int axis);
    // Bar の削りのエディター
    struct Layout { juce::Rectangle<int> view, editor, info; };
    Layout layout(int axis) const;
    juce::Rectangle<float> profileArea() const;  // 横から見た棒 (Morph 1 の削り)
    juce::Point<float> handlePos(int i, bool mirrored) const;
    void paintEditor(juce::Graphics&, juce::Rectangle<int> area);
    bool barCustom() const { return param("barprofile") > 0.5f; }
    void selectBarCustom();
    std::vector<double> barFreqs(float k) const;  // 今の削り・Morph の周波数 (いちばん低い順)
    // Rod の曲げ・ねじれのエディター (which: 0 = 曲げ κ、1 = ねじれ τ)
    bool rodCustom() const { return int(param("rodshape")) >= bz16::kNumRodShapes; }
    void selectRodCustom();
    juce::Rectangle<float> graphArea(int which) const;
    juce::Point<float> rodHandlePos(int which, int i) const;
    std::array<double, bz16::kRodCtrl>& rodValues(int which) { return which == 0 ? rodCtrl.kappa : rodCtrl.tau; }
    const std::array<double, bz16::kRodCtrl>& rodValues(int which) const { return which == 0 ? rodCtrl.kappa : rodCtrl.tau; }
    static double rodMax(int which) { return which == 0 ? bz16::kRodKappaMax : bz16::kRodTauMax; }
    void paintRodEditor(juce::Graphics&, juce::Rectangle<int> area, int axis);

    BZ16Processor& proc;
    Mat rot {};
    double zoom = 1;
    juce::Point<float> lastDrag;
    juce::Rectangle<float> viewArea;
    juce::String shownKey;  // 表示が変わったか (形・Morph・励振・Bow mode・言語・削りの計算の状態)
    bz16::BarCtrl ctrl = bz16::barDefaultCtrl();  // 表示している削り (ドラッグ中は手元の値)
    int dragIdx = -1;
    int lastTuneSerial = -1;
    bz16::BarStatus status;
    juce::Slider r2Slider, r3Slider;
    bz16::RodCtrl rodCtrl;  // 表示している曲げ・ねじれ (ドラッグ中は手元の値)
    int rodDragGraph = -1, rodDragIdx = -1;
    bz16::RodStatus rodStatus;
    juce::ComboBox rodPresetBox;
    // 形が Custom 以外のとき: 図は今の形を見るだけ。このボタンで今の形を Custom に写して描き始める
    juce::TextButton copyButton;
    void copyToCustom();
    bool rodWire() const { return rodAxis() == 5; }  // Wire は曲げ・ねじれの 13 点で表せない
    juce::TextButton marimbaButton {"Marimba 1:4:10"}, xyloButton {"Xylophone 1:3:6"}, tuneButton {"Tune"}, resetButton {"Reset"};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RodView)
};
