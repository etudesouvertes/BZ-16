"""束ねた鉄筋の試聴用の音 -> out/rebar/ (弱・中・強の 3 打ずつ)。python/ で実行"""
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path
import numpy as np
from scipy.io import wavfile
from scipy.signal import butter, sosfilt
sys.path.insert(0, str(Path(__file__).parent))
from bundle import simulate

OUT = Path(__file__).resolve().parents[2] / "out" / "rebar"
SR = 44100
HP = butter(3, 45, "high", fs=SR, output="sos")
CASES = [(f"{'A_hung' if m == 'hung' else 'B_ground'}_{n}{t}", m, k, tt)
         for m in ("hung", "ground")
         for n, t, k, tt in (("1", "_single", 1, 0), ("2", "_3rods_loose", 3, 0), ("3", "_3rods_tight", 3, 1), ("4", "_7rods_loose", 7, 0), ("5", "_7rods_tight", 7, 1))]


def one(case):
    name, m, k, t = case
    secs = 3.5 if m == "hung" else 1.8
    parts = []
    for v in (0.4, 1.2, 3.0):
        o, _ = simulate(k, m, t, v, secs=secs)
        o = sosfilt(HP, o - o[0], axis=0)
        n = int(0.15 * SR); o[-n:] *= np.linspace(1, 0, n)[:, None] ** 2
        parts.append(o)
    x = np.vstack([np.zeros((SR // 5, 2))] + parts)
    h = parts[-1].mean(1)
    lv = [20 * np.log10(np.sqrt((h[int(a * SR):int((a + .05) * SR)] ** 2).mean()) + 1e-12) for a in (0, .1, .3, .6, 1.2)]
    pk = [20 * np.log10(abs(p).max() / abs(parts[-1]).max()) for p in parts]
    X = abs(np.fft.rfft(h)) ** 2; f = np.fft.rfftfreq(len(h), 1 / SR)
    return name, x, f"{name:26} decay {np.round(np.array(lv) - lv[0]).astype(int)} dB @0/.1/.3/.6/1.2s  hits {np.round(pk).astype(int)} dB  centroid {(X * f).sum() / X.sum():.0f} Hz"


if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    with ProcessPoolExecutor(5) as ex:
        res = list(ex.map(one, CASES))
    for name, x, msg in res:
        print(msg)
        wavfile.write(OUT / f"{name}.wav", SR, (x / abs(x).max() * 0.7 * 32767).astype(np.int16))
