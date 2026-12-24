#include "ShapeView.h"
#include "ShapePatterns.h"
#include "BodyParams.h"
#include "Lang.h"
#include "../../cpp/src/OutlineMesh.h"

namespace {
constexpr int kRes = 300;          // 図の解像度 (長い辺の画素数)
constexpr float kPointR = 7.f;     // 制御点の半径
constexpr float kDragPx = 120.f;   // 高さ 1 を動かすドラッグの量 (画素)

using bz16::bern;
using bz16::heightColour;
using bz16::kHeightPatterns;

// 輪郭の初期値。ring(radii, aspect) は synth.ring と同じ (45度ごとの半径)、points はアンカー点を直接並べる (反時計回り)
bz16::CustomOutline points(std::initializer_list<std::pair<double, double>> pts)
{
    bz16::CustomOutline o {};
    size_t i = 0;
    for (const auto& [x, y] : pts) { o[i++] = x; o[i++] = y; }
    return o;
}

bz16::CustomOutline ring(std::array<double, 8> r, double aspect = 1.0)
{
    bz16::CustomOutline o {};
    for (int i = 0; i < 8; ++i) {
        const double th = 2 * juce::MathConstants<double>::pi * i / 8;
        o[size_t(2 * i)] = std::cos(th) * r[size_t(i)] * aspect;
        o[size_t(2 * i + 1)] = std::sin(th) * r[size_t(i)];
    }
    return o;
}

struct OutlinePattern { const char* name; bz16::CustomOutline o; };
const std::vector<OutlinePattern>& outlinePatterns()
{
    const double s3 = std::sqrt(3.0) / 2, c45 = std::sqrt(0.5);
    static const std::vector<OutlinePattern> v = {
        {"Rounded square", bz16::standardOutline()},
        {"Circle", ring({1, 1, 1, 1, 1, 1, 1, 1})},
        {"Ellipse", ring({1, 1, 1, 1, 1, 1, 1, 1}, 1.5)},
        {"Bar", ring({1, 1, 1, 1, 1, 1, 1, 1}, 3.0)},
        {"Rounded rectangle", points({{1.5, 0}, {1.4, 0.92}, {0, 1}, {-1.4, 0.92}, {-1.5, 0}, {-1.4, -0.92}, {0, -1}, {1.4, -0.92}})},
        // 角丸の三角形: 3つの角と、辺の上の点 (辺をまっすぐ保つ)
        {"Rounded triangle", points({{0, 1}, {-s3 / 2, 0.25}, {-s3, -0.5}, {-s3 / 2, -0.5}, {0, -0.5}, {s3 / 2, -0.5}, {s3, -0.5}, {s3 / 2, 0.25}})},
        {"Peanut", ring({1, 1, 0.25, 1, 1, 1, 0.25, 1}, 2.0)},
        {"Drop", ring({1.5, 1.2, 0.8, 0.55, 0.45, 0.55, 0.8, 1.2})},
        {"Clover", ring({1, 0.5, 1, 0.5, 1, 0.5, 1, 0.5})},
        // 半月: 上は半円、下はまっすぐ
        {"Half moon", points({{1, 0}, {c45, c45}, {0, 1}, {-c45, c45}, {-1, 0}, {-0.5, 0}, {0, 0}, {0.5, 0}})},
    };
    return v;
}

bz16::outline::Anchors anchorsOf(const bz16::CustomOutline& o)
{
    bz16::outline::Anchors a;
    for (int i = 0; i < 8; ++i) a[size_t(i)] = {o[size_t(2 * i)], o[size_t(2 * i + 1)]};
    return a;
}

// 輪郭として受け付けるか (自分と交差しない、つぶれていない)
// (メッシュを作るときと同じ 480 点で判定する。以前の 96 点では、通った輪郭がメッシュで失敗することがあった)
bool validOutline(const bz16::CustomOutline& o) { return bz16::isValidOutline(o); }
}  // namespace

ShapeView::ShapeView(BZ16Processor& p) : proc(p)
{
    for (auto* b : {&heightTab, &outlineTab}) {
        b->setWantsKeyboardFocus(false);
        b->setClickingTogglesState(false);
        b->setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff5a6270));
        addAndMakeVisible(*b);
    }
    heightTab.onClick = [this] { setMode(Mode::Height); };
    outlineTab.onClick = [this] { setMode(Mode::Outline); };

    int id = 1;
    for (const auto& pt : kHeightPatterns) heightPreset.addItem(pt.name, id++);
    id = 1;
    for (const auto& pt : outlinePatterns()) outlinePreset.addItem(pt.name, id++);
    for (auto* b : {&heightPreset, &outlinePreset}) {
        b->setWantsKeyboardFocus(false);
        addChildComponent(*b);
    }
    heightPreset.onChange = [this] {
        const int i = heightPreset.getSelectedId() - 1;
        if (i < 0 || kHeightPatterns[i].h == h) return;
        selectCustomSurface();
        setShape(kHeightPatterns[i].h, o, true);
    };
    outlinePreset.onChange = [this] {
        const int i = outlinePreset.getSelectedId() - 1;
        if (i < 0 || outlinePatterns()[size_t(i)].o == o) return;
        selectCustomSurface(true);
        setShape(h, outlinePatterns()[size_t(i)].o, true);
    };
    desc.setFont(juce::FontOptions(13.f));
    desc.setColour(juce::Label::textColourId, juce::Colours::white.withAlpha(0.6f));
    desc.setJustificationType(juce::Justification::topLeft);
    addAndMakeVisible(desc);
    hint.setFont(juce::FontOptions(12.f));
    hint.setColour(juce::Label::textColourId, juce::Colours::white.withAlpha(0.5f));
    hint.setJustificationType(juce::Justification::topLeft);
    surfaceNote.setFont(juce::FontOptions(12.f));
    surfaceNote.setColour(juce::Label::textColourId, juce::Colour(0xffe0a040));
    surfaceNote.setJustificationType(juce::Justification::topLeft);
    addChildComponent(surfaceNote);
    addAndMakeVisible(hint);
    addAndMakeVisible(view3d);
    copyButton.setWantsKeyboardFocus(false);
    copyButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff4a6a8a));
    copyButton.onClick = [this] { copyToCustom(); };
    addChildComponent(copyButton);

    targetShape(h, o);
    status = proc.customStatus();
    syncPresetBoxes();
    setMode(Mode::Height);
    setWantsKeyboardFocus(false);
    setMouseClickGrabsKeyboardFocus(false);
    startTimer(100);
}

ShapeView::~ShapeView() { stopTimer(); }

void ShapeView::applyLanguage()
{
    for (auto* b : {&heightPreset, &outlinePreset}) b->setTextWhenNothingSelected(Lang::tr("形の初期値...", "Preset..."));
    updateDesc();
    setMode(mode);
}

// 右の説明。Custom なら描いた形、ほかは今鳴っている形 (見るだけ) の説明
void ShapeView::updateDesc()
{
    juce::String t;
    if (!editable()) {
        const auto name = shapeName();
        t = drumBody()
                ? Lang::tr("今鳴っている Drum shape（%s）の膜の輪郭です（見るだけ）。Morph は膜の張力です。",
                           "The membrane outline of the Drum shape now playing (%s), view only. Morph is the membrane tension.")
                      .replace("%s", name)
                : Lang::tr("今鳴っている Plate shape（%s）の板の形です（見るだけ）。Height は 4×4 の点の高さ、Outline は輪郭です。"
                           "Morph は平らな板からこの形への曲げの量です。",
                           "The plate shape now playing (Plate shape %s), view only. Height shows the heights of the 4x4 points; Outline shows the outline. "
                           "Morph bends a flat plate into this shape.")
                      .replace("%s", name);
    } else {
        t = drumBody()
                     ? Lang::tr("Drum shape の Custom で鳴る、描いた膜の輪郭です。Outline で輪郭（8 点）を描きます。"
                                "Morph は膜の張力です。描き終えると膜を計算し（十数秒）、終わるまでは前の輪郭で鳴ります。",
                                "The membrane outline played by Drum shape Custom. Outline draws the outline (8 points). "
                                "Morph is the membrane tension. When you finish drawing, the membrane is calculated (about 15 s); until then the previous outline plays.")
                     : Lang::tr("Plate shape の Custom で鳴る、描いた板の形です。Height で 4×4 の点の高さを、Outline で輪郭（8 点）を描きます。"
                                "Morph は平らな板から描いた形への曲げの量です。描き終えると形を計算し（数秒）、終わるまでは前の形で鳴ります。",
                                "The plate shape played by Plate shape Custom. Height draws the heights of the 4x4 points; Outline draws the outline (8 points). "
                                "Morph bends a flat plate into the drawn shape. When you finish drawing, the shape is calculated (a few seconds); until then the previous shape plays.");
    }
    if (desc.getText() != t) desc.setText(t, juce::dontSendNotification);
}

void ShapeView::setMode(Mode m)
{
    mode = m;
    if (drag < 0) fitView();  // Height と Outline で図の縦横比が違う
    heightTab.setToggleState(m == Mode::Height, juce::dontSendNotification);
    outlineTab.setToggleState(m == Mode::Outline, juce::dontSendNotification);
    // Custom 以外では初期値の欄を隠し、同じ場所に「Custom で編集」を出す (Bar・Rod のページと同じ)
    heightPreset.setVisible(m == Mode::Height && editable());
    outlinePreset.setVisible(m == Mode::Outline && editable());
    hint.setText(m == Mode::Height
                     ? Lang::tr("点を上下にドラッグ（Shift で細かく）、ダブルクリックで 0。高さは相対的で、高低差はいつも 15 mm です。図は点が正方形に並ぶよう縦横を伸ばしています（本当の縦横比は左の立体の図）。",
                                "Drag a point up/down (Shift: fine), double-click: 0. Heights are relative: the total rise is always 15 mm. The picture is stretched so the points form a square; the 3D view on the left shows the true proportions.")
                     : Lang::tr("点をドラッグして輪郭を変えます。板の面積はいつも同じ（0.06 m²）で、弓で鳴らすモードは輪郭ごとに選びます。",
                                "Drag a point to change the outline. The plate area is always the same (0.06 m2); bow modes are chosen per outline."),
                 juce::dontSendNotification);
    repaint();
}

void ShapeView::rebuildGeometry(bool keepFrame)
{
    auto pts = bz16::outline::curve(anchorsOf(o), 480 / bz16::outline::kAnchors);
    if (keepFrame) {
        for (auto& q : pts) { q.x = q.x * norm.scale + norm.sx; q.y = q.y * norm.scale + norm.sy; }
    } else {
        bz16::Vec2 sh;
        bz16::outline::normalize(pts, norm.scale, sh);
        norm.sx = sh.x; norm.sy = sh.y;
    }
    poly.clear();
    bx0 = by0 = 1e9; bx1 = by1 = -1e9;
    for (const auto& q : pts) {
        poly.push_back({q.x, q.y});
        bx0 = std::min(bx0, q.x); by0 = std::min(by0, q.y); bx1 = std::max(bx1, q.x); by1 = std::max(by1, q.y);
    }
    if (!keepFrame) fitView();
    rebuildImage();
}

void ShapeView::fitView()
{
    if (area.isEmpty()) return;
    // 正方形に近い輪郭も細長い輪郭も収まるよう、外接矩形を図の範囲に合わせる。
    // Height では外接矩形 (高さの制御点の範囲) を正方形に見せる (細長い輪郭は太って見える。計算は変わらない)
    if (mode == Mode::Height) {
        const double side = 0.98 * std::min(area.getWidth(), area.getHeight());
        view.sx = side / (bx1 - bx0);
        view.sy = side / (by1 - by0);
    } else {
        view.sx = view.sy = 0.98 * std::min(area.getWidth() / (bx1 - bx0), area.getHeight() / (by1 - by0));
    }
    view.mx = 0.5 * (bx0 + bx1);
    view.my = 0.5 * (by0 + by1);
    view.cx = area.getCentreX();
    view.cy = area.getCentreY();
}

juce::Point<float> ShapeView::toScreen(double x, double y) const
{
    return {view.cx + float((x - view.mx) * view.sx), view.cy - float((y - view.my) * view.sy)};
}

void ShapeView::toMetres(juce::Point<float> p, double& x, double& y) const
{
    x = view.mx + (p.x - view.cx) / view.sx;
    y = view.my - (p.y - view.cy) / view.sy;
}

void ShapeView::rebuildImage()
{
    const double Lx = bx1 - bx0, Ly = by1 - by0;
    // 画像は正方形 (Height では外接矩形を正方形に引き伸ばして見せるので、短い辺も粗くならないように)
    const int W = kRes, H = kRes;
    juce::Image mask(juce::Image::ARGB, W, H, true);
    {
        juce::Graphics g(mask);
        juce::Path pa;
        for (size_t i = 0; i < poly.size(); ++i) {
            const juce::Point<float> q(float((poly[i].x - bx0) / Lx * W), float((by1 - poly[i].y) / Ly * H));
            if (i == 0) pa.startNewSubPath(q); else pa.lineTo(q);
        }
        pa.closeSubPath();
        g.setColour(juce::Colours::white);
        g.fillPath(pa);
    }
    const Heights hs = drumBody() ? Heights {} : h;  // Drum は高さを使わない (平らな膜)
    std::vector<float> z(size_t(W) * H, 0.f);
    std::vector<char> in(size_t(W) * H, 0);
    float lo = 1e9f, hi = -1e9f;
    for (int yy = 0; yy < H; ++yy) {
        double bt[4];
        bern(1.0 - (yy + 0.5) / H, bt);  // 画面の上が y の大きい側
        for (int xx = 0; xx < W; ++xx) {
            if (mask.getPixelAt(xx, yy).getAlpha() < 128) continue;
            double bs[4];
            bern((xx + 0.5) / W, bs);
            double s = 0;
            for (int i = 0; i < 4; ++i)
                for (int j = 0; j < 4; ++j) s += bs[i] * hs[size_t(i * 4 + j)] * bt[j];
            const size_t k = size_t(yy) * W + xx;
            z[k] = float(s);
            in[k] = 1;
            lo = std::min(lo, float(s)); hi = std::max(hi, float(s));
        }
    }
    const float mid = 0.5f * (lo + hi), half = 0.5f * (hi - lo);
    picture = juce::Image(juce::Image::ARGB, W, H, true);
    for (int yy = 0; yy < H; ++yy)
        for (int xx = 0; xx < W; ++xx) {
            const size_t k = size_t(yy) * W + xx;
            if (!in[k]) continue;
            const float v = half > 1e-6f ? (z[k] - mid) / half : 0.f;
            auto c = heightColour(v);
            const float band = (v + 1.f) * 5.f;  // 等高線 (高さの 1/10 ごと)
            if (half > 1e-6f && band - std::floor(band) < 0.08f) c = c.darker(0.5f);
            picture.setPixelAt(xx, yy, c);
        }
    view3d.setShape(hs, poly, bx0, by0, bx1, by1);
}

juce::Point<float> ShapeView::heightPointPos(int i, int j) const
{
    return toScreen(bx0 + (bx1 - bx0) * i / 3.0, by0 + (by1 - by0) * j / 3.0);
}

juce::Point<float> ShapeView::anchorPos(int i) const
{
    return toScreen(o[size_t(2 * i)] * norm.scale + norm.sx, o[size_t(2 * i + 1)] * norm.scale + norm.sy);
}

int ShapeView::hitHeightPoint(juce::Point<float> p) const
{
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            if (heightPointPos(i, j).getDistanceFrom(p) <= kPointR + 4) return i * 4 + j;
    return -1;
}

int ShapeView::hitAnchor(juce::Point<float> p) const
{
    for (int i = 0; i < 8; ++i)
        if (anchorPos(i).getDistanceFrom(p) <= kPointR + 4) return i;
    return -1;
}

bool ShapeView::built() const { return status.ready && status.heights == h && status.outline == o && !pendingCommit; }

void ShapeView::paint(juce::Graphics& g)
{
    g.setColour(juce::Colour(0xff1b1e23));
    g.fillRoundedRectangle(editBox.toFloat(), 6.f);
    g.setColour(juce::Colours::white.withAlpha(0.9f));
    g.setFont(juce::FontOptions(17.f, juce::Font::bold));
    const juce::String title = !editable() ? (drumBody() ? "Drum  -  " : "Plate  -  ") + shapeName()
                               : drumBody() ? Lang::tr("Drum  -  描いた輪郭", "Drum  -  drawn outline") : Lang::tr("Plate  -  描いた形", "Plate  -  drawn shape");
    g.drawText(title, titleArea, juce::Justification::centredLeft);

    const auto tl = toScreen(bx0, by1), br = toScreen(bx1, by0);
    const juce::Rectangle<float> plate(tl, br);
    g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
    g.setOpacity(mode == Mode::Height ? 1.f : 0.6f);
    g.drawImage(picture, plate);
    g.setOpacity(1.f);

    const bool edit = editable();
    if (!edit) {  // 見るだけ: 輪郭の線だけ
        juce::Path pa;
        for (size_t i = 0; i < poly.size(); ++i) {
            const auto q = toScreen(poly[i].x, poly[i].y);
            if (i == 0) pa.startNewSubPath(q); else pa.lineTo(q);
        }
        pa.closeSubPath();
        g.setColour(juce::Colours::white.withAlpha(0.5f));
        g.strokePath(pa, juce::PathStrokeType(1.2f));
    } else if (mode == Mode::Height) {
        g.setColour(juce::Colours::white.withAlpha(0.15f));
        for (int k = 0; k < 4; ++k) {
            g.drawLine(juce::Line<float>(heightPointPos(k, 0), heightPointPos(k, 3)), 1.f);
            g.drawLine(juce::Line<float>(heightPointPos(0, k), heightPointPos(3, k)), 1.f);
        }
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 4; ++j) {
                const int id = i * 4 + j;
                const auto c = heightPointPos(i, j);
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
    } else {
        juce::Path pa;
        for (size_t i = 0; i < poly.size(); ++i) {
            const auto q = toScreen(poly[i].x, poly[i].y);
            if (i == 0) pa.startNewSubPath(q); else pa.lineTo(q);
        }
        pa.closeSubPath();
        g.setColour(juce::Colours::white.withAlpha(0.8f));
        g.strokePath(pa, juce::PathStrokeType(1.5f));
        g.setColour(juce::Colours::white.withAlpha(0.2f));
        for (int i = 0; i < 8; ++i) g.drawLine(juce::Line<float>(anchorPos(i), anchorPos((i + 1) % 8)), 1.f);
        for (int i = 0; i < 8; ++i) {
            const auto c = anchorPos(i);
            const juce::Rectangle<float> r(c.x - kPointR + 1, c.y - kPointR + 1, 2 * kPointR - 2, 2 * kPointR - 2);
            g.setColour(juce::Colour(0xff3a3f47));
            g.fillRect(r);
            g.setColour(i == drag ? juce::Colours::white : juce::Colours::white.withAlpha(0.75f));
            g.drawRect(r, i == drag ? 2.f : 1.f);
        }
    }

    // 状態
    auto r = statusArea;
    g.setFont(juce::FontOptions(12.f));
    if (!edit) {
        g.setColour(juce::Colours::white.withAlpha(0.6f));
        g.drawText(Lang::tr("今鳴っている形です（点は動かせません）", "The shape that is playing (points cannot be moved)"), r.removeFromTop(18),
                   juce::Justification::centredLeft);
        return;
    }
    if (status.busy || pendingCommit) {
        auto bar = r.removeFromTop(14).toFloat();
        g.setColour(juce::Colours::white.withAlpha(0.15f));
        g.fillRoundedRectangle(bar, 3.f);
        g.setColour(juce::Colour(0xffe0893a));
        g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * (pendingCommit ? 0.f : status.progress)), 3.f);
        g.setColour(juce::Colours::white.withAlpha(0.7f));
        const bool previewing = !pendingCommit && status.preview && status.ready && status.heights == h && status.outline == o;
        using Lang::tr;
        const auto pct = juce::String(int(status.progress * 100)) + "%";
        g.drawText(pendingCommit ? tr("待っています...", "Waiting...")
                   : previewing ? tr("試し鳴らし中（", "Preview playing (") + juce::String(status.previewSeconds, 1) + tr(" 秒）、仕上げ中... ", " s), refining... ") + pct
                   : built() && !status.bowMapped ? tr("弓の地図を計算中... ", "Computing bow map... ") + pct
                                : tr("形を計算中... ", "Computing shape... ") + pct,
                   r.removeFromTop(18), juce::Justification::centredLeft);
    } else if (status.failed) {
        g.setColour(juce::Colour(0xffe0893a));
        g.drawFittedText(Lang::tr("この形は計算できませんでした。前の形のまま鳴っています。点を少し動かしてください。",
                                  "This shape could not be computed. The previous shape is still playing. Move a point slightly."),
                         r.removeFromTop(36), juce::Justification::topLeft, 2);
    } else if (built() || (bz16::isFlatHeights(h) && bz16::isStandardOutline(o))) {
        juce::StringArray weak;
        const char* names[] = {"Low", "Mid", "High"};
        if (built() && status.bowMapped)
            for (int i = 0; i < 3; ++i)
                if (!status.bowable[i]) weak.add(names[i]);
        using Lang::tr;
        juce::String line = !built() ? tr("平らな板", "Flat plate")
                            : status.previewSeconds > 0 ? tr("完了（", "Ready (") + juce::String(status.seconds, 1) + tr(" 秒、試し鳴らし ", " s, preview ")
                                                              + juce::String(status.previewSeconds, 1) + tr(" 秒）", " s)")
                                                        : tr("完了（", "Ready (") + juce::String(status.seconds, 1) + tr(" 秒）", " s)");
        if (built() && !bz16::isStandardOutline(o))
            line << tr("   弓のモード ", "   bow modes ") << status.targets[0] << ", " << status.targets[1] << ", " << status.targets[2];
        if (built() && status.drum) line << tr("   ドラムヘッド", "   drumhead");
        else if (built() && status.clamped) line << tr("   縁を固定", "   clamped edge");
        g.setColour(juce::Colours::white.withAlpha(0.7f));
        g.drawText(line, r.removeFromTop(18), juce::Justification::centredLeft);
        if (!weak.isEmpty()) {
            g.setColour(juce::Colour(0xffe0b03a));
            g.drawText(Lang::tr("弓・フィードバック: この形では ", "Bow / Feedback: ") + weak.joinIntoString(", ")
                           + Lang::tr(" が持続しないかもしれません", " may not sustain on this shape"),
                       r.removeFromTop(18),
                       juce::Justification::centredLeft);
        }
    }
}

void ShapeView::resized()
{
    // Bar・Rod のページ (RodView) と同じ並び: 左に立体の図、真ん中に編集 (切り替え・初期値・板の図・計算の状態)、右に説明
    auto r = getLocalBounds();
    view3d.setBounds(r.removeFromLeft(juce::jmin(340, r.getWidth() / 3)).reduced(4));
    r.removeFromLeft(16);
    auto mid = r.removeFromLeft(juce::jmin(400, r.getWidth() / 2)).reduced(0, 6);
    r.removeFromLeft(20);
    auto info = r.reduced(0, 6);

    auto top = mid.removeFromTop(26);
    if (!drumBody()) {  // Drum は Height のタブを隠すので、Outline を左端に
        heightTab.setBounds(top.removeFromLeft(72).reduced(0, 1));
        top.removeFromLeft(4);
    }
    outlineTab.setBounds(top.removeFromLeft(72).reduced(0, 1));
    const auto presets = top.removeFromRight(juce::jmin(210, top.getWidth() - 8));
    heightPreset.setBounds(presets);
    outlinePreset.setBounds(presets);
    copyButton.setBounds(presets);
    mid.removeFromTop(6);
    statusArea = mid.removeFromBottom(38);
    mid.removeFromBottom(4);
    editBox = mid;
    area = mid.toFloat().reduced(kPointR + 6, kPointR + 14);

    titleArea = info.removeFromTop(26);
    desc.setBounds(info.removeFromTop(92));
    info.removeFromTop(4);
    hint.setBounds(info.removeFromTop(64));
    info.removeFromTop(4);
    surfaceNote.setBounds(info.removeFromTop(50));
    rebuildGeometry(false);
}

void ShapeView::mouseDown(const juce::MouseEvent& e)
{
    drag = -1;
    if (!editable()) return;  // 見るだけ
    drag = mode == Mode::Height ? hitHeightPoint(e.position) : hitAnchor(e.position);
    if (drag >= 0) {
        if (mode == Mode::Height) {
            dragStart = h[size_t(drag)];
            dragY = e.position.y;
        }
        pendingCommit = false;
        repaint();
    }
}

void ShapeView::mouseDrag(const juce::MouseEvent& e)
{
    if (drag < 0) return;
    if (mode == Mode::Height) {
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
        return;
    }
    // 輪郭: 正規化と写し方は固定したまま、点を指の位置へ
    double x, y;
    toMetres(getLocalBounds().toFloat().getConstrainedPoint(e.position), x, y);
    auto next = o;
    next[size_t(2 * drag)] = (x - norm.sx) / norm.scale;
    next[size_t(2 * drag + 1)] = (y - norm.sy) / norm.scale;
    if (next != o && validOutline(next)) {
        o = next;
        rebuildGeometry(true);
        repaint();
    }
}

void ShapeView::mouseUp(const juce::MouseEvent&)
{
    if (drag < 0) return;
    drag = -1;
    if (h != proc.getCustomHeights() || o != proc.getCustomOutline()) {
        selectCustomSurface(h == proc.getCustomHeights());
        setShape(h, o, false);
    } else {
        rebuildGeometry(false);
    }
    repaint();
}

void ShapeView::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (mode != Mode::Height || !editable()) return;
    const int id = hitHeightPoint(e.position);
    if (id < 0) return;
    auto next = h;
    next[size_t(id)] = 0;
    selectCustomSurface();
    setShape(next, o, false);
}

void ShapeView::syncPresetBoxes()
{
    int hi = 0, oi = 0;
    for (int i = 0; i < int(std::size(kHeightPatterns)); ++i) {
        bool same = true;
        for (size_t k = 0; k < 16; ++k) same = same && std::abs(kHeightPatterns[i].h[k] - h[k]) < 1e-3;  // 保存は丸めた値
        if (same) hi = i + 1;
    }
    for (size_t i = 0; i < outlinePatterns().size(); ++i) {
        const auto& q = outlinePatterns()[i].o;
        bool same = true;
        for (size_t k = 0; k < 16; ++k) same = same && std::abs(q[k] - o[k]) < 1e-4;  // 保存は丸めた値
        if (same) oi = int(i) + 1;
    }
    heightPreset.setSelectedId(hi, juce::dontSendNotification);
    outlinePreset.setSelectedId(oi, juce::dontSendNotification);
}

void ShapeView::setShape(const Heights& nh, const Outline& no, bool commitNow)
{
    h = nh;
    o = no;
    rebuildGeometry(false);
    syncPresetBoxes();
    if (commitNow) {
        pendingCommit = false;
        proc.setCustomShape(h, o);
    } else {
        pendingCommit = true;
        commitCountdown = 4;  // 0.4 秒後 (続けて動かしたら待ち直す)
    }
    repaint();
}

bool ShapeView::drumBody() const { return int(proc.apvts.getRawParameterValue("body")->load()) == bz16::body::Drum; }

// Body が Drum なら輪郭だけを描く (Height のタブを隠す)
void ShapeView::updateBody()
{
    const int d = drumBody() ? 1 : 0;
    if (d == shownDrum) return;
    shownDrum = d;
    heightTab.setVisible(!d);
    if (d) setMode(Mode::Outline);
    resized();
    applyLanguage();
    repaint();
}

bool ShapeView::editable() const
{
    if (drumBody()) return proc.apvts.getRawParameterValue("drumshape")->load() > 0.5f;
    return int(proc.apvts.getRawParameterValue("plateshape")->load()) == bz16::body::kPlateCustom;
}

void ShapeView::targetShape(Heights& th, Outline& to) const
{
    if (editable()) {
        th = proc.getCustomHeights();
        to = proc.getCustomOutline();
        return;
    }
    to = bz16::standardOutline();
    if (drumBody()) th = proc.getCustomHeights();  // 図では使わない (平らな膜)
    else th = kHeightPatterns[juce::jlimit(0, 3, int(proc.apvts.getRawParameterValue("plateshape")->load())) + 1].h;
}

juce::String ShapeView::shapeName() const
{
    auto* p = proc.apvts.getParameter(drumBody() ? "drumshape" : "plateshape");
    return p != nullptr ? p->getCurrentValueAsText() : juce::String();
}

// 今の形を Custom に写して、形を Custom にする (前に描いた形は置き換わる。Drum は輪郭だけ)
void ShapeView::copyToCustom()
{
    Heights th;
    Outline to;
    targetShape(th, to);
    selectCustomSurface();
    pendingCommit = false;
    h = th;
    o = to;
    proc.setCustomShape(h, o);
    rebuildGeometry(false);
    syncPresetBoxes();
    repaint();
}

void ShapeView::updateEditable()
{
    const int e = editable() ? 1 : 0;
    const auto t = Lang::tr("Custom で編集", "Edit as Custom");
    if (copyButton.getButtonText() != t) copyButton.setButtonText(t);
    if (copyButton.isVisible() == bool(e)) copyButton.setVisible(!e);
    updateDesc();
    if (e == shownEditable) return;
    shownEditable = e;
    heightPreset.setVisible(mode == Mode::Height && e);
    outlinePreset.setVisible(mode == Mode::Outline && e);
    if (drag >= 0) drag = -1;
    repaint();
}

void ShapeView::updateSurfaceNote()
{
    const bool drum = drumBody();
    auto* p = proc.apvts.getParameter(drum ? "drumshape" : "plateshape");
    const auto name = p != nullptr ? p->getCurrentValueAsText() : juce::String();
    const bool show = p != nullptr && name != "Custom";
    if (show) {
        const auto t = Lang::tr("Shape は今 %s です。図は %s の形で、見るだけです。描くには上のボタンで Custom に写します（前に描いた形は置き換わります）。",
                                "Shape is now %s. The pictures show %s and are view only. To draw, copy it to Custom with the button above (replaces the shape drawn before).")
                           .replace("%s", name);
        if (surfaceNote.getText() != t) surfaceNote.setText(t, juce::dontSendNotification);
    }
    if (surfaceNote.isVisible() != show) surfaceNote.setVisible(show);
}

// 描いたら、今の Body の形を Custom にする (Plate: Plate shape、Drum: Drum shape)
void ShapeView::selectCustomSurface(bool)
{
    const bool drum = drumBody();
    if (auto* p = proc.apvts.getParameter(drum ? "drumshape" : "plateshape")) {
        const float v = p->convertTo0to1(float(drum ? 1 : bz16::body::kPlateCustom));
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
        proc.setCustomShape(h, o);
    }
    // プロジェクトや設定ファイルの読み込みなどで、外から形が変わったら合わせる (保存は丸めた値)
    if (!pendingCommit && drag < 0) {
        Heights sh;
        Outline so;
        targetShape(sh, so);
        if (sh != h || so != o) {
            h = sh;
            o = so;
            rebuildGeometry(false);
            syncPresetBoxes();
            repaint();
        }
    }
    updateBody();
    updateEditable();
    updateSurfaceNote();
    const auto s = proc.customStatus();
    const bool changed = s.busy != status.busy || s.ready != status.ready || s.failed != status.failed || s.preview != status.preview || std::abs(s.progress - status.progress) > 0.005f
                         || s.heights != status.heights || s.outline != status.outline;
    status = s;
    if (changed || pendingCommit) repaint();
}
