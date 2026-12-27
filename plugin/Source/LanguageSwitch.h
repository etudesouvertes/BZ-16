// 画面の言語の切り替え (JA | EN)。AD-6 と同じ形
#pragma once
#include "Lang.h"
#include "Theme.h"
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
        Theme::twoWay(g, getLocalBounds().toFloat(), "JA", "EN", Lang::isJapanese() ? 0 : 1, 11.5f);
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        Lang::set(e.position.x < float(getWidth()) * 0.5f ? Lang::Id::ja : Lang::Id::en);
        repaint();
    }
};
