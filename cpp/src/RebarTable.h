// BZ-16: 鉄筋の束の表 (Body「Rebar」)。本数・鍵盤 (長さ)・結束のきつさから、BundleVoice に渡す束 (BundleTable) を作る。
//   data/rebar/bundle.bin  python/rebar/export_rebar.py (19 本の束の値と、長さごとの音の伝わり方)
//   data/rebar/rest.bin    cpp/tools/rebarrest (叩く前の、重みで落ち着いた束の形。本数・長さ・きつさごと)
#pragma once
#include "BundleVoice.h"
#include <array>
#include <string>

namespace bz16 {

constexpr int kNumRebarShapes = 3;
struct RebarShape { const char* name; int rods; };
constexpr RebarShape kRebarShapes[kNumRebarShapes] = {{"7 rods", 7}, {"12 rods", 12}, {"19 rods", 19}};
constexpr int kRebarLevels = 9;                       // 落ち着いた形を持つ、きつさの段 (0・0.125・…・1)
constexpr int kRebarLow = 6;                          // 低いモード 6 つは float、上は半精度 (q·ω²) で持つ

// 結束のたるみ (m)。Morph 0 = 試聴で決めたゆるい束、0.5 でちょうど、1 で 3mm ぶん締め付ける
inline float rebarSlack(float k) { return 1.5e-3f - 4.5e-3f * k; }
inline float rebarSide(float k) { return 1.5e-3f - 1.3e-3f * k; }  // 横ずれの遊び
inline void setRebarTightness(BundleVoice& b, float k) { b.setSlack(rebarSlack(k), rebarSide(k), k); }  // きつく締めるほど、結束する所も増える

class RebarTable {
public:
    static constexpr double kDia = 0.025, kE = 200e9, kRho = 7850;
    int lo = 36, hi = 96;

    bool loadBundle(const void* data, size_t bytes)
    {
        const char* p = static_cast<const char*>(data);
        ok = false;
        if (bytes < 28 || std::memcmp(p, "RBR2", 4) != 0) return false;
        int32_t h[6];
        std::memcpy(h, p + 4, 24);
        R = h[0]; P = h[1]; maxM = h[2]; pairs = h[3]; lo = h[4]; hi = h[5];
        if (R != 19 || P < 5 || P > 16 || maxM != BundleVoice::kModes || pairs < 1 || pairs > BundleVoice::kPairs || lo < 0 || hi <= lo || hi > 127) return false;
        const size_t fixed = 28 + 4 * size_t(P * maxM + 4 * R + 2 * pairs + pairs * P + R * P + 3 * R);
        if (bytes < fixed) return false;
        size_t at = 28;
        auto take = [&](std::vector<float>& v, int n) { v.resize(size_t(n)); std::memcpy(v.data(), p + at, 4 * v.size()); at += 4 * v.size(); };
        take(phi, P * maxM); take(scale, 2 * R); take(pos, 2 * R); take(pair, 2 * pairs); take(gap, pairs * P); take(ground, R * P);
        for (auto& m : member) { m.resize(size_t(R)); std::memcpy(m.data(), p + at, 4 * size_t(R)); at += 4 * size_t(R); }
        for (int s = 0; s < kNumRebarShapes; ++s) {
            member[size_t(s)].resize(size_t(kRebarShapes[s].rods));
            for (int r : member[size_t(s)]) if (r < 0 || r >= R) return false;
        }
        for (float x : pair) if (!(x >= 0 && x < R)) return false;
        len.clear(); modes.clear(); radScale.clear(); radAt.clear(); rad.clear();
        for (int n = lo; n <= hi; ++n) {
            if (bytes < at + 12) return false;
            float f[2]; int32_t m;
            std::memcpy(f, p + at, 8); std::memcpy(&m, p + at + 8, 4); at += 12;
            if (m < 3 || m > maxM || !(f[0] > 0)) return false;
            const size_t k = size_t(R * 2 * m * 4);
            if (bytes < at + 2 * k) return false;
            len.push_back(f[0]); radScale.push_back(f[1]); modes.push_back(m); radAt.push_back(rad.size());
            rad.resize(rad.size() + k); std::memcpy(&rad[radAt.back()], p + at, 2 * k); at += 2 * k;
        }
        return ok = at == bytes;
    }

    size_t restBytes(int shape, int note) const { return size_t(kRebarShapes[shape].rods * 2) * size_t(4 * kRebarLow + 2 * (modesOf(note) - kRebarLow)); }
    bool loadRest(const void* data, size_t bytes)
    {
        const char* p = static_cast<const char*>(data);
        rest.clear();
        if (!ok || bytes < 4 || std::memcmp(p, "RST1", 4) != 0) return false;
        size_t at = 4, k = 0;
        restAt.resize(size_t(kNumRebarShapes * (hi - lo + 1)));
        for (int s = 0; s < kNumRebarShapes; ++s)
            for (int n = lo; n <= hi; ++n) { restAt[k++] = at; at += restBytes(s, n) * kRebarLevels; }
        if (at != bytes) return false;
        rest.assign(p, p + bytes);
        return true;
    }
    bool ready() const { return ok && !rest.empty(); }

    int clampNote(int note) const { return std::clamp(note, lo, hi); }
    int modesOf(int note) const { return modes[size_t(clampNote(note) - lo)]; }
    double length(int note) const { return len[size_t(clampNote(note) - lo)]; }
    static double lengthOf(int note) { return 3.0 * std::exp2((48 - std::clamp(note, 36, 96)) / 24.0); }

    // make がどの束でも確保し直さないよう、t の配列の場所を先に取る (地面に着く鉄筋の数などは、本数の多い束がいちばん多いとは限らない)
    void reserve(BundleTable& t) const
    {
        for (auto* v : { &t.w, &t.sig, &t.Lr, &t.Li, &t.Rr, &t.Ri, &t.q }) v->reserve(size_t(R * 2 * maxM));
        t.phi.reserve(size_t(P * maxM));
        t.pair.reserve(size_t(2 * pairs)); t.nrm.reserve(size_t(2 * pairs)); t.gap.reserve(size_t(pairs * P));
        t.lowRod.reserve(size_t(R)); t.lowGap.reserve(size_t(R * P));
        t.tie.reserve(2); t.rad.reserve(size_t(2 * R));
    }

    // 音を作るスレッドから呼ぶ。t は reserve しておく
    void make(int shape, int note, int level, BundleTable& t) const
    {
        const auto& mem = member[size_t(shape)];
        const int n = clampNote(note), Q = int(mem.size()), M = modesOf(n), ni = n - lo;
        const double L = length(n), r = kDia / 4, G = kE / 2.6, pi = 3.141592653589793;
        t.R = Q; t.M = M; t.P = P;
        t.mass = float(kRho * pi * kDia * kDia / 4 * L);
        t.kt = 2e5f; t.ct = 60; t.slack = rebarSlack(0); t.mu = 0.25f; t.vs = 1; t.Kc = 9e9f; t.beta = 0.3f; t.hammer = 1.5f;
        const size_t rm = size_t(Q * 2 * M);
        for (auto* v : { &t.w, &t.sig, &t.Lr, &t.Li, &t.Rr, &t.Ri, &t.q }) v->assign(rm, 0.f);
        std::array<int, 32> index {};
        index.fill(-1);
        for (int i = 0; i < Q; ++i) index[size_t(mem[size_t(i)])] = i;
        const char* rp = rest.empty() ? nullptr : &rest[restAt[size_t(shape * (hi - lo + 1) + ni)] + restBytes(shape, n) * size_t(level)];
        double base[BundleVoice::kModes] {};
        for (int m = 2; m < M; ++m) {
            const double b = (m == 2 ? 4.730040745 : (2 * (m - 1) + 1) * pi / 2) / L;
            base[m] = b * b * r * std::sqrt(kE / kRho) / std::sqrt(1 + (b * r) * (b * r) * (1 + kE / (0.9 * G)));
        }
        for (int i = 0; i < Q; ++i)
            for (int d = 0; d < 2; ++d) {
                const int full = 2 * mem[size_t(i)] + d;
                const uint16_t* h = &rad[radAt[size_t(ni)] + size_t(full * M * 4)];
                const size_t o = size_t((2 * i + d) * M);
                const char* q = rp ? rp + size_t(2 * i + d) * size_t(4 * kRebarLow + 2 * (M - kRebarLow)) : nullptr;
                for (int m = 0; m < M; ++m) {
                    const size_t k = o + size_t(m);
                    const double w = base[m] * scale[size_t(full)], f = w / (2 * pi);
                    t.w[k] = float(w); t.sig[k] = float(0.5 + pi * 3e-4 * f + 1.2e-7 * f * f);
                    float x[4];
                    _mm_storeu_ps(x, _mm_mul_ps(_mm_cvtph_ps(_mm_loadl_epi64((const __m128i*) (h + 4 * m))), _mm_set1_ps(radScale[size_t(ni)])));
                    t.Lr[k] = x[0]; t.Li[k] = x[1]; t.Rr[k] = x[2]; t.Ri[k] = x[3];
                    if (!q) continue;
                    if (m < kRebarLow) std::memcpy(&t.q[k], q + 4 * m, 4);
                    else {
                        uint16_t y; std::memcpy(&y, q + 4 * kRebarLow + 2 * (m - kRebarLow), 2);
                        t.q[k] = float(_mm_cvtss_f32(_mm_cvtph_ps(_mm_cvtsi32_si128(y))) / (w * w));
                    }
                }
            }
        t.phi.resize(size_t(P * M));
        for (int p = 0; p < P; ++p) for (int m = 0; m < M; ++m) t.phi[size_t(p * M + m)] = phi[size_t(p * maxM + m)];
        t.pair.clear(); t.nrm.clear(); t.gap.clear(); t.lowRod.clear(); t.lowGap.clear(); t.tie.clear(); t.rad.clear();
        t.pairs = t.low = 0;
        double cy = 0, cz = 0, bottom = 1e9, top = -1e9;
        for (int i : mem) {
            const double y = pos[size_t(2 * i)], z = pos[size_t(2 * i + 1)];
            cy += y / Q; cz += z / Q; bottom = std::min(bottom, z); top = std::max(top, z);
        }
        for (int k = 0; k < pairs; ++k) {
            const int a = int(pair[size_t(2 * k)]), b = int(pair[size_t(2 * k + 1)]);
            if (index[size_t(a)] < 0 || index[size_t(b)] < 0) continue;
            t.pair.push_back(float(index[size_t(a)])); t.pair.push_back(float(index[size_t(b)]));
            for (int d = 0; d < 2; ++d) t.nrm.push_back(float((pos[size_t(2 * b + d)] - pos[size_t(2 * a + d)]) / kDia));
            for (int p = 0; p < P; ++p) t.gap.push_back(gap[size_t(k * P + p)]);
            ++t.pairs;
        }
        double best = 1e9;
        for (int i = 0; i < Q; ++i) {
            const size_t f = size_t(mem[size_t(i)]);
            const double y = pos[2 * f], z = pos[2 * f + 1], c = std::hypot(y - cy, z - cz);
            t.rad.push_back(c > 1e-6 ? float((y - cy) / c) : 0.f); t.rad.push_back(c > 1e-6 ? float((z - cz) / c) : 0.f);
            if (z < bottom + 0.1 * kDia) {
                t.lowRod.push_back(float(i)); ++t.low;
                for (int p = 0; p < P; ++p) t.lowGap.push_back(ground[f * size_t(P) + size_t(p)]);
            }
            const double s = std::abs(y - 0.3 * kDia) + 1e3 * (top - z);
            if (s < best) { best = s; t.hitRod = i; }
        }
        t.tie.push_back(2); t.tie.push_back(float(P - 3)); t.ties = 2;
        t.hitPoint = 2;                                // 長さの 0.36 倍の点
    }

    // rebarrest 用: 落ち着いた位置 (BundleVoice::position) を表の形に
    void pack(int shape, int note, const std::vector<double>& q, const BundleTable& t, std::vector<char>& out) const
    {
        for (int c = 0; c < 2 * kRebarShapes[shape].rods; ++c)
            for (int m = 0; m < t.M; ++m) {
                const size_t k = size_t(c * t.M + m);
                if (m < kRebarLow) { const float x = float(q[k]); out.insert(out.end(), (const char*) &x, (const char*) &x + 4); }
                else {
                    const uint16_t x = uint16_t(_mm_cvtsi128_si32(_mm_cvtps_ph(_mm_set_ss(float(q[k] * t.w[k] * t.w[k])), 0)));
                    out.insert(out.end(), (const char*) &x, (const char*) &x + 2);
                }
            }
        (void) note;
    }

private:
    bool ok = false;
    int R = 0, P = 0, maxM = 0, pairs = 0;
    std::vector<float> phi, scale, pos, pair, gap, ground, len, radScale;
    std::array<std::vector<int32_t>, kNumRebarShapes> member;
    std::vector<int> modes;
    std::vector<size_t> radAt, restAt;
    std::vector<uint16_t> rad;
    std::vector<char> rest;
};

}  // namespace bz16
