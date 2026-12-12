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

namespace bz16 {

constexpr int kMaxModes = 64;

template <typename T>
struct ModalVoice {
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
    }

    // 1サンプル進める。Fb: 弓圧 (0 なら弓なし)、vb: 弓速、Fm: マレットの力。戻り値は収音点の速度。
    // energy が非 null なら、制御ブロックの末尾でモードエネルギーを書き込み true を返す。
    // Fd: 弓の位置に加える外力 (フィードバック駆動用、既定 0)
    T tick(T Fb, T vb, T Fm, T* energy = nullptr, bool* wroteEnergy = nullptr, T Fd = 0)
    {
        const T fmdt = Fm * dt, fddt = Fd * dt;
        T vfree = 0;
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
        for (int i = 0; i < nm; ++i) {
            v[i] = vt[i] + phbd[i] * fdt;
            q[i] += dt * v[i];
            y += php[i] * v[i];
            yy += php2[i] * v[i];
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
        T s = 0;
        for (int i = 0; i < nm; ++i) s += phb[i] * v[i];
        return s;
    }

    // 打点の変位・速度 (マレットの接触の計算用)
    T strikeDisp() const
    {
        T s = 0;
        for (int i = 0; i < nm; ++i) s += phs[i] * q[i];
        return s;
    }
    // 力を加えなかったときの、1 サンプル後の打点の変位 (弓・外力もないとして)
    T strikeFreeDisp() const
    {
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
        T s = 0;
        for (int i = 0; i < nm; ++i) s += pk[i] * q[i];
        return s;
    }
    T strikeVel() const
    {
        T s = 0;
        for (int i = 0; i < nm; ++i) s += phs[i] * v[i];
        return s;
    }

    T modeEnergy(int i) const { return T(0.5) * (v[i] * v[i] + w2[i] * q[i] * q[i]); }

private:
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
