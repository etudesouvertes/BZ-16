// コイルばね (Body: Spring)。両端を固定した鋼のコイルばねを叩く、または棒でこする。python/spring/render_spring.py と同じ計算を
// ホストのレートで行う (88.2kHz 以上のホストでは 1/2・1/4 のレートで動かして補間する)。Engine から使う。JUCE に依存しない。
//
// ばねは最大 900 個ほどのモードの減衰する回転。高い音ほど速く伝わるので「ビシュン」と鳴る (モードの並びから自然に出る)。
// 音は、固定した端にかかる力 (コンタクトマイク) と、その力で揺れる薄い鉄板 (全部の音で共通)。Morph で前者から後者へ移る。
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <immintrin.h>
#include <memory>
#include <vector>

namespace bz16 {

constexpr int kNumSprings = 3;
constexpr double kHitPlace = 0.06;  // 叩く点 (端からの割合、画面用)
// contact: Classic で叩くときの接触時間 (秒、C4・強さ 0.7)。wire・coil: 針金とコイルの直径 (mm)、turns: 巻き数 (画面用)
struct SpringShape { const char* name; double contact; double wire, coil; int turns; };
constexpr SpringShape kSpringShapes[kNumSprings] = {{"Small", 0.23e-3, 1.2, 12, 90}, {"Medium", 0.36e-3, 3, 30, 60}, {"Large", 0.72e-3, 8, 80, 25}};
// 鍵盤 → 全体の大きさの逆数 (C4 で表のとおり)。C1 より低い鍵は C1 と同じ
inline double springRatio(int note) { return std::exp2((std::max(note, 24) - 60) / 12.0); }

// data/spring/coils.bin (python/spring/export_spring.py)
class SpringTable {
public:
    static constexpr int kMax = 1024;
    struct Coil {
        int m = 0, coils = 0;
        const float *f = nullptr, *l = nullptr, *r = nullptr, *hit = nullptr;  // 長さ m (8 の倍数、32 バイト境界)
        const std::uint16_t* scrape = nullptr;                                  // 半精度 [coils][m]
    };
    bool load(const void* data, size_t bytes)
    {
        const char *p = static_cast<const char*>(data), *end = p + bytes;
        ok = false;
        std::int32_t n = 0;
        if (bytes < 8 || std::memcmp(p, "SPR1", 4) != 0) return false;
        std::memcpy(&n, p + 4, 4);
        p += 8;
        if (n != kNumSprings) return false;
        for (int i = 0; i < n; ++i) {
            std::int32_t h[2];
            if (end - p < 8) return false;
            std::memcpy(h, p, 8);
            p += 8;
            if (h[0] <= 0 || h[0] > kMax || h[0] % 8 || h[1] <= 0 || h[1] > 256) return false;
            const size_t nf = size_t(h[0]) * 16, ns = size_t(h[0]) * size_t(h[1]) * 2;
            if (size_t(end - p) < nf + ns) return false;
            auto& s = store[size_t(i)];
            s.assign((nf + ns) / 32 + 1, Chunk {});
            std::memcpy(s.data(), p, nf + ns);
            p += nf + ns;
            const float* q = s.data()->x;
            coil[size_t(i)] = {h[0], h[1], q, q + h[0], q + 2 * h[0], q + 3 * h[0], reinterpret_cast<const std::uint16_t*>(q + 4 * h[0])};
        }
        return ok = p == end;
    }
    bool ready() const { return ok; }
    const Coil& operator[](int i) const { return coil[size_t(i)]; }

private:
    struct alignas(32) Chunk { float x[8]; };
    std::array<std::vector<Chunk>, kNumSprings> store;
    std::array<Coil, kNumSprings> coil {};
    bool ok = false;
};

class SpringSection {
public:
    static constexpr int kNotes = 8;   // 同時に鳴る本数
    static constexpr int kPool = 12;   // 奪われて消えていく分も
    // こする長さ (秒): Scrape 0 より上で 0.12〜3 秒
    static float scrapeSeconds(float x) { return 0.12f * std::pow(25.f, x); }

    bool load(const void* data, size_t bytes)
    {
        if (!table.load(data, bytes)) return false;
        pool = std::make_unique<std::array<Voice, kPool>>();
        sheet = std::make_unique<Sheet>();
        return true;
    }
    bool ready() const { return pool != nullptr; }

    void prepare(double hostRate)
    {
        div = std::max(1, int(hostRate / 44100.0));
        sr = hostRate / div;
        fadeLen = std::max(1, int(0.005 * sr));
        for (int p = 0; p < div; ++p) {  // 補間 (窓付き sinc、RebarSection と同じ)
            double s = 0;
            for (int i = 0; i < kTaps; ++i) {
                const double x = i - kTaps / 2 + 1 - double(p) / div, u = x / (kTaps / 2);
                const double h = (std::abs(x) < 1e-9 ? 1.0 : std::sin(kPi * x) / (kPi * x)) * (std::abs(u) < 1 ? 0.42 + 0.5 * std::cos(kPi * u) + 0.08 * std::cos(2 * kPi * u) : 0.0);
                fir[size_t(p)][size_t(i)] = float(h);
                s += h;
            }
            for (float& h : fir[size_t(p)]) h = float(h / s);
        }
        if (sheet) sheet->build(sr);
        allSoundOff();
    }

    int sounding() const { return count; }
    bool idle() const { return !count && phase == 0 && quiet >= kTaps && (!sheet || sheet->quiet); }

    void allSoundOff()
    {
        if (pool)
            for (auto& v : *pool) { v.active = false; v.fade = 0; }
        if (sheet) sheet->clear();
        count = 0;
        phase = 0;
        for (auto& h : hist) h.fill(0);
        quiet = kTaps;
    }

    template <class P, class K>
    void noteOn(int note, float vel, const P& p, const K& kOf)
    {
        if (!pool || vel <= 0) return;
        const int shape = std::clamp(p.springShape, 0, kNumSprings - 1);
        Voice* v = nullptr;
        for (auto& x : *pool)
            if (x.active && !x.fade && x.note == note && x.shape == shape) { v = &x; break; }
        if (!v) {
            v = &take();
            v->start(table[shape]);
            v->nv = 0;
            v->note = note;
            v->shape = shape;
            v->ratio = springRatio(note);
            v->bend = p.pitchBend;
            v->pressCur = 0;
            v->k = kOf(0.f, 0.f, 0.f);
        }
        v->seq = ++seq;
        v->envTime = v->lfoPhase = 0;
        v->press = 0;
        v->released = v->sustained = false;
        v->mute = 0;
        coefficients(*v, p, 0, true);
        // 叩く時間: 強いほど短く、小さいばね・高い鍵ほど短い (音程には平方根でだけ合わせ、低い鍵がこもらないようにする)
        static constexpr double kTime[] = {1.0, 4.0, 2.2, 0.8, 0.35};  // kMallets の順 (Classic・Felt・Rubber・Wood・Metal)。仮の値
        const double x = std::min(1.0, double(vel));
        const double T0 = kSpringShapes[shape].contact * kTime[std::clamp(p.mallet, 0, 4)] * std::exp2(1 - 2 * double(p.hardness)) / std::sqrt(v->ratio);
        const double T = T0 * std::pow(x / 0.7, -0.5);
        const bool scrape = p.scrape > 0.f;
        spectrum(*v, scrape ? 0.6 * T : T);
        // 音量: 鍵・ばね・マレットによらず、強さ 0.7 の 1 打の (始めの 0.3 秒の) 大きさをそろえる
        double sheetLevel;
        const float g = float(kLevel * x * kShapeGain[shape] / level(*v, scrape ? 0.6 * T0 : T0, sheetLevel));
        v->wetTo = float(1 / sheetLevel);
        if (!v->nv) v->wetGain = v->wetTo;
        v->nv = v->nvMax;
        v->scrape = 0;
        if (!scrape) v->excite(table[shape].hit, g);
        else {
            v->scrape = table[shape].coils;
            v->scrapeAt = 0;
            v->scrapeTime = 0;
            v->scrapeLen = scrapeSeconds(p.scrape) * float(sr);
            v->scrapeGain = g * 1.25f * std::pow(scrapeSeconds(p.scrape) / 0.6f, 0.25f) / std::sqrt(float(v->scrape));
        }
    }

    void noteOff(int note, bool pedal)
    {
        each([&](Voice& v) {
            if (v.note != note) return;
            if (!pedal) release(v);
            else if (!v.released) v.sustained = true;
        });
    }
    void allNotesOff() { each([](Voice& v) { release(v); }); }
    void pedalUp() { each([](Voice& v) { if (v.sustained) release(v); }); }
    void setPolyPressure(int note, float x) { each([&](Voice& v) { if (v.note == note) v.press = x; }); }
    void clearPressure() { each([](Voice& v) { v.press = 0; }); }

    // blockSec 秒ごとに呼ぶ (引数は GongSection と同じ)
    template <class P, class K>
    void update(const P& p, float blockSec, float kAlpha, float vAlpha, float muteSigma, const K& kOf)
    {
        if (!pool) return;
        ++tick;
        if (tick % 64 == 0) sheet->check();
        {   // 鉄板は全部の音で共通なので、離鍵のミュートは、押さえている (ペダルの) 音がなくなってから鉄板にもかける
            bool held = false;
            each([&](const Voice& v) { held = held || !v.released; });
            sheetMute = held ? 0.f : sheetMute + (muteSigma - sheetMute) * std::min(1.f, blockSec / 0.01f);
            sheet->hold = std::exp(-sheetMute / float(sr));
        }
        if (!count) return;
        for (size_t i = 0; i < pool->size(); ++i) {
            auto& v = (*pool)[i];
            if (!v.active) continue;
            if ((tick + 5 * unsigned(i)) % 64 == 0 && !v.scrape) {
                v.trim();  // 消えた高い音から計算をやめる
                if (!v.nv) { v.active = false; --count; continue; }
            }
            v.envTime += blockSec;
            v.lfoPhase = std::fmod(v.lfoPhase + float(2 * kPi) * std::max(0.f, p.lfoRate) * blockSec, float(2 * kPi));
            v.pressCur += kAlpha * (v.press - v.pressCur);
            const float k = kOf(v.pressCur, v.envTime, v.lfoPhase);
            v.k += vAlpha * (k - v.k);
            if (std::abs(k - v.k) < 1e-4f) v.k = k;
            v.wetGain += vAlpha * (v.wetTo - v.wetGain);
            v.pan();
            v.bend += vAlpha * (p.pitchBend - v.bend);
            if (std::abs(p.pitchBend - v.bend) < 1e-3f) v.bend = p.pitchBend;
            if (v.released && muteSigma > 0) v.mute = std::min(1.f, v.mute + blockSec / 0.02f);
            if ((tick + unsigned(i)) % 8 == 0) coefficients(v, p, v.mute * muteSigma, false);  // 係数の計算は重いので 8 回に 1 回
        }
    }

    void add(float& left, float& right, float width)
    {
        if (phase == 0) {
            float x[2] = {0, 0};
            render(x[0], x[1]);
            at = (at + 1) % kTaps;
            for (size_t c = 0; c < 2; ++c) hist[c][size_t(at)] = hist[c][size_t(at + kTaps)] = x[c];
            quiet = x[0] == 0.f && x[1] == 0.f ? std::min(quiet + 1, kTaps) : 0;
        }
        float l = hist[0][size_t(at)], r = hist[1][size_t(at)];
        if (div > 1) { l = interp(hist[0]); r = interp(hist[1]); }
        if (++phase >= div) phase = 0;
        left += l;
        right += (1.f - width) * l + width * r;
    }

private:
    static constexpr double kPi = 3.141592653589793;
    static constexpr int kTaps = 32, kMax = SpringTable::kMax;
    // 出力の大きさ (ほかの Body の音量に合わせる)。kSheet: 鉄板の大きさ (Morph 1 と 0 をそろえる)
    static constexpr double kLevel = 0.055, kSheet = 0.24;
    static constexpr double kShapeGain[kNumSprings] = {1.0, 1.0, 1.0};

    static float hsum(__m256 x)
    {
        const __m128 a = _mm_add_ps(_mm256_castps256_ps128(x), _mm256_extractf128_ps(x, 1));
        const __m128 b = _mm_add_ps(a, _mm_movehl_ps(a, a));
        return _mm_cvtss_f32(_mm_add_ss(b, _mm_shuffle_ps(b, b, 1)));
    }

    struct alignas(32) Voice {
        float re[kMax], im[kMax], c[kMax], s[kMax], h[kMax];  // h: 叩く時間による高音の減り
        const float *gl = nullptr, *gr = nullptr;
        const SpringTable::Coil* coil = nullptr;
        bool active = false, released = false, sustained = false;
        int note = 0, shape = 0, fade = 0, nv = 0, nvMax = 0;  // nv: 計算する 8 個組の数
        int scrape = 0, scrapeAt = 0;                          // こする点の数 (0 でこすっていない)・次の点
        float scrapeTime = 0, scrapeLen = 1, scrapeGain = 0;
        double ratio = 1;
        std::uint64_t seq = 0;
        float k = 0, dry = 1, wet = 0, wetGain = 1, wetTo = 1, bend = 0, press = 0, pressCur = 0, envTime = 0, lfoPhase = 0, mute = 0;
        std::array<float, 4> key {};

        void start(const SpringTable::Coil& t)
        {
            coil = &t;
            gl = t.l;
            gr = t.r;
            std::fill(re, re + kMax, 0.f);
            std::fill(im, im + kMax, 0.f);
            scrape = 0;
        }
        void pan() { dry = std::cos(1.5707963f * k); wet = wetGain * std::sin(1.5707963f * k); }
        void excite(const float* phi, float g)
        {
            const __m256 G = _mm256_set1_ps(g);
            for (int i = 0; i < 8 * nvMax; i += 8)
                _mm256_store_ps(re + i, _mm256_fmadd_ps(_mm256_mul_ps(G, _mm256_load_ps(phi + i)), _mm256_load_ps(h + i), _mm256_load_ps(re + i)));
        }
        void excite(const std::uint16_t* phi, float g)
        {
            const __m256 G = _mm256_set1_ps(g);
            for (int i = 0; i < 8 * nvMax; i += 8) {
                const __m256 x = _mm256_cvtph_ps(_mm_loadu_si128(reinterpret_cast<const __m128i*>(phi + i)));
                _mm256_store_ps(re + i, _mm256_fmadd_ps(_mm256_mul_ps(G, x), _mm256_load_ps(h + i), _mm256_load_ps(re + i)));
            }
        }
        void trim()
        {
            while (nv > 0) {
                const int i = 8 * (nv - 1);
                const __m256 R = _mm256_load_ps(re + i), I = _mm256_load_ps(im + i), a = _mm256_load_ps(gl + i), b = _mm256_load_ps(gr + i);
                const __m256 e = _mm256_mul_ps(_mm256_fmadd_ps(R, R, _mm256_mul_ps(I, I)), _mm256_fmadd_ps(a, a, _mm256_mul_ps(b, b)));
                if (hsum(e) > 1e-13f) return;
                _mm256_store_ps(re + i, _mm256_setzero_ps());
                _mm256_store_ps(im + i, _mm256_setzero_ps());
                --nv;
            }
        }
    };

    // 薄い鉄板 (1.1 × 0.7 m・厚さ 1.2 mm、単純支持) の 1 点を押したときの左右 2 点の加速度。2.5kHz より上はモードが込み合うので
    // 間引いて、その分大きくする
    struct alignas(32) Sheet {
        float re[kMax], im[kMax], c[kMax], s[kMax], l[kMax], r[kMax];
        int nv = 0;
        bool quiet = true;
        float hold = 1;  // 1 サンプルごとに掛ける (Release mute で手を当てたとき 1 より小さい)
        void clear() { std::fill(re, re + kMax, 0.f); std::fill(im, im + kMax, 0.f); quiet = true; }
        void build(double sr)
        {
            constexpr double a = 1.1, b = 0.7, h = 0.0012, rho = 7850;
            const double D = 200e9 * h * h * h / (12 * (1 - 0.29 * 0.29)), cc = std::sqrt(D / (rho * h));
            struct Mode { double w, l, r; };
            std::vector<Mode> low, high;
            for (int m = 1; m < 140; ++m)
                for (int n = 1; n < 90; ++n) {
                    const double w = cc * (std::pow(m * kPi / a, 2) + std::pow(n * kPi / b, 2)), f = w / (2 * kPi);
                    if (f < 25 || f > 11000) continue;
                    auto phi = [&](double x, double y) { return std::sin(m * kPi * x) * std::sin(n * kPi * y); };
                    const double p = phi(0.31, 0.37) * w;
                    (f < 2500 ? low : high).push_back({w, p * phi(0.71, 0.22), p * phi(0.12, 0.81)});
                }
            const double keep = std::min(1.0, double(kMax - int(low.size()) - 8) / double(high.size()));
            std::uint32_t rnd = 1;
            for (auto& m : high) {
                rnd = rnd * 1664525u + 1013904223u;
                if (double(rnd >> 8) / 16777216.0 >= keep || int(low.size()) >= kMax) continue;
                low.push_back({m.w, m.l / std::sqrt(keep), m.r / std::sqrt(keep)});
            }
            double e = 0;
            for (auto& m : low) e += m.l * m.l + m.r * m.r;
            const double g = kSheet * 48000.0 / (sr * std::sqrt(e));
            nv = int(low.size() + 7) / 8;
            for (size_t i = 0; i < size_t(8 * nv); ++i) {
                const bool on = i < low.size() && low[i].w < 0.9 * kPi * sr;
                const double w = on ? low[i].w : 0, f = w / (2 * kPi), q = on ? std::exp(-(4 + 0.004 * f + 2.5e-7 * f * f) / sr) : 0;
                c[i] = float(q * std::cos(w / sr));
                s[i] = float(q * std::sin(w / sr));
                l[i] = on ? float(g * low[i].l) : 0;
                r[i] = on ? float(g * low[i].r) : 0;
            }
        }
        void check()
        {
            if (quiet) return;
            __m256 e = _mm256_setzero_ps();
            for (int i = 0; i < 8 * nv; i += 8) {
                const __m256 R = _mm256_load_ps(re + i), I = _mm256_load_ps(im + i), a = _mm256_load_ps(l + i), b = _mm256_load_ps(r + i);
                e = _mm256_fmadd_ps(_mm256_fmadd_ps(R, R, _mm256_mul_ps(I, I)), _mm256_fmadd_ps(a, a, _mm256_mul_ps(b, b)), e);
            }
            if (hsum(e) < 1e-13f) clear();
        }
        void run(float x, float& outL, float& outR)
        {
            if (x != 0) quiet = false;
            const __m256 X = _mm256_set1_ps(x), H = _mm256_set1_ps(hold);
            __m256 A = _mm256_setzero_ps(), B = A;
            for (int i = 0; i < 8 * nv; i += 8) {
                const __m256 R = _mm256_add_ps(_mm256_load_ps(re + i), X), I = _mm256_load_ps(im + i), C = _mm256_mul_ps(H, _mm256_load_ps(c + i)), S = _mm256_mul_ps(H, _mm256_load_ps(s + i));
                const __m256 J = _mm256_fmadd_ps(R, S, _mm256_mul_ps(I, C));
                _mm256_store_ps(re + i, _mm256_fmsub_ps(R, C, _mm256_mul_ps(I, S)));
                _mm256_store_ps(im + i, J);
                A = _mm256_fmadd_ps(J, _mm256_load_ps(l + i), A);
                B = _mm256_fmadd_ps(J, _mm256_load_ps(r + i), B);
            }
            outL += hsum(A);
            outR += hsum(B);
        }
    };

    SpringTable table;
    std::unique_ptr<std::array<Voice, kPool>> pool;
    std::unique_ptr<Sheet> sheet;
    double sr = 48000;
    int count = 0, div = 1, phase = 0, fadeLen = 1, at = 0, quiet = kTaps;
    unsigned tick = 0;
    float sheetMute = 0;
    std::uint64_t seq = 0;
    std::uint32_t rnd = 1;
    std::array<std::array<float, 2 * kTaps>, 2> hist {};
    std::array<std::array<float, kTaps>, 8> fir {};

    template <class F> void each(const F& f)
    {
        if (count)
            for (auto& v : *pool)
                if (v.active && !v.fade) f(v);
    }
    // 離鍵: 棒も離れる (こするのをやめる)
    static void release(Voice& v) { v.released = true; v.sustained = false; v.scrape = 0; }

    float interp(const std::array<float, 2 * kTaps>& h) const
    {
        const auto& f = fir[size_t(phase)];
        float y = 0;
        for (int i = 0; i < kTaps; ++i) y += f[size_t(i)] * h[size_t(at + 1 + i)];
        return y;
    }

    Voice& take()
    {
        int alive = 0;
        Voice *oldest = nullptr, *spare = nullptr, *ending = nullptr;
        for (auto& v : *pool) {
            if (!v.active) { if (!spare) spare = &v; continue; }
            if (v.fade) { if (!ending || v.fade < ending->fade) ending = &v; continue; }
            ++alive;
            if (!oldest || v.seq < oldest->seq) oldest = &v;
        }
        if (alive >= kNotes) { oldest->fade = fadeLen; if (!ending) ending = oldest; }
        if (spare) { ++count; spare->active = true; spare->fade = 0; return *spare; }
        ending->fade = 0;
        return *ending;
    }

    // 減衰 σ = a + b·f² の係数 (kMaterials の順: Aluminium・Steel・Brass・Glass・Wood・Plastic)。鋼が試聴で決めた値、ほかは仮の値
    template <class P> static void damping(const P& p, float& a, float& b)
    {
        static constexpr float kDamp[][2] = {{1.3f, 1.4f}, {1.f, 1.f}, {1.2f, 2.5f}, {1.5f, 0.7f}, {9.f, 15.f}, {16.f, 10.f}};
        const auto& d = kDamp[std::clamp(p.material, 0, 5)];
        a = 1.3f * d[0] / std::max(0.05f, p.decay);
        b = 1.6e-7f * d[1] / std::max(0.05f, p.decay);
    }

    template <class P> void coefficients(Voice& v, const P& p, float extra, bool now) const
    {
        const std::array<float, 4> key {v.bend, p.decay, extra, float(p.material)};
        if (!now && key == v.key) return;
        v.key = key;
        const auto& t = *v.coil;
        const float r = float(v.ratio * std::exp2(double(v.bend) / 12.0)), top = float(std::min(18000.0, 0.44 * sr));
        if (now) {
            v.nvMax = 0;
            while (8 * v.nvMax < t.m && t.f[8 * v.nvMax] > 0 && t.f[8 * v.nvMax] * r < top) ++v.nvMax;
            v.pan();
        }
        float a, b;
        damping(p, a, b);
        // sin・cos は半分の角度の多項式で (θ/2 < 1.4)。exp も短い多項式で足りる (σ/sr は小さい)
        const __m256 F = _mm256_set1_ps(r), W = _mm256_set1_ps(float(kPi / sr)), A = _mm256_set1_ps(a + extra), B = _mm256_set1_ps(b), Q = _mm256_set1_ps(float(-1 / sr));
        const __m256 one = _mm256_set1_ps(1.f), two = _mm256_set1_ps(2.f), limit = _mm256_set1_ps(float(0.45 * sr));
        for (int i = 0; i < 8 * v.nvMax; i += 8) {
            const __m256 f = _mm256_mul_ps(_mm256_load_ps(t.f + i), F), x = _mm256_mul_ps(f, W), x2 = _mm256_mul_ps(x, x);
            __m256 sn = _mm256_set1_ps(2.7557319e-6f), cs = _mm256_set1_ps(2.4801587e-5f);
            sn = _mm256_fmadd_ps(sn, x2, _mm256_set1_ps(-1.9841270e-4f));
            sn = _mm256_fmadd_ps(sn, x2, _mm256_set1_ps(8.3333333e-3f));
            sn = _mm256_fmadd_ps(sn, x2, _mm256_set1_ps(-0.16666667f));
            sn = _mm256_fmadd_ps(_mm256_mul_ps(sn, x2), x, x);
            cs = _mm256_fmadd_ps(_mm256_set1_ps(-2.7557319e-7f), x2, cs);
            cs = _mm256_fmadd_ps(cs, x2, _mm256_set1_ps(-1.3888889e-3f));
            cs = _mm256_fmadd_ps(cs, x2, _mm256_set1_ps(4.1666667e-2f));
            cs = _mm256_fmadd_ps(cs, x2, _mm256_set1_ps(-0.5f));
            cs = _mm256_fmadd_ps(cs, x2, one);
            const __m256 u = _mm256_mul_ps(Q, _mm256_fmadd_ps(B, _mm256_mul_ps(f, f), A));
            __m256 e = _mm256_fmadd_ps(_mm256_fmadd_ps(_mm256_set1_ps(1.f / 6), u, _mm256_set1_ps(0.5f)), u, one);
            e = _mm256_fmadd_ps(e, u, one);
            e = _mm256_and_ps(e, _mm256_cmp_ps(f, limit, _CMP_LT_OQ));  // ベンドで上がりすぎたモードは消す
            _mm256_store_ps(v.c + i, _mm256_mul_ps(e, _mm256_fnmadd_ps(two, _mm256_mul_ps(sn, sn), one)));
            _mm256_store_ps(v.s + i, _mm256_mul_ps(e, _mm256_mul_ps(two, _mm256_mul_ps(sn, cs))));
        }
    }

    // 長さ T のハン窓の力のスペクトル
    static double hann(double u)
    {
        if (u < 1e-3) return 1;
        const double d = 1 - u * u;
        return std::abs(d) < 1e-3 ? 0.5 : std::min(1.0, std::abs(std::sin(kPi * u) / (kPi * u) / d));
    }
    void spectrum(Voice& v, double T) const
    {
        const float* f = v.coil->f;
        for (int i = 0; i < 8 * v.nvMax; ++i) {
            const double x = f[i] * v.ratio;
            v.h[i] = x < 25 || x > 18000 || f[i] <= 0 ? 0.f : float(hann(x * T));  // 25Hz より下は聞こえず、揺れだけ大きいので入れない
        }
    }
    // 1 打の始めの 0.3 秒の大きさ (3 個に 1 個のモードで見積もる)
    // sheetLevel: 鉄板を通したときの大きさの比 (高い音ほど大きく鳴る分。1kHz で 1)
    double level(const Voice& v, double T, double& sheetLevel) const
    {
        const auto& t = *v.coil;
        double e = 1e-12, w = 1e-12;
        for (int i = 0; i < 8 * v.nvMax; i += 3) {
            const double x = t.f[i] * v.ratio;
            if (x < 60 || x > 18000) continue;
            const double q = t.hit[i] * hann(x * T), s = 0.6 * (1.3 + 1.6e-7 * x * x);
            const double y = q * q * double(t.l[i] * t.l[i] + t.r[i] * t.r[i]) / (1 + s);
            e += y;
            if (x < 11000) w += y * x * x * 1e-6;
        }
        sheetLevel = std::sqrt(w / e);
        return std::sqrt(3 * e);
    }

    void render(float& outL, float& outR)
    {
        float drive = 0;
        if (count)
            for (auto& v : *pool) {
                if (!v.active) continue;
                if (v.scrape) {  // 巻きを 1 つ越えるごとに小さく叩く
                    while (v.scrape && v.scrapeTime >= v.scrapeLen * std::pow(float(v.scrapeAt) / float(v.scrape), 0.85f)) {
                        rnd = rnd * 1664525u + 1013904223u;
                        v.excite(v.coil->scrape + size_t(v.scrapeAt) * size_t(v.coil->m), v.scrapeGain * (0.5f + 0.5f * float(rnd >> 8) / 16777216.f));
                        if (++v.scrapeAt >= v.scrape) v.scrape = 0;
                    }
                    v.scrapeTime += 1;
                }
                __m256 A = _mm256_setzero_ps(), B = A;
                for (int i = 0; i < 8 * v.nv; i += 8) {
                    const __m256 R = _mm256_load_ps(v.re + i), I = _mm256_load_ps(v.im + i), C = _mm256_load_ps(v.c + i), S = _mm256_load_ps(v.s + i);
                    const __m256 J = _mm256_fmadd_ps(R, S, _mm256_mul_ps(I, C));
                    _mm256_store_ps(v.re + i, _mm256_fmsub_ps(R, C, _mm256_mul_ps(I, S)));
                    _mm256_store_ps(v.im + i, J);
                    A = _mm256_fmadd_ps(J, _mm256_load_ps(v.gl + i), A);
                    B = _mm256_fmadd_ps(J, _mm256_load_ps(v.gr + i), B);
                }
                float l = hsum(A), r = hsum(B);
                if (v.fade) {
                    const float u = float(v.fade) / float(fadeLen);
                    l *= u;
                    r *= u;
                    if (--v.fade == 0) { v.active = false; --count; }
                }
                outL += v.dry * l;
                outR += v.dry * r;
                drive += v.wet * 0.5f * (l + r);
            }
        if (drive != 0 || !sheet->quiet) sheet->run(drive, outL, outR);
    }
};

}  // namespace bz16
