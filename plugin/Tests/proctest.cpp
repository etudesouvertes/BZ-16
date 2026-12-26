// プロセッサーを DAW なしで動かす試験 (ctest の proctest。失敗があれば終了コード 1)
#define NOMINMAX
#include <windows.h>
#include "../Source/PluginProcessor.h"
#include "../Source/Lang.h"
#include "../Source/PlayKeyboard.h"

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

// 画面を画像に書き出す: snap <png> <ページ> [工場プリセットの番号 (0 から)] [ja|en] [id=値,…]
// マニュアルの図にも使う (形の計算が終わるのを待ち、C4 を弾いた直後を写す)。窓は画面の外に置く
int snapshot(const juce::File& f, int page, int preset, const juce::String& lang, const juce::String& params)
{
    if (lang.isNotEmpty()) Lang::set(lang == "en" ? Lang::Id::en : Lang::Id::ja, false);  // 設定には保存しない
    auto p = make();
    if (preset >= 0) p->loadFactoryPreset(preset);
    for (const auto& kv : juce::StringArray::fromTokens(params, ",", "")) set(*p, kv.upToFirstOccurrenceOf("=", false, false).toRawUTF8(), kv.fromFirstOccurrenceOf("=", false, false).getFloatValue());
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
    run(40, true);
    pump(300);
    const auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.5f);
    ed->removeFromDesktop();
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
                        argc > 4 ? juce::String(argv[4]).getIntValue() : -1, argc > 5 ? argv[5] : "", argc > 6 ? argv[6] : "");
    if (!only.startsWith("offline")) { testKeyboard(); testBend(); testAftertouch(); testPedal(); testOldFiles(); testNewBody(4, bz16::kGongSurface, "gong"); testNewBody(5, bz16::kCombSurface, "comb"); testNewBody(6, bz16::kRebarSurface, "rebar"); testNewBody(7, bz16::kSpringSurface, "spring"); }
    if (only != "midi") testOffline(only.getTrailingIntValue());
    std::printf("%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
