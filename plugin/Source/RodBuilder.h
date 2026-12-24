// BZ-16: 描いた Rod の曲げ・ねじれ → 有限要素法 (cpp/src/RodFem.h) → 収音点の向き → Engine に渡す。
// 別スレッドで計算する。Eigen を含むので PluginProcessor.cpp だけが include する (BarBuilder.h と同じ理由)。
// 計算中に新しい形が来たら、今の計算の後に最新のものだけを計算する。音源が Rod shape: Custom を使っていなければ計算しない
// (setWanted。音を作るスレッドが毎ブロック呼ぶ)。
#pragma once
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
    // tablesJson: data/tables_rod/tables.json (表の形式。棒の表と同じ段・モード・格子)
    RodBuilder(Engine& e, const std::string& tablesJson) : engine(e)
    {
        work.parseHeader(tablesJson);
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

    // 形 c の表を作る (ツールからも使う)
    struct Result {
        std::vector<float> raw;
        std::vector<float> freqs;
    };
    static Result compute(const RodCtrl& c, int nSteps, int nModes, int nx, int ny)
    {
        Result r;
        std::vector<double> k, t;
        rodcurve::elems(c, rodfem::kElems, k, t);
        const auto g = rodfem::makeGeo(k, t);
        const auto m = rodfem::solve(g, 70);
        auto ax = rodfem::makeAxis(g, m, nSteps, nModes, nx, ny);
        const int used = int(ax.keep.size());
        // 収音点の向き (L: 終わりの端、R: 始まりの端)。いちばん低いモードと、比の帯 (〜1.5・1.5〜5・5〜12) ごとに
        // 打点でいちばん強く叩かれるモード、全体でいちばん強く長く響くモードを拾える向き
        // (2026-12-25。以前は弓で鳴らすモードを拾う向きだった。最後の 1 つを入れないと、低いモードを拾えず 6 dB 小さく鳴る形があった)
        const double L = g.sn.back();
        using P = RodPositions;
        const int strike = int(std::lround((P::rodStrike + 0.12) / 0.24 * (nx - 1)));
        const double lo[3] = {0.0, 1.5, 5.0}, hi[3] = {1.5, 5.0, 12.0};
        std::vector<int> main {0};
        for (int b = 0; b < 3; ++b) {
            int best = 0;
            double bs = -1;
            for (int i = 0; i < used; ++i) {
                const double ratio = ax.freqs[size_t(i)] / ax.freqs[0], s = std::abs(ax.row0(strike, i));
                if (ratio >= lo[b] && ratio < hi[b] && s > bs) { bs = s; best = i; }
            }
            main.push_back(best);
        }
        {
            // C4 で叩いた 0.1〜0.4 秒のエネルギーの目安: 打点の値 × 力の形 (1ms のハン窓) × 余韻 × そのモードの揺れの最大
            int best = 0;
            double bs = -1;
            for (int i = 0; i < used; ++i) {
                const double f = 261.63 * ax.freqs[size_t(i)] / ax.freqs[0], x = f * 1e-3, sg = 1.2 + 1.75e-6 * f * f;
                const double h = std::abs(x - 1) < 1e-6 ? 0.5 : std::sin(3.14159265358979 * x) / (3.14159265358979 * x * (1 - x * x));
                const double e = std::abs(ax.row0(strike, i) * h) * std::sqrt((std::exp(-0.2 * sg) - std::exp(-0.8 * sg)) / (2 * sg))
                                 * ax.row0.col(i).cwiseAbs().maxCoeff();
                if (e > bs) { bs = e; best = i; }
            }
            main.push_back(best);
        }
        // 曲げの対 (周波数の差 1% 以内) の相方も入れる: 片方だけ拾える向きでは小さくなる
        std::vector<int> wantM;
        for (int i = 0; i < used; ++i)
            for (int w : main)
                if (std::abs(ax.freqs[size_t(i)] / ax.freqs[size_t(w)] - 1.0) < 0.01) { wantM.push_back(i); break; }
        auto sOf = [&](double x) { return (x + 0.12) / 0.24 * L; };
        rodfem::fillRow(ax, g, m, 1, rodfem::pickupDir(g, m, ax, sOf(P::rodPickL), wantM));
        rodfem::fillRow(ax, g, m, 2, rodfem::pickupDir(g, m, ax, sOf(P::rodPickR), wantM));
        r.raw = std::move(ax.raw);
        for (int i = 0; i < used; ++i) r.freqs.push_back(float(ax.freqs[size_t(i)]));
        return r;
    }

private:
    Engine& engine;
    ShapeTable work;  // 軸 "rodc" だけ (作る側のスレッドだけが触る)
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
                r = compute(c, work.nSteps, work.nModes, work.nx, work.ny);
                work.addAxis("rodc", r.raw.data(), r.raw.size() * sizeof(float));
            } catch (...) {  // 固有値の計算が収束しなかった (まず起きない): 渡さずに次を待つ
                std::lock_guard<std::mutex> lk(mx);
                st.busy = haveWant;
                continue;
            }
            int a;
            while ((a = engine.freeCustomAxis(1)) < 0) {  // 余韻の長い音などで空きがなければ待つ
                std::unique_lock<std::mutex> lk(mx);
                if (cv.wait_for(lk, std::chrono::milliseconds(50), [&] { return quit; })) return;
            }
            engine.writeCustomAxis(1, a, work, "rodc");
            std::lock_guard<std::mutex> lk(mx);
            built = c;
            haveBuilt = true;
            st.busy = haveWant;
            st.ready = true;
            st.ctrl = c;
            st.freqs = r.freqs;
            st.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        }
    }
};

}  // namespace bz16
