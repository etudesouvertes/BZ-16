// About の画面 (エディター全体に重ねて表示)。版・著作権とライセンス (AGPLv3 の「適切な法的告知」)・リンク・使っている部品・
// プリセットのフォルダー。AD-6 の AboutDialog を元にした。ライセンスは AD-6 と同じ AGPLv3 (2026-12-13 ユーザー決定)
#pragma once
#include "Theme.h"
#include "BrandData.h"
#include "Lang.h"
#include "PluginProcessor.h"
#include <juce_gui_basics/juce_gui_basics.h>

class AboutDialog final : public juce::Component {
public:
    static constexpr const char* kRepoUrl = "https://github.com/etudesouvertes/BZ-16";
    static constexpr const char* kLicenseUrl = "https://www.gnu.org/licenses/agpl-3.0.html";

    explicit AboutDialog(juce::AudioProcessor::WrapperType type) : wrapperType(type)
    {
        logo = juce::Drawable::createFromImageData(BrandData::etudesouvertesmarkwhite_svg, BrandData::etudesouvertesmarkwhite_svgSize);
        closeButton.setWantsKeyboardFocus(false);
        closeButton.onClick = [this] { close(); };
        addAndMakeVisible(closeButton);
        for (auto* l : {&repoLink, &licenseLink}) {
            l->setColour(juce::HyperlinkButton::textColourId, juce::Colour(0xffee8a3c));
            l->setWantsKeyboardFocus(false);
            addAndMakeVisible(*l);
        }
        repoLink.setURL(juce::URL(kRepoUrl));
        licenseLink.setURL(juce::URL(kLicenseUrl));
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
        for (auto* l : {&repoLink, &licenseLink}) l->setFont(Theme::text(14.f), false, juce::Justification::centredLeft);
        repoLink.setButtonText(Lang::tr("ソースコード・不具合の報告（GitHub）", "Source code and bug reports (GitHub)"));
        licenseLink.setButtonText(Lang::tr("GNU AGPL v3 の全文", "Full text of the GNU AGPL v3"));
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
        g.setColour(Theme::readout);
        g.fillRoundedRectangle(box, 8.f);
        g.setColour(juce::Colours::white.withAlpha(0.2f));
        g.drawRoundedRectangle(box.reduced(0.5f), 8.f, 1.f);

        auto r = boxBounds().reduced(20, 16);
        auto head = r.removeFromTop(64);
        if (logo != nullptr) logo->drawWithin(g, head.removeFromLeft(64).toFloat(), juce::RectanglePlacement::centred, 1.f);
        head.removeFromLeft(14);
        g.setColour(juce::Colour(0xffee8a3c));
        g.setFont(juce::FontOptions(24.f, juce::Font::bold));
        g.drawText("BZ-16", head.removeFromTop(30), juce::Justification::bottomLeft);
        g.setColour(juce::Colours::white.withAlpha(0.9f));
        g.setFont(Theme::text(13.f));
        g.drawText(versionText(), head.removeFromTop(18), juce::Justification::centredLeft);
        g.setColour(juce::Colours::white.withAlpha(0.55f));
        g.setFont(Theme::text(12.f));
        g.drawText(Lang::tr("ベジェ曲線・曲面で形を決めた金属板のモーダル・シンセサイザー",
                            "Modal synthesizer of metal plates shaped by Bezier curves and surfaces"),
                   head, juce::Justification::centredLeft);

        g.setFont(Theme::text(13.f));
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
        add(tr("このプログラムはフリーソフトウェアです。GNU Affero General Public License v3 の条件のもとで、"
               "再配布や改変ができます。このプログラムは無保証です。",
               "This program is free software: you can redistribute it and/or modify it under the terms of "
               "the GNU Affero General Public License v3. It comes with ABSOLUTELY NO WARRANTY."),
            36);
        repoLink.setBounds(r.removeFromTop(20).withWidth(r.getWidth()));
        licenseLink.setBounds(r.removeFromTop(20).withWidth(r.getWidth()));
        repoLink.changeWidthToFitText();
        licenseLink.changeWidthToFitText();
        r.removeFromTop(8);
        add(tr("使っている部品: ", "Components: ") + juce::SystemStats::getJUCEVersion().replace("JUCE v", "JUCE ")
                + tr("（AGPLv3）、VST3 SDK（MIT）、Eigen 3.4.1・Spectra 1.2.0・CDT 2.1.0（MPL 2.0。一部は BSD・Apache 2.0）。"
                     "詳しくは同梱の THIRD-PARTY.txt",
                     " (AGPLv3), VST3 SDK (MIT), Eigen 3.4.1, Spectra 1.2.0 and CDT 2.1.0 (MPL 2.0; some parts BSD or Apache 2.0). "
                     "See THIRD-PARTY.txt in the package"),
            40, true);
        add(tr("Études ouvertes のロゴは AGPLv3 の対象外です。", "The Études ouvertes logo is not covered by the AGPLv3."),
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
    juce::HyperlinkButton repoLink, licenseLink;
    struct Line {
        juce::Rectangle<int> area;
        juce::String text;
        bool dim;
    };
    std::vector<Line> lines;

    juce::Rectangle<int> boxBounds() const { return getLocalBounds().withSizeKeepingCentre(580, 320); }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AboutDialog)
};
