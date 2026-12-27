// 画面の見た目: ヘアラインのアルミの筐体。色・地肌・ねじ・黒い窓と、つまみやボタンの描き方をここにまとめる。
// 板の上の文字は ink・inkDim・warn、黒い窓 (well) の中は今までどおり白や明るい色で描く
#pragma once
#include <cmath>
#include "Lang.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace Theme {
inline const juce::Colour ink {0xff1c1f22};      // 板の上の文字
inline const juce::Colour inkDim {0xff25292c};   // 説明など
inline const juce::Colour warn {0xff9c2f00};     // 板の上の知らせ (濃い橙)
inline const juce::Colour accent {0xffe8590c};   // 光っている LED・押した鍵
inline const juce::Colour window {0xff14171a};   // 黒い窓の地
inline const juce::Colour readout {0xff1d2023};  // 選択と値の欄
inline const juce::Colour readoutText {0xfff1f3f4};
inline const juce::Colour edge {0xff70757a};
inline constexpr int kFrame = 20;                // 筐体の縁 (ねじと彫り線の枠)

// 書体は Windows に入っているものを名前で呼ぶ (埋め込まない)。日本語は OS が選ぶ書体で補われる
inline void useSystemFont() { juce::LookAndFeel::getDefaultLookAndFeel().setDefaultSansSerifTypefaceName("Bahnschrift"); }

// 説明の文の書体。日本語の画面では日本語の書体 (英字と同じ大きさに見えるよう少し大きく)
inline juce::Font japanese(float size, bool bold) { return juce::FontOptions("Yu Gothic UI", bold ? "Bold" : "Semibold", size * 1.12f); }
inline juce::Font text(float size, bool bold = false)
{
    return Lang::isJapanese() ? japanese(size, bold) : juce::Font(juce::FontOptions(size, bold ? juce::Font::bold : juce::Font::plain));
}
inline bool hasJapanese(const juce::String& s)
{
    for (auto p = s.getCharPointer(); !p.isEmpty();)
        if (const auto c = p.getAndAdvance(); c >= 0x3000 && c < 0xffe0) return true;
    return false;
}

// 黒い窓: 板をくり抜いた所。上の内側に影、下の縁に光
inline void well(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour fill = window, float corner = 5.f)
{
    g.setColour(juce::Colours::white.withAlpha(0.75f));
    g.drawRoundedRectangle(r.reduced(0.5f).translated(0, 1.f), corner, 1.f);
    g.setColour(fill);
    g.fillRoundedRectangle(r, corner);
    const float h = juce::jmin(6.f, r.getHeight() * 0.3f);
    g.setGradientFill({juce::Colours::black.withAlpha(0.5f), 0, r.getY(), juce::Colours::transparentBlack, 0, r.getY() + h, false});
    g.fillRoundedRectangle(r, corner);
    g.setColour(juce::Colour(0xff55595d));
    g.drawRoundedRectangle(r.reduced(0.5f), corner, 1.f);
}

// 彫り線 (暗い線と光の線)
inline void grooveV(juce::Graphics& g, float x, float y0, float y1)
{
    g.setColour(juce::Colours::black.withAlpha(0.42f));
    g.fillRect(juce::Rectangle<float>(x, y0, 1.f, y1 - y0));
    g.setColour(juce::Colours::white.withAlpha(0.85f));
    g.fillRect(juce::Rectangle<float>(x + 1.f, y0, 1.f, y1 - y0));
}
inline void grooveH(juce::Graphics& g, float y, float x0, float x1)
{
    g.setColour(juce::Colours::black.withAlpha(0.42f));
    g.fillRect(juce::Rectangle<float>(x0, y, x1 - x0, 1.f));
    g.setColour(juce::Colours::white.withAlpha(0.85f));
    g.fillRect(juce::Rectangle<float>(x0, y + 1.f, x1 - x0, 1.f));
}
inline void grooveFrame(juce::Graphics& g, juce::Rectangle<float> r, float corner = 6.f)
{
    g.setColour(juce::Colours::white.withAlpha(0.85f));
    g.drawRoundedRectangle(r.reduced(0.5f).translated(1.f, 1.f), corner, 1.f);
    g.setColour(juce::Colours::black.withAlpha(0.42f));
    g.drawRoundedRectangle(r.reduced(0.5f), corner, 1.f);
}

// 六角穴のねじ
inline void screw(juce::Graphics& g, juce::Point<float> c, float angle)
{
    constexpr float r = 6.f;
    auto circle = [&](float q) { return juce::Rectangle<float>(2 * q, 2 * q).withCentre(c); };
    g.setColour(juce::Colours::black.withAlpha(0.35f));
    g.fillEllipse(circle(r + 1).translated(0.7f, 1.5f));
    g.setGradientFill({juce::Colour(0xfff4f5f5), c.x - r, c.y - r, juce::Colour(0xff83898e), c.x + r, c.y + r, false});
    g.fillEllipse(circle(r));
    g.setColour(edge);
    g.drawEllipse(circle(r), 1.f);
    juce::Path hex;
    hex.addPolygon(c, 6, r * 0.52f, angle);
    g.setColour(juce::Colour(0xff101214));
    g.fillPath(hex);
}

inline void led(juce::Graphics& g, juce::Point<float> c, bool on)
{
    constexpr float r = 3.5f;
    const auto b = juce::Rectangle<float>(2 * r, 2 * r).withCentre(c);
    if (on) {
        g.setGradientFill({accent.withAlpha(0.5f), c.x, c.y, accent.withAlpha(0.f), c.x + 2.3f * r, c.y, true});
        g.fillEllipse(b.expanded(1.3f * r));
    }
    g.setColour(on ? accent : juce::Colour(0xff80868b));
    g.fillEllipse(b);
    g.setColour(on ? juce::Colour(0xffffb787) : juce::Colours::white.withAlpha(0.35f));
    g.fillEllipse(juce::Rectangle<float>(r * 0.8f, r * 0.8f).withCentre(c.translated(-0.8f, -0.9f)));
    g.setColour(juce::Colours::black.withAlpha(0.5f));
    g.drawEllipse(b, 0.8f);
}

// 押せる金属の面 (ボタン)
inline void plate(juce::Graphics& g, juce::Rectangle<float> r, bool pressed, bool over)
{
    constexpr float corner = 4.f;
    if (!pressed) {
        g.setColour(juce::Colours::black.withAlpha(0.22f));
        g.fillRoundedRectangle(r.translated(0, 1.2f), corner);
    }
    const auto top = pressed ? juce::Colour(0xffb3b8bb) : juce::Colour(0xfff3f4f4), bottom = pressed ? juce::Colour(0xffd0d3d5) : juce::Colour(0xffc9cccf);
    g.setGradientFill({over ? top.brighter(0.15f) : top, 0, r.getY(), over ? bottom.brighter(0.15f) : bottom, 0, r.getBottom(), false});
    g.fillRoundedRectangle(r, corner);
    if (pressed) {
        g.setGradientFill({juce::Colours::black.withAlpha(0.28f), 0, r.getY(), juce::Colours::transparentBlack, 0, r.getY() + 5.f, false});
        g.fillRoundedRectangle(r, corner);
    }
    g.setColour(juce::Colour(0xff777d82));
    g.drawRoundedRectangle(r.reduced(0.5f), corner, 1.f);
}

// 2 つから選ぶ小さい切り替え (JA | EN、2D | 3D)。選んでいる側だけ金属の面が出る
inline void twoWay(juce::Graphics& g, juce::Rectangle<float> b, const char* a, const char* c, int selected, float size)
{
    well(g, b.withTrimmedBottom(1.f), readout, 4.f);
    g.setFont(juce::FontOptions(size, juce::Font::bold));
    for (int i = 0; i < 2; ++i) {
        const auto half = b.withTrimmedBottom(1.f).withWidth(b.getWidth() * 0.5f).translated(b.getWidth() * 0.5f * float(i), 0.f);
        if (i == selected) plate(g, half.reduced(2.f), false, false);
        g.setColour(i == selected ? ink : readoutText.withAlpha(0.65f));
        g.drawText(i == 0 ? a : c, half, juce::Justification::centred);
    }
}

// 筐体の地肌。画面の画素に合わせて 1 度だけ作り、大きさが変わったら作り直す
class Metal {
public:
    void draw(juce::Graphics& g, int w, int h)
    {
        const float s = juce::jlimit(0.5f, 4.f, g.getInternalContext().getPhysicalPixelScaleFactor());
        const int pw = juce::jmax(1, juce::roundToInt(float(w) * s)), ph = juce::jmax(1, juce::roundToInt(float(h) * s));
        if (!image.isValid() || image.getWidth() != pw || image.getHeight() != ph) make(pw, ph);
        g.drawImageTransformed(image, juce::AffineTransform::scale(float(w) / float(pw), float(h) / float(ph)));
    }

private:
    juce::Image image;

    void make(int w, int h)
    {
        image = juce::Image(juce::Image::RGB, w, h, false);
        juce::Image::BitmapData px(image, juce::Image::BitmapData::writeOnly);
        juce::Random rnd(16);
        // 斜めにゆるく変わる明るさ (168 度)
        const float stops[] = {0.f, 0.38f, 0.62f, 1.f}, level[] = {228.f, 201.f, 219.f, 184.f};
        const float ax = std::sin(juce::degreesToRadians(168.f)), ay = -std::cos(juce::degreesToRadians(168.f));
        const float len = std::abs(float(w) * ax) + std::abs(float(h) * ay);
        auto shade = [&](float t) {
            t = juce::jlimit(0.f, 1.f, t);
            int i = 0;
            while (i < 2 && t > stops[i + 1]) ++i;
            return level[i] + (level[i + 1] - level[i]) * (t - stops[i]) / (stops[i + 1] - stops[i]);
        };
        const int span = juce::jmax(40, w / 7);  // 筋の濃さが変わる長さ
        for (int y = 0; y < h; ++y) {
            // 横の筋: 行ごとの明るさと、その行の中のゆるいむら
            const float row = (rnd.nextFloat() - 0.5f) * 9.f;
            float a = (rnd.nextFloat() - 0.5f) * 9.f, b = (rnd.nextFloat() - 0.5f) * 9.f;
            int start = -rnd.nextInt(span);
            const float t0 = 0.5f + (-0.5f * float(w) * ax + (float(y) - 0.5f * float(h)) * ay) / len, dt = ax / len;
            for (int x = 0; x < w; ++x) {
                if (x - start >= span) { start += span; a = b; b = (rnd.nextFloat() - 0.5f) * 9.f; }
                const float u = float(x - start) / float(span);
                const float v = shade(t0 + dt * float(x)) + row + a + (b - a) * u;
                auto c = [&](float d) { return juce::uint8(juce::jlimit(0.f, 255.f, v + d)); };
                px.setPixelColour(x, y, juce::Colour(c(-1.f), c(1.f), c(2.f)));
            }
        }
    }
};

// つまみ・ボタン・選択・スライダー・名前の描き方
class MetalLook final : public juce::LookAndFeel_V4 {
public:
    MetalLook()
    {
        setColour(juce::Label::textColourId, ink);
        setColour(juce::ToggleButton::textColourId, ink);
        setColour(juce::TextButton::textColourOffId, ink);
        setColour(juce::TextButton::textColourOnId, ink);
        setColour(juce::ComboBox::textColourId, readoutText);
        setColour(juce::Slider::textBoxTextColourId, readoutText);
        setColour(juce::Slider::textBoxBackgroundColourId, readout);
        setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour(juce::Slider::textBoxHighlightColourId, accent.withAlpha(0.6f));
        setColour(juce::PopupMenu::backgroundColourId, readout);
        setColour(juce::PopupMenu::textColourId, readoutText);
        setColour(juce::PopupMenu::headerTextColourId, juce::Colour(0xffe88a3a));
        setColour(juce::PopupMenu::highlightedBackgroundColourId, juce::Colour(0xffd0d3d5));
        setColour(juce::PopupMenu::highlightedTextColourId, ink);
        setColour(juce::TooltipWindow::backgroundColourId, readout);
        setColour(juce::TooltipWindow::textColourId, readoutText);
        setColour(juce::TooltipWindow::outlineColourId, edge);
        setColour(juce::TextEditor::backgroundColourId, readout);
        setColour(juce::TextEditor::textColourId, readoutText);
    }

    void drawCornerResizer(juce::Graphics&, int, int, bool, bool) override {}  // 右下にはねじがある (角のドラッグは今までどおり効く)

    // LED を付けるボタン (押すと入り切りするもの)
    static void withLed(juce::Button& b) { b.getProperties().set("led", true); }

    void drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider&) override
    {
        const auto area = juce::Rectangle<int>(x, y, w, h).toFloat();
        const auto c = area.getCentre().translated(0, 1.f);
        const float r = juce::jmin(23.f, juce::jmin(area.getWidth(), area.getHeight()) * 0.5f - 7.f);  // どのページでも同じ大きさに
        for (int i = 0; i <= 10; ++i) {  // 目盛り
            const float a = a0 + (a1 - a0) * float(i) * 0.1f;
            g.setColour(ink.withAlpha(0.75f));
            g.drawLine({c.getPointOnCircumference(r + 3.f, a), c.getPointOnCircumference(r + (i % 5 == 0 ? 7.f : 5.5f), a)}, i % 5 == 0 ? 1.6f : 1.f);
        }
        auto circle = [&](float q) { return juce::Rectangle<float>(2 * q, 2 * q).withCentre(c); };
        g.setGradientFill({juce::Colours::black.withAlpha(0.38f), c.x + 1.f, c.y + 4.f, juce::Colours::transparentBlack, c.x + 1.f, c.y + 4.f + r + 4.f, true});
        g.fillEllipse(circle(r + 4.f).translated(1.f, 4.f));
        // ローレットの外周
        juce::Path skirt;
        constexpr int kTeeth = 44;
        for (int i = 0; i < 2 * kTeeth; ++i) {
            const auto p = c.getPointOnCircumference(i % 2 == 0 ? r : r - 1.4f, juce::MathConstants<float>::pi * float(i) / float(kTeeth));
            if (i == 0) skirt.startNewSubPath(p); else skirt.lineTo(p);
        }
        skirt.closeSubPath();
        juce::ColourGradient sg(juce::Colour(0xfff2f3f3), c.x - r * 0.6f, c.y - r, juce::Colour(0xff696f74), c.x + r * 0.6f, c.y + r, false);
        sg.addColour(0.5, juce::Colour(0xffa3a8ac));
        g.setGradientFill(sg);
        g.fillPath(skirt);
        g.setColour(juce::Colours::black.withAlpha(0.45f));
        g.strokePath(skirt, juce::PathStrokeType(0.8f));
        // 上面と旋盤の光の筋
        const float q = r - 4.f;
        juce::ColourGradient cg(juce::Colour(0xffc3c7ca), c.x - q, c.y - q, juce::Colour(0xffa9aeb2), c.x + q, c.y + q, false);
        cg.addColour(0.5, juce::Colour(0xffeceeee));
        g.setGradientFill(cg);
        g.fillEllipse(circle(q));
        g.setColour(juce::Colours::white.withAlpha(0.42f));
        for (float a : {55.f, 235.f}) {
            juce::Path ray;
            ray.addPieSegment(circle(q - 0.5f), juce::degreesToRadians(a - 14.f), juce::degreesToRadians(a + 14.f), 0.f);
            g.fillPath(ray);
        }
        g.drawEllipse(circle(q), 0.8f);
        // 指標
        juce::Path mark;
        mark.addRoundedRectangle(-1.6f, -r + 1.f, 3.2f, r * 0.52f, 1.2f);
        g.setColour(juce::Colour(0xffd9480f));
        g.fillPath(mark, juce::AffineTransform::rotation(a0 + (a1 - a0) * pos).translated(c));
    }

    void drawLinearSlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float minPos, float maxPos, juce::Slider::SliderStyle style, juce::Slider& s) override
    {
        const auto area = juce::Rectangle<int>(x, y, w, h).toFloat();
        if (s.isBar()) {
            well(g, s.getLocalBounds().toFloat().withTrimmedBottom(1.f), readout, 3.f);
            return;
        }
        if (style != juce::Slider::LinearVertical) {
            LookAndFeel_V4::drawLinearSlider(g, x, y, w, h, pos, minPos, maxPos, style, s);
            return;
        }
        well(g, juce::Rectangle<float>(6.f, area.getHeight() + 6.f).withCentre(area.getCentre()), window, 3.f);
        const auto cap = juce::Rectangle<float>(26.f, 13.f).withCentre({area.getCentreX(), pos});
        g.setColour(juce::Colours::black.withAlpha(0.35f));
        g.fillRoundedRectangle(cap.translated(0.5f, 2.f), 2.5f);
        g.setGradientFill({juce::Colour(0xfff6f7f7), 0, cap.getY(), juce::Colour(0xff9ea4a8), 0, cap.getBottom(), false});
        g.fillRoundedRectangle(cap, 2.5f);
        g.setColour(edge);
        g.drawRoundedRectangle(cap.reduced(0.4f), 2.5f, 0.8f);
        g.setColour(juce::Colour(0xffd9480f));
        g.fillRect(cap.withSizeKeepingCentre(cap.getWidth() - 4.f, 1.6f));
    }

    void drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down) override
    {
        plate(g, b.getLocalBounds().toFloat().withTrimmedBottom(2.f), down || b.getToggleState(), over && b.isEnabled());
    }

    juce::Font getTextButtonFont(juce::TextButton&, int h) override { return juce::FontOptions(juce::jmin(14.f, float(h) * 0.6f), juce::Font::bold); }

    void drawButtonText(juce::Graphics& g, juce::TextButton& b, bool, bool) override
    {
        auto r = b.getLocalBounds().withTrimmedBottom(2).reduced(5, 0);
        const float alpha = b.isEnabled() ? 1.f : 0.4f;
        if (b.getProperties().contains("led")) {
            led(g, r.removeFromLeft(9).toFloat().getCentre(), b.getToggleState() && b.isEnabled());
            r.removeFromLeft(4);
        }
        const auto font = getTextButtonFont(b, b.getHeight());
        g.setFont(hasJapanese(b.getButtonText()) ? japanese(font.getHeight(), true) : font);
        g.setColour(b.findColour(b.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId).withMultipliedAlpha(alpha));
        g.drawFittedText(b.getButtonText(), r, juce::Justification::centred, 2, 0.85f);
    }

    void drawToggleButton(juce::Graphics& g, juce::ToggleButton& b, bool, bool) override
    {
        auto r = b.getLocalBounds().toFloat();
        led(g, r.removeFromLeft(18.f).getCentre(), b.getToggleState());
        etched(g, b.findColour(juce::ToggleButton::textColourId), [&](float dy) {
            g.setFont(juce::FontOptions(14.f, juce::Font::bold));
            g.drawFittedText(b.getButtonText(), r.withTrimmedLeft(3.f).translated(0, dy).toNearestInt(), juce::Justification::centredLeft, 1, 0.85f);
        });
    }

    void drawComboBox(juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override
    {
        well(g, juce::Rectangle<float>(0, 0, float(w), float(h) - 1.f), readout, 4.f);
        juce::Path arrow;
        const float x = float(w) - 13.f, y = 0.5f * float(h) - 0.5f;
        arrow.addTriangle(x - 4.f, y - 2.5f, x + 4.f, y - 2.5f, x, y + 3.f);
        g.setColour(readoutText.withAlpha(box.isEnabled() ? 0.75f : 0.3f));
        g.fillPath(arrow);
    }
    juce::Font getComboBoxFont(juce::ComboBox& b) override { return juce::FontOptions(juce::jmin(15.f, float(b.getHeight()) * 0.6f)); }
    void positionComboBoxText(juce::ComboBox& b, juce::Label& l) override
    {
        l.setBounds(3, 0, b.getWidth() - 23, b.getHeight() - 1);
        l.setFont(getComboBoxFont(b));
    }

    // 地のある名前 (値の欄) は窓に、地のない暗い文字は刻印のように下に光を付ける
    void drawLabel(juce::Graphics& g, juce::Label& l) override
    {
        const auto back = l.findColour(juce::Label::backgroundColourId);
        if (!back.isTransparent()) well(g, l.getLocalBounds().toFloat().withTrimmedBottom(1.f), back, 3.f);
        if (l.isBeingEdited()) return;
        const auto area = getLabelBorderSize(l).subtractedFrom(l.getLocalBounds());
        auto font = getLabelFont(l);
        const bool ja = hasJapanese(l.getText());
        if (ja) font = japanese(font.getHeight(), font.isBold());
        auto draw = [&](float dy) {
            g.setFont(font);
            g.drawFittedText(l.getText(), area.translated(0, int(dy)), l.getJustificationType(), juce::jmax(1, int(float(area.getHeight()) / font.getHeight())), l.getMinimumHorizontalScale());
        };
        if (ja) {  // 細かい字は、光を付けるとかえって薄く見える
            g.setColour(l.findColour(juce::Label::textColourId));
            draw(0.f);
        } else
            etched(g, l.findColour(juce::Label::textColourId), draw);
    }

private:
    template <class F> static void etched(juce::Graphics& g, juce::Colour c, F&& draw)
    {
        if (c.getPerceivedBrightness() < 0.5f) {
            g.setColour(juce::Colours::white.withAlpha(0.55f * c.getFloatAlpha()));
            draw(1.f);
        }
        g.setColour(c);
        draw(0.f);
    }
};
}  // namespace Theme
