// BZ-16 の音源部 (JUCE に依存しない)。16 ボイス、内部はホストの2倍のレート。
// 励振: マレット (叩く)、弓 (Bilbao の摩擦曲線)、フィードバック (E-bow 式)。発音中の変形に対応。
#pragma once
#include "../../cpp/src/AirLoad.h"
#include "../../cpp/src/ModalVoice.h"
#include "../../cpp/src/OutlineGeom.h"
#include "../../cpp/src/ShapeTable.h"
#include "Decimator.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <cmath>
#include <random>
#include <cstdio>
#include <sstream>
#include <string>
#include <vector>

namespace bz16 {

// Drumhead (2026-12-11): 縁を固定した平板に張力をかけ、Shape で張力を変える (data/tables_clamped/drum.bin)。
// Edge によらず縁を固定した板として鳴らす。パラメーターの選択肢では Custom の後 (保存した曲の番号を変えないため)
// Bar・Rod (2026-12-14): 棒 (data/tables_rod、python/rod/export_rod_tables.py)。Bar はまっすぐな長方形の棒で Shape が裏の削り、
// Rod は丸い棒で形は Rod shape (Straight・Fork・Triangle・Helix・Wire) で選ぶ (Shape は効かない)。番号は保存した曲を変えないよう末尾
enum class Surface { Dome = 0, Saddle, Gutter, Free, Custom, Drumhead, Bar, Rod };
constexpr int kCustomSurface = int(Surface::Custom);
constexpr int kDrumSurface = int(Surface::Drumhead);
constexpr int kBarSurface = int(Surface::Bar);
constexpr int kRodSurface = int(Surface::Rod);
inline bool isRodSurface(int s) { return s == kBarSurface || s == kRodSurface; }
constexpr int kNumAxes = 14;  // 表の組ごとの軸の数の上限: 板は 4 曲面 + ドラムヘッド (5〜13 番は使わない)、棒は Bar + 丸い棒 5 + 描いた Bar 4 + 描いた Rod 4
// 曲面 (パラメーターの番号、Custom・棒以外) → 表の軸の番号
inline int axisIndex(int surface) { return surface == kDrumSurface ? 4 : surface; }
// 表の軸の名前 (軸の番号)。板の 5 番は表にないので dome で埋める
inline const char* surfaceKey(int a)
{
    static const char* keys[] = {"dome", "saddle", "gutter", "free", "drum", "-", "-", "-", "-", "-", "-", "-", "-", "-"};
    return keys[a];
}
// 棒の表の組 (縁の番号の代わり) と軸: 0 = Bar、1〜5 = 丸い棒 (Rod shape の順)、6〜9 = 描いた Bar (Bar profile: Custom。
// 作る側が使われていない方に書いて渡す。表には軸を足さず、音を作る側の前計算だけを書き換える)
constexpr int kRodEdge = 2;
constexpr int kNumRodShapes = 5;
constexpr int kBarCustomAxis = 6;  // 描いた Bar の 1 つ目の軸 (6〜9)。弓で押さえたままの音が古い軸を使っていても、次の形を渡せるよう 4 つ
constexpr int kRodCustomAxis = 10;  // 描いた Rod (Rod shape: Custom) の 1 つ目の軸 (10〜13)
constexpr int kCustomPerPool = 4;   // 描いた Bar・描いた Rod の軸の数
inline bool isBarAxis(int a) { return a == 0 || (a >= kBarCustomAxis && a < kRodCustomAxis); }
inline const char* rodKey(int a)
{
    static const char* keys[] = {"bar", "straight", "fork", "triangle", "helix", "wire", "barc0", "barc1", "barc2", "barc3", "rodc0", "rodc1", "rodc2", "rodc3"};
    return keys[a];
}
// 棒の Low・Mid・High で鳴らすモード (bowmap の地図 data/bowmap/bowmap_rod.txt で近傍の成功が多いもの。2026-12-14)。
// Helix はいちばん低いモードが弓の位置で鳴らない (近傍 0) ので Low は 1 番。Triangle の Mid (2 番) は近傍 4 で弱い
constexpr int kBowModesRod[kNumAxes][3] = {{0, 1, 2}, {0, 2, 5}, {0, 1, 4}, {0, 3, 5}, {1, 10, 14}, {0, 4, 6}, {0, 1, 2}, {0, 1, 2}, {0, 1, 2}, {0, 1, 2}, {0, 2, 5}, {0, 2, 5}, {0, 2, 5}, {0, 2, 5}};
// 棒の上の位置 (表の仮の座標 x: 棒の長さを −0.12〜0.12 m に写したもの、y は使わない)。位置は固定 (2026-12-14 ユーザー決定)。
// 棒の端はどの曲げのモードも腹なので、弓は端の近く、収音点は両端 (左は終わりの端、右は始まりの端。Wire の左だけ 0.175)。
// 収音点を端から離すと弓で鳴らすモードの節にかかり、形によって音量が 20dB 以上変わった (edgecheck rodgain)。
// 三角形は端の近く (0.03) では High (モード 5) が鳴りにくいので、Bow mode ごとの点 (Low 0.01、Mid・High 0.20。bowmap で近傍 9・9・9)
constexpr double rodX(double s) { return -0.12 + 0.24 * s; }  // s: 棒の長さに対する割合 → 表の仮の座標
struct RodPositions {
    static constexpr auto x = rodX;
    static constexpr double barStrike = x(0.42), barBow = x(0.01), barPickL = x(0.995), barPickR = x(0.005);
    static constexpr double rodStrike = x(0.15), rodBow = x(0.03), rodPickL = x(0.995), rodPickR = x(0.005);
    static constexpr double triBow[3] = {x(0.01), x(0.20), x(0.20)};
    // 収音点の向き: 表の y が行 (0 = 打点・弓の向き、1 = 収音点 L の向き、2 = 収音点 R の向き。間隔は表の dx = 0.002)。
    // 向きは export_rod_tables.py が形ごとに選ぶ (Helix・Wire は行 0 の向きでは拾いの弱いモードが残った)。
    // Wire の L は端では弱いモードが残るので長さの 0.175 (export_rod_tables.py の PICKUPS と同じ値)
    static constexpr double pickRowL = 0.002, pickRowR = 0.004, wirePickL = x(0.175);
};

enum class Exciter { Mallet = 0, Bow, Feedback };

// 弓・フィードバックで鳴らすモード (地図で、どの形・音域でも安定していたもの)
constexpr int kBowModes[3] = {1, 7, 11};  // Low, Mid, High

// 板の上の位置 (m)。Python の実験と同じ
struct Positions {
    static constexpr double bowX = 0.112, bowY = 0.03;
    static constexpr double pickupX = -0.05, pickupY = -0.045;  // マレット
    // 弓・フィードバックの収音点。Low・Mid・High のモードが4形状・全変形量で節にかからない位置
    // (板の右端近く。変形による音量の変化は 2.7dB 以内、2026-12-09 の探索)
    static constexpr double bowPickupX = 0.124, bowPickupY = -0.056;
    static constexpr double strikeX = 0.06, strikeY = 0.035;
    // ステレオの右の収音点 (上の2つは左)。cpp/tools/pickupsearch で選んだ (2026-12-10)
    // マレット: 最低モードが節にかからず左と同じ符号、左とのモード値の相関がほぼ 0
    static constexpr double pickupRX = 0.110, pickupRY = 0.070;
    // 弓・フィードバック: Low・Mid・High が4形状・全変形量で節にかからない (符号はボイスごとに左に合わせる)
    static constexpr double bowPickupRX = -0.110, bowPickupRY = 0.045;
};

// 板の縁 (2026-12-11)。Free: 全周自由端 (以前からの板)。Clamped: 全周固定 (たわみ・傾き・面内の動きを縁で止める)。
// 発音時に決まる。縁を固定した板は data/tables_clamped の表 (平板の最低モード 571.30Hz) を使う
enum class Edge { Free = 0, Clamped };
// 縁を固定した板で弓・フィードバックで鳴らすモード。弓の位置ひとつで 3 つとも鳴らせないので、
// Bow mode ごとに弓の既定の位置を変える (cpp/tools/clampsearch・bowmap、tol 0.01 で 17 形状中 16・15・15 が満点)
constexpr int kBowModesClamped[3] = {0, 3, 13};  // Low (比 1.00)、Mid (3.01)、High (8.32、モード 14 と対)
struct ClampedPositions {
    static constexpr double bowX[3] = {0.015, 0.060, 0.090}, bowY[3] = {0.0, 0.045, 0.0};
    // 弓・フィードバックの収音点 (cpp/tools/pickupsearch: 3 モードとも全形・全段で節にかからず、音量の差 2.5dB 以内)
    static constexpr double bowPickupX = 0.020, bowPickupY = -0.060, bowPickupRX = -0.020, bowPickupRY = 0.060;
    // マレットの右の収音点 (左は自由端と同じ (-0.05, -0.045)。最低モードが -4dB 以上、左との相関 0.02)
    static constexpr double pickupRX = 0.020, pickupRY = 0.075;
};
inline const int* bowModesOf(bool clamped) { return clamped ? kBowModesClamped : kBowModes; }
// 標準の輪郭のドラムヘッドで弓・フィードバックで鳴らすモードと弓の既定の位置 (2026-12-13)。Mid だけ縁を固定した板と違う:
// モード 3 は Shape 0.5 で鳴る範囲が狭い (近傍 4/9) ので、モード 5 を Low と同じ点で (bowmap で全段 9/9)。
// 描いた輪郭のドラムヘッドは、縁を固定した板と同じく輪郭ごとに選ぶ (CustomShape::chooseTargets)
constexpr int kBowModesDrum[3] = {0, 5, 13};
struct DrumPositions {
    static constexpr double bowX[3] = {0.015, 0.015, 0.090}, bowY[3] = {0.0, 0.0, 0.0};
    // Mid だけの弓・フィードバックの収音点 (Auto のとき)。縁を固定した板の収音点はモード 5 の節に近い (板の平均の最小 -15.6dB、
    // Shape 1 で Mid が約 10dB 小さい)。pickupsearch (BZ_AXES=drum BZ_BOWMODES=0,5,13) でモード 0・5・13 とも全段で +3.6dB 以上、幅 2.2dB。
    // Low・High は縁を固定した板の収音点のまま (以前と同じ音)
    static constexpr double midPickupX = 0.030, midPickupY = 0.0, midPickupRX = -0.030, midPickupRY = 0.005;
};

// 材質: 減衰 σ = a + b·f² + c·f (f は Hz)。アルミは Python の実験と同じ値。ほかは耳で決める前提の仮の値
// (T60 = 6.91/σ。アルミ 262Hz 約5秒・3kHz 約0.4秒)。c·f は損失係数 η が周波数によらない材料 (樹脂) の項 (σ = π·f·η)
struct Material { const char* name; float a, b, c = 0.f; };
constexpr Material kMaterials[] = {
    {"Aluminium", 1.2f, 1.75e-6f},
    {"Steel", 0.6f, 0.6e-6f},    // 長く、高域も残る (262Hz 約11秒・3kHz 約1.2秒)
    {"Brass", 0.8f, 2.5e-6f},    // 低域は長く、高域は早く消える (約7秒・約0.3秒)
    {"Glass", 1.5f, 0.25e-6f},   // 高域がよく残る (約4.5秒・約1.8秒)
    {"Wood", 6.0f, 1.2e-5f},     // 短く、こもる (約1秒・約0.06秒)
    {"Plastic", 1.2f, 0.f, 0.0628f},  // アクリル板を想定、損失係数 η ≈ 0.02 (c = π·η)。短く乾いた音 (約0.4秒・約0.04秒)。2026-12-12 追加 (末尾＝番号を変えない)
};
constexpr int kNumMaterials = int(sizeof(kMaterials) / sizeof(kMaterials[0]));

// マレットの種類。Classic は接触時間を Hardness で決めるハン窓の力 (以前からの音)。ほかは接触の物理モデル
// (Hunt–Crossley: F = K δ^α (1 + β δ'))。K は平板・C4・強さ 0.6・Hardness 0.5 で contactMs になる値、
// gain は同じ条件の最初の 0.3 秒の RMS を Classic (Hardness 0.5) にそろえる倍率 (ピークは硬いほど高域の山で大きく出るため) (どちらも malletcheck fit で求めた値)
// tilt: 音程による音量の補正 (dB/オクターブ、C4 で 0)。硬いマレットは高い音ほど高域のモードに力が入り、
// それが早く減衰する・鳴らせる上限を超えるため小さくなる (C2→C6 で金属約 −8dB、木約 −5dB。Classic との差で決めた)
struct MalletType { const char* name; float mass, alpha, hyst, contactMs, K, gain, tilt; };
constexpr MalletType kMallets[] = {
    {"Classic", 0, 0, 0, 0, 0, 1, 0},
    {"Felt", 0.03f, 2.5f, 0.5f, 2.0f, 3.471e9f, 2.207f, 0.f},
    {"Rubber", 0.03f, 1.5f, 0.2f, 1.0f, 1.617e7f, 1.147f, 0.f},
    {"Wood", 0.02f, 1.5f, 0.f, 0.4f, 1.095e8f, 0.4784f, 1.2f},
    {"Metal", 0.005f, 1.5f, 0.f, 0.12f, 5.353e8f, 0.4246f, 2.0f},  // 軽くしないと板に食い込まずに接触が 0.26ms より短くならない
};
constexpr int kNumMallets = int(sizeof(kMallets) / sizeof(kMallets[0]));
// 縁を固定した板での、マレットの種類ごとの音量の補正 (edgecheck loud: 平板・C4・強さ 0.6・既定の位置で、
// 補正なしでは Classic・Felt は自由端と同じ、Rubber −2.2dB、Wood −8.1dB、Metal −8.4dB だった)
constexpr float kMalletClampedGain[] = {1.f, 1.f, 1.288f, 2.541f, 2.630f};
static_assert(sizeof(kMalletClampedGain) / sizeof(float) == kNumMallets);
// 棒の物理モデルのマレット (edgecheck rodgain、Classic との差の形の平均の逆: Felt +3、Wood・Metal −5.7dB)
constexpr float kMalletRodGain[] = {1.f, 0.708f, 1.f, 1.928f, 1.928f};
static_assert(sizeof(kMalletRodGain) / sizeof(float) == kNumMallets);

class Engine {
public:
    static constexpr int kVoices = 16;
    static constexpr int kShapeBlock = 32;  // 形状パラメータの更新間隔 (内部サンプル)
    static constexpr double kC4 = 261.63;
    // 出力の倍率 (仮) [励振][鳴らすモード]。マレット: 硬い・最強・1音でピーク約 -12dBFS。
    // 弓・フィードバック: C4・強さ 0.6 で持続部の RMS が約 -20dBFS (render の測定から)
    // [縁][励振][鳴らすモード]。縁を固定した板は edgecheck gain で、平板・C4・強さ 0.6 の RMS を自由端にそろえた値
    // (そのままではマレットが約 +13dB、弓が -4〜-9dB)
    // ドラムヘッドは縁を固定した板の値をそのまま使う (edgecheck drum: 固定した平板との差は全励振・Shape 0〜1 で ±3dB 以内)
    // 棒 (3 行目) は rodcheck gain で、平板の自由端・C4・強さ 0.6 の RMS にそろえた値
    static constexpr float kGain[3][3][3] = {{{40.f, 40.f, 40.f}, {0.91f, 0.70f, 0.78f}, {1.29f, 0.87f, 0.78f}},
                                             {{8.65f, 8.65f, 8.65f}, {1.426f, 1.996f, 1.265f}, {1.246f, 1.461f, 1.181f}},
                                             {{40.f, 40.f, 40.f}, {0.91f, 0.70f, 0.78f}, {1.29f, 0.87f, 0.78f}}};
    // 右の収音点の音量合わせ [縁][励振]。工場プリセット16個で右/左の平均がマレット約 +2dB、弓・フィードバック約 -2.5dB だったので逆にかける
    // 縁を固定した板は、平板・C4 で右−左が自由端 (励振ごとの平均) と同じになるようにした
    static constexpr float kRightGain[3][3] = {{0.79f, 1.26f, 1.33f}, {1.47f, 0.902f, 0.942f}, {1.f, 1.f, 1.f}};
    // 棒の音量合わせ [軸 (bar, straight, fork, triangle, helix, wire)][励振][鳴らすモード]。kGain の棒の行 (自由端と同じ値) にかける。
    // edgecheck rodgain (C4・強さ 0.6、Bar は Shape 0.5、マレットは Classic) で左の RMS を平板の自由端に、右を左にそろえた値
    static constexpr float kRodTrim[kNumAxes][3][3] = {
        {{0.661f, 0.661f, 0.661f}, {1.023f, 1.841f, 1.148f}, {1.365f, 2.113f, 2.483f}},
        {{0.343f, 0.343f, 0.343f}, {0.842f, 1.396f, 0.767f}, {1.412f, 2.264f, 1.047f}},
        {{0.389f, 0.389f, 0.389f}, {0.891f, 1.396f, 0.776f}, {0.822f, 0.708f, 0.955f}},
        {{0.248f, 0.248f, 0.248f}, {0.684f, 1.072f, 0.550f}, {0.267f, 1.135f, 0.708f}},
        {{0.313f, 0.313f, 0.313f}, {0.933f, 1.334f, 0.902f}, {0.851f, 0.484f, 1.122f}},
        {{0.871f, 0.871f, 0.871f}, {1.738f, 1.698f, 1.072f}, {1.928f, 0.977f, 1.096f}},
        // 描いた Bar (6〜9) は Bar と同じ
        {{0.661f, 0.661f, 0.661f}, {1.023f, 1.841f, 1.148f}, {1.365f, 2.113f, 2.483f}},
        {{0.661f, 0.661f, 0.661f}, {1.023f, 1.841f, 1.148f}, {1.365f, 2.113f, 2.483f}},
        {{0.661f, 0.661f, 0.661f}, {1.023f, 1.841f, 1.148f}, {1.365f, 2.113f, 2.483f}},
        {{0.661f, 0.661f, 0.661f}, {1.023f, 1.841f, 1.148f}, {1.365f, 2.113f, 2.483f}},
        // 描いた Rod (10〜13) はマレット・弓が Straight、フィードバックが Fork の値 (writeCustomAxis の倍率をさらにかける)
        {{0.343f, 0.343f, 0.343f}, {0.842f, 1.396f, 0.767f}, {0.822f, 0.708f, 0.955f}},
        {{0.343f, 0.343f, 0.343f}, {0.842f, 1.396f, 0.767f}, {0.822f, 0.708f, 0.955f}},
        {{0.343f, 0.343f, 0.343f}, {0.842f, 1.396f, 0.767f}, {0.822f, 0.708f, 0.955f}},
        {{0.343f, 0.343f, 0.343f}, {0.842f, 1.396f, 0.767f}, {0.822f, 0.708f, 0.955f}}};
    static constexpr float kRodRight[kNumAxes][3][3] = {
        {{1.000f, 1.000f, 1.000f}, {1.000f, 1.000f, 1.000f}, {1.000f, 1.000f, 1.000f}},
        {{1.000f, 1.000f, 1.000f}, {1.000f, 1.000f, 1.000f}, {1.000f, 1.000f, 1.000f}},
        {{1.000f, 1.000f, 1.000f}, {1.000f, 1.000f, 1.000f}, {1.000f, 1.000f, 1.000f}},
        {{1.001f, 1.001f, 1.001f}, {0.999f, 1.000f, 1.000f}, {1.000f, 1.000f, 1.000f}},
        {{1.109f, 1.109f, 1.109f}, {0.912f, 0.989f, 1.023f}, {0.912f, 0.977f, 1.023f}},
        {{0.495f, 0.495f, 0.495f}, {0.508f, 0.525f, 0.568f}, {0.508f, 0.525f, 0.568f}},
        {{1.000f, 1.000f, 1.000f}, {1.000f, 1.000f, 1.000f}, {1.000f, 1.000f, 1.000f}},
        {{1.000f, 1.000f, 1.000f}, {1.000f, 1.000f, 1.000f}, {1.000f, 1.000f, 1.000f}},
        {{1.000f, 1.000f, 1.000f}, {1.000f, 1.000f, 1.000f}, {1.000f, 1.000f, 1.000f}},
        {{1.000f, 1.000f, 1.000f}, {1.000f, 1.000f, 1.000f}, {1.000f, 1.000f, 1.000f}},
        {{1.000f, 1.000f, 1.000f}, {1.000f, 1.000f, 1.000f}, {1.000f, 1.000f, 1.000f}},
        {{1.000f, 1.000f, 1.000f}, {1.000f, 1.000f, 1.000f}, {1.000f, 1.000f, 1.000f}},
        {{1.000f, 1.000f, 1.000f}, {1.000f, 1.000f, 1.000f}, {1.000f, 1.000f, 1.000f}},
        {{1.000f, 1.000f, 1.000f}, {1.000f, 1.000f, 1.000f}, {1.000f, 1.000f, 1.000f}}};
    template <class V> static void applyRodTrim(V& v, int exciter, int mode)
    {
        if (v.edge != kRodEdge) return;
        const int a = std::clamp(v.axis, 0, kNumAxes - 1), e = std::clamp(exciter, 0, 2), m = std::clamp(mode, 0, 2);
        v.gain *= kRodTrim[a][e][m];
        v.gainR *= kRodTrim[a][e][m] * kRodRight[a][e][m];
    }

    struct Params {
        int surface = 0;          // 発音時に決まる (Surface の番号。Drumhead は縁を固定した板)
        int exciter = 0;          // 発音時に決まる (Exciter)
        int bowMode = 0;          // 発音時に決まる (kBowModes の番号)
        float shape = 0.f;        // 変形量 k (0=平板, 1=曲面)
        float hardness = 0.5f;    // マレット: 0=柔らかい (C4 で接触 4ms) 〜 1=硬い (C4 で接触 0.3ms)。
                                  // Classic 以外では、種類の接触時間を 2 倍 (0) 〜 1/2 倍 (1) にする
        float decay = 1.f;        // 余韻の長さの倍率 (σ を割る)
        float pressure = 1.f;     // 弓圧 / フィードバックの強さ (地図の値に対する倍率、0.7〜3)
        float speed = 1.f;        // 弓速 (地図の値に対する倍率、0.5〜1.4)
        int material = 0;         // kMaterials の番号 (発音中の音にもかかる)
        float wheel = 0.f;        // モジュレーションホイール 0〜1: 変形量 = shape + wheel·(1 − shape)
        // 変形量の自動化 (ボイスごと、打鍵で始まる)。ボイスの変形量 = 上の値 + envAmount·env + lfoDepth·sin (0〜1 に収める)
        float envAmount = 0.f;    // -1〜1
        float envAttack = 0.f;    // 0 から 1 に上がる時間 (秒)
        float envDecay = 1.f;     // 1 から 0 に戻る時間 (秒、約 5% まで)。kEnvHold 以上なら戻らない
        float lfoRate = 1.f;      // Hz
        float lfoDepth = 0.f;     // 0〜0.5
        int mallet = 0;           // kMallets の番号 (発音時に決まる)
        // ドラムヘッドのマレット: 叩いた直後に張力が増えて上がる音程 (半音、強さ 1 のとき)。揺れのエネルギーに比例して戻る。0 で効かない
        float tensionBend = 0.f;
        // 鍵盤を離したら響きを止める量 0〜1 (全曲面・全励振)。0 で今まで通り鳴り続ける。releaseT60 を参照
        float releaseMute = 0.f;
        // ドラムヘッドのまわりの空気 0〜1 (AirLoad.h)。1 は太鼓の膜の重さ。0 で効かない (以前と同じ音)
        float air = 0.f;
        // ドラムヘッドの閉じた胴の中の空気 0〜1 (AirLoad.h の axisKettle)。1 は深さ 10cm の胴、1/体積 に比例。0 で効かない
        float kettle = 0.f;
        // ドラムヘッドの胴そのものの鳴り 0〜1 (kShellRatio の共鳴体 3 つ)。0 で効かない。shellTune: 共鳴の高さ (半音、−12〜12)
        float shell = 0.f;
        // ドラムヘッドの響き線 0〜1 (線の重さ。ModalVoice の snare)。0 で効かない。打鍵で決まる
        float snare = 0.f;
        float shellTune = 0.f;
        int edge = 0;             // Edge (発音時に決まる。Custom では描いた形を計算したときの縁)
        int rodShape = 0;         // Rod の形 (kNumRodShapes の番号、発音時に決まる)
        bool barCustom = false;   // Bar profile: Custom (描いた削り。渡されるまでは標準の Bar で鳴る)
        bool drumCustom = false;  // 描いた輪郭が今のものと違う (Drumhead はその輪郭で計算した枠で鳴る。まだなければ埋め込んだ表)
        // 打点・弓・収音点の位置 (m、今の輪郭の上の座標。ほかの輪郭では輪郭に合わせて写す。縁から 5mm より外は内側へ寄せる)。
        // 発音中の音にもかかる。既定は Positions と同じ (既定のままなら以前と同じ音)
        float strikeX = float(Positions::strikeX), strikeY = float(Positions::strikeY);
        float bowX = float(Positions::bowX), bowY = float(Positions::bowY);
        // 収音点: pickupManual が false なら以前どおり (マレットと弓・フィードバックで別の点)。true なら左右とも下の点
        bool pickupManual = false;
        float pickLX = float(Positions::pickupX), pickLY = float(Positions::pickupY);
        float pickRX = float(Positions::pickupRX), pickRY = float(Positions::pickupRY);
        // 試験用 (malletcheck): 0 でなければ kMallets の K・gain の代わりに使う
        float malletKOverride = 0.f, malletGainOverride = 0.f;
        // ユニゾン (AD-6 と同じ): 1 鍵で unison 声を重ね、音程は −uniDetune〜+uniDetune セント、定位は左〜右に均等に並べる。
        // 声の数は打鍵で決まる。Detune・Spread は鳴っている音にもかかる
        int unison = 1;
        float uniDetune = 10.f;   // セント (両端の差の半分)
        float uniSpread = 0.5f;   // 左右の広がり 0〜1
        // 右 = 左と右の収音点を Width で混ぜたもの (声ごとに混ぜてから左右に振る)。1 なら右の収音点のまま (確認用ツールの既定)
        float width = 1.f;
        // ピッチベンド (半音)。鳴っている音全部にかかる (音ごとに約 5ms でなめらかに追う)
        float pitchBend = 0.f;
        // 低音の明るさ 0〜1 (マレット、打鍵で決まる)。接触時間は音程に反比例させている (低い音ほど長い) ので、低音では高域が
        // 出にくい。C4 より低い音で、接触時間を今の長さ (0) から C4 と同じ長さ (1) まで短くする。C4 以上には効かない
        float lowBright = 0.f;
    };
    static constexpr int kMaxUnison = 8;
    // 半陰的オイラー法の周波数のずれの補正。ModalVoice の更新 (v' = c1·v − c2·q、q' = q + dt·v') の 1 サンプルで進む位相 θ は
    // cos θ = (1 − ω²dt²/2) / √(1 − σ²dt²) で、ωdt が大きいと連続の減衰振動 √(ω² − σ²) より速い (ノート 127 で約 +50 セント)。
    // θ = dt·√(Ω² − σ²) になる ω に置き換える (Ω が狙いの角周波数)。低い音ではほぼ Ω のまま
    // 速さのため、分岐なし・割り算なしの float でまとめて計算する (自動でベクトル化される):
    // ω² = 4·sin²(θ/2)/dt² + cos θ·σ² (σ²dt² の 2 次以上は省く。σdt は 0.01 以下)。
    // sin の多項式は θ/2 ≤ 1 で誤差 1e-8 程度 (鳴らすのは f < 0.3·sr なので θ/2 < 0.95)。消したモード (ω = 0) は 0 のまま
    void warpOmegas(float* w, const float* sig, int n) const
    {
        const float dt = float(1.0 / sr), halfDt = 0.5f * dt, invDt2x4 = 4.f / (dt * dt);
        for (int m = 0; m < n; ++m) {
            const float o = w[m], sg = sig[m];
            const float d2 = std::max(o * o - sg * sg, 0.f);
            const float h = std::sqrt(d2) * halfDt, h2 = h * h;
            const float sh = h * (1.f - h2 * (1.f / 6.f) * (1.f - h2 * (1.f / 20.f) * (1.f - h2 * (1.f / 42.f) * (1.f - h2 * (1.f / 72.f) * (1.f - h2 * (1.f / 110.f))))));
            const float s2 = sh * sh;
            const float w2 = s2 * invDt2x4 + (1.f - 2.f * s2) * sg * sg;
            w[m] = d2 > 0.f ? std::sqrt(std::max(w2, 0.f)) : o;
        }
    }

    static constexpr float kEnvHold = 10.f;
    static constexpr double kSustainCheckSec = 0.6;  // 弓・フィードバックが持続しているかを見始める時間 (立ち上がりは最大 0.4 秒)
    // 続けて 6 回 (0.3 秒) 持続していなければ知らせる。弓速が遅いと高い音で立ち上がりが 0.6 秒を過ぎ、
    // 打鍵で鳴ったほかのモードが一時的に大きいことがある (Speed 0.5 の C5)
    static constexpr int kSustainBadChecks = 6;
    static constexpr float kBowSigmaKnee = 2093.f;  // 弓・フィードバックで鳴らすモードの減衰の抑え方を変える周波数 (C7)
    static constexpr float kDrumMidGainBow = 0.62f, kDrumMidGainFb = 0.60f;  // -4.2dB・-4.4dB
    // Low bright: マレットの質量を (接触を縮める倍率)^kLowBrightMass で割る。Felt は接触時間の kFeltPulse 倍のハン窓とみなして音量を合わせる
    // (どちらも regress の testLowBright で、音量の差と当たる回数の増え方が小さい値)
    static constexpr double kLowBrightMass = 1.1, kFeltPulse = 0.6;
    static constexpr float kMalletSpeed = 3.f;  // 物理モデルのマレットを強さ 1 で打つ速さ (m/s)

    // テーブルを読み込んだ後に1回呼ぶ。全段のモード値を軸ごとに前計算する。
    // clampedTable: 縁を固定した板の表 (null なら Clamped も自由端の表を使う。縁を使わない試験用)
    void init(const ShapeTable& table, const ShapeTable* clampedTable = nullptr)
    {
        tab = &table;
        nm = table.nModes;
        nSteps = table.nSteps;
        for (int e = 0; e < 2; ++e) {
            auto& es = edges[size_t(e)];
            es.tab = e == 1 && clampedTable ? clampedTable : &table;
            for (int s = 0; s < kNumAxes; ++s) {
                // 縁を固定した側のドラムヘッドの軸だけ、ドラムヘッドのモード・弓の点
                const bool drumAx = e == 1 && s == axisIndex(kDrumSurface);
                es.def[size_t(s)] = Spots::defaults(e == 1, drumAx);
                for (int i = 0; i < 3; ++i) es.targets[s][i] = drumAx ? kBowModesDrum[i] : bowModesOf(e == 1)[i];
                auto& c = es.cache[size_t(s)];
                // ドラムヘッドは縁を固定した表だけにある (自由端の側は使わない。表がなければ平らなドームで埋めておく)
                fillSpots(c, *es.tab, es.tab->hasAxis(surfaceKey(s)) ? surfaceKey(s) : surfaceKey(0), es.def[size_t(s)]);
            }
        }
        // 今の輪郭 (位置を内側へ寄せる・写すのに使う)。候補は 4mm 格子の内側の点
        stdPoly = outline::polygon(outline::standard());
        // 標準の輪郭のドラムヘッドの胴の中の空気 (表から直接求める。1ms 程度)
        if (edges[1].tab->hasAxis("drum"))
        {
            auto& dc = edges[1].cache[size_t(axisIndex(kDrumSurface))];
            dc.kettleP = air::axisKettle(*edges[1].tab, "drum", stdPoly);
            for (int j = 0; j < kSnarePts; ++j) {
                dc.snare[j].resize(size_t(nSteps) * dc.nm);
                edges[1].tab->stepValues("drum", kSnareX[j], 0.0, dc.snare[j].data());
            }
        }
        {
            std::vector<double> pts;
            for (double y = -0.2; y <= 0.2; y += 0.004)
                for (double x = -0.2; x <= 0.2; x += 0.004) { pts.push_back(x); pts.push_back(y); }
            stdCands = outline::mapCandidates(stdPoly, pts, 100000);
        }
        for (auto& es : edges)
            for (auto& h : es.have) h = PosKey::of(Params {});
        wantPos = PosKey::of(params);
        // 描いた形の枠: 最初は全部の段を自由端の平板にしておく (まだ何も描いていない Custom は平板の音)
        for (auto& sl : slots) {
            auto& c = sl.cache;
            const auto& f = edges[0].cache[0];
            const size_t SM = size_t(nSteps) * nm;
            c.resize(nSteps, nm);
            for (size_t j = 0; j < SM; ++j) {
                const size_t j0 = j % size_t(nm);
                c.f[j] = f.f[j0]; c.pp[j] = f.pp[j0]; c.ps[j] = f.ps[j0]; c.pq[j] = f.pq[j0];
                c.ppR[j] = f.ppR[j0]; c.pqR[j] = f.pqR[j0];
                for (int i = 0; i < 3; ++i) { c.pb[i][j] = f.pb[i][j0]; c.pbRef[i][j] = f.pbRef[i][j0]; }
                c.psRef[j] = f.psRef[j0]; c.ppRef[j] = f.ppRef[j0];
            }
            sl.standard = true;
            sl.clamped = false;
            sl.drum = false;
            sl.have = PosKey::of(Params {});
            sl.hasTab = false;
        }
        curSlot = 0;
    }

    // 棒の表 (data/tables_rod) を渡す (init の後に 1 回)。段の数・モードの数が板の表と同じでなければ使わない (Bar・Rod は Dome で鳴る)
    void setRodTable(const ShapeTable& t)
    {
        if (t.nSteps != nSteps || t.nModes != nm) return;
        auto& es = edges[size_t(kRodEdge)];
        es.tab = &t;
        for (int s = 0; s < kNumAxes; ++s) {
            es.def[size_t(s)] = rodSpots(s);
            for (int i = 0; i < 3; ++i) es.targets[s][i] = kBowModesRod[s][i];
            auto& c = es.cache[size_t(s)];
            fillSpots(c, t, t.hasAxis(rodKey(s)) ? rodKey(s) : rodKey(0), es.def[size_t(s)]);
            es.have[size_t(s)] = PosKey::of(Params {});
        }
        rodsReady = true;
    }
    // 棒の弓の地図 (data/bowmap/bowmap_rod.txt、形式は loadBowMap と同じ。軸の名前は rodKey)
    void loadRodBowMap(const std::string& text)
    {
        auto& es = edges[size_t(kRodEdge)];
        std::istringstream in(text);
        std::string line;
        while (std::getline(in, line)) {
            if (line.empty() || line[0] == '#') continue;
            char ax[16] {};
            double k, f, fb, vb, amp; int T, cells, rob;
#ifdef _MSC_VER
            if (sscanf_s(line.c_str(), "%15s %lf %d %lf %d %d %lf %lf %lf", ax, unsigned(sizeof ax), &k, &T, &f, &cells, &rob, &fb, &vb, &amp) != 9) continue;
#else
            if (std::sscanf(line.c_str(), "%15s %lf %d %lf %d %d %lf %lf %lf", ax, &k, &T, &f, &cells, &rob, &fb, &vb, &amp) != 9) continue;
#endif
            if (fb <= 0) continue;
            const int ki = int(std::lround(k * 4));
            for (int s = 0; s < kNumAxes; ++s) {
                if (std::string(ax) != rodKey(s) && !(s >= kBarCustomAxis && s < kRodCustomAxis && std::string(ax) == rodKey(0))) continue;
                for (int i = 0; i < 3; ++i)
                    if (es.targets[s][i] == T) es.bowMap[i][s][ki] = {float(fb), float(vb)};
            }
        }
    }
    struct BowPoint { float fb = 0.35f, vb = 0.15f; };
    bool rodsAvailable() const { return rodsReady; }
    // ---- 描いた Bar (Bar profile: Custom)・描いた Rod (Rod shape: Custom) の受け渡し。作る側 (別スレッド) と音を作るスレッドの間でロックを使わない ----
    // pool: 0 = 描いた Bar (軸 kBarCustomAxis〜)、1 = 描いた Rod (軸 kRodCustomAxis〜)。
    // 作る側: freeCustomAxis() で空いた軸を得て writeCustomAxis() で書く。次のブロックから新しい打鍵はその軸で鳴る。
    // 発音中のボイスは発音時の軸を使い続ける。空きがなければ -1 (少し待って聞き直す)
    static constexpr int poolFirst(int pool) { return pool == 0 ? kBarCustomAxis : kRodCustomAxis; }
    int freeCustomAxis(int pool) const
    {
        if (!rodsReady) return -1;
        const unsigned b = poolBusy[pool].load();
        const int cur = curPoolShared[pool].load();
        for (int a = poolFirst(pool); a < poolFirst(pool) + kCustomPerPool; ++a)
            if (!(b & (1u << a)) && a != lastPoolPublished[pool] && a != cur) return a;
        return -1;
    }
    int freeBarAxis() const { return freeCustomAxis(0); }
    // t の軸 name (data/tables_rod と同じ形式の表) を軸 a に書いて渡す。bow: 弓の動作点 [Bow mode][k=0,0.25,…,1]、
    // targets: Low・Mid・High で鳴らすモード (描いた Bar は kBowModesRod[0] のまま)
    void writeCustomAxis(int pool, int a, const ShapeTable& t, const std::string& name, const BowPoint (&bow)[3][5], const int (&targets)[3])
    {
        auto& es = edges[size_t(kRodEdge)];
        for (int i = 0; i < 3; ++i) es.targets[a][i] = targets[i];
        fillSpots(es.cache[size_t(a)], t, name, es.def[size_t(a)]);
        for (int i = 0; i < 3; ++i)
            for (int k = 0; k < 5; ++k) es.bowMap[i][a][k] = bow[i][k];
        // 音量: 基準の軸 (描いた Bar は標準の Bar、描いた Rod は Straight) にそろえる倍率 [励振][Bow mode][段]。
        // 削りや曲げで端 (収音点) や弓の点の揺れの大きさが変わるため
        // (深く削ると端が薄くなり、そのままではフィードバックが約 +6dB、マレットが約 +3dB 大きくなった。edgecheck barcustom)。
        // 描いた Rod は右の収音点も左にそろえる (形によって右の拾いが違う。kRodRight の代わり)
        const int ref = pool == 0 ? 0 : 1;
        const auto& c0 = es.cache[size_t(ref)];
        const auto& ca = es.cache[size_t(a)];
        auto& tr = customTrim[a - kBarCustomAxis];
        auto& trR = customTrimR[a - kBarCustomAxis];
        auto ratio = [](double r0, double ra) { return float(std::clamp(r0 / std::max(ra, 1e-12), 0.25, 4.0)); };
        for (int s = 0; s < nSteps && s < kMaxSteps; ++s) {
            const size_t o = size_t(s) * nm;
            auto mallet = [&](const AxisCache& c, const std::vector<float>& pick) {
                double e = 0;
                if (pool == 0) {  // 描いた Bar: 低い 3 モード
                    for (int m = 0; m < 3; ++m) e += std::pow(double(c.ps[o + m]) * pick[o + m], 2);
                    return std::sqrt(e);
                }
                // 描いた Rod: 0.1〜0.4 秒の速さのエネルギー (C4)。打鍵でモード m の速さ ≈ a_m cos(ω_m t) e^{-σ_m t}、
                // a_m = 打点×収音点×力の形 (1ms のハン窓)、σ = 1.2 + 1.75e-6 f²。モードどうしの干渉 (曲げの対のうなり) も積分に入れる。
                // 低い 3 モードだけ・各モードを別々に足す方法では、曲げの対の多い形で左右・形の差が合わなかった (edgecheck rodcustom)
                double am[64], wm[64], sm[64];
                int nn = 0;
                for (int m = 0; m < nm && nn < 64; ++m) {
                    const double f = c.f[o + m];
                    if (f <= 0 || f > 20000) continue;
                    const double x = f * 1e-3;
                    const double h = std::abs(x - 1.0) < 1e-6 ? 0.5 : std::sin(3.14159265358979 * x) / (3.14159265358979 * x * (1 - x * x));
                    am[nn] = double(c.ps[o + m]) * pick[o + m] * h;
                    wm[nn] = 6.28318530717959 * f;
                    sm[nn] = 1.2 + 1.75e-6 * f * f;
                    ++nn;
                }
                // ∫_{t0}^{t1} e^{-st} cos(dt) dt
                auto I = [](double sg, double d, double t0, double t1) {
                    auto F = [&](double t) { return std::exp(-sg * t) * (d * std::sin(d * t) - sg * std::cos(d * t)) / (sg * sg + d * d); };
                    return F(t1) - F(t0);
                };
                for (int m = 0; m < nn; ++m)
                    for (int n = 0; n < nn; ++n) {
                        const double d = wm[m] - wm[n];
                        if (std::abs(d) > 6.28318530717959 * 50) continue;  // 離れたモードどうしは窓の中で打ち消し合う
                        e += 0.5 * am[m] * am[n] * I(sm[m] + sm[n], d, 0.1, 0.4);
                    }
                e = std::max(e, 0.0);
                return std::sqrt(e);
            };
            for (int i = 0; i < 3; ++i) {
                const size_t T0 = o + size_t(es.targets[ref][i]), Ta = o + size_t(targets[i]);
                auto bowM = [&](const AxisCache& c, size_t T) { return std::abs(double(c.pq[T]) / (std::abs(double(c.pb[i][T])) + 1e-12)); };
                auto fbM = [&](const AxisCache& c, size_t T) { return std::abs(double(c.pq[T]) * c.pb[i][T]); };
                tr[0][i][s] = ratio(mallet(c0, c0.pp), mallet(ca, ca.pp));
                tr[1][i][s] = ratio(bowM(c0, T0), bowM(ca, Ta));
                if (pool == 0) {
                    tr[2][i][s] = ratio(fbM(c0, T0), fbM(ca, Ta));
                } else {
                    // フィードバックは Fork を基準にする (Straight は曲げの対のため、弓の点×収音点から見込むより約 4dB 小さく鳴り、
                    // ほかの形が一様に約 +4dB 大きくなった。edgecheck rodcustom)。kRodTrim の描いた Rod の行のフィードバックも Fork の値
                    const auto& cf = es.cache[2];
                    tr[2][i][s] = ratio(fbM(cf, o + size_t(es.targets[2][i])), fbM(ca, Ta));
                }
                if (pool == 0) {
                    trR[0][i][s] = trR[1][i][s] = trR[2][i][s] = 1.f;
                } else {
                    trR[0][i][s] = ratio(mallet(ca, ca.pp), mallet(ca, ca.ppR));
                    trR[1][i][s] = trR[2][i][s] = ratio(std::abs(double(ca.pq[Ta])), std::abs(double(ca.pqR[Ta])));
                }
            }
        }
        lastPoolPublished[pool] = a;
        poolPending[pool].store(a);
    }
    void writeBarAxis(int a, const ShapeTable& t, const std::string& name, const BowPoint (&bow)[3][5])
    {
        writeCustomAxis(0, a, t, name, bow, kBowModesRod[0]);
    }
    // 描いた Bar・Rod を渡したことがあるか (作る側・画面用)
    bool poolPublished(int pool) const { return curPoolShared[pool].load() >= 0 || lastPoolPublished[pool] >= 0; }
    bool barPublished() const { return poolPublished(0); }
    // ---- 描いた形 (Custom) の受け渡し。作る側 (別スレッド) と音を作るスレッドの間でロックを使わない ----
    // 作る側: freeSlot() で空いた枠を得て writeSlot() で書き、publish() で渡す。音を作る側は次のブロックで切り替える。
    // 発音中のボイスは発音時の枠を使い続ける。枠が空いているかは、音を作る側が毎ブロック busy に書く
    // (使っている枠のビット)。最後に渡した枠は、まだ切り替わっていないかもしれないので空きとみなさない。
    static constexpr int kSlots = 8;
    // pq: 弓・フィードバックの収音点。ppR・pqR はステレオの右
    // pbRef: 既定の弓の位置でのモード値 (弓を動かしたときの強さの補正に使う。動かさない)
    // pb・pbRef は Bow mode ごと (縁を固定した板では弓の既定の位置がモードごとに違う)
    struct AxisCache {
        std::vector<float> f, pp, ps, pq, ppR, pqR;
        std::vector<float> pb[3], pbRef[3];
        std::vector<float> psRef, ppRef;  // 既定の打点・マレットの左の収音点 (縁に近いかの目安に使う。動かさない)
        // Mid だけの弓・フィードバックの収音点 (空なら pq・pqR。Spots::midPickup で Auto のときだけ)
        std::vector<float> pqMid, pqRMid;
        // 空気の影響 (ドラムヘッドだけ。空なら効かない): Air = 1 での μ (空気の質量 / 膜の質量) と s (放射の減衰、C4 合わせ) [段][モード]
        std::vector<float> airMu, airS;
        // 胴の中の空気 (ドラムヘッドだけ。空なら効かない): Kettle = 1 での結合ベクトル p (ω² に p_m p_n が加わる、C4 合わせ) [段][モード]
        std::vector<float> kettleP;
        // 響き線の点 (kSnarePts 点) のモード値 [段][モード] (ドラムヘッドだけ。空なら効かない)
        std::vector<float> snare[8];
        int nm = 0;  // この形のモード数 (ドラムヘッドは 80、ほかは 40)
        void resize(int steps, int modes)
        {
            nm = modes;
            const size_t n = size_t(steps) * size_t(modes);
            for (auto* v : {&f, &pp, &ps, &pq, &ppR, &pqR, &psRef, &ppRef}) v->resize(n);
            for (int i = 0; i < 3; ++i) { pb[i].resize(n); pbRef[i].resize(n); }
        }
    };

    int freeSlot() const
    {
        const unsigned b = busy.load();
        for (int i = 0; i < kSlots; ++i)
            if (!(b & (1u << i)) && i != lastPublished && i != curSlotForBuilder()) return i;
        return -1;
    }

    // 板の上の位置 (輪郭を変えたときは輪郭に合わせて動かす)
    // 弓は Bow mode (Low・Mid・High) ごと (自由端では 3 つとも同じ点)
    struct Spots {
        double bowX[3] = {Positions::bowX, Positions::bowX, Positions::bowX}, bowY[3] = {Positions::bowY, Positions::bowY, Positions::bowY};
        double pickupX = Positions::pickupX, pickupY = Positions::pickupY;
        double strikeX = Positions::strikeX, strikeY = Positions::strikeY;
        double bowPickupX = Positions::bowPickupX, bowPickupY = Positions::bowPickupY;
        double pickupRX = Positions::pickupRX, pickupRY = Positions::pickupRY;
        double bowPickupRX = Positions::bowPickupRX, bowPickupRY = Positions::bowPickupRY;
        // Mid だけの弓・フィードバックの収音点 (Auto のとき。標準の輪郭のドラムヘッドだけ)
        bool midPickup = false;
        double midPickupX = 0, midPickupY = 0, midPickupRX = 0, midPickupRY = 0;
        // 今の輪郭での既定の位置 (縁ごと)
        // drum: 標準の輪郭のドラムヘッド (縁を固定した板と同じで、弓の点だけ DrumPositions)
        static Spots defaults(bool clamped, bool drum = false)
        {
            Spots s;
            if (clamped || drum) {
                using C = ClampedPositions;
                for (int i = 0; i < 3; ++i) {
                    s.bowX[i] = drum ? DrumPositions::bowX[i] : C::bowX[i];
                    s.bowY[i] = drum ? DrumPositions::bowY[i] : C::bowY[i];
                }
                if (drum) {
                    using D = DrumPositions;
                    s.midPickup = true;
                    s.midPickupX = D::midPickupX; s.midPickupY = D::midPickupY;
                    s.midPickupRX = D::midPickupRX; s.midPickupRY = D::midPickupRY;
                }
                s.bowPickupX = C::bowPickupX; s.bowPickupY = C::bowPickupY;
                s.bowPickupRX = C::bowPickupRX; s.bowPickupRY = C::bowPickupRY;
                s.pickupRX = C::pickupRX; s.pickupRY = C::pickupRY;
            }
            return s;
        }
    };

    // 棒の既定の位置 (軸 0: まっすぐな長方形の棒、1〜: 丸い棒 rodKey)
    static Spots rodSpots(int axis)
    {
        Spots s;
        using P = RodPositions;
        const bool bar = isBarAxis(axis);
        for (int i = 0; i < 3; ++i) { s.bowX[i] = bar ? P::barBow : axis == 3 ? P::triBow[i] : P::rodBow; s.bowY[i] = 0; }
        s.strikeX = bar ? P::barStrike : P::rodStrike; s.strikeY = 0;
        s.pickupX = s.bowPickupX = bar ? P::barPickL : axis == 5 ? P::wirePickL : P::rodPickL;
        s.pickupRX = s.bowPickupRX = bar ? P::barPickR : P::rodPickR;
        s.pickupY = s.bowPickupY = P::pickRowL;
        s.pickupRY = s.bowPickupRY = P::pickRowR;
        return s;
    }

    // 既定の位置での全段の値 (pbRef も)
    static void fillSpots(AxisCache& c, const ShapeTable& t, const std::string& ax, const Spots& sp)
    {
        c.resize(t.nSteps, t.modes(ax));
        t.stepFreqs(ax, c.f.data());
        for (int i = 0; i < 3; ++i) {
            if (i > 0 && sp.bowX[i] == sp.bowX[0] && sp.bowY[i] == sp.bowY[0]) c.pb[i] = c.pb[0];
            else t.stepValues(ax, sp.bowX[i], sp.bowY[i], c.pb[i].data());
            c.pbRef[i] = c.pb[i];
        }
        t.stepValues(ax, sp.pickupX, sp.pickupY, c.pp.data());
        t.stepValues(ax, sp.strikeX, sp.strikeY, c.ps.data());
        t.stepValues(ax, sp.bowPickupX, sp.bowPickupY, c.pq.data());
        t.stepValues(ax, sp.pickupRX, sp.pickupRY, c.ppR.data());
        t.stepValues(ax, sp.bowPickupRX, sp.bowPickupRY, c.pqR.data());
        midPickups(c, t, ax, sp, true);
        c.psRef = c.ps;
        c.ppRef = c.pp;
    }

    // Mid だけの収音点 (auto: 収音点が Auto か)
    static void midPickups(AxisCache& c, const ShapeTable& t, const std::string& ax, const Spots& sp, bool autoPick)
    {
        if (!(sp.midPickup && autoPick)) { c.pqMid.clear(); c.pqRMid.clear(); return; }
        c.pqMid.resize(c.pq.size());
        c.pqRMid.resize(c.pqR.size());
        t.stepValues(ax, sp.midPickupX, sp.midPickupY, c.pqMid.data());
        t.stepValues(ax, sp.midPickupRX, sp.midPickupRY, c.pqRMid.data());
    }

    // 枠 i に、表 t の軸 axis と弓の動作点 bow[モード][k=0,0.25,..,1] を書く (作る側のスレッドで呼ぶ)
    // targets: Low・Mid・High で鳴らすモードの番号 (今の輪郭では kBowModes)
    // poly・cands: 輪郭を変えたときの輪郭の多角形と、位置を寄せる候補 (outline::mapCandidates)。null なら今の輪郭
    // clamped: 縁を固定した板として計算した形か (sp・targets もその縁のもの)。drum: ドラムヘッド (張力の軸) として計算した形か
    void writeSlot(int i, const ShapeTable& t, const std::string& axis, const BowPoint (&bow)[3][5], const Spots& sp = {},
                   const int (&targets)[3] = kBowModes, const std::vector<Vec2>* poly = nullptr, const std::vector<double>* cands = nullptr,
                   bool clamped = false, bool drum = false)
    {
        auto& sl = slots[size_t(i)];
        for (int m = 0; m < 3; ++m) sl.targets[m] = targets[m];
        fillSpots(sl.cache, t, axis, sp);
        sl.clamped = clamped;
        sl.drum = drum;
        // ドラムヘッドなら空気の影響をこの輪郭で求める (約 0.2 秒)
        if (drum) {
            const auto a = air::axisAir(t, axis, poly ? *poly : stdPoly, 4);
            const size_t n = size_t(t.nSteps) * size_t(sl.cache.nm);
            sl.cache.airMu.assign(a.begin(), a.begin() + std::ptrdiff_t(n));
            sl.cache.airS.assign(a.begin() + std::ptrdiff_t(n), a.end());
            sl.cache.kettleP = air::axisKettle(t, axis, poly ? *poly : stdPoly);
            for (int j = 0; j < kSnarePts; ++j) {
                const Vec2 pt = poly ? outline::mapPointFast(stdPoly, *poly, {double(kSnareX[j]), 0.0}, cands && !cands->empty() ? *cands : stdCands)
                                     : Vec2 {double(kSnareX[j]), 0.0};
                sl.cache.snare[j].resize(n);
                t.stepValues(axis, pt.x, pt.y, sl.cache.snare[j].data());
            }
        } else {
            for (auto& sv : sl.cache.snare) sv.clear();
            sl.cache.airMu.clear();
            sl.cache.airS.clear();
            sl.cache.kettleP.clear();
        }
        for (int m = 0; m < 3; ++m)
            for (int k = 0; k < 5; ++k) sl.bow[m][k] = bow[m][k];
        // 位置を後から動かせるよう、格子ごと写しておく (音を作る側が、使うときに今の位置で計算し直す)
        sl.tab.copyAxisFrom(t, axis);
        sl.axis = axis;
        sl.hasTab = true;
        sl.spots = sp;
        sl.standard = poly == nullptr;
        if (poly) sl.poly = *poly; else sl.poly.clear();
        if (cands) sl.cands = *cands; else sl.cands.clear();
        sl.have = PosKey::of(Params {});  // 上で既定の位置で計算した
    }

    // 標準の輪郭のドラムヘッドの空気の影響 (cpp/tools/aircheck が作る data/tables_clamped/drum_air.bin)
    void setDrumAir(const float* d, size_t n)
    {
        auto& c = edges[1].cache[size_t(axisIndex(kDrumSurface))];
        const size_t sm = size_t(nSteps) * size_t(c.nm);
        if (n != 2 * sm) return;
        c.airMu.assign(d, d + sm);
        c.airS.assign(d + sm, d + 2 * sm);
    }

    void publish(int i)
    {
        lastPublished = i;
        pending.store(i);
    }

    // 平板の地図の動作点 (k=0)。描いた形の地図の k=0 に使う
    BowPoint flatBowPoint(int mi, bool clamped = false) const { return edges[clamped ? 1 : 0].bowMap[mi][0][0]; }

    // 弓の地図 (cpp/tools/bowmap が作る data/bowmap/bowmap.txt、縁を固定した板は bowmap_clamped.txt、
    // ドラムヘッドは bowmap_drum.txt を clamped = true で) を読む
    void loadBowMap(const std::string& text, bool clamped = false)
    {
        auto& es = edges[clamped ? 1 : 0];
        std::istringstream in(text);
        std::string line;
        while (std::getline(in, line)) {
            if (line.empty() || line[0] == '#') continue;
            char ax[16] {};
            double k, f, fb, vb, amp; int T, cells, rob;
#ifdef _MSC_VER
            if (sscanf_s(line.c_str(), "%15s %lf %d %lf %d %d %lf %lf %lf", ax, unsigned(sizeof ax), &k, &T, &f, &cells, &rob, &fb, &vb, &amp) != 9) continue;
#else
            if (std::sscanf(line.c_str(), "%15s %lf %d %lf %d %d %lf %lf %lf", ax, &k, &T, &f, &cells, &rob, &fb, &vb, &amp) != 9) continue;
#endif
            if (fb <= 0) continue;
            const int ki = int(std::lround(k * 4));
            for (int s = 0; s < kNumAxes; ++s) {
                // k=0 (平板) は 4 曲面で共通。ドラムヘッドは自分の行だけ
                const bool own = std::string(ax) == surfaceKey(s);
                if (!own && (ki != 0 || s == 4 || std::string(ax) == surfaceKey(4))) continue;
                int mi = -1;  // Bow mode (軸ごとに鳴らすモードが違う)
                for (int i = 0; i < 3; ++i) if (es.targets[s][i] == T) mi = i;
                if (mi < 0) continue;
                es.bowMap[mi][s][ki] = {float(fb), float(vb)};
            }
        }
        if (clamped) return;
        for (auto& sl : slots)
            for (int mi = 0; mi < 3; ++mi)
                for (int ki = 0; ki < 5; ++ki) sl.bow[mi][ki] = es.bowMap[mi][0][0];
    }

    void prepare(double hostRate)
    {
        sr = 2.0 * hostRate;
        for (auto& v : voices) {
            v.mv.prepare(nm, sr);
            v.active = false;
            v.hz = false;
            v.contactSamples = 0;
        }
        for (auto& f : fades) f.left = 0;
        fading = 0;
        fadeLen = std::max(1, int((stealFadeOverride >= 0 ? stealFadeOverride : kStealFadeSec) * sr));
        dec.prepare();
        decR.prepare();
        kCur = params.shape;
        pedal = false;
        blockPos = 0;
        const double blockSec = kShapeBlock / sr;
        kAlpha = float(1.0 - std::exp(-blockSec / 0.03));      // 変形量のなめらかさ (時定数 30ms)
        kVoiceAlpha = float(1.0 - std::exp(-blockSec / 0.005)); // ボイスの変形量 (5ms。打ち直しの跳びを消し、10Hz の LFO はほぼ通す)
        gateStep = float(1.0 / (0.03 * sr));                    // 弓を当てる・離す速さ (30ms)
    }

    void setParams(const Params& p)
    {
        params = p;
        // 何も鳴っていなければ、変形量はすぐ今の値にする (プロジェクトを開いてすぐの打鍵が、前の値から
        // 動く途中の形で鳴り始めたり、その形で音程を合わせたりしないように)
        for (const auto& v : voices)
            if (v.active) return;
        kCur = wantK();
    }

    void noteOn(int note, float velocity)
    {
        const int n = std::clamp(params.unison, 1, kMaxUnison);
        for (int u = 0; u < n; ++u) noteOnVoice(note, velocity, u, n);
    }

    // ユニゾンの u 番目 (n 声のうち) の声を鳴らす
    void noteOnVoice(int note, float velocity, int u, int n)
    {
        Voice* v = nullptr;
        // 同じ鍵は同じ板を鳴らし直す。ただし曲面・励振・マレットの種類・描いた形が変わっていたら、新しいボイスで鳴らす
        // (前の音はそのまま減衰する。描き換えた形が次の打鍵からすぐ聞こえるように)
        const int surf = playSurface();
        // 縁: 描いた形は計算したときの縁 (Edge を切り替えると計算し直すので、終わるまでは前の縁)。ドラムヘッドは固定。棒は棒の表の組
        const int edge = edgeOf(surf);
        const int axis = axisFor(surf);
        for (auto& x : voices)
            if (x.active && x.note == note && x.surface == surf && x.edge == edge && x.axis == axis && x.exciter == params.exciter
                && (x.exciter == int(Exciter::Mallet) ? x.mallet == std::clamp(params.mallet, 0, kNumMallets - 1)
                                                      : x.bowMode == std::clamp(params.bowMode, 0, 2))
                && (surf != kCustomSurface || x.slot == curSlot) && x.uniIndex == u && x.uniCount == n) { v = &x; break; }
        if (!v)
            for (auto& x : voices)
                if (!x.active) { v = &x; break; }
        if (!v) {  // 空きがなければいちばん古いボイスを使う。同じ古さなら先に始めたもの (同じブロックで始めた声は
                   // どれも age 0 なので、これがないと同じボイスばかり奪い、ユニゾン・和音の声が消えた)
            // 弓・フィードバックで押さえたままの音は、ほかに奪えるものがある間は奪わない (離した音や打撃の余韻に負けて、
            // 押さえた低音が消えないように。2026-12-24)
            // ペダルだけで延ばしている音 (1) は、鍵盤で押さえている音 (2) より先に奪う
            auto held = [](const Voice& x) { return x.exciter == int(Exciter::Mallet) || x.gateTarget <= 0.f ? 0 : x.sustained ? 1 : 2; };
            v = &voices[0];
            for (auto& x : voices) {
                if (held(x) != held(*v)) { if (held(x) < held(*v)) v = &x; continue; }
                if (x.age > v->age || (x.age == v->age && x.startSeq < v->startSeq)) v = &x;
            }
            fadeOut(*v);  // 奪われた音は、短く下げながら別に鳴らし切る (急に切れるとクリックになる)
            v->active = false;
        }
        const bool fresh = !v->active;
        if (fresh) {
            v->mv.reset();
            v->surface = surf;
            v->slot = curSlot;
            v->edge = edge;
            v->axis = axis;
            v->exciter = params.exciter;
            v->bowMode = std::clamp(params.bowMode, 0, 2);
            v->mallet = std::clamp(params.mallet, 0, kNumMallets - 1);
            v->uniIndex = u;
            v->uniCount = n;
            v->uniPos = n > 1 ? 2.f * float(u) / float(n - 1) - 1.f : 0.f;  // -1〜+1
            // 弓・フィードバック: 同じ瞬間に同じ位相で始めると、ずらした音程の和が初めに大きく重なり、その後しばらく打ち消し合う
            // (8 声・±10 セントの C3 で約 9dB 小さくなり、4.6 秒ごとに戻る)。AD-6 と同じく位相を乱数にする
            // (鍵盤の音の 1 周期以内の乱数だけ遅らせて始める。均等に散らすと Detune 0 で打ち消し合って消える)。
            // マレットは叩く瞬間がずれると二重に聞こえるので揃えたまま
            v->startDelay = (n > 1 && params.exciter != int(Exciter::Mallet))
                                ? int(std::uniform_real_distribution<double>(0.0, 1.0)(uniRng) * sr / (kC4 * std::pow(2.0, (note - 60) / 12.0))) : 0;
            updatePan(*v);
            // 位置は使っている曲面だけ計算してあるので、この曲面も今の位置にしておく
            wantPos = PosKey::of(params);
            if (v->surface != kCustomSurface) refreshAxis(v->edge, v->axis);
            else refreshSlot(slots[size_t(curSlot)]);
            // 高いモード (ドラムヘッドの 41 番目から) はマレットだけ
            v->mv.nm = v->exciter == int(Exciter::Mallet) ? axisOf(*v).nm : std::min(axisOf(*v).nm, kDrivenModes);
            // 鳴らすモード: 描いた形は枠に書いてあるモード (輪郭を変えたときは輪郭ごとに選んだもの)
            v->target = v->surface == kCustomSurface ? slots[size_t(curSlot)].targets[v->bowMode] : edges[size_t(v->edge)].targets[v->axis][v->bowMode];
            v->gain = kGain[v->edge][v->exciter][std::clamp(params.bowMode, 0, 2)];
            // 標準の輪郭のドラムヘッドの Mid (専用の収音点のとき) は Low・High より約 4.5dB 大きいのでそろえる (edgecheck drum)
            if (v->surface == kDrumSurface && v->bowMode == 1 && v->exciter != int(Exciter::Mallet)
                && !edges[1].cache[size_t(axisIndex(kDrumSurface))].pqMid.empty())
                v->gain *= v->exciter == int(Exciter::Bow) ? kDrumMidGainBow : kDrumMidGainFb;
            v->gainR = v->gain * kRightGain[v->edge][std::clamp(v->exciter, 0, 2)];
            applyRodTrim(*v, v->exciter, params.bowMode);
            applyBarTrim(*v, v->exciter, params.bowMode);
            const double keyHz = kC4 * std::pow(2.0, (note - 60) / 12.0);
            if (v->exciter == int(Exciter::Mallet)) {
                v->ratio = keyHz / kC4;  // 平板の最低モードが鍵盤の音程
            } else {
                v->ratio = keyHz / targetFreq(axisOf(*v), v->target, v->k);  // 鳴らすモードが鍵盤の音程
            }
            v->quiet = 0;
            v->bp = {};
        }
        // 変形量の自動化を打鍵ごとに始め直す (鳴っているボイスの打ち直しでは、変形量はなめらかに追う)
        v->envTime = 0;
        v->lfoPhase = 0;
        v->vel2 = velocity * velocity;
        v->bendPeak = 0;
        v->released = false;
        v->sustained = false;
        v->muteMix = 0;
        v->press = 0;  // 押し込みは打鍵ごとに 0 から (打ち直しでは、残りをなめらかに戻す)
        if (fresh) {
            v->pressCur = 0;
            v->k = voiceK(*v);
            // 弓・フィードバックの音程は、落ち着いた後の形 (エンベロープが戻った後・LFO の中心) で鍵盤に合わせる
            // (打鍵の瞬間の形で合わせると、エンベロープが戻った持続部分の音程がずれる)
            if (v->exciter != int(Exciter::Mallet))
                v->ratio = kC4 * std::pow(2.0, (note - 60) / 12.0) / (kettleOn(*v) ? coupledFreq(*v, v->target, restK())
                                                                                   : targetFreq(axisOf(*v), v->target, restK()) * airFactor(*v, v->target, restK()));
            // 縁を固定した板のマレット: 曲げると最低モードが大きく上がる (Dome で約 +21 半音) ので、落ち着いた後の形の
            // 最低モードを鍵盤の音程に合わせる (2026-12-11 ユーザー決定。自由端は以前どおり平板の最低モード)。
            // ドラムヘッドは表の最低モードが全段で平板と同じなので、どの Shape でも同じ音程
            else if (v->edge == int(Edge::Clamped))
                v->ratio = kC4 * std::pow(2.0, (note - 60) / 12.0) / lowestFreq(axisOf(*v), restK(), v);
            // ユニゾンの音程のずれ (Detune を動かしたら startBlock で追う)
            v->uniDetApplied = params.uniDetune;
            if (v->uniPos != 0.f) v->ratio *= std::exp2(double(v->uniPos) * double(params.uniDetune) / 1200.0);
            v->bendSt = params.pitchBend;
            v->pitchMul = float(std::exp2(double(v->bendSt) / 12.0));
            if (v->bendSt != 0.f) v->ratio *= std::exp2(double(v->bendSt) / 12.0);
            v->note = note;  // 胴の共鳴の高さに使う
            v->shellBp = {};
            v->fbKettleK = -1;
            v->snareAmt = params.snare > 0.f && drumVoice(*v) && !axisOf(*v).snare[0].empty() ? params.snare : 0.f;
            updateShape(*v);
            if (v->snareAmt > 0.f) v->mv.snareRest();  // 線を押し付けたつり合いから始める (打鍵の前に線が鳴らないように)
        }
        v->active = true;
        v->note = note;
        v->age = 0;
        v->startSeq = ++startCounter;
        const int mt = std::clamp(params.mallet, 0, kNumMallets - 1);
        // Low bright: 接触時間を短くする倍率 (C2・1 で 4)
        const double shorten = note < 60 && params.lowBright > 0.f ? std::exp2((60 - note) / 12.0 * double(std::min(params.lowBright, 1.f))) : 1.0;
        if (v->exciter == int(Exciter::Mallet) && mt > 0) {
            // 接触の物理モデル: マレットを打点のすぐ手前から速さ v0 で当てる。板は線形なので、力を hzScale 倍して
            // 板に加え、板の変位は 1/hzScale 倍して物理の値に戻す
            const auto& M = kMallets[mt];
            v->hz = true;
            // 接触を短くした分だけマレットを軽くする (力積は同じ)。重いままでは、硬くしても板に押し戻されて何度も当たり直した
            const double lighter = std::pow(shorten, kLowBrightMass);
            v->hzMass = float(M.mass / lighter);
            v->hzAlpha = M.alpha;
            v->hzHyst = M.hyst;
            v->hzScale = 0.0001f / v->hzMass;
            v->vm = kMalletSpeed * velocity;
            // 音程を上げるのは板を相似に縮めた (時間を 1/ratio 倍にした) のと同じ。硬さを ratio^(α+1) 倍すると
            // 接触の力学も相似になり (変位 1/ratio 倍・力 ratio 倍)、接触時間が 1/ratio 倍、力積と力の形が音域によらずそろう
            // Hardness: 接触時間を c 倍にするには K を c^-(α+1) 倍にする (Hertz の接触時間 ∝ K^-1/(α+1))
            const double c = std::pow(2.0, 1.0 - 2.0 * double(params.hardness));
            const double K = params.malletKOverride > 0 ? params.malletKOverride : M.K;
            // 接触時間 (強さ 0.6 の目安) が 3 サンプルより短いと計算が粗くなる (2 度当たりや音量の乱れ) ので、そこで止める
            const double q = std::min(v->ratio * shorten / c, M.contactMs * 1e-3 * sr / 3.0);
            v->hzK = float(K * std::pow(q, double(M.alpha) + 1.0) / lighter);
            if (shorten > 1.0) {
                // Felt (alpha > 2) の力は立ち上がりが急で、同じ長さのハン窓より高域が多い。短い窓とみなす
                const double lim = M.contactMs * 1e-3 * sr / 3.0, len = M.contactMs * 1e-3 * (M.alpha > 2.f ? kFeltPulse : 1.0);
                v->hzScale *= pulseLevelMatch(*v, len / std::min(v->ratio / c, lim), len / q);
            }
            v->xm = float(v->mv.strikeDisp()) / v->hzScale;
            v->hzLeft = int(0.05 * sr);  // 50ms 経ったら接触の計算をやめる (跳ね返った後の再接触を含む)
            v->hzIn = false;
            v->pulseLen = v->pulsePos = 0;
            v->contactSamples = 0;
            v->contacts = 0;
            v->gain = kGain[v->edge][0][0] * (params.malletGainOverride > 0 ? params.malletGainOverride : M.gain)
                      * (v->edge == int(Edge::Clamped) ? kMalletClampedGain[mt] : v->edge == kRodEdge ? kMalletRodGain[mt] : 1.f)
                      * float(std::pow(v->ratio, double(M.tilt) / 6.0206));
            v->gainR = v->gain * kRightGain[v->edge][0];
            applyRodTrim(*v, 0, 0);
            applyBarTrim(*v, 0, 0);
        } else if (v->exciter == int(Exciter::Mallet)) {
            v->hz = false;
            // 接触時間 tau のハン窓の力。力積は硬さによらず一定 (接触 1.2ms・ピーク 1 と同じ)
            // tau は C4 での値を音程に反比例させる (板を相似に縮めたのと同じ。音域で音色と音量が揃う)
            const double tau = 0.004 * std::pow(0.3 / 4.0, double(params.hardness)) / (v->ratio * shorten);
            v->pulseLen = std::max(2, int(tau * sr));
            v->pulsePos = 0;
            v->pulsePeak = float(velocity * 0.0012 / tau);
            if (shorten > 1.0) v->pulsePeak *= pulseLevelMatch(*v, tau * shorten, tau);
            v->gain = kGain[v->edge][0][0];
            v->gainR = v->gain * kRightGain[v->edge][0];
            applyRodTrim(*v, 0, 0);
            applyBarTrim(*v, 0, 0);
        } else {
            // 地図の動作点 (C4 に移調した板での値) を、音程に比例させる (周波数と弓圧を同じ倍率にすると力学は相似)
            const double r = kC4 * std::pow(2.0, (note - 60) / 12.0) / kC4;
            const auto op = bowPoint(*v, v->k);
            v->fb0 = float(op.fb * r);
            v->vb0 = float(op.vb);
            v->fbGain0 = float(0.05 * r);
            if (fresh) { v->pm = pressureMul(*v); v->sm = speedMul(*v); }
            applyBowMul(*v);
            v->gateTarget = 1.f;
            v->heldBlocks = 0;
            v->sustainReported = false;
            v->sustainBad = 0;
            if (fresh) {
                v->gate = 0.f;
                v->elapsed = 0;
                v->mv.v[v->target] = 0.05f;  // 種まき: 狙ったモードに初速度を与える
                v->kick = int(40 * sr / 88200.0);
                v->kickAmp = float(r * (0.3 + 0.7 * velocity));
            }
            // 強く弾くほど速く立ち上がる (0.4 秒〜0.1 秒)
            v->rampLen = std::max(1, int((0.4 - 0.3 * velocity) * sr));
        }
    }

    // All Notes Off (CC123): 全部の音を離鍵したのと同じ。サステインペダルを踏んでいても離す
    // (DAW の停止でペダルが戻らなくても、弓が鳴り続けないように)
    void allNotesOff()
    {
        for (auto& v : voices)
            if (v.active) releaseVoice(v);
    }
    // サステインペダル (CC64): 踏んでいる間に離した鍵は、ペダルを戻すまで離鍵しない
    void setSustain(bool on)
    {
        pedal = on;
        if (on) return;
        for (auto& v : voices)
            if (v.active && v.sustained) releaseVoice(v);
    }
    // All Sound Off (CC120)・ホストの reset: すぐに全部止める
    void allSoundOff()
    {
        for (auto& f : fades) f.left = 0;
        for (auto& v : voices) {
            v.active = false;
            v.mv.reset();
            v.hz = false;
            v.contactSamples = 0;
        }
        dec.reset();
        decR.reset();
    }

    void noteOff(int note)
    {
        for (auto& v : voices)
            if (v.active && v.note == note) {
                if (!pedal) releaseVoice(v);
                else if (!v.released) v.sustained = true;
            }
    }

    // ホストのレートで n サンプル (モノラル = 左の収音点) を書き込む
    void render(float* out, int n) { render(out, nullptr, n); }

    // ステレオ: 左右の収音点 (right が null なら左だけ)
    void render(float* left, float* right, int n)
    {
        for (int i = 0; i < n; ++i) {
            float s[2], s2[2];
            for (int j = 0; j < 2; ++j) {
                if (blockPos == 0) startBlock();
                float y = 0, y2 = 0;
                const float w = params.width;
                // 1 つのボイスを 1 サンプル進め、g 倍して足す
                auto mix = [&](Voice& v, float g) {
                    float a = tickVoice(v) * v.gain;
                    float b = v.mv.y2 * v.gainR;
                    if (v.snareAmt > 0.f) {
                        const float sn = v.mv.snOut * kSnOut * (v.exciter == int(Exciter::Mallet) ? 1.f : 0.25f);
                        a += sn * v.gain;
                        b += sn * v.gainR;
                    }
                    if (v.shellOn) {
                        const float sh = tickShell(v);
                        a += sh * v.gain;
                        b += sh * v.gainR;
                    }
                    // 声ごとに Width で混ぜてから、ユニゾンの定位で左右に振る (1 声なら 1 倍)
                    y += g * (a * v.panL);
                    y2 += g * (((1.f - w) * a + w * b) * v.panR);
                };
                for (auto& v : voices) {
                    if (!v.active) continue;
                    if (v.startDelay > 0) { --v.startDelay; continue; }
                    mix(v, 1.f);
                }
                if (fading > 0) {
                    fading = 0;
                    for (auto& f : fades) {
                        if (f.left <= 0) continue;
                        const float u = float(f.left) / float(fadeLen);
                        mix(f.v, u * u * (3.f - 2.f * u));
                        if (--f.left > 0) ++fading;
                    }
                }
                s[j] = y;
                s2[j] = y2;
                blockPos = (blockPos + 1) % kShapeBlock;
            }
            left[i] = dec.process(s[0], s[1]);
            if (right) right[i] = decR.process(s2[0], s2[1]);
        }
    }

    // アフタータッチ (0〜1): 変形量を今の値から 1 へ寄せる (ホイールと同じ向き。押し込むと板が曲がる)。
    // チャンネルは全部のボイス、ポリはその鍵のボイスだけ。30ms でなめらかに追従する
    void setChannelPressure(float p) { chanPress = std::clamp(p, 0.f, 1.f); }
    void setPolyPressure(int note, float p)
    {
        for (auto& v : voices)
            if (v.active && v.note == note) v.press = std::clamp(p, 0.f, 1.f);
    }
    // CC121・ホストの reset: 押し込みを戻す
    void clearPressure()
    {
        chanPress = 0.f;
        for (auto& v : voices) v.press = 0.f;
    }

    double stealFadeOverride = -1;  // 試験用: 奪われた音を下げる秒数 (prepare の前に)
    // 試験用: マレットの物理モデルで接触していたサンプル数の最大 (内部レート)
    int maxContactSamples() const
    {
        int c = 0;
        for (auto& v : voices) c = std::max(c, v.contactSamples);
        return c;
    }
    // 試験用: 当たった回数の最大 (2 度当たりを調べる)
    int maxContacts() const
    {
        int c = 0;
        for (auto& v : voices) c = std::max(c, v.contacts);
        return c;
    }
    double internalRate() const { return sr; }
    double contactRate() const { return sr; }

    // 今の曲面・Bow mode・変形量で、弓の位置のモード値が既定の位置の何倍か (画面の警告用、音を作るスレッドが毎ブロック書く)
    float bowCoupling() const { return bowCouplingShared.load(); }
    // 縁を固定した板で、打点 (0)・収音点 L (1)・R (2) の振動の大きさが、既定の位置の何倍か (画面の警告用)。
    // 低い 6 モードのモード値の二乗和の平方根で比べる。縁を固定した板でなければ、また収音点が Auto なら 1
    float edgeCoupling(int i) const { return edgeCouplingShared[size_t(std::clamp(i, 0, 2))].load(); }
    // 狙ったモードで持続しなかった音 (checkSustain)。count が増えたら、note と mode (Bow mode の番号) が最新
    struct SustainWarning { int count = 0, note = -1, mode = 0; };
    SustainWarning sustainWarning() const { return {sustainCountShared.load(), sustainNoteShared.load(), sustainModeShared.load()}; }

    int activeVoices() const
    {
        int c = 0;
        for (auto& v : voices) c += v.active;
        return c;
    }

private:
    struct Biquad {  // RBJ バンドパス (ピーク 0dB)
        float x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        float b0 = 0, a1 = 0, a2 = 0, a0inv = 1;
        void set(double fc, double Q, double sr)
        {
            const double w0 = 2 * 3.141592653589793 * std::min(fc, 0.45 * sr) / sr;
            const double al = std::sin(w0) / (2 * Q);
            a0inv = float(1.0 / (1 + al));
            b0 = float(al);
            a1 = float(-2 * std::cos(w0));
            a2 = float(1 - al);
        }
        float process(float x)
        {
            const float y = (b0 * x - b0 * x2 - a1 * y1 - a2 * y2) * a0inv;
            x2 = x1; x1 = x; y2 = y1; y1 = y;
            return y;
        }
    };

    // 胴の共鳴体 3 つ (Biquad と同じ式)。入力が共通なので x の履歴は 1 組、y は 3 つを SSE で同時に (2026-12-13)
    struct ShellRes {
        alignas(16) float b0[4] {}, a1[4] {}, a2[4] {}, a0inv[4] {}, y1[4] {}, y2[4] {};
        float x1 = 0, x2 = 0;
        void set(int j, double fc, double Q, double sr)
        {
            Biquad t;
            t.set(fc, Q, sr);
            b0[j] = t.b0; a1[j] = t.a1; a2[j] = t.a2; a0inv[j] = t.a0inv;
        }
        // 3 つの出力を y に入れる (4 つ目は 0)
        void process(float x, float* y)
        {
#if defined(__AVX2__)
            const __m128 b = _mm_load_ps(b0);
            const __m128 p1 = _mm_load_ps(y1), p2 = _mm_load_ps(y2);
            __m128 r = _mm_sub_ps(_mm_mul_ps(b, _mm_set1_ps(x)), _mm_mul_ps(b, _mm_set1_ps(x2)));
            r = _mm_sub_ps(r, _mm_mul_ps(_mm_load_ps(a1), p1));
            r = _mm_sub_ps(r, _mm_mul_ps(_mm_load_ps(a2), p2));
            r = _mm_mul_ps(r, _mm_load_ps(a0inv));
            _mm_store_ps(y2, p1);
            _mm_store_ps(y1, r);
            _mm_storeu_ps(y, r);
#else
            for (int j = 0; j < 3; ++j) {
                y[j] = (b0[j] * x - b0[j] * x2 - a1[j] * y1[j] - a2[j] * y2[j]) * a0inv[j];
                y2[j] = y1[j]; y1[j] = y[j];
            }
#endif
            x2 = x1; x1 = x;
        }
    };

    struct Voice {
        ModalVoice<float> mv;
        bool active = false;
        int note = -1, surface = 0, exciter = 0, target = 1, bowMode = 0, age = 0, quiet = 0, slot = 0, mallet = 0, edge = 0;
        int axis = 0;  // 表の組 (edge) の中の軸 (板は axisIndex(surface)、棒は 0 = Bar・1〜5 = 丸い棒)
        double ratio = 1;
        // マレット
        int pulseLen = 0, pulsePos = 0;
        float pulsePeak = 0;
        // 弓・フィードバック
        float fb = 0, vb = 0, gate = 0, gateTarget = 0, fbGain = 0, kickAmp = 0, vd = 0;
        float fb0 = 0, vb0 = 0, fbGain0 = 0;  // 倍率をかける前 (地図の動作点を音程に合わせた値)
        float pm = 1, sm = 1;                  // 弓圧・弓速の倍率 (なめらかに追従)
        float press = 0, pressCur = 0;         // ポリのアフタータッチ (変形量に効く) と、なめらかに追う値
        float k = 0;                           // このボイスの変形量
        float envTime = 0, lfoPhase = 0;       // 打鍵からの時間 (秒)、LFO の位相 (ラジアン)
        int rampLen = 1, elapsed = 0, kick = 0;
        Biquad bp;
        float level = 0, gain = 1, gainR = 1;
        float posComp = 1;
        // ユニゾン: 何番目か・何声か、位置 (-1〜+1)、かけてある Detune (セント)、左右の重み (等パワー・声の数の平方根で割る)
        int uniIndex = 0, uniCount = 1;
        float uniPos = 0, uniDetApplied = 0, panL = 1, panR = 1;
        int startDelay = 0;  // 鳴り始めるまでの内部サンプル (弓・フィードバックのユニゾン。位相をばらばらにする)                     // 弓の位置の補正 (applyBowMul)
        // マレットの物理モデル (Classic 以外)
        bool hz = false;
        bool hzIn = false;
        float xm = 0, vm = 0, hzScale = 1, hzK = 0, hzMass = 1, hzAlpha = 1, hzHyst = 0;
        int hzLeft = 0, contactSamples = 0, contacts = 0;
        int bowModeIndex() const { return bowMode; }
        // 弓・フィードバックが狙ったモードで持続しているかの見張り (画面に知らせる)
        int heldBlocks = 0;
        bool sustainReported = false;
        int sustainBad = 0;      // 続けて「持続していない」だった回数 (kSustainBadChecks 回で知らせる)
        // 張力による音程の揺れ (ドラムヘッドのマレット)、離鍵で止める
        float vel2 = 0, bendPeak = 0, bendMul = 1;
        bool released = false;
        bool sustained = false;                // 鍵は離したが、ペダルで延ばしている
        float bendSt = 0, pitchMul = 1;        // かけてあるピッチベンド (半音) と、その周波数の倍率
        std::uint64_t startSeq = 0;  // 打鍵の順番 (奪うボイスを選ぶとき、同じ age なら先に始めたもの)
        float muteMix = 0;                     // 離鍵後 20ms で 0 → 1
        // 胴の鳴り (ドラムヘッド): 膜の押しのける体積の速さ Σ shellQ_m v_m を共鳴体 3 つに通す
        bool shellOn = false;
        float snareAmt = 0;                    // 響き線 (打鍵で決まる。0 なら使わない)
        float fbKettleK = -1, fbKettleF = 0, fbKettleKet = -1, fbKettleAir = -1;   // フィードバックのバンドパスの中心 (胴の空気で結ばれた後) を求めた変形量と周波数
        alignas(32) float shellQ[kMaxModes] {};  // nm より先は使わない (v が 0 なので AVX2 の和で読んでも 0)
        ShellRes shellBp;
    };
    // ---- 打点・弓・収音点の位置 ----
    struct PosKey {
        float v[8] {};
        bool manual = false;
        static PosKey of(const Params& p)
        {
            PosKey k;
            const float a[8] = {p.strikeX, p.strikeY, p.bowX, p.bowY, p.pickLX, p.pickLY, p.pickRX, p.pickRY};
            for (int i = 0; i < 8; ++i) k.v[i] = a[i];
            k.manual = p.pickupManual;
            return k;
        }
        bool sameStrike(const PosKey& o) const { return v[0] == o.v[0] && v[1] == o.v[1]; }
        bool sameBow(const PosKey& o) const { return v[2] == o.v[2] && v[3] == o.v[3]; }
        bool samePick(const PosKey& o) const { return manual == o.manual && (!manual || (v[4] == o.v[4] && v[5] == o.v[5] && v[6] == o.v[6] && v[7] == o.v[7])); }
    };
    struct Slot {
        AxisCache cache;
        BowPoint bow[3][5];
        int targets[3] = {kBowModes[0], kBowModes[1], kBowModes[2]};
        // 位置を動かすための情報 (writeSlot が書く)
        ShapeTable tab;                  // この形の軸だけ (格子つき)
        std::string axis;
        bool hasTab = false, standard = true;
        bool clamped = false;            // 縁を固定した板として計算した形
        bool drum = false;               // ドラムヘッド (描いた輪郭に張力) として計算した形
        Spots spots;                     // 既定の位置をこの輪郭に写したもの
        std::vector<Vec2> poly;          // 輪郭 (standard なら空)
        std::vector<double> cands;
        PosKey have;                     // どの位置で計算したか (今の位置と違えば計算し直す)
    };

    PosKey wantPos;                 // 今のパラメーターの位置
    // 縁ごとの表と、既存の4曲面とドラムヘッドの値 (ドラムヘッドは縁を固定した側だけ使う)
    struct EdgeSet {
        const ShapeTable* tab = nullptr;
        std::array<AxisCache, kNumAxes> cache;
        std::array<PosKey, kNumAxes> have;  // 軸ごとに、どの位置で計算したか
        BowPoint bowMap[3][kNumAxes][5];    // [モード][軸][k=0,0.25,...,1]
        std::array<Spots, kNumAxes> def;  // 軸ごとの既定の位置 (縁を固定した側のドラムヘッドだけ弓の点が違う)
        int targets[kNumAxes][3] {};      // 軸ごとの Low・Mid・High で鳴らすモード
    };
    std::array<EdgeSet, 3> edges;  // 0 = 自由端、1 = 縁を固定した板 (ドラムヘッドも)、2 = 棒 (kRodEdge)
    bool rodsReady = false;
    std::vector<Vec2> stdPoly;
    std::vector<double> stdCands;

    // 位置 (今の輪郭の座標) を、この輪郭の上の点にする。既定の位置そのものなら def (以前と同じ値) を使う
    Vec2 placePoint(float x, float y, double defX, double defY, double defMx, double defMy, const std::vector<Vec2>* poly,
                    const std::vector<double>& cands) const
    {
        // 既定の位置 (画面のつまみを経由した丸めの差 0.01mm まではそのものとみなす)
        if (std::abs(double(x) - defX) < 1e-5 && std::abs(double(y) - defY) < 1e-5) return {defMx, defMy};
        return outline::mapPointFast(stdPoly, poly ? *poly : stdPoly, {double(x), double(y)}, cands);
    }

    // 位置の組 (cache の 6 つの値) を、表 t の軸 axis で計算し直す。which: 1=打点 2=弓 4=収音点
    void computeSpots(AxisCache& c, const ShapeTable& t, const std::string& axis, const Spots& def, const std::vector<Vec2>* poly,
                      const std::vector<double>& cands, int which) const
    {
        const PosKey& k = wantPos;
        if (which & 1) {
            const auto q = placePoint(k.v[0], k.v[1], Positions::strikeX, Positions::strikeY, def.strikeX, def.strikeY, poly, cands);
            t.stepValues(axis, q.x, q.y, c.ps.data());
        }
        if (which & 2) {
            // 既定の位置のままなら Bow mode ごとの既定の点 (縁を固定した板ではモードごとに違う)、動かしたら 3 つとも同じ点
            for (int i = 0; i < 3; ++i) {
                const auto q = placePoint(k.v[2], k.v[3], Positions::bowX, Positions::bowY, def.bowX[i], def.bowY[i], poly, cands);
                const auto q0 = placePoint(k.v[2], k.v[3], Positions::bowX, Positions::bowY, def.bowX[0], def.bowY[0], poly, cands);
                if (i > 0 && q.x == q0.x && q.y == q0.y) c.pb[i] = c.pb[0];
                else t.stepValues(axis, q.x, q.y, c.pb[i].data());
            }
        }
        if (which & 4) {
            if (!k.manual) {
                t.stepValues(axis, def.pickupX, def.pickupY, c.pp.data());
                t.stepValues(axis, def.bowPickupX, def.bowPickupY, c.pq.data());
                t.stepValues(axis, def.pickupRX, def.pickupRY, c.ppR.data());
                t.stepValues(axis, def.bowPickupRX, def.bowPickupRY, c.pqR.data());
                midPickups(c, t, axis, def, true);
            } else {
                const auto l = placePoint(k.v[4], k.v[5], Positions::pickupX, Positions::pickupY, def.pickupX, def.pickupY, poly, cands);
                const auto r = placePoint(k.v[6], k.v[7], Positions::pickupRX, Positions::pickupRY, def.pickupRX, def.pickupRY, poly, cands);
                t.stepValues(axis, l.x, l.y, c.pp.data());
                c.pq = c.pp;
                t.stepValues(axis, r.x, r.y, c.ppR.data());
                c.pqR = c.ppR;
                midPickups(c, t, axis, def, false);
            }
        }
    }

    static int diffOf(const PosKey& have, const PosKey& want)
    {
        return (want.sameStrike(have) ? 0 : 1) | (want.sameBow(have) ? 0 : 2) | (want.samePick(have) ? 0 : 4);
    }

    // 縁 e・軸 s の値を今の位置で計算し直す (変わった点だけ)
    void refreshAxis(int e, int s)
    {
        if (e == kRodEdge) return;  // 棒の位置は固定 (setRodTable で計算済み)
        auto& es = edges[size_t(e)];
        const int which = diffOf(es.have[size_t(s)], wantPos);
        if (!which) return;
        es.have[size_t(s)] = wantPos;
        computeSpots(es.cache[size_t(s)], *es.tab, es.tab->hasAxis(surfaceKey(s)) ? surfaceKey(s) : surfaceKey(0), es.def[size_t(s)], nullptr, stdCands, which);
    }

    void refreshSlot(Slot& sl)
    {
        const int which = diffOf(sl.have, wantPos);
        if (!which) return;
        sl.have = wantPos;
        if (!sl.hasTab) {
            // まだ何も描いていない枠 (全段が自由端の平板): 平板 (曲面の段 0) の値を全段に写す
            refreshAxis(0, 0);
            const auto& f = edges[0].cache[0];
            auto& c = sl.cache;
            for (size_t j = 0; j < c.f.size(); ++j) {
                const size_t j0 = j % size_t(nm);
                c.pp[j] = f.pp[j0]; c.ps[j] = f.ps[j0]; c.pq[j] = f.pq[j0]; c.ppR[j] = f.ppR[j0]; c.pqR[j] = f.pqR[j0];
                for (int i = 0; i < 3; ++i) c.pb[i][j] = f.pb[i][j0];
            }
            return;
        }
        computeSpots(sl.cache, sl.tab, sl.axis, sl.spots, sl.standard ? nullptr : &sl.poly, sl.standard ? stdCands : sl.cands, which);
    }

    const ShapeTable* tab = nullptr;
    int nm = 0, nSteps = 0;  // nm: 板の表のモード数 (40)。形ごとの数は AxisCache::nm、ボイスごとは mv.nm
    double sr = 88200;
    Params params;
    std::array<Voice, kVoices> voices;
    // 奪われたボイスの写し。形は奪われたときのまま (setShape しないので、枠や表には触らない)、kStealFadeSec で 0 まで下げる
    struct Fade { Voice v; int left = 0; };
    static constexpr double kStealFadeSec = 0.005;
    std::array<Fade, kVoices> fades;
    int fading = 0, fadeLen = 1;      // 下げている途中の数、下げる長さ (内部サンプル)
    void fadeOut(const Voice& v)
    {
        // まだ鳴り始めていない声 (同じ瞬間の和音で奪い合ったときなど) は、下げるものがない
        if (v.startDelay > 0) return;
        float e = 0;
        for (int m = 0; m < v.mv.nm; ++m) e += v.mv.v[m] * v.mv.v[m];
        if (e == 0.f) return;
        auto* f = &fades[0];
        for (auto& x : fades) if (x.left < f->left) f = &x;  // 空き。なければ、いちばん小さくなっているもの
        f->v = v;
        f->left = fadeLen;
        ++fading;
    }
    std::uint64_t startCounter = 0;   // 打鍵の通し番号 (Voice::startSeq)
    std::minstd_rand uniRng {12345};  // ユニゾンの位相 (弓・フィードバックの鳴り始めの遅れ)
    std::array<Slot, kSlots> slots;
    int curSlot = 0;                       // 音を作るスレッドだけが書く
    std::atomic<int> pending {-1};         // 作る側が渡した枠 (未切り替え)
    std::atomic<unsigned> busy {1u};       // 音を作る側が使っている枠のビット
    std::atomic<int> curSlotShared {0};    // curSlot の写し (作る側が読む)
    std::atomic<float> bowCouplingShared {1.f};
    std::array<std::atomic<float>, 3> edgeCouplingShared {1.f, 1.f, 1.f};
    std::atomic<int> sustainCountShared {0}, sustainNoteShared {-1}, sustainModeShared {0};
    int lastPublished = 0;                 // 作る側だけが読み書き
    // 描いた Bar・Rod [pool]: 音を作る側の今の軸 (-1 = まだない)、作る側が最後に渡した軸、渡した軸 (音を作る側が次のブロックで取る)、使っている軸のビット
    int curPoolAxis[2] = {-1, -1};
    static constexpr int kMaxSteps = 32;
    // 描いた Bar・Rod の音量合わせ [軸 − kBarCustomAxis][励振][Bow mode][段] (writeCustomAxis)。R は右の収音点に追加でかける
    float customTrim[2 * kCustomPerPool][3][3][kMaxSteps] {};
    float customTrimR[2 * kCustomPerPool][3][3][kMaxSteps] {};
    // 描いた Bar・Rod の音量を基準の軸にそろえる (applyRodTrim の後に。k は今の Morph とホイール。Rod は全段同じ)
    template <class V> void applyBarTrim(V& v, int exciter, int mode) const
    {
        if (v.edge != kRodEdge || v.axis < kBarCustomAxis) return;
        const float k = std::clamp(params.shape + params.wheel * (1.f - params.shape), 0.f, 1.f) * float(nSteps - 1);
        const int s0 = std::clamp(int(k), 0, std::min(nSteps, kMaxSteps) - 1), s1 = std::min(s0 + 1, std::min(nSteps, kMaxSteps) - 1);
        const int ai = std::clamp(v.axis - kBarCustomAxis, 0, 2 * kCustomPerPool - 1), e = std::clamp(exciter, 0, 2), m = std::clamp(mode, 0, 2);
        const auto& t = customTrim[ai][e][m];
        const auto& tR = customTrimR[ai][e][m];
        const float f = k - float(s0);
        const float g = t[s0] + f * (t[s1] - t[s0]);
        v.gain *= g;
        v.gainR *= g * (tR[s0] + f * (tR[s1] - tR[s0]));
    }
    std::atomic<int> curPoolShared[2] {{-1}, {-1}};
    int lastPoolPublished[2] = {-1, -1};
    std::atomic<int> poolPending[2] {{-1}, {-1}};
    std::atomic<unsigned> poolBusy[2] {{0u}, {0u}};
    int curSlotForBuilder() const { return curSlotShared.load(); }

    const AxisCache& axisOf(const Voice& v) const
    {
        return v.surface == kCustomSurface ? slots[size_t(v.slot)].cache : edges[size_t(v.edge)].cache[size_t(v.axis)];
    }
    // 曲面 surf で鳴らすときの、表の組の中の軸 (棒は Bar = 0、Rod は 1 + Rod shape)
    int axisFor(int surf) const
    {
        if (surf == kBarSurface) return params.barCustom && curPoolAxis[0] >= 0 ? curPoolAxis[0] : 0;
        if (surf == kRodSurface) {
            if (params.rodShape >= kNumRodShapes) return curPoolAxis[1] >= 0 ? curPoolAxis[1] : 1;  // Custom (渡されるまでは Straight)
            return 1 + std::clamp(params.rodShape, 0, kNumRodShapes - 1);
        }
        return axisIndex(surf);
    }
    // 鳴らす曲面。Drumhead で輪郭を変えていて、その輪郭のドラムヘッドを計算し終えていれば、描いた形の枠 (Custom と同じ扱い)
    int playSurface() const
    {
        const int s = std::clamp(params.surface, 0, kRodSurface);
        if (isRodSurface(s) && !rodsReady) return 0;  // 棒の表がない (ツールなど): Dome で鳴らす
        if (s == kDrumSurface && params.drumCustom && slots[size_t(curSlot)].drum) return kCustomSurface;
        return s;
    }
    // 曲面 surf で鳴らすときの縁
    int edgeOf(int surf) const
    {
        if (surf == kCustomSurface) return int(slots[size_t(curSlot)].clamped);
        if (surf == kDrumSurface) return int(Edge::Clamped);
        if (isRodSurface(surf)) return kRodEdge;
        return std::clamp(params.edge, 0, 1);
    }
    Decimator2 dec, decR;
    float chanPress = 0;
    // 弓圧は 3 倍、弓速は 1.4 倍まで。弓速を下げて弓圧を上げると倍音が増える (harmonicopt bowgrid)
    static constexpr float kPressMax = 3.f, kSpeedMax = 1.4f;
    static constexpr float kPosCompMax = 4.f, kPosCompMin = 0.25f;

    float pressureMul(const Voice&) const { return std::min(kPressMax, params.pressure); }
    float speedMul(const Voice&) const { return std::min(kSpeedMax, params.speed); }
    void applyBowMul(Voice& v)
    {
        // posComp: フィードバックの位置を動かした分の補正 (既定の位置でのモード値 / 今の位置のモード値)。
        // 弓は補正しない (poscheck: 弓圧を ψ² や ψ で補正すると、節の近くでほかのモードが鳴って失敗が増えた)
        // 弓圧・駆動の強さは音程に比例させる (打鍵のときと同じ) ので、ピッチベンドの倍率もかける
        v.fb = v.fb0 * v.pm * v.pitchMul;
        v.vb = v.vb0 * v.sm;
        v.fbGain = v.fbGain0 * v.pm * v.posComp * v.pitchMul;
    }
    float kCur = 0, kAlpha = 0.1f, kVoiceAlpha = 0.5f, gateStep = 0.001f;

    // Morph・モジュレーションホイール・チャンネルのアフタータッチで決まる変形量 (どれも 1 へ寄せる)
    float wantK() const
    {
        const float k = params.shape + std::clamp(params.wheel, 0.f, 1.f) * (1.f - params.shape);
        return k + chanPress * (1.f - k);
    }

    // 落ち着いた後の変形量 (エンベロープが戻った後、Hold なら上がりきった後。LFO は中心)
    float restK() const
    {
        return std::clamp(kCur + (params.envDecay >= kEnvHold ? params.envAmount : 0.f), 0.f, 1.f);
    }

    // ボイスの変形量の目標 (共通の変形量 + エンベロープ + LFO)
    float voiceK(const Voice& v) const
    {
        const float a = std::max(0.f, params.envAttack), d = std::max(0.05f, params.envDecay), t = v.envTime;
        float e;
        if (t < a) e = t / a;
        else if (d >= kEnvHold) e = 1.f;
        else e = std::exp(-3.f * (t - a) / d);
        const float base = kCur + v.pressCur * (1.f - kCur);  // ポリのアフタータッチはその鍵だけ
        return std::clamp(base + params.envAmount * e + params.lfoDepth * std::sin(v.lfoPhase), 0.f, 1.f);
    }
    int blockPos = 0;

    float tickVoice(Voice& v)
    {
        if (v.exciter == int(Exciter::Mallet)) {
            float fm = 0;
            if (v.hz && v.hzLeft > 0) {
                --v.hzLeft;
                // マレットと板を同じサンプルの中で陰的に解く (硬いマレットは接触が数サンプルしかなく、陽的では跳ね回る)。
                // 板の打点は 1 サンプル後に (自由な変位) + gs·F になる。マレットも F で押し戻されるので、
                // 食い込み δ = δ0 − C·F (C = dt²/m + gs)。F = K h δ^α を F について解く (h は戻りの遅さの項、前のサンプルの値)。
                // 物理の値で解く (板の変位は 1/hzScale 倍、板に加える力は hzScale 倍なので gs はそのまま)
                const float dt = float(1.0 / sr);
                const float uf = v.mv.strikeFreeDisp() / v.hzScale, up = v.mv.strikeVel() / v.hzScale;
                const float d0 = v.xm + v.vm * dt - uf;
                const float h = std::max(0.f, 1.f + v.hzHyst * (v.vm - up));
                float F = 0;
                if (d0 > 0 && h > 0) {
                    const float C = dt * dt / v.hzMass + v.mv.gs, Kh = v.hzK * h;
                    float lo = 0, hi = d0 / C;  // g(F) = F − Kh (d0 − C F)^α は単調増加、g(lo) < 0 < g(hi)
                    F = std::min(hi, Kh * std::pow(d0, v.hzAlpha));
                    for (int it = 0; it < 30; ++it) {
                        const float d = std::max(0.f, d0 - C * F);
                        const float pw = std::pow(d, v.hzAlpha - 1.f);
                        const float gF = F - Kh * pw * d;
                        if (gF > 0) hi = F; else lo = F;
                        const float dg = 1.f + Kh * v.hzAlpha * pw * C;
                        float Fn = F - gF / dg;
                        if (!(Fn > lo && Fn < hi)) Fn = 0.5f * (lo + hi);  // Newton が外れたら二分
                        if (std::abs(Fn - F) <= 1e-6f * F) { F = Fn; break; }
                        F = Fn;
                    }
                    ++v.contactSamples;
                    if (!v.hzIn) ++v.contacts;
                }
                v.hzIn = F > 0;
                v.vm -= F / v.hzMass * dt;
                v.xm += v.vm * dt;
                fm = F * v.hzScale;
            }
            if (v.pulsePos < v.pulseLen) {
                fm = v.pulsePeak * 0.5f * (1.f - std::cos(2.f * 3.14159265f * v.pulsePos / v.pulseLen));
                ++v.pulsePos;
            }
            const float y = v.mv.tick(0.f, 0.f, fm);
            v.level = std::max(v.level, std::abs(y));
            return y;
        }
        // 弓を当てる・離す (30ms で弓圧・駆動を上げ下げ)
        if (v.gate < v.gateTarget) v.gate = std::min(v.gateTarget, v.gate + gateStep);
        else if (v.gate > v.gateTarget) v.gate = std::max(v.gateTarget, v.gate - gateStep);
        ++v.elapsed;
        float y;
        if (v.exciter == int(Exciter::Bow)) {
            const float vbt = v.vb * std::min(1.f, float(v.elapsed) / float(v.rampLen));
            y = v.mv.tick(v.fb * v.gate, vbt, 0.f);
        } else {
            // フィードバック: 弓の位置の速度 → バンドパス → tanh で飽和 → 同じ点に力として戻す
            const float yb = v.bp.process(v.vd);
            float fd = v.fbGain * v.gate * std::tanh(yb / 1e-3f);
            if (v.kick > 0) { fd += v.kickAmp; --v.kick; }
            y = v.mv.tick(0.f, 0.f, 0.f, nullptr, nullptr, fd);
            v.vd = v.mv.bowPointVelocity();
        }
        v.level = std::max(v.level, std::abs(y));
        return y;
    }

    // 胴の鳴り: 膜が押しのける体積の速さを共鳴体に通す (胴から膜へは戻さない)
    float tickShell(Voice& v)
    {
#if defined(__AVX2__)
        const float u = v.mv.dot8(v.shellQ, v.mv.v);  // 8 モードずつ (2026-12-13)
#else
        float u = 0;
        for (int m = 0; m < v.mv.nm; ++m) u += v.shellQ[m] * v.mv.v[m];
#endif
        float y[4];
        v.shellBp.process(u, y);
        float o = 0;
        for (int i = 0; i < 3; ++i) o += kShellWeight[i] * y[i];
        // 弓・フィードバックは 1 つのモードの持続音なので、胴を通しても新しい音は加わらず大きくなるだけ (Shell 1 で +5〜6dB)。1/4 にする
        o *= params.shell * kShellGain * (v.exciter == int(Exciter::Mallet) ? 1.f : 0.25f);
        v.level = std::max(v.level, std::abs(o));
        return o;
    }

    void updatePan(Voice& v) const
    {
        if (v.uniCount <= 1) { v.panL = v.panR = 1.f; return; }
        const float angle = (v.uniPos * std::clamp(params.uniSpread, 0.f, 1.f) + 1.f) * 0.25f * 3.14159265f;
        const float g = 1.f / std::sqrt(float(v.uniCount));
        v.panL = std::sqrt(2.f) * std::cos(angle) * g;
        v.panR = std::sqrt(2.f) * std::sin(angle) * g;
    }

    // Low bright: 接触時間を t0 から t1 に短くしても音量が変わらないように、力にかける倍率。力積の同じハン窓の力で叩いたときの、
    // 初めの 0.3 秒の収音点の速さのエネルギーをモードごとに足して比べる
    float pulseLevelMatch(const Voice& v, double t0, double t1) const
    {
        auto hann = [](double x) {  // ハン窓のスペクトル (直流を 1 とする)、x = 周波数 × 長さ
            if (x < 1e-6) return 1.0;
            if (std::abs(x - 1.0) < 1e-6) return 0.5;
            const double px = 3.141592653589793 * x;
            return std::sin(px) / (px * (1.0 - x * x));
        };
        double e0 = 0, e1 = 0;
        for (int m = 0; m < v.mv.nm; ++m) {
            if (v.mv.w2[m] <= 0) continue;
            const double f = std::sqrt(double(v.mv.w2[m])) / 6.283185307179586;
            const double sig = std::max(1e-3, (1.0 - v.mv.c1[m]) / (1.0 + v.mv.c1[m]) * sr);
            const double a = double(v.mv.phs[m]) * v.mv.php[m], h0 = hann(f * t0), h1 = hann(f * t1);
            const double w = a * a * (1.0 - std::exp(-0.6 * sig)) / sig;
            e0 += w * h0 * h0;
            e1 += w * h1 * h1;
        }
        return e1 > 0 ? float(std::clamp(std::sqrt(e0 / e1), 0.1, 2.0)) : 1.f;
    }

    void releaseVoice(Voice& v)
    {
        if (v.exciter != int(Exciter::Mallet)) v.gateTarget = 0.f;
        v.released = true;  // Release mute が 0 なら鳴り続ける (マレットで叩いた板も)
        v.sustained = false;
    }

    // ピッチベンド: 音ごとに約 5ms でなめらかに追う
    void followPitchBend(Voice& v)
    {
        if (v.bendSt == params.pitchBend) return;
        const float d = params.pitchBend - v.bendSt;
        const float next = std::abs(d) < 1e-3f ? params.pitchBend : v.bendSt + kVoiceAlpha * d;
        v.ratio *= std::exp2(double(next - v.bendSt) / 12.0);
        v.bendSt = next;
        v.pitchMul = std::exp2(next / 12.f);
    }

public:
    // 作る側が渡した形 (枠・描いた棒の軸) に切り替え、使っているものを知らせる。ブロックの初めに自分でも呼ぶ。
    // 打鍵の前に呼べば、渡されたばかりの形がその打鍵から鳴る
    void adoptShapes()
    {
        const int p = pending.exchange(-1);
        if (p >= 0) { curSlot = p; curSlotShared.store(p); }
        for (int pool = 0; pool < 2; ++pool) {
            const int pb = poolPending[pool].exchange(-1);
            if (pb >= 0) { curPoolAxis[pool] = pb; curPoolShared[pool].store(pb); }
            const int lo = poolFirst(pool), hi = lo + kCustomPerPool;
            unsigned bb = curPoolAxis[pool] >= 0 ? 1u << curPoolAxis[pool] : 0u;
            for (const auto& v : voices)
                if (v.active && v.edge == kRodEdge && v.axis >= lo && v.axis < hi) bb |= 1u << v.axis;
            poolBusy[pool].store(bb);
        }
        unsigned b = 1u << curSlot;
        for (const auto& v : voices)
            if (v.active && v.surface == kCustomSurface) b |= 1u << v.slot;
        busy.store(b);
    }

private:
    bool pedal = false;  // サステインペダルを踏んでいる

    void startBlock()
    {
        // ユニゾン: Detune・Spread を動かしたら鳴っている声も追う
        for (auto& v : voices) {
            if (!v.active || v.uniCount <= 1) continue;
            if (v.uniDetApplied != params.uniDetune) {
                v.ratio *= std::exp2(double(v.uniPos) * double(params.uniDetune - v.uniDetApplied) / 1200.0);
                v.uniDetApplied = params.uniDetune;
            }
            updatePan(v);
        }
        adoptShapes();
        const unsigned b = busy.load();
        // 位置が動いたら計算し直す。使っている曲面と枠だけ (ほかは使うときに計算する。空いた枠は作る側が
        // 書いているかもしれないので触らない)
        wantPos = PosKey::of(params);
        {
            // ビット: 縁×kNumAxes + 軸
            const int ps = playSurface();
            static_assert(3 * kNumAxes <= 64);
            using U = std::uint64_t;
            U used = ps != kCustomSurface ? U(1) << (edgeOf(ps) * kNumAxes + axisFor(ps)) : U(0);
            for (const auto& v : voices)
                if (v.active && v.surface != kCustomSurface) used |= U(1) << (v.edge * kNumAxes + v.axis);
            for (int e = 0; e < 2; ++e)
                for (int s = 0; s < kNumAxes; ++s)
                    if (used & (U(1) << (e * kNumAxes + s))) refreshAxis(e, s);
        }
        for (int i = 0; i < kSlots; ++i)
            if (b & (1u << i)) refreshSlot(slots[size_t(i)]);
        {
            const int surf = playSurface(), bm = std::clamp(params.bowMode, 0, 2);
            const auto& es = edges[size_t(edgeOf(surf))];
            const auto& c = surf == kCustomSurface ? slots[size_t(curSlot)].cache : es.cache[size_t(axisFor(surf))];
            const size_t T = size_t(surf == kCustomSurface ? slots[size_t(curSlot)].targets[bm] : es.targets[axisFor(surf)][bm]);
            int i; double tt;
            tab->stepOf(kCur, i, tt);
            const float t = float(tt), u = 1.f - t;
            const int nm = c.nm;  // この形のモード数
            const size_t o0 = size_t(i) * nm + T, o1 = o0 + nm;
            const float ref = std::abs(u * c.pbRef[bm][o0] + t * c.pbRef[bm][o1]), now = std::abs(u * c.pb[bm][o0] + t * c.pb[bm][o1]);
            bowCouplingShared.store(ref > 0 ? now / ref : 1.f);
            // 縁を固定した板: 縁の近くはほとんど動かない (自由端は逆に縁がいちばん動く)
            const bool cl = edgeOf(surf) == int(Edge::Clamped);
            auto level = [&](const std::vector<float>& a) {
                double e = 0;
                for (int m = 0; m < std::min(nm, 6); ++m) {
                    const double x = u * a[size_t(i) * nm + m] + t * a[size_t(i + 1) * nm + m];
                    e += x * x;
                }
                return std::sqrt(e);
            };
            float ec[3] = {1.f, 1.f, 1.f};
            if (cl) {
                const double rs = level(c.psRef), rp = level(c.ppRef);
                ec[0] = rs > 0 ? float(level(c.ps) / rs) : 1.f;
                if (params.pickupManual) {
                    ec[1] = rp > 0 ? float(level(c.pp) / rp) : 1.f;
                    ec[2] = rp > 0 ? float(level(c.ppR) / rp) : 1.f;
                }
            }
            for (int j = 0; j < 3; ++j) edgeCouplingShared[size_t(j)].store(ec[j]);
        }
        kCur += kAlpha * (wantK() - kCur);
        // 弓圧・弓速の倍率は約 30ms でなめらかに追従させる (弓が安定領域から急に外れないように)
        const float aMul = float(kShapeBlock / (0.03 * sr));
        const int quietBlocks = int(0.2 * sr / kShapeBlock);
        for (auto& v : voices) {
            if (!v.active) continue;
            ++v.age;
            // 励振が止まっていて、0.2 秒続けて -100dB 未満なら止める
            const bool driving = v.exciter == int(Exciter::Mallet) ? (v.pulsePos < v.pulseLen || (v.hz && v.hzLeft > 0)) : v.gate > 0.f;
            if (!driving && v.level * v.gain < 1e-5f) {
                if (++v.quiet > quietBlocks) { v.active = false; continue; }
            } else {
                v.quiet = 0;
            }
            v.level = 0;
            {
                const float blockSec = float(kShapeBlock / sr);
                v.envTime += blockSec;
                v.lfoPhase += 6.2831853f * std::max(0.f, params.lfoRate) * blockSec;
                if (v.lfoPhase > 6.2831853f) v.lfoPhase -= 6.2831853f;
                // 自動化を使わないときは共通の変形量そのまま (以前と同じ音)。使うときは打ち直しの跳びをならす
                if (v.pressCur != v.press) {
                    v.pressCur += kAlpha * (v.press - v.pressCur);
                    if (std::abs(v.press - v.pressCur) < 1e-4f) v.pressCur = v.press;
                }
                if (params.envAmount == 0.f && params.lfoDepth == 0.f) v.k = voiceK(v);
                else v.k += kVoiceAlpha * (voiceK(v) - v.k);
            }
            if (v.released && params.releaseMute > 0.f) v.muteMix = std::min(1.f, v.muteMix + float(kShapeBlock / (0.02 * sr)));
            followPitchBend(v);
            updateBend(v);
            if (v.exciter != int(Exciter::Mallet)) {
                v.pm += aMul * (pressureMul(v) - v.pm);
                v.sm += aMul * (speedMul(v) - v.sm);
                applyBowMul(v);
                checkSustain(v);
            }
            updateShape(v);
        }
    }

    // 張力による音程の揺れ: 膜は大きく揺れるほど伸びて張力が増え、音程が上がる (伸び ∝ 揺れの 2 乗 ≈ ボイスのエネルギー)。
    // 打鍵後のエネルギーの最大を基準に、上がる量 = Tension bend × 強さ² × (今のエネルギー / 最大)。全モードを同じ倍率で動かす。
    // 揺れが消えれば鍵盤の音程に戻る。ドラムヘッドのマレットだけ (弓・フィードバックは揺れが続くので音程がずれたままになる)
    void updateBend(Voice& v)
    {
        const bool drum = v.surface == kDrumSurface || (v.surface == kCustomSurface && slots[size_t(v.slot)].drum);
        if (params.tensionBend <= 0.f || v.exciter != int(Exciter::Mallet) || !drum) { v.bendMul = 1.f; return; }
        float e = 0;
        for (int m = 0; m < v.mv.nm; ++m) e += v.mv.modeEnergy(m);
        v.bendPeak = std::max(v.bendPeak, e);
        const float r = v.bendPeak > 0 ? e / v.bendPeak : 0.f;
        v.bendMul = std::exp2(params.tensionBend * v.vel2 * r / 12.f);
    }

public:
    // Release mute (0〜1) で、離鍵後に加える減衰の残響時間 (秒、−60dB まで)。1 で 0.1 秒、0.5 で約 1.7 秒
    // 胴の共鳴体: 鍵盤の音程に対する比・Q・重み (仮の値、試聴で詰める)。膜が押しのける空気の量の変化で駆動する
    static constexpr float kShellRatio[3] = {0.75f, 1.6f, 2.7f};
    static constexpr float kShellQ[3] = {15.f, 20.f, 25.f};
    static constexpr float kShellWeight[3] = {1.f, 0.7f, 0.5f};
    // 響き線: 今の輪郭の座標で、中心を通る x の向きの一直線上の点。線の重さは Snare × kSnMass × (中心の点の膜の重さ)、
    // 線のばねの高さ kSnWireHz・接触の硬さ kSnContactHz (C4 に合わせた板での値、音程の倍率をかける)、押し付け kSnPreload (変位)。
    // 押し付けは 1/音程の倍率² (1/倍率 では低い音ほど鳴りすぎ、高い音で鳴らなかった。edgecheck snare の音域)。
    // 出力: 線と膜の速度の差 (離れてぶつかる音) × kSnOut。弓・フィードバックは鳴り続けて大きすぎるので 1/4
    static constexpr int kSnarePts = 5;
    static constexpr float kSnareX[kSnarePts] = {-0.09f, -0.045f, 0.f, 0.045f, 0.09f};
    static constexpr float kSnMass = 0.05f;
    static constexpr float kSnWireHz = 150.f;
    static constexpr float kSnContactHz = 3000.f;
    static constexpr float kSnZeta = 0.2f;
    static constexpr float kSnPreload = 3e-6f;
    static constexpr float kSnOut = 0.5f;
    static constexpr float kShellGain = 0.03f;  // Shell 1 でマレットの胴の分が膜の約 −3dB (edgecheck shell)
    static float releaseT60(float mute) { return 0.1f * std::pow(300.f, 1.f - mute); }

private:
    // 弓・フィードバックで鍵を押さえている間、打鍵から kSustainCheckSec 後から 50ms ごとに、狙ったモード
    // (と周波数が 1% 以内のモード。正方形に近い板の縮退した対) のエネルギーより大きいモードがほかにあれば、1 音につき 1 回知らせる。
    // 全体に対する割合では判定しない (Free の高音では狙ったモードが最大のまま、ほかの 2 つが計 5 割を持ち、音程は正しい)。
    // 物理モデルなので、形・位置・弓圧・音域によっては弓が負けてほかのモードが鳴る (rangecheck)
    void checkSustain(Voice& v)
    {
        if (v.gateTarget <= 0.f || v.sustainReported) return;
        ++v.heldBlocks;
        const int start = int(kSustainCheckSec * sr / kShapeBlock), every = std::max(1, int(0.05 * sr / kShapeBlock));
        if (v.heldBlocks < start || (v.heldBlocks - start) % every != 0) return;
        const auto& mv = v.mv;
        const float wt = mv.w2[v.target];
        // 鳴らすモードの 2〜8 倍の近く (周波数 1% 以内) のモードは、弓の倍音で鳴っているだけのことがある (倍音をそろえた形)。
        // それらは、鳴らすモードがそれより 20dB 以上小さいとき (弓がそのモードに移った) だけ失敗とみなす
        float eT = 0, eOther = 0, eHarm = 0;
        for (int m = 0; m < mv.nm; ++m) {
            const float e = mv.modeEnergy(m);
            if (wt <= 0 || mv.w2[m] <= 0) { eOther = std::max(eOther, e); continue; }
            const float r = std::sqrt(mv.w2[m] / wt);
            const float h = std::round(r);
            if (std::abs(r - 1.f) < 0.01f) eT += e;
            else if (h >= 2.f && h <= 8.f && std::abs(r / h - 1.f) < 0.01f) eHarm = std::max(eHarm, e);
            else eOther = std::max(eOther, e);
        }
        const bool bad = (eOther > 0 && eT < eOther) || eT < 0.01f * eHarm;
        v.sustainBad = bad ? v.sustainBad + 1 : 0;
        if (v.sustainBad >= kSustainBadChecks) {
            v.sustainReported = true;
            sustainNoteShared.store(v.note);
            sustainModeShared.store(v.bowMode);
            sustainCountShared.fetch_add(1);
        }
    }

    // C4 に合わせた板での、モード T の周波数 (曲面 s、変形量 k)
    float targetFreq(const AxisCache& c, int T, float k) const
    {
        int i; double t;
        tab->stepOf(k, i, t);
        const auto& f = c.f;
        const int nm = c.nm;
        return float((1 - t) * f[size_t(i) * nm + T] + t * f[size_t(i + 1) * nm + T]);
    }

    // C4 に合わせた板での、いちばん低いモードの周波数 (変形量 k)。v を渡すと空気の影響を入れる
    float lowestFreq(const AxisCache& c, float k, const Voice* v = nullptr) const
    {
        int i; double t;
        tab->stepOf(k, i, t);
        if (v && kettleOn(*v)) return coupledFreq(*v, -1, k);
        float lo = 1e30f;
        const int nm = c.nm;
        for (int m = 0; m < nm; ++m)
            lo = std::min(lo, float((1 - t) * c.f[size_t(i) * nm + m] + t * c.f[size_t(i + 1) * nm + m]) * (v ? airFactor(*v, m, k) : 1.f));
        return lo;
    }

    bool drumVoice(const Voice& v) const
    {
        return v.surface == kDrumSurface || (v.surface == kCustomSurface && slots[size_t(v.slot)].drum);
    }
    // 胴の中の空気を入れるか (Drumhead のボイスで、Kettle > 0、その形の値がある)
    bool kettleOn(const Voice& v) const
    {
        if (params.kettle <= 0.f) return false;
        return drumVoice(v) && !axisOf(v).kettleP.empty();
    }
    // C4 に合わせた板 (変形量 k、空気の質量込み) で、胴の空気で結ばれたモード m の周波数 (Hz)。m < 0 ならいちばん低いもの
    float coupledFreq(const Voice& v, int m, float k) const
    {
        const auto& c = axisOf(v);
        int i; double t;
        tab->stepOf(k, i, t);
        double d[kMaxModes], p[kMaxModes];
        const int nm = v.mv.nm;  // このボイスが鳴らすモード数
        const double K = params.kettle;
        for (int j = 0; j < nm; ++j) {
            const size_t a = size_t(i) * c.nm + size_t(j), b = a + size_t(c.nm);
            const double f = ((1 - t) * c.f[a] + t * c.f[b]) * 6.283185307179586;
            const double af = airFactor(v, j, k);  // 空気の質量 (重さが 1/af² 倍): 周波数は af 倍、結合も af 倍 (質量で割った座標)
            d[j] = f * f * af * af;
            p[j] = std::sqrt(K) * ((1 - t) * c.kettleP[a] + t * c.kettleP[b]) * af;
        }
        double w2;
        if (m >= 0) {
            w2 = air::coupledOmega2(d, p, nm, m);
        } else {
            w2 = 1e300;
            // 結ばれた後の値は必ず d[j] 以上なので、今の最小より高いモードは解かない (二分法は重い)
            for (int j = 0; j < nm; ++j)
                if (d[j] < w2) w2 = std::min(w2, air::coupledOmega2(d, p, nm, j));
        }
        return float(std::sqrt(w2) / 6.283185307179586);
    }

    // 空気の影響を入れるか (Drumhead のボイスで、Air > 0、その形の値がある)
    // 放射の減衰にかける倍率。バッフルの近似のままでは、いちばん低いモード (マレットの音程の基準) が
    // Shape 0.5 以上で 0.1 秒以内に消えた。0.1 なら全条件でこのモードが鍵盤の音程として残る (edgecheck air)
    static constexpr float kAirDamp = 0.1f;
    bool airOn(const Voice& v) const
    {
        if (params.air <= 0.f) return false;
        const bool drum = v.surface == kDrumSurface || (v.surface == kCustomSurface && slots[size_t(v.slot)].drum);
        return drum && !axisOf(v).airMu.empty();
    }
    // 空気の質量で下がる周波数の倍率 1/√(1 + Air·μ) (変形量 k)
    float airFactor(const Voice& v, int m, float k) const
    {
        if (!airOn(v)) return 1.f;
        const auto& c = axisOf(v);
        int i; double t;
        tab->stepOf(k, i, t);
        const int nm = c.nm;
        const float mu = float((1 - t) * c.airMu[size_t(i) * nm + m] + t * c.airMu[size_t(i + 1) * nm + m]);
        return 1.f / std::sqrt(1.f + params.air * mu);
    }

    BowPoint bowPoint(const Voice& v, float k) const
    {
        const float x = std::clamp(k, 0.f, 1.f) * 4.f;
        const int i = std::min(int(x), 3);
        const float t = x - i;
        const int mi = v.bowModeIndex();
        const auto* row = v.surface == kCustomSurface ? slots[size_t(v.slot)].bow[mi] : edges[size_t(v.edge)].bowMap[mi][v.axis];
        const auto& a = row[i];
        const auto& b = row[i + 1];
        // 対数で補間 (格子が等比なので)
        return {std::exp((1 - t) * std::log(a.fb) + t * std::log(b.fb)), std::exp((1 - t) * std::log(a.vb) + t * std::log(b.vb))};
    }

    void updateShape(Voice& v)
    {
        const auto& c = axisOf(v);
        int i; double tt;
        tab->stepOf(v.k, i, tt);
        const float t = float(tt), u = 1.f - t;
        const int nm = v.mv.nm;  // このボイスが鳴らすモード数 (表の並びは c.nm ごと)
        const size_t o0 = size_t(i) * c.nm, o1 = o0 + c.nm;
        const bool mallet = v.exciter == int(Exciter::Mallet);
        // 標準の輪郭のドラムヘッドの Mid は専用の収音点 (Auto のとき)
        const bool midPick = !mallet && v.bowMode == 1 && !c.pqMid.empty();
        const auto& cp = mallet ? c.pp : midPick ? c.pqMid : c.pq;
        const auto& cr = mallet ? c.ppR : midPick ? c.pqRMid : c.pqR;
        const auto& cb = c.pb[v.bowMode];
        const auto& cbRef = c.pbRef[v.bowMode];
        // 弓・フィードバックでは、右の極性を鳴らすモードで左に合わせる (足しても打ち消さない)
        float pol = 1.f;
        if (!mallet) {
            const size_t T = size_t(v.target);
            const float l = u * cp[o0 + T] + t * cp[o1 + T], r = u * cr[o0 + T] + t * cr[o1 + T];
            pol = l * r < 0 ? -1.f : 1.f;
        }
        const auto& mat = kMaterials[std::clamp(params.material, 0, kNumMaterials - 1)];
        float w[kMaxModes], sig[kMaxModes], pb[kMaxModes], pp[kMaxModes], ps[kMaxModes], pr[kMaxModes];
        const float fmax = float(0.3 * sr);  // これより高いモードは鳴らさない (半陰的オイラーの安定条件 ωdt<2 に余裕を持たせる)
        // 空気の影響 (ドラムヘッド): 空気の質量で周波数が 1/√(1 + Air·μ) 倍、放射で減衰が Air·s/(1 + Air·μ) 増える。
        // s は C4 に合わせた板の値なので、音程の倍率 (ratio・bend) をかける (時間を縮めたのと同じ)
        const bool air = airOn(v);
        const bool kettle = kettleOn(v);
        const float A = params.air;
        float airTargetF = 1.f;
        float pk[kMaxModes];
        const float kScale = kettle ? std::sqrt(params.kettle) * float(v.ratio) : 0.f;  // 結合は ω と同じく音程の倍率に比例
        for (int m = 0; m < nm; ++m) {
            float f = (u * c.f[o0 + m] + t * c.f[o1 + m]) * float(v.ratio);
            if (v.bendMul != 1.f) f *= v.bendMul;
            if (kettle) pk[m] = kScale * (u * c.kettleP[o0 + m] + t * c.kettleP[o1 + m]);
            float airSig = 0.f;
            if (air) {
                const float mu = u * c.airMu[o0 + m] + t * c.airMu[o1 + m];
                const float s1 = u * c.airS[o0 + m] + t * c.airS[o1 + m];
                const float g = 1.f + A * mu;
                f /= std::sqrt(g);
                if (kettle) pk[m] = kScale * (u * c.kettleP[o0 + m] + t * c.kettleP[o1 + m]) / std::sqrt(g);
                airSig = A * s1 / g * float(v.ratio) * v.bendMul * kAirDamp;
                if (m == v.target) airTargetF = 1.f / std::sqrt(g);
                if (!mallet && m == v.target) airSig = 0.f;  // 弓・フィードバックで鳴らすモードには足さない (持続しにくくなるため)
            }
            if (f < fmax) {
                w[m] = 6.2831853f * f;
                float sm = mat.a + mat.b * f * f;
                if (mat.c != 0.f) sm += mat.c * f;
                // 弓・フィードバックで鳴らすモードは、減衰をアルミ以下に抑える (地図はアルミで作ったので、
                // 減衰の大きい材質 (Wood) では弓が負けて持続しない。ほかのモードは材質どおり)
                // さらに弓では C7 (kBowSigmaKnee) より上で、減衰を C7 の値で頭打ちにする (f² のままだと減衰が大きすぎて、
                // Mid は約 3.3kHz・High は約 8kHz より上で弓が負け、低いモードが鳴る。rangecheck)。C7 以下は以前と同じ。
                // フィードバックには使わない (振幅 ≈ 力/σ で力は音程に比例するので、頭打ちにすると高音で大きくなりすぎて割れる)
                if (!mallet && m == v.target) {
                    const bool bow = v.exciter == int(Exciter::Bow);
                    const float alu = bow && f > kBowSigmaKnee ? (kMaterials[0].a + kMaterials[0].b * kBowSigmaKnee * kBowSigmaKnee)
                                                        : kMaterials[0].a + kMaterials[0].b * f * f;
                    sm = std::min(sm, alu);
                }
                sig[m] = sm / params.decay;
                if (airSig > 0.f) sig[m] += airSig;
                if (v.muteMix > 0.f && params.releaseMute > 0.f) sig[m] += v.muteMix * 6.9078f / releaseT60(params.releaseMute);  // 離鍵後に止める
                pb[m] = u * cb[o0 + m] + t * cb[o1 + m];
                pp[m] = u * cp[o0 + m] + t * cp[o1 + m];
                ps[m] = u * c.ps[o0 + m] + t * c.ps[o1 + m];
                pr[m] = pol * (u * cr[o0 + m] + t * cr[o1 + m]);
            } else {
                // 消す: σdt=1 で (1-σdt)/(1+σdt)=0、ω=0 で状態は次のサンプルで 0 になる
                w[m] = 0; sig[m] = float(sr); pb[m] = pp[m] = ps[m] = pr[m] = 0;
                if (kettle) pk[m] = 0;
            }
        }
        warpOmegas(w, sig, nm);
        v.mv.setShape(w, sig, pb, pp, ps, pr, kettle ? pk : nullptr);
        // 胴の鳴り: 結合のベクトル (Kettle = 1 の値) を押しのける体積の重みに使う。高さは鍵盤の音程 × 比 × Shell tune
        const bool shell = params.shell > 0.f && drumVoice(v) && !c.kettleP.empty();
        if (shell) {
            for (int m = 0; m < nm; ++m) v.shellQ[m] = w[m] > 0 ? u * c.kettleP[o0 + m] + t * c.kettleP[o1 + m] : 0.f;
            const double key = kC4 * std::pow(2.0, (v.note - 60) / 12.0) * std::pow(2.0, double(params.shellTune) / 12.0) * v.pitchMul;
            for (int j = 0; j < 3; ++j) v.shellBp.set(j, key * kShellRatio[j], kShellQ[j], sr);
        } else if (v.shellOn) {
            v.shellBp = {};
        }
        v.shellOn = shell;
        if (v.snareAmt > 0.f) {
            const float* phi[kSnarePts];
            float sv[kSnarePts][kMaxModes];
            float c2 = 0;
            for (int j = 0; j < kSnarePts; ++j) {
                const auto& a = c.snare[j];
                for (int m = 0; m < nm; ++m) sv[j][m] = w[m] > 0 ? u * a[o0 + m] + t * a[o1 + m] : 0.f;
                phi[j] = sv[j];
            }
            for (int m = 0; m < std::min(nm, ModalVoice<float>::kSnareModes); ++m) c2 += sv[kSnarePts / 2][m] * sv[kSnarePts / 2][m];
            const float r = float(v.ratio);
            const float mass = v.snareAmt * kSnMass / std::max(c2, 1e-6f);
            const float ww = 6.2831853f * kSnWireHz * r, wc = 6.2831853f * kSnContactHz * r;
            v.mv.setSnare(kSnarePts, phi, mass, mass * ww * ww, 2.f * kSnZeta * mass * ww, mass * wc * wc, kSnPreload / (r * r));
        } else if (v.mv.snN > 0) {
            v.mv.clearSnare();
        }
        if (v.exciter == int(Exciter::Feedback)) {
            // フィードバックの強さの補正: 鳴らすモードの振幅が既定の位置と同じになるように (振幅 ∝ ψ·力/σ)。
            // 節の上で大きくなりすぎないよう kPosCompMax 倍まで
            const size_t T = size_t(v.target);
            const float ref = std::abs(u * cbRef[o0 + T] + t * cbRef[o1 + T]), now = std::abs(u * cb[o0 + T] + t * cb[o1 + T]);
            v.posComp = now >= ref ? (now > 0 ? std::max(kPosCompMin, ref / now) : 1.f) : std::min(kPosCompMax, ref / std::max(now, 1e-12f));
        }
        if (v.exciter == int(Exciter::Feedback)) {
            // 胴の空気があれば、結ばれた後の鳴らすモードの周波数 (曲げの倍率は近似で全体にかける)
            // (変形量が 0.001 以上変わったときだけ求め直す。二分法を毎回解くとボイスあたり約 1% 重い)
            // Kettle・Air を動かしたときも求め直す (鳴らすモードが動き、Q30 のフィルターから外れるため)
            if (kettle && (std::abs(v.k - v.fbKettleK) > 1e-3f || params.kettle != v.fbKettleKet || params.air != v.fbKettleAir)) {
                v.fbKettleK = v.k;
                v.fbKettleKet = params.kettle;
                v.fbKettleAir = params.air;
                v.fbKettleF = coupledFreq(v, v.target, v.k);
            }
            const double fc = kettle ? v.fbKettleF * v.ratio * v.bendMul
                                     : (u * c.f[o0 + v.target] + t * c.f[o1 + v.target]) * v.ratio * airTargetF;
            v.bp.set(fc, 30.0, sr);
        }
    }
};

}  // namespace bz16
