// プラグインと同じ Engine で WAV を書き出す (試聴・確認用)。
// 使い方: render <data ディレクトリ> <出力ディレクトリ>
#include "../../plugin/Source/Engine.h"
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

using namespace bz16;

static void writeWav(const std::string& path, const std::vector<float>& x, int sr)
{
    std::ofstream f(path, std::ios::binary);
    auto u32 = [&](uint32_t v) { f.write(reinterpret_cast<const char*>(&v), 4); };
    auto u16 = [&](uint16_t v) { f.write(reinterpret_cast<const char*>(&v), 2); };
    const uint32_t bytes = uint32_t(x.size() * 2);
    f.write("RIFF", 4); u32(36 + bytes); f.write("WAVEfmt ", 8);
    u32(16); u16(1); u16(1); u32(sr); u32(sr * 2); u16(2); u16(16);
    f.write("data", 4); u32(bytes);
    for (float s : x) {
        const float c = std::max(-1.f, std::min(1.f, s));
        u16(uint16_t(int16_t(c * 32767)));
    }
}

struct Event { double t; int note; float vel; };

// shapeAt(t) で変形量を時間変化させながら鳴らす
template <typename F>
static std::vector<float> run(Engine& e, int sr, double dur, const std::vector<Event>& ev, Engine::Params p, F shapeAt,
                              double& cpu, int& maxVoices)
{
    e.prepare(sr);
    const int block = 128;
    const int n = int(dur * sr);
    std::vector<float> out(size_t(n), 0.f);
    size_t k = 0;
    maxVoices = 0;
    const auto t0 = std::chrono::steady_clock::now();
    for (int s = 0; s < n; s += block) {
        const int m = std::min(block, n - s);
        p.shape = float(shapeAt(double(s) / sr));
        e.setParams(p);
        while (k < ev.size() && ev[k].t * sr < s + m) { e.noteOn(ev[k].note, ev[k].vel); ++k; }
        e.render(out.data() + s, m);
        maxVoices = std::max(maxVoices, e.activeVoices());
    }
    cpu = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / dur;
    return out;
}

int main(int argc, char** argv)
{
    const std::string dir = argc > 1 ? argv[1] : "../data";
    const std::string outDir = argc > 2 ? argv[2] : ".";
    ShapeTable tab;
    tab.load(dir + "/tables", {"dome", "saddle", "gutter", "free"});
    Engine e;
    e.init(tab);
    const int sr = 48000;

    struct Demo { std::string name; int surface; double dur; std::vector<Event> ev; double (*shape)(double); float hard; };
    std::vector<Event> scale, chord, dense;
    const int notes[] = {48, 52, 55, 60, 64, 67, 72, 76};
    for (int i = 0; i < 8; ++i) scale.push_back({0.1 + 0.5 * i, notes[i], 0.8f});
    for (int i = 0; i < 4; ++i) chord.push_back({0.1 + 0.01 * i, notes[i + 2], 0.9f});
    for (int i = 0; i < 64; ++i) dense.push_back({0.05 + 0.06 * i, 36 + (i * 7) % 48, 1.0f});
    const Demo demos[] = {
        {"bz16_scale_flat", 0, 6.0, scale, [](double) { return 0.0; }, 0.5f},
        {"bz16_scale_dome", 0, 6.0, scale, [](double) { return 1.0; }, 0.5f},
        {"bz16_chord_morph_dome", 0, 8.0, chord, [](double t) { return t < 1 ? 0.0 : t < 5 ? 0.5 - 0.5 * std::cos(3.14159 * (t - 1) / 2) : 0.0; }, 0.5f},
        {"bz16_chord_morph_gutter", 2, 8.0, chord, [](double t) { return t < 1 ? 0.0 : t < 5 ? 0.5 - 0.5 * std::cos(3.14159 * (t - 1) / 2) : 0.0; }, 0.5f},
        {"bz16_chord_morph_free", 3, 8.0, chord, [](double t) { return t < 1 ? 0.0 : t < 5 ? 0.5 - 0.5 * std::cos(3.14159 * (t - 1) / 2) : 0.0; }, 0.5f},
        {"bz16_hard_vs_soft", 0, 4.0, {{0.1, 60, 1.f}, {2.1, 60, 1.f}}, [](double) { return 0.0; }, 1.0f},
        {"bz16_dense_morph_stress", 1, 6.0, dense, [](double t) { return 0.5 - 0.5 * std::cos(3.14159 * t); }, 0.8f},
    };
    for (const auto& d : demos) {
        Engine::Params p;
        p.surface = d.surface;
        p.hardness = d.hard;
        double cpu; int maxV;
        std::vector<float> y;
        if (d.name == "bz16_hard_vs_soft") {
            // 前半は硬い、後半は柔らかいマレット
            Engine::Params q = p; q.hardness = 1.f;
            auto a = run(e, sr, 2.0, {{0.1, 60, 1.f}}, q, d.shape, cpu, maxV);
            q.hardness = 0.f;
            auto b = run(e, sr, 2.0, {{0.1, 60, 1.f}}, q, d.shape, cpu, maxV);
            y = a; y.insert(y.end(), b.begin(), b.end());
        } else {
            y = run(e, sr, d.dur, d.ev, p, d.shape, cpu, maxV);
        }
        float peak = 0; bool bad = false;
        for (float s : y) { peak = std::max(peak, std::abs(s)); bad |= !std::isfinite(s); }
        std::printf("%-26s ピーク %.3f (%+.1f dBFS)  最大同時発音 %2d  負荷 1コアの %.1f%%%s\n", d.name.c_str(), peak,
                    20 * std::log10(peak + 1e-12), maxV, 100 * cpu, bad ? "  ★NaN/Inf" : "");
        writeWav(outDir + "/" + d.name + ".wav", y, sr);
    }
    return 0;
}
