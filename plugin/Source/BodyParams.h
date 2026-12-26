// 板・棒の選び方 (Body と形)。パラメーター body・plateshape・drumshape から音源の Surface の番号を作る。
// 以前の Surface (1 つの選択肢) からの読み替えと、既存の形と同じ高さの Custom を既存の形で鳴らす置き換えも、ここにまとめる。
// JUCE に頼らない (プロセッサーと presetcheck で共用)
#pragma once
#include <array>
#include <cmath>
#include <string>

namespace bz16 {

// 既存の4形状の高さ (curved.PATTERNS と同じ制御点、Hc[i][j] で i が x 方向)。Dome〜Free は Plate shape の番号 0〜3 の順に 1〜4
struct HeightPattern { const char* name; std::array<double, 16> h; };
inline const HeightPattern kHeightPatterns[] = {
    {"Flat", {}},
    {"Dome", {0, 0, 0, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 0, 0, 0}},
    {"Saddle", {1, 1. / 3, -1. / 3, -1, 1. / 3, 1. / 9, -1. / 9, -1. / 3, -1. / 3, -1. / 9, 1. / 9, 1. / 3, -1, -1. / 3, 1. / 3, 1}},
    {"Gutter", {1, 1, 1, 1, -1. / 3, -1. / 3, -1. / 3, -1. / 3, -1. / 3, -1. / 3, -1. / 3, -1. / 3, 1, 1, 1, 1}},
    {"Free", {0, 1, -1, 0, 1, -1, 1, -1, -1, 1, -0.5, 1, 0, -1, 1, 0.5}},
};

namespace body {

enum : int { Plate = 0, Drum = 1, Bar = 2, Rod = 3, Gong = 4, Comb = 5, Rebar = 6, Spring = 7, kNumBodies = 8 };
inline const char* const kBodyNames[] = {"Plate", "Drum", "Bar", "Rod", "Gong", "Comb", "Rebar", "Spring"};
inline const char* const kPlateShapeNames[] = {"Dome", "Saddle", "Gutter", "Free", "Custom"};
inline const char* const kDrumShapeNames[] = {"Standard", "Custom"};
constexpr int kPlateCustom = 4;  // Plate shape の Custom

// 音源の Surface の番号 (Dome 0〜Free 3、Custom 4、Drumhead 5、Bar 6、Rod 7、Gong 8、Comb 9、Rebar 10、Spring 11)
inline int surfaceOf(int body, int plateShape)
{
    switch (body) {
        case Plate: return plateShape < 0 ? 0 : plateShape > kPlateCustom ? kPlateCustom : plateShape;
        case Drum: return 5;
        case Bar: return 6;
        case Gong: return 8;
        case Comb: return 9;
        case Rebar: return 10;
        case Spring: return 11;
        default: return 7;
    }
}

// 以前の Surface の番号から Body と Plate shape へ (Plate 以外の Plate shape は既定の Dome)
struct Split { int body; int plateShape; };
inline Split fromSurface(int surface)
{
    if (surface >= 0 && surface <= kPlateCustom) return {Plate, surface};
    if (surface == 5) return {Drum, 0};
    if (surface == 6) return {Bar, 0};
    if (surface == 7) return {Rod, 0};
    return {Plate, 0};
}

// 以前の Surface の名前 (プリセットの "surface") から番号へ。なければ -1
inline int surfaceFromName(const std::string& n)
{
    static const char* const names[] = {"Dome", "Saddle", "Gutter", "Free", "Custom", "Drumhead", "Bar", "Rod"};
    for (int i = 0; i < 8; ++i) if (n == names[i]) return i;
    return -1;
}

// 描いた高さが既存の形 (Dome〜Free) と同じなら、その Plate shape の番号 (0〜3)。違えば -1。
// 保存した高さは小数 4 桁に丸めてあるので 1e-3 で比べる。輪郭が標準のときだけ呼ぶ
inline int builtinOfHeights(const std::array<double, 16>& h)
{
    for (int i = 1; i <= 4; ++i) {
        bool same = true;
        for (size_t k = 0; k < 16 && same; ++k) same = std::abs(kHeightPatterns[i].h[k] - h[k]) < 1e-3;
        if (same) return i - 1;
    }
    return -1;
}

}  // namespace body
}  // namespace bz16
