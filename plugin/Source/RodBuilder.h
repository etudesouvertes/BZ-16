// BZ-16: 描いた Rod の曲げ・ねじれ → 有限要素法 (cpp/src/RodFem.h) → Low・Mid・High の選択と弓の簡易な地図 → 収音点の向き → Engine に渡す。
// 別スレッドで計算する。Eigen を含むので PluginProcessor.cpp だけが include する (BarBuilder.h と同じ理由)。
// 計算中に新しい形が来たら、今の計算の後に最新のものだけを計算する。音源が Rod shape: Custom を使っていなければ計算しない
// (setWanted。音を作るスレッドが毎ブロック呼ぶ)。
#pragma once
#include "../../cpp/src/BowSearch.h"
#include "../../cpp/src/RodFem.h"
#include "Engine.h"
#include "RodStatus.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

namespace bz16 {

class RodBuilder {
public:
    // Low・Mid・High を選ぶ帯 (いちばん低いモードに対する比)。既存の 5 形の選ばれたモードがほぼ入る範囲
    static constexpr double kLowMax = 1.5, kMidMax = 5.0, kHighMax = 12.0;
    static constexpr int kCandidates = 16;  // 地図で調べるモードの数の上限 (低い方から)

    // tablesJson: data/tables_rod/tables.json (表の形式。棒の表と同じ段・モード・格子)
    RodBuilder(Engine& e, const std::string& tablesJson) : engine(e)
    {
        work.parseHeader(tablesJson);
        const unsigned hw = std::max(1u, std::thread::hardware_concurrency());
        nThreads = int(std::clamp(hw / 2, 1u, 8u));
        th = std::thread([this] { run(); });
    }
    ~RodBuilder()
    {
        {
            std::lock_guard<std::mutex> lk(mx);
            quit = true;
        }
        cv.notify_all();
        th.join();
    }

    // 形を頼む (メッセージスレッド)。同じ形を渡し済みなら何もしない
    void request(const RodCtrl& c)
    {
        {
            std::lock_guard<std::mutex> lk(mx);
            want = c;
            haveWant = true;
        }
        cv.notify_all();
    }
    void setWanted(bool w)
    {
        if (wanted.exchange(w) != w && w) cv.notify_all();
    }
    // 頼まれた形を渡し終えたか (オフラインの書き出しで待つのに使う)
    bool settled() const
    {
        std::lock_guard<std::mutex> lk(mx);
        return !haveWant && !st.busy;
    }
    RodStatus status() const
    {
        std::lock_guard<std::mutex> lk(mx);
        return st;
    }

    // 形 c の表を作り、Low・Mid・High を選ぶ (ツールからも使う)。targets・bowable・bow は地図の結果
    struct Result {
        std::vector<float> raw;
        int targets[3] {};
        bool bowable[3] {};
        Engine::BowPoint bow[3][5];
        std::vector<float> freqs;
    };
    static Result compute(const RodCtrl& c, int nSteps, int nModes, int nx, int ny, int threads, ShapeTable& work)
    {
        Result r;
        std::vector<double> k, t;
        rodcurve::elems(c, rodfem::kElems, k, t);
        const auto g = rodfem::makeGeo(k, t);
        const auto m = rodfem::solve(g, 70);
        auto ax = rodfem::makeAxis(g, m, nSteps, nModes, nx, ny);
        const int used = int(ax.keep.size());
        work.addAxis("rodc", ax.raw.data(), ax.raw.size() * sizeof(float));
        // 候補: 低い方から kCandidates 個、比が kHighMax 未満
        std::vector<int> cand;
        for (int i = 0; i < used && int(cand.size()) < kCandidates; ++i)
            if (ax.freqs[size_t(i)] / ax.freqs[0] < kHighMax) cand.push_back(i);
        using P = RodPositions;
        const bow::Place place {P::rodBow, 0.0, P::rodPickL, 0.0, P::rodStrike, 0.0};
        const auto map = bow::quickMap(work, "rodc", cand, place, threads, 0.005, nullptr, nullptr, {0.0});
        // 帯ごとに近傍の成功数が最大のもの (同点なら低い方)。帯に鳴るものがなければ、帯の中のいちばん低いもの (鳴らない印)
        const double lo[3] = {0.0, kLowMax, kMidMax}, hi[3] = {kLowMax, kMidMax, kHighMax};
        for (int b = 0; b < 3; ++b) {
            int best = -1, bestRob = -1;
            for (size_t j = 0; j < cand.size(); ++j) {
                const double ratio = ax.freqs[size_t(cand[j])] / ax.freqs[0];
                if (ratio < lo[b] || ratio >= hi[b]) continue;
                const int rob = map[j][0].robust;
                if (rob > bestRob) { bestRob = rob; best = int(j); }
            }
            if (best < 0) {  // 帯が空: 比が帯にいちばん近いもの
                double bd = 1e9;
                for (size_t j = 0; j < cand.size(); ++j) {
                    const double ratio = ax.freqs[size_t(cand[j])] / ax.freqs[0];
                    const double d = ratio < lo[b] ? lo[b] / ratio : ratio / hi[b];
                    if (d < bd && (b == 0 || cand[j] != r.targets[b - 1])) { bd = d; best = int(j); }
                }
            }
            if (best < 0) best = 0;
            r.targets[b] = cand[size_t(best)];
            r.bowable[b] = map[size_t(best)][0].robust > 0;
            for (int kk = 0; kk < 5; ++kk) r.bow[b][kk] = {float(map[size_t(best)][0].fb), float(map[size_t(best)][0].vb)};
        }
        // 収音点の向き (L: 終わりの端、R: 始まりの端)。いちばん低いモードと鳴らす 3 モードを拾える向き
        const double L = g.sn.back();
        // 曲げの対 (周波数の差 1% 以内) の相方も入れる: 弓は対の両方を鳴らすので、片方だけ拾える向きでは小さくなる
        std::vector<int> wantM;
        for (int i = 0; i < used; ++i)
            for (int w : {0, r.targets[0], r.targets[1], r.targets[2]})
                if (std::abs(ax.freqs[size_t(i)] / ax.freqs[size_t(w)] - 1.0) < 0.01) { wantM.push_back(i); break; }
        auto sOf = [&](double x) { return (x + 0.12) / 0.24 * L; };
        rodfem::fillRow(ax, g, m, 1, rodfem::pickupDir(g, m, ax, sOf(P::rodPickL), wantM));
        rodfem::fillRow(ax, g, m, 2, rodfem::pickupDir(g, m, ax, sOf(P::rodPickR), wantM));
        work.addAxis("rodc", ax.raw.data(), ax.raw.size() * sizeof(float));
        r.raw = std::move(ax.raw);
        for (int i = 0; i < used; ++i) r.freqs.push_back(float(ax.freqs[size_t(i)]));
        return r;
    }

private:
    Engine& engine;
    ShapeTable work;  // 軸 "rodc" だけ (作る側のスレッドだけが触る)
    int nThreads = 1;
    std::thread th;
    mutable std::mutex mx;
    std::condition_variable cv;
    bool quit = false;
    RodCtrl want {};
    bool haveWant = false;
    std::atomic<bool> wanted {false};
    RodStatus st;
    RodCtrl built {};
    bool haveBuilt = false;

    void run()
    {
        for (;;) {
            RodCtrl c {};
            {
                std::unique_lock<std::mutex> lk(mx);
                cv.wait_for(lk, std::chrono::milliseconds(200), [&] { return quit || (wanted.load() && haveWant); });
                if (quit) return;
                if (!wanted.load() || !haveWant) continue;
                c = want;
                haveWant = false;
                if (haveBuilt && c == built) {
                    st.busy = false;
                    continue;
                }
                st.busy = true;
            }
            const auto t0 = std::chrono::steady_clock::now();
            Result r;
            try {
                r = compute(c, work.nSteps, work.nModes, work.nx, work.ny, nThreads, work);
            } catch (...) {  // 固有値の計算が収束しなかった (まず起きない): 渡さずに次を待つ
                std::lock_guard<std::mutex> lk(mx);
                st.busy = haveWant;
                continue;
            }
            int a;
            while ((a = engine.freeCustomAxis(1)) < 0) {  // 弓で押さえたままの音などで空きがなければ待つ
                std::unique_lock<std::mutex> lk(mx);
                if (cv.wait_for(lk, std::chrono::milliseconds(50), [&] { return quit; })) return;
            }
            engine.writeCustomAxis(1, a, work, "rodc", r.bow, r.targets);
            std::lock_guard<std::mutex> lk(mx);
            built = c;
            haveBuilt = true;
            st.busy = haveWant;
            st.ready = true;
            st.ctrl = c;
            for (int i = 0; i < 3; ++i) {
                st.targets[i] = r.targets[i];
                st.bowable[i] = r.bowable[i];
            }
            st.freqs = r.freqs;
            st.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        }
    }
};

}  // namespace bz16
