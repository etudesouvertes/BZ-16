// 縁を固定した板 (Edge = Clamped、2026-12-11) の確認。
//   edgecheck <data> gain   : 音量合わせ。平板・C4・強さ 0.6 で、自由端と縁を固定した板の RMS (左・右) を比べる。
//                             マレットは打鍵から 0.3 秒、弓・フィードバックは 1.2〜1.7 秒 (持続部)
//   edgecheck <data> [step] : 縁を固定した板の 4 曲面 × Shape 0・0.5・1 × マレット 3 種・弓・フィードバック × ノート。
//                             ピーク・RMS・音程 (マレットはいちばん低い山、弓・フィードバックはいちばん強い山の、鍵盤からのセント)・
//                             持続しなかった知らせ (WARN)・NaN
//   edgecheck <data> full   : 同じものを MIDI の全域 (ノート 0〜127) で、Shape 0・1
//   edgecheck <data> custom : 描いた形を縁を固定した板として計算させ (今の輪郭・円)、同じように鳴らす。
//                             途中で Edge を Free に戻して、計算し直されることも確かめる
//   edgecheck <data> drumcustom : 描いた輪郭 (円) のドラムヘッド。山の比を円形の膜と比べ、Custom との行き来も確かめる
//   edgecheck <data> drum   : ドラムヘッド (Surface = Drumhead)。縁を固定した平板との RMS の差 (Shape 0・0.5・1、C4・強さ 0.6、
//                             全励振) と、Shape 0・0.5・1 × 励振 × ノート 36〜96 (12 ごと) の音程・知らせ・NaN
//   edgecheck <data> bend   : Tension bend (ドラムヘッドのマレット)。打鍵後の時刻ごとのいちばん低い山の音程 (セント) を、
//                             Tension bend 2・7、強さ 0.2・0.6・1、マレット 5 種、ノート 36〜84 で
//   edgecheck <data> plastic: 材質 Plastic。曲面 × 励振 × ノート 48・60・72 で、マレットは 40dB 下がるまでの時間、
//                             弓・フィードバックは持続 (知らせ)・音程。NaN
//   edgecheck <data> air    : Air (ドラムヘッドのまわりの空気)。Shape 0・0.5・1 × Air 0.5・1 × 励振 × ノート 36〜96 の音程
//                             (マレットはいちばん低い山、弓・フィードバックはいちばん強い山)・持続しなかった知らせ・NaN。
//                             Air 0 との違い (C4 Classic の 40dB 下がるまでの時間)
//   edgecheck <data> kettle : Kettle (閉じた胴の中の空気)。air と同じ試験を Air 0 で Kettle 0.5・1、Air 1 で Kettle 1
//   edgecheck <data> shell  : Shell (胴の鳴り) の大きさ (膜に対する dB)・ピーク・NaN。Shell tune −12・0・12 × Shape 0・0.5・1
//   edgecheck <data> snare  : 響き線。Snare 1 と 0 の高い帯域・全体の RMS の差を、強さ・励振・Shape・音域ごとに。NaN・ピーク
//   edgecheck <data> bench  : ドラムヘッドの負荷 (Air・Kettle・Shell・Snare それぞれと全部、マレット 16 音・弓・フィードバック 16 音)
//   edgecheck <data> rodcustom : 描いた Rod (Rod shape: Custom)。初期値 5 つを RodBuilder で計算して渡し、選んだモード・時間、
//                             決まった形 (Straight〜Helix) との音量の差 (C4・強さ 0.6、L と R−L)、励振 × ノート 36〜96 の音程・知らせ・NaN、
//                             弓で鳴らしたままの差し替え
//   edgecheck <data> barcustom : 描いた Bar (Bar profile: Custom)。初期値・マリンバ (1:4:10)・シロフォン (1:3:6)・深い削り (1:2:4) を
//                             BarBuilder で計算して渡し、Morph 0・0.5・1 × 励振 × ノート 36〜96 の音程・知らせ・NaN と、
//                             標準の Bar との音量の差 (C4・強さ 0.6)。弓で鳴らしたまま削りを差し替えても跳び・NaN がないか
//   edgecheck <data> mute   : Release mute。離鍵後に 40dB 下がるまでの時間 (秒) を、曲面・励振・Mute ごとに
#include "../../plugin/Source/CustomShape.h"
#include "../../plugin/Source/BarBuilder.h"
#include "../../plugin/Source/RodBuilder.h"
#include "../../plugin/Source/Effects.h"

#include <chrono>
#include <xmmintrin.h>
#include <cmath>
#include <complex>
#include <cstdio>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

using namespace bz16;

static std::vector<char> readAll(const std::string& path)
{
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("cannot open " + path);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

static void fft(std::vector<std::complex<double>>& a)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const double ang = -2 * 3.141592653589793 / double(len);
        const std::complex<double> wl(std::cos(ang), std::sin(ang));
        for (size_t i = 0; i < n; i += len) {
            std::complex<double> w(1);
            for (size_t k = 0; k < len / 2; ++k) {
                const auto u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}

// lowest = true: 最大の山から -40dB 以内でいちばん低い山。false: いちばん強い山 (Hz)。start から 2^15 サンプル、ハン窓、放物線補間
static double peakHz(const std::vector<float>& x, size_t start, int sr, bool lowest)
{
    const size_t N = 1 << 15;
    std::vector<std::complex<double>> a(N);
    for (size_t i = 0; i < N; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2 * 3.141592653589793 * double(i) / double(N - 1));
        a[i] = start + i < x.size() ? x[start + i] * w : 0.0;
    }
    fft(a);
    std::vector<double> m(N / 2);
    for (size_t k = 0; k < N / 2; ++k) m[k] = std::abs(a[k]);
    size_t best = 2;
    for (size_t k = 2; k < N / 2 - 1; ++k)
        if (m[k] > m[best]) best = k;
    if (lowest) {
        const double th = m[best] * 0.01;
        const size_t k0 = size_t(20.0 * N / sr) + 1;
        for (size_t k = std::max<size_t>(k0, 2); k < best; ++k)
            if (m[k] > th && m[k] >= m[k - 1] && m[k] >= m[k + 1]) { best = k; break; }
    }
    const double l = std::log(m[best - 1] + 1e-30), c = std::log(m[best] + 1e-30), r = std::log(m[best + 1] + 1e-30);
    const double d = 0.5 * (l - r) / (l - 2 * c + r);
    return (double(best) + d) * sr / double(N);
}

constexpr int SR = 48000, BLOCK = 128;

struct Take { std::vector<float> l, r; int nan = 0; double peak = 0; bool warned = false; };

// 0.1 秒に打鍵、hold 秒押さえて離し、全体で dur 秒
static Take play(Engine& eng, const Engine::Params& p, int note, float vel, double hold = 2.0, double dur = 3.1)
{
    eng.setParams(p);  // prepare より先に (prepare が変形量を今の Shape から始める)
    eng.prepare(SR);
    const int warn0 = eng.sustainWarning().count;
    const int n = int(dur * SR);
    Take t;
    t.l.resize(size_t(n));
    t.r.resize(size_t(n));
    for (int i = 0; i < n; i += BLOCK) {
        if (i == int(0.1 * SR) / BLOCK * BLOCK) eng.noteOn(note, vel);
        if (i == int((0.1 + hold) * SR) / BLOCK * BLOCK) eng.noteOff(note);
        eng.render(t.l.data() + i, t.r.data() + i, std::min(BLOCK, n - i));
    }
    for (int i = 0; i < n; ++i)
        for (float* s : {&t.l[size_t(i)], &t.r[size_t(i)]}) {
            if (!std::isfinite(*s)) { ++t.nan; *s = 0; }
            t.peak = std::max(t.peak, double(std::abs(*s)));
        }
    t.warned = eng.sustainWarning().count != warn0;
    return t;
}

// 短い窓 (len サンプル、ハン窓、2^15 に 0 を足す) で、最大の山から -25dB 以内のいちばん低い山 (Hz)
static double lowPeakShort(const std::vector<float>& x, size_t start, size_t len, int sr)
{
    const size_t N = 1 << 15;
    std::vector<std::complex<double>> a(N);
    for (size_t i = 0; i < len && start + i < x.size(); ++i)
        a[i] = x[start + i] * (0.5 - 0.5 * std::cos(2 * 3.141592653589793 * double(i) / double(len - 1)));
    fft(a);
    std::vector<double> m(N / 2);
    for (size_t k = 0; k < N / 2; ++k) m[k] = std::abs(a[k]);
    size_t best = 2;
    for (size_t k = 2; k < N / 2 - 1; ++k)
        if (m[k] > m[best]) best = k;
    const double th = m[best] * 0.056;  // -25dB (ハン窓の側帯 -31dB を山と取り違えないように)
    for (size_t k = std::max<size_t>(size_t(20.0 * N / sr) + 1, 2); k < best; ++k)
        if (m[k] > th && m[k] >= m[k - 1] && m[k] >= m[k + 1]) { best = k; break; }
    const double l = std::log(m[best - 1] + 1e-30), c = std::log(m[best] + 1e-30), r = std::log(m[best + 1] + 1e-30);
    return (double(best) + 0.5 * (l - r) / (l - 2 * c + r)) * sr / double(N);
}

static double rmsDb(const std::vector<float>& x, double a, double b)
{
    double e = 0;
    const size_t i0 = size_t(a * SR), i1 = size_t(b * SR);
    for (size_t i = i0; i < i1; ++i) e += double(x[i]) * x[i];
    return 10 * std::log10(e / double(i1 - i0) + 1e-20);
}

struct Case { const char* name; int exciter, mode, mallet; };
static const Case kCases[] = {{"Classic", 0, 0, 0}, {"Felt", 0, 0, 1}, {"Metal", 0, 0, 4},
                              {"Bow Low", 1, 0, 0}, {"Bow Mid", 1, 1, 0}, {"Bow High", 1, 2, 0},
                              {"FB Low", 2, 0, 0}, {"FB Mid", 2, 1, 0}, {"FB High", 2, 2, 0}};

// 1 行: ピーク・RMS・音程
static int report(const Take& t, const Case& c, int note)
{
    const bool mallet = c.exciter == 0;
    const double a = mallet ? 0.12 : 1.2;
    const double keyHz = 261.6255653 * std::pow(2.0, (note - 60) / 12.0);
    const double f = peakHz(t.l, size_t(a * SR), SR, mallet);
    const double cents = 1200 * std::log2(f / keyHz);
    std::printf("  %-8s %3d: peak %6.1f  rms %6.1f  %+7.0f c (%.1f Hz)%s%s%s\n", c.name, note, 20 * std::log10(t.peak + 1e-20),
                rmsDb(t.l, a, a + 0.5), cents, f, t.nan ? "  NaN!" : "", t.peak > 1.0 ? "  CLIP" : "", t.warned ? "  WARN" : "");
    return (t.nan ? 1 : 0) + (std::abs(cents) > 20 ? 1 : 0);
}

int main(int argc, char** argv)
{
    const std::string dir = argc > 1 ? argv[1] : "../data";
    const std::string mode = argc > 2 ? argv[2] : "";
    ShapeTable tab, tabC;
    tab.load(dir + "/tables", {"dome", "saddle", "gutter", "free"});
    tabC.load(dir + "/tables_clamped", {"dome", "saddle", "gutter", "free", "drum"});
    Engine eng;
    eng.init(tab, &tabC);
    const auto map = readAll(dir + "/bowmap/bowmap.txt");
    eng.loadBowMap(std::string(map.begin(), map.end()));
    const auto mapC = readAll(dir + "/bowmap/bowmap_clamped.txt");
    eng.loadBowMap(std::string(mapC.begin(), mapC.end()), true);
    const auto mapD = readAll(dir + "/bowmap/bowmap_drum.txt");
    eng.loadBowMap(std::string(mapD.begin(), mapD.end()), true);
    {
        const auto airD = readAll(dir + "/tables_clamped/drum_air.bin");
        eng.setDrumAir(reinterpret_cast<const float*>(airD.data()), airD.size() / sizeof(float));
    }
    ShapeTable tabR;  // 棒 (data/tables_rod)
    tabR.load(dir + "/tables_rod", {"bar", "straight", "fork", "triangle", "helix", "wire"});
    eng.setRodTable(tabR);
    {
        const auto mapR = readAll(dir + "/bowmap/bowmap_rod.txt");
        eng.loadRodBowMap(std::string(mapR.begin(), mapR.end()));
    }

    if (mode == "rodgain" || mode == "rod") {  // 棒: 平板 (自由端) との音量の差 (C4・強さ 0.6)、全形 × 励振 × 音域の音程・NaN・持続
        const Case all[] = {{"Classic", 0, 0, 0}, {"Felt", 0, 0, 1}, {"Rubber", 0, 0, 2}, {"Wood", 0, 0, 3}, {"Metal", 0, 0, 4},
                            {"Bow Low", 1, 0, 0}, {"Bow Mid", 1, 1, 0}, {"Bow High", 1, 2, 0},
                            {"FB Low", 2, 0, 0}, {"FB Mid", 2, 1, 0}, {"FB High", 2, 2, 0}};
        struct Body { const char* name; int surface, shape; float k; };
        const Body bodies[] = {{"Bar 0", kBarSurface, 0, 0.f}, {"Bar 0.5", kBarSurface, 0, 0.5f}, {"Bar 1", kBarSurface, 0, 1.f},
                               {"Straight", kRodSurface, 0, 0.f}, {"Fork", kRodSurface, 1, 0.f}, {"Triangle", kRodSurface, 2, 0.f},
                               {"Helix", kRodSurface, 3, 0.f}, {"Wire", kRodSurface, 4, 0.f}};
        auto params = [](const Body& b, const Case& c) {
            Engine::Params p;
            p.surface = b.surface;
            p.rodShape = b.shape;
            p.shape = b.k;
            p.exciter = c.exciter;
            p.bowMode = c.mode;
            p.mallet = c.mallet;
            return p;
        };
        std::printf("rod - flat plate (dB, L, C4 0.6) and R-L\n%-9s", "");
        for (const auto& b : bodies) std::printf(" %9s", b.name);
        std::printf("\n");
        for (const auto& c : all) {
            Engine::Params p0;
            p0.exciter = c.exciter; p0.bowMode = c.mode; p0.mallet = c.mallet;
            const auto t0 = play(eng, p0, 60, 0.6f);
            const double a = c.exciter == 0 ? 0.1 : 1.2, b = c.exciter == 0 ? 0.4 : 1.7;
            const double ref = rmsDb(t0.l, a, b);
            std::printf("%-9s", c.name);
            for (const auto& bd : bodies) {
                const auto t = play(eng, params(bd, c), 60, 0.6f);
                const double L = rmsDb(t.l, a, b);
                std::printf("  %+4.1f/%+4.1f", L - ref, rmsDb(t.r, a, b) - L);
            }
            std::printf("\n");
        }
        if (mode == "rodgain") return 0;
        int bad = 0, warns = 0;
        for (const auto& bd : bodies) {
            std::printf("== %s\n", bd.name);
            for (const auto& c : all)
                for (int note = 36; note <= 96; note += 12) {
                    const auto tk = play(eng, params(bd, c), note, 0.6f);
                    bad += report(tk, c, note);
                    warns += tk.warned;
                }
        }
        std::printf("音程のずれ・NaN %d、持続しなかった知らせ %d\n", bad, warns);
        return 0;
    }

    if (mode == "rodcustom") {
        const auto js = readAll(dir + "/tables_rod/tables.json");
        RodBuilder rb(eng, std::string(js.begin(), js.end()));
        rb.setWanted(true);
        auto waitBuilt = [&](const RodCtrl& c) {
            std::vector<float> l(BLOCK), r(BLOCK);
            for (int i = 0; i < 6000; ++i) {
                const auto st = rb.status();
                if (st.ready && !st.busy && st.ctrl == c) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
            eng.render(l.data(), r.data(), BLOCK);
        };
        Engine::Params pr;
        pr.surface = kRodSurface;
        pr.rodShape = kNumRodShapes;  // Custom
        eng.setParams(pr);
        const Case all[] = {{"Classic", 0, 0, 0}, {"Felt", 0, 0, 1}, {"Metal", 0, 0, 4},
                            {"Bow Low", 1, 0, 0}, {"Bow Mid", 1, 1, 0}, {"Bow High", 1, 2, 0},
                            {"FB Low", 2, 0, 0}, {"FB Mid", 2, 1, 0}, {"FB High", 2, 2, 0}};
        int bad = 0, warns = 0;
        for (int pi = 0; pi < rodcurve::kNumRodPresets; ++pi) {
            const auto pre = rodcurve::Preset(pi);
            const RodCtrl c = rodcurve::preset(pre);
            const auto t0 = std::chrono::steady_clock::now();
            rb.request(c);
            waitBuilt(c);
            const auto st = rb.status();
            std::printf("== %s: modes %d/%d/%d (ratio %.3f/%.3f/%.3f)  bowable %d%d%d  %.2f s (build %.2f s)\n", rodcurve::presetName(pre),
                        st.targets[0], st.targets[1], st.targets[2], st.freqs[size_t(st.targets[0])] / st.freqs[0],
                        st.freqs[size_t(st.targets[1])] / st.freqs[0], st.freqs[size_t(st.targets[2])] / st.freqs[0], st.bowable[0],
                        st.bowable[1], st.bowable[2], std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(), st.seconds);
            // 決まった形との音量の差 (Free は Straight と比べる)
            std::printf("  level vs fixed %s (C4, L / R-L of each):", pi < 4 ? rodcurve::presetName(pre) : "Straight");
            for (const auto& cs : all) {
                Engine::Params p = pr;
                p.exciter = cs.exciter; p.bowMode = cs.mode; p.mallet = cs.mallet;
                const double a = cs.exciter == 0 ? 0.1 : 1.2, b = cs.exciter == 0 ? 0.4 : 1.7;
                const auto tc = play(eng, p, 60, 0.6f);
                p.rodShape = pi < 4 ? pi : 0;
                const auto ts = play(eng, p, 60, 0.6f);
                const double Lc = rmsDb(tc.l, a, b), Ls = rmsDb(ts.l, a, b);
                std::printf(" %s %+.1f(%+.1f/%+.1f)", cs.name, Lc - Ls, rmsDb(tc.r, a, b) - Lc, rmsDb(ts.r, a, b) - Ls);
            }
            std::printf("\n");
            for (const auto& cs : all)
                for (int note = 36; note <= 96; note += 12) {
                    Engine::Params p = pr;
                    p.exciter = cs.exciter; p.bowMode = cs.mode; p.mallet = cs.mallet;
                    const auto tk = play(eng, p, note, 0.6f);
                    bad += report(tk, cs, note);
                    warns += tk.warned;
                }
        }
        {  // 弓 (Low) で鳴らしたまま形を差し替える
            Engine::Params p = pr;
            p.exciter = 1;
            eng.setParams(p);
            eng.prepare(SR);
            const int n = 6 * SR;
            std::vector<float> l(static_cast<size_t>(n)), r(static_cast<size_t>(n));
            int nan = 0;
            for (int i = 0; i < n; i += BLOCK) {
                if (i == 0) eng.noteOn(60, 0.6f);
                if (i == 2 * SR / BLOCK * BLOCK) rb.request(rodcurve::preset(rodcurve::Preset::Helix));
                if (i == 3 * SR / BLOCK * BLOCK) rb.request(rodcurve::preset(rodcurve::Preset::Triangle));
                if (i == 4 * SR / BLOCK * BLOCK) eng.noteOn(64, 0.6f);
                eng.render(l.data() + i, r.data() + i, BLOCK);
                std::this_thread::sleep_for(std::chrono::microseconds(200));
            }
            double jump = 0;
            for (int i = 1; i < n; ++i) {
                if (!std::isfinite(l[size_t(i)])) ++nan;
                else jump = std::max(jump, double(std::abs(l[size_t(i)] - l[size_t(i - 1)])));
            }
            std::printf("hot swap: NaN %d, max step %.4f, rms 1.2-1.7 s %.1f dB, 5.0-5.5 s %.1f dB\n", nan, jump, rmsDb(l, 1.2, 1.7), rmsDb(l, 5.0, 5.5));
        }
        std::printf("音程のずれ・NaN %d、持続しなかった知らせ %d\n", bad, warns);
        return 0;
    }

    if (mode == "barcustom") {
        const auto js = readAll(dir + "/tables_rod/tables.json");
        BarBuilder bb(eng, std::string(js.begin(), js.end()));
        bb.setWanted(true);
        // 計算が終わって音源が新しい軸に切り替わるまで、無音で回す
        auto waitBuilt = [&](int serial0, bool tune) {
            std::vector<float> l(BLOCK), r(BLOCK);
            for (int i = 0; i < 6000; ++i) {
                const auto st = bb.status();
                if (st.ready && !st.busy && (!tune || st.tuneSerial > serial0)) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
            eng.render(l.data(), r.data(), BLOCK);
        };
        Engine::Params pb;
        pb.surface = kBarSurface;
        pb.barCustom = true;
        eng.setParams(pb);
        struct T { const char* name; double r2, r3; };
        const T tunes[] = {{"default", 0, 0}, {"marimba 1:4:10", 4, 10}, {"xylophone 1:3:6", 3, 6}, {"deep 1:2:4", 2, 4}};
        const Case all[] = {{"Classic", 0, 0, 0}, {"Felt", 0, 0, 1}, {"Metal", 0, 0, 4},
                            {"Bow Low", 1, 0, 0}, {"Bow Mid", 1, 1, 0}, {"Bow High", 1, 2, 0},
                            {"FB Low", 2, 0, 0}, {"FB Mid", 2, 1, 0}, {"FB High", 2, 2, 0}};
        int bad = 0, warns = 0;
        for (const auto& t : tunes) {
            const auto t0 = std::chrono::steady_clock::now();
            const int serial0 = bb.status().tuneSerial;
            if (t.r2 > 0) bb.requestTune(t.r2, t.r3); else bb.request(barDefaultCtrl());
            waitBuilt(serial0, t.r2 > 0);
            const auto st = bb.status();
            std::printf("== %s: 1:%.3f:%.3f  ctrl", t.name, st.r2, st.r3);
            for (double c : st.ctrl) std::printf(" %.3f", c);
            std::printf("  bowable %d%d%d  %.2f s (build %.2f s)\n", st.bowable[0], st.bowable[1], st.bowable[2],
                        std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(), st.seconds);
            // 標準の Bar との音量の差 (C4・強さ 0.6、Morph 0.5)
            std::printf("  level vs standard Bar (Morph 0.5, C4):");
            for (const auto& c : all) {
                Engine::Params p = pb;
                p.shape = 0.5f; p.exciter = c.exciter; p.bowMode = c.mode; p.mallet = c.mallet;
                const double a = c.exciter == 0 ? 0.1 : 1.2, b = c.exciter == 0 ? 0.4 : 1.7;
                const auto tc = play(eng, p, 60, 0.6f);
                p.barCustom = false;
                const auto ts = play(eng, p, 60, 0.6f);
                std::printf(" %s %+.1f", c.name, rmsDb(tc.l, a, b) - rmsDb(ts.l, a, b));
            }
            std::printf("\n");
            for (float k : {0.f, 0.5f, 1.f}) {
                std::printf(" Morph %.1f\n", k);
                for (const auto& c : all)
                    for (int note = 36; note <= 96; note += 12) {
                        Engine::Params p = pb;
                        p.shape = k; p.exciter = c.exciter; p.bowMode = c.mode; p.mallet = c.mallet;
                        const auto tk = play(eng, p, note, 0.6f);
                        bad += report(tk, c, note);
                        warns += tk.warned;
                    }
            }
        }
        // 弓 (Low) で鳴らしたまま削りを差し替える: 発音中の音は前の軸のまま。跳び (隣のサンプルの差) と NaN
        {
            Engine::Params p = pb;
            p.shape = 1.f; p.exciter = 1;
            eng.setParams(p);
            eng.prepare(SR);
            const int n = 6 * SR;
            std::vector<float> l(static_cast<size_t>(n)), r(static_cast<size_t>(n));
            int nan = 0;
            for (int i = 0; i < n; i += BLOCK) {
                if (i == 0) eng.noteOn(60, 0.6f);
                const bool swap = !std::getenv("BZ_NOSWAP");  // 比べるため: 差し替えなし
                if (swap && i == 2 * SR / BLOCK * BLOCK) bb.requestTune(4, 10);
                if (swap && i == 3 * SR / BLOCK * BLOCK) bb.requestTune(3, 6);
                if (i == 4 * SR / BLOCK * BLOCK) eng.noteOn(64, 0.6f);
                eng.render(l.data() + i, r.data() + i, BLOCK);
                std::this_thread::sleep_for(std::chrono::microseconds(200));  // 計算と並べて回す
            }
            double jump = 0;
            for (int i = 1; i < n; ++i) {
                if (!std::isfinite(l[size_t(i)])) ++nan;
                else jump = std::max(jump, double(std::abs(l[size_t(i)] - l[size_t(i - 1)])));
            }
            std::printf("hot swap: NaN %d, max step %.4f, rms 1.2-1.7 s %.1f dB, 5.0-5.5 s %.1f dB\n", nan, jump, rmsDb(l, 1.2, 1.7), rmsDb(l, 5.0, 5.5));
        }
        std::printf("音程のずれ・NaN %d、持続しなかった知らせ %d\n", bad, warns);
        return 0;
    }

    if (mode == "bend") {
        // 窓 4096 サンプル (85ms) の中心の時刻 (打鍵からの秒)
        const double times[] = {0.06, 0.15, 0.3, 0.6, 1.0, 2.0, 3.5};
        int nan = 0;
        double worstRest = 0;
        for (float bend : {2.f, 7.f})
            for (float shape : {0.5f, 1.f}) {
                std::printf("\nTension bend %.0f st, Drumhead Shape %.1f: cents from the key at t =", bend, shape);
                for (double t : times) std::printf(" %5.2f", t);
                std::printf(" s\n");
                for (int mal = 0; mal < 5; ++mal)
                    for (int note : {36, 60, 84})
                        for (float vel : {0.2f, 0.6f, 1.f}) {
                            Engine::Params p;
                            p.surface = kDrumSurface;
                            p.shape = shape;
                            p.mallet = mal;
                            p.tensionBend = bend;
                            const auto tk = play(eng, p, note, vel, 4.0, 4.2);
                            nan += tk.nan;
                            const double key = 261.63 * std::pow(2.0, (note - 60) / 12.0);
                            std::printf("  %-7s n%-3d v%.1f  (expect %+5.0f)", kMallets[mal].name, note, vel, 100.0 * bend * vel * vel);
                            for (double t : times) {
                                const size_t len = 4096, st = size_t((0.1 + t) * SR) - len / 2;
                                const double c = 1200 * std::log2(lowPeakShort(tk.l, st, len, SR) / key);
                                std::printf(" %+5.0f", c);
                                if (t == times[6]) worstRest = std::max(worstRest, std::abs(c));
                            }
                            std::printf("\n");
                        }
            }
        // 落ち着いた後の音程は長い窓で
        double worstLong = 0;
        for (int mal : {0, 4})
            for (int note : {36, 60, 84}) {
                Engine::Params p;
                p.surface = kDrumSurface;
                p.shape = 1.f;
                p.mallet = mal;
                p.tensionBend = 7.f;
                const auto tk = play(eng, p, note, 1.f, 4.0, 4.2);
                const double key = 261.63 * std::pow(2.0, (note - 60) / 12.0);
                worstLong = std::max(worstLong, std::abs(1200 * std::log2(peakHz(tk.l, size_t(3.0 * SR), SR, true) / key)));
            }
        std::printf("\nNaN %d, |cents| at 3.5 s (short window) max %.1f, at 3.0-3.7 s (long window, bend 7, vel 1) max %.2f\n", nan, worstRest, worstLong);
        return 0;
    }
    if (mode == "plastic") {
        int nan = 0, warns = 0, bad = 0;
        struct S { const char* name; int surface; float shape; int edge; };
        const S ss[] = {{"Dome 0.5", 0, 0.5f, 0}, {"Free 1", 3, 1.f, 0}, {"Gutter 0.5 clamped", 2, 0.5f, 1}, {"Drumhead 1", kDrumSurface, 1.f, 1}};
        const Case cs[] = {{"Classic", 0, 0, 0}, {"Wood", 0, 0, 3}, {"Bow Low", 1, 0, 0}, {"Bow Mid", 1, 1, 0}, {"Bow High", 1, 2, 0},
                           {"FB Low", 2, 0, 0}, {"FB Mid", 2, 1, 0}, {"FB High", 2, 2, 0}};
        for (int matI : {0, 5}) {
            std::printf("%s%s: mallet = seconds to -40 dB after the strike; bow/FB = cents of the strongest peak (W = not sustained)%s",
                        "\n", kMaterials[matI].name, "\n");
            for (const auto& sf : ss)
                for (const auto& c : cs) {
                    std::printf("  %-19s %-9s", sf.name, c.name);
                    for (int note : {48, 60, 72}) {
                        Engine::Params p;
                        p.surface = sf.surface;
                        p.shape = sf.shape;
                        p.edge = sf.edge;
                        p.exciter = c.exciter;
                        p.bowMode = c.mode;
                        p.mallet = c.mallet;
                        p.material = matI;
                        const auto t = play(eng, p, note, 0.6f, 2.0, 3.1);
                        nan += t.nan;
                        if (c.exciter == 0) {
                            const double ref = rmsDb(t.l, 0.1, 0.12);
                            double fall = -1;
                            for (double x = 0.12; x + 0.005 < 3.1; x += 0.005)
                                if (rmsDb(t.l, x, x + 0.005) < ref - 40) { fall = x - 0.1; break; }
                            std::printf("  n%d %5.2f s", note, fall);
                        } else {
                            const double key = 261.63 * std::pow(2.0, (note - 60) / 12.0);
                            const double cents = 1200 * std::log2(peakHz(t.l, size_t(1.2 * SR), SR, false) / key);
                            if (t.warned) ++warns;
                            if (std::abs(cents) > 20) ++bad;
                            std::printf("  n%d %+6.1f%s", note, cents, t.warned ? "W" : " ");
                        }
                    }
                    std::printf("%s", "\n");
                }
        }
        std::printf("NaN %d, not sustained %d, off by > 20 cents %d%s", nan, warns, bad, "\n");
        return 0;
    }
    if (mode == "air") {
        int nan = 0, warns = 0, bad = 0;
        const Case cs[] = {{"Classic", 0, 0, 0}, {"Felt", 0, 0, 1}, {"Metal", 0, 0, 4}, {"Bow Low", 1, 0, 0}, {"Bow Mid", 1, 1, 0},
                           {"Bow High", 1, 2, 0}, {"FB Low", 2, 0, 0}, {"FB Mid", 2, 1, 0}, {"FB High", 2, 2, 0}};
        for (float airAmt : {0.5f, 1.f})
            for (float shape : {0.f, 0.5f, 1.f}) {
                std::printf("Air %.1f, Drumhead Shape %.1f: cents (W = not sustained)\n", airAmt, shape);
                for (const auto& c : cs) {
                    std::printf("  %-9s", c.name);
                    for (int note = 36; note <= 96; note += 12) {
                        Engine::Params p;
                        p.surface = kDrumSurface;
                        p.shape = shape;
                        p.exciter = c.exciter;
                        p.bowMode = c.mode;
                        p.mallet = c.mallet;
                        p.air = airAmt;
                        const auto t = play(eng, p, note, 0.6f, 2.0, 3.1);
                        nan += t.nan;
                        const double key = 261.63 * std::pow(2.0, (note - 60) / 12.0);
                        const bool mal = c.exciter == 0;
                        const double hz = peakHz(t.l, size_t((mal ? 0.1 : 1.2) * SR), SR, mal);
                        const double cents = 1200 * std::log2(hz / key);
                        if (!mal && t.warned) ++warns;
                        if (std::abs(cents) > 20) ++bad;
                        std::printf(" %+6.1f%s", cents, !mal && t.warned ? "W" : " ");
                    }
                    std::printf("\n");
                }
            }
        // 余韻の長さ (C4 Classic、強さ 0.6): 40dB 下がるまで
        std::printf("seconds to -40 dB after the strike (C4 Classic), Shape 0 / 0.5 / 1\n");
        for (float airAmt : {0.f, 0.5f, 1.f}) {
            std::printf("  Air %.1f:", airAmt);
            for (float shape : {0.f, 0.5f, 1.f}) {
                Engine::Params p;
                p.surface = kDrumSurface;
                p.shape = shape;
                p.air = airAmt;
                const auto t = play(eng, p, 60, 0.6f, 2.0, 3.1);
                const double ref = rmsDb(t.l, 0.1, 0.12);
                double fall = -1;
                for (double x = 0.12; x + 0.005 < 3.1; x += 0.005)
                    if (rmsDb(t.l, x, x + 0.005) < ref - 40) { fall = x - 0.1; break; }
                std::printf("  %.2f s", fall);
            }
            std::printf("\n");
        }
        std::printf("NaN %d, not sustained %d, off by > 20 cents %d\n", nan, warns, bad);
        return 0;
    }
    if (mode == "kettle") {
        int nan = 0, warns = 0, bad = 0;
        const Case cs[] = {{"Classic", 0, 0, 0}, {"Felt", 0, 0, 1}, {"Metal", 0, 0, 4}, {"Bow Low", 1, 0, 0}, {"Bow Mid", 1, 1, 0},
                           {"Bow High", 1, 2, 0}, {"FB Low", 2, 0, 0}, {"FB Mid", 2, 1, 0}, {"FB High", 2, 2, 0}};
        for (const auto& ka : {std::pair<float, float>{0.f, 0.5f}, {0.f, 1.f}, {1.f, 1.f}})
            for (float shape : {0.f, 0.5f, 1.f}) {
                std::printf("Air %.1f Kettle %.1f, Drumhead Shape %.1f: cents (W = not sustained)\n", ka.first, ka.second, shape);
                for (const auto& c : cs) {
                    std::printf("  %-9s", c.name);
                    for (int note = 36; note <= 96; note += 12) {
                        Engine::Params p;
                        p.surface = kDrumSurface;
                        p.shape = shape;
                        p.exciter = c.exciter;
                        p.bowMode = c.mode;
                        p.mallet = c.mallet;
                        p.air = ka.first;
                        p.kettle = ka.second;
                        const auto t = play(eng, p, note, 0.6f, 2.0, 3.1);
                        nan += t.nan;
                        const double key = 261.63 * std::pow(2.0, (note - 60) / 12.0);
                        const bool mal = c.exciter == 0;
                        const double hz = peakHz(t.l, size_t((mal ? 0.1 : 1.2) * SR), SR, mal);
                        const double cents = 1200 * std::log2(hz / key);
                        if (!mal && t.warned) ++warns;
                        if (std::abs(cents) > 20) ++bad;
                        std::printf(" %+6.1f%s", cents, !mal && t.warned ? "W" : " ");
                    }
                    std::printf("\n");
                }
            }
        // 余韻の長さ (C4 Classic、強さ 0.6): 40dB 下がるまで
        std::printf("seconds to -40 dB after the strike (C4 Classic), Shape 0 / 0.5 / 1\n");
        for (float ket : {0.f, 0.5f, 1.f}) {
            std::printf("  Kettle %.1f:", ket);
            for (float shape : {0.f, 0.5f, 1.f}) {
                Engine::Params p;
                p.surface = kDrumSurface;
                p.shape = shape;
                p.kettle = ket;
                const auto t = play(eng, p, 60, 0.6f, 2.0, 3.1);
                const double ref = rmsDb(t.l, 0.1, 0.12);
                double fall = -1;
                for (double x = 0.12; x + 0.005 < 3.1; x += 0.005)
                    if (rmsDb(t.l, x, x + 0.005) < ref - 40) { fall = x - 0.1; break; }
                std::printf("  %.2f s", fall);
            }
            std::printf("\n");
        }
        std::printf("NaN %d, not sustained %d, off by > 20 cents %d\n", nan, warns, bad);
        return 0;
    }
    if (mode == "shell") {
        // 胴の鳴りの大きさ: Shell 1 と 0 の差 (胴の分だけ) の RMS を、膜の RMS と比べる (0.02〜0.5 秒、左)
        int nan = 0;
        double worstPeak = 0;
        const Case cs[] = {{"Classic", 0, 0, 0}, {"Felt", 0, 0, 1}, {"Metal", 0, 0, 4}, {"Bow Low", 1, 0, 0}, {"FB Low", 2, 0, 0}};
        for (float tune : {-12.f, 0.f, 12.f})
            for (float shape : {0.f, 0.5f, 1.f}) {
                std::printf("Shell tune %+.0f, Drumhead Shape %.1f: shell / membrane dB (C2 C3 C4 C5 C6), peak dBFS\n", tune, shape);
                for (const auto& c : cs) {
                    std::printf("  %-8s", c.name);
                    double pk = 0;
                    for (int note = 36; note <= 84; note += 12) {
                        Engine::Params p;
                        p.surface = kDrumSurface;
                        p.shape = shape;
                        p.exciter = c.exciter;
                        p.bowMode = c.mode;
                        p.mallet = c.mallet;
                        const auto a = play(eng, p, note, 0.8f, 2.0, 2.6);
                        p.shell = 1.f;
                        p.shellTune = tune;
                        const auto b = play(eng, p, note, 0.8f, 2.0, 2.6);
                        nan += a.nan + b.nan;
                        pk = std::max(pk, b.peak);
                        const double t0 = c.exciter == 0 ? 0.02 : 1.0, t1 = c.exciter == 0 ? 0.5 : 2.0;
                        std::vector<float> d(b.l.size());
                        for (size_t i = 0; i < d.size(); ++i) d[i] = b.l[i] - a.l[i];
                        std::printf(" %+6.1f", rmsDb(d, t0, t1) - rmsDb(a.l, t0, t1));
                    }
                    worstPeak = std::max(worstPeak, pk);
                    std::printf("   %+.1f\n", 20 * std::log10(pk + 1e-12));
                }
            }
        std::printf("NaN %d, highest peak %+.1f dBFS\n", nan, 20 * std::log10(worstPeak + 1e-12));
        return 0;
    }
    if (mode == "snare") {
        // 響き線: Snare 0 と 1 の高い帯域 (2kHz 以上、1 次の高域通過 3 段) の RMS の差 (dB、0.02〜0.3 秒) と、全体の RMS の差。
        // 強さ 0.15・0.3・0.6・1.0。弱いと鳴らず、強いと鳴るか
        auto hp = [](const std::vector<float>& x) {
            std::vector<float> y = x;
            const double a = std::exp(-2 * 3.141592653589793 * 2000.0 / SR);
            for (int pass = 0; pass < 3; ++pass) {
                double px = 0, py = 0;
                for (auto& v : y) { const double o = a * (py + v - px); px = v; py = o; v = float(o); }
            }
            return y;
        };
        int nan = 0, warns = 0;
        double worst = 0;
        const Case cs[] = {{"Classic", 0, 0, 0}, {"Felt", 0, 0, 1}, {"Wood", 0, 0, 3}, {"Bow Low", 1, 0, 0}, {"Bow Mid", 1, 1, 0}, {"Bow High", 1, 2, 0},
                           {"FB Low", 2, 0, 0}, {"FB Mid", 2, 1, 0}, {"FB High", 2, 2, 0}};
        for (float shape : {0.3f, 0.7f, 1.f}) {
            std::printf("Drumhead Shape %.1f: high band dB / total dB (Snare 1 vs 0) at velocity 0.15 0.3 0.6 1.0, C4; peak\n", shape);
            for (const auto& c : cs) {
                std::printf("  %-8s", c.name);
                double pk = 0;
                for (float vel : {0.15f, 0.3f, 0.6f, 1.0f}) {
                    Engine::Params p;
                    p.surface = kDrumSurface;
                    p.shape = shape;
                    p.exciter = c.exciter;
                    p.mallet = c.mallet;
                    p.bowMode = c.mode;
                    const auto a = play(eng, p, 60, vel, 2.0, 2.6);
                    p.snare = 1.f;
                    const auto b = play(eng, p, 60, vel, 2.0, 2.6);
                    nan += a.nan + b.nan;
                    pk = std::max(pk, b.peak);
                    if (c.exciter != 0 && b.warned) ++warns;
                    const double t0 = c.exciter == 0 ? 0.02 : 1.0, t1 = c.exciter == 0 ? 0.3 : 2.0;
                    std::printf("  %+5.1f/%+5.1f%s", rmsDb(hp(b.l), t0, t1) - rmsDb(hp(a.l), t0, t1), rmsDb(b.l, t0, t1) - rmsDb(a.l, t0, t1), c.exciter != 0 && b.warned ? "W" : " ");
                }
                worst = std::max(worst, pk);
                std::printf("   %+.1f\n", 20 * std::log10(pk + 1e-12));
            }
        }
        // 音域: Classic 強さ 0.8、Shape 0.7
        std::printf("range (Classic, velocity 0.8, Shape 0.7): high band / total\n ");
        for (int note = 36; note <= 96; note += 12) {
            Engine::Params p;
            p.surface = kDrumSurface;
            p.shape = 0.7f;
            const auto a = play(eng, p, note, 0.8f, 2.0, 2.6);
            p.snare = 1.f;
            const auto b = play(eng, p, note, 0.8f, 2.0, 2.6);
            nan += a.nan + b.nan;
            worst = std::max(worst, b.peak);
            std::printf("  %d: %+5.1f/%+5.1f", note, rmsDb(hp(b.l), 0.02, 0.3) - rmsDb(hp(a.l), 0.02, 0.3), rmsDb(b.l, 0.02, 0.3) - rmsDb(a.l, 0.02, 0.3));
        }
        std::printf("\nNaN %d, not sustained %d, highest peak %+.1f dBFS\n", nan, warns, 20 * std::log10(worst + 1e-12));
        return 0;
    }
    if (mode == "fxbench") {
        // エフェクトだけの負荷 (48kHz、10 秒、1 コアに対する割合)。音源の出力の代わりに雑音を通す
        constexpr int SR = 48000, N = SR * 10;
        std::vector<float> noise(static_cast<size_t>(N));
        uint32_t seed = 1;
        for (auto& x : noise) { seed = seed * 1664525u + 1013904223u; x = float(int32_t(seed)) * 2.3e-10f; }
        const char* names[] = {"chorus", "flanger", "delay", "reverb", "all four"};
        for (int e = 0; e < 5; ++e) {
            bz16::fx::Params fp;
            fp.chorusOn = e == 0 || e == 4; fp.flangerOn = e == 1 || e == 4; fp.delayOn = e == 2 || e == 4; fp.reverbOn = e == 3 || e == 4;
            double best = 1e9;
            float sink = 0;
            for (int rep = 0; rep < 2; ++rep) {
                bz16::fx::Chain c;
                c.prepare(SR);
                c.set(fp);
                const auto t0 = std::chrono::steady_clock::now();
                for (int i = 0; i < N; ++i) { float l = noise[size_t(i)], r = -l; c.process(l, r); sink += l + r; }
                best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
            }
            std::printf("  %-9s %5.2f%%%s\n", names[e], 100 * best / 10, sink == 12345.f ? " " : "");
        }
        return 0;
    }
    if (mode == "tickbench") {
        // 音源の本体 (ModalVoice<float>::tick) だけの負荷: 16 音 × 10 秒 (内部 96kHz)、モード数は表と同じ。1 コアに対する割合
        const int nmT = tab.nModes;
        std::vector<float> tbw(static_cast<size_t>(nmT)), tbsg(static_cast<size_t>(nmT)), tbpb(static_cast<size_t>(nmT)), tbpp(static_cast<size_t>(nmT)), tbps(static_cast<size_t>(nmT)), tbpr(static_cast<size_t>(nmT)), tbpk(static_cast<size_t>(nmT));
        for (int i = 0; i < nmT; ++i) {
            tbw[size_t(i)] = float(2 * 3.14159265 * 262 * (1 + 0.3 * i)); tbsg[size_t(i)] = 1.2f + 1e-6f * tbw[size_t(i)];
            tbpb[size_t(i)] = std::sin(1.3f * float(i) + 0.2f); tbpp[size_t(i)] = std::cos(0.7f * float(i));
            tbps[size_t(i)] = std::sin(0.9f * float(i) + 1.f); tbpr[size_t(i)] = std::cos(1.1f * float(i) + 0.5f); tbpk[size_t(i)] = 0.01f * float(i % 3);
        }
        for (int c = 0; c < 3; ++c) {
            ModalVoice<float> mv;
            mv.prepare(nmT, 2.0 * SR);
            mv.setShape(tbw.data(), tbsg.data(), tbpb.data(), tbpp.data(), tbps.data(), tbpr.data(), c == 2 ? tbpk.data() : nullptr);
            float acc = 0;
            const auto t0 = std::chrono::steady_clock::now();
            const long long N = 16LL * 10 * 2 * SR;
            for (long long n = 0; n < N; ++n) acc += mv.tick(c == 1 ? 0.3f : 0.f, 0.15f, n % 1000 == 0 ? 1.f : 0.f);
            const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            std::printf("%-14s %d modes: %5.1f%%  (%.1f ns/tick, %g)\n", c == 0 ? "tick mallet" : c == 1 ? "tick bow" : "tick kettle", nmT,
                        100 * sec / 10, 1e9 * sec / double(N), double(acc));
        }
        return 0;
    }
    if (mode == "bench") {
        if (std::getenv("BZ_FTZ")) _mm_setcsr(_mm_getcsr() | 0x8040);  // FTZ・DAZ (プラグインは JUCE の ScopedNoDenormals で同じ)
        // 負荷 (1 コアに対する割合、10 秒分): ドラムヘッドで Air・Kettle・Shell・Snare を足したときの増え方。
        // マレット: 16 音を 0.1 秒ごとに 1 音ずつ (Shape を 0〜1 で動かしながら)。弓・フィードバック: 16 音を押さえたまま
        struct Cfg { const char* name; float air, kettle, shell, snare; };
        const Cfg cfgs[] = {{"plain", 0, 0, 0, 0}, {"Air", 1, 0, 0, 0}, {"Kettle", 0, 1, 0, 0}, {"Shell", 0, 0, 1, 0},
                            {"Snare", 0, 0, 0, 1}, {"all four", 1, 1, 1, 1}};
        for (int ex = 0; ex < 3; ++ex) {
            std::printf("%s\n", ex == 0 ? "Mallet (Classic), 16 notes, one every 0.1 s" : ex == 1 ? "Bow Low, 16 notes held" : "Feedback Low, 16 notes held");
            for (const auto& cf : cfgs) {
                Engine::Params p;
                p.surface = kDrumSurface;
                p.exciter = ex;
                p.shape = 0.5f;
                p.air = cf.air; p.kettle = cf.kettle; p.shell = cf.shell; p.snare = cf.snare;
                double best = 1e9;
                for (int rep = 0; rep < 2; ++rep) {
                    eng.setParams(p);
                    eng.prepare(SR);
                    std::vector<float> l(BLOCK), r(BLOCK);
                    const auto t0 = std::chrono::steady_clock::now();
                    int next = 0, k = 0;
                    if (ex != 0)
                        for (int n = 0; n < 16; ++n) eng.noteOn(40 + n * 3, 0.7f);
                    for (int i = 0; i < 10 * SR; i += BLOCK) {
                        if (ex == 0 && i >= next) { eng.noteOn(48 + (k * 7) % 36, 0.5f + 0.5f * float(k % 3) / 2); ++k; next += SR / 10; }
                        p.shape = 0.5f + 0.5f * std::sin(float(i) / SR);
                        eng.setParams(p);
                        eng.render(l.data(), r.data(), BLOCK);
                    }
                    if (ex != 0)
                        for (int n = 0; n < 16; ++n) eng.noteOff(40 + n * 3);
                    best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
                }
                std::printf("  %-9s %5.1f%%\n", cf.name, 100 * best / 10);
            }
        }
        return 0;
    }
    if (mode == "mute") {
        // 離鍵 (打鍵から 1 秒) の後、10ms ごとの RMS が離鍵直前より 40dB 下がるまでの時間
        std::printf("Release mute: seconds to fall 40 dB after release (C4, vel 0.6). T60 of the added damping in brackets\n");
        std::printf("%-20s", "");
        const float mutes[] = {0.f, 0.25f, 0.5f, 0.75f, 1.f};
        for (float m : mutes) std::printf("  mute %.2f(%5.2f)", m, m > 0 ? Engine::releaseT60(m) : 0.f);
        std::printf("\n");
        int nan = 0;
        struct S { const char* name; int surface; float shape; int exciter; int mode; };
        const S ss[] = {{"Dome 0.5 mallet", 0, 0.5f, 0, 0}, {"Free 1 mallet", 3, 1.f, 0, 0}, {"Drumhead 1 mallet", kDrumSurface, 1.f, 0, 0},
                        {"Dome 0.5 bow Low", 0, 0.5f, 1, 0}, {"Drumhead 1 FB High", kDrumSurface, 1.f, 2, 2}};
        for (const auto& c : ss) {
            std::printf("%-20s", c.name);
            for (float m : mutes) {
                Engine::Params p;
                p.surface = c.surface;
                p.shape = c.shape;
                p.exciter = c.exciter;
                p.bowMode = c.mode;
                p.releaseMute = m;
                const auto tk = play(eng, p, 60, 0.6f, 1.0, 4.1);
                nan += tk.nan;
                const double ref = rmsDb(tk.l, 1.05, 1.1);
                double tFall = -1;
                for (double t = 1.1; t + 0.01 < 4.1; t += 0.01)
                    if (rmsDb(tk.l, t, t + 0.01) < ref - 40) { tFall = t - 1.1; break; }
                if (tFall < 0) std::printf("  %16s", "> 3");
                else std::printf("  %16.2f", tFall);
            }
            std::printf("\n");
        }
        std::printf("NaN %d\n", nan);
        return 0;
    }
    if (mode == "drum") {
        const Case all[] = {{"Classic", 0, 0, 0}, {"Felt", 0, 0, 1}, {"Rubber", 0, 0, 2}, {"Wood", 0, 0, 3}, {"Metal", 0, 0, 4},
                            {"Bow Low", 1, 0, 0}, {"Bow Mid", 1, 1, 0}, {"Bow High", 1, 2, 0},
                            {"FB Low", 2, 0, 0}, {"FB Mid", 2, 1, 0}, {"FB High", 2, 2, 0}};
        std::printf("drum - clamped flat (dB, L)   Shape 0   0.5     1   | R-L clamped, drum 0.5\n");
        for (const auto& c : all) {
            auto level = [&](int surface, float k, double* rl) {
                Engine::Params p;
                p.edge = 1;
                p.surface = surface;
                p.shape = k;
                p.exciter = c.exciter;
                p.bowMode = c.mode;
                p.mallet = c.mallet;
                const auto t = play(eng, p, 60, 0.6f);
                const double a = c.exciter == 0 ? 0.1 : 1.2, b = c.exciter == 0 ? 0.4 : 1.7;
                const double L = rmsDb(t.l, a, b);
                if (rl) *rl = rmsDb(t.r, a, b) - L;
                return L;
            };
            double rlC = 0, rlD = 0;
            const double ref = level(0, 0.f, &rlC);
            std::printf("%-9s                    ", c.name);
            for (float k : {0.f, 0.5f, 1.f}) std::printf(" %+6.1f", level(kDrumSurface, k, k == 0.5f ? &rlD : nullptr) - ref);
            std::printf("   | %+5.1f %+5.1f\n", rlC, rlD);
        }
        int bad = 0, warns = 0;
        for (float k : {0.f, 0.5f, 1.f}) {
            std::printf("== drum, Shape %.1f\n", k);
            for (const auto& c : kCases)
                for (int note = 36; note <= 96; note += 12) {
                    Engine::Params p;
                    p.surface = kDrumSurface;
                    p.shape = k;
                    p.exciter = c.exciter;
                    p.bowMode = c.mode;
                    p.mallet = c.mallet;
                    const auto t = play(eng, p, note, 0.6f);
                    bad += report(t, c, note);
                    warns += t.warned;
                }
        }
        std::printf("音程のずれ・NaN %d、持続しなかった知らせ %d\n", bad, warns);
        return 0;
    }

    if (mode == "gain") {
        std::printf("case      | free L / R (dB) | clamped L / R (dB) | clamped-free L, (R-L) free, (R-L) clamped\n");
        for (const auto& c : kCases) {
            if (c.exciter == 0 && c.mallet != 0) continue;
            double L[2], R[2];
            for (int e = 0; e < 2; ++e) {
                Engine::Params p;
                p.edge = e;
                p.exciter = c.exciter;
                p.bowMode = c.mode;
                p.mallet = c.mallet;
                const auto t = play(eng, p, 60, 0.6f);
                const double a = c.exciter == 0 ? 0.1 : 1.2, b = c.exciter == 0 ? 0.4 : 1.7;
                L[e] = rmsDb(t.l, a, b);
                R[e] = rmsDb(t.r, a, b);
            }
            std::printf("%-9s | %6.1f %6.1f   | %6.1f %6.1f      | %+5.1f  %+5.1f  %+5.1f\n", c.name, L[0], R[0], L[1], R[1], L[1] - L[0],
                        R[0] - L[0], R[1] - L[1]);
        }
        return 0;
    }

    if (mode == "loud") {  // 曲面 × 変形量 × 励振で、縁を固定した板と自由端の RMS の差 (左、C4・強さ 0.6)
        const Case all[] = {{"Classic", 0, 0, 0}, {"Felt", 0, 0, 1}, {"Rubber", 0, 0, 2}, {"Wood", 0, 0, 3}, {"Metal", 0, 0, 4},
                            {"Bow Low", 1, 0, 0}, {"Bow Mid", 1, 1, 0}, {"Bow High", 1, 2, 0},
                            {"FB Low", 2, 0, 0}, {"FB Mid", 2, 1, 0}, {"FB High", 2, 2, 0}};
        std::printf("clamped - free (dB)   ");
        for (int s = 0; s < 4; ++s) for (float k : {0.f, 0.3f, 1.f}) std::printf(" %6.6s%.1f", surfaceKey(s), k);
        std::printf("\n");
        for (const auto& c : all) {
            std::printf("%-20s", c.name);
            for (int s = 0; s < 4; ++s)
                for (float k : {0.f, 0.3f, 1.f}) {
                    double L[2];
                    for (int e = 0; e < 2; ++e) {
                        Engine::Params p;
                        p.edge = e; p.surface = s; p.shape = k;
                        p.exciter = c.exciter; p.bowMode = c.mode; p.mallet = c.mallet;
                        const auto t = play(eng, p, 60, 0.6f);
                        L[e] = c.exciter == 0 ? rmsDb(t.l, 0.1, 0.4) : rmsDb(t.l, 1.2, 1.7);
                    }
                    std::printf(" %+9.1f", L[1] - L[0]);
                }
            std::printf("\n");
        }
        return 0;
    }

    if (mode == "near") {  // 打点・収音点を中心から縁へ動かしたときの、縁への近さの目安 (edgeCoupling) と音量 (Dome 0.3・Classic・C4)
        std::printf("point  x,y (cm)    | strike: coupling  rms(dB rel. default) | pickup L: coupling  rms\n");
        auto run = [&](float sx, float sy, float lx, float ly, bool manual, float& cS, float& cL) {
            Engine::Params p;
            p.edge = 1; p.surface = 0; p.shape = 0.3f; p.hardness = 0.9f;
            p.strikeX = sx; p.strikeY = sy;
            p.pickupManual = manual; p.pickLX = lx; p.pickLY = ly; p.pickRX = lx; p.pickRY = ly;
            const auto t = play(eng, p, 60, 0.6f);
            cS = eng.edgeCoupling(0); cL = eng.edgeCoupling(1);
            return rmsDb(t.l, 0.1, 0.4);
        };
        float a, b;
        const double ref = run(float(Positions::strikeX), float(Positions::strikeY), 0, 0, false, a, b);
        for (int i = 0; i <= 12; ++i) {
            // 既定の打点から右上の角へ (12 で (0.10, 0.125))
            const float x = float(0.06 + (0.10 - 0.06) * i / 12.0), y = float(0.035 + (0.125 - 0.035) * i / 12.0);
            float cS, cL, cS2, cL2;
            const double rs = run(x, y, float(Positions::pickupX), float(Positions::pickupY), true, cS, cL);
            const double rp = run(float(Positions::strikeX), float(Positions::strikeY), x, y, true, cS2, cL2);
            std::printf("%2d  %5.1f,%5.1f     |  %5.2f  %+6.1f                        |  %5.2f  %+6.1f\n", i, x * 100, y * 100, cS, rs - ref, cL2,
                        rp - ref);
        }
        return 0;
    }

    if (mode == "drumcustom") {  // 描いた輪郭のドラムヘッド (円)。円形の膜の比、Custom との行き来、今の輪郭に戻す
        std::setvbuf(stdout, nullptr, _IONBF, 0);
        const auto json = readAll(dir + "/tables/tables.json");
        const auto flat = readAll(dir + "/tables/dome.bin");
        const auto jsonC = readAll(dir + "/tables_clamped/tables.json");
        const auto flatC = readAll(dir + "/tables_clamped/dome.bin");
        const auto mesh = readAll(dir + "/mesh/mesh.bin");
        CustomBuilder builder(eng, std::string(json.begin(), json.end()), flat.data(), flat.size(), mesh.data(), mesh.size());
        const std::string jc(jsonC.begin(), jsonC.end());
        builder.setClampedData(jc, flatC.data(), flatC.size());
        builder.setNeedBowMap(true);
        auto ring = [](double r) {
            CustomOutline o {};
            for (int i = 0; i < 8; ++i) {
                const double th = 2 * 3.14159265358979323846 * i / 8;
                o[size_t(2 * i)] = std::cos(th) * r;
                o[size_t(2 * i + 1)] = std::sin(th) * r;
            }
            return o;
        };
        const CustomHeights dome {0, 0, 0, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 0, 0, 0};
        const auto circle = ring(1.0);
        // drum: Drumhead で鳴らすか。drumCustom: 輪郭を変えているか (プラグインの outlineCustom)
        auto waitReady = [&](const CustomHeights& h, const CustomOutline& o, bool drum, bool clamped) {
            const auto t0 = std::chrono::steady_clock::now();
            std::vector<float> l(BLOCK), r(BLOCK);
            Engine::Params p;
            p.surface = drum ? kDrumSurface : kCustomSurface;
            p.drumCustom = true;
            eng.setParams(p);
            for (;;) {
                eng.render(l.data(), r.data(), BLOCK);
                const auto st = builder.status();
                if (!st.busy && st.ready && (drum || st.heights == h) && st.outline == o && st.drum == drum && st.clamped == clamped
                    && !st.preview && st.bowMapped) break;
                if (std::chrono::steady_clock::now() - t0 > std::chrono::seconds(90)) {
                    std::printf("  TIMEOUT busy %d ready %d preview %d mapped %d drum %d clamped %d outline %d heights %d\n", int(st.busy),
                                int(st.ready), int(st.preview), int(st.bowMapped), int(st.drum), int(st.clamped), int(st.outline == o),
                                int(st.heights == h));
                    std::exit(2);
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }
            for (int i = 0; i < 4; ++i) eng.render(l.data(), r.data(), BLOCK);
            const auto st = builder.status();
            std::printf("  ready %.1f s (計算 %.1f s), targets %d %d %d, bowable %d %d %d, clamped %d, drum %d\n",
                        std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(), st.seconds, st.targets[0],
                        st.targets[1], st.targets[2], int(st.bowable[0]), int(st.bowable[1]), int(st.bowable[2]), int(st.clamped),
                        int(st.drum));
        };
        // 音の山 (最大から -45dB 以内の極大) の周波数を、いちばん低い山との比で並べる
        auto peakRatios = [&](const std::vector<float>& x) {
            const size_t N = 1 << 16, st0 = size_t(0.15 * SR);
            std::vector<std::complex<double>> a(N);
            for (size_t i = 0; i < N; ++i) {
                const double w = 0.5 - 0.5 * std::cos(2 * 3.141592653589793 * double(i) / double(N - 1));
                a[i] = st0 + i < x.size() ? x[st0 + i] * w : 0.0;
            }
            fft(a);
            std::vector<double> m(N / 2);
            double mx = 0;
            for (size_t k = 0; k < N / 2; ++k) { m[k] = std::abs(a[k]); mx = std::max(mx, m[k]); }
            std::vector<double> f;
            for (size_t k = size_t(30.0 * N / SR); k + 1 < N / 2 && f.size() < 10; ++k)
                if (m[k] > mx * 0.0056 && m[k] >= m[k - 1] && m[k] > m[k + 1]) f.push_back(double(k) * SR / double(N));
            std::printf("    山の比:");
            for (double v : f) std::printf(" %.3f", v / f[0]);
            std::printf("\n");
        };
        int bad = 0;
        auto playAll = [&](int surface, bool drumCustom, bool clamped) {
            for (const auto& c : kCases)
                for (float k : {0.f, 0.5f, 1.f})
                    for (int note : {48, 72}) {
                        if (c.exciter == 0 && c.mallet != 0 && note == 72) continue;
                        Engine::Params p;
                        p.surface = surface;
                        p.drumCustom = drumCustom;
                        p.edge = clamped;
                        p.shape = k;
                        p.exciter = c.exciter;
                        p.bowMode = c.mode;
                        p.mallet = c.mallet;
                        std::printf("  k=%.1f", k);
                        const auto t = play(eng, p, note, 0.7f);
                        bad += report(t, c, note);
                        if (c.exciter == 0 && c.mallet == 0 && note == 48) peakRatios(t.l);
                    }
        };
        std::printf("円形の膜の比: 1 1.594 2.136 2.296 2.653 2.917 3.156 3.501 3.600\n");
        std::printf("== Drumhead, circle\n");
        builder.setDrum(true);
        builder.request(CustomHeights {}, circle);
        waitReady(CustomHeights {}, circle, true, true);
        playAll(kDrumSurface, true, false);
        std::printf("== Custom (dome, circle, free) に切り替える\n");
        builder.setDrum(false);
        builder.request(dome, circle);
        waitReady(dome, circle, false, false);
        playAll(kCustomSurface, true, false);
        std::printf("== Drumhead に戻す (計算し直す)\n");
        builder.setDrum(true);
        waitReady(dome, circle, true, true);
        playAll(kDrumSurface, true, false);
        std::printf("== Drumhead、今の輪郭に戻す (埋め込んだ表で鳴る)\n");
        builder.request(dome, standardOutline());
        {
            std::vector<float> l(BLOCK), r(BLOCK);
            for (int i = 0; i < 50; ++i) { eng.render(l.data(), r.data(), BLOCK); std::this_thread::sleep_for(std::chrono::milliseconds(10)); }
        }
        playAll(kDrumSurface, false, false);
        std::printf("%d problems\n", bad);
        return bad ? 1 : 0;
    }

    if (mode == "custom") {
        const auto json = readAll(dir + "/tables/tables.json");
        const auto flat = readAll(dir + "/tables/dome.bin");
        const auto jsonC = readAll(dir + "/tables_clamped/tables.json");
        const auto flatC = readAll(dir + "/tables_clamped/dome.bin");
        const auto mesh = readAll(dir + "/mesh/mesh.bin");
        CustomBuilder builder(eng, std::string(json.begin(), json.end()), flat.data(), flat.size(), mesh.data(), mesh.size());
        const std::string jc(jsonC.begin(), jsonC.end());
        builder.setClampedData(jc, flatC.data(), flatC.size());
        builder.setNeedBowMap(true);
        // 音を作るスレッドの代わりに、ブロックを回して枠の切り替えを進めながら待つ
        auto waitReady = [&](const CustomHeights& h, const CustomOutline& o, bool clamped) {
            const auto t0 = std::chrono::steady_clock::now();
            std::vector<float> l(BLOCK), r(BLOCK);
            Engine::Params p;
            p.surface = kCustomSurface;
            eng.setParams(p);
            for (;;) {
                eng.render(l.data(), r.data(), BLOCK);
                const auto s = builder.status();
                if (!s.busy && s.ready && s.heights == h && s.outline == o && s.clamped == clamped && !s.preview && s.bowMapped) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }
            for (int i = 0; i < 4; ++i) eng.render(l.data(), r.data(), BLOCK);  // 渡された枠に切り替える
            const auto s = builder.status();
            std::printf("  ready %.1f s, targets %d %d %d, bowable %d %d %d, clamped %d\n",
                        std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(), s.targets[0], s.targets[1],
                        s.targets[2], int(s.bowable[0]), int(s.bowable[1]), int(s.bowable[2]), int(s.clamped));
        };
        auto ring = [](double r) {
            CustomOutline o {};
            for (int i = 0; i < 8; ++i) {
                const double th = 2 * 3.14159265358979323846 * i / 8;
                o[size_t(2 * i)] = std::cos(th) * r;
                o[size_t(2 * i + 1)] = std::sin(th) * r;
            }
            return o;
        };
        const CustomHeights dome {0, 0, 0, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 0, 0, 0};
        const CustomHeights flatH {};
        struct Test { const char* name; CustomHeights h; CustomOutline o; bool clamped; };
        const Test tests[] = {{"flat, clamped (never requested)", flatH, standardOutline(), true},
                              {"dome, standard outline, clamped", dome, standardOutline(), true},
                              {"dome, circle, clamped", dome, ring(1.0), true},
                              {"dome, circle, back to free", dome, ring(1.0), false}};
        int bad = 0;
        CustomHeights prevH {};
        CustomOutline prevO = standardOutline();
        for (const auto& t : tests) {
            std::printf("== %s\n", t.name);
            builder.setClamped(t.clamped);
            // 形が前と同じなら頼まない (縁の切り替えだけで計算し直させる。最初の平板は、まだ何も頼んでいない状態)
            if (t.h != prevH || t.o != prevO) builder.request(t.h, t.o);
            prevH = t.h;
            prevO = t.o;
            waitReady(t.h, t.o, t.clamped);
            for (const auto& c : kCases) {
                if (c.exciter == 0 && c.mallet != 0) continue;
                for (float k : {0.f, 1.f})
                    for (int note : {48, 72}) {
                        Engine::Params p;
                        p.surface = kCustomSurface;
                        p.edge = t.clamped;
                        p.shape = k;
                        p.exciter = c.exciter;
                        p.bowMode = c.mode;
                        p.mallet = c.mallet;
                        std::printf("  k=%.0f", k);
                        bad += report(play(eng, p, note, 0.8f), c, note);
                    }
            }
        }
        std::printf("%d problems\n", bad);
        return bad ? 1 : 0;
    }

    // full: MIDI の全域 (0〜127、6 ごと) を Shape 0・1 で
    const bool full = mode == "full";
    const int step = full ? 6 : mode.empty() ? 12 : std::max(1, std::atoi(mode.c_str()));
    const int lo = full ? 0 : 36, hi = full ? 127 : 96;
    int bad = 0;
    for (int s = 0; s < 4; ++s)
        for (float k : {0.f, 0.5f, 1.f}) {
            if (full && k == 0.5f) continue;
            std::printf("== clamped %s, Shape %.1f\n", surfaceKey(s), k);
            for (const auto& c : kCases)
                for (int note = lo; note <= hi; note = note == hi ? hi + 1 : std::min(hi, note + step)) {
                    Engine::Params p;
                    p.edge = 1;
                    p.surface = s;
                    p.shape = k;
                    p.exciter = c.exciter;
                    p.bowMode = c.mode;
                    p.mallet = c.mallet;
                    bad += report(play(eng, p, note, 0.8f), c, note);
                }
        }
    std::printf("%d problems (NaN or more than 20 cents off)\n", bad);
    return bad ? 1 : 0;
}
