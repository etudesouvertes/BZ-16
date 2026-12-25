"""試聴用の WAV (out/gong/listen/)。lite: 近似、ref: 基準 (plate_vk.py の結果がいる)"""
import os, sys
import numpy as np
from scipy.io import wavfile
from scipy.signal import butter, sosfilt, resample_poly
import plate_vk as R, plate_lite as Q
DIR = os.path.join(R.OUT, "listen")
HP = butter(2, 28, "high", fs=R.SR, output="sos")
REF_DB = None

def stereo(y):
    y = sosfilt(HP, y, axis=1)
    return np.array([y[0] + y[1], y[2] + y[3]])

def save(name, y, g_db=None, sec=None):
    """実際の強弱の差は 40 dB を超えるので、録音のように差を 0.35 倍に縮める (音色は変えない)"""
    global REF_DB
    pk = 20 * np.log10(np.abs(y).max())
    if REF_DB is None: REF_DB = pk
    g = -3 + 0.35 * (pk - REF_DB) - pk if g_db is None else g_db
    z = y * 10 ** (g / 20)
    n = int(1.0 * R.SR); z[:, -n:] *= np.linspace(1, 0, n) ** 2
    os.makedirs(DIR, exist_ok=True)
    wavfile.write(os.path.join(DIR, name + ".wav"), R.SR, (np.clip(z, -1, 1).T * 32767).astype(np.int16))
    c = np.abs(np.fft.rfft(z.sum(0)[2 * R.SR:3 * R.SR] * np.hanning(R.SR))) ** 2
    print(f"{name:24s} peak {20 * np.log10(np.abs(z).max()):.1f} dBFS  2-3 秒の重心 {(c * np.arange(len(c))).sum() / c.sum():.0f} Hz")

if __name__ == "__main__":
    T = Q.make(**Q.BEST)
    hit = lambda J, ms, sec=20: stereo(Q.run(T, [(0.02, J, ms)], sec))
    ff = hit(45, 7); save("4_ff", ff)
    save("3_strong", hit(20, 8)); save("2_mid", hit(5, 11)); save("1_soft", hit(1, 14))
    rng = np.random.default_rng(5)
    roll = [(0.1 + 0.17 * i + rng.uniform(-.015, .015), 0.4 + 7 * (i / 40) ** 2, 12) for i in range(41)] + [(7.3, 35, 7)]
    save("5_roll_and_crash", stereo(Q.run(T, roll, 26)))
    lin = stereo(Q.run(T, [(0.02, 20, 8)], 10, linear=True)); save("6_strong_no_nonlinearity", lin)
    for nm in ("strong", "ff"):
        p = os.path.join(R.OUT, f"ref_{nm}.npz")
        if os.path.exists(p): save(f"7_reference_{nm}", stereo(np.load(p)["y"].astype(float)))
