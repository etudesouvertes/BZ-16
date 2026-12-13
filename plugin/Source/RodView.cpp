#include "RodView.h"
#include "Lang.h"
#include "RodGeometry.h"
#include <algorithm>
#include <cmath>

namespace {
using Mat = std::array<double, 9>;
Mat mul(const Mat& a, const Mat& b)
{
    Mat c {};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            for (int k = 0; k < 3; ++k) c[size_t(3 * i + j)] += a[size_t(3 * i + k)] * b[size_t(3 * k + j)];
    return c;
}
Mat rotX(double a) { const double c = std::cos(a), s = std::sin(a); return {1, 0, 0, 0, c, -s, 0, s, c}; }
Mat rotZ(double a) { const double c = std::cos(a), s = std::sin(a); return {c, -s, 0, s, c, 0, 0, 0, 1}; }

const juce::Colour kColours[4] = {juce::Colour(0xffe0893a), juce::Colour(0xff4fc3d9), juce::Colour(0xffe8e8e8), juce::Colour(0xffa8b0bc)};
const char* kLetters[4] = {"S", "B", "L", "R"};
const char* kRodNames[] = {"Straight", "Fork", "Triangle", "Helix", "Wire"};
constexpr double kBarExaggerate = 2.0;  // Bar の厚さの強調
}  // namespace

RodView::RodView(BZ16Processor& p) : proc(p)
{
    resetView();
    startTimerHz(10);
}

RodView::~RodView() { stopTimer(); }

float RodView::param(const char* id) const { return proc.apvts.getRawParameterValue(id)->load(); }

int RodView::rodAxis() const
{
    const int s = int(param("surface"));
    if (s == bz16::kBarSurface) return 0;
    if (s == bz16::kRodSurface) return 1 + juce::jlimit(0, bz16::kNumRodShapes - 1, int(param("rodshape")));
    return -1;
}

void RodView::resetView()
{
    rot = mul(rotX(juce::degreesToRadians(-28.0)), rotZ(juce::degreesToRadians(-35.0)));
    zoom = 1;
    repaint();
}

RodView::V3 RodView::rotate(const V3& p) const
{
    return {rot[0] * p.x + rot[1] * p.y + rot[2] * p.z, rot[3] * p.x + rot[4] * p.y + rot[5] * p.z,
            rot[6] * p.x + rot[7] * p.y + rot[8] * p.z};
}

void RodView::timerCallback()
{
    if (!isShowing()) return;
    const juce::String key = juce::String(rodAxis()) + "/" + juce::String(param("shape"), 3) + "/" + juce::String(int(param("exciter")))
                             + "/" + juce::String(int(param("bowmode"))) + "/" + juce::String(Lang::version());
    if (key != shownKey) {
        shownKey = key;
        repaint();
    }
}

void RodView::mouseDown(const juce::MouseEvent& e) { lastDrag = e.position; }

void RodView::mouseDrag(const juce::MouseEvent& e)
{
    if (!viewArea.contains(e.mouseDownPosition)) return;
    // 画面の横の動きは上下の軸 (z) まわり、縦の動きは画面の横の軸 (x) まわり
    const auto d = e.position - lastDrag;
    lastDrag = e.position;
    rot = mul(rotX(double(d.y) * 0.01), mul(rotZ(double(d.x) * 0.01), rot));
    repaint();
}

void RodView::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (viewArea.contains(e.position)) resetView();
}

void RodView::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (!viewArea.contains(e.position)) return;
    zoom = juce::jlimit(0.4, 3.0, zoom * std::exp(double(w.deltaY) * 0.8));
    repaint();
}

void RodView::paint(juce::Graphics& g)
{
    const int axis = rodAxis();
    if (axis < 0) return;
    auto r = getLocalBounds();
    auto left = r.removeFromLeft(juce::jmin(620, r.getWidth() / 2));
    viewArea = left.toFloat().reduced(4);
    g.setColour(juce::Colour(0xff1b1e23));
    g.fillRoundedRectangle(viewArea, 6.f);
    paint3D(g, viewArea, axis);
    r.removeFromLeft(24);
    paintInfo(g, r.reduced(0, 6), axis);
}

void RodView::paint3D(juce::Graphics& g, juce::Rectangle<float> area, int axis)
{
    const auto& geo = RodGeometry::get();
    const auto sp = bz16::Engine::rodSpots(axis);
    const bool mallet = int(param("exciter")) == int(bz16::Exciter::Mallet);
    const int bm = juce::jlimit(0, 2, int(param("bowmode")));
    auto frac = [](double x) { return juce::jlimit(0.0, 1.0, (x + 0.12) / 0.24); };
    const double sPts[4] = {frac(sp.strikeX), frac(sp.bowX[bm]), frac(mallet ? sp.pickupX : sp.bowPickupX), frac(mallet ? sp.pickupRX : sp.bowPickupRX)};
    const V3 light {0.35, -0.55, 0.75};

    struct Quad { std::array<V3, 4> p; double depth; float shade; };
    std::vector<Quad> quads;
    std::array<V3, 4> marks;
    double radius = 0.05;

    if (axis == 0) {  // Bar: 上の面は平ら、裏を削る (厚さは強調)
        const auto prof = geo.barProfile(param("shape"));
        const double L = RodGeometry::barLength, W = 0.5 * RodGeometry::barWidth, T = RodGeometry::barThickness * kBarExaggerate;
        const int n = 60;
        auto th = [&](int j) {
            if (prof.empty()) return T;
            const double f = double(j) / n * double(prof.size() - 1);
            const size_t i = size_t(juce::jlimit(0, int(prof.size()) - 1, int(f)));
            return T * double(prof[i]);
        };
        auto xs = [&](int j) { return -0.5 * L + L * double(j) / n; };
        auto add = [&](V3 a, V3 b, V3 c, V3 d) { quads.push_back({{a, b, c, d}, 0, 0}); };
        for (int j = 0; j < n; ++j) {
            const double x0 = xs(j), x1 = xs(j + 1), t0 = th(j), t1 = th(j + 1);
            add({x0, -W, 0}, {x1, -W, 0}, {x1, W, 0}, {x0, W, 0});            // 上
            add({x0, W, -t0}, {x1, W, -t1}, {x1, -W, -t1}, {x0, -W, -t0});    // 裏
            add({x0, -W, 0}, {x0, -W, -t0}, {x1, -W, -t1}, {x1, -W, 0});      // 手前の側面
            add({x1, W, 0}, {x1, W, -t1}, {x0, W, -t0}, {x0, W, 0});          // 奥の側面
        }
        add({xs(0), W, 0}, {xs(0), W, -th(0)}, {xs(0), -W, -th(0)}, {xs(0), -W, 0});
        add({xs(n), -W, 0}, {xs(n), -W, -th(n)}, {xs(n), W, -th(n)}, {xs(n), W, 0});
        for (auto& q : quads)
            for (auto& v : q.p) v.z += 0.5 * T;  // 厚さの中ほどを回転の中心に
        for (int i = 0; i < 4; ++i) marks[size_t(i)] = {-0.5 * L + L * sPts[i], 0, 0.5 * T};
        radius = 0.5 * L;
    } else {  // Rod: 中心線を細い四角柱でつなぐ代わりに、太い線を奥から描く
        const auto& pts = geo.rodPoints[size_t(axis - 1)];
        radius = 0.01;
        for (const auto& q : pts) radius = std::max(radius, std::sqrt(double(q[0]) * q[0] + double(q[1]) * q[1] + double(q[2]) * q[2]));
        auto along = [&](double s) {
            if (pts.size() < 2) return V3 {};
            const double f = s * double(pts.size() - 1);
            const size_t i = size_t(juce::jlimit(0, int(pts.size()) - 2, int(f)));
            const double t = f - double(i);
            const auto& a = pts[i];
            const auto& b = pts[i + 1];
            return V3 {a[0] + t * (b[0] - a[0]), a[1] + t * (b[1] - a[1]), a[2] + t * (b[2] - a[2])};
        };
        for (int i = 0; i < 4; ++i) marks[size_t(i)] = along(sPts[i]);
        const double sc = 0.38 * std::min(area.getWidth(), area.getHeight()) / radius * zoom;
        // 中心線を短いひと続き (kRun 区間) に分け、奥のひと続きから描く。区間ごとに縁取ると継ぎ目に筋が出るので、
        // ひと続きを 1 本の線として縁取り→塗りの順に描く
        constexpr size_t kRun = 6;
        struct Run { juce::Path path; double depth; };
        std::vector<Run> runs;
        std::vector<juce::Point<float>> scr(pts.size());
        std::vector<double> dep(pts.size());
        for (size_t i = 0; i < pts.size(); ++i) {
            const auto r = rotate({pts[i][0], pts[i][1], pts[i][2]});
            scr[i] = {float(area.getCentreX() + r.x * sc), float(area.getCentreY() - r.z * sc)};
            dep[i] = r.y;
        }
        for (size_t s = 0; s + 1 < pts.size(); s += kRun) {
            const size_t e = std::min(pts.size() - 1, s + kRun);
            Run run;
            run.path.startNewSubPath(scr[s]);
            double d = 0;
            for (size_t i = s + 1; i <= e; ++i) { run.path.lineTo(scr[i]); d += dep[i]; }
            run.depth = d / double(e - s);
            runs.push_back(std::move(run));
        }
        std::sort(runs.begin(), runs.end(), [](const Run& a, const Run& b) { return a.depth > b.depth; });
        const float wPix = float(juce::jlimit(4.0, 16.0, 0.008 * sc * 1.6));
        const juce::PathStrokeType outer(wPix + 3.f, juce::PathStrokeType::curved, juce::PathStrokeType::butt),
            inner(wPix, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
        for (const auto& run : runs) {
            const float d = float(juce::jlimit(0.0, 1.0, 0.5 - 0.5 * run.depth / radius));
            g.setColour(juce::Colour(0xff111316));
            g.strokePath(run.path, outer);
            g.setColour(juce::Colour(0xffb9c2cc).withMultipliedBrightness(0.55f + 0.55f * d));
            g.strokePath(run.path, inner);
        }
    }

    const double sc = 0.38 * std::min(area.getWidth(), area.getHeight()) / radius * zoom;
    auto proj = [&](const V3& r) { return juce::Point<float> {float(area.getCentreX() + r.x * sc), float(area.getCentreY() - r.z * sc)}; };
    if (!quads.empty()) {
        const double ln = std::sqrt(light.x * light.x + light.y * light.y + light.z * light.z);
        for (auto& q : quads) {
            for (auto& v : q.p) v = rotate(v);
            q.depth = 0.25 * (q.p[0].y + q.p[1].y + q.p[2].y + q.p[3].y);
            const V3 u {q.p[1].x - q.p[0].x, q.p[1].y - q.p[0].y, q.p[1].z - q.p[0].z};
            const V3 w {q.p[3].x - q.p[0].x, q.p[3].y - q.p[0].y, q.p[3].z - q.p[0].z};
            V3 nrm {u.y * w.z - u.z * w.y, u.z * w.x - u.x * w.z, u.x * w.y - u.y * w.x};
            const double nl = std::sqrt(nrm.x * nrm.x + nrm.y * nrm.y + nrm.z * nrm.z);
            if (nl > 0) { nrm.x /= nl; nrm.y /= nl; nrm.z /= nl; }
            q.shade = float(0.35 + 0.65 * std::abs((nrm.x * light.x + nrm.y * light.y + nrm.z * light.z) / ln));
        }
        std::sort(quads.begin(), quads.end(), [](const Quad& a, const Quad& b) { return a.depth > b.depth; });
        for (const auto& q : quads) {
            juce::Path p;
            p.startNewSubPath(proj(q.p[0]));
            for (int i = 1; i < 4; ++i) p.lineTo(proj(q.p[size_t(i)]));
            p.closeSubPath();
            const auto c = juce::Colour(0xffb9c2cc).withMultipliedBrightness(q.shade);
            g.setColour(c);
            g.fillPath(p);
            g.strokePath(p, juce::PathStrokeType(0.6f));  // 升のすき間を埋める
        }
    }

    // 印 (少し上にずらして、棒への線を引く)
    const juce::Point<float> offs[4] = {{0, -22}, {0, 22}, {14, -22}, {-14, -22}};
    for (int pt = 0; pt < 4; ++pt) {
        const bool used = pt == 0 ? mallet : pt == 1 ? !mallet : true;
        const auto at = proj(rotate(marks[size_t(pt)]));
        const auto c = at + offs[pt];
        const float R = 9.f;
        g.setColour(kColours[pt].withAlpha(used ? 0.8f : 0.3f));
        g.drawLine({at, c}, 1.5f);
        const juce::Rectangle<float> rr(c.x - R, c.y - R, 2 * R, 2 * R);
        g.setColour(juce::Colour(0xff1e2126));
        g.fillEllipse(rr.expanded(2.f));
        g.setColour(kColours[pt].withAlpha(used ? 1.f : 0.35f));
        g.fillEllipse(rr);
        g.setColour(juce::Colour(0xff1e2126));
        g.setFont(juce::FontOptions(12.f, juce::Font::bold));
        g.drawText(kLetters[pt], rr, juce::Justification::centred);
    }
    g.setColour(juce::Colours::white.withAlpha(0.45f));
    g.setFont(juce::FontOptions(11.f));
    g.drawText(Lang::tr("ドラッグ: 回す   ホイール: 拡大・縮小   ダブルクリック: 元の向き", "Drag: rotate   Wheel: zoom   Double-click: reset"),
               area.toNearestInt().reduced(10, 6), juce::Justification::bottomRight);
    if (axis == 0)
        g.drawText(Lang::tr("厚さは 2 倍に強調", "Thickness x2"), area.toNearestInt().reduced(10, 6), juce::Justification::topRight);
}

void RodView::paintInfo(juce::Graphics& g, juce::Rectangle<int> area, int axis)
{
    using Lang::tr;
    const float k = juce::jlimit(0.f, 1.f, param("shape"));
    auto line = [&](const juce::String& s, float size, juce::Colour c, int h, bool bold = false) {
        g.setColour(c);
        g.setFont(juce::FontOptions(size, bold ? juce::Font::bold : juce::Font::plain));
        g.drawFittedText(s, area.removeFromTop(h), juce::Justification::topLeft, 3);
    };
    const auto white = juce::Colours::white.withAlpha(0.9f), dim = juce::Colours::white.withAlpha(0.6f),
               head = juce::Colour(0xff8fb8d8);

    // 見出しと説明
    if (axis == 0) {
        line("Bar  -  Morph " + juce::String(k, 2) + tr("（裏の削り）", " (undercut)"), 17.f, white, 26, true);
        line(tr("アルミの長方形の棒（長さ 40 cm・幅 5 cm・厚さ 2 cm）、両端は自由。Morph で裏の中央を削り、1 でマリンバのような倍音（約 1 : 4 : 10）になります。",
                "Rectangular aluminium bar (40 cm long, 5 cm wide, 2 cm thick), free at both ends. Morph cuts the underside away in the middle; at 1 the overtones are marimba-like (about 1 : 4 : 10)."),
             13.f, dim, 40);
    } else {
        line(juce::String("Rod  -  ") + kRodNames[axis - 1], 17.f, white, 26, true);
        static const char* descJa[] = {"まっすぐな棒", "中央で U 字に曲げた棒（音叉の形）", "三角形に曲げた棒（トライアングル）", "3 巻きのらせん", "自由に曲げた針金"};
        static const char* descEn[] = {"A straight rod", "Bent into a U in the middle (a tuning fork)", "Bent into a triangle", "A coil of three turns", "A freely bent wire"};
        line(juce::String::fromUTF8(Lang::isJapanese() ? descJa[axis - 1] : descEn[axis - 1])
                 + tr("。鋼の丸い棒（長さ 60 cm・直径 8 mm）、両端は自由。形は決まっていて、Morph は効きません。",
                      ". Round steel rod (60 cm long, 8 mm across), free at both ends. The shape is fixed; Morph has no effect."),
             13.f, dim, 40);
    }
    area.removeFromTop(8);

    // 倍音の比 (いちばん低いモードに対する比。1% 以内の対は 1 つにまとめる)
    const auto& tab = proc.rodTable();
    std::vector<double> f(size_t(juce::jmax(1, tab.nModes)));
    if (tab.hasAxis(bz16::rodKey(axis))) tab.freqs(bz16::rodKey(axis), double(k), f.data());
    const double f0 = f[0] > 0 ? f[0] : 1;
    juce::String ratios;
    int shown = 0;
    double last = -1;
    for (double x : f) {
        if (x > 1e5 || shown >= 10) break;
        const double r = x / f0;
        if (last > 0 && r < last * 1.01) continue;
        ratios << (shown ? "    " : "") << juce::String(r, r < 10 ? 2 : 1);
        last = r;
        ++shown;
    }
    line(tr("倍音（いちばん低いモードとの比、低い 10 個）", "Overtones (ratio to the lowest mode, lowest 10)"), 14.f, head, 22, true);
    line(ratios, 14.f, white, 24);
    if (axis == 1 || axis == 3)
        line(tr("ほぼ同じ高さのモードの対（向きの違う曲げ）は 1 つにまとめています。", "Near-equal pairs (bending in two directions) are shown once."), 12.f, dim, 20);
    area.removeFromTop(8);

    // 弓・フィードバックで鳴らすモード
    line(tr("弓・フィードバックで鳴らすモード（Bow mode）", "Modes played by the bow and feedback (Bow mode)"), 14.f, head, 22, true);
    juce::String bm;
    const char* names[] = {"Low", "Mid", "High"};
    for (int i = 0; i < 3; ++i) {
        const int m = bz16::kBowModesRod[axis][i];
        bm << (i ? "      " : "") << names[i] << "  " << juce::String(f[size_t(m)] / f0, 2);
    }
    line(bm, 14.f, white, 24);
    juce::String note = tr("鍵盤の音程になるのは、マレットではいちばん低いモード、弓・フィードバックでは鳴らすモードです。",
                           "With the mallet the lowest mode is at the key pitch; with the bow and feedback, the played mode is.");
    if (axis == 4)
        note << tr("Helix の Low はいちばん低いモードではなく、その次のモードです（いちばん低いモードは弓で鳴りません）。",
                   " On Helix, Low is the second-lowest mode (the lowest cannot be bowed).");
    line(note, 12.f, dim, 36);
    area.removeFromTop(8);

    // 位置 (棒の長さに対する割合、始まりの端から)
    const auto sp = bz16::Engine::rodSpots(axis);
    auto fr = [](double x) { return juce::String(juce::jlimit(0.0, 1.0, (x + 0.12) / 0.24), 3).trimCharactersAtEnd("0"); };
    line(tr("位置（棒の長さに対する割合、始まりの端から。固定）", "Points (fraction of the length from the start; fixed)"), 14.f, head, 22, true);
    juce::String bow = fr(sp.bowX[0]);
    if (std::abs(sp.bowX[1] - sp.bowX[0]) > 1e-9) bow << tr("（Low）・", " (Low), ") << fr(sp.bowX[1]) << tr("（Mid・High）", " (Mid, High)");
    line(tr("打点 S ", "Strike S ") + fr(sp.strikeX) + tr("    弓 B ", "    Bow B ") + bow + tr("    収音点 L ", "    Pickup L ") + fr(sp.pickupX)
             + "  R " + fr(sp.pickupRX),
         14.f, white, 24);
    line(tr("収音点は、形ごとにどのモードもよく拾える向きの揺れを拾います。位置は Position ページにも出ます。",
            "Each pickup senses the vibration in a direction chosen per shape so that every mode is picked up well. The points are also shown on the Position page."),
         12.f, dim, 36);
    area.removeFromTop(8);
    line(tr("このページで描く形（Height・Outline）は板の Custom 用で、Bar・Rod には使いません。描くには Surface を Custom にしてください。",
            "The shape drawn on this page (Height, Outline) is for the Custom plate and is not used by Bar or Rod. Set Surface to Custom to draw."),
         12.f, juce::Colour(0xffe0a040), 36);
}
