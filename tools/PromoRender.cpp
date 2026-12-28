// 紹介動画の書き出し (DF-8 の PromoRender と同じ考え方): 台本どおりに本物の音源と画面を動かし、コマの画像と音を書き出す。
// 使い方: BZ16_PromoRender <台本> <出力フォルダー> audio
//         BZ16_PromoRender <台本> <出力フォルダー> <始めのコマ> <終わりのコマ> [何コマごとに描くか]
//   コマは分けて同時に描ける (受け持ちの直前のプリセットの読み込みから鳴らす。場面はプリセットの読み込みで始まり、ページもそこで決める)
//   出力: frames/00000.jpg … (1920×1080、30 コマ/秒) と audio.wav (48 kHz、24 bit)
// 台本は 1 行 1 命令 (時刻は秒、座標は拡大前の画面 1320×590):
//   preset <時刻> <工場プリセットの番号 1〜>  前の音を 0.3 秒で消してから読み込む
//   on <時刻> <ノート> <強さ>  / off <時刻> <ノート>
//   cap <時刻> <大きい行>|<小さい行>        下の帯の字幕
//   gain <時刻> <dB>                       書き出す音の音量
//   sting <時刻> <dB> <番号> <ノート> <強さ>  サウンドロゴ (別の BZ-16 で 1 音鳴らして重ねる)
//   page <時刻> <1〜6>  / scope3d <時刻> <0|1>  / set <時刻> <ID> <値>
//   turn <時刻> <終わり> <ID> <つまみの名前 (空白は _)> <値>   矢印がつまみを回す (同じ名前がいくつもあれば「名前@x座標」に近いもの)
//   pick <時刻> <ID> <名前> <値>            矢印が選択・スイッチを替える
//   click <時刻> <ボタンの字>               矢印がボタン (タブなど) を押す
//   drag <時刻> <終わり> <x0> <y0> <x1> <y1>  矢印がその場所をドラッグする (本物のマウスと同じ処理を通る)
//   step <時刻> <終わり> vel|gate|oct|play <値>,…   矢印が Arp の並びをなぞる
//   logo・ending・title・list <時刻> <終わり> <行>|<行>…   画面全体に重ねる (title はマークのない ending)
//   end <時刻>
// 重ねて鳴らす・見せ方の命令 (make_promo_scrap.py):
//   ui scope                               鍵盤の代わりに Mini Scope を出す
//   mute                                   画面の BZ-16 の音は書き出さない (音は layer だけで作る)
//   layer <時刻> <名前> <番号> <dB>          音だけの BZ-16 を足す。以後 lon・loff <時刻> <名前> <ノート> [強さ]、
//                                          lset <時刻> <名前> <ID> <値>、lgain <時刻> <名前> <dB>、lturn <時刻> <終わり> <名前> <ID> <値>
//   cam <時刻> <終わり> <x> <y> <幅> <x> <y> <幅>  画面のこの範囲に寄る (始め → 終わり。次の cam まで続く)
//   hit <時刻> <強さ 0〜1>                  打撃に合わせて画面を揺らす
//   look <時刻> <0〜1>                      色を抜いて暗くする
//   black <時刻> <終わり>                   画面を黒くする (字幕は残す)
#include "../plugin/Source/PluginEditor.h"
#include <cstdio>
#include <vector>

namespace {
constexpr double SR = 48000;
constexpr int kFps = 30, kBlock = 64, W = 1320, H = 743;
int kUiH = 590;  // 横幅いっぱいに画面、下に字幕の帯 (ui scope なら変わる)
constexpr int kOutW = 1920, kOutH = 1080;
constexpr float kScale = float(kOutW) / W;
constexpr double kCut = 0.3;  // プリセットを替える前に音を消す長さ (秒)
const juce::Colour kBand(0xff14161a), kBlue(0xff6cc4ff), kAccent(Theme::accent), kInk(0xffe8e8ec), kLogoBg(0xff1b1d23);

struct Event { double t; juce::String cmd; juce::StringArray a; juce::String tail; };
struct Layer { std::unique_ptr<BZ16Processor> p; juce::String name; float gain, gainTo; juce::MidiBuffer midi; };
struct LTurn { double t0, t1; juce::String name, id, text; float from = 0, to = 0; bool started = false, done = false; };
struct Cam { double t0, t1; float a[3], b[3]; };
struct Overlay { double t0, t1; juce::String kind; juce::StringArray lines; };
struct Action {
    juce::String cmd; double t0, t1; juce::String id, name, text;
    juce::Point<float> p0, p1; std::vector<float> v;
    bool started = false, done = false; float from = 0, to = 0; int next = 0;
    juce::Component* comp = nullptr;
};
struct Sting { std::unique_ptr<BZ16Processor> p; int note; float gain; int endAt; bool started = false; float vel; };

[[noreturn]] void fail(const juce::String& s) { std::printf("%s\n", s.toRawUTF8()); std::fflush(stdout); std::exit(1); }
float ease(double x) { x = juce::jlimit(0.0, 1.0, x); return float(x * x * (3 - 2 * x)); }
float fade(double t, double a, double b, double len = 0.5) { return t < a || t > b ? 0.f : float(juce::jlimit(0.0, 1.0, juce::jmin((t - a) / len, (b - t) / len))); }

juce::RangedAudioParameter& param(BZ16Processor& p, const juce::String& id)
{
    auto* r = p.apvts.getParameter(id);
    if (!r) fail("unknown parameter: " + id);
    return *r;
}
float norm(juce::RangedAudioParameter& r, const juce::String& text)
{
    if (auto* c = dynamic_cast<juce::AudioParameterChoice*>(&r)) {
        const int i = c->choices.indexOf(text);
        if (i < 0) fail("unknown choice: " + r.getParameterID() + " " + text);
        return r.convertTo0to1(float(i));
    }
    return r.convertTo0to1(text.getFloatValue());
}

template <class F> void eachShown(juce::Component& c, const F& f)
{
    for (auto* k : c.getChildren())
        if (k->isVisible()) { f(*k); eachShown(*k, f); }
}
// 名前 (となりのラベルの字、またはボタンの字) で見えている部品を探す
juce::Component* findNamed(juce::Component& ed, const juce::String& full)
{
    const auto name = full.upToFirstOccurrenceOf("@", false, false);
    const int nearX = full.contains("@") ? full.fromFirstOccurrenceOf("@", false, false).getIntValue() : -1;
    juce::Component* best = nullptr;
    double bestD = 1e9;
    // 同じ名前のタブとスイッチ (Arp) があるので、押すボタンを先に探す (「@x座標」があればつまみだけ)
    if (nearX < 0) {
    eachShown(ed, [&](juce::Component& c) { if (auto* b = dynamic_cast<juce::TextButton*>(&c); b && b->getButtonText() == name && !best) best = b; });
    if (best) return best;
    eachShown(ed, [&](juce::Component& c) { if (auto* b = dynamic_cast<juce::Button*>(&c); b && b->getButtonText() == name && !best) best = b; });
    if (best) return best;
    }
    juce::Component* label = nullptr;
    eachShown(ed, [&](juce::Component& c) { if (auto* l = dynamic_cast<juce::Label*>(&c); l && l->getText() == name) {
        auto dx = [&](juce::Component* q) { return std::abs(ed.getLocalArea(q, q->getLocalBounds()).getCentreX() - nearX); };
        if (!label || nearX < 0 || dx(l) < dx(label)) label = l;
    } });
    if (!label) return nullptr;
    const auto at = ed.getLocalArea(label, label->getLocalBounds());
    eachShown(ed, [&](juce::Component& c) {
        const bool s = dynamic_cast<juce::Slider*>(&c) != nullptr, b = dynamic_cast<juce::ComboBox*>(&c) != nullptr;
        if (!s && !b) return;
        const auto r = ed.getLocalArea(&c, c.getLocalBounds());
        const double d = s ? std::hypot(r.getCentreX() - at.getCentreX(), r.getY() - at.getBottom()) : std::hypot(r.getX() - at.getRight(), r.getCentreY() - at.getCentreY());
        if (d < bestD) { bestD = d; best = &c; }
    });
    return best;
}
template <class T> T* findType(juce::Component& ed)
{
    T* r = nullptr;
    eachShown(ed, [&](juce::Component& c) { if (auto* x = dynamic_cast<T*>(&c)) r = x; });
    return r;
}
// 画面の更新はタイマーで動く。書き出しでは実時間を待たず、コマに合わせて呼ぶ (Timer は private に継承しているので C 形式のキャスト)
template <class T> void tick(juce::Component& c) { if (auto* x = dynamic_cast<T*>(&c)) ((juce::Timer*)x)->timerCallback(); }

int lane(const juce::String& s)
{
    return s == "vel" ? bz16::arpid::velocity : s == "gate" ? bz16::arpid::gate : s == "oct" ? bz16::arpid::octave : bz16::arpid::play;
}

juce::Rectangle<int> target(BZ16Editor& ed, const Action& a)
{
    auto* c = findNamed(ed, a.name);
    if (!c) return {};
    auto r = ed.getLocalArea(c, c->getLocalBounds());
    return dynamic_cast<juce::Slider*>(c) ? r.withTrimmedBottom(18) : r;
}
juce::Point<float> cursorAt(BZ16Editor& ed, const Action& a, double t, float value)
{
    const double u = juce::jlimit(0.0, 1.0, (t - a.t0) / juce::jmax(1e-6, a.t1 - a.t0));
    if (a.cmd == "drag") return a.p0 + (a.p1 - a.p0) * ease(u);
    if (a.cmd == "step") {
        auto* g = findType<ArpStepGrid>(ed);
        if (!g) fail("Arp page is not shown");
        const int k = juce::jmin(int(a.v.size()) - 1, int(u * double(a.v.size()))), l = lane(a.id);
        const auto r = ed.getLocalArea(g, g->cell(l, k).toNearestInt()).toFloat();
        const float n = l == bz16::arpid::octave ? (a.v[size_t(k)] + 2) / 4 : l == bz16::arpid::play ? 0.5f : a.v[size_t(k)] / 100;
        return {r.getCentreX(), r.getBottom() - 3 - n * (r.getHeight() - 6)};
    }
    const auto r = target(ed, a).toFloat();
    if (r.isEmpty()) fail("not on screen at " + juce::String(t) + ": " + a.name);
    if (a.cmd == "turn") return r.getCentre().translated(4, 8 - (value - a.from) * 40);
    return r.getCentre().translated(5, 3);
}

void text(juce::Graphics& g, const juce::String& s, float y, float px, const char* face, juce::Colour c)
{
    g.setColour(c);
    g.setFont(juce::FontOptions(face, 10.f, juce::Font::plain).withPointHeight(px));
    g.drawText(s, juce::Rectangle<float>(0, y - px, float(W), px * 2), juce::Justification::centred);
}
// Études ouvertes のマーク (AD-6・DF-8 の紹介動画と同じ)
void mark(juce::Graphics& g, float cx, float cy, float size, double ring, double dot, float alpha)
{
    const float k = size / 100, ox = cx - 50 * k, oy = cy - 50 * k, pi = juce::MathConstants<float>::pi;
    if (const float s = ease(ring); s > 0) {
        juce::Path arc;
        arc.addCentredArc(ox + 48.5f * k, oy + 51.5f * k, 28 * k, 28 * k, 0, pi / 2, pi / 2 + 1.5f * pi * s, true);
        g.setColour(kInk.withAlpha(alpha));
        g.strokePath(arc, juce::PathStrokeType(9 * k, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    if (const float r = 5.5f * k * ease(dot); r > 0) {
        g.setColour(kBlue.withAlpha(alpha));
        g.fillEllipse(ox + 71.5f * k - r, oy + 28.5f * k - r, 2 * r, 2 * r);
    }
}
const juce::String kMaker = juce::String::fromUTF8("\xc3\x89tudes ouvertes");
void drawLogo(juce::Graphics& g, const Overlay& o, double t)
{
    const double u = t - o.t0;
    const float out = 1 - ease((u - (o.t1 - o.t0 - 0.45)) / 0.45);
    g.setColour(kLogoBg.withAlpha(out));
    g.fillRect(0, 0, W, H);
    if (const float a = 1 - ease((u - 1.85) / 0.25); a > 0) {
        mark(g, W / 2.f, H / 2.f - 60, 280, (u - 0.05) / 0.8, (u - 0.85) / 0.25, a);
        text(g, kMaker, H / 2.f + 180, 46, "Segoe UI Light", kInk.withAlpha(ease((u - 1.15) / 0.45) * a));
    }
    if (const float a = ease((u - 2.1) / 0.45) * out; a > 0) {
        text(g, o.lines[0], H / 2.f - 60, 110, "Segoe UI Semilight", kInk.withAlpha(a));
        text(g, o.lines[1], H / 2.f + 45, 35, "Segoe UI Light", kInk.withAlpha(a));
        text(g, "by " + kMaker, H / 2.f + 110, 26, "Segoe UI Light", kInk.withAlpha(0.6f * a));
    }
}
void drawEnding(juce::Graphics& g, const Overlay& o, double t)
{
    const double u = t - o.t0;
    g.setColour(kLogoBg.withAlpha(ease(u / 0.5)));
    g.fillRect(0, 0, W, H);
    const float a = ease(u / 0.5) * (1 - ease((u - (o.t1 - o.t0 - 0.6)) / 0.6));
    const bool plain = o.kind == "title";
    const float y = H / 2.f - (plain ? 80 : 0);  // マークがなければ字を真ん中へ
    if (!plain) mark(g, W / 2.f, H / 2.f - 145, 190, (u - 0.05) / 0.6, (u - 0.2) / 0.25, a);
    text(g, o.lines[0], y + 45, 105, "Segoe UI Semilight", kInk.withAlpha(a));
    text(g, o.lines[1], y + 135, 35, "Segoe UI Light", kInk.withAlpha(a));
    if (o.lines.size() > 2) text(g, o.lines[2], y + 200, 25, "Segoe UI Light", kInk.withAlpha(0.65f * a));
}
void drawList(juce::Graphics& g, const Overlay& o, float a)
{
    g.setColour(kBand.withAlpha(0.95f * a));
    g.fillRect(0, 0, W, H);
    auto r = juce::Rectangle<int>(0, 0, W, H).withSizeKeepingCentre(W - 300, 80 + 58 * (o.lines.size() - 1));
    g.setColour(juce::Colours::white.withAlpha(a));
    g.setFont(juce::FontOptions(48.f, juce::Font::bold));
    g.drawText(o.lines[0], r.removeFromTop(80), juce::Justification::centredLeft);
    g.setFont(juce::FontOptions(30.f));
    for (int i = 1; i < o.lines.size(); ++i) {
        auto row = r.removeFromTop(58);
        g.setColour(kAccent.withAlpha(a));
        g.fillEllipse(row.removeFromLeft(32).withSizeKeepingCentre(10, 10).toFloat());
        g.setColour(juce::Colours::white.withAlpha(a));
        g.drawText(o.lines[i], row, juce::Justification::centredLeft);
    }
}
void drawCaption(juce::Graphics& g, const juce::StringArray& cap, float a)
{
    juce::Rectangle<int> band(0, kUiH, W, H - kUiH);
    g.setColour(kBand);
    g.fillRect(band);
    g.setColour(kAccent);
    g.fillRect(band.removeFromTop(3));
    auto r = band.reduced(36, band.getHeight() > 140 ? 26 : 9);
    const float k = band.getHeight() > 140 ? 1.f : 0.75f;  // 帯が低いとき (ui scope) は字も小さく
    g.setColour(juce::Colours::white.withAlpha(0.45f));
    g.setFont(juce::FontOptions(34.f, juce::Font::bold));
    g.drawText("BZ-16", r.removeFromRight(150), juce::Justification::centredRight);
    if (cap.isEmpty()) return;
    g.setColour(juce::Colours::white.withAlpha(a));
    g.setFont(juce::FontOptions(50.f * k, juce::Font::bold));
    g.drawText(cap[0], r.removeFromTop(int(64 * k)), juce::Justification::centredLeft);
    g.setColour(juce::Colour(0xffb9c4cf).withAlpha(a));
    g.setFont(juce::FontOptions(k < 1 ? 24.f : 29.f));
    g.drawText(cap[1], r, juce::Justification::centredLeft);
}
void drawCursor(juce::Graphics& g, juce::Point<float> p, bool pressed, float a)
{
    if (pressed) {
        g.setColour(kAccent.withAlpha(0.3f * a));
        g.fillEllipse(juce::Rectangle<float>(42, 42).withCentre(p));
    }
    juce::Path q;
    q.startNewSubPath(0, 0);
    for (auto v : {juce::Point<float> {0, 25}, {5.8f, 19.6f}, {9.8f, 28.6f}, {14, 26.8f}, {10.2f, 18}, {18, 17.6f}}) q.lineTo(v);
    q.closeSubPath();
    q.applyTransform(juce::AffineTransform::translation(p));
    g.setColour(juce::Colours::black.withAlpha(0.8f * a));
    g.strokePath(q, juce::PathStrokeType(4.f, juce::PathStrokeType::curved));
    g.setColour(juce::Colours::white.withAlpha(a));
    g.fillPath(q);
}
void drawTag(juce::Graphics& g, juce::Rectangle<int> t, const juce::String& name, const juce::String& value, float a)
{
    const auto r = t.toFloat().expanded(4);
    g.setColour(kAccent.withAlpha(a));
    g.drawRoundedRectangle(r, 8, 2.5f);
    const juce::Font small(juce::FontOptions(18.f)), big(juce::FontOptions(27.f, juce::Font::bold));
    const float wn = juce::GlyphArrangement::getStringWidth(small, name), wv = juce::GlyphArrangement::getStringWidth(big, value), w = wn + wv + 38, h = 40;
    const float x = juce::jlimit(8.f, W - w - 8.f, r.getCentreX() - w / 2), y = r.getY() - h - 8 < 4 ? r.getBottom() + 26 : r.getY() - h - 8;
    const juce::Rectangle<float> tag(x, y, w, h);
    g.setColour(juce::Colour(0xff0c0e11).withAlpha(0.95f * a));
    g.fillRoundedRectangle(tag, 8);
    g.setColour(juce::Colour(0xffb9c4cf).withAlpha(a));
    g.setFont(small);
    g.drawText(name, tag.withTrimmedLeft(13).withWidth(wn + 4), juce::Justification::centredLeft, false);
    g.setColour(juce::Colours::white.withAlpha(a));
    g.setFont(big);
    g.drawText(value, tag.withTrimmedLeft(23 + wn).withWidth(wv + 6), juce::Justification::centredLeft, false);
}

// 今の画面の範囲 (cam と hit)
juce::Rectangle<float> camera(const std::vector<Cam>& cams, const std::vector<std::pair<double, float>>& hits, double t)
{
    float v[3] {0, 0, float(W)};
    for (const auto& c : cams) if (c.t0 <= t) {
        const float u = float(juce::jlimit(0.0, 1.0, (t - c.t0) / juce::jmax(1e-6, c.t1 - c.t0)));
        for (int i = 0; i < 3; ++i) v[i] = c.a[i] + (c.b[i] - c.a[i]) * u;
    }
    float zoom = 0, dx = 0, dy = 0;
    for (const auto& [h, a] : hits) if (const double u = t - h; u >= 0 && u < 0.6) {
        const float e = a * float(std::exp(-u / 0.09));
        zoom += 0.035f * e;
        dx += 0.010f * e * float(std::cos(u * 95 + h * 37));
        dy += 0.014f * e * float(std::cos(u * 80 + h * 71));
    }
    const float w = v[2] * (1 - juce::jmin(0.08f, zoom)), h = w * kUiH / W, h0 = v[2] * kUiH / W;
    const float x = v[0] + (v[2] - w) / 2 + dx * v[2], y = v[1] + (h0 - h) / 2 + dy * v[2];
    return {juce::jlimit(0.f, W - w, x), juce::jlimit(0.f, kUiH - h, y), w, h};
}
// 色を抜き、暗い所を沈め、周りを落とす
void grade(juce::Image& img, float k, int h)
{
    juce::Image::BitmapData d(img, juce::Image::BitmapData::readWrite);
    for (int y = 0; y < h; ++y) for (int x = 0; x < d.width; ++x) {
        auto* q = d.getPixelPointer(x, y);
        const float px = 2.f * x / d.width - 1, py = 2.f * y / h - 1, vig = 1 - 0.42f * juce::jmin(1.f, 0.55f * (px * px + py * py));
        const float l = 0.114f * q[0] + 0.587f * q[1] + 0.299f * q[2];
        for (int c = 0; c < 3; ++c) {
            float v = (l + (q[c] - l) * 0.65f) / 255.f;
            v = std::pow(v, 1.3f) * 0.82f * vig;
            q[c] = juce::uint8(juce::jlimit(0.f, 255.f, q[c] * (1 - k) + 255.f * v * k));
        }
    }
}

std::unique_ptr<BZ16Processor> makeProc()
{
    auto p = std::make_unique<BZ16Processor>();
    p->setNonRealtime(true);  // 描いた形の計算が終わるまで待つ (コマを分けても同じ音になる)
    p->setRateAndBufferSizeDetails(SR, kBlock);
    p->prepareToPlay(SR, kBlock);
    return p;
}
void loadPreset(BZ16Processor& p, int number)
{
    if (const auto e = p.loadFactoryPreset(number - 1); e.isNotEmpty()) fail(e);
}
void sendMouse(Action& a, BZ16Editor& ed, juce::Point<float> at, int what)
{
    const auto pos = a.comp->getLocalPoint(&ed, at), down = a.comp->getLocalPoint(&ed, a.p0);
    const auto now = juce::Time::getCurrentTime();
    const juce::MouseEvent e(juce::Desktop::getInstance().getMainMouseSource(), pos, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 0.f, 0.f, 0.f, 0.f, 0.f,
                             a.comp, a.comp, now, down, now, 1, what != 0);
    if (what == 0) a.comp->mouseDown(e); else if (what == 1) a.comp->mouseDrag(e); else a.comp->mouseUp(e);
}
}  // namespace

int main(int argc, char** argv)
{
    if (argc < 4) fail("usage: BZ16_PromoRender <script> <outdir> audio | <first> <last> [every]");
    juce::ScopedJuceInitialiser_GUI init;
    juce::SystemStats::setApplicationCrashHandler([](void*) { std::fprintf(stderr, "crashed\n%s\n", juce::SystemStats::getStackBacktrace().toRawUTF8()); std::fflush(stderr); std::_Exit(3); });
    Lang::set(Lang::Id::en, false);
    const auto cwd = juce::File::getCurrentWorkingDirectory(), out = cwd.getChildFile(argv[2]), frames = out.getChildFile("frames");
    frames.createDirectory();
    const bool audioOnly = argc < 5;
    const int every = argc > 5 ? juce::jmax(1, juce::String(argv[5]).getIntValue()) : 1;

    std::vector<Event> ev;
    std::vector<Overlay> overlays;
    std::vector<Action> acts;
    std::vector<LTurn> lturns;
    std::vector<Cam> cams;
    std::vector<std::pair<double, float>> hits, looks;
    std::vector<std::pair<double, double>> blacks;
    bool withScope = false, mute = false;
    double endT = 0;
    juce::StringArray lines;
    lines.addLines(cwd.getChildFile(argv[1]).loadFileAsString());
    for (auto line : lines) {
        line = line.trim();
        if (line.isEmpty() || line.startsWith("#")) continue;
        auto a = juce::StringArray::fromTokens(line, " ", "");
        const auto cmd = a[0];
        a.remove(0);
        auto tail = [&](int k) { return a.joinIntoString(" ", k); };
        const double t = a[0].getDoubleValue();
        auto num = [&](int k) { return a[k].getFloatValue(); };
        if (cmd == "end") endT = t;
        else if (cmd == "ui") withScope = a[0] == "scope";
        else if (cmd == "mute") mute = true;
        else if (cmd == "cam") cams.push_back({t, a[1].getDoubleValue(), {num(2), num(3), num(4)}, {num(5), num(6), num(7)}});
        else if (cmd == "hit") hits.push_back({t, num(1)});
        else if (cmd == "look") looks.push_back({t, num(1)});
        else if (cmd == "black") blacks.push_back({t, a[1].getDoubleValue()});
        else if (cmd == "lturn") lturns.push_back({t, a[1].getDoubleValue(), a[2], a[3], tail(4)});
        else if (cmd == "logo" || cmd == "ending" || cmd == "title" || cmd == "list") overlays.push_back({t, a[1].getDoubleValue(), cmd, juce::StringArray::fromTokens(tail(2), "|", "")});
        else if (cmd == "turn" || cmd == "pick" || cmd == "click" || cmd == "drag" || cmd == "step") {
            Action x;
            x.cmd = cmd; x.t0 = t; x.t1 = t + 0.12;
            if (cmd == "turn") { x.t1 = a[1].getDoubleValue(); x.id = a[2]; x.name = a[3].replaceCharacter('_', ' '); x.text = tail(4); }
            if (cmd == "pick") { x.id = a[1]; x.name = a[2].replaceCharacter('_', ' '); x.text = tail(3); }
            if (cmd == "click") x.name = tail(1);
            if (cmd == "drag") { x.t1 = a[1].getDoubleValue(); x.p0 = {a[2].getFloatValue(), a[3].getFloatValue()}; x.p1 = {a[4].getFloatValue(), a[5].getFloatValue()}; }
            if (cmd == "step") { x.t1 = a[1].getDoubleValue(); x.id = a[2]; for (const auto& v : juce::StringArray::fromTokens(a[3], ",", "")) x.v.push_back(v.getFloatValue()); }
            acts.push_back(x);
        } else {
            ev.push_back({t, cmd, a, tail(1)});
            if (cmd == "preset") ev.push_back({t - kCut, "cut", a, {}});
        }
    }
    std::stable_sort(ev.begin(), ev.end(), [](auto& a, auto& b) { return a.t < b.t; });
    std::stable_sort(acts.begin(), acts.end(), [](auto& a, auto& b) { return a.t0 < b.t0; });

    auto proc = makeProc();
    proc->uiScale = 1.f;
    proc->miniKeyboardShown = !withScope;
    proc->miniScopeShown = withScope;
    std::unique_ptr<juce::AudioProcessorEditor> edp(proc->createEditor());
    auto& ed = dynamic_cast<BZ16Editor&>(*edp);
    ed.setTopLeftPosition(-6000, -6000);  // 画面の外 (見えている部品だけが更新されるので、窓は開く)
    ed.addToDesktop(0);
    ed.setVisible(true);
    if (withScope) kUiH = ed.getHeight();
    if (ed.getWidth() != W || ed.getHeight() != kUiH || kUiH > H - 90) fail("unexpected editor size " + juce::String(ed.getWidth()) + "x" + juce::String(ed.getHeight()));

    juce::AudioBuffer<float> buf(2, kBlock), all(2, int(endT * SR) + kBlock);
    all.clear();
    const int total = int(std::ceil(endT * kFps)), first = audioOnly ? total : juce::String(argv[3]).getIntValue(), last = audioOnly ? total : juce::jmin(total, juce::String(argv[4]).getIntValue());
    size_t next = 0;
    int pos = 0;
    juce::StringArray cap;
    double capT = -9;
    float gain = 1, gainTo = 1, cut = 1, cutTo = 1;
    const float gc = 1 - std::exp(-1.f / float(0.12 * SR)), cutStep = 1.f / float((kCut - 0.02) * SR);
    std::vector<Sting> stings;
    std::vector<Layer> layers;
    auto layer = [&](const juce::String& n) -> Layer& {
        for (auto& l : layers) if (l.name == n) return l;
        fail("no layer: " + n);
    };
    juce::Point<float> cursor(700, 400), from;
    const Action* travel = nullptr;
    double travelT = 0;
    juce::JPEGImageFormat jpeg;
    jpeg.setQuality(0.95f);
    juce::MidiBuffer midi, none;

    int f0 = 0;
    if (!audioOnly) {  // 受け持ちの直前のプリセットから始める (字幕だけは引き継ぐ)
        double t0 = 0;
        for (const auto& e : ev) if (e.cmd == "preset" && e.t <= double(first) / kFps) t0 = e.t;
        f0 = int(std::floor(t0 * kFps + 1e-6));
        pos = int(std::llround(f0 * SR / kFps));
        for (; next < ev.size() && !(ev[next].cmd == "preset" && ev[next].t >= t0); ++next)
            if (ev[next].cmd == "cap") { cap = juce::StringArray::fromTokens(ev[next].tail, "|", ""); capT = ev[next].t; }
        for (auto& a : acts) if (a.t1 < t0) a.started = a.done = true;
    }
    for (int f = f0; f < last; ++f) {
        const int frameEnd = int(std::llround((f + 1) * SR / kFps));
        while (pos < frameEnd) {
            const double t = pos / SR;
            midi.clear();
            for (; next < ev.size() && ev[next].t <= t; ++next) {
                const auto& e = ev[next];
                const auto& a = e.a;
                if (e.cmd == "on") midi.addEvent(juce::MidiMessage::noteOn(1, a[1].getIntValue(), a[2].getFloatValue()), 0);
                else if (e.cmd == "off") midi.addEvent(juce::MidiMessage::noteOff(1, a[1].getIntValue()), 0);
                else if (e.cmd == "cap") { cap = juce::StringArray::fromTokens(e.tail, "|", ""); capT = e.t; }
                else if (e.cmd == "gain") { gainTo = juce::Decibels::decibelsToGain(a[1].getFloatValue()); if (cut <= 0.001f) gain = gainTo; }
                else if (e.cmd == "cut") cutTo = 0;
                else if (e.cmd == "preset") {
                    proc->reset();  // 前の音・残響・アルペジエーターを止める (次のブロックの初め)
                    proc->keyboardState.reset();
                    loadPreset(*proc, a[1].getIntValue());
                    cut = cutTo = 1;
                } else if (e.cmd == "page") {
                    static const char* names[] {"", "Shape", "Modulation", "Position", "Scope", "Effects", "Arp"};
                    dynamic_cast<juce::Button&>(*findNamed(ed, names[a[1].getIntValue()])).onClick();
                } else if (e.cmd == "scope3d") {
                    proc->scope3D = a[1].getIntValue() != 0;
                    eachShown(ed, [&](juce::Component& c) { if (auto* s = dynamic_cast<ScopeView*>(&c)) s->setView3D(proc->scope3D); });
                } else if (e.cmd == "set") { auto& r = param(*proc, a[1]); r.setValueNotifyingHost(norm(r, a.joinIntoString(" ", 2))); }
                else if (e.cmd == "layer") {
                    if (!audioOnly) continue;
                    Layer l;
                    l.p = makeProc(); l.name = a[1]; l.gain = l.gainTo = juce::Decibels::decibelsToGain(a[3].getFloatValue());
                    loadPreset(*l.p, a[2].getIntValue());
                    layers.push_back(std::move(l));
                } else if (e.cmd == "lon" || e.cmd == "loff" || e.cmd == "lset" || e.cmd == "lgain") {
                    if (!audioOnly) continue;
                    auto& l = layer(a[1]);
                    if (e.cmd == "lon") l.midi.addEvent(juce::MidiMessage::noteOn(1, a[2].getIntValue(), a[3].getFloatValue()), 0);
                    else if (e.cmd == "loff") l.midi.addEvent(juce::MidiMessage::noteOff(1, a[2].getIntValue()), 0);
                    else if (e.cmd == "lgain") l.gainTo = juce::Decibels::decibelsToGain(a[2].getFloatValue());
                    else { auto& r = param(*l.p, a[2]); r.setValueNotifyingHost(norm(r, a.joinIntoString(" ", 3))); }
                }
                else if (e.cmd == "sting") {
                    Sting s;
                    s.p = makeProc();
                    s.gain = juce::Decibels::decibelsToGain(a[1].getFloatValue());
                    loadPreset(*s.p, a[2].getIntValue());
                    s.note = a[3].getIntValue(); s.vel = a[4].getFloatValue();
                    s.endAt = pos + int(8 * SR);
                    stings.push_back(std::move(s));
                } else fail("unknown command: " + e.cmd);
            }
            for (auto& a : acts) {
                if (a.done || t < a.t0) continue;
                const bool begin = !std::exchange(a.started, true);
                a.done = t >= a.t1;
                if (a.cmd == "turn") {
                    auto& r = param(*proc, a.id);
                    if (begin) { a.from = r.getValue(); a.to = norm(r, a.text); }
                    float x = a.from + (a.to - a.from) * ease((t - a.t0) / (a.t1 - a.t0));
                    if (const float v = r.convertFrom0to1(x); v >= 1000) x = r.convertTo0to1(std::round(v / 50) * 50);  // Hz の端数を出さない
                    r.setValueNotifyingHost(x);
                } else if (a.cmd == "pick" && begin) { auto& r = param(*proc, a.id); r.setValueNotifyingHost(norm(r, a.text)); }
                else if (a.cmd == "click" && begin) {
                    auto* b = dynamic_cast<juce::Button*>(findNamed(ed, a.name));
                    if (!b) fail("no button: " + a.name);
                    if (b->onClick) b->onClick(); else b->triggerClick();
                } else if (a.cmd == "drag") {
                    if (begin) {
                        a.comp = ed.getComponentAt(a.p0.toInt());
                        if (!a.comp) fail("nothing to drag");
                        sendMouse(a, ed, a.p0, 0);
                    }
                    if (a.done || pos % 1600 < kBlock) sendMouse(a, ed, cursorAt(ed, a, t, 0), 1);
                    if (a.done) sendMouse(a, ed, a.p1, 2);
                } else if (a.cmd == "step") {
                    const int upTo = a.done ? int(a.v.size()) - 1 : int((t - a.t0) / (a.t1 - a.t0) * double(a.v.size()));
                    for (; a.next <= upTo && a.next < int(a.v.size()); ++a.next) {
                        auto& r = param(*proc, bz16::arpid::step(lane(a.id), a.next));
                        r.setValueNotifyingHost(r.convertTo0to1(a.v[size_t(a.next)]));
                    }
                }
            }
            if (audioOnly) for (auto& a : lturns) {
                if (a.done || t < a.t0) continue;
                auto& r = param(*layer(a.name).p, a.id);
                if (!std::exchange(a.started, true)) { a.from = r.getValue(); a.to = norm(r, a.text); }
                a.done = t >= a.t1;
                r.setValueNotifyingHost(a.from + (a.to - a.from) * ease((t - a.t0) / (a.t1 - a.t0)));
            }
            const int n = juce::jmin(kBlock, frameEnd - pos);
            buf.setSize(2, n, false, false, true);
            buf.clear();
            proc->processBlock(buf, midi);
            for (int i = 0; i < n && pos + i < all.getNumSamples(); ++i) {
                gain += (gainTo - gain) * gc;
                cut = cutTo > cut ? 1.f : juce::jmax(cutTo, cut - (cut > cutTo ? cutStep : 0.f));
                for (int c = 0; c < 2; ++c) all.setSample(c, pos + i, mute ? 0.f : buf.getSample(c, i) * gain * cut);
            }
            for (auto& l : layers) {
                buf.clear();
                l.p->processBlock(buf, l.midi);
                l.midi.clear();
                for (int i = 0; i < n && pos + i < all.getNumSamples(); ++i) {
                    l.gain += (l.gainTo - l.gain) * gc;
                    for (int c = 0; c < 2; ++c) all.addSample(c, pos + i, buf.getSample(c, i) * l.gain);
                }
            }
            for (auto& s : stings) {
                if (pos >= s.endAt) continue;
                none.clear();
                if (!std::exchange(s.started, true)) none.addEvent(juce::MidiMessage::noteOn(1, s.note, s.vel), 0);
                buf.clear();
                s.p->processBlock(buf, none);
                if (pos + n <= all.getNumSamples()) for (int c = 0; c < 2; ++c) all.addFrom(c, pos, buf, c, 0, n, s.gain);
            }
            pos += n;
        }

        // 画面の更新 (タイマーの代わり)
        std::vector<juce::Component*> shown;
        eachShown(ed, [&](juce::Component& c) { shown.push_back(&c); });
        if (f % 3 == 0) ((juce::Timer&)ed).timerCallback();
        for (auto* c : shown) {
            if (f % 3 == 0) { tick<ShapeView>(*c); tick<RodView>(*c); tick<GongView>(*c); tick<CombView>(*c); tick<RebarView>(*c); tick<SpringView>(*c); tick<PositionView>(*c); }
            if (f % 3 != 2) tick<ScopeView>(*c);  // 1 秒に 20 回 (3D の奥行きが 3 秒分になるように)
            tick<ArpView>(*c);
        }

        const double t = double(f) / kFps;
        const Action *lastA = nullptr, *coming = nullptr;
        for (const auto& a : acts) { if (a.t0 <= t) lastA = &a; else { coming = &a; break; } }
        const bool pressed = lastA && t <= lastA->t1 + 0.08;
        float ca = lastA ? 1 - ease((t - lastA->t1 - 1.0) / 0.3) : 0.f;
        if (coming && coming->t0 - t < 0.9) ca = juce::jmax(ca, ease((0.9 - (coming->t0 - t)) / 0.25));
        if (pressed) {
            if (lastA->cmd != "click") cursor = cursorAt(ed, *lastA, t, lastA->cmd == "turn" ? param(*proc, lastA->id).getValue() : 0);
            travel = nullptr;
        } else if (coming && coming->t0 - t < 0.65) {
            if (std::exchange(travel, coming) != coming) { from = cursor; travelT = t; }
            cursor = from + (cursorAt(ed, *coming, coming->t0, 0) - from) * ease((t - travelT) / juce::jmax(0.05, coming->t0 - travelT));
        }

        if (f < first || f >= last || f % every != 0) continue;
        juce::Image img(juce::Image::RGB, kOutW, kOutH, true);
        {
            juce::Graphics g(img);
            const auto cam = camera(cams, hits, t);
            const float z = W / cam.getWidth();
            const auto area = cam.getSmallestIntegerContainer().getIntersection(ed.getLocalBounds());
            const bool dark = std::any_of(blacks.begin(), blacks.end(), [&](auto& b) { return t >= b.first && t < b.second; });
            if (!dark) {  // 寄っても粗くならないよう、その大きさで描く
                const auto shot = ed.createComponentSnapshot(area, true, kScale * z);
                g.drawImageTransformed(shot, juce::AffineTransform::scale(area.getWidth() * kScale * z / shot.getWidth(), area.getHeight() * kScale * z / shot.getHeight())
                                                 .translated((area.getX() - cam.getX()) * kScale * z, (area.getY() - cam.getY()) * kScale * z));
            }
            g.addTransform(juce::AffineTransform::scale(kScale));
            g.addTransform(juce::AffineTransform::translation(-cam.getX(), -cam.getY()).scaled(z));
            if (lastA && (lastA->cmd == "turn" || lastA->cmd == "pick"))
                if (const float a = 1 - ease((t - lastA->t1 - 0.5) / 0.3); a > 0)
                    if (const auto r = target(ed, *lastA); !r.isEmpty()) {
                        auto* s = dynamic_cast<juce::Slider*>(findNamed(ed, lastA->name));
                        drawTag(g, r, lastA->name.upToFirstOccurrenceOf("@", false, false), s ? s->getTextFromValue(s->getValue()) : param(*proc, lastA->id).getCurrentValueAsText(), a);
                    }
            if (ca > 0) drawCursor(g, cursor, pressed, ca);
        }
        // Graphics が描き終わってから画素を直す
        float look = 0;
        for (const auto& l : looks) if (l.first <= t) look = l.second;
        if (look > 0) grade(img, look, int(kUiH * kScale));
        {
            juce::Graphics g(img);
            g.addTransform(juce::AffineTransform::scale(kScale));
            drawCaption(g, cap, fade(t, capT, 1e9, 0.3));
            for (const auto& o : overlays) {
                if (o.kind == "list") { if (const float a = fade(t, o.t0, o.t1); a > 0) drawList(g, o, a); }
                else if (o.kind == "logo") { if (t >= o.t0 && t < o.t1) drawLogo(g, o, t); }
                else if (t >= o.t0) drawEnding(g, o, t);
            }
        }
        const auto file = frames.getChildFile(juce::String(f / every).paddedLeft('0', 5) + ".jpg");
        file.deleteFile();
        if (auto os = file.createOutputStream()) jpeg.writeImageToStream(img, *os);
    }
    ed.removeFromDesktop();
    if (!audioOnly) return 0;
    const auto wavFile = out.getChildFile("audio.wav");
    wavFile.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os = wavFile.createOutputStream();
    auto w = wav.createWriterFor(os, juce::AudioFormatWriterOptions {}.withSampleRate(SR).withNumChannels(2).withBitsPerSample(24));
    if (!w) return 1;
    w->writeFromAudioSampleBuffer(all, 0, juce::jmin(all.getNumSamples(), int(endT * SR)));
    std::printf("%d frames, peak %.1f dBFS\n", total, juce::Decibels::gainToDecibels(all.getMagnitude(0, all.getNumSamples())));
    return 0;
}
