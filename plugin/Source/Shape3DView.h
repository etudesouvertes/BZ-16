// Shape ページの立体の図 (見るだけ)。描いた形 (変形量 1) を、網目の面を奥から順に塗って描く (OpenGL は使わない)。
// 高さは高低差 15mm を kExaggerate 倍に強調する。ドラッグで自由に回す (トラックボール式)、ホイールで拡大・縮小、
// ダブルクリックで初期の向き (斜め上から) に戻す。
#pragma once
#include <array>
#include <vector>
#include <juce_gui_basics/juce_gui_basics.h>

class Shape3DView : public juce::Component {
public:
    Shape3DView();
    // 高さ (Hc[i][j]、i が x 方向) と輪郭 (m、正規化済み) と、その外接矩形
    void setShape(const std::array<double, 16>& heights, const std::vector<juce::Point<double>>& outline,
                  double bx0, double by0, double bx1, double by1);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    static constexpr double kExaggerate = 5.0;

private:
    struct V3 { double x = 0, y = 0, z = 0; };
    using Mat = std::array<double, 9>;  // 行優先 3×3 の回転

    void rebuildFaces();    // 輪郭が変わったら: 網目の各升を輪郭で切り取る
    void rebuildHeights();  // 高さが変わったら: 頂点の高さと色の値
    void resetView();
    V3 rotate(const V3& p) const;

    std::array<double, 16> h {};
    std::vector<juce::Point<double>> poly;
    double bx0 = 0, by0 = 0, bx1 = 1, by1 = 1;

    struct Face { int first = 0, count = 0; };
    std::vector<juce::Point<double>> verts2;  // 面の頂点 (m、平面)
    std::vector<Face> faces;
    std::vector<V3> verts3;   // 高さを入れた頂点 (m、高さは強調済み)
    std::vector<float> level; // 頂点の高さ (-1〜1、色用)
    std::vector<V3> rim3;     // 輪郭 (高さ付き)
    double radius = 0.15;     // 図を収める大きさ (m)

    Mat rot {};
    double zoom = 1.0;
    juce::Point<float> lastDrag;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Shape3DView)
};
