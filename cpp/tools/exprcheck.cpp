// 演奏中の操作の確認: 弓・フィードバックで C3・C4・C5 を押さえたまま、
// 1〜3 秒でアフタータッチ 0→1、3〜4 秒で 1→0、4〜7 秒でモジュレーションホイール 0→1→0 (曲面 Dome)。
// 0.5 秒ごとの RMS と NaN を表示し、ステレオ WAV を書く。
// 使い方: exprcheck <data ディレクトリ> <出力ディレクトリ>
#include "../../plugin/Source/Engine.h"

#include <cmath>
#include <cstdint>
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

static void writeWav(const std::string& path, const std::vector<float>& l, const std::vector<float>& r, int sr)
{
    std::ofstream f(path, std::ios::binary);
    auto u32 = [&](uint32_t v) { f.write(reinterpret_cast<const char*>(&v), 4); };
    auto u16 = [&](uint16_t v) { f.write(reinterpret_cast<const char*>(&v), 2); };
    const uint32_t bytes = uint32_t(l.size() * 4);
    f.write("RIFF", 4); u32(36 + bytes); f.write("WAVEfmt ", 8);
    u32(16); u16(1); u16(2); u32(uint32_t(sr)); u32(uint32_t(sr * 4)); u16(4); u16(16);
    f.write("data", 4); u32(bytes);
    for (size_t i = 0; i < l.size(); ++i)
        for (float s : {l[i], r[i]}) u16(uint16_t(int16_t(std::max(-1.f, std::min(1.f, s)) * 32767)));
}

int main(int argc, char** argv)
{
    const std::string dir = argc > 1 ? argv[1] : "../data", outDir = argc > 2 ? argv[2] : ".";
    constexpr int SR = 48000, BLOCK = 128;
    ShapeTable tab;
    tab.load(dir + "/tables", {"dome", "saddle", "gutter", "free"});
    Engine eng;
    eng.init(tab);
    const auto map = readAll(dir + "/bowmap/bowmap.txt");
    eng.loadBowMap(std::string(map.begin(), map.end()));

    int bad = 0;
    for (int ex : {1, 2})
        for (int mode = 0; mode < 3; ++mode)
            for (int note : {48, 60, 72}) {
                eng.prepare(SR);
                Engine::Params p;
                p.exciter = ex;
                p.bowMode = mode;
                eng.setParams(p);
                const double dur = 8.0;
                const int n = int(dur * SR);
                std::vector<float> l(static_cast<size_t>(n)), r(static_cast<size_t>(n));
                for (int i = 0; i < n; i += BLOCK) {
                    const double t = double(i) / SR;
                    const float at = float(t < 1 ? 0 : t < 3 ? (t - 1) / 2 : t < 4 ? 1 - (t - 3) : 0);
                    p.wheel = float(t < 4 ? 0 : t < 5.5 ? (t - 4) / 1.5 : t < 7 ? 1 - (t - 5.5) / 1.5 : 0);
                    eng.setParams(p);
                    eng.setChannelPressure(at);
                    if (i == int(0.1 * SR) / BLOCK * BLOCK) eng.noteOn(note, 0.6f);
                    eng.render(l.data() + i, r.data() + i, std::min(BLOCK, n - i));
                }
                int nan = 0;
                std::string rms;
                for (int k = 1; k < 16; ++k) {
                    double e = 0;
                    for (int i = k * SR / 2; i < (k + 1) * SR / 2; ++i) {
                        if (!std::isfinite(l[size_t(i)])) { ++nan; l[size_t(i)] = 0; }
                        e += double(l[size_t(i)]) * l[size_t(i)];
                    }
                    char b[16];
                    std::snprintf(b, sizeof b, " %4.0f", 10 * std::log10(e / (SR / 2) + 1e-20));
                    rms += b;
                }
                const char* exn[] = {"", "Bow", "Feedback"};
                const char* mn[] = {"Low", "Mid", "High"};
                std::printf("%-8s %-4s %d: RMS(0.5秒ごと)%s%s\n", exn[ex], mn[mode], note, rms.c_str(), nan ? "  NaN!" : "");
                bad += nan;
                writeWav(outDir + "/expr_" + exn[ex] + "_" + mn[mode] + "_" + std::to_string(note) + ".wav", l, r, SR);
            }
    return bad ? 1 : 0;
}
