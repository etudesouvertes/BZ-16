// 出口のエフェクト (Drive → Chorus → Flanger → Delay → Reverb)。1 サンプルずつ左右を処理する。
// AD-6 の Effects.h を元にした (Chorus・Delay・Reverb は同じ処理、Tremolo は外し、Flanger を加えた。2026-12-13。Drive は 2026-12-26)。
// 各エフェクトは On / Off を短いフェードでつなぐ。Off でフェードが終わっていれば処理を飛ばす (音は素通し)。
// 確認用のツール (presetcheck) からも使うので JUCE に頼らない
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace bz16::fx {

constexpr double kTwoPi = 6.283185307179586;

// 遅延線 (長さは 2 のべき乗)。Hermite 補間で読む
class DelayLine {
public:
    void prepare(int maxDelaySamples)
    {
        int n = 1;
        while (n < maxDelaySamples + 4) n <<= 1;
        buf.assign(size_t(n), 0.f);
        mask = n - 1;
        pos = 0;
        valid = 0;
    }
    void clear() { valid = 0; }  // 中身は残し、読むときに 0 とみなす (長いディレイの線を音のスレッドで消すと重い)
    void push(float x)
    {
        buf[size_t(pos)] = x;
        pos = (pos + 1) & mask;
        if (valid <= mask) ++valid;
    }
    // d サンプル前の値 (push の前に読む。d は 2 以上)
    float read(double d) const
    {
        d = std::clamp(d, 2.0, double(mask - 3));
        const int i = int(d);
        const float f = float(d - i);
        const float xm1 = at(i - 1), x0 = at(i), x1 = at(i + 1), x2 = at(i + 2);
        const float c1 = 0.5f * (x1 - xm1);
        const float c2 = xm1 - 2.5f * x0 + 2.f * x1 - 0.5f * x2;
        const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * f + c2) * f + c1) * f + x0;
    }

private:
    float at(int k) const { return k <= valid ? buf[size_t((pos - k) & mask)] : 0.f; }
    std::vector<float> buf {0.f, 0.f, 0.f, 0.f};
    int mask = 3, pos = 0, valid = 0;  // valid = 消してから入れた数
};

// On / Off のフェード (0〜1)
struct Fade {
    float cur = 0.f, target = 0.f, step = 0.001f;
    bool idle() const { return cur == 0.f && target == 0.f; }
    float next()
    {
        if (cur < target) cur = std::min(target, cur + step);
        else if (cur > target) cur = std::max(target, cur - step);
        return cur;
    }
};

// 2 倍のレートとの行き来 (楕円ハーフバンドを 2 本のオールパスに分けた IIR。遅れは数サンプル)。
// 係数は Valenzuela–Constantinides の設計式。kTransition = 遷移域の幅 (低い方のレートに対する割合の半分)
class HalfBand {
public:
    static constexpr int kCoefs = 8;
    static constexpr double kTransition = 0.04;  // 48kHz で約 20kHz まで通す

    HalfBand()
    {
        constexpr double pi = kTwoPi / 2;
        double k = std::tan((1 - kTransition * 2) * pi / 4);
        k *= k;
        const double root = std::pow(1 - k * k, 0.25), e = 0.5 * (1 - root) / (1 + root), e4 = e * e * e * e;
        const double q = e * (1 + e4 * (2 + e4 * (15 + 150 * e4)));
        constexpr int order = 2 * kCoefs + 1;
        for (int i = 0; i < kCoefs; ++i) {
            const int c = i + 1;
            double num = 0, den = 0.5;
            for (int j = 0; j < 8; ++j) num += (j & 1 ? -1 : 1) * std::pow(q, j * (j + 1)) * std::sin((2 * j + 1) * c * pi / order);
            for (int j = 1; j < 8; ++j) den += (j & 1 ? -1 : 1) * std::pow(q, j * j) * std::cos(2 * j * c * pi / order);
            const double w = num * std::pow(q, 0.25) / den, w2 = w * w;
            const double x = std::sqrt((1 - w2 * k) * (1 - w2 / k)) / (1 + w2);
            a[size_t(i)] = float((1 - x) / (1 + x));
        }
        clear();
    }
    void clear()
    {
        for (auto* m : {&ux, &uy, &dx, &dy}) m->fill(0.f);
    }
    void up(float x, float& o0, float& o1)
    {
        o0 = path(x, 0, ux, uy);
        o1 = path(x, 1, ux, uy);
    }
    float down(float i0, float i1) { return 0.5f * (path(i1, 0, dx, dy) + path(i0, 1, dx, dy)); }

private:
    using State = std::array<float, size_t(kCoefs)>;
    float path(float x, int first, State& sx, State& sy) const
    {
        for (size_t i = size_t(first); i < size_t(kCoefs); i += 2) {
            const float y = sx[i] + a[i] * (x - sy[i]);
            sx[i] = x;
            sy[i] = y;
            x = y;
        }
        return x;
    }
    std::array<float, size_t(kCoefs)> a {};
    State ux {}, uy {}, dx {}, dy {};
};

// 歪み: tanh で上下をつぶす。Drive を上げるほど硬いつぶれ方 (ほぼクリップ) になり、弱い音・余韻ほど持ち上がる。
// ピークが kRef の音は、Drive を変えても大きさがほぼ変わらないようにする。
// 折り返しを抑えるため、4 倍のレート (88.2k 以上は 2 倍、176.4k 以上は等倍) で、tanh の積分の差分 (ADAA) を使って計算する。
// 混ぜる前の音も同じフィルターを通すので、Mix で位相のずれによる打ち消しは起きない
class Drive {
public:
    static constexpr double kRef = 0.15;  // 約 −16 dBFS

    void prepare(double sampleRate)
    {
        fs = sampleRate;
        stages = fs < 70000 ? 2 : fs < 140000 ? 1 : 0;
        smooth = float(1 - std::exp(-1 / (0.01 * fs)));
        dcA = float(std::exp(-kTwoPi * 5 / fs));
        clear();
    }
    void clear()
    {
        for (auto& c : ch) c.clear();
        g = gT;
        wet = wetT;
        dry = dryT;
    }
    void set(float driveDb, float toneHz, float levelDb, float mix01)
    {
        const double gain = std::pow(10.0, double(driveDb) / 20), level = std::pow(10.0, double(levelDb) / 20);
        gT = float(gain);
        wetT = float(level * mix01 * kRef / std::tanh(gain * kRef));
        dryT = 1.f - mix01;
        tone = float(1 - std::exp(-kTwoPi * double(toneHz) / (fs * double(1 << stages))));
    }
    void process(float& L, float& R)
    {
        g += (gT - g) * smooth;
        wet += (wetT - wet) * smooth;
        dry += (dryT - dry) * smooth;
        L = channel(ch[0], L);
        R = channel(ch[1], R);
    }

private:
    struct Channel {
        HalfBand h1, h2;
        double x1 = 0, f1 = 0;
        float lp1 = 0, lp2 = 0, dcX = 0, dcY = 0;
        void clear()
        {
            h1.clear();
            h2.clear();
            x1 = f1 = 0;
            lp1 = lp2 = dcX = dcY = 0;
        }
    };
    // log cosh x (tanh の積分)
    static double integral(double x)
    {
        const double a = std::abs(x);
        return a + std::log1p(std::exp(-2 * a)) - 0.6931471805599453;
    }
    float shape(Channel& c, float in) const
    {
        const double x = double(in) * double(g), f = integral(x), d = x - c.x1;
        const double y = std::abs(d) > 1e-4 ? (f - c.f1) / d : std::tanh(0.5 * (x + c.x1));
        c.x1 = x;
        c.f1 = f;
        c.lp1 += (float(y) - c.lp1) * tone;
        c.lp2 += (c.lp1 - c.lp2) * tone;
        return in * dry + c.lp2 * wet;
    }
    float twice(Channel& c, float in) const
    {
        float a, b;
        c.h2.up(in, a, b);
        a = shape(c, a);
        b = shape(c, b);
        return c.h2.down(a, b);
    }
    float channel(Channel& c, float in) const
    {
        float y;
        if (stages == 0) y = shape(c, in);
        else {
            float a, b;
            c.h1.up(in, a, b);
            if (stages == 1) { a = shape(c, a); b = shape(c, b); }
            else { a = twice(c, a); b = twice(c, b); }
            y = c.h1.down(a, b);
        }
        // 非対称な波形で出る直流を除く (5 Hz)
        c.dcY = dcA * (c.dcY + y - c.dcX);
        c.dcX = y;
        return c.dcY;
    }
    std::array<Channel, 2> ch;
    double fs = 44100;
    int stages = 2;
    float smooth = 0.01f, dcA = 0.999f, tone = 1, g = 1, gT = 1, wet = 1, wetT = 1, dry = 0, dryT = 0;
};

// ステレオコーラス: 左右の遅延線を逆の位相で揺らす (AD-6 と同じ)
class Chorus {
public:
    void prepare(double sampleRate)
    {
        fs = sampleRate;
        l.prepare(int(0.02 * fs));
        r.prepare(int(0.02 * fs));
        phase = 0;
    }
    void clear()
    {
        l.clear();
        r.clear();
    }
    void set(float rateHz, float depth01, float mix01)
    {
        inc = rateHz / fs;
        depth = depth01 * 0.005 * fs;  // 最大 ±5 ms
        mix = mix01;
    }
    void process(float& L, float& R)
    {
        phase += inc;
        if (phase >= 1) phase -= 1;
        const double s = std::sin(kTwoPi * phase);
        const double base = 0.007 * fs;  // 7 ms
        const float wl = l.read(base + depth * s), wr = r.read(base - depth * s);
        l.push(L);
        r.push(R);
        L += (wl - L) * mix;
        R += (wr - R) * mix;
    }

private:
    DelayLine l, r;
    double fs = 44100, phase = 0, inc = 0, depth = 0;
    float mix = 0.5f;
};

// ステレオフランジャー: ごく短い遅れ (Manual) を揺らし、返り (Feedback) で櫛形の山谷を強める。
// 遅れは Manual × (1 ± 0.9 × Depth) で動き、右は揺れを 1/4 周ずらす。Feedback が負なら山谷が入れ替わる (うつろな響き)。
// 返りで大きくなる分は、フランジャーの音を √(1 − Feedback²) 倍にして抑える (広い帯域の音で、返りの前後の大きさがそろう)
class Flanger {
public:
    void prepare(double sampleRate)
    {
        fs = sampleRate;
        l.prepare(int(0.022 * fs));
        r.prepare(int(0.022 * fs));
        phase = 0;
        glide = 1 - std::exp(-1 / (0.05 * fs));
        cur = -1;
    }
    void clear()
    {
        l.clear();
        r.clear();
        yl = yr = 0;
        if (cur > 0) cur = base;
    }
    void set(float rateHz, float depth01, float manualMs, float feedback, float mix01)
    {
        inc = rateHz / fs;
        base = double(manualMs) * 0.001 * fs;
        if (cur < 0) cur = base;
        depth = 0.9 * depth01;
        fb = std::clamp(feedback, -0.95f, 0.95f);
        mix = mix01;
        wet = std::sqrt(1.f - fb * fb);
    }
    void process(float& L, float& R)
    {
        phase += inc;
        if (phase >= 1) phase -= 1;
        const double sl = std::sin(kTwoPi * phase), sr = std::cos(kTwoPi * phase);
        cur += (base - cur) * glide;  // Manual を動かしたときにプツッと鳴らない
        yl = l.read(cur * (1 + depth * sl));
        yr = r.read(cur * (1 + depth * sr));
        l.push(L + fb * yl);
        r.push(R + fb * yr);
        L += (yl * wet - L) * mix;
        R += (yr * wet - R) * mix;
    }

private:
    DelayLine l, r;
    double fs = 44100, phase = 0, inc = 0, base = 96, cur = -1, glide = 0.001, depth = 0;
    float fb = 0, mix = 0.5f, wet = 1, yl = 0, yr = 0;
};

// ステレオディレイ: 返りの高音を削る (Tone)。Ping-Pong では左右に交互に返る (AD-6 と同じ)
class Delay {
public:
    static constexpr double kMaxSeconds = 6.0;  // Time は 2 秒まで。Sync の 1/2 は 20 BPM まで

    void prepare(double sampleRate)
    {
        fs = sampleRate;
        l.prepare(int(kMaxSeconds * fs) + 8);
        r.prepare(int(kMaxSeconds * fs) + 8);
        glide = 1 - std::exp(-1 / (0.05 * fs));
        current = -1;
    }
    void clear()
    {
        l.clear();
        r.clear();
        lpL = lpR = 0;
        if (current > 0) current = target;
    }
    void set(double seconds, float feedback01, float toneHz, bool pingPongIn, float mix01)
    {
        target = std::clamp(seconds * fs, 2.0, kMaxSeconds * fs);
        if (current < 0) current = target;
        fb = feedback01;
        tone = float(1 - std::exp(-kTwoPi * std::min(double(toneHz), 0.45 * fs) / fs));
        pingPong = pingPongIn;
        mix = mix01;
    }
    void process(float& L, float& R)
    {
        current += (target - current) * glide;  // 時間を変えたときにプツッと鳴らない
        const float yl = l.read(current), yr = r.read(current);
        lpL += (yl - lpL) * tone;
        lpR += (yr - lpR) * tone;
        if (pingPong) {
            l.push(0.5f * (L + R) + fb * lpR);
            r.push(fb * lpL);
        } else {
            l.push(L + fb * lpL);
            r.push(R + fb * lpR);
        }
        L += (lpL - L) * mix;
        R += (lpR - R) * mix;
    }

private:
    DelayLine l, r;
    double fs = 44100, target = 2, current = -1, glide = 0.001;
    float fb = 0, tone = 1, mix = 0, lpL = 0, lpR = 0;
    bool pingPong = false;
};

// オールパス (拡散用、長さは整数サンプル)
class Allpass {
public:
    void prepare(int length)
    {
        buf.assign(size_t(std::max(1, length)), 0.f);
        idx = 0;
    }
    void clear() { std::fill(buf.begin(), buf.end(), 0.f); }
    float process(float x)
    {
        const float d = buf[size_t(idx)];
        const float y = d - g * x;
        buf[size_t(idx)] = x + g * y;
        if (++idx >= int(buf.size())) idx = 0;
        return y;
    }

private:
    std::vector<float> buf {0.f};
    int idx = 0;
    float g = 0.6f;
};

// リバーブ (FDN、AD-6 と同じ): Pre-Delay → Low Cut → 拡散 4 段 → 8 本の遅延線をアダマール行列で混ぜる。
// 線ごとに Decay どおりに減る量と Damping の高音の減りをかけ、長さをごくわずかに揺らして金属的な響きを防ぐ
class Reverb {
public:
    static constexpr int N = 8;

    void prepare(double sampleRate)
    {
        fs = sampleRate;
        preL.prepare(int(0.21 * fs));
        preR.prepare(int(0.21 * fs));
        for (auto& l : lines) l.prepare(int(0.16 * fs));
        static constexpr double apMsL[] = {4.77, 3.59, 12.73, 9.31}, apMsR[] = {4.99, 3.73, 12.31, 9.69};
        for (size_t i = 0; i < 4; ++i) {
            apL[i].prepare(int(apMsL[i] * 0.001 * fs));
            apR[i].prepare(int(apMsR[i] * 0.001 * fs));
        }
        glide = 1 - std::exp(-1 / (0.1 * fs));
        fresh = true;
        modDepth = 0.00025 * fs;  // ±0.25 ms
        for (size_t i = 0; i < size_t(N); ++i) {
            const double rate = 0.11 + 0.093 * double(i);  // 線ごとに違う速さ
            const double w = kTwoPi * rate / fs;
            rotC[i] = std::cos(w);
            rotS[i] = std::sin(w);
            const double start = kTwoPi * double(i) / N;
            modC[i] = std::cos(start);
            modS[i] = std::sin(start);
        }
        clear();
    }
    void clear()
    {
        preL.clear();
        preR.clear();
        for (auto& l : lines) l.clear();
        for (auto& a : apL) a.clear();
        for (auto& a : apR) a.clear();
        lp.fill(0.f);
        hpL = hpR = prevL = prevR = 0;
        preCur = preDelay;
        lenCur = len;
    }
    void set(float preDelaySec, float size01, float decaySec, float dampHz, float lowCutHz, float width01, float mix01)
    {
        static constexpr double baseMs[N] = {29.7, 37.1, 41.1, 43.7, 53.3, 59.9, 67.7, 73.1};
        preDelay = std::clamp(double(preDelaySec) * fs + 2, 2.0, 0.2 * fs + 2);
        const double scale = 0.4 + 1.2 * double(size01);
        const double decay = std::max(0.05, double(decaySec));
        for (size_t i = 0; i < size_t(N); ++i) {
            len[i] = baseMs[i] * 0.001 * fs * scale;
            gain[i] = float(std::pow(10.0, -3 * (len[i] + modDepth) / (decay * fs)));  // 1 周ごとの減り (−60 dB / Decay)
        }
        if (fresh) {
            preCur = preDelay;
            lenCur = len;
            fresh = false;
        }
        damp = float(1 - std::exp(-kTwoPi * std::min(double(dampHz), 0.45 * fs) / fs));
        hpA = float(std::exp(-kTwoPi * lowCutHz / fs));
        width = width01;
        mix = mix01;
    }
    void process(float& L, float& R)
    {
        // Pre-Delay と Low Cut
        preCur += (preDelay - preCur) * glide;  // Pre-Delay・Size を動かしたときにプツッと鳴らない
        const float il = preL.read(preCur), ir = preR.read(preCur);
        preL.push(L);
        preR.push(R);
        hpL = hpA * (hpL + il - prevL);
        prevL = il;
        hpR = hpA * (hpR + ir - prevR);
        prevR = ir;
        float dl = hpL, dr = hpR;
        for (size_t i = 0; i < 4; ++i) {
            dl = apL[i].process(dl);
            dr = apR[i].process(dr);
        }

        // 8 本の遅延線
        std::array<float, N> s {}, v {};
        for (size_t i = 0; i < size_t(N); ++i) {
            // 揺れ (回転で sin を進める。大きさのずれは少しずつ戻す)
            const double c = modC[i] * rotC[i] - modS[i] * rotS[i];
            const double sn = modS[i] * rotC[i] + modC[i] * rotS[i];
            const double k = 1.5 - 0.5 * (c * c + sn * sn);
            modC[i] = c * k;
            modS[i] = sn * k;
            lenCur[i] += (len[i] - lenCur[i]) * glide;
            s[i] = lines[i].read(lenCur[i] + modDepth * (1 + modS[i]));
            lp[i] += (s[i] - lp[i]) * damp;
            v[i] = lp[i] * gain[i];
        }
        // アダマール行列 (8×8、大きさを保つ)
        for (int h = 1; h < N; h <<= 1)
            for (int i = 0; i < N; i += h << 1)
                for (int j = i; j < i + h; ++j) {
                    const float a = v[size_t(j)], b = v[size_t(j + h)];
                    v[size_t(j)] = a + b;
                    v[size_t(j + h)] = a - b;
                }
        constexpr float norm = 0.35355339f;  // 1/√8
        for (size_t i = 0; i < size_t(N); ++i) lines[i].push(v[i] * norm + ((i & 1) ? dr : dl));

        // 左右は別の組み合わせで取り出す
        const float outL = (s[0] - s[1] + s[2] - s[3] + s[4] - s[5] + s[6] - s[7]) * kOut;
        const float outR = (s[0] + s[1] - s[2] - s[3] + s[4] + s[5] - s[6] - s[7]) * kOut;
        const float mid = 0.5f * (outL + outR), side = 0.5f * (outL - outR) * width;
        L += (mid + side - L) * mix;
        R += (mid - side - R) * mix;
    }

private:
    static constexpr float kOut = 0.25f;
    DelayLine preL, preR;
    std::array<DelayLine, N> lines;
    std::array<Allpass, 4> apL, apR;
    std::array<double, N> len {}, lenCur {}, rotC {}, rotS {}, modC {}, modS {};
    std::array<float, N> gain {}, lp {};
    double fs = 44100, preDelay = 2, preCur = 2, glide = 0.001, modDepth = 10;
    bool fresh = true;  // 準備してから最初の set (ならさずに合わせる)
    float damp = 1, hpA = 0.99f, width = 1, mix = 0.25f;
    float hpL = 0, hpR = 0, prevL = 0, prevR = 0;
};

// テンポに合わせたディレイの長さ (拍)。0 番は Off (AD-6 と同じ)
inline constexpr const char* kDelaySyncNames[] = {"Off", "1/2", "1/4 D", "1/4", "1/4 T", "1/8 D", "1/8", "1/8 T", "1/16 D", "1/16", "1/16 T"};
inline constexpr int kNumDelaySync = int(std::size(kDelaySyncNames));
inline double delaySyncBeats(int index)
{
    static constexpr double b[] = {0.0, 2.0, 1.5, 1.0, 2.0 / 3.0, 0.75, 0.5, 1.0 / 3.0, 0.375, 0.25, 1.0 / 6.0};
    return b[std::clamp(index, 0, int(std::size(b)) - 1)];
}

// 自動の音量補正 (Chorus・Flanger の Auto Gain): かける前とかけた後の左右の音量を比べ、下がった分 (上がった分) を
// かけた後の音に掛ける。音量は上がるときは速く (約 30 ms)、下がるときはゆっくり (約 2 秒) 追う (大きいところで合わせ、
// うねりの谷で持ち上げすぎない)。倍率は −12〜+12 dB に収め、下げるときは速く (約 10 ms)、上げるときはゆっくり (約 0.3 秒)。
// 入力がほぼ無音 (−80 dB 未満) のときは倍率を止める (消えていく音や雑音を持ち上げない)。Off なら倍率を 1 に戻す
class AutoGain {
public:
    void prepare(double sampleRate)
    {
        auto k = [&](double sec) { return float(1 - std::exp(-1 / (sec * sampleRate))); };
        aUp = k(0.03);
        aDown = k(2.0);
        gDown = k(0.01);
        gUp = k(0.3);
        clear();
    }
    void clear()
    {
        pin = pout = 0;
        g = 1;
    }
    void process(float inL, float inR, float& L, float& R, bool on)
    {
        follow(pin, inL * inL + inR * inR);
        follow(pout, L * L + R * R);
        float target = g;
        if (!on) target = 1;
        else if (pin > 1e-8f && pout > 1e-12f) target = std::clamp(std::sqrt(pin / pout), 0.25f, 4.f);
        g += (target - g) * (target < g ? gDown : gUp);
        L *= g;
        R *= g;
    }

private:
    void follow(float& p, float x) const { p += (x - p) * (x > p ? aUp : aDown); }
    float aUp = 1e-3f, aDown = 1e-5f, gDown = 1e-3f, gUp = 1e-4f, pin = 0, pout = 0, g = 1;
};

// 既定値はパラメーターの既定と同じ (PluginProcessor の createLayout・presetcheck が使う)
struct Params {
    bool enabled = true;  // 全体のスイッチ (FX)
    bool driveOn = false;
    float driveAmount = 24.f /* dB */, driveTone = 8000.f, driveLevel = 0.f /* dB */, driveMix = 1.f;
    bool chorusOn = false;
    float chorusRate = 0.6f, chorusDepth = 0.5f, chorusMix = 0.5f;
    bool chorusAutoGain = true;
    bool flangerOn = false;
    float flangerRate = 0.25f, flangerDepth = 0.7f, flangerManual = 2.f /* ms */, flangerFeedback = 0.5f, flangerMix = 0.5f;
    bool flangerAutoGain = true;
    bool delayOn = false;
    double delaySeconds = 0.35;
    float delayFeedback = 0.35f, delayTone = 8000.f, delayMix = 0.3f;
    bool delayPingPong = false;
    bool reverbOn = false;
    float reverbPreDelay = 0.02f, reverbSize = 0.5f, reverbDecay = 2.5f, reverbDamping = 6000.f, reverbLowCut = 150.f,
          reverbWidth = 1.f, reverbMix = 0.25f;
};

class Chain {
public:
    void prepare(double sampleRate)
    {
        drive.prepare(sampleRate);
        chorus.prepare(sampleRate);
        flanger.prepare(sampleRate);
        delay.prepare(sampleRate);
        reverb.prepare(sampleRate);
        chorusAgc.prepare(sampleRate);
        flangerAgc.prepare(sampleRate);
        for (auto* f : {&driveFade, &chorusFade, &flangerFade, &delayFade, &reverbFade}) {
            f->step = float(1 / (0.02 * sampleRate));  // 20 ms
            f->cur = f->target;  // 準備し直したときはフェードしない
        }
    }
    void set(const Params& p)
    {
        drive.set(p.driveAmount, p.driveTone, p.driveLevel, p.driveMix);
        chorus.set(p.chorusRate, p.chorusDepth, p.chorusMix);
        flanger.set(p.flangerRate, p.flangerDepth, p.flangerManual, p.flangerFeedback, p.flangerMix);
        delay.set(p.delaySeconds, p.delayFeedback, p.delayTone, p.delayPingPong, p.delayMix);
        reverb.set(p.reverbPreDelay, p.reverbSize, p.reverbDecay, p.reverbDamping, p.reverbLowCut, p.reverbWidth, p.reverbMix);
        chorusAuto = p.chorusAutoGain;
        flangerAuto = p.flangerAutoGain;
        setTarget(driveFade, p.enabled && p.driveOn, [this] { drive.clear(); });
        setTarget(chorusFade, p.enabled && p.chorusOn, [this] { chorus.clear(); chorusAgc.clear(); });
        setTarget(flangerFade, p.enabled && p.flangerOn, [this] { flanger.clear(); flangerAgc.clear(); });
        setTarget(delayFade, p.enabled && p.delayOn, [this] { delay.clear(); });
        setTarget(reverbFade, p.enabled && p.reverbOn, [this] { reverb.clear(); });
    }
    // 残響も含めて全部消す (All Sound Off・ホストの reset)
    void clear()
    {
        drive.clear();
        chorus.clear();
        flanger.clear();
        delay.clear();
        reverb.clear();
        chorusAgc.clear();
        flangerAgc.clear();
    }
    bool idle() const { return driveFade.idle() && chorusFade.idle() && flangerFade.idle() && delayFade.idle() && reverbFade.idle(); }
    void process(float& L, float& R)
    {
        run(drive, driveFade, L, R);
        run(chorus, chorusFade, L, R, &chorusAgc, chorusAuto);
        run(flanger, flangerFade, L, R, &flangerAgc, flangerAuto);
        run(delay, delayFade, L, R);
        run(reverb, reverbFade, L, R);
    }

private:
    template <typename Effect>
    static void run(Effect& e, Fade& fade, float& L, float& R, AutoGain* agc = nullptr, bool autoOn = false)
    {
        if (fade.idle()) return;
        float l = L, r = R;
        e.process(l, r);
        if (agc) agc->process(L, R, l, r, autoOn);
        const float g = fade.next();
        L += (l - L) * g;
        R += (r - R) * g;
    }
    template <typename Clear>
    static void setTarget(Fade& f, bool on, Clear&& clear)
    {
        if (on && f.idle()) clear();  // 前に鳴っていた残りを出さない
        f.target = on ? 1.f : 0.f;
    }

    Drive drive;
    Chorus chorus;
    Flanger flanger;
    Delay delay;
    Reverb reverb;
    Fade driveFade, chorusFade, flangerFade, delayFade, reverbFade;
    AutoGain chorusAgc, flangerAgc;
    bool chorusAuto = true, flangerAuto = true;
};

// DAW に伝える余韻の長さ (秒): ディレイの返りが −60 dB になるまでと、リバーブの残響
inline double tailSeconds(const Params& p)
{
    if (!p.enabled) return 0;
    double tail = 0;
    if (p.driveOn && p.driveMix > 0) tail += 5;  // 余韻が持ち上がり、長く聞こえる
    if (p.delayOn && p.delayMix > 0) {
        const double fb = std::clamp(double(p.delayFeedback), 0.001, 0.95);
        tail += p.delaySeconds * (1 + std::log(0.001) / std::log(fb));
    }
    if (p.reverbOn && p.reverbMix > 0) tail += p.reverbPreDelay + p.reverbDecay;
    if (p.flangerOn && p.flangerMix > 0) tail += 0.1;
    return tail;
}

}  // namespace bz16::fx
