// 空気の影響 (ドラムヘッドの Air) の確認。
//   1) レイリー積分の計算 (AirLoad.h) を、バッフルの中の円いピストンの理論式と比べる
//      (片面: R = ρ0 c S (1 − J1(2ka)/(ka))、X = ρ0 c S H1(2ka)/(ka)、H1 はシュトルーベ関数)
//   2) 円い膜 (縁を固定した円板に強い張力、β = 1e4) で、空気なし / Air = 0.5 / 1 の周波数の比と放射の減衰
//   3) 標準の輪郭のドラムヘッドの表 (data/tables_clamped/drum.bin) で、Shape 0・0.5・1 の同じもの
// 使い方: aircheck <data> [write]   write なら 3) の μ と s を data/tables_clamped/drum_air.bin に書く
#include "../src/AirLoad.h"
#include "../src/OutlineMesh.h"
#include "../src/ShellFem.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

using namespace bz16;
constexpr double kPi = 3.141592653589793;

static double struveH1(double x)  // 級数 (x < 20 で十分)
{
    double sum = 0, term;
    for (int m = 0; m < 60; ++m) {
        term = std::pow(x / 2, 2 * m + 2) / (std::tgamma(m + 1.5) * std::tgamma(m + 2.5));
        sum += (m % 2 ? -term : term);
        if (std::abs(term) < 1e-16 * std::abs(sum)) break;
    }
    return sum;
}

// 空気なしと Air = A の周波数・減衰を表示 (f は C4 に合わせた Hz)
static void show(const char* title, const double* f, const double* mu, const double* s, int M, int show)
{
    std::printf("%s\n   #   vacuum ratio  |  Air 0.5: ratio  T60 rad  |  Air 1: ratio  T60 rad   (mu1)\n", title);
    auto loaded = [&](int m, double A) { return f[m] / std::sqrt(1 + A * mu[m]); };
    double lo05 = 1e30, lo1 = 1e30;
    for (int m = 0; m < M; ++m) { lo05 = std::min(lo05, loaded(m, 0.5)); lo1 = std::min(lo1, loaded(m, 1.0)); }
    for (int m = 0; m < show; ++m) {
        const double s05 = 0.5 * s[m] / (1 + 0.5 * mu[m]), s1 = s[m] / (1 + mu[m]);
        std::printf("  %2d   %8.3f      |   %8.3f  %7.3f s |  %8.3f  %7.3f s   (%.3f)\n", m, f[m] / f[0], loaded(m, 0.5) / lo05,
                    6.91 / s05, loaded(m, 1.0) / lo1, 6.91 / s1, mu[m]);
    }
}

int main(int argc, char** argv)
{
    const std::string dir = argc > 1 ? argv[1] : "../data";
    const bool write = argc > 2 && std::string(argv[2]) == "write";

    // 1) ピストン
    {
        const double a = std::sqrt(0.06 / kPi), S = kPi * a * a;
        std::printf("1) baffled circular piston, a = %.3f m (one side): R/(rho c S), X/(rho c S)\n", a);
        for (double h : {0.01, 0.005}) {
            std::vector<double> x, y, v;
            for (double py = -a; py <= a + 1e-9; py += h)
                for (double px = -a; px <= a + 1e-9; px += h)
                    if (px * px + py * py <= a * a) { x.push_back(px); y.push_back(py); v.push_back(1.0); }
            std::printf("  grid %.0f mm (%zu points, area %.4f m2)\n", h * 1000, x.size(), double(x.size()) * h * h);
            for (double ka : {0.1, 0.5, 1.0, 2.0, 3.0, 5.0}) {
                const double k = ka / a, w = k * air::kC;
                double re, im;
                air::rayleigh(x, y, v.data(), 1, k, h, re, im);
                // 面積の差 (格子の点の数 × h²) で割り戻さず、そのまま比べる
                const double R = air::kRho0 * w * re / (2 * kPi), X = air::kRho0 * w * im / (2 * kPi);
                const double z = air::kRho0 * air::kC * S;
                const double Rt = 1 - std::cyl_bessel_j(1, 2 * ka) / ka, Xt = struveH1(2 * ka) / ka;
                std::printf("    ka %4.1f   R %.4f (theory %.4f)   X %.4f (theory %.4f)\n", ka, R / z, Rt, X / z, Xt);
            }
        }
    }

    // 2) 円い膜
    {
        outline::Anchors circ;
        for (int i = 0; i < 8; ++i) circ[size_t(i)] = {std::cos(2 * kPi * i / 8), std::sin(2 * kPi * i / 8)};
        const auto poly = outline::polygon(circ);
        ShellMesh mesh = outline::makeMesh(poly);
        ShellFem fem;
        fem.init(mesh, true);
        const double D = ShellFem::kE * std::pow(ShellFem::kH, 3) / (12 * (1 - ShellFem::kNu * ShellFem::kNu));
        const double R = std::sqrt(0.06 / kPi);
        const int M = 20;
        const auto r = fem.solveTension(fem.tensionMatrix(true), 1e4 * D / (R * R), M);
        int nx, ny;
        outline::gridDims(mesh.bbox, nx, ny);
        std::vector<double> x, y, v;
        for (int jy = 0; jy < ny; ++jy)
            for (int ix = 0; ix < nx; ++ix) {
                const double px = mesh.bbox[0] - outline::kSpacing + ix * outline::kSpacing, py = mesh.bbox[1] - outline::kSpacing + jy * outline::kSpacing;
                if (!outline::inside(poly, {px, py})) continue;
                x.push_back(px); y.push_back(py);
                for (int m = 0; m < M; ++m) v.push_back(r.values[(size_t(jy) * nx + ix) * M + size_t(m)]);
            }
        std::vector<double> f(static_cast<size_t>(M)), mu(static_cast<size_t>(M)), s(static_cast<size_t>(M));
        for (int m = 0; m < M; ++m) f[size_t(m)] = r.freqs[size_t(m)] * 261.63 / r.freqs[0];
        air::modeImpedance(x, y, v, M, f.data(), outline::kSpacing, mu.data(), s.data());
        std::printf("\n2) circular membrane (beta 1e4), lowest mode at C4. Bessel ratios 1, 1.594, 2.136, 2.296, 2.653, 2.918 ...\n");
        show("", f.data(), mu.data(), s.data(), M, 12);
        // 胴の中の空気 (Kettle): 押しのける体積 q = ∫φ dA。軸対称のモード (0,n) の理論値は q²·ρh/A = 4/j_0n²
        // (0.6916, 0.1313, 0.0533)、それ以外は 0
        std::printf("\nkettle: q^2 rho h / A per mode (theory (0,1) 0.6916, (0,2) 0.1313, (0,3) 0.0533, others 0)\n");
        const double h = outline::kSpacing, rhoh = 2700.0 * 0.004;
        std::vector<double> q(static_cast<size_t>(M), 0.0);
        for (size_t g = 0; g < x.size(); ++g)
            for (int m = 0; m < M; ++m) q[size_t(m)] += v[g * size_t(M) + size_t(m)] * h * h;
        for (int m = 0; m < 12; ++m) std::printf("  %2d  ratio %6.3f  q2 %.4f\n", m, f[size_t(m)] / f[0], q[size_t(m)] * q[size_t(m)] * rhoh / 0.06);
        const double pc = std::sqrt(air::kRho0 * air::kC * air::kC / (air::kArea * air::kKettleDepth) * air::kMassRatio);
        for (double K : {0.25, 0.5, 1.0}) {
            std::vector<double> d(static_cast<size_t>(M)), pp(static_cast<size_t>(M)), w(static_cast<size_t>(M));
            for (int m = 0; m < M; ++m) { d[size_t(m)] = std::pow(2 * kPi * f[size_t(m)], 2); pp[size_t(m)] = std::sqrt(K) * pc * q[size_t(m)]; }
            for (int m = 0; m < M; ++m) w[size_t(m)] = std::sqrt(air::coupledOmega2(d.data(), pp.data(), M, m)) / (2 * kPi);
            const double lo = *std::min_element(w.begin(), w.end());
            std::printf("  Kettle %.2f: lowest %.1f Hz (x%.3f), ratios to lowest:", K, lo, lo / f[0]);
            for (int m = 0; m < 10; ++m) std::printf(" %.3f", w[size_t(m)] / lo);
            std::printf("\n");
        }
    }

    // 3) 標準の輪郭のドラムヘッド
    {
        ShapeTable tab;
        tab.load(dir + "/tables_clamped", {"drum"});
        const auto poly = outline::polygon(outline::standard());
        const auto t0 = std::chrono::steady_clock::now();
        const auto a = air::axisAir(tab, "drum", poly, 8);
        std::printf("\n3) standard drumhead table (%.2f s for %d steps x %d modes)\n",
                    std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(), tab.nSteps, tab.modes("drum"));
        const int S = tab.nSteps, M = tab.modes("drum");
        std::vector<double> fAll(size_t(S) * M);
        tab.stepFreqs("drum", fAll.data());
        for (int st : {0, S / 2, S - 1}) {
            std::vector<double> f(static_cast<size_t>(M)), mu(static_cast<size_t>(M)), s(static_cast<size_t>(M));
            for (int m = 0; m < M; ++m) {
                f[size_t(m)] = fAll[size_t(st) * M + size_t(m)];
                mu[size_t(m)] = a[size_t(st) * M + size_t(m)];
                s[size_t(m)] = a[size_t(S) * M + size_t(st) * M + size_t(m)];
            }
            char t[64];
            std::snprintf(t, sizeof t, "  Shape %.1f", double(st) / (S - 1));
            show(t, f.data(), mu.data(), s.data(), M, 12);
            // 胴の中の空気: 結ばれた後の周波数 (空気の質量なし)、いちばん低いモードとの比
            const auto kp = air::axisKettle(tab, "drum", poly);
            for (double K : {0.0, 0.5, 1.0}) {
                std::vector<double> d(static_cast<size_t>(M)), pp(static_cast<size_t>(M)), w(static_cast<size_t>(M));
                for (int m = 0; m < M; ++m) { d[size_t(m)] = std::pow(2 * kPi * f[size_t(m)], 2); pp[size_t(m)] = std::sqrt(K) * kp[size_t(st) * M + size_t(m)]; }
                for (int m = 0; m < M; ++m) w[size_t(m)] = std::sqrt(air::coupledOmega2(d.data(), pp.data(), M, m)) / (2 * kPi);
                std::vector<double> ws = w;
                std::sort(ws.begin(), ws.end());
                std::printf("    Kettle %.1f: lowest x%.3f, sorted ratios:", K, ws[0] / f[0]);
                for (int m = 0; m < 10; ++m) std::printf(" %.3f", ws[size_t(m)] / ws[0]);
                std::printf("\n");
            }
        }
        if (write) {
            std::ofstream o(dir + "/tables_clamped/drum_air.bin", std::ios::binary);
            o.write(reinterpret_cast<const char*>(a.data()), std::streamsize(a.size() * sizeof(float)));
            std::printf("wrote drum_air.bin (%zu floats)\n", a.size());
        }
    }
    return 0;
}
