// BZ-16: 輪郭 (8つのアンカー点を滑らかにつないだ閉じたベジェ曲線) から有限要素法のメッシュを作る (ステップ5-4a)。
// python/plate.py (smooth_ctrl, bezier_outline, normalize_area) と python/export_tables.py (make_grid) と同じ考え方。
// 三角形分割は CDT (MPL2) の制約付きドロネー分割。CDT には細分の機能がないので、輪郭の上に間隔 hb で点を置き、
// 内側に間隔 h の三角格子の点を置いてからつなぐ (Python の triangle は商用利用に制限があるので使わない)。
#pragma once
#include "OutlineGeom.h"
#include "ShellMesh.h"

#include <CDT.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <vector>

namespace bz16 {
namespace outline {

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
