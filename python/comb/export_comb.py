"""C++ 用の表 cpp/src/CombTable.h を書き出す: 歯のモード (おもり 33 段) と箱の共鳴 5 種類。使い方: python export_comb.py"""
from pathlib import Path

import numpy as np

import render_comb as R
from tooth import modes

STEPS, TIP_MAX = 33, 8.0
OUT = Path(__file__).resolve().parents[2] / "cpp" / "src" / "CombTable.h"


def resonances(b):
    """render_comb.box_ir と同じ乱数・同じ共鳴 (周波数, 減衰 1/s, 左, 右)"""
    rng = np.random.default_rng(b.seed)
    f = b.low * (1 + np.arange(b.count) * 0.55) ** 1.25 * np.exp(rng.normal(0, 0.05, b.count))
    rows = []
    for fi in f[f < 14000]:
        q = b.q * rng.uniform(0.6, 1.5)
        g = rng.normal() + np.sign(rng.normal()) * 0.6
        side = rng.normal(0, b.width)
        a = 2 * np.pi * fi / q / np.sqrt(1 + (fi / b.bright) ** 2) * g
        rows.append((fi, np.pi * fi / q, a * (1 + side), a * (1 - side)))
    return np.array(rows)


def level(b, r):
    """250〜3000 Hz の応答の大きさの平均 (箱どうしの音量をそろえる)"""
    f = np.geomspace(250, 3000, 400)[:, None]
    w, w0, s = 2 * np.pi * f, 2 * np.pi * r[:, 0], r[:, 1]
    h = w0 / (w0**2 + s**2 - w**2 + 2j * s * w)
    return np.sqrt(np.mean([abs(b.direct + h @ r[:, c]) ** 2 for c in (2, 3)]))


def num(v):
    return np.format_float_positional(np.float32(v), unique=True, trim="0") + "f"


boxes = [("HandCrank", R.TINY, 1.3, 0.10), ("Tabletop", R.TABLE, 1.3, 0.10), ("WoodenBox", R.WOOD, 2.8, 0.16), ("Grand", R.GRAND, 4.5, 0.22)]
o = ["// python/comb/export_comb.py が作る (手で直さない)", "// オルゴールの歯のモードと、箱の共鳴", "#pragma once", "", "namespace bz16 {", "",
     f"constexpr int kCombModes = 8, kCombSteps = {STEPS};",
     f"constexpr float kCombTipMax = {num(TIP_MAX)};  // 段 i のおもり = kCombTipMax (i / (kCombSteps - 1))² (歯の重さに対する比)"]
tab = [modes(TIP_MAX * (i / (STEPS - 1)) ** 2) for i in range(STEPS)]
for name, note, rows in (("kCombRatio", "最低モードとの周波数の比", [t[0] for t in tab]),
                         ("kCombForce", "先端を弾いたときに支えにかかる力 φ(1)Γ", [t[1] * t[2] for t in tab])):
    o += [f"// {note}", f"constexpr float {name}[kCombSteps][kCombModes] = {{"] + ["    {" + ", ".join(map(num, r)) + "}," for r in rows] + ["};"]
o += ["", "struct CombRes { float f, sigma, l, r; };  // 共鳴: 周波数 (Hz)、減衰 (1/s)、左右の大きさ (1/s)",
      "struct CombBox { const char* name; const CombRes* res; int count; float direct, gain, t60, release; };  // t60: C5 の歯の長さ (秒)、release: ピンが放す時間 (秒)"]
rows = []
for name, b, t60, rel in boxes:
    r = resonances(b)
    o += [f"constexpr CombRes kCombRes{name}[] = {{"] + ["    {" + ", ".join(map(num, x)) + "}," for x in r] + ["};"]
    label = {"HandCrank": "Hand crank", "WoodenBox": "Wooden"}.get(name, name)
    rows.append(f'    {{"{label}", kCombRes{name}, {len(r)}, {num(b.direct)}, {num(1 / level(b, r))}, {num(t60)}, {num(rel * 1e-3)}}},')
o += ["constexpr CombBox kCombBoxes[] = {"] + rows + ['    {"Teeth only", nullptr, 0, 1.0f, 1.0f, 2.0f, 0.0001f},', "};",
      "constexpr int kNumCombBoxes = 5;", "", "}  // namespace bz16", ""]
OUT.write_text("\n".join(o), encoding="utf-8")
print(OUT, len("\n".join(o)) // 1024, "KB", rows)
