"""工場出荷のプリセット (候補) を書き出す (拡張子 .bz16、中身は JSON のテキスト)。

形式はプラグインの Save... と同じ ({"format":"BZ-16 preset","version":1,"params","custom","outline"})。
"note" はプラグインが読まない説明欄。
出力: <リポジトリ>/presets/factory/NN Category - Name.bz16 と 書類/Etudes ouvertes/BZ-16/Presets/Factory/ (仕分け用の写し)
使い方: python make_factory_presets.py [--no-copy]
"""
import json
import math
import shutil
import sys
from pathlib import Path

# 高さ (ShapeView.cpp の kHeightPatterns と同じ。Hc[i][j] で i が x 方向)
FLAT = [0.0] * 16
DOME = [0, 0, 0, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 0, 0, 0]
SADDLE = [1, 1 / 3, -1 / 3, -1, 1 / 3, 1 / 9, -1 / 9, -1 / 3, -1 / 3, -1 / 9, 1 / 9, 1 / 3, -1, -1 / 3, 1 / 3, 1]
GUTTER = [1, 1, 1, 1, -1 / 3, -1 / 3, -1 / 3, -1 / 3, -1 / 3, -1 / 3, -1 / 3, -1 / 3, 1, 1, 1, 1]
FREE = [0, 1, -1, 0, 1, -1, 1, -1, -1, 1, -0.5, 1, 0, -1, 1, 0.5]
CORNER = [1] + [0] * 15                       # 角を1つ持ち上げる
RIDGE = [0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0]  # 中央の2列を持ち上げる (x 方向の尾根)
WAVE = [1, 1, 1, 1, -1, -1, -1, -1, 1, 1, 1, 1, -1, -1, -1, -1]  # x 方向に波打つ


def ring(r, aspect=1.0):
    o = []
    for i in range(8):
        th = 2 * math.pi * i / 8
        o += [math.cos(th) * r[i] * aspect, math.sin(th) * r[i]]
    return o


def points(pts):
    return [c for p in pts for c in p]


S3 = math.sqrt(3) / 2
C45 = math.sqrt(0.5)
OUTLINES = {
    "Rounded square": ring([1, 1.25] * 4),
    "Circle": ring([1] * 8),
    "Ellipse": ring([1] * 8, 1.5),
    "Bar": ring([1] * 8, 3.0),
    "Rounded rectangle": points([(1.5, 0), (1.4, 0.92), (0, 1), (-1.4, 0.92), (-1.5, 0), (-1.4, -0.92), (0, -1), (1.4, -0.92)]),
    "Rounded triangle": points([(0, 1), (-S3 / 2, 0.25), (-S3, -0.5), (-S3 / 2, -0.5), (0, -0.5), (S3 / 2, -0.5), (S3, -0.5), (S3 / 2, 0.25)]),
    "Peanut": ring([1, 1, 0.25, 1, 1, 1, 0.25, 1], 2.0),
    "Drop": ring([1.5, 1.2, 0.8, 0.55, 0.45, 0.55, 0.8, 1.2]),
    "Clover": ring([1, 0.5, 1, 0.5, 1, 0.5, 1, 0.5]),
    "Half moon": points([(1, 0), (C45, C45), (0, 1), (-C45, C45), (-1, 0), (-0.5, 0), (0, 0), (0.5, 0)]),
}


# 描いた Bar の削り (barcheck tune の 1:3:6)
XYLO = [0.742, 0.788, 0.846, 0.913, 0.98]
# 描いた Rod: 巻きの半径が 10cm → 2cm と小さくなる渦 (曲げ 13 点)。少しねじって立体にする (ねじれ 13 点)
COIL = [round(10 * 5 ** (i / 12), 2) for i in range(13)] + [2.0] * 13


# エフェクト (パラメーターの ID と値、使う区画だけ On)
def drive(amount, tone, level, mix=100.0):
    return {"drive": "On", "driveamount": amount, "drivetone": tone, "drivelevel": level, "drivemix": mix}


def reverb(size, decay, damping, mix, predelay=10.0, lowcut=80.0):
    return {"reverb": "On", "reverbpredelay": predelay, "reverbsize": size, "reverbdecay": decay, "reverbdamping": damping,
            "reverblowcut": lowcut, "reverbwidth": 100.0, "reverbmix": mix}


def delay(sync, feedback, tone, mix, pingpong=True):
    return {"delay": "On", "delaysync": sync, "delayfeedback": feedback, "delaytone": tone, "delaypingpong": "On" if pingpong else "Off", "delaymix": mix}


# アルペジエーター。1 文字が 1 ステップで、長さは vel の文字数。空白は読み飛ばす
#   vel: 1〜9 = 強さ 10〜90%、X = 100%、. = 休み
#   gate: 1〜9 = 長さ 10〜90%、T = Tie (なければ全部 50%)
#   octs: + ^ = 1・2 オクターブ上、- _ = 1・2 オクターブ下、0 = そのまま
def arp(mode, vel, rate="1/16", octaves=1, gate="", octs="", swing=0.0, bpm=120, latch=False):
    vel, gate, octs = (s.replace(" ", "") for s in (vel, gate, octs))
    assert 1 <= len(vel) <= 32 and len(gate) in (0, len(vel)) and len(octs) in (0, len(vel)), (vel, gate, octs)
    d = {"arp": "On", "arpmode": mode, "arpoct": f"{octaves} Oct", "arprate": rate, "arplen": len(vel), "arpswing": swing,
         "arplatch": "On" if latch else "Off", "arpbpm": bpm}
    for k, c in enumerate(vel, 1):
        if c == ".":
            d[f"arps{k}"] = "Off"
        elif c != "X":
            d[f"arpv{k}"] = 10.0 * int(c)
    for k, c in enumerate(gate, 1):
        d[f"arpg{k}"] = 100.0 if c == "T" else 10.0 * int(c)
    for k, c in enumerate(octs, 1):
        if c != "0":
            d[f"arpo{k}"] = {"+": 1, "^": 2, "-": -1, "_": -2}[c]
    return d


# surface は以前の Surface の名前 (Dome〜Free・Custom・Drumhead・Bar・Rod・Gong・Comb・Rebar・Spring)。書き出しでは Body と形に分ける (plugin/Source/BodyParams.h)
PLATE_SHAPES = ("Dome", "Saddle", "Gutter", "Free", "Custom")


def body_of(surface):
    return "Plate" if surface in PLATE_SHAPES else {"Drumhead": "Drum", "Bar": "Bar", "Rod": "Rod", "Gong": "Gong", "Comb": "Comb", "Rebar": "Rebar", "Spring": "Spring"}[surface]


def preset(name, note, surface="Dome", shape=0.0, mallet="Classic", hardness=0.5,
           decay=1.0, volume=-6.0, custom=FLAT, outline="Rounded square",
           material="Aluminium", width=0.7, edge="Free", envamount=0.0, envattack=0.0, envdecay=1.0, lforate=1.0, lfodepth=0.0,
           tensionbend=0.0, releasemute=0.0, air=0.0, kettle=0.0, shell=0.0, shelltune=0.0, snare=0.0, rodshape="Straight",
           lowbright=0.0, barcustom=None, rodcustom=None, combshape=None, rebarshape=None, springshape=None, scrape=0.0, pin=0.0, unison=1, unidetune=10.0, unispread=50.0, fx=None, pattern=None):
    data = {
        "format": "BZ-16 preset",
        "version": 1,
        "note": note,
        "params": {
            "body": body_of(surface), "plateshape": surface if surface in PLATE_SHAPES else "Dome",
            "drumshape": "Custom" if surface == "Drumhead" and outline != "Rounded square" else "Standard",
            "barprofile": "Custom" if barcustom else "Standard", "shape": shape,
            "mallet": mallet, "hardness": hardness, "decay": decay, "volume": volume,
            "material": material, "width": width, "edge": edge, "rodshape": rodshape,
            "envamount": envamount, "envattack": envattack, "envdecay": envdecay,
            "lforate": lforate, "lfodepth": lfodepth,
            "tensionbend": tensionbend, "releasemute": releasemute, "air": air, "kettle": kettle, "shell": shell, "shelltune": shelltune, "snare": snare,
        },
        # 高さは保存時と同じく小数4桁。輪郭は丸めない (今の輪郭かどうかの判定は 1e-6 の差まで)
        "custom": [round(x, 4) for x in custom],
        "outline": OUTLINES[outline],
    }
    # 使うプリセットにだけ書く (ないファイルは、プラグインが既定にする)
    if lowbright:
        data["params"]["lowbright"] = lowbright
    if rebarshape:
        data["params"]["rebarshape"] = rebarshape
    if springshape:
        data["params"]["springshape"] = springshape
    if scrape:
        data["params"]["scrape"] = scrape
    if combshape:
        data["params"]["combshape"] = combshape
    if pin:
        data["params"]["pin"] = pin
    if unison > 1:
        data["params"].update(unison=unison, unidetune=unidetune, unispread=unispread)
    if fx:
        data["params"].update(fx)
    if pattern:
        data["params"].update(pattern)  # アルペジエーター
    if barcustom:
        data["barcustom"] = barcustom  # 中央から端への 5 点の厚さの割合
    if rodcustom:
        data["rodcustom"] = rodcustom  # 曲げ 13 点、ねじれ 13 点 (1/m)
    return name, data


PRESETS = [
    # マレット
    preset("Mallet - Flat Plate", "The plain aluminium plate. Turn Morph to bend it into a dome.",
           surface="Dome", shape=0.0, hardness=0.5, decay=1.0, volume=5.0),
    preset("Mallet - Bright Dome", "A fully domed plate struck with a hard mallet. Bell-like.",
           surface="Dome", shape=1.0, hardness=0.85, decay=1.6, volume=-0.5),
    preset("Mallet - Soft Gutter", "A half-bent gutter with a soft mallet and a long tail.",
           surface="Gutter", shape=0.6, hardness=0.35, decay=2.0, volume=11.5),
    preset("Mallet - Saddle Gong", "A saddle-shaped plate with a long decay. Gong-like clusters.",
           surface="Saddle", shape=1.0, hardness=0.6, decay=3.0, volume=-1.0),
    preset("Mallet - Circle Dome", "A round domed plate (Custom). Rich, close partials.",
           surface="Custom", shape=1.0, hardness=0.7, decay=2.0, volume=0.5, custom=DOME, outline="Circle"),
    preset("Mallet - Bar Chime", "A long thin bar (Custom), short and woody.",
           surface="Custom", shape=0.3, hardness=0.9, decay=0.6, volume=5.5, custom=GUTTER, outline="Bar"),
    # 変形向け (Morph を動かして使う)
    preset("Morph - Free Plate", "Starts flat. Strike a chord and sweep Morph to hear the partials move.",
           surface="Free", shape=0.0, hardness=0.6, decay=3.0, volume=-1.0),
    # 変形量の自動化 (Morph modulation)
    preset("Morph - Bending Bell", "Strike a flat plate; it slowly bends into a dome by itself (Morph envelope).",
           surface="Dome", shape=0.0, hardness=0.7, decay=2.5, volume=-3.5, envamount=1.0, envattack=1.5, envdecay=10.0),
    preset("Morph - Gong Swell", "Struck fully curved, the saddle relaxes back to flat. A gong-like downward sweep.",
           surface="Saddle", shape=0.0, hardness=0.55, decay=3.0, volume=0.5, envamount=1.0, envattack=0.0, envdecay=2.0),
    # マレットの種類 (2026-12-11。番号を変えないよう末尾に足す)
    preset("Mallet - Felt Gong", "A saddle struck with a soft felt mallet. Play softly for a dark bloom, hard for a bright one.",
           surface="Saddle", shape=1.0, mallet="Felt", hardness=0.5, decay=3.0, volume=2.0),
    preset("Mallet - Wooden Dome", "A half-domed plate struck with a wooden mallet. Dry, clear attack.",
           surface="Dome", shape=0.6, mallet="Wood", hardness=0.5, decay=1.2, volume=6.0),
    preset("Mallet - Steel Bell", "A fully domed steel plate struck with a metal beater. Bright, ringing.",
           surface="Dome", shape=1.0, mallet="Metal", hardness=0.5, decay=1.5, volume=2.0, material="Steel"),
    # ドラムヘッド (2026-12-12。Tension bend・Release mute。番号を変えないよう末尾に足す)
    preset("Drum - Floor Tom", "A round drumhead struck with a rubber mallet. Hard hits bend the pitch down; release the key to damp it.",
           surface="Drumhead", shape=1.0, mallet="Rubber", hardness=0.4, decay=1.0, volume=10.0, outline="Circle",
           tensionbend=1.5, releasemute=0.35, air=1.0),
    preset("Drum - Talking Drum", "A round drumhead with a big tension bend: each hit swoops down. Velocity sets the depth.",
           surface="Drumhead", shape=0.8, mallet="Wood", hardness=0.45, decay=1.3, volume=7.0, outline="Circle",
           tensionbend=5.0, releasemute=0.45, air=0.6),
    preset("Drum - Damped Plate Drum", "A half-tensioned square drumhead, damped on release. Short and punchy.",
           surface="Drumhead", shape=0.5, mallet="Felt", hardness=0.6, decay=0.8, volume=5.0,
           tensionbend=1.0, releasemute=0.8),
    # 材質 Plastic (2026-12-12)
    preset("Drum - Plastic Toy Drum", "A plastic drumhead tapped with a wooden stick. Short, dry and a little bendy, like a toy drum.",
           surface="Drumhead", shape=0.7, mallet="Wood", hardness=0.6, decay=1.0, volume=12.0, material="Plastic",
           tensionbend=0.8),
    # 胴の中の空気・胴の鳴り・響き線 (2026-12-12)
    preset("Drum - Timpani", "A round kettle drum with a felt mallet. Air and the kettle pull the overtones toward a clearer pitch.",
           surface="Drumhead", shape=1.0, mallet="Felt", hardness=0.35, decay=1.5, volume=8.5, outline="Circle",
           tensionbend=0.5, air=1.0, kettle=0.6),
    preset("Drum - Wood Tom", "A round tom with a ringing wooden shell. Release the key to damp it.",
           surface="Drumhead", shape=0.8, mallet="Wood", hardness=0.5, decay=1.0, volume=6.5, outline="Circle",
           releasemute=0.3, air=0.5, kettle=0.3, shell=0.7),
    preset("Drum - Snare", "A round drum with snare wires. Soft hits are almost clean; hard hits buzz.",
           surface="Drumhead", shape=0.7, mallet="Wood", hardness=0.7, decay=0.8, volume=-0.5, outline="Circle",
           releasemute=0.5, air=0.4, shell=0.4, shelltune=5.0, snare=1.0),
    # 棒 (Bar・Rod、2026-12-14)
    preset("Bar - Marimba Bar", "A wooden bar with a deep undercut (1:4:10 overtones), struck with a felt mallet.",
           surface="Bar", shape=1.0, mallet="Felt", hardness=0.45, decay=1.0, material="Wood", volume=7.5),
    preset("Bar - Vibe Bar", "An aluminium bar with an undercut and a rubber mallet. Long, clear ring.",
           surface="Bar", shape=1.0, mallet="Rubber", hardness=0.5, decay=1.5, volume=2.5),
    preset("Rod - Tuning Fork", "A steel rod bent into a U, tapped with a rubber mallet. A pure, long tone.",
           surface="Rod", rodshape="Fork", mallet="Rubber", hardness=0.4, decay=2.0, material="Steel", volume=3.5),
    preset("Rod - Triangle", "A steel triangle struck with a metal beater. Bright and shimmering.",
           surface="Rod", rodshape="Triangle", mallet="Metal", hardness=0.7, decay=1.5, material="Steel", volume=3.0),
    # 打楽器の追加 (2026-12-25)
    preset("Morph - Pressure Gong", "A round steel plate. Hold the key and press (aftertouch), or push the mod wheel, to bend it into a saddle.",
           surface="Custom", shape=0.0, mallet="Felt", hardness=0.6, decay=2.0, material="Steel", volume=-3.5, custom=SADDLE, outline="Circle"),
    preset("Drum - Conga", "A tight round drumhead with a hard rubber hit and a short shell ring. Conga-like.",
           surface="Drumhead", shape=0.9, mallet="Rubber", hardness=0.8, decay=0.5, volume=5.5, outline="Circle",
           tensionbend=0.6, releasemute=0.3, air=0.7, kettle=0.15, shell=0.5, shelltune=3.0),
    preset("Bar - Xylophone", "A wooden bar carved for 1:3:6 overtones, struck with a hard mallet. Short and bright.",
           surface="Bar", shape=1.0, mallet="Wood", hardness=0.5, decay=0.8, material="Wood", volume=9.0, barcustom=XYLO),
    preset("Bar - Glockenspiel", "A plain steel bar struck with a metal beater. Play it high for a glassy ring.",
           surface="Bar", shape=0.0, mallet="Metal", hardness=0.5, decay=1.2, material="Steel", volume=4.5),
    preset("Bar - Deep Marimba", "A long-ringing wooden bar for the low octaves. Low bright keeps the attack clear down there.",
           surface="Bar", shape=1.0, mallet="Rubber", hardness=0.3, decay=2.0, material="Wood", volume=6.0, lowbright=0.7),
    preset("Bar - Wood Block", "A solid block, very short and dry.",
           surface="Bar", shape=0.0, mallet="Wood", hardness=0.7, decay=0.45, material="Wood", volume=11.5),
    preset("Rod - Helix Chime", "A steel coil tapped with a wooden mallet. Dense, shimmering overtones.",
           surface="Rod", rodshape="Helix", mallet="Wood", hardness=0.5, decay=2.0, material="Steel", volume=3.0),
    preset("Rod - Wire Bell", "A crooked brass wire struck with a metal beater. An uneven, clangy bell.",
           surface="Rod", rodshape="Wire", mallet="Metal", hardness=0.5, decay=1.5, material="Brass", volume=-2.0),
    preset("Rod - Muted Triangle", "A steel triangle that stops when you release the key. Hold for open notes, tap for closed ones.",
           surface="Rod", rodshape="Triangle", mallet="Metal", hardness=0.6, decay=1.5, material="Steel", volume=3.0, releasemute=0.9),
    preset("Rod - Clock Coil", "A steel rod wound into a loose spiral (Custom), like the gong of an old clock.",
           surface="Rod", rodshape="Custom", mallet="Felt", hardness=0.8, decay=2.5, material="Steel", volume=3.5, rodcustom=COIL),
    # ゴング (2026-12-25)
    preset("Gong - Great Gong", "A huge bronze gong and a soft beater. Play around C2 and hit hard: the highs swell after the hit.",
           surface="Gong", shape=1.0, mallet="Felt", hardness=0.6, material="Brass", volume=0.0),
    preset("Gong - Bright Tam-tam", "A bronze plate hit with a hard stick. The highs build up over the first second.",
           surface="Gong", shape=1.0, mallet="Wood", hardness=0.6, decay=1.3, material="Steel", volume=-3.5),
    preset("Gong - Slow Bloom", "Starts clean; the bloom opens over two seconds by itself (Morph envelope). Hit it hard.",
           surface="Gong", shape=0.0, mallet="Classic", hardness=0.5, decay=1.5, material="Brass", volume=-3.5,
           envamount=1.0, envattack=2.0, envdecay=10.0),
    preset("Gong - Dark Plate", "A dark, clean plate. Push the mod wheel or press the key (aftertouch) to let it break up.",
           surface="Gong", shape=0.25, mallet="Rubber", hardness=0.45, decay=2.0, material="Brass", volume=5.0),
    preset("Gong - Choked Gong", "A small plate hit with metal. Play C5 and up; release the key to choke it.",
           surface="Gong", shape=1.0, mallet="Metal", hardness=0.6, material="Brass", volume=4.5, releasemute=0.9),
    # オルゴール (2026-12-25)
    preset("Comb - Hand Crank", "A tiny hand-cranked movement held in the air. Thin and ticky.",
           surface="Comb", combshape="Hand crank", material="Steel", width=0.4, volume=-1.5, pin=0.6),
    preset("Comb - Tabletop Crank", "The same little movement pressed against a table, which sings along.",
           surface="Comb", combshape="Tabletop", material="Steel", volume=-2.0, pin=0.5),
    preset("Comb - Wooden Music Box", "A music box in a small wooden case. Turn Morph to weight the tips of the teeth.",
           surface="Comb", combshape="Wooden", shape=0.3, material="Steel", volume=2.0, pin=0.2),
    preset("Comb - Grand Music Box", "A large cabinet with a long, wide ring. Play slowly, from C3 up.",
           surface="Comb", combshape="Grand", shape=0.5, material="Steel", volume=-1.0),
    preset("Comb - Twin Combs", "Two combs tuned slightly apart in a large cabinet (Unison 2). A slow shimmer on every note.",
           surface="Comb", combshape="Grand", shape=0.5, material="Steel", volume=-1.5, unison=2, unidetune=2.5, unispread=60.0),
    preset("Comb - Felt Teeth", "Weighted teeth tapped with felt instead of plucked. Soft and round.",
           surface="Comb", combshape="Wooden", shape=0.6, mallet="Felt", decay=1.5, material="Steel", volume=2.5),
    preset("Rebar - Loose Bundle", "Nineteen loosely tied steel rods on two timbers, hit with a hammer. Rattles and settles. Try C2 to C5.",
           surface="Rebar", rebarshape="19 rods", material="Steel", volume=3.0),
    preset("Rebar - Tied Tight", "The same bundle tied hard. A short, heavy clank.",
           surface="Rebar", rebarshape="19 rods", shape=0.85, material="Steel", volume=8.5),
    preset("Rebar - Seven Rods", "Seven rods hit with a small metal hammer. Lighter and more open.",
           surface="Rebar", rebarshape="7 rods", mallet="Metal", decay=1.5, material="Steel", volume=5.5),
    preset("Rebar - Rubber Thud", "Twelve rods hit with a rubber hammer. Low weight with a soft jangle on top.",
           surface="Rebar", rebarshape="12 rods", shape=0.2, mallet="Rubber", hardness=0.4, material="Steel", volume=6.0),
    preset("Rebar - Hold to Shake", "Hold the key to keep shaking the bundle (an LFO on Morph). Let go and it settles.",
           surface="Rebar", rebarshape="19 rods", shape=0.5, material="Steel", volume=5.5, lforate=6.0, lfodepth=0.5),
    preset("Rebar - Choked Hits", "Stops as soon as you let go of the key. For tight rhythms.",
           surface="Rebar", rebarshape="12 rods", hardness=0.65, material="Steel", volume=2.0, releasemute=0.9),
    # 廃材 (Drive を使う。音量は drivelevel で合わせる: volume を変えると歪み方が変わるため。2026-12-26)
    preset("Scrap - Steel Yard", "A loose bundle of rods, distorted, in a small dark hall. Hit it hard around C2 to C4.",
           surface="Rebar", rebarshape="19 rods", material="Steel", volume=3.0,
           fx=drive(36.0, 4000.0, -8.0) | reverb(35.0, 1.2, 3000.0, 22.0)),
    preset("Scrap - Bridge Cavity", "Seven rods struck inside a huge hollow steel bridge. Leave space between the hits.",
           surface="Rebar", rebarshape="7 rods", shape=0.2, mallet="Metal", decay=1.5, material="Steel", volume=5.5,
           fx=drive(20.0, 5000.0, 3.5) | reverb(100.0, 6.0, 2500.0, 40.0, predelay=45.0)),
    preset("Scrap - Torn Sheet", "A big metal sheet hit until it breaks up. Release the key to choke it.",
           surface="Gong", shape=1.0, mallet="Metal", hardness=0.6, material="Brass", volume=2.0, releasemute=0.6,
           fx=drive(38.0, 6000.0, -12.0) | reverb(40.0, 1.0, 4000.0, 15.0)),
    preset("Scrap - Oil Barrel", "The bent lid of a steel barrel, struck with wood. Short, hollow and dirty.",
           surface="Gutter", shape=0.3, edge="Clamped", mallet="Wood", hardness=0.6, decay=0.5, material="Steel", volume=5.0,
           fx=drive(28.0, 3500.0, -6.0) | reverb(20.0, 0.7, 3000.0, 25.0)),
    preset("Scrap - Iron Pipe", "A straight steel rod hit with metal, close and overdriven. Play it low for girders, high for pipes.",
           surface="Rod", rodshape="Straight", mallet="Metal", hardness=0.6, decay=0.7, material="Steel", volume=3.0, lowbright=0.8,
           fx=drive(30.0, 5000.0, -8.0) | reverb(45.0, 1.5, 3500.0, 20.0)),
    preset("Scrap - Grinder", "Hold the key: the bundle is shaken into a harsh, sweeping noise. Let go to stop it.",
           surface="Rebar", rebarshape="19 rods", shape=0.5, material="Steel", volume=5.5, lforate=10.0, lfodepth=0.5, releasemute=0.8,
           fx=drive(48.0, 7000.0, -11.5) | {"flanger": "On", "flangerrate": 0.15, "flangerdepth": 60.0, "flangermanual": 1.2,
                                            "flangerfeedback": 70.0, "flangermix": 50.0}),
    preset("Scrap - Machine Loop", "Choked, distorted clanks with a tempo-synced echo. Play short, steady notes.",
           surface="Rebar", rebarshape="12 rods", shape=0.6, hardness=0.65, material="Steel", volume=4.0, releasemute=0.9,
           fx=drive(34.0, 4500.0, -3.5) | {"delay": "On", "delaysync": "1/8 D", "delayfeedback": 50.0, "delaytone": 2500.0,
                                            "delaypingpong": "On", "delaymix": 28.0}),
    preset("Scrap - Crushed Coil", "A steel coil driven hard until its ring turns into a wall of sound.",
           surface="Rod", rodshape="Helix", mallet="Metal", hardness=0.4, decay=1.5, material="Steel", volume=3.0, releasemute=0.3,
           fx=drive(44.0, 4000.0, -13.0) | reverb(55.0, 2.0, 3000.0, 20.0)),
    preset("Scrap - Dragged Coil", "Hold the key: a rod is dragged along a heavy spring, distorted, in a large space.",
           surface="Spring", springshape="Large", shape=0.5, scrape=0.3, material="Steel", volume=0.0,
           fx=drive(26.0, 6000.0, -2.5) | reverb(70.0, 3.5, 6000.0, 25.0, lowcut=150.0)),
    # コイルばね (2026-12-26)
    preset("Spring - Pshew", "A small coil spring heard through a contact microphone. The highs arrive first.",
           surface="Spring", springshape="Small", material="Steel", volume=-0.5),
    preset("Spring - Reverb Tank", "A spring fixed to a steel sheet. Turn Morph down for the bare wire.",
           surface="Spring", springshape="Medium", shape=0.75, material="Steel", volume=-0.5),
    preset("Spring - Heavy Coil", "A large, thick spring struck with metal. Try the low keys.",
           surface="Spring", springshape="Large", shape=0.6, mallet="Metal", decay=1.5, material="Steel", volume=-0.5),
    preset("Spring - Long Scrape", "Hold the key: a rod is dragged along the coils from end to end. Let go to stop.",
           surface="Spring", springshape="Medium", shape=0.5, scrape=0.75, material="Steel", volume=0.5),
    preset("Spring - Felt Thump", "A large spring struck with felt, heard through the sheet. Low and soft.",
           surface="Spring", springshape="Large", shape=1.0, mallet="Felt", material="Steel", volume=-4.0),
    # アルペジエーター (2026-12-26)。音量は、説明の和音を鳴らした音で合わせる
    preset("Arp - Marimba Steps", "Hold a chord around C4. A wooden marimba climbs and falls over two octaves.",
           surface="Bar", shape=1.0, mallet="Felt", hardness=0.55, material="Wood", volume=7.5,
           fx=reverb(35.0, 1.2, 5000.0, 14.0),
           pattern=arp("Up/Down", "X57X 57X5 X57X 5X57", octaves=2, bpm=112)),
    preset("Arp - Xylophone Run", "Hold a chord around C4. Fast triplets on a hard xylophone, with an echo.",
           surface="Bar", shape=1.0, mallet="Wood", decay=0.7, material="Wood", volume=10.5, barcustom=XYLO,
           fx=delay("1/8 D", 35.0, 4000.0, 20.0),
           pattern=arp("Up", "X56 X56 X.6 X5.", rate="1/16T", octaves=3, bpm=108)),
    preset("Arp - Music Box Waltz", "Hold a chord around C4. A small music box turns in three.",
           surface="Comb", combshape="Wooden", shape=0.3, material="Steel", volume=3.5, pin=0.25,
           pattern=arp("Up", "X.6 565 8.6 5.4", rate="1/8", octaves=2, bpm=108)),
    preset("Arp - Carousel", "Hold a chord around C3. Two combs in a large cabinet roll up and down three octaves.",
           surface="Comb", combshape="Grand", shape=0.5, material="Steel", volume=-3.5, unison=2, unidetune=2.5, unispread=60.0,
           pattern=arp("Up/Down", "X678 X687", rate="1/8T", octaves=3, bpm=96)),
    preset("Arp - Glass Rain", "Hold a chord around C5. Steel bars fall at random into an echo and a long room.",
           surface="Bar", shape=0.0, mallet="Metal", material="Steel", volume=9.5,
           fx=delay("1/8 D", 45.0, 6000.0, 25.0) | reverb(80.0, 4.0, 7000.0, 25.0),
           pattern=arp("Random", "X.5. 7..6 .8.5 .6.4", octaves=2, bpm=100)),
    preset("Arp - Tom Cycle", "Hold three or four keys around C3. Damped toms roll round the kit in the order you press them.",
           surface="Drumhead", shape=0.8, mallet="Rubber", hardness=0.6, volume=7.0, tensionbend=1.5, releasemute=0.55, air=0.8, shell=0.4,
           pattern=arp("Played", "X.6X .6X. X6.X 6X67", gate="8558 5585 8558 5555", swing=20.0, bpm=110)),
    preset("Arp - Snare March", "Hold one key around C4. A snare drum plays a two-bar figure with ghost notes and a roll.",
           surface="Drumhead", shape=0.7, mallet="Wood", hardness=0.7, decay=0.8, volume=1.5, releasemute=0.45, air=0.4, shell=0.4, shelltune=5.0, snare=1.0,
           fx=reverb(25.0, 0.8, 5000.0, 12.0),
           pattern=arp("Chord", "X..3 7.33 X.37 .373 X..3 7.33 X345 6789", swing=10.0, bpm=104)),
    preset("Arp - Triangle Groove", "Hold one key around C5. A triangle switches between closed and open strokes.",
           surface="Rod", rodshape="Triangle", mallet="Metal", hardness=0.6, material="Steel", volume=7.5, releasemute=0.95,
           pattern=arp("Chord", "85X. 85X5 85X. 8X58", gate="22T5 22T5 22T5 2822", swing=25.0, bpm=116)),
    preset("Arp - Factory Line", "Hold one key around C3. A tied bundle of rods stamps out a distorted machine rhythm.",
           surface="Rebar", rebarshape="12 rods", shape=0.6, hardness=0.65, material="Steel", volume=4.0, releasemute=0.85,
           fx=drive(30.0, 4500.0, -2.5) | reverb(40.0, 1.2, 3000.0, 18.0),
           pattern=arp("Played", "X..6 X.5. X.6X .57.", gate="8553 8535 8538 5355", bpm=118)),
    preset("Arp - Slow Gongs", "Hold two or three keys around C3. Gongs sound one after another; play hard for more bloom.",
           surface="Gong", shape=0.8, mallet="Felt", hardness=0.55, material="Brass", volume=5.0,
           pattern=arp("Up", "X.6.", rate="1/4", bpm=76)),
    preset("Arp - Spring Signals", "Hold a chord around C4. Pinging springs jump between octaves with an echo.",
           surface="Spring", springshape="Small", shape=0.3, material="Steel", volume=4.5, releasemute=0.4,
           fx=delay("1/8", 45.0, 5000.0, 28.0),
           pattern=arp("Random", "X..7 ..8. X.6. .7..", octs="000+ 0000 -000 0+00", bpm=122)),
    preset("Arp - Bending Plates", "Hold a chord around C4. Every note bends from a flat plate into a dome as the pattern climbs.",
           surface="Dome", shape=0.0, hardness=0.65, decay=1.2, volume=4.5, envamount=0.8, envattack=0.5, envdecay=5.0, releasemute=0.25,
           fx=delay("1/8 D", 35.0, 5000.0, 18.0) | reverb(50.0, 2.0, 6000.0, 15.0),
           pattern=arp("Up/Down", "X6.8 6X.6", rate="1/8", octaves=2, gate="8888 8888", bpm=104)),
]


# カテゴリーの順 (番号はこの順、同じカテゴリーの中は PRESETS に書いた順)
CATEGORIES = ["Mallet", "Morph", "Drum", "Bar", "Rod", "Gong", "Comb", "Rebar", "Scrap", "Spring", "Arp"]
EXT = ".bz16"


def ordered():
    cat = lambda name: CATEGORIES.index(name.split(" - ")[0])
    return sorted(PRESETS, key=lambda p: cat(p[0]))  # sorted は安定なので、カテゴリーの中は書いた順


def main():
    root = Path(__file__).resolve().parent.parent
    out = root / "presets" / "factory"
    out.mkdir(parents=True, exist_ok=True)
    old = [f.name for f in out.iterdir() if f.suffix in (".json", EXT)]  # 以前の番号・拡張子のファイル (書類の写しも消す)
    for name in old:
        (out / name).unlink()
    for i, (name, data) in enumerate(ordered(), 1):
        (out / f"{i:02d} {name}{EXT}").write_text(json.dumps(data, indent=2), encoding="utf-8")
    print(f"{len(PRESETS)} presets -> {out}")
    if "--no-copy" not in sys.argv:
        docs = Path.home() / "Documents" / "Etudes ouvertes" / "BZ-16" / "Presets" / "Factory"
        docs.mkdir(parents=True, exist_ok=True)
        for name in old:  # 書類の側は、以前このスクリプトが写したファイルだけを消す
            if (docs / name).exists():
                (docs / name).unlink()
        for f in out.glob("*" + EXT):
            shutil.copy2(f, docs / f.name)
        print(f"copied -> {docs}")


if __name__ == "__main__":
    main()
