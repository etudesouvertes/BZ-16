// 変形量の自動化 (エンベロープ・LFO) の確認。曲面 Dome で、励振 3 種 × 設定 3 種 × C3・C4・C5。
//   lfo  : Shape 0.5、LFO 10Hz・深さ 0.5 (最も速く深い)
//   env+ : エンベロープ +1、立ち上がり 0、戻り 0.3 秒 (打鍵の瞬間に最大まで曲がり、すぐ戻る)
//   env- : Shape 1、エンベロープ -1、立ち上がり 0.5 秒、戻らない (Hold)
// 弓・フィードバックは 0.1〜7 秒押さえ、2・4 秒に同じ鍵を打ち直す。マレットは 1 秒ごとに同じ鍵。
// 0.5 秒ごとの RMS、NaN、跳び (打鍵から 30ms 以外で、隣のサンプルとの差が直前 10ms の最大の 4 倍かつ 0.01 超) を表示。
// 使い方: modcheck <data ディレクトリ> <出力ディレクトリ>
#include "../../plugin/Source/Engine.h"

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

static void writeWav(const std::string& path, const std::vector<float>& l, const std::vector<float>& r, int sr)
{
    std::ofstream f(path, std::ios::binary);
    auto u32 = [&](uint32_t v) { f.write(reinterpret_cast<const char*>(&v), 4); };
    auto u16 = [&](uint16_t v) { f.write(reinterpret_cast<const char*>(&v), 2); };
    const uint32_t bytes = uint32_t(l.size() * 4);
    f.write("RIFF", 4); u32(36 + bytes); f.write("WAVEfmt ", 8);
    u32(16); u16(1); u16(2); u32(uint32_t(sr)); u32(uint32_t(sr * 4)); u16(4); u16(16);
    f.write("data", 4); u32(bytes);
    for (size_t i = 0; i < l.size(); ++i)
        for (float s : {l[i], r[i]}) u16(uint16_t(int16_t(std::max(-1.f, std::min(1.f, s)) * 32767)));
}

int main(int argc, char** argv)
{
    const std::string dir = argc > 1 ? argv[1] : "../data", outDir = argc > 2 ? argv[2] : ".";
    constexpr int SR = 48000, BLOCK = 128;
    ShapeTable tab;
    tab.load(dir + "/tables", {"dome", "saddle", "gutter", "free"});
    Engine eng;
    eng.init(tab);
    const auto map = readAll(dir + "/bowmap/bowmap.txt");
    eng.loadBowMap(std::string(map.begin(), map.end()));

    const char* exn[] = {"Mallet", "Bow", "Feedback"};
    const char* setn[] = {"lfo", "env+", "env-"};
    int bad = 0;
    for (int ex = 0; ex < 3; ++ex)
        for (int set = 0; set < 3; ++set)
            for (int note : {48, 60, 72}) {
                Engine::Params p;
                p.exciter = ex;
                p.hardness = 0.6f;
                p.decay = 2.f;
                if (set == 0) { p.shape = 0.5f; p.lfoRate = 10.f; p.lfoDepth = 0.5f; }
                if (set == 1) { p.envAmount = 1.f; p.envAttack = 0.f; p.envDecay = 0.3f; }
                if (set == 2) { p.shape = 1.f; p.envAmount = -1.f; p.envAttack = 0.5f; p.envDecay = Engine::kEnvHold; }
                eng.setParams(p);
                eng.prepare(SR);
                const double dur = 8.0;
                const int n = int(dur * SR);
                std::vector<float> l(static_cast<size_t>(n)), r(static_cast<size_t>(n));
                std::vector<double> onsets = ex == 0 ? std::vector<double> {0.1, 1.1, 2.1, 3.1, 4.1, 5.1, 6.1}
                                                     : std::vector<double> {0.1, 2.1, 4.1};
                size_t next = 0;
                for (int i = 0; i < n; i += BLOCK) {
                    const double t = double(i) / SR;
                    while (next < onsets.size() && onsets[next] <= t) { eng.noteOn(note, 0.6f); ++next; }
                    if (ex != 0 && t >= 7.0 && t < 7.0 + double(BLOCK) / SR) eng.noteOff(note);
                    eng.render(l.data() + i, r.data() + i, std::min(BLOCK, n - i));
                }
                int nan = 0, jumps = 0;
                std::string rms;
                for (auto& x : l) if (!std::isfinite(x)) { ++nan; x = 0; }
                for (int k = 0; k < 16; ++k) {
                    double e = 0;
                    for (int i = k * SR / 2; i < (k + 1) * SR / 2; ++i) e += double(l[size_t(i)]) * l[size_t(i)];
                    char b[16];
                    std::snprintf(b, sizeof b, " %4.0f", 10 * std::log10(e / (SR / 2) + 1e-20));
                    rms += b;
                }
                const int W = SR / 100;
                for (size_t i = size_t(W) + 1; i < l.size(); ++i) {
                    bool nearOnset = false;
                    for (double o : onsets) nearOnset |= double(i) / SR >= o && double(i) / SR < o + 0.03;
                    if (nearOnset) continue;
                    float m = 0;
                    for (size_t j = i - size_t(W); j < i; ++j) m = std::max(m, std::abs(l[j] - l[j - 1]));
                    const float d = std::abs(l[i] - l[i - 1]);
                    if (d > 4 * m && d > 0.01f) ++jumps;
                }
                std::printf("%-8s %-4s %d: RMS%s  跳び %d%s\n", exn[ex], setn[set], note, rms.c_str(), jumps, nan ? "  NaN!" : "");
                bad += nan;
                std::string sn = setn[set];
                for (auto& c : sn) if (c == '+') c = 'p'; else if (c == '-') c = 'm';
                writeWav(outDir + "/mod_" + exn[ex] + "_" + sn + "_" + std::to_string(note) + ".wav", l, r, SR);
            }
    return bad ? 1 : 0;
}
