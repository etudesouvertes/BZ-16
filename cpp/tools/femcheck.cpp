// C++ の有限要素法 (ShellFem) を Python の表 (data/tables) と照合し、計算時間を測る (ステップ5-1)。
// 使い方: femcheck <data ディレクトリ> [スレッド数]
#include "../src/ShellFem.h"

#include <chrono>
#include <cstdlib>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

using namespace bz16;
using Clock = std::chrono::steady_clock;

static double secs(Clock::time_point a) { return std::chrono::duration<double>(Clock::now() - a).count(); }

static std::vector<float> readFloats(const std::string& path)
{
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("cannot open " + path);
    f.seekg(0, std::ios::end);
    const size_t n = size_t(f.tellg()) / 4;
    f.seekg(0);
    std::vector<float> v(n);
    f.read(reinterpret_cast<char*>(v.data()), std::streamsize(n * 4));
    return v;
}

int main(int argc, char** argv)
{
    const std::string dir = argc > 1 ? argv[1] : "../data";
    const int threads = argc > 2 ? std::atoi(argv[2]) : int(std::thread::hardware_concurrency());
    constexpr int M = 40, E = 8, S = 11;

    ShellMesh mesh;
    mesh.loadFile(dir + "/mesh/mesh.bin");
    auto t0 = Clock::now();
    ShellFem fem;
    fem.init(mesh);
    if (const char* e = std::getenv("BZ_NCV")) fem.ncvExtra = std::atoi(e);
    if (const char* e = std::getenv("BZ_TOL")) fem.tol = std::atof(e);
    if (const char* e = std::getenv("BZ_DEPTH")) fem.blockDepth = std::atoi(e);
    if (const char* e = std::getenv("BZ_BEXTRA")) fem.blockExtra = std::atoi(e);
    std::printf("メッシュ 頂点 %d 三角形 %d 自由度 %d  初期化 %.2f 秒\n", mesh.nv, mesh.nt, fem.dofs(), secs(t0));
    const int G = mesh.ng;

    // curved.PATTERNS と同じ制御点 (Hc[i][j]、i が x 方向)
    const double c = 1.0 / 3.0;
    const std::vector<std::pair<std::string, std::array<double, 16>>> axes = {
        {"dome", {0, 0, 0, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 0, 0, 0}},
        {"saddle", {1, c, -c, -1, c, c * c, -c * c, -c, -c, -c * c, c * c, c, -1, -c, c, 1}},
        {"gutter", {1, 1, 1, 1, -c, -c, -c, -c, -c, -c, -c, -c, 1, 1, 1, 1}},
        {"free", {0, 1, -1, 0, 1, -1, 1, -1, -1, 1, -0.5, 1, 0, -1, 1, 0.5}},
    };

    // 試験: 試し鳴らしの表 (k=0.5・1 だけ解いて補間) を全段の表と比べる
    if (std::getenv("BZ_PREVIEWTEST")) {
        const auto ref = readFloats(dir + "/tables/dome.bin");
        const float* refF = ref.data();
        const float* refV = ref.data() + size_t(2) * S * M;
        fem.flatStart(M + E);
        for (const auto& ax : axes) {
            std::vector<ShellFem::Modes> keep;
            t0 = Clock::now();
            const auto pv = fem.buildAxis(ax.second, refF, refV, M, E, S, threads, nullptr, nullptr, {S / 2, S - 1}, &keep);
            const double tp = secs(t0);
            t0 = Clock::now();
            const auto full = fem.buildAxis(ax.second, refF, refV, M, E, S, threads, nullptr, nullptr, {}, &keep);
            const double tf = secs(t0);
            std::printf("%-7s 試し %.2f 秒  仕上げ %.2f 秒\n", ax.first.c_str(), tp, tf);
            for (int s = 1; s < S; ++s) {
                double maxC = 0, sumC = 0, low3 = 0;
                for (int m = 0; m < M; ++m) {
                    const double c = 1200 * std::abs(std::log2(double(pv[size_t(s) * M + m]) / full[size_t(s) * M + m]));
                    maxC = std::max(maxC, c);
                    sumC += c;
                    if (m == 1 || m == 7 || m == 11 || m == 0) low3 = std::max(low3, c);
                }
                std::printf("  k=%.1f  周波数の差 平均 %5.1f セント  最大 %6.1f セント  (モード 0・1・7・11 で最大 %5.1f)\n",
                            double(s) / (S - 1), sumC / M, maxC, low3);
            }
        }
        return 0;
    }

    // 試験: まとめて解く方式 (平板のモードから出発) を Spectra と比べる
    if (std::getenv("BZ_BLOCKTEST")) {
        const int extra = std::getenv("BZ_EXTRA") ? std::atoi(std::getenv("BZ_EXTRA")) : 8;
        const std::array<double, 16> zero {};
        Eigen::MatrixXd flatVec;
        fem.solve(fem.shapeMatrices(zero), 0.0, M + E, &flatVec);
        Eigen::MatrixXd X0(flatVec.rows(), flatVec.cols() + extra);
        X0 << flatVec, Eigen::MatrixXd::Random(flatVec.rows(), extra);
        for (int a : {3, 2}) {
            const auto Hc = fem.normalizeHeights(axes[size_t(a)].second);
            const auto sm = fem.shapeMatrices(Hc);
            for (double k : {0.5, 1.0}) {
                const auto ref = fem.solve(sm, k, M + E);
                for (int depth : {1, 2, 3, 4}) {
                    const auto r = fem.solveBlock(sm, k, M + E, X0, depth, threads);
                    double fe = 0, mac = 1;
                    for (int m = 0; m < M; ++m) {
                        fe = std::max(fe, std::abs(r.freqs[size_t(m)] / ref.freqs[size_t(m)] - 1));
                        double d = 0, x2 = 0, y2 = 0;
                        for (int g = 0; g < G; ++g) {
                            const double x = r.values[size_t(g) * (M + E) + m], y = ref.values[size_t(g) * (M + E) + m];
                            d += x * y; x2 += x * x; y2 += y * y;
                        }
                        mac = std::min(mac, d * d / (x2 * y2));
                    }
                    std::printf("%s k=%.1f depth %d: %.2f 秒 (分解 %.2f、Spectra %.2f)  周波数誤差 %.2e  MAC 最小 %.6f\n",
                                axes[size_t(a)].first.c_str(), k, depth, r.totalSec, r.factorSec, ref.totalSec, fe, mac);
                    std::printf("    内訳: 解く %.2f  直交化 %.2f  KQ %.2f  小固有値 %.2f  ベクトル %.2f  仕上げ %.2f\n", r.lap[0],
                                r.lap[1], r.lap[2], r.lap[3], r.lap[4], r.lap[5]);
                }
            }
        }
        return 0;
    }

    // 1) 平板を1回解く (1スレッド)
    {
        const std::array<double, 16> zero {};
        const auto sm = fem.shapeMatrices(zero);
        const auto ref = readFloats(dir + "/tables/dome.bin");
        t0 = Clock::now();
        const auto r = fem.solve(sm, 0.0, M + E);
        const double ts = secs(t0);
        double maxErr = 0;
        for (int m = 0; m < M; ++m) maxErr = std::max(maxErr, std::abs(r.freqs[size_t(m)] / ref[size_t(m)] - 1));
        std::printf("  内訳: 分解 %.2f 秒 (L の非零 %.1fM)、固有値計算全体 %.2f 秒、適用 %d 回\n", r.factorSec, r.nnzL / 1e6, r.totalSec, r.operations);
        std::printf("平板 1回 %.2f 秒 (反復 %d)  最低 %.2f Hz (表 %.2f)  周波数の最大誤差 %.4f%%\n", ts, r.iterations,
                    r.freqs[0], ref[0], 100 * maxErr);
    }

    // 2) 4形状の表を作り直して照合
    if (fem.blockDepth > 0) {
        t0 = Clock::now();
        fem.flatStart(M + E);
        std::printf("まとめて解く方式 (depth %d)。出発ブロックの準備 %.2f 秒 (初回だけ)\n", fem.blockDepth, secs(t0));
    }
    bool ok = true;
    for (const auto& [name, Hc] : axes) {
        const auto ref = readFloats(dir + "/tables/" + name + ".bin");
        const float* refF = ref.data();
        const float* refV = ref.data() + size_t(2) * S * M;
        t0 = Clock::now();
        std::vector<double> minMac;
        const auto blob = fem.buildAxis(Hc, refF, refV, M, E, S, threads, nullptr, &minMac);
        const double tb = secs(t0);
        double maxErr = 0, worstMac = 1;
        int errS = 0, errM = 0, macS = 0, macM = 0;
        for (int s = 0; s < S; ++s)
            for (int m = 0; m < M; ++m) {
                const double e = std::abs(double(blob[size_t(s) * M + m]) / refF[size_t(s) * M + m] - 1);
                if (e > maxErr) { maxErr = e; errS = s; errM = m; }
                double d = 0, a = 0, b = 0;
                for (int g = 0; g < G; ++g) {
                    const double x = blob[size_t(2) * S * M + (size_t(s) * G + g) * M + m];
                    const double y = refV[(size_t(s) * G + g) * M + m];
                    d += x * y; a += x * x; b += y * y;
                }
                // ほぼ重なったモード (隣と 0.1% 以内) は、どう混ざるかが決まらないので MAC を比べない
                const double fm = refF[size_t(s) * M + m];
                const bool near = (m > 0 && std::abs(refF[size_t(s) * M + m - 1] / fm - 1) < 1e-3)
                                  || (m + 1 < M && std::abs(refF[size_t(s) * M + m + 1] / fm - 1) < 1e-3);
                if (!near && d * d / (a * b) < worstMac) { worstMac = d * d / (a * b); macS = s; macM = m; }
            }
        double trackMac = 1;
        for (double x : minMac) trackMac = std::min(trackMac, x);
        const bool pass = maxErr < 0.001 && worstMac > 0.99;
        ok &= pass;
        std::printf("%-7s %.2f 秒 (%d スレッド)  周波数の最大誤差 %.4f%% (段 %d モード %d)  Python との MAC 最小 %.4f (段 %d モード %d)  追跡 MAC 最小 %.3f  %s\n",
                    name.c_str(), tb, threads, 100 * maxErr, errS, errM, worstMac, macS, macM, trackMac, pass ? "OK" : "★不一致");
    }
    std::printf(ok ? "すべて一致 (周波数 0.1%% 以内、MAC 0.99 以上)\n" : "★一致しない形がある\n");
    return ok ? 0 : 1;
}
