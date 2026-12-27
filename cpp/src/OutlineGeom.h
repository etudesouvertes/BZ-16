// BZ-16: 輪郭の幾何 (アンカー点 → 多角形、内外判定、位置の写し方)。CDT・Eigen に依存しない (音源・画面からも使う)。
#pragma once
#include "Common.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace bz16 {

struct Vec2 { double x = 0, y = 0; };

namespace outline {

constexpr int kAnchors = 8;
constexpr double kArea = kPlateArea;      // 面積 (m²)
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

// 輪郭として受け付けるか: メッシュを作るときと同じ細かさ (480 点) で自己交差せず、細すぎない
// (画面のドラッグ・プリセット・プロジェクトの読み込みで使う。以前の画面の判定は 96 点で、通った輪郭がメッシュで失敗した)
inline bool isSimple(const std::vector<Vec2>& p);
inline bool validAnchors(const Anchors& a)
{
    for (const auto& q : a)
        if (!std::isfinite(q.x) || !std::isfinite(q.y)) return false;
    const auto pts = curve(a, 480 / kAnchors);
    if (!isSimple(pts)) return false;
    double r2 = 0;
    for (const auto& p : pts) r2 = std::max(r2, p.x * p.x + p.y * p.y);
    return std::abs(signedArea(pts)) > 0.05 * r2;  // 細すぎる形は受け付けない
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

// 位置の写し方 (mapPoint) の軽い版。音を作るスレッドや画面で、位置を動かすたびに呼ぶ。
// 縁から 5mm 以上内側になければ、原点 (重心) へ向かって縮め、それでもだめなら候補 (cands、[n][2]、
// 縁から 5mm 以上内側の点) のうち最も近いものにする。from と to が同じなら、内側の点はそのまま
inline Vec2 mapPointFast(const std::vector<Vec2>& from, const std::vector<Vec2>& to, Vec2 P, const std::vector<double>& cands)
{
    const double th = std::atan2(P.y, P.x);
    const double r0 = rayHit(from, th), r1 = &from == &to ? r0 : rayHit(to, th);
    Vec2 q {0, 0};
    if (r0 > 0 && r1 > 0) {
        const double f = std::hypot(P.x, P.y) / r0;
        q = {std::cos(th) * f * r1, std::sin(th) * f * r1};
    }
    auto ok = [&](Vec2 c) { return inside(to, c) && distToBoundary(to, c) > 0.005; };
    if (ok(q)) return q;
    Vec2 s = q;
    for (int i = 0; i < 40; ++i) {
        s = {s.x * 0.97, s.y * 0.97};
        if (ok(s)) return s;
    }
    double bd = 1e30;
    Vec2 best = q;
    for (size_t i = 0; i + 1 < cands.size(); i += 2) {
        const double d = (cands[i] - q.x) * (cands[i] - q.x) + (cands[i + 1] - q.y) * (cands[i + 1] - q.y);
        if (d < bd) { bd = d; best = {cands[i], cands[i + 1]}; }
    }
    return best;
}

// mapPointFast の候補: 内側の点 (pts、[n][2]) から、縁から 5mm 以上内側のものを最大 maxN 個 (間引く)
inline std::vector<double> mapCandidates(const std::vector<Vec2>& poly, const std::vector<double>& pts, size_t maxN = 600)
{
    const size_t n = pts.size() / 2, step = std::max<size_t>(1, n / maxN);
    std::vector<double> out;
    for (size_t i = 0; i < n; i += step) {
        const Vec2 c {pts[2 * i], pts[2 * i + 1]};
        if (inside(poly, c) && distToBoundary(poly, c) > 0.005) { out.push_back(c.x); out.push_back(c.y); }
    }
    return out;
}

}  // namespace outline
}  // namespace bz16
