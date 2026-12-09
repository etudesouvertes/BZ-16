// BZ-16: 描いた形 (Custom) を別スレッドで計算し、Engine に渡す (ステップ5-3a)。JUCE に依存しない。
// 有限要素法で表を作り (約6〜9秒)、Low・Mid・High の弓の簡易な地図を作り (約1〜3秒)、Engine の空いた枠に書いて渡す。
// 計算中に新しい形が来たら、今の計算が終わってから最新の形だけを計算し直す。
#pragma once
#include "../../cpp/src/BowSearch.h"
#include "../../cpp/src/ShellFem.h"
#include "Engine.h"

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace bz16 {

class CustomBuilder {
public:
    using Heights = std::array<double, 16>;  // Hc[i][j] (i が x 方向)、-1〜1 程度

    struct Status {
        bool busy = false;          // 計算中 (待ちを含む)
        float progress = 0.f;       // 0〜1
        bool ready = false;         // 1つでも計算が終わった形がある
        bool bowable[3] = {true, true, true};  // Low・Mid・High が全部の変形量で鳴るか
        Heights heights {};         // いま鳴っている (渡した) 形
        double seconds = 0;         // 直近の計算時間
    };

    // tablesJson・flatAxis (平板を含む軸の表、dome.bin)・mesh (mesh.bin) は呼び出し側が持ち続けること
    CustomBuilder(Engine& e, const std::string& tablesJson, const void* flatAxis, size_t flatBytes, const void* mesh, size_t meshBytes,
                  int threads = 0)
        : engine(e), flatRaw(static_cast<const float*>(flatAxis)), meshData(mesh), meshSize(meshBytes)
    {
        work.parseHeader(tablesJson);
        if (flatBytes != work.axisFloats() * sizeof(float)) throw std::runtime_error("flat axis size mismatch");
        const unsigned hw = std::max(1u, std::thread::hardware_concurrency());
        nThreads = threads > 0 ? threads : int(std::clamp(hw / 2, 1u, 8u));
        worker = std::thread([this] { loop(); });
    }

    ~CustomBuilder()
    {
        {
            std::lock_guard<std::mutex> lk(mx);
            quit = true;
        }
        cv.notify_all();
        worker.join();
    }

    // 新しい形を計算させる (どのスレッドからでもよい。すぐ戻る)
    void request(const Heights& h)
    {
        {
            std::lock_guard<std::mutex> lk(mx);
            want = h;
            hasWant = true;
            st.busy = true;
        }
        cv.notify_all();
    }

    Status status() const
    {
        std::lock_guard<std::mutex> lk(mx);
        Status s = st;
        if (s.busy) {
            // 時間の割合の目安: 初回の準備 25%、有限要素法 55%、弓の地図 20% (2回目以降は準備なし)
            const float wi = firstRun ? 0.25f : 0.f, wf = (1.f - wi) * 0.73f, wm = 1.f - wi - wf;
            s.progress = std::min(1.f, wi * float(initDone.load()) / 2.f + wf * float(femDone.load()) / float(std::max(1, work.nSteps - 1))
                                           + wm * float(mapDone.load()) / float(kMapSims));
        }
        return s;
    }

    // 全部の高さがほぼ 0 なら平板
    static bool isFlat(const Heights& h)
    {
        for (double x : h)
            if (std::abs(x) > 1e-6) return false;
        return true;
    }

private:
    static constexpr int kExtra = 8;
    Engine& engine;
    ShapeTable work;  // 作る側だけが使う表 (Custom の軸を足す)
    const float* flatRaw;
    const void* meshData;
    size_t meshSize;
    int nThreads = 1;

    ShellMesh mesh;
    std::unique_ptr<ShellFem> fem;

    mutable std::mutex mx;
    std::condition_variable cv;
    Heights want {};
    bool hasWant = false, quit = false;
    Status st;
    std::atomic<int> initDone {0}, femDone {0}, mapDone {0};
    bool firstRun = true;  // mx で守る
    std::thread worker;

    void loop()
    {
        for (;;) {
            Heights h;
            {
                std::unique_lock<std::mutex> lk(mx);
                cv.wait(lk, [this] { return quit || hasWant; });
                if (quit) return;
                h = want;
                hasWant = false;
            }
            try {
                build(h);
            } catch (...) {
                // 計算に失敗したら、前の形のまま鳴らし続ける
            }
            std::lock_guard<std::mutex> lk(mx);
            if (!hasWant) st.busy = false;
        }
    }

    void build(const Heights& h)
    {
        const auto t0 = std::chrono::steady_clock::now();
        const int M = work.nModes, S = work.nSteps;
        const std::vector<int> targets(std::begin(kBowModes), std::end(kBowModes));
        const bool flat = isFlat(h);
        initDone = 0; femDone = 0; mapDone = 0;
        {
            std::lock_guard<std::mutex> lk(mx);
            firstRun = !fem && !flat;
        }
        Engine::BowPoint bow[3][5];
        bool bowable[3] = {true, true, true};
        const char* axis = "custom";
        if (flat) {
            work.addAxis(axis, flatOnly().data(), work.axisFloats() * sizeof(float));
            for (int mi = 0; mi < 3; ++mi)
                for (int k = 0; k < 5; ++k) bow[mi][k] = engine.flatBowPoint(mi);
        } else {
            if (!fem) {
                mesh.load(meshData, meshSize);
                fem = std::make_unique<ShellFem>();
                fem->init(mesh);
                ++initDone;
                fem->flatStart(M + kExtra);
                ++initDone;
            }
            const float* flatF = flatRaw;
            const float* flatV = flatRaw + size_t(2) * S * M;
            const auto blob = fem->buildAxis(h, flatF, flatV, M, kExtra, S, nThreads, &femDone);
            work.addAxis(axis, blob.data(), blob.size() * sizeof(float));
            const bow::Place place {Positions::bowX, Positions::bowY, Positions::pickupX, Positions::pickupY, Positions::strikeX, Positions::strikeY};
            const auto map = bow::quickMap(work, axis, targets, place, nThreads, 0.01, &mapDone);
            for (int mi = 0; mi < 3; ++mi) {
                bow[mi][0] = engine.flatBowPoint(mi);
                for (int k = 0; k < 4; ++k) {
                    const auto& p = map[size_t(mi)][size_t(k)];
                    bow[mi][k + 1] = {float(p.fb), float(p.vb)};
                    if (p.robust == 0) bowable[mi] = false;
                }
            }
        }
        // 空いた枠を待つ (長く押さえたままの音が古い枠を使っている間)
        int slot;
        while ((slot = engine.freeSlot()) < 0) {
            {
                std::lock_guard<std::mutex> lk(mx);
                if (quit) return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        engine.writeSlot(slot, work, axis, bow);
        engine.publish(slot);
        std::lock_guard<std::mutex> lk(mx);
        st.ready = true;
        st.heights = h;
        for (int i = 0; i < 3; ++i) st.bowable[i] = bowable[i];
        st.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    }

    // 弓の地図の計算回数の目安 (実際は 238〜348 回)
    static constexpr int kMapSims = 300;

    // 平板だけの軸 (全段に平板の段 0 を写す)
    std::vector<float> flatOnly() const
    {
        const int M = work.nModes, S = work.nSteps;
        const size_t G = work.axisFloats() / (size_t(S) * M) - 2;
        std::vector<float> out(work.axisFloats());
        for (int s = 0; s < S; ++s) {
            for (int m = 0; m < M; ++m) {
                out[size_t(s) * M + m] = flatRaw[size_t(m)];
                out[size_t(S) * M + size_t(s) * M + m] = flatRaw[size_t(S) * M + size_t(m)];
            }
            std::copy(flatRaw + size_t(2) * S * M, flatRaw + size_t(2) * S * M + G * M, out.begin() + std::ptrdiff_t(size_t(2) * S * M + size_t(s) * G * M));
        }
        return out;
    }
};

}  // namespace bz16
