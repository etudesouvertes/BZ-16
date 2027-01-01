// processBlock が、DAW の音のスレッドで安心して動くかどうかの検査（BZ16_RealtimeTest）。
// 1. processBlock の中でメモリを確保・解放しないこと（AD-6・DF-8・RN-64 と同じ）。
//    確保と解放は、ほかのスレッドのロックを待ったり時間が読めなかったりするので、まれな音切れのもとになる。
//    DAW と同じように、音はメッセージスレッドとは別のスレッドで鳴らし、そのあいだメッセージスレッドも動かす。
// 2. --load を付けると、代わりに負荷を測る。バッファーの大きさごとに、1 ブロックの計算にかかった時間を、使える時間と比べる。
// 3. --digest <サンプルレート> を付けると、全部の工場プリセットを同じように演奏して、音の指紋（ハッシュ）を出す。
//    音を変えないはずの変更の前後で出して比べると、1 サンプルでも違えば分かる。
// 使い方: BZ16_RealtimeTest [--load | --digest 48000]。全部通れば終了コード 0（--load と --digest は出すだけ）
#include "AllocationWatch.h"
#include "../Source/Lang.h"
#include "../Source/PluginEditor.h"
#include "../Source/PluginProcessor.h"
#include <chrono>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <numeric>
#include <thread>

namespace
{
using Midi = juce::MidiMessage;

struct Head final : juce::AudioPlayHead
{
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setBpm (133.0);
        p.setPpqPosition (ppq);
        p.setIsPlaying (true);
        return p;
    }
    double ppq = 0.0;
};

void set (BZ16Processor& p, const juce::String& id, float value)
{
    auto* rp = p.apvts.getParameter (id);
    if (rp == nullptr)
    {
        std::cout << "NG  unknown parameter: " << id << "\n";
        std::exit (2);
    }
    rp->setValueNotifyingHost (rp->convertTo0to1 (value));
}

// でたらめに弾く。離鍵・ペダル・ホイール・ベンド・アフタータッチも送る
void play (BZ16Processor&, int b, juce::MidiBuffer& midi, juce::Random& rng)
{
    const int at = rng.nextInt (32);
    if (b % 3 == 0) midi.addEvent (Midi::noteOn (1, 36 + rng.nextInt (60), (juce::uint8) (1 + rng.nextInt (127))), at);
    if (b % 4 == 1) midi.addEvent (Midi::noteOff (1, 36 + rng.nextInt (60)), at);
    if (b % 31 == 7) midi.addEvent (Midi::controllerEvent (1, 64, rng.nextBool() ? 127 : 0), at);
    if (b % 5 == 2) midi.addEvent (Midi::controllerEvent (1, 1, rng.nextInt (128)), at);
    if (b % 7 == 3) midi.addEvent (Midi::pitchWheel (1, rng.nextInt (16384)), at);
    if (b % 6 == 4) midi.addEvent (Midi::channelPressureChange (1, rng.nextInt (128)), at);
    if (b % 6 == 5) midi.addEvent (Midi::aftertouchChange (1, 36 + rng.nextInt (60), rng.nextInt (128)), at);
}

//==============================================================================
struct Case
{
    juce::String name;
    std::function<void (BZ16Processor&)> setup = [] (auto&) {};
    std::function<void (BZ16Processor&, int block, juce::MidiBuffer&, juce::Random&)> each {};  // ブロックごと（音のスレッド。数える範囲の外）
    std::function<void (BZ16Processor&, int round)> onMessageThread {};                         // 鳴らしている間、くり返し
    double seconds = 2.0, sampleRate = 48000.0;
    int block = 256, prepared = 0;  // prepared: prepareToPlay で伝える大きさ（0 なら block と同じ）
    bool playing = false, editor = false, bypass = false;
    int channels = 2;
};

bool run (const Case& c)
{
    const auto owned = std::make_unique<BZ16Processor>();
    auto& p = *owned;
    Head head;
    if (c.playing) p.setPlayHead (&head);
    if (c.channels == 1) p.setBusesLayout ({ {}, { juce::AudioChannelSet::mono() } });
    c.setup (p);
    const int announced = c.prepared > 0 ? c.prepared : c.block;
    p.setRateAndBufferSizeDetails (c.sampleRate, announced);
    p.prepareToPlay (c.sampleRate, announced);
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    if (c.editor) editor.reset (p.createEditorAndMakeActive());
    AllocationWatch::pumpMessages();

    AllocationWatch::Record record;
    float peak = 0.0f;
    std::atomic<bool> done { false };
    std::thread audio ([&]
    {
        juce::Random rng (1);
        juce::AudioBuffer<float> buffer (p.getTotalNumOutputChannels(), c.block);
        const int blocks = (int) (c.seconds * c.sampleRate / c.block);
        for (int b = 0; b < blocks; ++b)
        {
            juce::MidiBuffer midi;
            midi.ensureSize (2048);  // JUCE の VST3 と同じ大きさを先に取っておく
            c.each (p, b, midi, rng);
            {
                const AllocationWatch::Scope watch (record);
                if (c.bypass && b % 40 >= 20) p.processBlockBypassed (buffer, midi);
                else                          p.processBlock (buffer, midi);
            }
            peak = juce::jmax (peak, buffer.getMagnitude (0, c.block));
            head.ppq += c.block / c.sampleRate * 133.0 / 60.0;
            if (b % 8 == 0) std::this_thread::yield();
        }
        done = true;
    });
    for (int round = 0; ! done; ++round)
    {
        if (c.onMessageThread) c.onMessageThread (p, round);
        AllocationWatch::pumpMessages();
        juce::Thread::sleep (1);
    }
    audio.join();
    AllocationWatch::pumpMessages();
    if (editor != nullptr) p.editorBeingDeleted (editor.get());
    editor.reset();
    p.setPlayHead (nullptr);

    // 音が出ていなければ、確かめたことにならない
    const bool sounded = peak > 1.0e-3f && std::isfinite (peak), clean = record.allocations == 0 && record.frees == 0;
    std::cout << (clean && sounded ? "OK  " : "NG  ") << c.name << ": " << record.allocations << " allocations, " << record.frees << " frees"
              << (sounded ? "" : "  (no sound)") << "\n";
    for (const auto& line : AllocationWatch::describe (record)) std::cout << "      " << line << "\n";
    return clean && sounded;
}

// 数える仕組みそのものの検査: malloc・new・JUCE の配列を見つけ、スコープの外とほかのスレッドは数えない
bool watchWorks()
{
    auto count = [] (const std::function<void()>& work)
    {
        AllocationWatch::Record r;
        {
            const AllocationWatch::Scope watch (r);
            work();
        }
        return std::pair { r.allocations, r.frees };
    };
    void* volatile p = nullptr;
    const bool heap = count ([&] { p = std::malloc (100); std::free (p); }) == std::pair { 1, 1 };
    const bool object = count ([&] { p = ::operator new (100); ::operator delete (p); }) == std::pair { 1, 1 };
    const bool buffer = count ([&] { juce::AudioBuffer<float> b (2, 512); p = b.getWritePointer (0); }).first >= 1;
    const bool nothing = count ([] {}) == std::pair { 0, 0 };
    bool otherThread = false;
    {
        std::atomic<int> step { 0 };
        std::thread other ([&] { while (step == 0) std::this_thread::yield(); void* volatile q = std::malloc (100); std::free (q); step = 2; });
        otherThread = count ([&] { step = 1; while (step != 2) std::this_thread::yield(); }) == std::pair { 0, 0 };
        other.join();
    }
    const bool ok = heap && object && buffer && nothing && otherThread;
    std::cout << (ok ? "OK  " : "NG  ") << "the watch itself: malloc " << heap << ", new " << object << ", AudioBuffer " << buffer
              << ", nothing " << nothing << ", other thread " << otherThread << "\n";
    return ok;
}

void randomShape (BZ16Processor& p, int seed)
{
    juce::Random rng (seed);
    auto h = p.getCustomHeights();
    for (auto& x : h) x = rng.nextDouble() * 2 - 1;
    p.setCustomHeights (h);
}

bool allocationTest()
{
    std::vector<Case> cases;
    auto add = [&cases] (Case c) { if (! c.each) c.each = play; cases.push_back (std::move (c)); };
    for (const double sr : { 44100.0, 96000.0 })
        for (const int block : { 32, 512 })
            add ({ .name = juce::String (sr, 0) + " Hz, block " + juce::String (block), .sampleRate = sr, .block = block });
    add ({ .name = "mono output", .channels = 1 });
    add ({ .name = "blocks larger than announced", .block = 2048, .prepared = 256 });
    add ({ .name = "blocks larger than announced, mono", .block = 2048, .prepared = 256, .channels = 1 });
    add ({ .name = "every rebar bundle and key", .setup = [] (auto& p) { set (p, "body", 6); }, .each = [] (auto& p, int b, auto& midi, auto&)
           {
               if (b % 61 == 0) set (p, "rebarshape", (float) (b / 61 % 3));
               midi.addEvent (Midi::noteOn (1, 36 + b % 61, (juce::uint8) 100), 0);
           } });
    // 8 つの Body を、鳴らしながら順に切り替える（ユニゾンと縁・形の選択も）
    add ({ .name = "every body, unison 8", .setup = [] (auto& p) { set (p, "unison", 8); }, .each = [] (auto& p, int b, auto& midi, auto& rng)
           {
               if (b % 25 == 0)
                   for (auto* id : { "body", "plateshape", "drumshape", "edge", "rodshape", "barprofile", "mallet", "material", "combshape", "rebarshape", "springshape" })
                   {
                       auto* rp = p.apvts.getParameter (id);
                       rp->setValueNotifyingHost (juce::String (id) == "body" ? rp->convertTo0to1 ((float) (b / 25 % 8)) : rng.nextFloat());
                   }
               play (p, b, midi, rng);
           }, .seconds = 4.5 });
    add ({ .name = "drum with air, kettle, shell and snare", .setup = [] (auto& p) { set (p, "body", 1); for (auto* id : { "air", "kettle", "shell", "snare", "tensionbend" }) set (p, id, 1); } });
    add ({ .name = "all effects on", .setup = [] (auto& p) { for (auto* id : { "drive", "chorus", "flanger", "delay", "reverb" }) set (p, id, 1); } });
    // DAW のオートメーション: 毎ブロック、つまみをでたらめに動かす（音量は残す）
    add ({ .name = "every parameter automated", .each = [] (auto& p, int b, auto& midi, auto& rng)
           {
               const auto& all = p.getParameters();
               for (int i = 0; i < 16; ++i)
                   if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (all[rng.nextInt (all.size())]); rp->getParameterID() != "volume")
                       rp->setValueNotifyingHost (rng.nextFloat());
               play (p, b, midi, rng);
           }, .seconds = 6.0, .playing = true });
    add ({ .name = "strike and pickup positions moved", .setup = [] (auto& p) { set (p, "pickup", 1); set (p, "plateshape", 4); randomShape (p, 1); }, .each = [] (auto& p, int b, auto& midi, auto& rng)
           {
               for (auto* id : { "strikex", "strikey", "pickuplx", "pickuply", "pickuprx", "pickupry" }) p.apvts.getParameter (id)->setValueNotifyingHost (rng.nextFloat());
               play (p, b, midi, rng);
           } });
    for (const bool song : { false, true })
        add ({ .name = juce::String ("arpeggiator, ") + (song ? "song playing" : "song stopped"), .setup = [] (auto& p) { set (p, "arp", 1); }, .each = [] (auto& p, int b, auto& midi, auto& rng)
               {
                   if (b % 60 == 0) set (p, "arpmode", (float) (b / 60 % 6));
                   if (b % 150 == 149) set (p, "arp", b / 150 % 2 == 0 ? 0.0f : 1.0f);
                   play (p, b, midi, rng);
               }, .playing = song });
    add ({ .name = "CC 120 / 121 / 123", .each = [] (auto& p, int b, auto& midi, auto& rng)
           {
               play (p, b, midi, rng);
               if (b % 20 == 15) midi.addEvent (Midi::controllerEvent (1, b / 20 % 3 == 0 ? 120 : b / 20 % 3 == 1 ? 121 : 123, 0), 40);
           } });
    add ({ .name = "DAW bypass on / off", .bypass = true });
    add ({ .name = "host stops processing (reset)", .each = [] (auto& p, int b, auto& midi, auto& rng) { if (b % 40 == 0) p.reset(); play (p, b, midi, rng); } });
    add ({ .name = "editor open", .editor = true });
    add ({ .name = "keys played on the screen", .onMessageThread = [] (auto& p, int round)
           { if (round % 2 == 0) p.keyboardState.noteOn (1, 48 + round / 2 % 24, 0.8f); else p.keyboardState.noteOff (1, 48 + round / 2 % 24, 0.0f); }, .editor = true });
    // 形を描く・プリセットとプロジェクトを読む: 別のスレッドが計算した形を、鳴らしながら受け取る
    add ({ .name = "shapes drawn while playing", .setup = [] (auto& p) { set (p, "plateshape", 4); }, .each = [] (auto& p, int b, auto& midi, auto& rng)
           {
               juce::Thread::sleep (b % 4 == 0 ? 1 : 0);  // 計算が追いつくよう、少しゆっくり鳴らす
               if (b % 200 == 0) { set (p, "body", (float) (b / 200 % 4)); set (p, "rodshape", 5); set (p, "barprofile", 1); set (p, "drumshape", 1); }
               play (p, b, midi, rng);
           }, .onMessageThread = [] (auto& p, int round)
           {
               if (round % 100 == 0) randomShape (p, round);
               if (round % 100 == 50) { auto c = p.getBarCtrl(); c[1] = 0.5 + 0.4 * std::sin (round); p.setBarCtrl (c); auto r = p.getRodCtrl(); r.kappa[0] += 0.2; p.setRodCtrl (r); }
           }, .seconds = 12.0 });
    add ({ .name = "every factory preset, and projects opened", .each = [] (auto& p, int b, auto& midi, auto& rng) { juce::Thread::sleep (b % 2); play (p, b, midi, rng); },
           .onMessageThread = [] (auto& p, int round)
           {
               if (round % 12 == 0) p.loadFactoryPreset (round / 12 % p.getNumPrograms());
               if (round % 120 == 6) { juce::MemoryBlock m; p.getStateInformation (m); p.setStateInformation (m.getData(), (int) m.getSize()); }
           }, .seconds = 12.0 });
    add ({ .name = "program chosen on the audio thread", .each = [] (auto& p, int b, auto& midi, auto& rng) { juce::Thread::sleep (b % 2); if (b % 60 == 30) p.setCurrentProgram (b / 60 % p.getNumPrograms()); play (p, b, midi, rng); } });
    add ({ .name = "SysEx", .each = [] (auto& p, int b, auto& midi, auto& rng)
           {
               static const juce::uint8 data[24] { 0x43 };
               if (b % 10 == 0) midi.addEvent (Midi::createSysExMessage (data, (int) sizeof data), 0);
               play (p, b, midi, rng);
           } });
    add ({ .name = "SysEx while bypassed", .each = [] (auto& p, int b, auto& midi, auto& rng)
           {
               static const juce::uint8 data[24] { 0x43 };
               if (b % 10 == 0) midi.addEvent (Midi::createSysExMessage (data, (int) sizeof data), 0);
               play (p, b, midi, rng);
           }, .bypass = true });
    bool ok = true;
    for (const auto& c : cases) ok &= run (c);
    return ok;
}

//==============================================================================
// 負荷。同じ演奏を何度かくり返し、ブロックごとに一番速かった回を取る（ほかの仕事に割り込まれた時間を除き、計算そのものの時間を見るため）
struct Load
{
    juce::String name;
    std::function<void (BZ16Processor&)> setup;
    bool roll = false;  // 1 打ずつ重ねる代わりに、16 の鍵を 0.25 秒ごとに同時に叩く
};
struct Result { double average = 0, p99 = 0, worst = 0, first = 0; int late = 0, half = 0; };

Result measure (const Load& l, double fs, int block, double seconds, int passes)
{
    const int blocks = (int) (seconds * fs / block);
    std::vector<double> best ((size_t) blocks, 1e9);
    const auto p = std::make_unique<BZ16Processor>();
    l.setup (*p);
    for (int pass = 0; pass < passes; ++pass)
    {
        juce::AudioBuffer<float> buffer (2, block);
        juce::MidiBuffer midi;
        p->setRateAndBufferSizeDetails (fs, block);
        p->setNonRealtime (true);   // 描いた形の計算が終わるのを待つ
        p->prepareToPlay (fs, block);
        p->processBlock (buffer, midi);
        p->setNonRealtime (false);
        p->prepareToPlay (fs, block);
        for (int b = 0; b < blocks; ++b)
        {
            midi.clear();
            const int at = b * block;
            auto hit = [&] (double t, int key) { if (const int when = (int) (t * fs); when >= at && when < at + block) midi.addEvent (Midi::noteOn (1, key, (juce::uint8) 115), when - at); };
            if (l.roll) { for (int r = 0; r * 0.25 < seconds; ++r) for (int i = 0; i < 16; ++i) hit (r * 0.25, 40 + i * 3 + r % 3); }
            else for (int i = 0; i * 0.05 < seconds; ++i) hit (i * 0.05, 40 + i * 7 % 48);
            const auto t0 = std::chrono::steady_clock::now();
            p->processBlock (buffer, midi);
            best[(size_t) b] = std::min (best[(size_t) b], std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count() * fs / block * 100);
        }
    }
    Result r;
    r.first = best[0];  // 始めのブロックは、メモリを初めて読むぶん重い。ほかとは分けて見る
    best.erase (best.begin());
    r.average = std::accumulate (best.begin(), best.end(), 0.0) / (double) best.size();
    for (const double x : best) { r.late += x > 100; r.half += x > 50; }
    std::sort (best.begin(), best.end());
    r.p99 = best[(size_t) ((double) (best.size() - 1) * 0.999)];
    r.worst = best.back();
    return r;
}

void print (const juce::String& name, double fs, int block, const Result& r)
{
    char s[220];
    std::snprintf (s, sizeof s, "%-44s  %4.0fk  %5d  %6.1f%%  %6.1f%%  %6.1f%%  %5d %5d  %5.0f%%\n", name.toRawUTF8(), fs / 1000, block, r.average, r.p99, r.worst, r.late, r.half, r.first);
    std::cout << s;
}

void loadTest()
{
    juce::Process::setPriority (juce::Process::HighPriority);
    std::cout << "load: time to compute one block / time available (100 % = dropout). late = blocks over 100 %, over 50 %\n"
              << juce::String ("case").paddedRight (' ', 44) << "  rate  block  average   99.9%    worst   late  >50%   first\n";
    // 1. 工場プリセットを全部（48 kHz、128 サンプル）。重い順に 12 個だけ出す
    int count = 0;
    juce::StringArray names;
    { BZ16Processor p; count = p.getNumPrograms(); for (int i = 0; i < count; ++i) names.add (p.getProgramName (i)); }
    std::vector<std::pair<Result, int>> all;
    for (int i = 0; i < count; ++i) all.push_back ({ measure ({ names[i], [i] (auto& p) { p.loadFactoryPreset (i); } }, 48000.0, 128, 1.0, 2), i });
    std::sort (all.begin(), all.end(), [] (const auto& a, const auto& b) { return a.first.worst > b.first.worst; });
    std::cout << "-- the 12 heaviest of " << count << " factory presets, a hit every 0.05 s\n";
    for (int i = 0; i < juce::jmin (12, count); ++i) print (names[all[(size_t) i].second], 48000.0, 128, all[(size_t) i].first);
    // 2. 一番重いプリセットと、つまみを重い側にした場面を、バッファーの大きさごとに
    std::cout << "-- by buffer size\n";
    const int worst = all[0].second;
    const auto fx = [] (auto& p) { for (auto* id : { "drive", "chorus", "flanger", "delay", "reverb" }) set (p, id, 1); };
    std::vector<Load> loads {
        { "start-up sound, a hit every 0.05 s", [] (auto&) {} },
        { names[worst], [worst] (auto& p) { p.loadFactoryPreset (worst); } },
        { "start-up sound, 16 keys at once", [] (auto&) {}, true },
        { "drum with everything, FX, 16 keys at once", [fx] (auto& p) { set (p, "body", 1); for (auto* id : { "air", "kettle", "shell", "snare", "tensionbend" }) set (p, id, 1); fx (p); }, true },
        { "gong, all effects, 16 keys at once", [fx] (auto& p) { set (p, "body", 4); fx (p); }, true },
        { "spring, scrape, 16 keys at once", [] (auto& p) { set (p, "body", 7); set (p, "scrape", 1); }, true },
    };
    for (const double fs : { 48000.0, 96000.0 })
        for (const auto& l : loads)
            for (const int block : { 32, 128, 512 }) print (l.name, fs, block, measure (l, fs, block, 1.0, 3));
}

//==============================================================================
std::vector<float> perform (BZ16Processor& p, double fs, int block, int announced, double seconds, int seed)
{
    Head head;
    p.setPlayHead (&head);
    p.setNonRealtime (true);  // 描いた形の計算を待つ
    p.setRateAndBufferSizeDetails (fs, announced);
    p.prepareToPlay (fs, announced);
    juce::Random rng (seed);
    const int channels = p.getTotalNumOutputChannels();
    juce::AudioBuffer<float> buffer (channels, block);
    std::vector<float> out;
    for (int b = 0; b < (int) (seconds * fs / block); ++b)
    {
        juce::MidiBuffer midi;
        play (p, b, midi, rng);
        p.processBlock (buffer, midi);
        for (int ch = 0; ch < channels; ++ch) out.insert (out.end(), buffer.getReadPointer (ch), buffer.getReadPointer (ch) + block);
        head.ppq += block / fs * 133.0 / 60.0;
    }
    p.setPlayHead (nullptr);
    return out;
}

// 伝えたより大きいブロックは区切って作る。区切っても、区切らずに作った音と同じこと（ステレオとモノラル、アルペジエーターと拍の位置も）
bool splitTest()
{
    bool ok = true;
    for (const bool mono : { false, true })
        for (const bool arp : { false, true })
        {
            std::vector<float> x[2];
            for (int i = 0; i < 2; ++i)
            {
                BZ16Processor p;
                if (mono) p.setBusesLayout ({ {}, { juce::AudioChannelSet::mono() } });
                set (p, "arp", arp ? 1.0f : 0.0f);
                set (p, "delay", 1);
                x[i] = perform (p, 48000.0, 2048, i == 0 ? 2048 : 300, 4.0, 7);
            }
            float worst = 0.0f, peak = 0.0f;
            for (size_t i = 0; i < x[0].size(); ++i) { worst = juce::jmax (worst, std::abs (x[0][i] - x[1][i])); peak = juce::jmax (peak, std::abs (x[0][i])); }
            const bool same = x[0].size() == x[1].size() && worst <= 1.0e-4f * peak && peak > 1.0e-3f;
            ok &= same;
            std::cout << (same ? "OK  " : "NG  ") << "split blocks sound the same, " << (mono ? "mono" : "stereo") << (arp ? ", arp" : "") << ": peak " << peak << ", difference " << worst << "\n";
        }
    return ok;
}

void digest (double fs)
{
    const int count = BZ16Processor().getNumPrograms();
    for (int i = 0; i < count; ++i)
    {
        BZ16Processor p;
        p.loadFactoryPreset (i);
        const int block = i % 3 == 0 ? 64 : i % 3 == 1 ? 256 : 441;
        const auto x = perform (p, fs, block, block, 3.0, i + 1);
        std::uint64_t h = 14695981039346656037ull;
        float peak = 0.0f;
        for (const float v : x)
        {
            std::uint32_t bits;
            std::memcpy (&bits, &v, 4);
            h = (h ^ bits) * 1099511628211ull;
            peak = juce::jmax (peak, std::abs (v));
        }
        char line[200];
        std::snprintf (line, sizeof line, "%.0f  %3d  %-32s %8zu  peak %.5f  %016llx\n", fs, block, p.getProgramName (i).toRawUTF8(), x.size(), peak, (unsigned long long) h);
        std::cout << line;
    }
}
}

int main (int argc, char** argv)
{
    std::cout << std::unitbuf;
    juce::ScopedJuceInitialiser_GUI juceInit;
    Lang::set (Lang::Id::en, false);
    const bool load = argc > 1 && juce::String (argv[1]) == "--load";
    BZ16Processor::setShapeCacheFolder ({});  // PC に保存した形は使わない（ユーザーの保存も汚さない）
    if (argc > 2 && juce::String (argv[1]) == "--digest")
    {
        digest (juce::String (argv[2]).getDoubleValue());
        return 0;
    }
    if (load)
    {
        loadTest();
        return 0;
    }
    if (! AllocationWatch::install())
    {
        std::cout << "NG  could not watch memory allocation\n";
        return 1;
    }
    bool ok = watchWorks();
    if (ok) { ok = allocationTest(); ok &= splitTest(); }
    std::cout << "\n" << (ok ? "All passed" : "FAILED") << "\n";
    return ok ? 0 : 1;
}
