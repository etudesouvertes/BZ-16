// 画面: 上段のタブでページ (Main・Shape・Modulation・Position) を切り替える。下の鍵盤 (クリックや PC のキーボードで弾ける) はどのページでも出す
#pragma once
#include "PluginProcessor.h"
#include "PositionView.h"
#include "ShapeView.h"
#include "SurfacePreview.h"
#include <juce_audio_utils/juce_audio_utils.h>

class BZ16Editor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit BZ16Editor(BZ16Processor&);
    ~BZ16Editor() override;
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    struct Knob {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<SliderAttachment> attachment;
    };
    struct Choice {
        juce::ComboBox box;
        juce::Label label;
        std::unique_ptr<ComboAttachment> attachment;
    };

    void timerCallback() override;
    void setOctave(int baseOctave);

    BZ16Processor& proc;
    std::array<Choice, 5> choices;
    std::array<Knob, 7> knobs;
    std::array<Knob, 5> modKnobs;  // 変形量の自動化 (エンベロープと LFO)
    juce::Label modTitle;
    // 確認用: モジュレーションホイールとアフタータッチの代わり (MIDI の値と同じ所に書く)
    juce::Slider wheelSlider, pressSlider;
    juce::Label wheelLabel, pressLabel;
    juce::TextButton octDown {"Oct -"}, octUp {"Oct +"};
    juce::TextButton saveButton {"Save..."}, loadButton {"Load..."};
    juce::ComboBox factoryBox;  // 工場出荷のプリセット
    std::unique_ptr<juce::FileChooser> chooser;
    void savePreset();
    void loadPreset();
    juce::Label keysHint;
    juce::MidiKeyboardComponent keyboard;
    ShapeView shapeView;
    SurfacePreview surfacePreview;  // Main の板の図 (見るだけ)
    PositionView positionView;
    // ページ (AD-6 と同じく、操作する対象ごとのタブ)。0 = Main、1 = Shape、2 = Modulation、3 = Position
    juce::TextButton mainTab {"Main"}, shapeTab {"Shape"}, modTab {"Modulation"}, positionTab {"Position"};
    int page = 0;
    void setPage(int p);
    int octave = 5;  // PC キーボードの A が C4 (ノート60)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BZ16Editor)
};
