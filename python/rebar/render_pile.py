"""置いた束の 2 回目: 本数・たるんだ結束・太い鉄筋・地面の鳴り -> out/rebar3/ (弱・中・強の 3 打ずつ)"""
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path
import numpy as np
from scipy.io import wavfile
from scipy.signal import butter, sosfilt, lfilter
sys.path.insert(0, str(Path(__file__).parent))
from bundle import simulate
OUT = Path(__file__).resolve().parents[2] / "out" / "rebar3"
SR = 44100
HP = butter(3, 35, "high", fs=SR, output="sos")
THIN, THICK = dict(L=2.0, d=0.016, hammer=0.5), dict(L=3.0, d=0.025, hammer=1.5)
MILD = dict(slack=1.5e-3, gapmax=1e-3, timber=True, vs=0.3, beta=0.3, fan=4.0)
LOOSE = dict(MILD, vs=1.0, fan=8.0)                        # もっとばらける
CASES = [("1_19rods", 19, dict(**THIN, **MILD), 0.6),
         ("2_19rods_looser", 19, dict(**THIN, **LOOSE), 0.6),
         ("3_37rods_looser", 37, dict(**THIN, **LOOSE), 0.6),
         ("4_19rods_thick", 19, dict(**THICK, **LOOSE), 0.6),
         ("5_37rods_thick", 37, dict(**THICK, **LOOSE), 0.6),
         ("6_37rods_thick_more_thump", 37, dict(**THICK, **LOOSE), 1.5)]  # 最後の数: 地面の鳴り (棒の音のピークに対する比、強い打撃で)


def thump(force):
    """地面・角材の鳴り: 力を低い共鳴に通す (高さ・Q は仮)"""
    y = 0
    f0 = force - force[0]
    for f, q, g in ((58, 3, 1.0), (97, 4, 0.8), (165, 5, 0.5), (270, 5, 0.3)):
        w = 2 * np.pi * f / SR; a = np.sin(w) / (2 * q)
        y = y + g * lfilter([a / (1 + a), 0, -a / (1 + a)], [1, -2 * np.cos(w) / (1 + a), (1 - a) / (1 + a)], f0)
    return y


def one(job):
    name, n, kw, v = job
    o, i = simulate(n, "ground", 0.0, v, secs=2.5, **kw)
    k = int(0.15 * SR); fade = np.r_[np.ones(len(o) - k), np.linspace(1, 0, k) ** 2]
    return sosfilt(HP, o - o[0], axis=0) * fade[:, None], sosfilt(HP, thump(i["ground"])) * fade, i["rattle"], i["energy"], i["E0"]


if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    jobs = [(n, k, kw, v) for n, k, kw, _ in CASES for v in (0.5, 1.5, 4.0)]
    with ProcessPoolExecutor(8) as ex:
        res = list(ex.map(one, jobs))
    for c, (name, _, _, th) in enumerate(CASES):
        r = res[3 * c:3 * c + 3]
        # 地面の鳴りは、強い打撃で棒の音のピークの th 倍
        g = th * abs(r[2][0]).max() / abs(r[2][1]).max()
        x = np.vstack([np.zeros((SR // 5, 2))] + [a + g * b[:, None] for a, b, *_ in r])
        h = r[2][0].mean(1)
        lv = np.array([20 * np.log10(np.sqrt((h[int(a * SR):int((a + .05) * SR)] ** 2).mean()) + 1e-12) for a in (0, .1, .3, .6, 1.2)])
        rat = [int((r[2][2][int(a * SR):int(b * SR)] > 0).sum()) for a, b in ((0, .02), (.02, .1), (.1, .3), (.3, 1), (1, 2.5))]
        X = abs(np.fft.rfft(h)) ** 2; f = np.fft.rfftfreq(len(h), 1 / SR)
        print(f"{name:22} decay {np.round(lv - lv[0]).astype(int)} hits/window {rat} centroid {(X * f).sum() / X.sum():.0f} Emax/E0 {r[2][3].max() / r[2][4]:.2f} soft {20 * np.log10(abs(r[0][0]).max() / abs(r[2][0]).max()):.0f}dB")
        wavfile.write(OUT / f"{name}.wav", SR, (x / abs(x).max() * 0.7 * 32767).astype(np.int16))
