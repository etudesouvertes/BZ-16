// 板の塗り (Position ページの板に使う)。今の形を Morph＋ホイール＋アフタータッチの変形量で曲げた形を、上から見て高さで色分けする。
// 色の幅は最大の高低差 (変形量 1 で 15mm) で固定。変形量 0 なら一色の平らな板になる。
// エンベロープと LFO の分は音ごとに違うので入れない。
#pragma once
#include "PluginProcessor.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>

class SurfacePreview {
public:
    explicit SurfacePreview(BZ16Processor& p) : proc(p) {}
    bool update();  // 画面のタイマーから呼ぶ。塗りか表示が変わったら true
    // 塗りを描く。toScreen は m → 画面の座標
    void draw(juce::Graphics&, const std::function<juce::Point<float>(double, double)>& toScreen, float opacity) const;
    juce::String label() const;  // 「Plate Dome  -  Morph 0.50」など

private:
    void rebuildField();   // 輪郭と高さ (変形量 1 で -1〜1) を作り直す
    void rebuildImage();   // 変形量で色を塗り直す

    BZ16Processor& proc;
    int surface = -1;
    bz16::CustomHeights heights {};
    bz16::CustomOutline outline {};
    float amount = -1.f;
    bool clamped = false;
    double bx0 = 0, by0 = 0, bx1 = 0, by1 = 0;  // 輪郭の外接矩形 (m)
    int W = 0, H = 0;
    std::vector<float> field;  // 画素ごとの高さ (-1〜1、外は NaN)
    std::vector<juce::uint8> alpha;  // 輪郭の塗りの濃さ (縁をなめらかに)
    juce::Image picture;
};
