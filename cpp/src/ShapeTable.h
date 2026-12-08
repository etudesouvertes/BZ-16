// BZ-16: 形状テーブル (data/tables) の読み込みと補間。python/reference.py の Tables と同じ計算。
// k は段の間で線形、位置は 1cm 格子を双3次 (Catmull-Rom) で補間する。
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace bz16 {

constexpr int kMaxTableModes = 64;

class ShapeTable {
public:
    int nModes = 0, nSteps = 0, nx = 0, ny = 0;
    double x0 = 0, y0 = 0, dx = 0, flatF0 = 0, scale = 1;

    void load(const std::string& dir, const std::vector<std::string>& axes, double baseF = 261.63)
    {
        const std::string json = readText(dir + "/tables.json");
        nModes = int(number(json, "n_modes"));
        if (nModes > kMaxTableModes) throw std::runtime_error("too many modes");
        nSteps = int(number(json, "n_steps"));
        x0 = number(json, "x0"); y0 = number(json, "y0"); dx = number(json, "dx");
        nx = int(number(json, "nx")); ny = int(number(json, "ny"));
        flatF0 = number(json, "flat_f0");
        scale = baseF / flatF0;
        const size_t S = nSteps, M = nModes, G = size_t(nx) * ny;
        for (const auto& name : axes) {
            std::ifstream f(dir + "/" + name + ".bin", std::ios::binary);
            if (!f) throw std::runtime_error("cannot open " + name + ".bin");
            std::vector<float> raw((2 + G) * S * M);
            f.read(reinterpret_cast<char*>(raw.data()), std::streamsize(raw.size() * sizeof(float)));
            if (!f) throw std::runtime_error("short read " + name + ".bin");
            Axis ax;
            ax.freqs.assign(raw.begin(), raw.begin() + S * M);
            ax.values.assign(raw.begin() + 2 * S * M, raw.end());
            data[name] = std::move(ax);
        }
    }

    // k ∈ [0,1] での周波数 (Hz、C4 合わせの倍率込み)
    template <typename T>
    void freqs(const std::string& axis, double k, T* out) const
    {
        const auto& ax = data.at(axis);
        int i; double t; step(k, i, t);
        for (int m = 0; m < nModes; ++m)
            out[m] = T(((1 - t) * ax.freqs[size_t(i) * nModes + m] + t * ax.freqs[size_t(i + 1) * nModes + m]) * scale);
    }

    // k ∈ [0,1]、位置 (x, y) [m] でのモード値
    template <typename T>
    void values(const std::string& axis, double k, double x, double y, T* out) const
    {
        const auto& ax = data.at(axis);
        int i; double t; step(k, i, t);
        double a[kMaxTableModes] {}, b[kMaxTableModes] {};
        point(ax, i, x, y, a);
        point(ax, i + 1, x, y, b);
        for (int m = 0; m < nModes; ++m) out[m] = T((1 - t) * a[m] + t * b[m]);
    }

    // 位置を固定したときの、全段のモード値 out[S][M] (ノートオン時に前計算し、変形中は段の間を線形にまぜる)
    template <typename T>
    void stepValues(const std::string& axis, double x, double y, T* out) const
    {
        const auto& ax = data.at(axis);
        for (int s = 0; s < nSteps; ++s) {
            double a[kMaxTableModes] {};
            point(ax, s, x, y, a);
            for (int m = 0; m < nModes; ++m) out[size_t(s) * nModes + m] = T(a[m]);
        }
    }

    // 全段の周波数 out[S][M] (倍率込み)
    template <typename T>
    void stepFreqs(const std::string& axis, T* out) const
    {
        const auto& ax = data.at(axis);
        for (size_t j = 0; j < size_t(nSteps) * nModes; ++j) out[j] = T(ax.freqs[j] * scale);
    }

    // k から段番号と端数
    void stepOf(double k, int& i, double& t) const { step(k, i, t); }

private:
    struct Axis { std::vector<float> freqs, values; };
    std::map<std::string, Axis> data;

    void step(double k, int& i, double& t) const
    {
        const double x = std::clamp(k, 0.0, 1.0) * (nSteps - 1);
        i = std::min(int(x), nSteps - 2);
        t = x - i;
    }

    static void cr(double t, double* w)
    {
        w[0] = (-t * t * t + 2 * t * t - t) / 2;
        w[1] = (3 * t * t * t - 5 * t * t + 2) / 2;
        w[2] = (-3 * t * t * t + 4 * t * t + t) / 2;
        w[3] = (t * t * t - t * t) / 2;
    }

    void point(const Axis& ax, int s, double x, double y, double* out) const
    {
        const double fx = (x - x0) / dx, fy = (y - y0) / dx;
        const int ix = int(std::floor(fx)), iy = int(std::floor(fy));
        double wx[4], wy[4];
        cr(fx - ix, wx); cr(fy - iy, wy);
        const size_t base = size_t(s) * nx * ny * nModes;
        for (int a = 0; a < 4; ++a) {
            const int yy = std::clamp(iy - 1 + a, 0, ny - 1);
            for (int b = 0; b < 4; ++b) {
                const int xx = std::clamp(ix - 1 + b, 0, nx - 1);
                const double w = wy[a] * wx[b];
                const float* v = &ax.values[base + (size_t(yy) * nx + xx) * nModes];
                for (int m = 0; m < nModes; ++m) out[m] += w * v[m];
            }
        }
    }

    static std::string readText(const std::string& path)
    {
        std::ifstream f(path);
        if (!f) throw std::runtime_error("cannot open " + path);
        std::stringstream ss; ss << f.rdbuf();
        return ss.str();
    }

    // 簡易 JSON 読み: "key": の直後の数値 (最初に現れたもの)
    static double number(const std::string& json, const std::string& key)
    {
        const auto p = json.find("\"" + key + "\":");
        if (p == std::string::npos) throw std::runtime_error("missing key " + key);
        return std::strtod(json.c_str() + p + key.size() + 3, nullptr);
    }
};

}  // namespace bz16
