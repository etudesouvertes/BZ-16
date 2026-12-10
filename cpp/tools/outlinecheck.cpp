// 輪郭ごとの計算 (ステップ5-4b) を確かめる。
// 輪郭 (今の輪郭・円・細長い楕円・ピーナッツ・しずく) × 高さ (平ら・ドーム) を CustomBuilder で計算し、
// 時間と、弓で Low・Mid・High が鳴るか (地図) と、実際に C4 で弾いたときの音程 (セント) を調べる。
// 使い方: outlinecheck <data ディレクトリ> [スレッド数]
#include "../../plugin/Source/CustomShape.h"

#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

using namespace bz16;

static std::vector<char> readAll(const std::string& path)
{
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("cannot open " + path);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

static CustomOutline ring(const double (&r)[8], double aspect = 1.0)
{
    CustomOutline o {};
    for (int i = 0; i < 8; ++i) {
        const double th = 2 * 3.141592653589793 * i / 8;
        o[size_t(2 * i)] = std::cos(th) * r[i] * aspect;
        o[size_t(2 * i + 1)] = std::sin(th) * r[i];
    }
    return o;
}

// x の [a, b) 秒で、周波数 lo〜hi の最大の山 (Hz)。ゼロ詰めの DFT を細かく走査する
static double peakHz(const std::vector<float>& x, int sr, double a, double b, double lo, double hi, double* level = nullptr)
{
    const int i0 = int(a * sr), i1 = std::min(int(x.size()), int(b * sr));
    double best = 0, bf = 0;
    for (double f = lo; f < hi; f += 0.25) {
        std::complex<double> acc = 0;
        const double w = 2 * 3.141592653589793 * f / sr;
        for (int i = i0; i < i1; i += 1) {
            const double win = 0.5 - 0.5 * std::cos(2 * 3.141592653589793 * (i - i0) / (i1 - i0));
            acc += double(x[size_t(i)]) * win * std::polar(1.0, -w * i);
        }
        if (std::abs(acc) > best) { best = std::abs(acc); bf = f; }
    }
    if (level) *level = best / ((i1 - i0) * 0.25);
    return bf;
}

static double cents(double f, double ref) { return 1200 * std::log2(f / ref); }

int main(int argc, char** argv)
{
    const std::string dir = argc > 1 ? argv[1] : "../data";
    const int threads = argc > 2 ? std::atoi(argv[2]) : 0;
    constexpr int SR = 48000;

    ShapeTable tab;
    tab.load(dir + "/tables", {"dome", "saddle", "gutter", "free"});
    Engine eng;
    eng.init(tab);
    const auto map = readAll(dir + "/bowmap/bowmap.txt");
    eng.loadBowMap(std::string(map.begin(), map.end()));
    eng.prepare(SR);
    const auto json = readAll(dir + "/tables/tables.json");
    const auto flat = readAll(dir + "/tables/dome.bin");
    const auto mesh = readAll(dir + "/mesh/mesh.bin");
    CustomBuilder builder(eng, std::string(json.begin(), json.end()), flat.data(), flat.size(), mesh.data(), mesh.size(), threads);
    builder.setNeedBowMap(true);

    const double ones[8] = {1, 1, 1, 1, 1, 1, 1, 1};
    const double pea[8] = {1, 1, 0.25, 1, 1, 1, 0.25, 1};
    const double tear[8] = {1.5, 1.2, 0.8, 0.55, 0.45, 0.55, 0.8, 1.2};
    struct Named { const char* name; CustomOutline o; };
    const Named outlines[] = {{"今の輪郭", standardOutline()}, {"円", ring(ones)}, {"細長い楕円", ring(ones, 3.0)},
                              {"ピーナッツ", ring(pea, 2.0)}, {"しずく", ring(tear)}};
    // 画面の初期値に加えた輪郭 (ShapeView.cpp と同じ点)
    const double s3 = std::sqrt(3.0) / 2, c45 = std::sqrt(0.5);
    auto pts = [](std::initializer_list<std::pair<double, double>> l) {
        CustomOutline o {};
        size_t i = 0;
        for (const auto& [x, y] : l) { o[i++] = x; o[i++] = y; }
        return o;
    };
    const double quad[8] = {1, 0.5, 1, 0.5, 1, 0.5, 1, 0.5};
    const Named extra[] = {
        {"楕円", ring(ones, 1.5)},
        {"角丸長方形", pts({{1.5, 0}, {1.4, 0.92}, {0, 1}, {-1.4, 0.92}, {-1.5, 0}, {-1.4, -0.92}, {0, -1}, {1.4, -0.92}})},
        {"角丸三角形", pts({{0, 1}, {-s3 / 2, 0.25}, {-s3, -0.5}, {-s3 / 2, -0.5}, {0, -0.5}, {s3 / 2, -0.5}, {s3, -0.5}, {s3 / 2, 0.25}})},
        {"四つ葉", ring(quad)},
        {"半月", pts({{1, 0}, {c45, c45}, {0, 1}, {-c45, c45}, {-1, 0}, {-0.5, 0}, {0, 0}, {0.5, 0}})},
    };
    const bool extraOnly = std::getenv("BZ_EXTRA_ONLY") != nullptr;
    const CustomHeights flatH {};
    const CustomHeights dome {0, 0, 0, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 0, 0, 0};

    std::vector<float> buf(size_t(SR) * 3);
    auto play = [&](int exciter, int mode, float shape, double dur) {
        Engine::Params p;
        p.surface = kCustomSurface;
        p.exciter = exciter;
        p.bowMode = mode;
        p.shape = shape;
        eng.setParams(p);
        eng.render(buf.data(), 64);  // 新しい枠への切り替えと変形量の追従
        for (int i = 0; i < 200; ++i) eng.render(buf.data(), 480);
        eng.noteOn(60, exciter == 0 ? 0.8f : 0.6f);
        const int n = int(dur * SR);
        std::vector<float> y(static_cast<size_t>(n));
        eng.render(y.data(), n);
        eng.noteOff(60);
        for (int i = 0; i < 200; ++i) eng.render(buf.data(), 480);  // 減衰させる
        return y;
    };

    std::vector<Named> list;
    if (extraOnly) list.assign(std::begin(extra), std::end(extra));
    else list.assign(std::begin(outlines), std::end(outlines));
    for (const auto& o : list)
        for (int hv = 0; hv < 2; ++hv) {
            builder.request(hv ? dome : flatH, o.o);
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            while (builder.status().busy) std::this_thread::sleep_for(std::chrono::milliseconds(20));
            const auto st = builder.status();
            std::printf("%-12s %-4s %5.1f 秒  モード %2d/%2d/%2d  地図: Low %d Mid %d High %d  ", o.name, hv ? "ドーム" : "平ら", st.seconds,
                        st.targets[0], st.targets[1], st.targets[2], st.bowable[0], st.bowable[1], st.bowable[2]);
            // マレット (k=0): 最低モードが C4 のはず
            {
                const auto y = play(0, 0, 0.f, 1.0);
                std::printf("マレット最低 %+5.1f  ", cents(peakHz(y, SR, 0.05, 1.0, 180, 380), 261.63));
            }
            // 弓 (k=1): 鳴らすモードが C4 のはず
            for (int mode = 0; mode < 3; ++mode) {
                const auto y = play(1, mode, 1.f, 2.5);
                double lv;
                const double f = peakHz(y, SR, 1.5, 2.5, 200, 340, &lv);
                double rms = 0;
                for (size_t i = size_t(1.5 * SR); i < y.size(); ++i) rms += double(y[i]) * y[i];
                rms = std::sqrt(rms / (y.size() - size_t(1.5 * SR)));
                std::printf("%s %+6.1f (%.0fdB)  ", mode == 0 ? "Low" : mode == 1 ? "Mid" : "High", cents(f, 261.63), 20 * std::log10(std::max(rms, 1e-9)));
            }
            std::printf("\n");
        }
    return 0;
}
