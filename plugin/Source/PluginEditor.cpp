#include "PluginEditor.h"

namespace {
constexpr int kStripH = 104;   // 共通の帯 (選択とつまみ)。つまみは以前の Main の約 8 割の大きさ
constexpr int kWidth = 1200, kFullHeight = 470 + kStripH + 8;
constexpr int kKeyboardH = 64;  // 鍵盤の高さ (AD-6 と同じ)
constexpr int kKeysH = 26 + 6 + kKeyboardH + 6;  // 鍵盤の行・鍵盤・その上の隙間 (Mini Keyboard を隠すと、この分だけ窓が低くなる)
constexpr int kMiniScopeH = 120 + 6;     // Mini Scope の帯とその下の隙間 (出すと、この分だけ窓が高くなる)
constexpr int kNumWhiteKeys = 75;         // MIDI の全域 (0〜127) の白鍵の数

}  // namespace

BZ16Editor::BZ16Editor(BZ16Processor& p)
    : AudioProcessorEditor(&p), proc(p),
      keyboard(p.keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard), shapeView(p), positionView(p), scopeView(p.scopeTap), miniScope(p.scopeTap, true),
      aboutDialog(p.wrapperType)
{
    addChildComponent(shapeView);
    addChildComponent(positionView);
    addChildComponent(scopeView);
    addChildComponent(miniScope);
    for (auto* b : {&shapeTab, &modTab, &positionTab, &scopeTab}) {
        b->setClickingTogglesState(false);
        b->setWantsKeyboardFocus(false);
        b->setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff4f6f9a));
        addAndMakeVisible(*b);
    }
    shapeTab.onClick = [this] { setPage(1); };
    modTab.onClick = [this] { setPage(2); };
    positionTab.onClick = [this] { setPage(3); };
    scopeTab.onClick = [this] { setPage(4); };
    const char* choiceIds[] = {"surface", "edge", "exciter", "bowmode", "mallet", "material"};
    const char* choiceNames[] = {"Surface", "Edge", "Exciter", "Bow mode", "Mallet", "Material"};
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

    const char* ids[] = {"shape", "hardness", "pressure", "speed", "decay", "width", "volume"};
    const char* names[] = {"Shape", "Hardness", "Pressure", "Speed", "Decay", "Width", "Volume"};
    for (int i = 0; i < 7; ++i) {
        auto& k = knobs[size_t(i)];
        k.slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        k.slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 64, 16);
        k.slider.setWantsKeyboardFocus(false);
        addAndMakeVisible(k.slider);
        k.attachment = std::make_unique<SliderAttachment>(p.apvts, ids[i], k.slider);
        k.label.setText(names[i], juce::dontSendNotification);
        k.label.setJustificationType(juce::Justification::centred);
        addAndMakeVisible(k.label);
    }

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
        const char* sids[] = {"tensionbend", "air", "kettle", "shell", "shelltune", "snare", "releasemute"};
        const char* snames[] = {"Tension bend", "Air", "Kettle", "Shell", "Shell tune", "Snare", "Release mute"};
        for (int i = 0; i < 7; ++i) {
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
        sustainLabel.setColour(juce::Label::textColourId, juce::Colour(0xffe0a040));
        sustainLabel.setJustificationType(juce::Justification::topLeft);
        sustainLabel.setFont(juce::FontOptions(12.f));
        addAndMakeVisible(sustainLabel);
        addAndMakeVisible(modTitle);
    }

    for (auto* b : {&saveButton, &loadButton}) {
        b->setWantsKeyboardFocus(false);
        addAndMakeVisible(*b);
    }
    saveButton.onClick = [this] { savePreset(); };
    {
        const auto& fp = p.factoryPresets();
        for (int i = 0; i < fp.size(); ++i) factoryBox.addItem(fp[i].name, i + 1);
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

    for (auto* b : {&octDown, &octUp}) {
        b->setWantsKeyboardFocus(false);
        addAndMakeVisible(*b);
    }
    octDown.onClick = [this] { setOctave(octave - 1); };
    octUp.onClick = [this] { setOctave(octave + 1); };
    keysHint.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(keysHint);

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
        setup(wheelSlider, wheelLabel, "Wheel", p.wheel);
        setup(pressSlider, pressLabel, "Press", p.channelPressure);
    }

    keyboard.setOctaveForMiddleC(4);     // ノート60 を C4 と表示
    keyboard.setAvailableRange(0, 127);  // MIDI の全域
    keyboard.setLowestVisibleKey(0);
    keyboard.setVelocity(0.8f, true);    // クリックした高さで強さが変わる (下ほど強い)
    addAndMakeVisible(keyboard);
    setOctave(octave);

    aboutButton.setWantsKeyboardFocus(false);
    aboutButton.onClick = [this] {
        aboutDialog.setBounds(getLocalBounds());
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

    miniScopeButton.setToggleState(proc.miniScopeShown.load(), juce::dontSendNotification);
    setMiniKeyboardShown(proc.miniKeyboardShown.load());
    setPage(proc.editorPage);
    applyLanguage();
    startTimer(200);  // 最初の回で鍵盤へキーボードの入力を向ける。その後は言語の切り替えを見る
}

void BZ16Editor::applyLanguage()
{
    using Lang::tr;
    shownLang = Lang::version();
    shapeTab.setTooltip(tr("描いた形（高さと輪郭）の編集", "Draw the custom shape (height and outline)"));
    modTab.setTooltip(tr("音ごとの形の変化（エンベロープと LFO）", "Shape modulation per note (envelope and LFO)"));
    positionTab.setTooltip(tr("打点・弓・収音点の位置", "Strike, bow and pickup positions"));
    choices[0].box.setTooltip(tr("板の形。Dome・Saddle・Gutter・Free: Shape で曲げる。Custom: 描いた形。Drumhead: 縁を固定した平らな膜で、Shape は張力（0 で固定した板、1 で膜）",
                                 "Plate shape. Dome, Saddle, Gutter, Free: Shape bends the plate. Custom: the drawn shape. Drumhead: a flat membrane with a clamped edge; Shape is the tension (0: clamped plate, 1: membrane)"));
    choices[1].box.setTooltip(tr("板の縁。Free: 縁が自由に動く。Clamped: 縁を枠に固定（曲げると音程が大きく上がる。描いた形は計算し直す）",
                                 "Plate edge. Free: the edge moves freely. Clamped: the edge is fixed to a frame (bending raises the pitch a lot; the custom shape is recomputed)"));
    modTitle.setText(tr("Shape modulation（音ごと）: 打鍵ごとに、エンベロープと LFO で板が曲がります。Shape とモジュレーションホイールの分に足されます",
                        "Shape modulation (per note): the plate bends on each note by an envelope and an LFO, added to Shape and the mod wheel"),
                     juce::dontSendNotification);
    strikeTitle.setText(tr("ドラムヘッドと離鍵", "Drumhead and release"), juce::dontSendNotification);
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
    strikeKnobs[3].slider.setTooltip(tr("Drumhead の胴（木や金属の筒）の鳴り。膜が胴の中の空気を押す動きで、胴の共鳴（3 つ）が鳴ります。高さは鍵盤の音程に合わせて動きます。"
                                        "弓・フィードバックでは控えめ（1/4）",
                                        "Ring of the Drumhead shell (a wooden or metal tube). The head pumping the air inside drives three shell resonances, which follow the key. "
                                        "Quieter (1/4) with the bow or feedback"));
    strikeKnobs[4].slider.setTooltip(tr("胴の共鳴の高さ（半音）。3 つの共鳴をまとめて上下します",
                                        "Pitch of the shell resonances (semitones). Moves all three together"));
    strikeKnobs[5].slider.setTooltip(tr("Drumhead の響き線（スネア）。膜の下の線が、強く叩くと膜から離れてぶつかり「ザッ」と鳴ります。弱く叩くとほとんど鳴りません。"
                                        "数値は線の重さ。打鍵のときの値で鳴ります。弓の Low では線が鳴り続けて持続しにくくなります",
                                        "Snare wires under the Drumhead. Hit hard and the wires leave the head and slap back, adding a buzz; soft hits barely rattle. "
                                        "The value is the weight of the wires, taken when the key is played. With the bow on Low the wires keep rattling and the note may not sustain"));
    strikeKnobs[6].slider.setTooltip(tr("鍵盤を離したら響きを止めます（手で押さえるように）。数値は止まるまでの時間。Off なら鳴り続けます。全部の Surface で効きます",
                                        "Stops the ring when the key is released, like a hand on the plate. The value is the time to die away. Off: it keeps ringing. Works on every surface"));
    saveButton.setTooltip(tr("全部の設定と描いた形をファイルに保存します", "Save all settings and the custom shape to a file"));
    loadButton.setTooltip(tr("設定と描いた形をファイルから読み込みます", "Load settings and the custom shape from a file"));
    factoryBox.setTooltip(tr("工場出荷のプリセット", "Factory presets"));
    aboutButton.setTooltip(tr("版・使っている部品・プリセットのフォルダー", "Version, components and preset folder"));
    wheelSlider.setTooltip(tr("モジュレーションホイール: 板を Shape の形から、いちばん曲がった形まで曲げます",
                              "Mod wheel: bends the plate from Shape towards fully curved"));
    pressSlider.setTooltip(tr("アフタータッチ: 弓圧・弓速・フィードバックの強さ（最大 1.3 倍）",
                              "Aftertouch: bow pressure, bow speed and feedback strength (up to x1.3)"));
    miniKeyboardButton.setTooltip(tr("画面下の鍵盤を表示（隠しても PC キーボードで弾けます。← → でオクターブ）",
                                     "Show the keyboard at the bottom (the PC keyboard plays even when hidden; Left / Right: octave)"));
    miniScopeButton.setTooltip(tr("画面下に波形とスペクトルを常に表示", "Always show the waveform and spectrum at the bottom"));
    updateKeysHint();
    shapeView.applyLanguage();
    positionView.applyLanguage();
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
        setOctave(octave + (key == juce::KeyPress::rightKey ? 1 : -1));
        return true;
    }
    return false;
}

// 鍵盤を隠しても、高さ 0 で残してキー入力を受け続ける (PC キーボードで弾けるように)。窓の高さも変える
void BZ16Editor::setMiniKeyboardShown(bool shown)
{
    proc.miniKeyboardShown = shown;
    miniKeyboardButton.setToggleState(shown, juce::dontSendNotification);
    for (juce::Component* c : std::initializer_list<juce::Component*> {&octDown, &octUp, &keysHint, &wheelSlider, &wheelLabel, &pressSlider, &pressLabel})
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

void BZ16Editor::updateWindowSize()
{
    const int h = kFullHeight - (proc.miniKeyboardShown.load() ? 0 : kKeysH) + (proc.miniScopeShown.load() ? kMiniScopeH : 0);
    if (getHeight() != h || getWidth() != kWidth) setSize(kWidth, h);
    else resized();
    keyboard.grabKeyboardFocus();
}

BZ16Editor::~BZ16Editor() { stopTimer(); }

void BZ16Editor::setPage(int p)
{
    page = p == 0 ? 3 : juce::jlimit(1, 4, p);  // 0 は廃止した Main
    proc.editorPage = page;
    const bool mod = page == 2;
    for (auto& k : modKnobs) { k.slider.setVisible(mod); k.label.setVisible(mod); }
    for (auto& k : strikeKnobs) { k.slider.setVisible(mod); k.label.setVisible(mod); }
    modTitle.setVisible(mod);
    strikeTitle.setVisible(mod);
    shapeView.setVisible(page == 1);
    positionView.setVisible(page == 3);
    scopeView.setVisible(page == 4);
    miniScope.setVisible(proc.miniScopeShown.load() && page != 4);
    miniScopeButton.setEnabled(page != 4);
    resized();  // Scope ページでは Mini Scope の分も Scope に使う
    shapeTab.setToggleState(page == 1, juce::dontSendNotification);
    modTab.setToggleState(mod, juce::dontSendNotification);
    positionTab.setToggleState(page == 3, juce::dontSendNotification);
    scopeTab.setToggleState(page == 4, juce::dontSendNotification);
    keyboard.grabKeyboardFocus();
}

void BZ16Editor::timerCallback()
{
    if (focusPending) {
        focusPending = false;
        keyboard.grabKeyboardFocus();
    }
    if (Lang::version() != shownLang) applyLanguage();  // 他のインスタンスで切り替えた場合も
    {
        const auto t = sustainNotice.poll(proc);
        if (sustainLabel.getText() != t) sustainLabel.setText(t, juce::dontSendNotification);
    }
    {  // 今の設定で効かない項目は灰色に: ドラムヘッドの Edge (縁は常に固定)、Exciter ごとに使わない項目
        const bool drum = int(proc.apvts.getRawParameterValue("surface")->load()) == bz16::kDrumSurface;
        const int ex = int(proc.apvts.getRawParameterValue("exciter")->load());
        const bool mallet = ex == int(bz16::Exciter::Mallet), bow = ex == int(bz16::Exciter::Bow);
        auto setActive = [](juce::Component& box, juce::Component& label, bool on) {
            if (box.isEnabled() == on) return;
            box.setEnabled(on);
            box.setAlpha(on ? 1.f : 0.4f);
            label.setEnabled(on);
            label.setAlpha(on ? 1.f : 0.4f);
        };
        setActive(choices[1].box, choices[1].label, !drum);
        setActive(choices[4].box, choices[4].label, mallet);     // Mallet
        setActive(knobs[1].slider, knobs[1].label, mallet);      // Hardness
        setActive(choices[3].box, choices[3].label, !mallet);    // Bow mode (弓・フィードバック)
        setActive(knobs[2].slider, knobs[2].label, !mallet);     // Pressure (弓圧・フィードバックの強さ)
        setActive(knobs[3].slider, knobs[3].label, bow);         // Speed (弓速。フィードバックでは使わない)
        setActive(strikeKnobs[0].slider, strikeKnobs[0].label, mallet && drum);  // Tension bend (ドラムヘッドのマレット)
        setActive(strikeKnobs[1].slider, strikeKnobs[1].label, drum);            // Air (ドラムヘッド)
        setActive(strikeKnobs[2].slider, strikeKnobs[2].label, drum);            // Kettle (ドラムヘッド)
        setActive(strikeKnobs[3].slider, strikeKnobs[3].label, drum);            // Shell (ドラムヘッド)
        setActive(strikeKnobs[4].slider, strikeKnobs[4].label, drum);            // Shell tune (ドラムヘッド)
        setActive(strikeKnobs[5].slider, strikeKnobs[5].label, drum);            // Snare (ドラムヘッド)
    }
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
    chooser = std::make_unique<juce::FileChooser>(Lang::tr("プリセットを保存", "Save preset"), dir.getChildFile("My preset.json"), "*.json");
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                             | juce::FileBrowserComponent::warnAboutOverwriting,
                         [this](const juce::FileChooser& fc) {
                             auto f = fc.getResult();
                             if (f == juce::File {}) return;
                             if (!f.hasFileExtension("json")) f = f.withFileExtension("json");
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
    chooser = std::make_unique<juce::FileChooser>(Lang::tr("プリセットを読み込む", "Load preset"), dir, "*.json");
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

void BZ16Editor::setOctave(int baseOctave)
{
    octave = juce::jlimit(0, 10, baseOctave);  // A の音 = octave×12 (MIDI の全域)
    keyboard.setKeyPressBaseOctave(octave);
    updateKeysHint();
    keyboard.grabKeyboardFocus();
}

void BZ16Editor::updateKeysHint()
{
    const auto low = juce::MidiMessage::getMidiNoteName(octave * 12, true, true, 4);
    keysHint.setText(Lang::tr("PC のキー: A W S E D F T G Y H U J K O L P ;   (A = ", "PC keys: A W S E D F T G Y H U J K O L P ;   (A = ") + low
                         + Lang::tr(")   音が出ないときは、先に鍵盤をクリックしてください。", ")   Click the keyboard first if keys do not play."),
                     juce::dontSendNotification);
}

void BZ16Editor::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xff1e2126));
    g.setColour(juce::Colours::white.withAlpha(0.85f));
    g.setFont(juce::FontOptions(20.f, juce::Font::bold));
    g.drawText("BZ-16", 16, 8, 200, 28, juce::Justification::centredLeft);
    g.setFont(juce::FontOptions(12.f));
    g.setColour(juce::Colours::white.withAlpha(0.5f));
    g.drawText("Etudes ouvertes - prototype", 16, 32, 300, 16, juce::Justification::centredLeft);
    // 共通の帯の区切り (板｜励振｜出力)
    g.setColour(juce::Colours::white.withAlpha(0.12f));
    for (int x : groupLines)
        if (x > 0) g.drawVerticalLine(x, float(choices[0].box.getY() - 4), float(choices[0].box.getY() + kStripH - 4));
}

void BZ16Editor::resized()
{
    auto r = getLocalBounds().reduced(12);
    {
        auto top = r.removeFromTop(44).removeFromTop(28);
        languageSwitch.setBounds(top.removeFromRight(56).withSizeKeepingCentre(56, 20));
        top.removeFromRight(8);
        aboutButton.setBounds(top.removeFromRight(60));
        top.removeFromRight(6);
        loadButton.setBounds(top.removeFromRight(68));
        top.removeFromRight(6);
        saveButton.setBounds(top.removeFromRight(68));
        top.removeFromRight(6);
        factoryBox.setBounds(top.removeFromRight(150));
        top.removeFromRight(8);
        miniKeyboardButton.setBounds(top.removeFromRight(110));
        top.removeFromRight(6);
        miniScopeButton.setBounds(top.removeFromRight(90));
        top.removeFromLeft(168);
        for (auto [b, w] : {std::pair {&shapeTab, 60}, std::pair {&modTab, 94}, std::pair {&positionTab, 74}, std::pair {&scopeTab, 60}}) {
            b->setBounds(top.removeFromLeft(w));
            top.removeFromLeft(3);
        }
    }
    r.removeFromTop(6);

    // 共通の帯: 板 (Surface・Edge・Material・Shape・Decay)｜励振 (Exciter・Mallet・Bow mode・Hardness・Pressure・Speed)｜出力 (Width・Volume)｜持続しなかった知らせ
    {
        auto strip = r.removeFromTop(kStripH);
        r.removeFromTop(8);
        auto comboColumn = [&](std::initializer_list<int> idx) {
            auto col = strip.removeFromLeft(196);
            const int rowH = kStripH / 3;
            for (int i : idx) {
                auto row = col.removeFromTop(rowH).withSizeKeepingCentre(196, 26);
                choices[size_t(i)].label.setBounds(row.removeFromLeft(72));
                row.removeFromLeft(6);
                choices[size_t(i)].box.setBounds(row.withTrimmedRight(8));
            }
        };
        auto knob = [&](int i) {
            auto c = strip.removeFromLeft(80).reduced(4, 0);
            knobs[size_t(i)].label.setBounds(c.removeFromTop(16));
            knobs[size_t(i)].slider.setBounds(c);
        };
        auto gap = [&](int line) {
            strip.removeFromLeft(8);
            groupLines[size_t(line)] = strip.getX();
            strip.removeFromLeft(10);
        };
        comboColumn({0, 1, 5});
        knob(0);
        knob(4);
        gap(0);
        comboColumn({2, 4, 3});
        knob(1);
        knob(2);
        knob(3);
        gap(1);
        knob(5);
        knob(6);
        strip.removeFromLeft(12);
        sustainLabel.setBounds(strip);
    }

    // 下: 鍵盤の行と鍵盤 (どのページでも出す)。Mini Keyboard を隠したら、鍵盤は高さ 0 で残す (キー入力は受ける)
    if (!proc.miniKeyboardShown.load()) {
        keyboard.setBounds(0, getHeight() + 10, r.getWidth(), 1);  // 窓の外 (見えないが、キー入力は受ける)
    } else {
        auto bottom = r.removeFromBottom(26 + 6 + kKeyboardH);
        r.removeFromBottom(6);
        auto row = bottom.removeFromTop(26);
        octDown.setBounds(row.removeFromLeft(60));
        row.removeFromLeft(6);
        octUp.setBounds(row.removeFromLeft(60));
        row.removeFromLeft(10);
        keysHint.setBounds(row);
        bottom.removeFromTop(6);
        for (auto [s, l] : {std::pair {&wheelSlider, &wheelLabel}, std::pair {&pressSlider, &pressLabel}}) {
            auto c = bottom.removeFromLeft(40);
            l->setBounds(c.removeFromBottom(16));
            s->setBounds(c);
            bottom.removeFromLeft(4);
        }
        bottom.removeFromLeft(4);
        keyboard.setBounds(bottom);
        // MIDI の全域 (0〜127、白鍵 75) が幅いっぱいに収まるように
        keyboard.setScrollButtonsVisible(false);
        keyboard.setLowestVisibleKey(0);
        keyboard.setKeyWidth(float(bottom.getWidth()) / float(kNumWhiteKeys));
    }

    // ページと鍵盤の行の間: Mini Scope (Scope ページでは隠し、その分 Scope を広げる)
    if (proc.miniScopeShown.load()) {
        auto band = r.removeFromBottom(kMiniScopeH);
        miniScope.setBounds(band.removeFromTop(120));
        if (page == 4) r = r.withBottom(band.getBottom());
    }

    aboutDialog.setBounds(getLocalBounds());

    // ページの中身 (r)
    positionView.setBounds(r);
    scopeView.setBounds(r);
    shapeView.setBounds(r);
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
