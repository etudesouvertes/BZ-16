// Position ページ: 打点 (S)・収音点 (L・R) の位置。
// 左に板の図 (今の形の高さで色分け。印をドラッグ、ダブルクリックで初期位置)、右に点ごとの X・Y つまみ。つまみと印は同じパラメーターにつながる。
// 位置のパラメーターは今の輪郭 (角の丸い正方形) の上の座標 (cm)。Custom で輪郭を変えているときは、
// 音源と同じ写し方 (outline::mapPointFast) で輪郭に合わせて表示し、ドラッグは逆向きに写して書く。
// Surface が Bar・Rod のときは棒を描き、位置は固定 (動かせない。2026-12-14 ユーザー決定)。Bar は横から見た裏の削り、Rod は斜めから見た形。
#pragma once
#include "PluginProcessor.h"
#include "SurfacePreview.h"
#include "../../cpp/src/OutlineGeom.h"
#include <juce_gui_basics/juce_gui_basics.h>

class PositionView : public juce::Component, private juce::Timer {
public:
    explicit PositionView(BZ16Processor&);
    ~PositionView() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void applyLanguage();
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void visibilityChanged() override;

private:
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    enum Pt { Strike = 0, PickL, PickR, kNumPts };

    void timerCallback() override;
    void refreshOutline();                         // 表示する輪郭 (Custom で輪郭を変えていればその輪郭)
    bz16::Vec2 paramPos(int pt) const;             // パラメーターの位置 (m、今の輪郭の座標)。Auto の収音点は決まった点
    bz16::Vec2 shown(int pt) const;                // 表示する位置 (m、表示している輪郭の上)
    void setParamPos(int pt, bz16::Vec2 q);        // 表示している輪郭の上の位置 q を書く
    void resetPoint(int pt);
    void ensureManual();                           // 収音点を Auto から Manual にする (今見えている位置から始める)
    juce::Point<float> toScreen(bz16::Vec2 q) const;
    bz16::Vec2 toMetres(juce::Point<float> p) const;
    int hit(juce::Point<float> p) const;
    float param(const char* id) const;
    void setParam(const char* id, float v);
    bool manual() const;
    bool clamped() const;  // Edge が Clamped (既定の収音点が違い、縁を枠として描く)
    int rodAxis() const;   // 棒の表の軸 (0: Bar、1〜5: Rod の形)。板なら -1
    void paintRod(juce::Graphics&, int axis);
    void paintGong(juce::Graphics&);
    void paintComb(juce::Graphics&);
    void paintRebar(juce::Graphics&);
    void paintSpring(juce::Graphics&);
    void setFixedMode(int mode);  // 位置が決まっている Body か (0: 板・膜、1: 棒、2: ゴング、3: オルゴール、4: 鉄筋の束、5: コイルばね)

    BZ16Processor& proc;
    std::vector<bz16::Vec2> stdPoly, poly;   // 今の輪郭、表示している輪郭 (m)
    std::vector<double> stdCands, cands;
    bool standard = true;
    bz16::CustomOutline shownOutline {};
    int shownSurface = -1;
    juce::Rectangle<float> plateArea;
    double scale = 1, cx = 0, cy = 0;        // m → 画素
    int drag = -1;
    int fixedMode = 0;
    bool rodMode = false;     // fixedMode が 0 でない (点を動かせない)

    struct Knob {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<SliderAttachment> attachment;
    };
    std::array<Knob, 6> knobs;
    std::array<juce::Label, 3> groupLabels;
    juce::ComboBox pickupBox;
    juce::Label pickupLabel;
    std::unique_ptr<ComboAttachment> pickupAttachment;
    juce::Label warning, hint;
    SurfacePreview surface;  // 板の塗り (今の Surface を変形量で曲げた形の高さ)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PositionView)
};
