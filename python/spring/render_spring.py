"""コイルばねの試作の音を out/spring/ に書き出す。先に coil.py を small・medium・large で実行しておく。
python/ で実行: python spring/render_spring.py <組の番号 1〜6>
音の作り: 叩く (はじく・こする) → モードごとの減衰する正弦の和 → 固定した端にかかる力 = 接触マイクの音。
「鉄板」は、その力で薄い鉄板 (単純支持) を揺らした音。減衰・叩く時間・鉄板の値は耳で決める仮の値"""
import os, sys
import numpy as np
from numba import njit
from scipy.io import wavfile
from scipy.signal import fftconvolve, resample_poly, lfilter, butter, sosfilt

SR = 48000
OUT = os.path.join(os.path.dirname(__file__), "..", "..", "out", "spring")


@njit(cache=True, fastmath=True)
def run(w, s, at, amp, rl, rr, n):
    """at: 打つ時刻 (サンプル、昇順)、amp: [打, モード]、rl・rr: 左右の拾い方"""
    m = len(w)
    c, d = np.exp(-s / SR) * np.cos(w / SR), np.exp(-s / SR) * np.sin(w / SR)
    x, y = np.zeros(m), np.zeros(m)
    L, Rr = np.zeros(n), np.zeros(n)
    e = 0
    for i in range(n):
        while e < len(at) and at[e] <= i:
            for j in range(m):
                x[j] += amp[e, j]
            e += 1
        a = b = 0.0
        for j in range(m):
            u = x[j] * c[j] - y[j] * d[j]
            v = x[j] * d[j] + y[j] * c[j]
            x[j] = u; y[j] = v
            a += v * rl[j]; b += v * rr[j]
        L[i] = a; Rr[i] = b
    return L, Rr


class Coil:
    def __init__(self, name):
        z = np.load(os.path.join(OUT, name + ".npz"))
        self.f, self.ends, self.ax, self.rad, self.turns = z["f"], z["ends"], z["ax"], z["rad"], int(z["turns"])

    def play(self, hits, dur, ratio=1.0, ring=1.0, choke=None):
        """hits: [(時刻, 位置 0〜1, 強さ, 当たる時間 ms, 軸の向きの割合)]。ratio: 全体を小さくした倍率 (音程)"""
        f = self.f * ratio
        ok = f < 0.45 * SR
        w = 2 * np.pi * f
        s = (1.3 + 1.6e-7 * f * f) / ring
        hits = sorted(hits)
        amp = np.zeros((len(hits), len(f)))
        for k, (t, pos, vel, ms, axial) in enumerate(hits):
            node = pos * (len(self.ax) - 1)
            i = int(node)
            phi = axial * self.ax[i] + np.sqrt(1 - axial * axial) * self.rad[i]
            T = ms * 1e-3
            # ハン窓の力のスペクトル (大きさだけ)
            u = f * T
            with np.errstate(divide="ignore", invalid="ignore"):
                H = np.abs(np.sinc(u) / np.where(np.abs(1 - u * u) < 1e-6, 1e-6, 1 - u * u))
            amp[k] = vel * phi * np.minimum(H, 1) / w * ok
        near, far = self.ends
        # 左: 遠い端、右: 遠い端の別の向き (どちらも、近い端の直接の音を少し混ぜる)
        rl = far[0] + far[1] + 0.25 * near[1]
        rr = far[0] + far[2] - 0.25 * near[2]
        L, R = run(w, s, np.array([int(h[0] * SR) for h in hits]), amp, rl, rr, int(dur * SR))
        return np.stack([L, R])


def sheet_ir(a=1.1, b=0.7, h=0.0012, dur=2.5, fmax=11000, seed=3):
    """薄い鉄板 (単純支持) の 1 点を押したときの、左右 2 点の加速度"""
    D = 200e9 * h ** 3 / (12 * (1 - 0.29 ** 2))
    c = np.sqrt(D / (7850 * h))
    m, n = np.meshgrid(np.arange(1, 140), np.arange(1, 90))
    w = c * ((m * np.pi / a) ** 2 + (n * np.pi / b) ** 2)
    k = w < 2 * np.pi * fmax
    m, n, w = m[k], n[k], w[k]
    phi = lambda x, y: np.sin(m * np.pi * x) * np.sin(n * np.pi * y)
    p = phi(0.31, 0.37)
    f = w / 2 / np.pi
    s = 4 + 2.5e-7 * f * f + 0.004 * f
    g = [p * phi(0.71, 0.22) * w, p * phi(0.12, 0.81) * w]
    ir = np.stack(run(w, s, np.array([0]), np.ones((1, len(w))), g[0], g[1], int(dur * SR)))
    return ir / np.sqrt((ir ** 2).sum(1).mean())


def on_sheet(x, mix=0.75):
    ir = sheet_ir()
    x = x / np.abs(x).max()
    y = np.stack([fftconvolve(x[i], ir[i])[: x.shape[1]] for i in range(2)])
    e = lambda v: np.sqrt((v ** 2).mean())
    return (1 - mix) * x / e(x) + mix * y / e(y)


def drive(x, db, tone=4500.0, ref=0.15):
    """プラグインの Drive と同じ考えの歪み (4 倍のレートの tanh)"""
    x = x / np.abs(x).max() * ref
    u = resample_poly(x, 4, 1, axis=1)
    u = np.tanh(u * 10 ** (db / 20))
    u = resample_poly(u, 1, 4, axis=1)[:, : x.shape[1]]
    k = 1 - np.exp(-2 * np.pi * tone / SR)
    for _ in range(2):
        u = lfilter([k], [1, k - 1], u, axis=1)
    return u


def room(x, decay=1.4, damp=3000.0, mix=0.25, seed=5):
    rng = np.random.default_rng(seed)
    n = int(decay * 1.2 * SR)
    ir = rng.standard_normal((2, n)) * 10 ** (-3 * np.arange(n) / (decay * SR))
    ir = sosfilt(butter(1, [120, damp], "band", fs=SR, output="sos"), ir, axis=1)
    y = np.stack([fftconvolve(x[i], ir[i])[: x.shape[1]] for i in range(2)])
    return (1 - mix) * x + mix * y * np.sqrt((x ** 2).mean() / (y ** 2).mean())


def save(name, x):
    x = sosfilt(butter(2, 25, "high", fs=SR, output="sos"), x, axis=1)
    x = x / np.abs(x).max() * 0.7
    k = int(0.05 * SR)
    x[:, -k:] *= np.linspace(1, 0, k)
    wavfile.write(os.path.join(OUT, name + ".wav"), SR, (x.T * 32767).astype(np.int16))
    print(name, f"rms {20 * np.log10(np.sqrt((x ** 2).mean())):.1f} dBFS", flush=True)


def hits3(ms):  # 弱・中・強 (強いほど短く当たる)
    return [(0.1, 0.06, 0.25, ms * 1.6, 0.4), (2.6, 0.06, 0.6, ms, 0.4), (5.1, 0.06, 1.0, ms * 0.7, 0.4)]


def scrape(t0, dur, a, b, turns, vel, ms, rng):
    """棒でコイルをこする: 巻きを 1 つ越えるごとに小さく叩く"""
    n = int(abs(b - a) * turns)
    return [(t0 + dur * (k / n) ** 0.85, a + (b - a) * k / n, vel * rng.uniform(0.5, 1), ms, 0.75) for k in range(n)]


def job(k):
    rng = np.random.default_rng(1)
    if k == 1:
        for i, (c, ms) in enumerate((("small", 0.25), ("medium", 0.4), ("large", 0.8))):
            save(f"{i + 1}_{c}_contact", Coil(c).play(hits3(ms), 9))
    if k == 2:
        for i, (c, ms) in enumerate((("small", 0.25), ("medium", 0.4), ("large", 0.8))):
            save(f"{i + 4}_{c}_sheet", on_sheet(Coil(c).play(hits3(ms), 9)))
    if k == 3:
        c = Coil("medium")
        ev = scrape(0.1, 0.9, 0.05, 0.95, c.turns, 0.5, 0.25, rng) + scrape(2.6, 0.35, 0.95, 0.1, c.turns, 0.6, 0.2, rng) \
            + scrape(5.0, 2.2, 0.05, 0.95, c.turns, 0.4, 0.3, rng)
        save("7_medium_scrape", on_sheet(c.play(ev, 10), 0.5))
    if k == 4:  # 鍵盤で弾けるか: 全体を同じ比で小さくする (音程が上がる)
        c = Coil("medium")
        x = np.zeros((2, int(9.5 * SR)))
        for j, st in enumerate((-12, -5, 0, 3, 7, 12, 19, 24)):
            r = 2 ** (st / 12)
            y = c.play([(0.0, 0.06, 1, 0.4 / r, 0.4)], 3.4, ratio=r)
            i0 = int((0.1 + 0.85 * j) * SR)
            x[:, i0:i0 + y.shape[1]] += y / np.sqrt((y[:, :SR] ** 2).mean())
        save("8_medium_keys", on_sheet(x, 0.5))
    if k in (5, 6):  # 廃材のリズム。5: 歪みなし、6: 歪みあり
        b = 0.32
        lo, md, hi = Coil("large"), Coil("medium"), Coil("small")
        dur = 32 * b + 3
        L = lo.play([(0.1 + b * i, 0.06, v, 0.7, 0.4) for i, v in ((0, 1), (6, .7), (8, 1), (16, 1), (22, .7), (24, 1), (27, .6), (30, .8))], dur)
        M = md.play([(0.1 + b * i, 0.09, v, 0.4, 0.4) for i, v in ((4, 1), (11, .5), (12, .9), (20, 1), (28, 1), (29, .5))], dur)
        H = hi.play([(0.1 + b * i, 0.06, v, 0.2, 0.4) for i, v in ((2, .4), (3, .7), (10, .5), (14, .8), (18, .5), (19, .8), (26, .8))]
                    + scrape(0.1 + 30.5 * b, 0.5, 0.05, 0.95, hi.turns, 0.35, 0.2, rng), dur)
        n = lambda v: v / np.abs(v).max()
        x = on_sheet(1.0 * n(L) + 0.8 * n(M) + 0.5 * n(H), 0.6)
        save("9_rhythm_clean" if k == 5 else "10_rhythm_drive", room(x if k == 5 else drive(x, 34)))


if __name__ == "__main__":
    job(int(sys.argv[1]))
