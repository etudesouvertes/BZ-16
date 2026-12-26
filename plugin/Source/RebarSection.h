// BZ-16: Body が Rebar のときの音源部 (JUCE に依存しない)。地面に置いた鉄筋の束 (cpp/src/BundleVoice.h) をハンマーで叩く。
// 重いので同時に鳴らすのは 1 束だけ。同じ鍵は同じ束を叩き直し、違う鍵・本数なら前の束を 5ms で消して切り替える。
// GongSection と同じく、ホストのレート (88.2kHz 以上では 1/2・1/4) で動かす。
#pragma once
#include "../../cpp/src/RebarTable.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>

namespace bz16 {

// ハンマー (kMallets の順)。重さ (kg)・硬さ (ヘルツ接触の K)・速さの倍率。Classic が試聴で決めた鋼のハンマー、ほかは仮の値
struct RebarHammer { float mass, stiffness, speed; };
constexpr RebarHammer kRebarHammers[] = {
    {1.5f, 2e9f, 1.f},    // Classic
    {1.5f, 6e6f, 1.f},    // Felt
    {1.5f, 4e7f, 1.f},    // Rubber
    {1.0f, 4e8f, 1.f},    // Wood
    {0.5f, 4e9f, 1.f},    // Metal
};
// 減衰 σ = a + π η f + b f² (kMaterials の順)。Steel が試聴で決めた値。ほかは仮の値で、重さと硬さは鋼のまま (ほかの Body と同じ)
struct RebarDamping { double a, eta, b; };
constexpr RebarDamping kRebarDamping[] = {
    {0.6, 5e-4, 1.6e-7},   // Aluminium
    {0.5, 3e-4, 1.2e-7},   // Steel
    {0.6, 8e-4, 2.0e-7},   // Brass
    {0.6, 1.0e-3, 8e-8},   // Glass
    {4.0, 1.2e-2, 0},      // Wood
    {2.0, 2.0e-2, 0},      // Plastic
};

class RebarSection {
public:
    static constexpr double kFadeSec = 0.005;
    static constexpr int kPool = 3;                    // 鳴っている 1 束と、消えていく途中の束

    bool load(const void* bundle, size_t n1, const void* rest, size_t n2)
    {
        pool.reset();
        if (!table.loadBundle(bundle, n1) || !table.loadRest(rest, n2)) return false;
        table.make(kNumRebarShapes - 1, table.lo, 0, work);  // いちばん大きい束で場所を取っておく
        pool = std::make_unique<std::array<Voice, kPool>>();
        return true;
    }
    bool ready() const { return pool != nullptr; }

    void prepare(double hostRate)
    {
        div = std::max(1, int(hostRate / 44100.0));
        sr = hostRate / div;
        fadeLen = std::max(1, int(kFadeSec * sr));
        // 35Hz の 3 次のハイパス (試聴の WAV と同じ)。1 次と、Q = 1 の 2 次
        const double t = std::tan(kPi * 35 / sr);
        hp1 = {float(1 / (1 + t)), float((t - 1) / (t + 1))};
        const double a0 = 1 + t + t * t;
        hp2 = {float(1 / a0), float(2 * (t * t - 1) / a0), float((1 - t + t * t) / a0)};
        // 地面・角材の鳴り (高さ・Q は仮の値)
        const double fr[4] = {58, 97, 165, 270}, q[4] = {3, 4, 5, 5}, g[4] = {1.0, 0.8, 0.5, 0.3};
        for (size_t i = 0; i < 4; ++i) {
            const double w = 2 * kPi * fr[i] / sr, a = std::sin(w) / (2 * q[i]);
            thump[i] = {float(g[i] * a / (1 + a)), float(-2 * std::cos(w) / (1 + a)), float((1 - a) / (1 + a))};
        }
        // 1/2・1/4 のレートで動かすときの補間 (窓付き sinc)
        for (int p = 0; p < div; ++p) {
            double s = 0;
            for (int i = 0; i < kTaps; ++i) {
                const double x = i - kTaps / 2 + 1 - double(p) / div, u = x / (kTaps / 2);
                const double h = (std::abs(x) < 1e-9 ? 1.0 : std::sin(kPi * x) / (kPi * x)) * (std::abs(u) < 1 ? 0.42 + 0.5 * std::cos(kPi * u) + 0.08 * std::cos(2 * kPi * u) : 0.0);
                fir[size_t(p)][size_t(i)] = float(h);
                s += h;
            }
            for (float& h : fir[size_t(p)]) h = float(h / s);
        }
        if (pool)
            for (auto& v : *pool) v.note = -1;         // 係数がレートごとなので、次に叩くとき作り直す
        allSoundOff();
    }

    int sounding() const { return count; }

    void allSoundOff()
    {
        if (pool)
            for (auto& v : *pool) { v.active = false; v.fade = 0; v.note = -1; }
        count = 0;
        phase = 0;
        for (auto& h : hist) h.fill(0);
        quiet = kTaps;
    }

    template <class P, class K>
    void noteOn(int rawNote, float vel, const P& p, const K& kOf)
    {
        if (!pool || vel <= 0) return;
        const int note = table.clampNote(rawNote), shape = std::clamp(p.rebarShape, 0, kNumRebarShapes - 1);
        Voice* v = nullptr;
        for (auto& x : *pool)
            if (x.note == note && x.shape == shape && !x.fade) { v = &x; break; }
        for (auto& x : *pool)
            if (&x != v && !x.fade) {
                if (!x.active) x.note = -1;
                else if (x.age == 0) { x.active = false; x.note = -1; --count; }  // まだ 1 サンプルも鳴っていない (和音で押した) 束
                else x.fade = fadeLen;
            }
        const bool fresh = v == nullptr;
        if (fresh) {
            for (auto& x : *pool) {
                if (!x.active) { v = &x; break; }
                if (!v || x.fade < v->fade) v = &x;
            }
            if (v->active) { v->active = false; --count; }
            v->k = kOf(0.f, 0.f, 0.f);
            // いちばん近い段の落ち着いた形から始めて、残りの差はゆっくり詰める (急に締めると、弱い音ではその音の方が大きい)
            const int level = std::clamp(int(std::lround(v->k * (kRebarLevels - 1))), 0, kRebarLevels - 1);
            v->offset = float(level) / float(kRebarLevels - 1) - v->k;
            table.make(shape, note, level, work);
            v->b.start(work, sr);
            setRebarTightness(v->b, v->k + v->offset);
            v->note = note;
            v->shape = shape;
            v->gain = float(kGain * std::pow(table.length(note) / 3.0, kLengthSlope) * std::pow(19.0 / work.R, kRodsSlope));
            v->press = v->pressCur = 0;
            v->bend = p.pitchBend;
            v->dampKey = {};
            v->fade = 0;
            v->sinceDamp = 1 << 20;
            v->b.quietOutput(v->y0[0], v->y0[1]);
            v->ground0 = -1;
            v->z = {};
        }
        if (!v->active) { v->active = true; v->age = 0; ++count; v->quietBlocks = 0; }
        v->rawNote = rawNote;
        v->envTime = v->lfoPhase = 0;
        v->press = 0;
        v->released = v->sustained = false;
        v->mute = 0;
        v->shake = 1;
        updateDamping(*v, p, 0, true);
        v->b.setMute(0);
        const int mt = std::clamp(p.mallet, 0, int(std::size(kRebarHammers)) - 1);
        const auto& h = kRebarHammers[mt];
        // Hardness: 接触時間が 2 倍 (0) 〜 1/2 倍 (1)。接触時間は K の −0.4 乗
        v->b.setHammer(h.mass, std::min(1.2e10f, h.stiffness * std::exp2((2 * p.hardness - 1) * 2.5f)));
        v->b.hit(kSpeed * std::min(1.f, vel) * h.speed);
    }

    void noteOff(int note, bool pedal)
    {
        each([&](Voice& v) {
            if (v.rawNote != note) return;
            if (!pedal) release(v);
            else if (!v.released) v.sustained = true;
        });
    }
    void allNotesOff() { each([](Voice& v) { release(v); }); }
    void pedalUp() { each([](Voice& v) { if (v.sustained) release(v); }); }
    void setPolyPressure(int note, float x) { each([&](Voice& v) { if (v.rawNote == note) v.press = x; }); }
    void clearPressure() { each([](Voice& v) { v.press = 0; }); }

    // blockSec 秒ごとに呼ぶ (引数は GongSection と同じ)
    template <class P, class K>
    void update(const P& p, float blockSec, float kAlpha, float vAlpha, float muteSigma, const K& kOf)
    {
        if (!count) return;
        for (auto& v : *pool) {
            if (!v.active) continue;
            // 束が止まり、出口のフィルターの残りも消えたら終わり (束の形は次に叩くときのために残す)
            if (!v.b.awake && v.level < 1e-5f) {
                if (++v.quietBlocks * blockSec > 0.05f) { v.active = false; --count; if (v.fade) { v.fade = 0; v.note = -1; } continue; }
            } else v.quietBlocks = 0;
            v.level = 0;
            v.envTime += blockSec;
            v.lfoPhase = std::fmod(v.lfoPhase + float(2 * kPi) * std::max(0.f, p.lfoRate) * blockSec, float(2 * kPi));
            if (v.pressCur != v.press) {
                v.pressCur += kAlpha * (v.press - v.pressCur);
                if (std::abs(v.press - v.pressCur) < 1e-4f) v.pressCur = v.press;
            }
            if (v.b.awake) {
                // LFO は束を揺すり続けることになるので、鍵 (ペダル) を離したら止める。でないと音が終わらない
                v.shake = v.released ? std::max(0.f, v.shake - blockSec / 0.3f) : 1.f;
                float k = kOf(v.pressCur, v.envTime, 0.f);
                if (v.shake > 0) k += v.shake * (kOf(v.pressCur, v.envTime, v.lfoPhase) - k);
                if (k != v.k || v.offset != 0) {
                    v.offset *= 1 - blockSec / 0.4f;
                    if (std::abs(v.offset) < 1e-4f) v.offset = 0;
                    v.k += kAlpha * (k - v.k);
                    if (std::abs(k - v.k) < 1e-4f) v.k = k;
                    setRebarTightness(v.b, std::clamp(v.k + v.offset, 0.f, 1.f));
                }
            }
            if (v.bend != p.pitchBend) {
                v.bend += vAlpha * (p.pitchBend - v.bend);
                if (std::abs(p.pitchBend - v.bend) < 1e-3f) v.bend = p.pitchBend;
            }
            if (v.released && muteSigma > 0) v.mute = std::min(1.f, v.mute + blockSec / 0.02f);
            v.b.setMute(double(v.mute) * muteSigma);
            v.sinceDamp += std::max(1, int(blockSec * sr));
            updateDamping(v, p, int(kDampEvery * sr), false);
        }
    }

    void add(float& left, float& right, float width)
    {
        if (phase == 0) {
            float l = 0, r = 0;
            if (count) render(l, r);
            at = (at + 1) % kTaps;
            const float x[2] = {l, r};
            for (size_t c = 0; c < 2; ++c) hist[c][size_t(at)] = hist[c][size_t(at + kTaps)] = x[c];
            quiet = l == 0.f && r == 0.f ? std::min(quiet + 1, kTaps) : 0;
        }
        float l, r;
        if (div == 1) { l = hist[0][size_t(at)]; r = hist[1][size_t(at)]; }
        else { l = interp(hist[0]); r = interp(hist[1]); }
        if (++phase >= div) phase = 0;
        left += l;
        right += (1.f - width) * l + width * r;
    }

    bool idle() const { return !count && phase == 0 && quiet >= kTaps; }

private:
    static constexpr double kPi = 3.141592653589793;
    static constexpr int kTaps = 32;
    static constexpr float kSpeed = 5.f;               // 強さ 1 のハンマーの速さ (m/s)
    static constexpr double kDampEvery = 0.005;        // 減衰・音程の係数を作り直す間隔 (秒。1 回が重いので)
    // 出力の倍率。gonglevel rebar で合わせる
    static constexpr double kGain = 1.5, kLengthSlope = 0.0, kRodsSlope = 0.0;
    static constexpr double kThump = 5.1e-5;           // 地面の鳴り: 強く叩いたとき、ピークが鉄筋の音の約 0.6 倍 (試聴の WAV と同じ)

    struct Voice {
        BundleVoice b;
        bool active = false, released = false, sustained = false;
        int note = -1, rawNote = -1, shape = -1, fade = 0, quietBlocks = 0, sinceDamp = 0;
        std::int64_t age = 0;
        float gain = 1, level = 0, k = 0, press = 0, pressCur = 0, envTime = 0, lfoPhase = 0, bend = 0, mute = 0, ground0 = 0, shake = 1, offset = 0;
        std::array<float, 2> y0 {};
        std::array<float, 3> dampKey {};
        std::array<float, 24> z {};                    // ハイパス 3 組 × 4、地面の鳴り 4 つ × 2 (残りは空き)
    };
    struct Hp1 { float b, a; };
    struct Hp2 { float b, a1, a2; };
    struct Res { float b, a1, a2; };

    RebarTable table;
    BundleTable work;
    std::unique_ptr<std::array<Voice, kPool>> pool;
    int count = 0, div = 1, phase = 0, fadeLen = 1, at = 0, quiet = kTaps;
    double sr = 48000;
    Hp1 hp1 {1, 0};
    Hp2 hp2 {1, 0, 0};
    std::array<Res, 4> thump {};
    std::array<std::array<float, kTaps>, 8> fir {};
    std::array<std::array<float, 2 * kTaps>, 2> hist {};

    template <class F> void each(const F& f)
    {
        if (count)
            for (auto& v : *pool)
                if (v.active && !v.fade) f(v);
    }
    static void release(Voice& v) { v.released = true; v.sustained = false; }

    template <class P> static void updateDamping(Voice& v, const P& p, int every, bool now)
    {
        const std::array<float, 3> key {float(p.material + 1), p.decay, v.bend};
        if (key == v.dampKey || (!now && v.sinceDamp < every)) return;
        v.dampKey = key;
        v.sinceDamp = 0;
        const auto& d = kRebarDamping[std::clamp(p.material, 0, int(std::size(kRebarDamping)) - 1)];
        v.b.setDamping(d.a, d.eta, d.b, 1.0 / double(p.decay), std::exp2(double(v.bend) / 12.0));
    }

    float highpass(float x, float* z) const
    {
        const float u = hp1.b * (x - z[0]) - hp1.a * z[1];
        z[0] = x; z[1] = u;
        const float y = hp2.b * u + z[2];
        z[2] = -2 * hp2.b * u - hp2.a1 * y + z[3];
        z[3] = hp2.b * u - hp2.a2 * y;
        return y;
    }

    void render(float& l, float& r)
    {
        for (auto& v : *pool) {
            if (!v.active) continue;
            float a, b;
            v.b.tick(a, b);
            if (v.ground0 < 0) v.ground0 = v.b.ground;
            a = highpass(a - v.y0[0], &v.z[0]);
            b = highpass(b - v.y0[1], &v.z[4]);
            // 地面の鳴り: 角材を押す力を低い共鳴に通す
            float t = 0;
            const float f = float(kThump) * (v.b.ground - v.ground0);
            for (size_t i = 0; i < 4; ++i) {
                float* z = &v.z[12 + 2 * i];
                const auto& h = thump[i];
                const float y = h.b * f + z[0];
                z[0] = z[1] - h.a1 * y;
                z[1] = -h.b * f - h.a2 * y;
                t += y;
            }
            t = highpass(t, &v.z[8]);
            a = v.gain * (a + t);
            b = v.gain * (b + t);
            v.level = std::max({v.level, std::abs(a), std::abs(b)});
            ++v.age;
            if (v.fade) {
                const float u = float(v.fade) / float(fadeLen), w = u * u * (3.f - 2.f * u);
                a *= w;
                b *= w;
                if (--v.fade == 0) { v.active = false; v.note = -1; --count; }
            }
            l += a;
            r += b;
        }
    }

    float interp(const std::array<float, 2 * kTaps>& h) const
    {
        // 新しい順に at+kTaps … at+1。fir[phase] の中心は kTaps/2 個前のサンプルと、その次の間
        const auto& f = fir[size_t(phase)];
        float s = 0;
        for (int i = 0; i < kTaps; ++i) s += f[size_t(i)] * h[size_t(at + 1 + i)];
        return s;
    }
};

}  // namespace bz16
