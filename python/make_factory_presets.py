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


# surface は以前の Surface の名前 (Dome〜Free・Custom・Drumhead・Bar・Rod)。書き出しでは Body と形に分ける (plugin/Source/BodyParams.h)
PLATE_SHAPES = ("Dome", "Saddle", "Gutter", "Free", "Custom")


def body_of(surface):
    return "Plate" if surface in PLATE_SHAPES else {"Drumhead": "Drum", "Bar": "Bar", "Rod": "Rod"}[surface]


def preset(name, note, surface="Dome", exciter="Mallet", bowmode="Low", shape=0.0, mallet="Classic", hardness=0.5,
           decay=1.0, pressure=1.0, speed=1.0, volume=-6.0, custom=FLAT, outline="Rounded square",
           material="Aluminium", width=0.7, edge="Free", envamount=0.0, envattack=0.0, envdecay=1.0, lforate=1.0, lfodepth=0.0,
           tensionbend=0.0, releasemute=0.0, air=0.0, kettle=0.0, shell=0.0, shelltune=0.0, snare=0.0, rodshape="Straight"):
    return name, {
        "format": "BZ-16 preset",
        "version": 1,
        "note": note,
        "params": {
            "body": body_of(surface), "plateshape": surface if surface in PLATE_SHAPES else "Dome",
            "drumshape": "Custom" if surface == "Drumhead" and outline != "Rounded square" else "Standard",
            "barprofile": "Standard", "exciter": exciter, "bowmode": bowmode,
            "pressure": pressure, "speed": speed, "shape": shape,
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


PRESETS = [
    # マレット
    preset("Mallet - Flat Plate", "The plain aluminium plate. Turn Shape to bend it into a dome.",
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
    # 弓
    preset("Bow - Singing Plate", "The flat plate bowed on its lowest mode.",
           surface="Dome", volume=-12.0, exciter="Bow", bowmode="Low", shape=0.0),
    preset("Bow - Dome Mid", "A half-domed plate bowed on the middle mode. Turn Shape while holding a note.",
           surface="Dome", volume=-13.5, exciter="Bow", bowmode="Mid", shape=0.5),
    preset("Bow - Free High", "The free-form surface bowed on the high mode.",
           surface="Free", volume=-10.5, exciter="Bow", bowmode="High", shape=0.7, pressure=1.1),
    preset("Bow - Ellipse Saddle", "An elliptic saddle (Custom) bowed on its lowest mode.",
           surface="Custom", volume=-14.0, exciter="Bow", bowmode="Low", shape=0.5, custom=SADDLE, outline="Ellipse"),
    preset("Bow - Triangle Corner", "A rounded triangle with one corner raised (Custom), lowest mode.",
           surface="Custom", volume=-10.5, exciter="Bow", bowmode="Low", shape=0.8, custom=CORNER, outline="Rounded triangle"),
    # フィードバック
    preset("Feedback - Gutter Low", "E-bow style feedback on a gutter, lowest mode.",
           surface="Gutter", volume=-16.0, exciter="Feedback", bowmode="Low", shape=0.4),
    preset("Feedback - Saddle High", "Feedback on a saddle, high mode. Glassy.",
           surface="Saddle", volume=-14.0, exciter="Feedback", bowmode="High", shape=0.8, pressure=1.2),
    preset("Feedback - Peanut Ridge", "Feedback on a peanut-shaped plate with a ridge (Custom).",
           surface="Custom", volume=-15.5, exciter="Feedback", bowmode="Low", shape=0.6, custom=RIDGE, outline="Peanut"),
    # 変形向け (Shape を動かして使う)
    preset("Morph - Free Plate", "Starts flat. Strike a chord and sweep Shape to hear the partials move.",
           surface="Free", shape=0.0, hardness=0.6, decay=3.0, volume=-1.0),
    preset("Morph - Bowed Wave", "Starts flat (Custom wave). Hold a bowed note and sweep Shape.",
           surface="Custom", volume=-13.0, exciter="Bow", bowmode="Low", shape=0.0, custom=WAVE, outline="Rounded rectangle"),
    # 変形量の自動化 (Shape modulation)
    preset("Morph - Bending Bell", "Strike a flat plate; it slowly bends into a dome by itself (shape envelope).",
           surface="Dome", shape=0.0, hardness=0.7, decay=2.5, volume=-3.5, envamount=1.0, envattack=1.5, envdecay=10.0),
    preset("Morph - Gong Swell", "Struck fully curved, the saddle relaxes back to flat. A gong-like downward sweep.",
           surface="Saddle", shape=0.0, hardness=0.55, decay=3.0, volume=0.5, envamount=1.0, envattack=0.0, envdecay=2.0),
    preset("Morph - Shimmer Bow", "A bowed saddle with a gentle shape LFO: timbre and pitch waver together.",
           surface="Saddle", volume=-12.5, exciter="Bow", bowmode="Low", shape=0.4, lforate=5.0, lfodepth=0.15),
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
    preset("Drum - Bowed Kettle", "A bowed kettle drum: a steady, hollow drone that follows the key.",
           surface="Drumhead", exciter="Bow", bowmode="Low", shape=1.0, decay=1.0, volume=-12.5, outline="Circle",
           air=0.6, kettle=0.8, shell=0.3),
    # 棒 (Bar・Rod、2026-12-14)
    preset("Bar - Marimba Bar", "A wooden bar with a deep undercut (1:4:10 overtones), struck with a felt mallet.",
           surface="Bar", shape=1.0, mallet="Felt", hardness=0.45, decay=1.0, material="Wood", volume=7.5),
    preset("Bar - Vibe Bar", "An aluminium bar with an undercut and a rubber mallet. Long, clear ring.",
           surface="Bar", shape=1.0, mallet="Rubber", hardness=0.5, decay=1.5, volume=2.5),
    preset("Bar - Bowed Bar", "A half-undercut aluminium bar bowed near its end, like a bowed vibraphone.",
           surface="Bar", exciter="Bow", bowmode="Low", shape=0.5, decay=1.0, volume=-11.5),
    preset("Rod - Tuning Fork", "A steel rod bent into a U, tapped with a rubber mallet. A pure, long tone.",
           surface="Rod", rodshape="Fork", mallet="Rubber", hardness=0.4, decay=2.0, material="Steel", volume=3.5),
    preset("Rod - Triangle", "A steel triangle struck with a metal beater. Bright and shimmering.",
           surface="Rod", rodshape="Triangle", mallet="Metal", hardness=0.7, decay=1.5, material="Steel", volume=3.0),
    preset("Rod - Bowed Helix", "A bowed steel coil. A steady tone over closely packed overtones.",
           surface="Rod", rodshape="Helix", exciter="Bow", bowmode="Low", decay=1.0, material="Steel", volume=-13.0),
    preset("Rod - Wire Feedback", "A freely bent wire held in feedback on its middle mode.",
           surface="Rod", rodshape="Wire", exciter="Feedback", bowmode="Mid", decay=1.0, material="Steel", volume=-18.0),
]


# カテゴリーの順 (番号はこの順、同じカテゴリーの中は PRESETS に書いた順)
CATEGORIES = ["Mallet", "Bow", "Feedback", "Morph", "Drum", "Bar", "Rod"]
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
