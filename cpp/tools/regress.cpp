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
    // 16 音鳴っているときは、新しい音がいちばん古い音を奪って鳴る
    {
        Engine::Params p;
        p.decay = 4;
        bool a = false, b = false;
        const auto x = play(eng, p, 4, [&](double t) {
            if (!a) { a = true; for (int i = 0; i < 16; ++i) eng.noteOn(48 + i, 0.7f); }
            if (!b && t >= 1.5) { b = true; eng.noteOn(76, 0.7f); }
        });
        const double y = toneDb(x, 3.4, keyHz(76)), old = toneDb(x, 3.4, keyHz(48)), kept = toneDb(x, 3.4, keyHz(49));
        check(old < y - 20 && kept > y - 15,
              "17th note takes the oldest voice: new " + num(y) + ", oldest " + num(old) + ", next " + num(kept) + " dB");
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
    // All Notes Off で離鍵 (Release mute で止まる) / All Sound Off ですぐ無音
    for (bool sound : {false, true}) {
        Engine::Params p;
        p.decay = 4;
        p.releaseMute = 1;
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
            check(b < a - 25, "all notes off releases the keys: " + num(a) + " -> " + num(b) + " dB");
        }
    }
    // ペダルを踏んでいる間は離鍵しない (Release mute がかからない)。戻すと離鍵する
    {
        Engine::Params p;
        p.decay = 4;
        p.releaseMute = 1;
        bool up = false, off = false;
        const auto x = play(eng, p, 4, [&](double t) {
            if (t == 0) { eng.setSustain(true); eng.noteOn(48, 0.7f); }
            if (!off && t >= 0.2) { off = true; eng.noteOff(48); }
            if (!up && t >= 2) { up = true; eng.setSustain(false); }
        });
        const double a = toneDb(x, 0.3, keyHz(48)), b = toneDb(x, 1.4, keyHz(48)), c = toneDb(x, 3.4, keyHz(48));
        check(b > a - 6 && c < b - 40, "the pedal holds a released note until it is lifted: " + num(a) + " -> " + num(b) + " -> " + num(c) + " dB");
    }
}

// 奪われた音が急に切れてクリックにならない。大きな低音 1 つと、ごく弱い 15 音を鳴らし、ごく弱い 17 音目で低音を奪う。
// 奪った前後 20 ms の、約 6 kHz より上 (4 階差分) のピークを、低音のピークとの比で見る
void testStealClick(Engine& eng)
{
    struct Case { const char* name; int surface; float shape; int note; };
    const Case cases[] = {{"plate C2", 0, 0.f, 36}, {"plate C4", 0, 0.f, 60}, {"dome C3", 0, 1.f, 48}, {"drum C2", kDrumSurface, 0.5f, 36}, {"drum C4", kDrumSurface, 0.5f, 60},
                          {"bar C2", kBarSurface, 1.f, 36}, {"rod C4", kRodSurface, 0.f, 60}};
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

// 同じ鍵の音が残っているうちに Snare・Kettle・Air (縁を固定した板では Morph も) を変えても、次の打鍵は今の値・鍵盤の音程で鳴る。
// 2 打目だけの音 (1 打目だけの音との差) を、残っている音のない所で叩いた音と比べる。変えていなければ、同じボイスを叩き直す
void testRestrike(Engine& eng)
{
    struct Case { const char* name; int surf; float Engine::Params::*x; float a, b; };
    const Case cases[] = {{"Drum, Snare 0 -> 1", kDrumSurface, &Engine::Params::snare, 0, 1}, {"Drum, Snare 1 -> 0", kDrumSurface, &Engine::Params::snare, 1, 0},
                          {"Drum, Kettle 0 -> 1", kDrumSurface, &Engine::Params::kettle, 0, 1}, {"Drum, Air 1 -> 0", kDrumSurface, &Engine::Params::air, 1, 0},
                          {"clamped Dome, Morph 0 -> 1", 0, &Engine::Params::shape, 0, 1}};
    for (const auto& c : cases) {
        std::vector<float> x[3];
        int voices[2] {};
        for (int w = 0; w < 3; ++w) {  // 0 = 2 回叩く、1 = 1 打目だけ、2 = 2 打目だけ
            Engine::Params p;
            p.surface = c.surf;
            p.edge = 1;
            if (c.surf == kDrumSurface) p.shape = 0.5f;
            p.*c.x = c.a;
            eng.allSoundOff();
            int n = 0;
            x[w] = play(eng, p, 2, [&](double t) {
                if (n == 0 && t >= 0) { if (w != 2) eng.noteOn(60, 0.7f); ++n; }
                if (n == 1 && t >= 0.2) { if (w == 0) { eng.noteOn(60, 0.7f); voices[0] = eng.activeVoices(); } else if (w == 1) eng.noteOn(60, 0.7f); ++n; }
                if (n == 2 && t >= 0.4) { p.*c.x = c.b; eng.setParams(p); ++n; }
                if (n == 3 && t >= 1.2) { if (w != 1) eng.noteOn(60, 0.7f); if (w == 0) voices[1] = eng.activeVoices(); ++n; }
            });
        }
        double e = 0, r = 0;
        for (size_t i = size_t(1.2 * SR); i < x[0].size(); ++i) { e += std::pow(double(x[0][i]) - x[1][i] - x[2][i], 2); r += std::pow(double(x[2][i]), 2); }
        const double err = 10 * std::log10(e / r + 1e-20);
        check(err < -40 && voices[0] == 1 && voices[1] == 2, std::string("restrike after a change, ") + c.name + ": " + num(err) + " dB from a fresh hit, voices "
              + std::to_string(voices[0]) + " -> " + std::to_string(voices[1]));
    }
}

// ゴング: 同時に 4 枚、同じ鍵は同じ板に重ねる、クリックなし、止める操作、Bloom、サンプルレートによる音量
void testGong(Engine& eng)
{
    Engine::Params p;
    p.surface = kGongSurface;
    p.shape = 1;
    p.material = 2;
    auto rms = [](const std::vector<float>& x, double a, double b) {
        double e = 0;
        for (size_t i = size_t(a * SR); i < size_t(b * SR); ++i) e += double(x[i]) * x[i];
        return 10 * std::log10(e / ((b - a) * SR) + 1e-20);
    };
    // 6 kHz より上 (4 階差分) のピーク。急に切れるとここに出る
    auto click = [](const std::vector<float>& x, double a, double b) {
        double m = 1e-12;
        for (size_t i = size_t(a * SR) + 2; i + 2 < std::min(x.size(), size_t(b * SR)); ++i)
            m = std::max(m, std::abs(double(x[i - 2]) - 4.0 * x[i - 1] + 6.0 * x[i] - 4.0 * x[i + 1] + x[i + 2]) / 16);
        return 20 * std::log10(m);
    };
    {
        int most = 0, n = 0;
        play(eng, p, 0.6, [&](double t) { if (t >= 0.05 * n && n < 9) eng.noteOn(36 + 5 * n++, 0.8f); most = std::max(most, eng.activeVoices()); });
        const int end = eng.activeVoices();
        n = 0;
        play(eng, p, 0.4, [&](double t) { if (t >= 0.05 * n && n < 5) { eng.noteOn(48, 0.5f); ++n; } });
        check(end == 4 && most <= 8 && eng.activeVoices() == 1, "at most 4 gongs, one per key: 9 keys -> " + std::to_string(end) + ", 5 hits on a key -> " + std::to_string(eng.activeVoices()));
    }
    {   // Bloom 0 で大きな音を、ごく弱い 4 音で奪う (崩れた音はもともと高域が多いので見分けられない)
        auto q = p;
        q.shape = 0;
        q.mallet = 1;
        int n = 0;
        const auto x = play(eng, q, 1, [&](double t) {
            if (n == 0) { eng.noteOn(36, 1.f); ++n; }
            if (n == 1 && t >= 0.5) { for (int i = 0; i < 4; ++i) eng.noteOn(90 + i, 1e-5f); ++n; }
        });
        const double before = click(x, 0.45, 0.5), at = click(x, 0.5, 0.55), lv = rms(x, 0.45, 0.5), after = rms(x, 0.55, 0.6);
        check(at < std::max(before + 6, lv - 60) && after < lv - 50, "no click when a gong is stolen: " + num(lv) + " dB, highs " + num(before) + " -> " + num(at) + ", gone " + num(after));
    }
    {   // 離鍵 (Release mute)、ペダル、CC120
        auto q = p;
        q.releaseMute = 1;
        for (int mode = 0; mode < 3; ++mode) {
            int n = 0;
            const auto x = play(eng, q, 1.6, [&](double t) {
                if (n == 0) { if (mode == 1) eng.setSustain(true); eng.noteOn(48, 0.8f); ++n; }
                if (n == 1 && t >= 0.5) { if (mode == 2) eng.allSoundOff(); else eng.noteOff(48); ++n; }
                if (n == 2 && t >= 1.0) { eng.setSustain(false); ++n; }
            });
            const double a = rms(x, 0.4, 0.5), b = rms(x, 0.8, 1.0), c = rms(x, 1.4, 1.6);
            check(c < a - 60 && (mode == 1 ? b > a - 12 : b < a - 40), std::string(mode == 0 ? "gong release mute: " : mode == 1 ? "gong under the pedal: " : "gong all sound off: ") + num(a) + " / " + num(b) + " / " + num(c) + " dB");
        }
    }
    {   // Bloom: 強く叩くと後から高い音がふくらむ。Bloom 0 ではふくらまない。LFO・ピッチベンドで動かし続けても発散しない
        auto swell = [&](float k) {
            auto q = p;
            q.shape = k;
            const auto x = play(eng, q, 1.5, [&](double t) { if (t == 0) eng.noteOn(36, 1.f); });
            return click(x, 0.8, 1.2) - click(x, 0.05, 0.1);
        };
        const double a = swell(1), b = swell(0);
        check(a > b + 10, "the bloom swells the highs after the hit: " + num(a) + " dB, without it " + num(b) + " dB");
        // LFO と低いモードの共振、大きく上げたベンド (どちらも以前は増え続けた)
        for (float semis : {0.f, 2.f, 24.f}) {
            auto q = p;
            q.shape = 0.5f;
            q.lfoDepth = 0.5f;
            q.lfoRate = 10;
            q.decay = 4;
            const auto x = play(eng, q, 4, [&](double t) {
                if (t == 0) for (int n : {24, 30, 60, 84}) eng.noteOn(n, 1.f);
                q.pitchBend = float(semis * std::sin(6.283 * 3 * t));
                eng.setParams(q);
            });
            bool ok = true;
            for (float v : x) ok = ok && std::isfinite(v);
            check(ok && rms(x, 3, 4) < rms(x, 0, 1) + 3, "LFO and bend of " + num(semis) + " st on the gong stay bounded: " + num(rms(x, 0, 1)) + " -> " + num(rms(x, 3, 4)) + " dB");
        }
    }
    {   // 96 kHz のホストでは半分のレートで動かして補間する。同じ音量になる
        auto level = [&](double rate) {
            eng.prepare(rate);
            eng.setParams(p);
            std::vector<float> x(size_t(rate * 1.024) / BLOCK * BLOCK);
            eng.noteOn(48, 0.8f);
            for (size_t i = 0; i < x.size(); i += BLOCK) eng.render(x.data() + i, BLOCK);
            double e = 0;
            for (float v : x) e += double(v) * v;
            return 10 * std::log10(e / double(x.size()));
        };
        const double a = level(48000), b = level(96000), c = level(44100);
        check(std::abs(a - b) < 1 && std::abs(a - c) < 1, "gong level at 44.1 / 48 / 96 kHz: " + num(c) + " / " + num(a) + " / " + num(b) + " dB");
    }
}

// オルゴール: 音程、同じ歯は 1 本、奪うとき・箱を替えるときに跳びがない、止める操作、動かし続けても発散しない、レートによる音量
void testComb(Engine& eng)
{
    Engine::Params p;
    p.surface = kCombSurface;
    auto rms = [](const std::vector<float>& x, double a, double b) {
        double e = 0;
        for (size_t i = size_t(a * SR); i < size_t(b * SR); ++i) e += double(x[i]) * x[i];
        return 10 * std::log10(e / ((b - a) * SR) + 1e-20);
    };
    auto click = [](const std::vector<float>& x, double a, double b) {
        double m = 1e-12;
        for (size_t i = size_t(a * SR) + 2; i + 2 < std::min(x.size(), size_t(b * SR)); ++i)
            m = std::max(m, std::abs(double(x[i - 2]) - 4.0 * x[i - 1] + 6.0 * x[i] - 4.0 * x[i + 1] + x[i + 2]) / 16);
        return 20 * std::log10(m);
    };
    {   // 音程: 弾いた歯のいちばん低いモードが鍵盤の音程 (Morph によらない)
        double worst = 0;
        for (int note : {48, 69, 84}) for (float k : {0.f, 1.f}) {
            auto q = p;
            q.shape = k;
            q.combBox = 4;
            const auto x = play(eng, q, 1.2, [&](double t) { if (t == 0) eng.noteOn(note, 0.8f); });
            const double f0 = 440 * std::exp2((note - 69) / 12.0);
            double best = -1e9, at = 0;
            for (double c = -30; c <= 30; c += 0.5) {
                const double w = 2 * 3.141592653589793 * f0 * std::exp2(c / 1200) / SR;
                double re = 0, im = 0;
                const size_t n0 = size_t(0.1 * SR), n1 = size_t(1.1 * SR);
                for (size_t i = n0; i < n1; ++i) {
                    const double h = 0.5 - 0.5 * std::cos(2 * 3.141592653589793 * double(i - n0) / double(n1 - n0));
                    re += h * x[i] * std::cos(w * double(i)); im += h * x[i] * std::sin(w * double(i));
                }
                if (re * re + im * im > best) { best = re * re + im * im; at = c; }
            }
            worst = std::max(worst, std::abs(at));
        }
        check(worst <= 1.5, "comb pitch within " + num(worst) + " cents");
    }
    {   // 同じ歯の弾き直しは 1 本、多すぎる音は古い順に消す
        auto q = p;
        q.unison = 8;
        int n = 0, most = 0;
        play(eng, q, 1.5, [&](double t) { if (n < 24 && t >= 0.03 * n) eng.noteOn(48 + n++, 0.7f); most = std::max(most, eng.activeVoices()); });
        const int end = eng.activeVoices();
        n = 0;
        play(eng, p, 1, [&](double t) { if (n < 6 && t >= 0.1 * n) { eng.noteOn(60, 0.7f); ++n; } });
        check(end == 64 && most <= 96 && eng.activeVoices() == 1, "at most 64 teeth: " + std::to_string(end) + " (" + std::to_string(most) + "), 6 plucks on a key -> " + std::to_string(eng.activeVoices()));
    }
    {   // 箱を替える (Morph・LFO はそのまま)。鳴っている低い音に高い成分の跳びが出ない (移り変わりなしだと -58 dB)
        int n = 0;
        auto q = p;
        q.hardness = 0;
        const auto x = play(eng, q, 2, [&](double t) {
            if (t == 0) eng.noteOn(48, 1.f);
            if (n < 5 && t >= 0.8 + 0.2 * n) { q.combBox = n; eng.setParams(q); ++n; }
        });
        check(click(x, 0.79, 1.9) < -95, "no click when the box changes: highs " + num(click(x, 0.6, 0.79)) + " -> " + num(click(x, 0.79, 1.9)) + " dB");
    }
    {
        auto q = p;
        q.releaseMute = 1;
        for (int mode = 0; mode < 3; ++mode) {
            int n = 0;
            const auto x = play(eng, q, 1.6, [&](double t) {
                if (n == 0) { if (mode == 1) eng.setSustain(true); eng.noteOn(60, 0.8f); ++n; }
                if (n == 1 && t >= 0.5) { if (mode == 2) eng.allSoundOff(); else eng.noteOff(60); ++n; }
                if (n == 2 && t >= 1.0) { eng.setSustain(false); ++n; }
            });
            const double a = rms(x, 0.4, 0.5), b = rms(x, 0.8, 1.0), c = rms(x, 1.4, 1.6);
            check(c < a - 60 && (mode == 1 ? b > a - 15 : b < a - 40), std::string(mode == 0 ? "comb release mute: " : mode == 1 ? "comb under the pedal: " : "comb all sound off: ") + num(a) + " / " + num(b) + " / " + num(c) + " dB");
        }
    }
    {
        auto q = p;
        q.shape = 0.5f; q.lfoDepth = 0.5f; q.lfoRate = 10; q.decay = 4; q.combBox = 3; q.unison = 2; q.pin = 1;
        const auto x = play(eng, q, 4, [&](double t) {
            if (t == 0) for (int n : {24, 60, 96, 120}) eng.noteOn(n, 1.f);
            q.pitchBend = float(24 * std::sin(6.283 * 3 * t));
            eng.setParams(q);
        });
        bool ok = true;
        for (float v : x) ok = ok && std::isfinite(v);
        check(ok && rms(x, 3, 4) < rms(x, 0, 1), "LFO and bend on the comb stay bounded: " + num(rms(x, 0, 1)) + " -> " + num(rms(x, 3, 4)) + " dB");
    }
    {
        auto level = [&](double rate) {
            eng.prepare(rate);
            eng.setParams(p);
            std::vector<float> x(size_t(rate * 1.024) / BLOCK * BLOCK);
            eng.noteOn(72, 0.8f);
            for (size_t i = 0; i < x.size(); i += BLOCK) eng.render(x.data() + i, BLOCK);
            double e = 0;
            for (float v : x) e += double(v) * v;
            return 10 * std::log10(e / double(x.size()));
        };
        const double a = level(48000), b = level(96000), c = level(44100);
        check(std::abs(a - b) < 0.5 && std::abs(a - c) < 0.5, "comb level at 44.1 / 48 / 96 kHz: " + num(c) + " / " + num(a) + " / " + num(b) + " dB");
    }
}

// 鉄筋の束: 1 束だけ、同じ鍵は叩き直し、クリックなし、止める操作、締めると短くなる、動かし続けても発散しない、離すと終わる、レートによる音量
void testSpring(Engine& eng)
{
    Engine::Params p;
    p.surface = kSpringSurface;
    p.material = 1;
    p.shape = 0.5f;
    auto rms = [](const std::vector<float>& x, double a, double b) {
        double e = 0;
        for (size_t i = size_t(a * SR); i < size_t(b * SR); ++i) e += double(x[i]) * x[i];
        return 10 * std::log10(e / ((b - a) * SR) + 1e-20);
    };
    auto finite = [](const std::vector<float>& x, float limit) {
        for (float v : x) if (!std::isfinite(v) || std::abs(v) > limit) return false;
        return true;
    };
    {   // 8 音まで。同じ鍵は同じばねを叩き直す
        int n = 0;
        play(eng, p, 0.6, [&](double t) { if (n < 14 && t >= 0.03 * n) eng.noteOn(40 + n++, 0.8f); });
        const int many = eng.activeVoices();
        n = 0;
        play(eng, p, 0.6, [&](double t) { if (n < 14 && t >= 0.03 * n) { eng.noteOn(48, 0.8f); ++n; } });
        check(many == 8 && eng.activeVoices() == 1, "8 springs at most: " + std::to_string(many) + ", the same key hits one spring again: " + std::to_string(eng.activeVoices()));
    }
    {   // 奪われたばねが消えるときの跳び: 小さく叩いた 9 音目までの、隣のサンプルとの差
        double jump[2];
        for (int steal = 0; steal < 2; ++steal) {
            auto q = p;
            q.shape = 0;
            q.mallet = 1;
            int n = 0;
            const auto x = play(eng, q, 0.8, [&](double t) {
                if (n == 0) { for (int i = 0; i < 8; ++i) eng.noteOn(30 + i, 0.9f); ++n; }
                if (n == 1 && t >= 0.5) { if (steal) for (int i = 0; i < 4; ++i) eng.noteOn(60 + i, 1e-4f); ++n; }
            });
            jump[steal] = 0;
            for (size_t i = size_t(0.49 * SR); i < size_t(0.54 * SR); ++i) jump[steal] = std::max(jump[steal], double(std::abs(x[i + 1] - x[i])));
        }
        check(jump[1] < 1.2 * jump[0] + 1e-5, "no click when springs are stolen: " + num(1e4 * jump[0]) + " -> " + num(1e4 * jump[1]) + " (1e-4)");
    }
    for (int mode = 0; mode < 3; ++mode) {  // 離鍵 (Release mute)、ペダル、CC120
        auto q = p;
        q.releaseMute = 1;
        int n = 0;
        const auto x = play(eng, q, 1, [&](double t) {
            if (n == 0) { if (mode == 1) eng.setSustain(true); eng.noteOn(60, 1.f); ++n; }
            if (n == 1 && t >= 0.1) { if (mode == 2) eng.allSoundOff(); else eng.noteOff(60); ++n; }
            if (n == 2 && t >= 0.3) { eng.setSustain(false); ++n; }
        });
        const double a = rms(x, 0.05, 0.1), b = rms(x, 0.25, 0.3), c = rms(x, 0.7, 0.9);
        check(c < a - 30 && (mode == 1 ? b > a - 15 : b < a - 40), std::string(mode == 0 ? "spring release mute: " : mode == 1 ? "spring under the pedal: " : "spring all sound off: ") + num(a) + " / " + num(b) + " / " + num(c) + " dB");
    }
    {   // こする: 押さえている間続き、離すとやめる
        auto q = p;
        q.shape = 0;
        q.scrape = 1;
        q.decay = 0.25f;
        double lv[2];
        for (int off = 0; off < 2; ++off) {
            int n = 0;
            const auto x = play(eng, q, 3, [&](double t) { if (n == 0) { eng.noteOn(60, 0.8f); ++n; } if (off && n == 1 && t >= 0.5) { eng.noteOff(60); ++n; } });
            lv[off] = rms(x, 2, 2.8) - rms(x, 0.1, 0.5);
        }
        check(lv[0] > -8 && lv[1] < lv[0] - 15, "a scrape goes on while held and stops on release: " + num(lv[0]) + " / " + num(lv[1]) + " dB");
    }
    {   // 叩き続けながら Morph・ベンドを大きく動かす。離したら終わる
        auto q = p;
        q.lfoDepth = 0.5f; q.lfoRate = 10;
        int n = 0;
        const auto x = play(eng, q, 40.1, [&](double t) {
            if (t < 10 && t >= 0.12 * n) { eng.noteOn(48 + 5 * (n % 3), 1.f); ++n; }
            q.pitchBend = t < 20 ? float(24 * std::sin(6.283 * 3 * t)) : 0.f;
            eng.setParams(q);
        });
        check(finite(x, 4.f) && std::abs(rms(x, 5, 10) - rms(x, 0, 5)) < 6 && rms(x, 15, 20) < rms(x, 5, 10) && rms(x, 39, 40) < -90 && eng.activeVoices() == 0,
              "a roll with LFO and bend stays even and ends: " + num(rms(x, 0, 5)) + " / " + num(rms(x, 5, 10)) + " / " + num(rms(x, 15, 20)) + " / " + num(rms(x, 39, 40)) + " dB, " + std::to_string(eng.activeVoices()) + " voices");
    }
    {   // 大きさ・鍵盤の端・マレット・こするの全部で鳴り、値が壊れない
        bool ok = true;
        double lo = 1e9, hi = -1e9;
        for (int s = 0; s < kNumSprings; ++s) for (int m = 0; m <= kNumMallets; ++m) for (int note : {0, 36, 71, 127}) {
            auto q = p;
            q.springShape = s; q.mallet = std::min(m, kNumMallets - 1); q.scrape = m == kNumMallets ? 0.3f : 0.f; q.hardness = 1;
            const auto x = play(eng, q, 0.4, [&](double t) { if (t == 0) eng.noteOn(note, 1.f); });
            ok = ok && finite(x, 1.f);
            lo = std::min(lo, rms(x, 0, 0.39)); hi = std::max(hi, rms(x, 0, 0.39));
        }
        check(ok && hi - lo < 20, "every spring, mallet and key sounds: " + num(lo) + " to " + num(hi) + " dB");
    }
    {
        double lv[4];
        const double rates[] = {48000, 96000, 44100, 192000};
        for (int i = 0; i < 4; ++i) {
            eng.prepare(rates[i]);
            eng.setParams(p);
            std::vector<float> x(size_t(rates[i] * 0.5) / BLOCK * BLOCK);
            for (int note = 40; note < 72; note += 8) eng.noteOn(note, 0.6f);
            for (size_t k = 0; k < x.size(); k += BLOCK) eng.render(x.data() + k, BLOCK);
            double e = 0;
            for (float v : x) e += double(v) * v;
            lv[i] = 10 * std::log10(e / double(x.size()));
        }
        check(std::abs(lv[0] - lv[1]) < 1 && std::abs(lv[0] - lv[2]) < 1 && std::abs(lv[0] - lv[3]) < 1, "spring level at 44.1 / 48 / 96 / 192 kHz: " + num(lv[2]) + " / " + num(lv[0]) + " / " + num(lv[1]) + " / " + num(lv[3]) + " dB");
    }
}
void testRebar(Engine& eng)
{
    Engine::Params p;
    p.surface = kRebarSurface;
    p.material = 1;
    auto rms = [](const std::vector<float>& x, double a, double b) {
        double e = 0;
        for (size_t i = size_t(a * SR); i < size_t(b * SR); ++i) e += double(x[i]) * x[i];
        return 10 * std::log10(e / ((b - a) * SR) + 1e-20);
    };
    {   // 前の束は 5ms で消える。和音で押しても 1 束
        int n = 0, most = 0;
        const auto x = play(eng, p, 1, [&](double t) {
            if (n < 6 && t >= 0.02 * n) eng.noteOn(48 + 5 * n++, 0.8f);
            if (n == 6 && t >= 0.2) { for (int k : {40, 52, 60, 67}) eng.noteOn(k, 1e-5f); ++n; }
            most = std::max(most, eng.activeVoices());
        });
        check(eng.activeVoices() <= 1 && most <= 3 && rms(x, 0.21, 0.25) < rms(x, 0.15, 0.2) - 20, "one bundle at a time: " + std::to_string(eng.activeVoices()) + " (" + std::to_string(most) + "), the one before is gone: "
              + num(rms(x, 0.15, 0.2)) + " -> " + num(rms(x, 0.21, 0.25)) + " dB");
    }
    {   // 離鍵 (Release mute)、ペダル、CC120
        auto q = p;
        q.releaseMute = 1;
        for (int mode = 0; mode < 3; ++mode) {
            int n = 0;
            const auto x = play(eng, q, 0.8, [&](double t) {
                if (n == 0) { if (mode == 1) eng.setSustain(true); eng.noteOn(48, 1.f); ++n; }
                if (n == 1 && t >= 0.1) { if (mode == 2) eng.allSoundOff(); else eng.noteOff(48); ++n; }
                if (n == 2 && t >= 0.3) { eng.setSustain(false); ++n; }
            });
            const double a = rms(x, 0.05, 0.1), b = rms(x, 0.25, 0.3), c = rms(x, 0.6, 0.8);
            check(c < a - 45 && (mode == 1 ? b > a - 30 : b < a - 35), std::string(mode == 0 ? "rebar release mute: " : mode == 1 ? "rebar under the pedal: " : "rebar all sound off: ") + num(a) + " / " + num(b) + " / " + num(c) + " dB");
        }
    }
    {   // 締めると早く消える
        double lv[2];
        for (int k = 0; k < 2; ++k) { auto q = p; q.shape = float(k); const auto x = play(eng, q, 0.5, [&](double t) { if (t == 0) eng.noteOn(48, 0.8f); }); lv[k] = rms(x, 0.15, 0.3) - rms(x, 0, 0.05); }
        check(lv[1] < lv[0] - 3, "a tighter bundle rings shorter: " + num(lv[0]) + " -> " + num(lv[1]) + " dB");
    }
    {   // 30 秒叩き続けながら Morph・ベンドを大きく動かす。離したら終わる
        auto q = p;
        q.shape = 0.5f; q.lfoDepth = 0.5f; q.lfoRate = 10;
        int n = 0;
        const auto x = play(eng, q, 36, [&](double t) {
            if (t < 30 && t >= 0.12 * n) { eng.noteOn(48, 1.f); ++n; }
            if (t >= 30 && n > 0) { eng.noteOff(48); n = -1; }
            q.pitchBend = t < 30 ? float(24 * std::sin(6.283 * 3 * t)) : 0.f;
            eng.setParams(q);
        });
        bool ok = true;
        for (float v : x) ok = ok && std::isfinite(v);
        check(ok && std::abs(rms(x, 25, 30) - rms(x, 0, 5)) < 3 && rms(x, 35, 36) < -90, "a 30 s roll with LFO and bend stays even and ends after release: " + num(rms(x, 0, 5)) + " / " + num(rms(x, 25, 30)) + " / " + num(rms(x, 35, 36)) + " dB");
    }
    {   // 本数・鍵盤の端・ハンマーの全部で鳴り、値が壊れない
        bool ok = true;
        double lo = 1e9, hi = -1e9;
        for (int s = 0; s < kNumRebarShapes; ++s) for (int m = 0; m < kNumMallets; ++m) for (int note : {0, 36, 71, 127}) {
            auto q = p;
            q.rebarShape = s; q.mallet = m; q.hardness = 1; q.shape = 0.4f;
            const auto x = play(eng, q, 0.3, [&](double t) { if (t == 0) eng.noteOn(note, 1.f); });
            for (float v : x) ok = ok && std::isfinite(v) && std::abs(v) < 1;
            lo = std::min(lo, rms(x, 0, 0.29)); hi = std::max(hi, rms(x, 0, 0.29));
        }
        check(ok && hi - lo < 20, "every bundle, hammer and key sounds: " + num(lo) + " to " + num(hi) + " dB");
    }
    {
        auto level = [&](double rate) {
            eng.prepare(rate);
            eng.setParams(p);
            double e = 0;
            size_t n = 0;
            for (int note = 40; note < 80; note += 4) {  // 1 音ごとのばらつきが大きいので平均で比べる
                std::vector<float> x(size_t(rate * 0.3) / BLOCK * BLOCK);
                eng.noteOn(note, 0.8f);
                for (size_t i = 0; i < x.size(); i += BLOCK) eng.render(x.data() + i, BLOCK);
                for (float v : x) e += double(v) * v;
                n += x.size();
            }
            return 10 * std::log10(e / double(n));
        };
        const double a = level(48000), b = level(96000), c = level(44100);
        check(std::abs(a - b) < 1 && std::abs(a - c) < 1, "rebar level at 44.1 / 48 / 96 kHz: " + num(c) + " / " + num(a) + " / " + num(b) + " dB");
    }
}

void testEffects()
{
    fx::Chain c;
    fx::Params p;
    p.driveOn = p.chorusOn = p.flangerOn = p.delayOn = p.reverbOn = true;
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

// 歪み: 折り返し・大きさ・極端な値
void testDrive()
{
    constexpr double pi = 3.14159265358979;
    for (int rate : {44100, 48000, 96000, 192000}) {
        fx::Chain c;
        fx::Params p;
        p.driveOn = true;
        p.driveAmount = 36;
        p.driveTone = 20000;
        c.prepare(rate);
        c.set(p);
        // 1 秒分がちょうど整数周期の 5001 Hz。倍音 (奇数倍) でない所に出る成分が折り返し
        std::vector<double> x(static_cast<size_t>(rate));
        for (int i = 0; i < 2 * rate; ++i) {
            float l = float(0.15 * std::sin(2 * pi * 5001.0 * i / rate)), r = l;
            c.process(l, r);
            if (i >= rate) x[size_t(i - rate)] = l;
        }
        auto amp = [&](int hz) {
            const double k = 2 * std::cos(2 * pi * hz / rate);
            double s1 = 0, s2 = 0;
            for (double v : x) { const double s = v + k * s1 - s2; s2 = s1; s1 = s; }
            return 2 * std::sqrt(std::max(0.0, s1 * s1 + s2 * s2 - k * s1 * s2)) / rate;
        };
        const double f0 = amp(5001);
        double alias = 0;
        for (int n = 3; n < 400; n += 2) {  // 倍音が折り返して来る所
            int f = int((long long)(n) * 5001 % rate);
            if (f > rate / 2) f = rate - f;
            if (n * 5001 < rate / 2 || f > 18000 || f < 20) continue;
            alias = std::max(alias, amp(f));
        }
        const double db = 20 * std::log10(alias / f0 + 1e-12);
        check(db < -60, "drive aliasing at " + num(rate / 1000.0) + " kHz: " + num(db) + " dB");
    }
    // Drive・Mix を端まで動かしながら大きな音を通す。モノラルの音は左右同じまま
    fx::Chain c;
    fx::Params p;
    p.driveOn = true;
    c.prepare(SR);
    float m = 0;
    bool same = true, finite = true;
    for (int i = 0; i < SR * 4; ++i) {
        if (i % 64 == 0) {
            p.driveAmount = float(24 + 24 * std::sin(i * 1e-3));
            p.driveMix = float(0.5 + 0.5 * std::sin(i * 3e-4));
            p.driveTone = i / 6400 % 2 ? 500.f : 20000.f;
            c.set(p);
        }
        float l = float(4 * std::sin(i * i * 1e-7)), r = l;
        c.process(l, r);
        finite = finite && std::isfinite(l);
        same = same && l == r;
        m = std::max(m, std::abs(l));
    }
    check(finite && same && m < 6, "drive stays bounded while its knobs move: peak " + num(m));
    // Drive 0 dB・Tone 最大なら、小さい音はほぼそのまま
    p.driveAmount = 0;
    p.driveMix = 1;
    p.driveTone = 20000;
    c.set(p);
    double a = 0, b = 0;
    for (int i = 0; i < SR; ++i) {
        const float in = float(0.05 * std::sin(2 * pi * 440 * i / SR));
        float l = in, r = in;
        c.process(l, r);
        if (i > SR / 2) { a += double(in) * in; b += double(l) * l; }
    }
    check(std::abs(10 * std::log10(b / a)) < 0.2, "drive at 0 dB keeps the level: " + num(10 * std::log10(b / a)) + " dB");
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
// 計算結果のファイル (ShapeCache.h): 条件の違い・壊れたファイル・上限
void testShapeFiles()
{
    namespace sc = shapecache;
    const auto dir = std::filesystem::temp_directory_path() / ("bz16-regress-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    sc::Entry e, r;
    e.nx = e.ny = 10; e.modes = 4; e.steps = 3; e.flatF0 = 200;
    e.blob.assign(size_t(102 * 12), 1.f);
    CustomHeights h {}, h2 {};
    h[0] = 0.1234; h2[0] = 0.1235;
    auto o = standardOutline();
    sc::Key k, x;
    check(sc::makeKey(h, o, false, false, 7, k), "a shape rounded to the saved digits can be stored");
    h2[1] = 0.12345;
    check(!sc::makeKey(h2, o, false, false, 7, x), "a shape with more digits is not stored");
    h2[1] = 0;
    sc::Folder f;
    check(!f.save(k, e) && !f.load(k, r), "nothing is stored without a folder");
    f.set(dir);
    check(f.save(k, e) && f.load(k, r) && r.blob == e.blob && r.flatF0 == e.flatF0 && r.nx == 10, "a stored shape is read back");
    int hits = 0;
    auto other = [&](const sc::Key& q) { if (f.load(q, r)) ++hits; };
    sc::makeKey(h2, o, false, false, 7, x); other(x);  // 高さ
    sc::makeKey(h, o, false, true, 7, x); other(x);    // 縁
    sc::makeKey(h, o, true, true, 7, x); other(x);     // ドラムヘッド
    sc::makeKey(h, o, false, false, 8, x); other(x);   // 元のデータ
    x = k; ++x.version; other(x);                      // 計算方法の版
    // 名前だけ合っていて中身が別の形のもの
    std::filesystem::copy_file(dir / sc::Folder::fileName(k), dir / sc::Folder::fileName(x));
    other(x);
    check(hits == 0, "a shape stored for other conditions is not used");
    sc::Entry bad = e;
    bad.blob[500] = std::numeric_limits<float>::quiet_NaN();
    f.save(k, bad);
    check(!f.load(k, r), "a table with NaN is not used");
    // 上限: 3 つ分。最後に使ったものは残る
    std::filesystem::remove_all(dir);
    const auto one = sizeof(sc::Header) + e.blob.size() * sizeof(float);
    f.set(dir, 3 * one);
    sc::Key ks[5];
    for (int i = 0; i < 5; ++i) {
        h[0] = 0.1 * (i + 1);
        sc::makeKey(h, o, false, false, 7, ks[i]);
        if (i == 3) f.load(ks[0], r);  // 0 を使う
        f.save(ks[i], e);
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
    }
    check(f.load(ks[0], r) && !f.load(ks[1], r) && !f.load(ks[2], r) && f.load(ks[3], r) && f.load(ks[4], r), "the least recently used shapes are removed over the limit");
    std::filesystem::remove_all(dir);
}

// 縁を固定した低い板をフェルトで弱く叩くと、接触が 0.1 秒を超える。50ms で打ち切ると力が急に切れて、本当のピークより 30 dB 以上大きいクリックが出ていた
void testLongContact(Engine& eng)
{
    for (int note : {24, 30, 36}) {
        Engine::Params p;
        p.edge = 1;
        p.shape = 1;
        p.mallet = 1;
        p.hardness = 0;
        bool hit = false;
        const auto x = play(eng, p, 0.4, [&](double) { if (!hit) eng.noteOn(note, 0.1f); hit = true; });
        float m = 0;
        for (float v : x) m = std::max(m, std::abs(v));
        const double db = 20 * std::log10(m + 1e-12);
        check(db < -75, "a soft mallet stays in contact until it leaves the plate, note " + std::to_string(note) + ": peak " + num(db) + " dBFS");
    }
}

// 高いサンプルレート (768k まで): Rebar・Spring は 1/div のレートで動かして補間する (以前は 397k から配列の外に書いた)
void testHighRates(Engine& eng)
{
    for (int surface : {kRebarSurface, kSpringSurface})
        for (double rate : {48000.0, 192000.0, 384000.0, 705600.0, 768000.0}) {
            Engine::Params p;
            p.surface = surface;
            p.springShape = 1;
            eng.prepare(rate);
            eng.setParams(p);
            eng.noteOn(60, 0.7f);
            std::vector<float> l(size_t(rate * 0.2)), r(l.size());
            for (size_t i = 0; i < l.size(); i += 256) eng.render(l.data() + i, r.data() + i, int(std::min<size_t>(256, l.size() - i)));
            double e = 0;
            for (float v : l) e += double(v) * v;
            const double db = 10 * std::log10(e / double(l.size()) + 1e-20);
            check(std::isfinite(db) && db > -60 && db < -5, std::string(surface == kRebarSurface ? "rebar" : "spring") + " at " + num(rate / 1000) + " kHz: RMS " + num(db) + " dB");
        }
}

// エフェクトの長さのつまみを動かしてもプツッと鳴らない。ディレイは 2 秒より長い Sync (60 BPM 未満の 1/2) もそのままの長さ
void testEffectTimes()
{
    auto jump = [](int what, bool move) {  // 200Hz を通したときの 2 階差分の最大 (dB)
        fx::Chain c;
        fx::Params p;
        if (what < 2) { p.reverbOn = true; p.reverbMix = 1; }
        else { p.flangerOn = true; p.flangerMix = 1; p.flangerDepth = p.flangerFeedback = 0; p.flangerAutoGain = false; }
        c.prepare(SR);
        c.set(p);
        double m = 0;
        float a = 0, b = 0;
        for (int i = 0; i < SR * 4; ++i) {
            if (i % 256 == 0) {
                const float u = move ? std::clamp(float(i - 2 * SR) / SR, 0.f, 1.f) : 0.f;
                if (what == 0) p.reverbPreDelay = 0.02f + 0.1f * u;
                else if (what == 1) p.reverbSize = 0.3f + 0.5f * u;
                else p.flangerManual = 2 + 6 * u;
                c.set(p);
            }
            float l = 0.1f * std::sin(6.2831853f * float(i % (SR / 200)) / float(SR / 200)), r = l;
            c.process(l, r);
            if (i > SR * 3 / 2) m = std::max(m, std::abs(double(l) - 2 * a + b));
            b = a;
            a = l;
        }
        return 20 * std::log10(m + 1e-12);
    };
    const char* names[] = {"reverb pre-delay", "reverb size", "flanger manual"};
    for (int w = 0; w < 3; ++w) {
        const double still = jump(w, false), moving = jump(w, true);
        check(moving < still + 12, std::string("no clicks while moving ") + names[w] + ": " + num(still) + " -> " + num(moving) + " dB");
    }
    fx::Chain c;
    fx::Params p;
    p.delayOn = true;
    p.delayMix = 1;
    p.delayFeedback = 0;
    p.delaySeconds = fx::delaySyncBeats(1) * 60 / 40;  // 1/2、40 BPM = 3 秒
    c.prepare(SR);
    c.set(p);
    int at = -1;
    float best = 0;
    for (int i = 0; i < SR * 4 + 1000; ++i) {
        float l = i == SR ? 1.f : 0.f, r = l;
        c.process(l, r);
        if (i > SR + 100 && std::abs(l) > best) { best = std::abs(l); at = i - SR; }
    }
    check(std::abs(at - 3 * SR) < 5, "delay sync 1/2 at 40 BPM: " + num(1000.0 * at / SR) + " ms");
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
    eng.setRodTable(tabR);
    const auto air = readAll(dir + "/tables_clamped/drum_air.bin");
    eng.setDrumAir(reinterpret_cast<const float*>(air.data()), air.size() / sizeof(float));
    const auto gong = readAll(dir + "/gong/disc.bin");
    check(eng.setGongTable(gong.data(), gong.size()), "gong table loads");
    const auto bundle = readAll(dir + "/rebar/bundle.bin"), rest = readAll(dir + "/rebar/rest.bin");
    check(eng.setRebarTables(bundle.data(), bundle.size(), rest.data(), rest.size()), "rebar tables load");
    const auto coils = readAll(dir + "/spring/coils.bin");
    check(eng.setSpringTable(coils.data(), coils.size()), "spring table loads");

    testVoices(eng);
    testStealClick(eng);
    testDrumModes(eng);
    testLowBright(eng);
    testRestrike(eng);
    testGong(eng);
    testComb(eng);
    testRebar(eng);
    testSpring(eng);
    testEffects();
    testDrive();
    testEffectTimes();
    testLongContact(eng);
    testHighRates(eng);
    eng.prepare(SR);
    testShapeFiles();
    testBarTune(eng, dir);
    testShapeFailure(eng, dir);
    std::printf("%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
