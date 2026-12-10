// 画面の言語の切り替え (JA | EN)。AD-6 と同じ形
#pragma once
#include "Lang.h"
#include <juce_gui_basics/juce_gui_basics.h>

class LanguageSwitch final : public juce::Component, public juce::SettableTooltipClient {
public:
    LanguageSwitch()
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        setWantsKeyboardFocus(false);
        setTooltip("Language / " + juce::String::fromUTF8("表示の言語"));
    }

    void paint(juce::Graphics& g) override
    {
        const bool ja = Lang::isJapanese();
        auto b = getLocalBounds().toFloat().reduced(0.5f);
        g.setColour(juce::Colours::white.withAlpha(0.3f));
        g.drawRoundedRectangle(b, 4.f, 1.f);
        const auto left = b.withWidth(b.getWidth() * 0.5f), right = b.withTrimmedLeft(b.getWidth() * 0.5f);
        g.setColour(juce::Colour(0xff4f6f9a));
        g.fillRoundedRectangle((ja ? left : right).reduced(1.5f), 3.f);
        g.setFont(juce::FontOptions(11.f, juce::Font::bold));
        g.setColour(juce::Colours::white.withAlpha(ja ? 0.95f : 0.5f));
        g.drawText("JA", left, juce::Justification::centred);
        g.setColour(juce::Colours::white.withAlpha(ja ? 0.5f : 0.95f));
        g.drawText("EN", right, juce::Justification::centred);
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        Lang::set(e.position.x < float(getWidth()) * 0.5f ? Lang::Id::ja : Lang::Id::en);
        repaint();
    }
};
