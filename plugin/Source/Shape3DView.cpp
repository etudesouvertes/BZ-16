#include "Shape3DView.h"
#include "Lang.h"
#include "ShapePatterns.h"
#include <algorithm>
#include <cmath>
#include <numeric>

namespace {
constexpr int kGrid = 32;  // 網目の分割数 (外接矩形の長い辺)
constexpr double kRise = 0.015;

using Mat = std::array<double, 9>;

Mat mul(const Mat& a, const Mat& b)
{
    Mat c {};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            c[size_t(i * 3 + j)] = a[size_t(i * 3)] * b[size_t(j)] + a[size_t(i * 3 + 1)] * b[size_t(3 + j)] + a[size_t(i * 3 + 2)] * b[size_t(6 + j)];
    return c;
}
Mat rotX(double a) { const double c = std::cos(a), s = std::sin(a); return {1, 0, 0, 0, c, -s, 0, s, c}; }
Mat rotY(double a) { const double c = std::cos(a), s = std::sin(a); return {c, 0, s, 0, 1, 0, -s, 0, c}; }
Mat rotZ(double a) { const double c = std::cos(a), s = std::sin(a); return {c, -s, 0, s, c, 0, 0, 0, 1}; }

// 多角形を半平面 (keep(p) が真の側) で切る (Sutherland–Hodgman)。cut(a, b) は辺 ab と境界の交点
template <class Keep, class Cut>
std::vector<juce::Point<double>> clip(const std::vector<juce::Point<double>>& in, Keep keep, Cut cut)
{
    std::vector<juce::Point<double>> out;
    if (in.empty()) return out;
    for (size_t i = 0; i < in.size(); ++i) {
        const auto& a = in[i];
        const auto& b = in[(i + 1) % in.size()];
        const bool ka = keep(a), kb = keep(b);
        if (ka) out.push_back(a);
        if (ka != kb) out.push_back(cut(a, b));
    }
    return out;
}
}  // namespace

Shape3DView::Shape3DView()
{
    setWantsKeyboardFocus(false);
    setMouseClickGrabsKeyboardFocus(false);
    resetView();
}

void Shape3DView::resetView()
{
    rot = mul(rotX(-1.0), rotZ(-0.5));  // 斜め上から (手前が下)
    zoom = 1.0;
    repaint();
}

void Shape3DView::setShape(const std::array<double, 16>& heights, const std::vector<juce::Point<double>>& outline,
                           double x0, double y0, double x1, double y1)
{
    const bool outlineChanged = outline != poly;
    h = heights;
    if (outlineChanged) {
        poly = outline;
        bx0 = x0; by0 = y0; bx1 = x1; by1 = y1;
        rebuildFaces();
    }
    rebuildHeights();
    repaint();
}

void Shape3DView::rebuildFaces()
{
    verts2.clear();
    faces.clear();
    const double Lx = bx1 - bx0, Ly = by1 - by0;
    const double cell = std::max(Lx, Ly) / kGrid;
    const int nx = std::max(1, int(std::ceil(Lx / cell))), ny = std::max(1, int(std::ceil(Ly / cell)));
    for (int iy = 0; iy < ny; ++iy)
        for (int ix = 0; ix < nx; ++ix) {
            const double x0 = bx0 + ix * cell, x1 = x0 + cell, y0 = by0 + iy * cell, y1 = y0 + cell;
            // 輪郭を升で切り取る (升は凸なので、輪郭の形によらず切れる)
            auto p = clip(poly, [&](auto q) { return q.x >= x0; },
                          [&](auto a, auto b) { const double t = (x0 - a.x) / (b.x - a.x); return juce::Point<double>(x0, a.y + t * (b.y - a.y)); });
            p = clip(p, [&](auto q) { return q.x <= x1; },
                     [&](auto a, auto b) { const double t = (x1 - a.x) / (b.x - a.x); return juce::Point<double>(x1, a.y + t * (b.y - a.y)); });
            p = clip(p, [&](auto q) { return q.y >= y0; },
                     [&](auto a, auto b) { const double t = (y0 - a.y) / (b.y - a.y); return juce::Point<double>(a.x + t * (b.x - a.x), y0); });
            p = clip(p, [&](auto q) { return q.y <= y1; },
                     [&](auto a, auto b) { const double t = (y1 - a.y) / (b.y - a.y); return juce::Point<double>(a.x + t * (b.x - a.x), y1); });
            if (p.size() < 3) continue;
            double area = 0;
            for (size_t i = 0; i < p.size(); ++i) area += p[i].x * p[(i + 1) % p.size()].y - p[(i + 1) % p.size()].x * p[i].y;
            if (std::abs(area) < 1e-4 * cell * cell) continue;
            faces.push_back({int(verts2.size()), int(p.size())});
            verts2.insert(verts2.end(), p.begin(), p.end());
        }
    radius = 0;
    const double mx = 0.5 * (bx0 + bx1), my = 0.5 * (by0 + by1);
    for (const auto& q : poly) radius = std::max(radius, std::hypot(q.x - mx, q.y - my));
}

void Shape3DView::rebuildHeights()
{
    const double Lx = bx1 - bx0, Ly = by1 - by0;
    auto height = [&](juce::Point<double> q) {
        double bs[4], bt[4];
        bz16::bern((q.x - bx0) / Lx, bs);
        bz16::bern((q.y - by0) / Ly, bt);
        double z = 0;
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 4; ++j) z += bs[i] * h[size_t(i * 4 + j)] * bt[j];
        return z;
    };
    std::vector<double> zf(verts2.size()), zr(poly.size());
    double lo = 1e9, hi = -1e9;
    for (size_t i = 0; i < verts2.size(); ++i) { zf[i] = height(verts2[i]); lo = std::min(lo, zf[i]); hi = std::max(hi, zf[i]); }
    for (size_t i = 0; i < poly.size(); ++i) { zr[i] = height(poly[i]); lo = std::min(lo, zr[i]); hi = std::max(hi, zr[i]); }
    // 音源と同じく高低差を 15mm に (全部 0 なら平ら)
    const double mid = 0.5 * (lo + hi), half = 0.5 * (hi - lo);
    const double mx = 0.5 * (bx0 + bx1), my = 0.5 * (by0 + by1);
    auto norm = [&](double z) { return half > 1e-9 ? (z - mid) / half : 0.0; };
    verts3.resize(verts2.size());
    level.resize(verts2.size());
    for (size_t i = 0; i < verts2.size(); ++i) {
        const double v = norm(zf[i]);
        level[i] = float(v);
        verts3[i] = {verts2[i].x - mx, verts2[i].y - my, v * 0.5 * kRise * kExaggerate};
    }
    rim3.resize(poly.size());
    for (size_t i = 0; i < poly.size(); ++i) rim3[i] = {poly[i].x - mx, poly[i].y - my, norm(zr[i]) * 0.5 * kRise * kExaggerate};
}

Shape3DView::V3 Shape3DView::rotate(const V3& p) const
{
    return {rot[0] * p.x + rot[1] * p.y + rot[2] * p.z, rot[3] * p.x + rot[4] * p.y + rot[5] * p.z, rot[6] * p.x + rot[7] * p.y + rot[8] * p.z};
}

void Shape3DView::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.setColour(juce::Colours::black.withAlpha(0.18f));
    g.fillRoundedRectangle(bounds, 6.f);

    const float cx = bounds.getCentreX(), cy = bounds.getCentreY() - 6.f;
    const double s = zoom * 0.46 * std::min(bounds.getWidth(), bounds.getHeight()) / std::max(radius, 1e-3);
    auto toScreen = [&](const V3& r) { return juce::Point<float>(cx + float(r.x * s), cy - float(r.y * s)); };

    // 回した頂点
    std::vector<V3> rv(verts3.size());
    for (size_t i = 0; i < verts3.size(); ++i) rv[i] = rotate(verts3[i]);

    // 面を奥 (z の小さい方) から順に塗る
    std::vector<std::pair<double, int>> order(faces.size());
    for (size_t f = 0; f < faces.size(); ++f) {
        double d = 0;
        for (int k = 0; k < faces[f].count; ++k) d += rv[size_t(faces[f].first + k)].z;
        order[f] = {d / faces[f].count, int(f)};
    }
    std::sort(order.begin(), order.end());

    const V3 light {-0.35, 0.45, 0.82};  // 見る向きの左上から
    for (const auto& [depth, fi] : order) {
        const auto& f = faces[size_t(fi)];
        juce::Path pa;
        float lv = 0;
        for (int k = 0; k < f.count; ++k) {
            const auto q = toScreen(rv[size_t(f.first + k)]);
            if (k == 0) pa.startNewSubPath(q); else pa.lineTo(q);
            lv += level[size_t(f.first + k)];
        }
        pa.closeSubPath();
        lv /= float(f.count);
        // 面の向き (最初の3点) で明るさ。板の表裏は区別しない
        const auto& a = rv[size_t(f.first)];
        const auto& b = rv[size_t(f.first + 1)];
        const auto& c = rv[size_t(f.first + 2)];
        const V3 u {b.x - a.x, b.y - a.y, b.z - a.z}, w {c.x - a.x, c.y - a.y, c.z - a.z};
        V3 n {u.y * w.z - u.z * w.y, u.z * w.x - u.x * w.z, u.x * w.y - u.y * w.x};
        const double nl = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
        const double lam = nl > 0 ? std::abs(n.x * light.x + n.y * light.y + n.z * light.z) / nl : 1.0;
        auto col = bz16::heightColour(lv);
        const float bright = float(0.55 + 0.45 * lam);
        col = juce::Colour::fromFloatRGBA(col.getFloatRed() * bright, col.getFloatGreen() * bright, col.getFloatBlue() * bright, 1.f);
        g.setColour(col);
        g.fillPath(pa);
        g.strokePath(pa, juce::PathStrokeType(0.6f));  // 隣の面との継ぎ目を隠す
        g.setColour(juce::Colours::black.withAlpha(0.12f));
        g.strokePath(pa, juce::PathStrokeType(0.5f));  // 網目
    }

    // 縁
    if (!rim3.empty()) {
        juce::Path rim;
        for (size_t i = 0; i < rim3.size(); ++i) {
            const auto q = toScreen(rotate(rim3[i]));
            if (i == 0) rim.startNewSubPath(q); else rim.lineTo(q);
        }
        rim.closeSubPath();
        g.setColour(juce::Colours::white.withAlpha(0.45f));
        g.strokePath(rim, juce::PathStrokeType(1.f));
    }

    // 軸の印 (左下)
    {
        const juce::Point<float> o(bounds.getX() + 34.f, bounds.getBottom() - 34.f);
        const V3 axes[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
        const juce::Colour cols[3] = {juce::Colour(0xffe06060), juce::Colour(0xff70c070), juce::Colour(0xff6090e0)};
        const char* names[3] = {"X", "Y", "Z"};
        int idx[3] = {0, 1, 2};
        V3 ra[3];
        for (int i = 0; i < 3; ++i) ra[i] = rotate(axes[i]);
        std::sort(idx, idx + 3, [&](int a, int b) { return ra[a].z < ra[b].z; });  // 奥の軸から
        g.setFont(juce::FontOptions(11.f, juce::Font::bold));
        for (int i : idx) {
            const juce::Point<float> e(o.x + float(ra[i].x) * 20.f, o.y - float(ra[i].y) * 20.f);
            g.setColour(cols[i]);
            g.drawLine(juce::Line<float>(o, e), 2.f);
            const juce::Point<float> t(o.x + float(ra[i].x) * 29.f, o.y - float(ra[i].y) * 29.f);
            g.drawText(names[i], juce::Rectangle<float>(t.x - 7, t.y - 7, 14, 14), juce::Justification::centred);
        }
    }

    g.setColour(juce::Colours::white.withAlpha(0.5f));
    g.setFont(juce::FontOptions(11.f));
    auto text = getLocalBounds().reduced(8, 6);
    g.drawText(Lang::tr("高さ ×", "Height x") + juce::String(int(kExaggerate)), text.removeFromTop(14), juce::Justification::topRight);
    g.drawText(Lang::tr("ドラッグ: 回す  ホイール: 拡大・縮小  ダブルクリック: 元の向き",
                        "Drag: rotate   Wheel: zoom   Double-click: reset"),
               text.removeFromBottom(14), juce::Justification::bottomRight);
}

void Shape3DView::mouseDown(const juce::MouseEvent& e) { lastDrag = e.position; }

void Shape3DView::mouseDrag(const juce::MouseEvent& e)
{
    // トラックボール式: 画面の横の動きは画面の縦軸まわり、縦の動きは画面の横軸まわりに回す (どの向きにも回せる)
    const auto d = e.position - lastDrag;
    lastDrag = e.position;
    const double k = 0.01;
    rot = mul(rotX(double(d.y) * k), mul(rotY(double(d.x) * k), rot));
    repaint();
}

void Shape3DView::mouseDoubleClick(const juce::MouseEvent&) { resetView(); }

void Shape3DView::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    zoom = juce::jlimit(0.4, 3.0, zoom * std::exp(double(w.deltaY) * 0.8));
    repaint();
}
