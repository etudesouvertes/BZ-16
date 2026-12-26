// 画面下の鍵盤 (C1〜C8)。PC キーボードでも弾ける (並びは DF-8・AD-6 と同じ):
//   下の段 Z S X D C V G B H N J M , L . ; /   上の段 Q 2 W 3 E R 5 T 6 Y 7 U I 9 O 0 P (1 オクターブ上)
// 2 つの段は C〜E の 5 つが同じ音になる。JUCE の割り当ては 1 つの音に 1 つのキーしか持てないので、キーの読み取りは自分で行う
#pragma once
#include <functional>
#include <juce_audio_utils/juce_audio_utils.h>

class PlayKeyboard final : public juce::MidiKeyboardComponent {
public:
    static constexpr int kMinOctave = 2, kMaxOctave = 8, kDefaultOctave = 5;  // 5 なら Z = C4 (ノート 60)
    static constexpr int kLowest = 24, kHighest = 108, kNumWhiteKeys = 50;    // C1〜C8
    static constexpr float kPcVelocity = 0.8f;                                // PC キーで弾く強さ

    explicit PlayKeyboard(juce::MidiKeyboardState& s) : MidiKeyboardComponent(s, horizontalKeyboard), notes(s) { clearKeyMappings(); }

    std::function<bool(juce::juce_wchar)> isKeyDown = [](juce::juce_wchar c) { return juce::KeyPress(int(c)).isCurrentlyDown(); };  // 試験で差し替える

    // Z のキーで鳴る音のオクターブ。PC キーで鳴らしている音は離す
    void setPcOctave(int octave)
    {
        octave = juce::jlimit(kMinOctave, kMaxOctave, octave);
        if (octave != pcOctave) releasePcKeys();
        pcOctave = octave;
    }
    int getPcOctave() const { return pcOctave; }

    bool keyStateChanged(bool) override
    {
        juce::BigInteger wanted;
        for (int row = 0; row < 2; ++row) {
            const auto& keys = row == 0 ? lowerRow() : upperRow();
            for (int i = 0; i < keys.length(); ++i)
                if (const int note = 12 * (pcOctave + row) + i; note < 128 && isKeyDown(keys[i])) wanted.setBit(note);
        }
        if (wanted == held) return false;
        const auto before = held;
        held = wanted;
        for (int n = 0; n < 128; ++n) {
            if (before[n] && !wanted[n]) notes.noteOff(getMidiChannel(), n, 0.f);
            if (wanted[n] && !before[n]) notes.noteOn(getMidiChannel(), n, kPcVelocity);
        }
        return true;
    }

    // 弾くキーは受け取ったことにする (DAW のショートカットへ渡さない)
    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key.getModifiers().isAnyModifierKeyDown()) return false;
        const auto c = juce::CharacterFunctions::toLowerCase(juce::juce_wchar(key.getKeyCode()));
        return lowerRow().containsChar(c) || upperRow().containsChar(c);
    }

    void focusLost(FocusChangeType type) override
    {
        releasePcKeys();
        MidiKeyboardComponent::focusLost(type);
    }

private:
    juce::MidiKeyboardState& notes;
    juce::BigInteger held;
    int pcOctave = kDefaultOctave;

    static const juce::String& lowerRow() { static const juce::String s("zsxdcvgbhnjm,l.;/"); return s; }
    static const juce::String& upperRow() { static const juce::String s("q2w3er5t6y7ui9o0p"); return s; }

    void releasePcKeys()
    {
        for (int n = 0; n < 128; ++n)
            if (held[n]) notes.noteOff(getMidiChannel(), n, 0.f);
        held.clear();
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PlayKeyboard)
};
