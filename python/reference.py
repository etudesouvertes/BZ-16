"""C++ 版の照合用の基準データを作る (ステップ0の3)。

ここの `Tables` と `modal_sim` が C++ で実装する処理の仕様になる。
  - 形状テーブル (data/tables) を、k は段の間で線形、位置は双3次 (Catmull-Rom) で補間する。
  - 形状パラメータ (周波数・減衰・モード値) は制御ブロック (SHAPE_BLOCK サンプル) ごとに更新する。
  - 1つのモード系に、弓 (Bilbao の摩擦曲線, 接点で Newton 法)・マレット (打点への力のパルス)
    を同時に加えられる。弓速の PI 制御つき。
  - 周波数は平板の最低モードを C4 (261.63Hz) に合わせた倍率をかける。減衰は倍率後の周波数で
    synth.decay_rate から計算する (テーブルの sigma は物理値の周波数で計算した値なので使わない)。

出力 (../data/reference/, git 管理外。数十秒で作り直せる):
  reference.json   各ケースの条件・ファイル名・要約
  manifest.txt     C++ 用の目録 (1行1ケース: 名前 軸 k種別 a b n 形状ブロック数 制御ブロック数 target PI)
  <case>_in.bin    float64 LE: W[nb][nm], SIG[nb][nm], PHB[nb][nm], PHP[nb][nm], PHS[nb][nm],
                   Fb[n], vb[n], Fm[n], seed[nm]
  <case>_out.bin   float64 LE: out[n] (収音点の速度, 内部サンプルレート), E[nc][nm] (制御ブロック末のモードエネルギー)
"""
import json
import os
import numpy as np
from numba import njit
from synth import decay_rate, BASE_F

TABLES = os.path.join("..", "data", "tables")
OUT = os.path.join("..", "data", "reference")
SR, OS = 44100, 2
SRS = SR * OS
SHAPE_BLOCK = 32          # 形状パラメータの更新間隔 (内部サンプル)
CTRL_BLOCK = int(0.01 * SRS)  # PI 制御とエネルギー記録の間隔
A_FRIC = 100.0
BOW = np.array([0.112, 0.03])
PICKUP = np.array([-0.05, -0.045])
STRIKE = np.array([0.06, 0.035])


class Tables:
    def __init__(self, path=TABLES):
        self.meta = json.load(open(os.path.join(path, "tables.json"), encoding="utf-8"))
        g = self.meta["grid"]
        self.x0, self.y0, self.dx, self.nx, self.ny = g["x0"], g["y0"], g["dx"], g["nx"], g["ny"]
        self.M, self.S = self.meta["n_modes"], self.meta["n_steps"]
        self.k = np.array(self.meta["k"])
        self.data = {}
        for name, ax in self.meta["axes"].items():
            raw = np.fromfile(os.path.join(path, ax["file"]), "<f4").astype(float)
            S, M, G = self.S, self.M, self.nx * self.ny
            self.data[name] = (raw[:S * M].reshape(S, M),
                               raw[2 * S * M:].reshape(S, self.ny, self.nx, M))
        self.scale = BASE_F / self.meta["flat_f0"]

    def _step(self, k):
        x = np.clip(k, 0, 1) * (self.S - 1)
        i = min(int(x), self.S - 2)
        return i, x - i

    @staticmethod
    def _cr(t):
        return np.array([(-t ** 3 + 2 * t ** 2 - t) / 2, (3 * t ** 3 - 5 * t ** 2 + 2) / 2,
                         (-3 * t ** 3 + 4 * t ** 2 + t) / 2, (t ** 3 - t ** 2) / 2])

    def _point(self, V, p):
        fx, fy = (p[0] - self.x0) / self.dx, (p[1] - self.y0) / self.dx
        ix, iy = int(np.floor(fx)), int(np.floor(fy))
        wx, wy = self._cr(fx - ix), self._cr(fy - iy)
        r = np.zeros(self.M)
        for a in range(4):
            for b in range(4):
                yy = min(max(iy - 1 + a, 0), self.ny - 1)
                xx = min(max(ix - 1 + b, 0), self.nx - 1)
                r += wy[a] * wx[b] * V[yy, xx]
        return r

    def freqs(self, axis, k):
        F, _ = self.data[axis]
        i, t = self._step(k)
        return ((1 - t) * F[i] + t * F[i + 1]) * self.scale

    def values(self, axis, k, p):
        _, V = self.data[axis]
        i, t = self._step(k)
        return (1 - t) * self._point(V[i], p) + t * self._point(V[i + 1], p)


def shape_blocks(tab, axis, k_of_t, n, bow=BOW, pickup=PICKUP, strike=STRIKE):
    """内部サンプル数 n に対し、ブロックごとの形状パラメータを作る。k_of_t(秒) -> k。"""
    nb = (n + SHAPE_BLOCK - 1) // SHAPE_BLOCK
    out = {key: np.zeros((nb, tab.M)) for key in ("W", "SIG", "PHB", "PHP", "PHS")}
    cache = {}
    for b in range(nb):
        k = float(k_of_t(b * SHAPE_BLOCK / SRS))
        if k not in cache:
            f = tab.freqs(axis, k)
            cache[k] = (2 * np.pi * f, decay_rate(f), tab.values(axis, k, bow),
                        tab.values(axis, k, pickup), tab.values(axis, k, strike))
        for key, val in zip(out, cache[k]):
            out[key][b] = val
    return out


@njit(cache=True)
def modal_sim(W, SIG, PHB, PHP, PHS, Fb, vb, Fm, seed, sr, a,
              target, setpoint, kp, ki, m_min, m_max, use_pi, shape_block):
    nm = W.shape[1]
    n = Fb.size
    dt = 1.0 / sr
    q = np.zeros(nm)
    v = seed.copy()
    out = np.zeros(n)
    cb = int(0.01 * sr)
    nc = n // cb
    E = np.zeros((nc, nm))
    vt = np.empty(nm)
    s2a = np.sqrt(2 * a)
    vr = 0.0
    mult = 1.0
    integ = 0.0
    for t in range(n):
        b = t // shape_block
        w = W[b]; sig = SIG[b]; phb = PHB[b]; php = PHP[b]; phs = PHS[b]
        vfree = 0.0
        g = 0.0
        for i in range(nm):
            den = 1.0 + sig[i] * dt
            vt[i] = (v[i] * (1 - sig[i] * dt) - w[i] * w[i] * dt * q[i] + phs[i] * Fm[t] * dt) / den
            vfree += phb[i] * vt[i]
            g += phb[i] * phb[i] * dt / den
        F = 0.0
        if Fb[t] > 0:
            fb = Fb[t]
            vbt = vb[t] * mult
            c = vfree - vbt
            k = g * fb
            for it in range(30):
                e = np.exp(-a * vr * vr + 0.5)
                G = vr - c + k * s2a * vr * e
                dG = 1 + k * s2a * e * (1 - 2 * a * vr * vr)
                st = G / dG
                vr -= st
                if abs(st) < 1e-12:
                    break
            F = -fb * s2a * vr * np.exp(-a * vr * vr + 0.5)
        y = 0.0
        for i in range(nm):
            v[i] = vt[i] + phb[i] * F * dt / (1.0 + sig[i] * dt)
            q[i] += dt * v[i]
            y += php[i] * v[i]
        out[t] = y
        if (t + 1) % cb == 0:
            c_i = (t + 1) // cb - 1
            for i in range(nm):
                E[c_i, i] = 0.5 * (v[i] * v[i] + w[i] * w[i] * q[i] * q[i])
            if use_pi and target >= 0 and Fb[t] > 0:
                amp = np.sqrt(2 * E[c_i, target])
                err = np.log((setpoint + 1e-12) / (amp + 1e-12))
                integ += err * cb * dt
                lm = kp * err + ki * integ
                lm = min(max(lm, -3.0), 3.0)
                mult = min(max(np.exp(lm), m_min), m_max)
    return out, E


def mallet_force(n, t0=0.05, tau=0.0012, peak=1.0):
    f = np.zeros(n)
    i0, m = int(t0 * SRS), int(tau * SRS)
    f[i0:i0 + m] = peak * 0.5 * (1 - np.cos(2 * np.pi * np.arange(m) / m))
    return f


def bow_inputs(n, Fb, vb_level, ramp=0.2, on=0.0):
    t = np.arange(n) / SRS
    return np.where(t >= on, Fb, 0.0), np.interp(t, [on, on + ramp, 1e9], [0, vb_level, vb_level])


def morph_k(t0, t1):
    return lambda t: float(np.clip((t - t0) / (t1 - t0), 0, 1))


def run_case(tab, axis, k_of_t, dur, Fb_level=0.0, vb_level=0.0, ramp=0.2, mallet=None,
             target=-1, seed_amp=0.0, pi=False, sb=None):
    n = int(dur * SRS)
    if sb is None:
        sb = shape_blocks(tab, axis, k_of_t, n)
    Fb, vb = bow_inputs(n, Fb_level, vb_level, ramp) if Fb_level > 0 else (np.zeros(n), np.zeros(n))
    Fm = mallet_force(n, **(mallet or {})) if mallet is not None else np.zeros(n)
    seed = np.zeros(tab.M)
    if target >= 0:
        seed[target] = seed_amp
    out, E = modal_sim(sb["W"], sb["SIG"], sb["PHB"], sb["PHP"], sb["PHS"], Fb, vb, Fm, seed,
                       float(SRS), A_FRIC, target, 0.1, 0.5, 4.0, 0.5, 2.0, pi, SHAPE_BLOCK)
    inputs = dict(sb, Fb=Fb, vb=vb, Fm=Fm, seed=seed)
    return inputs, out, E


def classify(E, last=10):
    e = E[-last:].mean(0)
    tot = e.sum()
    i = int(np.argmax(e))
    return i, (e[i] / tot if tot > 0 else 0.0), tot


# k の指定: ("const", k) または ("ramp", t0, t1) (t0〜t1 秒で 0→1)
CASES = {
    "bow_flat": dict(axis="dome", k=("const", 0.0), dur=2.0, Fb_level=2.6, vb_level=0.2,
                     target=7, seed_amp=0.05),
    "bow_pi": dict(axis="dome", k=("const", 0.0), dur=2.0, Fb_level=4.0, vb_level=0.17,
                   target=7, seed_amp=0.05, pi=True),
    "mallet_flat": dict(axis="dome", k=("const", 0.0), dur=2.0, mallet={}),
    "mallet_morph": dict(axis="dome", k=("ramp", 0.2, 1.8), dur=2.0, mallet={}),
    "bow_morph": dict(axis="dome", k=("ramp", 1.0, 3.0), dur=4.0, Fb_level=4.0, vb_level=0.17,
                      target=7, seed_amp=0.05, pi=True),
}


def k_function(spec):
    return (lambda t: spec[1]) if spec[0] == "const" else morph_k(spec[1], spec[2])


def main():
    os.makedirs(OUT, exist_ok=True)
    tab = Tables()
    summary = dict(sr=SRS, shape_block=SHAPE_BLOCK, ctrl_block=CTRL_BLOCK, a=A_FRIC,
                   pi=dict(setpoint=0.1, kp=0.5, ki=4.0, m_min=0.5, m_max=2.0),
                   bow=BOW.tolist(), pickup=PICKUP.tolist(), strike=STRIKE.tolist(),
                   n_modes=tab.M, cases={})
    # C++ 用の簡易な目録: 名前 軸 k種別 a b n 形状ブロック数 制御ブロック数 target PI
    manifest = []
    for name, c in CASES.items():
        kw = {k: v for k, v in c.items() if k not in ("axis", "k")}
        inputs, out, E = run_case(tab, c["axis"], k_function(c["k"]), **kw)
        np.concatenate([inputs[k].ravel() for k in ("W", "SIG", "PHB", "PHP", "PHS", "Fb", "vb", "Fm", "seed")]
                       ).astype("<f8").tofile(os.path.join(OUT, f"{name}_in.bin"))
        np.concatenate([out, E.ravel()]).astype("<f8").tofile(os.path.join(OUT, f"{name}_out.bin"))
        i, frac, tot = classify(E)
        f_end = inputs["W"][-1] / (2 * np.pi)
        summary["cases"][name] = dict(
            axis=c["axis"], dur=c["dur"], n=len(out), n_blocks=len(inputs["W"]), n_ctrl=len(E),
            params={k: v for k, v in kw.items() if k != "mallet"}, mallet=c.get("mallet"),
            dominant_mode=i, dominant_f_end=round(float(f_end[i]), 1), dominant_frac=round(float(frac), 3),
            rms_last_0_1s=float(np.sqrt(np.mean(out[-int(0.1 * SRS):] ** 2))))
        print(name, summary["cases"][name])
        ks = c["k"] + (0.0,) * (3 - len(c["k"]))
        manifest.append(f"{name} {c['axis']} {ks[0]} {ks[1]} {ks[2]} {len(out)} {len(inputs['W'])} {len(E)}"
                        f" {kw.get('target', -1)} {int(kw.get('pi', False))}")
    open(os.path.join(OUT, "manifest.txt"), "w").write("\n".join(manifest) + "\n")
    json.dump(summary, open(os.path.join(OUT, "reference.json"), "w", encoding="utf-8"), ensure_ascii=False, indent=1)


if __name__ == "__main__":
    main()
