// プラグインと同じ Engine で WAV を書き出す (試聴・確認用)。
// 使い方: render <data ディレクトリ> <出力ディレクトリ> [compare]
// compare を付けると、ステップ4の比較用の音 (CLAUDE.md「比較する音」) だけを書き出す。
#include "../../plugin/Source/Engine.h"
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <functional>
#include <sstream>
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

// 音符: 開始・長さ (0 なら離鍵しない)・鍵・強さ
struct Note { double t, len; int note; float vel; };

struct Demo {
    std::string name;
    Engine::Params p;
    double dur;
    std::vector<Note> notes;
    std::function<double(double)> shape;
};

static std::vector<float> run(Engine& e, int sr, const Demo& d, double& cpu, int& maxVoices)
{
    e.setParams(d.p);
    e.prepare(sr);
    const int block = 128;
    const int n = int(d.dur * sr);
    std::vector<float> out(size_t(n), 0.f);
    struct Ev { double t; bool on; int note; float vel; };
    std::vector<Ev> ev;
    for (const auto& x : d.notes) {
        ev.push_back({x.t, true, x.note, x.vel});
        if (x.len > 0) ev.push_back({x.t + x.len, false, x.note, 0});
    }
    std::stable_sort(ev.begin(), ev.end(), [](const Ev& a, const Ev& b) { return a.t < b.t; });
    size_t k = 0;
    maxVoices = 0;
    Engine::Params p = d.p;
    const auto t0 = std::chrono::steady_clock::now();
    for (int s = 0; s < n; s += block) {
        const int m = std::min(block, n - s);
        p.shape = float(d.shape(double(s) / sr));
        e.setParams(p);
        while (k < ev.size() && ev[k].t * sr < s + m) {
            if (ev[k].on) e.noteOn(ev[k].note, ev[k].vel); else e.noteOff(ev[k].note);
            ++k;
        }
        e.render(out.data() + s, m);
        maxVoices = std::max(maxVoices, e.activeVoices());
    }
    cpu = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / d.dur;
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
    {
        std::ifstream f(dir + "/bowmap/bowmap.txt");
        std::stringstream ss; ss << f.rdbuf();
        e.loadBowMap(ss.str());
    }
    const int sr = 48000;

    auto flat = [](double) { return 0.0; };
    auto curved = [](double) { return 1.0; };
    auto swell = [](double t) { return t < 1 ? 0.0 : t < 5 ? 0.5 - 0.5 * std::cos(3.14159 * (t - 1) / 2) : 0.0; };
    auto mk = [](int surface, int exciter, int bowMode, float hard) {
        Engine::Params p; p.surface = surface; p.exciter = exciter; p.bowMode = bowMode; p.hardness = hard; return p;
    };
    const int scaleNotes[] = {48, 52, 55, 60, 64, 67, 72, 76};
    std::vector<Note> scale, chord, dense, bowScale, bowChord, bowRange;
    for (int i = 0; i < 8; ++i) scale.push_back({0.1 + 0.5 * i, 0, scaleNotes[i], 0.8f});
    for (int i = 0; i < 4; ++i) chord.push_back({0.1 + 0.01 * i, 0, scaleNotes[i + 2], 0.9f});
    for (int i = 0; i < 64; ++i) dense.push_back({0.05 + 0.06 * i, 0.05, 36 + (i * 7) % 48, 1.0f});
    for (int i = 0; i < 8; ++i) bowScale.push_back({0.1 + 1.0 * i, 0.8, scaleNotes[i], 0.6f});
    for (int i = 0; i < 4; ++i) bowChord.push_back({0.1, 6.0, scaleNotes[i + 2], 0.6f});
    const int range[] = {36, 48, 60, 72, 84};
    for (int i = 0; i < 5; ++i) bowRange.push_back({0.1 + 1.6 * i, 1.3, range[i], 0.6f});

    const int M = int(Exciter::Mallet), B = int(Exciter::Bow), F = int(Exciter::Feedback);
    const std::vector<Demo> demos = {
        {"bz16_scale_flat", mk(0, M, 0, 0.5f), 6.0, scale, flat},
        {"bz16_scale_dome", mk(0, M, 0, 0.5f), 6.0, scale, curved},
        {"bz16_chord_morph_dome", mk(0, M, 0, 0.5f), 8.0, chord, swell},
        {"bz16_chord_morph_gutter", mk(2, M, 0, 0.5f), 8.0, chord, swell},
        {"bz16_chord_morph_free", mk(3, M, 0, 0.5f), 8.0, chord, swell},
        {"bz16_dense_morph_stress", mk(1, M, 0, 0.8f), 6.0, dense, [](double t) { return 0.5 - 0.5 * std::cos(3.14159 * t); }},
        {"bz16_bow_scale_low", mk(0, B, 0, 0.5f), 9.0, bowScale, flat},
        {"bz16_bow_scale_mid", mk(0, B, 1, 0.5f), 9.0, bowScale, flat},
        {"bz16_bow_scale_high", mk(0, B, 2, 0.5f), 9.0, bowScale, flat},
        {"bz16_bow_range_low", mk(0, B, 0, 0.5f), 8.5, bowRange, flat},
        {"bz16_bow_chord_morph_dome", mk(0, B, 0, 0.5f), 8.0, bowChord, swell},
        {"bz16_bow_chord_morph_free", mk(3, B, 0, 0.5f), 8.0, bowChord, swell},
        {"bz16_bow_on_dome", mk(0, B, 0, 0.5f), 9.0, bowScale, curved},
        {"bz16_feedback_scale_low", mk(0, F, 0, 0.5f), 9.0, bowScale, flat},
        {"bz16_feedback_scale_mid", mk(0, F, 1, 0.5f), 9.0, bowScale, flat},
        {"bz16_feedback_scale_high", mk(0, F, 2, 0.5f), 9.0, bowScale, flat},
        {"bz16_feedback_chord_morph_dome", mk(0, F, 0, 0.5f), 8.0, bowChord, swell},
    };
    // ステップ4の比較用の音
    auto morph = [](double t) { return t < 0.5 || t > 6.5 ? 0.0 : 0.5 - 0.5 * std::cos(2 * 3.14159265 * (t - 0.5) / 6); };
    std::vector<Demo> compare;
    const char* names[] = {"C3", "C4", "C5"};
    for (int i = 0; i < 3; ++i)
        for (int v = 0; v < 2; ++v)
            compare.push_back({std::string("cmp1_mallet_") + names[i] + (v ? "_strong" : "_soft"), mk(0, M, 0, 0.5f), 4.0,
                               {{0.1, 0, 48 + 12 * i, v ? 1.0f : 0.4f}}, flat});
    compare.push_back({"cmp2_bow_C3", mk(0, B, 0, 0.5f), 6.0, {{0.1, 4.0, 48, 0.6f}}, flat});
    compare.push_back({"cmp2_feedback_C3", mk(0, F, 0, 0.5f), 6.0, {{0.1, 4.0, 48, 0.6f}}, flat});
    const std::vector<Note> triad = {{0.1, 0, 60, 0.9f}, {0.11, 0, 64, 0.9f}, {0.12, 0, 67, 0.9f}};
    const std::vector<Note> bowTriad = {{0.1, 6.5, 60, 0.6f}, {0.1, 6.5, 64, 0.6f}, {0.1, 6.5, 67, 0.6f}};
    const char* surf[] = {"dome", "saddle", "gutter", "free"};
    for (int s = 0; s < 4; ++s) {
        compare.push_back({std::string("cmp3_mallet_morph_") + surf[s], mk(s, M, 0, 0.5f), 8.0, triad, morph});
        compare.push_back({std::string("cmp4_bow_morph_") + surf[s], mk(s, B, 0, 0.5f), 8.5, bowTriad, morph});
    }
    const bool cmp = argc > 3 && std::string(argv[3]) == "compare";
    for (const auto& d : cmp ? compare : demos) {
        double cpu; int maxV;
        const auto y = run(e, sr, d, cpu, maxV);
        float peak = 0; bool bad = false;
        for (float s : y) { peak = std::max(peak, std::abs(s)); bad |= !std::isfinite(s); }
        std::printf("%-32s ピーク %.3f (%+.1f dBFS)  最大同時発音 %2d  負荷 1コアの %.1f%%%s\n", d.name.c_str(), peak,
                    20 * std::log10(peak + 1e-12), maxV, 100 * cpu, bad ? "  ★NaN/Inf" : "");
        writeWav(outDir + "/" + d.name + ".wav", y, sr);
    }
    return 0;
}
