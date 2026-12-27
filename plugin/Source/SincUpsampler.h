// BZ-16: ホストのレートが高い (88.2k 以上) とき、音源を 1/div のレートで動かし、窓付き sinc で補間して出す (Rebar・Spring)。
// div = 1 なら入れた値をそのまま出す
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace bz16 {

class SincUpsampler {
public:
    static constexpr int kTaps = 32;

    // 音源を動かすレートを返す
    double prepare(double hostRate)
    {
        constexpr double pi = 3.141592653589793;
        div = std::max(1, int(hostRate / 44100.0));
        fir.assign(size_t(div), {});
        for (int p = 0; p < div; ++p) {
            double s = 0;
            for (int i = 0; i < kTaps; ++i) {
                const double x = i - kTaps / 2 + 1 - double(p) / div, u = x / (kTaps / 2);
                const double h = (std::abs(x) < 1e-9 ? 1.0 : std::sin(pi * x) / (pi * x)) * (std::abs(u) < 1 ? 0.42 + 0.5 * std::cos(pi * u) + 0.08 * std::cos(2 * pi * u) : 0.0);
                fir[size_t(p)][size_t(i)] = float(h);
                s += h;
            }
            for (float& h : fir[size_t(p)]) h = float(h / s);
        }
        clear();
        return hostRate / div;
    }
    void clear()
    {
        phase = 0;
        for (auto& h : hist) h.fill(0);
        quiet = kTaps;
    }
    // 残りも含めて無音で、次は新しいサンプルから始まる
    bool idle() const { return phase == 0 && quiet >= kTaps; }

    // ホストの 1 サンプル分。音源を進める番なら render(l, r) を呼ぶ (l・r は 0 で渡すので、足す)
    template <class F> void next(float& l, float& r, const F& render)
    {
        if (phase == 0) {
            float x[2] = {0, 0};
            render(x[0], x[1]);
            at = (at + 1) % kTaps;
            for (size_t c = 0; c < 2; ++c) hist[c][size_t(at)] = hist[c][size_t(at + kTaps)] = x[c];
            quiet = x[0] == 0.f && x[1] == 0.f ? std::min(quiet + 1, kTaps) : 0;
        }
        if (div == 1) { l = hist[0][size_t(at)]; r = hist[1][size_t(at)]; }
        else { l = interp(hist[0]); r = interp(hist[1]); }
        if (++phase >= div) phase = 0;
    }

private:
    float interp(const std::array<float, 2 * kTaps>& h) const
    {
        // 新しい順に at+kTaps … at+1。fir[phase] の中心は kTaps/2 個前のサンプルと、その次の間
        const auto& f = fir[size_t(phase)];
        float s = 0;
        for (int i = 0; i < kTaps; ++i) s += f[size_t(i)] * h[size_t(at + 1 + i)];
        return s;
    }
    int div = 1, phase = 0, at = 0, quiet = kTaps;
    std::vector<std::array<float, kTaps>> fir {1};
    std::array<std::array<float, 2 * kTaps>, 2> hist {};
};

}  // namespace bz16
