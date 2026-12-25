// オルゴール (Body: Comb)。片端を固定した鋼の歯をピンで弾く (または叩く)。歯が支えを押す力を、全部の歯で共通の箱
// (共鳴の集まり) に通す。python/comb/render_comb.py と同じ計算をホストのレートで行う。Engine から使う。
//
// 歯は 8 モードの回転 (厳密解)。Morph は歯先のおもりで、低い歯ほど重い (いちばん低いモードはいつも鍵盤の音程)
#pragma once
#include "../../cpp/src/CombTable.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <immintrin.h>

namespace bz16 {

// 歯先のおもり (歯の重さに対する比)。k: Morph
inline float combTip(float k, int note) { return std::min(kCombTipMax, k * std::exp2(float(72 - note) / 12.f)); }
// おもりから、モード m の周波数の比と力 (表の補間)
inline void combMode(float tip, int m, float& ratio, float& force)
{
    const float x = std::sqrt(std::clamp(tip / kCombTipMax, 0.f, 1.f)) * float(kCombSteps - 1);
    const int i = std::min(int(x), kCombSteps - 2);
    const float t = x - float(i);
    ratio = kCombRatio[i][m] + t * (kCombRatio[i + 1][m] - kCombRatio[i][m]);
    force = kCombForce[i][m] + t * (kCombForce[i + 1][m] - kCombForce[i][m]);
}

class CombSection {
public:
    static constexpr int kTeeth = 64;  // 同時に鳴る歯 (ユニゾンの声も 1 本)
    static constexpr int kPool = 96;   // 奪われて消えていく歯の分も

    void prepare(double rate)
    {
        sr = rate;
        fadeLen = std::max(1, int(0.005 * rate));
        fadeStep = 1.f / std::max(1.f, float(0.01 * rate));
        // ピンの音: 2.5〜9kHz の短い雑音
        hp = Biquad::make(2500.0, sr, true);
        lp = Biquad::make(std::min(9000.0, 0.4 * sr), sr, false);
        clickDecay = float(std::exp(-1.0 / (0.0011 * sr)));
        allSoundOff();
    }

    int sounding() const { return count; }
    bool idle() const { return !count && !ringing && click == 0.f; }

    void allSoundOff()
    {
        for (auto& t : pool) t.active = false;
        count = 0;
        for (auto& b : box) b.clear();
        cur = 0;
        fresh = true;  // 次の音で箱を選ぶ (移り変わりなし)
        mixIn = 1;
        ringing = false;
        click = 0;
        hp.z1 = hp.z2 = lp.z1 = lp.z2 = 0;
    }

    template <class P, class K>
    void noteOn(int note, float vel, const P& p, const K& kOf)
    {
        if (vel <= 0) return;
        const int n = std::clamp(p.unison, 1, 8), bi = std::clamp(p.combBox, 0, kNumCombBoxes - 1);
        if (idle()) fresh = true;
        chooseBox(bi);
        // 同じ歯: ピンが触れて前の音が止まる
        for (auto& t : pool)
            if (t.active && !t.fade && t.note == note) t.touched = true;
        const float pin = std::clamp(p.pin, 0.f, 1.f);
        if (pin > 0) click += pin * (0.6f + 0.4f * std::abs(noise()));
        const float gap = n > 1 ? std::min(0.004f, 0.012f / float(n - 1)) : 0.f;  // 櫛どうしは少しずれて弾く
        for (int u = 0; u < n; ++u) {
            Tooth& t = take();
            t = Tooth {};
            t.active = true;
            t.note = note;
            t.seq = ++seq;
            t.uni = n > 1 ? 2.f * float(u) / float(n - 1) - 1.f : 0.f;
            t.gain = float(kGain) * std::min(vel, 1.f) / std::sqrt(float(n));
            t.delay = int((float(u) * gap + (pin > 0 ? 0.010f : 0.f)) * float(sr));  // 「チッ」の 10ms 後に放す
            t.k = kOf(0.f, 0.f, 0.f);
            t.bend = p.pitchBend;
            t.t60 = kCombBoxes[bi].t60;
            coefficients(t, p, 0);
            pan(t, p);
            pluck(t, p, kCombBoxes[bi].release);
        }
    }

    void noteOff(int note, bool pedal)
    {
        each([&](Tooth& t) {
            if (t.note != note) return;
            if (!pedal) release(t);
            else if (!t.released) t.sustained = true;
        });
    }
    void allNotesOff() { each([](Tooth& t) { release(t); }); }
    void pedalUp() { each([](Tooth& t) { if (t.sustained) release(t); }); }
    void setPolyPressure(int note, float x) { each([&](Tooth& t) { if (t.note == note) t.press = x; }); }
    void clearPressure() { each([](Tooth& t) { t.press = 0; }); }

    // blockSec 秒ごとに呼ぶ (引数は GongSection と同じ)
    template <class P, class K>
    void update(const P& p, float blockSec, float kAlpha, float vAlpha, float muteSigma, const K& kOf)
    {
        if (idle()) return;
        if (count) chooseBox(std::clamp(p.combBox, 0, kNumCombBoxes - 1));
        for (auto& t : pool) {
            if (!t.active) continue;
            __m256 e = _mm256_setzero_ps();
            const __m256 R = _mm256_load_ps(t.re), I = _mm256_load_ps(t.im);
            e = _mm256_fmadd_ps(R, R, _mm256_mul_ps(I, I));
            if (t.delay <= 0 && hsum(e) * t.gain * t.gain < 1e-14f) { t.active = false; --count; continue; }
            t.envTime += blockSec;
            t.lfoPhase = std::fmod(t.lfoPhase + 6.2831853f * std::max(0.f, p.lfoRate) * blockSec, 6.2831853f);
            t.pressCur += kAlpha * (t.press - t.pressCur);
            const float k = kOf(t.pressCur, t.envTime, t.lfoPhase);
            t.k += vAlpha * (k - t.k);
            if (std::abs(k - t.k) < 1e-4f) t.k = k;
            t.bend += vAlpha * (p.pitchBend - t.bend);
            if (std::abs(p.pitchBend - t.bend) < 1e-3f) t.bend = p.pitchBend;
            if (t.released && muteSigma > 0) t.mute = std::min(1.f, t.mute + blockSec / 0.02f);
            coefficients(t, p, t.mute * muteSigma + (t.touched ? 250.f : 0.f));
            pan(t, p);
        }
        ringing = false;
        for (auto& b : box) {
            b.quiet = b.level() < 1e-12f;
            ringing = ringing || !b.quiet;
        }
        if (click < 1e-6f) click = 0;
    }

    // 1 サンプル足す。width: 左右の差の大きさ
    void add(float& left, float& right, float width)
    {
        float l = 0, r = 0;
        if (count)
            for (auto& t : pool) {
                if (!t.active) continue;
                if (t.delay > 0) { --t.delay; continue; }
                const __m256 R = _mm256_load_ps(t.re), I = _mm256_load_ps(t.im), C = _mm256_load_ps(t.c), S = _mm256_load_ps(t.s);
                float y = hsum(R) * t.gain;
                _mm256_store_ps(t.re, _mm256_fmsub_ps(R, C, _mm256_mul_ps(I, S)));
                _mm256_store_ps(t.im, _mm256_fmadd_ps(R, S, _mm256_mul_ps(I, C)));
                if (t.ramp < 1) { y *= t.ramp; t.ramp += t.rampStep; }
                if (t.fade) {
                    y *= float(t.fade) / float(fadeLen);
                    if (--t.fade == 0) { t.active = false; --count; }
                }
                l += y * t.panL;
                r += y * t.panR;
            }
        float mid = 0.5f * (l + r);
        const float side = 0.35f * (l - r);
        if (click > 0) {
            mid += lp.tick(hp.tick(noise() * click)) * float(kGain * kClick);
            click *= clickDecay;
        }
        // 箱を替えたら、入力を 10ms で新しい箱へ移す (前の箱は自分の響きで消える)
        float bl = 0, br = 0;
        if (mixIn < 1) {
            mixIn = std::min(1.f, mixIn + fadeStep);
            box[size_t(1 - cur)].tick(mid * (1 - mixIn), bl, br);
        } else if (!box[size_t(1 - cur)].quiet)
            box[size_t(1 - cur)].tick(0, bl, br);
        box[size_t(cur)].tick(mid * mixIn, bl, br);
        const float m = 0.5f * (bl + br), s = width * (0.5f * (bl - br) + side);
        left += m + s;
        right += m - s;
    }

private:
    // 出力の倍率 (presetcheck の BZ_LOUD で、ほかの Body と近い音量に合わせた)、ピンの音の大きさ
    static constexpr double kGain = 0.1, kClick = 1.6;

    struct alignas(32) Tooth {
        float re[8] {}, im[8] {}, c[8] {}, s[8] {};
        bool active = false, touched = false, released = false, sustained = false;
        int note = 0, delay = 0, fade = 0;
        std::uint64_t seq = 0;
        float gain = 0, uni = 0, panL = 1, panR = 1, ramp = 1, rampStep = 1, t60 = 2;
        float k = 0, bend = 0, press = 0, pressCur = 0, envTime = 0, lfoPhase = 0, mute = 0;
        std::array<float, 6> key {-1, 0, 0, 0, 0, 0};
    };

    struct Biquad {
        float b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        static Biquad make(double f, double sr, bool high)
        {
            const double w = 6.283185307179586 * f / sr, c = std::cos(w), al = std::sin(w) * 0.7071067811865476, a0 = 1 + al;
            const double b = (high ? 1 + c : 1 - c) / 2 / a0;
            Biquad q;
            q.b0 = q.b2 = float(b);
            q.b1 = float(high ? -2 * b : 2 * b);
            q.a1 = float(-2 * c / a0);
            q.a2 = float((1 - al) / a0);
            return q;
        }
        float tick(float x)
        {
            const float y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };

    // 箱: 共鳴 (減衰する回転) の集まり。1 つの入力から左右へ
    struct alignas(32) Bank {
        static constexpr int kMax = 112;
        float re[kMax] {}, im[kMax] {}, c[kMax] {}, s[kMax] {}, l[kMax] {}, r[kMax] {};
        int nv = 0, index = -1;
        float direct = 1;
        bool quiet = true;
        void clear() { std::fill(re, re + kMax, 0.f); std::fill(im, im + kMax, 0.f); quiet = true; }
        void set(int bi, double sr)
        {
            const auto& b = kCombBoxes[bi];
            index = bi;
            clear();
            direct = b.direct * b.gain;
            nv = (b.count + 7) / 8;
            static_assert(kMax % 8 == 0);
            for (int i = 0; i < 8 * nv; ++i) {
                const bool on = i < b.count && b.res[i].f < 0.45 * sr;
                const double w = on ? 6.283185307179586 * double(b.res[i].f) / sr : 0, e = on ? std::exp(-double(b.res[i].sigma) / sr) : 0;
                c[i] = float(e * std::cos(w));
                s[i] = float(e * std::sin(w));
                l[i] = on ? float(double(b.res[i].l * b.gain) / sr) : 0;
                r[i] = on ? float(double(b.res[i].r * b.gain) / sr) : 0;
            }
        }
        float level() const
        {
            __m256 e = _mm256_setzero_ps();
            for (int b = 0; b < nv; ++b) {
                const __m256 R = _mm256_load_ps(re + 8 * b), I = _mm256_load_ps(im + 8 * b);
                e = _mm256_fmadd_ps(R, R, _mm256_fmadd_ps(I, I, e));
            }
            return hsum(e);
        }
        void tick(float x, float& outL, float& outR)
        {
            __m256 L = _mm256_setzero_ps(), Q = L;
            const __m256 X = _mm256_set1_ps(x);
            for (int b = 0; b < nv; ++b) {
                const int i = 8 * b;
                const __m256 R = _mm256_add_ps(_mm256_load_ps(re + i), X), I = _mm256_load_ps(im + i), C = _mm256_load_ps(c + i), S = _mm256_load_ps(s + i);
                L = _mm256_fmadd_ps(I, _mm256_load_ps(l + i), L);
                Q = _mm256_fmadd_ps(I, _mm256_load_ps(r + i), Q);
                _mm256_store_ps(re + i, _mm256_fmsub_ps(R, C, _mm256_mul_ps(I, S)));
                _mm256_store_ps(im + i, _mm256_fmadd_ps(R, S, _mm256_mul_ps(I, C)));
            }
            outL += hsum(L) + direct * x;
            outR += hsum(Q) + direct * x;
            if (x != 0) quiet = false;
        }
    };

    std::array<Tooth, kPool> pool {};
    std::array<Bank, 2> box {};
    Biquad hp, lp;
    double sr = 48000;
    int count = 0, cur = 0, fadeLen = 1;
    float mixIn = 1, fadeStep = 1, click = 0, clickDecay = 0;
    bool ringing = false, fresh = true;
    std::uint64_t seq = 0;
    std::uint32_t rnd = 1;

    static float hsum(__m256 x)
    {
        const __m128 a = _mm_add_ps(_mm256_castps256_ps128(x), _mm256_extractf128_ps(x, 1));
        const __m128 b = _mm_add_ps(a, _mm_movehl_ps(a, a));
        return _mm_cvtss_f32(_mm_add_ss(b, _mm_shuffle_ps(b, b, 1)));
    }
    float noise() { rnd = rnd * 1664525u + 1013904223u; return float(std::int32_t(rnd)) / 2147483648.f; }
    template <class F> void each(const F& f)
    {
        if (count)
            for (auto& t : pool)
                if (t.active && !t.fade) f(t);
    }
    static void release(Tooth& t) { t.released = true; t.sustained = false; }

    void chooseBox(int bi)
    {
        if (box[size_t(cur)].index == bi && !fresh) return;
        if (fresh) {
            fresh = false;
            box[size_t(cur)].set(bi, sr);
            box[size_t(1 - cur)].clear();
            mixIn = 1;
            return;
        }
        if (mixIn < 1 || !box[size_t(1 - cur)].quiet) return;  // 前の箱が鳴り終わるまで待つ (次の update で見直す)
        cur = 1 - cur;
        box[size_t(cur)].set(bi, sr);
        mixIn = 0;
    }

    Tooth& take()
    {
        int alive = 0;
        Tooth *oldest = nullptr, *spare = nullptr, *ending = nullptr;
        for (auto& t : pool) {
            if (!t.active) { if (!spare) spare = &t; continue; }
            if (t.fade) { if (!ending || t.fade < ending->fade) ending = &t; continue; }
            ++alive;
            // 止めかけの歯 (同じ歯を弾き直した) を先に、次に古い順
            if (!oldest || t.touched > oldest->touched || (t.touched == oldest->touched && t.seq < oldest->seq)) oldest = &t;
        }
        if (alive >= kTeeth) { oldest->fade = fadeLen; if (!ending) ending = oldest; }
        if (spare) { ++count; return *spare; }
        return *ending;
    }

    template <class P> void coefficients(Tooth& t, const P& p, float extra) const
    {
        const std::array<float, 6> key {t.k, t.bend, t.uni * p.uniDetune, p.decay, extra, float(p.material)};
        if (key == t.key) return;
        t.key = key;
        // 材質 (kMaterials の順: Aluminium・Steel・Brass・Glass・Wood・Plastic): 音程によらない分と、高いほど早く消える分。鋼が基準
        static constexpr float kDamp[][2] = {{1.2f, 1.2f}, {1.f, 1.f}, {1.1f, 2.2f}, {1.4f, 0.7f}, {7.f, 14.f}, {12.f, 12.f}};
        const auto& d = kDamp[std::clamp(p.material, 0, 5)];
        const double f0 = 440.0 * std::exp2((double(t.note) - 69.0 + double(t.bend) + double(key[2]) / 100.0) / 12.0);
        const float tip = combTip(t.k, t.note);
        for (int m = 0; m < kCombModes; ++m) {
            float ratio, force;
            combMode(tip, m, ratio, force);
            const double f = f0 * double(ratio);
            if (f > 0.45 * sr) { t.c[m] = t.s[m] = 0; continue; }
            const double s = 6.91 / double(t.t60 * p.decay) * (0.6 * std::sqrt(f0 / 523.0) * double(d[0]) + 0.4 * f / 523.0 * double(d[1])) + double(extra);
            const double e = std::exp(-s / sr), w = 6.283185307179586 * f / sr;
            t.c[m] = float(e * std::cos(w));
            t.s[m] = float(e * std::sin(w));
        }
    }

    template <class P> static void pan(Tooth& t, const P& p)
    {
        const float x = std::clamp(0.5f + 0.5f * t.uni * p.uniSpread + float(t.note - 72) / 200.f, 0.f, 1.f);
        t.panL = std::sqrt(1 - x);
        t.panR = std::sqrt(x);
    }

    // 弾く (Classic): 先のたわみから始まる。叩く (ほかのマレット): 接触時間 T の力。いちばん低いモードの大きさは同じにそろえる
    template <class P> void pluck(Tooth& t, const P& p, float rel) const
    {
        static constexpr float kContact[] = {0, 1.6e-3f, 0.8e-3f, 0.4e-3f, 0.2e-3f};  // C5 での値 (秒)
        const int mallet = std::clamp(p.mallet, 0, 4);
        const float f0 = 440.f * std::exp2(float(t.note - 69) / 12.f), hard = std::exp2(1.f - 2.f * p.hardness), tip = combTip(t.k, t.note);
        const float T = mallet ? kContact[mallet] * hard * std::sqrt(523.f / f0) : rel * hard;
        auto spectrum = [&](float x) {
            constexpr float pi = 3.14159265f;
            if (mallet) return std::abs(x - 0.5f) < 1e-3f ? pi / 4 : std::abs(std::cos(pi * x) / (1 - 4 * x * x));
            return x < 1e-4f ? 1.f : std::abs(x - 1.f) < 1e-3f ? 0.5f : std::abs(std::sin(pi * x) / (pi * x) / (1 - x * x));
        };
        const float base = mallet ? 1.f / std::max(0.05f, spectrum(f0 * T)) : 1.f;
        for (int m = 0; m < kCombModes; ++m) {
            float ratio, force;
            combMode(tip, m, ratio, force);
            const float f = f0 * ratio;
            if (f > 18000.f || t.c[m] == 0) continue;
            const float a = force * spectrum(f * T) * base;
            if (mallet) t.im[m] = -a * ratio; else t.re[m] = a;
        }
        t.ramp = mallet ? 1.f : 0.f;
        t.rampStep = 1.f / std::max(1.f, float(std::max(rel * hard, 0.05e-3f) * sr));
    }
};

}  // namespace bz16
