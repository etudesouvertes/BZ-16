// Arp ページ (AD-6・DF-8 の Arp ページを BZ-16 の画面に合わせたもの): 上の欄に全体の設定、下の欄に 32 ステップの並び (VEL・GATE・OCT・STEP の 4 段)。
//   並びはマウスでなぞって描く。ダブルクリックで初期値。番号をクリックで、そこまでの長さに
#pragma once
#include "PluginProcessor.h"
#include "Lang.h"
#include "ScopeView.h"  // ScopeColours
#include <set>

class ArpStepGrid final : public juce::Component
{
public:
    explicit ArpStepGrid (BZ16Processor& p) : processor (p)
    {
        for (int lane = 0; lane < bz16::arpid::kLanes; ++lane)
            for (int k = 0; k < bz16::arpid::kSteps; ++k)
                params[lane][k] = processor.apvts.getParameter (bz16::arpid::step (lane, k));
        lengthParam = processor.apvts.getParameter ("arplen");
        setWantsKeyboardFocus (false);
        setMouseClickGrabsKeyboardFocus (false);
    }

    static constexpr int kLabelW = 52, kNumH = 16;

    // 段の場所（この部品の中の座標）
    juce::Rectangle<int> laneArea (int lane) const
    {
        const int x = kLabelW, w = getWidth() - kLabelW;
        switch (lane)
        {
            case bz16::arpid::velocity: return { x, kNumH, w, 58 };
            case bz16::arpid::gate:     return { x, kNumH + 62, w, 42 };
            case bz16::arpid::octave:   return { x, kNumH + 108, w, 32 };
            default:                 return { x, kNumH + 144, w, 22 };
        }
    }
    float stepWidth() const { return (float) (getWidth() - kLabelW) / (float) bz16::arpid::kSteps; }
    int stepAt (int x) const { return juce::jlimit (0, bz16::arpid::kSteps - 1, (int) std::floor ((float) (x - kLabelW) / stepWidth())); }
    juce::Rectangle<float> cell (int lane, int k) const
    {
        const auto a = laneArea (lane).toFloat();
        const float w = stepWidth();
        return { a.getX() + w * (float) k, a.getY(), w, a.getHeight() };
    }

    int length() const { return juce::roundToInt (lengthParam->convertFrom0to1 (lengthParam->getValue())); }
    float value (int lane, int k) const { return params[lane][k]->getValue(); }  // 0〜1

    void paint (juce::Graphics& g) override
    {
        using namespace ScopeColours;
        const juce::Colour background {0xff1e2126};
        const int len = length();
        const int playing = processor.arpStepShown.load (std::memory_order_relaxed);
        const float w = stepWidth();
        const float bottom = (float) laneArea (bz16::arpid::play).getBottom();
        static const char* names[] { "VEL", "GATE", "OCT", "STEP" };

        // 段の地と名前。長さより後ろの拍は暗く
        for (int lane = 0; lane < bz16::arpid::kLanes; ++lane)
        {
            const auto a = laneArea (lane);
            g.setColour (background);
            g.fillRect (a);
            g.setColour (textDim);
            g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
            g.drawText (names[lane], 0, a.getY(), kLabelW - 8, a.getHeight(), juce::Justification::centredRight);
        }
        // 今の拍
        if (juce::isPositiveAndBelow (playing, bz16::arpid::kSteps))
        {
            g.setColour (carrier.withAlpha (0.16f));
            g.fillRect (juce::Rectangle<float> ((float) kLabelW + w * (float) playing, (float) kNumH, w, bottom - (float) kNumH));
        }

        // 拍の番号
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        for (int k = 0; k < bz16::arpid::kSteps; ++k)
        {
            g.setColour (k == playing ? carrier : k < len ? text : textDim.withAlpha (0.5f));
            g.drawText (juce::String (k + 1), juce::Rectangle<float> ((float) kLabelW + w * (float) k, 0.0f, w, (float) kNumH), juce::Justification::centred);
        }

        for (int k = 0; k < bz16::arpid::kSteps; ++k)
        {
            const bool play = value (bz16::arpid::play, k) > 0.5f;
            const float alpha = k < len ? 1.0f : 0.25f;
            const auto ink = (play ? modulator : textDim.withAlpha (0.45f)).withMultipliedAlpha (alpha);

            // VEL: 下からの棒
            {
                const auto c = cell (bz16::arpid::velocity, k).reduced (4.0f, 3.0f);
                g.setColour (ink);
                g.fillRect (c.withTop (c.getBottom() - juce::jmax (1.5f, c.getHeight() * value (bz16::arpid::velocity, k))));
            }
            // GATE: 下からの棒。いちばん上（Tie）は橙で、次の拍までつなぐ
            {
                const auto c = cell (bz16::arpid::gate, k).reduced (4.0f, 3.0f);
                const bool tie = isTie (k);
                g.setColour (tie && play ? carrier.withMultipliedAlpha (alpha) : ink);
                auto bar = c.withTop (c.getBottom() - juce::jmax (1.5f, c.getHeight() * value (bz16::arpid::gate, k)));
                if (tie && k + 1 < bz16::arpid::kSteps)
                    bar = bar.withRight (bar.getRight() + 8.0f);  // 次の拍へ伸ばす
                g.fillRect (bar);
            }
            // OCT: 真ん中（0）から上下に
            {
                const auto c = cell (bz16::arpid::octave, k).reduced (4.0f, 3.0f);
                const int oct = juce::roundToInt (params[bz16::arpid::octave][k]->convertFrom0to1 (value (bz16::arpid::octave, k)));
                const float mid = c.getCentreY(), unit = c.getHeight() / 4.0f;
                g.setColour (track);
                g.fillRect (c.getX(), mid - 0.5f, c.getWidth(), 1.0f);
                if (oct != 0)
                {
                    g.setColour (ink);
                    const float y = mid - unit * (float) oct;
                    g.fillRect (juce::Rectangle<float> (c.getX(), juce::jmin (y, mid), c.getWidth(), std::abs (y - mid)));
                }
            }
            // STEP: 鳴らす = 塗った四角、休み = 枠だけ
            {
                const auto c = cell (bz16::arpid::play, k).reduced (6.0f, 4.0f);
                g.setColour ((play ? modulator : textDim).withMultipliedAlpha (alpha));
                if (play)
                    g.fillRoundedRectangle (c, 2.5f);
                else
                    g.drawRoundedRectangle (c.reduced (0.5f), 2.5f, 1.0f);
            }
        }

        // 4 拍ごとの区切りと段の枠
        for (int lane = 0; lane < bz16::arpid::kLanes; ++lane)
        {
            const auto a = laneArea (lane).toFloat();
            for (int k = 4; k < bz16::arpid::kSteps; k += 4)
            {
                g.setColour (k % 16 == 0 ? textDim.withAlpha (0.7f) : track);
                g.fillRect ((float) kLabelW + w * (float) k - 0.5f, a.getY(), 1.0f, a.getHeight());
            }
            g.setColour (panelEdge);
            g.drawRect (a, 1.0f);
        }
        // 長さの終わり
        g.setColour (carrier);
        g.fillRect (juce::jmin ((float) getWidth() - 2.0f, (float) kLabelW + w * (float) len - 1.0f), (float) kNumH, 2.0f, bottom - (float) kNumH);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const auto p = e.getPosition();
        dragLane = -1;
        lastStep = -1;
        if (p.x < kLabelW)
            return;
        if (p.y < kNumH)  // 番号: そこまでの長さに
        {
            set (lengthParam, lengthParam->convertTo0to1 ((float) (stepAt (p.x) + 1)));
            return;
        }
        for (int lane = 0; lane < bz16::arpid::kLanes; ++lane)
            if (laneArea (lane).expanded (0, 3).contains (p))
                dragLane = lane;
        if (dragLane == bz16::arpid::play)
            paintValue = value (bz16::arpid::play, stepAt (p.x)) > 0.5f ? 0.0f : 1.0f;  // 最初の拍を反転し、なぞった拍も同じに
        drawAt (p);
    }

    void mouseDrag (const juce::MouseEvent& e) override { drawAt (e.getPosition()); }

    void mouseUp (const juce::MouseEvent&) override
    {
        for (auto* prm : touched)
            prm->endChangeGesture();
        touched.clear();
        dragLane = -1;
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        const auto p = e.getPosition();
        if (p.x < kLabelW)
            return;
        for (int lane = 0; lane < bz16::arpid::kLanes; ++lane)
            if (lane != bz16::arpid::play && laneArea (lane).expanded (0, 3).contains (p))
                set (params[lane][stepAt (p.x)], params[lane][stepAt (p.x)]->getDefaultValue());
    }

    ~ArpStepGrid() override
    {
        for (auto* prm : touched)  // なぞっている途中で画面が閉じた
            prm->endChangeGesture();
    }

private:
    BZ16Processor& processor;
    juce::RangedAudioParameter* params[bz16::arpid::kLanes][bz16::arpid::kSteps] {};
    juce::RangedAudioParameter* lengthParam = nullptr;
    std::set<juce::RangedAudioParameter*> touched;  // このドラッグで触った値（離したときにまとめて終える）
    int dragLane = -1, lastStep = -1;
    float lastNorm = 0.0f, paintValue = 1.0f;

    bool isTie (int k) const { return params[bz16::arpid::gate][k]->convertFrom0to1 (value (bz16::arpid::gate, k)) * 0.01f >= bz16::Arpeggiator::kTie; }

    void set (juce::RangedAudioParameter* prm, float norm)
    {
        norm = prm->convertTo0to1 (prm->convertFrom0to1 (norm));  // 刻みに合わせる
        if (touched.insert (prm).second)
            prm->beginChangeGesture();
        if (std::abs (prm->getValue() - norm) > 1.0e-6f)
            prm->setValueNotifyingHost (norm);
    }

    // 段の中の高さを 0〜1 の値に
    float normAt (int lane, int y) const
    {
        const auto a = laneArea (lane).reduced (0, 3);
        const float n = juce::jlimit (0.0f, 1.0f, 1.0f - (float) (y - a.getY()) / (float) juce::jmax (1, a.getHeight()));
        return lane == bz16::arpid::gate && n > 0.96f ? 1.0f : n;  // いちばん上は Tie にしやすく
    }

    void drawAt (juce::Point<int> p)
    {
        if (dragLane < 0)
            return;
        const int k = stepAt (p.x);
        const float n = dragLane == bz16::arpid::play ? paintValue : normAt (dragLane, p.y);
        // 速く動かして飛ばした拍も、間を埋める
        const int from = lastStep < 0 ? k : lastStep;
        const int dir = k >= from ? 1 : -1;
        for (int j = from;; j += dir)
        {
            const float t = k == from ? 1.0f : (float) (j - from) / (float) (k - from);
            set (params[dragLane][j], dragLane == bz16::arpid::play || lastStep < 0 ? n : lastNorm + (n - lastNorm) * t);
            if (j == k)
                break;
        }
        lastStep = k;
        lastNorm = n;
    }
};

class ArpView final : public juce::Component, private juce::Timer {
public:
    explicit ArpView(BZ16Processor& p) : proc(p), grid(p)
    {
        for (auto [b, id, text] : {std::tuple {&on, "arp", "Arp"}, std::tuple {&latch, "arplatch", "Latch"}}) {
            b->setButtonText(text);
            b->setWantsKeyboardFocus(false);
            addAndMakeVisible(*b);
            buttonAttachments.push_back(std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.apvts, id, *b));
        }
        const char* cid[] = {"arpmode", "arpoct", "arprate"};
        const char* cname[] = {"Mode", "Range", "Rate"};
        for (size_t i = 0; i < boxes.size(); ++i) {
            auto& c = boxes[i];
            c.box.addItemList(dynamic_cast<juce::AudioParameterChoice*>(p.apvts.getParameter(cid[i]))->choices, 1);
            c.box.setWantsKeyboardFocus(false);
            addAndMakeVisible(c.box);
            c.attachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(p.apvts, cid[i], c.box);
            c.label.setText(cname[i], juce::dontSendNotification);
            c.label.setJustificationType(juce::Justification::centredRight);
            addAndMakeVisible(c.label);
        }
        const char* kid[] = {"arplen", "arpswing", "arpbpm"};
        const char* kname[] = {"Length", "Swing", "Tempo"};
        for (size_t i = 0; i < knobs.size(); ++i) {
            auto& k = knobs[i];
            k.slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            k.slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 56, 16);
            k.slider.setWantsKeyboardFocus(false);
            addAndMakeVisible(k.slider);
            k.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(p.apvts, kid[i], k.slider);
            k.label.setText(kname[i], juce::dontSendNotification);
            k.label.setJustificationType(juce::Justification::centred);
            addAndMakeVisible(k.label);
        }
        resetButton.setWantsKeyboardFocus(false);
        resetButton.onClick = [this] { proc.resetArpSteps(); };
        addAndMakeVisible(resetButton);
        addAndMakeVisible(grid);
        applyLanguage();
    }

    void applyLanguage()
    {
        using Lang::tr;
        on.setTooltip(tr("押さえた和音を、1 音ずつの並びにして鳴らす。プリセットに保存します", "Plays the chord you hold as a pattern of single notes. Saved with the preset"));
        latch.setTooltip(tr("鍵盤を離しても鳴らし続ける。次の和音を弾くと入れ替わる", "Keeps playing after you let go. The next chord replaces it"));
        boxes[0].box.setTooltip(tr("音の順番。Played は押した順、Random は順不同、Chord は毎回押さえた音を全部鳴らす",
                                   "Order of the notes. Played is the order you pressed them, Random has no fixed order, Chord plays all held notes on every step"));
        boxes[1].box.setTooltip(tr("何オクターブ上まで登るか", "Number of octaves the pattern climbs"));
        boxes[2].box.setTooltip(tr("1 ステップの長さ（T = 3 連）。再生中は曲の拍の位置に合わせる", "Length of one step (T = triplet), locked to the beat while the DAW plays"));
        knobs[0].slider.setTooltip(tr("何ステップで繰り返すか（1〜32）。ステップの番号のクリックでも決められる",
                                      "Number of steps before the pattern repeats (1 to 32). You can also click a step number"));
        knobs[1].slider.setTooltip(tr("偶数番目のステップを遅らせて、はねさせる（100% で半ステップ）", "Delays every second step (by half a step at 100%)"));
        knobs[2].slider.setTooltip(tr("テンポ（BPM）。DAW のテンポが分からないとき（Standalone など）に使う。ディレイの Sync もこれに従う。プリセットに保存します",
                                      "Tempo (BPM), used when there is no DAW tempo (Standalone). Delay Sync follows it too. Saved with the preset"));
        resetButton.setTooltip(tr("全部のステップを初期値に戻す（鳴らす、強さは最大、長さは半分、オクターブの上げ下げなし）",
                                  "Set every step back to play, full velocity, half gate, no octave shift"));
        repaint();
    }

    ArpStepGrid& getGrid() { return grid; }  // 試験用

    void visibilityChanged() override
    {
        if (isVisible()) {
            timerCallback();
            startTimerHz(30);
        } else
            stopTimer();
    }

    void paint(juce::Graphics& g) override
    {
        g.setColour(ScopeColours::panel);
        for (const auto& r : {settingsPanel, stepsPanel}) g.fillRoundedRectangle(r.toFloat(), 6.f);
        g.setColour(ScopeColours::textDim);
        g.setFont(juce::FontOptions(12.f));
        g.drawFittedText(Lang::tr("段の中をなぞって描きます。ダブルクリックで初期値に。番号をクリックすると、そこまでの長さに。\n"
                                  "GATE は音の長さ。いちばん上は Tie（次のステップへつながる）。離しても鳴り続ける音では、Modulation ページの Release mute を上げると長さの違いが出ます。",
                                  "Drag in the lanes to draw; double-click resets a step. Click a step number to set the length.\n"
                                  "GATE is the note length; the top is Tie (joined to the next step). Sounds that keep ringing after release need Release mute (Modulation page) for the gate to be heard."),
                         hintArea, juce::Justification::centredLeft, 4);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        settingsPanel = r.removeFromTop(86);
        r.removeFromTop(4);
        stepsPanel = r.removeFromTop(198);
        auto row = settingsPanel.reduced(10, 4);
        {
            auto c = row.removeFromLeft(86);
            on.setBounds(c.removeFromTop(40).withSizeKeepingCentre(86, 24));
            latch.setBounds(c.withSizeKeepingCentre(86, 24));
        }
        {
            auto c = row.removeFromLeft(180);
            for (auto& b : boxes) {
                auto line = c.removeFromTop(26).reduced(0, 1);
                b.label.setBounds(line.removeFromLeft(56));
                line.removeFromLeft(4);
                b.box.setBounds(line);
            }
        }
        row.removeFromLeft(12);
        for (auto& k : knobs) {
            auto c = row.removeFromLeft(84).reduced(2, 0);
            k.label.setBounds(c.removeFromTop(16));
            k.slider.setBounds(c);
        }
        resetButton.setBounds(row.removeFromRight(104).withSizeKeepingCentre(104, 26));
        hintArea = row.withTrimmedLeft(16).withTrimmedRight(12);
        grid.setBounds(stepsPanel.reduced(12, 6));
    }

private:
    struct Choice { juce::ComboBox box; juce::Label label; std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> attachment; };
    struct Knob { juce::Slider slider; juce::Label label; std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment; };

    BZ16Processor& proc;
    ArpStepGrid grid;
    juce::ToggleButton on, latch;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>> buttonAttachments;
    std::array<Choice, 3> boxes;
    std::array<Knob, 3> knobs;
    juce::TextButton resetButton {"Reset Steps"};
    juce::Rectangle<int> settingsPanel, stepsPanel, hintArea;
    std::vector<float> shown;  // 前に描いたときの値 (変わったときだけ描き直す)
    int shownHostTempo = -1;

    void timerCallback() override
    {
        std::vector<float> now;
        now.reserve(size_t(bz16::arpid::kLanes * bz16::arpid::kSteps + 2));
        for (int lane = 0; lane < bz16::arpid::kLanes; ++lane)
            for (int k = 0; k < bz16::arpid::kSteps; ++k) now.push_back(grid.value(lane, k));
        now.push_back(float(grid.length()));
        now.push_back(float(proc.arpStepShown.load()));
        if (now != shown) {
            shown = std::move(now);
            grid.repaint();
        }
        // DAW のテンポがあるときは、Tempo のつまみは使わない (DAW に合わせる)
        if (const int host = proc.hasHostTempo() ? 1 : 0; host != shownHostTempo) {
            shownHostTempo = host;
            auto& k = knobs[2];
            k.label.setText(host ? "Tempo (DAW)" : "Tempo", juce::dontSendNotification);
            k.slider.setEnabled(host == 0);
            k.slider.setAlpha(host ? 0.4f : 1.f);
        }
    }
};
