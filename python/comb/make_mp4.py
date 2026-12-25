"""out/comb/full_*.wav にタイトルの静止画を付けて MP4 にする (ffmpeg が要る)。使い方: python make_mp4.py"""
import subprocess
import wave
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

OUT = Path(__file__).resolve().parents[2] / "out" / "comb"
TITLES = {
    "full_1_hand_crank_bare": "小さな手回しオルゴール",
    "full_2_hand_crank_on_table": "手回しオルゴール（机の上）",
    "full_3_wooden_box": "木箱のオルゴール",
    "full_4_grand_one_comb": "豪華なオルゴール（櫛 1 枚）",
    "full_5_grand_two_combs": "豪華なオルゴール（櫛 2 枚）",
}


def card(path, title):
    im = Image.new("RGB", (1280, 720), "#1e2126")
    d = ImageDraw.Draw(im)
    font = lambda s: ImageFont.truetype("C:/Windows/Fonts/meiryo.ttc", s)
    for i in range(36):  # 櫛の歯
        x = 208 + i * 24
        d.rounded_rectangle((x, 130, x + 15, 400 - i * 5), 3, fill="#c9ced6")
    d.rectangle((196, 100, 1084, 140), fill="#8f97a3")
    d.text((640, 490), title, font=font(48), fill="white", anchor="mm")
    d.text((640, 565), "きよしこの夜（F. X. グルーバー、1818）", font=font(26), fill="#aab2bd", anchor="mm")
    d.text((640, 620), "BZ-16 オルゴールの試作", font=font(22), fill="#7d8590", anchor="mm")
    im.save(path)


for name, title in TITLES.items():
    png = OUT / f"{name}.png"
    card(png, title)
    with wave.open(str(OUT / f"{name}.wav")) as w:
        sec = w.getnframes() / w.getframerate()
    subprocess.run(["ffmpeg", "-y", "-v", "error", "-loop", "1", "-framerate", "10", "-i", png, "-i", OUT / f"{name}.wav",
                    "-c:v", "libx264", "-tune", "stillimage", "-pix_fmt", "yuv420p", "-c:a", "aac", "-b:a", "256k",
                    "-t", f"{sec:.3f}", "-movflags", "+faststart", OUT / f"{name}.mp4"], check=True)
    png.unlink()
