#include "PositionView.h"
#include "Lang.h"
#include "TablesRodData.h"

namespace {
constexpr float kMarkR = 9.f;
const char* kIds[8] = {"strikex", "strikey", "bowx", "bowy", "pickuplx", "pickuply", "pickuprx", "pickupry"};
const char* kGroupNamesEn[4] = {"Strike (S)", "Bow (B)", "Pickup L", "Pickup R"};
const char* kGroupNamesJa[4] = {"打点 (S)", "弓 (B)", "収音点 L", "収音点 R"};
const juce::Colour kColours[4] = {juce::Colour(0xffe0893a), juce::Colour(0xff4fc3d9), juce::Colour(0xffe8e8e8), juce::Colour(0xffa8b0bc)};
const char* kLetters[4] = {"S", "B", "L", "R"};

// 初期位置 (m)
bz16::Vec2 defaultPos(int pt)
{
    using P = bz16::Positions;
    switch (pt) {
        case 0: return {P::strikeX, P::strikeY};
        case 1: return {P::bowX, P::bowY};
        case 2: return {P::pickupX, P::pickupY};
        default: return {P::pickupRX, P::pickupRY};
    }
}

bz16::outline::Anchors anchorsOf(const bz16::CustomOutline& o)
{
    bz16::outline::Anchors a;
    for (int i = 0; i < bz16::outline::kAnchors; ++i) a[size_t(i)] = {o[size_t(2 * i)], o[size_t(2 * i + 1)]};
    return a;
}

std::vector<double> gridPoints()
{
    std::vector<double> pts;
    for (double y = -0.25; y <= 0.25; y += 0.004)
        for (double x = -0.25; x <= 0.25; x += 0.004) { pts.push_back(x); pts.push_back(y); }
    return pts;
}
}  // namespace

PositionView::PositionView(BZ16Processor& p) : proc(p), surface(p)
{
    stdPoly = bz16::outline::polygon(bz16::outline::standard());
    stdCands = bz16::outline::mapCandidates(stdPoly, gridPoints(), 100000);
    poly = stdPoly;
    cands = stdCands;

    for (int i = 0; i < 8; ++i) {
        auto& k = knobs[size_t(i)];
        k.slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        k.slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 18);
        k.slider.setWantsKeyboardFocus(false);
        addAndMakeVisible(k.slider);
        k.attachment = std::make_unique<SliderAttachment>(proc.apvts, kIds[i], k.slider);
        k.slider.textFromValueFunction = [](double v) { return juce::String(v, 1) + " cm"; };
        k.slider.updateText();
        k.label.setText(i % 2 == 0 ? "X" : "Y", juce::dontSendNotification);
        k.label.setJustificationType(juce::Justification::centred);
        addAndMakeVisible(k.label);
        // 収音点のつまみを Auto のまま回したら Manual にする
        if (i >= 4) k.slider.onDragStart = [this] { ensureManual(); };
    }
    for (int g = 0; g < 4; ++g) {
        auto& l = groupLabels[size_t(g)];
        l.setJustificationType(juce::Justification::centred);
        l.setColour(juce::Label::textColourId, kColours[g]);
        addAndMakeVisible(l);
    }
    pickupBox.addItemList({"Auto", "Manual"}, 1);
    pickupBox.setWantsKeyboardFocus(false);
    addAndMakeVisible(pickupBox);
    pickupAttachment = std::make_unique<ComboAttachment>(proc.apvts, "pickup", pickupBox);
    pickupLabel.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(pickupLabel);

    warning.setColour(juce::Label::textColourId, juce::Colour(0xffe0a040));
    warning.setJustificationType(juce::Justification::topLeft);
    addAndMakeVisible(warning);
    hint.setColour(juce::Label::textColourId, juce::Colours::white.withAlpha(0.55f));
    hint.setJustificationType(juce::Justification::topLeft);
    hint.setFont(juce::FontOptions(12.f));
    addAndMakeVisible(hint);
    {  // 棒の形
        int size = 0;
        const char* js = TablesRodData::getNamedResource("rod_geom_json", size);
        const auto v = juce::JSON::parse(juce::String::fromUTF8(js, size));
        if (const auto* prof = v["bar"]["profiles"].getArray())
            for (const auto& row : *prof) {
                std::vector<float> r;
                if (const auto* a = row.getArray())
                    for (const auto& x : *a) r.push_back(float(double(x)));
                barProfiles.push_back(std::move(r));
            }
        for (int s = 0; s < bz16::kNumRodShapes; ++s)
            if (const auto* pts = v[bz16::rodKey(s + 1)]["points"].getArray())
                for (const auto& q : *pts)
                    if (const auto* a = q.getArray(); a != nullptr && a->size() == 3)
                        rodPoints[size_t(s)].push_back({float(double((*a)[0])), float(double((*a)[1])), float(double((*a)[2]))});
    }
    applyLanguage();
    startTimerHz(15);
}

void PositionView::applyLanguage()
{
    using Lang::tr;
    for (int g = 0; g < 4; ++g)
        groupLabels[size_t(g)].setText(juce::String::fromUTF8(Lang::isJapanese() ? kGroupNamesJa[g] : kGroupNamesEn[g]), juce::dontSendNotification);
    pickupBox.setTooltip(tr("Auto: 決まった収音点（マレットと弓で別の点）。Manual: L と R の点",
                            "Auto: the default pickups (different for mallet and bow). Manual: the L and R points"));
    pickupLabel.setText(tr("収音点", "Pickup"), juce::dontSendNotification);
    if (rodMode)
        hint.setText(tr("Bar・Rod では打点（S）・弓（B）・収音点（L・R）の位置は決まっていて、動かせません。収音点はふつう両端（Wire の L は長さの 0.175）、弓はふつう端の近くです（Triangle の Mid・High は長さの 1/5）。",
                        "With Bar and Rod the strike (S), bow (B) and pickup (L, R) points are fixed and cannot be moved. The pickups are usually at both ends (Wire L: 0.175 of the length); the bow is usually near one end (Triangle Mid and High: 1/5 of the length)."),
                     juce::dontSendNotification);
    else
    hint.setText(tr("板の上の S（打点）・B（弓・フィードバック）・L と R（収音点）をドラッグします。ダブルクリックで初期位置に戻ります。"
                    "Custom で輪郭を変えると、位置も輪郭に合わせて動きます。Edge が Clamped のとき、B が初期位置なら Bow mode ごとに鳴りやすい点を使います。",
                    "Drag S (strike), B (bow / feedback), L and R (pickups) on the plate. Double-click a point to reset it. "
                    "Positions follow the outline when Custom has a different outline. With a clamped edge, B at its default uses a point suited to each Bow mode."),
                 juce::dontSendNotification);
    warning.setText({}, juce::dontSendNotification);
    repaint();
}

PositionView::~PositionView() { stopTimer(); }

float PositionView::param(const char* id) const { return proc.apvts.getRawParameterValue(id)->load(); }

void PositionView::setParam(const char* id, float v)
{
    auto* p = proc.apvts.getParameter(id);
    p->setValueNotifyingHost(p->convertTo0to1(v));
}

bool PositionView::manual() const { return param("pickup") > 0.5f; }
bool PositionView::mallet() const { return int(param("exciter")) == int(bz16::Exciter::Mallet); }
int PositionView::rodAxis() const
{
    const int s = int(param("surface"));
    if (s == bz16::kBarSurface) return 0;
    if (s == bz16::kRodSurface) return 1 + juce::jlimit(0, bz16::kNumRodShapes - 1, int(param("rodshape")));
    return -1;
}

void PositionView::setRodMode(bool on)
{
    if (rodMode == on) return;
    rodMode = on;
    drag = -1;
    for (auto& k : knobs) { k.slider.setEnabled(!on); k.slider.setAlpha(on ? 0.4f : 1.f); k.label.setAlpha(on ? 0.4f : 1.f); }
    for (auto& l : groupLabels) l.setAlpha(on ? 0.4f : 1.f);
    pickupBox.setEnabled(!on);
    pickupBox.setAlpha(on ? 0.4f : 1.f);
    pickupLabel.setAlpha(on ? 0.4f : 1.f);
    applyLanguage();
}

bool PositionView::clamped() const { return param("edge") > 0.5f || int(param("surface")) == bz16::kDrumSurface; }

bz16::Vec2 PositionView::paramPos(int pt) const
{
    // 標準の輪郭のドラムヘッドは弓の点が縁を固定した板と違う (Mid がモード 5)。描いた輪郭では縁を固定した板の点を写す
    const auto d = bz16::Engine::Spots::defaults(clamped(), standard && int(param("surface")) == bz16::kDrumSurface);
    if (pt >= PickL && !manual()) {
        if (mallet()) return pt == PickL ? bz16::Vec2 {d.pickupX, d.pickupY} : bz16::Vec2 {d.pickupRX, d.pickupRY};
        // 標準の輪郭のドラムヘッドの Mid は専用の収音点 (音源と同じ)
        if (d.midPickup && juce::jlimit(0, 2, int(param("bowmode"))) == 1)
            return pt == PickL ? bz16::Vec2 {d.midPickupX, d.midPickupY} : bz16::Vec2 {d.midPickupRX, d.midPickupRY};
        return pt == PickL ? bz16::Vec2 {d.bowPickupX, d.bowPickupY} : bz16::Vec2 {d.bowPickupRX, d.bowPickupRY};
    }
    const bz16::Vec2 q {param(kIds[2 * pt]) * 0.01, param(kIds[2 * pt + 1]) * 0.01};
    // 弓が既定の位置のままなら、音源と同じく Bow mode ごとの既定の点 (縁を固定した板ではモードごとに違う)
    if (pt == Bow && std::abs(q.x - bz16::Positions::bowX) < 1e-5 && std::abs(q.y - bz16::Positions::bowY) < 1e-5) {
        const int m = juce::jlimit(0, 2, int(param("bowmode")));
        return {d.bowX[m], d.bowY[m]};
    }
    return q;
}

bz16::Vec2 PositionView::shown(int pt) const
{
    return bz16::outline::mapPointFast(stdPoly, standard ? stdPoly : poly, paramPos(pt), standard ? stdCands : cands);
}

void PositionView::setParamPos(int pt, bz16::Vec2 q)
{
    // 表示している輪郭の上の点 → 今の輪郭の座標 (音源の写し方の逆)。今の輪郭の内側 (縁から 5mm) に収める
    const auto P = standard ? bz16::outline::mapPointFast(stdPoly, stdPoly, q, stdCands)
                            : bz16::outline::mapPointFast(poly, stdPoly, q, stdCands);
    setParam(kIds[2 * pt], float(P.x * 100));
    setParam(kIds[2 * pt + 1], float(P.y * 100));
}

void PositionView::ensureManual()
{
    if (manual()) return;
    const auto l = paramPos(PickL), r = paramPos(PickR);
    setParam(kIds[4], float(l.x * 100)); setParam(kIds[5], float(l.y * 100));
    setParam(kIds[6], float(r.x * 100)); setParam(kIds[7], float(r.y * 100));
    setParam("pickup", 1.f);
}

void PositionView::resetPoint(int pt)
{
    const auto d = defaultPos(pt);
    if (pt >= PickL) ensureManual();
    setParam(kIds[2 * pt], float(d.x * 100));
    setParam(kIds[2 * pt + 1], float(d.y * 100));
}

void PositionView::refreshOutline()
{
    const int surf = int(param("surface"));
    const auto o = proc.getCustomOutline();
    if (surf == shownSurface && o == shownOutline && !poly.empty()) return;
    shownSurface = surf;
    shownOutline = o;
    standard = (surf != bz16::kCustomSurface && surf != bz16::kDrumSurface) || bz16::isStandardOutline(o);
    if (standard) {
        poly = stdPoly;
        cands = stdCands;
    } else {
        poly = bz16::outline::polygon(anchorsOf(o));
        cands = bz16::outline::mapCandidates(poly, gridPoints(), 100000);
    }
    resized();
}

void PositionView::timerCallback()
{
    if (!isShowing()) return;
    refreshOutline();
    setRodMode(rodAxis() >= 0);
    juce::String w;
    if (!mallet() && !rodMode) {
        const float c = proc.bowCoupling();
        const bool fb = int(param("exciter")) == int(bz16::Exciter::Feedback);
        using Lang::tr;
        const juce::String what = fb ? tr("フィードバック", "Feedback") : tr("弓", "Bow");
        const juce::String amt = tr("（初期位置の ", "(") + juce::String(c, 2) + tr(" 倍）", " x the default point)");
        if (fb ? c < 0.1f : c < 0.25f)
            w = what + tr("の点が、鳴らすモードの節の上にあります", " point is on a node of the bowed mode ") + amt
                + tr("。ここでは持続しません。", ": it will not sustain here.");
        else if (!fb && c < 0.5f)
            w = what + tr("の点が節に近い位置です", " point is close to a node ") + amt
                + tr("。持続しないか、小さな音になるかもしれません。", ": it may not sustain, or sound quiet.");
    }
    // 縁を固定した板: 縁の近くはほとんど動かないので、打点・収音点が縁に近いと音が小さくなる (音源が比を計算する。
    // 低い 6 モードの大きさの既定の位置に対する比。0.25 で約 −9dB、0.08 で約 −18dB、edgecheck near)
    {
        using Lang::tr;
        const bool mal = mallet(), man = manual();
        struct Item { int idx; bool used; juce::String name; };
        const Item items[] = {{0, mal, tr("打点（S）", "Strike point (S)")},
                              {1, man, tr("収音点 L", "Pickup L")},
                              {2, man, tr("収音点 R", "Pickup R")}};
        for (const auto& it : items) {
            if (!it.used || rodMode) continue;
            const float c = proc.edgeCoupling(it.idx);
            juce::String line;
            if (c < 0.08f)
                line = it.name + tr("が固定した縁に近く、ほとんど音が出ません（初期位置の ", " is close to the clamped edge and gives almost no sound (")
                       + juce::String(c, 2) + tr(" 倍）。内側へ動かしてください。", " x the default point). Move it inwards.");
            else if (c < 0.25f)
                line = it.name + tr("が固定した縁に近く、音が小さくなります（初期位置の ", " is close to the clamped edge, so the sound is quieter (")
                       + juce::String(c, 2) + tr(" 倍）。", " x the default point).");
            if (line.isNotEmpty()) w = w.isEmpty() ? line : w + juce::newLine + line;
        }
    }
    if (warning.getText() != w) warning.setText(w, juce::dontSendNotification);
    // Auto の収音点のつまみは薄く (回すと Manual になる)
    const float alpha = rodMode ? 0.4f : manual() ? 1.f : 0.45f;
    for (int i = 4; i < 8; ++i) knobs[size_t(i)].slider.setAlpha(alpha);
    if (surface.update() || rodMode) repaint();
    else repaint(plateArea.toNearestInt().expanded(int(kMarkR) + 4));
}

void PositionView::visibilityChanged()
{
    if (isVisible()) refreshOutline();
}

juce::Point<float> PositionView::toScreen(bz16::Vec2 q) const
{
    return {float(plateArea.getCentreX() + (q.x - cx) * scale), float(plateArea.getCentreY() - (q.y - cy) * scale)};
}

bz16::Vec2 PositionView::toMetres(juce::Point<float> p) const
{
    return {cx + (p.x - plateArea.getCentreX()) / scale, cy - (p.y - plateArea.getCentreY()) / scale};
}

int PositionView::hit(juce::Point<float> p) const
{
    // 上に描いたもの (R, L, B, S の順) を先に拾う
    for (int pt = kNumPts - 1; pt >= 0; --pt)
        if (toScreen(shown(pt)).getDistanceFrom(p) <= kMarkR + 4) return pt;
    return -1;
}

void PositionView::paint(juce::Graphics& g)
{
    if (const int ra = rodAxis(); ra >= 0) {
        paintRod(g, ra);
        return;
    }
    juce::Path pa;
    for (size_t i = 0; i < poly.size(); ++i) {
        const auto q = toScreen(poly[i]);
        if (i == 0) pa.startNewSubPath(q); else pa.lineTo(q);
    }
    pa.closeSubPath();
    g.setColour(juce::Colour(0xff3a3f47));
    g.fillPath(pa);
    // 今の形の高さで色分け (印が見えるよう少し薄く)
    surface.draw(g, [this](double x, double y) { return toScreen({x, y}); }, 0.8f);
    if (clamped()) {  // 縁を固定: 枠を太い線で描く
        g.setColour(juce::Colour(0xff9aa3ad));
        g.strokePath(pa, juce::PathStrokeType(6.f));
    } else {
        g.setColour(juce::Colours::white.withAlpha(0.35f));
        g.strokePath(pa, juce::PathStrokeType(1.5f));
    }

    const bool mal = mallet(), man = manual();
    for (int pt = 0; pt < kNumPts; ++pt) {
        const auto c = toScreen(shown(pt));
        // 今の励振で使わない点 (マレットの弓、弓・フィードバックの打点) は薄く、Auto の収音点は中抜き
        const bool used = pt == Strike ? mal : pt == Bow ? !mal : true;
        auto col = kColours[pt].withAlpha(used ? 1.f : 0.35f);
        const juce::Rectangle<float> r(c.x - kMarkR, c.y - kMarkR, 2 * kMarkR, 2 * kMarkR);
        if (pt >= PickL && !man) {
            g.setColour(juce::Colour(0xff1e2126));
            g.drawEllipse(r, 4.f);
            g.setColour(col);
            g.drawEllipse(r, 2.f);
        } else {
            g.setColour(juce::Colour(0xff1e2126));  // 色分けした板の上でも見えるよう、暗い縁取り
            g.fillEllipse(r.expanded(2.f));
            g.setColour(col);
            g.fillEllipse(r);
            g.setColour(juce::Colour(0xff1e2126));
        }
        g.setFont(juce::FontOptions(12.f, juce::Font::bold));
        g.drawText(kLetters[pt], r, juce::Justification::centred);
    }
    g.setColour(juce::Colours::white.withAlpha(0.5f));
    g.setFont(juce::FontOptions(11.f));
    g.setColour(juce::Colours::white.withAlpha(0.7f));
    g.setFont(juce::FontOptions(12.f));
    g.drawText(surface.label() + (man ? juce::String() : Lang::tr("   （収音点: Auto）", "   (pickups: Auto)")), plateArea.toNearestInt().removeFromBottom(14).translated(0, 16),
               juce::Justification::centred);
}

void PositionView::resized()
{
    auto r = getLocalBounds();
    auto left = r.removeFromLeft(juce::jmin(r.getHeight() - 20, 320));
    plateArea = left.withTrimmedBottom(20).toFloat().reduced(6);
    double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
    for (const auto& q : poly) { x0 = std::min(x0, q.x); y0 = std::min(y0, q.y); x1 = std::max(x1, q.x); y1 = std::max(y1, q.y); }
    if (x1 > x0 && y1 > y0) {
        scale = 0.94 * std::min(plateArea.getWidth() / (x1 - x0), plateArea.getHeight() / (y1 - y0));
        cx = 0.5 * (x0 + x1);
        cy = 0.5 * (y0 + y1);
    }
    r.removeFromLeft(16);
    auto row = r.removeFromTop(130);
    const int gw = row.getWidth() / 4;
    for (int g = 0; g < 4; ++g) {
        auto col = row.removeFromLeft(gw).reduced(4, 0);
        groupLabels[size_t(g)].setBounds(col.removeFromTop(20));
        for (int k = 0; k < 2; ++k) {
            auto& kn = knobs[size_t(2 * g + k)];
            auto c = col.removeFromLeft(col.getWidth() / (2 - k)).reduced(2, 0);
            kn.label.setBounds(c.removeFromTop(16));
            kn.slider.setBounds(c);
        }
    }
    r.removeFromTop(8);
    auto prow = r.removeFromTop(26);
    pickupLabel.setBounds(prow.removeFromLeft(60));
    prow.removeFromLeft(6);
    pickupBox.setBounds(prow.removeFromLeft(110));
    r.removeFromTop(10);
    warning.setBounds(r.removeFromTop(56));  // 弓・縁の近さで最大数行
    hint.setBounds(r.removeFromTop(50));
}

void PositionView::mouseDown(const juce::MouseEvent& e)
{
    drag = rodMode ? -1 : hit(e.position);
    if (drag < 0) return;
    if (drag >= PickL) ensureManual();
    for (int k = 0; k < 2; ++k) proc.apvts.getParameter(kIds[2 * drag + k])->beginChangeGesture();
}

void PositionView::mouseDrag(const juce::MouseEvent& e)
{
    if (drag < 0) return;
    setParamPos(drag, toMetres(e.position));
    repaint();
}

void PositionView::mouseUp(const juce::MouseEvent&)
{
    if (drag >= 0)
        for (int k = 0; k < 2; ++k) proc.apvts.getParameter(kIds[2 * drag + k])->endChangeGesture();
    drag = -1;
}

void PositionView::mouseDoubleClick(const juce::MouseEvent& e)
{
    const int pt = rodMode ? -1 : hit(e.position);
    if (pt >= 0) resetPoint(pt);
    repaint();
}

// 棒を描く。位置は音源と同じ固定の点 (Engine::rodSpots)。表の x (−0.12〜0.12) を棒の長さの割合 s に直して置く
void PositionView::paintRod(juce::Graphics& g, int axis)
{
    const auto area = plateArea;
    const auto sp = bz16::Engine::rodSpots(axis);
    const bool mal = mallet();
    const int bm = juce::jlimit(0, 2, int(param("bowmode")));
    auto frac = [](double x) { return float(juce::jlimit(0.0, 1.0, (x + 0.12) / 0.24)); };
    const float sPts[4] = {frac(sp.strikeX), frac(sp.bowX[bm]), frac(mal ? sp.pickupX : sp.bowPickupX), frac(mal ? sp.pickupRX : sp.bowPickupRX)};
    std::array<juce::Point<float>, 4> at;
    const auto body = juce::Colour(0xffb9c2cc), edgeCol = juce::Colour(0xff1e2126);
    juce::String name;

    if (axis == 0) {  // Bar: 横から見た図 (厚さは 3 倍に強調)。上の面が平らで、裏を削る
        const float k = juce::jlimit(0.f, 1.f, param("shape"));
        const int nP = int(barProfiles.size());
        std::vector<float> prof;
        if (nP > 0) {
            const float f = k * float(nP - 1);
            const int i0 = juce::jlimit(0, nP - 1, int(f)), i1 = juce::jmin(nP - 1, i0 + 1);
            const float t = f - float(i0);
            for (size_t j = 0; j < barProfiles[size_t(i0)].size(); ++j)
                prof.push_back((1 - t) * barProfiles[size_t(i0)][j] + t * barProfiles[size_t(i1)][j]);
        }
        const float L = 0.40f, T = 0.02f * 3.f;
        const float sc = 0.92f * juce::jmin(area.getWidth() / L, area.getHeight() / (T * 4));
        const float x0 = area.getCentreX() - 0.5f * L * sc, yTop = area.getCentreY() - 0.5f * T * sc;
        juce::Path p;
        p.startNewSubPath(x0, yTop);
        p.lineTo(x0 + L * sc, yTop);
        const int n = int(prof.size());
        for (int j = n - 1; j >= 0; --j)
            p.lineTo(x0 + L * sc * float(j) / float(juce::jmax(1, n - 1)), yTop + T * sc * prof[size_t(j)]);
        p.closeSubPath();
        g.setColour(body.withAlpha(0.85f));
        g.fillPath(p);
        g.setColour(juce::Colours::white.withAlpha(0.5f));
        g.strokePath(p, juce::PathStrokeType(1.5f));
        for (int i = 0; i < 4; ++i) at[size_t(i)] = {x0 + L * sc * sPts[i], yTop};
        name = juce::String("Bar  -  Morph ") + juce::String(k, 2) + Lang::tr("（裏の削り）", " (undercut)");
    } else {  // Rod: 斜め上から見た図 (中心線を太い線で)
        const auto& pts = rodPoints[size_t(axis - 1)];
        const float az = juce::degreesToRadians(35.f), el = juce::degreesToRadians(28.f);
        auto proj = [&](const std::array<float, 3>& q) {
            const float x = std::cos(az) * q[0] - std::sin(az) * q[1];
            const float y = std::sin(az) * q[0] + std::cos(az) * q[1];
            return std::pair<juce::Point<float>, float> {{x, -(std::cos(el) * q[2] - std::sin(el) * y)}, std::sin(el) * q[2] + std::cos(el) * y};
        };
        std::vector<juce::Point<float>> p2;
        std::vector<float> depth;
        float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
        for (const auto& q : pts) {
            const auto [pp, d] = proj(q);
            p2.push_back(pp);
            depth.push_back(d);
            x0 = juce::jmin(x0, pp.x); x1 = juce::jmax(x1, pp.x); y0 = juce::jmin(y0, pp.y); y1 = juce::jmax(y1, pp.y);
        }
        if (p2.size() >= 2) {
            const float sc = 0.85f * juce::jmin(area.getWidth() / juce::jmax(1e-3f, x1 - x0), area.getHeight() / juce::jmax(1e-3f, y1 - y0));
            const juce::Point<float> c {0.5f * (x0 + x1), 0.5f * (y0 + y1)};
            for (auto& q : p2) q = area.getCentre() + (q - c) * sc;
            // 奥の部分から描く (手前ほど明るく)
            const auto [dmin, dmax] = std::minmax_element(depth.begin(), depth.end());
            std::vector<size_t> order(p2.size() - 1);
            for (size_t i = 0; i < order.size(); ++i) order[i] = i;
            std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return depth[a] + depth[a + 1] > depth[b] + depth[b + 1]; });
            for (size_t i : order) {
                const float d = (0.5f * (depth[i] + depth[i + 1]) - *dmin) / juce::jmax(1e-6f, *dmax - *dmin);
                g.setColour(edgeCol);
                g.drawLine({p2[i], p2[i + 1]}, 9.f);
                g.setColour(body.withMultipliedBrightness(0.6f + 0.5f * (1.f - d)));
                g.drawLine({p2[i], p2[i + 1]}, 6.f);
            }
            auto along = [&](float s) {
                const float f = s * float(p2.size() - 1);
                const size_t i = size_t(juce::jlimit(0, int(p2.size()) - 2, int(f)));
                const float t = f - float(i);
                return p2[i] + (p2[i + 1] - p2[i]) * t;
            };
            for (int i = 0; i < 4; ++i) at[size_t(i)] = along(sPts[i]);
        }
        static const char* names[] = {"Straight", "Fork", "Triangle", "Helix", "Wire"};
        name = juce::String("Rod  -  ") + names[juce::jlimit(0, 4, axis - 1)];
    }

    // 印 (L・R は両端、B は端の近くで重なりやすいので、少しずらして描く)
    const juce::Point<float> offs[4] = {{0, -16}, {0, 16}, {14, -16}, {-14, -16}};
    for (int pt = 0; pt < kNumPts; ++pt) {
        const bool used = pt == Strike ? mal : pt == Bow ? !mal : true;
        const auto c = at[size_t(pt)] + offs[pt];
        g.setColour(kColours[pt].withAlpha(used ? 0.8f : 0.3f));
        g.drawLine({at[size_t(pt)], c}, 1.5f);
        const juce::Rectangle<float> r(c.x - kMarkR, c.y - kMarkR, 2 * kMarkR, 2 * kMarkR);
        g.setColour(edgeCol);
        g.fillEllipse(r.expanded(2.f));
        g.setColour(kColours[pt].withAlpha(used ? 1.f : 0.35f));
        g.fillEllipse(r);
        g.setColour(edgeCol);
        g.setFont(juce::FontOptions(12.f, juce::Font::bold));
        g.drawText(kLetters[pt], r, juce::Justification::centred);
    }
    g.setColour(juce::Colours::white.withAlpha(0.7f));
    g.setFont(juce::FontOptions(12.f));
    g.drawText(name + Lang::tr("   （位置は固定）", "   (fixed points)"), area.toNearestInt().removeFromBottom(14).translated(0, 16), juce::Justification::centred);
}
