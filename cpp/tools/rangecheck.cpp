// MIDI の全域 (ノート 0〜127) で鳴らしたときの確認。マレット (Classic・Felt・Metal)、弓・フィードバック (Low・Mid・High) を
// Dome・Shape 0.5 で、0.1 秒に打鍵して 2 秒押さえ、離して 1 秒。ピーク・RMS・いちばん強い周波数 (鍵盤の音程からのセント)・NaN を表示する。
// 使い方: rangecheck <data ディレクトリ> [step=6] [ホストのサンプルレート=48000] [曲面=0] [変形量=0.5]
#include "../../plugin/Source/Engine.h"

#include <cmath>
#include <complex>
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

static void fft(std::vector<std::complex<double>>& a)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const double ang = -2 * 3.141592653589793 / double(len);
        const std::complex<double> wl(std::cos(ang), std::sin(ang));
        for (size_t i = 0; i < n; i += len) {
            std::complex<double> w(1);
            for (size_t k = 0; k < len / 2; ++k) {
                const auto u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}

// いちばん強い周波数 (Hz)。start から 2^15 サンプル、ハン窓、放物線補間
static double peakHz(const std::vector<float>& x, size_t start, int sr)
{
    const size_t N = 1 << 15;
    std::vector<std::complex<double>> a(N);
    for (size_t i = 0; i < N; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2 * 3.141592653589793 * double(i) / double(N - 1));
        a[i] = start + i < x.size() ? x[start + i] * w : 0.0;
    }
    fft(a);
    size_t best = 1;
    for (size_t k = 2; k < N / 2 - 1; ++k)
        if (std::abs(a[k]) > std::abs(a[best])) best = k;
    const double l = std::log(std::abs(a[best - 1]) + 1e-30), c = std::log(std::abs(a[best]) + 1e-30), r = std::log(std::abs(a[best + 1]) + 1e-30);
    const double d = 0.5 * (l - r) / (l - 2 * c + r);
    return (double(best) + d) * sr / double(N);
}

int main(int argc, char** argv)
{
    const std::string dir = argc > 1 ? argv[1] : "../data";
    const int step = argc > 2 ? std::atoi(argv[2]) : 6;
    const int SR = argc > 3 ? std::atoi(argv[3]) : 48000;
    constexpr int BLOCK = 128;
    ShapeTable tab;
    tab.load(dir + "/tables", {"dome", "saddle", "gutter", "free"});
    Engine eng;
    eng.init(tab);
    const auto map = readAll(dir + "/bowmap/bowmap.txt");
    eng.loadBowMap(std::string(map.begin(), map.end()));

    struct Case { const char* name; int exciter, mode, mallet; };
    const Case cases[] = {{"Classic", 0, 0, 0}, {"Felt", 0, 0, 1}, {"Metal", 0, 0, 4},
                          {"Bow Low", 1, 0, 0}, {"Bow Mid", 1, 1, 0}, {"Bow High", 1, 2, 0},
                          {"FB Low", 2, 0, 0}, {"FB Mid", 2, 1, 0}, {"FB High", 2, 2, 0}};
    std::vector<int> notes;
    for (int n = 0; n < 128; n += step) notes.push_back(n);
    if (notes.back() != 127) notes.push_back(127);

    int bad = 0;
    for (const auto& c : cases) {
        std::printf("== %s  (note: peak dBFS / RMS dB / strongest partial in cents from the key)\n", c.name);
        for (int note : notes) {
            eng.prepare(SR);
            Engine::Params p;
            p.surface = argc > 4 ? std::atoi(argv[4]) : 0;
            p.shape = argc > 5 ? float(std::atof(argv[5])) : 0.5f;
            p.exciter = c.exciter;
            p.bowMode = c.mode;
            p.mallet = c.mallet;
            eng.setParams(p);
            const int warn0 = eng.sustainWarning().count;
            const int n = int(3.1 * SR);
            std::vector<float> l(static_cast<size_t>(n)), r(static_cast<size_t>(n));
            for (int i = 0; i < n; i += BLOCK) {
                if (i == int(0.1 * SR) / BLOCK * BLOCK) eng.noteOn(note, 0.8f);
                if (i == int(2.1 * SR) / BLOCK * BLOCK) eng.noteOff(note);
                eng.render(l.data() + i, r.data() + i, std::min(BLOCK, n - i));
            }
            int nan = 0;
            double peak = 0, e = 0;
            for (int i = 0; i < n; ++i) {
                for (float* s : {&l[size_t(i)], &r[size_t(i)]})
                    if (!std::isfinite(*s)) { ++nan; *s = 0; }
                peak = std::max(peak, double(std::abs(l[size_t(i)])));
                peak = std::max(peak, double(std::abs(r[size_t(i)])));
            }
            const size_t a = size_t(c.exciter == 0 ? 0.12 * SR : 1.2 * SR);
            for (size_t i = a; i < a + size_t(SR / 2); ++i) e += double(l[i]) * l[i];
            const double keyHz = 261.6255653 * std::pow(2.0, (note - 60) / 12.0);
            const double f = peakHz(l, a, SR);
            const double cents = 1200 * std::log2(f / keyHz);
            const bool warned = eng.sustainWarning().count != warn0;  // 狙ったモードで持続しなかった (画面に知らせる)
            std::printf("  %3d %8.1fHz: %6.1f %6.1f  %+8.0f c (%.0f Hz)%s%s%s\n", note, keyHz, 20 * std::log10(peak + 1e-20),
                        10 * std::log10(e / (SR / 2) + 1e-20), cents, f, nan ? "  NaN!" : "", peak > 1.0 ? "  CLIP" : "",
                        warned ? "  WARN" : "");
            bad += nan;
        }
    }
    return bad ? 1 : 0;
}
