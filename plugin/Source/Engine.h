// BZ-16 の音源部 (JUCE に依存しない)。16 ボイス、内部はホストの2倍のレート。
// ステップ2: マレットで叩く音と、発音中の変形。弓は ModalVoice に入っているがまだ使わない。
#pragma once
#include "../../cpp/src/ModalVoice.h"
#include "../../cpp/src/ShapeTable.h"
#include "Decimator.h"
#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace bz16 {

enum class Surface { Dome = 0, Saddle, Gutter, Free };
inline const char* surfaceKey(int s)
{
    static const char* keys[] = {"dome", "saddle", "gutter", "free"};
    return keys[s];
}

// 板の上の位置 (m)。Python の実験と同じ
struct Positions {
    static constexpr double bowX = 0.112, bowY = 0.03;
    static constexpr double pickupX = -0.05, pickupY = -0.045;
    static constexpr double strikeX = 0.06, strikeY = 0.035;
};

class Engine {
public:
    static constexpr int kVoices = 16;
    static constexpr int kShapeBlock = 32;     // 形状パラメータの更新間隔 (内部サンプル)
    static constexpr float kOutputGain = 40.f;  // 硬いマレット・最強・1音でピークが約 -12dBFS になる倍率 (仮)

    struct Params {
        int surface = 0;          // 発音時に決まる
        float shape = 0.f;        // 変形量 k (0=平板, 1=曲面)
        float hardness = 0.5f;    // 0=柔らかい (接触 4ms) 〜 1=硬い (接触 0.3ms)
        float decay = 1.f;        // 余韻の長さの倍率 (σ を割る)
    };

    // テーブルを読み込んだ後に1回呼ぶ。位置は固定なので、全段のモード値を軸ごとに前計算する
    void init(const ShapeTable& table)
    {
        tab = &table;
        nm = table.nModes;
        nSteps = table.nSteps;
        for (int s = 0; s < 4; ++s) {
            auto& c = cache[s];
            const size_t SM = size_t(nSteps) * nm;
            c.f.resize(SM); c.pb.resize(SM); c.pp.resize(SM); c.ps.resize(SM);
            const std::string ax = surfaceKey(s);
            table.stepFreqs(ax, c.f.data());
            table.stepValues(ax, Positions::bowX, Positions::bowY, c.pb.data());
            table.stepValues(ax, Positions::pickupX, Positions::pickupY, c.pp.data());
            table.stepValues(ax, Positions::strikeX, Positions::strikeY, c.ps.data());
        }
    }

    void prepare(double hostRate)
    {
        sr = 2.0 * hostRate;
        for (auto& v : voices) {
            v.mv.prepare(nm, sr);
            v.active = false;
        }
        dec.prepare();
        kCur = params.shape;
        blockPos = 0;
        const double blockSec = kShapeBlock / sr;
        kAlpha = float(1.0 - std::exp(-blockSec / 0.03));  // 変形量のなめらかさ (時定数 30ms)
    }

    void setParams(const Params& p) { params = p; }

    void noteOn(int note, float velocity)
    {
        Voice* v = nullptr;
        for (auto& x : voices)
            if (x.active && x.note == note) { v = &x; break; }  // 同じ鍵は同じ板をもう一度叩く
        if (!v)
            for (auto& x : voices)
                if (!x.active) { v = &x; break; }
        if (!v) {  // 空きがなければいちばん古いボイスを使う
            v = &voices[0];
            for (auto& x : voices)
                if (x.age > v->age) v = &x;
            v->active = false;  // 下で新しい音として初期化する
        }
        if (!v->active) {
            v->mv.reset();
            v->surface = params.surface;
            v->ratio = std::pow(2.0, (note - 60) / 12.0);
            v->quiet = 0;
            updateShape(*v);
        }
        v->active = true;
        v->note = note;
        v->age = 0;
        // マレット: 接触時間 tau のハン窓の力。力積は硬さによらず一定 (接触 1.2ms・ピーク 1 と同じ)
        const double tau = 0.004 * std::pow(0.3 / 4.0, double(params.hardness));
        v->pulseLen = std::max(2, int(tau * sr));
        v->pulsePos = 0;
        v->pulsePeak = float(velocity * 0.0012 / tau);
    }

    void noteOff(int /*note*/) {}  // 叩いた板は離鍵後も鳴り続ける (ダンパーは後で検討)

    // ホストのレートで n サンプル (モノラル) を書き込む
    void render(float* out, int n)
    {
        for (int i = 0; i < n; ++i) {
            float s[2];
            for (int j = 0; j < 2; ++j) {
                if (blockPos == 0) startBlock();
                float y = 0;
                for (auto& v : voices) {
                    if (!v.active) continue;
                    float fm = 0;
                    if (v.pulsePos < v.pulseLen) {
                        fm = v.pulsePeak * 0.5f * (1.f - std::cos(2.f * 3.14159265f * v.pulsePos / v.pulseLen));
                        ++v.pulsePos;
                    }
                    const float yv = v.mv.tick(0.f, 0.f, fm);
                    v.level = std::max(v.level, std::abs(yv));
                    y += yv;
                }
                s[j] = y * kOutputGain;
                blockPos = (blockPos + 1) % kShapeBlock;
            }
            out[i] = dec.process(s[0], s[1]);
        }
    }

    int activeVoices() const
    {
        int c = 0;
        for (auto& v : voices) c += v.active;
        return c;
    }

private:
    struct Voice {
        ModalVoice<float> mv;
        bool active = false;
        int note = -1, surface = 0, age = 0, quiet = 0;
        double ratio = 1;
        int pulseLen = 0, pulsePos = 0;
        float pulsePeak = 0, level = 0;
    };
    struct AxisCache { std::vector<float> f, pb, pp, ps; };

    const ShapeTable* tab = nullptr;
    int nm = 0, nSteps = 0;
    double sr = 88200;
    Params params;
    std::array<Voice, kVoices> voices;
    std::array<AxisCache, 4> cache;
    Decimator2 dec;
    float kCur = 0, kAlpha = 0.1f;
    int blockPos = 0;

    void startBlock()
    {
        kCur += kAlpha * (params.shape - kCur);
        const int quietBlocks = int(0.2 * sr / kShapeBlock);
        for (auto& v : voices) {
            if (!v.active) continue;
            ++v.age;
            // 0.2 秒続けて -100dB 未満なら止める
            if (v.pulsePos >= v.pulseLen && v.level * kOutputGain < 1e-5f) {
                if (++v.quiet > quietBlocks) { v.active = false; continue; }
            } else {
                v.quiet = 0;
            }
            v.level = 0;
            updateShape(v);
        }
    }

    void updateShape(Voice& v)
    {
        const auto& c = cache[v.surface];
        int i; double tt;
        tab->stepOf(kCur, i, tt);
        const float t = float(tt), u = 1.f - t;
        const size_t o0 = size_t(i) * nm, o1 = o0 + nm;
        float w[kMaxModes], sig[kMaxModes], pb[kMaxModes], pp[kMaxModes], ps[kMaxModes];
        const float fmax = float(0.3 * sr);  // これより高いモードは鳴らさない (半陰的オイラーの安定条件 ωdt<2 に余裕を持たせる)
        for (int m = 0; m < nm; ++m) {
            const float f = (u * c.f[o0 + m] + t * c.f[o1 + m]) * float(v.ratio);
            if (f < fmax) {
                w[m] = 6.2831853f * f;
                sig[m] = (1.2f + 1.75e-6f * f * f) / params.decay;
                pb[m] = u * c.pb[o0 + m] + t * c.pb[o1 + m];
                pp[m] = u * c.pp[o0 + m] + t * c.pp[o1 + m];
                ps[m] = u * c.ps[o0 + m] + t * c.ps[o1 + m];
            } else {
                // 消す: σdt=1 で (1-σdt)/(1+σdt)=0、ω=0 で状態は次のサンプルで 0 になる
                w[m] = 0; sig[m] = float(sr); pb[m] = pp[m] = ps[m] = 0;
            }
        }
        v.mv.setShape(w, sig, pb, pp, ps);
    }
};

}  // namespace bz16
