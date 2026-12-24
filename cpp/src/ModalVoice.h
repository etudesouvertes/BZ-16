// BZ-16: 1ボイス分のモード系。弓 (Bilbao の摩擦曲線、接点でスカラー Newton 法) と
// マレット (打点への力) を同時に加えられる。python/reference.py の modal_sim と同じ計算。
//
// 各モード: q'' + 2σ q' + ω² q = φ_b F_bow + φ_s F_mallet  (半陰的オイラー)
// 形状パラメータ (ω, σ, φ) は setShape でブロックごとに差し替える。モードの状態 (q, v) は保つ。
#pragma once
#ifdef _MSC_VER
#pragma warning(disable : 4324)  // alignas によるパディングは意図どおり
#endif
#include <algorithm>
#include <cmath>
#include <limits>
#include <type_traits>
#if defined(__AVX2__)
#include <immintrin.h>
#endif

namespace bz16 {

constexpr int kMaxModes = 80;  // 8 の倍数 (ドラムヘッドが 80、ほかは 40)
constexpr int kDrivenModes = 40;  // 弓・フィードバックで使うモード数の上限 (80 にしても音は変わらず、負荷だけ増えた)
constexpr int kMaxSnare = 8;

template <typename T>
struct ModalVoice {
#if defined(__AVX2__)
    // float は全モードのループを AVX2 で 8 モードずつ (2026-12-13)。配列は kMaxModes (8 の倍数) まであり、
    // nm より先の係数は 0 (setShape で埋める) なので、q・v も 0 のまま。和の順番が変わるので、以前の音とバイト単位では一致しない
    static constexpr bool kVec = std::is_same_v<T, float>;
    static float hsum(__m256 x)
    {
        const __m128 a = _mm_add_ps(_mm256_castps256_ps128(x), _mm256_extractf128_ps(x, 1));
        const __m128 b = _mm_add_ps(a, _mm_movehl_ps(a, a));
        return _mm_cvtss_f32(_mm_add_ss(b, _mm_shuffle_ps(b, b, 1)));
    }
    // Σ a_i b_i (8 個ずつ切り上げ)
    float dot8(const float* a, const float* b) const
    {
        __m256 acc = _mm256_setzero_ps();
        for (int i = 0; i < nm; i += 8) acc = _mm256_fmadd_ps(_mm256_load_ps(a + i), _mm256_load_ps(b + i), acc);
        return hsum(acc);
    }
#else
    static constexpr bool kVec = false;
#endif
    struct PI {
        int target = -1;
        bool enabled = false;
        T setpoint = T(0.1), kp = T(0.5), ki = T(4.0), mMin = T(0.5), mMax = T(2.0);
    };

    int nm = 0;
    T dt = 0, a = T(100), s2a = 0;
    int ctrlBlock = 882;  // 10ms (88.2kHz)

    alignas(32) T q[kMaxModes] {};
    alignas(32) T v[kMaxModes] {};
    alignas(32) T vt[kMaxModes] {};
    // ブロックごとの係数
    alignas(32) T w2[kMaxModes] {};    // ω²
    alignas(32) T c1[kMaxModes] {};    // (1 - σdt) / (1 + σdt)
    alignas(32) T c2[kMaxModes] {};    // ω² dt / (1 + σdt)
    alignas(32) T dinv[kMaxModes] {};  // 1 / (1 + σdt)
    alignas(32) T phb[kMaxModes] {};
    alignas(32) T phbd[kMaxModes] {};  // φ_b / (1 + σdt)
    alignas(32) T phsd[kMaxModes] {};  // φ_s / (1 + σdt)
    alignas(32) T phs[kMaxModes] {};   // φ_s (打点の変位・速度を求める用)
    alignas(32) T php[kMaxModes] {};
    alignas(32) T php2[kMaxModes] {};  // 2つ目の収音点 (ステレオの右)
    T y2 = 0;                          // 直前の tick での2つ目の収音点の速度
    // 全モードを結ぶ階数 1 の剛性 (ドラムヘッドの胴の中の空気): モード i に −pk_i Σ pk_j q_j の力。kOn = false なら使わない
    alignas(32) T pk[kMaxModes] {};
    alignas(32) T pkd[kMaxModes] {};   // pk / (1 + σdt)
    bool kOn = false;
    // 響き線 (ドラムヘッド): 膜の下の snN 点に、質量 snM・ばね snK (静止位置 snRest)・減衰 snC の線。
    // 線が膜より上に出た分 δ だけ接触の力 snKc·δ (δ > 0 のときだけ) が膜を押し上げ、線を押し下げる。
    // 1 点ずつ陰的に解く (その点の自分の項だけ。点どうしの結び付きはそのサンプルの中では陽的: 全点の変位を先に求めてから力を足す)。
    // 変位はモードごとに 8 点まとめて足す (snPhiT、AVX で 8 点を同時に)。snN = 0 なら使わない
    int snN = 0;
    // 線とぶつかるのは低い 40 モードだけ (ドラムヘッドを 80 モードにしたとき、全部では 16 音で +20% 重くなった。ザラつきは線の側の音)
    static constexpr int kSnareModes = 40;
    int snNm = 0;
    alignas(32) T snPhi[kMaxSnare][kMaxModes] {};
    alignas(32) T snPhiD[kMaxSnare][kMaxModes] {};  // φ / (1 + σdt)
    alignas(32) T snPhiT[kMaxModes][kMaxSnare] {};  // snPhi の転置 (モードごとに 8 点。使わない点は 0)
    T snG[kMaxSnare] {};                             // Σ φ² dt² / (1 + σdt)
    T snY[kMaxSnare] {}, snV[kMaxSnare] {};          // 線の変位・速度
    T snM = 1, snK = 0, snC = 0, snKc = 0, snRest = 0;
    T snPen = 0;                                     // 試験用: 接触の力の最大
    T snOut = 0;                                     // 線と膜の速度の差の和 (離れてぶつかる音。膜と一緒に動いている間は 0)
    T g = 0;  // Σ φ_b² dt / (1 + σdt)
    T gs = 0; // Σ φ_s² dt² / (1 + σdt): 打点に力 F を加えたときの、1 サンプル後の打点の変位の増え方 (変位 = 自由な変位 + gs·F)

    // 弓の状態
    T vr = 0, mult = 1, integ = 0;
    PI pi;
    int sampleCount = 0;

    void prepare(int numModes, double sampleRate, double friction = 100.0)
    {
        nm = numModes;
        dt = T(1.0 / sampleRate);
        a = T(friction);
        s2a = std::sqrt(T(2) * a);
        ctrlBlock = int(0.01 * sampleRate);
        reset();
    }

    void reset()
    {
        std::fill(q, q + kMaxModes, T(0));
        std::fill(v, v + kMaxModes, T(0));
        vr = 0; mult = 1; integ = 0; sampleCount = 0;
    }

    template <typename S>
    void setShape(const S* w, const S* sig, const S* phB, const S* phP, const S* phS, const S* phP2 = nullptr, const S* phK = nullptr)
    {
        kOn = phK != nullptr;
        T gg = 0, ggs = 0;
        for (int i = 0; i < nm; ++i) {
            const T s = T(sig[i]), ww = T(w[i]);
            const T di = T(1) / (T(1) + s * dt);
            w2[i] = ww * ww;
            dinv[i] = di;
            c1[i] = (T(1) - s * dt) * di;
            c2[i] = ww * ww * dt * di;
            phb[i] = T(phB[i]);
            phbd[i] = T(phB[i]) * di;
            phsd[i] = T(phS[i]) * di;
            phs[i] = T(phS[i]);
            php[i] = T(phP[i]);
            php2[i] = phP2 ? T(phP2[i]) : T(0);
            pk[i] = phK ? T(phK[i]) : T(0);
            pkd[i] = pk[i] * di;
            gg += T(phB[i]) * T(phB[i]) * dt * di;
            ggs += T(phS[i]) * T(phS[i]) * dt * dt * di;
        }
        g = gg;
        gs = ggs;
        // 8 個ずつ切り上げて回すので、nm より先の係数を 0 にしておく
        for (int i = nm; i < kMaxModes; ++i) {
            w2[i] = dinv[i] = c1[i] = c2[i] = phb[i] = phbd[i] = phsd[i] = phs[i] = php[i] = php2[i] = pk[i] = pkd[i] = T(0);
            q[i] = v[i] = vt[i] = T(0);
        }
    }

    // 1サンプル進める。Fb: 弓圧 (0 なら弓なし)、vb: 弓速、Fm: マレットの力。戻り値は収音点の速度。
    // energy が非 null なら、制御ブロックの末尾でモードエネルギーを書き込み true を返す。
    // Fd: 弓の位置に加える外力 (フィードバック駆動用、既定 0)
    T tick(T Fb, T vb, T Fm, T* energy = nullptr, bool* wroteEnergy = nullptr, T Fd = 0)
    {
        const T fmdt = Fm * dt, fddt = Fd * dt;
        T vfree = 0;
#if defined(__AVX2__)
        if constexpr (kVec) {
            const __m256 fm = _mm256_set1_ps(fmdt), fd = _mm256_set1_ps(fddt);
            __m256 acc = _mm256_setzero_ps();
            if (kOn) {
                const __m256 fk = _mm256_set1_ps(-kettleVolume() * dt);
                for (int i = 0; i < nm; i += 8) {
                    __m256 x = _mm256_fnmadd_ps(_mm256_load_ps(c2 + i), _mm256_load_ps(q + i), _mm256_mul_ps(_mm256_load_ps(v + i), _mm256_load_ps(c1 + i)));
                    x = _mm256_fmadd_ps(_mm256_load_ps(phsd + i), fm, x);
                    x = _mm256_fmadd_ps(_mm256_load_ps(phbd + i), fd, x);
                    x = _mm256_fmadd_ps(_mm256_load_ps(pkd + i), fk, x);
                    _mm256_store_ps(vt + i, x);
                    acc = _mm256_fmadd_ps(_mm256_load_ps(phb + i), x, acc);
                }
            } else {
                for (int i = 0; i < nm; i += 8) {
                    __m256 x = _mm256_fnmadd_ps(_mm256_load_ps(c2 + i), _mm256_load_ps(q + i), _mm256_mul_ps(_mm256_load_ps(v + i), _mm256_load_ps(c1 + i)));
                    x = _mm256_fmadd_ps(_mm256_load_ps(phsd + i), fm, x);
                    x = _mm256_fmadd_ps(_mm256_load_ps(phbd + i), fd, x);
                    _mm256_store_ps(vt + i, x);
                    acc = _mm256_fmadd_ps(_mm256_load_ps(phb + i), x, acc);
                }
            }
            vfree = hsum(acc);
        } else
#endif
        if (kOn) {
            const T fkdt = -kettleVolume() * dt;
            for (int i = 0; i < nm; ++i) {
                vt[i] = v[i] * c1[i] - c2[i] * q[i] + phsd[i] * fmdt + phbd[i] * fddt + pkd[i] * fkdt;
                vfree += phb[i] * vt[i];
            }
        } else {
            for (int i = 0; i < nm; ++i) {
                vt[i] = v[i] * c1[i] - c2[i] * q[i] + phsd[i] * fmdt + phbd[i] * fddt;
                vfree += phb[i] * vt[i];
            }
        }
        T F = 0;
        if (Fb > 0) {
            const T c = vfree - vb * mult;
            const T k = g * Fb;
            // 収束判定: double は Python と同じ 1e-12。float ではそこまで届かないので、vr の数 ulp で止める
            const T tol = std::max(T(1e-12), T(8) * std::numeric_limits<T>::epsilon() * std::abs(vr));
            for (int it = 0; it < 30; ++it) {
                const T e = std::exp(-a * vr * vr + T(0.5));
                const T G = vr - c + k * s2a * vr * e;
                const T dG = T(1) + k * s2a * e * (T(1) - T(2) * a * vr * vr);
                const T st = G / dG;
                vr -= st;
                if (std::abs(st) < tol) break;
            }
            F = -Fb * s2a * vr * std::exp(-a * vr * vr + T(0.5));
        }
        const T fdt = F * dt;
        T y = 0, yy = 0;
#if defined(__AVX2__)
        if constexpr (kVec) {
            if (snN > 0) {
                const __m256 f = _mm256_set1_ps(fdt);
                for (int i = 0; i < nm; i += 8)
                    _mm256_store_ps(vt + i, _mm256_fmadd_ps(_mm256_load_ps(phbd + i), f, _mm256_load_ps(vt + i)));
                snareContact();
            }
            const __m256 f = _mm256_set1_ps(snN > 0 ? 0.f : fdt), d = _mm256_set1_ps(dt);
            __m256 ay = _mm256_setzero_ps(), ayy = _mm256_setzero_ps();
            for (int i = 0; i < nm; i += 8) {
                const __m256 vv = _mm256_fmadd_ps(_mm256_load_ps(phbd + i), f, _mm256_load_ps(vt + i));
                _mm256_store_ps(v + i, vv);
                _mm256_store_ps(q + i, _mm256_fmadd_ps(d, vv, _mm256_load_ps(q + i)));
                ay = _mm256_fmadd_ps(_mm256_load_ps(php + i), vv, ay);
                ayy = _mm256_fmadd_ps(_mm256_load_ps(php2 + i), vv, ayy);
            }
            y = hsum(ay);
            yy = hsum(ayy);
        } else
#endif
        if (snN > 0) {
            for (int i = 0; i < nm; ++i) vt[i] += phbd[i] * fdt;
            snareContact();
            for (int i = 0; i < nm; ++i) {
                v[i] = vt[i];
                q[i] += dt * v[i];
                y += php[i] * v[i];
                yy += php2[i] * v[i];
            }
        } else {
            for (int i = 0; i < nm; ++i) {
                v[i] = vt[i] + phbd[i] * fdt;
                q[i] += dt * v[i];
                y += php[i] * v[i];
                yy += php2[i] * v[i];
            }
        }
        y2 = yy;
        if (++sampleCount == ctrlBlock) {
            sampleCount = 0;
            controlBlock(Fb, energy);
            if (wroteEnergy) *wroteEnergy = energy != nullptr;
        } else if (wroteEnergy) {
            *wroteEnergy = false;
        }
        return y;
    }

    // 弓の位置での板の速度 (フィードバックの検出用)
    T bowPointVelocity() const
    {
#if defined(__AVX2__)
        if constexpr (kVec) return dot8(phb, v);
#endif
        T s = 0;
        for (int i = 0; i < nm; ++i) s += phb[i] * v[i];
        return s;
    }

    // 打点の変位・速度 (マレットの接触の計算用)
    T strikeDisp() const
    {
#if defined(__AVX2__)
        if constexpr (kVec) return dot8(phs, q);
#endif
        T s = 0;
        for (int i = 0; i < nm; ++i) s += phs[i] * q[i];
        return s;
    }
    // 力を加えなかったときの、1 サンプル後の打点の変位 (弓・外力もないとして)
    T strikeFreeDisp() const
    {
#if defined(__AVX2__)
        if constexpr (kVec) {
            const __m256 d = _mm256_set1_ps(dt), fk = _mm256_set1_ps(kOn ? -kettleVolume() * dt : 0.f);
            __m256 acc = _mm256_setzero_ps();
            for (int i = 0; i < nm; i += 8) {
                const __m256 qq = _mm256_load_ps(q + i);
                __m256 x = _mm256_fnmadd_ps(_mm256_load_ps(c2 + i), qq, _mm256_mul_ps(_mm256_load_ps(v + i), _mm256_load_ps(c1 + i)));
                x = _mm256_fmadd_ps(_mm256_load_ps(pkd + i), fk, x);
                acc = _mm256_fmadd_ps(_mm256_load_ps(phs + i), _mm256_fmadd_ps(d, x, qq), acc);
            }
            return hsum(acc);
        }
#endif
        T s = 0;
        if (kOn) {
            const T fkdt = -kettleVolume() * dt;
            for (int i = 0; i < nm; ++i) s += phs[i] * (q[i] + dt * (v[i] * c1[i] - c2[i] * q[i] + pkd[i] * fkdt));
            return s;
        }
        for (int i = 0; i < nm; ++i) s += phs[i] * (q[i] + dt * (v[i] * c1[i] - c2[i] * q[i]));
        return s;
    }
    // 胴の中の空気を押す量 Σ pk_i q_i
    T kettleVolume() const
    {
#if defined(__AVX2__)
        if constexpr (kVec) return dot8(pk, q);
#endif
        T s = 0;
        for (int i = 0; i < nm; ++i) s += pk[i] * q[i];
        return s;
    }
    T strikeVel() const
    {
#if defined(__AVX2__)
        if constexpr (kVec) return dot8(phs, v);
#endif
        T s = 0;
        for (int i = 0; i < nm; ++i) s += phs[i] * v[i];
        return s;
    }

    // 響き線の点の値を設定する (setShape の後に呼ぶ。dinv を使う)。phi[j] は点 j のモード値
    template <typename S>
    void setSnare(int n, const S* const* phi, T mass, T k, T c, T kc, T rest)
    {
        snNm = std::min(nm, kSnareModes);
        snN = n;
        snM = mass; snK = k; snC = c; snKc = kc; snRest = rest;
        for (int i = 0; i < snNm; ++i)
            for (int j = 0; j < kMaxSnare; ++j) snPhiT[i][j] = j < n ? T(phi[j][i]) : T(0);
        for (int j = 0; j < n; ++j) {
            T g2 = 0;
            for (int i = 0; i < snNm; ++i) {
                snPhi[j][i] = T(phi[j][i]);
                snPhiD[j][i] = T(phi[j][i]) * dinv[i];
                g2 += T(phi[j][i]) * T(phi[j][i]) * dt * dt * dinv[i];
            }
            snG[j] = g2;
        }
    }
    void clearSnare() { snN = 0; }
    // 静止のつり合い (膜が線に押されてたわみ、線はばねで押し付けている) に膜と線を置く。打鍵で新しいボイスを鳴らすとき (q = 0) に呼ぶ。
    // 力 F_j: (I + snK·S + snK/snKc) F = snK·snRest (S_jk = Σ φ_j φ_k / ω²)
    void snareRest()
    {
        const int n = snN;
        if (n <= 0) return;
        T A[kMaxSnare][kMaxSnare + 1];
        for (int j = 0; j < n; ++j) {
            for (int k = 0; k < n; ++k) {
                T sjk = 0;
                for (int i = 0; i < snNm; ++i)
                    if (w2[i] > 0) sjk += snPhi[j][i] * snPhi[k][i] / w2[i];
                A[j][k] = snK * sjk + (j == k ? T(1) + snK / snKc : T(0));
            }
            A[j][n] = snK * snRest;
        }
        for (int c = 0; c < n; ++c) {  // ガウスの消去 (対称正定値なので軸の選択なし)
            for (int r = c + 1; r < n; ++r) {
                const T f = A[r][c] / A[c][c];
                for (int k = c; k <= n; ++k) A[r][k] -= f * A[c][k];
            }
        }
        T Fs[kMaxSnare];
        for (int r = n - 1; r >= 0; --r) {
            T acc = A[r][n];
            for (int k = r + 1; k < n; ++k) acc -= A[r][k] * Fs[k];
            Fs[r] = acc / A[r][r];
        }
        for (int i = 0; i < snNm; ++i) {
            T qs = 0;
            if (w2[i] > 0)
                for (int j = 0; j < n; ++j) qs += snPhi[j][i] * Fs[j] / w2[i];
            q[i] = qs;
            v[i] = 0;
        }
        for (int j = 0; j < n; ++j) {
            T wj = 0;
            for (int i = 0; i < snNm; ++i) wj += snPhi[j][i] * q[i];
            snY[j] = wj + Fs[j] / snKc;
            snV[j] = 0;
        }
    }

    T modeEnergy(int i) const { return T(0.5) * (v[i] * v[i] + w2[i] * q[i] * q[i]); }

private:
    // 響き線の接触 (vt は外力を入れた後の 1 サンプル後の速度)。点ごとに、線と膜の 1 サンプル後の変位から接触の力を求め、vt に足す
    void snareContact()
    {
        const T dtm = dt / snM;
        const T C0 = dt * dt / snM;
        T out = 0;
        alignas(32) T dd[kMaxSnare] {}, hh[kMaxSnare] {};
#if defined(__AVX2__)
        if constexpr (std::is_same_v<T, float> && kMaxSnare == 8) {
            // 8 点を 1 本の AVX のレジスタで同時に足す (コンパイラはこのループをベクトル化しなかった)
            __m256 ad = _mm256_setzero_ps(), ah = _mm256_setzero_ps();
            for (int i = 0; i < snNm; ++i) {
                const __m256 ph = _mm256_load_ps(snPhiT[i]);
                ad = _mm256_fmadd_ps(ph, _mm256_set1_ps(q[i] + dt * vt[i]), ad);
                ah = _mm256_fmadd_ps(ph, _mm256_set1_ps(vt[i]), ah);
            }
            _mm256_store_ps(dd, ad);
            _mm256_store_ps(hh, ah);
        } else
#endif
        {
            for (int i = 0; i < snNm; ++i) {
                const T qi = q[i] + dt * vt[i], vi = vt[i];
                for (int j = 0; j < kMaxSnare; ++j) {
                    dd[j] += snPhiT[i][j] * qi;
                    hh[j] += snPhiT[i][j] * vi;
                }
            }
        }
        for (int j = 0; j < snN; ++j) {
            const T d = dd[j], hv = hh[j];
            // 線: ばねと減衰 (半陰的)
            const T vf = snV[j] + dtm * (-snK * (snY[j] - snRest) - snC * snV[j]);
            const T yf = snY[j] + dt * vf;
            const T d0 = yf - d;  // 食い込み (線が膜より上)
            T Fc = 0;
            if (d0 > 0) Fc = snKc * d0 / (T(1) + snKc * (C0 + snG[j]));
            snV[j] = vf - dtm * Fc;
            snY[j] += dt * snV[j];
            out += snV[j] - (hv + snG[j] * Fc / dt);
            if (Fc > 0) {
                const T fdt2 = Fc * dt;
#if defined(__AVX2__)
                if constexpr (std::is_same_v<T, float>) {
                    // 配列は kMaxModes (8 の倍数) まであり、snNm (40) は 8 の倍数なので、8 個ずつ切り上げて足してよい
                    const __m256 f = _mm256_set1_ps(fdt2);
                    for (int i = 0; i < snNm; i += 8)
                        _mm256_store_ps(vt + i, _mm256_fmadd_ps(_mm256_load_ps(snPhiD[j] + i), f, _mm256_load_ps(vt + i)));
                } else
#endif
                for (int i = 0; i < snNm; ++i) vt[i] += snPhiD[j][i] * fdt2;
                if (Fc > snPen) snPen = Fc;
            }
        }
        snOut = out;
    }

    void controlBlock(T Fb, T* energy)
    {
        if (energy)
            for (int i = 0; i < nm; ++i) energy[i] = modeEnergy(i);
        if (pi.enabled && pi.target >= 0 && Fb > 0) {
            const T amp = std::sqrt(T(2) * modeEnergy(pi.target));
            const T err = std::log((pi.setpoint + T(1e-12)) / (amp + T(1e-12)));
            integ += err * T(ctrlBlock) * dt;
            const T lm = std::clamp(pi.kp * err + pi.ki * integ, T(-3), T(3));
            mult = std::clamp(std::exp(lm), pi.mMin, pi.mMax);
        }
    }
};

}  // namespace bz16
