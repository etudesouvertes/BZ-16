// BZ-16: ゴング (丸い薄い板、縁は自由) の 1 音。python/gong/plate_lite.py・export_gong.py と同じ計算。
//
// モード q'' + 2σ q' + ω² q = (φ_s F − ∂V/∂q) / (ρh)。線形の部分は厳密、非線形は SAV (V = ½ψ²) で進めるので発散しない。
// V = Σ_p K_p |∇w|⁴ (板の上の P 点)。強く叩くほど低いモードのエネルギーが高いモードへ移る。
//
// 速くするための組み替え: 点での傾き y = A q は、次の q が (z − h' g) なので、z = 前の q + 自由な動き について 1 回だけ A を
// 読む間に g = Aᵀc と A z を同時に求め、残りは前もって作った A Aᵀ で直す。
#pragma once
#ifdef _MSC_VER
#pragma warning(disable : 4324)
#endif
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
#include <immintrin.h>

namespace bz16 {

struct GongTable {
    int M = 0, P = 0, R = 0;       // モード・非線形の点・打点と収音点 (打点, L, L, R, R)
    std::vector<float> l, f, area; // 無次元の波数、周波数 (Hz)。半径 1 m
    std::vector<float> F, G;       // 値 [M][R]、傾き [M][2P]

    bool load(const void* data, size_t bytes)
    {
        const char* p = static_cast<const char*>(data);
        int32_t h[3];
        if (bytes < 16 || std::memcmp(p, "GNG1", 4) != 0) return false;
        std::memcpy(h, p + 4, 12);
        if (h[0] <= 0 || h[1] <= 0 || h[2] != 5 || h[1] > 64) return false;
        const size_t m = (size_t) h[0], np = (size_t) h[1], nr = (size_t) h[2];
        if (bytes != 16 + 4 * (2 * m + np + m * nr + m * 2 * np)) return false;
        M = h[0]; P = h[1]; R = h[2];
        p += 16;
        auto take = [&p](std::vector<float>& v, size_t n) { v.resize(n); std::memcpy(v.data(), p, 4 * n); p += 4 * n; };
        take(l, m); take(f, m); take(area, np); take(F, m * nr); take(G, m * 2 * np);
        return true;
    }
};

// 叩く点と収音点 (板の中心から、半径を 1 とする。export_gong.py の STRIKE・PICKS と同じ)
struct GongPoint { double x, y; };
constexpr GongPoint kGongStrike {0.30, 0.10}, kGongPickL[2] {{-.45, .35}, {-.2, -.72}}, kGongPickR[2] {{.5, .3}, {.62, -.45}};

class GongVoice {
public:
    static constexpr int kN = 504, kFull = 150;  // 鳴らすモードの数、間引かずに使う低いモードの数
    static constexpr int kMaxRows = 48;          // 点 × 2 (6 の倍数)
    // 青銅の板。非線形の値は基準の計算 (plate_vk.py) に合わせたもの (kN・点の数を変えたら合わせ直す)
    static constexpr double kE = 110e9, kRho = 8700.0, kH = 0.0036, kPatch = 0.05, kFmax = 11000.0;
    static constexpr double kScale = 0.3, kK0 = 18.0, kOrder = 1.5;
    static constexpr double kTop = 0.33;         // ベンドで上げてよい周波数の上限 (サンプルレートに対する割合)
    static constexpr float kRelax = 0.002f;
    // 非線形のエネルギーの 0.2 秒間の最大が全体のこの割合より小さくなったら、次に叩くか Bloom を上げるまで計算しない。
    // 自動で再開してはいけない: V は振動するので、小さいときに止めて大きいときに始めると、エネルギーが増え続ける
    static constexpr float kQuiet = 1e-3f;

    int modes = 0, rows = 0;
    bool active = false;                         // 非線形を計算しているか (確認用)
    float quiet = kQuiet;

    // 半径 a (m) の板を止まった状態で用意する。メモリーは確保しない
    void start(const GongTable& t, double a, double sampleRate)
    {
        sr = sampleRate;
        const double dt = 1 / sr, a2i = 1 / (a * a), top = std::min(kFmax, 0.45 * sr);
        const int M = (int) (std::partition_point(t.f.begin(), t.f.end(), [&](float x) { return x * a2i <= top; }) - t.f.begin());
        choose(M);
        rows = std::min(2 * t.P, kMaxRows);
        padRows = (rows + 5) / 6 * 6;
        nv = (modes + 7) / 8;
        invMass = (float) (dt * dt / (kRho * kH));
        for (auto* v : { q, d, u, z, g, c1, c2, w2, fs, pl, pr }) std::memset(v, 0, sizeof q);
        std::memset(A, 0, sizeof A);
        for (int i = 0; i < modes; ++i) {
            const int m = index[i];
            const double l = t.l[(size_t) m], w = weight[i];
            freq[i] = now[i] = t.f[(size_t) m] * a2i;
            const float* F = &t.F[(size_t) (m * t.R)];
            fs[i] = (float) (invMass * F[0] / a * w * std::exp(-0.5 * l * l * kPatch * kPatch / a));
            pl[i] = (float) ((F[1] + F[2]) / a * w);
            pr[i] = (float) ((F[3] + F[4]) / a * w);
            const double r = l / kK0;
            const float s = (float) (w / std::sqrt(1 + r * r * r) * a2i);  // kOrder = 1.5
            const float* G = &t.G[(size_t) (m * 2 * t.P)];
            for (int k0 = 0; k0 < rows; k0 += 6) {
                float* dst = A + at(k0, i);
                for (int j = 0; j < 6 && k0 + j < rows; ++j) dst[8 * j] = G[k0 + j] * s;
            }
        }
        for (int k = 0; k < padRows / 2; ++k)
            area[k] = k < t.P ? (float) (kScale * kE * kH / 8 * t.area[(size_t) k] * a * a) : 0.0f;
        gram();
        std::memset(y, 0, sizeof y);
        psi = 0; active = false; count = 0; peakV = 0; bloom = 1; pitch = 1;
        window = (int) (0.2 * sr);
    }

    // 減衰 σ = mult (a + c f) + extra (extra は離鍵で止めるとき)。newPitch: 周波数の倍率 (ピッチベンド)。
    // ピッチは時間の伸び縮みとして変える (速度も同じ比、非線形の力は 2 乗)。周波数だけを変えると、動かし続けたときに
    // エネルギーが増え続ける (低いモードとの共振。±24 半音では発散した)
    void setDamping(double a, double c, double mult, double extra = 0, double newPitch = 1)
    {
        const bool bend = (float) newPitch != pitch;
        const double total = bend ? energy() + 0.5 * (double) psi * psi * active : 0.0, up = newPitch / pitch;
        pitch = (float) newPitch;
        const double dt = 1 / sr;
        for (int i = 0; i < modes; ++i) {
            const double f = std::min(freq[i] * newPitch, kTop * sr);
            d[i] *= (float) (f / now[i]);
            now[i] = f;
            // kTop より高くなったモードは消す (ナイキストに近いと非線形の計算が発散する)
            const double s = mult * (a + c * f) + extra + (freq[i] * newPitch > kTop * sr ? 2000.0 : 0.0), w0 = 2 * 3.14159265358979323846 * f;
            const double e = std::exp(-s * dt), sn = std::sin(std::sqrt(std::max(w0 * w0 - s * s, 0.0)) * dt / 2);
            c2[i] = (float) (e * e);
            c1[i] = (float) ((1 - e) * (1 - e) + 4 * e * sn * sn);
            w2[i] = (float) (w0 * w0 * dt * dt);
        }
        if (bend) balance(total * up * up);
    }

    // 非線形の強さの倍率 (0 でなし)。鳴っている間に変えてよい。
    // 変えた瞬間に全体のエネルギー (線形 E + 非線形 V) が変わらないよう、揺れを s 倍にする: E s² + V' s⁴ = E + V。
    // そうしないと、LFO で動かし続けたときに低いモードと共振して増え続ける (直径 2.8m・10Hz で毎秒約 12dB だった)
    void setBloom(float k)
    {
        if (k == bloom) return;
        const bool wake = k > bloom && !active;
        const double total = energy() + 0.5 * (double) psi * psi * active;
        bloom = k;
        if (wake) begin();
        balance(total);
        if (k <= 0) active = false;
    }

    float energy() const  // 線形の部分 (J)
    {
        __m256 e = _mm256_setzero_ps();
        for (int b = 0; b < nv; ++b) {
            const __m256 Q = _mm256_load_ps(q + 8 * b), D = _mm256_load_ps(d + 8 * b);
            e = _mm256_fmadd_ps(D, D, _mm256_fmadd_ps(_mm256_mul_ps(Q, Q), _mm256_load_ps(w2 + 8 * b), e));
        }
        return 0.5f * hsum(e) / invMass;
    }

    // 1 サンプル。force は打点への力 (N)、L・R は収音点の加速度 (サンプル² あたり、×sr² で m/s²)
    void tick(float force, float& L, float& R)
    {
        if (!active && bloom > 0 && force != 0) begin();
        const __m256 F = _mm256_set1_ps(force * pitch);
        for (int b = 0; b < nv; ++b) {
            const int i = 8 * b;
            const __m256 Q = _mm256_load_ps(q + i), D = _mm256_load_ps(d + i);
            __m256 U = _mm256_mul_ps(_mm256_load_ps(fs + i), F);
            U = _mm256_fmadd_ps(_mm256_load_ps(c2 + i), D, _mm256_fnmadd_ps(_mm256_load_ps(c1 + i), Q, U));
            _mm256_store_ps(u + i, U);
            _mm256_store_ps(z + i, _mm256_add_ps(Q, U));
        }
        float hg = 0;
        if (active) hg = nonlinear();
        const __m256 H = _mm256_set1_ps(hg);
        __m256 l = _mm256_setzero_ps(), r = l;
        for (int b = 0; b < nv; ++b) {
            const int i = 8 * b;
            __m256 U = _mm256_load_ps(u + i);
            if (hg != 0) U = _mm256_fnmadd_ps(_mm256_load_ps(g + i), H, U);
            const __m256 dd = _mm256_sub_ps(U, _mm256_load_ps(d + i));
            l = _mm256_fmadd_ps(_mm256_load_ps(pl + i), dd, l);
            r = _mm256_fmadd_ps(_mm256_load_ps(pr + i), dd, r);
            _mm256_store_ps(d + i, U);
            _mm256_store_ps(q + i, _mm256_add_ps(_mm256_load_ps(q + i), U));
        }
        const float o = 1 / (pitch * pitch);  // ベンドで音量を変えない
        L = hsum(l) * o; R = hsum(r) * o;
    }

private:
    double sr = 44100;
    int nv = 0, padRows = 0, count = 0, window = 1;
    float invMass = 0, psi = 0, bloom = 1, peakV = 0, pitch = 1;
    int index[kN] {};
    float weight[kN] {};
    double freq[kN] {}, now[kN] {};               // 周波数 (ベンドなし・今)
    alignas(32) float q[kN] {}, d[kN] {}, u[kN] {}, z[kN] {}, g[kN] {}, c1[kN] {}, c2[kN] {}, w2[kN] {}, fs[kN] {}, pl[kN] {}, pr[kN] {};
    alignas(32) float A[kMaxRows * kN] {};         // [行 6 本の組][8 モードの組][6][8]
    alignas(32) float AAt[kMaxRows * kMaxRows] {};
    alignas(32) float y[kMaxRows] {}, c[kMaxRows] {};
    float area[kMaxRows / 2] {};
    static_assert(kN % 8 == 0 && kMaxRows % 8 == 0 && kMaxRows % 6 == 0);

    static float hsum(__m256 x)
    {
        const __m128 a = _mm_add_ps(_mm256_castps256_ps128(x), _mm256_extractf128_ps(x, 1));
        const __m128 b = _mm_add_ps(a, _mm_movehl_ps(a, a));
        return _mm_cvtss_f32(_mm_add_ss(b, _mm_shuffle_ps(b, b, 1)));
    }
    static int at(int row, int mode) { return row / 6 * 6 * kN + mode / 8 * 48 + row % 6 * 8 + mode % 8; }

    // 周波数順の M 個から使うものを選ぶ。低い kFull 個は全部、上は番号の対数で等間隔 (重み √間隔)。export_gong.pick と同じ
    void choose(int M)
    {
        if (M <= kN) {
            modes = M;
            for (int i = 0; i < M; ++i) { index[i] = i; weight[i] = 1; }
            return;
        }
        modes = kN;
        constexpr int K = kN - kFull;
        int e[K + 1], n = 0;
        for (int i = 0; i <= K; ++i) {
            const int v = (int) std::floor(kFull * std::pow((double) M / kFull, (double) i / K) + 0.5);
            if (n == 0 || v != e[n - 1]) e[n++] = v;
        }
        while (n < K + 1) {
            int best = 0;
            for (int i = 1; i + 1 < n; ++i) if (e[i + 1] - e[i] > e[best + 1] - e[best]) best = i;
            for (int i = n; i > best + 1; --i) e[i] = e[i - 1];
            e[best + 1] = e[best] + (e[best + 2] - e[best]) / 2;
            ++n;
        }
        for (int i = 0; i < kFull; ++i) { index[i] = i; weight[i] = 1; }
        for (int i = 0; i < K; ++i) {
            const double x = i * 0.6180339887498949;
            index[kFull + i] = e[i] + (int) ((x - std::floor(x)) * (e[i + 1] - e[i]));
            weight[kFull + i] = (float) std::sqrt((double) (e[i + 1] - e[i]));
        }
    }

    void gram()
    {
        std::memset(AAt, 0, sizeof AAt);
        for (int r = 0; r < rows; ++r)
            for (int s0 = 0; s0 <= r; s0 += 6) {  // 6 行ずつ (打鍵のときに計算するので速く)
                const float *x = A + at(r, 0), *a = A + at(s0, 0);
                __m256 Y0 = _mm256_setzero_ps(), Y1 = Y0, Y2 = Y0, Y3 = Y0, Y4 = Y0, Y5 = Y0;
                for (int b = 0; b < nv; ++b, x += 48, a += 48) {
                    const __m256 X = _mm256_load_ps(x);
                    Y0 = _mm256_fmadd_ps(X, _mm256_load_ps(a), Y0);      Y1 = _mm256_fmadd_ps(X, _mm256_load_ps(a + 8), Y1);
                    Y2 = _mm256_fmadd_ps(X, _mm256_load_ps(a + 16), Y2); Y3 = _mm256_fmadd_ps(X, _mm256_load_ps(a + 24), Y3);
                    Y4 = _mm256_fmadd_ps(X, _mm256_load_ps(a + 32), Y4); Y5 = _mm256_fmadd_ps(X, _mm256_load_ps(a + 40), Y5);
                }
                const float v[6] = { hsum(Y0), hsum(Y1), hsum(Y2), hsum(Y3), hsum(Y4), hsum(Y5) };
                for (int j = 0; j < 6 && s0 + j <= r; ++j) AAt[r * kMaxRows + s0 + j] = AAt[(s0 + j) * kMaxRows + r] = v[j];
            }
    }

    // 揺れを s 倍にして、全体のエネルギーを total にする (E s² + V s⁴ = total)。ψ は今の揺れから取り直す
    void balance(double total)
    {
        const double E = energy(), V = active ? (double) potential() : 0.0;
        if (E < 1e-15 || !(total > 0)) return;
        const double s2 = 2 * total / (E + std::sqrt(E * E + 4 * V * total));  // V が小さいときに桁落ちしない形
        const float s1 = (float) std::sqrt(s2);
        const __m256 S = _mm256_set1_ps(s1);
        for (int b = 0; b < nv; ++b) {
            _mm256_store_ps(q + 8 * b, _mm256_mul_ps(_mm256_load_ps(q + 8 * b), S));
            _mm256_store_ps(d + 8 * b, _mm256_mul_ps(_mm256_load_ps(d + 8 * b), S));
        }
        for (auto& x : y) x *= s1;
        psi = (float) (std::sqrt(2 * V + 1e-12) * s2);
    }

    // 点の傾き y から V と力の係数 c = ∂V/∂y
    float potential()
    {
        float V = 0;
        for (int p = 0; p < padRows / 2; ++p) {
            const float x = y[2 * p], w = y[2 * p + 1], s2 = x * x + w * w, k = area[p] * bloom * pitch * pitch;
            V += k * s2 * s2;
            c[2 * p] = 4 * k * s2 * x;
            c[2 * p + 1] = 4 * k * s2 * w;
        }
        return V;
    }

    // 非線形の計算を始める (y を今の q から作る)
    void begin()
    {
        slopes(q);
        psi = std::sqrt(2 * potential() + 1e-12f);
        active = true; count = window; peakV = 0;
    }

    void slopes(const float* x)
    {
        for (int r = 0; r < padRows; ++r) {
            __m256 a = _mm256_setzero_ps();
            for (int b = 0; b < nv; ++b) a = _mm256_fmadd_ps(_mm256_load_ps(A + at(r, 8 * b)), _mm256_load_ps(x + 8 * b), a);
            y[r] = hsum(a);
        }
    }

    // 力 g と、次の y を求める。返すのは g にかける大きさ
    float nonlinear()
    {
        const float V = potential(), r = std::sqrt(2 * V + 1e-12f), ir = 1 / r;
        psi += kRelax * (r - psi);
        for (int k = 0; k < padRows; ++k) c[k] *= ir;
        for (int k0 = 0; k0 < padRows; k0 += 6) {
            const float* a = A + k0 * kN;
            const __m256 C0 = _mm256_set1_ps(c[k0]), C1 = _mm256_set1_ps(c[k0 + 1]), C2 = _mm256_set1_ps(c[k0 + 2]),
                         C3 = _mm256_set1_ps(c[k0 + 3]), C4 = _mm256_set1_ps(c[k0 + 4]), C5 = _mm256_set1_ps(c[k0 + 5]);
            __m256 Y0 = _mm256_setzero_ps(), Y1 = Y0, Y2 = Y0, Y3 = Y0, Y4 = Y0, Y5 = Y0;
            for (int b = 0; b < nv; ++b, a += 48) {
                const __m256 Z = _mm256_load_ps(z + 8 * b);
                __m256 G = k0 == 0 ? _mm256_setzero_ps() : _mm256_load_ps(g + 8 * b), X;
                X = _mm256_load_ps(a);      G = _mm256_fmadd_ps(X, C0, G); Y0 = _mm256_fmadd_ps(X, Z, Y0);
                X = _mm256_load_ps(a + 8);  G = _mm256_fmadd_ps(X, C1, G); Y1 = _mm256_fmadd_ps(X, Z, Y1);
                X = _mm256_load_ps(a + 16); G = _mm256_fmadd_ps(X, C2, G); Y2 = _mm256_fmadd_ps(X, Z, Y2);
                X = _mm256_load_ps(a + 24); G = _mm256_fmadd_ps(X, C3, G); Y3 = _mm256_fmadd_ps(X, Z, Y3);
                X = _mm256_load_ps(a + 32); G = _mm256_fmadd_ps(X, C4, G); Y4 = _mm256_fmadd_ps(X, Z, Y4);
                X = _mm256_load_ps(a + 40); G = _mm256_fmadd_ps(X, C5, G); Y5 = _mm256_fmadd_ps(X, Z, Y5);
                _mm256_store_ps(g + 8 * b, G);
            }
            y[k0] = hsum(Y0); y[k0 + 1] = hsum(Y1); y[k0 + 2] = hsum(Y2);
            y[k0 + 3] = hsum(Y3); y[k0 + 4] = hsum(Y4); y[k0 + 5] = hsum(Y5);
        }
        __m256 gg = _mm256_setzero_ps(), gs = gg;
        for (int b = 0; b < nv; ++b) {
            const __m256 G = _mm256_load_ps(g + 8 * b);
            gg = _mm256_fmadd_ps(G, G, gg);
            gs = _mm256_fmadd_ps(G, _mm256_add_ps(_mm256_load_ps(d + 8 * b), _mm256_load_ps(u + 8 * b)), gs);
        }
        const float Gm = hsum(gg) * invMass;
        const float s = (hsum(gs) - Gm * psi) / (1 + Gm / 4);
        const float hg = invMass * (psi + 0.25f * s);
        psi += 0.5f * s;
        for (int k = 0; k < padRows; ++k) {
            __m256 t = _mm256_setzero_ps();
            for (int j = 0; j < kMaxRows; j += 8) t = _mm256_fmadd_ps(_mm256_load_ps(AAt + k * kMaxRows + j), _mm256_load_ps(c + j), t);
            y[k] -= hg * hsum(t);
        }
        peakV = std::max(peakV, V);
        if (--count <= 0) {
            if (peakV <= quiet * energy()) active = false;
            count = window; peakV = 0;
        }
        return hg;
    }
};

}  // namespace bz16
