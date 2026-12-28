# BZ-16 の紹介動画を作る: 台本を書き、BZ16_PromoRender で本物の音源と画面を書き出し、ffmpeg で MP4 にまとめる。
# 使い方: python tools/make_promo.py <出力フォルダー> [--audio] [--stills N] [--jobs N] [--ffmpeg <ffmpeg.exe>]
#   --audio は音だけ (場面ごとの音量も表示)、--stills N は N コマごとの静止画だけ
# 長さは X の無料アカウントの上限 (140 秒) に収める
import argparse, math, os, re, shutil, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = os.path.join(ROOT, "build", "BZ16_PromoRender_artefacts", "Release", "BZ16_PromoRender.exe")
LIMIT = 139.5
B = 60 / 112  # 1 拍 (テンポ 112)
TITLE = "BZ-16|Physical Modeling Percussion Synthesizer"
LOGO = "8.0 9 69 0.8"  # サウンドロゴ: 音量・プリセット (Steel Bell)・A4・強さ


class Script:
    def __init__(self):
        self.ev, self.t, self.marks = [], 0.0, []

    def at(self, dt, cmd, *a):
        """場面の始めから dt 秒の命令"""
        t = self.t + dt
        self.ev.append((t, " ".join([cmd, f"{t:.4f}", *map(str, a)])))

    def span(self, a, b, cmd, *r):
        self.at(a, cmd, f"{self.t + b:.4f}", *r)

    def note(self, dt, n, dur, vel=0.8):
        self.at(dt, "on", n, vel)
        self.at(dt + dur, "off", n)

    def chord(self, dt, ns, dur, vel=0.7, strum=0.0):
        for i, n in enumerate(ns):
            self.note(dt + i * strum, n, dur - i * strum, vel)

    def cap(self, dt, big, small):
        self.at(dt, "cap", f"{big}|{small}")

    def scene(self, name, length, preset=None, page=None, gain=0.0):
        self.marks.append((name, self.t, length))
        if preset:
            self.at(0, "preset", preset)
        self.at(0.001, "gain", gain)
        if page:
            self.at(0.002, "page", page)
        self.next = self.t + length

    def done(self):
        self.t = self.next


SHAPE, MOD, POSITION, SCOPE, FX, ARP = 1, 2, 3, 4, 5, 6


def script():
    s = Script()
    # 始まり: マークの青い点 (0.9 秒) にサウンドロゴ。溶けた後の画面を先に用意しておく
    s.scene("logo", 4.5, preset=1, page=POSITION)
    s.span(0, 4.5, "logo", TITLE)
    s.at(0.9, "sting", LOGO)
    s.done()

    # 1. 叩く。打点を動かすと音色が変わる
    s.scene("strike", 8.5, gain=0)
    s.cap(0, "Strike a metal plate", "The sound is computed from physics. No samples.")
    s.note(0.2, 60, 1.0, 0.85)
    s.note(1.3, 60, 1.0, 0.85)
    s.cap(2.4, "Where you strike changes the tone", "Drag the point across the plate")
    s.span(2.6, 3.3, "drag", 227, 296, 170, 331)
    s.note(3.4, 60, 0.9, 0.85)
    s.note(4.2, 60, 0.9, 0.85)
    s.span(5.0, 5.8, "drag", 170, 331, 270, 234)
    s.note(5.9, 60, 1.0, 0.85)
    s.note(6.7, 60, 1.4, 0.85)
    s.done()

    # 2. 鳴らしたまま曲げる
    s.scene("bend", 11.5, preset=10, page=POSITION, gain=0)
    s.at(0.01, "set", "shape 0")
    s.cap(0, "Bend it while it rings", "One knob curves the flat plate, and every overtone follows")
    s.chord(0.2, [48, 55, 60, 64], 3.8, 0.8, 0.09)
    s.span(1.0, 3.9, "turn", "shape Morph 1")
    s.chord(4.3, [48, 55, 60, 64], 2.6, 0.8, 0.09)
    s.span(5.0, 6.7, "turn", "shape Morph 0.15")
    for i, n in enumerate([64, 60, 67, 72, 67, 60, 64, 55]):
        s.note(7.1 + i * 0.4, n, 0.8, 0.75)
    s.span(7.3, 10.2, "turn", "shape Morph 0.9")
    s.done()

    # 3. 板の形を描く
    s.scene("draw", 18.0, preset=2, page=SHAPE, gain=2)
    s.cap(0, "Draw your own plate", "Pull 4 x 4 points up and down")
    s.note(0.2, 60, 1.0, 0.8)
    s.at(1.3, "click", "Edit as Custom")
    s.span(2.3, 3.2, "drag", 561, 308, 561, 430)
    s.span(4.0, 4.9, "drag", 614, 362, 614, 480)
    s.span(5.6, 6.4, "drag", 669, 253, 669, 180)
    for t in (1.9, 3.8, 4.4, 5.5, 11.5, 12.1):  # 点を動かして計算し直すたびに叩く (離して約 0.5 秒後から新しい形で鳴る)
        s.note(t, 60, 0.5, 0.8)
    s.cap(6.9, "Its overtones are solved in seconds", "Finite element analysis runs inside the plugin")
    for i, n in enumerate([60, 67, 72, 63]):
        s.note(7.1 + i * 0.45, n, 0.8, 0.8)
    s.cap(9.0, "Change the outline, too", "Eight points shape the edge")
    s.at(9.1, "click", "Outline")
    s.span(10.0, 10.9, "drag", OUTLINE[0])
    s.span(11.6, 12.5, "drag", OUTLINE[1])
    for i, n in enumerate([60, 67, 72, 63, 60, 55, 58, 63]):
        s.note(13.2 + i * 0.4, n, 0.8, 0.8)
    s.span(13.4, 17.3, "drag", 110, 350, 350, 320)
    s.done()

    # 4. 板だけではない
    s.scene("timpani", 4.6, preset=18, page=POSITION, gain=1)
    s.cap(0, "Eight sounding bodies", "Drum  -  a membrane with air and a kettle: timpani")
    for t, n, v in [(0.15, 43, 1.0), (1.05, 43, .55), (1.32, 43, .65), (1.6, 50, .95), (2.5, 43, .5), (2.68, 43, .6), (2.86, 43, .75), (3.05, 38, 1.0)]:
        s.note(t, n, 0.2, v)
    s.done()
    s.scene("snare", 4.3, preset=20, page=POSITION, gain=2.5)
    s.cap(0, "Drum", "Add a shell and snare wires")
    hits = [(0, 1), (.75, .35), (1, .9), (1.5, .35), (1.75, .5), (2, 1), (2.5, .4), (3, .9), (3.5, .4), (3.75, .5), (4, 1), (4.5, .5), (5, .95)] + [(5.5 + i / 8, .35 + .06 * i) for i in range(8)] + [(6.5, 1)]
    for b, v in hits:
        s.note(0.12 + b * B, 60, 0.1, round(v, 2))
    s.done()
    s.scene("marimba", 5.0, preset=22, page=SHAPE, gain=3)
    s.cap(0, "Bar", "Carve the underside to tune the overtones, like a marimba")
    for i, n in enumerate([60, 67, 72, 75, 74, 67, 70, 72, 63, 70, 75, 79, 77, 70, 74, 72]):
        s.note(0.12 + i * B / 2, n, 0.25, 0.9 if i % 4 == 0 else 0.7)
    s.done()
    s.scene("triangle", 4.0, preset=29, page=SHAPE, gain=6)
    s.cap(0, "Rod", "Steel wire bent into a triangle, a tuning fork, a helix...")
    for b, n, v in [(0, 84, .9), (1, 84, .4), (1.5, 84, .5), (2, 84, .8), (3, 84, .45), (3.5, 84, .5), (4, 79, .9)]:
        s.note(0.12 + b * B, n, 0.3, v)
    s.done()
    s.scene("gong", 8.5, preset=34, page=SHAPE, gain=3)
    s.cap(0, "Gong", "Hit it hard and the sound blooms and breaks up, two meters wide")
    s.note(0.15, 36, 6.0, 1.0)
    s.note(3.6, 43, 3.0, 0.75)
    s.done()
    s.scene("comb", 7.2, preset=42, page=SHAPE, gain=-1)
    s.cap(0, "Comb", "Music box teeth, plucked by pins in a large cabinet")
    mel = [(0, 76), (.5, 79), (1, 84), (2, 83), (2.5, 79), (3, 76), (4, 77), (4.5, 81), (5, 84), (6, 81), (7, 79), (8, 76), (9, 72)]
    for b, n in mel:
        s.note(0.12 + b * 0.62, n, 0.6, 0.8)
    for b, c in [(0, [48, 55, 64]), (3, [45, 52, 60]), (4, [53, 60, 65]), (7, [43, 55, 59]), (9, [48, 55, 64])]:
        s.chord(0.12 + b * 0.62, c, 1.2, 0.6, 0.05)
    s.done()
    s.scene("rebar", 4.6, preset=45, page=SHAPE, gain=4)
    s.cap(0, "Rebar", "Nineteen steel bars, loosely tied, rattling against each other")
    for t, v in [(0.12, 1.0), (1.6, .7), (2.1, .8), (2.6, 1.0)]:
        s.note(t, 48, 0.4, v)
    s.done()
    s.scene("spring", 7.0, preset=60, page=SHAPE, gain=4)
    s.cap(0, "Spring", "High sounds run ahead along the wire: pshew!")
    for t, n in [(0.12, 60), (0.9, 67), (1.4, 55), (2.2, 72), (2.6, 60)]:
        s.note(t, n, 0.6, 0.9)
    s.at(3.6, "preset", 63)
    s.at(3.601, "page", SHAPE)
    s.cap(3.6, "Spring", "Or drag a metal rod along the coils")
    s.note(3.75, 52, 2.6, 0.9)
    s.done()

    # 5. アルペジエーター
    s.scene("arp", 13.0, preset=65, page=ARP, gain=3)
    s.cap(0, "Draw a rhythm", "A 32-step arpeggiator is built in")
    for k in range(16):
        s.at(0.003, "set", f"arpv{k + 1} 85")
    s.at(0.003, "set", "arpoct 1 Oct")
    s.chord(0.15, [60, 63, 67, 70], 12.4, 0.8)
    s.span(1.6, 3.6, "step", "vel", "100,35,50,85,35,50,100,35,45,85,35,50,100,40,75,55")
    s.span(4.6, 6.0, "step", "play", "1,1,0,1,1,0,1,1,0,1,1,0,1,1,1,1")
    s.span(7.0, 8.5, "step", "oct", "0,0,0,1,0,0,-1,0,0,1,0,0,2,0,1,0")
    s.at(9.4, "pick", "arpoct Range 2 Oct")
    s.cap(9.4, "One held chord, a whole riff", "Velocity, gate, octave and rest for every step")
    s.done()
    for name, preset, notes, vel, length, small in [
            ("arp tri", 72, [72], .9, 4.2, "Triangle  -  open and closed strokes from one key"),
            ("arp rain", 69, [72, 76, 79, 83], .8, 5.4, "Steel bars falling into an echo")]:
        s.scene(name, length, preset=preset, page=ARP, gain={72: 2, 69: 4}[preset])
        s.cap(0, ARP_NAMES[preset], small)
        s.chord(0.1, notes, length - 0.5, vel)
        s.done()

    # 6. エフェクト
    s.scene("drive", 9.0, preset=73, page=FX, gain=0)
    s.at(0.003, "set", "drive Off")
    s.at(0.003, "set", "reverb Off")
    s.cap(0, "Turn it into a factory", "Drive, chorus, flanger, delay and reverb")
    s.note(0.1, 48, 8.4, 0.9)
    s.at(2.1, "pick", "drive Drive On")
    s.span(3.3, 4.9, "turn", "drivetone Tone@137 7000")
    s.at(6.1, "pick", "reverb Reverb On")
    s.done()

    # 7. Scope の 3D
    s.scene("scope", 7.2, preset=43, page=SCOPE, gain=0)
    s.at(0.004, "scope3d", 1)
    s.cap(0, "Watch the overtones ring", "Output scope with a 3D view of the last three seconds")
    for i, n in enumerate([48, 55, 60, 64, 67, 72, 76, 79, 76, 72, 67, 64, 60, 55]):
        s.note(0.1 + i * 0.4, n, 1.2, 0.8)
    s.note(5.7, 48, 1.3, 0.8)
    s.note(5.7, 72, 1.3, 0.8)
    s.done()

    # 8. まとめと終わり (マークの青い点は 0.2 秒)
    s.scene("list", 6.6, preset=36, page=SHAPE, gain=3)
    s.cap(0, "", "")
    s.note(0.2, 43, 5.0, 0.8)
    s.note(1.2, 50, 4.0, 0.7)
    s.span(0.0, 7.0, "list", "What's inside|Plate, drum, bar, rod, gong, comb, rebar and spring|Draw plates, outlines, bars and wires|Bend the shape by knob, wheel, envelope or LFO"
           "|32-step arpeggiator and five effects|76 factory presets|VST3 and Standalone for Windows")
    s.at(6.2, "gain", -40)
    s.done()
    s.scene("end", max(4.6, min(5.4, LIMIT - s.t)))
    s.span(0, s.next - s.t - 0.1, "ending", TITLE)
    s.at(0.2, "sting", LOGO)
    s.at(0, "gain", -60)
    s.done()
    s.ev.sort(key=lambda e: e[0])
    return "\n".join(l for _, l in s.ev) + f"\nend {s.t:.4f}\n", s.t, s.marks


OUTLINE = ["", ""]  # 輪郭の点のドラッグ (x0 y0 x1 y1)
OUTLINE[0] = "588 255 588 320"
OUTLINE[1] = "588 417 588 370"
ARP_NAMES = {72: "Arp - Triangle Groove", 69: "Arp - Glass Rain"}


def loudness(ff, wav, t, d):
    r = subprocess.run([ff, "-hide_banner", "-ss", str(t), "-t", str(d), "-i", wav, "-af", "ebur128=peak=true", "-f", "null", "-"], capture_output=True, text=True, encoding="utf-8", errors="replace").stderr
    tail = r[r.rfind("Summary:"):]
    m = [float(x) for x in re.findall(r"M:\s*(-?[\d.]+)", r)]
    return re.search(r"I:\s*(\S+)", tail).group(1), max(m or [-99]), re.search(r"Peak:\s*(\S+)", tail).group(1)


def render_frames(path, text, out, length, jobs_n, every=1, start=0.0):
    """場面 (プリセットの読み込み) ごとに分けて同時に描く。長い場面は半分に"""
    if not start:
        shutil.rmtree(os.path.join(out, "frames"), ignore_errors=True)
    first = math.ceil(start * 30 - 1e-6)
    total = math.ceil(length * 30 - 1e-6)
    starts = {math.ceil(float(l.split()[1]) * 30 - 1e-6) for l in text.splitlines() if l.startswith("preset")}
    cuts = sorted({first, total} | {c for c in starts if first < c < total})
    jobs = []
    for x, y in zip(cuts, cuts[1:]):
        n = max(1, round((y - x) / 200))
        jobs += [(x + (y - x) * i // n, x + (y - x) * (i + 1) // n) for i in range(n)]
    jobs.sort(key=lambda j: j[0] - j[1])
    with ThreadPoolExecutor(jobs_n) as ex:
        if any(ex.map(lambda j: subprocess.run([EXE, path, out, str(j[0]), str(j[1]), str(every)]).returncode, jobs)):
            sys.exit("BZ16_PromoRender failed")


def encode(ff, out, wav, mp4, length, gain, pre=""):
    subprocess.run([ff, "-y", "-loglevel", "error", "-framerate", "30", "-i", os.path.join(out, "frames", "%05d.jpg"), "-i", wav,
                    "-af", f"volume={gain:.2f}dB,{pre}aresample=192000,alimiter=limit=0.79:attack=2:release=80:level=false,aresample=48000",
                    "-c:v", "libx264", "-preset", "medium", "-crf", "17", "-vf", "scale=out_color_matrix=bt709:out_range=tv,format=yuv420p",
                    "-colorspace", "bt709", "-color_primaries", "bt709", "-color_trc", "bt709",
                    "-c:a", "aac", "-b:a", "256k", "-movflags", "+faststart", "-t", f"{length:.3f}", mp4], check=True)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out")
    ap.add_argument("--ffmpeg", default=os.environ.get("FFMPEG") or shutil.which("ffmpeg"))
    ap.add_argument("--audio", action="store_true")
    ap.add_argument("--stills", type=int, default=0)
    ap.add_argument("--jobs", type=int, default=max(1, min(10, (os.cpu_count() or 2) // 3)))
    a = ap.parse_args()
    if not a.ffmpeg:
        sys.exit("ffmpeg not found (--ffmpeg)")
    out = os.path.abspath(a.out)
    os.makedirs(out, exist_ok=True)
    text, length, marks = script()
    if length > LIMIT + 0.01:
        sys.exit(f"too long: {length:.1f} s")
    path = os.path.join(out, "script.txt")
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    wav = os.path.join(out, "audio.wav")
    if not a.stills and subprocess.run([EXE, path, out, "audio"]).returncode:
        sys.exit("BZ16_PromoRender failed")
    if not a.audio:
        render_frames(path, text, out, length, a.jobs, a.stills or 1)
    if a.audio:
        for name, t, d in marks:
            print("%-9s %6.1f %5.1f s  I %6s  M %6.1f LUFS  peak %s" % (name, t, d, *loudness(a.ffmpeg, wav, t, d)))
        print("total %.1f s" % length, *loudness(a.ffmpeg, wav, 0, length))
    if a.audio or a.stills:
        return
    mp4 = os.path.join(out, "BZ-16_intro.mp4")
    # 音は全体を -15 LUFS 前後に上げ、飛び出たピークだけを抑える (スマートフォンでも聞こえるように)
    gain = -15 - float(loudness(a.ffmpeg, wav, 0, length)[0])
    encode(a.ffmpeg, out, wav, mp4, length, gain)
    print(f"{mp4}  ({length:.1f} s, {os.path.getsize(mp4) / 1e6:.1f} MB, audio {gain:+.1f} dB)")


if __name__ == "__main__":
    main()
