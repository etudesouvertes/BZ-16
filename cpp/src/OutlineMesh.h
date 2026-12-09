// BZ-16: 輪郭 (8つのアンカー点を滑らかにつないだ閉じたベジェ曲線) から有限要素法のメッシュを作る (ステップ5-4a)。
// python/plate.py (smooth_ctrl, bezier_outline, normalize_area) と python/export_tables.py (make_grid) と同じ考え方。
// 三角形分割は CDT (MPL2) の制約付きドロネー分割。CDT には細分の機能がないので、輪郭の上に間隔 hb で点を置き、
// 内側に間隔 h の三角格子の点を置いてからつなぐ (Python の triangle は商用利用に制限があるので使わない)。
#pragma once
#include "ShellMesh.h"

#include <CDT.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <vector>

namespace bz16 {

struct Vec2 { double x = 0, y = 0; };

namespace outline {

constexpr int kAnchors = 8;
constexpr double kArea = 0.06;      // 面積 (m²)
constexpr double kRise = 0.015;     // 高低差 (m)
constexpr double kSpacing = 0.01;   // 表の格子間隔
constexpr double kInset = 0.001;    // 輪郭の外の格子点を内側へ寄せる量

using Anchors = std::array<Vec2, kAnchors>;

// 今の輪郭 (curved.outline = ring([1, 1.25] * 4)。角の丸い正方形)
inline Anchors standard()
{
    Anchors a;
    for (int i = 0; i < kAnchors; ++i) {
        const double th = 2 * 3.141592653589793 * i / kAnchors, r = (i % 2) ? 1.25 : 1.0;
        a[size_t(i)] = {std::cos(th) * r, std::sin(th) * r};
    }
    return a;
}

// アンカー点 → 閉じた多角形 (各区間 nPerSeg 点)。plate.smooth_ctrl + bezier_outline
inline std::vector<Vec2> curve(const Anchors& a, int nPerSeg, double tangentScale = 0.36)
{
    const int n = kAnchors;
    std::vector<Vec2> pts;
    for (int i = 0; i < n; ++i) {
        const Vec2 pp = a[size_t((i + n - 1) % n)], p = a[size_t(i)], pn = a[size_t((i + 1) % n)], pn2 = a[size_t((i + 2) % n)];
        const Vec2 c1 {p.x + (pn.x - pp.x) * tangentScale / 2, p.y + (pn.y - pp.y) * tangentScale / 2};
        const Vec2 c2 {pn.x - (pn2.x - p.x) * tangentScale / 2, pn.y - (pn2.y - p.y) * tangentScale / 2};
        for (int k = 0; k < nPerSeg; ++k) {
            const double t = double(k) / nPerSeg, u = 1 - t;
            const double b0 = u * u * u, b1 = 3 * u * u * t, b2 = 3 * u * t * t, b3 = t * t * t;
            pts.push_back({b0 * p.x + b1 * c1.x + b2 * c2.x + b3 * pn.x, b0 * p.y + b1 * c1.y + b2 * c2.y + b3 * pn.y});
        }
    }
    return pts;
}

inline double signedArea(const std::vector<Vec2>& p)
{
    double a = 0;
    for (size_t i = 0; i < p.size(); ++i) {
        const auto& q = p[i];
        const auto& r = p[(i + 1) % p.size()];
        a += q.x * r.y - r.x * q.y;
    }
    return 0.5 * a;
}

// 面積を kArea にそろえ、点の平均を原点へ (plate.normalize_area)。scale と shift を返す (アンカー点にも同じ変換をかけるため)
inline void normalize(std::vector<Vec2>& p, double& scale, Vec2& shift)
{
    scale = std::sqrt(kArea / std::abs(signedArea(p)));
    double mx = 0, my = 0;
    for (auto& q : p) { q.x *= scale; q.y *= scale; mx += q.x; my += q.y; }
    shift = {-mx / double(p.size()), -my / double(p.size())};
    for (auto& q : p) { q.x += shift.x; q.y += shift.y; }
}

// 正規化した輪郭 (480 点、curved.outline と同じ)
inline std::vector<Vec2> polygon(const Anchors& a)
{
    auto p = curve(a, 480 / kAnchors);
    double s; Vec2 sh;
    normalize(p, s, sh);
    return p;
}

// 線分どうしが交わるか (端点を共有する隣どうしは呼ばない)
inline bool segmentsCross(Vec2 a, Vec2 b, Vec2 c, Vec2 d)
{
    auto cr = [](Vec2 o, Vec2 p, Vec2 q) { return (p.x - o.x) * (q.y - o.y) - (p.y - o.y) * (q.x - o.x); };
    const double d1 = cr(c, d, a), d2 = cr(c, d, b), d3 = cr(a, b, c), d4 = cr(a, b, d);
    return ((d1 > 0) != (d2 > 0)) && ((d3 > 0) != (d4 > 0));
}

// 輪郭が自分と交差していないか (画面で受け付けるかの判定にも使う)
inline bool isSimple(const std::vector<Vec2>& p)
{
    const size_t n = p.size();
    for (size_t i = 0; i < n; ++i)
        for (size_t j = i + 2; j < n; ++j) {
            if (i == 0 && j == n - 1) continue;
            if (segmentsCross(p[i], p[(i + 1) % n], p[j], p[(j + 1) % n])) return false;
        }
    return true;
}

inline bool inside(const std::vector<Vec2>& p, Vec2 q)
{
    bool in = false;
    for (size_t i = 0, j = p.size() - 1; i < p.size(); j = i++)
        if (((p[i].y > q.y) != (p[j].y > q.y)) && (q.x < (p[j].x - p[i].x) * (q.y - p[i].y) / (p[j].y - p[i].y) + p[i].x)) in = !in;
    return in;
}

inline double distToBoundary(const std::vector<Vec2>& p, Vec2 q)
{
    double best = 1e30;
    for (size_t i = 0; i < p.size(); ++i) {
        const Vec2 a = p[i], b = p[(i + 1) % p.size()];
        const double dx = b.x - a.x, dy = b.y - a.y, L2 = dx * dx + dy * dy;
        const double t = L2 > 0 ? std::clamp(((q.x - a.x) * dx + (q.y - a.y) * dy) / L2, 0.0, 1.0) : 0.0;
        const double ex = a.x + t * dx - q.x, ey = a.y + t * dy - q.y;
        best = std::min(best, ex * ex + ey * ey);
    }
    return std::sqrt(best);
}

// 多角形の周に沿って、間隔ができるだけ hb に近い等間隔の点を取り直す
inline std::vector<Vec2> resample(const std::vector<Vec2>& p, double hb)
{
    const size_t n = p.size();
    std::vector<double> cum(n + 1, 0.0);
    for (size_t i = 0; i < n; ++i) cum[i + 1] = cum[i] + std::hypot(p[(i + 1) % n].x - p[i].x, p[(i + 1) % n].y - p[i].y);
    const int m = std::max(8, int(std::lround(cum[n] / hb)));
    std::vector<Vec2> out;
    size_t seg = 0;
    for (int k = 0; k < m; ++k) {
        const double s = cum[n] * k / m;
        while (cum[seg + 1] < s) ++seg;
        const double t = (s - cum[seg]) / std::max(1e-15, cum[seg + 1] - cum[seg]);
        const Vec2 a = p[seg], b = p[(seg + 1) % n];
        out.push_back({a.x + t * (b.x - a.x), a.y + t * (b.y - a.y)});
    }
    return out;
}

// 表の格子の大きさ (np.arange(lo - S, hi + 2S, S) と同じ個数)。左下の格子点は (x0 - S, y0 - S)
inline void gridDims(const double (&bbox)[4], int& nx, int& ny)
{
    nx = int(std::ceil((bbox[2] + 2 * kSpacing - (bbox[0] - kSpacing)) / kSpacing));
    ny = int(std::ceil((bbox[3] + 2 * kSpacing - (bbox[1] - kSpacing)) / kSpacing));
}

// 原点から角度 th の向きに、最初に輪郭と交わるまでの距離 (交わらなければ 0)
inline double rayHit(const std::vector<Vec2>& p, double th)
{
    const double dx = std::cos(th), dy = std::sin(th);
    double best = 1e30;
    for (size_t i = 0; i < p.size(); ++i) {
        const Vec2 a = p[i], b = p[(i + 1) % p.size()];
        const double ex = b.x - a.x, ey = b.y - a.y;
        const double den = dx * ey - dy * ex;
        if (std::abs(den) < 1e-15) continue;
        const double t = (a.x * ey - a.y * ex) / den;      // 光線の長さ
        const double u = (a.x * dy - a.y * dx) / den;      // 辺の上の位置
        if (t > 0 && u >= 0 && u <= 1) best = std::min(best, t);
    }
    return best < 1e29 ? best : 0.0;
}

// 位置 P (今の輪郭 from での座標) を、新しい輪郭 to に合わせて動かす。
// 重心 (正規化で原点) から見た向きはそのまま、縁までの距離に対する割合を保つ。
// 新しい位置が輪郭の外になったら (くびれの強い形など)、内側の点 (insidePts、[n][2]) のうち最も近いものにする。
inline Vec2 mapPoint(const std::vector<Vec2>& from, const std::vector<Vec2>& to, Vec2 P, const std::vector<double>& insidePts)
{
    const double th = std::atan2(P.y, P.x);
    const double r0 = rayHit(from, th), r1 = rayHit(to, th);
    Vec2 q {0, 0};
    if (r0 > 0 && r1 > 0) {
        const double f = std::hypot(P.x, P.y) / r0;
        q = {std::cos(th) * f * r1, std::sin(th) * f * r1};
    }
    if (inside(to, q) && distToBoundary(to, q) > 0.005) return q;
    double bd = 1e30;
    Vec2 best = q;
    for (size_t i = 0; i + 1 < insidePts.size(); i += 2) {
        const Vec2 c {insidePts[i], insidePts[i + 1]};
        const double d = (c.x - q.x) * (c.x - q.x) + (c.y - q.y) * (c.y - q.y);
        if (d < bd && distToBoundary(to, c) > 0.005) { bd = d; best = c; }
    }
    return best;
}

struct Quality { double minAngleDeg = 0; int below20 = 0; };

// メッシュを作る。h: 内側の三角格子の間隔、hb: 輪郭の上の点の間隔
inline ShellMesh makeMesh(const std::vector<Vec2>& poly, double h = 0.004, double hb = 0.003, Quality* q = nullptr)
{
    if (!isSimple(poly)) throw std::runtime_error("outline intersects itself");
    const auto bnd = resample(poly, hb);
    std::vector<CDT::V2d<double>> verts;
    for (const auto& v : bnd) verts.push_back({v.x, v.y});
    double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
    for (const auto& v : poly) { x0 = std::min(x0, v.x); y0 = std::min(y0, v.y); x1 = std::max(x1, v.x); y1 = std::max(y1, v.y); }
    // 三角格子 (行ごとに半分ずらす)。輪郭に近すぎる点は除く
    const double dy = h * std::sqrt(3.0) / 2;
    int row = 0;
    for (double y = y0 + 0.5 * dy; y < y1; y += dy, ++row)
        for (double x = x0 + (row % 2 ? 0.5 * h : 0.0); x < x1; x += h) {
            const Vec2 v {x, y};
            if (inside(poly, v) && distToBoundary(poly, v) > 0.6 * h) verts.push_back({x, y});
        }
    std::vector<CDT::Edge> edges;
    const auto nb = CDT::VertInd(bnd.size());
    for (CDT::VertInd i = 0; i < nb; ++i) edges.emplace_back(i, (i + 1) % nb);

    CDT::Triangulation<double> cdt;
    cdt.insertVertices(verts);
    cdt.insertEdges(edges);
    cdt.eraseOuterTrianglesAndHoles();

    ShellMesh m;
    m.nv = int(cdt.vertices.size());
    m.nt = int(cdt.triangles.size());
    m.p.resize(size_t(m.nv) * 2);
    for (size_t i = 0; i < cdt.vertices.size(); ++i) { m.p[2 * i] = cdt.vertices[i].x; m.p[2 * i + 1] = cdt.vertices[i].y; }
    m.t.resize(size_t(m.nt) * 3);
    Quality qa {180, 0};
    for (size_t i = 0; i < cdt.triangles.size(); ++i) {
        const auto& tv = cdt.triangles[i].vertices;
        // 反時計回りにそろえる
        const auto& A = cdt.vertices[tv[0]]; const auto& B = cdt.vertices[tv[1]]; const auto& C = cdt.vertices[tv[2]];
        const bool ccw = (B.x - A.x) * (C.y - A.y) - (B.y - A.y) * (C.x - A.x) > 0;
        m.t[3 * i] = int(tv[0]);
        m.t[3 * i + 1] = int(ccw ? tv[1] : tv[2]);
        m.t[3 * i + 2] = int(ccw ? tv[2] : tv[1]);
        const CDT::V2d<double> P[3] = {A, B, C};
        for (int k = 0; k < 3; ++k) {
            const auto& o = P[k]; const auto& a = P[(k + 1) % 3]; const auto& b = P[(k + 2) % 3];
            const double ux = a.x - o.x, uy = a.y - o.y, vx = b.x - o.x, vy = b.y - o.y;
            const double ang = std::acos(std::clamp((ux * vx + uy * vy) / (std::hypot(ux, uy) * std::hypot(vx, vy)), -1.0, 1.0)) * 180 / 3.141592653589793;
            qa.minAngleDeg = std::min(qa.minAngleDeg, ang);
            if (ang < 20) ++qa.below20;
        }
    }
    if (q) *q = qa;

    m.bbox[0] = x0; m.bbox[1] = y0; m.bbox[2] = x1; m.bbox[3] = y1;
    m.rise = kRise;
    // 高低差を測る点: 外接矩形の 90×90 格子のうち内側 (curved.INSIDE)
    for (int j = 0; j < 90; ++j)
        for (int i = 0; i < 90; ++i) {
            const Vec2 v {x0 + (x1 - x0) * i / 89.0, y0 + (y1 - y0) * j / 89.0};
            if (inside(poly, v)) { m.norm.push_back(v.x); m.norm.push_back(v.y); }
        }
    m.nn = int(m.norm.size() / 2);
    // 表の格子点 (export_tables.make_grid): 外接矩形を1格子ずつ広げた 1cm 格子。外の点は最も近い輪郭の点から重心へ寄せる
    double cx = 0, cy = 0;
    for (const auto& v : poly) { cx += v.x; cy += v.y; }
    cx /= double(poly.size()); cy /= double(poly.size());
    int nxg, nyg;
    gridDims(m.bbox, nxg, nyg);
    for (int jy = 0; jy < nyg; ++jy)
        for (int ix = 0; ix < nxg; ++ix) {
            const double x = x0 - kSpacing + ix * kSpacing, y = y0 - kSpacing + jy * kSpacing;
            Vec2 v {x, y};
            if (!(inside(poly, v) && distToBoundary(poly, v) >= kInset)) {
                size_t best = 0; double bd = 1e30;
                for (size_t i = 0; i < poly.size(); ++i) {
                    const double d = (poly[i].x - x) * (poly[i].x - x) + (poly[i].y - y) * (poly[i].y - y);
                    if (d < bd) { bd = d; best = i; }
                }
                const double ex = cx - poly[best].x, ey = cy - poly[best].y, L = std::hypot(ex, ey);
                v = {poly[best].x + ex / L * kInset, poly[best].y + ey / L * kInset};
            }
            m.probe.push_back(v.x); m.probe.push_back(v.y);
        }
    m.ng = int(m.probe.size() / 2);
    return m;
}

}  // namespace outline
}  // namespace bz16
