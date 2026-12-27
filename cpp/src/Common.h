// BZ-16: あちこちで同じ値・同じ式を使うもの。計算 (形の表) と音源で値がずれると音程・減衰が合わなくなるので、ここだけに書く
#pragma once
#include <cmath>
#include <cstdint>
#include <immintrin.h>

namespace bz16 {

constexpr double kC4 = 261.63;         // ノート 60 の周波数 (Hz)
constexpr double kPlateArea = 0.06;    // 板・膜の面積 (m²、輪郭によらずそろえる)

// 基準 (アルミ) の減衰 σ = a + b f² (1/秒)。python/synth.py の decay_rate と同じ仮の値
constexpr double kDecayA = 1.2, kDecayB = 1.75e-6;
constexpr double baseDecay(double f) { return kDecayA + kDecayB * f * f; }

// 長さ T のハン窓の力のスペクトル (直流を 1 とする)。x = 周波数 × T
inline double hannSpectrum(double x)
{
    if (x < 1e-6) return 1.0;
    if (std::abs(x - 1.0) < 1e-6) return 0.5;
    const double px = 3.141592653589793 * x;
    return std::sin(px) / (px * (1.0 - x * x));
}

// 固定の種から始める擬似乱数 (同じ順に同じ値が出る)
inline std::uint32_t nextRandom(std::uint32_t& state) { return state = state * 1664525u + 1013904223u; }

// 8 個の和
inline float hsum(__m256 x)
{
    const __m128 a = _mm_add_ps(_mm256_castps256_ps128(x), _mm256_extractf128_ps(x, 1));
    const __m128 b = _mm_add_ps(a, _mm_movehl_ps(a, a));
    return _mm_cvtss_f32(_mm_add_ss(b, _mm_shuffle_ps(b, b, 1)));
}

}  // namespace bz16
