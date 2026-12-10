#include "PluginEditor.h"

BZ16Editor::BZ16Editor(BZ16Processor& p)
    : AudioProcessorEditor(&p), proc(p),
      keyboard(p.keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard), shapeView(p), surfacePreview(p), positionView(p)
{
    addChildComponent(shapeView);
    addChildComponent(surfacePreview);
    addChildComponent(positionView);
    for (auto* b : {&mainTab, &shapeTab, &modTab, &positionTab}) {
        b->setClickingTogglesState(false);
        b->setWantsKeyboardFocus(false);
        b->setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff4f6f9a));
        addAndMakeVisible(*b);
    }
    mainTab.onClick = [this] { setPage(0); };
    shapeTab.onClick = [this] { setPage(1); };
    modTab.onClick = [this] { setPage(2); };
    positionTab.onClick = [this] { setPage(3); };
    shapeTab.setTooltip("Draw the custom shape (height and outline)");
    modTab.setTooltip("Shape modulation per note (envelope and LFO)");
    positionTab.setTooltip("Strike, bow and pickup positions");
    const char* choiceIds[] = {"surface", "exciter", "bowmode", "mallet", "material"};
    const char* choiceNames[] = {"Surface", "Exciter", "Bow mode", "Mallet", "Material"};
    for (int i = 0; i < 5; ++i) {
        auto& c = choices[size_t(i)];
        auto* param = dynamic_cast<juce::AudioParameterChoice*>(p.apvts.getParameter(choiceIds[i]));
        c.box.addItemList(param->choices, 1);
        c.box.setWantsKeyboardFocus(false);  // PC キーボードの入力を鍵盤に残す
        addAndMakeVisible(c.box);
        c.attachment = std::make_unique<ComboAttachment>(p.apvts, choiceIds[i], c.box);
        c.label.setText(choiceNames[i], juce::dontSendNotification);
        c.label.setJustificationType(juce::Justification::centred);
        addAndMakeVisible(c.label);
    }

    const char* ids[] = {"shape", "hardness", "pressure", "speed", "decay", "width", "volume"};
    const char* names[] = {"Shape", "Hardness", "Pressure", "Speed", "Decay", "Width", "Volume"};
    for (int i = 0; i < 7; ++i) {
        auto& k = knobs[size_t(i)];
        k.slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        k.slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 18);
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
            k.slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 18);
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
        modTitle.setText("Shape modulation (per note): the plate bends on each note by an envelope and an LFO, added to Shape and the mod wheel", juce::dontSendNotification);
        modTitle.setColour(juce::Label::textColourId, juce::Colours::white.withAlpha(0.6f));
        addAndMakeVisible(modTitle);
    }

    for (auto* b : {&saveButton, &loadButton}) {
        b->setWantsKeyboardFocus(false);
        addAndMakeVisible(*b);
    }
    saveButton.setTooltip("Save all settings and the custom shape to a file");
    loadButton.setTooltip("Load settings and the custom shape from a file");
    saveButton.onClick = [this] { savePreset(); };
    {
        const auto& fp = p.factoryPresets();
        for (int i = 0; i < fp.size(); ++i) factoryBox.addItem(fp[i].name, i + 1);
        factoryBox.setTextWhenNothingSelected("Factory...");
        factoryBox.setTooltip("Factory presets");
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
        auto setup = [this](juce::Slider& s, juce::Label& l, const char* name, const char* tip, std::atomic<float>& target) {
            s.setSliderStyle(juce::Slider::LinearVertical);
            s.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
            s.setRange(0.0, 1.0);
            s.setValue(target.load(), juce::dontSendNotification);
            s.setWantsKeyboardFocus(false);
            s.setTooltip(tip);
            s.onValueChange = [&s, &target] { target.store(float(s.getValue())); };
            addAndMakeVisible(s);
            l.setText(name, juce::dontSendNotification);
            l.setJustificationType(juce::Justification::centred);
            l.setFont(juce::FontOptions(11.f));
            addAndMakeVisible(l);
        };
        setup(wheelSlider, wheelLabel, "Wheel", "Mod wheel: bends the plate from Shape towards fully curved", p.wheel);
        setup(pressSlider, pressLabel, "Press", "Aftertouch: bow pressure and speed (up to x1.3)", p.channelPressure);
    }

    keyboard.setOctaveForMiddleC(4);     // ノート60 を C4 と表示
    keyboard.setAvailableRange(24, 108);
    keyboard.setLowestVisibleKey(36);
    keyboard.setVelocity(0.8f, true);    // クリックした高さで強さが変わる (下ほど強い)
    addAndMakeVisible(keyboard);
    setOctave(octave);

    setSize(1140, 540);
    setPage(proc.editorPage);
    startTimer(400);  // 開いた直後に鍵盤へキーボードの入力を向ける
}

BZ16Editor::~BZ16Editor() { stopTimer(); }

void BZ16Editor::setPage(int p)
{
    page = juce::jlimit(0, 3, p);
    proc.editorPage = page;
    const bool main = page == 0, mod = page == 2;
    for (auto& c : choices) { c.box.setVisible(main); c.label.setVisible(main); }
    for (auto& k : knobs) { k.slider.setVisible(main); k.label.setVisible(main); }
    for (auto& k : modKnobs) { k.slider.setVisible(mod); k.label.setVisible(mod); }
    modTitle.setVisible(mod);
    shapeView.setVisible(page == 1);
    surfacePreview.setVisible(main);
    positionView.setVisible(page == 3);
    mainTab.setToggleState(main, juce::dontSendNotification);
    shapeTab.setToggleState(page == 1, juce::dontSendNotification);
    modTab.setToggleState(mod, juce::dontSendNotification);
    positionTab.setToggleState(page == 3, juce::dontSendNotification);
    keyboard.grabKeyboardFocus();
}

void BZ16Editor::timerCallback()
{
    stopTimer();
    keyboard.grabKeyboardFocus();
}

// Save... / Load... で最後に使ったフォルダー (%APPDATA%\Etudes ouvertes\BZ-16\settings.xml。Standalone と VST3 で共通)
namespace {
std::unique_ptr<juce::PropertiesFile> openSettings()
{
    juce::PropertiesFile::Options o;
    o.applicationName = "settings";
    o.filenameSuffix = "xml";
    o.folderName = "Etudes ouvertes/BZ-16";
    o.osxLibrarySubFolder = "Application Support";
    o.storageFormat = juce::PropertiesFile::storeAsXML;
    return std::make_unique<juce::PropertiesFile>(o);
}

juce::File lastPresetFolder()
{
    const juce::File d(openSettings()->getValue("lastPresetFolder"));
    if (d != juce::File {} && d.isDirectory()) return d;
    const auto def = BZ16Processor::presetFolder();
    def.createDirectory();
    return def;
}

void rememberPresetFolder(const juce::File& f)
{
    auto s = openSettings();
    s->setValue("lastPresetFolder", f.getParentDirectory().getFullPathName());
    s->saveIfNeeded();
}
}  // namespace

void BZ16Editor::savePreset()
{
    const auto dir = lastPresetFolder();
    chooser = std::make_unique<juce::FileChooser>("Save preset", dir.getChildFile("My preset.json"), "*.json");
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
    chooser = std::make_unique<juce::FileChooser>("Load preset", dir, "*.json");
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
    octave = juce::jlimit(2, 8, baseOctave);
    keyboard.setKeyPressBaseOctave(octave);
    const auto low = juce::MidiMessage::getMidiNoteName(octave * 12, true, true, 4);
    keysHint.setText("PC keys: A W S E D F T G Y H U J K O L P ;   (A = " + low + ")   Click the keyboard first if keys do not play.",
                     juce::dontSendNotification);
    keyboard.grabKeyboardFocus();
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
}

void BZ16Editor::resized()
{
    auto r = getLocalBounds().reduced(12);
    {
        auto top = r.removeFromTop(44).removeFromTop(28);
        loadButton.setBounds(top.removeFromRight(80));
        top.removeFromRight(6);
        saveButton.setBounds(top.removeFromRight(80));
        top.removeFromRight(6);
        factoryBox.setBounds(top.removeFromRight(240));
        top.removeFromLeft(200);
        for (auto [b, w] : {std::pair {&mainTab, 70}, std::pair {&shapeTab, 70}, std::pair {&modTab, 104}, std::pair {&positionTab, 84}}) {
            b->setBounds(top.removeFromLeft(w));
            top.removeFromLeft(4);
        }
    }
    r.removeFromTop(6);

    // 下: 鍵盤の行と鍵盤 (どのページでも出す)
    auto bottom = r.removeFromBottom(26 + 6 + 134);
    r.removeFromBottom(6);
    {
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
        // 範囲 (C1〜C8、白鍵 50) が幅いっぱいに収まるように
        keyboard.setScrollButtonsVisible(false);
        keyboard.setLowestVisibleKey(24);
        keyboard.setKeyWidth(float(bottom.getWidth()) / 50.f);
    }

    // ページの中身 (r)
    positionView.setBounds(r);
    shapeView.setBounds(r);
    {
        auto m = r;
        surfacePreview.setBounds(m.removeFromLeft(m.getHeight()));  // 左に正方形の図、選択とつまみは右に
        m.removeFromLeft(8);
        auto choiceRow = m.removeFromTop(52);
        const int cw = choiceRow.getWidth() / int(choices.size());
        for (auto& c : choices) {
            auto a = choiceRow.removeFromLeft(cw).reduced(8, 0);
            c.label.setBounds(a.removeFromTop(20));
            c.box.setBounds(a.removeFromTop(28).withTrimmedTop(2));
        }
        m.removeFromTop(16);
        auto controls = m.removeFromTop(130);
        const int w = controls.getWidth() / int(knobs.size());
        for (auto& k : knobs) {
            auto c = controls.removeFromLeft(w).reduced(6, 0);
            k.label.setBounds(c.removeFromTop(20));
            k.slider.setBounds(c);
        }
    }
    {
        auto m = r;
        modTitle.setBounds(m.removeFromTop(22).reduced(6, 0));
        m.removeFromTop(6);
        auto row2 = m.removeFromTop(130);
        const int w = r.getWidth() / int(knobs.size());
        for (auto& k : modKnobs) {
            auto c = row2.removeFromLeft(w).reduced(6, 0);
            k.label.setBounds(c.removeFromTop(20));
            k.slider.setBounds(c);
        }
    }
}
