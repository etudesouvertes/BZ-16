// 縁を固定した板 (data/tables_clamped) で、弓の位置の候補を探す (B-3)。
// 候補は 5mm 格子で縁から 15mm 以上内側。モード 0〜15 ごとに「4 曲面・全段で最も小さい |ψ| (格子全体の RMS に対する dB)」
// を求め、-10 dB 以上のモードが多い点を上から表示する。
// 使い方: clampsearch <data ディレクトリ> [表のサブディレクトリ (既定 tables_clamped)] [bow]
// bow: 弓の位置の候補 (1.5cm 格子、x・y ≥ 0 の 1/4、縁から 15mm 以上内側) ごとに、モード 0〜15 を quickMap
// (同じ音の判定 1%) で調べ、モードごとに「17 通りの形のうち近傍が満点の数」が多い点を表示する。
#include "../../plugin/Source/Engine.h"
#include "../src/OutlineMesh.h"
#include "../src/BowSearch.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include <thread>

using namespace bz16;

int main(int argc, char** argv)
{
    const std::string dir = argc > 1 ? argv[1] : "../data";
    const std::string sub = argc > 2 ? argv[2] : "tables_clamped";
    const std::vector<std::string> axes = bow::axesFromEnv();  // BZ_AXES (既定は 4 曲面)
    ShapeTable tab;
    tab.load(dir + "/" + sub, axes);
    const int S = tab.nSteps, M = tab.modes(axes[0]), A = int(axes.size());
    constexpr int NM = 16;
    const auto poly = outline::polygon(outline::standard());
    std::vector<Vec2> cand, all;
    for (double x = -0.2; x <= 0.2; x += 0.005)
        for (double y = -0.2; y <= 0.2; y += 0.005) {
            const Vec2 q {x, y};
            if (!outline::inside(poly, q)) continue;
            if (outline::distToBoundary(poly, q) >= 0.004) all.push_back(q);
            if (outline::distToBoundary(poly, q) >= 0.015) cand.push_back(q);
        }
    // モードごとの RMS (縁から 4mm 以上内側の点)
    std::vector<double> rms(size_t(A * S * M), 0.0);
    std::vector<float> v(size_t(S * M));
    for (const auto& q : all)
        for (int a = 0; a < A; ++a) {
            tab.stepValues(axes[size_t(a)], q.x, q.y, v.data());
            for (int i = 0; i < S * M; ++i) rms[size_t(a * S * M + i)] += double(v[size_t(i)]) * v[size_t(i)];
        }
    for (auto& r : rms) r = std::sqrt(r / double(all.size()));

    if (argc > 3 && std::string(argv[3]) == "bow") {
        std::vector<Vec2> pts;
        for (double x = 0; x <= 0.2; x += 0.015)
            for (double y = 0; y <= 0.2; y += 0.015) {
                const Vec2 q {x, y};
                if (outline::inside(poly, q) && outline::distToBoundary(poly, q) >= 0.015) pts.push_back(q);
            }
        std::vector<int> targets;
        for (int t = 0; t < NM; ++t) targets.push_back(t);
        const int threads = int(std::max(1u, std::thread::hardware_concurrency()));
        // full[c][t] = 満点の数, minr[c][t] = 最小の近傍
        std::vector<std::array<int, NM>> full(pts.size()), minr(pts.size());
        for (size_t c = 0; c < pts.size(); ++c) {
            const bow::Place pl {pts[c].x, pts[c].y, pts[c].x, pts[c].y, Positions::strikeX, Positions::strikeY};
            full[c].fill(0); minr[c].fill(9);
            for (int a = 0; a < A; ++a) {
                std::vector<double> ks {0.25, 0.5, 0.75, 1.0};
                if (a == 0) ks.insert(ks.begin(), 0.0);  // 平板は全軸で同じなので最初の軸だけ
                const auto r = bow::quickMap(tab, axes[size_t(a)], targets, pl, threads, 0.01, nullptr, nullptr, ks);
                for (int t = 0; t < NM; ++t)
                    for (const auto& pt : r[size_t(t)]) {
                        full[c][size_t(t)] += pt.robust == 9;
                        minr[c][size_t(t)] = std::min(minr[c][size_t(t)], pt.robust);
                    }
            }
            std::printf("(%.3f, %.3f)", pts[c].x, pts[c].y);
            for (int t = 0; t < NM; ++t) std::printf(" %2d", full[c][size_t(t)]);
            std::printf("%c", 10);
            std::fflush(stdout);
        }
        std::printf("%cモードごとの上位 (満点の数/17、最小の近傍)%c", 10, 10);
        for (int t = 0; t < NM; ++t) {
            std::vector<size_t> idx(pts.size());
            for (size_t i = 0; i < idx.size(); ++i) idx[i] = i;
            std::sort(idx.begin(), idx.end(), [&](size_t x, size_t y) {
                return full[x][size_t(t)] != full[y][size_t(t)] ? full[x][size_t(t)] > full[y][size_t(t)] : minr[x][size_t(t)] > minr[y][size_t(t)];
            });
            std::printf("モード %2d:", t);
            for (size_t i = 0; i < std::min<size_t>(4, idx.size()); ++i)
                std::printf("  (%.3f, %.3f) %d/%d", pts[idx[i]].x, pts[idx[i]].y, full[idx[i]][size_t(t)], minr[idx[i]][size_t(t)]);
            std::printf("%c", 10);
        }
        return 0;
    }

    struct R { Vec2 p; double minDb[NM]; int good; double score; };
    std::vector<R> res;
    for (const auto& q : cand) {
        R r {q, {}, 0, 0};
        for (int m = 0; m < NM; ++m) r.minDb[m] = 1e9;
        for (int a = 0; a < A; ++a) {
            tab.stepValues(axes[size_t(a)], q.x, q.y, v.data());
            for (int s = 0; s < S; ++s)
                for (int m = 0; m < NM; ++m)
                    r.minDb[m] = std::min(r.minDb[m], 20 * std::log10(std::abs(v[size_t(s * M + m)]) / rms[size_t((a * S + s) * M + m)] + 1e-12));
        }
        for (int m = 0; m < NM; ++m) {
            r.good += r.minDb[m] >= -10;
            r.score += std::min(r.minDb[m], 0.0);
        }
        res.push_back(r);
    }
    std::sort(res.begin(), res.end(), [](const R& a, const R& b) { return a.good != b.good ? a.good > b.good : a.score > b.score; });
    std::printf("候補 %zu 点。モード 0〜15 の最小の |ψ| (dB、RMS 比)。-10 dB 以上の数で並べる\n", cand.size());
    for (size_t i = 0; i < std::min<size_t>(12, res.size()); ++i) {
        std::printf("(%.3f, %.3f) %2d |", res[i].p.x, res[i].p.y, res[i].good);
        for (int m = 0; m < NM; ++m) std::printf(" %4.0f", std::max(-99.0, res[i].minDb[m]));
        std::printf("\n");
    }
    // 参考: 自由端の既定の位置
    for (Vec2 q : {Vec2 {Positions::bowX, Positions::bowY}, Vec2 {Positions::strikeX, Positions::strikeY}}) {
        std::printf("参考 (%.3f, %.3f) |", q.x, q.y);
        for (int m = 0; m < NM; ++m) {
            double mn = 1e9;
            for (int a = 0; a < A; ++a) {
                tab.stepValues(axes[size_t(a)], q.x, q.y, v.data());
                for (int s = 0; s < S; ++s)
                    mn = std::min(mn, 20 * std::log10(std::abs(v[size_t(s * M + m)]) / rms[size_t((a * S + s) * M + m)] + 1e-12));
            }
            std::printf(" %4.0f", std::max(-99.0, mn));
        }
        std::printf("\n");
    }
    return 0;
}
