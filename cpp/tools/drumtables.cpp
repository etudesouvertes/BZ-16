// ドラムヘッドの表 (手順 2)。縁を固定した平板に張力をかけ、Shape (k) で張力を変える軸 drum.bin を作る。
// 並びは data/tables の軸と同じ (freqs[S][M], sigma[S][M], values[S][G][M]、float32)。段 0 は固定した平板そのもの。
// 張力: β = T R² / D (R は同じ面積の円の半径) を段ごとに決めた値にする (kBetas)。k = 0 で固定した板、
//   k = 1 で β = 1e4 (円形の膜の比と 0.2% 以内、実際のドラムヘッドに近い)。間の値は、モードの比の変化
//   (2 番目と 40 番目のモードの比が、板から膜までのどこまで進んだか) が段ごとにほぼ均等になるよう選んだ。
// 周波数は段ごとに、いちばん低いモードが平板の最低モードと同じになるよう倍率をかける (張力では音色だけが変わり、
// 音の高さは動かない。張力を物理どおりにすると k = 1 で最低音が約 20 倍になり、Shape の変化で何オクターブも動くため)。
// 重なったモードの対は前の段の向きにそろえる (ShellFem::buildTensionAxis)。
// 使い方: drumtables <data> <出力ディレクトリ> [スレッド数] [β の並び (カンマ区切り 11 個、試す用)]
#include "../src/ShellFem.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace bz16;
using Clock = std::chrono::steady_clock;
static double secs(Clock::time_point a) { return std::chrono::duration<double>(Clock::now() - a).count(); }

int main(int argc, char** argv)
{
    if (argc < 3) { std::fprintf(stderr, "usage: drumtables <data> <out> [threads] [betas]\n"); return 1; }
    const std::string dir = argv[1], out = argv[2];
    const int threads = argc > 3 ? std::atoi(argv[3]) : 8;
    constexpr int M = ShellFem::kDrumModes, E = ShellFem::kDrumExtra, S = 11;
    constexpr double kPi = 3.141592653589793;
    std::vector<double> kBetas(std::begin(ShellFem::kDrumBetas), std::end(ShellFem::kDrumBetas));  // 既定は ShellFem の段
    if (argc > 4) {
        kBetas.clear();
        for (const char* q = argv[4]; *q;) {
            char* e;
            kBetas.push_back(std::strtod(q, &e));
            q = *e ? e + 1 : e;
        }
        if (int(kBetas.size()) != S) { std::fprintf(stderr, "need %d betas\n", S); return 1; }
    }
    std::filesystem::create_directories(out);

    ShellMesh mesh;
    mesh.loadFile(dir + "/mesh/mesh.bin");
    ShellFem fem;
    fem.init(mesh, true);
    fem.blockDepth = 0;  // Spectra
    const auto flat = fem.drumFlat(M + E);
    const int G = mesh.ng;
    std::vector<float> flatF(size_t(M + E)), flatV(size_t(G) * M);
    for (int m = 0; m < M + E; ++m) flatF[size_t(m)] = float(flat.freqs[size_t(m)]);
    for (int g = 0; g < G; ++g)
        for (int m = 0; m < M; ++m) flatV[size_t(g) * M + m] = float(flat.values[size_t(g) * (M + E) + m]);

    const double D = ShellFem::kE * std::pow(ShellFem::kH, 3) / (12 * (1 - ShellFem::kNu * ShellFem::kNu));
    const double R = std::sqrt(0.06 / kPi);
    auto beta = [&](double k) { return kBetas[size_t(std::lround(k * (S - 1)))]; };
    // 既定の段なら ShellFem::drumTension (描いた輪郭の計算と同じ式)
    const bool def = std::equal(kBetas.begin(), kBetas.end(), std::begin(ShellFem::kDrumBetas));
    auto tension = [&](double k) { return def ? ShellFem::drumTension(k, S) : beta(k) * D / (R * R); };

    const auto t0 = Clock::now();
    auto blob = fem.buildTensionAxis(tension, flatF.data(), flatV.data(), M, E, S, threads);
    std::printf("解いた: %.1f 秒\n", secs(t0));

    // 段ごとに最低モードを平板の最低モードにそろえる
    std::vector<float> lows(S);
    for (int s = 0; s < S; ++s) {
        float lo = 1e30f;
        for (int m = 0; m < M; ++m) lo = std::min(lo, blob[size_t(s) * M + m]);
        lows[size_t(s)] = lo;
    }
    ShellFem::normalizeDrumAxis(blob, M, S, flat.freqs[0]);
    for (int s = 0; s < S; ++s) {
        const float* f = &blob[size_t(s) * M];
        std::printf("段 %2d  β=%7g  最低 %8.1f Hz (倍率 %6.3f)  比:", s, beta(double(s) / (S - 1)), lows[size_t(s)], lows[size_t(s)] / flat.freqs[0]);
        for (int m = 1; m < 9; ++m) std::printf(" %.3f", f[m] / f[0]);
        std::printf("  40 番目 %.2f  %d 番目 %.2f\n", f[39] / f[0], M, f[M - 1] / f[0]);
    }
    // 段の間のモード値の一致 (MAC が 0.95 未満のもの)
    const float* V = &blob[size_t(S) * M * 2];
    for (int s = 1; s < S; ++s)
        for (int m = 0; m < M; ++m) {
            double ab = 0, aa = 0, bb = 0;
            for (int g = 0; g < G; ++g) {
                const double a = V[(size_t(s - 1) * G + g) * M + m], b = V[(size_t(s) * G + g) * M + m];
                ab += a * b; aa += a * a; bb += b * b;
            }
            if (ab * ab / (aa * bb) < 0.95) std::printf("  段 %d→%d モード %d: MAC %.2f\n", s - 1, s, m + 1, ab * ab / (aa * bb));
        }
    // 進み具合 (0 = 板、1 = β 最大): 2 番目と 40 番目のモードの比
    for (int m : {1, 39, M - 1}) {
        std::printf("進み具合 (%d 番目):", m + 1);
        const double r0 = blob[size_t(m)] / blob[0], r1 = blob[size_t(S - 1) * M + m] / blob[size_t(S - 1) * M];
        for (int s = 0; s < S; ++s) std::printf(" %.2f", (r0 - blob[size_t(s) * M + m] / blob[size_t(s) * M]) / (r0 - r1));
        std::printf("\n");
    }
    std::ofstream(out + "/drum.bin", std::ios::binary)
        .write(reinterpret_cast<const char*>(blob.data()), std::streamsize(blob.size() * sizeof(float)));
    std::printf("書き出し: %s/drum.bin\n", out.c_str());
    return 0;
}
