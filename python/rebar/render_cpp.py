"""C++ の束の試聴用 -> out/rebar5/ (先に check_cpp.py で束のファイルを作る)"""
import subprocess
import numpy as np
from scipy.io import wavfile
from scipy.signal import sosfilt
from check_cpp import OUT as D, EXE, ROOT, SR
from render_pile import HP, thump
OUT = ROOT / "out" / "rebar5"
three = "0:0.5,2:1.5,4:4"
b = 0.25                                                   # 8 分音符 (秒)
pat = [(0, 4), (2, 1.2), (3, 2.5), (4, 3.5), (6, 1.2), (7, 1.2), (8, 4), (10, 1.5), (11, 3), (12, 3.5), (13, .8), (13.5, 1.2), (14, 1.8), (14.5, 2.5), (15, 3.2), (15.5, 3.8), (16, 5)]
rhythm = ",".join(f"{t * b}:{v}" for t, v in pat)
for name, f, sr, secs, hits in (("1_light", "b1_44100", 44100, 7, three), ("2_full", "n19_p13_88200", 88200, 7, three),
                                ("3_rhythm_light", "b1_44100", 44100, 7, rhythm), ("4_rhythm_full", "n19_p13_88200", 88200, 7, rhythm)):
    subprocess.run([str(EXE), str(D / f"{f}.bin"), str(D / "t.f32"), str(sr), str(secs), hits], check=True, capture_output=True)
    x = np.fromfile(D / "t.f32", np.float32).reshape(-1, 3).astype(float)
    y = sosfilt(HP, x[:, :2] - x[0, :2], axis=0); g = sosfilt(HP, thump(x[:, 2]))
    pk = abs(y).max()
    print(name, "tail rms/peak dB", [round(20 * np.log10(np.sqrt((y[int(a * SR):int((a + .2) * SR)] ** 2).mean()) / pk)) for a in (5, 5.5, 6, 6.5, 6.8)])
    y += 0.6 * pk / abs(g).max() * g[:, None]
    OUT.mkdir(parents=True, exist_ok=True)
    wavfile.write(OUT / f"{name}.wav", SR, (y / abs(y).max() * 0.7 * 32767).astype(np.int16))
