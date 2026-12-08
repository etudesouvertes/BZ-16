// BZ-16 の音源部 (JUCE に依存しない)。16 ボイス、内部はホストの2倍のレート。
// 励振: マレット (叩く)、弓 (Bilbao の摩擦曲線)、フィードバック (E-bow 式)。発音中の変形に対応。
#pragma once
#include "../../cpp/src/ModalVoice.h"
#include "../../cpp/src/ShapeTable.h"
#include "Decimator.h"
#include <array>
#include <cmath>
#include <cstdio>
#include <sstream>
#include <string>
#include <vector>

namespace bz16 {

enum class Surface { Dome = 0, Saddle, Gutter, Free };
inline const char* surfaceKey(int s)
{
    static const char* keys[] = {"dome", "saddle", "gutter", "free"};
    return keys[s];
}

enum class Exciter { Mallet = 0, Bow, Feedback };

// 弓・フィードバックで鳴らすモード (地図で、どの形・音域でも安定していたもの)
constexpr int kBowModes[3] = {1, 7, 11};  // Low, Mid, High

// 板の上の位置 (m)。Python の実験と同じ
struct Positions {
    static constexpr double bowX = 0.112, bowY = 0.03;
    static constexpr double pickupX = -0.05, pickupY = -0.045;  // マレット
    // 弓・フィードバックの収音点。Low・Mid・High のモードが4形状・全変形量で節にかからない位置
    // (板の右端近く。変形による音量の変化は 2.7dB 以内、2026-12-09 の探索)
    static constexpr double bowPickupX = 0.124, bowPickupY = -0.056;
    static constexpr double strikeX = 0.06, strikeY = 0.035;
};

class Engine {
public:
    static constexpr int kVoices = 16;
    static constexpr int kShapeBlock = 32;  // 形状パラメータの更新間隔 (内部サンプル)
    static constexpr double kC4 = 261.63;
    // 出力の倍率 (仮) [励振][鳴らすモード]。マレット: 硬い・最強・1音でピーク約 -12dBFS。
    // 弓・フィードバック: C4・強さ 0.6 で持続部の RMS が約 -20dBFS (render の測定から)
    static constexpr float kGain[3][3] = {{40.f, 40.f, 40.f}, {0.91f, 0.70f, 0.78f}, {1.29f, 0.87f, 0.78f}};

    struct Params {
        int surface = 0;          // 発音時に決まる
        int exciter = 0;          // 発音時に決まる (Exciter)
        int bowMode = 0;          // 発音時に決まる (kBowModes の番号)
        float shape = 0.f;        // 変形量 k (0=平板, 1=曲面)
        float hardness = 0.5f;    // マレット: 0=柔らかい (C4 で接触 4ms) 〜 1=硬い (C4 で接触 0.3ms)
        float decay = 1.f;        // 余韻の長さの倍率 (σ を割る)
        float pressure = 1.f;     // 弓圧 / フィードバックの強さ (地図の値に対する倍率、0.7〜1.4)
        float speed = 1.f;        // 弓速 (地図の値に対する倍率、0.7〜1.4)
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
            c.f.resize(SM); c.pb.resize(SM); c.pp.resize(SM); c.ps.resize(SM); c.pq.resize(SM);
            const std::string ax = surfaceKey(s);
            table.stepFreqs(ax, c.f.data());
            table.stepValues(ax, Positions::bowX, Positions::bowY, c.pb.data());
            table.stepValues(ax, Positions::pickupX, Positions::pickupY, c.pp.data());
            table.stepValues(ax, Positions::strikeX, Positions::strikeY, c.ps.data());
            table.stepValues(ax, Positions::bowPickupX, Positions::bowPickupY, c.pq.data());
        }
    }

    // 弓の地図 (cpp/tools/bowmap が作る data/bowmap/bowmap.txt) を読む
    void loadBowMap(const std::string& text)
    {
        std::istringstream in(text);
        std::string line;
        while (std::getline(in, line)) {
            if (line.empty() || line[0] == '#') continue;
            char ax[16] {};
            double k, f, fb, vb, amp; int T, cells, rob;
#ifdef _MSC_VER
            if (sscanf_s(line.c_str(), "%15s %lf %d %lf %d %d %lf %lf %lf", ax, unsigned(sizeof ax), &k, &T, &f, &cells, &rob, &fb, &vb, &amp) != 9) continue;
#else
            if (std::sscanf(line.c_str(), "%15s %lf %d %lf %d %d %lf %lf %lf", ax, &k, &T, &f, &cells, &rob, &fb, &vb, &amp) != 9) continue;
#endif
            int mi = -1;
            for (int i = 0; i < 3; ++i) if (kBowModes[i] == T) mi = i;
            if (mi < 0 || fb <= 0) continue;
            const int ki = int(std::lround(k * 4));
            for (int s = 0; s < 4; ++s) {
                if (std::string(ax) != surfaceKey(s) && ki != 0) continue;  // k=0 (平板) は全曲面で共通
                bowMap[mi][s][ki] = {float(fb), float(vb)};
            }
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
        kAlpha = float(1.0 - std::exp(-blockSec / 0.03));      // 変形量のなめらかさ (時定数 30ms)
        gateStep = float(1.0 / (0.03 * sr));                    // 弓を当てる・離す速さ (30ms)
    }

    void setParams(const Params& p) { params = p; }

    void noteOn(int note, float velocity)
    {
        Voice* v = nullptr;
        for (auto& x : voices)
            if (x.active && x.note == note) { v = &x; break; }  // 同じ鍵は同じ板を鳴らし直す
        if (!v)
            for (auto& x : voices)
                if (!x.active) { v = &x; break; }
        if (!v) {  // 空きがなければいちばん古いボイスを使う
            v = &voices[0];
            for (auto& x : voices)
                if (x.age > v->age) v = &x;
            v->active = false;
        }
        const bool fresh = !v->active;
        if (fresh) {
            v->mv.reset();
            v->surface = params.surface;
            v->exciter = params.exciter;
            v->target = kBowModes[std::clamp(params.bowMode, 0, 2)];
            v->gain = kGain[v->exciter][std::clamp(params.bowMode, 0, 2)];
            const double keyHz = kC4 * std::pow(2.0, (note - 60) / 12.0);
            if (v->exciter == int(Exciter::Mallet)) {
                v->ratio = keyHz / kC4;  // 平板の最低モードが鍵盤の音程
            } else {
                v->ratio = keyHz / targetFreq(v->surface, v->target, kCur);  // 鳴らすモードが鍵盤の音程
            }
            v->quiet = 0;
            v->bp = {};
            updateShape(*v);
        }
        v->active = true;
        v->note = note;
        v->age = 0;
        if (v->exciter == int(Exciter::Mallet)) {
            // 接触時間 tau のハン窓の力。力積は硬さによらず一定 (接触 1.2ms・ピーク 1 と同じ)
            // tau は C4 での値を音程に反比例させる (板を相似に縮めたのと同じ。音域で音色と音量が揃う)
            const double tau = 0.004 * std::pow(0.3 / 4.0, double(params.hardness)) / v->ratio;
            v->pulseLen = std::max(2, int(tau * sr));
            v->pulsePos = 0;
            v->pulsePeak = float(velocity * 0.0012 / tau);
        } else {
            // 地図の動作点 (C4 に移調した板での値) を、音程に比例させる (周波数と弓圧を同じ倍率にすると力学は相似)
            const double r = kC4 * std::pow(2.0, (note - 60) / 12.0) / kC4;
            const auto op = bowPoint(v->bowModeIndex(), v->surface, kCur);
            v->fb = float(op.fb * r * params.pressure);
            v->vb = float(op.vb * params.speed);
            v->fbGain = float(0.05 * r * params.pressure);
            v->gateTarget = 1.f;
            if (fresh) {
                v->gate = 0.f;
                v->elapsed = 0;
                v->mv.v[v->target] = 0.05f;  // 種まき: 狙ったモードに初速度を与える
                v->kick = int(40 * sr / 88200.0);
                v->kickAmp = float(r * (0.3 + 0.7 * velocity));
            }
            // 強く弾くほど速く立ち上がる (0.4 秒〜0.1 秒)
            v->rampLen = std::max(1, int((0.4 - 0.3 * velocity) * sr));
        }
    }

    void noteOff(int note)
    {
        for (auto& v : voices)
            if (v.active && v.note == note && v.exciter != int(Exciter::Mallet)) v.gateTarget = 0.f;
        // マレットで叩いた板は離鍵後も鳴り続ける (ダンパーは後で検討)
    }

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
                    y += tickVoice(v) * v.gain;
                }
                s[j] = y;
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
    struct Biquad {  // RBJ バンドパス (ピーク 0dB)
        float x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        float b0 = 0, a1 = 0, a2 = 0, a0inv = 1;
        void set(double fc, double Q, double sr)
        {
            const double w0 = 2 * 3.141592653589793 * std::min(fc, 0.45 * sr) / sr;
            const double al = std::sin(w0) / (2 * Q);
            a0inv = float(1.0 / (1 + al));
            b0 = float(al);
            a1 = float(-2 * std::cos(w0));
            a2 = float(1 - al);
        }
        float process(float x)
        {
            const float y = (b0 * x - b0 * x2 - a1 * y1 - a2 * y2) * a0inv;
            x2 = x1; x1 = x; y2 = y1; y1 = y;
            return y;
        }
    };

    struct Voice {
        ModalVoice<float> mv;
        bool active = false;
        int note = -1, surface = 0, exciter = 0, target = 1, age = 0, quiet = 0;
        double ratio = 1;
        // マレット
        int pulseLen = 0, pulsePos = 0;
        float pulsePeak = 0;
        // 弓・フィードバック
        float fb = 0, vb = 0, gate = 0, gateTarget = 0, fbGain = 0, kickAmp = 0, vd = 0;
        int rampLen = 1, elapsed = 0, kick = 0;
        Biquad bp;
        float level = 0, gain = 1;
        int bowModeIndex() const { return target == kBowModes[0] ? 0 : target == kBowModes[1] ? 1 : 2; }
    };
    struct AxisCache { std::vector<float> f, pb, pp, ps, pq; };  // pq: 弓・フィードバックの収音点
    struct BowPoint { float fb = 0.35f, vb = 0.15f; };

    const ShapeTable* tab = nullptr;
    int nm = 0, nSteps = 0;
    double sr = 88200;
    Params params;
    std::array<Voice, kVoices> voices;
    std::array<AxisCache, 4> cache;
    BowPoint bowMap[3][4][5];  // [モード][曲面][k=0,0.25,...,1]
    Decimator2 dec;
    float kCur = 0, kAlpha = 0.1f, gateStep = 0.001f;
    int blockPos = 0;

    float tickVoice(Voice& v)
    {
        if (v.exciter == int(Exciter::Mallet)) {
            float fm = 0;
            if (v.pulsePos < v.pulseLen) {
                fm = v.pulsePeak * 0.5f * (1.f - std::cos(2.f * 3.14159265f * v.pulsePos / v.pulseLen));
                ++v.pulsePos;
            }
            const float y = v.mv.tick(0.f, 0.f, fm);
            v.level = std::max(v.level, std::abs(y));
            return y;
        }
        // 弓を当てる・離す (30ms で弓圧・駆動を上げ下げ)
        if (v.gate < v.gateTarget) v.gate = std::min(v.gateTarget, v.gate + gateStep);
        else if (v.gate > v.gateTarget) v.gate = std::max(v.gateTarget, v.gate - gateStep);
        ++v.elapsed;
        float y;
        if (v.exciter == int(Exciter::Bow)) {
            const float vbt = v.vb * std::min(1.f, float(v.elapsed) / float(v.rampLen));
            y = v.mv.tick(v.fb * v.gate, vbt, 0.f);
        } else {
            // フィードバック: 弓の位置の速度 → バンドパス → tanh で飽和 → 同じ点に力として戻す
            const float yb = v.bp.process(v.vd);
            float fd = v.fbGain * v.gate * std::tanh(yb / 1e-3f);
            if (v.kick > 0) { fd += v.kickAmp; --v.kick; }
            y = v.mv.tick(0.f, 0.f, 0.f, nullptr, nullptr, fd);
            v.vd = v.mv.bowPointVelocity();
        }
        v.level = std::max(v.level, std::abs(y));
        return y;
    }

    void startBlock()
    {
        kCur += kAlpha * (params.shape - kCur);
        const int quietBlocks = int(0.2 * sr / kShapeBlock);
        for (auto& v : voices) {
            if (!v.active) continue;
            ++v.age;
            // 励振が止まっていて、0.2 秒続けて -100dB 未満なら止める
            const bool driving = v.exciter == int(Exciter::Mallet) ? v.pulsePos < v.pulseLen : v.gate > 0.f;
            if (!driving && v.level * v.gain < 1e-5f) {
                if (++v.quiet > quietBlocks) { v.active = false; continue; }
            } else {
                v.quiet = 0;
            }
            v.level = 0;
            updateShape(v);
        }
    }

    // C4 に合わせた板での、モード T の周波数 (曲面 s、変形量 k)
    float targetFreq(int s, int T, float k) const
    {
        int i; double t;
        tab->stepOf(k, i, t);
        const auto& f = cache[s].f;
        return float((1 - t) * f[size_t(i) * nm + T] + t * f[size_t(i + 1) * nm + T]);
    }

    BowPoint bowPoint(int mi, int s, float k) const
    {
        const float x = std::clamp(k, 0.f, 1.f) * 4.f;
        const int i = std::min(int(x), 3);
        const float t = x - i;
        const auto& a = bowMap[mi][s][i];
        const auto& b = bowMap[mi][s][i + 1];
        // 対数で補間 (格子が等比なので)
        return {std::exp((1 - t) * std::log(a.fb) + t * std::log(b.fb)), std::exp((1 - t) * std::log(a.vb) + t * std::log(b.vb))};
    }

    void updateShape(Voice& v)
    {
        const auto& c = cache[v.surface];
        int i; double tt;
        tab->stepOf(kCur, i, tt);
        const float t = float(tt), u = 1.f - t;
        const size_t o0 = size_t(i) * nm, o1 = o0 + nm;
        const auto& cp = v.exciter == int(Exciter::Mallet) ? c.pp : c.pq;
        float w[kMaxModes], sig[kMaxModes], pb[kMaxModes], pp[kMaxModes], ps[kMaxModes];
        const float fmax = float(0.3 * sr);  // これより高いモードは鳴らさない (半陰的オイラーの安定条件 ωdt<2 に余裕を持たせる)
        for (int m = 0; m < nm; ++m) {
            const float f = (u * c.f[o0 + m] + t * c.f[o1 + m]) * float(v.ratio);
            if (f < fmax) {
                w[m] = 6.2831853f * f;
                sig[m] = (1.2f + 1.75e-6f * f * f) / params.decay;
                pb[m] = u * c.pb[o0 + m] + t * c.pb[o1 + m];
                pp[m] = u * cp[o0 + m] + t * cp[o1 + m];
                ps[m] = u * c.ps[o0 + m] + t * c.ps[o1 + m];
            } else {
                // 消す: σdt=1 で (1-σdt)/(1+σdt)=0、ω=0 で状態は次のサンプルで 0 になる
                w[m] = 0; sig[m] = float(sr); pb[m] = pp[m] = ps[m] = 0;
            }
        }
        v.mv.setShape(w, sig, pb, pp, ps);
        if (v.exciter == int(Exciter::Feedback))
            v.bp.set((u * c.f[o0 + v.target] + t * c.f[o1 + v.target]) * v.ratio, 30.0, sr);
    }
};

}  // namespace bz16
