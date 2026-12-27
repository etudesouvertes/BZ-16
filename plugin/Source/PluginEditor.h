// 画面: 上段の下に共通の帯 (板・励振・出力の選択とつまみ)、その下を上段のタブでページ (Shape・Modulation・Position・Arp・Scope・Effects) に切り替える。
// 下の鍵盤 (クリックや PC のキーボードで弾ける) はどのページでも出す
#pragma once
#include "PluginProcessor.h"
#include "Theme.h"
#include "AboutDialog.h"
#include "ArpView.h"
#include "LanguageSwitch.h"
#include "PositionView.h"
#include "ScopeView.h"
#include "ShapeView.h"
#include "RodView.h"
#include "GongView.h"
#include "RebarView.h"
#include "SpringView.h"
#include "CombView.h"
#include "PlayKeyboard.h"
#include <juce_audio_utils/juce_audio_utils.h>

class BZ16Editor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit BZ16Editor(BZ16Processor&);
    ~BZ16Editor() override;
    void paint(juce::Graphics&) override;
    void resized() override;  // 大きさから拡大率を決め、中身を配置する
    static constexpr float kMinScale = 0.6f, kMaxScale = 2.0f;

private:
    Theme::MetalLook look;  // 部品より先に作り、後に壊す
    Theme::Metal metal;
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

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
    void initKnob(Knob& k, const juce::String& id, const juce::String& name, int boxWidth, bool shown);
    void initChoice(Choice& c, const juce::String& id, const juce::String& name, bool shown);

    void timerCallback() override;
    bool keyPressed(const juce::KeyPress&) override;  // Esc で About を閉じる
    void setPcKeyOctave(int octave);  // PC キーボードの Z で鳴る音
    void applyLanguage();
    void setMiniKeyboardShown(bool shown);  // 言語を切り替えたら文言を入れ直す

    BZ16Processor& proc;
    // 画面の拡大・縮小 (AD-6 と同じ): 部品はすべて content に置き、content ごと拡大率をかける
    struct Content final : public juce::Component {
        std::function<void(juce::Graphics&)> onPaint;
        void paint(juce::Graphics& g) override { if (onPaint) onPaint(g); }
    };
    Content content;
    void paintContent(juce::Graphics&);
    void layoutContent();  // 拡大前の大きさで配置する
    int baseHeight() const;  // 拡大前の高さ (Mini Keyboard / Mini Scope の表示で変わる)
    float maxScale() const;  // 画面に収まる大きさまで
    void setUiScale(float scale);
    void refreshScaleBox();
    float uiScale = 1.0f, savedScale = -1.0f;
    int scaleSaveTicks = 0;
    bool settingSize = false;  // updateWindowSize の途中 (大きさから拡大率を決め直さない)
    juce::ComboBox scaleBox;   // 拡大率の選択 (上の行、JA/EN の左)
    std::array<Choice, 4> choices;  // Body・Edge・Mallet・Material
    std::array<Choice, 7> shapes;  // Body ごとの形 (Plate shape・Drum shape・Bar shape・Rod shape・Comb shape・Rebar shape・Spring shape。Gong にはない)。Body の下に 1 つだけ出す
    int shownBody = -1;
    static constexpr int kEdgeW = 124;  // Shape の右の Edge (Plate だけ)
    juce::Label morphCaption;  // Morph つまみの下: 今の Body での意味
    std::array<Knob, 5> knobs;  // Morph・Hardness・Decay・Width・Volume
    std::array<Knob, 5> modKnobs;  // 変形量の自動化 (エンベロープと LFO)
    std::array<Knob, 11> strikeKnobs;  // Modulation ページの下の段: Tension bend (ドラムヘッドのマレット)・Air・Kettle・Shell・Shell tune・Snare (ドラムヘッド)・Release mute・Bend range・Low bright (マレット)・Pin noise (Comb)・Scrape (Spring)
    juce::Label modTitle, strikeTitle;
    juce::Rectangle<int> stripArea;  // 共通の帯
    std::array<int, 3> groupLines {};  // 共通の帯の区切り線 (板｜マレット｜出力｜ユニゾン) の x
    std::array<Knob, 3> uniKnobs;      // 共通の帯の右: Unison・Detune・Spread (AD-6 と同じ)
    // 確認用: モジュレーションホイールとアフタータッチの代わり (MIDI の値と同じ所に書く)
    juce::Slider bendSlider, wheelSlider, pressSlider;  // Bend は離すと真ん中に戻る
    juce::Label bendLabel, wheelLabel, pressLabel;
    juce::ComboBox pcKeyBox;
    juce::TextButton saveButton {"Save..."}, loadButton {"Load..."};
    // 工場出荷のプリセット。開くときに選択を外すので、今と同じものを選んでも読み直す (選ばずに閉じたら timerCallback が名前を戻す)
    struct FactoryBox : juce::ComboBox {
        void showPopup() override
        {
            juce::ComboBox::showPopup();
            setSelectedId(0, juce::dontSendNotification);
        }
    };
    FactoryBox factoryBox;
    int shownFactory = 0;
    std::unique_ptr<juce::FileChooser> chooser;
    void savePreset();
    void loadPreset();
    juce::Label pcKeyLabel;
    PlayKeyboard keyboard;
    ShapeView shapeView;
    RodView rodView;  // Shape ページで Body が Bar・Rod のとき、板の編集の代わりに出す
    GongView gongView;  // Shape ページで Body が Gong のとき (見るだけ)
    SpringView springView;  // Body が Spring のとき (見るだけ)
    RebarView rebarView;  // Body が Rebar のとき (見るだけ)
    CombView combView;  // Body が Comb のとき (見るだけ)
    void showShapePage();  // Shape ページの中身を Body に合わせる
    PositionView positionView;
    ArpView arpView;      // Arp ページ: アルペジエーター
    ScopeView scopeView;  // Scope ページ: 出力の波形とスペクトル (AD-6 と同じ)
    ScopeView miniScope;  // 画面下に常に出す小さいスコープ (Scope ページでは隠す)
    // Effects ページ (AD-6 の形): 全体のスイッチ FX と、区画ごとの On とつまみ (Drive・Chorus・Flanger・Delay・Reverb)
    struct FxSection {
        juce::ToggleButton on;
        std::unique_ptr<ButtonAttachment> onAttachment;
        std::vector<std::unique_ptr<Knob>> knobs;
        int cols = 3;                  // つまみの列の数 (2 段に並べる)
        juce::Rectangle<int> bounds;   // 区画の枠
    };
    static constexpr size_t kFxChorus = 1, kFxDelay = 3;  // fx の番号 (Flanger は kFxChorus + 1)
    std::array<FxSection, 5> fx;
    juce::ToggleButton fxEnable {"FX"};
    std::unique_ptr<ButtonAttachment> fxEnableAttachment;
    juce::Label fxTitle;
    juce::ComboBox delaySync;
    juce::Label delaySyncLabel;
    std::unique_ptr<ComboAttachment> delaySyncAttachment;
    juce::ToggleButton delayPingPong {"Ping-Pong"};
    std::unique_ptr<ButtonAttachment> delayPingPongAttachment;
    std::array<juce::ToggleButton, 2> autoGain;  // Chorus・Flanger の Auto Gain (かけて下がった音量を自動で補う)
    std::array<std::unique_ptr<ButtonAttachment>, 2> autoGainAttachment;
    void layoutEffects(juce::Rectangle<int> r);
    // ページ (AD-6 と同じく、操作する対象ごとのタブ)。1 = Shape (今の形を見る・Custom を描く。ShapeView・shapeTab)、2 = Modulation、3 = Position、4 = Scope、5 = Effects、6 = Arp (0 は廃止した Main。Position として開く)
    juce::TextButton shapeTab {"Shape"}, modTab {"Modulation"}, positionTab {"Position"}, arpTab {"Arp"}, scopeTab {"Scope"}, fxTab {"Effects"};
    int page = 1;
    void setPage(int p);
    juce::TextButton aboutButton {"About"}, miniKeyboardButton {"Mini Keyboard"}, miniScopeButton {"Mini Scope"};
    void setMiniScopeShown(bool shown);
    void updateWindowSize();
    LanguageSwitch languageSwitch;
    AboutDialog aboutDialog;
    juce::TooltipWindow tooltipWindow {&content, 600};
    int shownLang = -1;        // 文言を入れた時の Lang::version()
    bool focusPending = true;  // 開いた直後に鍵盤へキーボードの入力を向ける

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BZ16Editor)
};
