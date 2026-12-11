// 縁を固定した板 (ShellFem::init(mesh, true)) を確かめる (B-1)。
// 1) 円板: 平板の振動数を Leissa の値 (固定した縁の円板、λ² = 10.2158, 21.260, 34.877, 39.771, 51.030, 60.829) と比べる。
//    重なったモードの対 (節直径が 1 本以上) は 2 つずつ並ぶ。
// 2) 今の輪郭: 平板と、4 曲面の k = 1 の最低モード (Shape で音程がどれだけ上がるか)。
// 使い方: clampcheck [スレッド数]
#include "../src/OutlineMesh.h"
#include "../src/ShellFem.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace bz16;
using Clock = std::chrono::steady_clock;
static double secs(Clock::time_point a) { return std::chrono::duration<double>(Clock::now() - a).count(); }

int main(int argc, char** argv)
{
    const int threads = argc > 1 ? std::atoi(argv[1]) : 8;
    (void)threads;
    constexpr double kPi = 3.141592653589793;
    const std::array<double, 16> zero {};
    const double D = ShellFem::kE * std::pow(ShellFem::kH, 3) / (12 * (1 - ShellFem::kNu * ShellFem::kNu));
    const double c = std::sqrt(D / (ShellFem::kRho * ShellFem::kH));

    // 1) 円板 (アンカー 8 点を半径 1 の円に。面積は 0.06 m² に正規化される)
    outline::Anchors circ;
    for (int i = 0; i < 8; ++i) circ[size_t(i)] = {std::cos(2 * kPi * i / 8), std::sin(2 * kPi * i / 8)};
    const double lam2[] = {10.2158, 21.260, 21.260, 34.877, 34.877, 39.771, 51.030, 51.030, 60.829, 60.829};
    for (double hmax : {0.006, 0.004, 0.003}) {
        auto t0 = Clock::now();
        ShellMesh m = outline::makeMesh(outline::polygon(circ), hmax, 0.75 * hmax);
        ShellFem fem;
        fem.init(m, true);
        const auto r = fem.solve(fem.shapeMatrices(zero), 0.0, 12);
        const double R = std::sqrt(0.06 / kPi);
        std::printf("円 (要素 %.0f mm、三角形 %d、固定した節点 %d、%.1f 秒)\n", hmax * 1000, m.nt, fem.fixedNodes(), secs(t0));
        double worst = 0;
        for (int k = 0; k < 10; ++k) {
            const double fa = lam2[k] / (2 * kPi * R * R) * c;
            const double e = r.freqs[size_t(k)] / fa - 1;
            worst = std::max(worst, std::abs(e));
            std::printf("  %2d  %8.2f Hz  理論 %8.2f Hz  差 %+.3f%%  比 %.4f (理論 %.4f)\n", k + 1, r.freqs[size_t(k)], fa, 100 * e,
                        r.freqs[size_t(k)] / r.freqs[0], lam2[k] / lam2[0]);
        }
        std::printf("  最大の差 %.3f%%\n", 100 * worst);
    }
    {  // 自由端は今まで通りか (剛体モードを除いた最低モード)
        ShellMesh m = outline::makeMesh(outline::polygon(circ), 0.004, 0.003);
        ShellFem fem;
        fem.init(m, false);
        const auto r = fem.solve(fem.shapeMatrices(zero), 0.0, 6);
        const double R = std::sqrt(0.06 / kPi);
        std::printf("円 (自由端) 最低 %.2f Hz  理論 %.2f Hz (λ² = 5.253, ν = 0.33 で Leissa の 0.3 の値に近い)\n", r.freqs[0],
                    5.253 / (2 * kPi * R * R) * c);
    }

    // 2) 今の輪郭
    ShellMesh m = outline::makeMesh(outline::polygon(outline::standard()), 0.004, 0.003);
    ShellFem fem;
    auto t0 = Clock::now();
    fem.init(m, true);
    const auto flat = fem.solve(fem.shapeMatrices(zero), 0.0, 40);
    std::printf("今の輪郭 (固定) 平板 %.1f 秒:", secs(t0));
    for (int k = 0; k < 12; ++k) std::printf(" %.3f", flat.freqs[size_t(k)] / flat.freqs[0]);
    std::printf("  (最低 %.1f Hz、40 番目 %.0f Hz)\n", flat.freqs[0], flat.freqs[39]);
    struct Named { const char* name; std::array<double, 16> h; };
    const Named shapes[] = {
        {"Dome", {0, 0, 0, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 0, 0, 0}},
        {"Saddle", {1, 1. / 3, -1. / 3, -1, 1. / 3, 1. / 9, -1. / 9, -1. / 3, -1. / 3, -1. / 9, 1. / 9, 1. / 3, -1, -1. / 3, 1. / 3, 1}},
        {"Gutter", {1, 1, 1, 1, -1. / 3, -1. / 3, -1. / 3, -1. / 3, -1. / 3, -1. / 3, -1. / 3, -1. / 3, 1, 1, 1, 1}},
        {"Free", {0, 1, -1, 0, 1, -1, 1, -1, -1, 1, -0.5, 1, 0, -1, 1, 0.5}},
    };
    for (const auto& s : shapes) {
        const auto sm = fem.shapeMatrices(fem.normalizeHeights(s.h));
        std::printf("  %-7s 最低モード k=0.25/0.5/1:", s.name);
        for (double k : {0.25, 0.5, 1.0}) {
            const auto r = fem.solve(sm, k, 12);
            std::printf(" %+.0f", 1200 * std::log2(r.freqs[0] / flat.freqs[0]));
        }
        std::printf(" セント\n");
    }
    return 0;
}
