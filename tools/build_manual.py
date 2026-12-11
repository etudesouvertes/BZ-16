"""マニュアルを 1 つの HTML ファイルにする（図・CSS を埋め込む）。AD-6 の build_manual.py を簡単にしたもの。

使い方（リポジトリの直下で）:
    python tools/build_manual.py [出力先のフォルダー]

- docs/manual/manual.<言語>.md を読み、@VERSION@ を CMakeLists.txt の版に置き換える
- 最初の「# 」の行を題、次の段落を副題にする
- pandoc で、図と CSS を埋め込んだ HTML にする（既定の出力先は build/manual）
"""
import io
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DOCS = os.path.join(ROOT, "docs", "manual")
LANGS = {"ja": "BZ-16 Manual (日本語).html", "en": "BZ-16 Manual (English).html"}


def version():
    text = io.open(os.path.join(ROOT, "CMakeLists.txt"), encoding="utf-8").read()
    return re.search(r"project\(\s*BZ16\s+VERSION\s+([0-9.]+)", text).group(1)


def build(lang, out_dir):
    src = io.open(os.path.join(DOCS, "manual." + lang + ".md"), encoding="utf-8").read().replace("@VERSION@", version())
    lines = src.split("\n")
    title = lines[0].lstrip("# ").strip()
    rest = "\n".join(lines[1:]).lstrip("\n")
    subtitle, _, body = rest.partition("\n\n")
    tmp = os.path.join(out_dir, "manual." + lang + ".tmp.md")
    io.open(tmp, "w", encoding="utf-8").write(body)
    out = os.path.join(out_dir, LANGS[lang])
    cmd = ["pandoc", tmp, "--from", "gfm+implicit_figures", "--to", "html5", "--standalone", "--embed-resources",
           "--toc", "--toc-depth", "2", "--resource-path", DOCS, "--css", os.path.join(DOCS, "manual.css"),
           "--metadata", "title=" + title, "--metadata", "subtitle=" + subtitle.strip(), "--metadata", "lang=" + lang,
           "--metadata", "toc-title=" + ("目次" if lang == "ja" else "Contents"), "-o", out]
    subprocess.run(cmd, check=True)
    os.remove(tmp)
    print(out, os.path.getsize(out) // 1024, "KB")


def main():
    out_dir = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else os.path.join(ROOT, "build", "manual")
    os.makedirs(out_dir, exist_ok=True)
    for lang in LANGS:
        build(lang, out_dir)


if __name__ == "__main__":
    main()
