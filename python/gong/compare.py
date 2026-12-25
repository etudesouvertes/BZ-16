"""基準と近似の、帯域ごとの強さの時間変化 (dB) を並べる"""
import sys, time
import numpy as np
from scipy.signal import butter, sosfiltfilt
import plate_vk as R, plate_lite as Q
BANDS = [(30, 120), (120, 350), (350, 1000), (1000, 2500), (2500, 5000), (5000, 10000)]
TIMES = [0.05, 0.3, 1, 2, 4, 7]

def table(y, sr=R.SR):
    o = []
    for lo, hi in BANDS:
        z = (sosfiltfilt(butter(3, [lo, hi], "band", fs=sr, output="sos"), y, axis=1) ** 2).mean(0)
        o.append([10 * np.log10(z[int((t - .02) * sr) + int(.02*sr):int((t + .08) * sr) + int(.02*sr)].mean() + 1e-12) for t in TIMES])
    return np.array(o)

def show(name, T, ref=None):
    print(f"{name:26s} t=" + "".join(f"{t:8.2f}" for t in TIMES) + ("     (差)" if ref is not None else ""))
    for b, r in zip(BANDS, range(len(BANDS))):
        d = "" if ref is None else "   " + "".join(f"{x:+6.0f}" for x in T[r] - ref[r])
        print(f"   {b[0]:5d}-{b[1]:<6d}Hz        " + "".join(f"{x:8.1f}" for x in T[r]) + d)

if __name__ == "__main__":
    S = {"soft": (1, 14), "mid": (5, 11), "strong": (20, 8)}
    scales = [float(x) for x in sys.argv[1:]] or [1.0]
    for nm, (J, ms) in S.items():
        try: ref = table(np.load(f"../out/gong/ref_{nm}.npz")["y"][:, :8 * R.SR])
        except FileNotFoundError: print(nm, "まだ"); continue
        show("基準 " + nm, ref)
        for sc in scales:
            T = Q.make(scale=sc); t0 = time.time()
            y = Q.run(T, [(0.02, J, ms)], 8)
            show(f"近似 x{sc:g} ({time.time() - t0:.1f}s)", table(y), ref)
