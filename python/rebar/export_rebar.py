"""鉄筋の束の表 -> data/rebar/bundle.bin (音源の Body「Rebar」用。このあと rebarrest で「落ち着いた束」rest.bin を作る)

鍵盤 = 鉄筋の長さ (C3 が 3 m、1 オクターブで 1/√2)。太さは 25 mm のまま。
乱数で決まる部分 (すき間・鉄筋ごとの差) は、試聴で決めた 19 本の束 (simulate の seed 1・7 点) と同じ。7・12 本はその一部を使う。
"""
from pathlib import Path
import math
import numpy as np
from bundle import RHO, freqs, packing, shapes
OUT = Path(__file__).resolve().parents[2] / "data" / "rebar"
D, R, P, LO, HI, MAXM, FMAX = 0.025, 19, 7, 36, 96, 72, 18000.0
MICS = ((-0.7, -1.0, 0.8), (0.7, -1.0, 0.8))


def length(note):
    return 3.0 * 2 ** ((48 - note) / 24)


if __name__ == "__main__":
    rng = np.random.default_rng(1)                         # simulate と同じ順に引く
    xp = (np.arange(P) + 0.5) / P + rng.uniform(-0.2, 0.2, P) / P
    xp[0], xp[-1] = 0.012, 0.985
    scale = (1 + rng.normal(0, 0.004, (R, 1))) * (1 + np.array([[-0.002, 0.002]]))
    pos = packing(R, D)
    pairs = np.array([(i, j) for i in range(R) for j in range(i + 1, R) if np.linalg.norm(pos[i] - pos[j]) < 1.01 * D])
    gap = rng.uniform(0, 1e-3, (len(pairs), P)) * (1 + 8.0 * (2 * xp - 1) ** 2)
    row = np.round(pos[:, 1] / (D * math.sqrt(3) / 2)).astype(int)
    ggap = np.random.default_rng(2).uniform(0, 1e-3, (R, P))
    ggap[row == -2] = rng.uniform(0, 1e-3, (3, P))
    ggap[:, (xp < 0.1) | ((xp > 0.3) & (xp < 0.7)) | (xp > 0.9)] = 1.0  # 角材 2 本の上だけ
    member = [np.where(np.hypot(*pos.T) < 1.1 * D)[0], np.where(row >= 0)[0], np.arange(R)]
    assert [len(m) for m in member] == [7, 12, 19]
    Phi = shapes(xp, MAXM - 2)
    xs = np.linspace(0, 1, 400); Ph = shapes(xs, MAXM - 2)
    OUT.mkdir(parents=True, exist_ok=True)
    with open(OUT / "bundle.bin", "wb") as fh:
        fh.write(b"RBR2" + np.array([R, P, MAXM, len(pairs), LO, HI], np.int32).tobytes())
        for a in (Phi, scale, pos, pairs, gap, ggap):
            fh.write(np.asarray(a, np.float32).tobytes())
        for m in member:
            x = np.full(R, -1, np.int32); x[:len(m)] = m; fh.write(x.tobytes())
        for note in range(LO, HI + 1):
            L = length(note); f = freqs(MAXM - 2, L, D); nb = int((f < FMAX).sum()); M = nb + 2
            w = 2 * math.pi * scale[:, :, None] * f[:nb]                       # [鉄筋][向き][モード]
            H = np.zeros((R, 2, M, 4))
            for k, (mx, my, mz) in enumerate(MICS):
                for r in range(R):
                    dx, dy, dz = mx - (xs - 0.5) * L, my - pos[r, 0], mz - pos[r, 1]
                    d = np.sqrt(dx**2 + dy**2 + dz**2)
                    for dd, comp in ((0, dy), (1, dz)):
                        kk = w[r, dd][:, None] / 343.0
                        g = (D / 2) ** 2 * kk**2 / (1 + (kk * D / 2) ** 2) * comp / d**2 * np.exp(-1j * kk * (d - d.min()))
                        h = (g * Ph[:, 2:M].T).mean(1) * L
                        H[r, dd, 2:, 2 * k], H[r, dd, 2:, 2 * k + 1] = h.real, h.imag
            s = abs(H).max()
            fh.write(np.array([L, s], np.float32).tobytes() + np.array([M], np.int32).tobytes() + (H / s).astype(np.float16).tobytes())
            if note % 12 == 0:
                print(note, f"{L:.2f} m", M, "modes")
    print((OUT / "bundle.bin").stat().st_size)
