// マレットの種類の確認 (CLAUDE.md「マレットの種類」)。プラグインと同じ Engine で鳴らす。
// 使い方:
//   malletcheck <data> fit          : 物理モデルの種類ごとに、K (平板・C4・強さ 0.6・Hardness 0.5 で contactMs になる値) と
//                                     gain (同じ条件の最初の 0.3 秒の RMS を Classic にそろえる倍率) を求めて表示する (kMallets に写す)
//   malletcheck <data> <出力> [check] : 種類ごとに C2〜C6 × 強さ 0.2・0.6・1.0 を 1.5 秒ごと (15 打) に鳴らし、
//                                     <出力>/mallet_<種類>_<flat|dome>.wav に書き出す。ピーク・明るさ・接触時間・
//                                     当たった回数を表示。書き出しの倍率は全種類共通 (Classic の平板・C4・0.6 を -18dBFS)。
//                                     Hardness 0・1 での接触時間も表示する。<出力> が check なら書き出さない
// 明るさ: 最初の 50ms の、微分と元の RMS 比から求めた目安の周波数。
#include "../../plugin/Source/Engine.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

using namespace bz16;

static std::vector<char> readAll(const std::string& path)
{
    std::ifstream f(path, std::ios::binary);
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

constexpr int SR = 48000, BLOCK = 128;

struct Hit { float peak; double bright, contactMs, rms; int contacts; };

// 1 打を鳴らす (len サンプルを out に書く。out が null なら内部で用意)
static Hit strike(Engine& eng, const Engine::Params& p, int note, float vel, float* out, int len)
{
    std::vector<float> tmp;
    if (!out) { tmp.resize(size_t(len)); out = tmp.data(); }
    eng.setParams(p);
    eng.prepare(SR);
    eng.noteOn(note, vel);
    for (int i = 0; i < len; i += BLOCK) eng.render(out + i, std::min(BLOCK, len - i));
    Hit h{};
    for (int i = 0; i < len; ++i) h.peak = std::max(h.peak, std::abs(out[i]));
    double e = 0, ed = 0, r = 0;
    const int nr = std::min(len, int(0.3 * SR));
    for (int i = 0; i < nr; ++i) r += double(out[i]) * out[i];
    h.rms = std::sqrt(r / nr);
    for (int i = 1; i < std::min(len, SR / 20); ++i) {
        const double x = out[i], d = x - out[i - 1];
        e += x * x; ed += d * d;
    }
    h.bright = SR / (2 * 3.14159265358979) * std::sqrt(ed / std::max(e, 1e-30));
    h.contactMs = 1000.0 * eng.maxContactSamples() / eng.contactRate();
    h.contacts = eng.maxContacts();
    return h;
}

static double db(double x) { return 20 * std::log10(x + 1e-12); }

int main(int argc, char** argv)
{
    const std::string dir = argc > 1 ? argv[1] : "../data", arg = argc > 2 ? argv[2] : ".";
    ShapeTable tab;
    tab.load(dir + "/tables", {"dome", "saddle", "gutter", "free"});
    Engine eng;
    eng.init(tab);
    const auto map = readAll(dir + "/bowmap/bowmap.txt");
    eng.loadBowMap(std::string(map.begin(), map.end()));

    Engine::Params base;
    base.exciter = int(Exciter::Mallet);
    base.hardness = 0.5f;
    base.surface = 0;
    base.shape = 0.f;
    const int len = int(1.5 * SR);

    if (arg == "fit") {
        Engine::Params pc = base;
        pc.mallet = 0;
        const double ref = strike(eng, pc, 60, 0.6f, nullptr, len).rms;
        for (int mt = 1; mt < kNumMallets; ++mt) {
            const auto& M = kMallets[mt];
            Engine::Params p = base;
            p.mallet = mt;
            p.malletGainOverride = 1.f;
            double lo = 2, hi = 18;
            for (int it = 0; it < 40; ++it) {
                const double mid = 0.5 * (lo + hi);
                p.malletKOverride = float(std::pow(10.0, mid));
                if (strike(eng, p, 60, 0.6f, nullptr, SR / 20).contactMs > M.contactMs) lo = mid; else hi = mid;
            }
            p.malletKOverride = float(std::pow(10.0, 0.5 * (lo + hi)));
            const auto h = strike(eng, p, 60, 0.6f, nullptr, len);
            std::printf("    {\"%s\", %.3gf, %.2gf, %.2gf, %.3gf, %.4gf, %.4gf},  // contact %.3fms\n", M.name, M.mass, M.alpha,
                        M.hyst, M.contactMs, p.malletKOverride, ref / h.rms, h.contactMs);
        }
        return 0;
    }

    if (arg == "bench") {
        // 負荷: 16 音を 0.1 秒ごとに 1 音ずつ叩き続ける (10 秒、ドームを変形しながら)。1 コアに対する割合
        for (int mt = 0; mt < kNumMallets; ++mt) {
            Engine::Params p = base;
            p.mallet = mt;
            p.shape = 0.5f;
            eng.setParams(p);
            eng.prepare(SR);
            std::vector<float> buf(BLOCK);
            const auto t0 = std::chrono::steady_clock::now();
            int next = 0, k = 0;
            for (int i = 0; i < 10 * SR; i += BLOCK) {
                if (i >= next) { eng.noteOn(48 + (k * 7) % 36, 0.5f + 0.5f * float(k % 3) / 2); ++k; next += SR / 10; }
                p.shape = 0.5f + 0.5f * std::sin(float(i) / SR);
                eng.setParams(p);
                eng.render(buf.data(), BLOCK);
            }
            const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            std::printf("%-8s %.1f%%\n", kMallets[mt].name, 100 * sec / 10);
        }
        return 0;
    }

    const int notes[5] = {36, 48, 60, 72, 84};
    const char* noteNames[5] = {"C2", "C3", "C4", "C5", "C6"};
    const float vels[3] = {0.2f, 0.6f, 1.0f};
    float g = 0;  // 書き出しの倍率 (全種類共通)
    for (int mt = 0; mt < kNumMallets; ++mt) {
        Engine::Params p = base;
        p.mallet = mt;
        std::printf("%s\n", kMallets[mt].name);
        for (int shapeIdx = 0; shapeIdx < 2; ++shapeIdx) {
            p.shape = shapeIdx == 0 ? 0.f : 1.f;
            std::vector<float> out(size_t(15 * len));
            std::printf("  %s  (peak dB / RMS 0.3s dB / bright Hz / contact ms / hits)\n", shapeIdx == 0 ? "flat" : "dome");
            for (int a = 0; a < 5; ++a) {
                std::printf("    %s:", noteNames[a]);
                for (int b = 0; b < 3; ++b) {
                    const auto h = strike(eng, p, notes[a], vels[b], out.data() + size_t((a * 3 + b) * len), len);
                    if (mt == 0) std::printf("  %6.1f %6.1f %5.0f", db(h.peak), db(h.rms), h.bright);
                    else std::printf("  %6.1f %6.1f %5.0f %5.2f %d", db(h.peak), db(h.rms), h.bright, h.contactMs, h.contacts);
                }
                std::printf("\n");
            }
            if (mt == 0 && shapeIdx == 0) {
                float pk = 0;
                for (int i = 7 * len; i < 8 * len; ++i) pk = std::max(pk, std::abs(out[size_t(i)]));
                g = std::pow(10.f, -18.f / 20.f) / std::max(pk, 1e-9f);
            }
            for (auto& x : out) x *= g;
            if (arg != "check")
                writeWav(arg + "/mallet_" + kMallets[mt].name + "_" + (shapeIdx == 0 ? "flat" : "dome") + ".wav", out, SR);
        }
        if (mt > 0) {
            p.shape = 0.f;
            std::printf("  Hardness 0 / 0.5 / 1 (C4, 0.6, flat) contact:");
            for (float hd : {0.f, 0.5f, 1.f}) {
                p.hardness = hd;
                const auto h = strike(eng, p, 60, 0.6f, nullptr, SR / 20);
                std::printf(" %.2fms", h.contactMs);
            }
            std::printf("\n");
        }
    }
    std::printf("output gain %+.1f dB\n", db(g));
    return 0;
}
