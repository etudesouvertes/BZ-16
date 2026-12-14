// 板の図で共通に使うもの: 既存の4形状の高さの制御点、ベジェの重み、高さの色 (ShapeView と SurfacePreview)
#pragma once
#include <array>
#include <juce_graphics/juce_graphics.h>
#include "BodyParams.h"  // kHeightPatterns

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


}  // namespace bz16
