// コイルばねの確認 (Engine 経由)。springcheck <data> level|load|raw <出力先>
//   level: 大きさ・鍵・マレット・強さ・Morph ごとの最大の瞬時ラウドネス (LUFS、左右の和、Volume 0 dB) / ピーク (dBFS)
//   load: 1 コアに対する割合。raw: 照合用の波形 (python/spring/check_cpp.py)
#include "../../plugin/Source/Engine.h"
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
using namespace bz16;
constexpr int SR = 48000, BLOCK = 64;

static std::string measure(Engine& e, const Engine::Params& p, int note, float vel, double sec)
{
    e.prepare(SR);
    e.setParams(p);
    e.noteOn(note, vel);
    std::vector<float> l(size_t(sec * SR) / BLOCK * BLOCK), r(l.size());
    for (size_t i = 0; i < l.size(); i += BLOCK) e.render(&l[i], &r[i], BLOCK);
    double pk = 0;
    std::vector<double> c(l.size() + 1);
    for (const auto* x : {&l, &r}) {
        double a1 = 0, a2 = 0, b1 = 0, b2 = 0;
        for (size_t i = 0; i < x->size(); ++i) {
            pk = std::max(pk, double(std::abs((*x)[i])));
            const double w = (*x)[i] + 1.69065929318241 * a1 - 0.73248077421585 * a2, y = 1.53512485958697 * w - 2.69169618940638 * a1 + 1.19839281085285 * a2;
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
    char s[40];
    std::snprintf(s, sizeof s, " %6.1f/%5.1f", -0.691 + 10 * std::log10(m), 20 * std::log10(pk + 1e-12));
    return s;
}

int main(int argc, char** argv)
{
    if (argc < 3) return 2;
    const std::string dir = argv[1], mode = argv[2];
    _mm_setcsr(_mm_getcsr() | 0x8040);
    ShapeTable tab;
    tab.load(dir + "/tables", {"dome", "saddle", "gutter", "free"});
    std::ifstream f(dir + "/spring/coils.bin", std::ios::binary);
    const std::vector<char> b((std::istreambuf_iterator<char>(f)), {});
    auto make = [&] { auto e = std::make_unique<Engine>(); e->init(tab); if (!e->setSpringTable(b.data(), b.size())) { std::puts("bad table"); std::exit(1); } return e; };
    Engine::Params p;
    p.surface = kSpringSurface;
    p.shape = 0;
    p.material = 1;
    p.width = 1;
    if (mode == "raw" && argc > 3) {
        for (int s = 0; s < kNumSprings; ++s) for (int note : {48, 72}) {
            auto e = make();
            p.springShape = s;
            e->prepare(SR);
            e->setParams(p);
            std::vector<float> l(SR / BLOCK * BLOCK), r(l.size());
            e->noteOn(note, 0.7f);
            for (size_t i = 0; i < l.size(); i += BLOCK) e->render(&l[i], &r[i], BLOCK);
            std::ofstream o(std::string(argv[3]) + "/" + std::to_string(s) + "_" + std::to_string(note) + ".f32", std::ios::binary);
            o.write(reinterpret_cast<const char*>(l.data()), std::streamsize(l.size() * 4));
            o.write(reinterpret_cast<const char*>(r.data()), std::streamsize(r.size() * 4));
        }
    } else if (mode == "level") {
        struct Row { std::string name; Engine::Params p; float vel; };
        std::vector<Row> rows;
        p.width = 0.7f;
        for (int s = 0; s < kNumSprings; ++s) for (float k : {0.f, 0.5f, 1.f}) { auto q = p; q.springShape = s; q.shape = k; rows.push_back({std::string(kSpringShapes[s].name) + " morph " + std::to_string(k).substr(0, 3), q, 0.7f}); }
        for (int m = 1; m < kNumMallets; ++m) for (float k : {0.f, 1.f}) { auto q = p; q.mallet = m; q.shape = k; rows.push_back({std::string(kMallets[m].name) + " morph " + std::to_string(int(k)), q, 0.7f}); }
        for (float v : {0.1f, 0.3f, 1.f}) rows.push_back({"velocity " + std::to_string(v).substr(0, 3), p, v});
        for (int s = 0; s < kNumSprings; ++s) for (float x : {0.01f, 0.5f, 1.f}) { auto q = p; q.springShape = s; q.scrape = x; q.shape = 0.5f; rows.push_back({std::string(kSpringShapes[s].name) + " scrape " + std::to_string(x).substr(0, 4), q, 0.7f}); }
        { auto q = p; q.surface = 0; q.material = 0; rows.push_back({"(plate)", q, 0.7f}); }
        std::vector<std::string> out(rows.size());
        std::atomic<size_t> next {0};
        std::vector<std::thread> th;
        for (int t = 0; t < 8; ++t) th.emplace_back([&] {
            _mm_setcsr(_mm_getcsr() | 0x8040);
            auto e = make();
            for (size_t i; (i = next++) < rows.size();) for (int n : {12, 24, 36, 48, 60, 72, 84, 96, 108}) out[i] += measure(*e, rows[i].p, n, rows[i].vel, 2);
        });
        for (auto& t : th) t.join();
        for (size_t i = 0; i < rows.size(); ++i) std::printf("%-20s%s\n", rows[i].name.c_str(), out[i].c_str());
    } else if (mode == "load") {
        using Clock = std::chrono::steady_clock;
        const char* names[] = {"8 low notes, hit every second", "a new note every 0.05 s", "8 notes, bend and LFO moving", "8 scrapes"};
        for (double sr : {48000.0, 96000.0}) for (int kind = 0; kind < 4; ++kind) {
            auto e = make();
            e->prepare(sr);
            auto q = p;
            q.shape = 0.5f;
            q.springShape = 0;
            q.decay = 2;
            if (kind == 2) { q.lfoDepth = 0.5f; q.lfoRate = 5; }
            if (kind == 3) q.scrape = 0.8f;
            e->setParams(q);
            std::vector<float> l(BLOCK), r(BLOCK);
            std::vector<double> t;
            int n = 0;
            const int every = int((kind == 1 ? 0.05 : 1.0) * sr / BLOCK);
            for (int i = 0; i < int(4 * sr / BLOCK); ++i) {
                if (kind == 2) { q.pitchBend = float(2 * std::sin(6.28 * i * BLOCK / sr)); e->setParams(q); }
                const auto t0 = Clock::now();
                if (i % every == 0) { if (kind == 1) e->noteOn(36 + (7 * n++) % 36, 0.8f); else for (int j = 0; j < 8; ++j) e->noteOn(36 + 2 * j, 0.8f); }
                e->render(l.data(), r.data(), BLOCK);
                t.push_back(std::chrono::duration<double>(Clock::now() - t0).count() * sr / BLOCK * 100);
            }
            double sum = 0;
            for (double x : t) sum += x;
            std::sort(t.begin(), t.end());
            std::printf("%.0f kHz %-30s mean %5.1f%%  99%% %5.1f%%  worst %5.1f%%\n", sr / 1000, names[kind], sum / double(t.size()), t[t.size() * 99 / 100], t.back());
        }
    }
    return 0;
}
