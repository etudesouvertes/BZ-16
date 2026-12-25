"""C++ (gongcheck) と Python (plate_lite) の照合。同じ disc.bin・同じ叩き方"""
import os
import numpy as np
import plate_vk as R, plate_lite as Q, compare as C, export_gong as X
T = X.load()
for nm, a, J, ms, lin in (("2m_ff", 1, 45, 7, 0), ("2m_strong", 1, 20, 8, 0), ("2m_soft", 1, 1, 14, 0), ("1m_strong", .5, 10, 4.5, 0), ("50cm_ff", .25, 10, 2.5, 0), ("1m_linear", .5, 10, 4.5, 1)):
    y = Q.run(X.voice(T, a), [(0.02, J, ms)], 8, linear=bool(lin))
    y = np.array([y[0] + y[1], y[2] + y[3]])
    r = C.table(y)
    for s in ("", "_skip"):
        p = os.path.join(R.OUT, f"cpp_{nm}{s}.f32")
        if not os.path.exists(p): continue
        c = np.fromfile(p, np.float32).reshape(-1, 2).T.astype(float) * R.SR**2
        e = lambda t: np.sqrt(np.mean((c - y)[:, :int(t * R.SR)] ** 2) / np.mean(y[:, :int(t * R.SR)] ** 2))
        d = (C.table(c) - r)[r > r.max(0) - 55]
        print(f"{nm + s:16s} 波形の差 (相対) 0.03 秒 {e(.03):.1e}  0.1 秒 {e(.1):.1e}  1 秒 {e(1):.1e}   帯域の差 平均 {d.mean():+.2f} 最大 {np.abs(d).max():.2f} dB")
