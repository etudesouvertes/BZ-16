// C++ のメッシュ生成 (OutlineMesh.h) を確かめる (ステップ5-4a)。
// 1) 今の輪郭: Python のメッシュ (mesh.bin) と大きさ・格子点を比べ、平板とドームの周波数を Python の表と比べる。
// 2) ほかの輪郭 (円・細長い楕円・ピーナッツ・しずく): メッシュの質と、平板の計算時間。
// 使い方: meshcheck <data ディレクトリ> [スレッド数]
#include "../src/OutlineMesh.h"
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

static outline::Anchors ring(const double (&r)[8], double aspect = 1.0)
{
    outline::Anchors a;
    for (int i = 0; i < 8; ++i) {
        const double th = 2 * 3.141592653589793 * i / 8;
        a[size_t(i)] = {std::cos(th) * r[i] * aspect, std::sin(th) * r[i]};
    }
    return a;
}

int main(int argc, char** argv)
{
    const std::string dir = argc > 1 ? argv[1] : "../data";
    const int threads = argc > 2 ? std::atoi(argv[2]) : 4;
    constexpr int M = 40, E = 8, S = 11;

    // 1) 今の輪郭
    ShellMesh ref;
    ref.loadFile(dir + "/mesh/mesh.bin");
    auto t0 = Clock::now();
    outline::Quality q;
    const auto poly = outline::polygon(outline::standard());
    ShellMesh m = outline::makeMesh(poly, 0.004, 0.003, &q);
    std::printf("今の輪郭: メッシュ %.2f 秒  頂点 %d 三角形 %d (Python %d / %d)  最小角 %.1f 度 (20度未満 %d)\n", secs(t0), m.nv, m.nt,
                ref.nv, ref.nt, q.minAngleDeg, q.below20);
    std::printf("  外接矩形 %.5f %.5f %.5f %.5f (Python %.5f %.5f %.5f %.5f)\n", m.bbox[0], m.bbox[1], m.bbox[2], m.bbox[3], ref.bbox[0],
                ref.bbox[1], ref.bbox[2], ref.bbox[3]);
    double pd = 0;
    if (m.ng == ref.ng)
        for (size_t i = 0; i < m.probe.size(); ++i) pd = std::max(pd, std::abs(m.probe[i] - ref.probe[i]));
    std::printf("  高低差の点 %d (Python %d)  表の格子点 %d (Python %d)  格子点の最大のずれ %.2e m\n", m.nn, ref.nn, m.ng, ref.ng, pd);

    ShellFem fem;
    t0 = Clock::now();
    fem.init(m);
    const double tInit = secs(t0);
    const std::array<double, 16> zero {};
    t0 = Clock::now();
    const auto flat = fem.solve(fem.shapeMatrices(zero), 0.0, M + E);
    const double tFlat = secs(t0);
    t0 = Clock::now();
    fem.flatStart(M + E);
    const double tStart = secs(t0);
    const auto tab = readFloats(dir + "/tables/dome.bin");
    double fe = 0;
    for (int k = 0; k < M; ++k) fe = std::max(fe, std::abs(flat.freqs[size_t(k)] / tab[size_t(k)] - 1));
    std::printf("  初期化 %.2f 秒  平板 %.2f 秒  出発ブロック %.2f 秒  平板の周波数の最大の差 %.3f%%  (最低 %.2f Hz、Python %.2f)\n", tInit, tFlat,
                tStart, 100 * fe, flat.freqs[0], tab[0]);
    {
        const std::array<double, 16> dome {0, 0, 0, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 0, 0, 0};
        t0 = Clock::now();
        const auto blob = fem.buildAxis(dome, tab.data(), tab.data() + size_t(2) * S * M, M, E, S, threads);
        double de = 0;
        for (int s = 0; s < S; ++s)
            for (int k = 0; k < M; ++k) de = std::max(de, std::abs(double(blob[size_t(s) * M + k]) / tab[size_t(s) * M + k] - 1));
        std::printf("  ドーム %.1f 秒  全段の周波数の最大の差 %.3f%%  %s\n", secs(t0), 100 * de, std::max(fe, de) < 0.005 ? "OK (0.5% 以内)" : "★0.5% を超える");
    }

    // 2) ほかの輪郭 (synth.SHAPES のうちアンカー 8 点のもの)
    struct Named { const char* name; outline::Anchors a; };
    const double ones[8] = {1, 1, 1, 1, 1, 1, 1, 1};
    const double pea[8] = {1, 1, 0.25, 1, 1, 1, 0.25, 1};
    const double tear[8] = {1.5, 1.2, 0.8, 0.55, 0.45, 0.55, 0.8, 1.2};
    const Named others[] = {{"円", ring(ones)}, {"細長い楕円", ring(ones, 3.0)}, {"ピーナッツ", ring(pea, 2.0)}, {"しずく", ring(tear)}};
    for (const auto& o : others) {
        t0 = Clock::now();
        const auto pg = outline::polygon(o.a);
        ShellMesh mm = outline::makeMesh(pg, 0.004, 0.003, &q);
        const double tm = secs(t0);
        ShellFem f2;
        t0 = Clock::now();
        f2.init(mm);
        const auto r = f2.solve(f2.shapeMatrices(zero), 0.0, M + E);
        const double tf = secs(t0);
        t0 = Clock::now();
        f2.flatStart(M + E);
        std::printf("%-12s メッシュ %.2f 秒 (三角形 %d、最小角 %.1f 度、20度未満 %d)  初期化＋平板 %.2f 秒  出発ブロック %.2f 秒  最低 %.1f Hz  格子点 %d\n",
                    o.name, tm, mm.nt, q.minAngleDeg, q.below20, tf, secs(t0), r.freqs[0], mm.ng);
    }
    return 0;
}
