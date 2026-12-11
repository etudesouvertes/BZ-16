// 張った板 (ドラムヘッドの準備、手順 1) を確かめる。縁を固定した円板に張力 T をかけ、
// β = T R² / D (張力と曲げの比) を変えて振動数の比を見る。β が大きいと円形の膜 (ベッセル関数の零点の比
// 1 : 1.594 : 2.136 : 2.296 : 2.653 …) に、β = 0 なら固定した円板 (Leissa) に近づくはず。
// 張力の項は修正 Morley (頂点の 1 次補間の勾配) と Morley の勾配そのままの 2 通りを比べる。
// 最後に、いくつかの β で円板を打った音を out/drumhead_*.wav に書き出す (耳で確かめる用の簡単な合成)。
// 使い方: tensioncheck [音を書き出さないなら 0]
#include "../src/OutlineMesh.h"
#include "../src/ShellFem.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

using namespace bz16;
using Clock = std::chrono::steady_clock;
static double secs(Clock::time_point a) { return std::chrono::duration<double>(Clock::now() - a).count(); }
constexpr double kPi = 3.141592653589793;

static void writeWav(const std::string& path, const std::vector<float>& x, int sr)
{
    std::ofstream f(path, std::ios::binary);
    auto u32 = [&](uint32_t v) { f.write(reinterpret_cast<const char*>(&v), 4); };
    auto u16 = [&](uint16_t v) { f.write(reinterpret_cast<const char*>(&v), 2); };
    const uint32_t bytes = uint32_t(x.size() * 2);
    f.write("RIFF", 4); u32(36 + bytes); f.write("WAVE", 4);
    f.write("fmt ", 4); u32(16); u16(1); u16(1); u32(uint32_t(sr)); u32(uint32_t(sr * 2)); u16(2); u16(16);
    f.write("data", 4); u32(bytes);
    for (float v : x) u16(uint16_t(int16_t(std::lround(std::clamp(v, -1.0f, 1.0f) * 32767))));
}

int main(int argc, char** argv)
{
    const bool audio = !(argc > 1 && std::atoi(argv[1]) == 0);
    const double D = ShellFem::kE * std::pow(ShellFem::kH, 3) / (12 * (1 - ShellFem::kNu * ShellFem::kNu));
    const double R = std::sqrt(0.06 / kPi);
    outline::Anchors circ;
    for (int i = 0; i < 8; ++i) circ[size_t(i)] = {std::cos(2 * kPi * i / 8), std::sin(2 * kPi * i / 8)};
    // 円形の膜: j_{n,s} (重なるモードは 2 つずつ)
    const double jz[] = {2.4048, 3.8317, 3.8317, 5.1356, 5.1356, 5.5201, 6.3802, 6.3802, 7.0156, 7.0156, 7.5883, 7.5883, 8.4172, 8.4172, 8.6537};
    constexpr int kCmp = 15;
    const double betas[] = {0, 10, 100, 1e3, 1e4, 1e5};

    for (double hmax : {0.004, 0.003}) {
        ShellMesh m = outline::makeMesh(outline::polygon(circ), hmax, 0.75 * hmax);
        ShellFem fem;
        fem.init(m, true);
        for (bool p1 : {true, false}) {
            if (!p1 && hmax < 0.004) continue;
            const auto Kt = fem.tensionMatrix(p1);
            std::printf("円 (要素 %.0f mm、三角形 %d)、張力の勾配: %s\n", hmax * 1000, m.nt, p1 ? "修正 Morley (1 次)" : "Morley");
            for (double beta : betas) {
                const auto t0 = Clock::now();
                const double T = beta * D / (R * R);
                const auto r = fem.solveTension(Kt, T, kCmp);
                double worst = 0;
                std::printf("  β=%-7g T=%9.1f N/m  最低 %8.2f Hz (膜なら %8.2f Hz):", beta, T, r.freqs[0],
                            jz[0] / (2 * kPi * R) * std::sqrt(T / (ShellFem::kRho * ShellFem::kH)));
                for (int k = 0; k < kCmp; ++k) {
                    const double ratio = r.freqs[size_t(k)] / r.freqs[0];
                    if (k < 9) std::printf(" %.3f", ratio);
                    worst = std::max(worst, std::abs(ratio / (jz[k] / jz[0]) - 1));
                }
                std::printf("  膜の比との差 最大 %.1f%% (%.1f 秒)\n", 100 * worst, secs(t0));
            }
        }
    }
    std::printf("膜の比:");
    for (int k = 0; k < 9; ++k) std::printf(" %.3f", jz[k] / jz[0]);
    std::printf("\n");

    if (!audio) return 0;
    // 音: 打つ点と聴く点の値で各モードの大きさを決め、最低モードを 110 Hz にそろえて鳴らす
    ShellMesh m = outline::makeMesh(outline::polygon(circ), 0.004, 0.003);
    ShellFem fem;
    fem.init(m, true);
    const auto Kt = fem.tensionMatrix(true);
    auto nearest = [&](double x, double y) {
        int best = 0;
        double bd = 1e30;
        for (int g = 0; g < m.ng; ++g) {
            const double d = std::hypot(m.probe[size_t(g) * 2] - x, m.probe[size_t(g) * 2 + 1] - y);
            if (d < bd) { bd = d; best = g; }
        }
        return best;
    };
    const int gs = nearest(0.30 * R, 0.10 * R), gp = nearest(-0.45 * R, 0.25 * R);
    constexpr int kModes = 60, kSr = 48000;
    const double audioBetas[] = {0, 300, 3000, 3e4};
    const double notes[] = {110.0, 165.0, 220.0};
    std::vector<float> all;
    for (double beta : audioBetas) {
        const double T = beta * D / (R * R);
        const auto r = fem.solveTension(Kt, T, kModes);
        std::vector<float> buf;
        for (double f0 : notes) {
            const double sc = f0 / r.freqs[0];
            const size_t n = size_t(2.2 * kSr);
            std::vector<double> y(n, 0.0);
            for (int k = 0; k < kModes; ++k) {
                const double f = r.freqs[size_t(k)] * sc;
                if (f > 0.45 * kSr) break;
                const double a = r.values[size_t(gs) * kModes + k] * r.values[size_t(gp) * kModes + k];
                const double tc = 1.2 / (1.0 + std::pow(f / 400.0, 1.3));  // 減衰の時定数 (秒)、高いほど短い
                const double tm = 0.0015;                                  // マレットの接触時間 (高域を落とす)
                const double mallet = std::abs(std::cos(kPi * f * tm)) / std::max(1e-3, std::abs(1 - std::pow(2 * f * tm, 2)));
                const double w = 2 * kPi * f / kSr, dec = std::exp(-1.0 / (tc * kSr));
                double e = a * std::min(mallet, 1.0);
                for (size_t i = 0; i < n; ++i) { y[i] += e * std::sin(w * double(i)); e *= dec; }
            }
            double pk = 1e-12;
            for (double v : y) pk = std::max(pk, std::abs(v));
            for (double v : y) buf.push_back(float(0.7 * v / pk));
            buf.insert(buf.end(), size_t(0.2 * kSr), 0.0f);
        }
        char name[64];
        std::snprintf(name, sizeof(name), "out/drumhead_beta%g.wav", beta);
        writeWav(name, buf, kSr);
        all.insert(all.end(), buf.begin(), buf.end());
        all.insert(all.end(), size_t(0.5 * kSr), 0.0f);
        std::printf("書き出し %s (β=%g、最低モードを 110/165/220 Hz に)\n", name, beta);
    }
    writeWav("out/drumhead_all.wav", all, kSr);
    std::printf("書き出し out/drumhead_all.wav (β = 0, 300, 3000, 30000 の順)\n");
    return 0;
}
