#pragma once
#include "ArpParams.h"
#include "AudioTap.h"
#include "BarStatus.h"
#include "RodStatus.h"
#include "CustomStatus.h"
#include "Effects.h"
#include "Engine.h"

namespace bz16 { class CustomBuilder; class BarBuilder; class RodBuilder; }
#include <juce_audio_processors/juce_audio_processors.h>

class BZ16Processor : public juce::AudioProcessor {
public:
    BZ16Processor();
    ~BZ16Processor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override { pendingSoundOff = true; }  // 音を作るスレッドで止める (reset はほかのスレッドから呼ばれうる)
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override;  // 板の余韻 (10 秒、ゴングは 30 秒) ＋ディレイとリバーブ。上限 40 秒

    // DAW のプログラム一覧 = 工場出荷のプリセット
    int getNumPrograms() override { return juce::jmax(1, factory.size()); }
    int getCurrentProgram() override { return currentProgram.load(); }
    void setCurrentProgram(int i) override;  // 今と同じ番号なら何もしない (ホストが起動時に 0 を送っても状態を上書きしない)
    const juce::String getProgramName(int i) override { return juce::isPositiveAndBelow(i, factory.size()) ? factory[i].name : juce::String(); }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    juce::MidiKeyboardState keyboardState;  // 画面の鍵盤 (PC のキーボードでも弾ける)
    AudioTap scopeTap;  // Scope ページ用の出力のコピー (左右の平均)
    // モジュレーションホイールとアフタータッチ (0〜1)。MIDI と画面の確認用スライダーの、最後に動かした方
    std::atomic<float> wheel {0.f}, channelPressure {0.f};
    std::atomic<float> pitchWheel {0.f};        // ピッチベンド (−1〜1)。同じく MIDI と画面のスライダー
    std::atomic<bool> pendingSoundOff {false};  // reset() を受けた (次のブロックの初めに全部の音を止める)

    // 描いた形 (Plate shape・Drum shape: Custom)。高さは apvts.state のプロパティ "custom"、輪郭は "outline" に16個の数で保存する
    using Heights = bz16::CustomHeights;
    using Outline = bz16::CustomOutline;
    Heights getCustomHeights() const;
    Outline getCustomOutline() const;          // 保存がなければ今の輪郭 (角の丸い正方形)
    void setCustomHeights(const Heights& h);  // 保存して計算を頼む (メッセージスレッドから)
    void setCustomShape(const Heights& h, const Outline& o);
    bz16::CustomStatus customStatus() const;
    // 描いた Bar の削り (Bar shape: Custom)。apvts.state のプロパティ "barcustom" に 5 つの数で保存する
    bz16::BarCtrl getBarCtrl() const;           // 保存がなければ初期値 (既存の Bar の Morph 1 の形)
    void setBarCtrl(const bz16::BarCtrl& c);   // 保存して計算を頼む (メッセージスレッドから)
    void requestBarTune(double r2, double r3); // 倍音の比から削りを求める (結果は barStatus().tunedCtrl)
    bz16::BarStatus barStatus() const;
    // 描いた Rod の曲げ・ねじれ (Rod shape: Custom)。apvts.state のプロパティ "rodcustom" に 26 の数 (κ 13 個、τ 13 個) で保存する
    bz16::RodCtrl getRodCtrl() const;          // 保存がなければ初期値 (Fork)
    void setRodCtrl(const bz16::RodCtrl& c);  // 保存して計算を頼む (メッセージスレッドから)
    bz16::RodStatus rodStatus() const;

    // 設定ファイル (JSON): 全パラメーターと描いた形の高さ。失敗したら理由を返す (成功は空)
    juce::String savePreset(const juce::File& f) const;
    juce::String loadPreset(const juce::File& f);
    juce::String loadFactoryPreset(int i);  // 同じ番号でも読み直す (画面から選んだとき)
    int shownPreset() const { return presetShown.load(); }  // 最後に読んだものが工場プリセットならその番号、ほかは -1 (画面の欄の名前)
    struct FactoryPreset { juce::String name, json; };
    const juce::Array<FactoryPreset>& factoryPresets() const { return factory; }
    static juce::File presetFolder();  // 書類/Etudes ouvertes/BZ-16/Presets
    // 描いた形の計算結果を保存するフォルダー (%LOCALAPPDATA%/Etudes ouvertes/BZ-16/ShapeCache。消してもよい。次に使うときに計算し直す)。
    // 試験では setShapeCacheFolder で替える (空のファイルなら保存しない)。その後に作ったプロセッサーから効く
    static juce::File shapeCacheFolder();
    static void setShapeCacheFolder(const juce::File& f);

    // 縁を固定した板で、打点・収音点の動きやすさが既定の位置の何倍か (Position ページの警告用)
    float edgeCoupling(int i) const { return engine.edgeCoupling(i); }
    // 画面下の鍵盤 (Mini Keyboard) を出すか。隠しても PC キーボードでは弾ける。プロジェクトに保存する
    std::atomic<bool> miniKeyboardShown {true};
    std::atomic<int> pcKeyOctave {5};  // PC キーボードの Z で鳴る音のオクターブ (5 なら C4)。プロジェクトに保存する
    bool defaultMiniKeyboardShown() const { return wrapperType != wrapperType_VST3; }  // DAW では最初は隠す (AD-6 と同じ)
    // 画面下の小さいスコープ (Mini Scope) を出すか。プロジェクトに保存する。最初は出す (AD-6 と同じ)
    std::atomic<bool> miniScopeShown {true};
    std::atomic<bool> scope3D {false};  // Scope ページを 3D で見るか。プロジェクトに保存する
    // アルペジエーター (Arp ページ)
    std::atomic<int> arpStepShown {-1};  // 今鳴らしているステップ (0〜31)。止まっていれば -1
    bool hasHostTempo() const { return hostBpm.load() > 0; }
    void resetArpSteps();                // 全部のステップを初期値に
    std::atomic<float> uiScale {0.0f};  // 画面の拡大率 (0 = まだ決めていない)。状態に保存する
    int editorPage = 1;  // 画面で開いていたページ (1 = Shape, 2 = Modulation, 3 = Position, 4 = Scope, 5 = Effects, 6 = Arp。最初は Shape)。開き直したときに同じページから始める

    int lastCombNote() const { return engine.lastCombNote(); }  // 最後に弾いたオルゴールの鍵
    int lastRebarNote() const { return engine.lastRebarNote(); }  // 最後に叩いた鉄筋の束の鍵
    int lastSpringNote() const { return engine.lastSpringNote(); }  // 最後に叩いたコイルばねの鍵
    int lastGongNote() const { return engine.lastGongNote(); }  // 最後に叩いたゴングの鍵 (画面の図用、まだなら -1)
    // 棒の表 (画面で倍音の比を出す。読むだけ)
    const bz16::ShapeTable& rodTable() const { return tableR; }

    // 選んだ Body と形を、音源の Surface の番号 (Dome 0〜Free 3、Custom 4、Drumhead 5、Bar 6、Rod 7、Gong 8、Comb 9、Rebar 10、Spring 11) で (BodyParams.h)
    int surfaceIndex() const;
    bool drumOutlineCustom() const;  // Body が Drum で Drum shape が Custom (描いた輪郭で鳴らす)

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    bz16::ShapeTable table;
    bz16::ShapeTable tableC;  // 縁を固定した板
    bz16::ShapeTable tableR;  // 棒 (Bar・Rod)
    bz16::Engine engine;
    std::string tablesJson, tablesJsonC, tablesJsonR;
    std::unique_ptr<bz16::CustomBuilder> builder;
    std::unique_ptr<bz16::BarBuilder> barBuilder;
    void requestBar();
    // メッセージスレッドで 0.2 秒ごとに見るもの (画面を閉じていても): Tune の結果を apvts.state に保存する、
    // 音を作るスレッドから選ばれたプログラムを読む
    struct MessageTimer : juce::Timer {
        BZ16Processor& p;
        explicit MessageTimer(BZ16Processor& o) : p(o) {}
        void timerCallback() override;
    };
    std::unique_ptr<MessageTimer> messageTimer;
    std::unique_ptr<bz16::RodBuilder> rodBuilder;
    void requestRod();
    std::atomic<int> plateBuiltin {-1};  // 描いた高さが既存の形 (Dome 0〜Free 3) と同じ (輪郭も標準) なら、その番号
    void updateCustomFlags();
    static void convertOldSurface(juce::ValueTree& st);
    std::atomic<bool> outlineCustom {false};  // 描いた輪郭が今のもの (角の丸い正方形) と違う (Drumhead の枠を使うか)
    std::vector<float> mono, right;  // 大きさは prepareToPlay で伝えられた最大のブロック
    juce::MidiBuffer shortMidi, partMidi;  // 長いメッセージ (SysEx) を除いた MIDI、区切りの中の MIDI
    juce::MidiBuffer& withoutLongMessages(juce::MidiBuffer& midi);
    void processPart(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi, int start);
    juce::Array<FactoryPreset> factory;
    std::atomic<int> currentProgram {0};
    std::atomic<int> presetShown {0};      // 起動直後の値は最初の工場プリセットと同じなので、その名前を出す
    std::atomic<int> pendingProgram {-1};  // 音を作るスレッドから選ばれたプログラム (MessageTimer が読み込む)
    bool bypassed = false;                 // 前のブロックがバイパスだった (音を作るスレッドだけ)
    juce::String loadPresetText(const juce::String& text, const juce::String& source);
    juce::SmoothedValue<float> volume;
    // 出口のエフェクト (Effects ページ)。テンポは DAW から (なければ Arp ページの Tempo)
    bz16::fx::Chain fxChain;
    bz16::fx::Params fxParams() const;
    std::atomic<double> hostBpm {0};  // DAW のテンポ (分からなければ 0)
    double tempo() const { const double b = hostBpm.load(); return b > 0 ? b : double(apvts.getRawParameterValue("arpbpm")->load()); }
    // 鍵とペダルはアルペジエーターを通して音源へ渡す (切っていても、押さえている鍵を覚えておく)
    bz16::Arpeggiator arp;
    bz16::Arpeggiator::Settings arpSettings;
    bool arpWasOn = false;
    std::atomic<float>* arpRaw[7] {};  // On・Mode・Range・Rate・Length・Swing・Latch
    std::atomic<float>* arpStepRaw[bz16::arpid::kLanes][bz16::arpid::kSteps] {};
    void readArpSettings();
    std::array<float, 128> polyTouch {};  // 押している鍵のポリフォニックアフタータッチ
    float polyTouchMax() const { return *std::max_element(polyTouch.begin(), polyTouch.end()); }
    // オフラインの書き出しで、これから鳴らす形の計算が終わるまで待つ (kShapeWaitSec 秒まで)
    static constexpr double kShapeWaitSec = 120;
    bool shapeWaitGaveUp = false;  // 待ちきれなかった (終わるまでは、ブロックごとに待ち直さない)
    void waitForShapes(const bz16::Engine::Params& p);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BZ16Processor)
};
