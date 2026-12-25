"""オルゴールの試聴用の音 → out/comb/ (約 1 分以内)。使い方: python render_comb.py [full]  (full: 1 番を通して 5 種類)

歯 (tooth.py) をピンが持ち上げて放す → 支えにかかる力 → 箱 (共鳴の集まり) → 左右の音。
放すのに時間がかかる分 (rel 秒) だけ高いモードが弱くなる。箱の値・減衰・ピンの音は耳で決める仮の値。
"""
import sys
from concurrent.futures import ProcessPoolExecutor
from dataclasses import dataclass
from pathlib import Path

import numpy as np
from scipy.io import wavfile
from scipy.signal import butter, fftconvolve, sosfilt

from tooth import modes

SR = 48000
OUT = Path(__file__).resolve().parents[2] / "out" / "comb"


@dataclass(frozen=True)
class Box:
    low: float = 300       # いちばん低い共鳴 (Hz)
    count: int = 60
    q: float = 25
    direct: float = 0.3    # 歯から直接聞こえる分
    bright: float = 4000   # これより上は弱くなる
    width: float = 0.5     # 左右の違い
    seed: int = 1


@dataclass(frozen=True)
class Comb:
    box: Box | None = None
    t60: float = 2.0       # C5 の長さ (秒)
    rel: float = 0.15e-3   # 放すのにかかる時間
    pin: float = 0.0       # ピンが触れる音
    tip: float = 0.0       # おもり (C5 の歯)。低い歯ほど重くする
    teeth: int = 1         # 1 音に使う歯の数 (2 = 2 枚の櫛)
    detune: float = 0.0    # 歯どうしのずれ (セント)
    strike: float = 0.0    # 0 で弾く。> 0 ならその秒数の力で叩く


def tooth(c: Comb, note, vel, dur, cents, cut):
    """1 本の歯が支えを押す力。cut: 同じ歯に次のピンが触れて止まる時刻"""
    f0 = 440 * 2 ** ((note - 69 + cents / 100) / 12)
    tip = round(c.tip * 2 ** ((72 - note) / 12), 2)
    ratio, end, gamma, _ = modes(tip)
    t = np.arange(int(dur * SR)) / SR
    y = np.zeros_like(t)
    for r, e, g in zip(ratio, end, gamma):
        f = f0 * r
        if f > 18000:
            break
        s = 6.91 / c.t60 * (0.6 * (f0 / 523) ** 0.5 + 0.4 * (f / 523))
        if c.strike:   # 叩く: 速さ φ·∫F → 力 ω²q は ω 倍
            x = f * c.strike
            a = e * g * r * abs(np.cos(np.pi * x) / (1 - (2 * x) ** 2 + 1e-9)) * 0.7
            wave = np.sin(2 * np.pi * f * t)
        else:          # 弾く: 先の静かなたわみ φF/ω² から始まる → 力 ω²q は φ·Γ
            x = f * c.rel
            a = e * g * abs(np.sinc(x) / (1 - x * x + 1e-9))
            wave = np.cos(2 * np.pi * f * t)
        y += a * wave * np.exp(-s * t)
    y *= np.minimum(1, t / max(c.rel, 0.05e-3)) * vel
    if cut < dur:
        y *= np.exp(-np.maximum(0, t - cut) / 0.004)
    y[-500:] *= np.linspace(1, 0, 500)
    return y


def box_ir(b: Box):
    """箱の応答 (左右)。低い所はまばらな共鳴、上ほど密"""
    rng = np.random.default_rng(b.seed)
    f = b.low * (1 + np.arange(b.count) * 0.55) ** 1.25 * np.exp(rng.normal(0, 0.05, b.count))
    f = f[f < 14000]
    t = np.arange(int(0.4 * SR)) / SR
    ir = np.zeros((len(t), 2))
    for fi in f:
        q = b.q * rng.uniform(0.6, 1.5)
        g = rng.normal() + np.sign(rng.normal()) * 0.6
        side = rng.normal(0, b.width)
        a = 2 * np.pi * fi / q / np.sqrt(1 + (fi / b.bright) ** 2)   # 山の高さをそろえる
        w = a * np.sin(2 * np.pi * fi * t) * np.exp(-np.pi * fi / q * t)
        ir += w[:, None] * g * np.array([1 + side, 1 - side])
    ir /= SR
    ir[0] += b.direct
    return ir


def click(rng, vel):
    """ピンが歯に触れる「チッ」。放す約 25ms 前"""
    n = int(0.006 * SR)
    x = rng.normal(size=n) * np.exp(-np.arange(n) / (0.0011 * SR))
    return sosfilt(butter(2, [2500, 9000], "band", fs=SR, output="sos"), x) * vel


def render(c: Comb, notes, tail=4.0):
    rng = np.random.default_rng(3)
    total = int((max(n[0] for n in notes) + tail) * SR)
    x = np.zeros((total, 2))
    lead = 0.05
    for i, (t0, note, vel) in enumerate(notes):
        nxt = min((n[0] for n in notes if n[1] == note and n[0] > t0 + 1e-3), default=1e9) - t0
        for k in range(c.teeth):
            cents = c.detune * (k - (c.teeth - 1) / 2)
            y = tooth(c, note, vel, min(tail - lead, total / SR - t0 - lead - 0.01), cents, nxt - 0.025)
            at = int((t0 + lead + k * 0.004) * SR)
            pan = 0.5 + (0.3 * (k * 2 - 1) if c.teeth == 2 else 0) + (note - 72) / 200
            x[at:at + len(y)] += y[:, None] * np.sqrt([1 - pan, pan]) / c.teeth**0.5
        if c.pin:
            z = click(rng, c.pin * (0.6 + 0.4 * rng.random()))
            at = int((t0 + lead - 0.025) * SR)
            x[at:at + len(z)] += z[:, None]
    if c.box:
        ir = box_ir(c.box)
        mid, side = x.mean(1), (x[:, 0] - x[:, 1]) / 2
        x = np.stack([fftconvolve(mid, ir[:, 0])[:total] + 0.7 * side, fftconvolve(mid, ir[:, 1])[:total] - 0.7 * side], 1)
    return x


def loud(x):
    """K 特性で重みづけた、いちばん大きい 400ms の RMS (おおまか)"""
    y = sosfilt(butter(1, 1500, "high", fs=SR, output="sos"), x, axis=0) * 0.6 + x
    c = np.cumsum((y**2).sum(1))
    e = (c[19200:] - c[:-19200])[::480] / 19200
    return np.sqrt(np.mean(np.sort(e)[-max(1, len(e) // 4):]))


def save(name, x):
    x = sosfilt(butter(2, 60, "high", fs=SR, output="sos"), x, axis=0)
    x *= 0.09 / loud(x)
    pk = np.abs(x).max()
    if pk > 0.89:
        x *= 0.89 / pk
    wavfile.write(OUT / f"{name}.wav", SR, (x * 32767).astype(np.int16))
    print(f"{name:34s} {len(x) / SR:5.1f} s  peak {20 * np.log10(min(pk, 0.89)):6.1f} dBFS")


# きよしこの夜 (F. Gruber、1818)。(拍, 音, 長さ) ハ長調、3/4
G, A, B, C, D, E, F = 67, 69, 71, 72, 74, 76, 77
MEL = [(0, G, 1.5), (1.5, A, .5), (2, G, 1), (3, E - 12, 3), (6, G, 1.5), (7.5, A, .5), (8, G, 1), (9, E - 12, 3),
       (12, D, 2), (14, D, 1), (15, B, 3), (18, C, 2), (20, C, 1), (21, G, 3),
       (24, A, 2), (26, A, 1), (27, C, 1.5), (28.5, B, .5), (29, A, 1), (30, G, 1.5), (31.5, A, .5), (32, G, 1), (33, E - 12, 3),
       (36, A, 2), (38, A, 1), (39, C, 1.5), (40.5, B, .5), (41, A, 1), (42, G, 1.5), (43.5, A, .5), (44, G, 1), (45, E - 12, 3),
       (48, D, 2), (50, D, 1), (51, F, 1.5), (52.5, D, .5), (53, B, 1), (54, C, 3), (57, E, 3),
       (60, C, 1), (61, G, 1), (62, E - 12, 1), (63, G, 1.5), (64.5, F - 12, .5), (65, D - 12, 1), (66, C - 12, 6)]
CH = "C C C C G G C C F F C C F F C C G G C C C G C C".split()


def clock(b, beat, bars):
    """拍 → 秒。終わりの 3 小節でだんだん遅くする (短い版ではしない)"""
    late = max(0.0, b - (bars * 3 - 9)) if bars == 24 else 0.0
    return beat * (b + 0.035 * late**2)

TONES = {"C": (48, 52, 55), "G": (43, 50, 53), "F": (41, 48, 57)}


def simple(beat=0.62, up=12, bars=12):
    """小さな手回し: 高い旋律と、まばらな伴奏"""
    rng = np.random.default_rng(5)
    n = [(b, m + up, 0.9) for b, m, _ in MEL if b < bars * 3]
    for i, ch in enumerate(CH[:bars]):
        a, b, c = TONES[ch]
        n += [(i * 3, a + 24, .55), (i * 3 + 1, b + 24, .45), (i * 3 + 2, c + 24, .45)]
    # 手で回すので、速さが少し揺れる
    return sorted((clock(b, beat, bars) + 0.02 * np.sin(b * 1.7) + rng.normal(0, .004), int(m), v) for b, m, v in n)


def rich(beat=0.72, up=12, bars=12):
    """豪華: 低音、分散和音、旋律のオクターブと和音のころがし、合間の高い飾り"""
    rng = np.random.default_rng(6)
    n = []
    for b, m, d in MEL:
        if b >= bars * 3:
            break
        n += [(b, m + up, 1.0), (b + .03, m + up + 12, .5)]
        if 2 <= d < 6:
            pc = CH[int(b // 3)]
            hi = [t + 36 + o for o in (0, 12) for t in TONES[pc]]
            n += [(b + 1 + j * .16, h, .28 + .02 * j) for j, h in enumerate(hi)]
    for i, ch in enumerate(CH[:bars]):
        a, b, c = TONES[ch]
        n += [(i * 3, a, .8), (i * 3 + .02, a - 12 if a > 45 else a + 12, .5)]
        for j, t in enumerate((b, c, a + 12, b + 12, c + 12)):
            n.append((i * 3 + .5 + j * .5, t, .42))
    end = bars * 3
    if bars == 24:   # 前奏 4 小節: 高い分散和音が下りてくる
        n = [(b + 12, m, v) for b, m, v in n]
        for i, ch in enumerate(("C", "F", "G", "C")):
            a, b, c = TONES[ch]
            n += [(i * 3, a, .6)] + [(i * 3 + j * .5, t + 36 - 12 * (j // 3), .5 - .04 * j) for j, t in enumerate((c, b, a) * 2)]
        end += 12
        bars += 4
    n += [(end + j * .09, t, .6) for j, t in enumerate((36, 48, 55, 60, 64, 67, 72, 76, 79, 84, 88, 91, 96))]
    return sorted((beat * (b + (0.03 * max(0.0, b - 75) ** 2 if bars == 28 else 0)) + rng.normal(0, .003), int(m), v) for b, m, v in n)


# seed は、音ごとの大きさのむらが小さいものを 60 個から選んだ
TINY = Box(low=700, count=30, q=14, direct=0.5, bright=6000, width=0.15, seed=0)
TABLE = Box(low=260, count=50, q=16, direct=0.35, bright=3500, width=0.3, seed=47)
WOOD = Box(low=190, count=70, q=28, direct=0.25, bright=3500, width=0.5, seed=35)
GRAND = Box(low=95, count=110, q=22, direct=0.2, bright=3000, width=1.6, seed=10516)  # 左右を足しても基音が残り、音ごとのむらも小さい並び (元の 0.8・47 は B3〜D4 が逆相だった)



def jobs():
    s, r = simple(), rich()
    hand = dict(t60=1.3, rel=0.10e-3, tip=0.1)
    big = dict(t60=4.5, rel=0.22e-3, tip=0.35, teeth=2, detune=5)
    ph = [(i * .45, m, .9) for i, m in enumerate((60, 67, 72, 76, 79, 84, 88, 91))]
    gap = np.zeros((SR // 3, 2))
    base = dict(box=WOOD, t60=2.8, rel=0.16e-3)
    join = lambda cs: np.concatenate([np.r_[render(c, ph, 3), gap] for c in cs])
    return {
        "1_teeth_only": lambda: render(Comb(**hand), s),
        "2_hand_crank_bare": lambda: render(Comb(TINY, pin=0.5, **hand), s),
        "3_hand_crank_on_table": lambda: render(Comb(TABLE, pin=0.4, **hand), s),
        "4_wooden_box": lambda: render(Comb(WOOD, t60=2.8, rel=0.16e-3, tip=0.2, pin=0.12), s),
        "5_grand_one_comb": lambda: render(Comb(GRAND, pin=0.05, **(big | dict(teeth=1))), r, 6),
        "6_grand_two_combs": lambda: render(Comb(GRAND, pin=0.05, **big), r, 6),
        # 部品ごとの違い (同じ短いフレーズ)
        "7_tip_weight_0_025_1": lambda: join([Comb(tip=t, **base) for t in (0, .25, 1)]),
        "8_pluck_then_strike": lambda: join([Comb(tip=.2, strike=k, **base) for k in (0, .5e-3)]),
    }


def full():
    """1 番を通して (24 小節)"""
    s, r = simple(bars=24), rich(bars=24)
    hand = dict(t60=1.3, rel=0.10e-3, tip=0.1)
    big = dict(t60=4.5, rel=0.22e-3, tip=0.35, pin=0.05, detune=5)
    return {
        "full_1_hand_crank_bare": lambda: render(Comb(TINY, pin=0.5, **hand), s),
        "full_2_hand_crank_on_table": lambda: render(Comb(TABLE, pin=0.4, **hand), s),
        "full_3_wooden_box": lambda: render(Comb(WOOD, t60=2.8, rel=0.16e-3, tip=0.2, pin=0.12), s, 5),
        "full_4_grand_one_comb": lambda: render(Comb(GRAND, **big), r, 7),
        "full_5_grand_two_combs": lambda: render(Comb(GRAND, teeth=2, **big), r, 7),
    }


def run(name):
    save(name, (full() if name.startswith("full") else jobs())[name]())


if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    with ProcessPoolExecutor(4) as ex:
        list(ex.map(run, full() if "full" in sys.argv else jobs()))
