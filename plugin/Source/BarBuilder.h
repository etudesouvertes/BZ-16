// BZ-16: 描いた Bar の削り → 有限要素法 (cpp/src/BarFem.h) → 弓の簡易な地図 → Engine に渡す。別スレッドで計算する。
// Eigen を含むので PluginProcessor.cpp だけが include する (CustomShape.h と同じ理由)。
// 計算中に新しい削りが来たら、今の計算の後に最新のものだけを計算する。音源が Bar profile: Custom を使っていなければ計算しない
// (setWanted。音を作るスレッドが毎ブロック呼ぶ)。
#pragma once
#include "../../cpp/src/BarFem.h"
#include "../../cpp/src/BowSearch.h"
#include "BarStatus.h"
#include "Engine.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

namespace bz16 {

class BarBuilder {
public:
    // tablesJson: data/tables_rod/tables.json (表の形式。棒の表と同じ段・モード・格子)
    BarBuilder(Engine& e, const std::string& tablesJson) : engine(e)
    {
        work.parseHeader(tablesJson);
        const unsigned hw = std::max(1u, std::thread::hardware_concurrency());
        nThreads = int(std::clamp(hw / 2, 1u, 8u));
        th = std::thread([this] { run(); });
    }
    ~BarBuilder()
    {
        {
            std::lock_guard<std::mutex> lk(mx);
            quit = true;
        }
        cv.notify_all();
        th.join();
    }

    // 削りを頼む (メッセージスレッド)。同じ削りを渡し済みなら何もしない
    void request(const BarCtrl& c)
    {
        {
            std::lock_guard<std::mutex> lk(mx);
            want = c;
            haveWant = true;
            tuneWant = false;
            dropTune();
        }
        cv.notify_all();
    }
    // 倍音の比 (いちばん低いモードに対する 2 番目・3 番目) に近づく削りを求め、その削りで鳴らす
    void requestTune(double r2, double r3)
    {
        {
            std::lock_guard<std::mutex> lk(mx);
            tuneR2 = r2;
            tuneR3 = r3;
            tuneWant = true;
            haveWant = false;
            dropTune();
        }
        cv.notify_all();
    }
    // 計算中・保存待ちの Tune の結果を捨てる (プロジェクトの状態を読み込む前に呼ぶ)
    void cancelTune()
    {
        std::lock_guard<std::mutex> lk(mx);
        tuneWant = false;
        dropTune();
    }
    // まだ保存していない Tune の結果があれば out に入れて true (1 つの結果につき 1 回だけ。プロセッサーが保存する)。
    // Tune の後に別の削りを頼んでいたら false (保存前の 0.2 秒に読んだプリセットを、Tune の結果で上書きしないように)
    bool takeTuned(BarCtrl& out)
    {
        std::lock_guard<std::mutex> lk(mx);
        if (!tunePending) return false;
        tunePending = false;
        out = st.tunedCtrl;
        return true;
    }
    // マレットだけで使う (プラグイン): 弓の地図を作らない
    void setMalletOnly(bool b) { malletOnly.store(b); }
    void setWanted(bool w)
    {
        if (wanted.exchange(w) != w && w) cv.notify_all();
    }
    // 頼まれた削りを渡し終えたか (オフラインの書き出しで待つのに使う)
    bool settled() const
    {
        std::lock_guard<std::mutex> lk(mx);
        return !haveWant && !tuneWant && !st.busy;
    }
    BarStatus status() const
    {
        std::lock_guard<std::mutex> lk(mx);
        return st;
    }

private:
    Engine& engine;
    ShapeTable work;  // 軸 "barc" だけ (作る側のスレッドだけが触る)
    int nThreads = 1;
    std::thread th;
    mutable std::mutex mx;
    std::condition_variable cv;
    bool quit = false;
    BarCtrl want {};
    bool haveWant = false, tuneWant = false;
    double tuneR2 = 4, tuneR3 = 10;
    bool tunePending = false;  // 保存待ちの Tune の結果がある
    unsigned tuneEpoch = 0;    // 新しい依頼のたびに増える (計算中に増えていたら Tune の結果を捨てる)
    void dropTune() { tunePending = false; ++tuneEpoch; }  // mx の中で呼ぶ
    std::atomic<bool> wanted {false};
    std::atomic<bool> malletOnly {false};
    BarStatus st;
    BarCtrl built {};
    bool haveBuilt = false;

    static bool same(const BarCtrl& a, const BarCtrl& b)
    {
        for (size_t i = 0; i < a.size(); ++i)
            if (std::abs(a[i] - b[i]) > 1e-6) return false;
        return true;
    }

    void run()
    {
        for (;;) {
            BarCtrl c {};
            bool tune = false;
            double r2 = 0, r3 = 0;
            unsigned epoch = 0;
            {
                std::unique_lock<std::mutex> lk(mx);
                cv.wait_for(lk, std::chrono::milliseconds(200), [&] { return quit || (wanted.load() && (haveWant || tuneWant)); });
                if (quit) return;
                if (!wanted.load() || !(haveWant || tuneWant)) continue;
                tune = tuneWant;
                c = want;
                r2 = tuneR2;
                r3 = tuneR3;
                epoch = tuneEpoch;
                haveWant = tuneWant = false;
                if (!tune && haveBuilt && same(c, built)) {  // 渡し済み (Tune の結果を画面が保存し直したときなど)
                    st.busy = false;
                    continue;
                }
                st.busy = true;
                st.tuning = tune;
            }
            const auto t0 = std::chrono::steady_clock::now();
            if (tune) {
                std::array<double, 2> got {};
                c = barfem::tune(r2, r3, &got);
                for (auto& x : c) x = std::round(x * 1e4) / 1e4;  // 保存するときと同じ 4 桁に (保存し直しで計算し直さない)
                std::lock_guard<std::mutex> lk(mx);
                st.tuning = false;
                // Tune の間に別の削り (ドラッグなど) や別の Tune が頼まれていたら、この結果は捨てて新しい方を計算する
                // (後から頼んだものが勝つ。以前は Tune の結果でドラッグした形を上書きしていた)
                if (epoch != tuneEpoch) {
                    st.busy = haveWant || tuneWant;
                    continue;
                }
                tunePending = true;  // プロセッサーが takeTuned で受け取って保存する (TuneSaver)
                st.tuneSerial++;
                st.tunedCtrl = c;
                st.tunedR2 = got[0];
                st.tunedR3 = got[1];
            }
            if (!build(c, t0)) return;
        }
    }

    // 削り c の表と弓の地図を作って渡す (終了を頼まれたら false)
    bool build(const BarCtrl& c, std::chrono::steady_clock::time_point t0)
    {
        std::vector<std::array<double, 3>> rs;
        const auto raw = barfem::buildAxis([&](double k) { return barfem::elemProfile(c, k, 200); }, work.nSteps, work.nModes, work.nx,
                                           work.ny, &rs);
        work.addAxis("barc", raw.data(), raw.size() * sizeof(float));
        using P = RodPositions;
        const bow::Place place {P::barBow, 0.0, P::barPickL, 0.0, P::barStrike, 0.0};
        const std::vector<double> ks {0.0, 0.25, 0.5, 0.75, 1.0};
        Engine::BowPoint bow[3][5];
        bool bowable[3] = {true, true, true};
        if (!malletOnly.load()) {
            const auto map = bow::quickMap(work, "barc", {kBowModesRod[0][0], kBowModesRod[0][1], kBowModesRod[0][2]}, place, nThreads, 0.02,
                                           nullptr, nullptr, ks);
            for (int i = 0; i < 3; ++i)
                for (int k = 0; k < 5; ++k) {
                    const auto& p = map[size_t(i)][size_t(k)];
                    bow[i][k] = {float(p.fb), float(p.vb)};
                    if (p.robust == 0) bowable[i] = false;
                }
        }
        int a;
        while ((a = engine.freeBarAxis()) < 0) {  // 弓で押さえたままの音などで空きがなければ待つ
            std::unique_lock<std::mutex> lk(mx);
            if (cv.wait_for(lk, std::chrono::milliseconds(50), [&] { return quit; })) return false;
        }
        engine.writeBarAxis(a, work, "barc", bow);
        std::lock_guard<std::mutex> lk(mx);
        built = c;
        haveBuilt = true;
        st.busy = haveWant || tuneWant;
        st.ready = true;
        st.ctrl = c;
        st.r2 = rs.back()[1];
        st.r3 = rs.back()[2];
        for (int i = 0; i < 3; ++i) st.bowable[i] = bowable[i];
        st.nSteps = work.nSteps;
        st.freqs.assign(size_t(work.nSteps) * BarStatus::kStatusModes, 0.f);
        for (int s = 0; s < work.nSteps; ++s)
            for (int m = 0; m < BarStatus::kStatusModes && m < work.nModes; ++m)
                st.freqs[size_t(s) * BarStatus::kStatusModes + size_t(m)] = raw[size_t(s) * work.nModes + size_t(m)];
        st.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        return !quit;
    }
};

}  // namespace bz16
