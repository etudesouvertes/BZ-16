#include "PluginEditor.h"
#include "BodyParams.h"
#include "AppSettings.h"

namespace {
constexpr int kStripH = 104;   // 共通の帯 (選択とつまみ)。つまみは以前の Main の約 8 割の大きさ
constexpr int kWidth = 1280, kFullHeight = 438 + kStripH + 8;
constexpr int kKeyboardH = 64;  // 鍵盤の高さ (AD-6 と同じ)
constexpr int kKeysH = kKeyboardH + 6;  // 鍵盤とその上の隙間 (Mini Keyboard を隠すと、この分だけ窓が低くなる)
constexpr int kMiniScopeH = 120 + 6;     // Mini Scope の帯とその下の隙間 (出すと、この分だけ窓が高くなる)

}  // namespace

BZ16Editor::BZ16Editor(BZ16Processor& p)
    : AudioProcessorEditor(&p), proc(p),
      keyboard(p.keyboardState), shapeView(p), rodView(p), gongView(p), springView(p), rebarView(p), combView(p), positionView(p), arpView(p), scopeView(p.scopeTap), miniScope(p.scopeTap, true),
      aboutDialog(p.wrapperType)
{
    content.onPaint = [this](juce::Graphics& g) { paintContent(g); };
    // 最初の拡大率: プロジェクト → settings.xml → 100%
    if (proc.uiScale.load() > 0.0f)
        uiScale = proc.uiScale.load();
    else if (const auto saved = AppSettings::getString("uiScale"); saved.isNotEmpty())
        uiScale = saved.getFloatValue();
    uiScale = juce::jlimit(kMinScale, kMaxScale, uiScale);
    savedScale = uiScale;
    addChildComponent(shapeView);
    addChildComponent(rodView);
    addChildComponent(gongView);
    addChildComponent(combView);
    addChildComponent(rebarView);
    addChildComponent(springView);
    addChildComponent(positionView);
    addChildComponent(arpView);
    addChildComponent(scopeView);
    scopeView.setView3D(proc.scope3D.load());
    scopeView.onViewChanged = [this](bool on) { proc.scope3D = on; };
    addChildComponent(miniScope);
    for (auto* b : {&shapeTab, &modTab, &positionTab, &arpTab, &scopeTab, &fxTab}) {
        b->setClickingTogglesState(false);
        b->setWantsKeyboardFocus(false);
        b->setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff4f6f9a));
        addAndMakeVisible(*b);
    }
    shapeTab.onClick = [this] { setPage(1); };
    modTab.onClick = [this] { setPage(2); };
    positionTab.onClick = [this] { setPage(3); };
    arpTab.onClick = [this] { setPage(6); };
    scopeTab.onClick = [this] { setPage(4); };
    fxTab.onClick = [this] { setPage(5); };
    {
        // Effects ページ。区画の順は音の流れ (Drive → Chorus → Flanger → Delay → Reverb)
        struct Def { const char* on; const char* name; int cols; std::vector<std::pair<const char*, const char*>> knobs; };
        const Def defs[] = {
            {"drive", "Drive", 2, {{"driveamount", "Drive"}, {"drivetone", "Tone"}, {"drivelevel", "Level"}, {"drivemix", "Mix"}}},
            {"chorus", "Chorus", 2, {{"chorusrate", "Rate"}, {"chorusdepth", "Depth"}, {"chorusmix", "Mix"}}},
            {"flanger", "Flanger", 3, {{"flangerrate", "Rate"}, {"flangerdepth", "Depth"}, {"flangermanual", "Manual"}, {"flangerfeedback", "Feedback"}, {"flangermix", "Mix"}}},
            {"delay", "Delay", 3, {{"delaytime", "Time"}, {"delayfeedback", "Feedback"}, {"delaytone", "Tone"}, {"delaymix", "Mix"}}},
            {"reverb", "Reverb", 4, {{"reverbpredelay", "Pre-Delay"}, {"reverbsize", "Size"}, {"reverbdecay", "Decay"}, {"reverbdamping", "Damping"},
                                     {"reverblowcut", "Low Cut"}, {"reverbwidth", "Width"}, {"reverbmix", "Mix"}}},
        };
        for (size_t s = 0; s < fx.size(); ++s) {
            auto& sec = fx[s];
            sec.cols = defs[s].cols;
            sec.on.setButtonText(defs[s].name);
            sec.on.setWantsKeyboardFocus(false);
            addChildComponent(sec.on);
            sec.onAttachment = std::make_unique<ButtonAttachment>(p.apvts, defs[s].on, sec.on);
            for (const auto& [id, name] : defs[s].knobs) {
                auto k = std::make_unique<Knob>();
                k->slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
                k->slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 64, 16);
                k->slider.setWantsKeyboardFocus(false);
                addChildComponent(k->slider);
                k->attachment = std::make_unique<SliderAttachment>(p.apvts, id, k->slider);
                k->label.setText(name, juce::dontSendNotification);
                k->label.setJustificationType(juce::Justification::centred);
                addChildComponent(k->label);
                sec.knobs.push_back(std::move(k));
            }
        }
        fxEnable.setWantsKeyboardFocus(false);
        addChildComponent(fxEnable);
        fxEnableAttachment = std::make_unique<ButtonAttachment>(p.apvts, "fxenable", fxEnable);
        fxTitle.setColour(juce::Label::textColourId, juce::Colours::white.withAlpha(0.6f));
        addChildComponent(fxTitle);
        auto* syncParam = dynamic_cast<juce::AudioParameterChoice*>(p.apvts.getParameter("delaysync"));
        delaySync.addItemList(syncParam->choices, 1);
        delaySync.setWantsKeyboardFocus(false);
        addChildComponent(delaySync);
        delaySyncAttachment = std::make_unique<ComboAttachment>(p.apvts, "delaysync", delaySync);
        delaySyncLabel.setText("Sync", juce::dontSendNotification);
        delaySyncLabel.setJustificationType(juce::Justification::centredRight);
        addChildComponent(delaySyncLabel);
        delayPingPong.setWantsKeyboardFocus(false);
        addChildComponent(delayPingPong);
        delayPingPongAttachment = std::make_unique<ButtonAttachment>(p.apvts, "delaypingpong", delayPingPong);
        const char* agIds[] = {"chorusautogain", "flangerautogain"};
        for (size_t i = 0; i < autoGain.size(); ++i) {
            autoGain[i].setButtonText("Auto Gain");
            autoGain[i].setWantsKeyboardFocus(false);
            addChildComponent(autoGain[i]);
            autoGainAttachment[i] = std::make_unique<ButtonAttachment>(p.apvts, agIds[i], autoGain[i]);
        }
    }
    const char* choiceIds[] = {"body", "edge", "mallet", "material"};
    const char* choiceNames[] = {"Body", "Edge", "Mallet", "Material"};
    for (int i = 0; i < int(choices.size()); ++i) {
        auto& c = choices[size_t(i)];
        auto* param = dynamic_cast<juce::AudioParameterChoice*>(p.apvts.getParameter(choiceIds[i]));
        c.box.addItemList(param->choices, 1);
        c.box.setWantsKeyboardFocus(false);  // PC キーボードの入力を鍵盤に残す
        addAndMakeVisible(c.box);
        c.attachment = std::make_unique<ComboAttachment>(p.apvts, choiceIds[i], c.box);
        c.label.setText(choiceNames[i], juce::dontSendNotification);
        c.label.setJustificationType(juce::Justification::centredRight);
        addAndMakeVisible(c.label);
    }

    // Body ごとの形 (同じ場所に 1 つだけ出す)
    {
        const char* shapeIds[] = {"plateshape", "drumshape", "barprofile", "rodshape", "combshape", "rebarshape", "springshape"};
        for (size_t i = 0; i < shapes.size(); ++i) {
            auto& c = shapes[i];
            auto* param = dynamic_cast<juce::AudioParameterChoice*>(p.apvts.getParameter(shapeIds[i]));
            c.box.addItemList(param->choices, 1);
            c.box.setWantsKeyboardFocus(false);
            addChildComponent(c.box);
            c.attachment = std::make_unique<ComboAttachment>(p.apvts, shapeIds[i], c.box);
            c.label.setText("Shape", juce::dontSendNotification);
            c.label.setJustificationType(juce::Justification::centredRight);
            addChildComponent(c.label);
        }
    }

    const char* ids[] = {"shape", "hardness", "decay", "width", "volume"};
    const char* names[] = {"Morph", "Hardness", "Decay", "Width", "Volume"};
    for (int i = 0; i < int(knobs.size()); ++i) {
        auto& k = knobs[size_t(i)];
        k.slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        k.slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 56, 16);
        k.slider.setWantsKeyboardFocus(false);
        addAndMakeVisible(k.slider);
        k.attachment = std::make_unique<SliderAttachment>(p.apvts, ids[i], k.slider);
        k.label.setText(names[i], juce::dontSendNotification);
        k.label.setJustificationType(juce::Justification::centred);
        addAndMakeVisible(k.label);
    }
    // ユニゾン (AD-6 と同じ。共通の帯の右)
    {
        const char* uids[] = {"unison", "unidetune", "unispread"};
        const char* unames[] = {"Unison", "Detune", "Spread"};
        for (size_t i = 0; i < uniKnobs.size(); ++i) {
            auto& k = uniKnobs[i];
            k.slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            k.slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 56, 16);
            k.slider.setWantsKeyboardFocus(false);
            addAndMakeVisible(k.slider);
            k.attachment = std::make_unique<SliderAttachment>(p.apvts, uids[i], k.slider);
            k.label.setText(unames[i], juce::dontSendNotification);
            k.label.setJustificationType(juce::Justification::centred);
            addAndMakeVisible(k.label);
        }
    }
    // Morph の下に、今の Surface での意味 (Bend・Tension・Undercut)
    morphCaption.setJustificationType(juce::Justification::centred);
    morphCaption.setFont(juce::FontOptions(11.f));
    morphCaption.setColour(juce::Label::textColourId, juce::Colours::white.withAlpha(0.55f));
    morphCaption.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(morphCaption);

    {
        const char* mids[] = {"envamount", "envattack", "envdecay", "lforate", "lfodepth"};
        const char* mnames[] = {"Env amount", "Env attack", "Env decay", "LFO rate", "LFO depth"};
        for (int i = 0; i < 5; ++i) {
            auto& k = modKnobs[size_t(i)];
            k.slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            k.slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 64, 16);
            k.slider.setWantsKeyboardFocus(false);
            addAndMakeVisible(k.slider);
            k.attachment = std::make_unique<SliderAttachment>(p.apvts, mids[i], k.slider);
            k.label.setText(mnames[i], juce::dontSendNotification);
            k.label.setJustificationType(juce::Justification::centred);
            addAndMakeVisible(k.label);
        }
        modKnobs[2].slider.textFromValueFunction = [](double v) {
            return v >= bz16::Engine::kEnvHold - 1e-3 ? juce::String("Hold") : juce::String(v, 2) + " s";
        };
        modKnobs[1].slider.textFromValueFunction = [](double v) { return juce::String(v, 2) + " s"; };
        modKnobs[3].slider.textFromValueFunction = [](double v) { return juce::String(v, 2) + " Hz"; };
        for (int i : {1, 2, 3}) modKnobs[size_t(i)].slider.updateText();
        const char* sids[] = {"tensionbend", "air", "kettle", "shell", "shelltune", "snare", "releasemute", "bendrange", "lowbright", "pin", "scrape"};
        const char* snames[] = {"Tension bend", "Air", "Kettle", "Shell", "Shell tune", "Snare", "Release mute", "Bend range", "Low bright", "Pin noise", "Scrape"};
        for (int i = 0; i < int(strikeKnobs.size()); ++i) {
            auto& k = strikeKnobs[size_t(i)];
            k.slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            k.slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 64, 16);
            k.slider.setWantsKeyboardFocus(false);
            addAndMakeVisible(k.slider);
            k.attachment = std::make_unique<SliderAttachment>(p.apvts, sids[i], k.slider);
            k.label.setText(snames[i], juce::dontSendNotification);
            k.label.setJustificationType(juce::Justification::centred);
            addAndMakeVisible(k.label);
        }
        strikeTitle.setColour(juce::Label::textColourId, juce::Colours::white.withAlpha(0.6f));
        addAndMakeVisible(strikeTitle);
        modTitle.setColour(juce::Label::textColourId, juce::Colours::white.withAlpha(0.6f));
        addAndMakeVisible(modTitle);
    }

    for (auto* b : {&saveButton, &loadButton}) {
        b->setWantsKeyboardFocus(false);
        addAndMakeVisible(*b);
    }
    saveButton.onClick = [this] { savePreset(); };
    {
        const auto& fp = p.factoryPresets();
        juce::String cat;  // 名前の "Category - " ごとに見出しを入れる (並びはファイル名の番号の順)
        for (int i = 0; i < fp.size(); ++i) {
            const auto c = fp[i].name.upToFirstOccurrenceOf(" - ", false, false);
            if (c != cat) factoryBox.addSectionHeading(cat = c);
            factoryBox.addItem(fp[i].name, i + 1);
        }
        factoryBox.setTextWhenNothingSelected("Factory...");
        factoryBox.setWantsKeyboardFocus(false);
        factoryBox.onChange = [this] {
            const int id = factoryBox.getSelectedId();
            if (id <= 0) return;
            const auto err = proc.loadFactoryPreset(id - 1);
            if (err.isNotEmpty()) juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "BZ-16", err);
            keyboard.grabKeyboardFocus();
        };
        addAndMakeVisible(factoryBox);
    }
    loadButton.onClick = [this] { loadPreset(); };

    pcKeyLabel.setText("PC Key", juce::dontSendNotification);
    pcKeyLabel.setJustificationType(juce::Justification::centred);
    pcKeyLabel.setFont(juce::FontOptions(12.f));
    addAndMakeVisible(pcKeyLabel);
    for (int oct = PlayKeyboard::kMinOctave; oct <= PlayKeyboard::kMaxOctave; ++oct)
        pcKeyBox.addItem("Z = C" + juce::String(oct - 1), oct);  // ノート60 は C4
    pcKeyBox.setWantsKeyboardFocus(false);
    pcKeyBox.onChange = [this] { setPcKeyOctave(pcKeyBox.getSelectedId()); };
    addAndMakeVisible(pcKeyBox);

    {
        auto setup = [this](juce::Slider& s, juce::Label& l, const char* name, std::atomic<float>& target) {
            s.setSliderStyle(juce::Slider::LinearVertical);
            s.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
            s.setRange(0.0, 1.0);
            s.setValue(target.load(), juce::dontSendNotification);
            s.setWantsKeyboardFocus(false);
            s.onValueChange = [&s, &target] { target.store(float(s.getValue())); };
            addAndMakeVisible(s);
            l.setText(name, juce::dontSendNotification);
            l.setJustificationType(juce::Justification::centred);
            l.setFont(juce::FontOptions(11.f));
            addAndMakeVisible(l);
        };
        setup(bendSlider, bendLabel, "Bend", p.pitchWheel);
        bendSlider.setRange(-1.0, 1.0);
        bendSlider.setScrollWheelEnabled(false);  // ホイールで動かすと真ん中に戻らない
        bendSlider.setValue(0.0, juce::dontSendNotification);
        bendSlider.onDragEnd = [this] { bendSlider.setValue(0.0, juce::sendNotificationSync); };
        setup(wheelSlider, wheelLabel, "Wheel", p.wheel);
        setup(pressSlider, pressLabel, "Press", p.channelPressure);
    }

    keyboard.setOctaveForMiddleC(4);     // ノート60 を C4 と表示
    keyboard.setAvailableRange(PlayKeyboard::kLowest, PlayKeyboard::kHighest);
    keyboard.setLowestVisibleKey(PlayKeyboard::kLowest);
    keyboard.setScrollButtonsVisible(false);
    keyboard.setColour(juce::MidiKeyboardComponent::keyDownOverlayColourId, juce::Colour(0xff42a5d8).withAlpha(0.7f));
    keyboard.setColour(juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, juce::Colour(0xff42a5d8).withAlpha(0.25f));
    keyboard.setVelocity(0.8f, true);    // クリックした高さで強さが変わる (下ほど強い)
    addAndMakeVisible(keyboard);
    setPcKeyOctave(proc.pcKeyOctave.load());

    aboutButton.setWantsKeyboardFocus(false);
    aboutButton.onClick = [this] {
        aboutDialog.setBounds(content.getLocalBounds());
        aboutDialog.open();
    };
    addAndMakeVisible(aboutButton);
    addAndMakeVisible(languageSwitch);
    addChildComponent(aboutDialog);

    miniKeyboardButton.setClickingTogglesState(false);
    miniKeyboardButton.setWantsKeyboardFocus(false);
    miniKeyboardButton.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff4f6f9a));
    miniKeyboardButton.onClick = [this] { setMiniKeyboardShown(!proc.miniKeyboardShown.load()); };
    addAndMakeVisible(miniKeyboardButton);

    miniScopeButton.setClickingTogglesState(false);
    miniScopeButton.setWantsKeyboardFocus(false);
    miniScopeButton.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff4f6f9a));
    miniScopeButton.onClick = [this] { setMiniScopeShown(!proc.miniScopeShown.load()); };
    addAndMakeVisible(miniScopeButton);

    // 画面の拡大率 (JA/EN の左)
    for (const int pct : {75, 100, 125, 150, 200})
        scaleBox.addItem(juce::String(pct) + "%", pct);
    scaleBox.onChange = [this] {
        if (const int pct = scaleBox.getSelectedId(); pct > 0) setUiScale(float(pct) / 100.0f);
    };
    scaleBox.setWantsKeyboardFocus(false);
    addAndMakeVisible(scaleBox);

    // ここまでに置いた部品を content へ移す (表示・非表示と重なりの順はそのまま)
    for (auto* c : juce::Array<juce::Component*>(getChildren()))
        content.addChildComponent(c);
    addAndMakeVisible(content);
    setResizable(true, true);  // 右下の角のドラッグ (DAW が受け付ければ、窓の縁でも)

    miniScopeButton.setToggleState(proc.miniScopeShown.load(), juce::dontSendNotification);
    setMiniKeyboardShown(proc.miniKeyboardShown.load());
    setPage(proc.editorPage);
    applyLanguage();
    refreshScaleBox();
    startTimer(200);  // 最初の回で鍵盤へキーボードの入力を向ける。その後は言語の切り替えを見る
}

void BZ16Editor::applyLanguage()
{
    using Lang::tr;
    shownLang = Lang::version();
    shapeTab.setTooltip(tr("Shape で選んだ形を見る。Custom ならここで描く", "View the shape selected in Shape; draw it here when Shape is Custom"));
    modTab.setTooltip(tr("音ごとの Morph の変化（エンベロープと LFO）", "Morph modulation per note (envelope and LFO)"));
    positionTab.setTooltip(tr("打点・収音点の位置", "Strike and pickup positions"));
    arpTab.setTooltip(tr("アルペジエーター（押さえた和音を並びにして鳴らす）。On の間は橙色", "Arpeggiator (plays the held chord as a pattern). Orange while it is on"));
    scopeTab.setTooltip(tr("波形とスペクトルを大きく表示（2D、または過去 3 秒の 3D）", "Show the waveform and spectrum large, in 2D or 3D (the last 3 seconds)"));
    fxTab.setTooltip(tr("出口のエフェクト（Drive・Chorus・Flanger・Delay・Reverb）", "Output effects (drive, chorus, flanger, delay and reverb)"));
    fxTitle.setText(tr("エフェクトは Volume の後に、左から順にかかります。FX を外すと全部を素通しにします（FX はプリセットに保存しません）",
                       "The effects follow Volume, left to right. Turn FX off to bypass them all (FX is not saved in presets)"),
                    juce::dontSendNotification);
    fxEnable.setTooltip(tr("全部のエフェクトをまとめて On / Off（比べるとき用。プリセットには保存しません）",
                           "Turns all effects on or off at once, for comparing (not saved in presets)"));
    {
        const std::array<std::pair<const char*, const char*>, 5> onTips {{
            {"ドライブ: 音を歪ませます。強い音ほどつぶれ、余韻は持ち上がります", "Drive: distorts the sound. Loud hits are squashed and the ringing is brought up"},
            {"コーラス: 少し遅らせて揺らした音を重ね、音を広げます", "Chorus: adds a slightly delayed, wavering copy to widen the sound"},
            {"フランジャー: ごく短い遅れを揺らし、うなるような山谷を付けます", "Flanger: sweeps a very short delay for a whooshing comb-filter sound"},
            {"ディレイ: 音を遅らせて繰り返します（やまびこ）", "Delay: repeats the sound after a delay (echo)"},
            {"リバーブ: 部屋やホールの残響を加えます", "Reverb: adds the reverberation of a room or hall"},
        }};
        for (size_t s = 0; s < fx.size(); ++s) fx[s].on.setTooltip(tr(onTips[s].first, onTips[s].second));
        auto tip = [&](size_t s, size_t k, const char* ja, const char* en) { fx[s].knobs[k]->slider.setTooltip(tr(ja, en)); };
        tip(0, 0, "歪みの深さ。Volume や打つ強さでも変わります（大きい音ほど歪む）", "Amount of distortion. It also depends on Volume and velocity (louder sounds distort more)");
        tip(0, 1, "歪ませた音の高音を削る（低いほどこもった音に）", "Cuts the highs of the distorted sound (lower values sound duller)");
        tip(0, 2, "歪ませた音の大きさ", "Level of the distorted sound");
        tip(0, 3, "歪ませた音を混ぜる量（100% で歪ませた音だけ）", "How much distorted sound to mix in (100% is distorted only)");
        tip(1, 0, "揺れの速さ", "Speed of the wavering");
        tip(1, 1, "揺れの深さ（遅れを最大 ±5 ms 動かす）", "Depth of the wavering (moves the delay by up to ±5 ms)");
        tip(1, 2, "揺らした音を混ぜる量（50% でいちばん強く効く）", "How much of the wavering copy to mix in (strongest at 50%)");
        tip(2, 0, "うねりの速さ", "Speed of the sweep");
        tip(2, 1, "うねりの深さ（遅れを Manual の 0.1〜1.9 倍に動かす）", "Depth of the sweep (moves the delay between 0.1 and 1.9 times Manual)");
        tip(2, 2, "基準の遅れ。短いほど山谷の間隔が広く、高い音域で効きます", "Centre delay. Shorter values space the notches wider, higher up the spectrum");
        tip(2, 3, "返りの量。大きいほどクセが強くなります。マイナスにすると山谷が入れ替わり、うつろな響きに",
               "Amount fed back. Higher values sound more resonant; negative values swap peaks and notches for a hollow sound");
        tip(2, 4, "フランジャーの音を混ぜる量（50% で山谷がいちばん深い）", "How much flanged sound to mix in (deepest notches at 50%)");
        tip(3, 0, "遅れの長さ（Sync が Off のとき）", "Delay time (when Sync is Off)");
        tip(3, 1, "繰り返しの量", "How much is repeated");
        tip(3, 2, "繰り返しの高音を削る（低いほどこもった音に）", "Cuts the highs of the repeats (lower values sound duller)");
        tip(3, 3, "ディレイの音を混ぜる量", "How much delayed sound to mix in");
        tip(4, 0, "残響が始まるまでの時間", "Time before the reverberation starts");
        tip(4, 1, "部屋の大きさ", "Size of the room");
        tip(4, 2, "残響が −60 dB まで減る時間", "Time for the reverberation to fall by 60 dB");
        tip(4, 3, "残響の高音の減り（低いほど早く高音が消える）", "How fast the highs of the reverberation fade (lower values fade faster)");
        tip(4, 4, "残響に入れる音の低音を削る", "Cuts the lows that go into the reverb");
        tip(4, 5, "残響の左右の広がり", "Stereo width of the reverberation");
        tip(4, 6, "残響を混ぜる量", "How much reverberation to mix in");
    }
    delaySync.setTooltip(tr("DAW のテンポに合わせた長さ（拍）。Off なら Time の長さ。D は付点、T は 3 連符",
                            "Delay length in beats of the DAW tempo. Off uses Time. D is dotted, T is triplet"));
    delayPingPong.setTooltip(tr("繰り返しを左右に交互に返します", "Bounces the repeats between left and right"));
    for (auto& b : autoGain)
        b.setTooltip(tr("かけて下がった音量を自動で補います（約 2 秒の平均。うねりの上下は残ります）。Off なら補いません",
                        "Makes up the level lost by the effect (averaged over about 2 s, so the sweep still rises and falls). Off: no make-up"));
    choices[0].box.setTooltip(tr("鳴らす物。Plate: 金属の板（Shape で曲げる形を選ぶ）。Drum: 縁を固定した膜（Morph は張力）。"
                                 "Bar: まっすぐな長方形の棒（Morph は裏の削り）。Rod: 曲がった丸い棒（形は Shape）。Gong: 大きな丸い板（鍵盤で大きさが変わる。Morph は Bloom）。Comb: オルゴールの櫛（箱は Shape、Morph は歯先のおもり）。Rebar: 鉄筋の束（本数は Shape、Morph は結束のきつさ）。Spring: コイルばね（大きさは Shape、Morph は拾い方）",
                                 "What is played. Plate: a metal plate (Shape selects the bent shape). Drum: a membrane with a clamped edge (Morph is the tension). "
                                 "Bar: a straight rectangular bar (Morph is the undercut). Rod: a bent round rod (shape set by Shape). Gong: a large round plate (the key sets its size; Morph is the bloom). Comb: the comb of a music box (Shape is the box, Morph the weight at the tips). Rebar: a bundle of reinforcing bars (Shape is the number of rods, Morph how tightly they are tied). Spring: a coil spring (Shape is its size, Morph how it is picked up)"));
    uniKnobs[0].slider.setTooltip(tr("1 音に重ねる声の数。同時に鳴らせる 16 声のうちからこの数ずつ使います（Unison 4 なら同時に 4 音まで）",
                                     "Number of voices stacked per note. Each note uses this many of the 16 voices (Unison 4 allows 4 notes at once)"));
    uniKnobs[1].slider.setTooltip(tr("重ねた声の音程の開き（セント、両端の差の半分）。鳴っている音にもかかります",
                                     "Pitch spread of the stacked voices (cents, half the difference between the outermost). Also affects notes already playing"));
    uniKnobs[2].slider.setTooltip(tr("重ねた声の左右の広がり", "Stereo spread of the stacked voices"));
    knobs[0].slider.setTooltip(tr("変形の量（0〜1）。Body によって意味が変わります（下に表示）。Plate: 平らな板から選んだ形への曲げ。Drum: 膜の張力。Bar: 裏の削り。Rod: 効きません。Gong: Bloom（強く叩いたときに高い音がふくらむ度合い）。Comb: 歯先のおもり（倍音が高く離れる）。Rebar: 結束のきつさ。Spring: 拾い方（0 端のコンタクトマイク、1 鉄板の響き）",
                                  "Amount of morph (0 to 1). Its meaning depends on Body (shown below the knob). Plate: bending from a flat plate to the selected shape. Drum: membrane tension. Bar: undercut. Rod: no effect. Gong: bloom (how much the highs swell after a hard hit). Comb: weight at the tips of the teeth (moves the overtones up and apart). Rebar: how tightly the bundle is tied. Spring: how it is picked up (0 contact microphone at the ends, 1 steel sheet)"));
    shapes[0].box.setTooltip(tr("板の形。Dome・Saddle・Gutter・Free: Morph で平らな板からこの形へ曲げる。Custom: Shape ページで描いた高さと輪郭",
                                "Plate shape. Dome, Saddle, Gutter, Free: Morph bends a flat plate into this shape. Custom: the heights and outline drawn on the Shape page"));
    shapes[1].box.setTooltip(tr("膜の輪郭。Standard: 角の丸い正方形。Custom: Shape ページで描いた輪郭（計算し直す）",
                                "Drum outline. Standard: a rounded square. Custom: the outline drawn on the Shape page (recomputed)"));
    shapes[3].box.setTooltip(tr("Rod の形（鋼の丸い棒、長さ 60cm）。Straight: まっすぐ。Fork: U 字（音叉）。Triangle: 三角形（トライアングル）。Helix: らせん。Wire: 自由に曲げた針金。Custom: Shape ページで曲げ・ねじれを描いた形。"
                               "音程はいちばん低いモードを鍵盤に合わせ、形で倍音の並びが変わります",
                               "Rod shape (round steel rod, 60 cm long). Straight. Fork: a U bend (tuning fork). Triangle. Helix: a coil. Wire: a freely bent wire. Custom: the bend and twist drawn on the Shape page. "
                               "The lowest mode is tuned to the key; the shape changes the overtone series"));
    shapes[2].box.setTooltip(tr("Bar の裏の削り。Standard: 標準の削り（Morph 1 で 1:4.23:10.0）。Custom: Shape ページで描いた削り（Morph 0 は削らない棒、1 で描いた形）",
                                 "Undercut of the Bar. Standard: the built-in undercut (1:4.23:10.0 at Morph 1). Custom: the undercut drawn on the Shape page (Morph 0: uncut bar, 1: the drawn profile)"));
    choices[1].box.setTooltip(tr("板の縁（Plate だけ）。Free: 縁が自由に動く。Clamped: 縁を枠に固定（曲げると音程が大きく上がる。描いた形は計算し直す）",
                                 "Plate edge (Plate only). Free: the edge moves freely. Clamped: the edge is fixed to a frame (bending raises the pitch a lot; the custom shape is recomputed)"));
    modTitle.setText(tr("Morph modulation（音ごと）: 打鍵ごとに、エンベロープと LFO で Morph が動きます。Morph つまみとモジュレーションホイールの分に足されます",
                        "Morph modulation (per note): Morph moves on each note by an envelope and an LFO, added to the Morph knob and the mod wheel"),
                     juce::dontSendNotification);
    strikeTitle.setText(tr("ドラムヘッド・離鍵・ピッチベンド・マレットの低音・ピンの音・こする", "Drum, release, pitch bend, mallet lows, pin noise and scrape"), juce::dontSendNotification);
    strikeKnobs[0].slider.setTooltip(tr("Drumhead のマレット: 叩いた直後に膜の張力が増えて上がる音程（強さ 1 のとき、半音）。揺れが減ると鍵盤の音程に戻ります。弱く叩くほど小さく（強さの 2 乗）",
                                        "Drumhead with a mallet: how far the pitch rises right after a hit, as the membrane tension grows (semitones at velocity 1). It falls back to the key pitch as the vibration dies away; softer hits bend less (velocity squared)"));
    strikeKnobs[1].slider.setTooltip(tr("Drumhead のまわりの空気。1 で本物の太鼓の膜の重さ。膜が空気を押すので、膜全体が同じ向きに動くモードほど音程が下がり、早く消えます。"
                                        "倍音の並びが整い、金属的な響きが減ります。いちばん低いモードを鍵盤の音程に合わせ直します",
                                        "Air around the Drumhead. 1 is the weight of a real drum skin. The skin pushes the air, so modes that move the whole skin "
                                        "the same way drop in pitch and die away fastest. The partials line up better and sound less metallic. The lowest mode is re-tuned to the key"));
    strikeKnobs[2].slider.setTooltip(tr("Drumhead の閉じた胴（ケトル）の中の空気。膜が胴の中の空気を押し縮めると押し返されるので、膜全体が同じ向きに動くモードほど音程が上がります。"
                                        "左右が逆に動くモードは変わりません。1 は深さ 10 cm の胴（大きいほど浅い胴）。いちばん低いモードを鍵盤の音程に合わせ直します",
                                        "Air inside a closed Drumhead shell (kettle). The skin squeezes the air inside and it pushes back, so modes that move the whole skin "
                                        "the same way rise in pitch; modes whose halves move oppositely do not change. 1 is a 10 cm deep shell (higher = shallower). The lowest mode is re-tuned to the key"));
    strikeKnobs[3].slider.setTooltip(tr("Drumhead の胴（木や金属の筒）の鳴り。膜が胴の中の空気を押す動きで、胴の共鳴（3 つ）が鳴ります。高さは鍵盤の音程に合わせて動きます",
                                        "Ring of the Drumhead shell (a wooden or metal tube). The head pumping the air inside drives three shell resonances, which follow the key"));
    strikeKnobs[4].slider.setTooltip(tr("胴の共鳴の高さ（半音）。3 つの共鳴をまとめて上下します",
                                        "Pitch of the shell resonances (semitones). Moves all three together"));
    strikeKnobs[5].slider.setTooltip(tr("Drumhead の響き線（スネア）。膜の下の線が、強く叩くと膜から離れてぶつかり「ザッ」と鳴ります。弱く叩くとほとんど鳴りません。"
                                        "数値は線の重さ。打鍵のときの値で鳴ります",
                                        "Snare wires under the Drumhead. Hit hard and the wires leave the head and slap back, adding a buzz; soft hits barely rattle. "
                                        "The value is the weight of the wires, taken when the key is played"));
    strikeKnobs[6].slider.setTooltip(tr("鍵盤を離したら響きを止めます（手で押さえるように）。数値は止まるまでの時間。Off なら鳴り続けます。全部の Body で効きます",
                                        "Stops the ring when the key is released, like a hand on the plate. The value is the time to die away. Off: it keeps ringing. Works with every Body"));
    strikeKnobs[7].slider.setTooltip(tr("ピッチベンドを端まで動かしたときの音程の幅（半音）。鳴っている音全部にかかります。Off なら効きません",
                                        "Pitch range of the pitch bend wheel at its ends (semitones). Affects all sounding notes. Off: no effect"));
    strikeKnobs[9].slider.setTooltip(tr("オルゴール（Comb）のピンが歯に触れる「チッ」という音。Off 以外では、弾くのが 0.01 秒遅れます",
                                        "The tick of the pin touching the tooth of the music box (Comb). Unless Off, the pluck comes 0.01 s later"));
    strikeKnobs[10].slider.setTooltip(tr("コイルばね（Spring）を叩く代わりに、棒で端から端までこすります。数値はこする時間。鍵盤を離すと途中でやめます。Off なら叩きます",
                                         "Drags a rod along the spring (Spring) from end to end instead of striking it. The value is how long it takes; releasing the key stops it. Off: strike"));
    shapes[6].box.setTooltip(tr("ばねの大きさ。Small: 細く巻き数が多い。Medium: 中くらい。Large: 太く重い",
                                "The size of the spring. Small: thin, with many turns. Medium: in between. Large: thick and heavy"));
    shapes[4].box.setTooltip(tr("オルゴールの箱。Hand crank: 小さな手回し。Tabletop: 机に置いた手回し。Wooden: 木箱。Grand: 大きな箱（余韻が長い）。Teeth only: 歯だけ",
                                "The box of the music box. Hand crank: a tiny movement. Tabletop: the same on a table. Wooden: a wooden box. Grand: a large box (longer ring). Teeth only: no box"));
    strikeKnobs[8].slider.setTooltip(tr("マレットの低音の明るさ。Off では、低い音ほどマレットが長く当たり、こもった音になります。上げると C4 より低い音で当たる時間が短くなり、1 で C4 と同じになります。"
                                        "C4 以上の音には効きません",
                                        "Brightness of low mallet notes. At Off the mallet stays in contact longer on lower notes, so they sound duller. Raising it shortens the contact below C4; at 1 it is the same as at C4. "
                                        "No effect at C4 and above"));
    bendSlider.setTooltip(tr("ピッチベンド: 離すと真ん中に戻ります。幅は Modulation ページの Bend range",
                             "Pitch bend: springs back to the centre when released. The range is Bend range on the Modulation page"));
    saveButton.setTooltip(tr("全部の設定と描いた形をファイルに保存します", "Save all settings and the custom shape to a file"));
    loadButton.setTooltip(tr("設定と描いた形をファイルから読み込みます", "Load settings and the custom shape from a file"));
    factoryBox.setTooltip(tr("工場出荷のプリセット", "Factory presets"));
    scaleBox.setTooltip(tr("画面の大きさ（右下の角のドラッグでも変えられます）", "Window size (you can also drag the bottom-right corner)"));
    aboutButton.setTooltip(tr("版・使っている部品・プリセットのフォルダー", "Version, components and preset folder"));
    wheelSlider.setTooltip(tr("モジュレーションホイール: Morph を、つまみの値から 1 まで動かします",
                              "Mod wheel: moves Morph from the knob value up to 1"));
    pressSlider.setTooltip(tr("アフタータッチ（鍵盤の押し込み）: 押している間 Morph を 1 へ寄せます。鍵ごとのアフタータッチなら、その鍵の音だけ",
                              "Aftertouch (pressing into the key): moves Morph towards 1 while pressed. With polyphonic aftertouch, only the pressed key"));
    miniKeyboardButton.setTooltip(tr("画面下の鍵盤を表示（隠しても PC キーボードで弾けます。← → でオクターブ）",
                                     "Show the keyboard at the bottom (the PC keyboard plays even when hidden; Left / Right: octave)"));
    miniScopeButton.setTooltip(tr("画面下に波形とスペクトルを常に表示", "Always show the waveform and spectrum at the bottom"));
    pcKeyBox.setTooltip(tr("PC キーボードの Z のキーで鳴る音（← → キーでも 1 オクターブずつ変わります）。Z の列と、1 オクターブ上の Q の列で弾けます。音が出ないときは、先に鍵盤をクリックしてください",
                           "The note of the Z key on the PC keyboard (Left / Right also move it by an octave). Play with the Z row, and the Q row an octave higher. If the keys do not play, click the keyboard first"));
    shapeView.applyLanguage();
    gongView.applyLanguage();
    combView.applyLanguage();
    rebarView.applyLanguage();
    springView.applyLanguage();
    positionView.applyLanguage();
    arpView.applyLanguage();
    scopeView.applyLanguage();
    aboutDialog.applyLanguage();
    languageSwitch.repaint();
}

bool BZ16Editor::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey && aboutDialog.isVisible()) {
        aboutDialog.close();
        return true;
    }
    // ← → で PC キーボードのオクターブを上下 (鍵盤を隠していても)
    if (!aboutDialog.isVisible() && (key == juce::KeyPress::leftKey || key == juce::KeyPress::rightKey)) {
        setPcKeyOctave(proc.pcKeyOctave.load() + (key == juce::KeyPress::rightKey ? 1 : -1));
        return true;
    }
    return false;
}

// 鍵盤を隠しても、高さ 0 で残してキー入力を受け続ける (PC キーボードで弾けるように)。窓の高さも変える
void BZ16Editor::setMiniKeyboardShown(bool shown)
{
    proc.miniKeyboardShown = shown;
    miniKeyboardButton.setToggleState(shown, juce::dontSendNotification);
    for (juce::Component* c : std::initializer_list<juce::Component*> {&pcKeyLabel, &pcKeyBox, &bendSlider, &bendLabel, &wheelSlider, &wheelLabel, &pressSlider, &pressLabel})
        c->setVisible(shown);
    updateWindowSize();
}

// Scope ページでは隠し、Scope の表示を下へ広げる (AD-6 と同じ)
void BZ16Editor::setMiniScopeShown(bool shown)
{
    proc.miniScopeShown = shown;
    miniScopeButton.setToggleState(shown, juce::dontSendNotification);
    miniScope.setVisible(shown && page != 4);
    updateWindowSize();
}

int BZ16Editor::baseHeight() const
{
    return kFullHeight - (proc.miniKeyboardShown.load() ? 0 : kKeysH) + (proc.miniScopeShown.load() ? kMiniScopeH : 0);
}

// 画面に収まる大きさまで (ウィンドウのある画面。まだ画面に出ていなければメイン画面)
float BZ16Editor::maxScale() const
{
    float m = kMaxScale;
    const auto& displays = juce::Desktop::getInstance().getDisplays();
    const auto* d = getPeer() != nullptr ? displays.getDisplayForRect(getScreenBounds()) : nullptr;
    if (d == nullptr) d = displays.getPrimaryDisplay();
    if (d != nullptr) m = juce::jmin(m, float(d->userBounds.getWidth()) / float(kWidth), float(d->userBounds.getHeight()) / float(baseHeight()));
    return juce::jmax(kMinScale, m);
}

void BZ16Editor::setUiScale(float scale)
{
    uiScale = juce::jlimit(kMinScale, maxScale(), scale);
    updateWindowSize();
    refreshScaleBox();
}

void BZ16Editor::refreshScaleBox()
{
    const int pct = juce::roundToInt(uiScale * 100.0f);
    for (int i = 0; i < scaleBox.getNumItems(); ++i)
        scaleBox.setItemEnabled(scaleBox.getItemId(i), float(scaleBox.getItemId(i)) / 100.0f <= maxScale() + 0.001f);
    if (scaleBox.indexOfItemId(pct) >= 0)
        scaleBox.setSelectedId(pct, juce::dontSendNotification);
    else
        scaleBox.setText(juce::String(pct) + "%", juce::dontSendNotification);  // 角のドラッグで決めた半端な大きさ
}

void BZ16Editor::updateWindowSize()
{
    // 制限を変える途中で一時的に違う大きさになっても、拡大率は変えない
    const float target = uiScale;
    {
        const juce::ScopedValueSetter<bool> busy(settingSize, true);
        const int h = baseHeight();
        const float maxS = juce::jmax(target, maxScale());
        setResizeLimits(juce::roundToInt(kWidth * kMinScale), juce::roundToInt(h * kMinScale),
                        juce::roundToInt(kWidth * maxS), juce::roundToInt(h * maxS));
        if (auto* c = getConstrainer()) c->setFixedAspectRatio(double(kWidth) / double(h));
        uiScale = target;
        setSize(juce::roundToInt(kWidth * target), juce::roundToInt(h * target));
        resized();
    }
    keyboard.grabKeyboardFocus();
}

BZ16Editor::~BZ16Editor()
{
    stopTimer();
    if (std::abs(uiScale - savedScale) > 0.0005f)  // 変えてすぐ閉じたときも覚える
        AppSettings::setString("uiScale", juce::String(uiScale, 3));
}

void BZ16Editor::setPage(int p)
{
    page = p == 0 ? 3 : juce::jlimit(1, 6, p);  // 0 は廃止した Main
    proc.editorPage = page;
    const bool mod = page == 2;
    for (auto& k : modKnobs) { k.slider.setVisible(mod); k.label.setVisible(mod); }
    for (auto& k : strikeKnobs) { k.slider.setVisible(mod); k.label.setVisible(mod); }
    modTitle.setVisible(mod);
    strikeTitle.setVisible(mod);
    {
        const bool f = page == 5;
        for (auto& s : fx) {
            s.on.setVisible(f);
            for (auto& k : s.knobs) { k->slider.setVisible(f); k->label.setVisible(f); }
        }
        for (juce::Component* c : std::initializer_list<juce::Component*> {&fxEnable, &fxTitle, &delaySync, &delaySyncLabel, &delayPingPong,
                                                                           &autoGain[0], &autoGain[1]})
            c->setVisible(f);
        repaint();  // 区画の枠
    }
    showShapePage();
    positionView.setVisible(page == 3);
    arpView.setVisible(page == 6);
    scopeView.setVisible(page == 4);
    miniScope.setVisible(proc.miniScopeShown.load() && page != 4);
    miniScopeButton.setEnabled(page != 4);
    resized();  // Scope ページでは Mini Scope の分も Scope に使う
    shapeTab.setToggleState(page == 1, juce::dontSendNotification);
    modTab.setToggleState(mod, juce::dontSendNotification);
    positionTab.setToggleState(page == 3, juce::dontSendNotification);
    scopeTab.setToggleState(page == 4, juce::dontSendNotification);
    arpTab.setToggleState(page == 6, juce::dontSendNotification);
    fxTab.setToggleState(page == 5, juce::dontSendNotification);
    keyboard.grabKeyboardFocus();
}

void BZ16Editor::showShapePage()
{
    const int surf = proc.surfaceIndex();
    const bool rod = bz16::isRodSurface(surf), gong = surf == bz16::kGongSurface, comb = surf == bz16::kCombSurface, rebar = surf == bz16::kRebarSurface, spring = surf == bz16::kSpringSurface;
    shapeView.setVisible(page == 1 && !rod && !gong && !comb && !rebar && !spring);
    springView.setVisible(page == 1 && spring);
    rebarView.setVisible(page == 1 && rebar);
    rodView.setVisible(page == 1 && rod);
    gongView.setVisible(page == 1 && gong);
    combView.setVisible(page == 1 && comb);
}

void BZ16Editor::timerCallback()
{
    if (focusPending) {
        focusPending = false;
        keyboard.grabKeyboardFocus();
    }
    if (Lang::version() != shownLang) applyLanguage();  // 他のインスタンスで切り替えた場合も
    // 拡大率は、変わってから 1 秒ほど落ち着いたら settings.xml に覚える (ドラッグ中に何度も書かない)
    if (std::abs(uiScale - savedScale) > 0.0005f) {
        if (++scaleSaveTicks >= 5) {
            AppSettings::setString("uiScale", juce::String(uiScale, 3));
            savedScale = uiScale;
            scaleSaveTicks = 0;
            refreshScaleBox();
        }
    } else
        scaleSaveTicks = 0;
    {  // 今の設定で効かない項目は灰色に: Drum だけのつまみ、Unison 1 の Detune・Spread など
        const int surf = proc.surfaceIndex();
        const bool drum = surf == bz16::kDrumSurface;
        // Shape の場所には Body ごとの形を出す。Edge は Plate だけ (Drum は常に固定、Bar・Rod は両端自由)。Rod は形が固定で Morph を使わない
        const bool rod = surf == bz16::kRodSurface, bar = surf == bz16::kBarSurface;
        const int body = int(proc.apvts.getRawParameterValue("body")->load());
        const bool gong = surf == bz16::kGongSurface, comb = surf == bz16::kCombSurface, rebar = surf == bz16::kRebarSurface, spring = surf == bz16::kSpringSurface;
        showShapePage();
        if (shownBody != body) {
            shownBody = body;
            for (size_t i = 0; i < shapes.size(); ++i) {
                const bool mine = body == (i >= 4 ? int(i) + 1 : int(i));  // Gong (4) には形がない
                shapes[i].box.setVisible(mine);
                shapes[i].label.setVisible(mine);
            }
            choices[1].box.setVisible(body == 0);
            choices[1].label.setVisible(body == 0);
        }
        auto setActive = [](juce::Component& box, juce::Component& label, bool on) {
            if (box.isEnabled() == on) return;
            box.setEnabled(on);
            box.setAlpha(on ? 1.f : 0.4f);
            label.setEnabled(on);
            label.setAlpha(on ? 1.f : 0.4f);
        };
        setActive(knobs[0].slider, knobs[0].label, !rod);       // Morph (Rod は形が固定)
        {
            const char* cap = rod ? "" : bar ? "Undercut" : drum ? "Tension" : gong ? "Bloom" : comb ? "Tip weight" : rebar ? "Tightness" : spring ? "Mic - sheet" : "Bend";
            if (morphCaption.getText() != cap) morphCaption.setText(cap, juce::dontSendNotification);
        }
        {
            setActive(uniKnobs[0].slider, uniKnobs[0].label, !gong && !rebar && !spring);  // Gong・Rebar・Spring は 1 鍵で 1 つ
            setActive(strikeKnobs[8].slider, strikeKnobs[8].label, !gong && !comb && !rebar && !spring);  // Low bright (接触時間は別に決まる)
            setActive(strikeKnobs[9].slider, strikeKnobs[9].label, comb);  // Pin noise
            setActive(strikeKnobs[10].slider, strikeKnobs[10].label, spring);  // Scrape
            const bool uni = !gong && !rebar && !spring && proc.apvts.getRawParameterValue("unison")->load() > 1.5f;
            setActive(uniKnobs[1].slider, uniKnobs[1].label, uni);  // Detune・Spread (Unison 2 以上)
            setActive(uniKnobs[2].slider, uniKnobs[2].label, uni);
        }
        setActive(strikeKnobs[0].slider, strikeKnobs[0].label, drum);            // Tension bend (ドラムヘッド)
        setActive(strikeKnobs[1].slider, strikeKnobs[1].label, drum);            // Air (ドラムヘッド)
        setActive(strikeKnobs[2].slider, strikeKnobs[2].label, drum);            // Kettle (ドラムヘッド)
        setActive(strikeKnobs[3].slider, strikeKnobs[3].label, drum);            // Shell (ドラムヘッド)
        setActive(strikeKnobs[4].slider, strikeKnobs[4].label, drum);            // Shell tune (ドラムヘッド)
        setActive(strikeKnobs[5].slider, strikeKnobs[5].label, drum);            // Snare (ドラムヘッド)
        // Effects: Off の区画のつまみ、FX を外したときは全部、Sync を使うときは Time
        const bool all = proc.apvts.getRawParameterValue("fxenable")->load() > 0.5f;
        const bool sync = proc.apvts.getRawParameterValue("delaysync")->load() > 0.5f;
        for (size_t s = 0; s < fx.size(); ++s) {
            const bool on = all && fx[s].on.getToggleState();
            fx[s].on.setAlpha(all ? 1.f : 0.4f);
            for (size_t k = 0; k < fx[s].knobs.size(); ++k)
                setActive(fx[s].knobs[k]->slider, fx[s].knobs[k]->label, on && !(s == kFxDelay && k == 0 && sync));
        }
        const bool delayOn = all && fx[kFxDelay].on.getToggleState();
        setActive(delaySync, delaySyncLabel, delayOn);
        setActive(delayPingPong, delayPingPong, delayOn);
        for (size_t i = 0; i < autoGain.size(); ++i) {
            const bool on = all && fx[kFxChorus + i].on.getToggleState();
            setActive(autoGain[i], autoGain[i], on);
        }
    }
    {  // アルペジエーターが On の間は、タブの名前を橙に
        const auto c = proc.apvts.getRawParameterValue("arp")->load() > 0.5f ? ScopeColours::carrier : juce::Colours::white;
        for (int id : {juce::TextButton::textColourOffId, juce::TextButton::textColourOnId})
            if (arpTab.findColour(id) != c) arpTab.setColour(id, c);
    }
    if (proc.scope3D.load() != scopeView.isView3D()) scopeView.setView3D(proc.scope3D.load());  // プロジェクトを読み込んだとき
    if (proc.pcKeyOctave.load() != keyboard.getPcOctave()) setPcKeyOctave(proc.pcKeyOctave.load());
    if (proc.miniKeyboardShown.load() != miniKeyboardButton.getToggleState())  // プロジェクトを読み込んだとき
        setMiniKeyboardShown(proc.miniKeyboardShown.load());
    if (proc.miniScopeShown.load() != miniScopeButton.getToggleState())
        setMiniScopeShown(proc.miniScopeShown.load());
}

// Save... / Load... で最後に使ったフォルダー (AppSettings)
namespace {
juce::File lastPresetFolder()
{
    const juce::File d(AppSettings::getString("lastPresetFolder"));
    if (d != juce::File {} && d.isDirectory()) return d;
    const auto def = BZ16Processor::presetFolder();
    def.createDirectory();
    return def;
}

void rememberPresetFolder(const juce::File& f)
{
    AppSettings::setString("lastPresetFolder", f.getParentDirectory().getFullPathName());
}
}  // namespace

void BZ16Editor::savePreset()
{
    const auto dir = lastPresetFolder();
    chooser = std::make_unique<juce::FileChooser>(Lang::tr("プリセットを保存", "Save preset"), dir.getChildFile("My preset.bz16"), "*.bz16");  // 中身は JSON のテキスト
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                             | juce::FileBrowserComponent::warnAboutOverwriting,
                         [this](const juce::FileChooser& fc) {
                             auto f = fc.getResult();
                             if (f == juce::File {}) return;
                             if (!f.hasFileExtension("bz16")) f = f.withFileExtension("bz16");
                             const auto err = proc.savePreset(f);
                             if (err.isEmpty()) rememberPresetFolder(f);
                             if (err.isNotEmpty())
                                 juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "BZ-16", err);
                             keyboard.grabKeyboardFocus();
                         });
}

void BZ16Editor::loadPreset()
{
    const auto dir = lastPresetFolder();
    chooser = std::make_unique<juce::FileChooser>(Lang::tr("プリセットを読み込む", "Load preset"), dir, "*.bz16;*.json");  // .json は以前の形式
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                         [this](const juce::FileChooser& fc) {
                             const auto f = fc.getResult();
                             if (!f.existsAsFile()) return;
                             const auto err = proc.loadPreset(f);
                             if (err.isEmpty()) {
                                 rememberPresetFolder(f);
                                 factoryBox.setSelectedId(0, juce::dontSendNotification);  // ファイルから読んだので工場の名前は消す
                             }
                             if (err.isNotEmpty())
                                 juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "BZ-16", err);
                             keyboard.grabKeyboardFocus();
                         });
}

void BZ16Editor::setPcKeyOctave(int octave)
{
    keyboard.setPcOctave(octave);
    proc.pcKeyOctave = keyboard.getPcOctave();
    pcKeyBox.setSelectedId(keyboard.getPcOctave(), juce::dontSendNotification);
    if (isShowing() && !aboutDialog.isVisible()) keyboard.grabKeyboardFocus();
}

void BZ16Editor::paint(juce::Graphics& g) { g.fillAll(juce::Colour(0xff1e2126)); }

void BZ16Editor::paintContent(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xff1e2126));
    g.setColour(juce::Colours::white.withAlpha(0.85f));
    g.setFont(juce::FontOptions(20.f, juce::Font::bold));
    g.drawText("BZ-16", 16, 8, 200, 28, juce::Justification::centredLeft);
    g.setFont(juce::FontOptions(12.f));
    g.setColour(juce::Colours::white.withAlpha(0.5f));
    g.drawText("Etudes ouvertes", 16, 32, 300, 16, juce::Justification::centredLeft);
    // 共通の帯の区切り (板｜マレット｜出力｜ユニゾン)
    g.setColour(juce::Colours::white.withAlpha(0.12f));
    for (int x : groupLines)
        if (x > 0) g.drawVerticalLine(x, float(choices[0].box.getY() - 4), float(choices[0].box.getY() + kStripH - 4));
    if (page == 5)  // Effects の区画の枠
        for (const auto& s : fx) {
            g.setColour(juce::Colours::white.withAlpha(0.04f));
            g.fillRoundedRectangle(s.bounds.toFloat(), 6.f);
            g.setColour(juce::Colours::white.withAlpha(0.14f));
            g.drawRoundedRectangle(s.bounds.toFloat().reduced(0.5f), 6.f, 1.f);
        }
}

void BZ16Editor::resized()
{
    // 角のドラッグや DAW が大きさを変えたときも、幅から拡大率を決め直す
    // (幅が今の拡大率と 1px 程度しか違わないときは変えない。窓の高さだけ変えたときに、丸めで拡大率がずれていかないように)
    if (getWidth() > 0 && !settingSize && std::abs(getWidth() - juce::roundToInt(kWidth * uiScale)) > 1)
        uiScale = juce::jlimit(kMinScale, kMaxScale, float(getWidth()) / float(kWidth));
    proc.uiScale = uiScale;
    content.setTransform(juce::AffineTransform::scale(uiScale));
    content.setBounds(0, 0, kWidth, baseHeight());
    layoutContent();
}

void BZ16Editor::layoutContent()
{
    auto r = content.getLocalBounds().reduced(12);
    {
        auto top = r.removeFromTop(44).removeFromTop(28);
        languageSwitch.setBounds(top.removeFromRight(56).withSizeKeepingCentre(56, 20));
        top.removeFromRight(6);
        scaleBox.setBounds(top.removeFromRight(70));
        top.removeFromRight(6);
        aboutButton.setBounds(top.removeFromRight(60));
        top.removeFromRight(6);
        loadButton.setBounds(top.removeFromRight(68));
        top.removeFromRight(6);
        saveButton.setBounds(top.removeFromRight(68));
        top.removeFromRight(6);
        factoryBox.setBounds(top.removeFromRight(120));
        top.removeFromRight(8);
        miniKeyboardButton.setBounds(top.removeFromRight(110));
        top.removeFromRight(6);
        miniScopeButton.setBounds(top.removeFromRight(90));
        top.removeFromLeft(100);  // タイトル (BZ-16 と小さい Etudes ouvertes)
        for (auto [b, w] : {std::pair {&shapeTab, 70}, std::pair {&modTab, 94}, std::pair {&positionTab, 74}, std::pair {&arpTab, 48}, std::pair {&scopeTab, 60}, std::pair {&fxTab, 68}}) {
            b->setBounds(top.removeFromLeft(w));
            top.removeFromLeft(3);
        }
    }
    r.removeFromTop(6);

    static constexpr int kStripKnobW = 84;
    // 共通の帯: 板 (Surface・Edge・Material・Shape・Decay)｜マレット (Mallet・Hardness)｜出力 (Width・Volume)｜ユニゾン
    {
        auto strip = r.removeFromTop(kStripH);
        r.removeFromTop(8);
        auto comboColumn = [&](std::initializer_list<int> idx) {
            auto col = strip.removeFromLeft(172);
            const int rowH = kStripH / 3;
            if (idx.size() == 1) col.removeFromTop(rowH);  // 1 つだけなら真ん中の段に
            for (int i : idx) {
                auto row = col.removeFromTop(rowH).withSizeKeepingCentre(172, 26);
                juce::Label& label = i < 0 ? shapes[0].label : choices[size_t(i)].label;
                label.setBounds(row.removeFromLeft(62));
                row.removeFromLeft(6);
                if (i >= 0) {
                    choices[size_t(i)].box.setBounds(row.withTrimmedRight(8));
                    continue;
                }
                // Body ごとの形 (-1)。Plate のときは右に Edge
                for (auto& c : shapes) {
                    c.label.setBounds(label.getBounds());
                    c.box.setBounds(row.withTrimmedRight(8));
                }
                auto edge = juce::Rectangle<int>(row.getRight(), row.getY(), kEdgeW, row.getHeight());
                choices[1].label.setBounds(edge.removeFromLeft(36));
                edge.removeFromLeft(4);
                choices[1].box.setBounds(edge.withTrimmedRight(8));
            }
        };
        auto knob = [&](int i) {
            auto c = strip.removeFromLeft(kStripKnobW).reduced(1, 0);
            knobs[size_t(i)].label.setBounds(c.removeFromTop(16));
            if (i == 0) morphCaption.setBounds(c.removeFromBottom(13));
            knobs[size_t(i)].slider.setBounds(c);
        };
        auto gap = [&](int line) {
            strip.removeFromLeft(8);
            groupLines[size_t(line)] = strip.getX();
            strip.removeFromLeft(10);
        };
        comboColumn({0, -1, 3});
        strip.removeFromLeft(kEdgeW);  // Edge (Shape の右)
        knob(0);
        knob(2);
        gap(0);
        comboColumn({2});
        knob(1);
        gap(1);
        knob(3);
        knob(4);
        gap(2);
        for (auto& k : uniKnobs) {
            auto c = strip.removeFromLeft(kStripKnobW).reduced(1, 0);
            k.label.setBounds(c.removeFromTop(16));
            k.slider.setBounds(c);
        }
    }

    // 下: 鍵盤 (どのページでも出す)。Mini Keyboard を隠したら、鍵盤は高さ 0 で残す (キー入力は受ける)
    if (!proc.miniKeyboardShown.load()) {
        keyboard.setBounds(0, content.getHeight() + 10, r.getWidth(), 1);  // 窓の外 (見えないが、キー入力は受ける)
    } else {
        // 左から PC Key・Bend / Wheel / Press・鍵盤
        auto bottom = r.removeFromBottom(kKeyboardH);
        r.removeFromBottom(6);
        auto pc = bottom.removeFromLeft(80);
        pcKeyLabel.setBounds(pc.withTrimmedTop(6).withHeight(18));
        pcKeyBox.setBounds(pc.withTrimmedTop(26).withHeight(26));
        bottom.removeFromLeft(8);
        for (auto [s, l] : {std::pair {&bendSlider, &bendLabel}, std::pair {&wheelSlider, &wheelLabel}, std::pair {&pressSlider, &pressLabel}}) {
            auto c = bottom.removeFromLeft(40);
            l->setBounds(c.removeFromBottom(16));
            s->setBounds(c);
            bottom.removeFromLeft(4);
        }
        bottom.removeFromLeft(4);
        keyboard.setBounds(bottom);
        keyboard.setKeyWidth(float(bottom.getWidth()) / float(PlayKeyboard::kNumWhiteKeys));
    }

    // ページと鍵盤の行の間: Mini Scope (Scope ページでは隠し、その分 Scope を広げる)
    if (proc.miniScopeShown.load()) {
        auto band = r.removeFromBottom(kMiniScopeH);
        miniScope.setBounds(band.removeFromTop(120));
        if (page == 4) r = r.withBottom(band.getBottom());
    }

    aboutDialog.setBounds(content.getLocalBounds());

    // ページの中身 (r)
    positionView.setBounds(r);
    arpView.setBounds(r);
    scopeView.setBounds(r);
    layoutEffects(r);
    shapeView.setBounds(r);
    rodView.setBounds(r);
    gongView.setBounds(r);
    combView.setBounds(r);
    rebarView.setBounds(r);
    springView.setBounds(r);
    {
        // 上の段: 変形量の自動化 (5 つ)、下の段: ドラムヘッドと離鍵 (3 つ)。つまみは共通の帯と同じ大きさ
        auto m = r;
        const int w = 104;
        modTitle.setBounds(m.removeFromTop(20).reduced(6, 0));
        m.removeFromTop(4);
        auto row1 = m.removeFromTop(kStripH);
        for (auto& k : modKnobs) {
            auto c = row1.removeFromLeft(w).reduced(6, 0);
            k.label.setBounds(c.removeFromTop(16));
            k.slider.setBounds(c);
        }
        m.removeFromTop(12);
        strikeTitle.setBounds(m.removeFromTop(20).reduced(6, 0));
        m.removeFromTop(4);
        auto row2 = m.removeFromTop(kStripH);
        for (auto& k : strikeKnobs) {
            auto c = row2.removeFromLeft(w).reduced(6, 0);
            k.label.setBounds(c.removeFromTop(16));
            k.slider.setBounds(c);
        }
    }
}

// Effects ページ: 上に FX と説明、その下に区画を横に並べる (つまみは 2 段。Delay の 2 段目の空きに Sync と Ping-Pong)
void BZ16Editor::layoutEffects(juce::Rectangle<int> r)
{
    constexpr int kKnobW = 80, kRowH = 110, kGap = 14;
    auto head = r.removeFromTop(24);
    fxEnable.setBounds(head.removeFromLeft(60));
    head.removeFromLeft(10);
    fxTitle.setBounds(head);
    r.removeFromTop(6);
    for (size_t s = 0; s < fx.size(); ++s) {
        auto& sec = fx[s];
        auto box = r.removeFromLeft(sec.cols * kKnobW + 16).withHeight(26 + 2 * kRowH + 6);
        r.removeFromLeft(kGap);
        sec.bounds = box;
        auto in = box.reduced(8, 4);
        {
            auto headRow = in.removeFromTop(26);
            const bool ag = s == kFxChorus || s == kFxChorus + 1;
            if (ag) autoGain[s - kFxChorus].setBounds(headRow.removeFromRight(sec.cols > 2 ? 110 : 92));  // Chorus・Flanger: 名前の行の右に Auto Gain
            sec.on.setBounds(headRow.removeFromLeft(120));
        }
        for (int row = 0; row < 2; ++row) {
            auto line = in.removeFromTop(kRowH);
            for (int c = 0; c < sec.cols; ++c) {
                const size_t k = size_t(row * sec.cols + c);
                auto cell = line.removeFromLeft(kKnobW);
                if (k >= sec.knobs.size()) {
                    if (s == kFxDelay && k == sec.knobs.size()) {  // Delay: Sync と Ping-Pong を 2 つ分の幅に
                        auto area = cell.getUnion(line.removeFromLeft(kKnobW)).reduced(4, 0);
                        auto syncRow = area.removeFromTop(16 + 30).withTrimmedTop(16);
                        delaySyncLabel.setBounds(syncRow.removeFromLeft(40));
                        syncRow.removeFromLeft(4);
                        delaySync.setBounds(syncRow.withSizeKeepingCentre(syncRow.getWidth(), 24));
                        area.removeFromTop(8);
                        delayPingPong.setBounds(area.removeFromTop(24).withTrimmedLeft(44));
                    }
                    continue;
                }
                auto c2 = cell.reduced(4, 0);
                sec.knobs[k]->label.setBounds(c2.removeFromTop(16));
                sec.knobs[k]->slider.setBounds(c2.withTrimmedBottom(4));
            }
        }
    }
}
