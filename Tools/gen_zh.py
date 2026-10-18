"""Tools/zh_hans.tsv から、C++ の表 (Source/JokerInThePack/Game/JIPLocalizeZhData.inl) を作る。
  python Tools/gen_zh.py
"""
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TSV = os.path.join(ROOT, "Tools", "zh_hans.tsv")
OUT = os.path.join(ROOT, "Source", "JokerInThePack", "Game", "JIPLocalizeZhData.inl")


def esc(s):
    return s.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\n")


def main():
    rows = []
    for line in open(TSV, encoding="utf-8").read().split("\n"):
        if not line or line.startswith("#"):
            continue
        k, _, v = line.partition("\t")
        if not v:
            continue
        rows.append((k.replace("\n", "\n"), v.replace("\n", "\n")))
    with open(OUT, "w", encoding="utf-8", newline="\n") as fp:
        fp.write("// Tools/gen_zh.py が Tools/zh_hans.tsv から作る。直接は編集しない。\n")
        for k, v in rows:
            fp.write('{ TEXT("%s"), TEXT("%s") },\n' % (esc(k), esc(v)))
    print(len(rows), "entries")


if __name__ == "__main__":
    main()
