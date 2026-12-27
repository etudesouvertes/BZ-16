// 工場プリセットのうち計算の要る形 (Plate の Custom・描いた輪郭の Drum) を先に計算し、data/shapes に書く。プラグインに埋め込む。
//   shapetables <data> <presets/factory>          作り直す (前のファイルは消す)
//   shapetables <data> <presets/factory> check    計算し直して data/shapes と比べる (ctest の shapes。違えば終了コード 1)
// 形の計算の結果が変わる変更をしたら、ShapeCache.h の kCalcVersion を上げてから作り直す (上げないと、PC に保存した古い形が使われる)
#include "../../plugin/Source/CustomShape.h"

#include <cstdio>
#include <iterator>
#include <map>
#include <sstream>
#include <string>
#include <thread>

using namespace bz16;
namespace fs = std::filesystem;

namespace {
std::vector<char> readAll(const fs::path& p)
{
    std::ifstream f(p, std::ios::binary);
    if (!f) throw std::runtime_error("cannot open " + p.string());
    return {std::istreambuf_iterator<char>(f), {}};
}
std::string text(const fs::path& p) { const auto v = readAll(p); return {v.begin(), v.end()}; }

size_t after(const std::string& s, const std::string& key)
{
    const auto k = s.find("\"" + key + "\"");
    if (k == std::string::npos) throw std::runtime_error("missing " + key);
    return s.find(':', k) + 1;
}
std::string str(const std::string& s, const std::string& key)
{
    const auto a = s.find('"', after(s, key)) + 1;
    return s.substr(a, s.find('"', a) - a);
}
// プラグインと同じ桁に丸める (setCustomShape: 文字列にして読み戻す)
std::array<double, 16> arr(const std::string& s, const std::string& key, int digits)
{
    std::array<double, 16> v {};
    size_t at = s.find('[', after(s, key)) + 1;
    for (auto& x : v) {
        char b[64];
        std::snprintf(b, sizeof b, "%.*f", digits, std::strtod(s.c_str() + at, nullptr));
        x = std::strtod(b, nullptr);
        at = s.find_first_of(",]", at) + 1;
    }
    return v;
}
struct Shape { CustomHeights h; CustomOutline o; bool drum, clamped; std::string names; };

std::map<std::string, std::vector<char>> files(const fs::path& dir)
{
    std::map<std::string, std::vector<char>> m;
    if (fs::exists(dir))
        for (const auto& e : fs::directory_iterator(dir))
            if (e.path().extension() == shapecache::kExt) m[e.path().filename().string()] = readAll(e.path());
    return m;
}
}  // namespace

int main(int argc, char** argv)
try {
    if (argc < 3) { std::printf("shapetables <data> <presets/factory> [check]\n"); return 2; }
    const fs::path data = argv[1], presets = argv[2];
    const bool checking = argc > 3 && std::string(argv[3]) == "check";
    std::vector<Shape> shapes;
    std::vector<fs::path> list;
    for (const auto& e : fs::directory_iterator(presets)) if (e.path().extension() == ".bz16") list.push_back(e.path());
    std::sort(list.begin(), list.end());
    for (const auto& p : list) {
        const auto s = text(p);
        const bool drum = str(s, "body") == "Drum";
        if (!(drum ? str(s, "drumshape") == "Custom" : str(s, "body") == "Plate" && str(s, "plateshape") == "Custom")) continue;
        Shape sh {arr(s, "custom", 4), arr(s, "outline", 5), drum, drum || str(s, "edge") == "Clamped", p.stem().string()};
        if (drum) sh.h = {};
        bool known = false;
        for (auto& x : shapes)
            if (x.h == sh.h && x.o == sh.o && x.drum == sh.drum && x.clamped == sh.clamped) { x.names += ", " + sh.names; known = true; }
        if (!known) shapes.push_back(sh);
    }

    ShapeTable tab, tabC;
    tab.load((data / "tables").string(), {"dome", "saddle", "gutter", "free"});
    tabC.load((data / "tables_clamped").string(), {"dome", "saddle", "gutter", "free", "drum"});
    Engine eng;
    eng.init(tab, &tabC);
    const auto json = text(data / "tables/tables.json"), jsonC = text(data / "tables_clamped/tables.json");
    const auto flat = readAll(data / "tables/dome.bin"), flatC = readAll(data / "tables_clamped/dome.bin"), mesh = readAll(data / "mesh/mesh.bin");

    const fs::path home = data / "shapes";
    const fs::path out = checking ? fs::temp_directory_path() / ("bz16-shapes-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())) : home;
    if (!checking) for (const auto& f : files(home)) fs::remove(home / f.first);
    {
        CustomBuilder b(eng, json, flat.data(), flat.size(), mesh.data(), mesh.size(), 8);
        b.setClampedData(jsonC, flatC.data(), flatC.size());
        b.setCacheFolder(out);
        for (const auto& s : shapes) {
            b.setDrum(s.drum);
            b.setClamped(s.clamped && !s.drum);
            b.request(s.h, s.o);
            while (!b.settled()) std::this_thread::sleep_for(std::chrono::milliseconds(20));
            if (b.status().failed) throw std::runtime_error("failed: " + s.names);
            std::printf("%s %s  %.1f s  (%s)\n", s.drum ? "drum " : "plate", s.clamped ? "clamped" : "free   ", b.status().seconds, s.names.c_str());
            std::fflush(stdout);
        }
    }
    const auto made = files(out);
    size_t bytes = 0;
    for (const auto& f : made) bytes += f.second.size();
    std::printf("%zu shapes, %zu files, %.2f MB\n", shapes.size(), made.size(), double(bytes) / 1e6);
    int bad = made.size() == shapes.size() ? 0 : 1;
    if (checking) {
        const auto want = files(home);
        if (want.size() != made.size()) ++bad;
        for (const auto& f : made) {
            const auto it = want.find(f.first);
            shapecache::Header hd;
            shapecache::Entry a, c;
            std::memcpy(&hd, f.second.data(), sizeof hd);
            if (it == want.end() || !shapecache::parse(f.second.data(), f.second.size(), hd.key, a)
                || !shapecache::parse(it->second.data(), it->second.size(), hd.key, c) || a.blob.size() != c.blob.size()) {
                std::printf("FAIL  %s is not in data/shapes: rebuild it with shapetables\n", f.first.c_str());
                ++bad;
                continue;
            }
            // 周波数の比と、モード値の差 (全体の RMS との比)
            const size_t nf = size_t(a.steps) * size_t(a.modes);
            double df = 0, dv = 0, vv = 0;
            for (size_t i = 0; i < nf; ++i) df = std::max(df, std::abs(double(a.blob[i]) / c.blob[i] - 1));
            for (size_t i = 2 * nf; i < a.blob.size(); ++i) { dv += std::pow(double(a.blob[i]) - c.blob[i], 2); vv += double(c.blob[i]) * c.blob[i]; }
            const double rv = std::sqrt(dv / vv);
            const bool ok = df < 1e-5 && rv < 1e-3;
            std::printf("%s  %s: frequencies %.1e, mode values %.1e\n", ok ? "ok  " : "FAIL", f.first.c_str(), df, rv);
            if (!ok) ++bad;
        }
        for (const auto& f : made) fs::remove(out / f.first);
        fs::remove(out);
        if (bad) std::printf("The shape calculation changed: raise kCalcVersion in ShapeCache.h and rebuild data/shapes.\n");
    }
    return bad ? 1 : 0;
} catch (const std::exception& e) {
    std::printf("error: %s\n", e.what());
    return 1;
}
