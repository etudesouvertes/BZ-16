#include "ShapeView.h"
#include "TablesData.h"
#include "../../cpp/src/ShellMesh.h"

namespace {
constexpr int kRes = 220;          // 図の解像度 (長い辺の画素数)
constexpr float kPointR = 7.f;     // 制御点の半径
constexpr float kDragPx = 120.f;   // 高さ 1 を動かすドラッグの量 (画素)

void bern(double s, double* b)
{
    const double u = 1 - s;
    b[0] = u * u * u; b[1] = 3 * u * u * s; b[2] = 3 * u * s * s; b[3] = s * s * s;
}

// 低い所は青、高い所は橙 (v は -1〜1)
juce::Colour heightColour(float v)
{
    const juce::Colour mid(0xff3a3f47), lo(0xff3b78c4), hi(0xffe0893a);
    return v < 0 ? mid.interpolatedWith(lo, juce::jlimit(0.f, 1.f, -v)) : mid.interpolatedWith(hi, juce::jlimit(0.f, 1.f, v));
}

// 既存の4形状 (curved.PATTERNS と同じ制御点、Hc[i][j] で i が x 方向)
struct Pattern { const char* name; std::array<double, 16> h; };
const Pattern kPatterns[] = {
    {"Flat", {}},
    {"Dome", {0, 0, 0, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 0, 0, 0}},
    {"Saddle", {1, 1. / 3, -1. / 3, -1, 1. / 3, 1. / 9, -1. / 9, -1. / 3, -1. / 3, -1. / 9, 1. / 9, 1. / 3, -1, -1. / 3, 1. / 3, 1}},
    {"Gutter", {1, 1, 1, 1, -1. / 3, -1. / 3, -1. / 3, -1. / 3, -1. / 3, -1. / 3, -1. / 3, -1. / 3, 1, 1, 1, 1}},
    {"Free", {0, 1, -1, 0, 1, -1, 1, -1, -1, 1, -0.5, 1, 0, -1, 1, 0.5}},
};
}  // namespace

ShapeView::ShapeView(BZ16Processor& p) : proc(p)
{
    // 板の輪郭: メッシュの三角形を塗って内側の印を作る
    int size = 0;
    const char* bin = TablesData::getNamedResource("mesh_bin", size);
    bz16::ShellMesh mesh;
    mesh.load(bin, size_t(size));
    x0 = mesh.bbox[0]; y0 = mesh.bbox[1]; x1 = mesh.bbox[2]; y1 = mesh.bbox[3];
    const double Lx = x1 - x0, Ly = y1 - y0;
    const int W = Lx >= Ly ? kRes : int(kRes * Lx / Ly), H = Lx >= Ly ? int(kRes * Ly / Lx) : kRes;
    mask = juce::Image(juce::Image::ARGB, W, H, true);
    {
        juce::Graphics g(mask);
        g.setColour(juce::Colours::white);
        auto px = [&](int v) {
            return juce::Point<float>(float((mesh.p[size_t(2 * v)] - x0) / Lx * W), float((y1 - mesh.p[size_t(2 * v + 1)]) / Ly * H));
        };
        for (int t = 0; t < mesh.nt; ++t) {
            juce::Path tri;
            tri.addTriangle(px(mesh.t[size_t(3 * t)]), px(mesh.t[size_t(3 * t + 1)]), px(mesh.t[size_t(3 * t + 2)]));
            g.fillPath(tri);
            g.strokePath(tri, juce::PathStrokeType(0.6f));  // 三角形の間の隙間を埋める
        }
    }
    picture = juce::Image(juce::Image::ARGB, W, H, true);
    weights.resize(size_t(W) * H);
    for (int yy = 0; yy < H; ++yy)
        for (int xx = 0; xx < W; ++xx) {
            const size_t i = size_t(yy) * W + xx;
            if (mask.getPixelAt(xx, yy).getAlpha() < 128) continue;
            pixels.push_back(int(i));
            double bs[4], bt[4];
            bern((xx + 0.5) / W, bs);
            bern(1.0 - (yy + 0.5) / H, bt);  // 画面の上が y の大きい側
            for (int k = 0; k < 4; ++k) { weights[i][size_t(k)] = float(bs[k]); weights[i][size_t(4 + k)] = float(bt[k]); }
        }

    for (const auto& pt : kPatterns) {
        auto* b = presets.add(new juce::TextButton(pt.name));
        b->setWantsKeyboardFocus(false);
        b->setTooltip(juce::String("Start from ") + pt.name);
        const auto heights = pt.h;
        b->onClick = [this, heights] {
            selectCustomSurface();
            setHeights(heights, true);
        };
        addAndMakeVisible(b);
    }
    hint.setText("Drag a point up/down (Shift: fine), double-click: 0. Heights are relative: the total rise is always 15 mm.",
                 juce::dontSendNotification);
    hint.setFont(juce::FontOptions(11.f));
    hint.setColour(juce::Label::textColourId, juce::Colours::white.withAlpha(0.5f));
    hint.setJustificationType(juce::Justification::topLeft);
    addAndMakeVisible(hint);

    h = proc.getCustomHeights();
    status = proc.customStatus();
    rebuildImage();
    setWantsKeyboardFocus(false);
    setMouseClickGrabsKeyboardFocus(false);
    startTimer(100);
}

ShapeView::~ShapeView() { stopTimer(); }

void ShapeView::rebuildImage()
{
    std::vector<float> z(pixels.size());
    float lo = 1e9f, hi = -1e9f;
    for (size_t n = 0; n < pixels.size(); ++n) {
        const auto& w = weights[size_t(pixels[n])];
        float s = 0;
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 4; ++j) s += w[size_t(i)] * float(h[size_t(i * 4 + j)]) * w[size_t(4 + j)];
        z[n] = s;
        lo = std::min(lo, s); hi = std::max(hi, s);
    }
    const float mid = 0.5f * (lo + hi), half = 0.5f * (hi - lo);
    picture.clear(picture.getBounds());
    const int W = picture.getWidth();
    for (size_t n = 0; n < pixels.size(); ++n) {
        const float v = half > 1e-6f ? (z[n] - mid) / half : 0.f;
        auto c = heightColour(v);
        // 等高線 (高さの 1/10 ごと)
        const float band = (v + 1.f) * 5.f;
        if (half > 1e-6f && band - std::floor(band) < 0.08f) c = c.darker(0.5f);
        picture.setPixelAt(pixels[n] % W, pixels[n] / W, c);
    }
}

juce::Point<float> ShapeView::pointPos(int i, int j) const
{
    return {plate.getX() + plate.getWidth() * float(i) / 3.f, plate.getBottom() - plate.getHeight() * float(j) / 3.f};
}

int ShapeView::hitPoint(juce::Point<float> p) const
{
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            if (pointPos(i, j).getDistanceFrom(p) <= kPointR + 4) return i * 4 + j;
    return -1;
}

void ShapeView::paint(juce::Graphics& g)
{
    g.setColour(juce::Colours::white.withAlpha(0.85f));
    g.setFont(juce::FontOptions(14.f, juce::Font::bold));
    g.drawText("Custom shape", 0, 0, getWidth(), 20, juce::Justification::centredLeft);

    g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
    g.drawImage(picture, plate);
    // 制御点の格子
    g.setColour(juce::Colours::white.withAlpha(0.15f));
    for (int k = 0; k < 4; ++k) {
        g.drawLine(juce::Line<float>(pointPos(k, 0), pointPos(k, 3)), 1.f);
        g.drawLine(juce::Line<float>(pointPos(0, k), pointPos(3, k)), 1.f);
    }
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) {
            const int id = i * 4 + j;
            const auto c = pointPos(i, j);
            const float v = float(h[size_t(id)]);
            g.setColour(heightColour(v));
            g.fillEllipse(c.x - kPointR, c.y - kPointR, 2 * kPointR, 2 * kPointR);
            g.setColour(id == drag ? juce::Colours::white : juce::Colours::white.withAlpha(0.7f));
            g.drawEllipse(c.x - kPointR, c.y - kPointR, 2 * kPointR, 2 * kPointR, id == drag ? 2.f : 1.f);
            if (id == drag || std::abs(v) > 1e-6) {
                g.setFont(juce::FontOptions(10.f));
                g.drawText(juce::String(v, 2), juce::Rectangle<float>(c.x - 20, c.y - kPointR - 13, 40, 12), juce::Justification::centred);
            }
        }

    // 状態
    auto r = getLocalBounds().withTop(int(plate.getBottom()) + 8).removeFromTop(38);
    g.setFont(juce::FontOptions(12.f));
    const bool built = status.ready && status.heights == h && !pendingCommit;
    if (status.busy || pendingCommit) {
        auto bar = r.removeFromTop(14).toFloat();
        g.setColour(juce::Colours::white.withAlpha(0.15f));
        g.fillRoundedRectangle(bar, 3.f);
        g.setColour(juce::Colour(0xffe0893a));
        g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * (pendingCommit ? 0.f : status.progress)), 3.f);
        g.setColour(juce::Colours::white.withAlpha(0.7f));
        g.drawText(pendingCommit ? "Waiting..." : "Computing shape... " + juce::String(int(status.progress * 100)) + "%",
                   r.removeFromTop(18), juce::Justification::centredLeft);
    } else if (built || bz16::isFlatHeights(h)) {
        juce::StringArray weak;
        const char* names[] = {"Low", "Mid", "High"};
        if (built)
            for (int i = 0; i < 3; ++i)
                if (!status.bowable[i]) weak.add(names[i]);
        g.setColour(juce::Colours::white.withAlpha(0.7f));
        g.drawText(built ? "Ready (" + juce::String(status.seconds, 1) + " s)" : "Flat plate", r.removeFromTop(18),
                   juce::Justification::centredLeft);
        if (!weak.isEmpty()) {
            g.setColour(juce::Colour(0xffe0b03a));
            g.drawText("Bow / Feedback: " + weak.joinIntoString(", ") + " may not sustain on this shape", r.removeFromTop(18),
                       juce::Justification::centredLeft);
        }
    }
}

void ShapeView::resized()
{
    auto r = getLocalBounds();
    r.removeFromTop(24);
    auto buttons = r.removeFromBottom(24);
    const int bw = buttons.getWidth() / presets.size();
    for (auto* b : presets) b->setBounds(buttons.removeFromLeft(bw).reduced(2, 0));
    r.removeFromBottom(4);
    hint.setBounds(r.removeFromBottom(30));
    r.removeFromBottom(46);  // 状態の表示
    // 板の図: 縦横比を保ち、制御点がはみ出さないよう余白を取る
    auto area = r.toFloat().reduced(kPointR + 2, kPointR + 14);
    const float aspect = float(picture.getWidth()) / float(picture.getHeight());
    if (area.getWidth() / area.getHeight() > aspect) area = area.withSizeKeepingCentre(area.getHeight() * aspect, area.getHeight());
    else area = area.withSizeKeepingCentre(area.getWidth(), area.getWidth() / aspect);
    plate = area;
}

void ShapeView::mouseDown(const juce::MouseEvent& e)
{
    drag = hitPoint(e.position);
    if (drag >= 0) {
        dragStart = h[size_t(drag)];
        dragY = e.position.y;
        pendingCommit = false;
        repaint();
    }
}

void ShapeView::mouseDrag(const juce::MouseEvent& e)
{
    if (drag < 0) return;
    const float scale = e.mods.isShiftDown() ? 4.f * kDragPx : kDragPx;
    auto next = h;
    next[size_t(drag)] = juce::jlimit(-1.0, 1.0, dragStart + double(dragY - e.position.y) / scale);
    if (e.mods.isShiftDown()) {  // Shift を途中で押しても跳ばないよう、基準を取り直す
        dragStart = next[size_t(drag)];
        dragY = e.position.y;
    }
    if (next != h) {
        h = next;
        rebuildImage();
        repaint();
    }
}

void ShapeView::mouseUp(const juce::MouseEvent&)
{
    if (drag < 0) return;
    drag = -1;
    if (h != proc.getCustomHeights()) {
        selectCustomSurface();
        setHeights(h, false);
    }
    repaint();
}

void ShapeView::mouseDoubleClick(const juce::MouseEvent& e)
{
    const int id = hitPoint(e.position);
    if (id < 0) return;
    auto next = h;
    next[size_t(id)] = 0;
    selectCustomSurface();
    setHeights(next, false);
}

void ShapeView::setHeights(const Heights& next, bool commitNow)
{
    h = next;
    rebuildImage();
    if (commitNow) {
        pendingCommit = false;
        proc.setCustomHeights(h);
    } else {
        pendingCommit = true;
        commitCountdown = 4;  // 0.4 秒後 (続けて動かしたら待ち直す)
    }
    repaint();
}

void ShapeView::selectCustomSurface()
{
    if (auto* p = proc.apvts.getParameter("surface")) {
        const float v = p->convertTo0to1(float(bz16::kCustomSurface));
        if (std::abs(p->getValue() - v) > 1e-6f) {
            p->beginChangeGesture();
            p->setValueNotifyingHost(v);
            p->endChangeGesture();
        }
    }
}

void ShapeView::timerCallback()
{
    if (pendingCommit && drag < 0 && --commitCountdown <= 0) {
        pendingCommit = false;
        proc.setCustomHeights(h);
    }
    // プロジェクトの読み込みなどで、外から高さが変わったら合わせる
    if (!pendingCommit && drag < 0) {
        const auto stored = proc.getCustomHeights();
        if (stored != h) {
            h = stored;
            rebuildImage();
        }
    }
    const auto s = proc.customStatus();
    const bool changed = s.busy != status.busy || s.ready != status.ready || std::abs(s.progress - status.progress) > 0.005f
                         || s.heights != status.heights;
    status = s;
    if (changed || pendingCommit) repaint();
}
