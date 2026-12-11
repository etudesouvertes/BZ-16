#include "SurfacePreview.h"
#include "ShapePatterns.h"
#include "Lang.h"
#include "../../cpp/src/OutlineGeom.h"
#include <cmath>
#include <limits>

namespace {
constexpr int kRes = 400;  // 図の解像度 (長い辺の画素数)
const char* kSurfaceNames[] = {"Dome", "Saddle", "Gutter", "Free", "Custom", "Drumhead"};
}

SurfacePreview::SurfacePreview(BZ16Processor& p) : proc(p)
{
    setInterceptsMouseClicks(false, false);
    setWantsKeyboardFocus(false);
    startTimerHz(20);
}

SurfacePreview::~SurfacePreview() { stopTimer(); }

void SurfacePreview::timerCallback()
{
    if (!isShowing()) return;
    const int s = int(proc.apvts.getRawParameterValue("surface")->load());
    const bool custom = s == bz16::kCustomSurface;
    // ドラムヘッドは平らな板 (Shape は張力で、形は変わらない)
    const auto h = custom ? proc.getCustomHeights() : s == bz16::kDrumSurface ? bz16::kHeightPatterns[0].h : bz16::kHeightPatterns[juce::jlimit(0, 3, s) + 1].h;
    // ドラムヘッドも Shape ページで描いた輪郭で鳴る
    const auto o = custom || s == bz16::kDrumSurface ? proc.getCustomOutline() : bz16::standardOutline();
    const float shape = proc.apvts.getRawParameterValue("shape")->load(), wheel = proc.wheel.load();
    const float k = juce::jlimit(0.f, 1.f, shape + wheel * (1.f - shape));  // 音源と同じ (Shape + ホイール×(1 − Shape))
    const bool cl = proc.apvts.getRawParameterValue("edge")->load() > 0.5f || s == bz16::kDrumSurface;
    if (cl != clamped) { clamped = cl; repaint(); }
    if (s != surface || h != heights || o != outline) {
        surface = s; heights = h; outline = o; amount = k;
        rebuildField();
        repaint();
    } else if (std::abs(k - amount) > 1e-4f) {
        amount = k;
        rebuildImage();
        repaint();
    }
}

void SurfacePreview::rebuildField()
{
    if (surface < 0 || getWidth() <= 0) return;
    bz16::outline::Anchors a;
    for (int i = 0; i < bz16::outline::kAnchors; ++i) a[size_t(i)] = {outline[size_t(2 * i)], outline[size_t(2 * i + 1)]};
    const auto poly = bz16::outline::polygon(a);
    double bx0 = 1e9, by0 = 1e9, bx1 = -1e9, by1 = -1e9;
    for (const auto& q : poly) { bx0 = std::min(bx0, q.x); by0 = std::min(by0, q.y); bx1 = std::max(bx1, q.x); by1 = std::max(by1, q.y); }
    const double Lx = bx1 - bx0, Ly = by1 - by0;
    W = Lx >= Ly ? kRes : std::max(8, int(kRes * Lx / Ly));
    H = Lx >= Ly ? std::max(8, int(kRes * Ly / Lx)) : kRes;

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
        rim = pa;
    }
    const float nan = std::numeric_limits<float>::quiet_NaN();
    field.assign(size_t(W) * H, nan);
    alpha.assign(size_t(W) * H, 0);
    float lo = 1e9f, hi = -1e9f;
    for (int yy = 0; yy < H; ++yy) {
        double bt[4];
        bz16::bern(1.0 - (yy + 0.5) / H, bt);  // 画面の上が y の大きい側
        for (int xx = 0; xx < W; ++xx) {
            const auto al = mask.getPixelAt(xx, yy).getAlpha();
            if (al == 0) continue;
            alpha[size_t(yy) * W + xx] = al;  // 縁はなめらかに (塗りの濃さをそのまま使う)
            double bs[4];
            bz16::bern((xx + 0.5) / W, bs);
            double z = 0;
            for (int i = 0; i < 4; ++i)
                for (int j = 0; j < 4; ++j) z += bs[i] * heights[size_t(i * 4 + j)] * bt[j];
            field[size_t(yy) * W + xx] = float(z);
            lo = std::min(lo, float(z)); hi = std::max(hi, float(z));
        }
    }
    // 高低差を 2 (−1〜1) に。音源も高低差を 15mm にそろえるので、変形量 1 で色の幅いっぱい
    const float mid = 0.5f * (lo + hi), half = 0.5f * (hi - lo);
    for (auto& z : field)
        if (!std::isnan(z)) z = half > 1e-6f ? (z - mid) / half : 0.f;

    // 図の範囲: 外接矩形の比を保って収める
    auto r = getLocalBounds().toFloat().withTrimmedBottom(22.f).reduced(4.f);
    const float s = std::min(r.getWidth() / float(W), r.getHeight() / float(H));
    plateArea = juce::Rectangle<float>(float(W) * s, float(H) * s).withCentre(r.getCentre());
    rebuildImage();
}

void SurfacePreview::rebuildImage()
{
    if (W <= 0) return;
    const float k = std::max(0.f, amount);
    picture = juce::Image(juce::Image::ARGB, W, H, true);
    // 等高線 (高低差 15mm の 1/10 ＝ 1.5mm ごと): 右か下の画素と帯が違う所に引く
    auto band = [&](size_t i) { return int(std::floor((k * field[i] + 1.f) * 5.f)); };
    for (int yy = 0; yy < H; ++yy)
        for (int xx = 0; xx < W; ++xx) {
            const size_t i = size_t(yy) * W + xx;
            if (std::isnan(field[i])) continue;
            auto c = bz16::heightColour(k * field[i]);
            if (k > 1e-3f) {
                const int b0 = band(i);
                const bool line = (xx + 1 < W && !std::isnan(field[i + 1]) && band(i + 1) != b0)
                               || (yy + 1 < H && !std::isnan(field[i + size_t(W)]) && band(i + size_t(W)) != b0);
                if (line) c = c.darker(0.5f);
            }
            picture.setPixelAt(xx, yy, c.withAlpha(alpha[i]));
        }
}

void SurfacePreview::paint(juce::Graphics& g)
{
    if (picture.isValid()) {
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        g.drawImage(picture, plateArea);
        if (clamped && W > 0) {  // 縁を固定: 枠を太い線で描く
            g.setColour(juce::Colour(0xff9aa3ad));
            g.strokePath(rim, juce::PathStrokeType(6.f),
                         juce::AffineTransform::scale(plateArea.getWidth() / float(W), plateArea.getHeight() / float(H)).translated(plateArea.getX(), plateArea.getY()));
        }
    }
    juce::String name = kSurfaceNames[juce::jlimit(0, 5, surface)];
    if (surface == bz16::kCustomSurface && bz16::isFlatHeights(heights)) name << Lang::tr("（平ら）", " (flat)");
    name << "  -  Shape " << juce::String(std::max(0.f, amount), 2);
    if (surface == bz16::kDrumSurface) name << Lang::tr("（張力）", " (tension)");
    else if (clamped) name << "  -  Clamped";
    g.setColour(juce::Colours::white.withAlpha(0.7f));
    g.setFont(juce::FontOptions(13.f));
    g.drawText(name, getLocalBounds().removeFromBottom(20), juce::Justification::centred);
}
