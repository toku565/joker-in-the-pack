"""
ジョーカー10枚の絵柄 (手続き生成)。make_card_atlas.py から make_joker() が呼ばれる。
単体で実行すると、10枚を並べた確認用の画像 (RawAssets/Textures/preview_jokers.png) を作る。

1 The Runner   疾走  : 翼のついたブーツ + スピード線
2 The Mole     掘削  : モグラと土の層
3 The Hoarder  貯め込み: 財宝の袋
4 The Magician 奇術  : シルクハットとカードの扇
5 The Miser    守銭奴: コインの山
6 The Gambler  賭け  : サイコロとチップ
7 The Packer   梱包  : 帯を掛けた箱
8 The Foreman  現場監督: ヘルメットと歯車
9 The Seer     予知  : 水晶玉の目
10 The Dealer  配り手 (伝説): 王冠とロイヤルフラッシュの扇
(カタログの並びは Core/JIPRules.cpp と同じ)
"""
import math
import os
import random

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

FONT_DIRS = ["/usr/share/fonts/truetype/dejavu", "C:/Windows/Fonts"]
try:
    import matplotlib
    FONT_DIRS.append(os.path.join(os.path.dirname(matplotlib.__file__), "mpl-data", "fonts", "ttf"))
except ImportError:
    pass


def font(name, size):
    for d in FONT_DIRS:
        p = os.path.join(d, name)
        if os.path.exists(p):
            return ImageFont.truetype(p, int(size))
    raise SystemExit("font not found: " + name)


# カタログの並び: (名前, レアリティ 0..3, 色 (主, 副, 光, 背景の暗い色, 背景の明るい色))
def rgb(h):
    h = h.lstrip("#")
    return tuple(int(h[i:i + 2], 16) for i in (0, 2, 4))


DESIGNS = [
    dict(name="THE RUNNER", rarity=0, a=rgb("39e6d6"), b=rgb("e8fffb"), glow=rgb("22d3c5"), bg0=rgb("04141a"), bg1=rgb("0b4a52"), motif="CHASE"),
    dict(name="THE MOLE", rarity=0, a=rgb("e0a26a"), b=rgb("ffe2bd"), glow=rgb("ff9a52"), bg0=rgb("160d07"), bg1=rgb("5a3418"), motif="STRATA"),
    dict(name="THE HOARDER", rarity=0, a=rgb("ffcf4a"), b=rgb("fff3c2"), glow=rgb("ffb300"), bg0=rgb("160f04"), bg1=rgb("6b4a0e"), motif="COINS"),
    dict(name="THE MAGICIAN", rarity=0, a=rgb("b48cff"), b=rgb("f2e8ff"), glow=rgb("9b6bff"), bg0=rgb("07051a"), bg1=rgb("2b1b6e"), motif="STARS"),
    dict(name="THE MISER", rarity=1, a=rgb("4ee08a"), b=rgb("d9ffe8"), glow=rgb("22c55e"), bg0=rgb("031209"), bg1=rgb("0c5a30"), motif="LATTICE"),
    dict(name="THE GAMBLER", rarity=1, a=rgb("ff4d5e"), b=rgb("ffe0e3"), glow=rgb("ff2d44"), bg0=rgb("160407"), bg1=rgb("6e0f1f"), motif="SUITS"),
    dict(name="THE PACKER", rarity=1, a=rgb("f0b070"), b=rgb("fff0dc"), glow=rgb("ff9e3d"), bg0=rgb("120b05"), bg1=rgb("5c3a1c"), motif="TAPE"),
    dict(name="THE FOREMAN", rarity=2, a=rgb("ffa31f"), b=rgb("fff0cc"), glow=rgb("ff8a00"), bg0=rgb("0b0b0e"), bg1=rgb("3b2a14"), motif="HAZARD"),
    dict(name="THE SEER", rarity=2, a=rgb("c58bff"), b=rgb("f5e6ff"), glow=rgb("b05cff"), bg0=rgb("07031a"), bg1=rgb("3a1478"), motif="RIPPLE"),
    dict(name="THE DEALER", rarity=3, a=rgb("ffd24a"), b=rgb("fff8dc"), glow=rgb("ffc400"), bg0=rgb("050505"), bg1=rgb("3d2c08"), motif="SUNBURST"),
]
GOLD = rgb("e9b949")


def mix(c0, c1, t):
    return tuple(int(c0[i] + (c1[i] - c0[i]) * t) for i in range(3))


def with_alpha(c, a):
    return tuple(c[:3]) + (int(a),)


class Painter:
    """RGBA の画像に、光る図形を重ねていく"""

    def __init__(self, w, h):
        self.w, self.h = w, h
        self.img = Image.new("RGBA", (w, h), (0, 0, 0, 255))

    def layer(self):
        return Image.new("RGBA", (self.w, self.h), (0, 0, 0, 0))

    def put(self, layer, glow=None, glow_r=0, glow_amt=1.0):
        if glow is not None and glow_r > 0:
            g = layer.filter(ImageFilter.GaussianBlur(glow_r))
            # 光は元の形の色ではなく、指定色で
            a = g.split()[3].point(lambda v: min(255, int(v * glow_amt)))
            col = Image.new("RGBA", (self.w, self.h), glow + (0,))
            col.putalpha(a)
            self.img = Image.alpha_composite(self.img, col)
        self.img = Image.alpha_composite(self.img, layer)


def vgrad(w, h, top, bottom):
    img = Image.new("RGB", (w, h))
    px = img.load()
    for y in range(h):
        c = mix(top, bottom, y / max(1, h - 1))
        for x in range(w):
            px[x, y] = c
    return img


def radial(w, h, cx, cy, r, inner, outer):
    """中心から外へ (inner → outer) の放射グラデーション"""
    small = Image.new("RGB", (w // 4, h // 4))
    px = small.load()
    for y in range(small.height):
        for x in range(small.width):
            d = math.hypot(x * 4 - cx, y * 4 - cy) / r
            px[x, y] = mix(inner, outer, min(1.0, d))
    return small.resize((w, h), Image.BICUBIC)


# ---------------------------------------------------------------- 背景
def background(P, D, idx):
    w, h = P.w, P.h
    base = radial(w, h, w / 2, h * 0.43, h * 0.62, D["bg1"], D["bg0"]).convert("RGBA")
    P.img = base
    rnd = random.Random(77 + idx)
    L = P.layer()
    d = ImageDraw.Draw(L)
    cx, cy = w / 2, h * 0.43
    a, motif = D["a"], D["motif"]
    if motif == "CHASE":          # 斜めのスピード線
        for _ in range(70):
            x = rnd.uniform(-0.2, 1.2) * w
            y = rnd.uniform(0, 1) * h
            ln = rnd.uniform(0.12, 0.5) * w
            th = rnd.uniform(2, 7)
            d.line([(x, y), (x - ln, y + ln * 0.42)], fill=with_alpha(a, rnd.randint(25, 90)), width=int(th))
    elif motif == "STRATA":       # 土の層
        for k in range(14):
            y0 = h * (0.05 + k * 0.07)
            pts = [(x, y0 + math.sin(x / w * 7 + k * 1.7) * h * 0.012) for x in range(0, w + 40, 40)]
            d.line(pts, fill=with_alpha(a, 50), width=5)
        for _ in range(90):
            x, y, r = rnd.uniform(0, w), rnd.uniform(0, h), rnd.uniform(3, 11)
            d.ellipse([x - r, y - r, x + r, y + r], fill=with_alpha(a, rnd.randint(25, 70)))
    elif motif == "COINS":
        for _ in range(55):
            x, y, r = rnd.uniform(0, w), rnd.uniform(0, h), rnd.uniform(14, 46)
            d.ellipse([x - r, y - r, x + r, y + r], outline=with_alpha(a, rnd.randint(25, 70)), width=4)
            d.ellipse([x - r * 0.6, y - r * 0.6, x + r * 0.6, y + r * 0.6], outline=with_alpha(a, 35), width=2)
    elif motif == "STARS":
        for _ in range(110):
            x, y, r = rnd.uniform(0, w), rnd.uniform(0, h), rnd.uniform(5, 20)
            al = rnd.randint(40, 150)
            d.polygon([(x, y - r), (x + r * 0.2, y - r * 0.2), (x + r, y), (x + r * 0.2, y + r * 0.2), (x, y + r),
                       (x - r * 0.2, y + r * 0.2), (x - r, y), (x - r * 0.2, y - r * 0.2)], fill=with_alpha(D["b"], al))
    elif motif == "LATTICE":
        step = w / 7
        for k in range(-12, 24):
            d.line([(k * step, 0), (k * step + h * 0.7, h)], fill=with_alpha(a, 38), width=3)
            d.line([(k * step, h), (k * step + h * 0.7, 0)], fill=with_alpha(a, 38), width=3)
    elif motif == "SUITS":
        gl = ["\u2660", "\u2665", "\u2666", "\u2663"]
        f = font("DejaVuSans.ttf", w * 0.14)
        for gy in range(-1, 9):
            for gx in range(-1, 6):
                x = gx * w * 0.22 + (w * 0.11 if gy % 2 else 0)
                y = gy * h * 0.13
                d.text((x, y), gl[(gx + gy * 2) % 4], font=f, fill=with_alpha(a, 34))
    elif motif == "TAPE":
        for k in range(-10, 22):
            x = k * w * 0.16
            d.polygon([(x, 0), (x + w * 0.07, 0), (x + w * 0.07 + h * 0.5, h), (x + h * 0.5, h)], fill=with_alpha(a, 22))
        for k in range(1, 12):
            d.line([(0, h * k / 12), (w, h * k / 12)], fill=with_alpha(a, 26), width=2)
    elif motif == "HAZARD":
        for k in range(-6, 26):
            x = k * w * 0.1
            d.polygon([(x, h), (x + w * 0.05, h), (x + w * 0.05 + h * 0.18, h * 0.82), (x + h * 0.18, h * 0.82)], fill=with_alpha(a, 70))
            d.polygon([(x, 0), (x + w * 0.05, 0), (x + w * 0.05 - h * 0.18, h * 0.18), (x - h * 0.18, h * 0.18)], fill=with_alpha(a, 70))
        for k in range(6):
            r = w * (0.5 + k * 0.1)
            d.ellipse([cx - r, cy - r, cx + r, cy + r], outline=with_alpha(a, 22), width=3)
    elif motif == "RIPPLE":
        for k in range(1, 16):
            r = w * 0.09 * k
            d.ellipse([cx - r, cy - r, cx + r, cy + r], outline=with_alpha(a, max(14, 70 - k * 4)), width=3)
        for _ in range(70):
            x, y, r = rnd.uniform(0, w), rnd.uniform(0, h), rnd.uniform(2, 6)
            d.ellipse([x - r, y - r, x + r, y + r], fill=with_alpha(D["b"], rnd.randint(40, 140)))
    elif motif == "SUNBURST":
        n = 36
        for k in range(n):
            a0 = 2 * math.pi * k / n
            a1 = a0 + math.pi / n * 0.55
            R = h
            d.polygon([(cx, cy), (cx + R * math.cos(a0), cy + R * math.sin(a0)), (cx + R * math.cos(a1), cy + R * math.sin(a1))], fill=with_alpha(a, 34))
        for k in range(1, 7):
            r = w * 0.18 * k
            d.ellipse([cx - r, cy - r, cx + r, cy + r], outline=with_alpha(a, 30), width=2)
    P.put(L)
    # 周辺を暗くする
    vig = radial(w, h, cx, cy, h * 0.78, (0, 0, 0), (0, 0, 0)).convert("RGBA")
    mask = radial(w, h, cx, cy, h * 0.78, (0, 0, 0), (255, 255, 255)).convert("L").point(lambda v: int(v * 0.55))
    vig.putalpha(mask)
    P.img = Image.alpha_composite(P.img, vig)


# ---------------------------------------------------------------- 枠・文字
def frame(P, D):
    w, h = P.w, P.h
    L = P.layer()
    d = ImageDraw.Draw(L)
    rar = D["rarity"]
    edge = [rgb("c9d2dc"), rgb("6fb1ff"), rgb("c58bff"), GOLD][rar]
    m = w * 0.028
    d.rounded_rectangle([m, m, w - m, h - m], radius=w * 0.05, outline=edge + (255,), width=int(w * 0.011))
    m2 = w * 0.052
    d.rounded_rectangle([m2, m2, w - m2, h - m2], radius=w * 0.04, outline=with_alpha(D["a"], 190), width=int(w * 0.004))
    if rar >= 1:
        m3 = w * 0.066
        d.rounded_rectangle([m3, m3, w - m3, h - m3], radius=w * 0.033, outline=with_alpha(edge, 110), width=int(w * 0.003))
    # 四隅のひし形
    for (x, y) in [(m2, m2), (w - m2, m2), (m2, h - m2), (w - m2, h - m2)]:
        r = w * (0.03 if rar < 2 else 0.04)
        d.polygon([(x, y - r), (x + r, y), (x, y + r), (x - r, y)], fill=edge + (255,), outline=with_alpha(D["bg0"], 255))
        r2 = r * 0.38
        d.polygon([(x, y - r2), (x + r2, y), (x, y + r2), (x - r2, y)], fill=with_alpha(D["bg0"], 255))
    P.put(L, glow=edge, glow_r=w * 0.012, glow_amt=0.9)


def text_c(P, text, cx, cy, size, color, fname="DejaVuSerif-Bold.ttf", glow=None, spacing=0, rotate=False):
    f = font(fname, size)
    if spacing:
        widths = [f.getlength(ch) for ch in text]
        total = sum(widths) + spacing * (len(text) - 1)
        tile = Image.new("RGBA", (int(total) + 40, int(size * 1.6)), (0, 0, 0, 0))
        td = ImageDraw.Draw(tile)
        x = 20
        for ch, wd in zip(text, widths):
            td.text((x, 6), ch, font=f, fill=color + (255,))
            x += wd + spacing
    else:
        bb = f.getbbox(text)
        tile = Image.new("RGBA", (bb[2] - bb[0] + 40, int(size * 1.6)), (0, 0, 0, 0))
        ImageDraw.Draw(tile).text((20 - bb[0], 6), text, font=f, fill=color + (255,))
    if rotate:
        tile = tile.rotate(180)
    L = P.layer()
    L.paste(tile, (int(cx - tile.width / 2), int(cy - tile.height / 2)), tile)
    P.put(L, glow=glow, glow_r=size * 0.18 if glow else 0, glow_amt=0.9)


def corners(P, D, idx):
    w, h = P.w, P.h
    a = D["b"]
    for i, ch in enumerate("JOKER"):
        text_c(P, ch, w * 0.105, h * (0.095 + i * 0.047), h * 0.04, a)
        text_c(P, ch, w * 0.895, h * (0.905 - i * 0.047), h * 0.04, a, rotate=True)
    # 番号
    text_c(P, "%02d" % (idx + 1), w * 0.105, h * 0.34, h * 0.034, D["a"], fname="DejaVuSans-Bold.ttf")
    text_c(P, "%02d" % (idx + 1), w * 0.895, h * 0.66, h * 0.034, D["a"], fname="DejaVuSans-Bold.ttf", rotate=True)


def nameplate(P, D):
    w, h = P.w, P.h
    L = P.layer()
    d = ImageDraw.Draw(L)
    y0, y1 = h * 0.76, h * 0.848
    x0, x1 = w * 0.17, w * 0.83
    d.polygon([(x0 - w * 0.05, (y0 + y1) / 2), (x0, y0), (x1, y0), (x1 + w * 0.05, (y0 + y1) / 2), (x1, y1), (x0, y1)],
              fill=with_alpha(D["bg0"], 235), outline=D["a"] + (255,))
    d.polygon([(x0 - w * 0.05, (y0 + y1) / 2), (x0, y0), (x1, y0), (x1 + w * 0.05, (y0 + y1) / 2), (x1, y1), (x0, y1)],
              outline=D["a"] + (255,), width=int(w * 0.005))
    P.put(L, glow=D["glow"], glow_r=w * 0.012, glow_amt=0.8)
    nm = D["name"]
    text_c(P, "THE", w / 2, h * 0.735, h * 0.021, D["a"], fname="DejaVuSans-Bold.ttf", spacing=h * 0.012)
    body = nm.replace("THE ", "")
    size = h * (0.056 if len(body) <= 7 else 0.047 if len(body) <= 9 else 0.04)
    text_c(P, body, w / 2, (y0 + y1) / 2 - h * 0.002, size, D["b"], glow=D["glow"], spacing=h * 0.006)
    rar = D["rarity"]
    stars = "\u2726" * (rar + 1) if rar < 3 else "\u2605\u2605\u2605\u2605"
    text_c(P, "  ".join(stars) if rar < 3 else "  ".join(stars), w / 2, h * 0.893, h * 0.034, GOLD if rar == 3 else D["a"], fname="DejaVuSans.ttf", glow=D["glow"])


def medallion(P, D, cx, cy, R):
    L = P.layer()
    d = ImageDraw.Draw(L)
    d.ellipse([cx - R, cy - R, cx + R, cy + R], fill=with_alpha(D["bg0"], 120))
    for k, (rr, al, wd) in enumerate([(1.0, 255, 0.012), (0.93, 150, 0.004), (0.86, 90, 0.003)]):
        r = R * rr
        d.ellipse([cx - r, cy - r, cx + r, cy + r], outline=with_alpha(D["a"], al), width=max(2, int(P.w * wd)))
    # 目盛り
    for k in range(48):
        a = 2 * math.pi * k / 48
        r0, r1 = R * 1.0, R * (1.045 if k % 4 else 1.08)
        d.line([(cx + r0 * math.cos(a), cy + r0 * math.sin(a)), (cx + r1 * math.cos(a), cy + r1 * math.sin(a))], fill=with_alpha(D["a"], 200), width=max(2, int(P.w * 0.004)))
    P.put(L, glow=D["glow"], glow_r=P.w * 0.02, glow_amt=1.0)


# ---------------------------------------------------------------- 図柄 (単位円 -1..1 の座標)
class Pen:
    def __init__(self, P, cx, cy, u):
        self.P, self.cx, self.cy, self.u = P, cx, cy, u
        self.L = P.layer()
        self.d = ImageDraw.Draw(self.L)

    def p(self, x, y):
        return (self.cx + x * self.u, self.cy + y * self.u)

    def poly(self, pts, fill=None, outline=None, width=3):
        self.d.polygon([self.p(*q) for q in pts], fill=fill, outline=outline)
        if outline and width > 1:
            self.line(pts + [pts[0]], outline, width)

    def line(self, pts, color, width=4):
        self.d.line([self.p(*q) for q in pts], fill=color, width=int(width), joint="curve")

    def ell(self, x, y, rx, ry=None, fill=None, outline=None, width=3):
        ry = rx if ry is None else ry
        a, b = self.p(x - rx, y - ry), self.p(x + rx, y + ry)
        self.d.ellipse([a, b], fill=fill, outline=outline, width=int(width))

    def rect(self, x, y, w, h, fill=None, outline=None, width=3, r=0):
        a, b = self.p(x, y), self.p(x + w, y + h)
        if r:
            self.d.rounded_rectangle([a, b], radius=r * self.u, fill=fill, outline=outline, width=int(width))
        else:
            self.d.rectangle([a, b], fill=fill, outline=outline, width=int(width))

    def arc(self, x, y, rx, ry, a0, a1, color, width=4):
        a, b = self.p(x - rx, y - ry), self.p(x + rx, y + ry)
        self.d.arc([a, b], a0, a1, fill=color, width=int(width))

    def text(self, s, x, y, size, color, fname="DejaVuSerif-Bold.ttf"):
        f = font(fname, size * self.u)
        bb = f.getbbox(s)
        px, py = self.p(x, y)
        self.d.text((px - (bb[0] + bb[2]) / 2, py - (bb[1] + bb[3]) / 2), s, font=f, fill=color)

    def commit(self, glow, r, amt=1.0):
        self.P.put(self.L, glow=glow, glow_r=r, glow_amt=amt)
        self.L = self.P.layer()
        self.d = ImageDraw.Draw(self.L)


def sparkle(pen, x, y, r, color):
    pen.poly([(x, y - r), (x + r * 0.18, y - r * 0.18), (x + r, y), (x + r * 0.18, y + r * 0.18), (x, y + r), (x - r * 0.18, y + r * 0.18),
              (x - r, y), (x - r * 0.18, y - r * 0.18)], fill=color)


def jester_cap(pen, x, y, s, c1, c2, ink):
    """3本角の道化帽 (各ジョーカーの頭上の飾り)"""
    base = y + s * 0.3
    pen.poly([(x - s * 0.55, base), (x - s * 0.95, y - s * 0.35), (x - s * 0.1, base)], fill=c1, outline=ink)
    pen.poly([(x + s * 0.55, base), (x + s * 0.95, y - s * 0.35), (x + s * 0.1, base)], fill=c1, outline=ink)
    pen.poly([(x - s * 0.3, base), (x, y - s * 0.8), (x + s * 0.3, base)], fill=c2, outline=ink)
    pen.rect(x - s * 0.62, base - s * 0.03, s * 1.24, s * 0.16, fill=c2, outline=ink, width=3, r=0.03)
    for (bx, by) in [(x - s * 0.95, y - s * 0.35), (x, y - s * 0.8), (x + s * 0.95, y - s * 0.35)]:
        pen.ell(bx, by, s * 0.09, fill=GOLD, outline=ink)


def emblem(P, D, idx, cx, cy, R):
    u = R * 0.84
    pen = Pen(P, cx, cy, u)
    a, b, ink, g = D["a"], D["b"], D["bg0"], D["glow"]
    dark = mix(D["bg0"], D["a"], 0.18)
    mid = mix(D["bg1"], D["a"], 0.35)
    lw = max(3, int(P.w * 0.006))

    if idx == 0:   # RUNNER: 翼のブーツ
        for k in range(6):   # スピード線
            yy = -0.55 + k * 0.22
            pen.line([(-1.05, yy), (-0.45 - 0.1 * (k % 2), yy)], with_alpha(a, 150), lw)
        pen.commit(g, P.w * 0.012, 0.7)
        # 翼 (羽根の扇)
        for k in range(7):
            ang = math.radians(-165 + k * 9)
            L1 = 0.95 - k * 0.07
            tip = (0.1 + L1 * math.cos(ang) * 1.05, -0.05 + L1 * math.sin(ang))
            pen.poly([(0.1, 0.0), (tip[0] + 0.08, tip[1] - 0.04), (tip[0] - 0.05, tip[1] + 0.1), (0.14, 0.1)], fill=mix(b, a, k / 7), outline=ink)
        # ブーツ
        boot = [(0.0, -0.3), (0.42, -0.3), (0.46, 0.18), (0.95, 0.38), (0.95, 0.6), (0.0, 0.6)]
        pen.poly(boot, fill=a, outline=ink)
        pen.poly([(0.0, 0.5), (0.95, 0.5), (0.95, 0.62), (0.0, 0.62)], fill=b, outline=ink)
        pen.rect(0.0, -0.36, 0.44, 0.1, fill=b, outline=ink, width=lw, r=0.03)
        pen.line([(0.1, 0.0), (0.4, 0.0)], ink, lw)
        pen.line([(0.12, 0.14), (0.42, 0.14)], ink, lw)
        pen.line([(0.14, 0.28), (0.46, 0.28)], ink, lw)
        pen.commit(g, P.w * 0.01, 0.6)
        for (sx, sy, sr) in [(-0.7, -0.75, 0.1), (0.75, -0.7, 0.08), (0.9, 0.05, 0.06)]:
            sparkle(pen, sx, sy, sr, b)
        pen.commit(g, P.w * 0.008)

    elif idx == 1:   # MOLE: モグラ
        # 土の層
        for k, col in enumerate([mix(a, ink, 0.55), mix(a, ink, 0.7), mix(a, ink, 0.82)]):
            pen.poly([(-1.1, 0.35 + k * 0.28), (-0.4, 0.28 + k * 0.28), (0.3, 0.38 + k * 0.28), (1.1, 0.3 + k * 0.28), (1.1, 1.2), (-1.1, 1.2)], fill=col)
        pen.line([(-1.1, 0.35), (-0.4, 0.28), (0.3, 0.38), (1.1, 0.3)], a, lw)
        for (sx, sy) in [(-0.7, 0.55), (-0.2, 0.75), (0.6, 0.6), (0.3, 0.95), (-0.8, 0.95)]:
            pen.ell(sx, sy, 0.05, fill=mid)
        pen.commit(g, P.w * 0.006, 0.4)
        # 体
        pen.ell(0.0, 0.02, 0.62, 0.58, fill=mix(ink, b, 0.28), outline=ink)
        pen.ell(0.0, -0.05, 0.5, 0.45, fill=mix(ink, a, 0.4))
        # 鼻 (星形)
        pen.poly([(0.0, 0.28), (0.5, 0.26), (0.0, 0.62)], fill=mix(ink, b, 0.3))
        for k in range(8):
            ang = math.radians(k * 45 + 22)
            pen.line([(0.0, 0.24), (0.0 + 0.22 * math.cos(ang), 0.24 + 0.22 * math.sin(ang))], rgb("ff8fb1"), lw)
        pen.ell(0.0, 0.24, 0.09, fill=rgb("ff6f9d"), outline=ink)
        # 目
        pen.ell(-0.2, -0.12, 0.07, fill=b)
        pen.ell(0.2, -0.12, 0.07, fill=b)
        pen.ell(-0.2, -0.12, 0.035, fill=ink)
        pen.ell(0.2, -0.12, 0.035, fill=ink)
        # 爪
        for sx in (-1, 1):
            pen.ell(sx * 0.62, 0.18, 0.2, 0.15, fill=rgb("ff9fbd"), outline=ink)
            for k in range(3):
                pen.poly([(sx * (0.5 + k * 0.1), 0.3), (sx * (0.58 + k * 0.1), 0.52), (sx * (0.65 + k * 0.1), 0.3)], fill=b, outline=ink)
        jester_cap(pen, 0.0, -0.72, 0.52, a, b, ink)
        pen.commit(g, P.w * 0.01, 0.6)

    elif idx == 2:   # HOARDER: 財宝の袋
        for (sx, sy, sr) in [(-0.75, 0.75, 0.2), (-0.45, 0.88, 0.17), (0.72, 0.8, 0.21), (0.42, 0.92, 0.16), (0.9, 0.55, 0.14)]:
            pen.ell(sx, sy, sr, sr * 0.55, fill=a, outline=ink)
            pen.ell(sx, sy - 0.05, sr, sr * 0.55, fill=b, outline=ink)
        # 袋
        pen.poly([(-0.55, -0.05), (-0.78, 0.55), (-0.45, 0.9), (0.45, 0.9), (0.78, 0.55), (0.55, -0.05), (0.2, -0.3), (-0.2, -0.3)], fill=mix(ink, a, 0.55), outline=ink)
        pen.poly([(-0.3, -0.05), (-0.45, 0.5), (-0.2, 0.85), (0.1, 0.9), (-0.05, 0.4)], fill=mix(ink, a, 0.7))
        pen.line([(-0.28, -0.22), (0.28, -0.22)], b, lw * 2)
        pen.line([(-0.34, -0.12), (0.34, -0.12)], b, lw)
        pen.ell(0.0, 0.5, 0.2, fill=None, outline=b, width=lw)
        pen.text("$", 0.0, 0.5, 0.36, b)
        # 口から飛び出すカードとコイン
        for k, ang in enumerate([-28, -9, 10, 28]):
            c = pen.p(0.0, -0.3)
            pen.poly([(-0.14 + (k - 1.5) * 0.28, -0.3), (0.14 + (k - 1.5) * 0.28, -0.3), (0.2 + (k - 1.5) * 0.4, -0.88), (-0.08 + (k - 1.5) * 0.4, -0.88)], fill=[b, a, b, a][k], outline=ink)
        pen.ell(-0.45, -0.7, 0.14, fill=GOLD, outline=ink)
        pen.ell(0.5, -0.62, 0.12, fill=GOLD, outline=ink)
        pen.ell(0.0, -0.95, 0.12, fill=GOLD, outline=ink)
        pen.commit(g, P.w * 0.012, 0.7)
        sparkle(pen, -0.8, -0.35, 0.12, b)
        sparkle(pen, 0.82, -0.2, 0.09, b)
        pen.commit(g, P.w * 0.008)

    elif idx == 3:   # MAGICIAN: シルクハット + カード扇 + 杖
        for k in range(5):   # カードの扇
            ang = math.radians(-40 + k * 20)
            pts = []
            for (ox, oy) in [(-0.17, -0.62), (0.17, -0.62), (0.17, 0.2), (-0.17, 0.2)]:
                px = ox * math.cos(ang) - (oy - 0.2) * math.sin(ang)
                py = ox * math.sin(ang) + (oy - 0.2) * math.cos(ang) + 0.2
                pts.append((px * 1.0, py - 0.15))
            pen.poly(pts, fill=b, outline=mix(ink, a, 0.5))
            cc = pen.p(pts[0][0] * 0.5 + pts[2][0] * 0.5, pts[0][1] * 0.5 + pts[2][1] * 0.5)
        pen.commit(g, P.w * 0.008, 0.5)
        # ハット
        pen.ell(0.0, 0.48, 0.78, 0.17, fill=mix(ink, a, 0.2), outline=a, width=lw)
        pen.rect(-0.48, -0.55, 0.96, 1.05, fill=mix(ink, a, 0.14), outline=a, width=lw, r=0.04)
        pen.ell(0.0, -0.55, 0.48, 0.12, fill=mix(ink, a, 0.26), outline=a, width=lw)
        pen.rect(-0.48, 0.18, 0.96, 0.2, fill=a)
        pen.rect(-0.12, 0.17, 0.24, 0.22, fill=b, outline=ink, width=lw)
        pen.ell(0.0, 0.48, 0.78, 0.17, fill=None, outline=a, width=lw)
        # 杖
        pen.line([(0.55, 0.9), (1.0, -0.65)], b, lw * 3)
        pen.line([(0.56, 0.9), (0.66, 0.55)], ink, lw * 3)
        pen.commit(g, P.w * 0.01, 0.7)
        for (sx, sy, sr) in [(1.0, -0.75, 0.2), (0.7, -0.85, 0.1), (-0.85, -0.6, 0.14), (-0.55, 0.95, 0.1), (0.95, 0.35, 0.09)]:
            sparkle(pen, sx, sy, sr, b)
        pen.commit(g, P.w * 0.012)

    elif idx == 4:   # MISER: コイン
        for k in range(3):   # コインの塔
            for j in range(5 - k):
                x = -0.55 + k * 0.55
                pen.ell(x, 0.78 - j * 0.14, 0.27, 0.09, fill=a, outline=ink)
                pen.rect(x - 0.27, 0.78 - j * 0.14, 0.54, 0.09, fill=mix(a, ink, 0.4))
                pen.ell(x, 0.78 - j * 0.14 + 0.09, 0.27, 0.09, fill=mix(a, ink, 0.4), outline=ink)
                pen.ell(x, 0.78 - j * 0.14, 0.27, 0.09, fill=a, outline=ink)
        # 大きなコイン
        pen.ell(0.0, -0.2, 0.62, fill=GOLD, outline=ink)
        pen.ell(0.0, -0.2, 0.52, fill=None, outline=ink, width=lw * 2)
        pen.ell(0.0, -0.2, 0.55, fill=None, outline=b, width=lw)
        pen.text("$", 0.0, -0.2, 0.9, ink)
        for k in range(24):
            ang = 2 * math.pi * k / 24
            pen.line([(0.58 * math.cos(ang), -0.2 + 0.58 * math.sin(ang)), (0.62 * math.cos(ang), -0.2 + 0.62 * math.sin(ang))], ink, lw)
        pen.commit(g, P.w * 0.014, 0.8)
        # 片眼鏡
        pen.ell(0.38, -0.5, 0.18, fill=None, outline=b, width=lw * 2)
        pen.line([(0.45, -0.34), (0.6, 0.1)], b, lw)
        sparkle(pen, -0.75, -0.7, 0.14, b)
        sparkle(pen, 0.85, -0.85, 0.1, b)
        sparkle(pen, -0.9, 0.0, 0.08, b)
        pen.commit(g, P.w * 0.01)

    elif idx == 5:   # GAMBLER: サイコロ + チップ
        for k in range(8):   # チップの輪
            ang = 2 * math.pi * k / 8
            x, y = 0.0 + 0.92 * math.cos(ang), 0.0 + 0.92 * math.sin(ang)
            pen.ell(x, y, 0.15, fill=a if k % 2 else b, outline=ink)
            pen.ell(x, y, 0.09, fill=None, outline=ink, width=2)
        pen.commit(g, P.w * 0.008, 0.6)

        def die(x, y, s, rot):
            # 立方体 (等角)
            c = math.cos(math.radians(30)) * s
            top = [(x, y - s), (x + c, y - s * 0.5), (x, y), (x - c, y - s * 0.5)]
            left = [(x - c, y - s * 0.5), (x, y), (x, y + s), (x - c, y + s * 0.5)]
            right = [(x + c, y - s * 0.5), (x, y), (x, y + s), (x + c, y + s * 0.5)]
            pen.poly(top, fill=b, outline=ink)
            pen.poly(left, fill=mix(b, a, 0.45), outline=ink)
            pen.poly(right, fill=mix(b, a, 0.85), outline=ink)
            # 目
            def pip(px, py, r=s * 0.09):
                pen.ell(px, py, r, fill=ink)
            pip(x, y - s * 0.5, s * 0.1)
            pip(x - c * 0.5, y + s * 0.1)
            pip(x - c * 0.5, y + s * 0.55)
            pip(x + c * 0.5, y + s * 0.1)
            pip(x + c * 0.5, y + s * 0.55)
            pip(x, y + s * 0.33)
        die(-0.3, 0.05, 0.42, 0)
        die(0.38, 0.25, 0.34, 0)
        pen.commit(g, P.w * 0.01, 0.7)
        pen.text("\u2660", 0.0, -0.7, 0.42, b, "DejaVuSans.ttf")
        pen.commit(g, P.w * 0.012, 0.9)

    elif idx == 6:   # PACKER: 箱
        c = math.cos(math.radians(30)) * 0.62
        s = 0.62
        x, y = 0.0, 0.1
        top = [(x, y - s), (x + c, y - s * 0.5), (x, y), (x - c, y - s * 0.5)]
        left = [(x - c, y - s * 0.5), (x, y), (x, y + s), (x - c, y + s * 0.5)]
        right = [(x + c, y - s * 0.5), (x, y), (x, y + s), (x + c, y + s * 0.5)]
        pen.poly(top, fill=mix(a, b, 0.55), outline=ink)
        pen.poly(left, fill=mix(a, ink, 0.2), outline=ink)
        pen.poly(right, fill=mix(a, ink, 0.45), outline=ink)
        # テープ
        pen.poly([(x - 0.07, y - s * 0.97), (x + 0.07, y - s * 0.93), (x + 0.07, y + 0.0), (x - 0.07, y)], fill=b)
        pen.poly([(x - 0.07, y), (x + 0.07, y), (x + 0.07, y + s), (x - 0.07, y + s)], fill=mix(b, a, 0.3))
        # 帯 (紙のバンド) を巻く
        pen.poly([(x - c, y - s * 0.1), (x, y + s * 0.4), (x, y + s * 0.62), (x - c, y + s * 0.12)], fill=rgb("e04b4b"), outline=ink)
        pen.poly([(x + c, y - s * 0.1), (x, y + s * 0.4), (x, y + s * 0.62), (x + c, y + s * 0.12)], fill=rgb("b83030"), outline=ink)
        pen.text("52", x - c * 0.5, y + s * 0.32, 0.17, b, "DejaVuSans-Bold.ttf")
        # カード束 (箱の上に)
        for k in range(3):
            pen.rect(-0.28 + k * 0.03, -0.92 - k * 0.04, 0.56, 0.2, fill=b, outline=ink, width=lw, r=0.02)
        pen.commit(g, P.w * 0.012, 0.7)
        for k in range(5):
            pen.line([(-0.9 - k * 0.04, 0.2 + k * 0.1), (-0.62, 0.2 + k * 0.1)], with_alpha(a, 160), lw)
            pen.line([(0.9 + k * 0.04, 0.2 + k * 0.1), (0.62, 0.2 + k * 0.1)], with_alpha(a, 160), lw)
        sparkle(pen, -0.8, -0.6, 0.11, b)
        sparkle(pen, 0.82, -0.5, 0.09, b)
        pen.commit(g, P.w * 0.008)

    elif idx == 7:   # FOREMAN: ヘルメットと歯車 (hardhat + gear)
        # 歯車
        n = 12
        outer, inner = 0.98, 0.78
        pts = []
        for k in range(n * 2):
            ang = math.pi * k / n
            r = outer if k % 2 == 0 else inner
            for da in (-0.28, 0.28):
                pass
            pts.append((r * math.cos(ang - math.pi / n * 0.45), r * math.sin(ang - math.pi / n * 0.45)))
            pts.append((r * math.cos(ang + math.pi / n * 0.45), r * math.sin(ang + math.pi / n * 0.45)))
        pen.poly(pts, fill=mix(ink, a, 0.4), outline=a)
        pen.ell(0.0, 0.0, 0.66, fill=mix(ink, a, 0.12), outline=a, width=lw)
        pen.commit(g, P.w * 0.012, 0.7)
        # ヘルメット
        pen.poly([(-0.62, 0.22), (-0.55, -0.18), (-0.3, -0.5), (0.0, -0.6), (0.3, -0.5), (0.55, -0.18), (0.62, 0.22)], fill=a, outline=ink)
        pen.rect(-0.78, 0.2, 1.56, 0.14, fill=mix(a, b, 0.3), outline=ink, width=lw, r=0.05)
        pen.rect(-0.1, -0.62, 0.2, 0.8, fill=mix(a, b, 0.45), outline=ink, width=lw)
        pen.line([(-0.3, -0.5), (-0.34, 0.2)], mix(a, ink, 0.4), lw)
        pen.line([(0.3, -0.5), (0.34, 0.2)], mix(a, ink, 0.4), lw)
        pen.ell(-0.38, -0.25, 0.1, 0.06, fill=with_alpha(b, 200))
        # 顔 (ニヤリ)
        pen.rect(-0.42, 0.34, 0.84, 0.3, fill=b, outline=ink, width=lw, r=0.08)
        pen.ell(-0.2, 0.46, 0.05, fill=ink)
        pen.ell(0.2, 0.46, 0.05, fill=ink)
        pen.arc(0.0, 0.42, 0.22, 0.14, 20, 160, ink, lw)
        # 工具 (レンチ)
        pen.line([(-0.95, 0.9), (-0.45, 0.45)], b, lw * 3)
        pen.line([(0.95, 0.9), (0.45, 0.45)], b, lw * 3)
        pen.ell(-0.97, 0.92, 0.12, fill=b, outline=ink)
        pen.ell(0.97, 0.92, 0.12, fill=b, outline=ink)
        pen.commit(g, P.w * 0.01, 0.7)

    elif idx == 8:   # SEER: 水晶玉の目
        # 光線
        for k in range(24):
            ang = 2 * math.pi * k / 24
            r0, r1 = 0.75, 1.05 if k % 2 == 0 else 0.92
            pen.line([(r0 * math.cos(ang), -0.1 + r0 * math.sin(ang)), (r1 * math.cos(ang), -0.1 + r1 * math.sin(ang))], with_alpha(a, 200), lw)
        pen.commit(g, P.w * 0.01, 0.8)
        # 台座
        pen.poly([(-0.45, 0.62), (0.45, 0.62), (0.62, 0.92), (-0.62, 0.92)], fill=mix(ink, a, 0.35), outline=a)
        pen.rect(-0.4, 0.55, 0.8, 0.1, fill=a)
        # 玉
        pen.ell(0.0, -0.1, 0.66, fill=mix(D["bg1"], a, 0.25), outline=a, width=lw * 2)
        pen.ell(0.0, -0.1, 0.6, fill=None, outline=with_alpha(b, 120), width=lw)
        # 目
        pen.poly([(-0.55, -0.1), (-0.25, -0.28), (0.0, -0.32), (0.25, -0.28), (0.55, -0.1), (0.25, 0.08), (0.0, 0.12), (-0.25, 0.08)], fill=b, outline=ink)
        pen.ell(0.0, -0.1, 0.2, fill=a, outline=ink)
        pen.ell(0.0, -0.1, 0.1, fill=ink)
        pen.ell(-0.05, -0.15, 0.035, fill=b)
        pen.commit(g, P.w * 0.014, 0.9)
        # 星と月
        pen.arc(-0.75, -0.75, 0.2, 0.2, 40, 320, b, lw * 2)
        pen.arc(-0.68, -0.75, 0.17, 0.17, 40, 320, ink, lw * 2)
        for (sx, sy, sr) in [(0.8, -0.75, 0.13), (-0.9, 0.2, 0.09), (0.92, 0.1, 0.1), (0.0, -0.95, 0.1)]:
            sparkle(pen, sx, sy, sr, b)
        pen.commit(g, P.w * 0.012)

    else:   # DEALER (伝説): 王冠とロイヤルフラッシュの扇
        # 黄金の光輪
        for k in range(5):   # 扇のカード (A K Q J 10)
            ang = math.radians(-48 + k * 24)
            pts = []
            for (ox, oy) in [(-0.22, -0.78), (0.22, -0.78), (0.22, 0.3), (-0.22, 0.3)]:
                px = ox * math.cos(ang) - (oy - 0.3) * math.sin(ang)
                py = ox * math.sin(ang) + (oy - 0.3) * math.cos(ang) + 0.3
                pts.append((px, py - 0.12))
            pen.poly(pts, fill=b, outline=GOLD)
            lab = ["10", "J", "Q", "K", "A"][k]
            cx0 = (pts[0][0] + pts[1][0]) / 2 * 0.95 + (pts[3][0] - pts[0][0]) * 0.18
            cy0 = (pts[0][1] + pts[1][1]) / 2 + (pts[3][1] - pts[0][1]) * 0.17
            pen.text(lab, cx0, cy0, 0.15, rgb("b01a2e") if k % 2 else ink, "DejaVuSerif-Bold.ttf")
            cx1 = (pts[0][0] + pts[1][0]) / 2 + (pts[3][0] - pts[0][0]) * 0.42
            cy1 = (pts[0][1] + pts[1][1]) / 2 + (pts[3][1] - pts[0][1]) * 0.42
            pen.text("\u2665" if k % 2 else "\u2660", cx1, cy1, 0.26, rgb("b01a2e") if k % 2 else ink, "DejaVuSans.ttf")
        pen.commit(g, P.w * 0.01, 0.8)
        # 王冠
        cy_ = 0.30
        def cp(x, y):
            return (x * 0.82, y * 0.8 + cy_)
        crown = [cp(-0.58, 0.28), cp(-0.7, -0.38), cp(-0.35, -0.08), cp(0.0, -0.55), cp(0.35, -0.08), cp(0.7, -0.38), cp(0.58, 0.28)]
        pen.poly(crown, fill=GOLD, outline=ink)
        pen.rect(-0.49, cp(0, 0.22)[1], 0.98, 0.15, fill=mix(GOLD, ink, 0.2), outline=ink, width=lw, r=0.03)
        for (jx, jy, col) in [(-0.35, 0.31, rgb("ff4d5e")), (0.0, 0.31, rgb("4de0ff")), (0.35, 0.31, rgb("ff4d5e"))]:
            q = cp(jx, jy)
            pen.ell(q[0], q[1] + 0.02, 0.06, fill=col, outline=ink)
        for (tx, ty) in [(-0.7, -0.4), (0.0, -0.58), (0.7, -0.4)]:
            q = cp(tx, ty)
            pen.ell(q[0], q[1], 0.08, fill=b, outline=ink)
        pen.commit(g, P.w * 0.016, 1.0)
        for (sx, sy, sr) in [(0.0, -0.95, 0.14), (-0.85, -0.5, 0.1), (0.88, -0.45, 0.1), (-0.95, 0.4, 0.08), (0.95, 0.45, 0.08)]:
            sparkle(pen, sx, sy, sr, b)
        pen.commit(g, P.w * 0.014)


def make_joker(idx, w, h):
    """idx: 0..9。RGB の w x h を返す"""
    D = DESIGNS[idx]
    P = Painter(w, h)
    background(P, D, idx)
    cx, cy, R = w / 2, h * 0.43, w * 0.37
    medallion(P, D, cx, cy, R)
    emblem(P, D, idx, cx, cy, R)
    frame(P, D)
    corners(P, D, idx)
    nameplate(P, D)
    return P.img.convert("RGB")


if __name__ == "__main__":
    here = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    out = os.path.join(here, "RawAssets", "Textures", "preview_jokers.png")
    W, H = 550, 770
    sheet = Image.new("RGB", (W * 5 + 60, H * 2 + 30), (20, 20, 22))
    for i in range(10):
        im = make_joker(i, W * 2, H * 2).resize((W, H), Image.LANCZOS)
        sheet.paste(im, (10 + (i % 5) * (W + 10), 10 + (i // 5) * (H + 10)))
    sheet.save(out)
    print("wrote", out)
