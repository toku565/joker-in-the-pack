"""
カード絵柄のテクスチャを作る (仮アート)。
  python Tools/make_card_atlas.py
出力:
  RawAssets/Textures/T_CardAtlas.png   8192x8192, 14列 x 10行 (1枚あたり約550x770px)
  RawAssets/Textures/T_PileSurface.png 2048x2048, 山の塊の表面 (タイル)

アトラスの並び (Source/JokerInThePack/Core/JIPCoreTypes.h と一致させること)
  0..51  表 (スート*13 + ランク-1)  スート順: Spade, Heart, Diamond, Club
  52..71 ジョーカー 1..20
  72..74 偽ジョーカー (広告カード・ルールカード・スコアカード)
  80..95 裏柄 0..15
各セルの内側 94% (余白 3%) にカードを描く。マテリアル側も同じ余白で読む。
ジョーカーの絵柄は仮。Balatro と被らないよう、ピクセルアートではなく版画風の線画にしていく予定。
"""
import math
import os
import random

from PIL import Image, ImageDraw, ImageFilter, ImageFont

import joker_art

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT_DIR = os.path.join(ROOT, "RawAssets", "Textures")

ATLAS = 8192
COLS, ROWS = 14, 10
CELL_W, CELL_H = ATLAS / COLS, ATLAS / ROWS
MARGIN = 0.03
SS = 2  # スーパーサンプリング

PAPER = (244, 239, 227)
RED = (176, 22, 46)
BLACK = (26, 24, 28)
GOLD = (196, 152, 64)

FONT_DIRS = ["/usr/share/fonts/truetype/dejavu", "C:/Windows/Fonts"]
# Windows には DejaVu が無い (スートの記号が消えてしまう)。matplotlib に同梱の DejaVu を探す: pip install matplotlib
try:
    import matplotlib
    FONT_DIRS.append(os.path.join(os.path.dirname(matplotlib.__file__), "mpl-data", "fonts", "ttf"))
except ImportError:
    pass


def font(name, size):
    for d in FONT_DIRS:
        p = os.path.join(d, name)
        if os.path.exists(p):
            return ImageFont.truetype(p, size)
    raise SystemExit("font not found: %s  (pip install matplotlib で DejaVu が入る)" % name)


SUIT_CHARS = ["\u2660", "\u2665", "\u2666", "\u2663"]
SUIT_COLORS = [BLACK, RED, RED, BLACK]
RANKS = ["A", "2", "3", "4", "5", "6", "7", "8", "9", "10", "J", "Q", "K"]

JOKERS = [
    ("The Runner", 0), ("The Mole", 0), ("The Hoarder", 0), ("The Magician", 0),
    ("The Miser", 1), ("The Gambler", 1), ("The Packer", 1),
    ("The Foreman", 2), ("The Seer", 2),
    ("The Dealer", 3),
]
RARITY_INK = [(32, 96, 104), (30, 70, 150), (110, 40, 140), (150, 105, 20)]

# 標準的なピップ配置 (x, y は 0..1 の中央枠内, 下半分は上下反転)
PIPS = {
    1: [(0.5, 0.5)],
    2: [(0.5, 0.0), (0.5, 1.0)],
    3: [(0.5, 0.0), (0.5, 0.5), (0.5, 1.0)],
    4: [(0, 0), (1, 0), (0, 1), (1, 1)],
    5: [(0, 0), (1, 0), (0.5, 0.5), (0, 1), (1, 1)],
    6: [(0, 0), (1, 0), (0, 0.5), (1, 0.5), (0, 1), (1, 1)],
    7: [(0, 0), (1, 0), (0.5, 0.25), (0, 0.5), (1, 0.5), (0, 1), (1, 1)],
    8: [(0, 0), (1, 0), (0.5, 0.25), (0, 0.5), (1, 0.5), (0.5, 0.75), (0, 1), (1, 1)],
    9: [(0, 0), (1, 0), (0, 1 / 3), (1, 1 / 3), (0.5, 0.5), (0, 2 / 3), (1, 2 / 3), (0, 1), (1, 1)],
    10: [(0, 0), (1, 0), (0.5, 1 / 6), (0, 1 / 3), (1, 1 / 3), (0, 2 / 3), (1, 2 / 3), (0.5, 5 / 6), (0, 1), (1, 1)],
}


def card_canvas(w, h, bg=PAPER):
    img = Image.new("RGB", (w, h), bg)
    return img, ImageDraw.Draw(img)


def draw_glyph(img, ch, cx, cy, size, color, rotate=False):
    """文字を中心合わせで描く (rotate=True で 180 度回転)"""
    f = font("DejaVuSans.ttf", int(size))
    box = f.getbbox(ch)
    gw, gh = box[2] - box[0], box[3] - box[1]
    tile = Image.new("RGBA", (gw + 8, gh + 8), (0, 0, 0, 0))
    ImageDraw.Draw(tile).text((4 - box[0], 4 - box[1]), ch, font=f, fill=color + (255,))
    if rotate:
        tile = tile.rotate(180)
    img.paste(tile, (int(cx - tile.width / 2), int(cy - tile.height / 2)), tile)


def draw_text_center(img, text, cx, cy, size, color, fname="DejaVuSerif-Bold.ttf", rotate=False):
    f = font(fname, int(size))
    box = f.getbbox(text)
    gw, gh = box[2] - box[0], box[3] - box[1]
    tile = Image.new("RGBA", (gw + 8, gh + 8), (0, 0, 0, 0))
    ImageDraw.Draw(tile).text((4 - box[0], 4 - box[1]), text, font=f, fill=color + (255,))
    if rotate:
        tile = tile.rotate(180)
    img.paste(tile, (int(cx - tile.width / 2), int(cy - tile.height / 2)), tile)


def border(d, w, h, color, inset, width):
    d.rounded_rectangle([inset, inset, w - inset, h - inset], radius=inset * 1.2, outline=color, width=width)


def make_face(suit, rank, w, h):
    img, d = card_canvas(w, h)
    col = SUIT_COLORS[suit]
    ch = SUIT_CHARS[suit]
    label = RANKS[rank - 1]
    # 角のインデックス
    for rot in (False, True):
        cx = w * 0.11 if not rot else w * 0.89
        cy0 = h * 0.085 if not rot else h * 0.915
        sign = 1 if not rot else -1
        draw_text_center(img, label, cx, cy0, h * 0.085, col, rotate=rot)
        draw_glyph(img, ch, cx, cy0 + sign * h * 0.075, h * 0.07, col, rotate=rot)

    if rank == 1:
        # エース: 大きなスート + 細い飾り枠
        draw_glyph(img, ch, w / 2, h / 2, h * 0.38 if suit != 0 else h * 0.44, col)
        d.ellipse([w * 0.2, h * 0.3, w * 0.8, h * 0.7], outline=GOLD, width=max(2, int(w * 0.006)))
    elif rank <= 10:
        x0, x1 = w * 0.3, w * 0.7
        y0, y1 = h * 0.2, h * 0.8
        for (px, py) in PIPS[rank]:
            cx = x0 + (x1 - x0) * px
            cy = y0 + (y1 - y0) * py
            draw_glyph(img, ch, cx, cy, h * 0.13, col, rotate=py > 0.5)
    else:
        # 絵札: 版画風の枠 + 大きなモノグラム + 上下対称
        fx0, fy0, fx1, fy1 = w * 0.2, h * 0.17, w * 0.8, h * 0.83
        d.rectangle([fx0, fy0, fx1, fy1], outline=col, width=max(2, int(w * 0.008)))
        d.rectangle([fx0 + w * 0.02, fy0 + w * 0.02, fx1 - w * 0.02, fy1 - w * 0.02], outline=GOLD, width=max(1, int(w * 0.004)))
        # 斜めのハッチング
        hatch = Image.new("RGBA", (w, h), (0, 0, 0, 0))
        hd = ImageDraw.Draw(hatch)
        step = max(6, int(w * 0.035))
        for k in range(-h, w + h, step):
            hd.line([(k, 0), (k + h, h)], fill=col + (28,), width=max(1, int(w * 0.004)))
        mask = Image.new("L", (w, h), 0)
        ImageDraw.Draw(mask).rectangle([fx0 + w * 0.03, fy0 + w * 0.03, fx1 - w * 0.03, fy1 - w * 0.03], fill=255)
        img.paste(hatch, (0, 0), Image.composite(hatch, Image.new("RGBA", (w, h), (0, 0, 0, 0)), mask))
        mid = h * 0.5
        d.line([(fx0, mid), (fx1, mid)], fill=col, width=max(1, int(w * 0.004)))
        draw_text_center(img, label, w / 2, h * 0.36, h * 0.2, col)
        draw_text_center(img, label, w / 2, h * 0.64, h * 0.2, col, rotate=True)
        draw_glyph(img, ch, w * 0.33, h * 0.25, h * 0.07, col)
        draw_glyph(img, ch, w * 0.67, h * 0.75, h * 0.07, col, rotate=True)
    border(d, w, h, (210, 200, 180), w * 0.035, max(1, int(w * 0.004)))
    return img


def jester_hat(d, cx, cy, s, ink, accent):
    """3本の角がある道化帽 + 鈴"""
    base_y = cy + s * 0.35
    pts_l = [(cx - s * 0.55, base_y), (cx - s * 0.75, cy - s * 0.55), (cx - s * 0.1, base_y)]
    pts_m = [(cx - s * 0.25, base_y), (cx, cy - s * 0.75), (cx + s * 0.25, base_y)]
    pts_r = [(cx + s * 0.1, base_y), (cx + s * 0.75, cy - s * 0.55), (cx + s * 0.55, base_y)]
    d.polygon(pts_l, fill=accent, outline=ink)
    d.polygon(pts_r, fill=accent, outline=ink)
    d.polygon(pts_m, fill=ink, outline=ink)
    d.rounded_rectangle([cx - s * 0.6, base_y - s * 0.02, cx + s * 0.6, base_y + s * 0.16], radius=s * 0.05, fill=ink)
    for (bx, by) in [(cx - s * 0.75, cy - s * 0.55), (cx, cy - s * 0.75), (cx + s * 0.75, cy - s * 0.55)]:
        r = s * 0.08
        d.ellipse([bx - r, by - r, bx + r, by + r], fill=GOLD, outline=ink)
    # 顔 (仮面)
    fy = base_y + s * 0.42
    d.ellipse([cx - s * 0.32, fy - s * 0.26, cx + s * 0.32, fy + s * 0.34], fill=PAPER, outline=ink, width=max(2, int(s * 0.03)))
    for ex in (-0.12, 0.12):
        d.arc([cx + s * ex - s * 0.07, fy - s * 0.06, cx + s * ex + s * 0.07, fy + s * 0.04], 200, 340, fill=ink, width=max(2, int(s * 0.025)))
    d.arc([cx - s * 0.14, fy + s * 0.02, cx + s * 0.14, fy + s * 0.2], 20, 160, fill=ink, width=max(2, int(s * 0.025)))


def make_joker(idx, w, h):
    name, rarity = JOKERS[idx]
    ink = RARITY_INK[rarity]
    rnd = random.Random(1000 + idx)
    hue_shift = rnd.uniform(-25, 25)
    accent = tuple(max(0, min(255, int(c + hue_shift * (1 if i == idx % 3 else -0.5)))) for i, c in enumerate((200, 60, 70)))
    img, d = card_canvas(w, h)
    # 背景の放射線
    rays = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    rd = ImageDraw.Draw(rays)
    n = 18 + idx % 7
    for k in range(n):
        a0 = 2 * math.pi * k / n
        a1 = a0 + math.pi / n
        R = max(w, h)
        rd.polygon([(w / 2, h * 0.45), (w / 2 + R * math.cos(a0), h * 0.45 + R * math.sin(a0)),
                    (w / 2 + R * math.cos(a1), h * 0.45 + R * math.sin(a1))], fill=ink + (22,))
    img.paste(rays, (0, 0), rays)
    jester_hat(d, w / 2, h * 0.4, w * 0.36, ink, accent)
    # 角の JOKER 縦書き
    for rot in (False, True):
        letters = "JOKER"
        for i, c in enumerate(letters):
            y = h * (0.07 + i * 0.055)
            if rot:
                draw_text_center(img, c, w * 0.89, h - y, h * 0.048, ink, rotate=True)
            else:
                draw_text_center(img, c, w * 0.11, y, h * 0.048, ink)
    # 名前
    nm = name.upper().replace("THE ", "")
    draw_text_center(img, "THE", w / 2, h * 0.74, h * 0.035, ink, fname="DejaVuSerif.ttf")
    fsize = h * 0.06 if len(nm) <= 9 else h * 0.047
    draw_text_center(img, nm, w / 2, h * 0.795, fsize, ink)
    stars = ["\u2726", "\u2726\u2726", "\u2726\u2726\u2726", "\u2605\u2605\u2605\u2605"][rarity]
    draw_text_center(img, stars, w / 2, h * 0.86, h * 0.035, GOLD if rarity == 3 else ink, fname="DejaVuSans.ttf")
    draw_text_center(img, "%02d" % (idx + 1), w / 2, h * 0.92, h * 0.03, ink, fname="DejaVuSans.ttf")
    border(d, w, h, ink, w * 0.035, max(2, int(w * 0.008)))
    if rarity == 3:
        border(d, w, h, GOLD, w * 0.055, max(2, int(w * 0.006)))
    return img


def make_fake(kind, w, h):
    img, d = card_canvas(w, h, (238, 236, 230))
    if kind == 0:
        d.rectangle([w * 0.08, h * 0.08, w * 0.92, h * 0.92], outline=RED, width=int(w * 0.01))
        draw_text_center(img, "VISIT", w / 2, h * 0.25, h * 0.06, RED)
        draw_text_center(img, "LUCKY STAR", w / 2, h * 0.38, h * 0.07, RED)
        draw_text_center(img, "CASINO", w / 2, h * 0.48, h * 0.07, RED)
        draw_glyph(img, "\u2605", w / 2, h * 0.65, h * 0.15, GOLD)
        draw_text_center(img, "OPEN 24 HOURS", w / 2, h * 0.82, h * 0.04, BLACK, fname="DejaVuSans.ttf")
    elif kind == 1:
        draw_text_center(img, "HOW TO PLAY", w / 2, h * 0.12, h * 0.05, BLACK)
        f = font("DejaVuSans.ttf", int(h * 0.022))
        y = h * 0.2
        for line in ["This deck contains", "52 cards and 2 Jokers.", "", "1. Shuffle well.", "2. Deal the cards.",
                     "3. Whatever that means.", "", "Rankings of hands:", "Royal Flush", "Straight Flush",
                     "Four of a Kind", "Full House", "Flush", "Straight"]:
            d.text((w * 0.12, y), line, font=f, fill=BLACK)
            y += h * 0.045
    else:
        draw_text_center(img, "BRIDGE SCORE", w / 2, h * 0.1, h * 0.05, BLACK)
        draw_text_center(img, "WE        THEY", w / 2, h * 0.18, h * 0.035, BLACK, fname="DejaVuSans.ttf")
        d.line([(w / 2, h * 0.22), (w / 2, h * 0.9)], fill=BLACK, width=2)
        for k in range(12):
            y = h * (0.25 + k * 0.055)
            d.line([(w * 0.1, y), (w * 0.9, y)], fill=(170, 170, 170), width=1)
    border(d, w, h, (180, 175, 165), w * 0.035, max(1, int(w * 0.004)))
    return img


BACK_COLORS = [
    (150, 28, 36), (28, 54, 130), (24, 96, 60), (30, 30, 34), (90, 36, 110), (170, 120, 30),
    (20, 110, 120), (180, 80, 30), (110, 20, 60), (60, 70, 80), (120, 90, 60), (40, 40, 110),
    (140, 50, 90), (60, 100, 30), (100, 30, 30), (20, 60, 90),
]


def make_back(idx, w, h):
    col = BACK_COLORS[idx % len(BACK_COLORS)]
    light = tuple(min(255, int(c * 0.55 + 255 * 0.45)) for c in col)
    img, d = card_canvas(w, h, (250, 248, 244))
    ix0, iy0, ix1, iy1 = w * 0.07, w * 0.07, w - w * 0.07, h - w * 0.07
    d.rounded_rectangle([ix0, iy0, ix1, iy1], radius=w * 0.03, fill=col)
    pat = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    pd = ImageDraw.Draw(pat)
    style = idx % 4
    step = w * (0.06 + 0.01 * (idx % 3))
    lw = max(1, int(w * 0.006))
    if style == 0:  # 菱形の格子
        k = -h
        while k < w + h:
            pd.line([(k, 0), (k + h, h)], fill=light + (200,), width=lw)
            pd.line([(k + h, 0), (k, h)], fill=light + (200,), width=lw)
            k += step
    elif style == 1:  # 同心の菱形
        cx, cy = w / 2, h / 2
        r = step
        while r < h:
            pd.polygon([(cx, cy - r), (cx + r * 0.72, cy), (cx, cy + r), (cx - r * 0.72, cy)], outline=light + (210,))
            r += step * 0.6
    elif style == 2:  # 水玉
        y = iy0
        row = 0
        while y < iy1:
            x = ix0 + (step / 2 if row % 2 else 0)
            while x < ix1:
                rr = step * 0.18
                pd.ellipse([x - rr, y - rr, x + rr, y + rr], fill=light + (220,))
                x += step
            y += step * 0.8
            row += 1
    else:  # 縦じま + 中央のメダリオン
        x = ix0
        while x < ix1:
            pd.line([(x, 0), (x, h)], fill=light + (150,), width=lw)
            x += step * 0.5
    mask = Image.new("L", (w, h), 0)
    ImageDraw.Draw(mask).rounded_rectangle([ix0 + w * 0.025, iy0 + w * 0.025, ix1 - w * 0.025, iy1 - w * 0.025], radius=w * 0.02, fill=255)
    img.paste(pat, (0, 0), Image.composite(pat, Image.new("RGBA", (w, h), (0, 0, 0, 0)), mask))
    # 中央のメダリオン
    cx, cy, rr = w / 2, h / 2, w * 0.17
    d.ellipse([cx - rr, cy - rr, cx + rr, cy + rr], fill=col, outline=light, width=max(2, lw * 2))
    draw_glyph(img, SUIT_CHARS[idx % 4], cx, cy, rr * 1.1, light)
    d.rounded_rectangle([ix0, iy0, ix1, iy1], radius=w * 0.03, outline=light, width=lw * 2)
    return img


def cell_rect(index):
    col, row = index % COLS, index // COLS
    x0 = col * CELL_W + CELL_W * MARGIN
    y0 = row * CELL_H + CELL_H * MARGIN
    x1 = (col + 1) * CELL_W - CELL_W * MARGIN
    y1 = (row + 1) * CELL_H - CELL_H * MARGIN
    return int(round(x0)), int(round(y0)), int(round(x1)), int(round(y1))


def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    atlas = Image.new("RGB", (ATLAS, ATLAS), (236, 232, 222))
    cards = {}

    def put(index, img):
        x0, y0, x1, y1 = cell_rect(index)
        # 余白も同じ紙色で塗ってにじみを防ぐ
        cx0, cy0 = int((index % COLS) * CELL_W), int((index // COLS) * CELL_H)
        cx1, cy1 = int(((index % COLS) + 1) * CELL_W), int(((index // COLS) + 1) * CELL_H)
        edge = img.getpixel((2, 2))
        ImageDraw.Draw(atlas).rectangle([cx0, cy0, cx1, cy1], fill=edge)
        atlas.paste(img.resize((x1 - x0, y1 - y0), Image.LANCZOS), (x0, y0))
        cards[index] = img

    w, h = int(CELL_W * (1 - 2 * MARGIN)) * SS, int(CELL_H * (1 - 2 * MARGIN)) * SS
    for suit in range(4):
        for rank in range(1, 14):
            put(suit * 13 + rank - 1, make_face(suit, rank, w, h))
    for j in range(len(JOKERS)):
        put(52 + j, joker_art.make_joker(j, w, h))   # 絵柄は joker_art.py
    for k in range(3):
        put(72 + k, make_fake(k, w, h))
    for b in range(16):
        put(80 + b, make_back(b, w, h))

    atlas_path = os.path.join(OUT_DIR, "T_CardAtlas.png")
    atlas.save(atlas_path, optimize=True)
    print("wrote", atlas_path)

    # ---- 山の表面 (タイル。120cm 四方を想定) ----
    T = 2048
    tile_cm = 120.0
    px_per_cm = T / tile_cm
    cw, chh = int(6.3 * px_per_cm), int(8.8 * px_per_cm)
    pile = Image.new("RGB", (T, T), (40, 34, 30))
    rnd = random.Random(7)
    small = {k: v.resize((cw, chh), Image.LANCZOS).convert("RGBA") for k, v in cards.items()}
    keys = list(small.keys())
    regular = [k for k in keys if k < 52]
    backs = [k for k in keys if k >= 80 and k < 84]
    count = 1400
    for i in range(count):
        k = rnd.choice(backs) if rnd.random() < 0.5 else rnd.choice(regular)
        im = small[k].rotate(rnd.uniform(0, 360), expand=True, resample=Image.BICUBIC)
        # 下の層ほど暗く (奥行き)
        shade = 0.40 + 0.25 * (i / count)  # 表面は本物のカードで覆うので、塊は暗い奥行きとして見せる
        r, g, b, a = im.split()
        r = r.point(lambda v, s=shade: int(v * s))
        g = g.point(lambda v, s=shade: int(v * s * 0.97))
        b = b.point(lambda v, s=shade: int(v * s * 0.92))
        im = Image.merge("RGBA", (r, g, b, a))
        x, y = rnd.randrange(T), rnd.randrange(T)
        for dx in (-T, 0, T):
            for dy in (-T, 0, T):
                px, py = x + dx - im.width // 2, y + dy - im.height // 2
                if px < T and py < T and px + im.width > 0 and py + im.height > 0:
                    pile.paste(im, (px, py), im)
    pile_path = os.path.join(OUT_DIR, "T_PileSurface.png")
    pile.save(pile_path, optimize=True)
    print("wrote", pile_path)

    # プレビュー (確認用)
    prev = atlas.resize((1024, 1024), Image.LANCZOS)
    prev.save(os.path.join(OUT_DIR, "preview_atlas_1024.png"))


if __name__ == "__main__":
    main()
