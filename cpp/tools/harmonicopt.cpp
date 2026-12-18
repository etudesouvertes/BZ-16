// 弓の倍音をモードにそろえる形を探す (2026-12-18、CLAUDE.md「弓の倍音をモードにそろえる」の案 1)。
// Plate の Custom (自由端・標準の輪郭) で、Morph 1 のとき、弓のモード (Low = モード 1) の 2・3・4 倍の近くに
// モードが来て、そのモードが弓の点と収音点で節にかからない高さ 16 点を探す。
//
// 縮約モデル: K(h, k) = K0 + k Σ h_a K1_a + k² Σ h_a h_b K2_ab (K1 は高さの 1 次、K2 は 2 次)。
// いくつかの形の固有ベクトルから基底 V (M 正規直交) を作り、V^T K V を前計算しておくと、1 回の評価が r×r の固有値問題になる。
//
// 使い方: harmonicopt <data> rom              基底と縮約行列を作り out/harmonic/rom.bin に書く
//         harmonicopt <data> check [n]        縮約モデルと本計算を乱数の形 n 個で比べる
//         harmonicopt <data> opt [始点の数] [評価回数]   最適化 (結果は out/harmonic/opt.txt)
//         harmonicopt <data> verify <16 個>   本計算 (buildAxis) で表を作り、目的の値を出す
#include "../../plugin/Source/Engine.h"
#include "../src/ShellFem.h"
#include "../src/BowSearch.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <random>
#include <sstream>
#include <iterator>
#include <string>
#include <vector>

using namespace bz16;
using Clock = std::chrono::steady_clock;
using Mat = Eigen::MatrixXd;

static double secs(Clock::time_point a) { return std::chrono::duration<double>(Clock::now() - a).count(); }
static constexpr double kPi = 3.141592653589793;

static const char* kRomPath = "../out/harmonic/rom.bin";
constexpr int kBow = 1;      // Low
constexpr int kNM = 30;      // 見るモードの数 (剛体を除く)
// そろえる倍音の上限 (2〜kH 倍)。環境変数 BZ_HMAX (2〜8、既定 6)
static const int kH = [] { const char* e = std::getenv("BZ_HMAX"); return e ? std::clamp(std::atoi(e), 2, 8) : 6; }();

// 弓・収音点 (Engine の Positions と同じ)
static std::vector<std::array<double, 2>> places()
{
    return {{Positions::bowX, Positions::bowY}, {Positions::bowPickupX, Positions::bowPickupY},
            {Positions::bowPickupRX, Positions::bowPickupRY}};
}

static std::array<double, 16> unit(int a) { std::array<double, 16> h {}; h[size_t(a)] = 1; return h; }

// ---------------------------------------------------------------------------------------------
// たわみ w だけを基底 Vw (Mww 正規直交) で表し、面内の変位 u は形ごとに静的に消去する (膜は硬いので、u を基底で
// 近似すると周波数が大きくずれた)。剛性 K = [Kuu, k K1uw(h); k K1wu(h), Kww + k² K2(h)] の Schur 補行列:
//   Keff = Kww + k² (K2(h) - K1wu(h) Kuu⁻¹ K1uw(h))、u = -k Kuu⁻¹ K1uw(h) w の運動エネルギーも質量に足す。
// K1 は高さの 1 次、K2 は 2 次なので、どちらも高さの 2 次形式 Σ_{a≤b} h_a h_b (…)_ab として前計算できる。
struct Rom {
    int r = 0, nr = 3;      // 剛体モード (w の向き: 上下の並進・2 つの回転)
    Mat K0;                 // r×r
    std::vector<Mat> Bt;    // [a*16+b] (a ≤ b): 剛性の 2 次の項
    std::vector<Mat> Mt;    // 同じく質量 (面内の運動エネルギー)
    Mat P;                  // [点 3][r]: 弓、収音点 L、R
    Mat G;                  // [ng][r]: 表の計算点 (追跡の MAC 用)

    void save(const std::string& path) const
    {
        std::ofstream f(path, std::ios::binary);
        auto w = [&](const Mat& m) {
            const int rows = int(m.rows()), cols = int(m.cols());
            f.write((const char*)&rows, 4); f.write((const char*)&cols, 4);
            f.write((const char*)m.data(), std::streamsize(m.size() * 8));
        };
        f.write((const char*)&r, 4); f.write((const char*)&nr, 4);
        w(K0); for (auto& m : Bt) w(m); for (auto& m : Mt) w(m); w(P); w(G);
    }
    bool load(const std::string& path)
    {
        std::ifstream f(path, std::ios::binary);
        if (!f) return false;
        auto rd = [&](Mat& m) {
            int rows, cols; f.read((char*)&rows, 4); f.read((char*)&cols, 4);
            m.resize(rows, cols); f.read((char*)m.data(), std::streamsize(m.size() * 8));
        };
        f.read((char*)&r, 4); f.read((char*)&nr, 4);
        rd(K0); Bt.resize(256); for (auto& m : Bt) rd(m); Mt.resize(256); for (auto& m : Mt) rd(m); rd(P); rd(G);
        return bool(f);
    }

    // 縮尺済みの高さ h、変形量 k の固有値・固有ベクトル (剛体を除く低い方から kNM 個、質量正規化)
    void solve(const std::array<double, 16>& h, double k, std::vector<double>& f, Mat& Y) const
    {
        Mat K = K0, Mr = Mat::Identity(r, r);
        for (int a = 0; a < 16; ++a)
            for (int b = a; b < 16; ++b) {
                const double c = k * k * h[size_t(a)] * h[size_t(b)];
                if (c == 0) continue;
                K += c * Bt[size_t(a * 16 + b)];
                Mr += c * Mt[size_t(a * 16 + b)];
            }
        K = 0.5 * (K + K.transpose()).eval();
        Mr = 0.5 * (Mr + Mr.transpose()).eval();
        Eigen::GeneralizedSelfAdjointEigenSolver<Mat> es(K, Mr);
        f.resize(kNM);
        for (int m = 0; m < kNM; ++m) f[size_t(m)] = std::sqrt(std::max(0.0, es.eigenvalues()[nr + m])) / (2 * kPi);
        Y = es.eigenvectors().middleCols(nr, kNM);
    }
};

// W を Mw について正規直交にし、Q (Mw 正規直交) に対する残りが tau 未満の列は捨てる
static Mat addDirections(const Mat& Q, Mat W, const ShellFem::SpMat& Mw, double tau)
{
    for (int pass = 0; pass < 2; ++pass)
        if (Q.cols() > 0) W -= Q * (Q.transpose() * (Mw * W));
    std::vector<int> keep;
    for (int j = 0; j < W.cols(); ++j)
        if (std::sqrt(std::max(0.0, W.col(j).dot(Mw * W.col(j)))) > tau) keep.push_back(j);
    Mat Wk(W.rows(), Eigen::Index(keep.size()));
    for (size_t j = 0; j < keep.size(); ++j) Wk.col(Eigen::Index(j)) = W.col(keep[j]);
    if (Wk.cols() == 0) return Wk;
    for (int pass = 0; pass < 2; ++pass) {
        if (Q.cols() > 0) Wk -= Q * (Q.transpose() * (Mw * Wk));
        Mat Gm = Wk.transpose() * (Mw * Wk);
        Gm = 0.5 * (Gm + Gm.transpose()).eval();
        Eigen::SelfAdjointEigenSolver<Mat> es(Gm);
        const auto& ev = es.eigenvalues();
        int n = 0;
        for (int i = 0; i < ev.size(); ++i) n += ev[i] > 1e-10 * ev.maxCoeff();
        Mat T(Wk.cols(), n);
        for (int i = int(ev.size()) - n, j = 0; i < ev.size(); ++i, ++j) T.col(j) = es.eigenvectors().col(i) / std::sqrt(ev[i]);
        Wk = (Wk * T).eval();
    }
    return Wk;
}

static void buildRom(ShellFem& fem, const ShellMesh& mesh, int threads)
{
    const int ME = 48;
    const int nDof = fem.dofs(), nU = nDof / 3 * 2, nW = nDof - nU;
    auto t0 = Clock::now();
    const Mat& X0 = fem.flatStart(ME);
    std::printf("平板 %.1f 秒\n", secs(t0));
    const ShellFem::SpMat K0 = fem.stiffness0(), Mm = fem.massMatrix();
    const ShellFem::SpMat Kuu = K0.topLeftCorner(nU, nU), Kww = K0.bottomRightCorner(nW, nW);
    const ShellFem::SpMat Muu = Mm.topLeftCorner(nU, nU), Mww = Mm.bottomRightCorner(nW, nW);
    {
        const ShellFem::SpMat Kuw = K0.topRightCorner(nU, nW), Muw = Mm.topRightCorner(nU, nW);
        std::printf("平板の u-w の結合 (0 のはず): K %.3g  M %.3g\n", Kuw.norm(), Muw.norm());
    }
    // 基底: 平板のモード (剛体を含む) の w から始め、形のスナップショット (k = 0.5, 1 の低い 40 モード) の w を足す
    Mat Q = addDirections(Mat(nW, 0), X0.bottomRows(nW), Mww, 1e-6);
    const double c = 1.0 / 3.0;
    std::vector<std::array<double, 16>> shapes = {
        {0, 0, 0, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 0, 0, 0},
        {1, c, -c, -1, c, c * c, -c * c, -c, -c, -c * c, c * c, c, -1, -c, c, 1},
        {1, 1, 1, 1, -c, -c, -c, -c, -c, -c, -c, -c, 1, 1, 1, 1},
        {0, 1, -1, 0, 1, -1, 1, -1, -1, 1, -0.5, 1, 0, -1, 1, 0.5},
    };
    std::mt19937 rng(7);
    std::uniform_real_distribution<double> U(-1, 1);
    const int nRand = std::getenv("BZ_ROMSHAPES") ? std::atoi(std::getenv("BZ_ROMSHAPES")) : 28;
    for (int i = 0; i < nRand; ++i) {
        std::array<double, 16> h;
        for (auto& x : h) x = U(rng);
        shapes.push_back(h);
    }
    for (int a = 0; a < 16; ++a) shapes.push_back(unit(a));
    const double tau = std::getenv("BZ_ROMTAU") ? std::atof(std::getenv("BZ_ROMTAU")) : 0.01;
    for (size_t s = 0; s < shapes.size(); ++s) {
        const auto sm = fem.shapeMatrices(fem.normalizeHeights(shapes[s]));
        for (double k : {0.5, 1.0}) {
            Mat V;
            fem.solveBlock(sm, k, ME, X0, 1, threads, &V);
            Mat Wk = addDirections(Q, V.block(nU, 6, nW, 40), Mww, tau);
            if (Wk.cols() == 0) continue;
            Mat Qn(nW, Q.cols() + Wk.cols());
            Qn << Q, Wk;
            Q = std::move(Qn);
        }
        std::printf("\r形 %zu/%zu  基底 %d 列  %.0f 秒", s + 1, shapes.size(), int(Q.cols()), secs(t0));
        std::fflush(stdout);
    }
    std::printf("\n");

    Rom rom;
    rom.r = int(Q.cols());
    rom.K0 = Q.transpose() * (Kww * Q);
    rom.Bt.assign(256, Mat());
    rom.Mt.assign(256, Mat());
    t0 = Clock::now();
    // Kuu は面内の剛体 3 つで特異なので、わずかに質量を足して解く (結合の力は剛体の向きに成分を持たない)
    const double delta = std::pow(2 * kPi * 1.0, 2);
    Eigen::SimplicialLDLT<ShellFem::SpMat> ldlt(ShellFem::SpMat(Kuu + delta * Muu));
    if (ldlt.info() != Eigen::Success) { std::printf("Kuu の分解に失敗\n"); return; }
    std::vector<Mat> Z(16), Y(16);
    std::vector<ShellFem::SpMat> K2u(16);
    for (int a = 0; a < 16; ++a) {
        const auto sm = fem.shapeMatrices(unit(a));
        const ShellFem::SpMat K1uw = sm.K1.topRightCorner(nU, nW);
        K2u[size_t(a)] = sm.K2.bottomRightCorner(nW, nW);
        Z[size_t(a)] = K1uw * Q;
        Y[size_t(a)] = ldlt.solve(Z[size_t(a)]);
    }
    std::printf("面内の消去 %.0f 秒\n", secs(t0));
    std::vector<std::pair<int, int>> pairs;
    for (int a = 0; a < 16; ++a)
        for (int b = a; b < 16; ++b) pairs.push_back({a, b});
    std::atomic<int> next {0};
    auto work = [&] {
        for (int i; (i = next++) < int(pairs.size());) {
            const auto [a, b] = pairs[size_t(i)];
            Mat Bk, Mk;
            if (a == b) {
                Bk = Q.transpose() * (K2u[size_t(a)] * Q) - Z[size_t(a)].transpose() * Y[size_t(a)];
                Mk = Y[size_t(a)].transpose() * (Muu * Y[size_t(a)]);
            } else {
                auto h = unit(a);
                h[size_t(b)] = 1;
                const ShellFem::SpMat C =
                    ShellFem::SpMat(fem.shapeMatrices(h).K2.bottomRightCorner(nW, nW)) - K2u[size_t(a)] - K2u[size_t(b)];
                const Mat ZY = Z[size_t(a)].transpose() * Y[size_t(b)];
                Bk = Q.transpose() * (C * Q) - ZY - ZY.transpose();
                const Mat YM = Y[size_t(a)].transpose() * (Muu * Y[size_t(b)]);
                Mk = YM + YM.transpose();
            }
            rom.Bt[size_t(a * 16 + b)] = std::move(Bk);
            rom.Mt[size_t(a * 16 + b)] = std::move(Mk);
        }
    };
    std::vector<std::thread> pool;
    for (int i = 0; i < threads; ++i) pool.emplace_back(work);
    for (auto& th : pool) th.join();
    std::printf("縮約行列 %.0f 秒\n", secs(t0));
    Mat Qf = Mat::Zero(nDof, Q.cols());
    Qf.bottomRows(nW) = Q;
    rom.P = fem.wAt(Qf, places());
    rom.G = fem.gridW(Qf);
    (void)mesh;
    rom.save(kRomPath);
    std::printf("書き出し %s (r = %d)\n", kRomPath, rom.r);
}

// ---------------------------------------------------------------------------------------------
// 目的の値
struct Report {
    double cost = 1e9;
    double fb = 0, qb = 0, qp = 0;     // 弓のモードの周波数、弓の点・収音点 (L・R の小さい方) の値の平板に対する比
    int track = -1;                    // k=1 での弓のモードの番号
    double near = 0;                   // 弓のモードに最も近いほかのモードとの差 (セント)
    int hm[7] {};                      // 2〜8 倍に選んだモード
    double hc[7] {}, hr[7] {};         // そのずれ (セント) と結合の比
};

// 1 つの段のモード (周波数、[点 3][M] の値、[ng][M] の値)
struct StepModes { std::vector<double> f; Mat P, G; };

static Report evaluate(const StepModes& s, int b, const double* flat3)
{
    Report r;
    r.track = b;
    const int M = int(s.f.size());
    // 収音: プラグインの左右の和 (左 = L、右 = (1-W)L + W·g·s·R、s は弓のモードで右の極性を左に合わせる符号)
    const double W = 0.7, g = 1.26, sgn = s.P(1, b) * s.P(2, b) < 0 ? -1.0 : 1.0;
    auto pk = [&](int n) { return std::abs((2 - W) * s.P(1, n) + W * g * sgn * s.P(2, n)) / 2; };
    const double fb = s.f[size_t(b)];
    r.fb = fb;
    const double cb = std::abs(s.P(0, b)) * pk(b);
    r.qb = std::abs(s.P(0, b)) / std::abs(flat3[0]);
    r.qp = std::min(std::abs(s.P(1, b)) / std::abs(flat3[1]), std::abs(s.P(2, b)) / std::abs(flat3[2]));
    double cost = 0;
    const double wh[7] = {1.0, 1.0, 0.8, 0.6, 0.6, 0.5, 0.5};
    for (int hi = 0; hi < kH - 1; ++hi) {
        const int h = hi + 2;
        double best = 1e18;
        for (int n = 0; n < M; ++n) {
            if (n == b) continue;
            const double c = 1200 * std::log2(s.f[size_t(n)] / (h * fb));
            if (std::abs(c) > 600) continue;
            const double rho = std::abs(s.P(0, n)) * pk(n) / cb;
            const double pen = std::max(0.0, std::log(0.3 / std::max(rho, 1e-9)));
            const double t = (c / 5) * (c / 5) + 4 * pen * pen;
            if (t < best) { best = t; r.hm[hi] = n; r.hc[hi] = c; r.hr[hi] = rho; }
        }
        cost += wh[hi] * std::min(best, 400.0);
    }
    // 弓のモードに近いモード (同じ音とみなす 1% の付近で競う)
    double nearC = 1e9;
    for (int n = 0; n < M; ++n)
        if (n != b) nearC = std::min(nearC, std::abs(1200 * std::log2(s.f[size_t(n)] / fb)));
    r.near = nearC;
    if (nearC < 40) cost += 20 * (1 - nearC / 40) * (1 - nearC / 40);
    // 弓の点で弓のモードが小さくなりすぎない (Position の警告の 0.5 より余裕をみて 0.6)
    if (r.qb < 0.6) { const double p = std::log(0.6 / std::max(r.qb, 1e-6)); cost += 30 * p * p; }
    // 収音点で基音が小さくならない (弓のモードの値が L・R とも平板の 0.6 倍以上)
    if (r.qp < 0.6) { const double p = std::log(0.6 / std::max(r.qp, 1e-6)); cost += 30 * p * p; }
    r.cost = cost;
    return r;
}

// 追跡: 前の段のモード prev (値 [ng]) と周波数 fPrev に最も合うモード (buildAxis と同じ費用)
static int trackOne(const Mat& Gprev, int prev, double fPrev, const StepModes& s)
{
    const Eigen::VectorXd p = Gprev.col(prev);
    int best = 0;
    double bc = 1e18;
    for (int n = 0; n < int(s.f.size()); ++n) {
        const double d = p.dot(s.G.col(n));
        const double mac = d * d / (p.squaredNorm() * s.G.col(n).squaredNorm());
        const double c = (1 - mac) + 2 * std::abs(std::log(fPrev / s.f[size_t(n)]));
        if (c < bc) { bc = c; best = n; }
    }
    return best;
}

struct RomEval {
    const Rom& rom;
    const ShellFem& fem;
    StepModes flat;
    std::vector<double> trackKs {0.25, 0.5, 0.75, 1.0};
    explicit RomEval(const Rom& r, const ShellFem& f) : rom(r), fem(f)
    {
        flat = step({}, 0.0);
    }
    StepModes step(const std::array<double, 16>& hn, double k) const
    {
        StepModes s;
        Mat Y;
        rom.solve(hn, k, s.f, Y);
        s.P = rom.P * Y;
        s.G = rom.G * Y;
        return s;
    }
    Report operator()(const std::array<double, 16>& Hc, StepModes* out = nullptr) const
    {
        const auto hn = fem.normalizeHeights(Hc);
        int b = kBow;
        const StepModes* prev = &flat;
        StepModes cur;
        std::vector<StepModes> keep(trackKs.size());
        for (size_t i = 0; i < trackKs.size(); ++i) {
            keep[i] = step(hn, trackKs[i]);
            b = trackOne(prev->G, b, prev->f[size_t(b)], keep[i]);
            prev = &keep[i];
        }
        if (out) *out = keep.back();
        const double f3[3] = {flat.P(0, kBow), flat.P(1, kBow), flat.P(2, kBow)};
        return evaluate(keep.back(), b, f3);
    }
};

static void printReport(const char* tag, const Report& r)
{
    std::printf("%s 費用 %7.2f  弓 m%-2d 弓点%.2f 収音%.2f 隣%4.0fct |", tag, r.cost, r.track, r.qb, r.qp, r.near);
    for (int i = 0; i < kH - 1; ++i) std::printf("  x%d m%-2d %+6.1fct 結合%.2f", i + 2, r.hm[i], r.hc[i], r.hr[i]);
    std::printf("\n");
}

// ---------------------------------------------------------------------------------------------
// Nelder–Mead (高さは h = sin(x) で -1〜1 に収める)
static std::array<double, 16> toH(const std::vector<double>& x)
{
    std::array<double, 16> h;
    for (int i = 0; i < 16; ++i) h[size_t(i)] = std::sin(x[size_t(i)]);
    return h;
}

static std::vector<double> nelderMead(const std::function<double(const std::vector<double>&)>& f, std::vector<double> x0,
                                      double step, int maxEval, double& fbest)
{
    const int n = int(x0.size());
    std::vector<std::vector<double>> S(size_t(n) + 1, x0);
    std::vector<double> F(size_t(n) + 1);
    for (int i = 0; i < n; ++i) S[size_t(i) + 1][size_t(i)] += step;
    int ev = 0;
    for (int i = 0; i <= n; ++i) { F[size_t(i)] = f(S[size_t(i)]); ++ev; }
    while (ev < maxEval) {
        std::vector<int> o(size_t(n) + 1);
        for (int i = 0; i <= n; ++i) o[size_t(i)] = i;
        std::sort(o.begin(), o.end(), [&](int a, int b) { return F[size_t(a)] < F[size_t(b)]; });
        if (F[size_t(o[size_t(n)])] - F[size_t(o[0])] < 1e-6) break;
        std::vector<double> c(size_t(n), 0);
        for (int i = 0; i < n; ++i)
            for (int j = 0; j < n; ++j) c[size_t(j)] += S[size_t(o[size_t(i)])][size_t(j)] / n;
        auto pt = [&](double t) {
            std::vector<double> p(static_cast<size_t>(n));
            for (int j = 0; j < n; ++j) p[size_t(j)] = c[size_t(j)] + t * (S[size_t(o[size_t(n)])][size_t(j)] - c[size_t(j)]);
            return p;
        };
        const int w = o[size_t(n)];
        auto xr = pt(-1); const double fr = f(xr); ++ev;
        if (fr < F[size_t(o[0])]) {
            auto xe = pt(-2); const double fe = f(xe); ++ev;
            if (fe < fr) { S[size_t(w)] = xe; F[size_t(w)] = fe; } else { S[size_t(w)] = xr; F[size_t(w)] = fr; }
        } else if (fr < F[size_t(o[size_t(n) - 1])]) {
            S[size_t(w)] = xr; F[size_t(w)] = fr;
        } else {
            auto xc = fr < F[size_t(w)] ? pt(-0.5) : pt(0.5);
            const double fc = f(xc); ++ev;
            if (fc < std::min(fr, F[size_t(w)])) { S[size_t(w)] = xc; F[size_t(w)] = fc; }
            else {
                for (int i = 1; i <= n; ++i) {
                    auto& s = S[size_t(o[size_t(i)])];
                    for (int j = 0; j < n; ++j) s[size_t(j)] = S[size_t(o[0])][size_t(j)] + 0.5 * (s[size_t(j)] - S[size_t(o[0])][size_t(j)]);
                    F[size_t(o[size_t(i)])] = f(s); ++ev;
                }
            }
        }
    }
    int bi = 0;
    for (int i = 1; i <= n; ++i) if (F[size_t(i)] < F[size_t(bi)]) bi = i;
    fbest = F[size_t(bi)];
    return S[size_t(bi)];
}

// ---------------------------------------------------------------------------------------------
// 本計算: buildAxis で表を作り (全 11 段、プラグインと同じ)、k=1 の段の値で評価する
struct FullEval {
    const ShellFem& fem;
    const ShellMesh& mesh;
    ShapeTable tab;
    std::vector<float> flat;
    int threads;
    FullEval(const ShellFem& f, const ShellMesh& m, const std::string& dir, int th) : fem(f), mesh(m), threads(th)
    {
        tab.load(dir + "/tables", {"dome"});
        std::ifstream in(dir + "/tables/dome.bin", std::ios::binary);
        flat.resize(tab.axisFloats());
        in.read(reinterpret_cast<char*>(flat.data()), std::streamsize(flat.size() * 4));
    }
    Report operator()(const std::array<double, 16>& Hc, const std::string& name)
    {
        constexpr int M = 40, E = 8, S = 11;
        const float* flatF = flat.data();
        const float* flatV = flat.data() + size_t(2) * S * M;
        const auto blob = fem.buildAxis(Hc, flatF, flatV, M, E, S, threads);
        tab.addAxis(name, blob.data(), blob.size() * sizeof(float));
        StepModes s;
        std::vector<double> f(M);
        tab.freqs(name, 1.0, f.data());
        s.f.assign(f.begin(), f.begin() + kNM);
        s.P.resize(3, kNM);
        const auto pl = places();
        for (int p = 0; p < 3; ++p) {
            std::vector<double> v(M);
            tab.values(name, 1.0, pl[size_t(p)][0], pl[size_t(p)][1], v.data());
            for (int m = 0; m < kNM; ++m) s.P(p, m) = v[size_t(m)];
        }
        std::vector<double> v0(M);
        double f3[3];
        for (int p = 0; p < 3; ++p) { tab.values(name, 0.0, pl[size_t(p)][0], pl[size_t(p)][1], v0.data()); f3[p] = v0[kBow]; }
        // 表はモード番号を追跡済みなので、弓のモードは kBow のまま
        return evaluate(s, kBow, f3);
    }
};

int main(int argc, char** argv)
{
    const std::string dir = argc > 1 ? argv[1] : "../data";
    const std::string cmd = argc > 2 ? argv[2] : "check";
    const int hw = int(std::thread::hardware_concurrency());
    if (cmd == "wavharm") {
        // presetcheck の WAV (16 ビット・ステレオ・48 kHz) の左右の和の t0〜t1 秒で、f0 の 1〜6 倍の大きさ (基音に対する dB)
        const std::string path = argv[3];
        const double f0 = std::atof(argv[4]), ta = std::atof(argv[5]), tb = std::atof(argv[6]);
        std::ifstream in(path, std::ios::binary);
        std::vector<char> raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const int16_t* s = reinterpret_cast<const int16_t*>(raw.data() + 44);
        const size_t frames = (raw.size() - 44) / 4;
        const double sr = 48000;
        const size_t a = size_t(ta * sr), b = std::min(frames, size_t(tb * sr));
        std::vector<double> y;
        for (size_t t = a; t < b; ++t) y.push_back((s[2 * t] + s[2 * t + 1]) / 65534.0);
        auto mag = [&](double fr) {
            double re = 0, im = 0;
            for (size_t t = 0; t < y.size(); ++t) {
                const double w = 0.5 - 0.5 * std::cos(2 * kPi * double(t) / double(y.size() - 1));
                re += w * y[t] * std::cos(2 * kPi * fr * double(t) / sr);
                im -= w * y[t] * std::sin(2 * kPi * fr * double(t) / sr);
            }
            return std::hypot(re, im);
        };
        // 基音は f0 の ±30 セントで最大の所。f0 < 0 なら |f0|/2〜|f0|·8 でいちばん強い山 (変形で弓のモードが動くとき)
        double best = std::abs(f0), bm = 0;
        const double c0 = f0 > 0 ? -30 : -1200, c1 = f0 > 0 ? 30 : 3600, dc = f0 > 0 ? 1 : 3;
        for (double c = c0; c <= c1; c += dc) {
            const double fr = std::abs(f0) * std::pow(2.0, c / 1200);
            const double m = mag(fr);
            if (m > bm) { bm = m; best = fr; }
        }
        for (double c = -3; c <= 3; c += 0.25) {  // 細かく
            const double fr = best * std::pow(2.0, c / 1200);
            const double m = mag(fr);
            if (m > bm) { bm = m; best = fr; }
        }
        std::printf("[%+5.0fct] ", 1200 * std::log2(best / std::abs(f0)));
        double rms = 0;
        for (double x : y) rms += x * x;
        std::printf("%-40s %.1f〜%.1f 秒  基音 %.2f Hz  RMS %6.1f dB |", path.c_str(), ta, tb, best,
                    10 * std::log10(rms / double(y.size()) + 1e-30));
        for (int h = 2; h <= 8; ++h) std::printf("  x%d %6.1f", h, 20 * std::log10(mag(h * best) / bm + 1e-30));
        std::printf("\n");
        return 0;
    }
    ShellMesh mesh;
    mesh.loadFile(dir + "/mesh/mesh.bin");
    ShellFem fem;
    fem.init(mesh);
    if (cmd == "rom") { buildRom(fem, mesh, std::min(16, hw)); return 0; }

    Rom rom;
    if (!rom.load(kRomPath)) { std::printf("%s がない (先に rom)\n", kRomPath); return 1; }
    RomEval re(rom, fem);
    std::printf("縮約モデル r = %d、平板の弓のモード %.2f Hz\n", rom.r, re.flat.f[kBow]);

    if (cmd == "check") {
        const int n = argc > 3 ? std::atoi(argv[3]) : 6;
        FullEval fe(fem, mesh, dir, 8);
        std::mt19937 rng(99);
        std::uniform_real_distribution<double> U(-1, 1);
        double worst = 0;
        for (int i = 0; i < n; ++i) {
            std::array<double, 16> h;
            for (auto& x : h) x = U(rng);
            auto t0 = Clock::now();
            StepModes rs;
            const Report rr = re(h, &rs);
            const double tr = secs(t0);
            t0 = Clock::now();
            const Report fr = fe(h, "c" + std::to_string(i));
            const double tf = secs(t0);
            // 周波数の差 (縮約モデルの k=1 と、本計算の表の k=1。同じ番号とは限らないので並べて比べる)
            std::vector<float> f(40);
            fe.tab.freqs("c" + std::to_string(i), 1.0, f.data());
            std::vector<double> ff(f.begin(), f.end());
            std::sort(ff.begin(), ff.end());
            const double sc = fe.tab.scale;
            double mx = 0;
            for (int m = 0; m < 24; ++m) {
                const double c = 1200 * std::log2(rs.f[size_t(m)] * sc / ff[size_t(m)]);
                mx = std::max(mx, std::abs(c));
            }
            worst = std::max(worst, mx);
            std::printf("形 %d  縮約 %.3f 秒  本計算 %.1f 秒  低い 24 モードの差 最大 %.1f セント\n", i, tr, tf, mx);
            printReport("  縮約  ", rr);
            printReport("  本計算", fr);
        }
        std::printf("最大 %.1f セント\n", worst);
        return 0;
    }

    if (cmd == "opt") {
        const int starts = argc > 3 ? std::atoi(argv[3]) : 32;
        const int evals = argc > 4 ? std::atoi(argv[4]) : 2000;
        std::mutex mu;
        struct Res { double cost; std::array<double, 16> h; Report r; };
        std::vector<Res> results;
        std::atomic<int> next {0};
        const auto t0 = Clock::now();
        auto worker = [&] {
            for (int s; (s = next++) < starts;) {
                std::mt19937 rng(1000 + s);
                std::uniform_real_distribution<double> U(-1.4, 1.4);
                std::vector<double> x(16);
                for (auto& v : x) v = U(rng);
                auto f = [&](const std::vector<double>& xx) { return re(toH(xx)).cost; };
                double fb = 0;
                // 再出発を 3 回 (単体が潰れたら広げ直す)
                for (int rep = 0; rep < 3; ++rep) x = nelderMead(f, x, rep == 0 ? 0.5 : 0.2, evals / 3, fb);
                auto h = toH(x);
                for (auto& v : h) v = std::round(v * 1e4) / 1e4;
                const Report r = re(h);
                std::lock_guard<std::mutex> lk(mu);
                results.push_back({r.cost, h, r});
                std::printf("始点 %2d  %.0f 秒  ", s, secs(t0));
                printReport("", r);
                std::fflush(stdout);
            }
        };
        std::vector<std::thread> pool;
        for (int i = 0; i < std::min(hw, starts); ++i) pool.emplace_back(worker);
        for (auto& th : pool) th.join();
        std::sort(results.begin(), results.end(), [](const Res& a, const Res& b) { return a.cost < b.cost; });
        std::ofstream out("../out/harmonic/opt.txt");
        for (const auto& x : results) {
            char buf[2048];
            int n = std::snprintf(buf, sizeof buf, "%.3f", x.cost);
            for (double v : x.h) n += std::snprintf(buf + n, sizeof buf - size_t(n), " %.4f", v);
            out << buf << "\n";
        }
        std::printf("書き出し ../out/harmonic/opt.txt\n");
        return 0;
    }

    if (cmd == "verify") {
        FullEval fe(fem, mesh, dir, 16);
        std::array<double, 16> h {};
        if (argc >= 19) for (int i = 0; i < 16; ++i) h[size_t(i)] = std::atof(argv[3 + i]);
        printReport("縮約  ", re(h));
        const auto t0 = Clock::now();
        printReport("本計算", fe(h, "v"));
        std::printf("本計算 %.1f 秒\n", secs(t0));
        return 0;
    }
    if (cmd == "bowgrid") {
        // 弓圧 × 弓速の格子で、k=1 の形を C4 (と BZ_NOTES の比) で弓で 3 秒鳴らし、最後の 1 秒の
        // プラグインの左右の和 ((2-W)L + W·g·s·R)/2 で、基音に対する 2〜8 倍の合計 (dB) と、狙ったモードで持続したかを出す。
        // 形は 引数「名前=ファイル:行」(行は 1 から) か「flat」。弓圧・弓速は C4 に移調した板での値 (地図の格子)
        FullEval fe(fem, mesh, dir, 16);
        const bow::Place place {Positions::bowX, Positions::bowY, Positions::bowPickupX, Positions::bowPickupY,
                                Positions::strikeX, Positions::strikeY};
        const double FB[] = {0.18, 0.25, 0.35, 0.5, 0.7, 1.0, 1.4, 2.0, 2.8};
        const double VB[] = {0.05, 0.075, 0.1, 0.15, 0.2, 0.3, 0.4};
        constexpr int NF = 9, NV = 7;
        std::vector<double> notes {1.0};
        if (const char* e = std::getenv("BZ_NOTES")) { notes.clear(); std::istringstream ss(e); double x; while (ss >> x) notes.push_back(x); }
        for (int ai = 3; ai < argc; ++ai) {
            std::string arg = argv[ai], name = arg;
            std::array<double, 16> h {};
            if (const auto eq = arg.find('='); eq != std::string::npos) {
                name = arg.substr(0, eq);
                const auto col = arg.rfind(':');
                const std::string file = arg.substr(eq + 1, col - eq - 1);
                const int line = std::atoi(arg.c_str() + col + 1);
                std::ifstream in(file);
                std::string l;
                for (int i = 0; i < line && std::getline(in, l); ++i) {}
                std::istringstream ss(l);
                double cst; ss >> cst;
                for (auto& v : h) ss >> v;
            }
            fe(h, name);
            std::vector<double> pR(fe.tab.nModes);
            fe.tab.values(name, 1.0, Positions::bowPickupRX, Positions::bowPickupRY, pR.data());
            for (double nr : notes) {
                const auto s = bow::makeShape(fe.tab, name, 1.0, kBow, place, nr);
                const int nm = int(s.w.size());
                const double W = 0.7, g = 1.26, sgn = s.pp[kBow] * pR[kBow] < 0 ? -1.0 : 1.0;
                std::vector<float> mix(static_cast<size_t>(nm));
                for (int m = 0; m < nm; ++m) mix[size_t(m)] = float(((2 - W) * s.pp[size_t(m)] + W * g * sgn * pR[size_t(m)]) / 2);
                std::vector<double> tot(NF * NV), lvl(NF * NV);
                std::vector<int> okv(NF * NV);
                std::atomic<int> next {0};
                auto work = [&] {
                    for (int j; (j = next++) < NF * NV;) {
                        const double fb = FB[j / NV] * nr, vb = VB[j % NV];
                        ModalVoice<float> v;
                        v.prepare(nm, bow::kSR);
                        v.setShape(s.w.data(), s.sig.data(), s.pb.data(), s.pp.data(), s.ps.data());
                        v.v[kBow] = 0.05f;
                        const int N = int(3.0 * bow::kSR), nr0 = int(0.1 * bow::kSR), last = int(1.0 * bow::kSR);
                        std::vector<double> y;
                        y.reserve(size_t(last));
                        for (int t = 0; t < N; ++t) {
                            v.tick(float(fb), float(t < nr0 ? vb * t / nr0 : vb), 0.f);
                            if (t >= N - last) {
                                double o = 0;
                                for (int m = 0; m < nm; ++m) o += mix[size_t(m)] * v.v[m];
                                y.push_back(o);
                            }
                        }
                        int best = 0;
                        for (int m = 0; m < nm; ++m) if (v.modeEnergy(m) > v.modeEnergy(best)) best = m;
                        auto mag = [&](double fr) {
                            double re = 0, im = 0;
                            for (size_t t = 0; t < y.size(); ++t) {
                                const double w = 0.5 - 0.5 * std::cos(2 * kPi * double(t) / double(y.size() - 1));
                                re += w * y[t] * std::cos(2 * kPi * fr * double(t) / bow::kSR);
                                im -= w * y[t] * std::sin(2 * kPi * fr * double(t) / bow::kSR);
                            }
                            return std::hypot(re, im);
                        };
                        const double f0n = s.w[kBow] / (2 * kPi);
                        double f0 = f0n, a1 = 0;
                        for (double c = -20; c <= 20; c += 0.5) {
                            const double fr = f0n * std::pow(2.0, c / 1200), m = mag(fr);
                            if (m > a1) { a1 = m; f0 = fr; }
                        }
                        double p = 0;
                        for (int hh = 2; hh <= 8; ++hh) { const double m = mag(hh * f0) / a1; p += m * m; }
                        double rms = 0;
                        for (double x : y) rms += x * x;
                        tot[size_t(j)] = 10 * std::log10(p + 1e-30);
                        lvl[size_t(j)] = 10 * std::log10(rms / double(y.size()) + 1e-30);
                        okv[size_t(j)] = best == kBow;
                    }
                };
                std::vector<std::thread> pool;
                for (int i = 0; i < 16; ++i) pool.emplace_back(work);
                for (auto& th : pool) th.join();
                std::printf("\n%s  音程 C4×%.2f  (2〜8 倍の合計 dB、× は持続せず別のモード、[ ] はプラグインのつまみの範囲)\n弓圧\\弓速",
                            name.c_str(), nr);
                for (double vb : VB) std::printf(" %7.3f", vb);
                std::printf("\n");
                for (int a = 0; a < NF; ++a) {
                    std::printf("%6.2f   ", FB[a]);
                    for (int b = 0; b < NV; ++b) {
                        const size_t j = size_t(a * NV + b);
                        const bool knob = FB[a] >= 0.35 * 0.7 - 1e-9 && FB[a] <= 0.35 * 1.4 + 1e-9 && VB[b] >= 0.15 * 0.7 - 1e-9 && VB[b] <= 0.15 * 1.4 + 1e-9;
                        if (!okv[j]) std::printf("     %s ", knob ? "[×]" : " × ");
                        else std::printf(knob ? " [%5.1f]" : "  %5.1f ", tot[j]);
                    }
                    std::printf("   | 音量");
                    for (int b = 0; b < NV; ++b) std::printf(" %5.1f", lvl[size_t(a * NV + b)]);
                    std::printf("\n");
                }
            }
        }
        return 0;
    }
    if (cmd == "bowtest") {
        // opt.txt の上位 n 個 (と比べる形) を本計算で表にし、k=1 で弓の動作点を簡易な地図で選び、C3・C4・C5 で弓を
        // 3 秒鳴らして、収音点 (L) の最後の 1 秒の 1〜6 倍の大きさ (基音に対する dB) と持続を出す
        const int n = argc > 3 ? std::atoi(argv[3]) : 6;
        FullEval fe(fem, mesh, dir, 16);
        std::vector<std::pair<std::string, std::array<double, 16>>> shapes = {
            {"flat", {}}, {"dome", {0, 0, 0, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 0, 0, 0}}};
        {
            std::ifstream in("../out/harmonic/opt.txt");
            std::string line;
            for (int i = 0; i < n && std::getline(in, line); ++i) {
                std::istringstream ss(line);
                double cst;
                ss >> cst;
                std::array<double, 16> h;
                for (auto& v : h) ss >> v;
                shapes.push_back({"opt" + std::to_string(i + 1), h});
            }
        }
        const bow::Place place {Positions::bowX, Positions::bowY, Positions::bowPickupX, Positions::bowPickupY,
                                Positions::strikeX, Positions::strikeY};
        for (const auto& [name, h] : shapes) {
            const Report rep = fe(h, name);
            const auto map = bow::quickMap(fe.tab, name, {kBow}, {place}, 16, 0.01, nullptr, nullptr, {1.0});
            const auto& p = map[0][0];
            std::printf("%-6s 弓 (%.2f, %.3f) 近傍 %d  | ", name.c_str(), p.fb, p.vb, p.robust);
            for (int i = 0; i < kH - 1; ++i) std::printf("x%d %+5.1fct ", i + 2, rep.hc[i]);
            std::printf("\n");
            for (double nr : {0.5, 1.0, 2.0}) {
                double ratio;
                const auto s = bow::makeShape(fe.tab, name, 1.0, kBow, place, nr, &ratio);
                const int nm = int(s.w.size());
                ModalVoice<float> v;
                v.prepare(nm, bow::kSR);
                v.setShape(s.w.data(), s.sig.data(), s.pb.data(), s.pp.data(), s.ps.data());
                v.v[kBow] = 0.05f;
                const int N = int(3.0 * bow::kSR), nr0 = int(0.1 * bow::kSR), last = int(1.0 * bow::kSR);
                std::vector<double> y;
                std::vector<double> e(size_t(nm), 0);
                for (int t = 0; t < N; ++t) {
                    const float vb = float(t < nr0 ? p.vb * t / nr0 : p.vb);
                    const float o = v.tick(float(p.fb * nr), vb, 0.f);
                    if (t >= N - last) y.push_back(o);
                }
                for (int i = 0; i < nm; ++i) e[size_t(i)] = v.modeEnergy(i);
                int best = 0;
                for (int i = 0; i < nm; ++i) if (e[size_t(i)] > e[size_t(best)]) best = i;
                const double f0 = s.w[kBow] / (2 * kPi);
                // Goertzel (ハン窓) で h·f0 の大きさ
                auto mag = [&](double fr) {
                    double re = 0, im = 0;
                    for (size_t t = 0; t < y.size(); ++t) {
                        const double w = 0.5 - 0.5 * std::cos(2 * kPi * double(t) / double(y.size() - 1));
                        const double ph = 2 * kPi * fr * double(t) / bow::kSR;
                        re += w * y[t] * std::cos(ph);
                        im -= w * y[t] * std::sin(ph);
                    }
                    return std::hypot(re, im);
                };
                const double a1 = mag(f0);
                double rms = 0;
                for (double x : y) rms += x * x;
                rms = std::sqrt(rms / double(y.size()));
                std::printf("   %s 鳴ったモード m%-2d%s RMS %6.1f dB |", nr == 0.5 ? "C3" : nr == 1.0 ? "C4" : "C5", best,
                            best == kBow ? "   " : " ×", 20 * std::log10(rms + 1e-30));
                for (int hh = 2; hh <= 8; ++hh) std::printf("  x%d %6.1f", hh, 20 * std::log10(mag(hh * f0) / a1 + 1e-30));
                std::printf("\n");
            }
        }
        return 0;
    }
    std::printf("不明なコマンド %s\n", cmd.c_str());
    return 1;
}
