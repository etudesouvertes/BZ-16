// 描いた Rod の有限要素法 (cpp/src/RodFem.h) の確認。
//   rodcheck <data> [wire_kt.txt]       既存の丸い棒の表 (data/tables_rod の straight・fork・triangle・helix・wire) を作り直して照合
//                                       (wire は python/rod の乱数の形なので、κ・τ を書き出したファイルがあるときだけ)
//   rodcheck <data> fit [wire_kt.txt]   5 形を制御点に写し (RodCurve.h の preset の値)、元の形と倍音の比を比べる
#include "../src/RodFem.h"
#include <Eigen/Dense>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <string>

using namespace bz16;

static constexpr double kPi = 3.14159265358979323846;
static double bump(double s, double s0, double w)
{
    const double u = (s - s0) / (w / 2);
    return std::abs(u) < 1 ? (1 + std::cos(kPi * u)) / w : 0.0;
}

// python/rod/rodfem.py の rod_curvature (free は書き出したファイルから)
static bool shapeKT(const std::string& name, int n, std::vector<double>& k, std::vector<double>& t, const std::string& wireFile)
{
    const double L = kRodLength, ds = L / n;
    k.assign(size_t(n), 0.0);
    t.assign(size_t(n), 0.0);
    if (name == "wire") {
        std::ifstream f(wireFile);
        if (!f) return false;
        for (int e = 0; e < n; ++e) f >> k[size_t(e)] >> t[size_t(e)];
        return bool(f);
    }
    for (int e = 0; e < n; ++e) {
        const double s = (e + 0.5) * ds;
        if (name == "fork") k[size_t(e)] = kPi * bump(s, L / 2, 0.3 * L);
        if (name == "triangle") k[size_t(e)] = (2 * kPi / 3) * (bump(s, L / 3, 0.03) + bump(s, 2 * L / 3, 0.03));
        if (name == "helix") {
            const double turns = 3, pitch = 15 * kPi / 180, R = L * std::cos(pitch) / (2 * kPi * turns);
            k[size_t(e)] = std::cos(pitch) * std::cos(pitch) / R;
            t[size_t(e)] = std::sin(pitch) * std::cos(pitch) / R;
        }
    }
    return true;
}

static std::vector<double> ratios(const std::vector<double>& k, const std::vector<double>& t, int n = 8)
{
    const auto g = rodfem::makeGeo(k, t);
    const auto m = rodfem::solve(g, 40);
    const auto ax = rodfem::makeAxis(g, m, 1, 40, 121, 3);
    std::vector<double> r;
    for (int i = 0; i < n && i < int(ax.freqs.size()); ++i) r.push_back(ax.freqs[size_t(i)] / ax.freqs[0]);
    return r;
}

int main(int argc, char** argv)
{
    const std::string data = argc > 1 ? argv[1] : "../data";
    const std::string mode = argc > 2 ? argv[2] : "check";
    const std::string wire = argc > 3 ? argv[3] : (argc > 2 && mode != "fit" ? argv[2] : "");
    const char* names[] = {"straight", "fork", "triangle", "helix", "wire"};
    constexpr int S = 11, M = 40, NX = 121, NY = 3;
    if (mode != "fit" && mode != "eval") {
        for (const char* nm : names) {
            std::vector<double> k, t;
            if (!shapeKT(nm, rodfem::kElems, k, t, wire)) { std::printf("%-9s skipped (no κ/τ file)\n", nm); continue; }
            std::ifstream f(data + "/tables_rod/" + nm + ".bin", std::ios::binary);
            std::vector<float> ref(2 * S * M + S * NY * NX * M);
            f.read(reinterpret_cast<char*>(ref.data()), std::streamsize(ref.size() * 4));
            const auto t0 = std::chrono::steady_clock::now();
            const auto g = rodfem::makeGeo(k, t);
            const auto m = rodfem::solve(g, 70);
            auto ax = rodfem::makeAxis(g, m, S, M, NX, NY);
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            double maxC = 0, maxV = 0;
            int used = 0, usedRef = 0;
            for (int i = 0; i < M; ++i) {
                if (ref[size_t(i)] < 1e5) ++usedRef;
                if (ax.raw[size_t(i)] < 1e5) ++used;
                if (ref[size_t(i)] >= 1e5 || ax.raw[size_t(i)] >= 1e5) continue;
                maxC = std::max(maxC, std::abs(1200 * std::log2(double(ax.raw[size_t(i)]) / ref[size_t(i)])));
                double dot = 0, amp = 0;
                for (int j = 0; j < NX; ++j) {
                    const size_t o = 2 * S * M + size_t(j) * M + size_t(i);
                    dot += double(ref[o]) * ax.raw[o];
                    amp = std::max(amp, double(std::abs(ref[o])));
                }
                double ev = 0;
                for (int j = 0; j < NX; ++j) {
                    const size_t o = 2 * S * M + size_t(j) * M + size_t(i);
                    ev = std::max(ev, std::abs((dot < 0 ? -1 : 1) * ax.raw[o] - ref[o]) / amp);
                }
                maxV = std::max(maxV, ev);
                if (ev > 1e-3 && std::getenv("BZ_DIAG")) std::printf("    %s mode %d (%.4f): %.3e\n", nm, i, ax.freqs[size_t(i)] / ax.freqs[0], ev);
            }
            std::printf("%-9s modes %d (ref %d)  freq max %.4f c  row0 max %.2e  solve %.0f ms  ratios", nm, used, usedRef, maxC, maxV, ms);
            for (int i = 0; i < 6; ++i) std::printf(" %.4f", ax.freqs[size_t(i)] / ax.freqs[0]);
            std::printf("\n");
        }
        return 0;
    }
    if (mode == "eval") {  // rodcheck <data> eval κ0..κ12 τ0..τ12: 倍音の比
        RodCtrl c;
        for (int i = 0; i < kRodCtrl && 3 + i < argc; ++i) c.kappa[size_t(i)] = std::atof(argv[3 + i]);
        for (int i = 0; i < kRodCtrl && 3 + kRodCtrl + i < argc; ++i) c.tau[size_t(i)] = std::atof(argv[3 + kRodCtrl + i]);
        std::vector<double> k, t;
        rodcurve::elems(c, rodfem::kElems, k, t);
        for (double x : ratios(k, t, 10)) std::printf(" %.3f", x);
        const auto pts = rodcurve::centreline(c);
        std::printf("   end-to-end %.3f m\n", std::sqrt(std::pow(pts.back()[0] - pts[0][0], 2) + std::pow(pts.back()[1] - pts[0][1], 2) + std::pow(pts.back()[2] - pts[0][2], 2)));
        return 0;
    }
    // fit: 曲げ・ねじれの角度の積み重ねを最小二乗で合わせる
    const int n = rodfem::kElems;
    const double ds = kRodLength / n;
    Eigen::MatrixXd B(n, kRodCtrl);  // 制御点 i だけ 1 のときの、積み重ねた角度
    for (int i = 0; i < kRodCtrl; ++i) {
        std::array<double, kRodCtrl> c {};
        c[size_t(i)] = 1;
        double acc = 0;
        for (int e = 0; e < n; ++e) { acc += rodcurve::at(c, (e + 0.5) / n) * ds; B(e, i) = acc; }
    }
    const Eigen::MatrixXd BtB = B.transpose() * B + 1e-6 * Eigen::MatrixXd::Identity(kRodCtrl, kRodCtrl);
    std::printf("// rodcheck fit\n");
    for (const char* nm : names) {
        std::vector<double> k, t;
        if (!shapeKT(nm, n, k, t, wire)) { std::printf("// %s skipped\n", nm); continue; }
        Eigen::VectorXd ak(n), at(n);
        double a1 = 0, a2 = 0;
        for (int e = 0; e < n; ++e) { a1 += k[size_t(e)] * ds; a2 += t[size_t(e)] * ds; ak[e] = a1; at[e] = a2; }
        const Eigen::VectorXd ck = BtB.ldlt().solve(B.transpose() * ak), ct = BtB.ldlt().solve(B.transpose() * at);
        RodCtrl c;
        for (int i = 0; i < kRodCtrl; ++i) {
            c.kappa[size_t(i)] = std::clamp(std::round(ck[i] * 100) / 100, -kRodKappaMax, kRodKappaMax);
            c.tau[size_t(i)] = std::clamp(std::round(ct[i] * 100) / 100, -kRodTauMax, kRodTauMax);
        }
        std::printf("{{");
        for (int i = 0; i < kRodCtrl; ++i) std::printf("%s%.2f", i ? ", " : "", c.kappa[size_t(i)]);
        std::printf("}, {");
        for (int i = 0; i < kRodCtrl; ++i) std::printf("%s%.2f", i ? ", " : "", c.tau[size_t(i)]);
        std::printf("}},  // %s\n", nm);
        std::vector<double> kf, tf;
        rodcurve::elems(c, n, kf, tf);
        const auto r0 = ratios(k, t), r1 = ratios(kf, tf);
        std::printf("//   exact ");
        for (double x : r0) std::printf(" %.3f", x);
        std::printf("\n//   fitted");
        for (double x : r1) std::printf(" %.3f", x);
        std::printf("\n");
    }
    return 0;
}
