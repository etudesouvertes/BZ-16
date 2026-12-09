// BZ-16: 有限要素法のメッシュ (python/export_mesh.py が書き出す data/mesh/mesh.bin)。Eigen に依存しない。
#pragma once
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace bz16 {

struct ShellMesh {
    int nv = 0, nt = 0, nn = 0, ng = 0;
    double bbox[4] {};  // x0, y0, x1, y1
    double rise = 0.015;
    std::vector<double> p, norm, probe;  // [n][2]
    std::vector<int> t;                  // [nt][3]

    void load(const void* data, size_t bytes)
    {
        const auto* b = static_cast<const char*>(data);
        size_t o = 0;
        auto take = [&](void* dst, size_t n) {
            if (o + n > bytes) throw std::runtime_error("mesh.bin: truncated");
            std::memcpy(dst, b + o, n);
            o += n;
        };
        char magic[4];
        take(magic, 4);
        if (std::memcmp(magic, "BZM1", 4) != 0) throw std::runtime_error("mesh.bin: bad magic");
        int32_t h[4];
        take(h, sizeof h);
        nv = h[0]; nt = h[1]; nn = h[2]; ng = h[3];
        take(bbox, sizeof bbox);
        take(&rise, sizeof rise);
        p.resize(size_t(nv) * 2); take(p.data(), p.size() * 8);
        t.resize(size_t(nt) * 3); take(t.data(), t.size() * 4);
        norm.resize(size_t(nn) * 2); take(norm.data(), norm.size() * 8);
        probe.resize(size_t(ng) * 2); take(probe.data(), probe.size() * 8);
    }

    void loadFile(const std::string& path)
    {
        std::ifstream f(path, std::ios::binary);
        if (!f) throw std::runtime_error("cannot open " + path);
        std::vector<char> buf((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        load(buf.data(), buf.size());
    }
};

}  // namespace bz16
