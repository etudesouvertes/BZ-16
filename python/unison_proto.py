# ユニゾンの試作 (2026-12-15): 3 声を左・中・右に重ねて、ずらし方を比べる。
# 各声は presetcheck で書き出す (音程は BZ_SR、形・位置は BZ_FXP で上書き)。音量は 1 声の RMS にそろえる。
# 使い方: python python/unison_proto.py   → out/unison/<プリセット>_<番号 ずらし方>.wav
import glob, json, os, subprocess, tempfile
import numpy as np
from scipy.io import wavfile

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = os.path.join(REPO, "cpp/build/Release/presetcheck.exe")
OUT = os.path.join(REPO, "out/unison")
PRESETS = [2, 10, 15, 34]   # マレット・弓・フィードバック・音叉
PAN = [(1.0, 0.35), (0.75, 0.75), (0.35, 1.0)]   # 左・中・右
SR = 48000


def render(preset, cents, fxp, tag):
    d = tempfile.mkdtemp()
    dst = os.path.join(d, "v.bz16")
    with open(preset, encoding="utf-8") as f, open(dst, "w", encoding="utf-8") as g:
        g.write(f.read())
    env = dict(os.environ)
    env.pop("BZ_SCRIPT", None)
    if cents:
        env["BZ_SR"] = str(SR / 2 ** (cents / 1200))
    if fxp:
        env["BZ_FXP"] = fxp
    subprocess.run([EXE, os.path.join(REPO, "data"), d, dst], env=env, cwd=REPO, capture_output=True, check=False)
    _, x = wavfile.read(os.path.join(d, "v.wav"))
    return x.astype(np.float64) / 32768


def params(preset):
    with open(preset, encoding="utf-8") as f:
        return json.load(f)["params"]


def variants(p):
    bow = p["exciter"] != "Mallet"
    sh = p["shape"]
    d = 0.08
    shapes = [sh - d, sh, sh + d] if sh >= d else [sh, sh + d, sh + 2 * d]
    bx, by = (11.2, 3.0) if bow else (6.0, 3.5)
    key = ("bowx", "bowy") if bow else ("strikex", "strikey")
    pos = [(bx - 1.5, by + 1.0), (bx, by), (bx + 1.5, by - 1.0)]
    small = [(bx - 1.0, by + 0.7), (bx, by), (bx + 1.0, by - 0.7)]
    s5 = [sh - 0.05, sh, sh + 0.05] if sh >= 0.05 else [sh, sh + 0.05, sh + 0.1]
    return [
        ("1 dry", [(0, "")]),
        ("2 detune", [(-7, ""), (0, ""), (7, "")]),
        ("3 shape", [(0, f'"shape": {s}') for s in shapes]),
        ("4 position", [(0, f'"{key[0]}": {x}, "{key[1]}": {y}') for x, y in pos]),
        ("5 all", [(c, f'"shape": {s}, "{key[0]}": {x}, "{key[1]}": {y}') for c, s, (x, y) in zip((-5, 0, 5), s5, small)]),
    ]


for num in PRESETS:
    preset = glob.glob(os.path.join(REPO, f"presets/factory/{num:02d} *.bz16"))[0]
    name = os.path.basename(preset)[:-5]
    ref = None
    for tag, voices in variants(params(preset)):
        xs = [render(preset, c, f, tag) for c, f in voices]
        n = min(len(x) for x in xs)
        if len(xs) == 1:
            y = xs[0][:n]
        else:
            y = np.zeros((n, 2))
            for x, (gl, gr) in zip(xs, PAN):
                y[:, 0] += gl * x[:n, 0] + (1 - gl) * 0.5 * x[:n, 1]
                y[:, 1] += gr * x[:n, 1] + (1 - gr) * 0.5 * x[:n, 0]
        rms = np.sqrt((y ** 2).mean())
        if ref is None:
            ref = rms
        y *= ref / rms
        pk = np.abs(y).max()
        if pk > 0.99:
            y *= 0.99 / pk
        wavfile.write(os.path.join(OUT, f"{name}_{tag}.wav"), SR, (y * 32767).astype(np.int16))
        print(f"{name:32s} {tag:12s} peak {20 * np.log10(np.abs(y).max()):6.1f} dBFS")
