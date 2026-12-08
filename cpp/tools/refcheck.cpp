// Python の基準データ (data/reference) と C++ の計算を照合する。
// 使い方: refcheck <data ディレクトリ>
#include "../src/ModalVoice.h"
#include "../src/ShapeTable.h"
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace bz16;

constexpr double SRS = 88200.0;
constexpr int SHAPE_BLOCK = 32;
const double BOW[2] = {0.112, 0.03}, PICKUP[2] = {-0.05, -0.045}, STRIKE[2] = {0.06, 0.035};

struct Case {
    std::string name, axis, kmode;
    double ka = 0, kb = 0;
    int n = 0, nb = 0, nc = 0, target = -1, pi = 0;
};

static std::vector<double> readF64(const std::string& path, size_t count)
{
    std::vector<double> v(count);
    std::ifstream f(path, std::ios::binary);
    f.read(reinterpret_cast<char*>(v.data()), std::streamsize(count * sizeof(double)));
    if (!f) throw std::runtime_error("short read " + path);
    return v;
}

static double kAt(const Case& c, double t)
{
    if (c.kmode == "const") return c.ka;
    return std::clamp((t - c.ka) / (c.kb - c.ka), 0.0, 1.0);
}

template <typename T>
static void run(const Case& c, int nm, const std::vector<double>& in, std::vector<double>& out, std::vector<double>& E)
{
    const size_t B = size_t(c.nb) * nm;
    const double *W = in.data(), *SIG = W + B, *PHB = SIG + B, *PHP = PHB + B, *PHS = PHP + B;
    const double *Fb = PHS + B, *vb = Fb + c.n, *Fm = vb + c.n, *seed = Fm + c.n;
    ModalVoice<T> voice;
    voice.prepare(nm, SRS);
    for (int i = 0; i < nm; ++i) voice.v[i] = T(seed[i]);
    voice.pi.target = c.target;
    voice.pi.enabled = c.pi != 0;
    out.assign(c.n, 0.0);
    E.assign(size_t(c.nc) * nm, 0.0);
    T e[kMaxModes];
    int ci = 0;
    for (int t = 0; t < c.n; ++t) {
        if (t % SHAPE_BLOCK == 0) {
            const size_t o = size_t(t / SHAPE_BLOCK) * nm;
            voice.setShape(W + o, SIG + o, PHB + o, PHP + o, PHS + o);
        }
        bool wrote = false;
        out[t] = double(voice.tick(T(Fb[t]), T(vb[t]), T(Fm[t]), e, &wrote));
        if (wrote) {
            for (int i = 0; i < nm; ++i) E[size_t(ci) * nm + i] = double(e[i]);
            ++ci;
        }
    }
}

static void classify(const std::vector<double>& E, int nc, int nm, int& idx, double& frac)
{
    std::vector<double> e(nm, 0.0);
    for (int b = nc - 10; b < nc; ++b)
        for (int i = 0; i < nm; ++i) e[i] += E[size_t(b) * nm + i] / 10;
    double tot = 0; idx = 0;
    for (int i = 0; i < nm; ++i) { tot += e[i]; if (e[i] > e[idx]) idx = i; }
    frac = tot > 0 ? e[idx] / tot : 0;
}

static void compare(const char* label, const Case& c, int nm, const std::vector<double>& ref, const std::vector<double>& refE,
                    const std::vector<double>& y, const std::vector<double>& E)
{
    double peak = 0, e01 = 0, eAll = 0;
    const int n01 = int(0.1 * SRS);
    for (int t = 0; t < c.n; ++t) {
        peak = std::max(peak, std::abs(ref[t]));
        const double d = std::abs(y[t] - ref[t]);
        if (t < n01) e01 = std::max(e01, d);
        eAll = std::max(eAll, d);
    }
    auto rmsLast = [&](const std::vector<double>& s) {
        double acc = 0; const int m = int(0.1 * SRS);
        for (int t = c.n - m; t < c.n; ++t) acc += s[t] * s[t];
        return std::sqrt(acc / m);
    };
    int i0, i1; double f0, f1;
    classify(refE, c.nc, nm, i0, f0);
    classify(E, c.nc, nm, i1, f1);
    const double r0 = rmsLast(ref), r1 = rmsLast(y);
    std::printf("  %-6s 最初0.1秒の最大誤差 %.1e  全体 %.1e  (ピーク比)  末尾RMS差 %+.2e  主モード %d(%.3f) / Python %d(%.3f)\n",
                label, e01 / peak, eAll / peak, (r1 - r0) / r0, i1, f1, i0, f0);
}

int main(int argc, char** argv)
{
    const std::string dir = argc > 1 ? argv[1] : "../data";
    ShapeTable tab;
    tab.load(dir + "/tables", {"dome", "saddle", "gutter", "free"});
    const int nm = tab.nModes;

    std::ifstream mf(dir + "/reference/manifest.txt");
    if (!mf) { std::printf("manifest がない。python reference.py を先に実行する\n"); return 1; }
    std::string line;
    int fails = 0;
    while (std::getline(mf, line)) {
        if (line.empty()) continue;
        std::istringstream ls(line);
        Case c;
        ls >> c.name >> c.axis >> c.kmode >> c.ka >> c.kb >> c.n >> c.nb >> c.nc >> c.target >> c.pi;
        const size_t B = size_t(c.nb) * nm;
        const auto in = readF64(dir + "/reference/" + c.name + "_in.bin", 5 * B + 3 * size_t(c.n) + nm);
        const auto ro = readF64(dir + "/reference/" + c.name + "_out.bin", size_t(c.n) + size_t(c.nc) * nm);
        std::vector<double> ref(ro.begin(), ro.begin() + c.n), refE(ro.begin() + c.n, ro.end());
        std::printf("%s\n", c.name.c_str());

        // テーブルの補間 (周波数・減衰・3点のモード値) を照合
        double dW = 0, dS = 0, dP = 0, maxP = 0;
        double f[kMaxModes], vb[kMaxModes], vp[kMaxModes], vs[kMaxModes];
        for (int b = 0; b < c.nb; ++b) {
            const double k = kAt(c, double(b) * SHAPE_BLOCK / SRS);
            tab.freqs(c.axis, k, f);
            tab.values(c.axis, k, BOW[0], BOW[1], vb);
            tab.values(c.axis, k, PICKUP[0], PICKUP[1], vp);
            tab.values(c.axis, k, STRIKE[0], STRIKE[1], vs);
            const size_t o = size_t(b) * nm;
            for (int i = 0; i < nm; ++i) {
                const double w = 2 * 3.141592653589793 * f[i];
                const double sig = 1.2 + 1.75e-6 * f[i] * f[i];
                dW = std::max(dW, std::abs(w - in[o + i]) / in[o + i]);
                dS = std::max(dS, std::abs(sig - in[B + o + i]) / in[B + o + i]);
                for (int p = 0; p < 3; ++p) {
                    const double ref_ = in[(2 + p) * B + o + i];
                    const double mine = p == 0 ? vb[i] : p == 1 ? vp[i] : vs[i];
                    dP = std::max(dP, std::abs(mine - ref_));
                    maxP = std::max(maxP, std::abs(ref_));
                }
            }
        }
        std::printf("  テーブル: ω 相対誤差 %.1e  σ 相対誤差 %.1e  モード値 誤差/最大値 %.1e\n", dW, dS, dP / maxP);
        if (dW > 1e-9 || dS > 1e-9 || dP / maxP > 1e-9) ++fails;

        std::vector<double> y, E;
        run<double>(c, nm, in, y, E);
        compare("double", c, nm, ref, refE, y, E);
        run<float>(c, nm, in, y, E);
        compare("float", c, nm, ref, refE, y, E);
    }
    std::printf(fails ? "テーブルの照合に失敗あり\n" : "テーブルの照合: すべて一致\n");
    return fails ? 1 : 0;
}
