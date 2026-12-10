// 弓の位置を動かしたときに持続するかの地図 (CLAUDE.md「位置の操作」)。プラグインと同じ Engine で鳴らす。
// 形 (平板、ドーム・鞍形・樋・自由曲面の k=1) × Low・Mid・High × 弓の位置 (今の輪郭の内側の 2cm 格子) で、
// 弓 (または フィードバック) で C4 を 2.5 秒鳴らす。成功: 最後の 0.5 秒で鍵盤の音程の成分がエネルギーの 80% 以上、かつ -60dB 以上。
// 弓の位置のモード値の比 |ψ/ψ既定| ごとの成功率を表示し、画面の警告の基準を決める。
// 使い方: poscheck <data> [bow|feedback] [スレッド数] [map]   (map: 平板の地図を文字で表示)
#include "../../plugin/Source/Engine.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

using namespace bz16;

static std::vector<char> readAll(const std::string& path)
{
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

constexpr int SR = 48000, BLOCK = 128;

struct Case { int surface; float k; int mode; double x, y; double ratio; bool ok = false; double db = 0; };

static bool run(Engine& eng, Engine::Params p, double& outDb)
{
    eng.setParams(p);
    eng.prepare(SR);
    eng.noteOn(60, 0.6f);
    const int n = int(2.5 * SR);
    std::vector<float> out(static_cast<size_t>(n));
    for (int i = 0; i < n; i += BLOCK) eng.render(out.data() + i, std::min(BLOCK, n - i));
    // 最後の 0.5 秒: 鍵盤の音程 (C4) の成分 (Goertzel を ±3 ビン) と全体
    const int a = n - SR / 2;
    double e = 0;
    for (int i = a; i < n; ++i) e += double(out[size_t(i)]) * out[size_t(i)];
    double ek = 0;
    const int N = n - a;
    const double binHz = double(SR) / N, f0 = 261.63;
    for (int b = -3; b <= 3; ++b) {
        const double f = f0 + b * binHz;
        const double w = 2 * 3.141592653589793 * f / SR, c = 2 * std::cos(w);
        double s1 = 0, s2 = 0;
        for (int i = a; i < n; ++i) {
            const double hann = 0.5 - 0.5 * std::cos(2 * 3.141592653589793 * (i - a) / (N - 1));
            const double s0 = out[size_t(i)] * hann + c * s1 - s2;
            s2 = s1; s1 = s0;
        }
        ek += (s1 * s1 + s2 * s2 - c * s1 * s2);
    }
    ek *= 2.0 / (N * 0.375) / N;  // ハン窓の補正 (目安)
    const double rms = std::sqrt(e / N);
    outDb = 20 * std::log10(rms + 1e-12);
    return outDb > -60 && ek >= 0.8 * (e / N);
}

int main(int argc, char** argv)
{
    const std::string dir = argc > 1 ? argv[1] : "../data";
    const bool fb = argc > 2 && std::string(argv[2]) == "feedback";
    const int nt = argc > 3 ? std::atoi(argv[3]) : 8;
    const bool showMap = argc > 4 && std::string(argv[4]) == "map";
    ShapeTable tab;
    tab.load(dir + "/tables", {"dome", "saddle", "gutter", "free"});
    const auto map = readAll(dir + "/bowmap/bowmap.txt");
    const auto poly = outline::polygon(outline::standard());

    if (argc > 2 && std::string(argv[2]) == "sweep") {
        // 鳴らしながら位置を動かす: 打点・弓・収音点 (Manual) を円の上で 4 秒かけて 1 周 (ドーム k=0.5)。
        // 跳びの目安: 隣のサンプルとの差の最大 / 動かさないときの同じ値。NaN も数える
        Engine eng;
        eng.init(tab);
        eng.loadBowMap(std::string(map.begin(), map.end()));
        const char* names[] = {"mallet", "bow", "feedback"};
        for (int ex = 0; ex < 3; ++ex)
            for (int mv = 0; mv < 2; ++mv) {
                Engine::Params p;
                p.exciter = ex;
                p.surface = 0;
                p.shape = 0.5f;
                p.pickupManual = mv == 1;
                eng.setParams(p);
                eng.prepare(SR);
                const int n = 5 * SR;
                std::vector<float> L(static_cast<size_t>(n)), R(static_cast<size_t>(n));
                int nan = 0;
                float maxD = 0, peak = 0;
                const auto t0 = std::chrono::steady_clock::now();
                for (int i = 0; i < n; i += BLOCK) {
                    if (ex == 0 && i % (SR / 4) < BLOCK) eng.noteOn(60 + (i / (SR / 4)) % 12, 0.7f);
                    if (ex != 0 && i == 0) eng.noteOn(60, 0.6f);
                    if (mv) {
                        const double th = 2 * 3.141592653589793 * double(i) / (4.0 * SR);
                        p.strikeX = float(0.06 * std::cos(th)); p.strikeY = float(0.06 * std::sin(th));
                        p.bowX = float(0.1 * std::cos(th)); p.bowY = float(0.03 + 0.03 * std::sin(th));
                        p.pickLX = float(-0.08 * std::cos(th)); p.pickLY = float(-0.06 * std::sin(th));
                        p.pickRX = float(0.11 * std::cos(2 * th)); p.pickRY = float(0.09 * std::sin(th));
                        eng.setParams(p);
                    }
                    eng.render(L.data() + i, R.data() + i, std::min(BLOCK, n - i));
                }
                const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
                for (int i = 1; i < n; ++i)
                    for (const auto* x : {&L, &R}) {
                        const float a = (*x)[size_t(i)], b = (*x)[size_t(i - 1)];
                        if (!std::isfinite(a)) ++nan;
                        maxD = std::max(maxD, std::abs(a - b));
                        peak = std::max(peak, std::abs(a));
                    }
                std::printf("%-8s %-6s peak %6.1fdB  最大の差 %6.1fdB  NaN %d  load %.2f%%\n", names[ex], mv ? "move" : "fixed", 20 * std::log10(peak + 1e-12),
                            20 * std::log10(maxD + 1e-12), nan, 100 * sec / 5);
            }
        return 0;
    }

    // 格子
    std::vector<std::pair<double, double>> pts;
    for (double y = -0.14; y <= 0.1401; y += 0.02)
        for (double x = -0.14; x <= 0.1401; x += 0.02)
            if (outline::inside(poly, {x, y}) && outline::distToBoundary(poly, {x, y}) > 0.005) pts.push_back({x, y});
    // 既定の位置も入れる
    pts.push_back({Positions::bowX, Positions::bowY});

    struct Shape { int surface; float k; const char* name; };
    const Shape shapes[] = {{0, 0.f, "flat"}, {0, 1.f, "dome"}, {1, 1.f, "saddle"}, {2, 1.f, "gutter"}, {3, 1.f, "free"}};
    std::vector<Case> cases;
    for (const auto& sh : shapes)
        for (int m = 0; m < 3; ++m)
            for (const auto& pt : pts) {
                Case c {sh.surface, sh.k, m, pt.first, pt.second, 0};
                double a[kMaxTableModes] {}, b[kMaxTableModes] {};
                tab.values(surfaceKey(sh.surface), sh.k, pt.first, pt.second, a);
                tab.values(surfaceKey(sh.surface), sh.k, Positions::bowX, Positions::bowY, b);
                const int T = kBowModes[m];
                c.ratio = std::abs(a[T]) / std::max(1e-12, std::abs(b[T]));
                cases.push_back(c);
            }
    std::printf("%zu 点 × %zu 形 × 3 モード = %zu 回 (%s)\n", pts.size(), std::size(shapes), cases.size(), fb ? "feedback" : "bow");

    std::atomic<size_t> next {0};
    std::vector<std::thread> th;
    for (int t = 0; t < nt; ++t)
        th.emplace_back([&] {
            Engine eng;
            eng.init(tab);
            eng.loadBowMap(std::string(map.begin(), map.end()));
            size_t i;
            while ((i = next++) < cases.size()) {
                auto& c = cases[i];
                Engine::Params p;
                p.exciter = fb ? int(Exciter::Feedback) : int(Exciter::Bow);
                p.surface = c.surface;
                p.shape = c.k;
                p.bowMode = c.mode;
                p.bowX = float(c.x);
                p.bowY = float(c.y);
                c.ok = run(eng, p, c.db);
            }
        });
    for (auto& t : th) t.join();

    // 比ごとの成功率
    const double edges[] = {0, 0.1, 0.25, 0.5, 0.75, 1.0, 1.5, 2.0, 1e9};
    const char* modes[] = {"Low", "Mid", "High"};
    std::printf("\n|ψ/ψ既定| ごとの成功 (全形)\n           ");
    for (int b = 0; b + 1 < int(std::size(edges)); ++b) std::printf(" %5.2f-", edges[b]);
    std::printf("\n");
    for (int m = 0; m < 3; ++m) {
        std::printf("  %-5s    ", modes[m]);
        for (int b = 0; b + 1 < int(std::size(edges)); ++b) {
            int n = 0, ok = 0;
            for (const auto& c : cases)
                if (c.mode == m && c.ratio >= edges[b] && c.ratio < edges[b + 1]) { ++n; ok += c.ok; }
            if (n) std::printf(" %3d/%-3d", ok, n); else std::printf("    -   ");
        }
        std::printf("\n     dB    ");
        for (int b = 0; b + 1 < int(std::size(edges)); ++b) {
            int ok = 0;
            double sdb = 0;
            for (const auto& c : cases)
                if (c.mode == m && c.ratio >= edges[b] && c.ratio < edges[b + 1] && c.ok) { ++ok; sdb += c.db; }
            if (ok) std::printf(" %6.1f ", sdb / ok); else std::printf("    -   ");
        }
        std::printf("\n");
    }
    std::printf("\n形 × モードごとの成功 (板の上の割合)、既定の位置\n");
    for (const auto& sh : shapes)
        for (int m = 0; m < 3; ++m) {
            int n = 0, ok = 0;
            const Case* def = nullptr;
            for (const auto& c : cases)
                if (c.surface == sh.surface && c.k == sh.k && c.mode == m) {
                    ++n; ok += c.ok;
                    if (c.x == Positions::bowX && c.y == Positions::bowY) def = &c;
                }
            std::printf("  %-7s %-5s %3d/%-3d  既定 %s (%.1fdB)\n", sh.name, modes[m], ok, n, def && def->ok ? "○" : "×", def ? def->db : 0);
        }
    if (showMap)
        for (int m = 0; m < 3; ++m) {
            std::printf("\nflat %s (# 成功 . 失敗、上が +y)\n", modes[m]);
            for (double y = 0.14; y >= -0.1401; y -= 0.02) {
                std::printf("  ");
                for (double x = -0.14; x <= 0.1401; x += 0.02) {
                    char ch = ' ';
                    for (const auto& c : cases)
                        if (c.surface == 0 && c.k == 0.f && c.mode == m && std::abs(c.x - x) < 1e-6 && std::abs(c.y - y) < 1e-6) ch = c.ok ? '#' : '.';
                    std::printf("%c ", ch);
                }
                std::printf("\n");
            }
        }
    return 0;
}
