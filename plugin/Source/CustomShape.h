// BZ-16: 描いた形 (Custom) を別スレッドで計算し、Engine に渡す (ステップ5-3a、輪郭は5-4b)。JUCE に依存しない。
// 輪郭が今のもの (角の丸い正方形) なら、埋め込んだメッシュと Python の平板の表を使う。
// 輪郭を変えたら、メッシュを作り (OutlineMesh)、平板を解き、音程の倍率・打点と収音点の位置もその輪郭で求める。
// 高さの表を有限要素法で作り、Engine の空いた枠に書いて渡す。
// 計算中に新しい形が来たら、今の計算が終わってから最新の形だけを計算し直す。
// 縁 (Edge) を切り替えたら、最後に頼まれた形をその縁で計算し直す (縁を固定した板は表と収音点の位置が別)。
// ドラムヘッド (Surface: Drumhead) で輪郭を変えているときは、高さの代わりにその輪郭の張力の軸を計算する (縁は固定)。
// 輪郭が今のもののドラムヘッドは埋め込んだ表で鳴るので計算しない。Custom と Drumhead を切り替えたら計算し直す。
#pragma once
#include "../../cpp/src/OutlineMesh.h"
#include "../../cpp/src/ShellFem.h"
#include "CustomStatus.h"
#include "Engine.h"

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace bz16 {

class CustomBuilder {
public:
    using Heights = CustomHeights;
    using Outline = CustomOutline;
    using Status = CustomStatus;

    // tablesJson・flatAxis (平板を含む軸の表、dome.bin)・mesh (mesh.bin) は呼び出し側が持ち続けること
    CustomBuilder(Engine& e, const std::string& tablesJson, const void* flatAxis, size_t flatBytes, const void* mesh, size_t meshBytes,
                  int threads = 0)
        : engine(e), json(tablesJson), flatRaw(static_cast<const float*>(flatAxis)), meshData(mesh), meshSize(meshBytes)
    {
        work.parseHeader(json);
        if (flatBytes != work.axisFloats() * sizeof(float)) throw std::runtime_error("flat axis size mismatch");
        const unsigned hw = std::max(1u, std::thread::hardware_concurrency());
        nThreads = threads > 0 ? threads : int(std::clamp(hw / 2, 1u, 8u));
        worker = std::thread([this] { loop(); });
    }

    // 縁を固定した板の表 (tables.json と dome.bin。呼び出し側が持ち続けること)。request より前に1回呼ぶ
    void setClampedData(const std::string& tablesJson, const void* flatAxis, size_t flatBytes)
    {
        ShapeTable t;
        t.parseHeader(tablesJson);
        if (flatBytes != t.axisFloats() * sizeof(float)) throw std::runtime_error("clamped flat axis size mismatch");
        std::lock_guard<std::mutex> lk(mx);
        jsonC = tablesJson;
        flatRawC = static_cast<const float*>(flatAxis);
    }

    // 縁を固定した板にするか。音を作るスレッドから毎ブロック呼んでよい (ロックなし)。変わったら、作る側が今の形を計算し直す
    void setClamped(bool b)
    {
        if (b && !flatRawC) return;  // 表がない (試験用)
        // 計算中の形は最後まで計算し、その後に計算し直す (ここで仕上げを止めると、止めた形を誰も計算し直さないことがある)
        wantClamped.store(b);
    }

    // ドラムヘッドにするか (Surface が Drumhead のとき true)。音を作るスレッドから毎ブロック呼んでよい (ロックなし)
    void setDrum(bool b)
    {
        if (b && !flatRawC) return;  // 縁を固定した板の表がない (試験用)
        wantDrum.store(b);
    }

    ~CustomBuilder()
    {
        {
            std::lock_guard<std::mutex> lk(mx);
            quit = true;
            newer = true;     // 次の段へ進まない
            stopping = true;  // 解いている途中の段もやめる (以前は計算の終わりまで、DAW を最大 30 秒ほど止めていた)
        }
        cv.notify_all();
        worker.join();
    }

    // 新しい形を計算させる (どのスレッドからでもよい。すぐ戻る)
    void request(const Heights& h, const Outline& o = standardOutline())
    {
        {
            std::lock_guard<std::mutex> lk(mx);
            want = h;
            wantOutline = o;
            hasWant = true;
            st.busy = true;
            newer = true;  // 計算中の形の仕上げ (全段の計算) はやめて、新しい形に移る (loop が取り出すときに戻す。順序のため mx の中で)
        }
        cv.notify_all();
    }

    Status status() const
    {
        std::lock_guard<std::mutex> lk(mx);
        Status s = st;
        if (s.busy) {
            // 時間の割合の目安: 輪郭の準備 (メッシュ・平板・出発ブロック) 30%、有限要素法 70%
            const float wi = baseRun ? 0.3f : 0.f;
            s.progress = std::min(1.f, wi * float(initDone.load()) / 2.f + (1.f - wi) * float(femDone.load()) / float(std::max(1, work.nSteps - 1)));
        }
        return s;
    }

    // 頼まれた形を仕上げまで渡し終えたか (今の縁・ドラムヘッドで)。オフラインの書き出しで待つのに使う
    bool settled() const
    {
        std::lock_guard<std::mutex> lk(mx);
        return !hasWant && !st.busy && wantClamped == builtClamped && wantDrum == builtDrum;
    }

    static bool isFlat(const Heights& h) { return isFlatHeights(h); }

private:
    static constexpr int kExtra = 8;
    static constexpr double kC4 = 261.63;
    Engine& engine;
    std::string json;
    ShapeTable work;  // 作る側だけが使う表 (Custom の軸を足す。輪郭を変えたら格子の大きさも変える)
    const float* flatRaw;
    std::string jsonC;                 // 縁を固定した板の表の見出し
    const float* flatRawC = nullptr;   // 縁を固定した板の平板の表 (dome.bin)
    const void* meshData;
    size_t meshSize;
    int nThreads = 1;

    // 輪郭ごとの準備
    struct Base {
        bool valid = false, standard = true, clamped = false;
        int modes = 0;                     // モード数 (ドラムヘッドは 80、板は 40)
        Outline outline {};
        ShellMesh mesh;
        std::unique_ptr<ShellFem> fem;     // 今の輪郭では、高さが平らでない形が来たときに作る
        std::vector<float> flatAxis;       // 全段に平板を写した軸 (表と同じ並び)
        int nx = 0, ny = 0;
        double x0 = 0, y0 = 0, flatF0 = 0;
        Engine::Spots spots;
        std::vector<Vec2> poly;            // 輪郭 (今の輪郭なら空)
        std::vector<double> cands;         // 位置を内側へ寄せる候補 (outline::mapCandidates)
    } base;

    mutable std::mutex mx;
    std::condition_variable cv;
    Heights want {};
    Outline wantOutline = standardOutline();
    bool hasWant = false, quit = false;
    Status st;
    std::atomic<int> initDone {0}, femDone {0};
    std::atomic<bool> newer {false};  // 計算中に新しい形が頼まれた
    std::atomic<bool> stopping {false};  // 終了を頼まれた (ShellFem が計算の途中でも見る)
    std::atomic<bool> wantClamped {false}; // 縁を固定した板にする (音を作るスレッドが書く)
    std::atomic<bool> builtClamped {false};         // いま鳴っている (計算を始めた) 形の縁 (作る側だけが書く。最初の枠は自由端の平板)
    std::atomic<bool> wantDrum {false};    // ドラムヘッドにする (音を作るスレッドが書く)
    std::atomic<bool> builtDrum {false};            // 計算を始めた形がドラムヘッドか (作る側だけが使う)
    // 最後に全段を渡した形 (同じものを頼まれたら計算しない。作る側だけが使う)
    bool pubValid = false, pubClamped = false, pubDrum = false;
    Heights pubH {};
    Outline pubO = standardOutline();
    Heights lastH {};                  // 最後に頼まれた形 (縁を切り替えたときに計算し直す。作る側だけが使う)
    Outline lastO = standardOutline();
    bool previewDone = false;         // この形の試し鳴らしを渡した (作る側だけが使う)
    bool baseRun = false;  // mx で守る
    std::thread worker;

    void loop()
    {
        for (;;) {
            Heights h;
            Outline o;
            {
                std::unique_lock<std::mutex> lk(mx);
                // 縁とドラムヘッドはロックなしで変わるので、0.1 秒ごとにも見る
                auto edgeChanged = [this] { return wantClamped.load() != builtClamped || wantDrum.load() != builtDrum; };
                while (!cv.wait_for(lk, std::chrono::milliseconds(100),
                                    [&] { return quit || hasWant || edgeChanged(); })) {}
                if (quit) return;
                if (hasWant) {
                    h = want;
                    o = wantOutline;
                    hasWant = false;
                } else {  // 縁 (または Custom と Drumhead) が変わった: 最後の形をその縁で計算し直す
                    h = lastH;
                    o = lastO;
                    st.busy = true;
                }
                lastH = h;
                lastO = o;
                newer = false;
            }
            bool ok = true;
            try {
                build(h, o);
            } catch (...) {
                // 計算に失敗したら (自己交差する輪郭・解けないなど)、前の形のまま鳴らし続け、画面で知らせる
                base.valid = false;
                pubValid = false;  // 元の形に戻したときは計算し直す
                ok = false;
            }
            std::lock_guard<std::mutex> lk(mx);
            st.failed = !ok;  // 計算の要らない形 (標準の輪郭のドラムなど) に戻したときも知らせを消す
            if (!hasWant) st.busy = false;
        }
    }

    static outline::Anchors anchorsOf(const Outline& o)
    {
        outline::Anchors a;
        for (int i = 0; i < outline::kAnchors; ++i) a[size_t(i)] = {o[size_t(2 * i)], o[size_t(2 * i + 1)]};
        return a;
    }

    void setTableHeader()
    {
        work.parseHeader(base.clamped ? jsonC : json);
        if (!base.standard) {
            work.nx = base.nx; work.ny = base.ny;
            work.x0 = base.x0; work.y0 = base.y0;
            work.dx = outline::kSpacing;
            work.flatF0 = base.flatF0;
            work.scale = kC4 / base.flatF0;
        }
    }

    const float* flatOf(bool clamped) const { return clamped ? flatRawC : flatRaw; }

    // 輪郭の準備 (輪郭と縁が前と同じなら何もしない)
    // drum: ドラムヘッド用 (モード数が違うので、同じ輪郭の板の準備とは別に作り直す)
    void prepareBase(const Outline& o, bool clamped, bool needFem, bool drum)
    {
        const int M = drum ? ShellFem::kDrumModes : work.nModes, S = work.nSteps, X = drum ? ShellFem::kDrumExtra : kExtra;
        if (!(base.valid && base.outline == o && base.clamped == clamped && base.modes == M)) {
            base = Base {};
            base.modes = M;
            base.outline = o;
            base.clamped = clamped;
            base.standard = isStandardOutline(o);
            const auto def = Engine::Spots::defaults(clamped);
            if (base.standard) {
                base.mesh.load(meshData, meshSize);
                base.spots = def;
                setTableHeader();
                base.flatAxis.assign(flatOf(clamped), flatOf(clamped) + work.axisFloats());
                // 全段に平板を写す (段 0 以外は使わないが、高さが平らな形の軸としても使う)
                replicateStep0(base.flatAxis, M, S);
            } else {
                const auto stdPoly = outline::polygon(outline::standard());
                const auto poly = outline::polygon(anchorsOf(o));
                base.mesh = outline::makeMesh(poly);
                base.fem = std::make_unique<ShellFem>();
                base.fem->stop = &stopping;
                base.fem->init(base.mesh, clamped);
                ++initDone;
                const auto fr = drum ? base.fem->drumFlat(M + X) : base.fem->flatModes(M + X);  // 出発ブロックも同時にできる
                ++initDone;
                outline::gridDims(base.mesh.bbox, base.nx, base.ny);
                base.x0 = base.mesh.bbox[0] - outline::kSpacing;
                base.y0 = base.mesh.bbox[1] - outline::kSpacing;
                base.flatF0 = fr.freqs[0];
                const int G = base.mesh.ng, ME = M + X;
                base.flatAxis.assign((size_t(2) + size_t(G)) * S * M, 0.f);
                for (int m = 0; m < M; ++m) {
                    const double f = fr.freqs[size_t(m)];
                    base.flatAxis[size_t(m)] = float(f);
                    base.flatAxis[size_t(S) * M + m] = float(1.2 + 1.75e-6 * f * f);
                    for (int g = 0; g < G; ++g) base.flatAxis[size_t(2) * S * M + size_t(g) * M + m] = float(fr.values[size_t(g) * ME + m]);
                }
                replicateStep0(base.flatAxis, M, S);
                // 収音点・打点を輪郭に合わせて動かす
                auto mp = [&](double x, double y, double& ox, double& oy) {
                    const auto q = outline::mapPoint(stdPoly, poly, {x, y}, base.mesh.norm);
                    ox = q.x; oy = q.y;
                };
                auto& sp = base.spots;
                mp(def.pickupX, def.pickupY, sp.pickupX, sp.pickupY);
                mp(def.strikeX, def.strikeY, sp.strikeX, sp.strikeY);
                mp(def.pickupRX, def.pickupRY, sp.pickupRX, sp.pickupRY);
                base.poly = poly;
                base.cands = outline::mapCandidates(poly, base.mesh.norm);
                setTableHeader();
            }
            base.valid = true;
        }
        if (needFem && !base.fem) {
            base.fem = std::make_unique<ShellFem>();
            base.fem->stop = &stopping;
            base.fem->init(base.mesh, clamped);
            ++initDone;
            base.fem->flatStart(M + X);
            ++initDone;
        }
        setTableHeader();
    }

    static void replicateStep0(std::vector<float>& ax, int M, int S)
    {
        const size_t SM = size_t(S) * M, G = ax.size() / SM - 2;
        for (int s = 1; s < S; ++s) {
            for (int m = 0; m < M; ++m) {
                ax[size_t(s) * M + m] = ax[size_t(m)];
                ax[SM + size_t(s) * M + m] = ax[SM + size_t(m)];
            }
            std::copy(ax.begin() + std::ptrdiff_t(2 * SM), ax.begin() + std::ptrdiff_t(2 * SM + G * M),
                      ax.begin() + std::ptrdiff_t(2 * SM + size_t(s) * G * M));
        }
    }

    void build(const Heights& h, const Outline& o)
    {
        const auto t0 = std::chrono::steady_clock::now();
        const int S = work.nSteps;
        const bool drum = wantDrum.load();
        const int M = drum ? ShellFem::kDrumModes : work.nModes, X = drum ? ShellFem::kDrumExtra : kExtra;
        builtDrum = drum;
        builtClamped = wantClamped.load();
        const bool clamped = builtClamped || drum;  // ドラムヘッドは縁を固定
        // ドラムヘッドで輪郭が今のもの: 埋め込んだ表で鳴るので計算しない
        if (drum && isStandardOutline(o)) return;
        // 最後に全段を渡した形と同じなら計算しない (Custom と Drumhead を行き来したときなど)。ドラムヘッドは高さを使わない
        if (pubValid && pubDrum == drum && pubClamped == clamped && pubO == o && (drum || pubH == h)) return;
        const bool flat = !drum && isFlat(h);
        initDone = 0; femDone = 0;
        previewDone = false;
        const bool sameBase = base.valid && base.outline == o && base.clamped == clamped && base.modes == M;
        const bool standard = isStandardOutline(o);
        {
            std::lock_guard<std::mutex> lk(mx);
            baseRun = !sameBase ? !standard || !flat : (!flat && !base.fem);
        }
        prepareBase(o, clamped, !flat, drum);

        const char* axis = "custom";
        if (flat) {
            work.addAxis(axis, base.flatAxis.data(), base.flatAxis.size() * sizeof(float));
            publishShape(h, o, false, t0);
            return;
        }
        const float* flatF = base.flatAxis.data();
        const float* flatV = base.flatAxis.data() + size_t(2) * S * M;
        std::vector<ShellFem::Modes> keep;
        // 高さの軸、またはドラムヘッドなら張力の軸 (段ごとに最低モードを平板にそろえる。張力では音程を変えない)
        float lowest = 1e30f;
        for (int m = 0; m < M; ++m) lowest = std::min(lowest, flatF[m]);
        auto solve = [&](const std::vector<int>& steps) {
            if (!drum) return base.fem->buildAxis(h, flatF, flatV, M, X, S, nThreads, &femDone, nullptr, steps, &keep, &newer);
            auto blob = base.fem->buildTensionAxis([S](double k) { return ShellFem::drumTension(k, S); }, flatF, flatV, M, X, S,
                                                   nThreads, nullptr, &femDone, steps, &keep, &newer);
            if (!blob.empty()) ShellFem::normalizeDrumAxis(blob, M, S, lowest);
            return blob;
        };
        // 1) 試し鳴らし: k=0.5 と 1 だけを解き、間は補間する
        {
            const auto blob = solve({S / 2, S - 1});
            if (blob.empty()) return;
            work.addAxis(axis, blob.data(), blob.size() * sizeof(float));
            if (!publishShape(h, o, true, t0)) return;
        }
        if (newer) return;  // 新しい形が来ていたら、仕上げはしない
        // 2) 仕上げ: 残りの段を解き、全段で追跡し直す (k=0.5・1 は解き直さない)
        {
            const auto blob = solve({});
            if (blob.empty()) return;
            work.addAxis(axis, blob.data(), blob.size() * sizeof(float));
        }
        publishShape(h, o, false, t0);
    }

    // work の "custom" 軸を空いた枠に書いて音源に渡し、状態を更新する (終了を頼まれたら false)
    bool publishShape(const Heights& h, const Outline& o, bool preview, std::chrono::steady_clock::time_point t0)
    {
        if (stopping) return false;
        // 空いた枠を待つ (長く押さえたままの音が古い枠を使っている間)
        int slot;
        while ((slot = engine.freeSlot()) < 0) {
            {
                std::lock_guard<std::mutex> lk(mx);
                if (quit) return false;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        engine.writeSlot(slot, work, "custom", base.spots, base.standard ? nullptr : &base.poly,
                         base.standard ? nullptr : &base.cands, base.clamped, builtDrum);
        engine.publish(slot);
        // 全段を渡した形を覚える (試し鳴らしは途中なので覚えない)
        pubValid = !preview;
        pubH = h; pubO = o; pubClamped = base.clamped; pubDrum = builtDrum;
        const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::lock_guard<std::mutex> lk(mx);
        st.ready = true;
        st.failed = false;
        st.heights = h;
        st.outline = o;
        st.preview = preview;
        st.clamped = base.clamped;
        st.drum = builtDrum;
        if (preview) {
            st.previewSeconds = sec;
            previewDone = true;
        } else {
            st.seconds = sec;
            if (!previewDone) st.previewSeconds = 0;
        }
        return true;
    }
};

}  // namespace bz16
