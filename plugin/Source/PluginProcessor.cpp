#include "PluginProcessor.h"
#include "CustomShape.h"
#include "TablesData.h"
#include "PluginEditor.h"

namespace {
const char* kAxisResources[] = {"dome_bin", "saddle_bin", "gutter_bin", "free_bin"};
}

BZ16Processor::BZ16Processor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "BZ16", createLayout())
{
    // 埋め込んだ形状テーブルを読む
    int size = 0;
    const char* json = TablesData::getNamedResource("tables_json", size);
    tablesJson.assign(json, size_t(size));
    table.parseHeader(tablesJson);
    for (int s = 0; s < 4; ++s) {
        const char* bin = TablesData::getNamedResource(kAxisResources[s], size);
        table.addAxis(bz16::surfaceKey(s), bin, size_t(size));
    }
    engine.init(table);
    const char* map = TablesData::getNamedResource("bowmap_txt", size);
    engine.loadBowMap(std::string(map, size_t(size)));

    int flatSize = 0, meshSize = 0;
    const char* flat = TablesData::getNamedResource("dome_bin", flatSize);
    const char* mesh = TablesData::getNamedResource("mesh_bin", meshSize);
    builder = std::make_unique<bz16::CustomBuilder>(engine, tablesJson, flat, size_t(flatSize), mesh, size_t(meshSize));
}

BZ16Processor::~BZ16Processor()
{
    builder.reset();  // 計算中なら終わるまで待つ (Engine より先に止める)
}

bz16::CustomStatus BZ16Processor::customStatus() const { return builder->status(); }

BZ16Processor::Heights BZ16Processor::getCustomHeights() const
{
    Heights h {};
    const auto tok = juce::StringArray::fromTokens(apvts.state.getProperty("custom").toString(), " ", "");
    if (tok.size() == 16)
        for (int i = 0; i < 16; ++i) h[size_t(i)] = juce::jlimit(-1.0, 1.0, tok[i].getDoubleValue());
    return h;
}

void BZ16Processor::setCustomHeights(const Heights& h)
{
    juce::StringArray tok;
    for (double x : h) tok.add(juce::String(x, 4));
    apvts.state.setProperty("custom", tok.joinIntoString(" "), nullptr);
    builder->request(getCustomHeights());  // 保存した (丸めた) 値で計算する。画面の値と一致させるため
}

juce::AudioProcessorValueTreeState::ParameterLayout BZ16Processor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    l.add(std::make_unique<AudioParameterChoice>(ParameterID {"surface", 1}, "Surface",
                                                 StringArray {"Dome", "Saddle", "Gutter", "Free", "Custom"}, 0));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID {"exciter", 1}, "Exciter",
                                                 StringArray {"Mallet", "Bow", "Feedback"}, 0));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID {"bowmode", 1}, "Bow mode",
                                                 StringArray {"Low", "Mid", "High"}, 0));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID {"pressure", 1}, "Pressure",
                                                NormalisableRange<float>(0.7f, 1.4f, 0.f, 0.6f), 1.f));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID {"speed", 1}, "Speed",
                                                NormalisableRange<float>(0.7f, 1.4f, 0.f, 0.6f), 1.f));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID {"shape", 1}, "Shape", NormalisableRange<float>(0.f, 1.f), 0.f));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID {"hardness", 1}, "Mallet hardness",
                                                NormalisableRange<float>(0.f, 1.f), 0.5f));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID {"decay", 1}, "Decay",
                                                NormalisableRange<float>(0.25f, 4.f, 0.f, 0.5f), 1.f));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID {"volume", 1}, "Volume",
                                                NormalisableRange<float>(-36.f, 6.f), -6.f));
    return l;
}

void BZ16Processor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    engine.prepare(sampleRate);
    mono.assign(size_t(samplesPerBlock), 0.f);
    volume.reset(sampleRate, 0.02);
    volume.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(apvts.getRawParameterValue("volume")->load()));
}

bool BZ16Processor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
}

void BZ16Processor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    if (int(mono.size()) < n) mono.resize(size_t(n));

    bz16::Engine::Params p;
    p.surface = int(apvts.getRawParameterValue("surface")->load());
    p.shape = apvts.getRawParameterValue("shape")->load();
    p.hardness = apvts.getRawParameterValue("hardness")->load();
    p.decay = apvts.getRawParameterValue("decay")->load();
    p.exciter = int(apvts.getRawParameterValue("exciter")->load());
    p.bowMode = int(apvts.getRawParameterValue("bowmode")->load());
    p.pressure = apvts.getRawParameterValue("pressure")->load();
    p.speed = apvts.getRawParameterValue("speed")->load();
    engine.setParams(p);
    volume.setTargetValue(juce::Decibels::decibelsToGain(apvts.getRawParameterValue("volume")->load()));

    keyboardState.processNextMidiBuffer(midi, 0, n, true);  // 画面の鍵盤の操作を MIDI に混ぜる

    int pos = 0;
    for (const auto meta : midi) {
        const auto msg = meta.getMessage();
        const int at = juce::jlimit(0, n, meta.samplePosition);
        if (at > pos) { engine.render(mono.data() + pos, at - pos); pos = at; }
        if (msg.isNoteOn()) engine.noteOn(msg.getNoteNumber(), msg.getFloatVelocity());
        else if (msg.isNoteOff()) engine.noteOff(msg.getNoteNumber());
    }
    if (pos < n) engine.render(mono.data() + pos, n - pos);

    for (int i = 0; i < n; ++i) mono[size_t(i)] *= volume.getNextValue();
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch) buffer.copyFrom(ch, 0, mono.data(), n);
}

juce::AudioProcessorEditor* BZ16Processor::createEditor()
{
    return new BZ16Editor(*this);
}

void BZ16Processor::getStateInformation(juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml()) copyXmlToBinary(*xml, destData);
}

void BZ16Processor::setStateInformation(const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
        if (xml->hasTagName(apvts.state.getType())) {
            apvts.replaceState(juce::ValueTree::fromXml(*xml));
            // 描いた形は保存していないので計算し直す (約10秒。その間 Custom は前の形)
            const auto h = getCustomHeights();
            if (apvts.state.hasProperty("custom")) builder->request(h);
        }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new BZ16Processor(); }
