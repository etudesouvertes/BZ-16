// BZ-16: 形状テーブル (data/tables) の読み込みと補間。python/reference.py の Tables と同じ計算。
// k は段の間で線形、位置は 1cm 格子を双3次 (Catmull-Rom) で補間する。
#pragma once
#include "Common.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace bz16 {

constexpr int kMaxTableModes = 80;

class ShapeTable {
public:
    int nModes = 0, nSteps = 0, nx = 0, ny = 0;  // nModes: 見出しのモード数。軸ごとの数は modes(軸) (ドラムヘッドだけ 80)
    double x0 = 0, y0 = 0, dx = 0, flatF0 = 0, scale = 1;

    // ディレクトリから読む (ツール用)
    void load(const std::string& dir, const std::vector<std::string>& axes, double baseF = kC4)
    {
        parseHeader(readText(dir + "/tables.json"), baseF);
        for (const auto& name : axes) {
            std::ifstream f(dir + "/" + name + ".bin", std::ios::binary);
            if (!f) throw std::runtime_error("cannot open " + name + ".bin");
            std::vector<char> raw {std::istreambuf_iterator<char>(f), {}};
            addAxis(name, raw.data(), raw.size());
        }
    }

    // メモリから読む (プラグインに埋め込んだデータ用)。先に parseHeader、次に軸ごとに addAxis
    void parseHeader(const std::string& json, double baseF = kC4)
    {
        nModes = int(number(json, "n_modes"));
        if (nModes > kMaxTableModes) throw std::runtime_error("too many modes");
        nSteps = int(number(json, "n_steps"));
        x0 = number(json, "x0"); y0 = number(json, "y0"); dx = number(json, "dx");
        nx = int(number(json, "nx")); ny = int(number(json, "ny"));
        flatF0 = number(json, "flat_f0");
        scale = baseF / flatF0;
    }

    size_t axisFloats() const { return (2 + size_t(nx) * ny) * size_t(nSteps) * nModes; }

    // モード数は大きさから決める (見出しと違ってもよい)
    void addAxis(const std::string& name, const void* bytes, size_t numBytes)
    {
        const size_t row = (2 + size_t(nx) * ny) * size_t(nSteps) * sizeof(float);
        const int nm = int(numBytes / row);
        if (nm < 1 || nm > kMaxTableModes || numBytes != row * size_t(nm)) throw std::runtime_error("size mismatch " + name);
        const float* raw = static_cast<const float*>(bytes);
        const size_t SM = size_t(nSteps) * nm;
        Axis ax;
        ax.nm = nm;
        ax.freqs.assign(raw, raw + SM);
        ax.values.assign(raw + 2 * SM, raw + numBytes / sizeof(float));
        data[name] = std::move(ax);
    }

    bool hasAxis(const std::string& name) const { return data.count(name) != 0; }

    // 軸のモード数
    int modes(const std::string& name) const { return data.at(name).nm; }

    // 表 t の見出し (格子の大きさなど) と軸 axis だけを写す (描いた形の枠に、位置を後から動かせるよう格子ごと持たせる)
    void copyAxisFrom(const ShapeTable& t, const std::string& axis)
    {
        nModes = t.modes(axis); nSteps = t.nSteps; nx = t.nx; ny = t.ny;
        x0 = t.x0; y0 = t.y0; dx = t.dx; flatF0 = t.flatF0; scale = t.scale;
        data.clear();
        data[axis] = t.data.at(axis);
    }

    // k ∈ [0,1] での周波数 (Hz、C4 合わせの倍率込み)
    template <typename T>
    void freqs(const std::string& axis, double k, T* out) const
    {
        const auto& ax = data.at(axis);
        int i; double t; step(k, i, t);
        for (int m = 0; m < ax.nm; ++m)
            out[m] = T(((1 - t) * ax.freqs[size_t(i) * ax.nm + m] + t * ax.freqs[size_t(i + 1) * ax.nm + m]) * scale);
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
        for (int m = 0; m < ax.nm; ++m) out[m] = T((1 - t) * a[m] + t * b[m]);
    }

    // 位置を固定したときの、全段のモード値 out[S][M] (ノートオン時に前計算し、変形中は段の間を線形にまぜる)
    template <typename T>
    void stepValues(const std::string& axis, double x, double y, T* out) const
    {
        const auto& ax = data.at(axis);
        for (int s = 0; s < nSteps; ++s) {
            double a[kMaxTableModes] {};
            point(ax, s, x, y, a);
            for (int m = 0; m < ax.nm; ++m) out[size_t(s) * ax.nm + m] = T(a[m]);
        }
    }

    // 全段の周波数 out[S][M] (倍率込み)
    template <typename T>
    void stepFreqs(const std::string& axis, T* out) const
    {
        const auto& ax = data.at(axis);
        for (size_t j = 0; j < size_t(nSteps) * ax.nm; ++j) out[j] = T(ax.freqs[j] * scale);
    }

    // 格子点 (ix, iy) の段 s のモード値 (補間なし)
    const float* gridValues(const std::string& axis, int s, int ix, int iy) const
    {
        const auto& ax = data.at(axis);
        return &ax.values[(size_t(s) * nx * ny + size_t(iy) * nx + size_t(ix)) * ax.nm];
    }

    // k から段番号と端数
    void stepOf(double k, int& i, double& t) const { step(k, i, t); }

private:
    struct Axis { int nm = 0; std::vector<float> freqs, values; };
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
        const size_t base = size_t(s) * nx * ny * ax.nm;
        for (int a = 0; a < 4; ++a) {
            const int yy = std::clamp(iy - 1 + a, 0, ny - 1);
            for (int b = 0; b < 4; ++b) {
                const int xx = std::clamp(ix - 1 + b, 0, nx - 1);
                const double w = wy[a] * wx[b];
                const float* v = &ax.values[base + (size_t(yy) * nx + xx) * ax.nm];
                for (int m = 0; m < ax.nm; ++m) out[m] += w * v[m];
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
