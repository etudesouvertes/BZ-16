// 描いた形の編集画面 (ステップ5-3b、輪郭は5-4c)。
// Height: 板を上から見た図を高さで色分けし、4×4 の制御点を上下ドラッグで動かす。
// Outline: 輪郭のアンカー点 8つを2次元にドラッグする (自分と交差する動きは受け付けない)。
// 指を離して少し後に計算を頼む。進み具合と、弓で鳴りにくいモードを表示する。
#pragma once
#include "PluginProcessor.h"
#include "Shape3DView.h"
#include <juce_gui_basics/juce_gui_basics.h>

class ShapeView : public juce::Component, private juce::Timer {
public:
    explicit ShapeView(BZ16Processor&);
    ~ShapeView() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void applyLanguage();
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;

private:
    using Heights = BZ16Processor::Heights;
    using Outline = BZ16Processor::Outline;
    enum class Mode { Height, Outline };

    // 輪郭の正規化 (面積と位置をそろえる変換)。ドラッグ中は固定して、点が指に付いてくるようにする
    struct Norm { double scale = 1, sx = 0, sy = 0; };
    // 画面への写し方 (m → 画素)。ドラッグ中は固定する
    // m → 画素の倍率 (sx・sy)。Height では制御点が正方形に並ぶよう縦横を別々に伸ばす (見え方だけ)。Outline では同じ倍率
    struct View { double sx = 1, sy = 1, mx = 0, my = 0; float cx = 0, cy = 0; };

    void timerCallback() override;
    void setShape(const Heights& h, const Outline& o, bool commitNow);  // 表示を更新し、計算を頼む
    void rebuildGeometry(bool keepFrame);  // 輪郭・色の図・写し方を作り直す (keepFrame: 正規化と写し方を変えない)
    void rebuildImage();
    void fitView();
    juce::Point<float> toScreen(double x, double y) const;
    void toMetres(juce::Point<float> p, double& x, double& y) const;
    juce::Point<float> heightPointPos(int i, int j) const;  // 高さの制御点 (i が x 方向)
    juce::Point<float> anchorPos(int i) const;               // 輪郭のアンカー点
    int hitHeightPoint(juce::Point<float> p) const;
    int hitAnchor(juce::Point<float> p) const;
    void selectCustomSurface(bool outlineOnly = false);
    void setMode(Mode m);
    bool built() const;

    BZ16Processor& proc;
    Mode mode = Mode::Height;
    Heights h {};
    Outline o {};
    Norm norm;
    View view;
    std::vector<juce::Point<double>> poly;  // 輪郭 (m、正規化済み)
    double bx0 = 0, by0 = 0, bx1 = 1, by1 = 1;  // 輪郭の外接矩形 (高さのベジェ曲面の範囲)
    juce::Rectangle<float> area;            // 図を描く範囲
    juce::Rectangle<int> titleArea, statusArea, editBox;  // editBox: 板の図の背景
    juce::Image picture;                    // 高さで色分けした図 (外接矩形の範囲)
    int drag = -1;
    double dragStart = 0;
    float dragY = 0;
    int commitCountdown = 0;
    bool pendingCommit = false;
    bz16::CustomStatus status;

    juce::TextButton heightTab {"Height"}, outlineTab {"Outline"};
    juce::ComboBox heightPreset, outlinePreset;  // 形の初期値 (選ぶとその形になり、計算する)
    void syncPresetBoxes();                      // 今の形がどれかの初期値と同じなら、その名前を出す
    juce::Label hint;
    juce::Label desc;  // 右の説明 (描いた形とは何か)
    juce::Label surfaceNote;  // 形が Custom 以外のとき、ここで描く形は Custom で鳴ることを知らせる
    void updateSurfaceNote();
    bool drumBody() const;  // Body が Drum (輪郭だけを描く。高さは使わない)
    int shownDrum = -1;
    void updateBody();
    // 今の Body の形が Custom なら描ける。Custom 以外では、図は今鳴っている形を見るだけにして、ボタンで Custom に写して描き始める
    bool editable() const;
    void targetShape(Heights& th, Outline& to) const;  // 図に出す形 (Custom なら描いた形、ほかは今の形)
    juce::String shapeName() const;                   // 今の形の名前 (Dome、Standard など)
    void copyToCustom();
    int shownEditable = -1;
    void updateEditable();
    void updateDesc();  // 右の説明 (Custom かどうか・今の形の名前で変わる)
    juce::TextButton copyButton;
    Shape3DView view3d;  // 左の立体の図 (見るだけ)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ShapeView)
};
