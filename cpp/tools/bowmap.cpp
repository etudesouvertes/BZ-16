// 弓の安定領域の地図を作る (ステップ3)。
// 曲面の種類 × 変形量 k × 狙うモード ごとに、弓圧 × 弓速 の格子で「狙ったモードが鳴り続けるか」を調べ、
// 周りの格子も成功している (頑健な) 動作点を選ぶ。
// 板は「狙ったモードが C4 (261.63Hz) になる」ように移調し、弓圧はその倍率に比例させる
// (周波数・減衰を r 倍、弓圧を r 倍にすると、運動方程式は時間軸の伸縮だけの違いになるため)。
// 使い方: bowmap <data ディレクトリ> <出力ファイル>
// 環境変数 (縁を固定した板の地図など): BZ_TABLES=表のサブディレクトリ (既定 tables)、BZ_BOW=x,y (弓の位置)、
// BZ_PICKUP=x,y (収音点)、BZ_TARGETS=調べるモードの数 (既定 11 = モード 1〜11。指定するとモード 0 から)
#include "../../plugin/Source/Engine.h"
#include "../src/BowSearch.h"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <thread>
#include <vector>

using namespace bz16;

using namespace bz16::bow;

const double* const FB = kFB;
const double* const VB = kVB;
const double RAMP[] = {0.1, 0.3};
const double KS[] = {0.0, 0.25, 0.5, 0.75, 1.0};
constexpr int NFB = kNFB, NVB = kNVB;
Place PLACE {Positions::bowX, Positions::bowY, Positions::pickupX, Positions::pickupY, Positions::strikeX, Positions::strikeY};

static void readPair(const char* env, double& x, double& y)
{
    if (const char* e = std::getenv(env)) sscanf_s(e, "%lf,%lf", &x, &y);
}

static Shape makeShape(const ShapeTable& tab, const std::string& axis, double k, int target, double& ratio, double noteRatio)
{
    return bz16::bow::makeShape(tab, axis, k, target, PLACE, noteRatio, &ratio);
}

static double gTol = 0.0;  // BZ_TOL: 狙ったモードと周波数の差がこの割合以内のモードを同じ音とみなす (既定 0)

static bool simulate(const Shape& s, int, int target, double Fb, double vb, double ramp, float& amp)
{
    return bz16::bow::simulate(s, target, Fb, vb, ramp, amp, gTol);
}

int main(int argc, char** argv)
{
    const std::string dir = argc > 1 ? argv[1] : "../data";
    const std::string outPath = argc > 2 ? argv[2] : "bowmap.txt";
    ShapeTable tab;
    const char* sub = std::getenv("BZ_TABLES");
    const std::vector<std::string> axisNames = bow::axesFromEnv();  // BZ_AXES (既定は 4 曲面)
    tab.load(dir + "/" + (sub ? sub : "tables"), axisNames);
    readPair("BZ_BOW", PLACE.bowX, PLACE.bowY);
    readPair("BZ_PICKUP", PLACE.pickX, PLACE.pickY);
    const int nm = std::min(tab.modes(axisNames[0]), kDrivenModes);
    std::vector<const char*> axes;
    for (const auto& n : axisNames) axes.push_back(n.c_str());
    std::vector<int> TARGETS {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
    if (const char* e = std::getenv("BZ_TOL")) gTol = std::atof(e);
    if (const char* e = std::getenv("BZ_ONLY")) TARGETS.assign(1, std::atoi(e));  // このモードだけ
    else if (const char* e = std::getenv("BZ_TARGETS")) {
        TARGETS.clear();
        for (int t = 0; t < std::atoi(e); ++t) TARGETS.push_back(t);
    }

    if (argc > 3 && std::string(argv[3]) == "verify") {
        // 地図の動作点が、移調 (弓圧は周波数に比例) しても使えるかを確かめる
        std::ifstream in(outPath);
        std::string line;
        const double RATIOS[] = {0.25, 0.5, 1.0, 2.0, 4.0};  // C2, C3, C4, C5, C6
        std::printf("axis k target |  C2 C3 C4 C5 C6  (成功した立ち上がり 0.1/0.2/0.3/0.4 秒の数, 4 が満点)\n");
        while (std::getline(in, line)) {
            if (line[0] == '#') continue;
            char ax[16]; double k, f, fb, vb, amp; int T, cells, rob;
            sscanf_s(line.c_str(), "%15s %lf %d %lf %d %d %lf %lf %lf", ax, unsigned(sizeof ax), &k, &T, &f, &cells, &rob, &fb, &vb, &amp);
            if (T != 1 && T != 7 && T != 11) continue;
            std::printf("%-6s %.2f %2d    | ", ax, k, T);
            for (double nr : RATIOS) {
                double ratio;
                const Shape s = makeShape(tab, ax, k, T, ratio, nr);
                int ok = 0; float a2;
                for (double rp : {0.1, 0.2, 0.3, 0.4}) ok += int(simulate(s, nm, T, fb * nr, vb, rp, a2));
                std::printf("%3d", ok);
            }
            std::printf("\n");
        }
        return 0;
    }

    struct Job { int axis, ki, target; };
    std::vector<Job> jobs;
    for (int a = 0; a < int(axes.size()); ++a)
        for (int ki = 0; ki < 5; ++ki) {
            if (ki == 0 && a > 0) continue;  // k=0 (平板) は全軸で同じ
            for (int T : TARGETS) jobs.push_back({a, ki, T});
        }
    struct Res { int ok[NFB][NVB]; float amp[NFB][NVB]; double f; };
    std::vector<Res> res(jobs.size());

    std::atomic<int> next {0};
    auto worker = [&] {
        for (int j; (j = next++) < int(jobs.size());) {
            const auto& jb = jobs[size_t(j)];
            double ratio;
            const Shape s = makeShape(tab, axes[jb.axis], KS[jb.ki], jb.target, ratio, 1.0);
            std::vector<double> f(nm);
            tab.freqs(axes[jb.axis], KS[jb.ki], f.data());
            res[size_t(j)].f = f[jb.target];
            for (int a = 0; a < NFB; ++a)
                for (int b = 0; b < NVB; ++b) {
                    int ok = 1; float amp = 0;
                    for (double rp : RAMP) ok &= int(simulate(s, nm, jb.target, FB[a], VB[b], rp, amp));
                    res[size_t(j)].ok[a][b] = ok;
                    res[size_t(j)].amp[a][b] = amp;
                }
        }
    };
    const unsigned nt = std::max(1u, std::thread::hardware_concurrency());
    std::vector<std::thread> th;
    for (unsigned i = 0; i < nt; ++i) th.emplace_back(worker);
    for (auto& t : th) t.join();

    // 頑健さ: 3×3 の近傍で成功している数。最大の格子を動作点に選ぶ
    std::ofstream out(outPath);
    out << "# axis k target f_C4scale(Hz) cells_ok robust Fb vb amp\n";
    for (size_t j = 0; j < jobs.size(); ++j) {
        const auto& jb = jobs[j];
        const auto& r = res[j];
        int best = -1, ba = 0, bb = 0, cells = 0;
        for (int a = 0; a < NFB; ++a)
            for (int b = 0; b < NVB; ++b) {
                cells += r.ok[a][b];
                if (!r.ok[a][b]) continue;
                int c = 0;
                for (int da = -1; da <= 1; ++da)
                    for (int db = -1; db <= 1; ++db) {
                        const int x = a + da, y = b + db;
                        if (x >= 0 && x < NFB && y >= 0 && y < NVB) c += r.ok[x][y];
                    }
                if (c > best) { best = c; ba = a; bb = b; }
            }
        char line[256];
        std::snprintf(line, sizeof line, "%s %.2f %d %.1f %d %d %.3f %.3f %.4f\n", axes[jb.axis], KS[jb.ki], jb.target, r.f * tab.scale,
                      cells, std::max(best, 0), best > 0 ? FB[ba] : 0.0, best > 0 ? VB[bb] : 0.0, best > 0 ? r.amp[ba][bb] : 0.f);
        out << line;
        std::printf("%s", line);
    }
    return 0;
}
