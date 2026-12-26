"""コイルばねの表 data/spring/coils.bin を作る (C++ の plugin/Source/SpringSection.h が読む)。python/ で実行: python spring/export_spring.py
形式 (リトルエンディアン): "SPR1"、ばねの数 (int32)、ばねごとに
  モード数 M (8 の倍数、足りない分は 0)・こする点の数 P (int32)、f・左の拾い・右の拾い・叩く点 (float32 × M)、こする点 (float16、P × M)
拾いは端にかかる力 (render_spring.py の play と同じ混ぜ方)、叩く点・こする点は「モード値 ÷ 角周波数」。
周波数は、鍵盤の C4 での値。大きさは、ばねごとにそろえてある"""
import os, subprocess, sys
sys.path.insert(0, os.path.dirname(__file__))
import numpy as np
import coil as C

ROOT = os.path.join(os.path.dirname(__file__), "..", "..")
FMAX, MAXM = 32000.0, 1024
HIT, HIT_AXIAL, SCRAPE_AXIAL = 0.06, 0.4, 0.75
PER_TURN = {"small": 24, "medium": 24, "large": 48}


def one(name):
    r = C.analyse(name, FMAX, PER_TURN[name])
    turns = C.COILS[name][2]
    n = min(len(r["f"]), MAXM)
    f = r["f"][:n]
    ax, rad = r["ax"][:, :n], r["rad"][:, :n]
    nodes = len(ax)

    def phi(pos, axial):
        i = int(pos * (nodes - 1))
        return (axial * ax[i] + np.sqrt(1 - axial * axial) * rad[i]) / (2 * np.pi * f)

    near, far = r["ends"][0][:, :n], r["ends"][1][:, :n]
    rl = far[0] + far[1] + 0.25 * near[1]
    rr = far[0] + far[2] - 0.25 * near[2]
    P = int(0.9 * turns)
    hit = phi(HIT, HIT_AXIAL)
    scr = np.stack([phi(0.05 + 0.9 * k / (P - 1), SCRAPE_AXIAL) for k in range(P)])
    s = np.abs(hit).max(); q = max(np.abs(rl).max(), np.abs(rr).max())
    M = (n + 7) // 8 * 8
    pad = lambda x: np.pad(x, [(0, 0)] * (x.ndim - 1) + [(0, M - n)])
    print(f"{name}: {n} modes to {f[-1]:.0f} Hz, {P} coils, {r['sec']:.0f} s", flush=True)
    return (np.array([M, P], np.int32).tobytes() + b"".join(pad(x).astype(np.float32).tobytes() for x in (f, rl / q, rr / q, hit / s))
            + pad(scr / s).astype(np.float16).tobytes())


if __name__ == "__main__":
    tmp = os.path.join(C.OUT, "table_")
    if len(sys.argv) > 1:
        open(tmp + sys.argv[1], "wb").write(one(sys.argv[1]))
    else:
        os.makedirs(C.OUT, exist_ok=True)
        ps = [subprocess.Popen([sys.executable, __file__, n]) for n in C.COILS]
        if any(p.wait() for p in ps):
            raise SystemExit("failed")
        out = os.path.join(ROOT, "data", "spring")
        os.makedirs(out, exist_ok=True)
        data = b"SPR1" + np.array([len(C.COILS)], np.int32).tobytes() + b"".join(open(tmp + n, "rb").read() for n in C.COILS)
        open(os.path.join(out, "coils.bin"), "wb").write(data)
        print(len(data), "bytes")
