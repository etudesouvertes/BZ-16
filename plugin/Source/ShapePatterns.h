// 板の図で共通に使うもの: 既存の4形状の高さの制御点、ベジェの重み、高さの色 (ShapeView と SurfacePreview)
#pragma once
#include <array>
#include <juce_graphics/juce_graphics.h>

namespace bz16 {

inline void bern(double s, double* b)
{
    const double u = 1 - s;
    b[0] = u * u * u; b[1] = 3 * u * u * s; b[2] = 3 * u * s * s; b[3] = s * s * s;
}

// 低い所は青、高い所は橙 (v は -1〜1)
inline juce::Colour heightColour(float v)
{
    const juce::Colour mid(0xff3a3f47), lo(0xff3b78c4), hi(0xffe0893a);
    return v < 0 ? mid.interpolatedWith(lo, juce::jlimit(0.f, 1.f, -v)) : mid.interpolatedWith(hi, juce::jlimit(0.f, 1.f, v));
}

// 既存の4形状の高さ (curved.PATTERNS と同じ制御点、Hc[i][j] で i が x 方向)。Dome〜Free は Surface の番号 0〜3 の順に 1〜4
struct HeightPattern { const char* name; std::array<double, 16> h; };
inline const HeightPattern kHeightPatterns[] = {
    {"Flat", {}},
    {"Dome", {0, 0, 0, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 0, 0, 0}},
    {"Saddle", {1, 1. / 3, -1. / 3, -1, 1. / 3, 1. / 9, -1. / 9, -1. / 3, -1. / 3, -1. / 9, 1. / 9, 1. / 3, -1, -1. / 3, 1. / 3, 1}},
    {"Gutter", {1, 1, 1, 1, -1. / 3, -1. / 3, -1. / 3, -1. / 3, -1. / 3, -1. / 3, -1. / 3, -1. / 3, 1, 1, 1, 1}},
    {"Free", {0, 1, -1, 0, 1, -1, 1, -1, -1, 1, -0.5, 1, 0, -1, 1, 0.5}},
};

}  // namespace bz16
