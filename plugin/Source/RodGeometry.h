// 棒の形 (画面用、data/tables_rod/rod_geom.json を埋め込んだもの)。Position ページと Custom ページ (RodView) で共用。
// Bar: 段ごとの厚さの割合 (Morph の 11 段 × 長さ方向 200 点、最大 1)。Rod: 形ごとの中心線 (101 点、m、重心が原点)。
#pragma once
#include "Engine.h"
#include "TablesRodData.h"
#include <array>
#include <vector>
#include <juce_core/juce_core.h>

struct RodGeometry {
    std::vector<std::vector<float>> barProfiles;
    std::array<std::vector<std::array<float, 3>>, bz16::kNumRodShapes> rodPoints;
    static constexpr float barLength = 0.40f, barWidth = 0.05f, barThickness = 0.02f;

    static const RodGeometry& get()
    {
        static const RodGeometry g;
        return g;
    }

    // Morph k (0〜1) の厚さの割合 (段の間は線形)
    std::vector<float> barProfile(float k) const
    {
        std::vector<float> prof;
        const int n = int(barProfiles.size());
        if (n == 0) return prof;
        const float f = juce::jlimit(0.f, 1.f, k) * float(n - 1);
        const int i0 = juce::jlimit(0, n - 1, int(f)), i1 = juce::jmin(n - 1, i0 + 1);
        const float t = f - float(i0);
        for (size_t j = 0; j < barProfiles[size_t(i0)].size(); ++j)
            prof.push_back((1 - t) * barProfiles[size_t(i0)][j] + t * barProfiles[size_t(i1)][j]);
        return prof;
    }

private:
    RodGeometry()
    {
        int size = 0;
        const char* js = TablesRodData::getNamedResource("rod_geom_json", size);
        const auto v = juce::JSON::parse(juce::String::fromUTF8(js, size));
        if (const auto* prof = v["bar"]["profiles"].getArray())
            for (const auto& row : *prof) {
                std::vector<float> r;
                if (const auto* a = row.getArray())
                    for (const auto& x : *a) r.push_back(float(double(x)));
                barProfiles.push_back(std::move(r));
            }
        for (int s = 0; s < bz16::kNumRodShapes; ++s)
            if (const auto* pts = v[bz16::rodKey(s + 1)]["points"].getArray())
                for (const auto& q : *pts)
                    if (const auto* a = q.getArray(); a != nullptr && a->size() == 3)
                        rodPoints[size_t(s)].push_back({float(double((*a)[0])), float(double((*a)[1])), float(double((*a)[2]))});
    }
};
