#include "PluginProcessor.h"
#include "ParamSet.h"
#include "BodyParams.h"
#include "Lang.h"
#include "CustomShape.h"
#include "BarBuilder.h"
#include "RodBuilder.h"
#include "TablesData.h"
#include "TablesClampedData.h"
#include "TablesRodData.h"
#include "FactoryPresets.h"
#include "GongData.h"
#include "RebarData.h"
#include "SpringData.h"
#include "ShapesData.h"
#include "PluginEditor.h"

#include <filesystem>
#include <optional>

namespace {
const char* kAxisResources[] = {"dome_bin", "saddle_bin", "gutter_bin", "free_bin"};
}

BZ16Processor::BZ16Processor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "BZ16", createLayout())
{
    miniKeyboardShown = defaultMiniKeyboardShown();
    {
        const char* ids[] = {"arp", "arpmode", "arpoct", "arprate", "arplen", "arpswing", "arplatch"};
        for (size_t i = 0; i < std::size(ids); ++i) arpRaw[i] = apvts.getRawParameterValue(ids[i]);
        for (int lane = 0; lane < bz16::arpid::kLanes; ++lane)
            for (int k = 0; k < bz16::arpid::kSteps; ++k) arpStepRaw[lane][k] = apvts.getRawParameterValue(bz16::arpid::step(lane, k));
    }
    // 埋め込んだ形状テーブルを読む
    int size = 0;
    const char* json = TablesData::getNamedResource("tables_json", size);
    tablesJson.assign(json, size_t(size));
    table.parseHeader(tablesJson);
    for (int s = 0; s < 4; ++s) {
        const char* bin = TablesData::getNamedResource(kAxisResources[s], size);
        table.addAxis(bz16::surfaceKey(s), bin, size_t(size));
    }
    // 縁を固定した板の表 (ファイル名は同じで、名前空間が別)
    const char* jsonC = TablesClampedData::getNamedResource("tables_json", size);
    tablesJsonC.assign(jsonC, size_t(size));
    tableC.parseHeader(tablesJsonC);
    for (int s = 0; s < 4; ++s) {
        const char* bin = TablesClampedData::getNamedResource(kAxisResources[s], size);
        tableC.addAxis(bz16::surfaceKey(s), bin, size_t(size));
    }
    {  // ドラムヘッド (張力の軸)
        const char* bin = TablesClampedData::getNamedResource("drum_bin", size);
        tableC.addAxis(bz16::surfaceKey(4), bin, size_t(size));
    }
    engine.init(table, &tableC);
    {
        const char* bin = GongData::getNamedResource("disc_bin", size);
        engine.setGongTable(bin, size_t(size));
    }
    {  // 鉄筋の束
        int size2 = 0;
        const char* bundle = RebarData::getNamedResource("bundle_bin", size);
        const char* rest = RebarData::getNamedResource("rest_bin", size2);
        engine.setRebarTables(bundle, size_t(size), rest, size_t(size2));
    }
    {  // コイルばね
        const char* bin = SpringData::getNamedResource("coils_bin", size);
        engine.setSpringTable(bin, size_t(size));
    }
    {  // ドラムヘッドのまわりの空気 (標準の輪郭。描いた輪郭は計算したときに求める)
        const char* bin = TablesClampedData::getNamedResource("drum_air_bin", size);
        engine.setDrumAir(reinterpret_cast<const float*>(bin), size_t(size) / sizeof(float));
    }
    {  // 棒 (Bar・Rod)。形は固定で、表は軸ごと (bar・straight・fork・triangle・helix・wire)
        const char* jsonR = TablesRodData::getNamedResource("tables_json", size);
        tablesJsonR.assign(jsonR, size_t(size));
        tableR.parseHeader(tablesJsonR);
        for (int s = 0; s <= bz16::kNumRodShapes; ++s) {
            const char* bin = TablesRodData::getNamedResource((std::string(bz16::rodKey(s)) + "_bin").c_str(), size);
            tableR.addAxis(bz16::rodKey(s), bin, size_t(size));
        }
        engine.setRodTable(tableR);
        barBuilder = std::make_unique<bz16::BarBuilder>(engine, tablesJsonR);
        barBuilder->request(bz16::barDefaultCtrl());  // 計算は Bar shape: Custom を使うまで待つ
        messageTimer = std::make_unique<MessageTimer>(*this);
        messageTimer->startTimer(200);
        rodBuilder = std::make_unique<bz16::RodBuilder>(engine, tablesJsonR);
        rodBuilder->request(bz16::rodcurve::preset(bz16::rodcurve::Preset::Fork));  // 計算は Rod shape: Custom を使うまで待つ
    }

    int flatSize = 0, meshSize = 0;
    const char* flat = TablesData::getNamedResource("dome_bin", flatSize);
    const char* mesh = TablesData::getNamedResource("mesh_bin", meshSize);
    builder = std::make_unique<bz16::CustomBuilder>(engine, tablesJson, flat, size_t(flatSize), mesh, size_t(meshSize));
    const char* flatC = TablesClampedData::getNamedResource("dome_bin", flatSize);
    builder->setClampedData(tablesJsonC, flatC, size_t(flatSize));
    // 計算済みの形: 工場プリセットの分は埋め込み、描いた形は PC に保存する
    for (int i = 0; i < ShapesData::namedResourceListSize; ++i) {
        const char* bin = ShapesData::getNamedResource(ShapesData::namedResourceList[i], size);
        builder->addShape(bin, size_t(size));
    }
    if (const auto dir = shapeCacheFolder(); dir != juce::File()) builder->setCacheFolder(std::filesystem::path(dir.getFullPathName().toWideCharPointer()));

    // 工場出荷のプリセット: ファイル名 "NN Category - Name.bz16" の順に並べ、名前は "Category - Name"
    for (int i = 0; i < FactoryPresets::namedResourceListSize; ++i) {
        const char* data = FactoryPresets::getNamedResource(FactoryPresets::namedResourceList[i], size);
        const juce::String file = FactoryPresets::originalFilenames[i];
        factory.add({file.upToLastOccurrenceOf(".", false, false), juce::String::fromUTF8(data, size)});
    }
    // 画面の鍵盤への最初の知らせで、JUCE がメモリを確保する。音を作るスレッドで起きないよう、ここで済ませておく
    struct : juce::MidiKeyboardState::Listener {
        void handleNoteOn(juce::MidiKeyboardState*, int, int, float) override {}
        void handleNoteOff(juce::MidiKeyboardState*, int, int, float) override {}
    } listener;
    keyboardState.addListener(&listener);
    keyboardState.processNextMidiEvent(juce::MidiMessage::noteOn(1, 60, juce::uint8(1)));
    keyboardState.processNextMidiEvent(juce::MidiMessage::noteOff(1, 60));
    keyboardState.removeListener(&listener);
    for (auto* m : {&shortMidi, &partMidi}) m->ensureSize(8192);

    std::sort(factory.begin(), factory.end(), [](const FactoryPreset& a, const FactoryPreset& b) { return a.name < b.name; });
    for (auto& f : factory) f.name = f.name.fromFirstOccurrenceOf(" ", false, false);
}

void BZ16Processor::setCurrentProgram(int i)
{
    if (i == currentProgram.load() || !juce::isPositiveAndBelow(i, factory.size())) return;
    // ホストによっては音を作るスレッドから呼ぶので、読み込みは画面のスレッドで行う
    if (juce::MessageManager::getInstance()->isThisTheMessageThread()) loadFactoryPreset(i);
    else {
        currentProgram = i;
        pendingProgram = i;
    }
}

juce::String BZ16Processor::loadFactoryPreset(int i)
{
    if (!juce::isPositiveAndBelow(i, factory.size())) return Lang::tr("そのプリセットはありません", "No such preset");
    currentProgram = i;
    const auto err = loadPresetText(factory[i].json, factory[i].name);
    if (err.isEmpty()) presetShown = i;
    return err;
}

BZ16Processor::~BZ16Processor()
{
    messageTimer.reset();
    builder.reset();  // 計算中なら途中でやめさせて待つ (Engine より先に止める)
    barBuilder.reset();
    rodBuilder.reset();
}

bz16::CustomStatus BZ16Processor::customStatus() const { return builder->status(); }

bz16::BarStatus BZ16Processor::barStatus() const { return barBuilder ? barBuilder->status() : bz16::BarStatus {}; }

void BZ16Processor::MessageTimer::timerCallback()
{
    if (const int i = p.pendingProgram.exchange(-1); i >= 0) p.loadFactoryPreset(i);
    bz16::BarCtrl c;
    if (!p.barBuilder || !p.barBuilder->takeTuned(c)) return;
    p.setBarCtrl(c);  // 渡し済みの削りなので計算し直さない (BarBuilder が読み飛ばす)
}

bz16::BarCtrl BZ16Processor::getBarCtrl() const
{
    const auto tok = juce::StringArray::fromTokens(apvts.state.getProperty("barcustom").toString(), " ", "");
    if (tok.size() != bz16::kBarCtrl) return bz16::barDefaultCtrl();
    bz16::BarCtrl c {};
    for (int i = 0; i < bz16::kBarCtrl; ++i) c[size_t(i)] = juce::jlimit(bz16::kBarMinThick, 1.0, tok[i].getDoubleValue());
    return c;
}

void BZ16Processor::setBarCtrl(const bz16::BarCtrl& c)
{
    juce::StringArray tok;
    for (double x : c) tok.add(juce::String(juce::jlimit(bz16::kBarMinThick, 1.0, x), 4));
    apvts.state.setProperty("barcustom", tok.joinIntoString(" "), nullptr);
    requestBar();
}

void BZ16Processor::requestBar()
{
    if (!barBuilder) return;
    // 保存した (丸めた) 値で計算する。音を作るスレッドが動いていなくても、Custom なら計算する
    if (apvts.getRawParameterValue("barprofile")->load() > 0.5f) barBuilder->setWanted(true);
    barBuilder->request(getBarCtrl());
}

bz16::RodStatus BZ16Processor::rodStatus() const { return rodBuilder ? rodBuilder->status() : bz16::RodStatus {}; }

bz16::RodCtrl BZ16Processor::getRodCtrl() const
{
    const auto tok = juce::StringArray::fromTokens(apvts.state.getProperty("rodcustom").toString(), " ", "");
    if (tok.size() != 2 * bz16::kRodCtrl) return bz16::rodcurve::preset(bz16::rodcurve::Preset::Fork);
    bz16::RodCtrl c;
    for (int i = 0; i < bz16::kRodCtrl; ++i) {
        c.kappa[size_t(i)] = juce::jlimit(-bz16::kRodKappaMax, bz16::kRodKappaMax, tok[i].getDoubleValue());
        c.tau[size_t(i)] = juce::jlimit(-bz16::kRodTauMax, bz16::kRodTauMax, tok[bz16::kRodCtrl + i].getDoubleValue());
    }
    return c;
}

void BZ16Processor::setRodCtrl(const bz16::RodCtrl& c)
{
    juce::StringArray tok;
    for (double x : c.kappa) tok.add(juce::String(juce::jlimit(-bz16::kRodKappaMax, bz16::kRodKappaMax, x), 2));
    for (double x : c.tau) tok.add(juce::String(juce::jlimit(-bz16::kRodTauMax, bz16::kRodTauMax, x), 2));
    apvts.state.setProperty("rodcustom", tok.joinIntoString(" "), nullptr);
    requestRod();
}

void BZ16Processor::requestRod()
{
    if (!rodBuilder) return;
    // 保存した (丸めた) 値で計算する。音を作るスレッドが動いていなくても、Custom なら計算する
    if (int(apvts.getRawParameterValue("rodshape")->load()) == bz16::kNumRodShapes) rodBuilder->setWanted(true);
    rodBuilder->request(getRodCtrl());
}

void BZ16Processor::requestBarTune(double r2, double r3)
{
    if (!barBuilder) return;
    barBuilder->setWanted(true);
    barBuilder->requestTune(r2, r3);
}

BZ16Processor::Heights BZ16Processor::getCustomHeights() const
{
    Heights h {};
    const auto tok = juce::StringArray::fromTokens(apvts.state.getProperty("custom").toString(), " ", "");
    if (tok.size() == 16)
        for (int i = 0; i < 16; ++i) h[size_t(i)] = juce::jlimit(-1.0, 1.0, tok[i].getDoubleValue());
    return h;
}

BZ16Processor::Outline BZ16Processor::getCustomOutline() const
{
    const auto tok = juce::StringArray::fromTokens(apvts.state.getProperty("outline").toString(), " ", "");
    if (tok.size() != 16) return bz16::standardOutline();
    Outline o {};
    for (int i = 0; i < 16; ++i) o[size_t(i)] = tok[i].getDoubleValue();
    return bz16::isValidOutline(o) ? o : bz16::standardOutline();  // 計算できない輪郭 (古い・手で書いた状態など) は今の輪郭
}

void BZ16Processor::setCustomHeights(const Heights& h) { setCustomShape(h, getCustomOutline()); }

void BZ16Processor::setCustomShape(const Heights& h, const Outline& oIn)
{
    // 計算できない輪郭 (自己交差・細すぎる。プリセットのファイルなど) は今の輪郭にする
    const Outline o = bz16::isValidOutline(oIn) ? oIn : bz16::standardOutline();
    juce::StringArray tok;
    for (double x : h) tok.add(juce::String(x, 4));
    apvts.state.setProperty("custom", tok.joinIntoString(" "), nullptr);
    if (bz16::isStandardOutline(o)) {
        apvts.state.removeProperty("outline", nullptr);
    } else {
        juce::StringArray to;
        for (double x : o) to.add(juce::String(x, 5));
        apvts.state.setProperty("outline", to.joinIntoString(" "), nullptr);
    }
    // 保存した (丸めた) 値で計算する。画面の値と一致させるため
    updateCustomFlags();
    builder->setClamped(apvts.getRawParameterValue("edge")->load() > 0.5f);
    builder->setDrum(drumOutlineCustom());
    builder->request(getCustomHeights(), getCustomOutline());
}

void BZ16Processor::updateCustomFlags()
{
    const bool oc = !bz16::isStandardOutline(getCustomOutline());
    outlineCustom.store(oc);
    plateBuiltin.store(oc ? -1 : bz16::body::builtinOfHeights(getCustomHeights()));
}

int BZ16Processor::surfaceIndex() const
{
    return bz16::body::surfaceOf(int(apvts.getRawParameterValue("body")->load()), int(apvts.getRawParameterValue("plateshape")->load()));
}

bool BZ16Processor::drumOutlineCustom() const
{
    return int(apvts.getRawParameterValue("body")->load()) == bz16::body::Drum && apvts.getRawParameterValue("drumshape")->load() > 0.5f;
}

juce::AudioProcessorValueTreeState::ParameterLayout BZ16Processor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    // 表示の書き方 (つまみの数値と DAW で共通)。入力は数字だけでも受け付ける
    auto parse = [](const String& t) { return t.retainCharacters("0123456789.-").getFloatValue(); };
    auto plain = AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) { return String(v, 2); })
                                                .withValueFromStringFunction(parse);
    auto times = AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) {
                                                    return String(CharPointer_UTF8("×")) + String(v, 2); })
                                                .withValueFromStringFunction(parse);
    auto db = AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) {
                                                 return (v > 0.f ? "+" : "") + String(v, 1) + " dB"; })
                                             .withValueFromStringFunction(parse);
    // 何を鳴らすか (Body) と、その形 (Body ごとに 1 つ。Plate shape・Drum shape・Bar shape・Rod shape)。
    // 以前の Surface (1 つの選択肢) は 2026-12-14 にこの形に分けた。音源へは Surface の番号にして渡す (BodyParams.h)
    l.add(std::make_unique<AudioParameterChoice>(ParameterID {"body", 1}, "Body", StringArray {"Plate", "Drum", "Bar", "Rod", "Gong", "Comb", "Rebar", "Spring"}, 0));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID {"plateshape", 1}, "Plate shape",
                                                 StringArray {"Dome", "Saddle", "Gutter", "Free", "Custom"}, 0));
    // Drum の輪郭。Standard: 角の丸い正方形、Custom: Shape ページで描いた輪郭
    l.add(std::make_unique<AudioParameterChoice>(ParameterID {"drumshape", 1}, "Drum shape", StringArray {"Standard", "Custom"}, 0));
    // 板の縁 (発音時に決まる)。Free: 全周自由端 (以前の板)、Clamped: 全周固定
    l.add(std::make_unique<AudioParameterChoice>(ParameterID {"edge", 1}, "Edge", StringArray {"Free", "Clamped"}, 0));
    // Body が Rod のときの棒の形 (発音時に決まる。形は固定)
    l.add(std::make_unique<AudioParameterChoice>(ParameterID {"rodshape", 1}, "Rod shape",
                                                 StringArray {"Straight", "Fork", "Triangle", "Helix", "Wire", "Custom"}, 0));
    // Body が Bar のときの裏の削り (ID は以前の名前のまま)。Standard: 既存の Bar、Custom: Shape ページで描いた削り (Morph 0 は削らない棒、1 で描いた形)
    l.add(std::make_unique<AudioParameterChoice>(ParameterID {"barprofile", 1}, "Bar shape", StringArray {"Standard", "Custom"}, 0));
    // 弓・フィードバック (exciter・bowmode・pressure・speed・bowx・bowy) は 2026-12-24 に外した。以前の曲・プリセットのこれらの値は読み飛ばし、マレットで鳴る
    l.add(std::make_unique<AudioParameterFloat>(ParameterID {"shape", 1}, "Morph", NormalisableRange<float>(0.f, 1.f), 0.f, plain));
    {
        StringArray ms;
        for (const auto& m : bz16::kMallets) ms.add(m.name);
        l.add(std::make_unique<AudioParameterChoice>(ParameterID {"mallet", 1}, "Mallet", ms, 0));
    }
    l.add(std::make_unique<AudioParameterFloat>(ParameterID {"hardness", 1}, "Mallet hardness",
                                                NormalisableRange<float>(0.f, 1.f), 0.5f, plain));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID {"decay", 1}, "Decay",
                                                NormalisableRange<float>(0.25f, 4.f, 0.f, 0.5f), 1.f, times));
    {
        StringArray mats;
        for (const auto& m : bz16::kMaterials) mats.add(m.name);
        l.add(std::make_unique<AudioParameterChoice>(ParameterID {"material", 1}, "Material", mats, 0));
    }
    // 0 = 左右同じ (モノラル)、1 = 左右の収音点をそのまま
    l.add(std::make_unique<AudioParameterFloat>(ParameterID {"width", 1}, "Width", NormalisableRange<float>(0.f, 1.f), 0.7f, plain));
    // 変形量の自動化 (ボイスごと、打鍵で始まる)。既定は効かない値
    l.add(std::make_unique<AudioParameterFloat>(ParameterID {"envamount", 1}, "Morph env amount", NormalisableRange<float>(-1.f, 1.f), 0.f, plain));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID {"envattack", 1}, "Morph env attack",
                                                NormalisableRange<float>(0.f, 2.f, 0.f, 0.4f), 0.f));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID {"envdecay", 1}, "Morph env decay",
                                                NormalisableRange<float>(0.05f, bz16::Engine::kEnvHold, 0.f, 0.35f), 1.f));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID {"lforate", 1}, "Morph LFO rate",
                                                NormalisableRange<float>(0.05f, 10.f, 0.f, 0.3f), 1.f));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID {"lfodepth", 1}, "Morph LFO depth", NormalisableRange<float>(0.f, 0.5f), 0.f, plain));
    // ドラムヘッドのマレット: 叩いた直後に張力で上がる音程 (半音、強さ 1)。0 で効かない
    l.add(std::make_unique<AudioParameterFloat>(ParameterID {"tensionbend", 1}, "Tension bend", NormalisableRange<float>(0.f, 7.f, 0.f, 0.5f), 0.f,
                                                AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) {
                                                    return v <= 0.f ? String("Off") : "+" + String(v, 2) + " st"; })));
    // ドラムヘッドのまわりの空気 (1 で太鼓の膜の重さ)。0 で効かない
    l.add(std::make_unique<AudioParameterFloat>(ParameterID {"air", 1}, "Air", NormalisableRange<float>(0.f, 1.f), 0.f,
                                                AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) {
                                                    return v <= 0.f ? String("Off") : String(v, 2); })));
    // ドラムヘッドの閉じた胴の中の空気 (1 で深さ 10cm の胴)。0 で効かない
    l.add(std::make_unique<AudioParameterFloat>(ParameterID {"kettle", 1}, "Kettle", NormalisableRange<float>(0.f, 1.f), 0.f,
                                                AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) {
                                                    return v <= 0.f ? String("Off") : String(v, 2); })));
    // ドラムヘッドの胴そのものの鳴り (共鳴体 3 つ) と、その高さ (半音)
    l.add(std::make_unique<AudioParameterFloat>(ParameterID {"shell", 1}, "Shell", NormalisableRange<float>(0.f, 1.f), 0.f,
                                                AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) {
                                                    return v <= 0.f ? String("Off") : String(v, 2); })));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID {"shelltune", 1}, "Shell tune", NormalisableRange<float>(-12.f, 12.f), 0.f,
                                                AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) {
                                                    return (v > 0.f ? "+" : "") + String(v, 1) + " st"; })));
    // ドラムヘッドの響き線 (線の重さ、打鍵で決まる)。0 で効かない
    l.add(std::make_unique<AudioParameterFloat>(ParameterID {"snare", 1}, "Snare", NormalisableRange<float>(0.f, 1.f), 0.f,
                                                AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) {
                                                    return v <= 0.f ? String("Off") : String(v, 2); })));
    // 離鍵で響きを止める量 (全曲面・全励振)。0 で鳴り続ける
    l.add(std::make_unique<AudioParameterFloat>(ParameterID {"releasemute", 1}, "Release mute", NormalisableRange<float>(0.f, 1.f), 0.f,
                                                AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) {
                                                    return v <= 0.f ? String("Off") : String(bz16::Engine::releaseT60(v), 2) + " s"; })));
    // 打点・収音点の位置 (cm、今の輪郭の上の座標。ほかの輪郭では輪郭に合わせて写す)
    {
        auto pos = [&](const char* id, const char* name, double def) {
            l.add(std::make_unique<AudioParameterFloat>(ParameterID {id, 1}, name, NormalisableRange<float>(-15.f, 15.f, 0.f), float(def * 100)));
        };
        using P = bz16::Positions;
        pos("strikex", "Strike X", P::strikeX);
        pos("strikey", "Strike Y", P::strikeY);
        l.add(std::make_unique<AudioParameterChoice>(ParameterID {"pickup", 1}, "Pickup", StringArray {"Auto", "Manual"}, 0));
        pos("pickuplx", "Pickup L X", P::pickupX);
        pos("pickuply", "Pickup L Y", P::pickupY);
        pos("pickuprx", "Pickup R X", P::pickupRX);
        pos("pickupry", "Pickup R Y", P::pickupRY);
    }
    // 既定は最初の工場プリセット (Flat Plate) と同じ値。起動直後はその名前が出るため (proctest の testStartsAsFirstPreset)
    l.add(std::make_unique<AudioParameterFloat>(ParameterID {"volume", 1}, "Volume",
                                                NormalisableRange<float>(-36.f, 12.f), 5.f, db));

    // エフェクト (Effects ページ、AD-6 と同じ形に Flanger を加えた)。fxenable は全体のスイッチで、プリセットには保存しない
    {
        const bz16::fx::Params d;
        auto unit = [&](const char* u, int decimals) {
            return AudioParameterFloatAttributes().withStringFromValueFunction([u, decimals](float v, int) { return String(v, decimals) + " " + u; })
                                                  .withValueFromStringFunction(parse);
        };
        auto sw = [&](const char* id, const char* name, bool def) {
            l.add(std::make_unique<AudioParameterChoice>(ParameterID {id, 1}, name, StringArray {"Off", "On"}, def ? 1 : 0));
        };
        auto fl = [&](const char* id, const char* name, NormalisableRange<float> r, float def, AudioParameterFloatAttributes a) {
            l.add(std::make_unique<AudioParameterFloat>(ParameterID {id, 1}, name, r, def, a));
        };
        sw("fxenable", "FX", true);
        sw("chorus", "Chorus", false);
        fl("chorusrate", "Chorus rate", {0.05f, 5.f, 0.f, 0.5f}, d.chorusRate, unit("Hz", 2));
        fl("chorusdepth", "Chorus depth", {0.f, 100.f}, d.chorusDepth * 100, unit("%", 0));
        fl("chorusmix", "Chorus mix", {0.f, 100.f}, d.chorusMix * 100, unit("%", 0));
        sw("chorusautogain", "Chorus auto gain", d.chorusAutoGain);
        sw("flanger", "Flanger", false);
        fl("flangerrate", "Flanger rate", {0.02f, 5.f, 0.f, 0.4f}, d.flangerRate, unit("Hz", 2));
        fl("flangerdepth", "Flanger depth", {0.f, 100.f}, d.flangerDepth * 100, unit("%", 0));
        fl("flangermanual", "Flanger manual", {0.5f, 10.f, 0.f, 0.5f}, d.flangerManual, unit("ms", 2));
        fl("flangerfeedback", "Flanger feedback", {-95.f, 95.f}, d.flangerFeedback * 100, unit("%", 0));
        fl("flangermix", "Flanger mix", {0.f, 100.f}, d.flangerMix * 100, unit("%", 0));
        sw("flangerautogain", "Flanger auto gain", d.flangerAutoGain);
        sw("delay", "Delay", false);
        fl("delaytime", "Delay time", {1.f, 2000.f, 0.f, 0.4f}, float(d.delaySeconds * 1000), unit("ms", 0));
        {
            StringArray names;
            for (const char* n : bz16::fx::kDelaySyncNames) names.add(n);
            l.add(std::make_unique<AudioParameterChoice>(ParameterID {"delaysync", 1}, "Delay sync", names, 0));
        }
        fl("delayfeedback", "Delay feedback", {0.f, 95.f}, d.delayFeedback * 100, unit("%", 0));
        fl("delaytone", "Delay tone", {500.f, 20000.f, 0.f, 0.3f}, d.delayTone, unit("Hz", 0));
        sw("delaypingpong", "Delay ping-pong", false);
        fl("delaymix", "Delay mix", {0.f, 100.f}, d.delayMix * 100, unit("%", 0));
        sw("reverb", "Reverb", false);
        fl("reverbpredelay", "Reverb pre-delay", {0.f, 200.f}, d.reverbPreDelay * 1000, unit("ms", 0));
        fl("reverbsize", "Reverb size", {0.f, 100.f}, d.reverbSize * 100, unit("%", 0));
        fl("reverbdecay", "Reverb decay", {0.2f, 20.f, 0.f, 0.4f}, d.reverbDecay, unit("s", 2));
        fl("reverbdamping", "Reverb damping", {1000.f, 20000.f, 0.f, 0.3f}, d.reverbDamping, unit("Hz", 0));
        fl("reverblowcut", "Reverb low cut", {20.f, 1000.f, 0.f, 0.4f}, d.reverbLowCut, unit("Hz", 0));
        fl("reverbwidth", "Reverb width", {0.f, 100.f}, d.reverbWidth * 100, unit("%", 0));
        fl("reverbmix", "Reverb mix", {0.f, 100.f}, d.reverbMix * 100, unit("%", 0));
        // ユニゾン (共通の帯の右、AD-6 と同じ範囲)。後から足したので DAW のパラメーターの並びの最後に置く
        l.add(std::make_unique<AudioParameterInt>(ParameterID {"unison", 1}, "Unison", 1, bz16::Engine::kMaxUnison, 1));
        fl("unidetune", "Unison detune", {0.f, 50.f}, 10.f, unit("ct", 1));
        fl("unispread", "Unison spread", {0.f, 100.f}, 50.f, unit("%", 0));
        l.add(std::make_unique<AudioParameterInt>(ParameterID {"bendrange", 1}, "Bend range", 0, 24, 2,
                                                  AudioParameterIntAttributes().withStringFromValueFunction([](int v, int) {
                                                      return v <= 0 ? String("Off") : String::fromUTF8("±") + String(v) + " st"; })
                                                                               .withValueFromStringFunction([](const String& t) {
                                                      return t.retainCharacters("0123456789").getIntValue(); })));
        l.add(std::make_unique<AudioParameterFloat>(ParameterID {"lowbright", 1}, "Low bright", NormalisableRange<float>(0.f, 1.f), 0.f,
                                                    AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) {
                                                        return v <= 0.f ? String("Off") : String(v, 2); })));
        // Body が Comb (オルゴール) のときの箱と、ピンの音
        {
            StringArray boxes;
            for (int i = 0; i < bz16::kNumCombBoxes; ++i) boxes.add(bz16::kCombBoxes[i].name);
            l.add(std::make_unique<AudioParameterChoice>(ParameterID {"combshape", 1}, "Comb shape", boxes, 2));
        }
        l.add(std::make_unique<AudioParameterFloat>(ParameterID {"pin", 1}, "Pin noise", NormalisableRange<float>(0.f, 1.f), 0.f,
                                                    AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) {
                                                        return v <= 0.f ? String("Off") : String(v, 2); })));
        // Body が Rebar (鉄筋の束) のときの本数
        {
            StringArray rods;
            for (const auto& s : bz16::kRebarShapes) rods.add(s.name);
            l.add(std::make_unique<AudioParameterChoice>(ParameterID {"rebarshape", 1}, "Rebar shape", rods, 2));
        }
        // 歪み (エフェクトの最初)
        sw("drive", "Drive", false);
        fl("driveamount", "Drive amount", {0.f, 48.f}, d.driveAmount, db);
        fl("drivetone", "Drive tone", {500.f, 20000.f, 0.f, 0.3f}, d.driveTone, unit("Hz", 0));
        fl("drivelevel", "Drive level", {-24.f, 12.f}, d.driveLevel, db);
        fl("drivemix", "Drive mix", {0.f, 100.f}, d.driveMix * 100, unit("%", 0));
        // Body が Spring (コイルばね) のときの大きさと、棒でこする長さ
        {
            StringArray springs;
            for (const auto& s : bz16::kSpringShapes) springs.add(s.name);
            l.add(std::make_unique<AudioParameterChoice>(ParameterID {"springshape", 1}, "Spring shape", springs, 1));
        }
        l.add(std::make_unique<AudioParameterFloat>(ParameterID {"scrape", 1}, "Scrape", NormalisableRange<float>(0.f, 1.f), 0.f,
                                                    AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) {
                                                        return v <= 0.f ? String("Off") : String(bz16::SpringSection::scrapeSeconds(v), 2) + " s"; })
                                                                               .withValueFromStringFunction([](const String& t) {
                                                        const float s = t.getFloatValue();
                                                        return s <= 0.f ? 0.f : jlimit(0.01f, 1.f, std::log(s / 0.12f) / std::log(25.f)); })));
        // アルペジエーター (Arp ページ、AD-6・DF-8 と同じ形)
        namespace ai = bz16::arpid;
        sw("arp", "Arp", false);
        l.add(std::make_unique<AudioParameterChoice>(ParameterID {"arpmode", 1}, "Arp mode", ai::modeNames(), 0));
        l.add(std::make_unique<AudioParameterChoice>(ParameterID {"arpoct", 1}, "Arp range", StringArray {"1 Oct", "2 Oct", "3 Oct", "4 Oct"}, 0));
        l.add(std::make_unique<AudioParameterChoice>(ParameterID {"arprate", 1}, "Arp rate", ai::rateNames(), 3));
        l.add(std::make_unique<AudioParameterInt>(ParameterID {"arplen", 1}, "Arp length", 1, ai::kSteps, 16));
        fl("arpswing", "Arp swing", {0.f, 100.f, 1.f}, 0.f, unit("%", 0));
        sw("arplatch", "Arp latch", false);
        l.add(std::make_unique<AudioParameterInt>(ParameterID {"arpbpm", 1}, "Tempo", 40, 240, 120));  // DAW のテンポが分からないとき (Standalone など)
        for (int k = 0; k < ai::kSteps; ++k) {
            const String name = "Arp step " + String(k + 1);
            fl(ai::step(ai::velocity, k).toRawUTF8(), (name + " velocity").toRawUTF8(), {0.f, 100.f, 1.f}, 100.f, unit("%", 0));
            fl(ai::step(ai::gate, k).toRawUTF8(), (name + " gate").toRawUTF8(), {1.f, 100.f, 1.f}, 50.f,
               AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) { return bz16::arpid::gateText(v); })
                                              .withValueFromStringFunction([](const String& t) { return bz16::arpid::gateFromText(t); }));
            l.add(std::make_unique<AudioParameterInt>(ParameterID {ai::step(ai::octave, k), 1}, name + " octave", -2, 2, 0));
            sw(ai::step(ai::play, k).toRawUTF8(), name.toRawUTF8(), true);
        }
    }
    return l;
}

void BZ16Processor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    engine.prepare(sampleRate);
    scopeTap.sampleRate.store(sampleRate);
    mono.assign(size_t(samplesPerBlock), 0.f);
    right.assign(size_t(samplesPerBlock), 0.f);
    volume.reset(sampleRate, 0.02);
    volume.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(apvts.getRawParameterValue("volume")->load()));
    arp.prepare(sampleRate);
    arpWasOn = false;
    arpStepShown = -1;
    polyTouch.fill(0.f);
    fxChain.prepare(sampleRate);
    fxChain.set(fxParams());
}

bz16::fx::Params BZ16Processor::fxParams() const
{
    auto v = [&](const char* id) { return apvts.getRawParameterValue(id)->load(); };
    auto on = [&](const char* id) { return v(id) > 0.5f; };
    bz16::fx::Params p;
    p.enabled = on("fxenable");
    p.driveOn = on("drive");
    p.driveAmount = v("driveamount");
    p.driveTone = v("drivetone");
    p.driveLevel = v("drivelevel");
    p.driveMix = v("drivemix") * 0.01f;
    p.chorusOn = on("chorus");
    p.chorusRate = v("chorusrate");
    p.chorusDepth = v("chorusdepth") * 0.01f;
    p.chorusMix = v("chorusmix") * 0.01f;
    p.chorusAutoGain = on("chorusautogain");
    p.flangerOn = on("flanger");
    p.flangerRate = v("flangerrate");
    p.flangerDepth = v("flangerdepth") * 0.01f;
    p.flangerManual = v("flangermanual");
    p.flangerFeedback = v("flangerfeedback") * 0.01f;
    p.flangerMix = v("flangermix") * 0.01f;
    p.flangerAutoGain = on("flangerautogain");
    p.delayOn = on("delay");
    const int sync = int(std::lround(v("delaysync")));
    p.delaySeconds = sync > 0 ? bz16::fx::delaySyncBeats(sync) * 60.0 / tempo() : v("delaytime") * 0.001;
    p.delayFeedback = v("delayfeedback") * 0.01f;
    p.delayTone = v("delaytone");
    p.delayPingPong = on("delaypingpong");
    p.delayMix = v("delaymix") * 0.01f;
    p.reverbOn = on("reverb");
    p.reverbPreDelay = v("reverbpredelay") * 0.001f;
    p.reverbSize = v("reverbsize") * 0.01f;
    p.reverbDecay = v("reverbdecay");
    p.reverbDamping = v("reverbdamping");
    p.reverbLowCut = v("reverblowcut");
    p.reverbWidth = v("reverbwidth") * 0.01f;
    p.reverbMix = v("reverbmix") * 0.01f;
    return p;
}

double BZ16Processor::getTailLengthSeconds() const { return juce::jmin(40.0, (surfaceIndex() == bz16::kGongSurface || surfaceIndex() == bz16::kCombSurface || surfaceIndex() == bz16::kRebarSurface || surfaceIndex() == bz16::kSpringSurface ? 30.0 : 10.0) + bz16::fx::tailSeconds(fxParams())); }

bool BZ16Processor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
}

// オフラインの書き出しは実時間より速く進むので、描いた形の計算を待たないと、前の形や平らな板の音で書き出されてしまう
void BZ16Processor::waitForShapes(const bz16::Engine::Params& p)
{
    const bool slot = p.surface == bz16::kCustomSurface || (p.surface == bz16::kDrumSurface && p.drumCustom);
    const bool bar = p.surface == bz16::kBarSurface && p.barCustom;
    const bool rod = p.surface == bz16::kRodSurface && p.rodShape == bz16::kNumRodShapes;
    auto done = [&] {
        return (!slot || builder->settled()) && (!bar || barBuilder->settled()) && (!rod || rodBuilder->settled());
    };
    if (done()) { shapeWaitGaveUp = false; return; }
    if (shapeWaitGaveUp) return;
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    while (!done()) {
        if (juce::Time::getMillisecondCounterHiRes() - t0 > kShapeWaitSec * 1000) { shapeWaitGaveUp = true; return; }
        juce::Thread::sleep(5);
    }
}

void BZ16Processor::readArpSettings()
{
    namespace ai = bz16::arpid;
    auto geti = [&](size_t i) { return juce::roundToInt(arpRaw[i]->load()); };
    auto& s = arpSettings;
    s.mode = geti(1);
    s.octaves = 1 + geti(2);
    s.stepBeats = ai::rateBeats(geti(3));
    s.length = geti(4);
    s.swing = arpRaw[5]->load() * 0.01f;
    s.latch = arpRaw[6]->load() > 0.5f;
    s.bpm = tempo();
    for (int k = 0; k < ai::kSteps; ++k) {
        auto& st = s.steps[k];
        st.vel = arpStepRaw[ai::velocity][k]->load() * 0.01f;
        st.gate = arpStepRaw[ai::gate][k]->load() * 0.01f;
        st.oct = juce::roundToInt(arpStepRaw[ai::octave][k]->load());
        st.play = arpStepRaw[ai::play][k]->load() > 0.5f;
    }
}

void BZ16Processor::resetArpSteps()
{
    for (int lane = 0; lane < bz16::arpid::kLanes; ++lane)
        for (int k = 0; k < bz16::arpid::kSteps; ++k)
            if (auto* p = apvts.getParameter(bz16::arpid::step(lane, k)); p->getValue() != p->getDefaultValue()) {
                bz16::setParamNorm(*p, p->getDefaultValue());
            }
}

// ピッチベンドの位置 (−1〜1)
static float bendOf(const juce::MidiMessage& msg)
{
    const int w = msg.getPitchWheelValue() - 8192;
    return float(w) / (w > 0 ? 8191.f : 8192.f);
}

// 3 バイトより長いメッセージ (SysEx) を除く。BZ-16 は使わないが、JUCE が読むたびにメモリを確保して複製してしまう
juce::MidiBuffer& BZ16Processor::withoutLongMessages(juce::MidiBuffer& midi)
{
    if (std::none_of(midi.begin(), midi.end(), [](const auto& meta) { return meta.numBytes > 3; })) return midi;
    shortMidi.clear();
    for (const auto meta : midi)
        if (meta.numBytes <= 3) shortMidi.addEvent(meta.data, meta.numBytes, meta.samplePosition);
    return shortMidi;
}

// DAW のバイパス: 最初のブロックで短く下げて、音も残響も消す (凍らせておくと、戻したときに前の余韻の続きが鳴る)。
// その間も鍵・ペダル・ホイールなどは受け続ける (離した鍵を取りこぼすと、戻したときにアルペジオが鳴り続ける)
void BZ16Processor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& hostMidi)
{
    auto& midi = withoutLongMessages(hostMidi);
    if (!bypassed) {
        processBlock(buffer, midi);
        buffer.applyGainRamp(0, buffer.getNumSamples(), 1.f, 0.f);
        arp.releaseAll([](int, bool, int, float) {});
        arpStepShown.store(-1);
        engine.allSoundOff();
        fxChain.clear();
        bypassed = true;
        return;
    }
    keyboardState.processNextMidiBuffer(midi, 0, buffer.getNumSamples(), true);
    for (const auto meta : midi) {
        const auto msg = meta.getMessage();
        if (msg.isNoteOn()) arp.keyDown(msg.getNoteNumber(), msg.getFloatVelocity());
        else if (msg.isNoteOff()) {
            arp.keyUp(msg.getNoteNumber());
            polyTouch[size_t(msg.getNoteNumber())] = 0.f;
            engine.noteOff(msg.getNoteNumber());
        } else if (msg.isController() && msg.getControllerNumber() == 64) {
            arp.setPedal(msg.getControllerValue() >= 64);
            if (!arpWasOn) engine.setSustain(msg.getControllerValue() >= 64);
        } else if (msg.isAllNotesOff() || msg.isAllSoundOff()) {
            const bool pedal = arp.isPedalDown();
            arp.reset();
            arp.setPedal(pedal);
            polyTouch.fill(0.f);
        } else if (msg.isController() && msg.getControllerNumber() == 1) {
            wheel.store(float(msg.getControllerValue()) / 127.f);
        } else if (msg.isPitchWheel()) {
            pitchWheel.store(bendOf(msg));
        } else if (msg.isResetAllControllers()) {
            arp.setPedal(false);
            engine.setSustain(false);
            polyTouch.fill(0.f);
            channelPressure.store(0.f);
            pitchWheel.store(0.f);
        } else if (msg.isChannelPressure()) {
            channelPressure.store(float(msg.getChannelPressureValue()) / 127.f);
        } else if (msg.isAftertouch()) {
            polyTouch[size_t(msg.getNoteNumber())] = float(msg.getAfterTouchValue()) / 127.f;
        }
    }
    buffer.clear();
}

void BZ16Processor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& hostMidi)
{
    juce::ScopedNoDenormals noDenormals;
    bypassed = false;
    auto& midi = withoutLongMessages(hostMidi);
    const int total = buffer.getNumSamples(), largest = int(mono.size());
    if (total <= largest) { processPart(buffer, midi, 0); return; }
    if (largest == 0) { buffer.clear(); return; }  // prepareToPlay の前
    // 伝えられた大きさより大きいブロックは、区切って作る (ここで場所を取り直さないように)
    for (int start = 0; start < total; start += largest) {
        const int n = juce::jmin(largest, total - start);
        juce::AudioBuffer<float> part(buffer.getArrayOfWritePointers(), buffer.getNumChannels(), start, n);
        partMidi.clear();
        for (const auto meta : midi)  // ブロックの外を指すものは、いちばん近い端で
            if (const int at = juce::jmax(0, meta.samplePosition) - start; at >= 0 && (at < n || start + n == total))
                partMidi.addEvent(meta.data, meta.numBytes, at);
        processPart(part, partMidi, start);
    }
}

// start: DAW から渡されたブロックの中で、buffer が始まる位置
void BZ16Processor::processPart(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi, int start)
{
    const int n = buffer.getNumSamples();

    bz16::Engine::Params p;
    p.surface = surfaceIndex();
    // 描いた高さが既存の形と同じ (輪郭も標準) なら、既存の形の表で鳴らす (Plate shape の Dome と Custom の Dome を同じ音にする)
    if (p.surface == bz16::kCustomSurface) if (const int b = plateBuiltin.load(); b >= 0) p.surface = b;
    p.shape = apvts.getRawParameterValue("shape")->load();
    p.hardness = apvts.getRawParameterValue("hardness")->load();
    p.decay = apvts.getRawParameterValue("decay")->load();
    p.material = int(apvts.getRawParameterValue("material")->load());
    p.mallet = int(apvts.getRawParameterValue("mallet")->load());
    p.edge = int(apvts.getRawParameterValue("edge")->load());
    p.rodShape = int(apvts.getRawParameterValue("rodshape")->load());
    p.barCustom = apvts.getRawParameterValue("barprofile")->load() > 0.5f;
    if (barBuilder) barBuilder->setWanted(p.barCustom);
    if (rodBuilder) rodBuilder->setWanted(p.rodShape == bz16::kNumRodShapes);
    p.drumCustom = drumOutlineCustom() && outlineCustom.load();
    p.wheel = wheel.load();
    const float bendRange = apvts.getRawParameterValue("bendrange")->load();
    p.pitchBend = pitchWheel.load() * bendRange;
    p.envAmount = apvts.getRawParameterValue("envamount")->load();
    p.envAttack = apvts.getRawParameterValue("envattack")->load();
    p.envDecay = apvts.getRawParameterValue("envdecay")->load();
    p.lfoRate = apvts.getRawParameterValue("lforate")->load();
    p.lfoDepth = apvts.getRawParameterValue("lfodepth")->load();
    p.tensionBend = apvts.getRawParameterValue("tensionbend")->load();
    p.releaseMute = apvts.getRawParameterValue("releasemute")->load();
    p.lowBright = apvts.getRawParameterValue("lowbright")->load();
    p.combBox = int(apvts.getRawParameterValue("combshape")->load());
    p.rebarShape = int(apvts.getRawParameterValue("rebarshape")->load());
    p.springShape = int(apvts.getRawParameterValue("springshape")->load());
    p.scrape = apvts.getRawParameterValue("scrape")->load();
    p.pin = apvts.getRawParameterValue("pin")->load();
    p.air = apvts.getRawParameterValue("air")->load();
    p.kettle = apvts.getRawParameterValue("kettle")->load();
    p.shell = apvts.getRawParameterValue("shell")->load();
    p.shellTune = apvts.getRawParameterValue("shelltune")->load();
    p.snare = apvts.getRawParameterValue("snare")->load();
    p.unison = int(apvts.getRawParameterValue("unison")->load());
    p.uniDetune = apvts.getRawParameterValue("unidetune")->load();
    p.uniSpread = apvts.getRawParameterValue("unispread")->load() * 0.01f;
    p.width = apvts.getRawParameterValue("width")->load();  // 声ごとに混ぜる (ユニゾンの定位の前)
    {
        auto cm = [&](const char* id) { return apvts.getRawParameterValue(id)->load() * 0.01f; };
        p.strikeX = cm("strikex"); p.strikeY = cm("strikey");
        p.pickupManual = apvts.getRawParameterValue("pickup")->load() > 0.5f;
        p.pickLX = cm("pickuplx"); p.pickLY = cm("pickuply");
        p.pickRX = cm("pickuprx"); p.pickRY = cm("pickupry");
    }
    engine.setParams(p);
    builder->setClamped(p.edge == int(bz16::Edge::Clamped));  // 変わったら描いた形を計算し直す
    builder->setDrum(drumOutlineCustom());                      // Plate の Custom と Drum の Custom を切り替えても計算し直す
    if (isNonRealtime()) waitForShapes(p);
    engine.adoptShapes();  // 渡されたばかりの形を、このブロックの打鍵から鳴らす
    const bool arpOn = arpRaw[0]->load() > 0.5f;
    // アルペジオの音は押した鍵そのものではないので、ポリのアフタータッチは、いちばん強いものを全部の音にかける
    auto applyPressure = [&] { engine.setChannelPressure(arpOn ? juce::jmax(channelPressure.load(), polyTouchMax()) : channelPressure.load()); };
    applyPressure();
    volume.setTargetValue(juce::Decibels::decibelsToGain(apvts.getRawParameterValue("volume")->load()));

    int fxClearAt = -1;  // このサンプルの前でエフェクトの残響も消す (CC120・reset)
    auto setBend = [&](float w) {
        pitchWheel.store(w);
        p.pitchBend = w * bendRange;
        engine.setParams(p);
    };
    if (pendingSoundOff.exchange(false)) {
        engine.allSoundOff();
        engine.clearPressure();
        channelPressure.store(0.f);
        polyTouch.fill(0.f);
        arp.reset();
        engine.setSustain(false);  // 止めた後に、踏んだまま・曲げたままにならないように
        setBend(0.f);
        fxClearAt = 0;
    }
    keyboardState.processNextMidiBuffer(midi, 0, n, true);  // 画面の鍵盤の操作を MIDI に混ぜる
    // DAW のテンポ (ディレイの Sync とアルペジエーター)。再生中なら、アルペジエーターは拍の位置も合わせる
    double hostPpq = std::numeric_limits<double>::quiet_NaN();
    {
        double bpmNow = 0;
        if (auto* ph = getPlayHead())
            if (const auto info = ph->getPosition()) {
                if (const auto bpm = info->getBpm(); bpm.hasValue() && *bpm > 0.0) bpmNow = *bpm;
                if (const auto ppq = info->getPpqPosition(); ppq.hasValue() && info->getIsPlaying() && bpmNow > 0) hostPpq = *ppq + start / scopeTap.sampleRate.load() * bpmNow / 60.0;
            }
        hostBpm.store(bpmNow);
    }

    int pos = 0;
    auto renderTo = [&](int t) {
        if (t > pos) { engine.render(mono.data() + pos, right.data() + pos, t - pos); pos = t; }
    };
    auto playNote = [&](int t, bool on, int note, float vel) {
        renderTo(t);
        if (on) engine.noteOn(note, vel);
        else engine.noteOff(note);
    };
    if (arpOn != arpWasOn) {
        arpWasOn = arpOn;
        if (arpOn) {
            // 入れた: じかに鳴らしていた鍵を離して、押さえている鍵からアルペジオを始める
            engine.setSustain(false);
            for (int k = 0; k < 128; ++k)
                if (arp.isDown(k)) { engine.setPolyPressure(k, 0.f); engine.noteOff(k); }
            arp.holdPhysicalOnly();
        } else {
            // 切った: アルペジオの音を離して、押さえている鍵をじかに鳴らす
            arp.releaseAll([&](int, bool on, int note, float vel) { playNote(0, on, note, vel); });
            for (int k = 0; k < 128; ++k)
                if (arp.isDown(k)) { engine.noteOn(k, arp.downVelocity(k)); engine.setPolyPressure(k, polyTouch[size_t(k)]); }
            engine.setSustain(arp.isPedalDown());
        }
    }
    readArpSettings();
    arp.beginBlock(arpSettings, hostPpq);
    int arpPos = 0;
    auto runArp = [&](int t) {
        if (arpOn && t > arpPos) {
            const int base = arpPos;
            arp.advance(t - arpPos, [&](int off, bool on, int note, float vel) { playNote(base + off, on, note, vel); });
        }
        arpPos = t;
    };
    for (const auto meta : midi) {
        const auto msg = meta.getMessage();
        const int at = juce::jlimit(0, n, meta.samplePosition);
        runArp(at);
        renderTo(at);
        if (msg.isNoteOn()) {
            arp.keyDown(msg.getNoteNumber(), msg.getFloatVelocity());
            if (!arpOn) engine.noteOn(msg.getNoteNumber(), msg.getFloatVelocity());
        } else if (msg.isNoteOff()) {
            arp.keyUp(msg.getNoteNumber());
            polyTouch[size_t(msg.getNoteNumber())] = 0.f;
            if (!arpOn) engine.noteOff(msg.getNoteNumber());
            else applyPressure();
        } else if (msg.isAllSoundOff() || msg.isAllNotesOff()) {
            const bool pedal = arp.isPedalDown();  // Latch の和音も忘れる。踏んでいるペダルはそのまま
            arp.reset();
            arp.setPedal(pedal);
            polyTouch.fill(0.f);
            if (msg.isAllSoundOff()) { engine.allSoundOff(); fxClearAt = juce::jlimit(0, juce::jmax(0, n - 1), at); }  // CC120: 残響も含めてすぐ止める
            else engine.allNotesOff();  // CC123 (DAW の停止など): 全部離鍵
        } else if (msg.isController() && msg.getControllerNumber() == 1) {
            // モジュレーションホイール → 変形量 (次のブロックから)
            wheel.store(float(msg.getControllerValue()) / 127.f);
            p.wheel = wheel.load();
            engine.setParams(p);
        } else if (msg.isPitchWheel()) {
            setBend(bendOf(msg));
        } else if (msg.isController() && msg.getControllerNumber() == 64) {
            // アルペジエーターを入れているときは、音を伸ばす代わりに、離した鍵を並びに残す
            arp.setPedal(msg.getControllerValue() >= 64);
            if (!arpOn) engine.setSustain(msg.getControllerValue() >= 64);
        } else if (msg.isResetAllControllers()) {  // CC121: ペダル・ピッチベンド・アフタータッチを戻す
            arp.setPedal(false);
            polyTouch.fill(0.f);
            engine.setSustain(false);
            engine.clearPressure();
            channelPressure.store(0.f);
            setBend(0.f);
        } else if (msg.isChannelPressure()) {
            channelPressure.store(float(msg.getChannelPressureValue()) / 127.f);
            applyPressure();
        } else if (msg.isAftertouch()) {
            const float v = float(msg.getAfterTouchValue()) / 127.f;
            polyTouch[size_t(msg.getNoteNumber())] = v;
            if (arpOn) applyPressure();
            else engine.setPolyPressure(msg.getNoteNumber(), v);
        }
    }
    runArp(n);
    renderTo(n);
    arpStepShown.store(arpOn ? arp.getCurrentStep() : -1);

    // 左 = 左の収音点、右 = 左と右の収音点を Width で混ぜたもの (エンジンの中で声ごとに混ぜてある)
    const bool stereo = buffer.getNumChannels() > 1;
    for (int i = 0; i < n; ++i) {
        const float g = volume.getNextValue();
        mono[size_t(i)] *= g;
        right[size_t(i)] *= g;
    }
    // エフェクト (Volume の後)。全部 Off でフェードが終わっていれば通さない (今までと同じ音)
    fxChain.set(fxParams());
    if (n == 0 && fxClearAt >= 0) fxChain.clear();
    if (!fxChain.idle())
        for (size_t i = 0; i < size_t(n); ++i) {
            if (int(i) == fxClearAt) fxChain.clear();
            float l = mono[i], r = right[i];
            fxChain.process(l, r);
            mono[i] = l;
            right[i] = r;
        }
    // モノラル出力のときは、エフェクトの有無によらず左右を混ぜる (以前はエフェクトを On にしたときだけ混ぜ、
    // On にしただけで音が変わった)
    if (!stereo)
        for (size_t i = 0; i < size_t(n); ++i) mono[i] = 0.5f * (mono[i] + right[i]);
    buffer.copyFrom(0, 0, mono.data(), n);
    if (stereo) {
        buffer.copyFrom(1, 0, right.data(), n);
        for (int ch = 2; ch < buffer.getNumChannels(); ++ch) buffer.clear(ch, 0, n);
    }
    scopeTap.push(mono.data(), stereo ? right.data() : nullptr, n);
}

juce::AudioProcessorEditor* BZ16Processor::createEditor()
{
    return new BZ16Editor(*this);
}

void BZ16Processor::getStateInformation(juce::MemoryBlock& destData)
{
    auto st = apvts.copyState();
    st.setProperty("miniKeyboard", miniKeyboardShown.load(), nullptr);
    st.setProperty("pcKeyOctave", pcKeyOctave.load(), nullptr);
    st.setProperty("miniScope", miniScopeShown.load(), nullptr);
    st.setProperty("scope3D", scope3D.load(), nullptr);
    st.setProperty("program", currentProgram.load(), nullptr);
    if (uiScale.load() > 0.0f) st.setProperty("uiScale", uiScale.load(), nullptr);
    if (auto xml = st.createXml()) copyXmlToBinary(*xml, destData);
}

void BZ16Processor::setStateInformation(const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
        if (xml->hasTagName(apvts.state.getType())) {
            miniKeyboardShown = xml->getBoolAttribute("miniKeyboard", defaultMiniKeyboardShown());
            miniScopeShown = xml->getBoolAttribute("miniScope", true);
            pcKeyOctave = juce::jlimit(2, 8, xml->getIntAttribute("pcKeyOctave", 5));
            xml->removeAttribute("pcKeyOctave");
            scope3D = xml->getBoolAttribute("scope3D", false);
            xml->removeAttribute("scope3D");
            xml->removeAttribute("miniKeyboard");  // 画面の状態なので apvts.state には残さない
            if (xml->hasAttribute("uiScale")) uiScale = float(xml->getDoubleAttribute("uiScale"));
            xml->removeAttribute("miniScope");
            xml->removeAttribute("uiScale");
            auto st = juce::ValueTree::fromXml(*xml);
            convertOldSurface(st);
            // 外したパラメーター (弓・フィードバック) は残さない
            for (const char* id : {"exciter", "bowmode", "pressure", "speed", "bowx", "bowy"})
                if (const auto old = st.getChildWithProperty("id", id); old.isValid()) st.removeChild(old, nullptr);
            // DAW が保存したときの番号を送り直しても、編集した内容を工場プリセットで上書きしない (ない古いプロジェクトでは今のまま)
            if (const int i = xml->getIntAttribute("program", -1); juce::isPositiveAndBelow(i, factory.size())) currentProgram = i;
            st.removeProperty("program", nullptr);
            pendingProgram = -1;  // まだ読んでいないプログラムの選択で、この状態を上書きしない
            presetShown = -1;
            if (barBuilder) barBuilder->cancelTune();  // 前の状態での Tune の結果で上書きしない
            apvts.replaceState(st);
            // 描いた形の表は状態に入れていないので、PC に保存した結果を読む。なければ計算する (約10秒。その間 Custom は前の形)
            updateCustomFlags();
            builder->setClamped(apvts.getRawParameterValue("edge")->load() > 0.5f);
            builder->setDrum(drumOutlineCustom());
            builder->request(getCustomHeights(), getCustomOutline());
            requestBar();
            requestRod();
        }
}

// 以前の Surface (1 つの選択肢) で保存した状態を Body・Plate shape・Drum shape に読み替える。
// Drumhead は、描いた輪郭が標準でなければ Drum shape を Custom にする (以前の Drumhead は描いた輪郭で鳴っていた)
void BZ16Processor::convertOldSurface(juce::ValueTree& st)
{
    const auto old = st.getChildWithProperty("id", "surface");
    if (!old.isValid()) return;
    const int surface = int(old.getProperty("value"));
    st.removeChild(old, nullptr);
    if (st.getChildWithProperty("id", "body").isValid()) return;
    const auto sp = bz16::body::fromSurface(surface);
    bool drumCustom = false;
    if (sp.body == bz16::body::Drum) {
        const auto tok = juce::StringArray::fromTokens(st.getProperty("outline").toString(), " ", "");
        if (tok.size() == 16) {
            Outline o {};
            for (int i = 0; i < 16; ++i) o[size_t(i)] = tok[i].getDoubleValue();
            drumCustom = !bz16::isStandardOutline(o);
        }
    }
    auto add = [&](const char* id, int v) {
        juce::ValueTree c("PARAM");
        c.setProperty("id", id, nullptr);
        c.setProperty("value", double(v), nullptr);
        st.appendChild(c, nullptr);
    };
    add("body", sp.body);
    add("plateshape", sp.plateShape);
    add("drumshape", drumCustom ? 1 : 0);
}

juce::File BZ16Processor::presetFolder()
{
    return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("Etudes ouvertes/BZ-16/Presets");
}

static std::optional<juce::File> shapeCacheOverride;
void BZ16Processor::setShapeCacheFolder(const juce::File& f) { shapeCacheOverride = f; }

juce::File BZ16Processor::shapeCacheFolder()
{
    if (shapeCacheOverride) return *shapeCacheOverride;
#if JUCE_WINDOWS
    // ローミングしない側 (作り直せるデータで、大きいため)
    const auto root = juce::File::getSpecialLocation(juce::File::windowsLocalAppData);
#else
    const auto root = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
#endif
    if (root == juce::File()) return {};
    return root.getChildFile("Etudes ouvertes/BZ-16/ShapeCache");
}

juce::String BZ16Processor::savePreset(const juce::File& f) const
{
    auto* root = new juce::DynamicObject();
    root->setProperty("format", "BZ-16 preset");
    root->setProperty("version", 1);
    auto* params = new juce::DynamicObject();
    for (auto* p : getParameters()) {
        auto* rp = dynamic_cast<juce::RangedAudioParameter*>(p);
        if (!rp || rp->getParameterID() == "fxenable") continue;  // FX の全体のスイッチは保存しない (AD-6 と同じ)
        // 選択は名前、数値はそのままの値で書く (人が読めて、選択肢が増えても崩れない)
        if (auto* c = dynamic_cast<juce::AudioParameterChoice*>(rp)) params->setProperty(rp->getParameterID(), c->getCurrentChoiceName());
        else params->setProperty(rp->getParameterID(), rp->convertFrom0to1(rp->getValue()));
    }
    root->setProperty("params", juce::var(params));
    juce::Array<juce::var> hs;
    for (double x : getCustomHeights()) hs.add(x);
    root->setProperty("custom", hs);
    juce::Array<juce::var> os;
    for (double x : getCustomOutline()) os.add(x);
    root->setProperty("outline", os);
    juce::Array<juce::var> bc;
    for (double x : getBarCtrl()) bc.add(x);
    root->setProperty("barcustom", bc);
    juce::Array<juce::var> rc;
    const auto rod = getRodCtrl();
    for (double x : rod.kappa) rc.add(x);
    for (double x : rod.tau) rc.add(x);
    root->setProperty("rodcustom", rc);
    f.getParentDirectory().createDirectory();
    if (!f.replaceWithText(juce::JSON::toString(juce::var(root)))) return Lang::tr("書き込めませんでした: ", "Could not write ") + f.getFullPathName();
    return {};
}

juce::String BZ16Processor::loadPreset(const juce::File& f)
{
    const auto err = loadPresetText(f.loadFileAsString(), f.getFileName());
    if (err.isEmpty()) presetShown = -1;
    return err;
}

juce::String BZ16Processor::loadPresetText(const juce::String& text, const juce::String& source)
{
    const auto v = juce::JSON::parse(text);
    if (v.getProperty("format", {}).toString() != "BZ-16 preset") return Lang::tr("BZ-16 のプリセットではありません: ", "Not a BZ-16 preset: ") + source;
    const auto params = v.getProperty("params", {});
    for (auto* p : getParameters()) {
        auto* rp = dynamic_cast<juce::RangedAudioParameter*>(p);
        if (!rp || rp->getParameterID() == "fxenable") continue;
        if (!params.hasProperty(rp->getParameterID())) {
            // ないものは今の値のまま。ただし後から足したマレットの種類・縁・位置は、ない古いファイルでは既定 (以前の音) にする
            static const juce::StringArray resetIfMissing {"mallet", "edge", "rodshape", "barprofile", "drumshape", "strikex", "strikey", "pickup",
                                                           "pickuplx", "pickuply", "pickuprx", "pickupry", "tensionbend", "releasemute", "air", "kettle", "shell", "shelltune", "snare",
                                                           "unison", "unidetune", "unispread", "bendrange", "lowbright", "combshape", "pin", "rebarshape", "springshape", "scrape"};
            // エフェクト・アルペジエーターがない古いファイルは、全部既定 (Off) にする
            const bool fx = rp->getParameterID().startsWith("drive") || rp->getParameterID().startsWith("chorus") || rp->getParameterID().startsWith("flanger")
                            || rp->getParameterID().startsWith("delay") || rp->getParameterID().startsWith("reverb") || rp->getParameterID().startsWith("arp");
            if (fx || resetIfMissing.contains(rp->getParameterID())) {
                bz16::setParamNorm(*rp, rp->getDefaultValue());
            }
            continue;
        }
        const auto x = params[rp->getParameterID().toRawUTF8()];
        float norm;
        if (auto* c = dynamic_cast<juce::AudioParameterChoice*>(rp)) {
            const int i = c->choices.indexOf(x.toString());
            if (i < 0) continue;
            norm = c->convertTo0to1(float(i));
        } else {
            norm = rp->convertTo0to1(float(double(x)));
        }
        bz16::setParamNorm(*rp, norm);
    }
    if (const auto* hs = v.getProperty("custom", {}).getArray(); hs && hs->size() == 16) {
        Heights h {};
        for (int i = 0; i < 16; ++i) h[size_t(i)] = juce::jlimit(-1.0, 1.0, double((*hs)[i]));
        // 輪郭がないファイル (5-4 より前) は今の輪郭
        Outline o = bz16::standardOutline();
        if (const auto* os = v.getProperty("outline", {}).getArray(); os && os->size() == 16)
            for (int i = 0; i < 16; ++i) o[size_t(i)] = double((*os)[i]);
        if (h != getCustomHeights() || o != getCustomOutline() || !apvts.state.hasProperty("custom")) setCustomShape(h, o);
    }
    // 描いた Bar の削り (ない古いファイルは初期値 = 既存の Bar の Morph 1 と同じ形)
    {
        bz16::BarCtrl c = bz16::barDefaultCtrl();
        if (const auto* bc = v.getProperty("barcustom", {}).getArray(); bc && bc->size() == bz16::kBarCtrl)
            for (int i = 0; i < bz16::kBarCtrl; ++i) c[size_t(i)] = double((*bc)[i]);
        setBarCtrl(c);
    }
    // 描いた Rod の曲げ・ねじれ (ない古いファイルは初期値 = Fork)
    {
        bz16::RodCtrl c = bz16::rodcurve::preset(bz16::rodcurve::Preset::Fork);
        if (const auto* rc = v.getProperty("rodcustom", {}).getArray(); rc && rc->size() == 2 * bz16::kRodCtrl)
            for (int i = 0; i < bz16::kRodCtrl; ++i) {
                c.kappa[size_t(i)] = double((*rc)[i]);
                c.tau[size_t(i)] = double((*rc)[bz16::kRodCtrl + i]);
            }
        setRodCtrl(c);
    }
    // 以前の形式 (Surface の 1 つの選択肢) のファイル
    if (!params.hasProperty("body") && params.hasProperty("surface")) {
        const int surface = bz16::body::surfaceFromName(params["surface"].toString().toStdString());
        if (surface >= 0) {
            const auto sp = bz16::body::fromSurface(surface);
            auto set = [&](const char* id, int v) {
                if (auto* rp = apvts.getParameter(id)) {
                    bz16::setParamNorm(*rp, rp->convertTo0to1(float(v)));
                }
            };
            set("body", sp.body);
            set("plateshape", sp.plateShape);
            set("drumshape", sp.body == bz16::body::Drum && !bz16::isStandardOutline(getCustomOutline()) ? 1 : 0);
        }
    }
    updateCustomFlags();
    builder->setDrum(drumOutlineCustom());
    return {};
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new BZ16Processor(); }
