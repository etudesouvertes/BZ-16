// 内部サンプルレート (ホストの2倍) からホストのレートへ間引く FIR ローパス。
// 通過域はホストのナイキストの 90% まで、Kaiser 窓 (β=8) の窓関数法。
#pragma once
#include <cmath>
#include <vector>

namespace bz16 {

class Decimator2 {
public:
    static constexpr int kTaps = 95;

    void prepare()
    {
        // 内部レートで正規化したカットオフ: ホストのナイキストの 0.9 倍 = 内部レートの 0.225
        const double fc = 0.225;
        const double beta = 8.0;
        const int M = kTaps - 1;
        double sum = 0;
        for (int i = 0; i < kTaps; ++i) {
            const double n = i - M / 2.0;
            const double sinc = n == 0 ? 2 * fc : std::sin(2 * kPi * fc * n) / (kPi * n);
            const double r = 2.0 * i / M - 1.0;
            const double w = bessel0(beta * std::sqrt(1 - r * r)) / bessel0(beta);
            h[i] = sinc * w;
            sum += h[i];
        }
        for (double& x : h) x /= sum;
        reset();
    }

    void reset()
    {
        for (float& x : buf) x = 0;
        pos = 0;
    }

    // 内部レートの2サンプルを入れ、ホストのレートの1サンプルを返す
    float process(float a, float b)
    {
        push(a);
        push(b);
        double acc = 0;
        int p = pos;
        for (int i = 0; i < kTaps; ++i) {
            p = (p == 0 ? kTaps : p) - 1;
            acc += h[i] * buf[p];
        }
        return float(acc);
    }

private:
    static constexpr double kPi = 3.141592653589793;
    double h[kTaps] {};
    float buf[kTaps] {};
    int pos = 0;

    void push(float x)
    {
        buf[pos] = x;
        pos = (pos + 1) % kTaps;
    }

    static double bessel0(double x)
    {
        double s = 1, t = 1;
        for (int k = 1; k < 30; ++k) {
            t *= (x / (2 * k)) * (x / (2 * k));
            s += t;
        }
        return s;
    }
};

}  // namespace bz16
