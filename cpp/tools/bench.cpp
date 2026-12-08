// 速度測定: 16ボイス×40モード、内部 88.2kHz、全ボイスが弓で発音し続け、形も変形し続ける (最悪に近い条件)。
// 形状パラメータは32サンプルごとにテーブルから補間し直す (周波数・減衰・弓/収音/打点の3点)。
// 使い方: bench <data ディレクトリ> [秒数]
#include "../src/ModalVoice.h"
#include "../src/ShapeTable.h"
#include <chrono>
#include <cstdio>
#include <string>
#include <vector>

using namespace bz16;

constexpr double SRS = 88200.0;
constexpr int SHAPE_BLOCK = 32;
constexpr int VOICES = 16;

struct Result { double sec; double sum; };

template <typename T>
static Result runBench(const ShapeTable& tab, double seconds, bool morph, bool bow, bool mallet, bool pre)
{
    const int nm = tab.nModes;
    const std::vector<std::string> axes = {"dome", "saddle", "gutter", "free"};
    std::vector<ModalVoice<T>> voices(VOICES);
    for (int v = 0; v < VOICES; ++v) {
        voices[v].prepare(nm, SRS);
        voices[v].pi.target = 7;
        voices[v].pi.enabled = true;
        voices[v].v[7] = T(0.05);
    }
    T w[kMaxModes], sig[kMaxModes], pb[kMaxModes], pp[kMaxModes], ps[kMaxModes], f[kMaxModes];
    auto update = [&](int v, double k) {
        const auto& ax = axes[v % 4];
        tab.freqs(ax, k, f);
        for (int i = 0; i < nm; ++i) {
            w[i] = T(2 * 3.141592653589793) * f[i];
            sig[i] = T(1.2) + T(1.75e-6) * f[i] * f[i];
        }
        tab.values(ax, k, 0.112, 0.03, pb);
        tab.values(ax, k, -0.05, -0.045, pp);
        tab.values(ax, k, 0.06, 0.035, ps);
        voices[v].setShape(w, sig, pb, pp, ps);
    };
    // 前計算: ボイスごとに全段の周波数と3点のモード値 (ノートオン時に1回)
    const int S = tab.nSteps;
    std::vector<std::vector<T>> PF(VOICES), PB(VOICES), PP(VOICES), PS(VOICES);
    for (int v = 0; v < VOICES; ++v) {
        const auto& ax = axes[v % 4];
        PF[v].resize(size_t(S) * nm); PB[v].resize(size_t(S) * nm); PP[v].resize(size_t(S) * nm); PS[v].resize(size_t(S) * nm);
        tab.stepFreqs(ax, PF[v].data());
        tab.stepValues(ax, 0.112, 0.03, PB[v].data());
        tab.stepValues(ax, -0.05, -0.045, PP[v].data());
        tab.stepValues(ax, 0.06, 0.035, PS[v].data());
    }
    auto updatePre = [&](int v, double k) {
        int i; double tt; tab.stepOf(k, i, tt);
        const T t = T(tt), u = T(1) - t;
        const T *f0 = &PF[v][size_t(i) * nm], *f1 = f0 + nm;
        const T *b0 = &PB[v][size_t(i) * nm], *b1 = b0 + nm;
        const T *p0 = &PP[v][size_t(i) * nm], *p1 = p0 + nm;
        const T *s0 = &PS[v][size_t(i) * nm], *s1 = s0 + nm;
        for (int m = 0; m < nm; ++m) {
            const T fm = u * f0[m] + t * f1[m];
            w[m] = T(2 * 3.141592653589793) * fm;
            sig[m] = T(1.2) + T(1.75e-6) * fm * fm;
            pb[m] = u * b0[m] + t * b1[m];
            pp[m] = u * p0[m] + t * p1[m];
            ps[m] = u * s0[m] + t * s1[m];
        }
        voices[v].setShape(w, sig, pb, pp, ps);
    };
    for (int v = 0; v < VOICES; ++v) update(v, 0.0);

    const long n = long(seconds * SRS);
    double sum = 0;
    const auto t0 = std::chrono::steady_clock::now();
    for (long s = 0; s < n; s += SHAPE_BLOCK) {
        for (int v = 0; v < VOICES; ++v) {
            if (morph) {
                // ボイスごとに位相をずらして 0→1→0 を 4 秒周期で往復
                const double ph = std::fmod(double(s) / SRS / 4.0 + v / double(VOICES), 1.0);
                const double k = ph < 0.5 ? 2 * ph : 2 - 2 * ph;
                if (pre) updatePre(v, k); else update(v, k);
            }
            auto& voice = voices[v];
            for (int j = 0; j < SHAPE_BLOCK; ++j) {
                const long t = s + j;
                const T Fm = (mallet && t % 44100 == 100 + v) ? T(1) : T(0);
                sum += double(voice.tick(bow ? T(4.0) : T(0), T(0.17), Fm));
            }
        }
    }
    const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    return {sec, sum};
}

int main(int argc, char** argv)
{
    const std::string dir = argc > 1 ? argv[1] : "../data";
    const double seconds = argc > 2 ? std::atof(argv[2]) : 10.0;
    ShapeTable tab;
    tab.load(dir + "/tables", {"dome", "saddle", "gutter", "free"});
    std::printf("%d ボイス × %d モード、内部 %.1f kHz、音声 %.0f 秒分、1 スレッド\n", VOICES, tab.nModes, SRS / 1000, seconds);
    struct Cfg { const char* name; bool morph, bow, mallet, pre; };
    const Cfg cfgs[] = {
        {"弓＋変形 (毎回補間)", true, true, false, false},
        {"弓＋変形 (前計算)", true, true, false, true},
        {"弓のみ (形は固定)", false, true, false, false},
        {"マレット＋変形 (毎回補間)", true, false, true, false},
        {"マレット＋変形 (前計算)", true, false, true, true},
        {"マレットのみ (形は固定)", false, false, true, false},
    };
    for (const auto& c : cfgs) {
        for (int pass = 0; pass < 2; ++pass) {
            const Result r = pass == 0 ? runBench<double>(tab, seconds, c.morph, c.bow, c.mallet, c.pre)
                                       : runBench<float>(tab, seconds, c.morph, c.bow, c.mallet, c.pre);
            std::printf("  %-30s %-6s  %6.3f 秒  → 1コアの %5.1f%%   (checksum %.3e)\n",
                        c.name, pass == 0 ? "double" : "float", r.sec, 100 * r.sec / seconds, r.sum);
        }
    }
    return 0;
}
