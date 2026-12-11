// 縁を固定した板の形状テーブルを作る (B-2)。data/tables と同じ形式で <出力>/tables.json と dome/saddle/gutter/free.bin。
// メッシュは埋め込みと同じ data/mesh/mesh.bin (Python の表と同じ格子点)。固有値は Spectra (厳密) で解く。
// 使い方: clamptables <data> <出力ディレクトリ> [スレッド数] [比べる: 1 ならまとめて解く方式 (depth 1・2) との差を表示]
#include "../src/ShellFem.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace bz16;
using Clock = std::chrono::steady_clock;
static double secs(Clock::time_point a) { return std::chrono::duration<double>(Clock::now() - a).count(); }

struct Axis { const char* name; std::array<double, 16> h; };
static const Axis kAxes[] = {
    {"dome", {0, 0, 0, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 0, 0, 0}},
    {"saddle", {1, 1. / 3, -1. / 3, -1, 1. / 3, 1. / 9, -1. / 9, -1. / 3, -1. / 3, -1. / 9, 1. / 9, 1. / 3, -1, -1. / 3, 1. / 3, 1}},
    {"gutter", {1, 1, 1, 1, -1. / 3, -1. / 3, -1. / 3, -1. / 3, -1. / 3, -1. / 3, -1. / 3, -1. / 3, 1, 1, 1, 1}},
    {"free", {0, 1, -1, 0, 1, -1, 1, -1, -1, 1, -0.5, 1, 0, -1, 1, 0.5}},
};

int main(int argc, char** argv)
{
    if (argc < 3) { std::fprintf(stderr, "usage: clamptables <data> <out> [threads] [compare]\n"); return 1; }
    const std::string dir = argv[1], out = argv[2];
    const int threads = argc > 3 ? std::atoi(argv[3]) : 8;
    const bool compare = argc > 4 && std::atoi(argv[4]) != 0;
    constexpr int M = 40, E = 8, S = 11;
    std::filesystem::create_directories(out);

    ShellMesh mesh;
    mesh.loadFile(dir + "/mesh/mesh.bin");
    ShellFem fem;
    fem.init(mesh, true);
    fem.blockDepth = 0;  // Spectra
    auto t0 = Clock::now();
    const auto& flat = fem.flatModes(M + E);
    const int G = mesh.ng;
    std::vector<float> flatF(size_t(M + E)), flatV(size_t(G) * M);
    for (int m = 0; m < M + E; ++m) flatF[size_t(m)] = float(flat.freqs[size_t(m)]);
    for (int g = 0; g < G; ++g)
        for (int m = 0; m < M; ++m) flatV[size_t(g) * M + m] = float(flat.values[size_t(g) * (M + E) + m]);
    std::printf("平板 %.1f 秒  最低 %.2f Hz  比:", secs(t0), flat.freqs[0]);
    for (int k = 1; k < 8; ++k) std::printf(" %.3f", flat.freqs[size_t(k)] / flat.freqs[0]);
    std::printf("\n");

    for (const auto& ax : kAxes) {
        t0 = Clock::now();
        std::vector<double> minMac;
        const auto blob = fem.buildAxis(ax.h, flatF.data(), flatV.data(), M, E, S, threads, nullptr, &minMac);
        std::ofstream f(out + "/" + ax.name + ".bin", std::ios::binary);
        f.write(reinterpret_cast<const char*>(blob.data()), std::streamsize(blob.size() * sizeof(float)));
        double mm = 1;
        for (int s = 1; s < S; ++s) mm = std::min(mm, minMac[size_t(s)]);
        std::printf("%-7s %.1f 秒  最小 MAC %.3f  最低モード k=1 %+.0f セント  k=1 のモード 1〜6 の比:", ax.name, secs(t0), mm,
                    1200 * std::log2(blob[size_t(10) * M] / blob[0]));
        for (int k = 1; k < 6; ++k) std::printf(" %.3f", blob[size_t(10) * M + k] / blob[size_t(10) * M]);
        std::printf("\n");
        if (compare)
            for (int depth : {1, 2}) {
                ShellFem f2;
                f2.init(mesh, true);
                f2.blockDepth = depth;
                const auto t1 = Clock::now();
                const auto b2 = f2.buildAxis(ax.h, flatF.data(), flatV.data(), M, E, S, threads);
                double worst = 0, sum = 0;
                for (int i = 0; i < S * M; ++i) {
                    const double c = std::abs(1200 * std::log2(double(b2[size_t(i)]) / blob[size_t(i)]));
                    worst = std::max(worst, c);
                    sum += c;
                }
                std::printf("    まとめて解く方式 depth %d: %.1f 秒  周波数の差 平均 %.2f セント 最大 %.2f セント\n", depth, secs(t1),
                            sum / (S * M), worst);
            }
    }

    // 見出し: data/tables/tables.json の flat_f0 を書き換え、edge を足す
    std::ifstream jf(dir + "/tables/tables.json", std::ios::binary);
    std::stringstream ss;
    ss << jf.rdbuf();
    std::string js = ss.str();
    const auto p = js.find("\"flat_f0\":");
    const auto e = js.find_first_of(",}", p);
    char buf[64];
    std::snprintf(buf, sizeof buf, "\"flat_f0\": %.14g", flat.freqs[0]);
    js.replace(p, e - p, buf);
    js.insert(1, "\"edge\": \"clamped\", ");
    std::ofstream(out + "/tables.json", std::ios::binary) << js;
    std::printf("書き出し: %s\n", out.c_str());
    return 0;
}
