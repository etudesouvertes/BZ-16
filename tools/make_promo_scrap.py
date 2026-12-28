# 廃材・工業的な音の紹介動画 (2 本: ロゴあり・なし。なしの方はマークも出さず、終わりは製品名の字だけ)。曲は全部 BZ-16 を重ねて鳴らす (サンプルなし)。
# 使い方: python tools/make_promo_scrap.py <出力フォルダー> [--audio] [--solo <名前>] [--script] [--keep-audio] [--no-logo-only] [--jobs N]
#   --audio は音だけ (場面ごとの音量も表示)、--solo は 1 つの音だけ、--script は台本だけ、--keep-audio は前の音をそのまま使う
# 仕組みは make_promo.py と同じ。曲の 1 つの音を play() で書くと、画面に出している間は画面の BZ-16 も同じ音を弾く
import argparse, os, random, shutil, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
from make_promo import EXE, LOGO, TITLE, loudness, render_frames, encode

BPM = 112
B = 60 / BPM
BAR = 4 * B
OPEN = 4.5     # サウンドロゴありの始まりの長さ
SHAPE, MOD, POSITION, SCOPE, FX, ARP = 1, 2, 3, 4, 5, 6
FINAL = 32     # 最後の 1 打の小節
CARD = FINAL * BAR + 3.6  # 終わりの表題
END = CARD + 5.4
LUFS = -13.5

# 名前: (工場プリセット, 音量 dB, 変えておく設定)
TEMPO = {"arpbpm": BPM}
LAYERS = {
    "bridge": (52, 4.0, {}),
    "bundle": (45, 3.0, {"driveamount": 6, "drivetone": 4500, "drivelevel": -4}),
    "line": (73, 1.0, TEMPO),
    "kick": (14, -4.5, {"drive": "On", "driveamount": 22, "drivetone": 1800, "drivelevel": 3, "releasemute": 0.45, "tensionbend": 5}),
    "barrel": (54, 1.5, {}),
    "pipe": (55, 2.5, {}),
    "grinder": (56, 7.0, {}),
    "coil": (59, 3.0, {}),
    "sheet": (53, 8.0, {}),
    "machine": (57, -1.0, TEMPO),
    "crush": (58, 2.0, {}),
}
# 寄る場所 (x, y, 幅)
WIDE, VIEW, KNOBS, DRIVE = (0, 0, 1320), (22, 186, 915), (330, 60, 660), (20, 196, 480)


class Track:
    def __init__(self, logo):
        self.t0 = OPEN if logo else 0.0
        self.logo = logo
        self.rng = random.Random(16)
        self.ev, self.notes, self.moves, self.shows = [], [], [], []

    def at(self, t, cmd, *a):
        self.ev.append((t + self.t0, cmd, a))

    def span(self, a, b, cmd, *r):
        self.at(a, cmd, f"{b + self.t0:.4f}", *r)

    def play(self, layer, bar, beat, note, dur, vel, hit=0.0, tight=False):
        t = bar * BAR + beat * B
        if not tight and (bar, beat) != (0, 0):  # 人が叩く揺れ
            t += self.rng.uniform(0, 0.012)
            vel = max(0.05, min(1.0, vel + self.rng.uniform(-0.05, 0.05)))
        self.notes.append((layer, t, t + dur * B, note, vel))
        if hit:
            self.at(t, "hit", hit)

    def pattern(self, layer, bars, note, steps, dur=0.2, hit=0.0, every=0.25):
        """X＝1.0、1〜9＝0.1〜0.9、.＝休み。note は数か、段ごとの並び"""
        for bar in bars:
            for i, c in enumerate(steps.replace(" ", "")):
                if c != ".":
                    v = 1.0 if c == "X" else int(c) / 10
                    n = note if isinstance(note, int) else note[i % len(note)]
                    self.play(layer, bar, i * every, n, dur, v, hit if v >= 0.9 else 0)

    def show(self, layer, bar, page, a, b=None, bars=1.0, preset=True):
        """画面に出す。a → b へゆっくり寄る"""
        t, e = bar * BAR, (bar + bars) * BAR
        if preset:
            self.shows.append([layer, t, e])
            self.at(t, "preset", LAYERS[layer][0])
            for k, v in LAYERS[layer][2].items():
                self.at(t + 0.0005, "set", k, v)
        else:
            self.shows[-1][2] = e
        self.at(t + 0.001, "page", page)
        self.span(t, e, "cam", *a, *(b or a))

    def move(self, layer, bar, beat, beats, pid, name, value):
        """つまみ (beats > 0) かスイッチを、音と画面の両方で動かす"""
        t = bar * BAR + beat * B
        if beats:
            self.span(t, t + beats * B, "turn", pid, name, value)
            self.span(t, t + beats * B, "lturn", layer, pid, value)
        else:
            self.at(t, "pick", pid, f"{name} {value}")
            self.at(t, "lset", layer, pid, value)

    def cap(self, bar, big, small, beat=0.0):
        self.at(bar * BAR + beat * B, "cap", f"{big}|{small}")

    def text(self, solo=None):
        for name, (preset, gain, sets) in LAYERS.items():
            if solo and name != solo:
                gain = -200
            self.ev.append((0.0, "layer", (name, preset, gain)))
            for k, v in sets.items():
                self.ev.append((0.0001, "lset", (name, k, v)))
        for layer, a, b, n, v in self.notes:
            self.at(a, "lon", layer, n, f"{v:.3f}")
            self.at(b, "loff", layer, n)
            for name, s0, s1 in self.shows:
                if name == layer and a < s1 and b > s0:
                    self.at(max(a, s0 + 0.004), "on", n, f"{v:.3f}")
                    if b < s1 - 0.31:
                        self.at(b, "off", n)
        self.ev.sort(key=lambda e: e[0])
        lines = ["ui scope", "mute"] + [" ".join([c, f"{t:.4f}", *map(str, a)]) for t, c, a in self.ev]
        self.length = END + self.t0
        return "\n".join(lines) + f"\nend {self.length:.4f}\n"


def compose(logo):
    s = Track(logo)
    s.at(0, "look", 1)

    # 0. 橋の空洞に 1 打ずつ
    s.show("bridge", 0, SHAPE, VIEW, (120, 200, 700), 2)
    s.cap(0, "Scrap metal, computed", "No samples. Steel, springs and sheets, all solved as physics")
    s.play("bridge", 0, 0, 36, 1, 1.0, 1.0)
    s.play("bridge", 0, 3.5, 43, 1, 0.55, 0.3)
    s.play("bridge", 1, 1, 31, 1, 0.95, 0.8)
    s.play("bridge", 1, 3, 48, 1, 0.5, 0.2)

    # 1. 鉄筋の束を素のまま叩き、歪ませる
    s.show("bundle", 2, SHAPE, (60, 190, 860), (180, 196, 560), 2)
    s.cap(2, "Nineteen steel bars", "A loose bundle on two timbers, hit with a hammer")
    s.pattern("bundle", [2, 3], 43, "X..5 ..7. 9... 5.7.", 0.9, 0.7)
    s.show("bundle", 4, FX, DRIVE, (20, 196, 560), 2, preset=False)
    s.cap(4, "Now overdrive them", "Drive is built in, along with flanger, delay and reverb")
    s.pattern("bundle", [4, 5], 43, "X..5 ..7. 9... 5.7.", 0.9, 0.9)
    s.move("bundle", 4, 1.4, 0, "drive", "Drive", "On")
    s.move("bundle", 4, 2.2, 5.0, "driveamount", "Drive@70", 40)
    s.play("bridge", 5, 3.5, 31, 0.5, 0.7)

    # 2. 機械のリズム
    s.show("line", 6, ARP, (0, 180, 900), (0, 160, 960), 2)
    s.cap(6, "Build a machine", "Hold one key: a 32-step arpeggiator stamps out the rhythm")
    s.play("line", 6, 0, 48, 4 * 12 - 0.1, 0.95, tight=True)
    for b in range(6, 18):
        s.at(b * BAR, "hit", 0.4)
    s.show("line", 8, SHAPE, VIEW, (160, 205, 620), 2, preset=False)
    s.pattern("kick", range(8, 18), 36, "X... ..8. X... ....", 0.6, 0.6)
    s.pattern("kick", [9, 13, 17], 36, ".... .... .... ..68", 0.4)

    # 3. ドラム缶
    s.show("barrel", 10, SHAPE, (22, 186, 915), (22, 230, 520), 4)
    s.cap(10, "Beat an oil barrel", "The bent lid of a steel drum, struck with wood")
    lid = [48, 48, 43, 48, 55, 48, 43, 48, 48, 50, 43, 48, 55, 43, 43, 41]
    s.pattern("barrel", [10, 12], lid, "X.6X .67. X.6X .X78", 0.3, 0.5)
    s.pattern("barrel", [11, 13], lid, "X.6X .67. 9797 XXXX", 0.3, 0.5)

    # 4. 鉄のパイプ (3 拍子ぶんの並びを 4 拍子にずらして重ねる)
    s.show("pipe", 14, SHAPE, (22, 180, 700), (22, 215, 460), 2)
    s.cap(14, "Swing an iron pipe", "Low keys are girders, high keys are pipes")
    for i in range(0, 64, 3):
        n = [60, 67, 53, 72, 59][(i // 3) % 5]
        s.play("pipe", 14, i * 0.25, n, 0.4, [1.0, 0.65, 0.85, 0.6, 0.75][(i // 3) % 5], 0.45 if (i // 3) % 5 == 0 else 0)
    s.show("pipe", 16, SCOPE, WIDE, (0, 170, 960), 2)
    s.pattern("barrel", range(14, 18), lid, "X... .6.. X... .6.8", 0.3)

    # 5. 削る音と、バネを引きずる音。拍は鼓動だけ
    s.show("grinder", 18, FX, (20, 196, 700), (20, 196, 620), 1)
    s.cap(18, "Hold a key: a grinder", "The same steel bundle, shaken ten times a second")
    s.play("grinder", 18, 0, 45, 6, 1.0, 1.0)
    s.show("grinder", 19, SCOPE, WIDE, (0, 190, 900), 1, preset=False)
    s.play("grinder", 19, 2.5, 52, 1.4, 1.0, 0.6)
    s.show("coil", 20, SHAPE, (22, 186, 915), (300, 196, 620), 2)
    s.cap(20, "Drag a rod along a spring", "Every turn of the coil is a small collision")
    s.play("coil", 20, 0, 43, 3.6, 1.0, 0.5)
    s.play("coil", 21, 0, 50, 1.9, 1.0, 0.5)
    s.pattern("kick", range(18, 21), 36, "X... .... X... ....", 0.6)
    s.play("kick", 21, 0, 36, 0.5, 1.0)

    # 6. 黒い間のあと、大きな板を 1 打
    s.span(21.5 * BAR, 22 * BAR, "black")
    s.cap(21.5, "", "")
    s.show("sheet", 22, SHAPE, (22, 186, 915), (10, 190, 640), 2)
    s.cap(22, "Hit a sheet until it breaks up", "Two meters across. The sound swells after the blow")
    s.play("sheet", 22, 0, 36, 7.0, 1.0, 1.0)
    s.pattern("machine", [23], 48, ".... .... .... 5.7.", 0.15)
    s.pattern("kick", [23], 36, ".... .... 6.7. 8.9X", 0.3)

    # 7. 全部を重ねる。1 拍〜2 拍ごとに画面を切り替える
    s.cap(24, "All of it, at once", "Eleven layers of BZ-16. Still no samples")
    full = range(24, FINAL)
    s.at(24 * BAR - 0.2, "lgain", "bundle", LAYERS["bundle"][1] - 7)
    s.play("line", 24, 0, 48, 4 * 8 - 0.1, 1.0, tight=True)
    s.pattern("kick", full, 36, "X..X ..8. X..7 ..X.", 0.5, 0.5)
    s.pattern("bundle", full, 43, "X... .... X... ....", 0.9)
    s.pattern("barrel", [24, 26, 28, 30], lid, "X.6X .67. X.6X .X78", 0.3)
    s.pattern("barrel", [25, 27, 29, 31], lid, "X.6X .67. 9797 XXXX", 0.3)
    s.pattern("machine", range(26, FINAL), 55, "..7. ..7. ..7. ..75", 0.15)
    for i in range(0, 128, 3):
        if i >= 32:
            s.play("pipe", 24, i * 0.25, [60, 67, 53, 72, 59][(i // 3) % 5], 0.4, [0.95, 0.6, 0.8, 0.6, 0.7][(i // 3) % 5])
    for b in (24, 28):
        s.play("sheet", b, 0, 36, 5.0, 0.95, 1.0)
    for b, n in ((25, 48), (27, 46), (29, 48), (31, 43)):
        s.play("coil", b, 0, n, 3.0, 0.9)
    for b, n in ((28, 36), (30, 34)):
        s.play("crush", b, 0, n, 7.5, 0.9)
    for b in (27, 31):
        s.play("grinder", b, 2, 45, 1.9, 1.0)
    for b in (26, 30):
        s.play("bridge", b, 0, 31, 1, 0.9)
    cuts = [("sheet", 24, 1, SHAPE, (22, 186, 915)), ("bundle", 25, .5, SHAPE, (180, 196, 560)), ("coil", 25.5, .5, SHAPE, (22, 186, 700)),
            ("line", 26, .5, ARP, (0, 180, 900)), ("barrel", 26.5, .5, SHAPE, (22, 230, 520)), ("pipe", 27, .5, SHAPE, (22, 215, 460)), ("grinder", 27.5, .5, FX, (20, 196, 620)),
            ("sheet", 28, .5, SHAPE, (10, 190, 640)), ("crush", 28.5, .5, SCOPE, WIDE), ("barrel", 29, .25, SHAPE, (22, 186, 915)), ("pipe", 29.25, .25, SCOPE, (0, 170, 960)),
            ("bundle", 29.5, .25, SHAPE, VIEW), ("coil", 29.75, .25, SHAPE, (300, 196, 620)),
            ("crush", 30, .25, SHAPE, (22, 180, 700)), ("line", 30.25, .25, SHAPE, (160, 205, 620)), ("barrel", 30.5, .25, SHAPE, (22, 230, 520)), ("pipe", 30.75, .25, SHAPE, (22, 215, 460)),
            ("coil", 31, .25, SHAPE, (22, 186, 700)), ("line", 31.25, .25, ARP, (0, 180, 900)), ("grinder", 31.5, .25, SCOPE, WIDE), ("barrel", 31.75, .25, SHAPE, (22, 230, 520))]
    for layer, bar, n, page, cam in cuts:
        s.show(layer, bar, page, cam, (cam[0] + cam[2] * .02, cam[1] + cam[2] * .01, cam[2] * .95), n)

    # 8. 最後の 1 打を響かせて表題へ
    s.show("sheet", FINAL, SCOPE, WIDE, (0, 60, 1190), (END - FINAL * BAR) / BAR)
    s.at(FINAL * BAR + 0.002, "scope3d", 1)
    s.cap(FINAL, "76 factory presets, 9 of them pure scrap", "VST3 and Standalone for Windows. Free and open source")
    s.play("sheet", FINAL, 0, 36, 14, 1.0, 1.0, tight=True)
    s.play("bridge", FINAL, 0, 31, 1, 1.0, tight=True)
    s.play("kick", FINAL, 0, 36, 1, 1.0, tight=True)
    s.play("bundle", FINAL, 0, 36, 1, 1.0, tight=True)
    s.span(CARD, END - 0.1, "ending" if logo else "title", TITLE)
    if logo:  # サウンドロゴの前に余韻を下げる
        for name in LAYERS:
            s.at(CARD - 0.6, "lgain", name, -80)
        s.at(CARD + 0.2, "sting", STING)
        s.ev += [(0.0, "logo", (f"{OPEN:.4f}", TITLE)), (0.9, "sting", (STING,))]
        s.ev += [(0.0, "preset", (52,)), (0.001, "page", (SHAPE,)), (0.0, "look", (1,)), (0.0, "cam", (f"{OPEN:.4f}", *VIEW, *VIEW))]
    else:
        for i in range(10):  # 余韻を表題の終わりまでに消す
            for name in LAYERS:
                s.at(CARD + 2.5 + i * 0.27, "lgain", name, LAYERS[name][1] - (i + 1) ** 1.6)
        for name in LAYERS:
            s.at(END - 0.25, "lgain", name, -90)
    return s


STING = "10.5" + LOGO[LOGO.index(" "):]  # 仕上がりの音量を紹介動画のロゴにそろえる
SECTIONS = [("bridge", 0, 2), ("bundle", 2, 2), ("drive", 4, 2), ("line", 6, 4), ("barrel", 10, 4), ("pipe", 14, 4), ("grinder", 18, 2), ("coil", 20, 1.5), ("sheet", 22, 2), ("all", 24, 8), ("final", 32, 1.6)]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out")
    ap.add_argument("--ffmpeg", default=os.environ.get("FFMPEG") or shutil.which("ffmpeg"))
    ap.add_argument("--audio", action="store_true")
    ap.add_argument("--script", action="store_true")
    ap.add_argument("--keep-audio", action="store_true")
    ap.add_argument("--solo")
    ap.add_argument("--no-logo-only", action="store_true")
    ap.add_argument("--jobs", type=int, default=max(1, min(10, (os.cpu_count() or 2) // 3)))
    a = ap.parse_args()
    if not a.ffmpeg:
        sys.exit("ffmpeg not found (--ffmpeg)")
    made = []
    for logo, name in ((False, "BZ-16_scrap_no-logo"), (True, "BZ-16_scrap_logo")):
        s = compose(logo)
        out = os.path.join(os.path.abspath(a.out), "work_" + ("logo" if logo else "no-logo") + (f"_{a.solo}" if a.solo else ""))
        os.makedirs(out, exist_ok=True)
        text, path = s.text(a.solo), os.path.join(out, "script.txt")
        with open(path, "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
        made.append((s, name, out, text, path))
        if a.solo or a.no_logo_only:
            break
    if a.script:
        return
    with ThreadPoolExecutor(2) as ex:
        if not a.keep_audio and any(ex.map(lambda m: subprocess.run([EXE, m[4], m[2], "audio"]).returncode, made)):
            sys.exit("BZ16_PromoRender failed")
    # 2 本の本編が同じ音量になるよう、倍率はロゴなしの本編で決める
    wav = os.path.join(made[0][2], "audio.wav")
    gain = LUFS - float(loudness(a.ffmpeg, wav, 0, CARD)[0])
    if a.audio:
        for name, bar, n in SECTIONS:
            print("%-8s %5.1f s  I %6s  M %6.1f LUFS  peak %s" % (name, bar * BAR, *loudness(a.ffmpeg, wav, bar * BAR, n * BAR)))
        print(f"gain {gain:+.1f} dB")
        return
    for s, name, out, text, path in made:
        if s.logo:  # 本編の絵はロゴなしと同じ。始まりと終わりの表題だけを描き、残りはずらして使う
            n, card = round(OPEN * 30), int(CARD * 30)
            render_frames(path, text, out, OPEN, a.jobs)
            render_frames(path, text, out, s.length, a.jobs, start=(card + n) / 30)
            src, dst = os.path.join(made[0][2], "frames"), os.path.join(out, "frames")
            for f in os.listdir(src):
                if int(f[:5]) >= card:
                    continue
                os.link(os.path.join(src, f), os.path.join(dst, "%05d.jpg" % (int(f[:5]) + n)))
        else:
            render_frames(path, text, out, s.length, a.jobs)

    def finish(m):
        s, name, out, _, _ = m
        mp4 = os.path.join(os.path.abspath(a.out), name + ".mp4")
        encode(a.ffmpeg, out, os.path.join(out, "audio.wav"), mp4, s.length, gain, "acompressor=threshold=0.35:ratio=2.5:attack=8:release=120:knee=4,")
        print(f"{mp4}  ({s.length:.1f} s, {os.path.getsize(mp4) / 1e6:.1f} MB, audio {gain:+.1f} dB)")

    with ThreadPoolExecutor(2) as ex:
        list(ex.map(finish, made))


if __name__ == "__main__":
    main()
