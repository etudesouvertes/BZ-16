#include "GongView.h"
#include "Lang.h"

void gongdraw::face(juce::Graphics& g, juce::Point<float> c, float r, float bright)
{
    const auto body = juce::Rectangle<float>(2 * r, 2 * r).withCentre(c);
    juce::ColourGradient grad(juce::Colour(0xffd9ae6a).withMultipliedBrightness(bright), c.x - 0.35f * r, c.y - 0.4f * r,
                              juce::Colour(0xff5f4320).withMultipliedBrightness(bright), c.x + 0.75f * r, c.y + 0.85f * r, true);
    grad.addColour(0.45, juce::Colour(0xffab7f40).withMultipliedBrightness(bright));
    g.setGradientFill(grad);
    g.fillEllipse(body);
    if (r > 12.f)  // 旋盤の跡のような細い輪
        for (float f = 0.12f; f < 0.99f; f += 0.08f) {
            g.setColour(juce::Colours::black.withAlpha(0.10f));
            g.drawEllipse(body.withSizeKeepingCentre(2 * r * f, 2 * r * f), 1.f);
        }
    g.setColour(juce::Colour(0xff2a1d0c));
    g.drawEllipse(body, juce::jlimit(1.f, 2.5f, 0.02f * r));
}

juce::String gongdraw::diameter(int note) { return juce::String(juce::roundToInt(200 * bz16::gongRadius(note))) + " cm"; }

GongView::GongView(BZ16Processor& p) : proc(p)
{
    desc.setJustificationType(juce::Justification::topLeft);
    desc.setFont(juce::FontOptions(13.f));
    desc.setColour(juce::Label::textColourId, juce::Colours::white.withAlpha(0.75f));
    addAndMakeVisible(desc);
    applyLanguage();
    startTimerHz(10);
}

void GongView::applyLanguage()
{
    desc.setText(Lang::tr("丸く平らな青銅の板です（厚さ 3.6 mm、縁は自由）。形は 1 つで、大きさは鍵盤で決まります。C2 が直径 2 m、1 オクターブ上がるごとに約 0.7 倍です。"
                          "はっきりした音程はありません。\n\n"
                          "Morph は Bloom（強く叩いたときの音の崩れ方）です。1 で本来の強さ：叩いた後に高い音がふくらみます。0 では崩れず、叩いた瞬間の音がそのまま消えていきます。\n\n"
                          "同じ鍵を続けて叩くと、揺れている同じ板に重ねて叩きます（ロール）。同時に鳴るのは 4 枚までです。",
                          "A flat round bronze plate (3.6 mm thick, free edge). There is one shape; the key sets the size: C2 is 2 m across, and each octave up is about 0.7 times as large. "
                          "There is no clear pitch.\n\n"
                          "Morph is the Bloom: how far the sound breaks up when hit hard. At 1 (the natural amount) the highs swell after the hit. At 0 nothing breaks up and the sound of the hit simply fades.\n\n"
                          "Repeating a key hits the same plate while it is still moving (rolls). Up to 4 gongs sound at once."),
                 juce::dontSendNotification);
    repaint();
}

void GongView::timerCallback()
{
    if (!isShowing()) return;
    if (const int n = proc.lastGongNote(); n != note) { note = n; repaint(); }
}

void GongView::resized()
{
    auto r = getLocalBounds();
    left = r.removeFromLeft(juce::jmin(340, r.getWidth() / 3));
    r.removeFromLeft(16);
    middle = r.removeFromLeft(juce::jmin(540, r.getWidth() * 3 / 5));
    r.removeFromLeft(20);
    desc.setBounds(r);
}

void GongView::paint(juce::Graphics& g)
{
    const auto dim = juce::Colours::white.withAlpha(0.7f);
    auto name = [](int n) { return juce::MidiMessage::getMidiNoteName(n, true, true, 4); };
    {   // 最後に叩いた鍵の板
        auto a = left.toFloat();
        auto cap = a.removeFromBottom(24);
        const float R = 0.46f * juce::jmin(a.getWidth(), a.getHeight());
        gongdraw::face(g, a.getCentre(), R);
        g.setColour(dim);
        g.setFont(juce::FontOptions(14.f));
        g.drawText(name(shownNote()) + "  -  " + Lang::tr("直径 ", "diameter ") + gongdraw::diameter(shownNote()), cap, juce::Justification::centred);
    }
    {   // 大きさの比べ (床に並べる)
        auto a = middle.toFloat();
        g.setColour(juce::Colours::white.withAlpha(0.04f));
        g.fillRoundedRectangle(a, 6.f);
        a.reduce(14.f, 10.f);
        const auto foot = a.removeFromBottom(34);
        const int notes[] = {36, 48, 60, 72, 84};
        float total = 0;
        for (int n : notes) total += float(2 * bz16::gongRadius(n));
        const float gap = 12.f, ruler = 34.f;
        const float sc = juce::jmin((a.getWidth() - ruler - gap * 5) / total, (a.getHeight() - 6) / 2.f);  // m → 画素
        const float floor = a.getBottom();
        float x = a.getX() + ruler;
        // 今の鍵にいちばん近いものを明るく
        int near = 0;
        for (int i = 1; i < 5; ++i) if (std::abs(notes[i] - shownNote()) < std::abs(notes[near] - shownNote())) near = i;
        g.setFont(juce::FontOptions(12.f));
        for (int i = 0; i < 5; ++i) {
            const float r = float(bz16::gongRadius(notes[i])) * sc;
            gongdraw::face(g, {x + r, floor - r}, r, i == near ? 1.1f : 0.65f);
            g.setColour(i == near ? juce::Colours::white : dim);
            const auto cell = juce::Rectangle<float>(juce::jmax(2 * r, 48.f), foot.getHeight()).withCentre({x + r, foot.getCentreY() + 2});
            g.drawFittedText(name(notes[i]) + "\n" + gongdraw::diameter(notes[i]), cell.toNearestInt(), juce::Justification::centred, 2);
            x += juce::jmax(2 * r, 48.f) + gap;
        }
        // 1 m の物差し
        g.setColour(dim);
        const float rx = a.getX() + 22;
        g.drawLine(rx, floor, rx, floor - sc, 1.5f);
        g.drawLine(rx - 4, floor - sc, rx + 4, floor - sc, 1.5f);
        g.drawLine(rx - 4, floor, rx + 4, floor, 1.5f);
        g.drawText("1 m", juce::Rectangle<float>(rx - 22, floor - sc - 18, 44, 14), juce::Justification::centred);
        g.setColour(juce::Colours::white.withAlpha(0.2f));
        g.drawHorizontalLine(int(floor) + 1, a.getX(), a.getRight());
    }
}
