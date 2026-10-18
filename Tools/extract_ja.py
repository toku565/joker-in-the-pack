"""
ソースコードの中の日本語の文字列を全部集めて、Tools/zh_hans.tsv に書く (日本語 <タブ> 簡体字中国語)。
すでに訳があるものは残し、新しい文字列だけ末尾に足す。
  python Tools/extract_ja.py
訳したら、python Tools/gen_zh.py で C++ の表を作り直す。
"""
import glob
import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "Source", "JokerInThePack")
TSV = os.path.join(ROOT, "Tools", "zh_hans.tsv")


def has_ja(s):
    return any(0x3040 <= ord(c) <= 0x30FF or 0x4E00 <= ord(c) <= 0x9FFF for c in s)


def decode(s):
    out = []
    i = 0
    while i < len(s):
        c = s[i]
        if c == "\\" and i + 1 < len(s):
            n = s[i + 1]
            out.append({"n": "\n", "t": "\t", '"': '"', "\\": "\\"}.get(n, n))
            i += 2
        else:
            out.append(c)
            i += 1
    return "".join(out)


def main():
    existing = {}
    order = []
    if os.path.exists(TSV):
        for line in open(TSV, encoding="utf-8").read().split("\n"):
            if not line or line.startswith("#"):
                continue
            k, _, v = line.partition("\t")
            existing[k.replace("\\n", "\n")] = v
            order.append(k.replace("\\n", "\n"))
    found = []
    for f in sorted(glob.glob(SRC + "/**/*", recursive=True)):
        if not f.endswith((".cpp", ".h")) or os.path.basename(f) in ("JIPLocalize.cpp", "JIPLocalize.h"):
            continue
        s = open(f, encoding="utf-8").read()
        for m in re.finditer(r'"((?:[^"\\]|\\.)*)"', s):
            t = decode(m.group(1))
            if has_ja(t) and t not in found:
                found.append(t)
    new = [t for t in found if t not in existing]
    with open(TSV, "a" if existing else "w", encoding="utf-8", newline="\n") as fp:
        for t in new:
            fp.write(t.replace("\n", "\\n") + "\t\n")
    print("existing", len(existing), "new", len(new), "total in source", len(found))


if __name__ == "__main__":
    main()
