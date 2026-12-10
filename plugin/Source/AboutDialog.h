// About の画面 (エディター全体に重ねて表示)。版・著作権・使っている部品・プリセットのフォルダー。AD-6 の AboutDialog を元にした。
// 本体のライセンスは未定 (2026-12-11 ユーザー決定: 配布前に決める) なので、ライセンスの行とリポジトリへのリンクはまだ入れない。
#pragma once
#include "BrandData.h"
#include "Lang.h"
#include "PluginProcessor.h"
#include <juce_gui_basics/juce_gui_basics.h>

class AboutDialog final : public juce::Component {
public:
    explicit AboutDialog(juce::AudioProcessor::WrapperType type) : wrapperType(type)
    {
        logo = juce::Drawable::createFromImageData(BrandData::etudesouvertesmarkwhite_svg, BrandData::etudesouvertesmarkwhite_svgSize);
        closeButton.setWantsKeyboardFocus(false);
        closeButton.onClick = [this] { close(); };
        addAndMakeVisible(closeButton);
        folderButton.setWantsKeyboardFocus(false);
        folderButton.onClick = [] {
            const auto folder = BZ16Processor::presetFolder();
            folder.createDirectory();
            if (folder.isDirectory()) folder.startAsProcess();
        };
        addAndMakeVisible(folderButton);
        applyLanguage();
    }

    void applyLanguage()
    {
        folderButton.setButtonText(Lang::tr("開く", "Open"));
        resized();
        repaint();
    }

    void open()
    {
        setVisible(true);
        toFront(false);
        repaint();
    }
    void close() { setVisible(false); }

    juce::String versionText() const
    {
        auto s = Lang::tr("版 ", "Version ") + juce::String(JucePlugin_VersionString) + Lang::tr("（プレビュー版）", " (preview)");
        if (wrapperType != juce::AudioProcessor::wrapperType_Undefined)
            s << "  (" << juce::AudioProcessor::getWrapperTypeDescription(wrapperType) << ")";
        return s;
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colours::black.withAlpha(0.55f));
        const auto box = boxBounds().toFloat();
        g.setColour(juce::Colour(0xff2a2e35));
        g.fillRoundedRectangle(box, 8.f);
        g.setColour(juce::Colours::white.withAlpha(0.2f));
        g.drawRoundedRectangle(box.reduced(0.5f), 8.f, 1.f);

        auto r = boxBounds().reduced(20, 16);
        auto head = r.removeFromTop(64);
        if (logo != nullptr) logo->drawWithin(g, head.removeFromLeft(64).toFloat(), juce::RectanglePlacement::centred, 1.f);
        head.removeFromLeft(14);
        g.setColour(juce::Colour(0xffe0893a));
        g.setFont(juce::FontOptions(24.f, juce::Font::bold));
        g.drawText("BZ-16", head.removeFromTop(30), juce::Justification::bottomLeft);
        g.setColour(juce::Colours::white.withAlpha(0.9f));
        g.setFont(juce::FontOptions(13.f));
        g.drawText(versionText(), head.removeFromTop(18), juce::Justification::centredLeft);
        g.setColour(juce::Colours::white.withAlpha(0.55f));
        g.setFont(juce::FontOptions(12.f));
        g.drawText(Lang::tr("ベジェ曲線・曲面で形を決めた金属板のモーダル・シンセサイザー",
                            "Modal synthesizer of metal plates shaped by Bezier curves and surfaces"),
                   head, juce::Justification::centredLeft);

        g.setFont(juce::FontOptions(13.f));
        for (const auto& l : lines) {
            g.setColour(juce::Colours::white.withAlpha(l.dim ? 0.55f : 0.9f));
            g.drawFittedText(l.text, l.area, juce::Justification::topLeft, 4, 1.f);
        }
    }

    void resized() override
    {
        using Lang::tr;
        auto box = boxBounds();
        closeButton.setBounds(box.getRight() - 8 - 26, box.getY() + 8, 26, 24);

        auto r = box.reduced(20, 16);
        r.removeFromTop(64 + 14);
        lines.clear();
        auto add = [&](const juce::String& s, int h, bool dim = false) {
            lines.push_back({r.removeFromTop(h), s, dim});
            r.removeFromTop(6);
        };
        add(juce::String::fromUTF8("© 2026 Études ouvertes"), 18);
        add(tr("プレビュー版です。このプログラムは無保証です。", "This is a preview version. It comes with ABSOLUTELY NO WARRANTY."), 18);
        r.removeFromTop(6);
        add(tr("使っている部品: ", "Components: ") + juce::SystemStats::getJUCEVersion().replace("JUCE v", "JUCE ")
                + tr("、VST3 SDK（MIT）、Eigen 3.4.1・Spectra 1.2.0・CDT 2.1.0（MPL 2.0。一部は BSD・Apache 2.0）。"
                     "詳しくは同梱の THIRD-PARTY.txt",
                     ", VST3 SDK (MIT), Eigen 3.4.1, Spectra 1.2.0 and CDT 2.1.0 (MPL 2.0; some parts BSD or Apache 2.0). "
                     "See THIRD-PARTY.txt in the package"),
            40, true);
        add(tr("Études ouvertes のロゴは、上の部品のライセンスの対象外です。",
               "The Études ouvertes logo is not covered by the licences above."),
            18, true);
        r.removeFromTop(4);
        auto row = r.removeFromTop(24);
        folderButton.setBounds(row.removeFromRight(64));
        row.removeFromRight(8);
        lines.push_back({row.withTrimmedTop(4), tr("プリセットのフォルダー: ", "Preset folder: ") + BZ16Processor::presetFolder().getFullPathName(), true});
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (!boxBounds().contains(e.getPosition())) close();  // 枠の外をクリックしたら閉じる
    }

private:
    juce::AudioProcessor::WrapperType wrapperType;
    std::unique_ptr<juce::Drawable> logo;
    juce::TextButton closeButton {juce::String::fromUTF8("×")}, folderButton;
    struct Line {
        juce::Rectangle<int> area;
        juce::String text;
        bool dim;
    };
    std::vector<Line> lines;

    juce::Rectangle<int> boxBounds() const { return getLocalBounds().withSizeKeepingCentre(580, 300); }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AboutDialog)
};
