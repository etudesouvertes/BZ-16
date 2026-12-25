"""試聴用の WAV (out/gong/listen2/): 長方形と丸い板、大きさ、非線形の強さ (Bloom)。叩く強さと接触時間は仮の値"""
import os
import numpy as np
import plate_vk as R, plate_lite as Q, render_gong as G
G.DIR = os.path.join(R.OUT, "listen2")

# 直径 (m): (力積 N·s, 接触時間 ms) を 弱・中・強・最強
HITS = {2.0: [(1, 14), (5, 11), (20, 8), (45, 7)], 1.0: [(.6, 8), (3, 6), (10, 4.5), (22, 4)], 0.5: [(.3, 5), (1.5, 4), (5, 3), (10, 2.5)]}

def four(T, hits, gap):
    """弱・中・強・最強を gap 秒ごとに同じ板へ (前の揺れが残ったまま叩く)"""
    return G.stereo(Q.run(T, [(0.02 + gap * i, J, ms) for i, (J, ms) in enumerate(hits)], gap * 4 + 8))

if __name__ == "__main__":
    big = Q.make_disc(1.0)
    G.save("1_round_2m_ff", G.stereo(Q.run(big, [(0.02, 45, 7)], 18)))
    G.save("2_rect_2m_ff", G.stereo(Q.run(Q.make(**Q.BEST), [(0.02, 45, 7)], 18)))
    G.save("3_round_2m_strong", G.stereo(Q.run(big, [(0.02, 20, 8)], 18)))
    G.save("4_rect_2m_strong", G.stereo(Q.run(Q.make(**Q.BEST), [(0.02, 20, 8)], 18)))
    for i, (d, gap) in enumerate(((2.0, 6), (1.0, 5), (0.5, 4))):
        G.REF_DB = None                          # 大きさごとに最大の音量をそろえる
        G.save(f"{5 + i}_round_{int(d * 100)}cm_soft_to_ff", four(Q.make_disc(d / 2), HITS[d], gap))
    T = Q.make_disc(0.5)
    G.REF_DB = None
    for i, b in enumerate((1.0, 0.1, 0.0)):      # 同じ叩き方で非線形だけ変える
        U = dict(T, K=T["K"] * b)
        G.save(f"{8 + i:02d}_round_100cm_bloom_{int(b * 100)}", G.stereo(Q.run(U, [(0.02, 10, 4.5)], 10, linear=b == 0)))
