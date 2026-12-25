"""オルゴールの歯 (片端を固定した鋼の薄板) のモード。Euler–Bernoulli の梁、Hermite 要素。

tip: 歯の先のおもり (歯の重さに対する比。歯の先 span の範囲に一様に付ける。span=0 なら先端の 1 点)
使い方: python tooth.py (照合)
"""
import functools

import numpy as np
from scipy.linalg import eigh


@functools.lru_cache(maxsize=None)
def modes(tip=0.0, span=0.2, n=8, ne=80):
    """長さ 1・重さ 1 の歯。戻り値: 最低モードとの周波数の比、先端の値 φ(1)、支えにかかる力の係数 Γ = ∫φ dm"""
    h = 1 / ne
    K = np.zeros((2 * ne + 2,) * 2)
    M = np.zeros_like(K)
    ke = np.array([[12, 6 * h, -12, 6 * h], [6 * h, 4 * h * h, -6 * h, 2 * h * h],
                   [-12, -6 * h, 12, -6 * h], [6 * h, 2 * h * h, -6 * h, 4 * h * h]]) / h**3
    me = np.array([[156, 22 * h, 54, -13 * h], [22 * h, 4 * h * h, 13 * h, -3 * h * h],
                   [54, 13 * h, 156, -22 * h], [-13 * h, -3 * h * h, -22 * h, 4 * h * h]]) * h / 420
    for e in range(ne):
        i = slice(2 * e, 2 * e + 4)
        K[i, i] += ke
        inside = span > 0 and (e + 0.5) * h > 1 - span
        M[i, i] += me * (1 + (tip / span if inside else 0))
    if span == 0:
        M[-2, -2] += tip
    one = np.zeros(2 * ne + 2)
    one[::2] = 1
    w2, V = eigh(K[2:, 2:], M[2:, 2:], subset_by_index=[0, n - 1])
    return np.sqrt(w2 / w2[0]), V[-2], one @ M[:, 2:] @ V, np.sqrt(np.sqrt(w2))


if __name__ == "__main__":
    r, _, g, b = modes()
    print("比", np.round(r[:4], 3), " 理論 1 6.267 17.547 34.386")
    print("Γ² の和 (歯の重さ 1 に近づく)", round(float((g**2).sum()), 3))
    print("先端に同じ重さの点: βL", np.round(modes(1.0, 0.0)[3][:3], 4), " 理論 1.2479 4.0311 7.1341")
    for t in (0, 0.25, 0.5, 1, 2):
        print(f"おもり {t}: 比", np.round(modes(t)[0][:4], 2))
