"""C++ (springcheck raw) の波形を、表から直接求めた減衰する正弦の和と比べる。python spring/check_cpp.py <raw の出力先>"""
import os, sys
import numpy as np
b = open(os.path.join(os.path.dirname(__file__), "..", "..", "data", "spring", "coils.bin"), "rb").read()
at = 8; SR = 48000
for s, contact in enumerate((0.23e-3, 0.36e-3, 0.72e-3)):
    M, P = np.frombuffer(b, np.int32, 2, at); at += 8
    f, l, r, hit = np.frombuffer(b, np.float32, 4 * M, at).reshape(4, M).astype(float); at += 16 * M + 2 * M * P
    for note in (48, 72):
        q = 2 ** ((note - 60) / 12); T = contact / np.sqrt(q)
        x = f * q
        u = x * T
        with np.errstate(divide="ignore", invalid="ignore"):
            h = np.abs(np.sinc(u) / (1 - u * u))
        a = np.where((x >= 25) & (x <= 18000), hit * np.minimum(h, 1), 0)
        t = np.arange(1, SR // 64 * 64 + 1) / SR
        L = np.zeros(len(t)); R = np.zeros(len(t))
        for i in np.nonzero(a)[0]:
            y = a[i] * np.exp(-(1.3 + 1.6e-7 * x[i] ** 2) * t) * np.sin(2 * np.pi * x[i] * t)
            L += l[i] * y; R += r[i] * y
        z = np.fromfile(os.path.join(sys.argv[1], f"{s}_{note}.f32"), np.float32).reshape(2, -1)
        ref = np.stack([L, R]); g = (ref * z).sum() / (ref ** 2).sum()
        print(s, note, f"difference {20 * np.log10(np.sqrt(((z - g * ref) ** 2).sum() / (z ** 2).sum())):.0f} dB")
