// ステレオの右チャンネル用の収音点を探す (今の収音点を左に残す)。
// 弓・フィードバック用: Low・Mid・High (モード 1・7・11) が4形状・全変形量で節にかからない。
//   (全部で左と同じ符号になる点はなかったので、エンジンではボイスごとに右の極性を狙ったモードで左に合わせる)
//   評価は「最小の音量 (そのモードの格子全体の RMS に対する dB)」と「音量の幅」。
// マレット用: 最低モードが節にかからず左と同じ符号。左とのモード値の相関が小さい (広がる) ほど良い。
//   足したときに大きく打ち消すモードの割合 (|L+R| < 0.5·max(|L|,|R|)) も表示する。
// 使い方: pickupsearch <data ディレクトリ>
// 環境変数 (縁を固定した板など): BZ_TABLES=表のサブディレクトリ、BZ_BOWMODES=a,b,c (Low・Mid・High)、
// BZ_BOWL=x,y (弓・フィードバックの左)、BZ_MALLETL=x,y (マレットの左)
#include "../../plugin/Source/Engine.h"
#include "../src/OutlineMesh.h"
#include "../src/BowSearch.h"

#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <string>
#include <vector>

using namespace bz16;

int main(int argc, char** argv)
{
    const std::string dir = argc > 1 ? argv[1] : "../data";
    const std::vector<std::string> axes = bow::axesFromEnv();  // BZ_AXES (既定は 4 曲面)
    ShapeTable tab;
    const char* sub = std::getenv("BZ_TABLES");
    tab.load(dir + "/" + (sub ? sub : "tables"), axes);
    int bowModes[3] = {kBowModes[0], kBowModes[1], kBowModes[2]};
    if (const char* e = std::getenv("BZ_BOWMODES")) sscanf_s(e, "%d,%d,%d", &bowModes[0], &bowModes[1], &bowModes[2]);
    Vec2 bowL {Positions::bowPickupX, Positions::bowPickupY}, malletL {Positions::pickupX, Positions::pickupY};
    if (const char* e = std::getenv("BZ_BOWL")) sscanf_s(e, "%lf,%lf", &bowL.x, &bowL.y);
    if (const char* e = std::getenv("BZ_MALLETL")) sscanf_s(e, "%lf,%lf", &malletL.x, &malletL.y);
    const int S = tab.nSteps, M = tab.modes(axes[0]), A = int(axes.size());
    const auto poly = outline::polygon(outline::standard());

    // 候補: 5mm 格子、縁から 12mm 以上内側
    std::vector<Vec2> cand;
    for (double x = -0.2; x <= 0.2; x += 0.005)
        for (double y = -0.2; y <= 0.2; y += 0.005) {
            const Vec2 q {x, y};
            if (outline::inside(poly, q) && outline::distToBoundary(poly, q) >= 0.012) cand.push_back(q);
        }
    const size_t N = cand.size();
    std::printf("候補 %zu 点\n", N);

    // vals[c][a][s][m]
    std::vector<float> vals(N * A * S * M);
    auto at = [&](size_t c, int a, int s, int m) -> float& { return vals[((c * A + a) * S + s) * M + m]; };
    for (size_t c = 0; c < N; ++c)
        for (int a = 0; a < A; ++a) tab.stepValues(axes[size_t(a)], cand[c].x, cand[c].y, &at(c, a, 0, 0));
    // モードごとの RMS (格子全体)
    std::vector<double> rms(size_t(A * S * M));
    for (int a = 0; a < A; ++a)
        for (int s = 0; s < S; ++s)
            for (int m = 0; m < M; ++m) {
                double e = 0;
                for (size_t c = 0; c < N; ++c) e += double(at(c, a, s, m)) * at(c, a, s, m);
                rms[size_t((a * S + s) * M + m)] = std::sqrt(e / double(N));
            }
    auto rmsOf = [&](int a, int s, int m) { return rms[size_t((a * S + s) * M + m)]; };

    auto valuesAt = [&](Vec2 p) {
        std::vector<float> v(size_t(A * S * M));
        for (int a = 0; a < A; ++a) tab.stepValues(axes[size_t(a)], p.x, p.y, &v[size_t(a * S * M)]);
        return v;
    };

    // 弓・フィードバック用
    {
        const Vec2 L = bowL;
        const auto vl = valuesAt(L);
        struct R { size_t c; double minDb, range; };
        std::vector<R> res;
        for (size_t c = 0; c < N; ++c) {
            if (std::hypot(cand[c].x - L.x, cand[c].y - L.y) < 0.06) continue;
            double mn = 1e9, mx = -1e9;
            bool ok = true;
            for (int a = 0; a < A && ok; ++a)
                for (int s = 0; s < S && ok; ++s)
                    for (int T : bowModes) {
                        const float r = at(c, a, s, T), l = vl[size_t((a * S + s) * M + T)];
                        (void)l;  // 符号は問わない (ボイスごとに右の極性を狙ったモードに合わせる)
                        const double db = 20 * std::log10(std::abs(r) / rmsOf(a, s, T));
                        mn = std::min(mn, db); mx = std::max(mx, db);
                    }
            if (ok) res.push_back({c, mn, mx - mn});
        }
        std::sort(res.begin(), res.end(), [](const R& x, const R& y) { return x.minDb - 0.5 * x.range > y.minDb - 0.5 * y.range; });
        std::printf("\n弓・フィードバック (左 %.3f, %.3f)  条件を満たす点 %zu\n", L.x, L.y, res.size());
        for (size_t i = 0; i < std::min<size_t>(8, res.size()); ++i)
            std::printf("  (%.3f, %.3f)  最小 %.1f dB  幅 %.1f dB\n", cand[res[i].c].x, cand[res[i].c].y, res[i].minDb, res[i].range);
        // 左自身の値 (比較用)
        double mn = 1e9, mx = -1e9;
        for (int a = 0; a < A; ++a)
            for (int s = 0; s < S; ++s)
                for (int T : bowModes) {
                    const double db = 20 * std::log10(std::abs(vl[size_t((a * S + s) * M + T)]) / rmsOf(a, s, T));
                    mn = std::min(mn, db); mx = std::max(mx, db);
                }
        std::printf("  左: 最小 %.1f dB  幅 %.1f dB\n", mn, mx - mn);
    }

    // マレット用
    {
        const Vec2 L = malletL;
        const auto vl = valuesAt(L);
        struct R { size_t c; double corr, cancel, low; };
        std::vector<R> res;
        for (size_t c = 0; c < N; ++c) {
            if (std::hypot(cand[c].x - L.x, cand[c].y - L.y) < 0.06) continue;
            double sc = 0, scan = 0, low = 1e9;
            bool ok = true;
            for (int a = 0; a < A && ok; ++a)
                for (int s = 0; s < S; ++s) {
                    const float r0 = at(c, a, s, 0), l0 = vl[size_t((a * S + s) * M)];
                    const double db0 = 20 * std::log10(std::abs(r0) / rmsOf(a, s, 0));
                    if (r0 * l0 <= 0 || db0 < -6) { ok = false; break; }
                    low = std::min(low, db0);
                    double lr = 0, ll = 0, rr = 0;
                    int cancel = 0;
                    for (int m = 0; m < M; ++m) {
                        const double n = rmsOf(a, s, m);
                        const double l = vl[size_t((a * S + s) * M + m)] / n, r = at(c, a, s, m) / n;
                        lr += l * r; ll += l * l; rr += r * r;
                        cancel += std::abs(l + r) < 0.5 * std::max(std::abs(l), std::abs(r));
                    }
                    sc += std::abs(lr / std::sqrt(ll * rr));
                    scan += double(cancel) / M;
                }
            if (ok) res.push_back({c, sc / (A * S), scan / (A * S), low});
        }
        std::sort(res.begin(), res.end(), [](const R& x, const R& y) { return x.corr + x.cancel < y.corr + y.cancel; });
        std::printf("\nマレット (左 %.3f, %.3f)  条件を満たす点 %zu\n", L.x, L.y, res.size());
        for (size_t i = 0; i < std::min<size_t>(8, res.size()); ++i)
            std::printf("  (%.3f, %.3f)  |相関| %.2f  打ち消すモード %.0f%%  最低モード 最小 %.1f dB\n", cand[res[i].c].x,
                        cand[res[i].c].y, res[i].corr, 100 * res[i].cancel, res[i].low);
    }
    return 0;
}
