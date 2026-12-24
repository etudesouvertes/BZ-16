// 直した不具合の再発を調べる試験 (ctest で実行。失敗があれば終了コード 1)
//   regress <data>
#include "../../plugin/Source/BarBuilder.h"
#include "../../plugin/Source/CustomShape.h"
#include "../../plugin/Source/Effects.h"
#include "../../plugin/Source/Engine.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

using namespace bz16;

namespace {
constexpr int SR = 48000, BLOCK = 128;
int failures = 0;

void check(bool ok, const std::string& what)
{
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}

std::string num(double x)
{
    char b[32];
    std::snprintf(b, sizeof b, "%.1f", x);
    return b;
}

std::vector<char> readAll(const std::string& p)
{
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
std::string text(const std::string& p)
{
    const auto v = readAll(p);
    return {v.begin(), v.end()};
}

double keyHz(int note) { return 261.63 * std::pow(2.0, (note - 60) / 12.0); }

// a 秒から 0.5 秒の、周波数 f の成分 (dB)
double toneDb(const std::vector<float>& x, double a, double f)
{
    const int n = SR / 2, o = int(a * SR);
    double re = 0, im = 0;
    for (int i = 0; i < n; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2 * 3.141592653589793 * i / n), ph = 2 * 3.141592653589793 * f * i / SR;
        re += x[size_t(o + i)] * w * std::cos(ph);
        im += x[size_t(o + i)] * w * std::sin(ph);
    }
    return 20 * std::log10(4 * std::sqrt(re * re + im * im) / n + 1e-12);
}

// sec 秒鳴らす。各ブロックの前に at(秒) を呼ぶ
std::vector<float> play(Engine& eng, const Engine::Params& p, double sec, const std::function<void(double)>& at)
{
    eng.prepare(SR);
    eng.setParams(p);
    std::vector<float> out(size_t(sec * SR) / BLOCK * BLOCK);
    for (size_t i = 0; i < out.size(); i += BLOCK) {
        at(double(i) / SR);
        eng.render(out.data() + i, BLOCK);
    }
    return out;
}

bool waitFor(const std::function<bool()>& done, double sec = 60)
{
    for (int i = 0; i < int(sec * 100); ++i) {
        if (done()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
}

void testVoices(Engine& eng)
{
    // 弓で押さえた低音が、上の旋律の余韻に奪われない (Unison 3)
    {
        Engine::Params p;
        p.exciter = int(Exciter::Bow);
        p.unison = 3;
        p.uniDetune = 0;
        int k = -1;
        const auto x = play(eng, p, 8, [&](double t) {
            if (t == 0) eng.noteOn(48, 0.7f);
            const int want = t < 2 ? -1 : std::min(23, int((t - 2) / 0.25));
            if (want > k) {
                if (k >= 0) eng.noteOff(67 + k % 12);
                k = want;
                eng.noteOn(67 + k % 12, 0.7f);
            }
        });
        const double a = toneDb(x, 1.4, keyHz(48)), b = toneDb(x, 7.4, keyHz(48));
        check(b > a - 3, "held bow note survives a melody (unison 3): " + num(a) + " -> " + num(b) + " dB");
    }
    // 全部のボイスを押さえているときは、新しい音がいちばん古い音を奪って鳴る
    {
        Engine::Params p;
        p.exciter = int(Exciter::Bow);
        bool a = false, b = false;
        const auto x = play(eng, p, 4, [&](double t) {
            if (!a) { a = true; for (int i = 0; i < 16; ++i) eng.noteOn(48 + i, 0.7f); }
            if (!b && t >= 1.5) { b = true; eng.noteOn(76, 0.7f); }
        });
        const double y = toneDb(x, 3.4, keyHz(76)), old = toneDb(x, 3.4, keyHz(48)), kept = toneDb(x, 3.4, keyHz(49));
        check(y > -30 && old < y - 20 && kept > -30,
              "17th held note takes the oldest voice: new " + num(y) + ", oldest " + num(old) + ", next " + num(kept) + " dB");
    }
    // 同じブロックで始めた声どうしで、同じボイスばかり奪わない (Unison 8 の 3 音目)
    {
        Engine::Params p;
        p.unison = 8;
        p.uniDetune = 0;
        const auto one = play(eng, p, 1, [&](double t) { if (t == 0) eng.noteOn(67, 0.8f); });
        const auto three = play(eng, p, 1, [&](double t) { if (t == 0) for (int n : {60, 64, 67}) eng.noteOn(n, 0.8f); });
        const double a = toneDb(one, 0.2, keyHz(67)), b = toneDb(three, 0.2, keyHz(67));
        check(std::abs(a - b) < 3, "third unison-8 note in one block keeps its voices: alone " + num(a) + ", chord " + num(b) + " dB");
    }
    // All Notes Off で弓が離れる / All Sound Off ですぐ無音
    for (bool sound : {false, true}) {
        Engine::Params p;
        p.exciter = int(Exciter::Bow);
        bool sent = false;
        const auto x = play(eng, p, 6, [&](double t) {
            if (t == 0) eng.noteOn(60, 0.8f);
            if (!sent && t >= 1.5) { sent = true; if (sound) eng.allSoundOff(); else eng.allNotesOff(); }
        });
        if (sound) {
            float m = 0;
            for (size_t i = size_t(1.51 * SR); i < x.size(); ++i) m = std::max(m, std::abs(x[i]));
            check(m == 0.f, "all sound off is silent");
        } else {
            const double a = toneDb(x, 0.9, keyHz(60)), b = toneDb(x, 5.4, keyHz(60));
            check(b < a - 25, "all notes off releases the bow: " + num(a) + " -> " + num(b) + " dB");
        }
    }
    // ペダルで延ばした音は、押さえている音より先に奪う
    {
        Engine::Params p;
        p.exciter = int(Exciter::Bow);
        bool a = false, b = false;
        const auto x = play(eng, p, 4, [&](double t) {
            if (!a) {
                a = true;
                eng.noteOn(48, 0.7f);  // いちばん古いが、押さえたまま
                eng.setSustain(true);
                for (int i = 1; i < 16; ++i) { eng.noteOn(48 + i, 0.7f); eng.noteOff(48 + i); }
            }
            if (!b && t >= 1.5) { b = true; eng.noteOn(76, 0.7f); }
        });
        const double kept = toneDb(x, 3.4, keyHz(48)), taken = toneDb(x, 3.4, keyHz(49)), y = toneDb(x, 3.4, keyHz(76));
        check(kept > -30 && taken < y - 20 && y > -30,
              "a pedalled note is taken before a held one: held " + num(kept) + ", pedalled " + num(taken) + ", new " + num(y) + " dB");
    }
    // Drumhead のフィードバックは、押さえたまま Kettle を動かしても続く
    {
        Engine::Params p;
        p.surface = kDrumSurface;
        p.exciter = int(Exciter::Feedback);
        p.shape = 0.5f;
        p.kettle = 0.2f;
        const auto x = play(eng, p, 6, [&](double t) {
            if (t == 0) eng.noteOn(60, 0.8f);
            if (t >= 2 && p.kettle < 1) { p.kettle = 1; eng.setParams(p); }
        });
        auto rms = [&](double a) {
            double s = 0;
            for (int i = 0; i < SR / 2; ++i) s += double(x[size_t(a * SR) + size_t(i)]) * x[size_t(a * SR) + size_t(i)];
            return 10 * std::log10(s / (SR / 2) + 1e-30);
        };
        check(rms(5.4) > rms(1.4) - 6, "feedback survives a Kettle move: " + num(rms(1.4)) + " -> " + num(rms(5.4)) + " dB");
    }
}

// 奪われた音が急に切れてクリックにならない。大きな低音 1 つと、ごく弱い 15 音を鳴らし、ごく弱い 17 音目で低音を奪う。
// 奪った前後 20 ms の、約 6 kHz より上 (4 階差分) のピークを、低音のピークとの比で見る
void testStealClick(Engine& eng)
{
    struct Case { const char* name; int surface; int exciter; float shape; int note; };
    const Case cases[] = {{"plate C2", 0, 0, 0.f, 36}, {"plate C4", 0, 0, 0.f, 60}, {"dome C3", 0, 0, 1.f, 48}, {"drum C2", kDrumSurface, 0, 0.5f, 36}, {"drum C4", kDrumSurface, 0, 0.5f, 60},
                          {"bar C2", kBarSurface, 0, 1.f, 36}, {"rod C4", kRodSurface, 0, 0.f, 60}};
    for (const auto& c : cases) {
        double worst[2] = {-200, -200}, base = -200;
        for (int fade = 0; fade < 2; ++fade)
            for (int k = 0; k < 6; ++k) {  // 波のどこで奪うかで大きさが変わる
                eng.stealFadeOverride = fade ? -1 : 0;
                Engine::Params p;
                p.surface = c.surface;
                p.shape = c.shape;
                p.decay = 3;
                const int hit = 40 + k;  // 奪うブロック
                int b = 0;
                const auto x = play(eng, p, 0.3, [&](double) {
                    if (b == 0) {
                        eng.noteOn(c.note, 1.f);
                        for (int i = 0; i < 15; ++i) eng.noteOn(80 + i, 1e-6f);
                    }
                    if (b++ == hit) eng.noteOn(100, 1e-6f);
                });
                auto peak = [&](int from, int to, bool high) {
                    double m = 1e-12;
                    for (int i = from; i < to; ++i) {
                        const auto* y = x.data() + i;
                        m = std::max(m, std::abs(high ? (double(y[-2]) - 4.0 * y[-1] + 6.0 * y[0] - 4.0 * y[1] + y[2]) / 16 : double(y[0])));
                    }
                    return 20 * std::log10(m);
                };
                const int at = hit * BLOCK, w = SR / 50;
                const double ref = peak(at - w, at, false);
                worst[fade] = std::max(worst[fade], peak(at, at + w, true) - ref);
                if (fade) base = std::max(base, peak(at - w, at, true) - ref);
            }
        eng.stealFadeOverride = -1;
        check(worst[1] < std::max(-60.0, base + 3), std::string("no click when a voice is stolen, ") + c.name + ": cut " + num(worst[0]) + ", now " + num(worst[1])
                                                       + ", the note itself " + num(base) + " dB");
    }
}

// Low bright: C4 以上は変わらず、低音は高域が増える。音量は大きく変わらず、2 度当たりしない
// ドラムヘッドのマレットは 80 モード (低い音で硬いマレットの高域が出る)。40 モードでは C2 の Wood の 2 kHz より上は -50 dB 以下だった
void testDrumModes(Engine& eng)
{
    Engine::Params p;
    p.surface = kDrumSurface;
    p.shape = 0.5f;
    p.mallet = 3;
    eng.allSoundOff();
    const auto x = play(eng, p, 0.2, [&](double t) { if (t == 0) eng.noteOn(36, 0.8f); });
    // 表の 41〜80 番目 (C2・Morph 0.5 で約 0.8〜1.5 kHz) の帯の強さを、ゲルツェルで全体と比べる
    double hi = 0, all = 0;
    for (double f = 50; f < 3000; f += 5) {
        const double w = 2 * 3.14159265358979 * f / SR;
        double re = 0, im = 0;
        for (size_t i = 0; i < x.size(); ++i) { re += x[i] * std::cos(w * double(i)); im += x[i] * std::sin(w * double(i)); }
        const double e = re * re + im * im;
        all += e;
        if (f > 880) hi += e;
    }
    const double db = 10 * std::log10(hi / all);
    check(db > -40, "drum mallet has the upper modes: C2 Wood above 880 Hz " + num(db) + " dB");
}

// 音量の差は 3 dB まで。Off でも 2 度当たりする組 (Drum の Wood) は、当たり直しの位相で変わるので 3.5 dB まで
void testLowBright(Engine& eng)
{
    for (int surf : {0, kDrumSurface, kBarSurface, kRodSurface})
        for (int m = 0; m < kNumMallets; ++m) {
            Engine::Params p;
            p.surface = surf;
            p.mallet = m;
            p.shape = surf == kDrumSurface ? 0.5f : 0.f;
            bool same = true, up = true;
            int hits[2] {};
            double lvl = 0, gain[2] {};
            for (int note : {24, 36, 48, 59, 60, 84}) {
                std::vector<float> x[2];
                for (int b = 0; b < 2; ++b) {
                    p.lowBright = float(b);
                    eng.allSoundOff();
                    x[b] = play(eng, p, 0.5, [&](double t) { if (t == 0) eng.noteOn(note, 0.8f); });
                    hits[b] = std::max(hits[b], eng.maxContacts());
                }
                if (note >= 60) { same = same && x[0] == x[1]; continue; }
                // 差分は高い方を強める。差分の RMS ÷ RMS (明るさの目安) と、全体の RMS
                double r[2] {}, d[2] {};
                for (int b = 0; b < 2; ++b)
                    for (size_t i = 1; i < x[b].size(); ++i) { r[b] += std::pow(double(x[b][i]), 2); d[b] += std::pow(double(x[b][i]) - x[b][i - 1], 2); }
                const double br = 10 * std::log10(d[1] / r[1] / (d[0] / r[0])), l = 10 * std::log10(r[1] / r[0]);
                if (note != 59) up = up && br > 0;
                if (std::abs(l) > std::abs(lvl)) lvl = l;
                if (note == 36) { gain[0] = br; gain[1] = l; }
            }
            const char* sn = surf == 0 ? "plate" : surf == kDrumSurface ? "drum" : surf == kBarSurface ? "bar" : "rod";
            check(same && up && hits[1] <= std::max(1, hits[0]) && std::abs(lvl) < (hits[0] > 1 ? 3.5 : 3.0), std::string("low bright, ") + sn + " " + kMallets[m].name + ": C2 brighter by " + num(gain[0])
                      + " dB, level " + num(gain[1]) + " dB (largest " + num(lvl) + "), contacts " + std::to_string(hits[0]) + " -> " + std::to_string(hits[1]) + (same ? "" : ", C4+ CHANGED"));
        }
}

void testEffects()
{
    fx::Chain c;
    fx::Params p;
    p.chorusOn = p.flangerOn = p.delayOn = p.reverbOn = true;
    c.prepare(SR);
    c.set(p);
    auto run = [&](float in, int n) {
        float m = 0;
        for (int i = 0; i < n; ++i) { float l = in, r = in; c.process(l, r); m = std::max({m, std::abs(l), std::abs(r)}); }
        return m;
    };
    run(0.5f, SR);
    const float before = run(0.f, SR / 10);
    c.clear();
    const float after = run(0.f, SR * 3);
    check(before > 0.01f && after == 0.f, "effect tails are cleared by all sound off");
}

void testBarTune(Engine& eng, const std::string& dir)
{
    BarBuilder bb(eng, text(dir + "/tables_rod/tables.json"));
    bb.setWanted(true);
    BarCtrl got {}, other = barDefaultCtrl();
    other[1] = 0.8;
    std::vector<float> l(BLOCK), r(BLOCK);
    auto tuned = [&](int s0) { return waitFor([&] { eng.render(l.data(), r.data(), BLOCK); return bb.status().tuneSerial > s0; }); };
    int s = bb.status().tuneSerial;
    bb.requestTune(4, 10);
    const bool a = tuned(s), first = bb.takeTuned(got), again = bb.takeTuned(got);
    check(a && first && !again, "tune result is handed over once");
    s = bb.status().tuneSerial;
    bb.requestTune(3, 6);
    const bool b = tuned(s);
    bb.request(other);  // 保存される前に別の削り (プリセットの読み込みなど)
    check(b && !bb.takeTuned(got), "a profile set right after Tune is not overwritten");
    s = bb.status().tuneSerial;
    bb.requestTune(2, 4);
    waitFor([&] { eng.render(l.data(), r.data(), BLOCK); return bb.status().tuning; });
    bb.request(other);
    const bool c = waitFor([&] { eng.render(l.data(), r.data(), BLOCK); return !bb.status().busy; });
    check(c && bb.status().tuneSerial == s && !bb.takeTuned(got), "a Tune overtaken by a new profile is dropped");
}

void testShapeFailure(Engine& eng, const std::string& dir)
{
    const auto json = text(dir + "/tables/tables.json"), jsonC = text(dir + "/tables_clamped/tables.json");
    const auto flat = readAll(dir + "/tables/dome.bin"), flatC = readAll(dir + "/tables_clamped/dome.bin"), mesh = readAll(dir + "/mesh/mesh.bin");
    CustomBuilder b(eng, json, flat.data(), flat.size(), mesh.data(), mesh.size());
    b.setClampedData(jsonC, flatC.data(), flatC.size());
    auto crossed = standardOutline();
    crossed[4] = 0;
    crossed[5] = -1.5;
    check(isValidOutline(standardOutline()) && !isValidOutline(crossed), "self-crossing outline is rejected");
    std::vector<float> l(BLOCK), r(BLOCK);
    auto idle = [&] { return waitFor([&] { eng.render(l.data(), r.data(), BLOCK); return !b.status().busy; }); };
    CustomHeights h {};
    b.request(h, crossed);
    check(idle() && b.status().failed, "a failed shape is reported");
    b.setDrum(true);  // 標準の輪郭のドラム: 計算の要らない形
    b.request(h, standardOutline());
    check(idle() && !b.status().failed, "the failure notice goes away with a shape that needs no computation");
}
}  // namespace

int main(int argc, char** argv)
{
    const std::string dir = argc > 1 ? argv[1] : "../data";
    ShapeTable tab, tabC, tabR;
    tab.load(dir + "/tables", {"dome", "saddle", "gutter", "free"});
    tabC.load(dir + "/tables_clamped", {"dome", "saddle", "gutter", "free", "drum"});
    tabR.load(dir + "/tables_rod", {"bar", "straight", "fork", "triangle", "helix", "wire"});
    Engine eng;
    eng.init(tab, &tabC);
    eng.loadBowMap(text(dir + "/bowmap/bowmap.txt"));
    eng.loadBowMap(text(dir + "/bowmap/bowmap_clamped.txt"), true);
    eng.loadBowMap(text(dir + "/bowmap/bowmap_drum.txt"), true);
    eng.setRodTable(tabR);
    eng.loadRodBowMap(text(dir + "/bowmap/bowmap_rod.txt"));

    testVoices(eng);
    testStealClick(eng);
    testDrumModes(eng);
    testLowBright(eng);
    testEffects();
    eng.prepare(SR);
    testBarTune(eng, dir);
    testShapeFailure(eng, dir);
    std::printf("%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
