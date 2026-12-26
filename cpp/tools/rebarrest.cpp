// 叩く前の、重みで落ち着いた束の形を作る -> data/rebar/rest.bin
//   rebarrest <data> [スレッド数]     (先に python/rebar/export_rebar.py)
// きつさは 0 から順に締めていく。大きな減衰をかけて 1 秒 + 0.2 秒動かし、残りの速さを表示する
#include "../src/RebarTable.h"
#include <atomic>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <memory>
#include <thread>
using namespace bz16;

int main(int argc, char** argv)
{
    if (argc < 2) return 1;
    const std::string dir = argv[1];
    std::ifstream in(dir + "/rebar/bundle.bin", std::ios::binary);
    const std::vector<char> raw((std::istreambuf_iterator<char>(in)), {});
    RebarTable tab;
    if (!tab.loadBundle(raw.data(), raw.size())) { std::puts("cannot load bundle.bin"); return 1; }
    const int notes = tab.hi - tab.lo + 1, jobs = kNumRebarShapes * notes;
    std::vector<std::vector<char>> out(static_cast<size_t>(jobs));
    std::vector<double> left(static_cast<size_t>(jobs));
    std::vector<double> far(static_cast<size_t>(jobs));  // いちばん大きく動いた鉄筋の、並べた位置からのずれ
    std::atomic<int> next {0};
    std::vector<std::thread> th;
    for (int i = 0; i < (argc > 2 ? std::atoi(argv[2]) : 8); ++i)
        th.emplace_back([&] {
            _mm_setcsr(_mm_getcsr() | 0x8040);
            auto b = std::make_unique<BundleVoice>();
            BundleTable t;
            std::vector<double> q, q2;
            const double sr = 88200;
            for (int j; (j = next++) < jobs;) {
                const int shape = j / notes, note = tab.lo + j % notes;
                tab.make(shape, note, 0, t);
                b->start(t, sr);
                setRebarTightness(*b, 0);
                b->wake();
                float l, r;
                auto run = [&](double sec, double sigma) { b->setMute(sigma); for (int i = 0; i < int(sec * sr); ++i) { b->wake(); b->tick(l, r); } };
                float k0 = 0;
                for (int level = 0; level < kRebarLevels; ++level) {
                    const float k = float(level) / float(kRebarLevels - 1);
                    if (level) for (int s = 1; s <= 100; ++s) { const float x = k0 + (k - k0) * float(s) / 100; setRebarTightness(*b, x); run(0.001, 40); }
                    k0 = k;
                    run(level ? 0.6 : 2.5, 40); run(0.2, 400);
                    b->position(q);
                    run(0.05, 400);
                    b->position(q2);
                    double d = 0;
                    for (size_t i = 0; i < q.size(); ++i) d = std::max(d, std::abs(q2[i] - q[i]));
                    for (size_t i = 0; i < q2.size(); i += size_t(t.M)) far[size_t(j)] = std::max(far[size_t(j)], std::abs(q2[i]));
                    left[size_t(j)] = std::max(left[size_t(j)], d);
                    tab.pack(shape, note, q2, t, out[size_t(j)]);
                }
            }
        });
    for (auto& x : th) x.join();
    if (std::getenv("BZ_DIAG"))
        for (int j = 0; j < jobs; ++j)
            if (left[size_t(j)] > 2e-6) std::printf("%s note %d: %.3g um, far %.3g mm\n", kRebarShapes[j / notes].name, tab.lo + j % notes, left[size_t(j)] * 1e6, far[size_t(j)] * 1e3);
    std::ofstream f(dir + "/rebar/rest.bin", std::ios::binary);
    f.write("RST1", 4);
    size_t n = 4;
    for (auto& x : out) { f.write(x.data(), std::streamsize(x.size())); n += x.size(); }
    for (int s = 0; s < kNumRebarShapes; ++s) {
        double m = 0;
        for (int i = 0; i < notes; ++i) m = std::max(m, left[size_t(s * notes + i)]);
        std::printf("%s: still moving at most %.3g um per 50 ms\n", kRebarShapes[s].name, m * 1e6);
    }
    std::printf("%zu bytes\n", n);
}
