#pragma once
#include "Engine.h"
#include <juce_audio_processors/juce_audio_processors.h>

class BZ16Processor : public juce::AudioProcessor {
public:
    BZ16Processor();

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

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    bz16::ShapeTable table;
    bz16::Engine engine;
    std::vector<float> mono;
    juce::SmoothedValue<float> volume;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BZ16Processor)
};
