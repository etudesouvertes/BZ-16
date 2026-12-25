// BZ-16: Body が Gong のときの音源部 (JUCE に依存しない)。丸い青銅の板 (cpp/src/GongVoice.h) を最大 4 枚、鍵盤ごとに大きさを変えて鳴らす。
// Engine の中にあるが、ほかの Body のボイス (2 倍のレート・モードの表) とは別に、ホストのレートで動く
// (88.2kHz 以上のホストでは 1/2・1/4 のレートで動かして補間する。板の音は 11kHz までなので、レートを上げても重くなるだけ)。
#pragma once
#include "../../cpp/src/GongVoice.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>

namespace bz16 {

// 板の半径 (m): C2 が直径 2m、1 オクターブで √2 分の 1。C1 より低い鍵は C1 と同じ大きさ (表が 11kHz まであるのは直径 2.8m まで)
inline double gongRadius(int note) { return std::exp2((36 - std::max(note, 24)) / 24.0); }

// マレットの種類 (kMallets の順)。力は sin(πx)^shape の形で、力積と長さで決める (接触の物理モデルではない)。
// impulse・time: Classic に対する倍率。timeExp: 強く叩くほど接触が短くなる度合い (強さの −timeExp 乗)。
// Classic は試聴で決めた叩き方 (直径 2m の最強で 45 N·s・7ms)。ほかは仮の値
struct GongMallet { double impulse, time, timeExp, shape; };
constexpr GongMallet kGongMallets[] = {
    {1.0, 1.0, 0.18, 2.0},    // Classic
    {1.0, 1.6, 0.30, 2.5},    // Felt
    {0.75, 0.6, 0.15, 2.0},   // Rubber
    {0.45, 0.25, 0.10, 1.5},  // Wood
    {0.25, 0.10, 0.10, 1.5},  // Metal
};
// 減衰 σ = a + c·f (kMaterials の順)。Brass が試聴で決めた青銅の板の値。ほかは仮の値で、板の重さと硬さは変えない (ほかの Body と同じ)
struct GongDamping { double a, c; };
constexpr GongDamping kGongDamping[] = {
    {0.22, 4.5e-4},  // Aluminium
    {0.12, 2.0e-4},  // Steel
    {0.15, 3.1e-4},  // Brass
    {0.25, 1.2e-4},  // Glass
    {2.5, 1.0e-2},   // Wood
    {0.4, 0.0628},   // Plastic (損失係数 0.02)
};

class GongSection {
public:
    static constexpr int kNotes = 4;      // 同時に鳴らせる枚数
    static constexpr int kPool = 8;       // 奪われて消えていく途中の板も含めた数
    static constexpr double kFadeSec = 0.005;

    bool load(const void* data, size_t bytes)
    {
        if (!table.load(data, bytes)) return false;
        pool = std::make_unique<std::array<Voice, kPool>>();
        return true;
    }
    bool ready() const { return pool != nullptr; }

    void prepare(double hostRate)
    {
        div = std::max(1, int(hostRate / 44100.0));
        sr = hostRate / div;
        fadeLen = std::max(1, int(kFadeSec * sr));
        // 28Hz より下を落とす (大きい板の数 Hz の揺れ。試聴の WAV と同じ)
        const double w = 2 * kPi * 28 / sr, al = std::sin(w) / std::sqrt(2.0), cw = std::cos(w), a0 = 1 + al;
        hp = {float((1 + cw) / 2 / a0), float(-2 * cw / a0), float((1 - al) / a0)};
        allSoundOff();
    }

    int sounding() const { return count; }    // 鳴っている枚数 (消えていく途中のものも)

    void allSoundOff()
    {
        if (pool)
            for (auto& v : *pool) v.active = false;
        count = 0;
        phase = 0;
        histL = histR = {};
    }

    // k: 変形量 (Bloom) を求める関数 (押し込み, 打鍵からの秒, LFO の位相) → 0〜1
    template <class P, class K>
    void noteOn(int note, float vel, const P& p, const K& kOf)
    {
        if (!pool || vel <= 0) return;
        Voice* v = nullptr;
        for (auto& x : *pool)
            if (x.active && !x.fade && x.note == note) { v = &x; break; }
        const bool fresh = v == nullptr;
        if (fresh) {
            int n = 0;
            Voice* oldest = nullptr;
            for (auto& x : *pool)
                if (x.active && !x.fade) { ++n; if (!oldest || x.seq < oldest->seq) oldest = &x; }
            if (n >= kNotes) oldest->fade = fadeLen;
            for (auto& x : *pool) {  // 空き。なければ、いちばん消えかけているもの
                if (!x.active) { v = &x; break; }
                if (x.fade && (!v || x.fade < v->fade)) v = &x;
            }
            if (!v->active) ++count;
            const double a = gongRadius(note);
            v->g.start(table, a, sr);
            v->note = note;
            v->radius = a;
            v->gain = float(kSizeGain * std::pow(a, kSizeSlope));
            v->fade = 0;
            v->z = {};
            v->hits = {};
            v->press = v->pressCur = 0;
            v->bend = p.pitchBend;
            v->quietBlocks = 0;
            v->level = 0;
            v->dampKey = {};
        }
        v->envTime = v->lfoPhase = 0;
        v->press = 0;
        v->released = v->sustained = false;
        v->mute = 0;
        v->seq = ++seq;
        if (fresh) {
            v->k = kOf(0.f, 0.f, 0.f);
            v->g.setBloom(v->k * v->k);
            v->active = true;
            updateDamping(*v, p, 0);
        }
        // 叩く力
        const int mt = std::clamp(p.mallet, 0, int(std::size(kGongMallets)) - 1);
        const auto& M = kGongMallets[mt];
        const double a = v->radius, x = std::min(1.0, double(vel));
        const double J = 45 * std::pow(a, 1.08) * x * M.impulse;
        const double t = 0.007 * std::pow(a, 0.75) * std::pow(x, -M.timeExp) * M.time * std::exp2(1 - 2 * double(p.hardness));
        Hit* h = &v->hits[0];
        for (auto& y : v->hits) if (y.len - y.pos < h->len - h->pos) h = &y;
        h->pos = 0;
        h->len = std::max(4, int(std::lround(t * sr)));
        h->shape = float(M.shape);
        double s = 0;  // 力積をそろえる (短い力は数サンプルしかないので、和で割る)
        for (int i = 0; i < h->len; ++i) s += force(*h, i);
        h->peak = float(J * sr / s);
    }

    void noteOff(int note, bool pedal)
    {
        each([&](Voice& v) {
            if (v.note != note) return;
            if (!pedal) release(v);
            else if (!v.released) v.sustained = true;
        });
    }
    void allNotesOff() { each([this](Voice& v) { release(v); }); }
    void pedalUp() { each([this](Voice& v) { if (v.sustained) release(v); }); }
    void setPolyPressure(int note, float x) { each([&](Voice& v) { if (v.note == note) v.press = x; }); }
    void clearPressure() { each([](Voice& v) { v.press = 0; }); }

    // ブロックごと (blockSec 秒ごと) に呼ぶ。muteSigma: 離鍵した音に足す減衰。kAlpha: 押し込みを追う速さ、vAlpha: 変形量・ピッチベンドを追う速さ
    template <class P, class K>
    void update(const P& p, float blockSec, float kAlpha, float vAlpha, float muteSigma, const K& kOf)
    {
        if (!count) return;
        for (auto& v : *pool) {
            if (!v.active) continue;
            const bool hitting = std::any_of(v.hits.begin(), v.hits.end(), [](const Hit& h) { return h.pos < h.len; });
            if (!hitting && v.level < 1e-5f) {
                if (++v.quietBlocks * blockSec > 0.2f) { v.active = false; --count; continue; }
            } else v.quietBlocks = 0;
            v.level = 0;
            v.envTime += blockSec;
            v.lfoPhase = std::fmod(v.lfoPhase + float(2 * kPi) * std::max(0.f, p.lfoRate) * blockSec, float(2 * kPi));
            if (v.pressCur != v.press) {
                v.pressCur += kAlpha * (v.press - v.pressCur);
                if (std::abs(v.press - v.pressCur) < 1e-4f) v.pressCur = v.press;
            }
            const float k = kOf(v.pressCur, v.envTime, v.lfoPhase);
            v.k += vAlpha * (k - v.k);
            if (std::abs(k - v.k) < 1e-4f) v.k = k;
            v.g.setBloom(v.k * v.k);  // 力は揺れの 3 乗なので、2 乗すると「叩く強さを k 倍にしたのと同じだけ」揺れが崩れる
            if (v.bend != p.pitchBend) {
                v.bend += vAlpha * (p.pitchBend - v.bend);
                if (std::abs(p.pitchBend - v.bend) < 1e-3f) v.bend = p.pitchBend;
            }
            if (v.released && muteSigma > 0) v.mute = std::min(1.f, v.mute + blockSec / 0.02f);
            updateDamping(v, p, v.mute * muteSigma);
        }
    }

    // ホストのレートで 1 サンプル足す。width: 右 = 左右の収音点を混ぜたもの
    void add(float& left, float& right, float width)
    {
        if (phase == 0) {
            float l = 0, r = 0;
            if (count) render(l, r);
            for (int i = 0; i < 3; ++i) { histL[size_t(i)] = histL[size_t(i) + 1]; histR[size_t(i)] = histR[size_t(i) + 1]; }
            histL[3] = l;
            histR[3] = r;
        }
        const float l = div == 1 ? histL[3] : interp(histL), r = div == 1 ? histR[3] : interp(histR);
        if (++phase >= div) phase = 0;
        left += l;
        right += (1.f - width) * l + width * r;
    }

    // 補間の残りも含めて無音か
    bool idle() const { return !count && phase == 0 && histL[3] == 0.f && histL[2] == 0.f && histL[1] == 0.f && histR[3] == 0.f && histR[2] == 0.f && histR[1] == 0.f; }

private:
    static constexpr double kPi = 3.141592653589793;
    // 出力の倍率 (加速度 m/s² → 1)。小さい板ほど大きく鳴るので半径に比例させ、C2〜C6 の音量をそろえる (gonglevel level。
    // Classic・強さ 0.7・Bloom 1・Volume 0dB で約 -30 LUFS)
    static constexpr double kSizeGain = 0.7e-5, kSizeSlope = 1.0;

    struct Hit { int pos = 0, len = 0; float peak = 0, shape = 2; };
    struct Voice {
        GongVoice g;
        bool active = false, released = false, sustained = false;
        int note = -1, fade = 0, quietBlocks = 0;  // fade: 奪われて消えるまでの残りのサンプル
        std::uint64_t seq = 0;
        double radius = 1;
        float gain = 1, level = 0, k = 0, press = 0, pressCur = 0, envTime = 0, lfoPhase = 0, bend = 0, mute = 0;
        std::array<Hit, 4> hits;       // 前の力が終わる前に叩いたときのため 4 つまで重ねる
        std::array<float, 4> dampKey;  // 今かけてある減衰と音程 (変わったときだけ計算し直す)
        std::array<float, 4> z;        // 28Hz のハイパスの状態 (左 2 つ、右 2 つ)
    };
    struct Hp { float b, a1, a2; };

    GongTable table;
    std::unique_ptr<std::array<Voice, kPool>> pool;
    int count = 0, div = 1, phase = 0, fadeLen = 1;
    double sr = 48000;
    std::uint64_t seq = 0;
    Hp hp {1, 0, 0};
    std::array<float, 4> histL {}, histR {};

    template <class F> void each(const F& f)
    {
        if (count)
            for (auto& v : *pool)
                if (v.active && !v.fade) f(v);
    }
    static void release(Voice& v) { v.released = true; v.sustained = false; }
    static double force(const Hit& h, int i) { return std::pow(std::sin(kPi * (i + 0.5) / h.len), double(h.shape)); }

    template <class P> static void updateDamping(Voice& v, const P& p, float extra)
    {
        const std::array<float, 4> key {float(p.material + 1), p.decay, extra, v.bend};
        if (key == v.dampKey) return;
        v.dampKey = key;
        const auto& d = kGongDamping[std::clamp(p.material, 0, int(std::size(kGongDamping)) - 1)];
        v.g.setDamping(d.a, d.c, 1.0 / double(p.decay), extra, std::exp2(double(v.bend) / 12.0));
    }

    float highpass(float x, float* z) const
    {
        const float y = hp.b * x + z[0];
        z[0] = -2 * hp.b * x - hp.a1 * y + z[1];
        z[1] = hp.b * x - hp.a2 * y;
        return y;
    }

    void render(float& l, float& r)
    {
        const float toAcc = float(sr * sr);
        for (auto& v : *pool) {
            if (!v.active) continue;
            float f = 0;
            for (auto& h : v.hits)
                if (h.pos < h.len) f += h.peak * float(force(h, h.pos++));
            float a, b;
            v.g.tick(f, a, b);
            float g = v.gain;
            a = highpass(a * toAcc * g, &v.z[0]);
            b = highpass(b * toAcc * g, &v.z[2]);
            v.level = std::max({v.level, std::abs(a), std::abs(b)});
            if (v.fade) {
                const float u = float(v.fade) / float(fadeLen);
                const float w = u * u * (3.f - 2.f * u);
                a *= w;
                b *= w;
                if (--v.fade == 0) { v.active = false; --count; }
            }
            l += a;
            r += b;
        }
    }

    // 3 次 (Catmull-Rom) の補間。1 つ前と 2 つ前のサンプルの間
    float interp(const std::array<float, 4>& h) const
    {
        const float t = float(phase) / float(div);
        return h[1] + 0.5f * t * (h[2] - h[0] + t * (2 * h[0] - 5 * h[1] + 4 * h[2] - h[3] + t * (3 * (h[1] - h[2]) + h[3] - h[0])));
    }
};

}  // namespace bz16
