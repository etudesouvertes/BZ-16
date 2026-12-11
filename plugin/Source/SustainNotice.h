// 弓・フィードバックが狙ったモードで持続しなかったことを、画面に数秒出す (音源の Engine::checkSustain が見つける)。
// Main ページと Position ページがそれぞれ持つ
#pragma once
#include "Lang.h"
#include "PluginProcessor.h"

struct SustainNotice {
    // 今出す文 (なければ空)。画面のタイマーから呼ぶ
    juce::String poll(const BZ16Processor& p)
    {
        const auto w = p.sustainWarning();
        const auto now = juce::Time::getMillisecondCounter();
        if (seen < 0) seen = w.count;  // 画面を開く前の分は出さない
        if (w.count != seen) {
            seen = w.count;
            note = w.note;
            mode = w.mode;
            until = now + kShowMs;
        }
        if (note < 0 || now >= until) return {};
        const char* modes[] = {"Low", "Mid", "High"};
        const auto name = juce::MidiMessage::getMidiNoteName(note, true, true, 4);
        return name + Lang::tr("：弓・フィードバックが、狙ったモード（", ": the bow / feedback did not sustain the ")
               + modes[juce::jlimit(0, 2, mode)]
               + Lang::tr("）で持続していません。物理モデルなので、形・位置・弓圧・音域によっては、ほかのモードが鳴ります。",
                          " mode. As a physical model, another mode may sound with some shapes, positions, pressures or ranges.");
    }

private:
    static constexpr juce::uint32 kShowMs = 5000;
    int seen = -1, note = -1, mode = 0;
    juce::uint32 until = 0;
};
