// BZ-16: 地面 (角材 2 本) に置いた鉄筋の束をハンマーで叩く音。python/rebar/bundle.py と同じ計算 (たるんだ結束の場合だけ)。音源では plugin/Source/RebarSection.h が使う。
//
// 鉄筋 1 本 = 曲げ 2 向き × モード。隣どうしは「押すときだけ」の点の接触 (ヘルツ F = K δ^1.5 と摩擦)。
// 速くするための並べ方: [モード][鉄筋 × 向き] と [点][鉄筋 × 向き]。横に足し合わせる計算がないので、8 本ずつ同時に進む。
// 位置は「倍精度の基準 + 単精度のずれ」で持ち、kRebase サンプルごとに基準を取り直す。単精度だけでは、接触のめり込み (約 0.1µm) に
// 比べて鉄筋の位置 (約 1mm) が大きすぎ、丸めの雑音が静かな束を −64dB で鳴らし続けた。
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

struct BundleTable {
    int R = 0, M = 0, P = 0, pairs = 0, low = 0, ties = 0, hitRod = 0, hitPoint = 0;
    float mass = 0, kt = 0, ct = 0, slack = 0, mu = 0, vs = 0, Kc = 0, beta = 0, hammer = 0;
    std::vector<float> w, sig, Lr, Li, Rr, Ri, q;           // [鉄筋][向き][モード]
    std::vector<float> phi, pair, nrm, gap, lowRod, lowGap, tie, rad;

    bool load(const void* data, size_t bytes)
    {
        const char* p = static_cast<const char*>(data);
        if (bytes < 72 || std::memcmp(p, "RBR1", 4) != 0) return false;
        int32_t h[8];
        std::memcpy(h, p + 4, 32);
        R = h[0]; M = h[1]; P = h[2]; pairs = h[3]; low = h[4]; ties = h[5]; hitRod = h[6]; hitPoint = h[7];
        if (R < 1 || R > 20 || M < 3 || M > 72 || P < 1 || P > 16 || pairs < 0 || pairs > 48 || low < 0 || low > R || ties < 0 || ties > P
            || hitRod < 0 || hitRod >= R || hitPoint < 0 || hitPoint >= P) return false;
        const size_t rm = (size_t) (R * 2 * M), np = (size_t) P, k = (size_t) pairs, l = (size_t) low;
        if (bytes != 36 + 4 * (9 + 7 * rm + np * (size_t) M + 4 * k + k * np + l + l * np + (size_t) ties + 2 * (size_t) R)) return false;
        p += 36;
        for (float* f : { &mass, &kt, &ct, &slack, &mu, &vs, &Kc, &beta, &hammer }) { std::memcpy(f, p, 4); p += 4; }
        auto take = [&p](std::vector<float>& v, size_t n) { v.resize(n); if (n) std::memcpy(v.data(), p, 4 * n); p += 4 * n; };
        for (auto* v : { &w, &sig, &Lr, &Li, &Rr, &Ri, &q }) take(*v, rm);
        take(phi, np * (size_t) M); take(pair, 2 * k); take(nrm, 2 * k); take(gap, k * np);
        take(lowRod, l); take(lowGap, l * np); take(tie, (size_t) ties); take(rad, 2 * (size_t) R);
        for (float x : pair) if (!(x >= 0 && x < R)) return false;
        for (float x : lowRod) if (!(x >= 0 && x < R)) return false;
        for (float x : tie) if (!(x >= 0 && x < P)) return false;
        return true;
    }
};

class BundleVoice {
public:
    static constexpr int kCh = 40, kModes = 72, kPts = 16, kPairs = 48;  // 鉄筋 20 本 × 向き 2
    static constexpr int kRebase = 1024, kStillCount = 9;                 // 基準を取り直す間隔、止めるまでの回数 (約 0.2 秒)
    static constexpr float kStill = 3e-6f;                                // 出力の揺れがこれより小さければ止まったとみなす (強い打撃の約 −90dB)
    bool awake = false;                                                   // 計算しているか
    int contacts = 0;                                                     // 直前のサンプルで当たっていた点の数
    float ground = 0;                                                     // 地面を押す力 (N)。止まっている間は最後の値

    void start(const BundleTable& t, double sampleRate)
    {
        R = t.R; M = Mn = t.M; P = t.P; nv = (2 * R + 7) / 8; np = (t.pairs + 7) / 8; low = t.low;
        hitCh = 2 * t.hitRod; hitP = t.hitPoint;
        rate = sampleRate; rodMass = t.mass; dmp = 1;
        slack = t.slack; side = 1e9f; extra = 0; kt = t.kt; ct = t.ct; mu = t.mu; vs = t.vs; Kc = t.Kc; beta = t.beta; mass = t.hammer;
        for (auto* a : { q, v, A, B, C, D, W, Lr, Li, Rr, Ri }) std::memset(a, 0, sizeof q);
        std::memset(phi, 0, sizeof phi);
        for (int c = 0; c < 2 * R; ++c)
            for (int m = 0; m < M; ++m) {
                const size_t k = (size_t) (c * M + m); const int i = m * kCh + c;
                ref[i] = t.q[k]; w0[i] = m < 2 ? 0 : t.w[k]; s0[i] = t.sig[k];
                if (m >= 2) { W[i] = (float) t.w[k]; Lr[i] = t.Lr[k]; Li[i] = (float) (t.Li[k] * t.w[k]); Rr[i] = t.Rr[k]; Ri[i] = (float) (t.Ri[k] * t.w[k]); }
            }
        for (int p = 0; p < P; ++p) for (int m = 0; m < M; ++m) phi[m][p] = t.phi[(size_t) (p * M + m)];
        for (int k = 0; k < kPairs; ++k) {
            const bool on = k < t.pairs;
            pi[k] = on ? 2 * (int) t.pair[(size_t) (2 * k)] : 0; pj[k] = on ? 2 * (int) t.pair[(size_t) (2 * k + 1)] : 0;
            ny[k] = on ? t.nrm[(size_t) (2 * k)] : 0; nz[k] = on ? t.nrm[(size_t) (2 * k + 1)] : 0;
            for (int p = 0; p < P; ++p) gap0[p][k] = on ? t.gap[(size_t) (k * P + p)] : 1e9f;
        }
        for (int g = 0; g < low; ++g) {
            lowCh[g] = 2 * (int) t.lowRod[(size_t) g];
            for (int p = 0; p < P; ++p) lowGap0[p][g] = t.lowGap[(size_t) (g * P + p)];
        }
        for (bool& x : tied) x = false;
        for (float x : t.tie) tied[(int) x] = true;
        for (int c = 0; c < 2 * R; ++c) rad[c] = t.rad[(size_t) c];
        struck = 2; awake = false; count = still = 0; zh = 0;
        loL = loR = 1e9f; hiL = hiR = -1e9f;
        coefs(1);
        rebase();
        holdL = refL; holdR = refR;
    }

    // 減衰 σ = (a + π η f + b f²)·inv と、音程の倍率 (時間の進み方。束の位置もエネルギーも変わらない)。
    // 全部のモードの係数を作り直すので、サンプルごとには呼ばないこと
    void setDamping(double a, double eta, double b, double inv, double pitch)
    {
        for (int m = 2; m < M; ++m)
            for (int c = 0; c < 2 * R; ++c) {
                const int i = m * kCh + c;
                const double f = w0[i] / 6.283185307179586;
                s0[i] = (a + 3.141592653589793 * eta * f + b * f * f) * inv;
            }
        coefs(pitch);
        rebase();
    }
    void setMute(double sigma) { dmp = (float) std::exp(-sigma / rate); }  // 全部の動きに足す減衰 (離鍵のミュート・落ち着かせるとき)
    // 結束のたるみ (m)。out: 外向き (負なら締め付ける)、side: 束の中心のまわりの向き。
    // 摩擦はゆっくりした滑りを止めきれないので、side がないと外側の鉄筋が何秒もかけて滑り落ち、束が崩れる
    // more: 初めから結束してある点のほかの点にも、この割合の強さの結束を足す (0 なら足さない)
    void setSlack(float out, float sideways, float more) { slack = out; side = sideways; extra = more; }
    double farthest() const  // 並べた位置からいちばん離れた鉄筋のずれ (m)
    {
        double x = 0;
        for (int c = 0; c < 2 * R; ++c) x = std::max(x, std::fabs(ref[c] + q[c]));
        return x;
    }
    void setHammer(float kg, float stiffness)
    {
        mass = kg; Kh = stiffness;
        kHam = 0.7f / (0.7f / kOne[hitP] + dt * dt / mass);
    }
    void quietOutput(float& L, float& Rt) const { L = refL; Rt = refR; }    // 落ち着いているときの出力 (自重のたわみの分)
    void wake() { awake = true; still = 0; }
    // 落ち着いた位置を書き出す ([鉄筋][向き][モード]、rebarrest 用)
    void position(std::vector<double>& out) const
    {
        out.resize((size_t) (2 * R * M));
        for (int c = 0; c < 2 * R; ++c) for (int m = 0; m < M; ++m) out[(size_t) (c * M + m)] = ref[m * kCh + c] + q[m * kCh + c];
    }

    // ハンマーを、今の鉄筋の表面から速さ vel (m/s) で当てる。鳴っている間に何度叩いてもよい
    void hit(float vel)
    {
        zh = shift();
        vh = -vel; struck = 0; away = 0;
        awake = true; still = 0;
    }

    void tick(float& L, float& Rt)
    {
        if (!awake) { L = holdL; Rt = holdR; return; }
        const __m256 damp = _mm256_set1_ps(dmp);
        for (int m = 0; m < Mn; ++m)
            for (int c = 0; c < nv; ++c) {
                const int i = m * kCh + 8 * c;
                const __m256 a = _mm256_load_ps(q + i), b = _mm256_load_ps(v + i);
                _mm256_store_ps(q + i, _mm256_fmadd_ps(_mm256_load_ps(A + i), a, _mm256_fmadd_ps(_mm256_load_ps(B + i), b, _mm256_load_ps(kq + i))));
                _mm256_store_ps(v + i, _mm256_mul_ps(damp, _mm256_fmsub_ps(_mm256_load_ps(C + i), b, _mm256_fmadd_ps(_mm256_load_ps(D + i), a, _mm256_load_ps(kv + i)))));
            }
        contacts = 0; ground = 0;
        project();
        std::memset(F, 0, sizeof F);
        for (bool& x : touched) x = false;
        for (int p = 0; p < P; ++p) rods(p);
        for (int p = 0; p < P; ++p) floor(p);
        for (int p = 0; p < P; ++p) if (tied[p] || extra > 0) band(p, tied[p] ? kt : kt * extra);
        if (struck < 2) hammer();
        push();
        for (int c = 1; c < 2 * R; c += 2) v[c] -= 9.81f * dt;             // 重力
        __m256 l = _mm256_setzero_ps(), r = l;
        for (int i = 2 * kCh; i < Mn * kCh; i += 8) {
            if (i % kCh >= 8 * nv) continue;
            const __m256 a = _mm256_load_ps(v + i), b = _mm256_load_ps(q + i);
            l = _mm256_fmadd_ps(_mm256_load_ps(Lr + i), a, _mm256_fmadd_ps(_mm256_load_ps(Li + i), b, l));
            r = _mm256_fmadd_ps(_mm256_load_ps(Rr + i), a, _mm256_fmadd_ps(_mm256_load_ps(Ri + i), b, r));
        }
        L = holdL = hsum(l) + refL; Rt = holdR = hsum(r) + refR;
        loR = std::min(loR, Rt); hiR = std::max(hiR, Rt); loL = std::min(loL, L); hiL = std::max(hiL, L);
        if (++count >= kRebase) {
            rebase();
            still = struck == 2 && std::max(hiL - loL, hiR - loR) < kStill ? still + 1 : 0;
            if (still >= kStillCount) { awake = false; std::memset(v, 0, sizeof v); }
            count = 0; loL = loR = 1e9f; hiL = hiR = -1e9f;
        }
    }

    double energy() const  // 曲げの分 (J)。自重のたわみも入る
    {
        double e = 0;
        for (int i = 2 * kCh; i < M * kCh; ++i) e += (double) v[i] * v[i] + W[i] * (ref[i] + q[i]) * W[i] * (ref[i] + q[i]);
        return 0.5 * e * dt / invm;
    }

private:
    int R = 0, M = 0, Mn = 0, P = 0, nv = 0, np = 0, low = 0, hitCh = 0, hitP = 0, struck = 2;
    float kPair[kPts] {}, kOne[kPts] {}, kHam = 1e9f;
    double rate = 44100, rodMass = 1;
    float dmp = 1, Kh = 2e9f, dt = 0, invm = 0, slack = 0, side = 1e9f, extra = 0, kt = 0, ct = 0, mu = 0, vs = 0, Kc = 0, beta = 0, mass = 1, zh = 0, vh = 0, away = 0;
    alignas(32) float q[kModes * kCh] {}, v[kModes * kCh] {}, A[kModes * kCh] {}, B[kModes * kCh] {}, C[kModes * kCh] {}, D[kModes * kCh] {},
        W[kModes * kCh] {}, Lr[kModes * kCh] {}, Li[kModes * kCh] {}, Rr[kModes * kCh] {}, Ri[kModes * kCh] {};
    alignas(32) float u[kPts][kCh] {}, du[kPts][kCh] {}, F[kPts][kCh] {}, gap[kPts][kPairs] {}, ny[kPairs] {}, nz[kPairs] {};
    alignas(32) int pi[kPairs] {}, pj[kPairs] {};
    double w0[kModes * kCh] {}, s0[kModes * kCh] {};
    double ref[kModes * kCh] {}, Ad[kModes * kCh] {}, Dd[kModes * kCh] {}, gap0[kPts][kPairs] {}, lowGap0[kPts][kCh / 2] {}, u0[kCh] {};
    alignas(32) float kq[kModes * kCh] {}, kv[kModes * kCh] {}, tie0[kPts][kCh] {}, tieS[kPts][kCh] {};
    float refL = 0, refR = 0, holdL = 0, holdR = 0, loL = 1e9f, hiL = -1e9f, loR = 1e9f, hiR = -1e9f;
    int count = 0, still = 0;
    float phi[kModes][kPts] {}, lowGap[kPts][kCh / 2] {}, rad[kCh] {};
    int lowCh[kCh / 2] {};
    bool tied[kPts] {};
    bool touched[kPts] {};

    static float hsum(__m256 x)
    {
        const __m128 a = _mm_add_ps(_mm256_castps256_ps128(x), _mm256_extractf128_ps(x, 1)), b = _mm_add_ps(a, _mm_movehl_ps(a, a));
        return _mm_cvtss_f32(_mm_add_ss(b, _mm_shuffle_ps(b, b, 1)));
    }

    // 係数。サンプルレートの 0.45 倍より高くなるモードは止める (動きを 0 にして、位置だけ残す)
    void coefs(double pitch)
    {
        const double h = pitch / rate;
        dt = (float) h; invm = (float) (h / rodMass);
        for (int c = 0; c < 2 * R; ++c)
            for (int m = 0; m < M; ++m) {
                const int i = m * kCh + c;
                if (m < 2) { A[i] = 1; B[i] = dt; C[i] = (float) std::exp(-h); D[i] = 0; Ad[i] = 1; Dd[i] = 0; continue; }  // 剛体の動き
                const double w = w0[i], e = std::exp(-s0[i] * h), co = e * std::cos(w * h), s = e * std::sin(w * h);
                A[i] = C[i] = (float) co; Ad[i] = co; Dd[i] = s * w;
                B[i] = (float) (s / w); D[i] = (float) (s * w);
            }
        int n = M;
        while (n > 3 && w0[(n - 1) * kCh] * h > 2.83) --n;
        for (int i = std::min(n, Mn) * kCh; i < M * kCh; ++i) v[i] = 0;
        Mn = n;
        // 点ごとの、接触の硬さの上限。1 サンプルの間に跳ね返りきってしまう硬さだと発散する (硬いハンマー・大きく上げた音程)
        for (int p = 0; p < P; ++p) {
            double s = 0;
            for (int m = 0; m < Mn; ++m) s += (double) phi[m][p] * phi[m][p];
            const double w = s / rodMass * h * h;                          // 1 N で 1 サンプルの間に動く量
            kPair[p] = (float) (0.35 / w); kOne[p] = (float) (0.7 / w);
        }
        kHam = (float) (0.7 / (0.7 / kOne[hitP] + h * h / mass));
    }

    // 今の位置を基準にして、すき間などを基準からの値に直す
    void rebase()
    {
        zh -= shift();
        double l = 0, r = 0;
        for (int i = 0; i < M * kCh; ++i) {
            ref[i] += q[i]; q[i] = 0;
            kq[i] = (float) ((Ad[i] - 1) * ref[i]); kv[i] = (float) (Dd[i] * ref[i]);
            l += Li[i] * ref[i]; r += Ri[i] * ref[i];
        }
        refL = (float) l; refR = (float) r;
        for (int p = 0; p < P; ++p) {
            for (double& x : u0) x = 0;
            for (int m = 0; m < M; ++m) for (int c = 0; c < 2 * R; ++c) u0[c] += (double) phi[m][p] * ref[m * kCh + c];
            for (int k = 0; k < 8 * np; ++k)
                gap[p][k] = (float) (gap0[p][k] - (u0[pi[k]] - u0[pj[k]]) * ny[k] - (u0[pi[k] + 1] - u0[pj[k] + 1]) * nz[k]);
            for (int g = 0; g < low; ++g) lowGap[p][g] = (float) (lowGap0[p][g] + u0[lowCh[g] + 1]);
            double a = 0, b = 0;
            for (int c = 0; c < 2 * R; c += 2) { a += u0[c] / R; b += u0[c + 1] / R; }
            for (int c = 0; c < 2 * R; c += 2) tie0[p][c] = (float) ((u0[c] - a) * rad[c] + (u0[c + 1] - b) * rad[c + 1]);
            for (int c = 0; c < 2 * R; c += 2) tieS[p][c] = (float) ((u0[c + 1] - b) * rad[c] - (u0[c] - a) * rad[c + 1]);
        }
    }

    float shift() const  // 叩く点の、基準からのずれ
    {
        double x = 0;
        for (int m = 0; m < Mn; ++m) x += (double) phi[m][hitP] * q[m * kCh + hitCh + 1];
        return (float) x;
    }

    // モード → 点の変位と速さ。列 (鉄筋 4 本分) ごとに 4 点ずつ、和をレジスターに置いたまま進む
    void project()
    {
        for (int c = 0; c < nv; ++c)
            for (int p = 0; p < P; p += 4) {
                __m256 x0 = _mm256_setzero_ps(), x1 = x0, x2 = x0, x3 = x0, y0 = x0, y1 = x0, y2 = x0, y3 = x0;
                for (int m = 0; m < Mn; ++m) {
                    const __m256 a = _mm256_load_ps(q + m * kCh + 8 * c), b = _mm256_load_ps(v + m * kCh + 8 * c);
                    const float* f = phi[m] + p;
                    __m256 g = _mm256_broadcast_ss(f);
                    x0 = _mm256_fmadd_ps(g, a, x0); y0 = _mm256_fmadd_ps(g, b, y0); g = _mm256_broadcast_ss(f + 1);
                    x1 = _mm256_fmadd_ps(g, a, x1); y1 = _mm256_fmadd_ps(g, b, y1); g = _mm256_broadcast_ss(f + 2);
                    x2 = _mm256_fmadd_ps(g, a, x2); y2 = _mm256_fmadd_ps(g, b, y2); g = _mm256_broadcast_ss(f + 3);
                    x3 = _mm256_fmadd_ps(g, a, x3); y3 = _mm256_fmadd_ps(g, b, y3);
                }
                _mm256_store_ps(u[p] + 8 * c, x0); _mm256_store_ps(u[p + 1] + 8 * c, x1); _mm256_store_ps(u[p + 2] + 8 * c, x2); _mm256_store_ps(u[p + 3] + 8 * c, x3);
                _mm256_store_ps(du[p] + 8 * c, y0); _mm256_store_ps(du[p + 1] + 8 * c, y1); _mm256_store_ps(du[p + 2] + 8 * c, y2); _mm256_store_ps(du[p + 3] + 8 * c, y3);
            }
    }

    void push()  // 点の力 → モード
    {
        const __m256 k = _mm256_set1_ps(invm);
        for (int p = 0; p < P; p += 4) {
            if (!(touched[p] || touched[p + 1] || touched[p + 2] || touched[p + 3])) continue;
            for (int c = 0; c < nv; ++c) {
                const __m256 f0 = _mm256_mul_ps(_mm256_load_ps(F[p] + 8 * c), k), f1 = _mm256_mul_ps(_mm256_load_ps(F[p + 1] + 8 * c), k),
                             f2 = _mm256_mul_ps(_mm256_load_ps(F[p + 2] + 8 * c), k), f3 = _mm256_mul_ps(_mm256_load_ps(F[p + 3] + 8 * c), k);
                for (int m = 0; m < Mn; ++m) {
                    float* x = v + m * kCh + 8 * c;
                    const float* f = phi[m] + p;
                    __m256 y = _mm256_fmadd_ps(_mm256_broadcast_ss(f), f0, _mm256_load_ps(x));
                    y = _mm256_fmadd_ps(_mm256_broadcast_ss(f + 1), f1, y);
                    y = _mm256_fmadd_ps(_mm256_broadcast_ss(f + 2), f2, y);
                    _mm256_store_ps(x, _mm256_fmadd_ps(_mm256_broadcast_ss(f + 3), f3, y));
                }
            }
        }
    }

    void rods(int p)  // 鉄筋どうし。当たっている組だけを 1 つずつ計算する
    {
        const float *U = u[p], *V = du[p];
        for (int k0 = 0; k0 < np; ++k0) {
            const int k = 8 * k0;
            const __m256i I = _mm256_load_si256((const __m256i*) (pi + k)), J = _mm256_load_si256((const __m256i*) (pj + k));
            const __m256 y = _mm256_sub_ps(_mm256_i32gather_ps(U, I, 4), _mm256_i32gather_ps(U, J, 4));
            const __m256 z = _mm256_sub_ps(_mm256_i32gather_ps(U + 1, I, 4), _mm256_i32gather_ps(U + 1, J, 4));
            const __m256 d = _mm256_fmadd_ps(y, _mm256_load_ps(ny + k), _mm256_fmsub_ps(z, _mm256_load_ps(nz + k), _mm256_load_ps(gap[p] + k)));
            const int on = _mm256_movemask_ps(_mm256_cmp_ps(d, _mm256_setzero_ps(), _CMP_GT_OQ));
            if (!on) continue;
            touched[p] = true;
            alignas(32) float de[8];
            _mm256_store_ps(de, d);
            for (int j = 0; j < 8; ++j) {
                if (!(on >> j & 1)) continue;
                const int a = pi[k + j], b = pj[k + j];
                const float n0 = ny[k + j], n1 = nz[k + j], v0 = V[a] - V[b], v1 = V[a + 1] - V[b + 1];
                const float f = de[j] * std::min(kPair[p], Kc * std::sqrt(de[j])) * std::max(0.0f, 1 + beta * (v0 * n0 + v1 * n1));
                const float vt = v1 * n0 - v0 * n1, ft = mu * f * vt / (std::fabs(vt) + vs);
                const float f0 = f * n0 - ft * n1, f1 = f * n1 + ft * n0;
                F[p][a] -= f0; F[p][a + 1] -= f1; F[p][b] += f0; F[p][b + 1] += f1;
                ++contacts;
            }
        }
    }

    void floor(int p)
    {
        for (int g = 0; g < low; ++g) {
            const int c = lowCh[g];
            const float de = -u[p][c + 1] - lowGap[p][g];
            if (de <= 0) continue;
            const float f = std::min(kOne[p], 2e7f) * de * std::max(0.0f, 1 - 3 * du[p][c + 1]);
            F[p][c + 1] += f; F[p][c] -= 0.5f * f * du[p][c] / (std::fabs(du[p][c]) + vs);
            ground += f; touched[p] = true;
        }
    }

    void band(int p, float stiff)  // たるんだ結束: 外へ slack より広がったとき・横へ side よりずれたときだけ引く
    {
        float x0 = 0, x1 = 0, v0 = 0, v1 = 0;
        for (int c = 0; c < 2 * R; c += 2) { x0 += u[p][c]; x1 += u[p][c + 1]; v0 += du[p][c]; v1 += du[p][c + 1]; }
        float sy = 0, sz = 0;                                              // 引いた力の和 (反作用を全部の鉄筋に分ける)
        x0 /= (float) R; x1 /= (float) R; v0 /= (float) R; v1 /= (float) R;
        for (int c = 0; c < 2 * R; c += 2) {
            const float y = (u[p][c + 1] - x1) * rad[c] - (u[p][c] - x0) * rad[c + 1] + tieS[p][c], over = std::fabs(y) - side;
            if (over > 0) {
                const float s = y > 0 ? 1.0f : -1.0f, w = (du[p][c + 1] - v1) * rad[c] - (du[p][c] - v0) * rad[c + 1];
                const float f = s * std::max(0.0f, stiff * over + ct * w * s);
                F[p][c] += f * rad[c + 1]; F[p][c + 1] -= f * rad[c]; sy -= f * rad[c + 1]; sz += f * rad[c]; touched[p] = true;
            }
            const float x = (u[p][c] - x0) * rad[c] + (u[p][c + 1] - x1) * rad[c + 1] + tie0[p][c] - slack;
            if (x <= 0) continue;
            const float f = std::max(0.0f, stiff * x + ct * ((du[p][c] - v0) * rad[c] + (du[p][c + 1] - v1) * rad[c + 1]));
            F[p][c] -= f * rad[c]; F[p][c + 1] -= f * rad[c + 1]; sy += f * rad[c]; sz += f * rad[c + 1]; touched[p] = true;
        }
        if (sy != 0 || sz != 0) for (int c = 0; c < 2 * R; c += 2) { F[p][c] += sy / (float) R; F[p][c + 1] += sz / (float) R; }
    }

    void hammer()
    {
        zh += dt * vh;
        const float de = u[hitP][hitCh + 1] - zh;
        if (de > 0) {
            const float f = de * std::min(kHam, Kh * std::sqrt(de)) * std::max(0.0f, 1 + 0.15f * (du[hitP][hitCh + 1] - vh));
            F[hitP][hitCh + 1] -= f; F[hitP][hitCh] += 0.15f * f;
            vh += dt * f / mass; struck = 1; away = 0; touched[hitP] = true;
        } else if (struck && (away += dt) > 0.01f) struck = 2;             // 離れて 10ms たったらハンマーを引く
    }
};

}  // namespace bz16
