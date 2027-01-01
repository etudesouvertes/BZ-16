// プロセッサーを DAW なしで動かす試験 (ctest の proctest。失敗があれば終了コード 1)
#define NOMINMAX
#include <windows.h>
#include "../Source/PluginProcessor.h"
#include "../Source/Lang.h"
#include "../Source/PlayKeyboard.h"

#include <cmath>
#include <cstdio>
#include <functional>
#include <thread>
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
// 実時間を測る検査の上限を、遅い PC で何倍かに延ばす (環境変数 BZ16_TEST_TIME_SCALE。scripts/test.ps1 が決める)
double timeScale()
{
    static const double s = juce::jmax(1.0, juce::SystemStats::getEnvironmentVariable("BZ16_TEST_TIME_SCALE", "1").getDoubleValue());
    return s;
}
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
// 鍵盤の音程 ref の近く (±3 半音) でいちばん強い成分の、ref からのずれ (半音)。
// 叩いた音は倍音のどれがいちばん強いかが変わるので、最低モード (鍵盤の音程) の近くだけを見る
double pitchAt(const std::vector<float>& x, double a, double ref)
{
    double best = -1e9, at = 0;
    for (double s = -3; s <= 3; s += 0.01)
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

double rmsDiffDb(const std::vector<float>& a, const std::vector<float>& b);

void testBend()
{
    {
        auto p = make();
        set(*p, "decay", 4);
        const auto x = play(*p, 6, {{0, on(60)}, {1.5, bend(16383)}, {3, bend(0)}, {4.5, bend(8192)}});
        const double a = pitchAt(x, 0.9, 60), b = pitchAt(x, 2.4, 60), c = pitchAt(x, 3.9, 60), d = pitchAt(x, 5.4, 60);
        check(std::abs(a) < 0.05 && std::abs(b - 2) < 0.05 && std::abs(c + 2) < 0.05 && std::abs(d) < 0.05,
              "pitch bend: " + juce::String(a, 2) + " / " + juce::String(b, 2) + " / " + juce::String(c, 2) + " / " + juce::String(d, 2) + " st");
        const double s0 = step(x, 1.0, 1.45), s1 = step(x, 1.49, 1.7), s2 = step(x, 2.99, 3.2);
        check(std::max(s1, s2) < 2.0 * s0, "no jump at the bend: " + juce::String(s0, 4) + " -> " + juce::String(s1, 4) + " / " + juce::String(s2, 4));
    }
    for (int dir : {-1, 1}) {
        auto p = make();
        set(*p, "decay", 4);
        set(*p, "bendrange", 12);
        const auto x = play(*p, 3, {{0, on(60)}, {1, bend(dir > 0 ? 16383 : 0)}});
        const double a = 12 * dir + pitchAt(x, 2, 60 + 12 * dir), l = toneDb(x, 2, keyHz(60 + 12 * dir)), l0 = toneDb(x, 2, keyHz(60));
        check(std::abs(a - 12 * dir) < 0.05 && l > l0 + 20, "a 12 st bend: " + juce::String(a, 2) + " st, " + num(l) + " dB (" + num(l0) + " dB left at the key)");
    }
    {  // 曲げたまま弾いた音は、初めから曲がった音程。CC121 で戻る。Bend range 0 では動かない
        auto p = make();
        set(*p, "decay", 4);
        const auto x = play(*p, 4, {{0, bend(16383)}, {0.1, on(60)}, {2, cc(121, 0)}});
        const double a = pitchAt(x, 1.2, 60), b = pitchAt(x, 3.4, 60);
        check(std::abs(a - 2) < 0.05 && std::abs(b) < 0.05, "a note played while bent; reset controllers: " + juce::String(a, 2) + " / " + juce::String(b, 2) + " st");
        auto q = make();
        set(*q, "bendrange", 0);
        const auto y = play(*q, 2, {{0, bend(16383)}, {0, on(60)}});
        check(std::abs(pitchAt(y, 1.4, 60)) < 0.05, "Bend range Off");
    }
}

// アフタータッチ → Morph
void testAftertouch()
{
    auto press = [](int v) { return MM::channelPressureChange(1, v); };
    auto poly = [](int n, int v) { return MM::aftertouchChange(1, n, v); };
    auto run = [](double sec, const std::vector<Event>& ev) {
        auto p = make();
        set(*p, "decay", 4);
        set(*p, "edge", 1);  // 縁を固定した板は、曲げると最低モードが大きく上がる
        return play(*p, sec, ev);
    };
    {
        const auto x = run(5, {{0, on(60)}, {1.5, press(127)}, {3, press(0)}});
        const double a = toneDb(x, 0.9, keyHz(60)), b = toneDb(x, 2.4, keyHz(60)), c = toneDb(x, 4.4, keyHz(60));
        // 曲げている間は音が高くなって早く減衰するので、戻った後は少し小さい
        check(b < a - 60 && c > a - 20 && std::abs(pitchAt(x, 4.4, 60)) < 0.05, "aftertouch bends the plate and releases it: " + num(a) + " / " + num(b) + " / " + num(c) + " dB at the key pitch");
        const double s0 = step(x, 0.02, 0.5), s1 = step(x, 1.49, 1.7), s2 = step(x, 2.99, 3.2);
        check(std::max(s1, s2) < s0, "no jump at the aftertouch: " + juce::String(s0, 4) + " -> " + juce::String(s1, 4) + " / " + juce::String(s2, 4));
    }
    {
        const auto x = run(3, {{0, on(60)}, {1, press(127)}}), w = run(3, {{0, on(60)}, {1, cc(1, 127)}}), y = run(3, {{0, on(60)}, {1, poly(60, 127)}});
        const double dx = rmsDiffDb(x, w), dy = rmsDiffDb(y, w);
        check(dx < -20 && dy < -20, "full aftertouch sounds like the full mod wheel: channel " + num(dx) + " dB, poly " + num(dy) + " dB");
    }
    {  // ポリは押した鍵だけ: 2 音を重ねた音 = 1 音ずつの音の和
        auto both = run(2, {{0, on(48)}, {0, on(67)}, {0.5, poly(48, 100)}});
        const auto a = run(2, {{0, on(48)}, {0.5, poly(48, 100)}}), b = run(2, {{0, on(67)}});
        for (size_t i = 0; i < both.size(); ++i) both[i] -= a[i];
        check(rmsDiffDb(both, b) < -50, "poly aftertouch leaves the other key alone: " + num(rmsDiffDb(both, b)) + " dB");
    }
    {  // CC121 と reset、次の打鍵では押し込みが残らない
        const auto x = run(4, {{0, on(60)}, {1, press(127)}, {1, poly(60, 127)}, {2, cc(121, 0)}});
        check(toneDb(x, 3.4, keyHz(60)) > toneDb(x, 0.4, keyHz(60)) - 12, "reset controllers clears the aftertouch");
        const auto y = run(3, {{0, on(60)}, {0.5, poly(60, 127)}, {1, on(60)}});
        check(toneDb(y, 2.2, keyHz(60)) > -60, "a new hit starts without poly aftertouch: " + num(toneDb(y, 2.2, keyHz(60))) + " dB");
    }
}

// 弓・フィードバックを使っていた以前の曲とプリセットは、マレットで鳴る
void testOldFiles()
{
    auto render = [](BZ16Processor& p) { return play(p, 1, {{0, on(60)}}); };
    auto ref = make();
    const auto x = render(*ref);
    {
        auto p = make();
        set(*p, "shape", 0.7f);
        set(*p, "drive", 1.f);  // エフェクトのない古いファイルでは Off に戻る
        const auto f = juce::File::createTempFile("bz16");
        const auto text = [](const char* extra) {
            return juce::String("{\"format\":\"BZ-16 preset\",\"version\":1,\"params\":{") + extra + "\"shape\":0.0}}";
        };
        f.replaceWithText(text("\"exciter\":\"Bow\",\"bowmode\":\"High\",\"pressure\":3.0,\"speed\":0.5,\"bowx\":3.0,\"bowy\":1.0,"));
        const auto err = p->loadPreset(f);
        f.deleteFile();
        check(err.isEmpty() && rmsDiffDb(render(*p), x) < -100, "an old bow preset loads and plays with the mallet");
    }
    {
        juce::MemoryBlock mb;
        ref->getStateInformation(mb);
        auto xml = juce::AudioProcessor::getXmlFromBinary(mb.getData(), int(mb.getSize()));
        for (auto [id, v] : {std::pair {"exciter", 1.0}, std::pair {"bowmode", 2.0}, std::pair {"pressure", 3.0}, std::pair {"bowx", 1.0}}) {
            auto* e = xml->createNewChildElement("PARAM");
            e->setAttribute("id", id);
            e->setAttribute("value", v);
        }
        juce::AudioProcessor::copyXmlToBinary(*xml, mb);
        auto p = make();
        p->setStateInformation(mb.getData(), int(mb.getSize()));
        const double d = rmsDiffDb(render(*p), x);
        p->getStateInformation(mb);
        xml = juce::AudioProcessor::getXmlFromBinary(mb.getData(), int(mb.getSize()));
        check(d < -100 && xml->getChildByAttribute("id", "exciter") == nullptr && xml->getChildByAttribute("id", "volume") != nullptr,
              "an old bow project opens and plays with the mallet: " + num(d) + " dB");
    }
}

void testPedal()
{
    auto run = [](double sec, const std::vector<Event>& ev) {
        auto p = make();
        set(*p, "releasemute", 1);
        return play(*p, sec, ev);
    };
    {
        const auto a = run(2.5, {{0, on(60)}, {0.1, cc(64, 127)}, {0.3, off(60)}, {1.5, cc(64, 0)}}), b = run(2.5, {{0, on(60)}, {0.3, off(60)}});
        check(peak(a, 1.0, 1.4) > 1e-3 && peak(a, 2.0, 2.5) < 1e-4 && peak(b, 1.0, 1.4) < 1e-4,
              "the pedal delays Release mute: " + juce::String(peak(a, 1.0, 1.4), 5) + ", lifted " + juce::String(peak(a, 2.0, 2.5), 5) + ", no pedal "
                  + juce::String(peak(b, 1.0, 1.4), 5));
    }
    {  // 鍵を押さえたままなら、ペダルを戻しても続く。ペダル中の弾き直しも、押さえている間は続く
        const auto x = run(2.5, {{0, cc(64, 127)}, {0, on(60)}, {0.5, off(60)}, {0.8, on(60)}, {1.2, cc(64, 0)}});
        check(peak(x, 2.0, 2.4) > 1e-3, "a key pressed again under the pedal keeps ringing after it is lifted: " + juce::String(peak(x, 2.0, 2.4), 5));
    }
    {  // DAW の停止 (CC123) は、ペダルを踏んでいても離す
        const auto x = run(2.5, {{0, cc(64, 127)}, {0, on(60)}, {1, MM::allNotesOff(1)}});
        check(peak(x, 0.7, 1.0) > 1e-3 && peak(x, 2.0, 2.5) < 1e-4, "all notes off releases pedalled notes too");
    }
    {  // CC120 と reset: 残響ごと無音
        for (bool viaReset : {false, true}) {
            auto p = make();
            set(*p, "decay", 4);
            set(*p, "reverb", 1);
            set(*p, "delay", 1);
            play(*p, 1, {{0, on(60)}});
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
        {"plate", [&](BZ16Processor& p) { set(p, "plateshape", 4); set(p, "shape", 1); p.setCustomHeights(h); }},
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
            for (int idle = 0, n = 0; settle && idle < 100 && n < 6000 * timeScale(); ++n) {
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

// 形を計算している途中でプロセッサーを消しても、計算の終わりを待たずにすぐ終わるか (DAW でトラックを消したとき)
void testDestroy()
{
    BZ16Processor::Heights h {};
    h[0] = 1; h[5] = -0.4; h[10] = 0.6; h[15] = 0.8;
    auto wide = bz16::standardOutline();
    for (int i = 0; i < 16; i += 2) wide[size_t(i)] *= 1.4;
    struct Case { const char* name; std::function<void(BZ16Processor&)> set; };
    const std::vector<Case> cases {
        {"plate", [&](BZ16Processor& p) { set(p, "plateshape", 4); set(p, "shape", 1); p.setCustomHeights(h); }},
        {"plate outline", [&](BZ16Processor& p) { set(p, "plateshape", 4); set(p, "shape", 1); p.setCustomShape(h, wide); }},
        {"drum outline", [&](BZ16Processor& p) { set(p, "body", 1); set(p, "drumshape", 1); set(p, "shape", 0.5f); p.setCustomShape(h, wide); }},
        {"bar tune", [&](BZ16Processor& p) { set(p, "body", 2); set(p, "barprofile", 1); p.requestBarTune(3.5, 9); }},
        {"rod", [&](BZ16Processor& p) { set(p, "body", 3); set(p, "rodshape", 5); auto c = p.getRodCtrl(); c.kappa[3] = 20; p.setRodCtrl(c); }},
    };
    for (const auto& c : cases) {
        double worst = 0;
        int worstAt = 0, busy = 0;
        for (int wait : {0, 20, 100, 300, 1000, 2500}) {  // 準備・試し鳴らし・仕上げの、いろいろな所で消す
            auto p = make();
            c.set(*p);
            if (wait > 0) play(*p, 0.02, {});  // 縁・ドラムヘッドの切り替えを作る側に伝える
            auto isBusy = [&] { return p->customStatus().busy || p->barStatus().busy || p->rodStatus().busy; };
            if (wait > 0) juce::Thread::sleep(wait);
            else  // 計算が始まったところ (Rod は約 25ms で終わるので、決まった時間を待つ方法では計算中に当たらないことがある)
                for (const auto t = juce::Time::getMillisecondCounter(); !isBusy() && juce::Time::getMillisecondCounter() - t < 1000 * timeScale();) juce::Thread::yield();
            if (isBusy()) ++busy;
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            p.reset();
            const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
            if (ms > worst) { worst = ms; worstAt = wait; }
        }
        check(busy > 0 && worst < 500 * timeScale(), juce::String("destroy while calculating, ") + c.name + ": " + num(worst) + " ms at worst (after "
                                           + juce::String(worstAt) + " ms), busy " + juce::String(busy) + "/6");
    }
}

// 計算済みの形: 工場プリセットは埋め込んだ表、描いた形は PC に保存した表で、計算を待たずに同じ音で鳴る
void testShapeCache()
{
    using File = juce::File;
    const auto dir = File::getSpecialLocation(File::tempDirectory).getChildFile("bz16-cache-" + juce::Uuid().toString());
    auto files = [&](const char* pat) { return dir.findChildFiles(File::findFiles, false, pat); };
    auto settle = [](BZ16Processor& p) {  // 計算が止まるまでの時間 (秒)
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        auto last = t0;
        while (juce::Time::getMillisecondCounterHiRes() - last < 250) {  // 縁・ドラムヘッドの切り替えは 0.1 秒ごとに見る
            play(p, 0.01, {});
            if (p.customStatus().busy) last = juce::Time::getMillisecondCounterHiRes();
            juce::Thread::sleep(2);
        }
        return (last - t0) / 1000;
    };

    {  // 工場プリセット: どれも計算しない
        double worst = 0;
        juce::String at;
        int preview = 0, failed = 0;
        auto p = make();
        for (int i = 0; i < p->factoryPresets().size(); ++i) {
            p->loadFactoryPreset(i);
            const double s = settle(*p);
            if (s > worst) { worst = s; at = p->factoryPresets()[i].name; }
            const auto st = p->customStatus();
            if (st.preview || st.previewSeconds > 0) ++preview;
            if (st.failed) ++failed;
        }
        check(worst < 1.5 * timeScale() && !preview && !failed, "factory presets need no calculation: " + juce::String(worst, 2) + " s at worst (" + at + ")");
    }

    BZ16Processor::Heights h {};
    h[0] = 1; h[5] = -0.4;
    auto wide = bz16::standardOutline();
    for (int i = 0; i < 16; i += 2) wide[size_t(i)] *= 1.3;
    auto run = [&](const std::function<void(BZ16Processor&)>& setup, double& sec) {
        auto p = make(true);
        setup(*p);
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        play(*p, 0.01, {});  // オフラインなので、形ができるまで待つ
        sec = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000;
        return play(*p, 1, {{0.1, on(60)}});
    };
    auto plate = [&](BZ16Processor& p) { set(p, "plateshape", 4); set(p, "shape", 1); p.setCustomShape(h, wide); };
    auto flat = [&](BZ16Processor& p) { set(p, "plateshape", 4); p.setCustomShape({}, wide); };
    auto clamped = [&](BZ16Processor& p) { set(p, "edge", 1); set(p, "plateshape", 4); set(p, "shape", 1); p.setCustomHeights(h); };
    auto drum = [&](BZ16Processor& p) { set(p, "body", 1); set(p, "drumshape", 1); set(p, "shape", 0.5f); p.setCustomShape({}, wide); };
    struct Case { const char* name; std::function<void(BZ16Processor&)> set; };
    double a = 0, b = 0, c = 0;
    int want = 0;
    for (const auto& k : std::vector<Case> {{"plate", plate}, {"flat plate", flat}, {"clamped plate", clamped}, {"drum", drum}}) {
        BZ16Processor::setShapeCacheFolder({});
        const auto ref = run(k.set, a);
        BZ16Processor::setShapeCacheFolder(dir);
        const auto first = run(k.set, b);  // 計算して保存する
        const auto again = run(k.set, c);  // 読むだけ
        check(ref == first && first == again && b > 1 && c < timeScale() && c < b / 2 && files("*.bzshape").size() == ++want,
              juce::String("stored shape sounds the same, ") + k.name + ": " + num(a) + " s, " + num(b) + " s, then " + juce::String(c, 2) + " s");
    }

    // 平らな板 (計算が短い) のファイルを壊しても、計算し直して同じ音で鳴り、ファイルも直る
    BZ16Processor::setShapeCacheFolder({});
    const auto ref = run(flat, a);
    BZ16Processor::setShapeCacheFolder(dir);
    dir.deleteRecursively();
    run(flat, a);
    const auto f = files("*.bzshape")[0];
    juce::MemoryBlock good;
    f.loadFileAsData(good);
    for (const char* how : {"truncated", "damaged", "empty"}) {
        auto bad = good;
        if (how[0] == 't') bad.setSize(good.getSize() / 2);
        else if (how[0] == 'e') bad.setSize(0);
        else static_cast<char*>(bad.getData())[good.getSize() / 2] ^= 1;
        f.replaceWithData(bad.getData(), bad.getSize());
        const auto x = run(flat, b);
        juce::MemoryBlock now;
        f.loadFileAsData(now);
        check(x == ref && b > 1 && now == good, juce::String(how) + " file is calculated again and repaired: " + num(b) + " s");
    }

    // 同じ形を 3 つが同時に計算して保存する
    dir.deleteRecursively();
    {
        std::vector<std::unique_ptr<BZ16Processor>> ps;
        for (int i = 0; i < 3; ++i) { ps.push_back(make()); flat(*ps.back()); }
        for (auto& p : ps) settle(*p);
        juce::MemoryBlock now;
        if (files("*.bzshape").size() == 1) files("*.bzshape")[0].loadFileAsData(now);
        check(now == good && files("*.tmp").isEmpty(), "three plug-ins can store the same shape at once");
    }

    // 計算の途中で消しても、途中の結果は残らない
    dir.deleteRecursively();
    {
        auto p = make();
        plate(*p);
        for (int i = 0; i < 2000 * timeScale() && !p->customStatus().preview; ++i) { play(*p, 0.01, {}); juce::Thread::sleep(5); }
        const bool previewing = p->customStatus().preview;
        p.reset();
        check(previewing && files("*").isEmpty(), "nothing is stored when the plug-in is removed half way");
    }

    // 書けない場所 (同じ名前のファイルがある) でも鳴る
    dir.deleteRecursively();
    dir.replaceWithText("x");
    check(run(flat, b) == ref && dir.loadFileAsString() == "x", "an unwritable folder does not stop the sound");
    dir.deleteFile();
    BZ16Processor::setShapeCacheFolder({});
}

// ゴング・オルゴール: 保存して読み込んでも同じ音で鳴る
// 画面の鍵盤: PC キーの 2 段、オクターブの移動、フォーカスを失ったとき、プロジェクトへの保存
void testKeyboard()
{
    juce::MidiKeyboardState st;
    PlayKeyboard k(st);
    juce::String down;
    k.isKeyDown = [&](juce::juce_wchar c) { return down.containsChar(c); };
    auto sounding = [&] { juce::String s; for (int n = 0; n < 128; ++n) if (st.isNoteOn(1, n)) s << n << " "; return s.trim(); };
    auto press = [&](const char* keys) { down = keys; k.keyStateChanged(true); return sounding(); };
    const auto low = press("zs/"), high = press("q2p"), same = press(",q"), one = press("q");
    check(low == "60 61 76" && high == "72 73 88" && same == "72" && one == "72", "PC keys: Z row " + low + ", Q row " + high + ", a note shared by both rows " + same + " / " + one);
    k.setPcOctave(4);
    const auto moved = sounding();
    const auto lower = press("z");
    k.focusLost(juce::Component::focusChangedDirectly);
    check(moved.isEmpty() && lower == "48" && sounding().isEmpty(), "PC keys are released when the octave or the focus changes: " + lower);
    k.setPcOctave(99);
    check(k.getPcOctave() == 8 && press("p") == "124", "the highest PC key octave: " + sounding());
    juce::MemoryBlock mb;
    auto a = make(), b = make();
    a->pcKeyOctave = 3;
    a->getStateInformation(mb);
    b->setStateInformation(mb.getData(), int(mb.getSize()));
    check(b->pcKeyOctave == 3 && !b->apvts.state.hasProperty("pcKeyOctave"), "the PC key octave comes back with the project");
}
// アルペジエーター: 鳴る音の順と時刻、入り切り、ペダルと Latch、DAW の拍、バイパス、保存
struct FakeHost : juce::AudioPlayHead {
    double bpm = 120, ppq = 0;
    bool playing = false;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo i;
        i.setBpm(bpm);
        i.setPpqPosition(ppq);
        i.setIsPlaying(playing);
        return i;
    }
};
// 音の立ち上がり (秒)。0.1 秒で消える板を使い、直前 10 ms の何倍にもなった所を拾う
std::vector<double> onsets(const std::vector<float>& x)
{
    std::vector<double> t;
    const int w = SR / 1000;
    std::vector<double> e;
    for (size_t i = 0; i + size_t(w) <= x.size(); i += size_t(w)) {
        double m = 0;
        for (int k = 0; k < w; ++k) m = std::max(m, double(std::abs(x[i + size_t(k)])));
        e.push_back(m);
    }
    for (size_t i = 0; i < e.size(); ++i) {
        double before = 1e-5;
        for (size_t k = i > 12 ? i - 12 : 0; k < i; ++k) before = std::max(before, e[k]);
        if (e[i] > 1e-3 && e[i] > 2.0 * before && (t.empty() || double(i) * 0.001 - t.back() > 0.03)) t.push_back(double(i) * 0.001);
    }
    return t;
}
juce::String list(const std::vector<double>& t) { juce::String s; for (double x : t) s << juce::String(x, 3) << " "; return s.trim(); }
bool evenly(const std::vector<double>& t, size_t count, double first, double gap)
{
    if (t.size() != count) return false;
    for (size_t i = 0; i < count; ++i) if (std::abs(t[i] - first - gap * double(i)) > 0.004) return false;
    return true;
}
std::unique_ptr<BZ16Processor> makeArp()
{
    auto p = make();
    set(*p, "arp", 1);
    set(*p, "releasemute", 1);
    set(*p, "decay", 0.25f);
    set(*p, "arprate", 1);  // 1/8 = 0.25 秒 (120 BPM)
    return p;
}
void testArp()
{
    {  // Up: C3・E3・G3 を押すと、0.25 秒ごとに下から
        auto p = makeArp();
        const auto x = play(*p, 1.6, {{0, on(55)}, {0, on(48)}, {0, on(52)}, {1.4, off(48)}, {1.4, off(52)}, {1.4, off(55)}});
        const auto t = onsets(x);
        check(evenly(t, 6, 0, 0.25), "arp: a step every 1/8 at the Tempo knob: " + list(t));
        juce::String order;
        bool ok = t.size() == 6;
        const int want[] = {48, 52, 55, 48, 52, 55};
        for (size_t i = 0; ok && i < 6; ++i) {
            // 立ち上がりから 0.12 秒の窓で、3 つの音のどれがいちばん強いか
            int best = 0;
            double bd = -1e9;
            for (int n : {48, 52, 55}) {
                double re = 0, im = 0;
                const int o = int((t[i] + 0.01) * SR), len = SR * 12 / 100;
                for (int k = 0; k < len && o + k < int(x.size()); ++k) {
                    const double w = 0.5 - 0.5 * std::cos(2 * juce::MathConstants<double>::pi * k / len), ph = 2 * juce::MathConstants<double>::pi * keyHz(n) * k / SR;
                    re += x[size_t(o + k)] * w * std::cos(ph);
                    im += x[size_t(o + k)] * w * std::sin(ph);
                }
                if (re * re + im * im > bd) { bd = re * re + im * im; best = n; }
            }
            order << best << " ";
            ok = best == want[i];
        }
        check(ok, "arp: Up plays the notes from the lowest: " + order);
    }
    {  // 休みのステップ、長さ、強さ
        auto p = makeArp();
        set(*p, "arplen", 4);
        set(*p, "arps2", 0);
        set(*p, "arpv3", 30);
        const auto x = play(*p, 1.4, {{0, on(48)}});
        const auto t = onsets(x);
        const double loud = peak(x, 0, 0.1), soft = peak(x, 0.5, 0.6), again = peak(x, 1.0, 1.1);
        check(t.size() == 4 && std::abs(t[1] - 0.5) < 0.004 && std::abs(t[2] - 0.75) < 0.004 && std::abs(t[3] - 1.0) < 0.004 && soft < 0.6 * loud && again > 0.7 * loud,
              "arp: rest, velocity and length: " + list(t) + ", peaks " + juce::String(loud, 3) + " / " + juce::String(soft, 3) + " / " + juce::String(again, 3));
    }
    {  // 離すと止まる。ペダルと Latch では続く
        const std::vector<Event> tap {{0, on(48)}, {0.4, off(48)}};
        auto a = makeArp(), b = makeArp(), c = makeArp();
        set(*b, "arplatch", 1);
        const auto ta = onsets(play(*a, 1.4, tap)), tb = onsets(play(*b, 1.4, tap));
        const auto tc = onsets(play(*c, 1.6, {{0, cc(64, 127)}, {0, on(48)}, {0.4, off(48)}, {1.1, cc(64, 0)}}));
        check(evenly(ta, 2, 0, 0.25) && evenly(tb, 6, 0, 0.25) && evenly(tc, 5, 0, 0.25),
              "arp: release " + juce::String(int(ta.size())) + ", latch " + juce::String(int(tb.size())) + ", pedal " + juce::String(int(tc.size())) + " notes");
        // DAW の停止 (CC123) で Latch も止まる
        auto d = makeArp();
        set(*d, "arplatch", 1);
        const auto td = onsets(play(*d, 1.6, {{0, on(48)}, {0.1, off(48)}, {0.6, cc(123, 0)}}));
        check(evenly(td, 3, 0, 0.25), "arp: All Notes Off stops a latched chord: " + list(td));
    }
    {  // 弾いている途中の入り切り: 入れるとアルペジオ、切ると押さえている鍵がじかに鳴り、離せば止まる
        auto p = makeArp();
        set(*p, "arp", 0);
        auto x = play(*p, 0.5, {{0, on(48)}});
        const auto t0 = onsets(x);
        set(*p, "arp", 1);
        const auto t1 = onsets(play(*p, 1, {}));
        set(*p, "arp", 0);
        const auto y = play(*p, 1.5, {{0.5, off(48)}});
        check(t0.size() == 1 && t1.size() >= 3 && peak(y, 0, 0.1) > 0.01 && peak(y, 1, 1.5) < 1e-3 * std::max(1e-9, peak(y, 0, 0.1)) + 1e-4,
              "arp: switched on and off while a key is held: " + juce::String(int(t1.size())) + " notes, then " + juce::String(peak(y, 0, 0.1), 3) + " -> " + juce::String(peak(y, 1, 1.5), 5));
    }
    {  // DAW の再生中は曲の拍に合わせる (100 BPM の 1/8 = 0.3 秒。0.1 秒で押しても、次の拍 0.3 秒から)
        auto p = makeArp();
        FakeHost host;
        host.bpm = 100;
        host.playing = true;
        p->setPlayHead(&host);
        juce::AudioBuffer<float> buf(2, BLOCK);
        std::vector<float> x;
        for (int i = 0; i < int(1.1 * SR); i += BLOCK) {
            juce::MidiBuffer midi;
            if (i <= SR / 10 && SR / 10 < i + BLOCK) midi.addEvent(on(48), SR / 10 - i);
            host.ppq = double(i) / SR * host.bpm / 60;
            p->processBlock(buf, midi);
            x.insert(x.end(), buf.getReadPointer(0), buf.getReadPointer(0) + BLOCK);
        }
        p->setPlayHead(nullptr);
        const auto t = onsets(x);
        check(evenly(t, 3, 0.3, 0.3), "arp: locked to the beat of the DAW: " + list(t));
    }
    {  // バイパス中に離した鍵を取りこぼさない
        auto p = makeArp();
        play(*p, 0.3, {{0, on(48)}});
        juce::AudioBuffer<float> buf(2, BLOCK);
        juce::MidiBuffer midi;
        midi.addEvent(off(48), 0);
        p->processBlockBypassed(buf, midi);
        auto t = onsets(play(*p, 1, {}));
        t.erase(std::remove_if(t.begin(), t.end(), [](double x) { return x < 0.01; }), t.end());  // 初めは、止める前に鳴った音の余韻
        check(t.empty(), "arp: a key released during bypass does not keep playing: " + list(t));
    }
    {  // ポリのアフタータッチ: 並びの音 (1 オクターブ上) にも効く
        auto run = [](bool press) {
            auto p = make();
            set(*p, "arp", 1);
            set(*p, "arpoct", 1);
            set(*p, "arprate", 0);
            std::vector<Event> ev {{0, on(48)}};
            if (press) ev.push_back({0.1, MM::aftertouchChange(1, 48, 127)});
            return play(*p, 1.5, ev);
        };
        const double d = rmsDiffDb(run(true), run(false));
        check(d > -30, "arp: polyphonic aftertouch reaches the pattern: " + num(d) + " dB");
    }
    {  // 保存。古いプリセットでは Off に戻る
        auto a = make(), b = make(), c = make();
        const auto f = juce::File::createTempFile("bz16");
        set(*a, "arp", 1); set(*a, "arpmode", 3); set(*a, "arpg32", 100); set(*a, "arpo5", -2); set(*a, "arps7", 0); set(*a, "arpbpm", 90);
        a->scope3D = true;
        juce::MemoryBlock mb;
        a->getStateInformation(mb);
        b->setStateInformation(mb.getData(), int(mb.getSize()));
        const auto e1 = a->savePreset(f), e2 = c->loadPreset(f);
        f.deleteFile();
        auto same = [&](BZ16Processor& q) {
            for (const char* id : {"arp", "arpmode", "arpg32", "arpo5", "arps7", "arpbpm"})
                if (std::abs(q.apvts.getRawParameterValue(id)->load() - a->apvts.getRawParameterValue(id)->load()) > 1e-4f) return false;
            return true;
        };
        check(same(*b) && same(*c) && e1.isEmpty() && e2.isEmpty(), "arp: the pattern comes back with projects and presets");
        check(b->scope3D && !c->scope3D && !b->apvts.state.hasProperty("scope3D"), "Scope 2D / 3D comes back with the project");
        c->loadFactoryPreset(0);
        check(c->apvts.getRawParameterValue("arp")->load() < 0.5f && c->apvts.getRawParameterValue("arpo5")->load() == 0.f, "arp: a preset without an arpeggiator turns it off");
        b->resetArpSteps();
        check(b->apvts.getRawParameterValue("arpg32")->load() == 50.f && b->apvts.getRawParameterValue("arps7")->load() > 0.5f && b->apvts.getRawParameterValue("arpmode")->load() == 3.f,
              "arp: Reset Steps");
    }
}
void testNewBody(int body, int surface, const char* name)
{
    juce::MemoryBlock state;
    std::vector<float> x;
    const auto f = juce::File::createTempFile("bz16");
    {
        auto p = make();
        set(*p, "body", float(body));
        set(*p, "shape", 1);
        if (body == 5) { set(*p, "combshape", 3); set(*p, "pin", 0.5f); set(*p, "unison", 2); }
        if (body == 6) { set(*p, "shape", 0.3f); set(*p, "rebarshape", 1); }
        if (body == 7) { set(*p, "shape", 0.6f); set(*p, "springshape", 2); set(*p, "scrape", 0.4f); }
        set(*p, "material", 2);
        p->getStateInformation(state);
        check(p->savePreset(f).isEmpty(), juce::String("a ") + name + " preset is written");
        x = play(*p, 1, {{0, on(48, 0.9f)}});
        check(peak(x, 0, 1) > 0.01 && peak(x, 0, 1) < 1, juce::String("the ") + name + " sounds: peak " + juce::String(peak(x, 0, 1), 3));
    }
    auto p = make();
    p->setStateInformation(state.getData(), int(state.getSize()));
    const double a = rmsDiffDb(play(*p, 1, {{0, on(48, 0.9f)}}), x);
    auto q = make();
    const auto err = q->loadPreset(f);
    f.deleteFile();
    const double b = rmsDiffDb(play(*q, 1, {{0, on(48, 0.9f)}}), x);
    // 強く叩いた音はわずかな丸めの差が広がるが、保存した値は同じなので同じ波形になる
    check(p->surfaceIndex() == surface && err.isEmpty() && a < -80 && b < -80, juce::String("a ") + name + " project and preset play the same: " + num(a) + " / " + num(b) + " dB");
}
}  // namespace

// 画面の処理 (タイマー・再描画) を ms ミリ秒進める
void pump(int ms)
{
    const auto end = juce::Time::getMillisecondCounter() + juce::uint32(ms);
    while (juce::Time::getMillisecondCounter() < end) {
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
        juce::Thread::sleep(2);
    }
}

// 画面を画像に書き出す: snap <png> <ページ> [工場プリセットの番号 (0 から)] [ja|en] [id=値,…,scope3D,about]
// マニュアルの図にも使う (形の計算が終わるのを待ち、C4 を弾いた直後を写す)。窓は画面の外に置く
int snapshot(const juce::File& f, int page, int preset, const juce::String& lang, const juce::String& params)
{
    if (lang.isNotEmpty()) Lang::set(lang == "en" ? Lang::Id::en : Lang::Id::ja, false);  // 設定には保存しない
    auto p = make();
    if (preset >= 0) p->loadFactoryPreset(preset);
    p->scope3D = params.contains("scope3D");  // Scope を 3D で (id の欄に scope3D と書く)
    for (const auto& kv : juce::StringArray::fromTokens(params, ",", "")) if (kv.contains("=")) set(*p, kv.upToFirstOccurrenceOf("=", false, false).toRawUTF8(), kv.fromFirstOccurrenceOf("=", false, false).getFloatValue());
    p->uiScale = 1.f;
    p->editorPage = page;
    p->miniKeyboardShown = true;
    p->miniScopeShown = true;
    std::unique_ptr<juce::AudioProcessorEditor> ed(p->createEditor());
    ed->setTopLeftPosition(-5000, -5000);
    ed->addToDesktop(0);
    ed->setVisible(true);
    juce::AudioBuffer<float> buf(2, BLOCK);
    auto run = [&](int blocks, bool note) {
        for (int i = 0; i < blocks; ++i) {
            juce::MidiBuffer midi;
            if (note && i == 0) midi.addEvent(on(60, 0.9f), 0);
            buf.clear();
            p->processBlock(buf, midi);
            if (i % 8 == 7) pump(20);
        }
    };
    run(8, false);
    pump(700);
    for (int i = 0; i < 400 && p->customStatus().busy; ++i) { run(1, false); pump(100); }
    if (p->scope3D) {  // 過去 3 秒の図なので、和音を分けて弾いてから写す
        for (int n : {48, 55, 60, 64}) {
            juce::MidiBuffer midi;
            midi.addEvent(on(n, 0.9f), 0);
            p->processBlock(buf, midi);
            for (int i = 0; i < 24; ++i) { run(6, false); pump(32); }
        }
    } else {
        run(40, true);
        pump(300);
    }
    if (params.contains("about"))  // About を開いて写す
        for (auto* c : ed->getChildComponent(0)->getChildren())
            if (auto* b = dynamic_cast<juce::TextButton*>(c); b != nullptr && b->getButtonText() == "About") b->onClick();
    const auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.5f);
    ed->removeFromDesktop();
    f.deleteFile();
    juce::FileOutputStream os(f);
    return os.openedOk() && juce::PNGImageFormat().writeImageToStream(img, os) ? 0 : 1;
}

// バイパス: 入れると短く消え、戻しても前の余韻・残響の続きは鳴らない。その間のコントローラーは受ける
void testBypass()
{
    auto p = make();
    set(*p, "decay", 4);
    set(*p, "reverb", 1);
    set(*p, "delay", 1);
    const auto before = play(*p, 0.5, {{0, on(60, 1.f)}});
    juce::AudioBuffer<float> buf(2, BLOCK);
    std::vector<float> by;
    for (int i = 0; i < 20; ++i) {
        juce::MidiBuffer midi;
        if (i == 5) { midi.addEvent(cc(1, 127), 0); midi.addEvent(bend(16383), 0); midi.addEvent(MM::channelPressureChange(1, 127), 0); }
        p->processBlockBypassed(buf, midi);
        by.insert(by.end(), buf.getReadPointer(0), buf.getReadPointer(0) + BLOCK);
    }
    const double first = std::abs(by[0]), rest = peak(by, double(BLOCK) / SR, 1), jump = step(by, 0, 1), was = step(before, 0.4, 0.5);
    check(rest == 0 && jump < 2 * was + 0.01, "bypass fades out in one block (first sample " + juce::String(first, 3) + ", then " + juce::String(rest, 6) + ")");
    check(p->wheel.load() == 1.f && p->pitchWheel.load() == 1.f && p->channelPressure.load() == 1.f, "controllers are followed during bypass");
    const auto after = play(*p, 0.5, {});
    check(peak(after, 0, 0.5) == 0, "nothing of the old sound is left after bypass: peak " + juce::String(peak(after, 0, 0.5), 6));
    check(peak(play(*p, 0.3, {{0, on(60)}}), 0, 0.3) > 0.01, "notes play again after bypass");
}

// 工場プリセットの欄: 同じものを選び直しても読み直す。名前は最後に読んだもの
void testFactoryBox()
{
    auto p = make();
    std::unique_ptr<juce::AudioProcessorEditor> ed(p->createEditor());
    ed->setTopLeftPosition(-5000, -5000);
    ed->addToDesktop(0);
    ed->setVisible(true);
    juce::ComboBox* box = nullptr;
    std::function<void(juce::Component&)> find = [&](juce::Component& c) {
        for (auto* k : c.getChildren()) {
            if (auto* b = dynamic_cast<juce::ComboBox*>(k); b && b->getTextWhenNothingSelected() == "Factory...") box = b;
            find(*k);
        }
    };
    find(*ed);
    check(box != nullptr, "the factory preset box is there");
    if (!box) return;
    box->setSelectedId(3);
    pump(400);
    const auto* q = p->apvts.getParameter("hardness");
    const float want = q->getValue();
    set(*p, "hardness", want > 0.5f ? 0.1f : 0.9f);
    box->showPopup();
    const int open = box->getSelectedId();
    juce::PopupMenu::dismissAllActiveMenus();
    box->hidePopup();
    box->setSelectedId(3);  // メニューで選んだときと同じ
    pump(100);
    check(open == 0 && q->getValue() == want, "choosing the same factory preset loads it again");
    p->loadFactoryPreset(6);  // DAW のプログラム切り替え
    pump(500);
    const int other = box->getSelectedId();
    juce::MemoryBlock mb;
    p->getStateInformation(mb);
    p->setStateInformation(mb.getData(), int(mb.getSize()));
    pump(500);
    check(other == 7 && box->getSelectedId() == 0, "the box follows program changes and is cleared by a project");
    ed->removeFromDesktop();
}

// 音を作るスレッドからのプログラム切り替え
void testProgramFromAudioThread()
{
    auto p = make();
    std::thread([&] { p->setCurrentProgram(4); }).join();
    pump(500);
    check(p->getCurrentProgram() == 4 && p->shownPreset() == 4, "a program change from the audio thread loads the preset");
    juce::MemoryBlock mb;
    p->getStateInformation(mb);
    std::thread([&] { p->setCurrentProgram(5); }).join();
    p->setStateInformation(mb.getData(), int(mb.getSize()));
    pump(500);
    check(p->shownPreset() == -1, "a pending program change does not overwrite a project loaded after it");

    // プロジェクトを開いた新しいプラグイン: 保存したときの番号を DAW が送り直しても編集した値のまま。別の番号 (最初の 0 も) は読み込む
    set(*p, "hardness", 0.123f);
    p->getStateInformation(mb);
    auto q = make();
    q->setStateInformation(mb.getData(), int(mb.getSize()));
    const auto* h = q->apvts.getParameter("hardness");
    const float edited = h->getValue();
    q->setCurrentProgram(4);
    pump(200);
    check(q->getCurrentProgram() == 4 && std::abs(edited - 0.123f) < 0.01f && h->getValue() == edited, "a project keeps its program number and its edits");
    q->setCurrentProgram(0);
    pump(200);
    check(q->shownPreset() == 0 && h->getValue() != edited, "program 1 can be chosen after opening a project");
}

// 起動直後 (プログラム 0 の名前が出る) の値は、最初の工場プリセットを選んだときと同じ
void testStartsAsFirstPreset()
{
    auto p = make(false);
    std::vector<float> before;
    for (auto* q : p->getParameters()) before.push_back(q->getValue());
    const int shown = p->shownPreset();
    const auto err = p->loadFactoryPreset(0);
    check(shown == 0, "a new instance shows the name of the first factory preset");
    juce::StringArray diff;
    for (int i = 0; i < p->getParameters().size(); ++i)
        if (auto* q = p->getParameters()[i]; std::abs(q->getValue() - before[size_t(i)]) > 1e-5f)
            diff.add(q->getName(64) + " " + q->getText(before[size_t(i)], 64) + " -> " + q->getText(q->getValue(), 64));
    check(err.isEmpty() && diff.isEmpty(), "a new instance has the same values as the first factory preset" + (diff.isEmpty() ? juce::String() : ": " + diff.joinIntoString(", ")));
}

// プリセットをアルペジエーターも含めて鳴らして書き出す: render <wav> <プリセットのファイル> <ノート,…> <押さえる秒数> <全体の秒数> [強さ]
int render(const juce::File& f, const juce::File& preset, const juce::String& notes, double hold, double total, float vel)
{
    auto p = make(true);
    if (const auto err = p->loadPreset(preset); err.isNotEmpty()) { std::printf("%s\n", err.toRawUTF8()); return 1; }
    juce::AudioBuffer<float> buf(2, BLOCK), all(2, int(total * SR) / BLOCK * BLOCK);
    const auto keys = juce::StringArray::fromTokens(notes, ",", "");
    for (int i = 0; i < all.getNumSamples(); i += BLOCK) {
        juce::MidiBuffer midi;
        const int up = int(hold * SR) / BLOCK * BLOCK;
        for (const auto& k : keys) {
            if (i == 0) midi.addEvent(on(k.getIntValue(), vel), 0);
            if (i == up) midi.addEvent(off(k.getIntValue()), 0);
        }
        buf.clear();
        p->processBlock(buf, midi);
        for (int ch = 0; ch < 2; ++ch) all.copyFrom(ch, i, buf, ch, 0, BLOCK);
    }
    f.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os = f.createOutputStream();
    if (!os) return 1;
    auto w = wav.createWriterFor(os, juce::AudioFormatWriterOptions {}.withSampleRate(SR).withNumChannels(2).withBitsPerSample(24));
    return w && w->writeFromAudioSampleBuffer(all, 0, all.getNumSamples()) ? 0 : 1;
}

// 引数: midi・offline1・offline2・destroy (なければ全部)
int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    const juce::String only = argc > 1 ? argv[1] : "";
    const auto cacheDefault = BZ16Processor::shapeCacheFolder().getFullPathName().replaceCharacter('\\', '/');
    BZ16Processor::setShapeCacheFolder({});  // PC に保存した形は使わない (いつも計算から試す。ユーザーの保存も汚さない)
    if (only == "snap" && argc > 3)
        return snapshot(juce::File::getCurrentWorkingDirectory().getChildFile(juce::String(argv[2])), juce::String(argv[3]).getIntValue(),
                        argc > 4 ? juce::String(argv[4]).getIntValue() : -1, argc > 5 ? argv[5] : "", argc > 6 ? argv[6] : "");
    if (only == "render" && argc > 6) {
        const auto cwd = juce::File::getCurrentWorkingDirectory();
        return render(cwd.getChildFile(juce::String::fromUTF8(argv[2])), cwd.getChildFile(juce::String::fromUTF8(argv[3])), argv[4], juce::String(argv[5]).getDoubleValue(),
                      juce::String(argv[6]).getDoubleValue(), argc > 7 ? juce::String(argv[7]).getFloatValue() : 0.8f);
    }
    if (only.isEmpty() || only == "destroy") testDestroy();
    if (only.isEmpty() || only == "cache") {
        check(cacheDefault.endsWith("AppData/Local/Etudes ouvertes/BZ-16/ShapeCache"), "shapes are stored in the local application data folder");
        testShapeCache();
    }
    if (only != "destroy" && only != "cache" && !only.startsWith("offline")) { testStartsAsFirstPreset(); testBypass(); testFactoryBox(); testProgramFromAudioThread(); testKeyboard(); testArp(); testBend(); testAftertouch(); testPedal(); testOldFiles(); testNewBody(4, bz16::kGongSurface, "gong"); testNewBody(5, bz16::kCombSurface, "comb"); testNewBody(6, bz16::kRebarSurface, "rebar"); testNewBody(7, bz16::kSpringSurface, "spring"); }
    if (only != "midi" && only != "destroy" && only != "cache") testOffline(only.getTrailingIntValue());
    std::printf("%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
