// 試作: モード数を 40 から 80 に増やすと、低い音の高域がどれだけ変わるか (平板と Drum だけ)。
//   modes80 <data> <out> tables : 80 モードの表を作って <out> に保存する (格子は 5mm。高いモードは 1cm では粗い)
//   modes80 <data> <out> render : 40 (今の表) と 80 を続けて鳴らした WAV と、数値の比較
//   modes80 <data> <out> bench  : 16 音の負荷 (40・56・64・80)
#include "../../plugin/Source/Engine.h"
#include "../src/OutlineMesh.h"
#include "../src/ShellFem.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace bz16;
namespace {
constexpr int M = 80, E = 24, S = 11, SR = 48000;
constexpr double kDx = 0.005;
using Clock = std::chrono::steady_clock;
double secs(Clock::time_point a) { return std::chrono::duration<double>(Clock::now() - a).count(); }

std::string text(const std::string& p)
{
    std::ifstream f(p, std::ios::binary);
    if (!f) throw std::runtime_error("cannot open " + p);
    return {std::istreambuf_iterator<char>(f), {}};
}
std::vector<float> floats(const std::string& p)
{
    const auto s = text(p);
    std::vector<float> v(s.size() / 4);
    std::memcpy(v.data(), s.data(), v.size() * 4);
    return v;
}
void save(const std::string& p, const std::vector<float>& v)
{
    std::ofstream(p, std::ios::binary).write(reinterpret_cast<const char*>(v.data()), std::streamsize(v.size() * 4));
}

// 5mm 格子の点 (OutlineMesh の 1cm 格子と同じ作り方)
void fineProbes(ShellMesh& m, const std::vector<Vec2>& poly, int& nx, int& ny)
{
    nx = int(std::ceil((m.bbox[2] - m.bbox[0]) / kDx)) + 3;
    ny = int(std::ceil((m.bbox[3] - m.bbox[1]) / kDx)) + 3;
    m.probe.clear();
    constexpr double inset = 0.0005;
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i) {
            const double x = m.bbox[0] - kDx + i * kDx, y = m.bbox[1] - kDx + j * kDx;
            Vec2 v {x, y};
            if (!(outline::inside(poly, v) && outline::distToBoundary(poly, v) >= inset)) {
                size_t best = 0;
                double bd = 1e30;
                for (size_t k = 0; k < poly.size(); ++k)
                    if (const double d = std::hypot(poly[k].x - x, poly[k].y - y); d < bd) { bd = d; best = k; }
                const double L = std::hypot(poly[best].x, poly[best].y);  // 重心は原点
                v = {poly[best].x * (1 - inset / L), poly[best].y * (1 - inset / L)};
            }
            m.probe.push_back(v.x);
            m.probe.push_back(v.y);
        }
    m.ng = nx * ny;
}

void splitFlat(const ShellFem::Modes& r, int G, std::vector<float>& f, std::vector<float>& v)
{
    f.assign(size_t(M), 0.f);
    v.assign(size_t(G) * M, 0.f);
    for (int m = 0; m < M; ++m) f[size_t(m)] = float(r.freqs[size_t(m)]);
    for (int g = 0; g < G; ++g)
        for (int m = 0; m < M; ++m) v[size_t(g) * M + m] = float(r.values[size_t(g) * (M + E) + m]);
}

void makeTables(const std::string& dir, const std::string& out)
{
    ShellMesh mesh;
    mesh.loadFile(dir + "/mesh/mesh.bin");
    const auto poly = outline::polygon(outline::standard());
    int nx, ny;
    fineProbes(mesh, poly, nx, ny);
    const int G = mesh.ng;
    for (bool clamped : {false, true}) {
        const auto t0 = Clock::now();
        ShellFem fem;
        fem.init(mesh, clamped);
        fem.blockDepth = 0;
        const auto& r = fem.flatModes(M + E);
        std::vector<float> f, v;
        splitFlat(r, G, f, v);
        std::vector<float> ax((size_t(2) + G) * S * M, 0.f);
        for (int s = 0; s < S; ++s) {
            std::copy(f.begin(), f.end(), ax.begin() + std::ptrdiff_t(s * M));
            std::copy(v.begin(), v.end(), ax.begin() + std::ptrdiff_t(size_t(2) * S * M + size_t(s) * G * M));
        }
        const std::string tag = clamped ? "clamped" : "free";
        save(out + "/flat_" + tag + ".bin", ax);
        char js[256];
        std::snprintf(js, sizeof js, "{\"n_modes\": %d, \"n_steps\": %d, \"x0\": %.17g, \"y0\": %.17g, \"dx\": %.17g, \"nx\": %d, \"ny\": %d, \"flat_f0\": %.14g}",
                      M, S, mesh.bbox[0] - kDx, mesh.bbox[1] - kDx, kDx, nx, ny, r.freqs[0]);
        std::ofstream(out + "/" + tag + ".json", std::ios::binary) << js;
        std::printf("%s flat: %.1f s\n", tag.c_str(), secs(t0));
        // 今の表の 40 モードと同じか
        const auto old = floats(dir + (clamped ? "/tables_clamped" : "/tables") + std::string("/dome.bin"));
        double worst = 0;
        for (int m = 0; m < 40; ++m) worst = std::max(worst, std::abs(1200 * std::log2(double(old[size_t(m)]) / f[size_t(m)])));
        std::printf("  first 40 modes vs current table: max %.2f cents\n", worst);
        {  // 細かいメッシュ (3mm) との差: 高いモードのメッシュの誤差
            auto fine = outline::makeMesh(poly, 0.0028, 0.0021);
            ShellFem f2;
            f2.init(fine, clamped);
            f2.blockDepth = 0;
            const auto& r2 = f2.flatModes(M + E);
            for (int m : {0, 9, 19, 39, 59, 79})
                std::printf("  mode %2d: ratio %.3f, C4 %.0f Hz, finer mesh %+.1f cents\n", m + 1, r.freqs[size_t(m)] / r.freqs[0],
                            r.freqs[size_t(m)] / r.freqs[0] * 261.63, 1200 * std::log2(r2.freqs[size_t(m)] / r.freqs[size_t(m)]));
        }
        if (clamped) {
            const auto t1 = Clock::now();
            auto blob = fem.buildTensionAxis([](double k) { return ShellFem::drumTension(k, S); }, f.data(), v.data(), M, E, S, 8);
            ShellFem::normalizeDrumAxis(blob, M, S, r.freqs[0]);
            save(out + "/drum.bin", blob);
            std::printf("drum axis: %.1f s\n", secs(t1));
        }
    }
}

// 80 モードの軸から、低い方の n モードだけを取り出す
std::vector<float> firstModes(const std::vector<float>& a, int n)
{
    const size_t rows = a.size() / M;
    std::vector<float> o(rows * size_t(n));
    for (size_t r = 0; r < rows; ++r) std::copy_n(a.begin() + std::ptrdiff_t(r * M), n, o.begin() + std::ptrdiff_t(r * size_t(n)));
    return o;
}

struct Rig {
    ShapeTable tab, tabC;
    Engine e;
};
std::unique_ptr<Rig> rig(const std::string& dir, const std::string& out, int modes, bool current)
{
    auto r = std::make_unique<Rig>();
    if (current) {
        r->tab.load(dir + "/tables", {"dome", "saddle", "gutter", "free"});
        r->tabC.load(dir + "/tables_clamped", {"dome", "saddle", "gutter", "free", "drum"});
    } else {
        for (bool c : {false, true}) {
            auto& t = c ? r->tabC : r->tab;
            auto js = text(out + (c ? "/clamped.json" : "/free.json"));
            const std::string key = "\"n_modes\": 80";
            js.replace(js.find(key), key.size(), "\"n_modes\": " + std::to_string(modes));
            t.parseHeader(js);
            const auto flat = firstModes(floats(out + (c ? "/flat_clamped.bin" : "/flat_free.bin")), modes);
            for (const char* n : {"dome", "saddle", "gutter", "free"}) t.addAxis(n, flat.data(), flat.size() * 4);
            if (c) {
                const auto d = firstModes(floats(out + "/drum.bin"), modes);
                t.addAxis("drum", d.data(), d.size() * 4);
            }
        }
    }
    r->e.init(r->tab, &r->tabC);
    r->e.loadBowMap(text(dir + "/bowmap/bowmap.txt"));
    r->e.loadBowMap(text(dir + "/bowmap/bowmap_clamped.txt"), true);
    r->e.loadBowMap(text(dir + "/bowmap/bowmap_drum.txt"), true);
    return r;
}

struct Stereo { std::vector<float> l, r; };
Stereo note(Engine& e, const Engine::Params& p, int n, double sec, int* unsustained = nullptr)
{
    e.setParams(p);
    e.prepare(SR);
    e.setParams(p);
    const int c0 = e.sustainWarning().count;
    Stereo o;
    const int N = int(sec * SR), offAt = int((sec - 0.8) * SR);
    o.l.resize(size_t(N));
    o.r.resize(size_t(N));
    e.noteOn(n, 0.7f);
    for (int i = 0; i < N; i += 128) {
        if (i <= offAt && offAt < i + 128) e.noteOff(n);
        e.render(&o.l[size_t(i)], &o.r[size_t(i)], std::min(128, N - i));
    }
    if (unsustained) *unsustained += e.sustainWarning().count - c0;
    // 切れ目でプツッと鳴らないように
    for (int i = 0; i < 480; ++i) { const float g = float(i) / 480; o.l[size_t(N - 1 - i)] *= g; o.r[size_t(N - 1 - i)] *= g; }
    return o;
}

// 周波数帯の強さ (dB): 0.34 秒 (16384 点) のハン窓、打鍵の直後または t 秒から。素朴な FFT
void fft(std::vector<double>& re, std::vector<double>& im)
{
    const size_t n = re.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t b = n >> 1;
        for (; j & b; b >>= 1) j ^= b;
        j ^= b;
        if (i < j) { std::swap(re[i], re[j]); std::swap(im[i], im[j]); }
    }
    for (size_t len = 2; len <= n; len <<= 1)
        for (size_t i = 0; i < n; i += len)
            for (size_t k = 0; k < len / 2; ++k) {
                const double a = -2 * 3.141592653589793 * double(k) / double(len), c = std::cos(a), s = std::sin(a);
                const size_t u = i + k, v = u + len / 2;
                const double x = re[v] * c - im[v] * s, y = re[v] * s + im[v] * c;
                re[v] = re[u] - x; im[v] = im[u] - y; re[u] += x; im[u] += y;
            }
}
struct Bands { double total, high; };
Bands bands(const std::vector<float>& x, double t, double split, bool attack)
{
    const size_t n = 16384, o = size_t(t * SR);
    std::vector<double> re(n), im(n, 0.0);
    for (size_t i = 0; i < n; ++i) {
        // 打鍵の直後は、頭を削らないよう後ろ半分だけの窓
        const double w = attack ? 0.5 + 0.5 * std::cos(3.141592653589793 * double(i) / double(n)) : 0.5 - 0.5 * std::cos(2 * 3.141592653589793 * double(i) / double(n));
        re[i] = double(x[o + i]) * w;
    }
    fft(re, im);
    double a = 0, h = 0;
    for (size_t i = 1; i < n / 2; ++i) {
        const double p = re[i] * re[i] + im[i] * im[i];
        a += p;
        if (double(i) * SR / double(n) > split) h += p;
    }
    return {10 * std::log10(a + 1e-30), 10 * std::log10(h + 1e-30)};
}

void writeWav(const std::string& path, const std::vector<float>& l, const std::vector<float>& r)
{
    std::ofstream f(path, std::ios::binary);
    auto u32 = [&](uint32_t v) { f.write(reinterpret_cast<const char*>(&v), 4); };
    auto u16 = [&](uint16_t v) { f.write(reinterpret_cast<const char*>(&v), 2); };
    const uint32_t bytes = uint32_t(l.size() * 4);
    f.write("RIFF", 4); u32(36 + bytes); f.write("WAVEfmt ", 8);
    u32(16); u16(1); u16(2); u32(SR); u32(SR * 4); u16(4); u16(16);
    f.write("data", 4); u32(bytes);
    for (size_t i = 0; i < l.size(); ++i)
        for (float s : {l[i], r[i]}) u16(uint16_t(int16_t(std::clamp(s, -1.f, 1.f) * 32767)));
}

// sameContact: 接触時間を音程によらず C4 と同じにする (Low bright = 1)
struct Case { const char* name; int surface; float shape; int exciter, mallet; float pressure, speed; bool sameContact = false; };

void renderAll(const std::string& dir, const std::string& out)
{
    const auto a = rig(dir, out, 40, true), b = rig(dir, out, 80, false);
    const int P = 0, D = kDrumSurface, Ma = 0, B = 1;
    const std::vector<Case> cases {
        {"1_plate_classic", P, 0, Ma, 0, 1, 1}, {"2_plate_wood", P, 0, Ma, 3, 1, 1}, {"3_plate_metal", P, 0, Ma, 4, 1, 1},
        {"4_drum05_classic", D, 0.5f, Ma, 0, 1, 1}, {"5_drum05_wood", D, 0.5f, Ma, 3, 1, 1}, {"6_drum05_metal", D, 0.5f, Ma, 4, 1, 1},
        {"7_drum1_wood", D, 1, Ma, 3, 1, 1}, {"8_plate_bow", P, 0, B, 0, 1, 1}, {"9_plate_bow_press", P, 0, B, 0, 2.5f, 0.6f},
        {"10_drum05_bow", D, 0.5f, B, 0, 1, 1},
        {"11_plate_wood_same_contact", P, 0, Ma, 3, 1, 1, true}, {"12_drum05_wood_same_contact", D, 0.5f, Ma, 3, 1, 1, true},
        {"13_plate_felt_same_contact", P, 0, Ma, 1, 1, 1, true}, {"14_plate_felt", P, 0, Ma, 1, 1, 1},
    };
    std::printf("high = energy above the top of the 40 modes, relative to the whole (dB); attack = first 0.17 s, later = 0.5 s after the hit\n");
    for (const auto& c : cases) {
        Engine::Params p;
        p.surface = c.surface;
        p.shape = c.shape;
        p.exciter = c.exciter;
        p.mallet = c.mallet;
        p.pressure = c.pressure;
        p.speed = c.speed;
        p.width = 0.7f;
        Stereo all;
        float pk = 0;
        for (int n : {36, 48, 60}) {
            int bad[2] {};
            p.lowBright = c.sameContact ? 1.f : 0.f;
            const auto x = note(a->e, p, n, 3, &bad[0]), y = note(b->e, p, n, 3, &bad[1]);
            // 40 モードのいちばん高いもの
            std::vector<double> f(40);
            (c.surface == D ? a->tabC : a->tab).freqs(c.surface == D ? "drum" : "dome", c.shape, f.data());
            const double top = *std::max_element(f.begin(), f.end()) * std::pow(2.0, (n - 60) / 12.0) * 1.02;
            const auto xa = bands(x.l, 0, top, true), ya = bands(y.l, 0, top, true), xl = bands(x.l, 0.5, top, false), yl = bands(y.l, 0.5, top, false);
            std::printf("%-18s C%d  top40 %5.0f Hz  attack: high %6.1f -> %6.1f, level %+.1f | later: high %6.1f -> %6.1f, level %+.1f%s\n", c.name, n / 12 - 1,
                        top / 1.02, xa.high - xa.total, ya.high - ya.total, ya.total - xa.total, xl.high - xl.total, yl.high - yl.total,
                        yl.total - xl.total, bad[0] || bad[1] ? "  (not sustained)" : "");
            for (const auto* q : {&x, &y}) {
                for (float s : q->l) { pk = std::max(pk, std::abs(s)); if (!std::isfinite(s)) std::printf("NaN\n"); }
                for (float s : q->r) pk = std::max(pk, std::abs(s));
                all.l.insert(all.l.end(), q->l.begin(), q->l.end());
                all.r.insert(all.r.end(), q->r.begin(), q->r.end());
                all.l.resize(all.l.size() + size_t(0.3 * SR), 0.f);
                all.r.resize(all.r.size() + size_t(0.3 * SR), 0.f);
            }
        }
        // ファイルごとに同じ倍率でピーク -6dBFS に (40 と 80 の音量差はそのまま)
        for (auto& s : all.l) s *= 0.5f / pk;
        for (auto& s : all.r) s *= 0.5f / pk;
        writeWav(out + "/" + c.name + ".wav", all.l, all.r);
    }
}

void bench(const std::string& dir, const std::string& out)
{
    for (int modes : {40, 56, 64, 80}) {
        const auto r = rig(dir, out, modes, false);
        std::printf("%d modes:", modes);
        for (int surf : {0, kDrumSurface})
            for (int ex : {0, 1, 2}) {
                double best = 1e9;
                for (int rep = 0; rep < 3; ++rep) {
                    Engine::Params p;
                    p.surface = surf;
                    p.exciter = ex;
                    r->e.prepare(SR);
                    r->e.setParams(p);
                    std::vector<float> l(128), q(128);
                    const auto t0 = Clock::now();
                    int k = 0;
                    const double dur = 5;
                    for (int i = 0; i < int(dur * SR); i += 128) {
                        p.shape = float(0.5 - 0.5 * std::cos(double(i) / SR * 3.0));
                        r->e.setParams(p);
                        if (ex == 0) { if (i >= k * SR / 10) { r->e.noteOn(48 + k % 16, 0.8f); ++k; } }
                        else if (i == 0) for (int n = 0; n < 16; ++n) r->e.noteOn(48 + n, 0.7f);
                        r->e.render(l.data(), q.data(), 128);
                    }
                    best = std::min(best, secs(t0) / dur);
                }
                std::printf("  %s %s %.1f%%", surf ? "drum" : "plate", ex == 0 ? "mallet" : ex == 1 ? "bow" : "fb", 100 * best);
            }
        std::printf("\n");
        std::fflush(stdout);
    }
}
}  // namespace

int main(int argc, char** argv)
{
    if (argc < 4) { std::fprintf(stderr, "usage: modes80 <data> <out> tables|render|bench\n"); return 1; }
    const std::string dir = argv[1], out = argv[2], mode = argv[3];
    std::filesystem::create_directories(out);
    if (mode == "tables") makeTables(dir, out);
    else if (mode == "render") renderAll(dir, out);
    else bench(dir, out);
    return 0;
}
