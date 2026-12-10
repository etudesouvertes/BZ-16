// 描いた形 (Custom) の差し替えを、実時間で音を作りながら確かめる (ステップ5-3a)。
// 弓で C4 を押さえたまま、マレットで E4 を 0.75 秒ごとに叩く。0 秒に形 A、12 秒に形 B の計算を頼む。
// 押さえた弓の音は発音時の形のまま、次に叩いた音から新しい形になるはず。NaN・跳び (クリック) を調べ、WAV を書く。
// (打鍵から 30ms 以内は立ち上がりなので跳びに数えない)
// 使い方: customrender <data ディレクトリ> <出力 WAV> [スレッド数]
#include "../../plugin/Source/CustomShape.h"

#include <chrono>
#include <cstdlib>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

using namespace bz16;
using Clock = std::chrono::steady_clock;

static std::vector<char> readAll(const std::string& path)
{
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("cannot open " + path);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

static void writeWav(const std::string& path, const std::vector<float>& x, int sr)
{
    std::ofstream f(path, std::ios::binary);
    auto u32 = [&](uint32_t v) { f.write(reinterpret_cast<const char*>(&v), 4); };
    auto u16 = [&](uint16_t v) { f.write(reinterpret_cast<const char*>(&v), 2); };
    const uint32_t bytes = uint32_t(x.size() * 2);
    f.write("RIFF", 4); u32(36 + bytes); f.write("WAVEfmt ", 8);
    u32(16); u16(1); u16(1); u32(uint32_t(sr)); u32(uint32_t(sr * 2)); u16(2); u16(16);
    f.write("data", 4); u32(bytes);
    for (float s : x) u16(uint16_t(int16_t(std::max(-1.f, std::min(1.f, s)) * 32767)));
}

int main(int argc, char** argv)
{
    const std::string dir = argc > 1 ? argv[1] : "../data";
    const std::string outPath = argc > 2 ? argv[2] : "custom.wav";
    const int threads = argc > 3 ? std::atoi(argv[3]) : 0;
    constexpr int SR = 48000, BLOCK = 480;
    constexpr double DUR = 26.0;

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

    const double c = 1.0 / 3.0;
    const CustomBuilder::Heights shapeA {1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};             // 角
    const CustomBuilder::Heights shapeB {1, 1, 1, 1, -c, -c, -c, -c, -c, -c, -c, -c, 1, 1, 1, 1};  // ガターと同じ

    Engine::Params p;
    p.surface = kCustomSurface;
    p.shape = 1.f;
    eng.setParams(p);

    std::vector<float> out;
    out.reserve(size_t(DUR * SR));
    const auto t0 = Clock::now();
    double nextMallet = 0.5;
    bool bowOn = false, reqB = false, wasBusy = false, wasPreview = false;
    std::vector<double> onsets;  // 打鍵の時刻 (打鍵直後の立ち上がりは跳びに数えない)
    // BZ_LAZYMAP=1: 最初はマレットだけのつもりで地図を作らせず、10 秒で弓の地図を頼む
    const bool lazy = std::getenv("BZ_LAZYMAP") != nullptr;
    builder.setNeedBowMap(!lazy);
    bool lazyOn = !lazy;
    builder.request(shapeA);
    std::printf("0.0 秒: 形 A (角) を依頼\n");
    for (int b = 0; b < int(DUR * SR / BLOCK); ++b) {
        const double t = double(b) * BLOCK / SR;
        if (!bowOn && t >= 0.2) {
            p.exciter = int(Exciter::Bow); p.bowMode = 0;
            eng.setParams(p);
            eng.noteOn(60, 0.6f);
            onsets.push_back(t);
            bowOn = true;
        }
        if (t >= nextMallet) {
            p.exciter = int(Exciter::Mallet);
            eng.setParams(p);
            eng.noteOn(64, 0.8f);
            onsets.push_back(t);
            nextMallet += 0.75;
        }
        if (!reqB && t >= 12.0) {
            builder.request(shapeB);
            reqB = true;
            std::printf("12.0 秒: 形 B (ガター) を依頼\n");
        }
        if (t >= 24.0 && bowOn) { eng.noteOff(60); bowOn = false; }
        if (!lazyOn && t >= 10.0) {
            builder.setNeedBowMap(true);
            lazyOn = true;
            std::printf("10.0 秒: 弓の地図を頼む (地図あり %d)\n", builder.status().bowMapped);
        }
        const auto st = builder.status();
        if (st.preview && !wasPreview)
            std::printf("%.1f 秒: 試し鳴らしを渡した (%.1f 秒)\n", t, st.previewSeconds);
        wasPreview = st.preview;
        if (wasBusy && !st.busy)
            std::printf("%.1f 秒: 計算終了 (%.1f 秒)  地図 %d  鳴る: Low %d Mid %d High %d\n", t, st.seconds, st.bowMapped, st.bowable[0], st.bowable[1], st.bowable[2]);
        wasBusy = st.busy;
        out.resize(out.size() + BLOCK);
        eng.render(out.data() + out.size() - BLOCK, BLOCK);
        // 実時間に合わせる
        const auto due = t0 + std::chrono::microseconds(int64_t((t + double(BLOCK) / SR) * 1e6));
        std::this_thread::sleep_until(due);
    }

    // NaN、最大値、跳び (隣のサンプルとの差。直前 10ms の差の最大の 4 倍を超えたら跳びとみなす)
    int nan = 0, jumps = 0;
    float peak = 0;
    for (size_t i = 0; i < out.size(); ++i) {
        if (!std::isfinite(out[i])) { ++nan; out[i] = 0; continue; }
        peak = std::max(peak, std::abs(out[i]));
    }
    const int W = SR / 100;
    for (size_t i = size_t(W) + 1; i < out.size(); ++i) {
        float m = 0;
        for (size_t j = i - size_t(W); j < i; ++j) m = std::max(m, std::abs(out[j] - out[j - 1]));
        const float d = std::abs(out[i] - out[i - 1]);
        bool nearOnset = false;
        for (double o : onsets) nearOnset |= double(i) / SR >= o && double(i) / SR < o + 0.03;
        if (!nearOnset && d > 4 * m && d > 0.01f) {
            ++jumps;
            if (jumps <= 10) std::printf("  跳び %.3f 秒: %.4f (直前の最大 %.4f)\n", double(i) / SR, d, m);
        }
    }
    std::printf("NaN %d  ピーク %.1f dBFS  跳び %d 回\n", nan, 20 * std::log10(std::max(peak, 1e-9f)), jumps);
    writeWav(outPath, out, SR);
    return nan ? 1 : 0;
}
