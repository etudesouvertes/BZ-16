#include "CombView.h"
#include "Lang.h"

namespace {
const juce::Colour kSteel {0xffc9ced6}, kBase {0xff8f97a3}, kHit {0xffe08a3c}, kLead {0xff6d7480};
juce::String noteName(int n) { return juce::MidiMessage::getMidiNoteName(n, true, true, 4); }
}

void combdraw::comb(juce::Graphics& g, juce::Rectangle<float> a, int note, float k)
{
    constexpr int lo = 36, hi = 96;  // C2〜C7
    const auto base = a.removeFromTop(30.f);
    g.setColour(kBase);
    g.fillRoundedRectangle(base, 3.f);
    const float w = a.getWidth() / float(hi - lo + 1), full = a.getHeight() - 22.f;
    for (int n = lo; n <= hi; ++n) {
        const float tip = bz16::combTip(k, n);
        // 長さ ∝ 1/√f。おもりがあると同じ音でも短くてよい (先端の重さの分、だいたい)
        const float len = full * std::exp2(-float(n - lo) / 24.f) * std::pow(1.f + 4.f * tip, -0.12f);
        const float x = a.getX() + float(n - lo) * w;
        const bool on = n == note;
        g.setColour(on ? kHit : kSteel);
        const auto t = juce::Rectangle<float>(x + 0.12f * w, a.getY(), 0.76f * w, len);
        g.fillRect(t);
        if (tip > 0.02f) {
            const float h = juce::jmin(0.2f * len, 6.f + 10.f * std::sqrt(tip));
            g.setColour(on ? kHit.darker(0.4f) : kLead);
            g.fillRect(t.withTop(t.getBottom() - h));
        }
        if (n % 12 == 0) {
            g.setColour(juce::Colours::white.withAlpha(0.6f));
            g.setFont(juce::FontOptions(12.f));
            g.drawText(noteName(n), juce::Rectangle<float>(x + w / 2 - 20, a.getY() + len + 4, 40, 14), juce::Justification::centred);
        }
    }
}

void combdraw::tooth(juce::Graphics& g, juce::Rectangle<float> a, float weight)
{
    const float y = a.getCentreY(), x0 = a.getX() + 0.12f * a.getWidth(), x1 = a.getRight() - 0.1f * a.getWidth();
    g.setColour(kBase);
    g.fillRoundedRectangle(juce::Rectangle<float>(x0 - 30, y - 22, 46, 60), 4.f);
    g.setColour(juce::Colour(0xff6b4a2a));
    g.fillRect(juce::Rectangle<float>(a.getX(), y + 38, a.getWidth(), 14));  // 箱
    g.setColour(kSteel);
    g.fillRect(juce::Rectangle<float>(x0, y - 4, x1 - x0, 8));
    if (weight > 0.02f) {
        g.setColour(kLead);
        g.fillRoundedRectangle(juce::Rectangle<float>(x1 - 0.2f * (x1 - x0), y + 4, 0.2f * (x1 - x0), 6 + 9 * std::sqrt(weight)), 2.f);
    }
    const auto s = juce::Rectangle<float>(24, 24).withCentre({x1 - 6, y - 20});
    g.setColour(juce::Colour(0xff1e2126));
    g.fillEllipse(s.expanded(2));
    g.setColour(kHit);
    g.fillEllipse(s);
    g.setColour(juce::Colour(0xff1e2126));
    g.setFont(juce::FontOptions(12.f, juce::Font::bold));
    g.drawText("S", s, juce::Justification::centred);
}

CombView::CombView(BZ16Processor& p) : proc(p)
{
    desc.setJustificationType(juce::Justification::topLeft);
    desc.setFont(juce::FontOptions(13.f));
    desc.setColour(juce::Label::textColourId, juce::Colours::white.withAlpha(0.75f));
    addAndMakeVisible(desc);
    applyLanguage();
    startTimerHz(10);
}

void CombView::applyLanguage()
{
    desc.setText(Lang::tr("オルゴールの櫛です。片端を固定した鋼の歯をピンで弾き、箱に響かせます。\n\n"
                          "Shape は箱です。Hand crank: 小さな手回し。Tabletop: それを机に置いた音。Wooden: 木箱。Grand: 大きな箱（余韻も長い）。Teeth only: 歯だけ。\n\n"
                          "Morph は歯先のおもりです。低い歯ほど重くなり、倍音が高く離れます。音程は変わりません。\n\n"
                          "Mallet が Classic ならピンで弾き、ほかは叩きます。Unison 2・Detune 3 ct くらいで、2 枚の櫛の音になります。ピンの「チッ」は Modulation ページの Pin noise です。",
                          "The comb of a music box: steel teeth fixed at one end, plucked by pins and sounding through a box.\n\n"
                          "Shape is the box. Hand crank: a tiny movement. Tabletop: the same on a table. Wooden: a wooden box. Grand: a large box with a longer ring. Teeth only: no box.\n\n"
                          "Morph is the weight at the tip of the teeth, heavier on low teeth. It moves the overtones up and apart; the pitch stays.\n\n"
                          "With Mallet Classic the pins pluck; the others strike. Unison 2 with Detune around 3 ct gives two combs. The tick of the pins is Pin noise on the Modulation page."),
                 juce::dontSendNotification);
    repaint();
}

void CombView::timerCallback()
{
    if (!isShowing()) return;
    const float s = proc.apvts.getRawParameterValue("shape")->load();
    const int n = proc.lastCombNote(), b = int(proc.apvts.getRawParameterValue("combshape")->load());
    if (n != note || b != box || std::abs(s - k) > 1e-4f) { note = n; box = b; k = s; repaint(); }
}

void CombView::resized()
{
    auto r = getLocalBounds();
    desc.setBounds(r.removeFromRight(juce::jmin(330, r.getWidth() / 3)));
    r.removeFromRight(20);
    numbers = r.removeFromBottom(44);
    picture = r;
}

void CombView::paint(juce::Graphics& g)
{
    g.setColour(juce::Colours::white.withAlpha(0.04f));
    g.fillRoundedRectangle(picture.toFloat(), 6.f);
    const float s = juce::jmax(0.f, k);
    combdraw::comb(g, picture.toFloat().reduced(16, 12), note, s);
    const int n = note >= 0 ? note : 60;
    juce::String t = noteName(n) + Lang::tr("  -  倍音の比  1", "  -  overtones  1");
    for (int m = 1; m < 4; ++m) {
        float ratio, force;
        bz16::combMode(bz16::combTip(s, n), m, ratio, force);
        t << " : " << juce::String(ratio, 1);
    }
    t << Lang::tr("      箱: ", "      box: ") << bz16::kCombBoxes[juce::jlimit(0, bz16::kNumCombBoxes - 1, box)].name;
    g.setColour(juce::Colours::white.withAlpha(0.8f));
    g.setFont(juce::FontOptions(14.f));
    g.drawText(t, numbers, juce::Justification::centred);
}
