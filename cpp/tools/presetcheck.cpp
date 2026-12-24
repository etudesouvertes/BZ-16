// プリセット (JSON) を読み、プラグインと同じ Engine で試し弾きを WAV に書き出す (工場出荷のプリセットの確認用)。
// マレット: C3・C4・C5 を叩き、最後に C4-E4-G4 の和音。弓・フィードバック: C3・C4・C5 を 2.5 秒ずつ押さえる。
// 名前が "Morph" で始まるものは、鳴らしたまま Shape を 0→1→0 に動かす。
// NaN・ピーク・音ごとの RMS・鳴りにくいモードの警告を表示する。
// 使い方: presetcheck <data ディレクトリ> <出力ディレクトリ> <preset.json>...
// エフェクト: プリセットの設定 (chorus・flanger・delay・reverb が "On") でかける。確認用に環境変数 BZ_FX=chorus,flanger,delay,reverb で
// 既定の値のまま On にでき、BZ_FXP='"flangerfeedback": -90, "delaypingpong": "On"' のように値を上書きできる (テンポは 120)
// 音量合わせ: 環境変数 BZ_LOUD=1 で、どのプリセットも同じ試し弾き (C3・C4・C5 を強さ 0.7 で 2 秒ずつ、最後に強さ 1.0 の C4-E4-G4)
// にし、音ごとの最大の瞬時ラウドネス (BS.1770 の K 特性、400 ms) と、その平均 (LUFS)、和音のピークを表示する。
// エフェクトはかけず、Morph は Shape を 0.5 に止める
// 台本: 環境変数 BZ_SCRIPT=<ファイル> で、試し弾きの代わりに台本どおり鳴らす (紹介動画の音)。1 行 1 命令 (# 以降は無視):
//   dur <秒>                          書き出す長さ
//   <秒> on <ノート> <強さ 0〜1>       / <秒> off <ノート>
// 環境変数 BZ_SR=<Hz>: エンジンだけそのサンプルレートで動かし、音程を 48000/BZ_SR 倍にずらす (ユニゾンの試作用)
//   <秒> ramp <名前> <始め> <終わり> <かける秒>   名前 = shape・strikex・strikey・bowx・bowy・pressure・speed・hardness
//                                     (位置は 0〜1。ramp の前と後は、始めと終わりの値のまま)
#include "../../plugin/Source/CustomShape.h"
#include "../../plugin/Source/BarBuilder.h"
#include "../../plugin/Source/RodBuilder.h"
#include "../../plugin/Source/Effects.h"
#include "../../plugin/Source/BodyParams.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <sstream>
#include <thread>
#include <vector>

using namespace bz16;
namespace fs = std::filesystem;

static std::vector<char> readAll(const std::string& path)
{
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("cannot open " + path);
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

// make_factory_presets.py / プラグインの Save... が書く形だけを読む簡単な読み取り
static size_t findKey(const std::string& s, const std::string& key)
{
    const auto k = s.find("\"" + key + "\"");
    if (k == std::string::npos) throw std::runtime_error("missing " + key);
    return s.find(':', k) + 1;
}
static std::string str(const std::string& s, const std::string& key)
{
    const auto a = s.find('"', findKey(s, key)) + 1;
    return s.substr(a, s.find('"', a) - a);
}
static double num(const std::string& s, const std::string& key) { return std::stod(s.substr(findKey(s, key))); }
static bool has(const std::string& s, const std::string& key) { return s.find("\"" + key + "\"") != std::string::npos; }
template <size_t N = 16>
static std::array<double, N> arr(const std::string& s, const std::string& key)
{
    std::array<double, N> v {};
    size_t p = s.find('[', findKey(s, key)) + 1;
    for (auto& x : v) {
        size_t used = 0;
        while (s[p] == ' ' || s[p] == '\n' || s[p] == '\r' || s[p] == ',') ++p;
        x = std::stod(s.substr(p), &used);
        p += used;
    }
    return v;
}
static int indexOf(const std::vector<std::string>& v, const std::string& x)
{
    for (size_t i = 0; i < v.size(); ++i) if (v[i] == x) return int(i);
    throw std::runtime_error("unknown choice " + x);
}

struct Note { double t, len; int note; float vel; };
struct Ramp { double t, len; std::string name; float a, b; };

// 台本を読む (BZ_SCRIPT)。notes・dur・ramps を置き換える
static void readScript(const std::string& path, std::vector<Note>& notes, double& dur, std::vector<Ramp>& ramps)
{
    const auto raw = readAll(path);
    std::istringstream in(std::string(raw.begin(), raw.end()));
    std::string line;
    notes.clear();
    ramps.clear();
    std::vector<std::pair<double, int>> offs;
    while (std::getline(in, line)) {
        if (const auto h = line.find('#'); h != std::string::npos) line.resize(h);
        std::istringstream ls(line);
        std::string a, cmd;
        if (!(ls >> a)) continue;
        if (a == "dur") { ls >> dur; continue; }
        const double t = std::stod(a);
        ls >> cmd;
        if (cmd == "on") { Note n {t, 0, 60, 0.7f}; ls >> n.note >> n.vel; notes.push_back(n); }
        else if (cmd == "off") { int nn; ls >> nn; offs.push_back({t, nn}); }
        else if (cmd == "ramp") { Ramp r; r.t = t; ls >> r.name >> r.a >> r.b >> r.len; ramps.push_back(r); }
        else throw std::runtime_error("bad script line: " + line);
    }
    // off は、それより前の同じノートの on の長さにする
    for (const auto& [t, nn] : offs)
        for (auto it = notes.rbegin(); it != notes.rend(); ++it)
            if (it->note == nn && it->t <= t && it->len == 0) { it->len = std::max(1e-3, t - it->t); break; }
}

int main(int argc, char** argv)
{
    if (argc < 4) { std::printf("presetcheck <data> <out> <preset.json>...\n"); return 2; }
    const std::string dir = argv[1], outDir = argv[2];
    constexpr int SR = 48000, BLOCK = 128;
    fs::create_directories(outDir);

    ShapeTable tab, tabC;
    tab.load(dir + "/tables", {"dome", "saddle", "gutter", "free"});
    tabC.load(dir + "/tables_clamped", {"dome", "saddle", "gutter", "free", "drum"});
    Engine eng;
    int sustain0 = 0;   // 前のプリセットまでの「持続しなかった」の回数
    eng.init(tab, &tabC);
    const auto map = readAll(dir + "/bowmap/bowmap.txt");
    eng.loadBowMap(std::string(map.begin(), map.end()));
    const auto mapC = readAll(dir + "/bowmap/bowmap_clamped.txt");
    eng.loadBowMap(std::string(mapC.begin(), mapC.end()), true);
    const auto mapD = readAll(dir + "/bowmap/bowmap_drum.txt");
    eng.loadBowMap(std::string(mapD.begin(), mapD.end()), true);
    ShapeTable tabR;  // 棒 (Bar・Rod)
    tabR.load(dir + "/tables_rod", {"bar", "straight", "fork", "triangle", "helix", "wire"});
    eng.setRodTable(tabR);
    const auto mapR = readAll(dir + "/bowmap/bowmap_rod.txt");
    eng.loadRodBowMap(std::string(mapR.begin(), mapR.end()));
    {
        const auto airD = readAll(dir + "/tables_clamped/drum_air.bin");
        eng.setDrumAir(reinterpret_cast<const float*>(airD.data()), airD.size() / sizeof(float));
    }
    const auto json = readAll(dir + "/tables/tables.json");
    const auto flat = readAll(dir + "/tables/dome.bin");
    const auto mesh = readAll(dir + "/mesh/mesh.bin");
    CustomBuilder builder(eng, std::string(json.begin(), json.end()), flat.data(), flat.size(), mesh.data(), mesh.size(), 0);
    if (std::getenv("BZ_MALLETONLY")) builder.setMalletOnly(true);  // プラグインと同じ (弓の計算をしない)
    else builder.setNeedBowMap(true);
    const auto jsonC = readAll(dir + "/tables_clamped/tables.json");
    const auto flatC = readAll(dir + "/tables_clamped/dome.bin");
    const std::string jsonCs(jsonC.begin(), jsonC.end());
    builder.setClampedData(jsonCs, flatC.data(), flatC.size());

    // 描いた Bar の削り・Rod の曲げ
    const auto jsonR = readAll(dir + "/tables_rod/tables.json");
    BarBuilder barBuilder(eng, std::string(jsonR.begin(), jsonR.end()));
    RodBuilder rodBuilder(eng, std::string(jsonR.begin(), jsonR.end()));
    if (std::getenv("BZ_MALLETONLY")) barBuilder.setMalletOnly(true);

    const std::vector<std::string> surfaces {"Dome", "Saddle", "Gutter", "Free", "Custom", "Drumhead", "Bar", "Rod"};
    const std::vector<std::string> exciters {"Mallet", "Bow", "Feedback"};
    const std::vector<std::string> modes {"Low", "Mid", "High"};
    int bad = 0;
    for (int a = 3; a < argc; ++a) {
        const fs::path path = fs::path(argv[a]);
        const auto raw = readAll(path.string());
        // BZ_FXP の値を先頭に置くと、同じ名前の値より先に見つかる
        const char* fxp = std::getenv("BZ_FXP");
        const std::string s = (fxp ? std::string("{") + fxp + ", " : std::string()) + std::string(raw.begin(), raw.end());
        const std::string name = path.stem().string();
        // "Morph" で始まり、変形量の自動化を使わないものは Shape を手で動かす代わりに 0→1→0 に動かす
        bool morph = name.find("Morph") != std::string::npos;
        const bool loud = std::getenv("BZ_LOUD") != nullptr;

        Engine::Params p;
        // Body と形 (以前の形式のファイルは "surface")。Drum shape が Custom なら描いた輪郭の膜
        bool drumShapeCustom = false;
        if (has(s, "body")) {
            const int b = indexOf(std::vector<std::string> {"Plate", "Drum", "Bar", "Rod"}, str(s, "body"));
            const int ps = has(s, "plateshape") ? indexOf(std::vector<std::string> {"Dome", "Saddle", "Gutter", "Free", "Custom"}, str(s, "plateshape")) : 0;
            p.surface = body::surfaceOf(b, ps);
            drumShapeCustom = has(s, "drumshape") && str(s, "drumshape") == "Custom";
        } else {
            p.surface = indexOf(surfaces, str(s, "surface"));
            drumShapeCustom = p.surface == kDrumSurface;  // 以前の Drumhead は描いた輪郭で鳴っていた
        }
        // 弓・フィードバックの項目は 2026-12-24 にプラグインから外した (以前のプリセットを調べるときだけ使う)
        if (has(s, "exciter")) {
            p.exciter = indexOf(exciters, str(s, "exciter"));
            p.bowMode = indexOf(modes, str(s, "bowmode"));
            p.pressure = float(num(s, "pressure"));
            p.speed = float(num(s, "speed"));
        }
        p.shape = float(num(s, "shape"));
        p.hardness = float(num(s, "hardness"));
        p.decay = float(num(s, "decay"));
        const float gain = float(std::pow(10.0, num(s, "volume") / 20));
        if (has(s, "material")) {
            const auto m = str(s, "material");
            for (int i = 0; i < kNumMaterials; ++i) if (m == kMaterials[i].name) p.material = i;
        }
        if (has(s, "edge")) p.edge = str(s, "edge") == "Clamped" ? 1 : 0;
        p.rodShape = has(s, "rodshape") ? indexOf(std::vector<std::string> {"Straight", "Fork", "Triangle", "Helix", "Wire", "Custom"}, str(s, "rodshape")) : 0;
        p.barCustom = has(s, "barprofile") && str(s, "barprofile") == "Custom";
        builder.setClamped(p.edge == 1);
        builder.setDrum(p.surface == kDrumSurface && drumShapeCustom);
        if (has(s, "mallet")) {
            const auto m = str(s, "mallet");
            for (int i = 0; i < kNumMallets; ++i) if (m == kMallets[i].name) p.mallet = i;
        }
        {
            auto cm = [&](const char* k, float& dst) { if (has(s, k)) dst = float(num(s, k)) * 0.01f; };
            cm("strikex", p.strikeX); cm("strikey", p.strikeY); cm("bowx", p.bowX); cm("bowy", p.bowY);
            cm("pickuplx", p.pickLX); cm("pickuply", p.pickLY); cm("pickuprx", p.pickRX); cm("pickupry", p.pickRY);
            if (has(s, "pickup")) p.pickupManual = str(s, "pickup") == "Manual";
        }
        // Width はエンジンの中で声ごとに混ぜる (ユニゾンの定位の前。プラグインと同じ)
        p.width = has(s, "width") ? float(num(s, "width")) : 0.7f;
        if (has(s, "unison")) p.unison = int(num(s, "unison"));
        if (has(s, "unidetune")) p.uniDetune = float(num(s, "unidetune"));
        if (has(s, "unispread")) p.uniSpread = float(num(s, "unispread")) * 0.01f;
        if (has(s, "envamount")) p.envAmount = float(num(s, "envamount"));
        if (has(s, "envattack")) p.envAttack = float(num(s, "envattack"));
        if (has(s, "envdecay")) p.envDecay = float(num(s, "envdecay"));
        if (has(s, "lforate")) p.lfoRate = float(num(s, "lforate"));
        if (has(s, "lfodepth")) p.lfoDepth = float(num(s, "lfodepth"));
        if (has(s, "tensionbend")) p.tensionBend = float(num(s, "tensionbend"));
        if (has(s, "lowbright")) p.lowBright = float(num(s, "lowbright"));
        if (has(s, "releasemute")) p.releaseMute = float(num(s, "releasemute"));
        if (has(s, "air")) p.air = float(num(s, "air"));
        if (has(s, "kettle")) p.kettle = float(num(s, "kettle"));
        if (has(s, "shell")) p.shell = float(num(s, "shell"));
        if (has(s, "shelltune")) p.shellTune = float(num(s, "shelltune"));
        if (has(s, "snare")) p.snare = float(num(s, "snare"));
        // エフェクト (プラグインの fxParams と同じ換算)
        fx::Params fp;
        {
            const char* force = std::getenv("BZ_FX");
            auto on = [&](const char* k) { return (has(s, k) && str(s, k) == "On") || (force && std::string(force).find(k) != std::string::npos); };
            auto v = [&](const char* k, float def) { return has(s, k) ? float(num(s, k)) : def; };
            fp.chorusOn = on("chorus");
            fp.chorusRate = v("chorusrate", fp.chorusRate);
            fp.chorusDepth = v("chorusdepth", fp.chorusDepth * 100) * 0.01f;
            fp.chorusMix = v("chorusmix", fp.chorusMix * 100) * 0.01f;
            fp.chorusAutoGain = !(has(s, "chorusautogain") && str(s, "chorusautogain") == "Off");
            fp.flangerOn = on("flanger");
            fp.flangerRate = v("flangerrate", fp.flangerRate);
            fp.flangerDepth = v("flangerdepth", fp.flangerDepth * 100) * 0.01f;
            fp.flangerManual = v("flangermanual", fp.flangerManual);
            fp.flangerFeedback = v("flangerfeedback", fp.flangerFeedback * 100) * 0.01f;
            fp.flangerMix = v("flangermix", fp.flangerMix * 100) * 0.01f;
            fp.flangerAutoGain = !(has(s, "flangerautogain") && str(s, "flangerautogain") == "Off");
            fp.delayOn = on("delay");
            fp.delaySeconds = v("delaytime", float(fp.delaySeconds * 1000)) * 0.001;
            if (has(s, "delaysync"))
                for (int i = 1; i < fx::kNumDelaySync; ++i)
                    if (str(s, "delaysync") == fx::kDelaySyncNames[i]) fp.delaySeconds = fx::delaySyncBeats(i) * 60.0 / 120.0;
            fp.delayFeedback = v("delayfeedback", fp.delayFeedback * 100) * 0.01f;
            fp.delayTone = v("delaytone", fp.delayTone);
            fp.delayPingPong = has(s, "delaypingpong") && str(s, "delaypingpong") == "On";
            fp.delayMix = v("delaymix", fp.delayMix * 100) * 0.01f;
            fp.reverbOn = on("reverb");
            fp.reverbPreDelay = v("reverbpredelay", fp.reverbPreDelay * 1000) * 0.001f;
            fp.reverbSize = v("reverbsize", fp.reverbSize * 100) * 0.01f;
            fp.reverbDecay = v("reverbdecay", fp.reverbDecay);
            fp.reverbDamping = v("reverbdamping", fp.reverbDamping);
            fp.reverbLowCut = v("reverblowcut", fp.reverbLowCut);
            fp.reverbWidth = v("reverbwidth", fp.reverbWidth * 100) * 0.01f;
            fp.reverbMix = v("reverbmix", fp.reverbMix * 100) * 0.01f;
        }
        fx::Chain chain;
        chain.prepare(SR);
        chain.set(fp);
        const bool useFx = !loud && !chain.idle();

        std::string warn;
        double secs = 0;
        // ドラムヘッドで輪郭を変えているものは、その輪郭で計算した枠で鳴らす (プラグインと同じ)
        const bool drumCustom = p.surface == kDrumSurface && drumShapeCustom && has(s, "outline") && !isStandardOutline(arr(s, "outline"));
        p.drumCustom = drumCustom;
        // 描いた高さが既存の形と同じ (輪郭も標準) なら、既存の形で鳴らす (プラグインと同じ)
        if (p.surface == kCustomSurface && has(s, "custom") && (!has(s, "outline") || isStandardOutline(arr(s, "outline"))))
            if (const int b = body::builtinOfHeights(arr(s, "custom")); b >= 0) p.surface = b;
        if (p.surface == kCustomSurface || drumCustom) {
            CustomBuilder::Heights h = arr(s, "custom");
            CustomBuilder::Outline o = arr(s, "outline");
            builder.request(h, o);
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            while (true) {
                const auto st = builder.status();
                if (!st.busy && st.ready && (drumCustom || st.heights == h) && st.outline == o && st.drum == drumCustom
                    && st.clamped == (p.edge == 1 || drumCustom)) {
                    for (int m = 0; m < 3; ++m) if (!st.bowable[m]) warn += std::string(warn.empty() ? "  may not sustain:" : "") + " " + modes[size_t(m)];
                    secs = st.seconds;
                    if (!isStandardOutline(o))
                        warn += "  bow modes " + std::to_string(st.targets[0]) + "/" + std::to_string(st.targets[1]) + "/" +
                                std::to_string(st.targets[2]);
                    break;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
        }

        // 描いた Bar・Rod (ないファイルは、プラグインと同じ初期値)
        auto waitFor = [](auto& b) { while (!b.settled()) std::this_thread::sleep_for(std::chrono::milliseconds(20)); };
        if (p.surface == kBarSurface && p.barCustom) {
            barBuilder.setWanted(true);
            barBuilder.request(has(s, "barcustom") ? arr<kBarCtrl>(s, "barcustom") : barDefaultCtrl());
            waitFor(barBuilder);
            const auto st = barBuilder.status();
            char buf[64];
            std::snprintf(buf, sizeof buf, "  ratios 1:%.3f:%.3f", st.r2, st.r3);
            warn += buf;
        }
        if (p.surface == kRodSurface && p.rodShape == kNumRodShapes) {
            RodCtrl c = rodcurve::preset(rodcurve::Preset::Fork);
            if (has(s, "rodcustom")) {
                const auto v = arr<2 * kRodCtrl>(s, "rodcustom");
                for (size_t i = 0; i < size_t(kRodCtrl); ++i) { c.kappa[i] = v[i]; c.tau[i] = v[kRodCtrl + i]; }
            }
            rodBuilder.setWanted(true);
            rodBuilder.request(c);
            waitFor(rodBuilder);
            const auto st = rodBuilder.status();
            warn += "  ratios 1";
            for (size_t i = 1; i < st.freqs.size() && i < 6; ++i) {
                char buf[16];
                std::snprintf(buf, sizeof buf, ":%.2f", st.freqs[i] / st.freqs[0]);
                warn += buf;
            }
        }

        const bool mallet = p.exciter == int(Exciter::Mallet);
        std::vector<Note> notes;
        double dur;
        std::function<double(double)> shape = [&](double) { return double(p.shape); };
        if (p.envAmount != 0.f || p.lfoDepth != 0.f) morph = false;
        if (morph) {
            if (mallet) notes = {{0.1, 0, 60, 0.7f}, {0.1, 0, 64, 0.7f}, {0.1, 0, 67, 0.7f}};
            else notes = {{0.1, 6.5, 60, 0.6f}};
            dur = 8.0;
            shape = [](double t) { return t < 1 ? 0.0 : t < 3.5 ? (t - 1) / 2.5 : t < 6 ? 1 - (t - 3.5) / 2.5 : 0.0; };
        } else if (mallet && (p.releaseMute > 0.f || p.tensionBend > 0.f || p.air > 0.f || p.kettle > 0.f || p.shell > 0.f || p.snare > 0.f)) {
            // 太鼓の試し弾き: 強さを変えて叩き、少し押さえて離す (Release mute が効くように)。最後は長く押さえる
            notes = {{0.1, 0.4, 48, 1.0f}, {0.8, 0.4, 48, 0.4f}, {1.5, 0.4, 55, 0.8f}, {2.2, 0.4, 43, 1.0f},
                     {3.0, 0.12, 60, 0.9f}, {3.25, 0.12, 60, 0.5f}, {3.5, 0.12, 60, 0.7f}, {3.9, 2.5, 48, 1.0f}};
            dur = 7.0;
        } else if (mallet) {
            notes = {{0.1, 0, 48, 0.7f}, {1.6, 0, 60, 0.7f}, {3.1, 0, 72, 0.7f}, {4.6, 0, 60, 0.7f}, {4.6, 0, 64, 0.7f}, {4.6, 0, 67, 0.7f}};
            dur = 8.0;
        } else {
            notes = {{0.1, 2.5, 48, 0.6f}, {3.1, 2.5, 60, 0.6f}, {6.1, 2.5, 72, 0.6f}};
            dur = 9.5;
        }
        std::vector<Ramp> ramps;
        if (const char* sc = std::getenv("BZ_SCRIPT")) {
            readScript(sc, notes, dur, ramps);
            morph = true;  // 試し弾き用の RMS の表示はしない
            shape = [&](double) { return double(p.shape); };
        }
        if (loud) {
            if (morph) { const float mid = 0.5f; shape = [mid](double) { return double(mid); }; }
            morph = false;
            notes = {{0.1, 2.0, 48, 0.7f}, {2.6, 2.0, 60, 0.7f}, {5.1, 2.0, 72, 0.7f},
                     {7.6, 2.0, 60, 1.0f}, {7.6, 2.0, 64, 1.0f}, {7.6, 2.0, 67, 1.0f}};
            dur = 10.1;
        }

        // BZ_SR: エンジンだけ別のサンプルレートで動かす (書き出しは 48kHz のまま)。音程が 48000/BZ_SR 倍になる (ユニゾンの試作)
        eng.prepare(std::getenv("BZ_SR") ? std::atof(std::getenv("BZ_SR")) : double(SR));
        sustain0 = eng.sustainWarning().count;
        eng.setParams(p);
        const int n = int(dur * SR);
        std::vector<float> out(size_t(n), 0.f), outR(size_t(n), 0.f);
        struct Ev { double t; bool on; int note; float vel; };
        std::vector<Ev> ev;
        for (const auto& x : notes) {
            ev.push_back({x.t, true, x.note, x.vel});
            if (x.len > 0) ev.push_back({x.t + x.len, false, x.note, 0});
        }
        std::stable_sort(ev.begin(), ev.end(), [](const Ev& l, const Ev& r) { return l.t < r.t; });
        size_t k = 0;
        Engine::Params q = p;
        for (int i = 0; i < n; i += BLOCK) {
            const int m = std::min(BLOCK, n - i);
            q.shape = float(shape(double(i) / SR));
            for (const auto& r : ramps) {
                const double u = std::clamp((double(i) / SR - r.t) / std::max(1e-6, r.len), 0.0, 1.0);
                if (double(i) / SR < r.t && &r != &*std::find_if(ramps.begin(), ramps.end(), [&](const Ramp& x) { return x.name == r.name; }))
                    continue;  // 同じ名前の 2 つ目以降は、始まるまで前の値のまま
                const float v = float(r.a + (r.b - r.a) * u);
                if (r.name == "shape") q.shape = v;
                else if (r.name == "strikex") q.strikeX = v;
                else if (r.name == "strikey") q.strikeY = v;
                else if (r.name == "bowx") q.bowX = v;
                else if (r.name == "bowy") q.bowY = v;
                else if (r.name == "pressure") q.pressure = v;
                else if (r.name == "speed") q.speed = v;
                else if (r.name == "hardness") q.hardness = v;
                else throw std::runtime_error("unknown ramp " + r.name);
            }
            eng.setParams(q);
            while (k < ev.size() && ev[k].t * SR < i + m) {
                if (ev[k].on) eng.noteOn(ev[k].note, ev[k].vel); else eng.noteOff(ev[k].note);
                ++k;
            }
            eng.render(out.data() + i, outR.data() + i, m);
        }
        // 次のプリセットに音を持ち越さない
        for (int nn = 0; nn < 128; ++nn) eng.noteOff(nn);

        int nan = 0;
        float peak = 0;
        double eL = 0, eR = 0, eS = 0;  // 左右の収音点の生のエネルギー、左右を足したもの
        for (size_t i = 0; i < out.size(); ++i) {
            float& x = out[i];
            float r = outR[i];
            if (!std::isfinite(x) || !std::isfinite(r)) { ++nan; x = 0; outR[i] = 0; continue; }
            eL += double(x) * x; eR += double(r) * r; eS += double(x + r) * (x + r);
            x *= gain; r *= gain;
            if (useFx) chain.process(x, r);
            if (!std::isfinite(x) || !std::isfinite(r)) { ++nan; x = r = 0; }
            outR[i] = r;
            peak = std::max(peak, std::max(std::abs(x), std::abs(r)));
        }
        // 右/左の音量 (dB。右は Width で混ぜた後) と、左右を足したときの増え方 (+3dB = 無相関、+6dB = 同じ音、それ未満は打ち消し)
        char lr[96];
        std::snprintf(lr, sizeof lr, "  R/L %+.1f dB  L+R %+.1f dB", 10 * std::log10(eR / eL), 10 * std::log10(eS / (eL + eR)) + 3.0);
        // 音ごとの RMS (打鍵から 0.1〜1.0 秒、弓は 0.5〜2.0 秒)
        std::string rms;
        if (!morph) {
            const double a0 = mallet ? 0.1 : 0.5, a1 = mallet ? 1.0 : 2.0;
            for (size_t j = 0; j < notes.size(); ++j) {
                if (j > 0 && notes[j].t == notes[j - 1].t) continue;
                double e = 0;
                const int b0 = int((notes[j].t + a0) * SR), b1 = int((notes[j].t + a1) * SR);
                for (int i = b0; i < b1; ++i) e += double(out[size_t(i)]) * out[size_t(i)];
                char buf[32];
                std::snprintf(buf, sizeof buf, " %.1f", 10 * std::log10(e / (b1 - b0) + 1e-20));
                rms += buf;
            }
        }
        if (loud) {
            // K 特性 (48 kHz の係数、BS.1770-4)
            auto kw = [](const std::vector<float>& x) {
                std::vector<double> y(x.size());
                double a1 = 0, a2 = 0, b1 = 0, b2 = 0, c1 = 0, c2 = 0, d1 = 0, d2 = 0;
                for (size_t i = 0; i < x.size(); ++i) {
                    const double in = x[i];
                    const double s = 1.53512485958697 * in - 2.69169618940638 * a1 + 1.19839281085285 * a2 + 1.69065929318241 * b1 - 0.73248077421585 * b2;
                    a2 = a1; a1 = in; b2 = b1; b1 = s;
                    const double h = s - 2 * c1 + c2 + 1.99004745483398 * d1 - 0.99007225036621 * d2;
                    c2 = c1; c1 = s; d2 = d1; d1 = h;
                    y[i] = h;
                }
                return y;
            };
            const auto kl = kw(out), kr = kw(outR);
            const int win = SR * 4 / 10, hop = SR / 10;
            auto maxMom = [&](double t0, double t1) {
                double best = -1e9;
                for (int b = int(t0 * SR); b + win <= int(t1 * SR); b += hop) {
                    double e = 0;
                    for (int i = b; i < b + win; ++i) e += kl[size_t(i)] * kl[size_t(i)] + kr[size_t(i)] * kr[size_t(i)];
                    best = std::max(best, -0.691 + 10 * std::log10(e / win + 1e-30));
                }
                return best;
            };
            const double l3 = maxMom(0.1, 2.6), l4 = maxMom(2.6, 5.1), l5 = maxMom(5.1, 7.6);
            const double avg = 10 * std::log10((std::pow(10, l3 / 10) + std::pow(10, l4 / 10) + std::pow(10, l5 / 10)) / 3);
            float cpk = 0;
            for (size_t i = size_t(7.6 * SR); i < out.size(); ++i) cpk = std::max(cpk, std::max(std::abs(out[i]), std::abs(outR[i])));
            std::printf("%-34s LUFS %6.1f  (C3 %6.1f C4 %6.1f C5 %6.1f)  chord peak %6.1f dBFS  volume %+.1f%s\n", name.c_str(), avg, l3, l4, l5,
                        20 * std::log10(std::max(cpk, 1e-9f)), num(s, "volume"), nan ? "  NaN!" : "");
            if (nan) ++bad;
            continue;
        }
        const auto sw = eng.sustainWarning();
        const std::string sus = sw.count > sustain0 ? "  not sustained x" + std::to_string(sw.count - sustain0) + " (last note " + std::to_string(sw.note) + ")" : "";
        sustain0 = sw.count;
        std::printf("%-34s peak %6.1f dBFS  RMS%s%s%s%s%s%s\n", name.c_str(), 20 * std::log10(std::max(peak, 1e-9f)), rms.c_str(), lr,
                    nan ? "  NaN!" : "", warn.c_str(), sus.c_str(), useFx ? "  fx" : "");
        if (secs > 0) std::printf("%34s (shape %.1f s)\n", "", secs);
        if (nan || peak > 1.f) ++bad;
        writeWav((fs::path(outDir) / (name + ".wav")).string(), out, outR, SR);
    }
    return bad ? 1 : 0;
}
