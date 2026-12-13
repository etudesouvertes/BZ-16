// 描いた Bar の有限要素法 (cpp/src/BarFem.h) の確認。
//   barcheck <data>          既存の Bar (data/tables_rod/bar.bin) を作り直して照合
//   barcheck <data> tune     倍音の比を指定して削りを求める (マリンバ 1:4:10、シロフォン 1:3:6 など)
#include "../src/BarFem.h"
#include <chrono>
#include <cstdio>
#include <fstream>
#include <string>

using namespace bz16;

int main(int argc, char** argv)
{
    const std::string data = argc > 1 ? argv[1] : "../data";
    const std::string mode = argc > 2 ? argv[2] : "check";
    constexpr int S = 11, M = 40, NX = 121, NY = 3;
    if (mode == "check") {
        std::ifstream f(data + "/tables_rod/bar.bin", std::ios::binary);
        std::vector<float> ref(2 * S * M + S * NY * NX * M);
        f.read(reinterpret_cast<char*>(ref.data()), std::streamsize(ref.size() * 4));
        if (!f) { std::printf("bar.bin が読めない\n"); return 1; }
        auto t0 = std::chrono::steady_clock::now();
        const auto raw = barfem::buildAxis([](double k) { return barfem::elemStandard(0.65 * k, 0.8, 200); }, S, M, NX, NY);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        double maxCent = 0, maxSig = 0, maxVal = 0;
        int used = 0;
        for (int s = 0; s < S; ++s)
            for (int i = 0; i < M; ++i) {
                const double a = ref[s * M + i], b = raw[s * M + i];
                if (a >= 1e5 || b >= 1e5) { if ((a >= 1e5) != (b >= 1e5)) std::printf("使うモードの数が違う s%d m%d %g %g\n", s, i, a, b); continue; }
                if (s == 0) ++used;
                maxCent = std::max(maxCent, std::abs(1200 * std::log2(b / a)));
                maxSig = std::max(maxSig, std::abs(double(raw[S * M + s * M + i]) / ref[S * M + s * M + i] - 1));
                // 値 (符号は段 0 で決まらないので、モードごとに内積の符号で合わせる)
                double dot = 0, amp = 0;
                for (int j = 0; j < NX; ++j) {
                    const size_t o = 2 * S * M + (size_t(s) * NY * NX + j) * M + i;
                    dot += ref[o] * raw[o];
                    amp = std::max(amp, double(std::abs(ref[o])));
                }
                const double sg = dot < 0 ? -1 : 1;
                for (int y = 0; y < NY; ++y)
                    for (int j = 0; j < NX; ++j) {
                        const size_t o = 2 * S * M + ((size_t(s) * NY + y) * NX + j) * M + i;
                        maxVal = std::max(maxVal, std::abs(sg * raw[o] - ref[o]) / amp);
                    }
            }
        std::printf("Bar の照合: 使うモード %d、周波数の差 最大 %.4f セント、減衰 %.2e、値 (モードの最大に対して) %.2e、%.0f ms\n",
                    used, maxCent, maxSig, maxVal, ms);
        for (int n : {60, 80, 100, 200}) {
            auto t = std::chrono::steady_clock::now();
            const auto r = barfem::ratios(barfem::elemStandard(0.65, 0.8, n));
            const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t).count();
            std::printf("  要素 %3d: 1 : %.4f : %.4f  (%.0f us)\n", n, r[0], r[1], us);
        }
        return 0;
    }
    if (mode == "tune") {
        const double targets[][2] = {{4, 10}, {3, 6}, {4, 9}, {3.5, 8}, {2.76, 5.40}, {5, 12}, {2, 4}, {6, 15}};
        for (auto& t : targets) {
            auto t0 = std::chrono::steady_clock::now();
            std::array<double, 2> got {};
            const auto c = barfem::tune(t[0], t[1], &got);
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            std::printf("目標 1:%.2f:%.2f → 1:%.3f:%.3f (%+.1f, %+.1f セント)  制御点", t[0], t[1], got[0], got[1],
                        1200 * std::log2(got[0] / t[0]), 1200 * std::log2(got[1] / t[1]));
            for (double v : c) std::printf(" %.3f", v);
            std::printf("  %.0f ms\n", ms);
        }
        return 0;
    }
    return 1;
}
