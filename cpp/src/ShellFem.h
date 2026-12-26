// 浅いシェル (Marguerre) の固有値解析。python/shell.py の C++ 版 (ステップ5-1)。
//
// 板面の高さ z0(x,y) は bbox 上の双3次ベジェ曲面 (制御点 4x4)。全周自由端。
//   未知量: 面内変位 u=(u1,u2) [P2 ベクトル要素]、面外変位 w [Morley 要素]
//   膜ひずみ ε = sym∇u + sym(∇z0 ⊗ ∇w)、曲げ κ = ∇∇w、平面応力
//   K = Kuu + Kbend + k·Kuw + k²·Kww (k は高さの倍率。∇z0 が k に比例するので k の2次式になる)
// メッシュ・計算点は python/export_mesh.py が書き出したもの (data/mesh/mesh.bin)。
// 固有値は Spectra の一般化固有値ソルバー (shift-invert)、分解は Eigen の SimplicialLDLT。
// Eigen は MPL2 の部分だけを使う (EIGEN_MPL2_ONLY を CMake で定義)。
#pragma once

#include "ShellMesh.h"

#include <Eigen/Dense>
#include <Eigen/Sparse>
#include <Eigen/SparseCholesky>
#include <Spectra/MatOp/SparseSymMatProd.h>
#include <Spectra/SymGEigsShiftSolver.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <exception>
#include <fstream>
#include <functional>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

namespace bz16 {

class ShellFem {
public:
    static constexpr double kE = 70e9, kNu = 0.33, kRho = 2700.0, kH = 0.004;  // アルミ板 (plate.py と同じ)
    static constexpr double kShift = -(2 * 3.14159265358979323846 * 100.0) * (2 * 3.14159265358979323846 * 100.0);
    using SpMat = Eigen::SparseMatrix<double>;

    struct Modes {
        std::vector<double> freqs;   // [M] Hz (物理値、剛体モードを除く)
        std::vector<double> values;  // [ng][M] 計算点での w (質量正規化)
        int iterations = 0, operations = 0;      // 再起動の回数、(K-σM)^-1 の適用回数
        double factorSec = 0, totalSec = 0, nnzL = 0;  // 計測用
        double lap[8] {};  // 計測用: まとめて解く方式の内訳 (解く、直交化、K Q、小さい固有値問題、ベクトル、仕上げ)
    };

    // clamped = true なら縁を固定する (縁の上でたわみ・傾き・面内の変位を 0。剛体モードはなくなる)
    void init(const ShellMesh& m, bool clamped = false)
    {
        mesh = &m;
        buildEdges();
        nScalar = mesh->nv + nEdges;
        nU = 2 * nScalar;
        nW = nScalar;
        nDof = nU + nW;
        elems.resize(size_t(mesh->nt));
        for (int e = 0; e < mesh->nt; ++e) setupElement(e);
        assembleConstant();
        isClamped = clamped;
        nRigid = clamped ? 0 : 6;
        if (clamped) clampBoundary();
        locateProbes();
    }

    bool clamped() const { return isClamped; }

    int dofs() const { return nDof; }

    // 立ったら、解いている途中でも Stopped を投げてやめる (プラグインを閉じるとき。DAW を待たせないため)。
    // buildAxis の cancel は段と段の間だけを見るが、こちらは 1 段の中 (数秒かかる) でも見る。null なら見ない
    struct Stopped : std::runtime_error { Stopped() : std::runtime_error("stopped") {} };
    const std::atomic<bool>* stop = nullptr;

    // 固有値計算の設定 (ncvExtra=0 なら Lanczos の部分空間は 2·nev+1、ARPACK の既定と同じ)
    int ncvExtra = 0;
    double tol = 1e-10;
    // まとめて解く方式の Krylov の深さ (0 なら Spectra を使う)。平板のモードから出発し、depth 2 で
    // 周波数の誤差は 1e-5 以下 (4形状の k=0.5, 1 で確認、2026-12-09)
    int blockDepth = 1;  // 2 なら周波数の誤差 1e-5 以下、1 なら 2e-4 以下 (1段 約1.85 → 1.2 秒)
    int blockExtra = 8;  // 出発ブロックに足す乱数の列

    // まとめて解く方式の出発ブロック (平板の固有ベクトル + 乱数列)。初回だけ Spectra で平板を解く (約2.5秒)
    const Eigen::MatrixXd& flatStart(int nModes) const
    {
        std::lock_guard<std::mutex> lock(startMutex);
        if (startBlock.cols() == 0 || startModes != nModes) {
            const std::array<double, 16> zero {};
            Eigen::MatrixXd v;
            flatRes = solve(shapeMatrices(zero), 0.0, nModes, &v);
            startBlock.resize(v.rows(), v.cols() + blockExtra);
            startBlock.leftCols(v.cols()) = v;
            uint32_t seed = 12345;  // 再現できるよう固定の擬似乱数
            for (Eigen::Index j = v.cols(); j < startBlock.cols(); ++j)
                for (Eigen::Index i = 0; i < startBlock.rows(); ++i) {
                    seed = seed * 1664525u + 1013904223u;
                    startBlock(i, j) = double(seed >> 8) / double(1u << 24) - 0.5;
                }
            startModes = nModes;
            startQ = startBlock;
            mOrthonormalize(Eigen::MatrixXd(nDof, 0), startQ, int(std::max(1u, std::thread::hardware_concurrency() / 2)));
        }
        return startBlock;
    }

    // 平板のモード (出発ブロックと同じ計算の結果。輪郭を変えたときの段 0 に使う)
    const Modes& flatModes(int nModes) const
    {
        flatStart(nModes);
        return flatRes;
    }

    // 高低差が rise になるよう制御点の高さを縮尺する (curved.height と同じ)
    std::array<double, 16> normalizeHeights(const std::array<double, 16>& Hc) const
    {
        double lo = 1e30, hi = -1e30;
        for (int i = 0; i < mesh->nn; ++i) {
            const double z = height(Hc, mesh->norm[2 * i], mesh->norm[2 * i + 1]);
            lo = std::min(lo, z); hi = std::max(hi, z);
        }
        auto out = Hc;
        const double span = hi - lo;
        if (span > 0)
            for (auto& h : out) h *= mesh->rise / span;
        return out;
    }

    // 形 Hc (縮尺済み) に対する、k に依らない部分 (Kuw, Kww) をまとめたもの
    struct ShapeMatrices { SpMat K1, K2; };

    ShapeMatrices shapeMatrices(const std::array<double, 16>& Hc) const
    {
        std::vector<Eigen::Triplet<double>> t1, t2;
        t1.reserve(size_t(mesh->nt) * 12 * 6 * 2);
        t2.reserve(size_t(mesh->nt) * 36);
        for (const auto& el : elems) {
            double k1[12][6] {}, k2[6][6] {};
            for (int q = 0; q < 6; ++q) {
                double g[2];
                heightGrad(Hc, el.qx[q][0], el.qx[q][1], g);
                const double wq = el.qw[q] * kH;
                // eps_w(φ_i) = sym(g ⊗ ∇φ_i)
                double ew[6][3];  // (xx, yy, xy) 成分
                for (int i = 0; i < 6; ++i) {
                    const double* d = el.mdphi[q][i];
                    ew[i][0] = g[0] * d[0];
                    ew[i][1] = g[1] * d[1];
                    ew[i][2] = 0.5 * (g[0] * d[1] + g[1] * d[0]);
                }
                for (int i = 0; i < 6; ++i)
                    for (int j = 0; j < 6; ++j) k2[i][j] += wq * cdot(ew[i], ew[j]);
                for (int a = 0; a < 6; ++a)
                    for (int c = 0; c < 2; ++c) {
                        double su[3];
                        symGradVec(el.pdN[q][a], c, su);
                        for (int i = 0; i < 6; ++i) k1[2 * a + c][i] += wq * cdot(ew[i], su);
                    }
            }
            for (int i = 0; i < 6; ++i)
                for (int j = 0; j < 6; ++j) t2.emplace_back(nU + el.wd[i], nU + el.wd[j], k2[i][j]);
            for (int r = 0; r < 12; ++r)
                for (int i = 0; i < 6; ++i) {
                    t1.emplace_back(el.ud[r], nU + el.wd[i], k1[r][i]);
                    t1.emplace_back(nU + el.wd[i], el.ud[r], k1[r][i]);
                }
        }
        ShapeMatrices s;
        s.K1.resize(nDof, nDof); s.K1.setFromTriplets(t1.begin(), t1.end());
        s.K2.resize(nDof, nDof); s.K2.setFromTriplets(t2.begin(), t2.end());
        return s;
    }

    // 張力 (等方、単位 N/m あたり) の剛性 Kt: T ∫ ∇w·∇v。たわみ w の自由度だけ。K0 + T·Kt で張った板になる。
    // Morley 要素は 2 階の問題 (膜) では収束しないので、p1 = true なら頂点の値の 1 次補間の勾配を使う
    // (修正 Morley、Wang–Xu–Hu 2006。曲げが小さくなっても収束する)。p1 = false は Morley の勾配そのまま (比較用)。
    SpMat tensionMatrix(bool p1 = true) const
    {
        std::vector<Eigen::Triplet<double>> t;
        t.reserve(size_t(mesh->nt) * 36);
        for (const auto& el : elems) {
            if (p1) {
                double g[3][2];
                const double* a = &mesh->p[size_t(el.wd[0]) * 2];
                const double* b = &mesh->p[size_t(el.wd[1]) * 2];
                const double* c = &mesh->p[size_t(el.wd[2]) * 2];
                const double det = (b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1]);
                g[0][0] = (b[1] - c[1]) / det; g[0][1] = (c[0] - b[0]) / det;
                g[1][0] = (c[1] - a[1]) / det; g[1][1] = (a[0] - c[0]) / det;
                g[2][0] = (a[1] - b[1]) / det; g[2][1] = (b[0] - a[0]) / det;
                for (int i = 0; i < 3; ++i)
                    for (int j = 0; j < 3; ++j)
                        t.emplace_back(nU + el.wd[i], nU + el.wd[j], el.area * (g[i][0] * g[j][0] + g[i][1] * g[j][1]));
            } else {
                for (int i = 0; i < 6; ++i)
                    for (int j = 0; j < 6; ++j) {
                        double s = 0;
                        for (int q = 0; q < 6; ++q)
                            s += el.qw[q] * (el.mdphi[q][i][0] * el.mdphi[q][j][0] + el.mdphi[q][i][1] * el.mdphi[q][j][1]);
                        t.emplace_back(nU + el.wd[i], nU + el.wd[j], s);
                    }
            }
        }
        SpMat Kt(nDof, nDof);
        Kt.setFromTriplets(t.begin(), t.end());
        return Kt;
    }

    // 張力 T (N/m) をかけた平板 (縁の固定が前提) の固有モード。平らな板ではたわみと面内の動きは分かれていて、
    // 面内のモード (4 mm のアルミ、0.06 m² で約 12 kHz) は張力で上がらないので、張力が強いと膜のモードの間に
    // 入り込む。音には出ない (たわみが 0) ので、面内の自由度をペナルティで止めて求める範囲から外す。
    Modes solveTension(const SpMat& Kt, double T, int nModes, Eigen::MatrixXd* vecsOut = nullptr) const
    {
        return solveK(tensionK(Kt, T), nModes, vecsOut);
    }

    SpMat tensionK(const SpMat& Kt, double T) const
    {
        std::vector<Eigen::Triplet<double>> tp;
        tp.reserve(size_t(nU));
        for (int d = 0; d < nU; ++d) tp.emplace_back(d, d, 1e9 * K0.coeff(d, d));
        SpMat P(nDof, nDof);
        P.setFromTriplets(tp.begin(), tp.end());
        return K0 + T * Kt + P;
    }

    // 高さの倍率 k での固有モード。nModes は剛体モード6個を除いた数。vecsOut には全自由度の固有ベクトル (剛体を含む昇順)
    Modes solve(const ShapeMatrices& sm, double k, int nModes, Eigen::MatrixXd* vecsOut = nullptr) const
    {
        SpMat K = K0 + k * sm.K1 + (k * k) * sm.K2;
        return solveK(K, nModes, vecsOut);
    }

    // 同じことを、まとめて解く方式で (X0: 出発ブロック、depth: Krylov の深さ)
    Modes solveBlock(const ShapeMatrices& sm, double k, int nModes, const Eigen::MatrixXd& X0, int depth, int threads,
                     Eigen::MatrixXd* vecsOut = nullptr) const
    {
        SpMat K = K0 + k * sm.K1 + (k * k) * sm.K2;
        return solveBlockK(K, nModes, X0, depth, threads, vecsOut);
    }

    // 1つの形の表 (ShapeTable の1軸と同じ並び: freqs[S][M], sigma[S][M], values[S][G][M]、float32)。
    // 段 0 (平板) は既存の表の値を使う (モード番号と符号をほかの軸とそろえるため)。
    // flatF: [M+extra 以上]、flatV: [G][M] (M = nModes)。段1以降は nModes+nExtra 個を解き、MAC と周波数で追跡する。
    // 試し鳴らし用: steps に段の番号を渡すと、その段だけを解き、間の段は両隣の解いた段から線形に補間する
    // (追跡も解いた段どうしで行う)。keep を渡すと、解いた結果をそこに残し、次の呼び出しでは解き直さない。
    // cancel が立ったら途中でやめて空を返す。
    std::vector<float> buildAxis(const std::array<double, 16>& HcRaw, const float* flatF, const float* flatV, int nModes,
                                 int nExtra, int nSteps, int threads, std::atomic<int>* progress = nullptr,
                                 std::vector<double>* minMac = nullptr, const std::vector<int>& steps = {},
                                 std::vector<Modes>* keep = nullptr, const std::atomic<bool>* cancel = nullptr) const
    {
        const auto Hc = normalizeHeights(HcRaw);
        const auto sm = shapeMatrices(Hc);
        return buildAxisK([&](double k) -> SpMat { return K0 + k * sm.K1 + (k * k) * sm.K2; }, flatF, flatV, nModes, nExtra,
                          nSteps, threads, progress, minMac, steps, keep, cancel);
    }

    // 張力の軸 (ドラムヘッド): 段 s の張力は tension(k)、k = s / (nSteps - 1)。並びは buildAxis と同じ
    std::vector<float> buildTensionAxis(const std::function<double(double)>& tension, const float* flatF, const float* flatV,
                                        int nModes, int nExtra, int nSteps, int threads, std::vector<double>* minMac = nullptr,
                                        std::atomic<int>* progress = nullptr, const std::vector<int>& steps = {},
                                        std::vector<Modes>* keep = nullptr, const std::atomic<bool>* cancel = nullptr) const
    {
        const SpMat Kt = tensionMatrix(true);
        return buildAxisK([&](double k) -> SpMat { return tensionK(Kt, tension(k)); }, flatF, flatV, nModes, nExtra, nSteps,
                          threads, progress, minMac, steps, keep, cancel, true, true);
    }

    // ---- ドラムヘッド (標準の表 drumtables と、描いた輪郭の計算 CustomBuilder で共通) ----
    // 張力の段: β = T R² / D (R は同じ面積 0.06 m² の円の半径)。11 段、2 番目と 40 番目のモードの比の変化がほぼ均等
    static constexpr int kDrumSteps = 11;
    // モード数 (2026-12-24、板は 40)。硬いマレットの低音で高域が出るように。予備は追跡の入れ替わりの分
    static constexpr int kDrumModes = 80, kDrumExtra = 24;
    static constexpr double kDrumBetas[kDrumSteps] = {0, 2, 4.5, 8, 13, 21, 35, 60, 120, 400, 10000};
    static double drumBeta(double k, int nSteps = kDrumSteps)
    {
        return kDrumBetas[size_t(std::clamp(int(std::lround(k * (nSteps - 1))), 0, kDrumSteps - 1))];
    }
    static double drumTension(double k, int nSteps = kDrumSteps)
    {
        const double D = kE * std::pow(kH, 3) / (12 * (1 - kNu * kNu));
        const double R = std::sqrt(0.06 / 3.141592653589793);
        return drumBeta(k, nSteps) * D / (R * R);
    }
    // ドラムヘッドの軸の段 0 (張力 0 の固定した平板)。ほかの段と同じく面内の動きを止めて解く
    // (flatModes では 41 番目より上に、たわみのない面内のモードが混ざり、次の段の別のモードに対応づけられた)
    Modes drumFlat(int nModes) const { return solveTension(tensionMatrix(true), 0.0, nModes); }
    // 張力の軸 (buildTensionAxis の結果) の周波数を、段ごとに最低モードが lowest になるようにそろえ、減衰の列も合わせる
    // (張力では音程を変えず音色だけを変える)。lowest は平板 (段 0) の最低モード
    static void normalizeDrumAxis(std::vector<float>& blob, int M, int S, double lowest)
    {
        for (int s = 0; s < S; ++s) {
            float* f = &blob[size_t(s) * M];
            float lo = 1e30f;
            for (int m = 0; m < M; ++m) lo = std::min(lo, f[m]);
            if (!(lo > 0)) continue;
            const double sc = lowest / lo;
            for (int m = 0; m < M; ++m) {
                f[m] = float(f[m] * sc);
                blob[size_t(S) * M + size_t(s) * M + m] = float(1.2 + 1.75e-6 * double(f[m]) * f[m]);
            }
        }
    }

    // buildAxis の本体。stiffness(k) が段の剛性行列
    std::vector<float> buildAxisK(const std::function<SpMat(double)>& stiffness, const float* flatF, const float* flatV,
                                  int nModes, int nExtra, int nSteps, int threads, std::atomic<int>* progress = nullptr,
                                  std::vector<double>* minMac = nullptr, const std::vector<int>& steps = {},
                                  std::vector<Modes>* keep = nullptr, const std::atomic<bool>* cancel = nullptr,
                                  bool alignPairs = false, bool exact = false) const
    {
        // exact: まとめて解く方式を使わず Spectra で解く (張力の軸。平板のモードから出発する方式では、張力が強い段で
        // 膜のモードを表せず、無効な固有値になった)
        const int depth = exact ? 0 : blockDepth;
        const int M = nModes, ME = nModes + nExtra, G = mesh->ng;
        const Eigen::MatrixXd* X0 = depth > 0 ? &flatStart(ME) : nullptr;
        std::vector<Modes> local;
        if (!keep) keep = &local;
        if (int(keep->size()) != nSteps) keep->assign(size_t(nSteps), Modes {});
        auto& res = *keep;
        std::vector<char> use(size_t(nSteps), steps.empty() ? 1 : 0);
        use[0] = 1;
        for (int s : steps) use[size_t(s)] = 1;
        std::vector<int> todo;
        for (int s = 1; s < nSteps; ++s)
            if (use[size_t(s)] && res[size_t(s)].freqs.empty()) todo.push_back(s);
        // 段の数がスレッドより少ないときは、1つの段を複数のスレッドで解く (疎行列の積と前進・後退代入)
        const int nt = std::max(1, threads);
        const int perStep = todo.empty() ? 1 : std::max(1, nt / int(todo.size()));
        std::atomic<int> next {0};
        // 例外 (分解の失敗・収束しないなど) はスレッドの中で捕まえ、join の後に呼び出し側へ投げ直す
        // (std::thread の外へ出ると std::terminate でホストごと止まる)
        std::exception_ptr err;
        std::mutex errMutex;
        std::atomic<bool> failed {false};
        auto worker = [&] {
            try {
                for (int i; (i = next++) < int(todo.size());) {
                    if ((cancel && cancel->load()) || failed.load()) return;
                    const int s = todo[size_t(i)];
                    const double k = double(s) / (nSteps - 1);
                    const SpMat K = stiffness(k);
                    res[size_t(s)] = depth > 0 ? solveBlockK(K, ME, *X0, depth, perStep) : solveK(K, ME);
                    if (progress) ++*progress;
                }
            } catch (...) {
                std::lock_guard<std::mutex> lock(errMutex);
                if (!err) err = std::current_exception();
                failed = true;
            }
        };
        std::vector<std::thread> pool;
        for (int i = 0; i < std::max(1, std::min(nt, int(todo.size()))); ++i) pool.emplace_back(worker);
        for (auto& th : pool) th.join();
        if (err) std::rethrow_exception(err);
        if (cancel && cancel->load()) return {};

        // 追跡 (export_tables.track と同じ: cost = (1 - MAC) + 2 |log(f_prev / f_cur)|、割り当て問題)
        std::vector<double> Ft(size_t(nSteps) * M), Vt(size_t(nSteps) * G * M);
        for (int m = 0; m < M; ++m) Ft[size_t(m)] = flatF[m];
        for (size_t i = 0; i < size_t(G) * M; ++i) Vt[i] = flatV[i];
        if (minMac) minMac->assign(size_t(nSteps), 1.0);
        int prev = 0;
        for (int s = 1; s < nSteps; ++s) {
            if (!use[size_t(s)]) continue;
            const double* pv = &Vt[size_t(prev) * G * M];
            const double* pf = &Ft[size_t(prev) * M];
            const auto& r = res[size_t(s)];
            std::vector<double> mac(size_t(M) * ME), cost(size_t(M) * ME);
            std::vector<double> np(size_t(M), 0), nc(size_t(ME), 0);
            for (int g = 0; g < G; ++g) {
                for (int i = 0; i < M; ++i) np[size_t(i)] += pv[size_t(g) * M + i] * pv[size_t(g) * M + i];
                for (int j = 0; j < ME; ++j) nc[size_t(j)] += r.values[size_t(g) * ME + j] * r.values[size_t(g) * ME + j];
            }
            for (int i = 0; i < M; ++i)
                for (int j = 0; j < ME; ++j) {
                    double d = 0;
                    for (int g = 0; g < G; ++g) d += pv[size_t(g) * M + i] * r.values[size_t(g) * ME + j];
                    const double mc = d * d / (np[size_t(i)] * nc[size_t(j)]);
                    mac[size_t(i) * ME + j] = mc;
                    const double c = (1 - mc) + 2.0 * std::abs(std::log(pf[i] / r.freqs[size_t(j)]));
                    cost[size_t(i) * ME + j] = std::isfinite(c) ? c : 1e9;  // 無効な値で割り当て問題が終わらなくならないよう
                }
            const auto col = hungarian(cost, M, ME);
            double* cf = &Ft[size_t(s) * M];
            double* cv = &Vt[size_t(s) * G * M];
            for (int i = 0; i < M; ++i) {
                const int j = col[size_t(i)];
                cf[i] = r.freqs[size_t(j)];
                double dot = 0;
                for (int g = 0; g < G; ++g) {
                    cv[size_t(g) * M + i] = r.values[size_t(g) * ME + j];
                    dot += pv[size_t(g) * M + i] * cv[size_t(g) * M + i];
                }
                if (dot < 0)  // 符号をそろえる (補間で打ち消し合わないよう、前の段と同じ向きにする)
                    for (int g = 0; g < G; ++g) cv[size_t(g) * M + i] = -cv[size_t(g) * M + i];
                if (minMac) (*minMac)[size_t(s)] = std::min((*minMac)[size_t(s)], mac[size_t(i) * ME + j]);
            }
            // 重なったモードの対 (対称な輪郭で周波数がほぼ同じ 2 つ) は、解くたびに対の中で向きが回る。前の段の
            // 向きに最も近くなるよう 2×2 の直交変換をかける (段の間の補間で打ち消し合わないように)。
            // alignPairs のときだけ (張力の軸。形の軸の表は今までどおり)
            if (alignPairs)
                for (int i = 0; i + 1 < M; ++i) {
                    if (std::abs(cf[i + 1] / cf[i] - 1) > 1e-3) continue;
                    double C[2][2] {};  // C = Qᵀ P (Q: 今の段、P: 前の段)
                    for (int g = 0; g < G; ++g)
                        for (int r = 0; r < 2; ++r)
                            for (int c = 0; c < 2; ++c) C[r][c] += cv[size_t(g) * M + i + r] * pv[size_t(g) * M + i + c];
                    Eigen::Matrix2d Cm;
                    Cm << C[0][0], C[0][1], C[1][0], C[1][1];
                    Eigen::JacobiSVD<Eigen::Matrix2d> svd(Cm, Eigen::ComputeFullU | Eigen::ComputeFullV);
                    const Eigen::Matrix2d Rm = svd.matrixU() * svd.matrixV().transpose();  // Q R ≈ P
                    for (int g = 0; g < G; ++g) {
                        const double q0 = cv[size_t(g) * M + i], q1 = cv[size_t(g) * M + i + 1];
                        cv[size_t(g) * M + i] = q0 * Rm(0, 0) + q1 * Rm(1, 0);
                        cv[size_t(g) * M + i + 1] = q0 * Rm(0, 1) + q1 * Rm(1, 1);
                    }
                    ++i;
                }
            // 間の段 (解いていない段) は線形に補間する
            for (int q = prev + 1; q < s; ++q) {
                const double t = double(q - prev) / double(s - prev);
                for (int m = 0; m < M; ++m)
                    Ft[size_t(q) * M + m] = (1 - t) * pf[m] + t * cf[m];
                double* qv = &Vt[size_t(q) * G * M];
                for (size_t i = 0; i < size_t(G) * M; ++i) qv[i] = (1 - t) * pv[i] + t * cv[i];
            }
            prev = s;
        }
        // 間の段の周波数は、解いた段のうち近い3つを通る2次式で f² を補間する (K = K0 + k K1 + k² K2 なので
        // 固有値は k のなめらかな関数。線形補間では k の小さい側で最大 2 半音ずれた)
        std::vector<int> solved;
        for (int s = 0; s < nSteps; ++s)
            if (use[size_t(s)]) solved.push_back(s);
        if (solved.size() >= 3 && solved.size() < size_t(nSteps)) {
            for (int q = 1; q < nSteps; ++q) {
                if (use[size_t(q)]) continue;
                size_t a = 0;  // 窓 [a, a+3) は q を含み、なるべく q を中央にする
                while (a + 3 < solved.size() && solved[a + 1] < q) ++a;
                const int x0 = solved[a], x1 = solved[a + 1], x2 = solved[a + 2];
                const double L0 = double(q - x1) * (q - x2) / (double(x0 - x1) * (x0 - x2));
                const double L1 = double(q - x0) * (q - x2) / (double(x1 - x0) * (x1 - x2));
                const double L2 = double(q - x0) * (q - x1) / (double(x2 - x0) * (x2 - x1));
                for (int m = 0; m < M; ++m) {
                    const double f0 = Ft[size_t(x0) * M + m], f1 = Ft[size_t(x1) * M + m], f2 = Ft[size_t(x2) * M + m];
                    const double l = L0 * f0 * f0 + L1 * f1 * f1 + L2 * f2 * f2;
                    if (l > 0) Ft[size_t(q) * M + m] = std::sqrt(l);
                }
            }
        }
        for (int q = prev + 1; q < nSteps; ++q) {  // 最後に解いた段より先は、その段のまま
            std::copy(Ft.begin() + std::ptrdiff_t(size_t(prev) * M), Ft.begin() + std::ptrdiff_t(size_t(prev + 1) * M),
                      Ft.begin() + std::ptrdiff_t(size_t(q) * M));
            std::copy(Vt.begin() + std::ptrdiff_t(size_t(prev) * G * M), Vt.begin() + std::ptrdiff_t(size_t(prev + 1) * G * M),
                      Vt.begin() + std::ptrdiff_t(size_t(q) * G * M));
        }
        std::vector<float> blob(size_t(nSteps) * M * 2 + size_t(nSteps) * G * M);
        for (size_t i = 0; i < size_t(nSteps) * M; ++i) {
            blob[i] = float(Ft[i]);
            blob[size_t(nSteps) * M + i] = float(1.2 + 1.75e-6 * Ft[i] * Ft[i]);  // synth.decay_rate (仮の値)
        }
        for (size_t i = 0; i < Vt.size(); ++i) blob[size_t(nSteps) * M * 2 + i] = float(Vt[i]);
        return blob;
    }

private:
    static void checkStop(const std::atomic<bool>* s) { if (s && s->load(std::memory_order_relaxed)) throw Stopped(); }

    struct Elem {
        int wd[6];             // Morley の全体自由度 (頂点3、辺3)
        int ud[12];            // P2 ベクトルの全体自由度 [節点a][成分c] = 2a+c
        double area;
        double hess[6][3];     // Morley 基底の2階微分 (xx, yy, xy)。要素内で一定
        double qx[6][2], qw[6];
        double mphi[6][6], mdphi[6][6][2];  // [q][i] Morley 基底の値・勾配
        double pN[6][6], pdN[6][6][2];      // [q][a] P2 基底の値・勾配
        double A[6][6];        // Morley 基底の係数 φ_j = Σ_c A[c][j] m_c(ξ)、ξ = (x - c) / sc
        double cx, cy, sc;
    };

    static void mono(double x, double y, double* m) { m[0] = 1; m[1] = x; m[2] = y; m[3] = x * x; m[4] = x * y; m[5] = y * y; }
    static void monoD(double x, double y, double* dx, double* dy)
    {
        dx[0] = 0; dx[1] = 1; dx[2] = 0; dx[3] = 2 * x; dx[4] = y; dx[5] = 0;
        dy[0] = 0; dy[1] = 0; dy[2] = 1; dy[3] = 0; dy[4] = x; dy[5] = 2 * y;
    }

    static void morleyAt(const Elem& el, double x, double y, double* phi, double (*dphi)[2])
    {
        const double X = (x - el.cx) / el.sc, Y = (y - el.cy) / el.sc;
        double m[6], dx[6], dy[6];
        mono(X, Y, m);
        monoD(X, Y, dx, dy);
        for (int j = 0; j < 6; ++j) {
            double v = 0, gx = 0, gy = 0;
            for (int c = 0; c < 6; ++c) { v += el.A[c][j] * m[c]; gx += el.A[c][j] * dx[c]; gy += el.A[c][j] * dy[c]; }
            phi[j] = v;
            if (dphi) { dphi[j][0] = gx / el.sc; dphi[j][1] = gy / el.sc; }
        }
    }

    const ShellMesh* mesh = nullptr;
    int nEdges = 0, nScalar = 0, nU = 0, nW = 0, nDof = 0;
    std::vector<std::array<int, 2>> edges;      // [lo, hi]
    std::vector<std::array<int, 3>> triEdges;   // 局所辺 (0,1), (1,2), (2,0)
    std::vector<Elem> elems;
    SpMat K0, Mm;
    mutable std::mutex startMutex;
    mutable Eigen::MatrixXd startBlock;
    mutable Eigen::MatrixXd startQ;  // startBlock を M 直交化したもの (質量行列は形によらないので1回だけ作る)
    mutable int startModes = 0;
    mutable Modes flatRes;
    bool isClamped = false;
    int nRigid = 6, nFixed = 0;
    std::vector<int> probeTri;
    std::vector<std::array<double, 6>> probeW;  // 計算点での Morley 基底の値

    // 次数4の6点則 (scikit-fem の RefTri, intorder=4 と同じ)
    static constexpr double kQx[6] = {0.445948490915965, 0.09157621350977, 0.10810301816807, 0.816847572980459, 0.445948490915965, 0.091576213509771};
    static constexpr double kQy[6] = {0.10810301816807, 0.816847572980459, 0.445948490915965, 0.091576213509771, 0.445948490915965, 0.09157621350977};
    static constexpr double kQw[6] = {0.111690794839006, 0.054975871827661, 0.111690794839006, 0.054975871827661, 0.111690794839006, 0.054975871827661};

    // 平面応力 C(S):T。成分は (xx, yy, xy)、xy は対称テンソルの非対角1つ分
    static double cdot(const double* s, const double* t)
    {
        const double ddot = s[0] * t[0] + s[1] * t[1] + 2 * s[2] * t[2];
        return kE / (1 + kNu) * (ddot + kNu / (1 - kNu) * (s[0] + s[1]) * (t[0] + t[1]));
    }

    // u = N e_c の sym∇u
    static void symGradVec(const double* dN, int c, double* out)
    {
        if (c == 0) { out[0] = dN[0]; out[1] = 0; out[2] = 0.5 * dN[1]; }
        else        { out[0] = 0; out[1] = dN[1]; out[2] = 0.5 * dN[0]; }
    }

    static void bern(double s, double* b, double* d)
    {
        const double u = 1 - s;
        b[0] = u * u * u; b[1] = 3 * u * u * s; b[2] = 3 * u * s * s; b[3] = s * s * s;
        d[0] = -3 * u * u; d[1] = 3 * u * u - 6 * u * s; d[2] = 6 * u * s - 3 * s * s; d[3] = 3 * s * s;
    }

    double height(const std::array<double, 16>& Hc, double x, double y) const
    {
        const double Lx = mesh->bbox[2] - mesh->bbox[0], Ly = mesh->bbox[3] - mesh->bbox[1];
        double bs[4], ds[4], bt[4], dt[4];
        bern((x - mesh->bbox[0]) / Lx, bs, ds);
        bern((y - mesh->bbox[1]) / Ly, bt, dt);
        double z = 0;
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 4; ++j) z += bs[i] * Hc[size_t(i * 4 + j)] * bt[j];
        return z;
    }

    void heightGrad(const std::array<double, 16>& Hc, double x, double y, double* g) const
    {
        const double Lx = mesh->bbox[2] - mesh->bbox[0], Ly = mesh->bbox[3] - mesh->bbox[1];
        double bs[4], ds[4], bt[4], dt[4];
        bern((x - mesh->bbox[0]) / Lx, bs, ds);
        bern((y - mesh->bbox[1]) / Ly, bt, dt);
        g[0] = g[1] = 0;
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 4; ++j) {
                const double h = Hc[size_t(i * 4 + j)];
                g[0] += ds[i] * h * bt[j];
                g[1] += bs[i] * h * dt[j];
            }
        g[0] /= Lx;
        g[1] /= Ly;
    }

    void buildEdges()
    {
        std::map<std::pair<int, int>, int> id;
        triEdges.resize(size_t(mesh->nt));
        for (int e = 0; e < mesh->nt; ++e)
            for (int k = 0; k < 3; ++k) {
                const int a = mesh->t[size_t(e) * 3 + k], b = mesh->t[size_t(e) * 3 + (k + 1) % 3];
                const auto key = std::make_pair(std::min(a, b), std::max(a, b));
                auto it = id.find(key);
                if (it == id.end()) {
                    it = id.emplace(key, int(edges.size())).first;
                    edges.push_back({key.first, key.second});
                }
                triEdges[size_t(e)][size_t(k)] = it->second;
            }
        nEdges = int(edges.size());
    }

    void setupElement(int e)
    {
        Elem& el = elems[size_t(e)];
        const int* tv = &mesh->t[size_t(e) * 3];
        double P[3][2];
        for (int k = 0; k < 3; ++k) { P[k][0] = mesh->p[size_t(tv[k]) * 2]; P[k][1] = mesh->p[size_t(tv[k]) * 2 + 1]; }
        const double det = (P[1][0] - P[0][0]) * (P[2][1] - P[0][1]) - (P[2][0] - P[0][0]) * (P[1][1] - P[0][1]);
        el.area = 0.5 * std::abs(det);

        // 自由度番号
        for (int k = 0; k < 3; ++k) {
            el.wd[k] = tv[k];
            el.wd[3 + k] = mesh->nv + triEdges[size_t(e)][size_t(k)];
        }
        const int sn[6] = {tv[0], tv[1], tv[2], mesh->nv + triEdges[size_t(e)][0], mesh->nv + triEdges[size_t(e)][1],
                           mesh->nv + triEdges[size_t(e)][2]};
        for (int a = 0; a < 6; ++a) { el.ud[2 * a] = 2 * sn[a]; el.ud[2 * a + 1] = 2 * sn[a] + 1; }

        // Morley: 単項式 [1, ξ, η, ξ², ξη, η²]、ξ=(x-cx)/s。自由度: 頂点の値、辺の中点での (全体で向きを決めた) 法線微分
        const double cx = (P[0][0] + P[1][0] + P[2][0]) / 3, cy = (P[0][1] + P[1][1] + P[2][1]) / 3;
        const double sc = std::sqrt(el.area);
        el.cx = cx; el.cy = cy; el.sc = sc;
        Eigen::Matrix<double, 6, 6> V;
        for (int k = 0; k < 3; ++k) {
            double m[6];
            mono((P[k][0] - cx) / sc, (P[k][1] - cy) / sc, m);
            for (int c = 0; c < 6; ++c) V(k, c) = m[c];
        }
        for (int k = 0; k < 3; ++k) {
            const auto& ed = edges[size_t(triEdges[size_t(e)][size_t(k)])];
            const double* a = &mesh->p[size_t(ed[0]) * 2];
            const double* b = &mesh->p[size_t(ed[1]) * 2];
            double n[2] = {a[1] - b[1], -(a[0] - b[0])};  // rot(p_lo - p_hi)
            const double nl = std::hypot(n[0], n[1]);
            n[0] /= nl; n[1] /= nl;
            const double mx = 0.5 * (a[0] + b[0]), my = 0.5 * (a[1] + b[1]);
            double dx[6], dy[6];
            monoD((mx - cx) / sc, (my - cy) / sc, dx, dy);
            for (int c = 0; c < 6; ++c) V(3 + k, c) = (dx[c] * n[0] + dy[c] * n[1]) / sc;
        }
        const Eigen::Matrix<double, 6, 6> A = V.inverse();  // φ_j = Σ_c A(c, j) m_c
        for (int c = 0; c < 6; ++c)
            for (int j = 0; j < 6; ++j) el.A[c][j] = A(c, j);
        for (int j = 0; j < 6; ++j) {
            el.hess[j][0] = 2 * A(3, j) / (sc * sc);
            el.hess[j][1] = 2 * A(5, j) / (sc * sc);
            el.hess[j][2] = A(4, j) / (sc * sc);
        }

        // P2: 重心座標 λ、頂点 λi(2λi-1)、辺 (k, k+1) 4λkλk+1
        double gl[3][2];
        gl[1][0] = (P[2][1] - P[0][1]) / det; gl[1][1] = -(P[2][0] - P[0][0]) / det;
        gl[2][0] = -(P[1][1] - P[0][1]) / det; gl[2][1] = (P[1][0] - P[0][0]) / det;
        gl[0][0] = -gl[1][0] - gl[2][0]; gl[0][1] = -gl[1][1] - gl[2][1];
        for (int q = 0; q < 6; ++q) {
            const double r = kQx[q], s = kQy[q];
            const double L[3] = {1 - r - s, r, s};
            el.qx[q][0] = P[0][0] + r * (P[1][0] - P[0][0]) + s * (P[2][0] - P[0][0]);
            el.qx[q][1] = P[0][1] + r * (P[1][1] - P[0][1]) + s * (P[2][1] - P[0][1]);
            el.qw[q] = kQw[q] * 2 * el.area;
            morleyAt(el, el.qx[q][0], el.qx[q][1], el.mphi[q], el.mdphi[q]);
            for (int k = 0; k < 3; ++k) {
                el.pN[q][k] = L[k] * (2 * L[k] - 1);
                el.pdN[q][k][0] = (4 * L[k] - 1) * gl[k][0];
                el.pdN[q][k][1] = (4 * L[k] - 1) * gl[k][1];
                const int k2 = (k + 1) % 3;
                el.pN[q][3 + k] = 4 * L[k] * L[k2];
                el.pdN[q][3 + k][0] = 4 * (L[k2] * gl[k][0] + L[k] * gl[k2][0]);
                el.pdN[q][3 + k][1] = 4 * (L[k2] * gl[k][1] + L[k] * gl[k2][1]);
            }
        }
    }

    void assembleConstant()
    {
        std::vector<Eigen::Triplet<double>> tk, tm;
        tk.reserve(size_t(mesh->nt) * (144 + 36));
        tm.reserve(size_t(mesh->nt) * (72 + 36));
        const double D3 = kH * kH * kH / 12.0;
        for (const auto& el : elems) {
            for (int i = 0; i < 6; ++i)
                for (int j = 0; j < 6; ++j) {
                    tk.emplace_back(nU + el.wd[i], nU + el.wd[j], el.area * D3 * cdot(el.hess[i], el.hess[j]));
                    double m = 0;
                    for (int q = 0; q < 6; ++q) m += el.qw[q] * el.mphi[q][i] * el.mphi[q][j];
                    tm.emplace_back(nU + el.wd[i], nU + el.wd[j], kRho * kH * m);
                }
            for (int a = 0; a < 6; ++a)
                for (int b = 0; b < 6; ++b) {
                    double m = 0;
                    for (int q = 0; q < 6; ++q) m += el.qw[q] * el.pN[q][a] * el.pN[q][b];
                    for (int c = 0; c < 2; ++c) {
                        tm.emplace_back(el.ud[2 * a + c], el.ud[2 * b + c], kRho * kH * m);
                        for (int d = 0; d < 2; ++d) {
                            double k = 0;
                            for (int q = 0; q < 6; ++q) {
                                double sa[3], sb[3];
                                symGradVec(el.pdN[q][a], c, sa);
                                symGradVec(el.pdN[q][b], d, sb);
                                k += el.qw[q] * cdot(sa, sb);
                            }
                            tk.emplace_back(el.ud[2 * a + c], el.ud[2 * b + d], kH * k);
                        }
                    }
                }
        }
        K0.resize(nDof, nDof); K0.setFromTriplets(tk.begin(), tk.end());
        Mm.resize(nDof, nDof); Mm.setFromTriplets(tm.begin(), tm.end());
    }

    // 縁の固定: 縁の頂点 (w と u) と縁の辺 (Morley の法線微分と P2 の辺の u) の自由度に、対角の kPenalty 倍の
    // ばねを足す (ペナルティ法)。行列の大きさと並びは自由端と同じままで、固定した自由度の動きは約 1/kPenalty に
    // なる。その分の偽のモードは非常に高い周波数に行くので、求める範囲には出ない。
    void clampBoundary()
    {
        constexpr double kPenalty = 1e9;
        std::vector<int> useCount(size_t(nEdges), 0);
        for (const auto& te : triEdges)
            for (int k = 0; k < 3; ++k) ++useCount[size_t(te[size_t(k)])];
        std::vector<char> fixScalar(size_t(nScalar), 0);  // 頂点 [0, nv)、辺 [nv, nv + nEdges)
        for (int e = 0; e < nEdges; ++e)
            if (useCount[size_t(e)] == 1) {
                fixScalar[size_t(edges[size_t(e)][0])] = 1;
                fixScalar[size_t(edges[size_t(e)][1])] = 1;
                fixScalar[size_t(mesh->nv + e)] = 1;
            }
        std::vector<Eigen::Triplet<double>> tp;
        nFixed = 0;
        for (int i = 0; i < nScalar; ++i) {
            if (!fixScalar[size_t(i)]) continue;
            ++nFixed;
            for (int d : {2 * i, 2 * i + 1, nU + i}) tp.emplace_back(d, d, kPenalty * K0.coeff(d, d));
        }
        SpMat P(nDof, nDof);
        P.setFromTriplets(tp.begin(), tp.end());
        K0 += P;
    }

public:
    int fixedNodes() const { return nFixed; }  // 固定した節点 (頂点と辺の中点) の数 (確認用)

    // ---- 縮約モデル用 (cpp/tools/harmonicopt、2026-12-18) ----
    const SpMat& stiffness0() const { return K0; }
    const SpMat& massMatrix() const { return Mm; }
    int rigidModes() const { return nRigid; }
    static Eigen::MatrixXd mul(const SpMat& S, const Eigen::MatrixXd& X, int threads) { return spmm(S, X, threads); }
    void mOrthonormalizeAgainst(const Eigen::MatrixXd& Q, Eigen::MatrixXd& W, int threads) const { mOrthonormalize(Q, W, threads); }
    // 全自由度のベクトルの列 V の、点 (x, y) でのたわみ w (計算点と同じ Morley の補間)。[点][列]
    Eigen::MatrixXd wAt(const Eigen::MatrixXd& V, const std::vector<std::array<double, 2>>& pts) const
    {
        Eigen::MatrixXd out(Eigen::Index(pts.size()), V.cols());
        for (size_t p = 0; p < pts.size(); ++p) {
            const int e = locate(pts[p][0], pts[p][1]);
            double w6[6];
            morleyAt(elems[size_t(e)], pts[p][0], pts[p][1], w6, nullptr);
            out.row(Eigen::Index(p)).setZero();
            for (int i = 0; i < 6; ++i) out.row(Eigen::Index(p)) += w6[i] * V.row(nU + elems[size_t(e)].wd[i]);
        }
        return out;
    }
    // 同じことを表の計算点 (mesh->probe) で。[ng][列]
    Eigen::MatrixXd gridW(const Eigen::MatrixXd& V) const
    {
        Eigen::MatrixXd out(mesh->ng, V.cols());
        for (int g = 0; g < mesh->ng; ++g) {
            const auto& el = elems[size_t(probeTri[size_t(g)])];
            out.row(g).setZero();
            for (int i = 0; i < 6; ++i) out.row(g) += probeW[size_t(g)][size_t(i)] * V.row(nU + el.wd[i]);
        }
        return out;
    }

private:
    // 点 (x, y) を含む三角形 (外なら最も近いもの)
    int locate(double x, double y) const
    {
        int best = -1;
        double bestMin = -1e30;
        for (int e = 0; e < mesh->nt; ++e) {
            const int* tv = &mesh->t[size_t(e) * 3];
            const double* a = &mesh->p[size_t(tv[0]) * 2];
            const double* b = &mesh->p[size_t(tv[1]) * 2];
            const double* c = &mesh->p[size_t(tv[2]) * 2];
            const double det = (b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1]);
            const double l1 = ((x - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (y - a[1])) / det;
            const double l2 = ((b[0] - a[0]) * (y - a[1]) - (x - a[0]) * (b[1] - a[1])) / det;
            const double mn = std::min({1 - l1 - l2, l1, l2});
            if (mn > bestMin) { bestMin = mn; best = e; }
            if (mn >= 0) break;
        }
        return best;
    }

    void locateProbes()
    {
        probeTri.assign(size_t(mesh->ng), -1);
        probeW.resize(size_t(mesh->ng));
        for (int g = 0; g < mesh->ng; ++g) {
            const double x = mesh->probe[size_t(g) * 2], y = mesh->probe[size_t(g) * 2 + 1];
            int best = -1;
            double bestMin = -1e30;
            for (int e = 0; e < mesh->nt; ++e) {
                const int* tv = &mesh->t[size_t(e) * 3];
                const double* a = &mesh->p[size_t(tv[0]) * 2];
                const double* b = &mesh->p[size_t(tv[1]) * 2];
                const double* c = &mesh->p[size_t(tv[2]) * 2];
                const double det = (b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1]);
                const double l1 = ((x - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (y - a[1])) / det;
                const double l2 = ((b[0] - a[0]) * (y - a[1]) - (x - a[0]) * (b[1] - a[1])) / det;
                const double mn = std::min({1 - l1 - l2, l1, l2});
                if (mn > bestMin) { bestMin = mn; best = e; }
                if (mn >= 0) break;
            }
            probeTri[size_t(g)] = best;
            morleyAt(elems[size_t(best)], x, y, probeW[size_t(g)].data(), nullptr);
        }
    }

    struct ShiftInvertOp {
        using Scalar = double;
        const SpMat& K;
        const SpMat& M;
        Eigen::SimplicialLDLT<SpMat, Eigen::Lower> ldlt;
        double factorSec = 0;
        const std::atomic<bool>* stop;
        ShiftInvertOp(const SpMat& k, const SpMat& m, const std::atomic<bool>* st) : K(k), M(m), stop(st) {}
        Eigen::Index rows() const { return K.rows(); }
        Eigen::Index cols() const { return K.cols(); }
        void set_shift(double sigma)
        {
            checkStop(stop);
            const SpMat A = K - sigma * M;
            const auto t0 = std::chrono::steady_clock::now();
            ldlt.compute(A);
            factorSec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            if (ldlt.info() != Eigen::Success) throw std::runtime_error("LDLT failed");
        }
        void perform_op(const double* x, double* y) const
        {
            checkStop(stop);
            Eigen::Map<const Eigen::VectorXd> xi(x, K.rows());
            Eigen::Map<Eigen::VectorXd> yo(y, K.rows());
            yo.noalias() = ldlt.solve(xi);
        }
    };

    Modes solveK(const SpMat& K, int nModes, Eigen::MatrixXd* vecsOut = nullptr) const
    {
        const int nev = nModes + 8;  // shell.py と同じく余分に求める (剛体6 + 予備2)
        const int ncv = std::min(nDof - 1, ncvExtra > 0 ? nev + ncvExtra : std::max(2 * nev + 1, 20));
        const auto t0 = std::chrono::steady_clock::now();
        ShiftInvertOp op(K, Mm, stop);
        Spectra::SparseSymMatProd<double> bop(Mm);
        Spectra::SymGEigsShiftSolver<ShiftInvertOp, Spectra::SparseSymMatProd<double>, Spectra::GEigsMode::ShiftInvert>
            geigs(op, bop, nev, ncv, kShift);
        geigs.init();
        geigs.compute(Spectra::SortRule::LargestMagn, 1000, tol);
        if (geigs.info() != Spectra::CompInfo::Successful) throw std::runtime_error("eigen solver did not converge");
        const Eigen::VectorXd lam = geigs.eigenvalues();
        const Eigen::MatrixXd vec = geigs.eigenvectors();
        std::vector<int> order(size_t(lam.size()));
        for (int i = 0; i < int(order.size()); ++i) order[size_t(i)] = i;
        std::sort(order.begin(), order.end(), [&](int a, int b) { return lam[a] < lam[b]; });
        Modes r;
        r.iterations = int(geigs.num_iterations());
        r.operations = int(geigs.num_operations());
        r.factorSec = op.factorSec;
        r.totalSec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        r.nnzL = double(op.ldlt.matrixL().nestedExpression().nonZeros());
        std::vector<double> ls(order.size(), 0.0);
        Eigen::MatrixXd vs(nDof, Eigen::Index(order.size()));
        for (size_t i = 0; i < order.size(); ++i) { ls[i] = lam[order[i]]; vs.col(Eigen::Index(i)) = vec.col(order[i]); }
        finish(r, ls, vs, nModes);
        if (vecsOut) *vecsOut = std::move(vs);
        return r;
    }

    // 固有値 (昇順、剛体モードを含む) と固有ベクトルから、周波数と計算点での値を作る
    void finish(Modes& r, const std::vector<double>& lam, const Eigen::MatrixXd& vec, int nModes) const
    {
        const int kRigid = nRigid;
        r.freqs.resize(size_t(nModes));
        r.values.assign(size_t(mesh->ng) * nModes, 0.0);
        for (int m = 0; m < nModes; ++m) {
            const int c = kRigid + m;
            r.freqs[size_t(m)] = std::sqrt(std::max(lam[size_t(c)], 0.0)) / (2 * 3.14159265358979323846);
            const Eigen::VectorXd x = vec.col(c);
            const double nrm = std::sqrt(x.dot(Mm * x));  // 質量正規化
            for (int g = 0; g < mesh->ng; ++g) {
                const auto& el = elems[size_t(probeTri[size_t(g)])];
                double w = 0;
                for (int i = 0; i < 6; ++i) w += probeW[size_t(g)][size_t(i)] * x[nU + el.wd[i]];
                r.values[size_t(g) * nModes + m] = w / nrm;
            }
        }
    }

    using RowMat = Eigen::Matrix<double, Eigen::Dynamic, Eigen::Dynamic, Eigen::RowMajor>;

    // 疎行列 S (列優先・対称でなくてよい) と密行列 X の積。X を行優先に並べ替え、S を1回だけ読む
    static Eigen::MatrixXd spmm(const SpMat& S, const Eigen::MatrixXd& X, int threads)
    {
        const int n = int(S.rows()), b = int(X.cols());
        const RowMat Xr = X;
        RowMat Y = RowMat::Zero(n, b);
        const int* outer = S.outerIndexPtr();
        const int* inner = S.innerIndexPtr();
        const double* val = S.valuePtr();
        auto work = [&](int c0, int c1) {
            const int w = c1 - c0;
            for (int j = 0; j < int(S.cols()); ++j) {
                const double* xj = &Xr(j, c0);
                for (int p = outer[j]; p < outer[j + 1]; ++p) {
                    double* yi = &Y(inner[p], c0);
                    const double v = val[p];
                    for (int c = 0; c < w; ++c) yi[c] += v * xj[c];
                }
            }
        };
        threads = std::clamp(threads, 1, std::max(1, b / 8));
        if (threads == 1) work(0, b);
        else {
            std::vector<std::thread> pool;
            for (int t = 0; t < threads; ++t) pool.emplace_back(work, b * t / threads, b * (t + 1) / threads);
            for (auto& th : pool) th.join();
        }
        return Eigen::MatrixXd(Y);
    }

    // (K-σM)^-1 B を、右辺をまとめて解く (分解の L を1回読むだけで済むので、1本ずつより速い)
    static Eigen::MatrixXd blockSolve(const Eigen::SimplicialLDLT<SpMat, Eigen::Lower>& ldlt, const Eigen::MatrixXd& B,
                                      int threads)
    {
        const auto& L = ldlt.matrixL().nestedExpression();  // 単位下三角 (対角は格納されない)
        const auto& D = ldlt.vectorD();
        const int n = int(B.rows()), b = int(B.cols());
        RowMat X = ldlt.permutationP() * B;
        const int* outer = L.outerIndexPtr();
        const int* inner = L.innerIndexPtr();
        const double* val = L.valuePtr();
        auto work = [&](int c0, int c1) {
            const int w = c1 - c0;
            for (int j = 0; j < n; ++j) {
                const double* xj = &X(j, c0);
                for (int p = outer[j]; p < outer[j + 1]; ++p) {
                    double* xi = &X(inner[p], c0);
                    const double l = val[p];
                    for (int c = 0; c < w; ++c) xi[c] -= l * xj[c];
                }
            }
            for (int j = 0; j < n; ++j) {
                const double d = 1.0 / D[j];
                double* xj = &X(j, c0);
                for (int c = 0; c < w; ++c) xj[c] *= d;
            }
            for (int j = n - 1; j >= 0; --j) {
                double* xj = &X(j, c0);
                for (int p = outer[j]; p < outer[j + 1]; ++p) {
                    const double* xi = &X(inner[p], c0);
                    const double l = val[p];
                    for (int c = 0; c < w; ++c) xj[c] -= l * xi[c];
                }
            }
        };
        threads = std::clamp(threads, 1, b);
        if (threads == 1) work(0, b);
        else {
            std::vector<std::thread> pool;
            for (int t = 0; t < threads; ++t) pool.emplace_back(work, b * t / threads, b * (t + 1) / threads);
            for (auto& th : pool) th.join();
        }
        return ldlt.permutationPinv() * Eigen::MatrixXd(X);
    }

    // W を Q (M 直交) に対して M 直交化し、W 自身も M 正規直交にする (2回繰り返す)。小さすぎる方向は捨てる
    void mOrthonormalize(const Eigen::MatrixXd& Q, Eigen::MatrixXd& W, int threads) const
    {
        for (int pass = 0; pass < 2; ++pass) {
            checkStop(stop);
            if (Q.cols() > 0) {
                const Eigen::MatrixXd MW = spmm(Mm, W, threads);
                W -= Q * (Q.transpose() * MW);
            }
            const Eigen::MatrixXd MW = spmm(Mm, W, threads);
            Eigen::MatrixXd G = W.transpose() * MW;
            G = 0.5 * (G + G.transpose()).eval();
            Eigen::SelfAdjointEigenSolver<Eigen::MatrixXd> es(G);
            const auto& ev = es.eigenvalues();
            const double top = ev.maxCoeff();
            int keep = 0;
            for (int i = 0; i < ev.size(); ++i) keep += ev[i] > 1e-12 * top;
            Eigen::MatrixXd T(W.cols(), keep);
            for (int i = int(ev.size()) - keep, j = 0; i < ev.size(); ++i, ++j)
                T.col(j) = es.eigenvectors().col(i) / std::sqrt(ev[i]);
            W = (W * T).eval();
        }
    }

    // まとめて解く固有値計算: 出発ブロック X0 から Krylov 部分空間 [X0, A X0, ..., A^depth X0]
    // (A = (K-σM)^-1 M) を作り、Rayleigh-Ritz で固有値を求める。X0 が求めるモードに近いほど少ない depth で収束する
    Modes solveBlockK(const SpMat& K, int nModes, const Eigen::MatrixXd& X0, int depth, int threads,
                      Eigen::MatrixXd* vecsOut = nullptr) const
    {
        const auto t0 = std::chrono::steady_clock::now();
        checkStop(stop);
        const SpMat A = K - kShift * Mm;
        Eigen::SimplicialLDLT<SpMat, Eigen::Lower> ldlt(A);
        if (ldlt.info() != Eigen::Success) throw std::runtime_error("LDLT failed");
        Modes r;
        r.factorSec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        r.nnzL = double(ldlt.matrixL().nestedExpression().nonZeros());
        auto tl = std::chrono::steady_clock::now();
        auto lap = [&](int i) {
            const auto now = std::chrono::steady_clock::now();
            r.lap[i] += std::chrono::duration<double>(now - tl).count();
            tl = now;
        };
        // 出発ブロックが平板のもの (startBlock) なら、直交化済みの startQ を使う (結果は同じ)
        const bool cached = &X0 == &startBlock && startQ.cols() > 0;
        Eigen::MatrixXd Q(nDof, 0), W = cached ? startQ : X0;
        for (int d = 0; d <= depth; ++d) {
            checkStop(stop);
            if (d > 0) W = blockSolve(ldlt, spmm(Mm, W, threads), threads);
            lap(0);
            if (d > 0 || !cached) mOrthonormalize(Q, W, threads);
            lap(1);
            Eigen::MatrixXd Qn(nDof, Q.cols() + W.cols());
            Qn << Q, W;
            Q = std::move(Qn);
            r.operations += int(W.cols());
        }
        lap(1);
        checkStop(stop);
        Eigen::MatrixXd Kr = Q.transpose() * spmm(K, Q, threads);
        Kr = 0.5 * (Kr + Kr.transpose()).eval();
        lap(2);
        Eigen::SelfAdjointEigenSolver<Eigen::MatrixXd> es(Kr);
        lap(3);
        const int want = std::min(int(Q.cols()), nModes + 8);
        std::vector<double> lam(static_cast<size_t>(want));
        for (int i = 0; i < want; ++i) lam[size_t(i)] = es.eigenvalues()[i];
        Eigen::MatrixXd vec = Q * es.eigenvectors().leftCols(want);
        lap(4);
        finish(r, lam, vec, nModes);
        lap(5);
        r.iterations = depth;
        r.totalSec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        if (vecsOut) *vecsOut = std::move(vec);
        return r;
    }

    // 割り当て問題 (行 n ≤ 列 m、コスト最小)。各行に割り当てた列を返す
    static std::vector<int> hungarian(const std::vector<double>& a, int n, int m)
    {
        const double inf = std::numeric_limits<double>::infinity();
        std::vector<double> u(size_t(n) + 1, 0), v(size_t(m) + 1, 0);
        std::vector<int> p(size_t(m) + 1, 0), way(size_t(m) + 1, 0);
        for (int i = 1; i <= n; ++i) {
            p[0] = i;
            int j0 = 0;
            std::vector<double> minv(size_t(m) + 1, inf);
            std::vector<char> used(size_t(m) + 1, 0);
            do {
                used[size_t(j0)] = 1;
                const int i0 = p[size_t(j0)];
                double delta = inf;
                int j1 = 0;
                for (int j = 1; j <= m; ++j)
                    if (!used[size_t(j)]) {
                        const double cur = a[size_t(i0 - 1) * m + (j - 1)] - u[size_t(i0)] - v[size_t(j)];
                        if (cur < minv[size_t(j)]) { minv[size_t(j)] = cur; way[size_t(j)] = j0; }
                        if (minv[size_t(j)] < delta) { delta = minv[size_t(j)]; j1 = j; }
                    }
                for (int j = 0; j <= m; ++j)
                    if (used[size_t(j)]) { u[size_t(p[size_t(j)])] += delta; v[size_t(j)] -= delta; }
                    else minv[size_t(j)] -= delta;
                j0 = j1;
            } while (p[size_t(j0)] != 0);
            do {
                const int j1 = way[size_t(j0)];
                p[size_t(j0)] = p[size_t(j1)];
                j0 = j1;
            } while (j0);
        }
        std::vector<int> col(size_t(n), -1);
        for (int j = 1; j <= m; ++j)
            if (p[size_t(j)] > 0) col[size_t(p[size_t(j)] - 1)] = j - 1;
        return col;
    }
};

}  // namespace bz16
