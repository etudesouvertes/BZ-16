"""C++ の有限要素法 (cpp/src/ShellFem.h) が使うメッシュと点を書き出す (ステップ5-1)。

輪郭は当面固定なので、三角形分割は Python (triangle) で作って埋め込む。
export_tables.py と同じ輪郭・同じ max_area なので、表を作ったときと同じメッシュになる。

出力 ../data/mesh/mesh.bin (little-endian):
  char[4] "BZM1"
  int32  nv, nt, nn, ng
  f64    bbox[4] (x0, y0, x1, y1)  高さのベジェ曲面の範囲
  f64    rise                      面の高低差 (m)。曲面は高低差がこの値になるよう縮尺する
  f64    verts[nv][2]
  int32  tris[nt][3]
  f64    norm[nn][2]   高低差を測る点 (curved.INSIDE、90x90 格子のうち輪郭の内側)
  f64    probe[ng][2]  表の格子点 (輪郭の外の点は内側へ寄せた位置、export_tables.make_grid)
"""
import os
import struct
import numpy as np
import curved as C
from plate import mesh_from_outline
from export_tables import MAX_AREA, make_grid

OUT = os.path.join("..", "data", "mesh")


def main():
    os.makedirs(OUT, exist_ok=True)
    m = mesh_from_outline(C.outline, MAX_AREA)
    p, t = m.p.T, m.t.T
    _, _, _, _, probe = make_grid(C.outline)
    norm = C.INSIDE
    (x0, y0), (x1, y1) = C.bbox
    with open(os.path.join(OUT, "mesh.bin"), "wb") as f:
        f.write(b"BZM1")
        f.write(struct.pack("<4i", len(p), len(t), len(norm), len(probe)))
        f.write(struct.pack("<5d", x0, y0, x1, y1, C.RISE))
        f.write(np.ascontiguousarray(p, "<f8").tobytes())
        f.write(np.ascontiguousarray(t, "<i4").tobytes())
        f.write(np.ascontiguousarray(norm, "<f8").tobytes())
        f.write(np.ascontiguousarray(probe, "<f8").tobytes())
    print(f"verts {len(p)}  tris {len(t)}  norm {len(norm)}  probe {len(probe)}  "
          f"{os.path.getsize(os.path.join(OUT, 'mesh.bin')) / 1e3:.0f} kB")


if __name__ == "__main__":
    main()
