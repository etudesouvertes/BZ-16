// BZ-16: 描いた形 (板の Custom・描いた輪郭のドラム) の計算結果のファイル。JUCE にも Eigen にも依存しない。
// 使い道は 2 つで、形式は同じ:
//   1) 工場プリセットの形 (data/shapes、cpp/tools/shapetables が作る) をプラグインに埋め込む
//   2) ユーザーが描いた形を PC に保存し、次から計算せずに読む
// 見出しに形の全部の条件 (Key) を書き、読むときに全部比べる。計算方法や元のデータが変わったら Key が変わり、古いファイルは使わない。
// 保存や読み込みに失敗しても例外は出さない (計算し直すだけ)。
#pragma once
#include "CustomStatus.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <type_traits>
#include <vector>

namespace bz16::shapecache {

// 形の計算の結果が変わる変更をしたら 1 つ上げ、shapetables で data/shapes を作り直す (上げ忘れは試験 shapes が見つける)
constexpr uint32_t kCalcVersion = 1;
constexpr const char* kExt = ".bzshape";
constexpr uintmax_t kDefaultLimit = 200u * 1024u * 1024u;

// 8 バイトずつの FNV-1a (壊れたファイルを見つけるため。暗号の強さは要らない)
inline uint64_t hashBytes(const void* data, size_t n, uint64_t h = 1469598103934665603ull)
{
    const auto* p = static_cast<const unsigned char*>(data);
    auto mix = [&h](uint64_t w) { h ^= w; h *= 1099511628211ull; h ^= h >> 32; };
    for (; n >= 8; p += 8, n -= 8) { uint64_t w; std::memcpy(&w, p, 8); mix(w); }
    uint64_t w = 0;
    if (n) std::memcpy(&w, p, n);
    mix(w ^ (uint64_t(n) << 56));
    return h;
}

struct Key {
    uint32_t version = kCalcVersion;
    uint32_t kind = 0;             // ビット 0: ドラムヘッド、ビット 1: 縁を固定
    int32_t outline[16] {};        // 1e-5 単位 (プラグインが保存する桁)
    int32_t heights[16] {};        // 1e-4 単位。ドラムヘッドは高さを使わないので 0
    uint64_t source = 0;           // 元のデータ (平板の表・メッシュ・格子) のハッシュ
    bool operator==(const Key& o) const { return std::memcmp(this, &o, sizeof(Key)) == 0; }
};
static_assert(sizeof(Key) == 144 && std::is_trivially_copyable_v<Key>);

struct Header {
    char magic[8] = {'B', 'Z', 'S', 'H', 'A', 'P', 'E', '1'};
    Key key;
    int32_t nx = 0, ny = 0, modes = 0, steps = 0;
    double flatF0 = 0;             // その輪郭の平板の最低モード (音程の倍率)
    uint64_t floats = 0;           // この後に続く表の float の数 (ShapeTable の 1 軸と同じ並び)
    uint64_t checksum = 0;         // checksum を 0 にした見出しと表のハッシュ
};
static_assert(sizeof(Header) == 192 && std::is_trivially_copyable_v<Header>);

struct Entry {
    int nx = 0, ny = 0, modes = 0, steps = 0;
    double flatF0 = 0;
    std::vector<float> blob;
};

// 保存する桁に丸めてある形だけを扱う (丸めていない値だと、少し違う形が同じ Key になるため)。だめなら false
inline bool makeKey(const CustomHeights& h, const CustomOutline& o, bool drum, bool clamped, uint64_t source, Key& k)
{
    k = Key {};
    k.kind = (drum ? 1u : 0u) | (clamped ? 2u : 0u);
    k.source = source;
    auto put = [](double x, double unit, int32_t& out) {
        const double r = x * unit;
        if (!(std::abs(r) < 1e9) || std::abs(r - std::round(r)) > 1e-5) return false;
        out = int32_t(std::lround(r));
        return true;
    };
    const bool standard = isStandardOutline(o);  // 標準の輪郭は 5 桁に丸めていない。0 のままで表す
    for (size_t i = 0; i < 16; ++i) {
        if (!standard && !put(o[i], 1e5, k.outline[i])) return false;
        if (!drum && !put(h[i], 1e4, k.heights[i])) return false;
    }
    return true;
}

inline uint64_t checksumOf(Header hd, const float* blob)
{
    hd.checksum = 0;
    return hashBytes(blob, size_t(hd.floats) * sizeof(float), hashBytes(&hd, sizeof hd));
}

// 見出しだけを見て、この形のものか
inline bool matches(const void* data, size_t bytes, const Key& k)
{
    Header hd;
    if (bytes < sizeof hd) return false;
    std::memcpy(&hd, data, sizeof hd);
    return std::memcmp(hd.magic, Header {}.magic, 8) == 0 && hd.key == k;
}

// 全部を確かめて読む (大きさ・チェックサム・値)。だめなら false
inline bool parse(const void* data, size_t bytes, const Key& k, Entry& e)
{
    if (!matches(data, bytes, k)) return false;
    Header hd;
    std::memcpy(&hd, data, sizeof hd);
    if (hd.nx < 2 || hd.ny < 2 || hd.nx > 1000 || hd.ny > 1000 || hd.modes < 1 || hd.modes > 1000 || hd.steps < 2 || hd.steps > 1000) return false;
    const uint64_t want = (2 + uint64_t(hd.nx) * uint64_t(hd.ny)) * uint64_t(hd.steps) * uint64_t(hd.modes);
    if (hd.floats != want || (bytes - sizeof hd) / sizeof(float) != want || (bytes - sizeof hd) % sizeof(float) != 0) return false;
    if (!std::isfinite(hd.flatF0) || hd.flatF0 <= 0) return false;
    std::vector<float> blob(static_cast<size_t>(want));
    std::memcpy(blob.data(), static_cast<const char*>(data) + sizeof hd, blob.size() * sizeof(float));
    if (checksumOf(hd, blob.data()) != hd.checksum) return false;
    const size_t nf = size_t(hd.steps) * size_t(hd.modes);
    for (size_t i = 0; i < blob.size(); ++i)
        if (!std::isfinite(blob[i]) || (i < nf && blob[i] <= 0)) return false;
    e.nx = hd.nx; e.ny = hd.ny; e.modes = hd.modes; e.steps = hd.steps;
    e.flatF0 = hd.flatF0;
    e.blob = std::move(blob);
    return true;
}

// PC の中の保存場所。どのプラグイン (別のプロセスも) から同時に使ってもよい
class Folder {
public:
    // 空なら保存も読み込みもしない
    void set(std::filesystem::path p, uintmax_t limitBytes = kDefaultLimit) { dir = std::move(p); limit = limitBytes; }
    bool enabled() const { return !dir.empty(); }

    static std::string fileName(const Key& k)
    {
        char b[32];
        std::snprintf(b, sizeof b, "%016llx", static_cast<unsigned long long>(hashBytes(&k, sizeof k)));
        return std::string(b) + kExt;
    }

    bool load(const Key& k, Entry& e) const
    {
        if (!enabled()) return false;
        try {
            const auto path = dir / fileName(k);
            std::error_code ec;
            const auto size = std::filesystem::file_size(path, ec);
            if (ec || size > kMaxFile) return false;
            std::vector<char> raw(static_cast<size_t>(size));
            {
                std::ifstream f(path, std::ios::binary);
                if (!f.read(raw.data(), std::streamsize(raw.size()))) return false;
            }
            if (!parse(raw.data(), raw.size(), k, e)) return false;  // 壊れたファイルは、計算の後の保存で置き換わる
            std::filesystem::last_write_time(path, std::filesystem::file_time_type::clock::now(), ec);  // 最後に使った時刻
            return true;
        } catch (...) {
            return false;
        }
    }

    bool save(const Key& k, const Entry& e) const
    {
        if (!enabled()) return false;
        std::filesystem::path tmp;
        std::error_code ec;
        try {
            std::filesystem::create_directories(dir, ec);
            Header hd;
            hd.key = k;
            hd.nx = e.nx; hd.ny = e.ny; hd.modes = e.modes; hd.steps = e.steps;
            hd.flatF0 = e.flatF0;
            hd.floats = e.blob.size();
            hd.checksum = checksumOf(hd, e.blob.data());
            // 別の名前で書き終えてから名前を変える (書きかけのファイルをほかのプラグインが読まないように)
            static std::atomic<unsigned> serial {0};
            const auto stamp = std::chrono::high_resolution_clock::now().time_since_epoch().count();
            const int here = 0;
            const uint64_t unique = uint64_t(stamp) ^ (uint64_t(reinterpret_cast<uintptr_t>(&here)) << 20);
            tmp = dir / (fileName(k) + "." + std::to_string(unique) + "-" + std::to_string(serial++) + ".tmp");
            {
                std::ofstream f(tmp, std::ios::binary);
                f.write(reinterpret_cast<const char*>(&hd), sizeof hd);
                f.write(reinterpret_cast<const char*>(e.blob.data()), std::streamsize(e.blob.size() * sizeof(float)));
                f.close();
                if (!f) throw std::runtime_error("write");
            }
            const auto path = dir / fileName(k);
            std::filesystem::rename(tmp, path);
            trim(path);
            return true;
        } catch (...) {
            if (!tmp.empty()) std::filesystem::remove(tmp, ec);
            return false;
        }
    }

private:
    static constexpr uintmax_t kMaxFile = 64u * 1024u * 1024u;
    std::filesystem::path dir;
    uintmax_t limit = kDefaultLimit;

    // 合計が上限を超えたら、最後に使ったのが古いものから消す (いま書いた keep は残す)。消すのはこの保存場所の .bzshape と、
    // 1 日より古い書きかけだけ
    void trim(const std::filesystem::path& keep) const
    {
        namespace fs = std::filesystem;
        struct Item { fs::path p; fs::file_time_type t; uintmax_t size; };
        std::vector<Item> items;
        uintmax_t total = 0;
        std::error_code ec;
        const auto old = fs::file_time_type::clock::now() - std::chrono::hours(24);
        for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code e1, e2, e3;
            const auto& p = it->path();
            if (!it->is_regular_file(e1) || e1) continue;
            const auto t = it->last_write_time(e2);
            const auto size = it->file_size(e3);
            if (e2 || e3) continue;
            if (p.extension() == kExt) { items.push_back({p, t, size}); total += size; }
            else if (p.extension() == ".tmp" && p.stem().string().find(kExt) != std::string::npos && t < old) fs::remove(p, e1);
        }
        if (total <= limit) return;
        std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.t < b.t; });
        for (const auto& i : items) {
            if (total <= limit) break;
            if (i.p == keep) continue;
            if (fs::remove(i.p, ec) && !ec) total -= i.size;
        }
    }
};

}  // namespace bz16::shapecache
