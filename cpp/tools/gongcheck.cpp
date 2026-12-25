// ゴングの 1 音の確認。gongcheck <data> <出力先>: python/gong/check_cpp.py が比べる波形 (float32、L・R 交互) と負荷
#include "../src/GongVoice.h"
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
using namespace bz16;
using Clock = std::chrono::steady_clock;

static std::vector<float> pulse(double J, double ms, double sr)
{
    std::vector<float> w((size_t) (ms * 1e-3 * sr));
    double s = 0;
    for (size_t i = 0; i < w.size(); ++i) s += 0.5 - 0.5 * std::cos(2 * 3.14159265358979323846 * (i + 0.5) / w.size());
    for (size_t i = 0; i < w.size(); ++i) w[i] = (float) (J * (0.5 - 0.5 * std::cos(2 * 3.14159265358979323846 * (i + 0.5) / w.size())) / s * sr);
    return w;
}

// 非線形を省くしきい値ごとの、割合と、省かないときとの差 (帯域を分けず、2 kHz 未満・以上のおおまかな 2 つ)
static void quietTable(const GongTable& t)
{
    struct C { const char* n; double a, J, ms; };
    for (const C& c : { C { "2m soft", 1, 1, 14 }, C { "2m strong", 1, 20, 8 }, C { "1m mid", .5, 3, 6 }, C { "50cm soft", .25, .3, 5 }, C { "50cm mid", .25, 1.5, 4 } }) {
        std::vector<float> ref;
        for (float th : { 0.0f, 1e-4f, 1e-3f, 3e-3f }) {
            auto v = std::make_unique<GongVoice>();
            v->start(t, c.a, 44100); v->setDamping(0.15, 3.1e-4, 1); v->quiet = th;
            const auto p = pulse(c.J, c.ms, 44100);
            std::vector<float> o(44100 * 20); float r; size_t on = 0, first = 0;
            for (size_t i = 0; i < o.size(); ++i) { v->tick(i < p.size() ? p[i] : 0.0f, o[i], r); on += v->active; if (!v->active && !first) first = i; }
            if (th == 0) { ref = o; continue; }
            printf("%-10s しきい値 %.0e  計算 %3.0f%% (最初に省いた時刻 %4.1f 秒)  音量の差 (低/高) ", c.n, th, 100.0 * on / o.size(), first / 44100.0);
            for (double s : { 1.0, 5.0, 10.0, 18.0 }) {
                double e[4] {}; float l1 = 0, l2 = 0; const float k = 0.25f;
                for (size_t i = (size_t) (s * 44100); i < (size_t) ((s + 1) * 44100); ++i) {
                    l1 += k * (o[i] - l1); l2 += k * (ref[i] - l2);
                    e[0] += l1 * l1; e[1] += l2 * l2; e[2] += (o[i] - l1) * (o[i] - l1); e[3] += (ref[i] - l2) * (ref[i] - l2);
                }
                printf(" %+.1f/%+.1f", 10 * std::log10(e[0] / e[1]), 10 * std::log10(e[2] / e[3]));
            }
            printf(" dB\n");
        }
    }
}

// Bloom を速く動かしてもエネルギーが増えないか (2 秒までに叩き終え、10 秒までの最大の振幅を 1 秒ごとに)
static void bloomTable(const GongTable& t)
{
    for (int mode = 0; mode < 5; ++mode) for (double a : { 1.0, 0.25 }) {
        auto v = std::make_unique<GongVoice>();
        v->start(t, a, 44100); v->setDamping(0.15, 3.1e-4, 0.25);  // Decay を長くして、増えやすい条件で
        const auto p = pulse(a == 1 ? 20 : 5, a == 1 ? 8 : 3, 44100);
        const char* names[] = { "一定 1", "一定 0", "LFO 2 Hz 0-1", "LFO 10 Hz 0-1", "LFO 10 Hz 0.25-1" };
        printf("%-18s %3.0f cm  1 秒ごとのエネルギー (J):", names[mode], a * 200);
        for (int i = 0; i < 441000; ++i) {
            if (i % 32 == 0 && mode) {
                const double s = 0.5 + 0.5 * std::cos(2 * 3.14159265358979 * (mode == 2 ? 2 : 10) * i / 44100.0);
                v->setBloom(mode == 1 ? 0.0f : (float) (mode == 4 ? 0.25 + 0.75 * s : s));
            }
            float l, r; v->tick(i < (int) p.size() ? p[(size_t) i] : 0.0f, l, r);
            if (i % 44100 == 22050) printf(" %.3g", v->energy());
        }
        printf("\n");
    }
}

int main(int argc, char** argv)
{
    if (argc < 3) return 2;
    std::ifstream f(std::string(argv[1]) + "/gong/disc.bin", std::ios::binary);
    std::vector<char> b((std::istreambuf_iterator<char>(f)), {});
    GongTable t;
    if (!t.load(b.data(), b.size())) { printf("disc.bin?\n"); return 1; }
    _mm_setcsr(_mm_getcsr() | 0x8040);
    if (std::string(argv[2]) == "quiet") { quietTable(t); return 0; }
    if (std::string(argv[2]) == "bloom") { bloomTable(t); return 0; }
    struct Case { const char* name; double a, J, ms; float quiet, bloom; };
    const Case cases[] = { { "2m_ff", 1, 45, 7, 0, 1 }, { "2m_strong", 1, 20, 8, 0, 1 }, { "2m_soft", 1, 1, 14, 0, 1 }, { "1m_strong", .5, 10, 4.5, 0, 1 },
                           { "50cm_ff", .25, 10, 2.5, 0, 1 }, { "1m_linear", .5, 10, 4.5, 0, 0 },
                           { "2m_soft_skip", 1, 1, 14, GongVoice::kQuiet, 1 }, { "1m_strong_skip", .5, 10, 4.5, GongVoice::kQuiet, 1 } };
    auto v = std::make_unique<GongVoice>();
    for (const auto& c : cases) {
        const double sr = 44100;
        v->start(t, c.a, sr); v->setDamping(0.15, 3.1e-4, 1); v->setBloom(c.bloom); v->quiet = c.quiet;
        const auto p = pulse(c.J, c.ms, sr);
        std::vector<float> o((size_t) (8 * sr) * 2);
        size_t on = 0; const auto t0 = Clock::now();
        for (size_t i = 0; i < o.size() / 2; ++i) {
            const size_t k = i - 882;
            v->tick(i >= 882 && k < p.size() ? p[k] : 0.0f, o[2 * i], o[2 * i + 1]);
            on += v->active;
        }
        const double s = std::chrono::duration<double>(Clock::now() - t0).count();
        printf("%-15s modes %d rows %d  1 音 %.2f%%  非線形を計算した割合 %.0f%%\n", c.name, v->modes, v->rows, s / 8 * 100, 200.0 * on / o.size());
        std::ofstream(std::string(argv[2]) + "/cpp_" + c.name + ".f32", std::ios::binary).write((char*) o.data(), (std::streamsize) (o.size() * 4));
    }
    // 4 音を同時に (48 kHz、64 サンプルごと、最強で非線形を計算し続ける)
    std::vector<std::unique_ptr<GongVoice>> vs;
    double startMs = 0;
    for (int i = 0; i < 4; ++i) {
        vs.push_back(std::make_unique<GongVoice>());
        const auto t0 = Clock::now();
        vs[i]->start(t, 1.0 / (1 << (i / 2)), 48000);  vs[i]->setDamping(0.15, 3.1e-4, 1);
        startMs = std::max(startMs, std::chrono::duration<double, std::milli>(Clock::now() - t0).count());
    }
    const auto p = pulse(30, 5, 48000);
    double worst = 0, sum = 0; float x, y, acc = 0;
    const int blocks = 48000 * 10 / 64;
    for (int n = 0; n < blocks; ++n) {
        const auto t0 = Clock::now();
        for (auto& g : vs) for (int i = 0; i < 64; ++i) { const size_t k = (size_t) (n * 64 + i) % 48000; g->tick(k < p.size() ? p[k] : 0.0f, x, y); acc += x + y; }
        const double s = std::chrono::duration<double>(Clock::now() - t0).count();
        sum += s; worst = std::max(worst, s);
    }
    printf("4 音 (48 kHz) 平均 %.1f%%  最悪のブロック %.1f%%  start %.3f ms  %s\n", sum / 10 * 100, worst / (64 / 48000.0) * 100, startMs, std::isfinite(acc) ? "" : "NaN!");
}
