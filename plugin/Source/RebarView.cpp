#include "RebarView.h"
#include "Lang.h"

void rebardraw::bundle(juce::Graphics& g, juce::Rectangle<float> a, int shape, int note, float k)
{
    // 下の段からの本数 (RebarTable の並びと同じ)
    static const std::vector<int> rows[] = {{2, 3, 2}, {5, 4, 3}, {3, 4, 5, 4, 3}};
    const auto& row = rows[juce::jlimit(0, bz16::kNumRebarShapes - 1, shape)];
    const float L = float(bz16::RebarTable::lengthOf(note));
    const float longest = a.getWidth() < 450.f ? L : float(bz16::RebarTable::lengthOf(0));  // 小さい図 (Position ページ) では幅いっぱいに
    const juce::Point<float> dir(0.95f, -0.30f);                       // 奥へ伸びる向き
    const float m = juce::jmin((a.getWidth() - 110.f) / (longest * dir.x), 260.f);  // m → 画素
    const float d = juce::jlimit(6.f, 14.f, 2.f * 0.025f * m), h = d * 0.866f;
    const auto along = dir * (L * m);
    const float up = d + h * float(row.size() - 1);
    // 図の全体を真ん中へ
    const juce::Point<float> base(a.getCentreX() - along.x / 2, a.getCentreY() - along.y / 2 + up / 2);
    auto at = [&](float s, float y, float z) { return base + along * s + juce::Point<float>(y, -z); };
    const float half = 0.5f * d * float(*std::max_element(row.begin(), row.end()));
    // 角材 2 本 (束を支える所。奥から)
    for (float s : {0.79f, 0.21f}) {
        const auto c = at(s, 0, 0);
        const auto top = juce::Rectangle<float>(2 * half + 34.f, 9.f).withCentre(c.translated(0, 5));
        g.setColour(juce::Colour(0xff6d5236));
        g.fillRect(top);
        g.setColour(juce::Colour(0xff4c3823));
        g.fillRect(top.translated(0, 9).withHeight(8));
    }
    auto hoop = [&](float s, float loose, float alpha) {               // 針金の輪
        juce::Path p;
        const auto c = at(s, 0, up / 2);
        const float rx = half + 1.f + 4.f * loose, ry = up / 2 + 1.f + 4.f * loose;
        p.addEllipse(juce::Rectangle<float>(2 * rx, 2 * ry).withCentre(c.translated(0, -1.5f * loose)));
        g.setColour(juce::Colour(0xffe0a860).withAlpha(alpha));
        g.strokePath(p, juce::PathStrokeType(1.6f));
    };
    // 鉄筋: 下の段から、手前の端の丸い切り口も
    const juce::Colour steel(0xff8f8a86);
    for (size_t j = 0; j < row.size(); ++j)
        for (int i = 0; i < row[j]; ++i) {
            const float y = (float(i) - 0.5f * float(row[j] - 1)) * d, z = d / 2 + float(j) * h;
            const auto p = at(0, y, z), q = at(1, y, z);
            g.setColour(juce::Colour(0xff25221f));
            g.drawLine({p, q}, d);
            g.setColour(steel.withMultipliedBrightness(0.72f + 0.09f * float(j)));
            g.drawLine({p, q}, d - 1.6f);
            g.setColour(juce::Colours::white.withAlpha(0.16f));
            g.drawLine({p.translated(0, -0.22f * d), q.translated(0, -0.22f * d)}, 0.18f * d);
            const auto end = juce::Rectangle<float>(d, d).withCentre(p);
            g.setColour(juce::Colour(0xffc9c2ba));
            g.fillEllipse(end);
            g.setColour(juce::Colour(0xff25221f));
            g.drawEllipse(end, 1.f);
        }
    const float loose = juce::jmax(0.f, 1.f - 2 * k);
    if (k > 0.02f) for (float s : {0.93f, 0.79f, 0.50f, 0.21f, 0.07f}) hoop(s, loose, juce::jmin(1.f, 0.15f + k));  // 締めるほど増える分
    for (float s : {0.64f, 0.36f}) hoop(s, loose, 1.f);
    // 打点
    const auto c = at(0.40f, 0, up);
    const auto s = juce::Rectangle<float>(18, 18).withCentre(c.translated(0, -14));
    g.setColour(juce::Colour(0xffffb74d));
    g.drawLine(c.x, c.y - 6, c.x, c.y, 2.f);
    g.fillEllipse(s);
    g.setColour(juce::Colour(0xff1e2126));
    g.setFont(juce::FontOptions(12.f, juce::Font::bold));
    g.drawText("S", s, juce::Justification::centred);
}

RebarView::RebarView(BZ16Processor& p) : proc(p)
{
    desc.setJustificationType(juce::Justification::topLeft);
    desc.setFont(juce::FontOptions(13.f));
    desc.setColour(juce::Label::textColourId, juce::Colours::white.withAlpha(0.75f));
    addAndMakeVisible(desc);
    applyLanguage();
    startTimerHz(10);
}

void RebarView::applyLanguage()
{
    desc.setText(Lang::tr("地面の角材に置いた鉄筋（直径 25 mm）の束を、ハンマーで叩きます。鉄筋どうしがぶつかり合ってジャラジャラと鳴ります。\n\n"
                          "Shape は本数です。長さは鍵盤で決まり、C3 が 3 m、1 オクターブ上がるごとに約 0.7 倍です。はっきりした音程はありません。\n\n"
                          "Morph は結束のきつさです。0 ではゆるく、よく鳴ります。締めるほど針金が増え、鳴りが短く、こもります。\n\n"
                          "同じ鍵を続けて叩くと、鳴っている束を叩き直します。同時に鳴るのは 1 束だけで、違う鍵を弾くと前の束は止まります。Material は Steel が本来の鉄筋の音です。",
                          "A bundle of steel reinforcing bars (25 mm thick) lying on two timbers, hit with a hammer. The rods knock against each other and rattle.\n\n"
                          "Shape is the number of rods. The key sets the length: C3 is 3 m, and each octave up is about 0.7 times as long. There is no clear pitch.\n\n"
                          "Morph is how tightly the bundle is tied. At 0 it is loose and rings freely. Tightening adds ties and makes the sound shorter and duller.\n\n"
                          "Repeating a key hits the bundle again while it is still sounding. Only one bundle sounds at a time: another key stops the one before. Material Steel is the natural sound of rebar."),
                 juce::dontSendNotification);
    repaint();
}

void RebarView::timerCallback()
{
    if (!isShowing()) return;
    const float s = proc.apvts.getRawParameterValue("shape")->load();
    const int n = proc.lastRebarNote(), b = int(proc.apvts.getRawParameterValue("rebarshape")->load());
    if (n != note || b != shape || std::abs(s - k) > 1e-4f) { note = n; shape = b; k = s; repaint(); }
}

void RebarView::resized()
{
    auto r = getLocalBounds();
    desc.setBounds(r.removeFromRight(juce::jmin(330, r.getWidth() / 3)));
    r.removeFromRight(20);
    numbers = r.removeFromBottom(36);
    picture = r;
}

void RebarView::paint(juce::Graphics& g)
{
    g.setColour(juce::Colours::white.withAlpha(0.04f));
    g.fillRoundedRectangle(picture.toFloat(), 6.f);
    const int n = note >= 0 ? note : 48, sh = juce::jlimit(0, bz16::kNumRebarShapes - 1, shape);
    rebardraw::bundle(g, picture.toFloat().reduced(16, 12), sh, n, juce::jmax(0.f, k));
    g.setColour(juce::Colours::white.withAlpha(0.8f));
    g.setFont(juce::FontOptions(14.f));
    g.drawText(juce::MidiMessage::getMidiNoteName(n, true, true, 4) + Lang::tr("  -  長さ ", "  -  length ") + juce::String(bz16::RebarTable::lengthOf(n), 2) + " m,  "
                   + juce::String(bz16::kRebarShapes[sh].rods) + Lang::tr(" 本", " rods"),
               numbers, juce::Justification::centred);
}
