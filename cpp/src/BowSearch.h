// BZ-16: 弓の動作点 (弓圧・弓速) を探す。cpp/tools/bowmap (全格子) と描いた形の簡易な地図 (ステップ5-2) で共用する。
// 板は「狙ったモードが C4 (261.63Hz) になる」ように移調し、弓圧はその倍率に比例させる
// (周波数・減衰を r 倍、弓圧を r 倍にすると、運動方程式は時間軸の伸縮だけの違いになるため)。
#pragma once
#include "ModalVoice.h"
#include "ShapeTable.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <iterator>
#include <cmath>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

namespace bz16::bow {

// 調べる軸 (ツール用)。環境変数 BZ_AXES=名前,名前,... (ドラムヘッドなら drum)。既定は 4 曲面
inline std::vector<std::string> axesFromEnv()
{
    const char* e = std::getenv("BZ_AXES");
    if (!e || !*e) return {"dome", "saddle", "gutter", "free"};
    std::vector<std::string> r;
    std::string cur;
    for (const char* q = e;; ++q) {
        if (*q == ',' || *q == 0) { if (!cur.empty()) r.push_back(cur); cur.clear(); if (!*q) break; }
        else cur += *q;
    }
    return r;
}

constexpr double kSR = 88200.0;
constexpr double kDur = 2.5;
constexpr double kTargetHz = 261.63;

// C4 に移調した板での弓圧・弓速の格子 (bowmap と同じ)
inline constexpr double kFB[] = {0.25, 0.35, 0.5, 0.7, 1.0, 1.4, 2.0, 2.8, 4.0, 5.6, 8.0};
inline constexpr double kVB[] = {0.05, 0.075, 0.1, 0.15, 0.2, 0.3, 0.4};
inline constexpr double kRamp[] = {0.1, 0.3};
constexpr int kNFB = int(std::size(kFB)), kNVB = int(std::size(kVB));
constexpr int kDefFB = 1, kDefVB = 3;  // 既存の地図でほとんどの形が選んだ点 (0.35, 0.15)

struct Place { double bowX, bowY, pickX, pickY, strikeX, strikeY; };

struct Shape { std::vector<float> w, sig, pb, pp, ps; };

// 曲面 axis・変形量 k の板を、モード target が C4×noteRatio になるように移調する
inline Shape makeShape(const ShapeTable& tab, const std::string& axis, double k, int target, const Place& p,
                       double noteRatio = 1.0, double* ratioOut = nullptr)
{
    const int all = tab.modes(axis), nm = std::min(all, kDrivenModes);
    std::vector<double> f(all), pb(all), pp(all), ps(all);
    tab.freqs(axis, k, f.data());
    tab.values(axis, k, p.bowX, p.bowY, pb.data());
    tab.values(axis, k, p.pickX, p.pickY, pp.data());
    tab.values(axis, k, p.strikeX, p.strikeY, ps.data());
    const double ratio = kTargetHz * noteRatio / f[target];
    if (ratioOut) *ratioOut = ratio;
    Shape s;
    for (int m = 0; m < nm; ++m) {
        const double fm = f[m] * ratio;
        const bool ok = fm < 0.3 * kSR;
        s.w.push_back(ok ? float(2 * 3.141592653589793 * fm) : 0.f);
        s.sig.push_back(ok ? float(1.2 + 1.75e-6 * fm * fm) : float(kSR));
        s.pb.push_back(ok ? float(pb[m]) : 0.f);
        s.pp.push_back(ok ? float(pp[m]) : 0.f);
        s.ps.push_back(ok ? float(ps[m]) : 0.f);
    }
    return s;
}

// 1回分: 狙ったモードが鳴り続けたら true。amp に最後の振幅 (狙ったモード) を返す。
// tol > 0 なら、狙ったモードと周波数の差が tol 以内のモードを「同じ音」としてまとめて判定する
// (正方形に近い板では、ほぼ同じ高さのモードが対になっていて、形が少し崩れると2つが競うため)。
inline bool simulate(const Shape& s, int target, double Fb, double vb, double ramp, float& amp, double tol = 0.0)
{
    const int nm = int(s.w.size());
    ModalVoice<float> v;
    v.prepare(nm, kSR);
    v.setShape(s.w.data(), s.sig.data(), s.pb.data(), s.pp.data(), s.ps.data());
    v.v[target] = 0.05f;
    const int n = int(kDur * kSR), nr = int(ramp * kSR);
    std::vector<double> e(nm, 0.0);
    const int last = int(0.1 * kSR);
    for (int t = 0; t < n; ++t) {
        const float vbt = float(t < nr ? vb * t / nr : vb);
        v.tick(float(Fb), vbt, 0.f);
        if (t >= n - last && (t % 64) == 0)
            for (int i = 0; i < nm; ++i) e[i] += v.modeEnergy(i);
    }
    auto same = [&](int i) { return i == target || (tol > 0 && s.w[i] > 0 && std::abs(s.w[i] / s.w[target] - 1) <= tol); };
    double tot = 0, grp = 0; int best = 0;
    for (int i = 0; i < nm; ++i) {
        tot += e[i];
        if (same(i)) grp += e[i];
        if (e[i] > e[best]) best = i;
    }
    amp = float(std::sqrt(2 * grp / (last / 64)));
    // 種まきの初速度 (0.05) の名残だけで鳴っているものを除くため、振幅 0.01 以上を条件にする
    return amp > 0.01f && same(best) && grp / tot > 0.8;
}

struct Point {
    double fb = kFB[kDefFB], vb = kVB[kDefVB];
    int robust = 0;   // 3×3 の近傍で成功した数 (9 が満点、0 は鳴らない)
    int cells = 0;    // 調べた格子点の数
};

// 描いた形 axis の簡易な地図: 変形量 ks × モード targets。既定は k = 0.25, 0.5, 0.75, 1 (k=0 は平板の地図を使う)。
// 輪郭を変えたときは平板も違うので、k=0 も含めて調べる。
// 段階1: 全部の (k, モード) で (0.35, 0.15) の周り 3×3 を調べる (ほとんどの形はここで満点)。
// 段階2: 満点でなかったものだけ、5×5 に広げる。近傍の成功数が最大の点 (同点なら (0.35, 0.15) に近い点) を選ぶ。
// どの段階も、(k, モード, 格子点, 立ち上がり) の1回ずつをスレッドに配る。
// 戻り値 [モード][ks の番号]。places: モードごとの弓などの位置 (縁を固定した板ではモードごとに弓の位置が違う)
inline std::vector<std::vector<Point>> quickMap(const ShapeTable& tab, const std::string& axis, const std::vector<int>& targets,
                                                const std::vector<Place>& places, int threads, double tol = 0.01,
                                                std::atomic<int>* progress = nullptr, int* simsOut = nullptr,
                                                std::vector<double> ks = {0.25, 0.5, 0.75, 1.0})
{
    const int NK = int(ks.size());
    const int NJ = int(targets.size()) * NK;
    std::vector<Shape> shapes(static_cast<size_t>(NJ));
    for (int j = 0; j < NJ; ++j) shapes[size_t(j)] = makeShape(tab, axis, ks[size_t(j % NK)], targets[size_t(j / NK)], places[size_t(j / NK)]);
    // st[j][a][b]: -1 未調査, 0 失敗, 1 成功
    std::vector<std::array<std::array<int, kNVB>, kNFB>> st(static_cast<size_t>(NJ));
    for (auto& g : st) for (auto& r : g) r.fill(-1);
    int sims = 0;

    auto run = [&](int radius, const std::vector<int>& jobs) {
        struct Task { int j, a, b, r; };
        std::vector<Task> tasks;
        for (int j : jobs)
            for (int a = std::max(0, kDefFB - radius); a <= std::min(kNFB - 1, kDefFB + radius); ++a)
                for (int b = std::max(0, kDefVB - radius); b <= std::min(kNVB - 1, kDefVB + radius); ++b)
                    if (st[size_t(j)][a][b] < 0)
                        for (int r = 0; r < 2; ++r) tasks.push_back({j, a, b, r});
        std::vector<char> ok(tasks.size());
        std::atomic<int> next {0};
        auto worker = [&] {
            for (int i; (i = next++) < int(tasks.size());) {
                const auto& t = tasks[size_t(i)];
                float amp;
                ok[size_t(i)] = char(simulate(shapes[size_t(t.j)], targets[size_t(t.j / NK)], kFB[t.a], kVB[t.b], kRamp[t.r], amp, tol));
                if (progress) ++*progress;
            }
        };
        std::vector<std::thread> pool;
        for (int i = 0; i < std::max(1, threads); ++i) pool.emplace_back(worker);
        for (auto& th : pool) th.join();
        for (size_t i = 0; i < tasks.size(); i += 2) {
            const auto& t = tasks[i];
            st[size_t(t.j)][t.a][t.b] = int(ok[i] && ok[i + 1]);
        }
        sims += int(tasks.size());
    };

    // 近傍の成功数 (未調査は失敗とみなす)
    auto choose = [&](int j) {
        Point best;
        best.robust = 0;
        double bestD = 1e9;
        int cells = 0;
        for (int a = 0; a < kNFB; ++a)
            for (int b = 0; b < kNVB; ++b) {
                if (st[size_t(j)][a][b] >= 0) ++cells;
                if (st[size_t(j)][a][b] != 1) continue;
                int n = 0;
                for (int da = -1; da <= 1; ++da)
                    for (int db = -1; db <= 1; ++db) {
                        const int x = a + da, y = b + db;
                        if (x >= 0 && x < kNFB && y >= 0 && y < kNVB) n += int(st[size_t(j)][x][y] == 1);
                    }
                const double d = 1.2 * (a - kDefFB) * (a - kDefFB) + (b - kDefVB) * (b - kDefVB);
                if (n > best.robust || (n == best.robust && d < bestD)) { best.robust = n; best.fb = kFB[a]; best.vb = kVB[b]; bestD = d; }
            }
        best.cells = cells;
        return best;
    };

    std::vector<int> all(static_cast<size_t>(NJ));
    for (int j = 0; j < NJ; ++j) all[size_t(j)] = j;
    run(1, all);
    std::vector<int> rest;
    for (int j = 0; j < NJ; ++j)
        if (choose(j).robust < 9) rest.push_back(j);
    if (!rest.empty()) run(2, rest);

    std::vector<std::vector<Point>> out(targets.size(), std::vector<Point>(static_cast<size_t>(NK)));
    for (int j = 0; j < NJ; ++j) out[size_t(j / NK)][size_t(j % NK)] = choose(j);
    if (simsOut) *simsOut = sims;
    return out;
}

// 全モードで同じ位置
inline std::vector<std::vector<Point>> quickMap(const ShapeTable& tab, const std::string& axis, const std::vector<int>& targets,
                                                const Place& p, int threads, double tol = 0.01,
                                                std::atomic<int>* progress = nullptr, int* simsOut = nullptr,
                                                std::vector<double> ks = {0.25, 0.5, 0.75, 1.0})
{
    return quickMap(tab, axis, targets, std::vector<Place>(targets.size(), p), threads, tol, progress, simsOut, std::move(ks));
}

}  // namespace bz16::bow
