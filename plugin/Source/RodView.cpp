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
const juce::Colour kAccent(0xffe0893a);

// 削りのエディターの中の並び
struct EditorRows { juce::Rectangle<int> head, profile, caption, tune, presets, status; };
EditorRows editorRows(juce::Rectangle<int> e)
{
    EditorRows r;
    r.head = e.removeFromTop(24);
    r.profile = e.removeFromTop(118);
    r.caption = e.removeFromTop(18);
    e.removeFromTop(4);
    r.tune = e.removeFromTop(26);
    e.removeFromTop(6);
    r.presets = e.removeFromTop(26);
    e.removeFromTop(6);
    r.status = e;
    return r;
}
// 曲げ・ねじれのエディターの中の並び
struct RodRows { juce::Rectangle<int> head, kappa, tau, presets, status; };
RodRows rodRows(juce::Rectangle<int> e)
{
    RodRows r;
    r.head = e.removeFromTop(22);
    r.kappa = e.removeFromTop(90);
    e.removeFromTop(4);
    r.tau = e.removeFromTop(90);
    e.removeFromTop(6);
    r.presets = e.removeFromTop(26);
    e.removeFromTop(6);
    r.status = e;
    return r;
}
}  // namespace

RodView::RodView(BZ16Processor& p) : proc(p)
{
    resetView();
    for (auto* s : {&r2Slider, &r3Slider}) {
        s->setSliderStyle(juce::Slider::LinearBar);
        s->setTextBoxStyle(juce::Slider::TextBoxLeft, false, 60, 24);
        s->setColour(juce::Slider::trackColourId, juce::Colour(0xff3a4a5c));
        addChildComponent(*s);
    }
    r2Slider.setRange(1.5, 8.0, 0.01);
    r3Slider.setRange(2.5, 25.0, 0.01);
    r2Slider.setValue(4.0, juce::dontSendNotification);
    r3Slider.setValue(10.0, juce::dontSendNotification);
    for (auto* b : {&marimbaButton, &xyloButton, &tuneButton, &resetButton}) {
        b->setWantsKeyboardFocus(false);
        addChildComponent(*b);
    }
    tuneButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff4a6a8a));
    auto tune = [this](double r2, double r3) {
        r2Slider.setValue(r2, juce::dontSendNotification);
        r3Slider.setValue(r3, juce::dontSendNotification);
        if (r3 <= r2 * 1.05) return;  // 3 番目は 2 番目より高く
        selectBarCustom();
        proc.requestBarTune(r2, r3);
        repaint();
    };
    marimbaButton.onClick = [tune] { tune(4.0, 10.0); };
    xyloButton.onClick = [tune] { tune(3.0, 6.0); };
    tuneButton.onClick = [this, tune] { tune(r2Slider.getValue(), r3Slider.getValue()); };
    resetButton.onClick = [this] {
        ctrl = bz16::barDefaultCtrl();
        selectBarCustom();
        proc.setBarCtrl(ctrl);
        repaint();
    };
    rodPresetBox.setTextWhenNothingSelected("Preset...");
    for (int i = 0; i < bz16::rodcurve::kNumRodPresets; ++i) rodPresetBox.addItem(bz16::rodcurve::presetName(bz16::rodcurve::Preset(i)), i + 1);
    rodPresetBox.setWantsKeyboardFocus(false);
    rodPresetBox.onChange = [this] {
        const int id = rodPresetBox.getSelectedId();
        if (id <= 0) return;
        rodPresetBox.setSelectedId(0, juce::dontSendNotification);
        rodCtrl = bz16::rodcurve::preset(bz16::rodcurve::Preset(id - 1));
        selectRodCustom();
        proc.setRodCtrl(rodCtrl);
        repaint();
    };
    addChildComponent(rodPresetBox);
    copyButton.setWantsKeyboardFocus(false);
    copyButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff4a6a8a));
    copyButton.onClick = [this] { copyToCustom(); };
    addChildComponent(copyButton);
    startTimerHz(10);
}

RodView::~RodView() { stopTimer(); }

float RodView::param(const char* id) const { return proc.apvts.getRawParameterValue(id)->load(); }

int RodView::rodAxis() const
{
    const int s = proc.surfaceIndex();
    if (s == bz16::kBarSurface) return 0;
    if (s == bz16::kRodSurface) return rodCustom() ? bz16::kRodCustomAxis : 1 + juce::jlimit(0, bz16::kNumRodShapes - 1, int(param("rodshape")));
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

// 今の形 (Bar: Standard、Rod: Straight〜Helix の近似) を Custom に写して、形を Custom にする。描いた形は置き換わる
void RodView::copyToCustom()
{
    const int axis = rodAxis();
    if (axis == 0) {
        ctrl = bz16::barDefaultCtrl();  // Standard の Morph 1 を 5 点に写したもの
        selectBarCustom();
        proc.setBarCtrl(ctrl);
    } else if (axis >= 1 && axis <= 4) {
        rodCtrl = bz16::rodcurve::preset(bz16::rodcurve::Preset(axis - 1));
        selectRodCustom();
        proc.setRodCtrl(rodCtrl);
    }
    repaint();
}

void RodView::selectBarCustom()
{
    if (auto* p = proc.apvts.getParameter("barprofile"); p != nullptr && p->getValue() < 0.5f) {
        p->beginChangeGesture();
        p->setValueNotifyingHost(1.f);
        p->endChangeGesture();
    }
}

RodView::Layout RodView::layout(int axis) const
{
    Layout l;
    auto r = getLocalBounds();
    if (axis >= 0) {  // Bar は削り、Rod は曲げ・ねじれのエディター
        l.view = r.removeFromLeft(juce::jmin(340, r.getWidth() / 3));
        r.removeFromLeft(16);
        l.editor = r.removeFromLeft(juce::jmin(400, r.getWidth() / 2)).reduced(0, 6);
        r.removeFromLeft(20);
    } else {
        l.view = r.removeFromLeft(juce::jmin(620, r.getWidth() / 2));
        r.removeFromLeft(24);
    }
    l.info = r.reduced(0, 6);
    return l;
}

void RodView::resized()
{
    const auto rows = editorRows(layout(0).editor);
    auto t = rows.tune;
    t.removeFromLeft(96);
    r2Slider.setBounds(t.removeFromLeft(78));
    t.removeFromLeft(22);
    r3Slider.setBounds(t.removeFromLeft(78));
    t.removeFromLeft(10);
    tuneButton.setBounds(t.removeFromLeft(juce::jmin(110, t.getWidth())));
    auto pr = rows.presets;
    const int w = (pr.getWidth() - 12) / 3;
    marimbaButton.setBounds(pr.removeFromLeft(w + 16));
    pr.removeFromLeft(6);
    xyloButton.setBounds(pr.removeFromLeft(w + 16));
    pr.removeFromLeft(6);
    resetButton.setBounds(pr);
    rodPresetBox.setBounds(rodRows(layout(1).editor).presets.withWidth(150));
}

juce::Rectangle<float> RodView::profileArea() const { return editorRows(layout(0).editor).profile.toFloat().reduced(14, 10); }

// 制御点 i (中央 0 〜 端 4) の画面の位置。mirrored: 左半分の写し
juce::Point<float> RodView::handlePos(int i, bool mirrored) const
{
    const auto a = profileArea();
    const float u = float(i) / float(bz16::kBarCtrl - 1) * 0.5f * a.getWidth();
    return {a.getCentreX() + (mirrored ? -u : u), a.getY() + float(ctrl[size_t(i)]) * a.getHeight()};
}

std::vector<double> RodView::barFreqs(float k) const
{
    const auto& tab = proc.rodTable();
    std::vector<double> f(size_t(juce::jmax(1, tab.nModes)), 1e6);
    if (barCustom() && status.ready && status.nSteps > 1) {
        const int M = bz16::BarStatus::kStatusModes;
        const float x = juce::jlimit(0.f, 1.f, k) * float(status.nSteps - 1);
        const int s0 = juce::jlimit(0, status.nSteps - 2, int(x));
        const float t = x - float(s0);
        for (int m = 0; m < M && m < int(f.size()); ++m)
            f[size_t(m)] = (1 - t) * status.freqs[size_t(s0 * M + m)] + t * status.freqs[size_t((s0 + 1) * M + m)];
    } else if (tab.hasAxis("bar")) {
        tab.freqs("bar", double(k), f.data());
    }
    return f;
}

void RodView::timerCallback()
{
    const int axis = rodAxis();
    const bool barEdit = axis == 0 && barCustom(), rodEdit = axis >= bz16::kRodCustomAxis;
    for (juce::Component* c : std::initializer_list<juce::Component*> {&r2Slider, &r3Slider, &marimbaButton, &xyloButton, &tuneButton, &resetButton})
        if (c->isVisible() != barEdit) c->setVisible(barEdit);
    if (rodPresetBox.isVisible() != rodEdit) rodPresetBox.setVisible(rodEdit);
    {
        const bool copy = (axis == 0 && !barEdit) || (axis >= 1 && !rodEdit);
        if (copy) {
            // Plate・Drum のページと同じく、真ん中の列のいちばん上の右
            auto head = axis == 0 ? editorRows(layout(0).editor).head : rodRows(layout(1).editor).head;
            // 大きさも Plate・Drum と同じ 210×26 (ボタンの文字の大きさは高さで決まる)
            copyButton.setBounds(juce::Rectangle<int>(juce::jmin(210, head.getWidth() - 8), 26).withPosition(head.getRight() - juce::jmin(210, head.getWidth() - 8), head.getY()));
            const auto t = Lang::tr("Custom で編集", "Edit as Custom");
            if (copyButton.getButtonText() != t) copyButton.setButtonText(t);
            copyButton.setEnabled(!rodWire());
            copyButton.setAlpha(rodWire() ? 0.4f : 1.f);
        }
        if (copyButton.isVisible() != copy) copyButton.setVisible(copy);
    }
    if (!isShowing()) return;
    status = proc.barStatus();
    rodStatus = proc.rodStatus();
    // Custom 以外では、今の形 (の近似) を出す。Wire は表せないので 0
    if (rodDragIdx < 0)
        rodCtrl = rodEdit ? proc.getRodCtrl() : axis >= 1 && axis <= 4 ? bz16::rodcurve::preset(bz16::rodcurve::Preset(axis - 1)) : bz16::RodCtrl {};
    if (status.tuneSerial != lastTuneSerial) {  // Tune の結果を保存する (計算はもう済んでいる)
        if (lastTuneSerial >= 0) proc.setBarCtrl(status.tunedCtrl);
        lastTuneSerial = status.tuneSerial;
    }
    if (dragIdx < 0) ctrl = proc.getBarCtrl();
    juce::String key = juce::String(axis) + "/" + juce::String(param("shape"), 3) + "/" + juce::String(int(param("exciter")))
                       + "/" + juce::String(int(param("bowmode"))) + "/" + juce::String(Lang::version()) + "/" + juce::String(int(barCustom()))
                       + "/" + juce::String(int(status.busy)) + juce::String(int(status.tuning)) + juce::String(int(status.ready))
                       + "/" + juce::String(status.seconds, 3);
    for (double c : ctrl) key << "/" << juce::String(c, 4);
    key << "/" << int(rodStatus.busy) << int(rodStatus.ready) << juce::String(rodStatus.seconds, 3) << rodStatus.targets[0] << rodStatus.targets[1] << rodStatus.targets[2];
    for (double c : rodCtrl.kappa) key << "/" << juce::String(c, 2);
    for (double c : rodCtrl.tau) key << "/" << juce::String(c, 2);
    if (key != shownKey) {
        shownKey = key;
        using Lang::tr;
        tuneButton.setTooltip(tr("指定した倍音の比（いちばん低いモードに対する 2 番目・3 番目）になる削りを求めます（数秒）",
                                 "Find an undercut with the given overtone ratios (2nd and 3rd mode to the lowest; a few seconds)"));
        marimbaButton.setTooltip(tr("マリンバの調律（1 : 4 : 10）で削りを求めます", "Tune the undercut like a marimba bar (1 : 4 : 10)"));
        xyloButton.setTooltip(tr("シロフォンの調律（1 : 3 : 6）で削りを求めます", "Tune the undercut like a xylophone bar (1 : 3 : 6)"));
        resetButton.setTooltip(tr("初期の削り（Standard の Morph 1 とほぼ同じ形）に戻します", "Back to the initial undercut (about the same as Standard at Morph 1)"));
        r2Slider.setTooltip(tr("2 番目のモードの比（いちばん低いモードに対して）。ドラッグまたはダブルクリックで入力", "Ratio of the 2nd mode to the lowest. Drag, or double-click to type"));
        r3Slider.setTooltip(tr("3 番目のモードの比（いちばん低いモードに対して）", "Ratio of the 3rd mode to the lowest"));
        repaint();
    }
}

void RodView::mouseDown(const juce::MouseEvent& e)
{
    lastDrag = e.position;
    dragIdx = -1;
    rodDragGraph = rodDragIdx = -1;
    if (rodAxis() >= 1 && rodAxis() < bz16::kRodCustomAxis) return;  // Custom 以外は見るだけ
    if (rodAxis() == 0 && !barCustom()) return;
    if (rodAxis() >= 1) {  // 曲げ・ねじれの点
        float best = 12.f;
        for (int w = 0; w < 2; ++w)
            for (int i = 0; i < bz16::kRodCtrl; ++i) {
                const float d = rodHandlePos(w, i).getDistanceFrom(e.position);
                if (d < best) { best = d; rodDragGraph = w; rodDragIdx = i; }
            }
        return;
    }
    if (rodAxis() != 0 || !profileArea().expanded(14).contains(e.position)) return;
    float best = 16.f;
    for (int i = 0; i < bz16::kBarCtrl; ++i)
        for (bool m : {false, true}) {
            const float d = handlePos(i, m).getDistanceFrom(e.position);
            if (d < best) { best = d; dragIdx = i; }
        }
}

void RodView::mouseUp(const juce::MouseEvent&)
{
    if (dragIdx >= 0) proc.setBarCtrl(ctrl);  // 離したら計算を頼む (約 1 秒)
    if (rodDragIdx >= 0) proc.setRodCtrl(rodCtrl);  // 離したら計算を頼む (約 0.3〜1 秒)
    dragIdx = -1;
    rodDragGraph = rodDragIdx = -1;
}

void RodView::mouseDrag(const juce::MouseEvent& e)
{
    if (rodDragIdx >= 0) {
        const auto a = graphArea(rodDragGraph);
        const double v = juce::jlimit(-1.0, 1.0, double((a.getCentreY() - e.position.y) / (0.5f * a.getHeight()))) * rodMax(rodDragGraph);
        auto& x = rodValues(rodDragGraph)[size_t(rodDragIdx)];
        if (std::abs(v - x) > 1e-3) {
            x = std::round(v * 10) / 10;
            selectRodCustom();
            repaint();
        }
        return;
    }
    if (dragIdx >= 0) {
        const auto a = profileArea();
        const double t = juce::jlimit(bz16::kBarMinThick, 1.0, double((e.position.y - a.getY()) / a.getHeight()));
        if (std::abs(t - ctrl[size_t(dragIdx)]) > 1e-4) {
            ctrl[size_t(dragIdx)] = std::round(t * 1e3) / 1e3;
            selectBarCustom();
            repaint();
        }
        return;
    }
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
    if (rodAxis() >= bz16::kRodCustomAxis) {  // 曲げ・ねじれの点を 0 に
        for (int w = 0; w < 2; ++w)
            for (int i = 0; i < bz16::kRodCtrl; ++i)
                if (rodHandlePos(w, i).getDistanceFrom(e.position) < 12.f) {
                    rodDragGraph = rodDragIdx = -1;
                    rodValues(w)[size_t(i)] = 0;
                    selectRodCustom();
                    proc.setRodCtrl(rodCtrl);
                    repaint();
                    return;
                }
    }
    if (rodAxis() == 0 && barCustom() && profileArea().expanded(14).contains(e.position)) {  // 削りを初期値に
        dragIdx = -1;
        ctrl = bz16::barDefaultCtrl();
        selectBarCustom();
        proc.setBarCtrl(ctrl);
        repaint();
    }
}

void RodView::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (!viewArea.contains(e.position)) return;
    zoom = juce::jlimit(0.4, 3.0, zoom * std::exp(double(w.deltaY) * 0.8));
    repaint();
}

void RodView::selectRodCustom()
{
    if (auto* p = dynamic_cast<juce::AudioParameterChoice*>(proc.apvts.getParameter("rodshape")); p != nullptr && p->getIndex() != bz16::kNumRodShapes) {
        p->beginChangeGesture();
        p->setValueNotifyingHost(p->convertTo0to1(float(bz16::kNumRodShapes)));
        p->endChangeGesture();
    }
}

// グラフの描く範囲 (制御点は左端 = 始まりの端、右端 = 終わりの端)
juce::Rectangle<float> RodView::graphArea(int which) const
{
    const auto rows = rodRows(layout(1).editor);
    auto r = (which == 0 ? rows.kappa : rows.tau).toFloat();
    r.removeFromLeft(50);  // 名前と目盛り
    return r.reduced(10, 8);
}

juce::Point<float> RodView::rodHandlePos(int which, int i) const
{
    const auto a = graphArea(which);
    const double v = rodValues(which)[size_t(i)] / rodMax(which);
    return {a.getX() + a.getWidth() * float(i) / float(bz16::kRodCtrl - 1), a.getCentreY() - float(v) * 0.5f * a.getHeight()};
}

void RodView::paintRodEditor(juce::Graphics& g, juce::Rectangle<int> area, int axis)
{
    using Lang::tr;
    const auto rows = rodRows(area);
    const bool custom = axis >= bz16::kRodCustomAxis;
    g.setColour(juce::Colours::white.withAlpha(0.9f));
    g.setFont(juce::FontOptions(15.f, juce::Font::bold));
    g.drawText(tr("曲げとねじれ", "Bend and twist"), rows.head, juce::Justification::centredLeft);
    g.setFont(juce::FontOptions(12.f));
    g.setColour(custom ? kAccent : juce::Colours::white.withAlpha(0.55f));
    if (custom) g.drawText("Shape: Custom", rows.head, juce::Justification::centredRight);  // Custom 以外はここに「Custom で編集」
    for (int w = 0; w < 2; ++w) {
        const auto row = (w == 0 ? rows.kappa : rows.tau);
        g.setColour(juce::Colour(0xff1b1e23));
        g.fillRoundedRectangle(row.toFloat(), 6.f);
        const auto a = graphArea(w);
        // 名前・単位と目盛り (±最大)
        auto lab = row.withWidth(58).reduced(6, 0);
        g.setColour(juce::Colours::white.withAlpha(0.85f));
        g.setFont(juce::FontOptions(12.5f, juce::Font::bold));
        g.drawText(w == 0 ? tr("曲げ", "Bend") : tr("ねじれ", "Twist"), lab.withY(int(a.getCentreY()) - 16).withHeight(16), juce::Justification::centredLeft);
        g.setFont(juce::FontOptions(11.f));
        g.setColour(juce::Colours::white.withAlpha(0.5f));
        g.drawText("1/m", lab.withY(int(a.getCentreY())).withHeight(14), juce::Justification::centredLeft);
        g.setColour(juce::Colours::white.withAlpha(0.4f));
        g.drawText("+" + juce::String(int(rodMax(w))), lab.withY(int(a.getY()) - 7).withHeight(14), juce::Justification::centredRight);
        g.drawText(juce::String(-int(rodMax(w))), lab.withY(int(a.getBottom()) - 7).withHeight(14), juce::Justification::centredRight);
        g.setColour(juce::Colours::white.withAlpha(0.18f));
        g.drawHorizontalLine(int(a.getCentreY()), a.getX(), a.getRight());
        g.setColour(juce::Colours::white.withAlpha(0.08f));
        g.drawHorizontalLine(int(a.getY()), a.getX(), a.getRight());
        g.drawHorizontalLine(int(a.getBottom()), a.getX(), a.getRight());
        // 間の曲線 (Catmull-Rom、計算と同じ)
        juce::Path p;
        const auto& vals = rodValues(w);
        for (int j = 0; j <= 120; ++j) {
            const double u = double(j) / 120;
            const double v = juce::jlimit(-1.0, 1.0, bz16::rodcurve::at(vals, u) / rodMax(w));
            const juce::Point<float> q(a.getX() + float(u) * a.getWidth(), a.getCentreY() - float(v) * 0.5f * a.getHeight());
            if (j == 0) p.startNewSubPath(q); else p.lineTo(q);
        }
        if (!custom && rodWire()) {
            if (w == 0) {
                g.setColour(juce::Colours::white.withAlpha(0.5f));
                g.setFont(juce::FontOptions(12.f));
                g.drawFittedText(tr("Wire は 13 点の曲げ・ねじれでは表せません", "Wire cannot be drawn with 13 bend and twist points"), a.toNearestInt(),
                                 juce::Justification::centred, 2);
            }
            continue;
        }
        g.setColour((w == 0 ? juce::Colour(0xff4fc3d9) : kAccent).withAlpha(0.9f));
        g.strokePath(p, juce::PathStrokeType(1.6f));
        if (!custom) continue;  // 見るだけ (点は出さない)
        for (int i = 0; i < bz16::kRodCtrl; ++i) {
            const auto c = rodHandlePos(w, i);
            const juce::Rectangle<float> rr(c.x - 4.5f, c.y - 4.5f, 9.f, 9.f);
            g.setColour(juce::Colour(0xff1e2126));
            g.fillRect(rr.expanded(1.5f));
            g.setColour(w == 0 ? juce::Colour(0xff4fc3d9) : kAccent);
            g.fillRect(rr);
        }
    }
    if (!custom) {  // 見るだけ
        g.setColour(juce::Colours::white.withAlpha(0.5f));
        g.setFont(juce::FontOptions(11.5f));
        g.drawFittedText(rodWire() ? tr("Wire は自由に曲げた針金で、Custom の点では描けません。Custom の Preset... の Free が近い形です。",
                                        "Wire is a freely bent wire and cannot be drawn with the Custom points. Free in the Custom Preset... is a similar shape.")
                                   : tr("グラフは今の形の曲げ・ねじれ（近似）です。描くには上のボタンで Custom に写します（前に描いた形は置き換わります）。",
                                        "The graphs show the bend and twist of the current shape (approximate). To draw, copy it to Custom with the button above (replaces the shape drawn before)."),
                         rows.status.withHeight(48), juce::Justification::topLeft, 3);
        return;
    }
    // 状態
    juce::String st;
    juce::Colour sc = juce::Colours::white.withAlpha(0.6f);
    if (rodStatus.busy) { st = tr("計算中...", "Computing..."); sc = kAccent; }
    else if (rodStatus.ready) st = tr("完了 (", "Ready (") + juce::String(rodStatus.seconds, 1) + tr(" 秒)", " s)");
    else if (custom) { st = tr("計算を待っています...", "Waiting to compute..."); sc = kAccent; }
    g.setColour(sc);
    g.setFont(juce::FontOptions(12.5f));
    g.drawFittedText(st, rows.status.withHeight(18), juce::Justification::topLeft, 1);
    g.setColour(juce::Colours::white.withAlpha(0.45f));
    g.setFont(juce::FontOptions(11.f));
    g.drawFittedText(tr("左が棒の始まりの端、右が終わりの端。点を上下にドラッグ、ダブルクリックで 0。長さはいつも 60 cm で、曲げ・ねじれの強さだけが変わります。",
                        "Left is the start of the rod, right the end. Drag the points up/down; double-click for 0. The length always stays 60 cm; only the bend and twist change."),
                     rows.status.withTrimmedTop(20).withHeight(32), juce::Justification::topLeft, 2);
    auto pr = rows.presets;
    pr.removeFromLeft(rodPresetBox.getRight() - pr.getX() + 10);
    g.setColour(juce::Colours::white.withAlpha(0.5f));
    g.drawFittedText(tr("初期値は既存の形の近似（Wire は表せないので代わりに Free）", "Presets approximate the fixed shapes (Wire cannot be drawn; Free instead)"), pr,
                     juce::Justification::centredLeft, 2);
}

void RodView::paint(juce::Graphics& g)
{
    const int axis = rodAxis();
    if (axis < 0) return;
    const auto l = layout(axis);
    viewArea = l.view.toFloat().reduced(4);
    g.setColour(juce::Colour(0xff1b1e23));
    g.fillRoundedRectangle(viewArea, 6.f);
    paint3D(g, viewArea, axis);
    if (axis == 0) paintEditor(g, l.editor);
    else paintRodEditor(g, l.editor, axis);
    paintInfo(g, l.info, axis);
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
        const auto prof = barCustom() ? bz16::barCustomProfile(ctrl, double(juce::jlimit(0.f, 1.f, param("shape"))), 200)
                                      : geo.barProfile(param("shape"));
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
        // 描いた Rod は今の曲げ・ねじれ (ドラッグ中の値) の中心線
        const auto pts = axis >= bz16::kRodCustomAxis ? bz16::rodcurve::centreline(rodCtrl) : geo.rodPoints[size_t(axis - 1)];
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
    // 軸の印 (左下。Shape ページの板の立体の図と同じ色)。この図では画面の右が x、上が z、奥が y
    {
        const juce::Point<float> o(area.getX() + 34.f, area.getBottom() - 34.f);
        const V3 axes[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
        const juce::Colour cols[3] = {juce::Colour(0xffe06060), juce::Colour(0xff70c070), juce::Colour(0xff6090e0)};
        const char* names[3] = {"X", "Y", "Z"};
        int idx[3] = {0, 1, 2};
        V3 ra[3];
        for (int i = 0; i < 3; ++i) ra[i] = rotate(axes[i]);
        std::sort(idx, idx + 3, [&](int a, int b) { return ra[a].y > ra[b].y; });  // 奥の軸から
        g.setFont(juce::FontOptions(11.f, juce::Font::bold));
        for (int i : idx) {
            const juce::Point<float> e(o.x + float(ra[i].x) * 20.f, o.y - float(ra[i].z) * 20.f);
            g.setColour(cols[i]);
            g.drawLine(juce::Line<float>(o, e), 2.f);
            const juce::Point<float> t(o.x + float(ra[i].x) * 29.f, o.y - float(ra[i].z) * 29.f);
            g.drawText(names[i], juce::Rectangle<float>(t.x - 7, t.y - 7, 14, 14), juce::Justification::centred);
        }
    }
    g.setColour(juce::Colours::white.withAlpha(0.45f));
    g.setFont(juce::FontOptions(11.f));
    g.drawText(Lang::tr("ドラッグ: 回す   ホイール: 拡大・縮小   ダブルクリック: 元の向き", "Drag: rotate   Wheel: zoom   Double-click: reset"),
               area.toNearestInt().reduced(10, 6), juce::Justification::bottomRight);
    if (axis == 0)
        g.drawText(Lang::tr("厚さは 2 倍に強調", "Thickness x2"), area.toNearestInt().reduced(10, 6), juce::Justification::topRight);
}

void RodView::paintEditor(juce::Graphics& g, juce::Rectangle<int> area)
{
    using Lang::tr;
    const auto rows = editorRows(area);
    const bool custom = barCustom();
    g.setColour(juce::Colours::white.withAlpha(0.9f));
    g.setFont(juce::FontOptions(15.f, juce::Font::bold));
    g.drawText(tr("裏の削り（Morph 1 の形）", "Undercut at Morph 1"), rows.head, juce::Justification::centredLeft);
    g.setFont(juce::FontOptions(12.f));
    g.setColour(custom ? kAccent : juce::Colours::white.withAlpha(0.55f));
    if (custom) g.drawText("Shape: Custom", rows.head, juce::Justification::centredRight);  // Custom 以外はここに「Custom で編集」

    // 横から見た棒: 上の面は平ら、下が裏 (削り)。点線は Standard の Morph 1、橙の線は今の Morph
    const auto a = profileArea();
    g.setColour(juce::Colour(0xff1b1e23));
    g.fillRoundedRectangle(rows.profile.toFloat(), 6.f);
    auto pathOf = [&](auto thick) {
        juce::Path p;
        const int n = 120;
        p.startNewSubPath(a.getX(), a.getY());
        p.lineTo(a.getRight(), a.getY());
        for (int j = n; j >= 0; --j) {
            const double x = double(j) / n, u = std::abs(2 * x - 1);
            p.lineTo(a.getX() + float(x) * a.getWidth(), a.getY() + float(thick(u)) * a.getHeight());
        }
        p.closeSubPath();
        return p;
    };
    g.setColour(juce::Colour(0xffb9c2cc).withAlpha(0.85f));
    if (custom) g.fillPath(pathOf([&](double u) { return bz16::barProfileAt(ctrl, u); }));
    else g.fillPath(pathOf([](double u) { return bz16::barStandardAt(0.65, 0.8, u); }));  // 今鳴っている Standard の Morph 1
    if (custom) {
        juce::Path std = pathOf([](double u) { return bz16::barStandardAt(0.65, 0.8, u); });
        juce::Path dashed;
        const float dash[] = {4.f, 4.f};
        juce::PathStrokeType(1.f).createDashedStroke(dashed, std, dash, 2);
        g.setColour(juce::Colours::white.withAlpha(0.35f));
        g.fillPath(dashed);
    }
    const float k = juce::jlimit(0.f, 1.f, param("shape"));
    if (custom && k < 0.999f) {
        juce::Path now = pathOf([&](double u) { return 1 - double(k) * (1 - bz16::barProfileAt(ctrl, u)); });
        g.setColour(kAccent.withAlpha(0.8f));
        g.strokePath(now, juce::PathStrokeType(1.2f));
    }
    for (int i = 0; i < bz16::kBarCtrl && custom; ++i)
        for (bool m : {false, true}) {
            if (m && i == 0) continue;
            const auto c = handlePos(i, m);
            const juce::Rectangle<float> rr(c.x - 5.f, c.y - 5.f, 10.f, 10.f);
            g.setColour(juce::Colour(0xff1e2126));
            g.fillRect(rr.expanded(1.5f));
            g.setColour(m ? juce::Colour(0xff4fc3d9).withAlpha(0.5f) : juce::Colour(0xff4fc3d9));
            if (m) g.drawRect(rr, 1.5f); else g.fillRect(rr);
        }
    g.setColour(juce::Colours::white.withAlpha(0.45f));
    g.setFont(juce::FontOptions(11.f));
    g.drawText(tr("端", "end"), rows.caption, juce::Justification::centredLeft);
    g.drawText(tr("端", "end"), rows.caption, juce::Justification::centredRight);
    g.drawText(custom ? tr("中央の点から端の点まで上下にドラッグ（左右対称）、ダブルクリックで初期値", "Drag the points up/down, centre to end (symmetric); double-click to reset")
                      : tr("今の形（Standard）を見るだけです", "View only: the current shape (Standard)"),
               rows.caption, juce::Justification::centred);
    if (!custom) {
        g.setColour(juce::Colours::white.withAlpha(0.5f));
        g.setFont(juce::FontOptions(11.5f));
        g.drawFittedText(tr("描くには上のボタンで Custom に写します（前に描いた削りは置き換わります）。", "To draw, copy it to Custom with the button above (replaces the undercut drawn before)."),
                         rows.presets.withHeight(40), juce::Justification::topLeft, 2);
        return;
    }

    // 倍音の比を指定して削りを求める
    g.setColour(juce::Colours::white.withAlpha(0.85f));
    g.setFont(juce::FontOptions(13.f));
    auto t = rows.tune;
    g.drawText(tr("倍音の比  1 :", "Overtones  1 :"), t.removeFromLeft(94), juce::Justification::centredLeft);
    t.removeFromLeft(78);
    g.drawText(":", t.removeFromLeft(22), juce::Justification::centred);

    // 計算の状態
    juce::String st;
    juce::Colour sc = juce::Colours::white.withAlpha(0.6f);
    if (status.tuning) { st = tr("倍音の比から削りを求めています...", "Tuning the undercut..."); sc = kAccent; }
    else if (status.busy) { st = tr("計算中...", "Computing..."); sc = kAccent; }
    else if (status.ready)
        st = tr("完了 (", "Ready (") + juce::String(status.seconds, 1) + tr(" 秒)   Morph 1 で 1 : ", " s)   at Morph 1: 1 : ") + juce::String(status.r2, 2) + " : "
             + juce::String(status.r3, 2);
    else if (custom) { st = tr("計算を待っています...", "Waiting to compute..."); sc = kAccent; }
    g.setColour(sc);
    g.setFont(juce::FontOptions(12.5f));
    g.drawFittedText(st, rows.status.withHeight(20), juce::Justification::topLeft, 1);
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
        line(barCustom() ? tr("アルミの長方形の棒（長さ 40 cm・幅 5 cm・厚さ 2 cm）、両端は自由。Bar profile: Custom（描いた削り）。Morph 0 は削らない棒、1 で描いた形です。",
                              "Rectangular aluminium bar (40 cm long, 5 cm wide, 2 cm thick), free at both ends. Bar profile: Custom (the drawn undercut). Morph 0 is the uncut bar, 1 the drawn profile.")
                         : tr("アルミの長方形の棒（長さ 40 cm・幅 5 cm・厚さ 2 cm）、両端は自由。Morph で裏の中央を削り、1 でマリンバのような倍音（約 1 : 4 : 10）になります。",
                              "Rectangular aluminium bar (40 cm long, 5 cm wide, 2 cm thick), free at both ends. Morph cuts the underside away in the middle; at 1 the overtones are marimba-like (about 1 : 4 : 10)."),
             13.f, dim, 54);
    } else {
        const bool cust = axis >= bz16::kRodCustomAxis;
        line(juce::String("Rod  -  ") + (cust ? "Custom" : kRodNames[axis - 1]), 17.f, white, 26, true);
        static const char* descJa[] = {"まっすぐな棒", "中央で U 字に曲げた棒（音叉の形）", "三角形に曲げた棒（トライアングル）", "3 巻きのらせん", "自由に曲げた針金"};
        static const char* descEn[] = {"A straight rod", "Bent into a U in the middle (a tuning fork)", "Bent into a triangle", "A coil of three turns", "A freely bent wire"};
        if (cust)
            line(tr("曲げとねじれで描いた形。鋼の丸い棒（長さ 60 cm・直径 8 mm）、両端は自由。Morph は効きません。弓・フィードバックで鳴らすモードは形ごとに自動で選びます。",
                    "The shape drawn by bend and twist. Round steel rod (60 cm long, 8 mm across), free at both ends. Morph has no effect. The modes played by the bow and feedback are chosen for each shape."),
                 13.f, dim, 40);
        else
            line(juce::String::fromUTF8(Lang::isJapanese() ? descJa[axis - 1] : descEn[axis - 1])
                     + tr("。鋼の丸い棒（長さ 60 cm・直径 8 mm）、両端は自由。形は決まっていて、Morph は効きません。",
                          ". Round steel rod (60 cm long, 8 mm across), free at both ends. The shape is fixed; Morph has no effect."),
                 13.f, dim, 40);
    }
    area.removeFromTop(8);

    // 倍音の比 (いちばん低いモードに対する比。1% 以内の対は 1 つにまとめる)
    const auto& tab = proc.rodTable();
    std::vector<double> f(size_t(juce::jmax(1, tab.nModes)));
    if (axis == 0) f = barFreqs(k);
    else if (axis >= bz16::kRodCustomAxis) {
        std::fill(f.begin(), f.end(), 1e6);
        for (size_t i = 0; i < rodStatus.freqs.size() && i < f.size(); ++i) f[i] = rodStatus.freqs[i];
        if (!rodStatus.ready) f[0] = 1e6;
    } else if (tab.hasAxis(bz16::rodKey(axis))) tab.freqs(bz16::rodKey(axis), double(k), f.data());
    const double f0 = f[0] > 0 ? f[0] : 1;
    juce::String ratios;
    int shown = 0;
    double last = -1;
    for (double x : f) {
        if (x > 1e5 || shown >= (axis == 0 ? 8 : 10)) break;
        const double r = x / f0;
        if (last > 0 && r < last * 1.01) continue;
        ratios << (shown ? "    " : "") << juce::String(r, r < 10 ? 2 : 1);
        last = r;
        ++shown;
    }
    if (axis == 0) line(tr("倍音（いちばん低いモードとの比）", "Overtones (ratio to the lowest mode)"), 14.f, head, 22, true);
    else line(tr("倍音（いちばん低いモードとの比、低い 10 個）", "Overtones (ratio to the lowest mode, lowest 10)"), 14.f, head, 22, true);
    line(ratios.isEmpty() ? tr("（計算中）", "(computing)") : ratios, 14.f, white, axis == 0 ? 40 : 24);
    if (axis == 1 || axis == 3 || axis >= bz16::kRodCustomAxis)
        line(tr("ほぼ同じ高さのモードの対（向きの違う曲げ）は 1 つにまとめています。", "Near-equal pairs (bending in two directions) are shown once."), 12.f, dim, 20);
    area.removeFromTop(8);

    // 弓・フィードバックで鳴らすモード
    line(tr("弓・フィードバックで鳴らすモード（Bow mode）", "Modes played by the bow and feedback (Bow mode)"), 14.f, head, 22, true);
    juce::String bm;
    const char* names[] = {"Low", "Mid", "High"};
    for (int i = 0; i < 3; ++i) {
        const int m = axis >= bz16::kRodCustomAxis ? rodStatus.targets[i] : bz16::kBowModesRod[axis][i];
        if (m >= 0 && size_t(m) < f.size() && f[size_t(m)] < 1e5) bm << (i ? "      " : "") << names[i] << "  " << juce::String(f[size_t(m)] / f0, 2);
    }
    line(bm, 14.f, white, 24);
    juce::String note = tr("鍵盤の音程になるのは、マレットではいちばん低いモード、弓・フィードバックでは鳴らすモードです。",
                           "With the mallet the lowest mode is at the key pitch; with the bow and feedback, the played mode is.");
    if (axis == 4)
        note << tr("Helix の Low はいちばん低いモードではなく、その次のモードです（いちばん低いモードは弓で鳴りません）。",
                   " On Helix, Low is the second-lowest mode (the lowest cannot be bowed).");
    line(note, 12.f, dim, axis == 0 ? 50 : 32);
    if (axis >= bz16::kRodCustomAxis && rodStatus.ready) {
        juce::String warn;
        for (int i = 0; i < 3; ++i)
            if (!rodStatus.bowable[i]) warn << (warn.isEmpty() ? "" : ", ") << names[i];
        if (warn.isNotEmpty())
            line(tr("この形では弓・フィードバックの ", "With this shape, bow / feedback ") + warn + tr(" が持続しないかもしれません", " may not sustain"), 12.f, kAccent, 20);
    }
    area.removeFromTop(8);
    if (axis == 0) {
        if (barCustom() && status.ready) {
            juce::String warn;
            for (int i = 0; i < 3; ++i)
                if (!status.bowable[i]) warn << (warn.isEmpty() ? "" : ", ") << names[i];
            if (warn.isNotEmpty())
                line(tr("この削りでは弓・フィードバックの ", "With this undercut, bow / feedback ") + warn
                         + tr(" が持続しないかもしれません（Morph のどこか）", " may not sustain (somewhere along Morph)"),
                     12.f, kAccent, 36);
        }
        return;  // 位置は Position ページに
    }

    // 位置 (棒の長さに対する割合、始まりの端から)
    const auto sp = bz16::Engine::rodSpots(axis);
    auto fr = [](double x) { return juce::String(juce::jlimit(0.0, 1.0, (x + 0.12) / 0.24), 3).trimCharactersAtEnd("0"); };
    line(tr("位置（棒の長さに対する割合、始まりの端から。固定）", "Points (fraction of the length from the start; fixed)"), 14.f, head, 22, true);
    juce::String bow = fr(sp.bowX[0]);
    if (std::abs(sp.bowX[1] - sp.bowX[0]) > 1e-9) bow << tr("（Low）・", " (Low), ") << fr(sp.bowX[1]) << tr("（Mid・High）", " (Mid, High)");
    line(tr("打点 S ", "Strike S ") + fr(sp.strikeX) + tr("    弓 B ", "    Bow B ") + bow + tr("    収音点 L ", "    Pickup L ") + fr(sp.pickupX)
             + "  R " + fr(sp.pickupRX),
         14.f, white, 24);
}
