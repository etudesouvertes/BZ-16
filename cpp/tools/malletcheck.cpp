// マレットの材質の試聴用 (CLAUDE.md「マレットの材質」)。プラグインと同じ Engine で WAV を out/mallet/ に書き出す。
//   now    : 今のハン窓 (Hardness 0.5)
//   velA   : ハン窓の接触時間を強さで変える (強いほど短い、(強さ/0.6)^-0.4)
//   felt / rubber / wood / metal : 接触の物理モデル (Hunt–Crossley)。硬さ K は、平板・C4・強さ 0.6 で
//                                   決めた接触時間になるよう二分法で合わせる
// 各 WAV: C3・C4・C5 を 強さ 0.2・0.6・1.0 で 1.5 秒ごと (9 打)。平板 (flat) とドーム (dome)。
// 書き出しは種類ごとに、平板・C4・強さ 0.6 のピークを -18dBFS にそろえる (表示の dB はそろえる前)。
// 物理モデルの硬さは音程に合わせて ratio² 倍する (接触時間が 1/ratio 倍。今のハン窓と同じ扱い)。
// 表示: 打ごとのピーク (dBFS)、最初の 50ms の明るさ (微分と元の RMS 比から求めた目安の周波数)、接触時間。
// 使い方: malletcheck <data ディレクトリ> <出力ディレクトリ>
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

static void writeWav(const std::string& path, const std::vector<float>& x, int sr)
{
    std::ofstream f(path, std::ios::binary);
    auto u32 = [&](uint32_t v) { f.write(reinterpret_cast<const char*>(&v), 4); };
    auto u16 = [&](uint16_t v) { f.write(reinterpret_cast<const char*>(&v), 2); };
    const uint32_t bytes = uint32_t(x.size() * 2);
    f.write("RIFF", 4); u32(36 + bytes); f.write("WAVEfmt ", 8);
    u32(16); u16(1); u16(1); u32(uint32_t(sr)); u32(uint32_t(sr * 2)); u16(2); u16(16);
    f.write("data", 4); u32(bytes);
    for (float s : x) u16(uint16_t(int16_t(std::max(-1.f, std::min(1.f, s)) * 32767)));
}

struct Type {
    const char* name;
    int model;
    float mass, alpha, hyst, contactMs;  // 物理モデルのみ: 質量、指数、β、合わせる接触時間 (C4・強さ 0.6・平板)
};

constexpr int SR = 48000, BLOCK = 128;

// 1 打を鳴らして接触時間 (ms) を返す
static double contactMs(Engine& eng, Engine::Params p, int note, float vel)
{
    eng.setParams(p);
    eng.prepare(SR);
    eng.noteOn(note, vel);
    std::vector<float> buf(BLOCK);
    for (int i = 0; i < SR / 20; i += BLOCK) eng.render(buf.data(), BLOCK);
    return 1000.0 * eng.maxContactSamples() / eng.internalRate();
}

int main(int argc, char** argv)
{
    const std::string dir = argc > 1 ? argv[1] : "../data", outDir = argc > 2 ? argv[2] : ".";
    ShapeTable tab;
    tab.load(dir + "/tables", {"dome", "saddle", "gutter", "free"});
    Engine eng;
    eng.init(tab);
    const auto map = readAll(dir + "/bowmap/bowmap.txt");
    eng.loadBowMap(std::string(map.begin(), map.end()));

    const std::vector<Type> types = {
        {"now", 0, 0, 0, 0, 0},
        {"velA", 1, 0, 0, 0, 0},
        {"felt", 2, 0.03f, 2.5f, 0.5f, 2.0f},
        {"rubber", 2, 0.03f, 1.5f, 0.2f, 1.0f},
        {"wood", 2, 0.02f, 1.5f, 0.f, 0.4f},
        {"metal", 2, 0.02f, 1.5f, 0.f, 0.12f},
    };
    const int notes[3] = {48, 60, 72};
    const float vels[3] = {0.2f, 0.6f, 1.0f};

    for (const auto& ty : types) {
        Engine::Params p;
        p.exciter = int(Exciter::Mallet);
        p.hardness = 0.5f;
        p.decay = 1.f;
        p.malletModel = ty.model;
        if (ty.model == 2) {
            p.malletMass = ty.mass;
            p.malletAlpha = ty.alpha;
            p.malletHyst = ty.hyst;
            // 硬さ K を二分法で合わせる (対数で)
            double lo = 2, hi = 16;
            for (int it = 0; it < 30; ++it) {
                const double mid = 0.5 * (lo + hi);
                p.malletK = float(std::pow(10.0, mid));
                if (contactMs(eng, p, 60, 0.6f) > ty.contactMs) lo = mid; else hi = mid;
            }
            p.malletK = float(std::pow(10.0, 0.5 * (lo + hi)));
            std::printf("%-7s K=%.3g (α=%.1f, 質量 %.0fg, β=%.1f)\n", ty.name, p.malletK, ty.alpha, ty.mass * 1000, ty.hyst);
        } else {
            std::printf("%-7s\n", ty.name);
        }
        std::vector<float> outs[2];
        for (int shapeIdx = 0; shapeIdx < 2; ++shapeIdx) {
            p.surface = 0;  // Dome
            p.shape = shapeIdx == 0 ? 0.f : 1.f;
            const double gap = 1.5;
            const int n = int(9 * gap * SR);
            std::vector<float> out(static_cast<size_t>(n));
            std::printf("  %-5s", shapeIdx == 0 ? "flat" : "dome");
            for (int a = 0; a < 3; ++a)
                for (int b = 0; b < 3; ++b) {
                    const int idx = a * 3 + b;
                    eng.setParams(p);
                    eng.prepare(SR);  // 1 打ずつ鳴らし直す (前の打の余韻を混ぜない)
                    eng.noteOn(notes[a], vels[b]);
                    const int start = int(idx * gap * SR), len = int(gap * SR);
                    for (int i = 0; i < len; i += BLOCK) eng.render(out.data() + start + i, std::min(BLOCK, len - i));
                    float pk = 0;
                    double e = 0, ed = 0;
                    for (int i = 0; i < len; ++i) pk = std::max(pk, std::abs(out[size_t(start + i)]));
                    for (int i = start + 1; i < start + SR / 20; ++i) {
                        const double x = out[size_t(i)], d = x - out[size_t(i - 1)];
                        e += x * x; ed += d * d;
                    }
                    const double bright = SR / (2 * 3.14159265358979) * std::sqrt(ed / std::max(e, 1e-30));
                    const double cm = ty.model == 2 ? 1000.0 * eng.maxContactSamples() / eng.internalRate() : 0;
                    if (b == 0) std::printf("  %s:", a == 0 ? "C3" : a == 1 ? "C4" : "C5");
                    if (ty.model == 2) std::printf(" %5.1fdB %5.0fHz %4.2fms", 20 * std::log10(pk + 1e-12), bright, cm);
                    else std::printf(" %5.1fdB %5.0fHz", 20 * std::log10(pk + 1e-12), bright);
                }
            std::printf("\n");
            outs[shapeIdx] = std::move(out);
        }
        // 聴き比べやすいよう、種類ごとに平板・C4・強さ 0.6 のピークが -18dBFS になる倍率をかける (強さ・音程・形による差は残す)
        float pk = 0;
        for (int i = int(4 * 1.5 * SR); i < int(5 * 1.5 * SR); ++i) pk = std::max(pk, std::abs(outs[0][size_t(i)]));
        const float g = std::pow(10.f, -18.f / 20.f) / std::max(pk, 1e-9f);
        std::printf("  書き出しの倍率 %+.1f dB\n", 20 * std::log10(g));
        for (int shapeIdx = 0; shapeIdx < 2; ++shapeIdx) {
            for (auto& x : outs[shapeIdx]) x *= g;
            writeWav(outDir + "/mallet_" + ty.name + "_" + (shapeIdx == 0 ? "flat" : "dome") + ".wav", outs[shapeIdx], SR);
        }
    }
    return 0;
}
