"""高さごとに、端で最初に届いた山の時刻を測る (分散の確認)。スペクトログラムも out/spring/ に書く"""
import os, sys
sys.path.insert(0, os.path.dirname(__file__))
import numpy as np
import matplotlib; matplotlib.use("Agg")
import matplotlib.pyplot as plt
from scipy.signal import butter, sosfiltfilt
import render_spring as S
fig, axs = plt.subplots(3, 1, figsize=(11, 11))
for a, n in zip(axs, ("small", "medium", "large")):
    c = S.Coil(n)
    c.ends = c.ends * np.array([0, 1])[:, None, None]  # 遠い端だけ
    x = c.play([(0.0, 0.06, 1, 0.1, 0.4)], 0.6)[0]
    out = []
    for f0 in (150, 300, 600, 1000, 1500, 2500, 4000, 6000, 9000):
        y = np.abs(sosfiltfilt(butter(2, [f0 / 1.15, f0 * 1.15], "band", fs=S.SR, output="sos"), x))
        k = np.convolve(y, np.ones(96) / 96, "same")
        out.append(f"{f0}:{1000 * np.argmax(k > 0.5 * k.max()) / S.SR:.0f}")
    print(n, "arrival ms ", " ".join(out), flush=True)
    a.specgram(x + 1e-12, NFFT=512, noverlap=448, Fs=S.SR, vmin=-150 + 20 * np.log10(np.abs(x).max()) + 0, cmap="magma"); a.set_ylim(0, 10000); a.set_title(n)
plt.tight_layout(); plt.savefig(os.path.join(S.OUT, "arrival.png"), dpi=70)
