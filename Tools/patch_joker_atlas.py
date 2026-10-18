"""既存の T_CardAtlas.png の、ジョーカー (52..61) の絵だけを描き直す (ほかのカード・山の表面は触らない)。
使い方: python patch_joker_atlas.py   (そのあと UE で T_CardAtlas を取り込み直す: Tools/reimport_atlas.py)"""
import os

from PIL import Image, ImageDraw

import joker_art
import make_card_atlas as M

path = os.path.join(M.OUT_DIR, "T_CardAtlas.png")
atlas = Image.open(path).convert("RGB")
w, h = int(M.CELL_W * (1 - 2 * M.MARGIN)) * M.SS, int(M.CELL_H * (1 - 2 * M.MARGIN)) * M.SS
for j in range(len(joker_art.DESIGNS)):
    index = 52 + j
    img = joker_art.make_joker(j, w, h)
    x0, y0, x1, y1 = M.cell_rect(index)
    cx0, cy0 = int((index % M.COLS) * M.CELL_W), int((index // M.COLS) * M.CELL_H)
    cx1, cy1 = int(((index % M.COLS) + 1) * M.CELL_W), int(((index // M.COLS) + 1) * M.CELL_H)
    ImageDraw.Draw(atlas).rectangle([cx0, cy0, cx1, cy1], fill=img.getpixel((2, 2)))
    atlas.paste(img.resize((x1 - x0, y1 - y0), Image.LANCZOS), (x0, y0))
atlas.save(path, optimize=True)
print("patched", path)
