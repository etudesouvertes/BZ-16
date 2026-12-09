#pragma once
#include "CustomStatus.h"
#include "Engine.h"

namespace bz16 { class CustomBuilder; }
#include <juce_audio_processors/juce_audio_processors.h>

class BZ16Processor : public juce::AudioProcessor {
public:
    BZ16Processor();
    ~BZ16Processor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 10.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    juce::MidiKeyboardState keyboardState;  // 画面の鍵盤 (PC のキーボードでも弾ける)

    // 描いた形 (Surface = Custom)。高さは apvts.state のプロパティ "custom"、輪郭は "outline" に16個の数で保存する
    using Heights = bz16::CustomHeights;
    using Outline = bz16::CustomOutline;
    Heights getCustomHeights() const;
    Outline getCustomOutline() const;          // 保存がなければ今の輪郭 (角の丸い正方形)
    void setCustomHeights(const Heights& h);  // 保存して計算を頼む (メッセージスレッドから)
    void setCustomShape(const Heights& h, const Outline& o);
    bz16::CustomStatus customStatus() const;

    // 設定ファイル (JSON): 全パラメーターと描いた形の高さ。失敗したら理由を返す (成功は空)
    juce::String savePreset(const juce::File& f) const;
    juce::String loadPreset(const juce::File& f);
    static juce::File presetFolder();  // 書類/Etudes ouvertes/BZ-16/Presets

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    bz16::ShapeTable table;
    bz16::Engine engine;
    std::string tablesJson;
    std::unique_ptr<bz16::CustomBuilder> builder;
    std::vector<float> mono;
    juce::SmoothedValue<float> volume;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BZ16Processor)
};
