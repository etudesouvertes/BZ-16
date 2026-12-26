// 鉄筋の束の 1 音の確認。
//   bundlecheck <束.bin> <出力.f32> <レート> <秒> <打つ速さ>[,<秒>:<速さ>...]   L・R・地面の力 を 44.1kHz で書き出す
//   bundlecheck <束.bin> load <レート>                                          負荷
//   bundlecheck <束.bin> roll <レート>                                          0.12 秒ごとに 60 秒叩き続ける
#include "../src/BundleVoice.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>

using namespace bz16;

int main(int argc, char** argv)
{
    if (argc < 4) return 1;
    _MM_SET_FLUSH_ZERO_MODE(_MM_FLUSH_ZERO_ON);
    _mm_setcsr(_mm_getcsr() | 0x40);
    std::ifstream in(argv[1], std::ios::binary);
    std::vector<char> raw((std::istreambuf_iterator<char>(in)), {});
    BundleTable t;
    if (!t.load(raw.data(), raw.size())) { std::puts("cannot load"); return 1; }
    auto b = std::make_unique<BundleVoice>();
    const std::string mode = argv[2];
    const double sr = std::atof(argv[3]);
    float l, r;
    if (mode == "load") {
        using clock = std::chrono::steady_clock;
        b->start(t, sr);
        const int block = (int) (64 * sr / 44100);
        std::vector<double> ms;
        double sum = 0; float keep = 0;
        for (int k = 0; k < (int) (10 * sr / block); ++k) {
            if (k % (int) (sr / block) == 0) b->hit(4);                    // 1 秒ごと
            const auto t0 = clock::now();
            for (int i = 0; i < block; ++i) { b->tick(l, r); keep += l; }
            ms.push_back(std::chrono::duration<double>(clock::now() - t0).count() * sr / block * 100);
            sum += ms.back();
        }
        const double n = (double) ms.size();
        b->start(t, sr); b->hit(4);
        int s = 0;
        while (b->awake && s < 30 * sr) { b->tick(l, r); ++s; }
        std::printf("one hit: stops after %.1f s   ", s / sr);
        std::sort(ms.begin(), ms.end());
        std::printf("%.0f Hz: mean %.1f%%  99%% block %.1f%%  max %.1f%% of one core (%g)\n", sr, sum / n, ms[(size_t) (n * 0.99)], ms.back(), keep * 0);
        return 0;
    }
    if (mode == "roll") {
        b->start(t, sr);
        const int gap = (int) (0.12 * sr);
        for (int block = 0; block < 6; ++block) {                          // 10 秒ずつ
            double e = 0, peak = 0, sq = 0, c = 0;
            for (int i = 0; i < (int) (10 * sr); ++i) {
                if (i % gap == 0) b->hit(4);
                b->tick(l, r);
                sq += l * l + r * r; peak = std::max(peak, (double) std::fabs(l)); c += b->contacts;
                if (i % 64 == 0) e = std::max(e, b->energy());
            }
            std::printf("%2d-%2d s  rms %.4g  peak %.4g  max energy %.2f J  touching %.1f\n", block * 10, block * 10 + 10, std::sqrt(sq / (20 * sr)), peak, e, c / (10 * sr));
        }
        return 0;
    }
    if (argc < 6) return 1;
    b->start(t, sr);
    std::vector<std::pair<double, float>> hits;
    const std::string s = argv[5];
    for (size_t p = 0; p < s.size();) {
        const size_t e = std::min(s.find(',', p), s.size());
        const std::string x = s.substr(p, e - p); const size_t c = x.find(':');
        hits.push_back(c == std::string::npos ? std::pair { 0.0, (float) std::atof(x.c_str()) } : std::pair { std::atof(x.c_str()), (float) std::atof(x.c_str() + c + 1) });
        p = e + 1;
    }
    const int every = (int) std::lround(sr / 44100);
    std::vector<float> out;
    double e0 = b->energy(), emax = 0; size_t h = 0;
    for (int i = 0; i < (int) (std::atof(argv[4]) * sr); ++i) {
        if (h < hits.size() && i >= hits[h].first * sr) b->hit(hits[h++].second);
        b->tick(l, r);
        if (i % every == 0) out.insert(out.end(), { l, r, 0.0f });
        out.back() += b->ground / (float) every;
        if (i % 16 == 0) emax = std::max(emax, b->energy());
    }
    std::ofstream(argv[2], std::ios::binary).write((const char*) out.data(), (std::streamsize) (4 * out.size()));
    std::printf("energy rest %.3f J, max - rest %.3f J\n", e0, emax - e0);
}
