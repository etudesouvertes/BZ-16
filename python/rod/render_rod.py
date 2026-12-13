"""棒の試作の音を out/rod/ に書き出す。python/ で実行: python rod/render_rod.py
1 まっすぐな棒を叩く (一様・マリンバ風に削った棒)、削り方を鳴らしたまま変える
2 曲がった棒 5 種を叩く (形は固定)
3 まっすぐ → U 字・三角・らせん・自由な曲線へ変形しながら鳴らす (マレットの和音、弓、フィードバック)
4 丸い棒を弓で、向きを 3 通りに変えて比べる"""
import os, sys, time
sys.path.insert(0, os.path.dirname(__file__))
import numpy as np
from scipy.io import wavfile
import rodfem as R
import rodsim as S
import tables as T

OUT = os.path.join(os.path.dirname(__file__), "..", "..", "out", "rod")
NOTE = lambda n: 440.0 * 2 ** ((n - 69) / 12)
SR = S.SR


def save(name, y):
    os.makedirs(OUT, exist_ok=True)
    y = y / (np.max(np.abs(y)) + 1e-12) * 0.89
    fade = int(0.02 * SR)
    y[-fade:] *= np.linspace(1, 0, fade)
    wavfile.write(os.path.join(OUT, name + ".wav"), SR, (y * 32767).astype(np.int16))
    print(f"  {name}.wav")


def lock_pitch(tab):
    """段ごとに、いちばん低いモードを最初の段の高さにそろえる (形で音程を変えず、倍音の並びだけ変える)。"""
    lo = tab.F.min(axis=1)
    tab.F = tab.F * (lo[0] / lo)[:, None]
    return tab


def tri(t, t0=1.0, t1=3.5, t2=6.0):
    """変形量 0 → 1 → 0 (1〜3.5 秒で上げ、3.5〜6 秒で戻す)。"""
    return 0.0 if t < t0 else (t - t0) / (t1 - t0) if t < t1 else 1 - (t - t1) / (t2 - t1) if t < t2 else 0.0


def mallet_notes(tab, amount, notes, dur, base=None):
    """notes: [(時刻, ノート, 強さ)]。周波数の倍率は、最初の段のいちばん低いモードが鍵盤の音程になるように。"""
    f1 = tab.F[0].min() if base is None else base
    y = np.zeros(int(dur * SR))
    for t0, nn, vel in notes:
        ratio = NOTE(nn) / f1
        seg, _ = S.render(tab, lambda t, t0=t0: amount(t + t0), dur - t0, ratio, mallet=(0.0, vel, 0.001 * 261.63 / NOTE(nn)))
        i0 = int(t0 * SR)
        y[i0:i0 + len(seg)] += seg[: len(y) - i0]
    return y


def pick_bow(tab, ratio, target, amount0=0.0):
    """弓の動作点を探す: 近傍 (3×3) の成功数が最大の点。成功は、最後に狙ったモード (周波数 2% 以内の対を含む) が
    エネルギーの 80% 以上で、振幅が 0.01 以上。"""
    Fbs = np.geomspace(0.03, 3.0, 9)
    vbs = np.array([0.05, 0.1, 0.15, 0.2, 0.3])
    f = tab.F[0]
    grp = np.abs(f / f[target] - 1) < 0.02
    ok = np.zeros((len(Fbs), len(vbs)), bool)
    for i, Fb in enumerate(Fbs):
        for j, vb in enumerate(vbs):
            _, e = S.render(tab, lambda t: amount0, 2.0, ratio, bow=dict(Fb=Fb / ratio, vb=vb, target=target, attack=0.2))
            ok[i, j] = e[grp].sum() / e.sum() > 0.8 and np.sqrt(e.sum()) > 0.01
    pad = np.pad(ok, 1).astype(int)
    nb = sum(pad[1 + di:1 + di + len(Fbs), 1 + dj:1 + dj + len(vbs)] for di in (-1, 0, 1) for dj in (-1, 0, 1))
    nb = np.where(ok, nb, -1)
    i, j = np.unravel_index(np.argmax(nb), nb.shape)
    return Fbs[i], vbs[j], int(nb[i, j]), int(ok.sum())


def main():
    t_all = time.time()
    C3, C4, C5 = 48, 60, 72
    scale = [(0.1, C3, 0.7), (1.6, C4, 0.7), (3.1, C5, 0.7), (4.6, C4, 0.7), (4.6, 64, 0.7), (4.6, 67, 0.7)]
    chord_morph = [(0.1, C4, 0.7), (0.1, 64, 0.7), (0.1, 67, 0.7)]
    report = []

    # ---------------------------------------------------------------- 1 まっすぐな棒
    print("1 まっすぐな棒 (アルミ 0.4×0.05×0.02 m)")
    bar_pts = ((0.42, (0, 0, 1)), (0.01, (0, 0, 1)), (0.30, (0, 0, 1)))  # 打点・弓 (端)・収音、上下の向き
    tab_u, _ = T.build(lambda a: R.bar(depth=0.0), [0.0, 1.0], *bar_pts)
    save("1a_bar_uniform_scale", mallet_notes(tab_u, lambda t: 0.0, scale, 8.0))
    tab_t, _ = T.build(lambda a: R.bar(depth=0.65, width=0.8), [0.0, 1.0], *bar_pts)
    save("1b_bar_tuned_1-4-10_scale", mallet_notes(tab_t, lambda t: 0.0, scale, 8.0))
    am = np.linspace(0, 1, 21)
    tab_m, info = T.build(lambda a: R.bar(depth=0.65 * a, width=0.8), am, *bar_pts)
    lock_pitch(tab_m)
    report.append(f"bar undercut morph: min MAC {info['minmac']:.3f}, solve {info['solve_ms']:.0f} ms")
    save("1c_bar_undercut_morph_chord", mallet_notes(tab_m, tri, chord_morph, 8.0))
    # 削り方を動かしながら、和音を叩き続ける (0.5 秒ごと)
    rep = [(0.1 + 0.5 * k, n, 0.6) for k in range(14) for n in ((C4, 64, 67) if k % 2 == 0 else (C3,))]
    save("1d_bar_undercut_morph_repeated", mallet_notes(tab_m, lambda t: 0.5 - 0.5 * np.cos(2 * np.pi * t / 7.0), rep, 8.0))

    # ---------------------------------------------------------------- 2 曲がった棒 (固定)
    print("2 曲がった棒 (鋼 0.6 m、直径 8 mm)")
    rod_pts = ((0.15, (0, 0.6, 0.8)), (0.03, (0, 0.6, 0.8)), (0.85, (0.3, 0.7, 0.65)))
    for name in R.ROD_SHAPES:
        tab, info = T.build(lambda a, name=name: R.rod(name, 1.0), [0.0, 1.0], *rod_pts)
        save(f"2_{name}_scale", mallet_notes(tab, lambda t: 0.0, scale, 8.0))

    # ---------------------------------------------------------------- 3 変形
    print("3 変形 (まっすぐ → 形、1〜3.5 秒で曲げ、6 秒で戻す)")
    am81 = np.linspace(0, 1, 81)  # 曲がった棒はモードの入れ替わりが多いので細かく
    for name in ("u", "triangle", "helix", "free"):
        tab, info = T.build(lambda a, name=name: R.rod(name, a), am81, *rod_pts)
        f_phys = tab.F.min(axis=1)
        report.append(f"{name}: MAC<0.5 (low 20 modes) {int((info['macs'][:, :20] < 0.5).sum())}, solve {info['solve_ms']:.0f} ms, "
                      f"lowest {f_phys[0]:.1f} → {f_phys[-1]:.1f} Hz ({1200 * np.log2(f_phys[-1] / f_phys[0]):+.0f} cent)")
        if name == "helix":  # 物理どおり (音程も動く) の版も 1 つ
            save(f"3_{name}_morph_chord_free_pitch", mallet_notes(tab, tri, chord_morph, 8.0))
        tabL = lock_pitch(S.Table(tab.amounts, tab.F.copy(), tab.PS, tab.PB, tab.PP))
        save(f"3_{name}_morph_chord", mallet_notes(tabL, tri, chord_morph, 8.0))
        # 弓・フィードバック: まっすぐな形でいちばん低いモードを C4 に
        ratio = NOTE(C4) / tabL.F[0, 0]
        Fb, vb, nbh, nok = pick_bow(tabL, ratio, 0)
        report.append(f"  bow at straight: Fb {Fb:.3f} vb {vb:.2f} (neighbours {nbh}/9, ok {nok}/45)")
        y, e = S.render(tabL, tri, 8.0, ratio, bow=dict(Fb=Fb / ratio, vb=vb, target=0, attack=0.2, release=7.0))
        save(f"3_{name}_morph_bow", y)
        y, e = S.render(tabL, tri, 8.0, ratio, feedback=dict(gain=0.05 / ratio, target=0, release=7.0))
        save(f"3_{name}_morph_feedback", y)
        # 持続の確認: 曲げきった時点 (3.5 秒) と戻した後 (7 秒) で、狙ったモード (追跡した 0 番と 2% 以内の対) の割合
        for kind, kw in (("bow", dict(bow=dict(Fb=Fb / ratio, vb=vb, target=0, attack=0.2))),
                         ("feedback", dict(feedback=dict(gain=0.05 / ratio, target=0)))):
            sh = []
            for tend, step in ((3.5, -1), (7.0, 0)):
                _, e = S.render(tabL, tri, tend, ratio, **kw)
                grp = np.abs(tabL.F[step] / tabL.F[step, 0] - 1) < 0.02
                sh.append(f"{e[grp].sum() / e.sum():.2f} (amp {np.sqrt(e.sum()):.3f}, top mode {int(np.argmax(e))})")
            report.append(f"  {kind}: share at full bend {sh[0]}, after return {sh[1]}")

    # ---------------------------------------------------------------- 4 弓の向き
    print("4 弓の向き (まっすぐな丸い棒、端を弓で、C4)")
    for label, coeff in (("N", (0, 1, 0)), ("B", (0, 0, 1)), ("diagonal", (0, 0.7071, 0.7071))):
        tab, _ = T.build(lambda a: R.rod("straight", 0.0), [0.0, 1.0], (0.15, (0, 0.6, 0.8)), (0.03, coeff), (0.85, (0.3, 0.7, 0.65)))
        tgt = int(np.argmax(np.abs(tab.PB[0, :2]))) if label != "diagonal" else 0
        ratio = NOTE(C4) / tab.F[0, 0]
        Fb, vb, nbh, nok = pick_bow(tab, ratio, tgt)
        y, e = S.render(tab, lambda t: 0.0, 4.0, ratio, bow=dict(Fb=Fb / ratio, vb=vb, target=tgt, attack=0.2, release=3.0))
        sh = e[:2] / e.sum()
        report.append(f"bow direction {label}: target {tgt}, Fb {Fb:.3f} vb {vb:.2f} (nb {nbh}), energy share of pair {np.round(sh, 2)}")
        save(f"4_bow_direction_{label}", y)

    print("\n".join(report))
    print(f"total {time.time() - t_all:.0f} s")


if __name__ == "__main__":
    main()
