// 描いた形の弓の簡易な地図 (ステップ5-2) を試す。
// 形 (既存4形状 + 乱数の形) ごとに、有限要素法で表を作り、Low・Mid・High (モード 1・7・11) の動作点を簡易な探索で選び、
// 時間を測る。選んだ点が、立ち上がり 0.1〜0.4 秒・C3〜C5 でも鳴るかを確かめる (時間には含めない)。
// 使い方: custombow <data ディレクトリ> [スレッド数] [乱数の形の数]
#include "../../plugin/Source/Engine.h"
#include "../src/BowSearch.h"
#include "../src/ShellFem.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

using namespace bz16;
using Clock = std::chrono::steady_clock;

static double secs(Clock::time_point a) { return std::chrono::duration<double>(Clock::now() - a).count(); }

int main(int argc, char** argv)
{
    const std::string dir = argc > 1 ? argv[1] : "../data";
    const int threads = argc > 2 ? std::atoi(argv[2]) : 4;
    const int nRandom = argc > 3 ? std::atoi(argv[3]) : 6;
    constexpr int M = 40, E = 8, S = 11;
    const std::vector<int> targets(std::begin(kBowModes), std::end(kBowModes));
    const bow::Place place {Positions::bowX, Positions::bowY, Positions::pickupX, Positions::pickupY, Positions::strikeX, Positions::strikeY};

    ShapeTable tab;
    tab.load(dir + "/tables", {"dome"});
    ShellMesh mesh;
    mesh.loadFile(dir + "/mesh/mesh.bin");
    ShellFem fem;
    fem.init(mesh);
    auto t0 = Clock::now();
    fem.flatStart(M + E);
    std::printf("準備 (初回だけ) %.2f 秒、%d スレッド\n", secs(t0), threads);

    // 平板の表 (段 0) は dome.bin の先頭
    std::vector<float> flat;
    {
        std::ifstream f(dir + "/tables/dome.bin", std::ios::binary);
        flat.resize(tab.axisFloats());
        f.read(reinterpret_cast<char*>(flat.data()), std::streamsize(flat.size() * 4));
    }
    const float* flatF = flat.data();
    const float* flatV = flat.data() + size_t(2) * S * M;

    const double c = 1.0 / 3.0;
    std::vector<std::pair<std::string, std::array<double, 16>>> shapes = {
        {"dome", {0, 0, 0, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 0, 0, 0}},
        {"saddle", {1, c, -c, -1, c, c * c, -c * c, -c, -c, -c * c, c * c, c, -1, -c, c, 1}},
        {"gutter", {1, 1, 1, 1, -c, -c, -c, -c, -c, -c, -c, -c, 1, 1, 1, 1}},
        {"free", {0, 1, -1, 0, 1, -1, 1, -1, -1, 1, -0.5, 1, 0, -1, 1, 0.5}},
        {"corner", {1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
        {"ridge", {0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0}},
    };
    uint32_t seed = 12345;
    auto rnd = [&] { seed = seed * 1664525u + 1013904223u; return double(seed >> 8) / double(1 << 24) * 2 - 1; };
    for (int i = 0; i < nRandom; ++i) {
        std::array<double, 16> h;
        for (double& x : h) x = rnd();
        shapes.push_back({"rand" + std::to_string(i), h});
    }

    const double KS[] = {0.25, 0.5, 0.75, 1.0};
    const double tol = std::getenv("BZ_TOL") ? std::atof(std::getenv("BZ_TOL")) : 0.01;
    std::printf("同じ音とみなす周波数の差 %.3f\n", tol);
    if (std::getenv("BZ_DIAG")) {
        // 失敗の原因: 近くのモードの周波数比と、(0.35, 0.15) で最後に勝ったモード
        for (const auto& [name, Hc] : shapes) {
            if (name != "ridge" && name != "rand0" && name != "rand3") continue;
            const auto blob = fem.buildAxis(Hc, flatF, flatV, M, E, S, threads);
            tab.addAxis(name, blob.data(), blob.size() * sizeof(float));
            for (int T : targets)
                for (double k : {0.0, 0.25, 0.5, 1.0}) {
                    std::vector<double> f(M);
                    tab.freqs(name, k, f.data());
                    std::printf("%-6s T%2d k%.2f  f[T-2..T+2]/f[T]:", name.c_str(), T, k);
                    for (int d = -2; d <= 2; ++d) std::printf(" %.3f", f[size_t(T + d)] / f[size_t(T)]);
                    const auto sh = bow::makeShape(tab, name, k, T, place);
                    std::vector<double> pb(M);
                    tab.values(name, k, place.bowX, place.bowY, pb.data());
                    std::printf("  弓の点の値 T-1/T/T+1: %.2f %.2f %.2f", pb[size_t(T - 1)], pb[size_t(T)], pb[size_t(T + 1)]);
                    ModalVoice<float> v;
                    v.prepare(M, bow::kSR);
                    v.setShape(sh.w.data(), sh.sig.data(), sh.pb.data(), sh.pp.data(), sh.ps.data());
                    v.v[T] = 0.05f;
                    const int n = int(bow::kDur * bow::kSR), nr = int(0.1 * bow::kSR);
                    for (int t = 0; t < n; ++t) v.tick(0.35f, float(t < nr ? 0.15 * t / nr : 0.15), 0.f);
                    int best = 0;
                    for (int i = 0; i < M; ++i) if (v.modeEnergy(i) > v.modeEnergy(best)) best = i;
                    std::printf("  勝ったモード %d\n", best);
                }
        }
        return 0;
    }
    int total = 0, full = 0, verOk = 0, verAll = 0;
    double worstMap = 0, sumMap = 0;
    for (const auto& [name, Hc] : shapes) {
        t0 = Clock::now();
        const auto blob = fem.buildAxis(Hc, flatF, flatV, M, E, S, threads);
        const double tFem = secs(t0);
        tab.addAxis(name, blob.data(), blob.size() * sizeof(float));
        t0 = Clock::now();
        int sims = 0;
        const auto map = bow::quickMap(tab, name, targets, place, threads, tol, nullptr, &sims);
        const double tMap = secs(t0);
        worstMap = std::max(worstMap, tMap);
        sumMap += tMap;
        std::printf("\n%-7s 有限要素法 %.1f 秒  弓の地図 %.1f 秒 (%d 回)\n", name.c_str(), tFem, tMap, sims);
        for (size_t ti = 0; ti < targets.size(); ++ti) {
            std::printf("  モード %2d:", targets[ti]);
            for (int ki = 0; ki < 4; ++ki) {
                const auto& p = map[ti][size_t(ki)];
                ++total;
                full += int(p.robust == 9);
                // 確かめ: 立ち上がり 0.1/0.2/0.3/0.4 秒 × C3/C4/C5 (弓圧は音程に比例) = 12 回
                int ok = 0;
                for (double nr : {0.5, 1.0, 2.0}) {
                    double ratio;
                    const auto s = bow::makeShape(tab, name, KS[ki], targets[ti], place, nr, &ratio);
                    for (double rp : {0.1, 0.2, 0.3, 0.4}) {
                        float amp;
                        ok += int(bow::simulate(s, targets[ti], p.fb * nr, p.vb, rp, amp, tol));
                    }
                }
                verOk += ok; verAll += 12;
                std::printf("  k%.2f %.2f/%.3f 近傍%d 調査%2d 確認%2d/12", KS[ki], p.fb, p.vb, p.robust, p.cells, ok);
            }
            std::printf("\n");
        }
    }
    std::printf("\n近傍が満点 %d/%d、確かめの成功 %d/%d、弓の地図 平均 %.1f 秒・最長 %.1f 秒\n", full, total, verOk, verAll,
                sumMap / shapes.size(), worstMap);
    return 0;
}
