// プロセッサーを DAW なしで動かす試験 (ctest の proctest。失敗があれば終了コード 1)
#include "../Source/PluginProcessor.h"

#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

namespace {
constexpr int SR = 48000, BLOCK = 256;
int failures = 0;

void check(bool ok, const juce::String& what)
{
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.toRawUTF8());
    std::fflush(stdout);
    if (!ok) ++failures;
}
juce::String num(double x) { return juce::String(x, 1); }
double keyHz(double note) { return 261.63 * std::pow(2.0, (note - 60) / 12.0); }

void set(BZ16Processor& p, const char* id, float v)
{
    auto* rp = p.apvts.getParameter(id);
    rp->setValueNotifyingHost(rp->convertTo0to1(v));
}

struct Event { double t; juce::MidiMessage m; };

// sec 秒鳴らす (左)
std::vector<float> play(BZ16Processor& p, double sec, const std::vector<Event>& ev)
{
    std::vector<float> out;
    juce::AudioBuffer<float> buf(2, BLOCK);
    const int total = int(sec * SR) / BLOCK * BLOCK;
    for (int i = 0; i < total; i += BLOCK) {
        juce::MidiBuffer midi;
        for (const auto& e : ev)
            if (const int at = int(e.t * SR); at >= i && at < i + BLOCK) midi.addEvent(e.m, at - i);
        buf.clear();
        p.processBlock(buf, midi);
        out.insert(out.end(), buf.getReadPointer(0), buf.getReadPointer(0) + BLOCK);
    }
    return out;
}

// a 秒から 0.5 秒の、周波数 f の成分 (dB)
double toneDb(const std::vector<float>& x, double a, double f)
{
    const int n = SR / 2, o = int(a * SR);
    double re = 0, im = 0;
    for (int i = 0; i < n; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2 * juce::MathConstants<double>::pi * i / n), ph = 2 * juce::MathConstants<double>::pi * f * i / SR;
        re += x[size_t(o + i)] * w * std::cos(ph);
        im += x[size_t(o + i)] * w * std::sin(ph);
    }
    return 20 * std::log10(4 * std::sqrt(re * re + im * im) / n + 1e-12);
}
// いちばん強い成分の、ノート ref からのずれ (半音)。±26 半音を 0.02 刻みで探す
double pitchAt(const std::vector<float>& x, double a, double ref)
{
    double best = -1e9, at = 0;
    for (double s = -26; s <= 26; s += 0.1)
        if (const double d = toneDb(x, a, keyHz(ref + s)); d > best) { best = d; at = s; }
    const double c = at;
    for (double s = c - 0.1; s <= c + 0.1; s += 0.005)
        if (const double d = toneDb(x, a, keyHz(ref + s)); d > best) { best = d; at = s; }
    return at;
}
double peak(const std::vector<float>& x, double a, double b)
{
    float m = 0;
    for (size_t i = size_t(a * SR); i < std::min(x.size(), size_t(b * SR)); ++i) m = std::max(m, std::abs(x[i]));
    return double(m);
}
// 隣のサンプルとの差の最大 (跳びを調べる)
double step(const std::vector<float>& x, double a, double b)
{
    float m = 0;
    for (size_t i = size_t(a * SR) + 1; i < std::min(x.size(), size_t(b * SR)); ++i) m = std::max(m, std::abs(x[i] - x[i - 1]));
    return double(m);
}

using MM = juce::MidiMessage;
MM on(int n, float v = 0.7f) { return MM::noteOn(1, n, v); }
MM off(int n) { return MM::noteOff(1, n); }
MM cc(int c, int v) { return MM::controllerEvent(1, c, v); }
MM bend(int v) { return MM::pitchWheel(1, v); }

std::unique_ptr<BZ16Processor> make(bool offline = false)
{
    auto p = std::make_unique<BZ16Processor>();
    p->setNonRealtime(offline);
    p->prepareToPlay(SR, BLOCK);
    return p;
}

void testBend()
{
    const char* names[] = {"mallet", "bow", "feedback"};
    for (int ex = 0; ex < 3; ++ex) {
        auto p = make();
        set(*p, "exciter", float(ex));
        set(*p, "decay", 4);
        const auto x = play(*p, 6, {{0, on(60)}, {1.5, bend(16383)}, {3, bend(0)}, {4.5, bend(8192)}});
        // 叩いた音は倍音のどれがいちばん強いかが変わるので、最低モード (鍵盤の音程) の近くだけを見る
        auto at = [&](double a) {
            if (ex) return pitchAt(x, a, 60);
            double best = -1e9, r = 0;
            for (double s = -3; s <= 3; s += 0.01)
                if (const double d = toneDb(x, a, keyHz(60 + s)); d > best) { best = d; r = s; }
            return r;
        };
        const double a = at(0.9), b = at(2.4), c = at(3.9), d = at(5.4);
        check(std::abs(a) < 0.05 && std::abs(b - 2) < 0.05 && std::abs(c + 2) < 0.05 && std::abs(d) < 0.05,
              juce::String("pitch bend, ") + names[ex] + ": " + juce::String(a, 2) + " / " + juce::String(b, 2) + " / " + juce::String(c, 2) + " / "
                  + juce::String(d, 2) + " st");
        const double s0 = step(x, 1.0, 1.45), s1 = step(x, 1.49, 1.7), s2 = step(x, 2.99, 3.2);
        check(std::max(s1, s2) < 2.0 * s0, juce::String("no jump at the bend, ") + names[ex] + ": " + juce::String(s0, 4) + " -> " + juce::String(s1, 4)
                                               + " / " + juce::String(s2, 4));
    }
    for (int ex : {1, 2}) {
        for (int dir : {-1, 1}) {
            auto p = make();
            set(*p, "exciter", float(ex));
            set(*p, "bendrange", 12);
            const auto x = play(*p, 4, {{0, on(60)}, {1.5, bend(dir > 0 ? 16383 : 0)}});
            const double a = pitchAt(x, 3.4, 60), l0 = toneDb(x, 0.9, keyHz(60)), l1 = toneDb(x, 3.4, keyHz(60 + 12 * dir));
            check(std::abs(a - 12 * dir) < 0.05 && std::abs(l1 - l0) < 6 && p->sustainWarning().count == 0,
                  juce::String(ex == 1 ? "bow" : "feedback") + " follows a 12 st bend: " + juce::String(a, 2) + " st, " + num(l0) + " -> " + num(l1) + " dB");
        }
    }
    {  // 曲げたまま弾いた音は、初めから曲がった音程。CC121 で戻る。Bend range 0 では動かない
        auto p = make();
        set(*p, "exciter", 1);
        const auto x = play(*p, 4, {{0, bend(16383)}, {0.1, on(60)}, {2, cc(121, 0)}});
        const double a = pitchAt(x, 1.2, 60), b = pitchAt(x, 3.4, 60);
        check(std::abs(a - 2) < 0.05 && std::abs(b) < 0.05, "a note played while bent; reset controllers: " + juce::String(a, 2) + " / " + juce::String(b, 2) + " st");
        auto q = make();
        set(*q, "exciter", 1);
        set(*q, "bendrange", 0);
        const auto y = play(*q, 2, {{0, bend(16383)}, {0, on(60)}});
        check(std::abs(pitchAt(y, 1.4, 60)) < 0.05, "Bend range Off");
    }
}

void testPedal()
{
    {
        auto p = make();
        set(*p, "exciter", 1);
        const auto x = play(*p, 8, {{0, on(60)}, {0.5, cc(64, 127)}, {1, off(60)}, {4, cc(64, 0)}});
        const double a = toneDb(x, 3.4, keyHz(60)), b = toneDb(x, 7.4, keyHz(60));
        check(a > -30 && b < a - 25, "the pedal holds a bowed note until it is lifted: " + num(a) + " -> " + num(b) + " dB");
    }
    {  // 鍵を押さえたままなら、ペダルを戻しても続く。ペダル中の弾き直しも、押さえている間は続く
        auto p = make();
        set(*p, "exciter", 1);
        const auto x = play(*p, 5, {{0, cc(64, 127)}, {0, on(60)}, {1, off(60)}, {1.5, on(60)}, {2, cc(64, 0)}});
        check(toneDb(x, 4.4, keyHz(60)) > -30, "a key pressed again under the pedal keeps sounding after it is lifted: " + num(toneDb(x, 4.4, keyHz(60))) + " dB");
    }
    {  // Release mute のマレット
        auto run = [](bool pedal) {
            auto p = make();
            set(*p, "releasemute", 1);
            std::vector<Event> ev {{0, on(60)}, {0.3, off(60)}, {1.5, cc(64, 0)}};
            if (pedal) ev.push_back({0.1, cc(64, 127)});
            return play(*p, 2.5, ev);
        };
        const auto a = run(true), b = run(false);
        check(peak(a, 1.0, 1.4) > 1e-3 && peak(a, 2.0, 2.5) < 1e-4 && peak(b, 1.0, 1.4) < 1e-4,
              "the pedal delays Release mute: " + juce::String(peak(a, 1.0, 1.4), 5) + ", lifted " + juce::String(peak(a, 2.0, 2.5), 5) + ", no pedal "
                  + juce::String(peak(b, 1.0, 1.4), 5));
    }
    {  // DAW の停止 (CC123) は、ペダルを踏んでいても離す
        auto p = make();
        set(*p, "exciter", 1);
        const auto x = play(*p, 6, {{0, cc(64, 127)}, {0, on(60)}, {1.5, MM::allNotesOff(1)}});
        check(toneDb(x, 5.4, keyHz(60)) < toneDb(x, 0.9, keyHz(60)) - 25, "all notes off releases pedalled notes too");
    }
    {  // CC120 と reset: 残響ごと無音
        for (bool viaReset : {false, true}) {
            auto p = make();
            set(*p, "exciter", 1);
            set(*p, "reverb", 1);
            set(*p, "delay", 1);
            play(*p, 2, {{0, on(60)}});
            if (viaReset) p->reset();
            const auto x = viaReset ? play(*p, 1, {}) : play(*p, 1, {{0, MM::allSoundOff(1)}});
            check(peak(x, 0, 1) == 0.0, viaReset ? "reset() is silent, effects included" : "all sound off is silent, effects included");
        }
    }
}

double rmsDiffDb(const std::vector<float>& a, const std::vector<float>& b)
{
    double d = 0, s = 0;
    for (size_t i = 0; i < std::min(a.size(), b.size()); ++i) { d += std::pow(double(a[i]) - b[i], 2); s += double(b[i]) * b[i]; }
    return 10 * std::log10((d + 1e-30) / (s + 1e-30));
}

// 読み込んですぐのオフラインの書き出しが、計算が終わった後の音と同じか
// (part: 0 = 全部、1・2 = 半分ずつ。並べて走らせるため)
void testOffline(int part)
{
    BZ16Processor::Heights h {};
    h[0] = 1; h[5] = -0.4; h[10] = 0.6; h[15] = 0.8;
    struct Case { const char* name; std::function<void(BZ16Processor&)> set; };
    auto wide = bz16::standardOutline();
    for (int i = 0; i < 16; i += 2) wide[size_t(i)] *= 1.4;
    const std::vector<Case> cases {
        {"plate, mallet", [&](BZ16Processor& p) { set(p, "plateshape", 4); set(p, "shape", 1); p.setCustomHeights(h); }},
        {"plate, bow", [&](BZ16Processor& p) { set(p, "plateshape", 4); set(p, "shape", 1); set(p, "exciter", 1); p.setCustomHeights(h); }},
        {"plate clamped", [&](BZ16Processor& p) { set(p, "plateshape", 4); set(p, "shape", 1); set(p, "edge", 1); p.setCustomHeights(h); }},
        {"drum outline", [&](BZ16Processor& p) { set(p, "body", 1); set(p, "drumshape", 1); set(p, "shape", 0.5f); p.setCustomShape(h, wide); }},
        {"bar", [&](BZ16Processor& p) { set(p, "body", 2); set(p, "barprofile", 1); set(p, "shape", 1); auto c = bz16::barDefaultCtrl(); c[1] = 0.8; p.setBarCtrl(c); }},
        {"rod", [&](BZ16Processor& p) { set(p, "body", 3); set(p, "rodshape", 5); auto c = p.getRodCtrl(); c.kappa[3] = 20; p.setRodCtrl(c); }},
    };
    const std::vector<Event> ev {{0, on(60)}};
    for (size_t ci = 0; ci < cases.size(); ++ci) {
        if (part && int(ci % 2) != part - 1) continue;
        const auto& c = cases[ci];
        juce::MemoryBlock state;
        {
            auto p = make();
            c.set(*p);
            p->getStateInformation(state);
        }
        auto render = [&](bool offline, bool settle) {
            auto p = make(offline);
            p->setStateInformation(state.getData(), int(state.getSize()));
            // 計算が止まって 1 秒続くまで、実時間で空回しする
            for (int idle = 0, n = 0; settle && idle < 100 && n < 6000; ++n) {
                play(*p, 0.01, {});
                juce::Thread::sleep(10);
                idle = p->customStatus().busy || p->barStatus().busy || p->rodStatus().busy ? 0 : idle + 1;
            }
            auto x = play(*p, 1, ev);
            return x;
        };
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        const auto off = render(true, false);
        const double sec = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000;
        const auto ref = render(false, true), early = render(false, false);
        const double d = rmsDiffDb(off, ref), e = rmsDiffDb(early, ref);
        check(d < -60 && e > -40, juce::String("offline render waits for the shape, ") + c.name + ": " + num(d) + " dB from the finished sound (without waiting "
                                     + num(e) + "), " + num(sec) + " s");
    }
}
}  // namespace

// 画面を画像に書き出す: snap <png> <ページ> [工場プリセットの番号 (0 から)]
int snapshot(const juce::File& f, int page, int preset)
{
    auto p = make();
    if (preset >= 0) p->loadFactoryPreset(preset);
    p->editorPage = page;
    p->miniKeyboardShown = true;
    p->miniScopeShown = true;
    std::unique_ptr<juce::AudioProcessorEditor> ed(p->createEditor());
    const auto img = ed->createComponentSnapshot(ed->getLocalBounds());
    f.deleteFile();
    juce::FileOutputStream os(f);
    return os.openedOk() && juce::PNGImageFormat().writeImageToStream(img, os) ? 0 : 1;
}

// 引数: midi・offline1・offline2 (なければ全部)
int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    const juce::String only = argc > 1 ? argv[1] : "";
    if (only == "snap" && argc > 3)
        return snapshot(juce::File::getCurrentWorkingDirectory().getChildFile(juce::String(argv[2])), juce::String(argv[3]).getIntValue(),
                        argc > 4 ? juce::String(argv[4]).getIntValue() : -1);
    if (!only.startsWith("offline")) { testBend(); testPedal(); }
    if (only != "midi") testOffline(only.getTrailingIntValue());
    std::printf("%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
