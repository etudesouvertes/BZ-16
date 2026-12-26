"""モードの数の確認: LDL の符号で「ある周波数より下のモードの数」を数え、eigsh の結果と比べる。"""
import os, sys
sys.path.insert(0, os.path.dirname(__file__))
import numpy as np
from scipy.linalg import eigh_tridiagonal, eig_banded
import coil as C, rodfem as R
name = sys.argv[1]; d, D, turns, pitch = C.COILS[name]
geo, length = C.geometry(d, D, turns, pitch)
K, M = R.assemble(geo["nodes"], geo["frames"], geo["sec"], geo["mat"])
n = K.shape[0]; fr = np.arange(6, n - 6)
K = K[fr][:, fr].tocsr(); M = M[fr][:, fr].tocsr()
f = np.load(os.path.join(C.OUT, name + ".npz"))["f"]
nb = K.shape[0] // 6
kb = np.array([K[6*i:6*i+6, 6*i:6*i+6].toarray() for i in range(nb)]); mb = np.array([M[6*i:6*i+6, 6*i:6*i+6].toarray() for i in range(nb)])
ko = np.array([K[6*i:6*i+6, 6*i+6:6*i+12].toarray() for i in range(nb-1)]); mo = np.array([M[6*i:6*i+6, 6*i+6:6*i+12].toarray() for i in range(nb-1)])
def below(hz):  # ブロック三重対角の消去で負の固有値を数える
    w = (2*np.pi*hz)**2; S = kb[0]-w*mb[0]; c = int((np.linalg.eigvalsh(S) < 0).sum())
    for i in range(1, nb):
        o = ko[i-1]-w*mo[i-1]; S = kb[i]-w*mb[i]-o.T@np.linalg.solve(S, o); S = (S+S.T)/2
        c += int((np.linalg.eigvalsh(S) < 0).sum())
    return c
print(name, [(h, below(h), int((f < h).sum())) for h in (500, 1000, 2000, 4000, 6000, 8000, 11900)], "min gap", np.diff(f).min(), flush=True)
