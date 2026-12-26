// ゴングの音量・負荷 (Engine 経由)。gonglevel <data> level|load|comb|rebar|rebarload|rebarmorph|wav <出力先>
// level: 大きさ・マレット・強さ・Bloom ごとの最大の瞬時ラウドネス (K 特性、400 ms、左右の和、LUFS) とピーク (dBFS)。Volume 0 dB
#include "../../plugin/Source/Engine.h"
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <thread>
using namespace bz16;
constexpr int SR = 48000, BLOCK = 64;
struct R { double lufs, peak; };

static R measure(Engine& e, const Engine::Params& p, int note, float vel, double sec)
{
    e.prepare(SR);
    e.setParams(p);
    e.noteOn(note, vel);
    std::vector<float> l(size_t(sec * SR) / BLOCK * BLOCK), r(l.size());
    for (size_t i = 0; i < l.size(); i += BLOCK) e.render(&l[i], &r[i], BLOCK);
    double pk = 0;
    std::vector<double> c(l.size() + 1);
    for (int ch = 0; ch < 2; ++ch) {
        const auto& x = ch ? r : l;
        double a1 = 0, a2 = 0, b1 = 0, b2 = 0;
        for (size_t i = 0; i < x.size(); ++i) {
            pk = std::max(pk, double(std::abs(x[i])));
            const double w = x[i] + 1.69065929318241 * a1 - 0.73248077421585 * a2, y = 1.53512485958697 * w - 2.69169618940638 * a1 + 1.19839281085285 * a2;
            a2 = a1; a1 = w;
            const double u = y + 1.99004745483398 * b1 - 0.99007225036621 * b2, z = u - 2 * b1 + b2;
            b2 = b1; b1 = u;
            c[i + 1] += z * z;
        }
    }
    for (size_t i = 0; i < l.size(); ++i) c[i + 1] += c[i];
    double m = 1e-20;
    const size_t w = size_t(0.4 * SR);
    for (size_t i = 0; i + w < c.size(); i += SR / 10) m = std::max(m, (c[i + w] - c[i]) / double(w));
    return {-0.691 + 10 * std::log10(m), 20 * std::log10(pk + 1e-12)};
}

int main(int argc, char** argv)
{
    if (argc < 3) return 2;
    const std::string dir = argv[1], mode = argv[2];
    _mm_setcsr(_mm_getcsr() | 0x8040);
    ShapeTable tab;
    tab.load(dir + "/tables", {"dome", "saddle", "gutter", "free"});
    std::ifstream f(dir + "/gong/disc.bin", std::ios::binary);
    const std::vector<char> b((std::istreambuf_iterator<char>(f)), {});
    auto slurp = [&](const char* n) { std::ifstream g(dir + n, std::ios::binary); return std::vector<char>((std::istreambuf_iterator<char>(g)), {}); };
    const auto rb = slurp("/rebar/bundle.bin"), rr = slurp("/rebar/rest.bin");
    auto make = [&] { auto e = std::make_unique<Engine>(); e->init(tab); if (!e->setGongTable(b.data(), b.size()) || !e->setRebarTables(rb.data(), rb.size(), rr.data(), rr.size())) std::exit(1); return e; };
    Engine::Params p;
    p.surface = kGongSurface;
    p.shape = 1;
    p.material = 2;
    p.width = 0.7f;
    // 行ごとに別のスレッドで音量を測って表にする
    struct Row { std::string name; Engine::Params p; float vel; double sec; };
    auto table = [&](const std::vector<Row>& rows, const std::vector<int>& notes) {
        std::vector<std::string> out(rows.size());
        std::atomic<size_t> next {0};
        std::vector<std::thread> th;
        for (int t = 0; t < 8; ++t) th.emplace_back([&] {
            _mm_setcsr(_mm_getcsr() | 0x8040);
            auto e = make();
            for (size_t i; (i = next++) < rows.size();) {
                char s[64];
                std::snprintf(s, sizeof s, "%-20s", rows[i].name.c_str());
                out[i] = s;
                for (int n : notes) { const auto x = measure(*e, rows[i].p, n, rows[i].vel, rows[i].sec); std::snprintf(s, sizeof s, " %6.1f/%5.1f", x.lufs, x.peak); out[i] += s; }
            }
        });
        for (auto& t : th) t.join();
        std::printf("%-20s", "LUFS/peak");
        for (int n : notes) std::printf(" %13d", n);
        std::printf("\n");
        for (auto& s : out) std::printf("%s\n", s.c_str());
    };
    if (mode.rfind("rebar", 0) == 0) {
        p.surface = kRebarSurface;
        p.shape = 0;
        p.material = 1;
    }
    if (mode == "rebar") {  // 鉄筋の束: 本数・強さ・ハンマー・Morph ごとの音量
        std::vector<Row> rows;
        for (int k = 0; k < kNumRebarShapes; ++k) { auto q = p; q.rebarShape = k; rows.push_back({kRebarShapes[k].name, q, 0.7f, 2}); }
        for (float v : {0.1f, 0.3f, 0.5f, 1.f}) rows.push_back({"19 v" + std::to_string(v).substr(0, 3), p, v, 2});
        for (int m = 1; m < kNumMallets; ++m) { auto q = p; q.mallet = m; rows.push_back({kMallets[m].name, q, 0.7f, 2}); }
        for (float h : {0.f, 1.f}) { auto q = p; q.hardness = h; rows.push_back({"Hardness " + std::to_string(int(h)), q, 0.7f, 2}); }
        for (float k : {0.33f, 0.5f, 1.f}) { auto q = p; q.shape = k; rows.push_back({"Morph " + std::to_string(k).substr(0, 4), q, 0.7f, 2}); }
        table(rows, {24, 36, 48, 60, 72, 84, 96, 108});
    } else if (mode == "rebarload") {
        using Clock = std::chrono::steady_clock;
        for (double sr : {48000.0, 96000.0})
            for (int kind = 0; kind < 4; ++kind) {
                auto e = make();
                e->prepare(sr);
                auto q = p;
                if (kind == 2) { q.lfoDepth = 0.5f; q.lfoRate = 5; q.shape = 0.5f; }
                e->setParams(q);
                std::vector<float> l(BLOCK), r(BLOCK);
                std::vector<double> t;
                int n = 0;
                const int blocks = int(5 * sr / BLOCK), every = int((kind == 1 ? 0.1 : 0.25) * sr / BLOCK);
                for (int i = 0; i < blocks; ++i) {
                    if (kind == 3) { q.pitchBend = float(2 * std::sin(6.28 * i * BLOCK / sr)); e->setParams(q); }
                    const auto t0 = Clock::now();
                    if (i % every == 0) e->noteOn(kind == 1 ? 36 + (7 * n++) % 24 : 48, 0.8f);
                    e->render(l.data(), r.data(), BLOCK);
                    t.push_back(std::chrono::duration<double>(Clock::now() - t0).count() * sr / BLOCK * 100);
                }
                double sum = 0;
                for (double x : t) sum += x;
                std::sort(t.begin(), t.end());
                const char* names[] = {"one key, 4 hits/s", "a new key every 0.1 s", "LFO on Morph", "pitch bend moving"};
                std::printf("%.0f kHz %-22s mean %5.1f%%  99%% %5.1f%%  worst %5.1f%%\n", sr / 1000, names[kind], sum / double(t.size()), t[t.size() * 99 / 100], t.back());
            }
    } else if (mode == "rebarmorph") {  // Morph で何が変わるか: 時間ごとの音量 (400Hz 以上・全体) と、LFO・エンベロープで動かしたとき
        auto e = make();
        auto run = [&](const char* name, Engine::Params q, double sec) {
            e->prepare(SR);
            e->setParams(q);
            std::vector<float> l(size_t(sec * SR) / BLOCK * BLOCK), r(l.size());
            e->noteOn(48, 0.8f);
            for (size_t i = 0; i < l.size(); i += BLOCK) e->render(&l[i], &r[i], BLOCK);
            std::printf("%-24s", name);
            for (double a : {0.0, 0.05, 0.1, 0.2, 0.4, 0.8, 1.5, 3.0, 5.0}) {
                if (a + 0.05 > sec) break;
                double x = 0, y = 0;
                for (size_t i = size_t(a * SR) + 1; i < size_t((a + 0.05) * SR); ++i) { x += l[i] * l[i]; const double d = l[i] - l[i - 1]; y += d * d; }
                std::printf(" %4.0f/%4.0f", 10 * std::log10(x / (0.05 * SR) + 1e-12), 10 * std::log10(y / (0.05 * SR) + 1e-12));
            }
            std::printf("  active %d\n", e->activeVoices());
        };
        for (float k : {0.f, 0.1f, 0.2f, 0.33f, 0.5f, 0.75f, 1.f}) { auto q = p; q.shape = k; run(("Morph " + std::to_string(k).substr(0, 4)).c_str(), q, 6); }
        for (float rate : {1.f, 5.f, 10.f}) for (float d : {0.1f, 0.5f}) { auto q = p; q.shape = 0.5f; q.lfoDepth = d; q.lfoRate = rate; run(("LFO " + std::to_string(int(rate)) + " Hz, " + std::to_string(d).substr(0, 3)).c_str(), q, 6); }
        { auto q = p; q.envAmount = 1; q.envAttack = 0; q.envDecay = 1; run("env 1 -> 0 in 1 s", q, 6); }
        { auto q = p; q.shape = 1; q.envAmount = -1; q.envDecay = 1; run("env 0 -> 1 in 1 s", q, 6); }
    } else if (mode == "comb") {  // オルゴール: 箱・Morph・マレットごとの音量、64 本を鳴らし続けたときの負荷
        auto q = p;
        q.surface = kCombSurface;
        auto e = make();
        auto row = [&](const std::string& name) {
            std::printf("%-22s", name.c_str());
            for (int n : {24, 36, 48, 60, 72, 84, 96, 108, 127}) { const auto r = measure(*e, q, n, 0.7f, 0.8); std::printf(" %6.1f/%5.1f", r.lufs, r.peak); }
            std::printf("\n");
        };
        for (q.combBox = 0; q.combBox < kNumCombBoxes; ++q.combBox)
            for (float k : {0.f, 1.f}) { q.shape = k; row(std::string(kCombBoxes[q.combBox].name) + (k > 0 ? " tip 1" : " tip 0")); }
        q.combBox = 2;
        q.shape = 0.3f;
        for (q.mallet = 1; q.mallet < kNumMallets; ++q.mallet) row(kMallets[q.mallet].name);
        q.mallet = 0;
        q.pin = 1;
        row("Pin noise 1");
        for (int kind = 0; kind < 2; ++kind) {  // 0: 同じ 64 本、1: LFO で動かしながら
            q = p; q.surface = kCombSurface; q.combBox = 3; q.unison = 2; q.uniDetune = 2.5f; q.shape = 0.5f; q.lfoDepth = kind ? 0.5f : 0.f; q.lfoRate = 5; q.decay = 4;
            e->prepare(SR);
            e->setParams(q);
            std::vector<float> l(BLOCK), r(BLOCK);
            std::vector<double> t;
            for (int i = 0; i < 5 * SR / BLOCK; ++i) {
                const auto t0 = std::chrono::steady_clock::now();
                if (i % 750 == 0) for (int j = 0; j < 32; ++j) e->noteOn(40 + j, 0.8f);
                e->render(l.data(), r.data(), BLOCK);
                t.push_back(std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() * SR / BLOCK * 100);
            }
            double sum = 0;
            for (double x : t) sum += x;
            std::sort(t.begin(), t.end());
            std::printf("load, %d teeth%s: mean %.1f%%, 99%% %.1f%%\n", e->activeVoices(), kind ? " + LFO" : "", sum / double(t.size()), t[t.size() * 99 / 100]);
        }
    } else if (mode == "level") {
        std::vector<Row> rows;
        for (float v : {0.1f, 0.3f, 0.7f, 1.f}) rows.push_back({"Classic v" + std::to_string(v).substr(0, 3), p, v, 3});
        for (int m = 1; m < kNumMallets; ++m) { auto q = p; q.mallet = m; rows.push_back({std::string(kMallets[m].name) + " v0.7", q, 0.7f, 3}); }
        for (float k : {0.f, 0.5f}) { auto q = p; q.shape = k; rows.push_back({"Bloom " + std::to_string(k).substr(0, 3) + " v0.7", q, 0.7f, 3}); }
        for (float h : {0.f, 1.f}) { auto q = p; q.hardness = h; rows.push_back({"Hardness " + std::to_string(int(h)) + " v0.7", q, 0.7f, 3}); }
        { auto q = p; q.surface = 0; rows.push_back({"(plate) v0.7", q, 0.7f, 3}); }
        table(rows, {12, 24, 36, 48, 60, 72, 84, 96, 108, 127});
    } else if (mode == "start") {  // 1 枚を用意する時間 (µs)
        GongTable t;
        t.load(b.data(), b.size());
        auto v = std::make_unique<GongVoice>();
        for (int n : {24, 36, 60, 84}) {
            std::vector<double> x;
            for (int i = 0; i < 2000; ++i) {
                const auto t0 = std::chrono::steady_clock::now();
                v->start(t, gongRadius(n), SR);
                const auto t1 = std::chrono::steady_clock::now();
                v->setDamping(0.15, 3.1e-4, 1);
                x.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
                if (i == 1999) std::printf("  damping %.0f", std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t1).count());
            }
            std::sort(x.begin(), x.end());
            std::printf("  note %d: median %.0f, 99%% %.0f\n", n, x[1000], x[1980]);
        }
    } else if (mode == "load") {
        using Clock = std::chrono::steady_clock;
        for (double sr : {48000.0, 96000.0})
            for (int kind = 0; kind < 3; ++kind) {  // 0: 押さえた 4 枚を 1 秒ごとに強く叩く、1: 0.1 秒ごとに別の鍵 (奪い続ける)、2: Bloom 0
                auto e = make();
                e->prepare(sr);
                auto q = p;
                if (kind == 2) q.shape = 0;
                e->setParams(q);
                std::vector<float> l(BLOCK), r(BLOCK);
                std::vector<double> t;
                int n = 0;
                const int blocks = int(5 * sr / BLOCK), every = int((kind == 1 ? 0.1 : 1.0) * sr / BLOCK);
                for (int i = 0; i < blocks; ++i) {
                    const auto t0 = Clock::now();
                    if (i % every == 0) for (int j = 0; j < 4; ++j) e->noteOn(kind == 1 ? 24 + (7 * n++) % 48 : 36 + 7 * j, 1.f);
                    e->render(l.data(), r.data(), BLOCK);
                    t.push_back(std::chrono::duration<double>(Clock::now() - t0).count() * sr / BLOCK * 100);
                }
                double sum = 0;
                for (double x : t) sum += x;
                std::sort(t.begin(), t.end());
                std::printf("%.0f kHz %-28s mean %5.1f%%  99%% %5.1f%%  worst %5.1f%%\n", sr / 1000, kind == 0 ? "4 gongs, hit every second" : kind == 1 ? "4 new gongs every 0.1 s" : "Bloom 0", sum / t.size(),
                            t[t.size() * 99 / 100], t.back());
            }
    }
}
