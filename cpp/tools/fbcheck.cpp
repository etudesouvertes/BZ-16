// フィードバック・弓の持続音の音量が Decay でどう変わるかの調査。平板、弓・フィードバック × Low・Mid・High
// × C3・C4・C5 × Decay 0.5・1・2・4。15 秒押さえ、1 秒ごとの RMS (dB) を表示。
// 使い方: fbcheck <data ディレクトリ>
#include "../../plugin/Source/Engine.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

using namespace bz16;

static std::vector<char> readAll(const std::string& path)
{
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

int main(int argc, char** argv)
{
    const std::string dir = argc > 1 ? argv[1] : "../data";
    constexpr int SR = 48000, BLOCK = 128;
    ShapeTable tab;
    tab.load(dir + "/tables", {"dome", "saddle", "gutter", "free"});
    Engine eng;
    eng.init(tab);
    const auto map = readAll(dir + "/bowmap/bowmap.txt");
    eng.loadBowMap(std::string(map.begin(), map.end()));
    const char* exn[] = {"", "Bow", "Feedback"};
    const char* mn[] = {"Low", "Mid", "High"};
    for (int ex = 1; ex < 3; ++ex)
        for (int bm = 0; bm < 3; ++bm)
            for (int note : {48, 60, 72})
                for (float dc : {0.5f, 1.f, 2.f, 4.f}) {
                    Engine::Params p;
                    p.exciter = ex;
                    p.bowMode = bm;
                    p.decay = dc;
                    eng.setParams(p);
                    eng.prepare(SR);
                    const int sec = 15, n = sec * SR;
                    std::vector<float> l(static_cast<size_t>(n));
                    for (int i = 0; i < n; i += BLOCK) {
                        if (i == 0) eng.noteOn(note, 0.6f);
                        eng.render(l.data() + i, std::min(BLOCK, n - i));
                    }
                    std::printf("%-8s %-4s %d D%-3g:", exn[ex], mn[bm], note, dc);
                    for (int k = 0; k < sec; ++k) {
                        double e = 0;
                        for (int i = k * SR; i < (k + 1) * SR; ++i) e += double(l[size_t(i)]) * l[size_t(i)];
                        std::printf(" %4.0f", 10 * std::log10(e / SR + 1e-20));
                    }
                    std::printf("\n");
                }
    return 0;
}
