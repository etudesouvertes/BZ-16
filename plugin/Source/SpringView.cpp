#include "SpringView.h"
#include "Lang.h"

void springdraw::spring(juce::Graphics& g, juce::Rectangle<float> a, int shape, float k, bool scrape)
{
    const auto& s = bz16::kSpringShapes[juce::jlimit(0, bz16::kNumSprings - 1, shape)];
    const float twoPi = juce::MathConstants<float>::twoPi;
    const float cy = a.getY() + a.getHeight() * 0.42f, x0 = a.getX() + 34.f, x1 = a.getRight() - 34.f;
    const float R = juce::jmin(a.getHeight() * 0.27f, shape == 0 ? 16.f : shape == 1 ? 30.f : 52.f), wire = shape == 0 ? 1.8f : shape == 1 ? 3.4f : 7.f;
    // 鉄板 (Morph を上げるほどはっきり)。両端の柱が鉄板に載っている
    const float sheetY = a.getBottom() - a.getHeight() * 0.12f;
    juce::Path sheet;
    sheet.addQuadrilateral(a.getX() + 26.f, sheetY - 14.f, a.getRight() - 6.f, sheetY - 14.f, a.getRight() - 26.f, sheetY + 12.f, a.getX() + 6.f, sheetY + 12.f);
    g.setColour(juce::Colour(0xff7d8791).withAlpha(0.15f + 0.75f * k));
    g.fillPath(sheet);
    g.setColour(juce::Colours::white.withAlpha(0.15f + 0.35f * k));
    g.strokePath(sheet, juce::PathStrokeType(1.f));
    for (float x : {x0, x1}) {
        g.setColour(juce::Colour(0xff5a4632));
        g.fillRect(juce::Rectangle<float>(18.f, sheetY - cy + R + 8.f).withCentre({x, 0}).withY(cy - R - 8.f));
        g.setColour(juce::Colour(0xff7a6148));
        g.drawRect(juce::Rectangle<float>(18.f, sheetY - cy + R + 8.f).withCentre({x, 0}).withY(cy - R - 8.f), 1.f);
    }
    // 巻き線: 奥の半分を先に、手前の半分を後に
    const float left = x0 + 9.f, right = x1 - 9.f, pitch = (right - left) / float(s.turns), lean = juce::jmin(0.35f * R, 10.f);
    auto at = [&](float turn) {
        const float t = twoPi * turn;
        return juce::Point<float>(juce::jlimit(left, right, left + pitch * turn + lean * std::sin(t)), cy - R * std::cos(t));
    };
    for (int front = 0; front < 2; ++front)
        for (int i = 0; i < s.turns; ++i) {
            juce::Path p;
            for (int j = 0; j <= 12; ++j) {
                const auto q = at(float(i) + 0.5f * float(front) + float(j) / 24.f);
                if (j == 0) p.startNewSubPath(q); else p.lineTo(q);
            }
            if (front) { g.setColour(juce::Colour(0xff1e2126)); g.strokePath(p, juce::PathStrokeType(wire + 1.4f)); }
            g.setColour(front ? juce::Colour(0xffc3c9cf) : juce::Colour(0xff626a72));
            g.strokePath(p, juce::PathStrokeType(wire));
        }
    auto mark = [&](juce::Point<float> c, juce::Colour col, const char* t) {
        const auto r = juce::Rectangle<float>(18, 18).withCentre(c);
        g.setColour(juce::Colour(0xff1e2126));
        g.fillEllipse(r.expanded(2.f));
        g.setColour(col);
        g.fillEllipse(r);
        g.setColour(juce::Colour(0xff1e2126));
        g.setFont(juce::FontOptions(12.f, juce::Font::bold));
        g.drawText(t, r, juce::Justification::centred);
    };
    // 打点 (こするときは端から端への矢印)。拾う所は両端
    const float top = cy - R - 22.f, sx = left + (right - left) * float(bz16::kHitPlace);
    g.setColour(juce::Colour(0xffffb74d));
    if (scrape) g.drawArrow({left + 14.f, top, right - 14.f, top}, 2.f, 10.f, 12.f);
    else g.drawLine(sx, top, sx, cy - R - 3.f, 2.f);
    mark({scrape ? left + 14.f : sx, top}, juce::Colour(0xffffb74d), "S");
    mark({x0, cy}, juce::Colour(0xff64b5f6).withMultipliedAlpha(1.f - 0.6f * k), "L");
    mark({x1, cy}, juce::Colour(0xff81c784).withMultipliedAlpha(1.f - 0.6f * k), "R");
}

SpringView::SpringView(BZ16Processor& p) : proc(p)
{
    desc.setJustificationType(juce::Justification::topLeft);
    desc.setFont(juce::FontOptions(13.f));
    desc.setColour(juce::Label::textColourId, juce::Colours::white.withAlpha(0.75f));
    addAndMakeVisible(desc);
    applyLanguage();
    startTimerHz(10);
}

void SpringView::applyLanguage()
{
    desc.setText(Lang::tr("両端を固定した鋼のコイルばねを叩きます。高い音ほど針金を速く伝わるので、「ビシュン」と鳴ります。\n\n"
                          "Shape はばねの大きさ、鍵盤は音の高さです（ばね全体が大きく・小さくなります）。はっきりしたメロディーの音にはなりません。\n\n"
                          "Morph は音の拾い方です。0 は端に付けたコンタクトマイク（針金そのものの細い音）、1 はばねを留めた鉄板の響き、間は両方が混ざります。\n\n"
                          "Modulation ページの Scrape を上げると、叩く代わりに棒で端から端までこすります。上げるほど長く、鍵盤を離すと途中でやめます。\n\n"
                          "同時に 8 音まで鳴ります。Material は Steel が本来のばねの音です。",
                          "A steel coil spring, fixed at both ends, is struck. Higher sounds travel faster along the wire, which gives the \"pshew\" of a spring.\n\n"
                          "Shape is the size of the spring and the key moves the sound up or down (the whole spring shrinks or grows). It does not give a clear musical note.\n\n"
                          "Morph is how the sound is picked up. 0 is a contact microphone at the ends (the thin sound of the wire itself), 1 is a steel sheet the spring is fixed to, and values between mix the two.\n\n"
                          "Turn up Scrape on the Modulation page to drag a rod from one end to the other instead of striking. Higher is longer; releasing the key stops it.\n\n"
                          "Up to 8 notes sound at once. Material Steel is the natural sound of a spring."),
                 juce::dontSendNotification);
    repaint();
}

void SpringView::timerCallback()
{
    if (!isShowing()) return;
    auto value = [&](const char* id) { return proc.apvts.getRawParameterValue(id)->load(); };
    const float s = value("shape");
    const int n = proc.lastSpringNote(), b = int(value("springshape"));
    const bool c = value("scrape") > 0;
    if (n != note || b != shape || c != scrape || std::abs(s - k) > 1e-4f) { note = n; shape = b; k = s; scrape = c; repaint(); }
}

void SpringView::resized()
{
    auto r = getLocalBounds();
    desc.setBounds(r.removeFromRight(juce::jmin(330, r.getWidth() / 3)));
    r.removeFromRight(20);
    numbers = r.removeFromBottom(36);
    picture = r;
}

void SpringView::paint(juce::Graphics& g)
{
    g.setColour(juce::Colours::white.withAlpha(0.04f));
    g.fillRoundedRectangle(picture.toFloat(), 6.f);
    const int n = note >= 0 ? note : 60, sh = juce::jlimit(0, bz16::kNumSprings - 1, shape);
    springdraw::spring(g, picture.toFloat().reduced(16, 12), sh, juce::jmax(0.f, k), scrape);
    const auto& s = bz16::kSpringShapes[sh];
    const double q = 1 / bz16::springRatio(n);
    g.setColour(juce::Colours::white.withAlpha(0.8f));
    g.setFont(juce::FontOptions(14.f));
    g.drawText(juce::MidiMessage::getMidiNoteName(n, true, true, 4) + Lang::tr("  -  コイルの直径 ", "  -  coil diameter ") + juce::String(s.coil * q, 1) + Lang::tr(" mm、針金 ", " mm, wire ")
                   + juce::String(s.wire * q, 1) + Lang::tr(" mm、", " mm, ") + juce::String(s.turns) + Lang::tr(" 巻き", " turns"),
               numbers, juce::Justification::centred);
}
