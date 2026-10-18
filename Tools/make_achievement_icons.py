"""
Steam の実績アイコンを作る (手続き生成。ジョーカーの絵柄 joker_art.py と同じ作り方)。
  python Tools/make_achievement_icons.py
出力: RawAssets/Achievements/<ApiName>.png (解除後・カラー) と <ApiName>_locked.png (解除前・グレー)  256x256
      RawAssets/Achievements/_preview.png (確認用の一覧)
Steamworks の「Stats & Achievements」で、各実績に 解除後 / 解除前 の2枚を登録する。
ApiName と名前は Source/JokerInThePack/Game/JIPAchievements.cpp と同じ。
"""
import math
import os
import re

from PIL import Image, ImageDraw, ImageEnhance, ImageFilter, ImageOps

import joker_art as J
from joker_art import Pen, Painter, rgb, mix, with_alpha, font, GOLD, sparkle, jester_cap

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "RawAssets", "Achievements")
SIZE = 512

CATS = {
    "start": dict(a=rgb("39e6d6"), b=rgb("e8fffb"), glow=rgb("22d3c5"), bg0=rgb("04141a"), bg1=rgb("0b4a52")),
    "tool": dict(a=rgb("ffa31f"), b=rgb("fff0cc"), glow=rgb("ff8a00"), bg0=rgb("0b0b0e"), bg1=rgb("4a3010")),
    "factory": dict(a=rgb("6fb1ff"), b=rgb("e6f2ff"), glow=rgb("4d9bff"), bg0=rgb("03101a"), bg1=rgb("0e4272")),
    "joker": dict(a=rgb("c58bff"), b=rgb("f5e6ff"), glow=rgb("b05cff"), bg0=rgb("07031a"), bg1=rgb("3a1478")),
    "poker": dict(a=rgb("ff4d5e"), b=rgb("ffe0e3"), glow=rgb("ff2d44"), bg0=rgb("160407"), bg1=rgb("6e0f1f")),
    "money": dict(a=rgb("ffcf4a"), b=rgb("fff3c2"), glow=rgb("ffb300"), bg0=rgb("160f04"), bg1=rgb("6b4a0e")),
    "time": dict(a=rgb("c9d2dc"), b=rgb("f2f6fa"), glow=rgb("9fb4c8"), bg0=rgb("0b0d12"), bg1=rgb("2c3846")),
    "green": dict(a=rgb("4ee08a"), b=rgb("d9ffe8"), glow=rgb("22c55e"), bg0=rgb("031209"), bg1=rgb("0c5a30")),
}


# ------------------------------------------------------------------ 小さな絵 (単位円 -1..1)
def child(p, cx, cy, s):
    c = Pen(p.P, p.cx + cx * p.u, p.cy + cy * p.u, p.u * s)
    c.L, c.d = p.L, p.d
    return c


def card(p, col, x=0.0, y=0.0, rot=0.0, label="", suit=None, scale=1.0, red=False, ink=rgb("1a1a22")):
    w, h = 0.55 * scale, 0.78 * scale
    a = math.radians(rot)
    pts = []
    for (ox, oy) in [(-w, -h), (w, -h), (w, h), (-w, h)]:
        pts.append((x + ox * math.cos(a) - oy * math.sin(a), y + ox * math.sin(a) + oy * math.cos(a)))
    p.poly(pts, fill=col["b"], outline=ink)
    cc = (x, y)
    if label:
        tx = x + (-w * 0.55) * math.cos(a) - (-h * 0.62) * math.sin(a)
        ty = y + (-w * 0.55) * math.sin(a) + (-h * 0.62) * math.cos(a)
        p.text(label, tx, ty, 0.34 * scale, rgb("c0182c") if red else ink)
    if suit:
        p.text(suit, x + 0.12 * scale * math.sin(a) * 0, y + 0.18 * scale, 0.7 * scale, rgb("c0182c") if red else ink, "DejaVuSans.ttf")


def fan(p, col, cards, spread=19.0, scale=0.85, dy=0.12):
    n = len(cards)
    for i, (lab, suit, red) in enumerate(cards):
        ang = (i - (n - 1) / 2.0) * spread
        x = (i - (n - 1) / 2.0) * 0.36 * scale
        card(p, col, x, dy + abs(i - (n - 1) / 2.0) ** 2 * 0.03, ang, lab, suit, scale, red)


def coin(p, col, label="$", r=0.78):
    p.ell(0, 0, r, fill=GOLD, outline=rgb("3a2a05"))
    p.ell(0, 0, r * 0.82, fill=None, outline=rgb("3a2a05"), width=4)
    p.ell(0, 0, r * 0.88, fill=None, outline=rgb("fff3c2"), width=2)
    p.text(label, 0, 0.02, 0.72 if len(label) == 1 else 0.5, rgb("3a2a05"))


def coin_stack(p, col, n=4, x=0.0, y=0.0, s=1.0):
    for k in range(n):
        yy = y + 0.7 * s - k * 0.17 * s
        side = mix(GOLD, rgb("000000"), 0.22)
        p.ell(x, yy + 0.1 * s, 0.62 * s, 0.2 * s, fill=side, outline=rgb("3a2a05"), width=2)
        p.rect(x - 0.62 * s, yy - 0.0 * s, 1.24 * s, 0.1 * s, fill=side)
        p.ell(x, yy, 0.62 * s, 0.2 * s, fill=GOLD, outline=rgb("3a2a05"), width=2)
        p.ell(x, yy, 0.4 * s, 0.12 * s, fill=None, outline=rgb("fff3c2"), width=2)


def gear(p, col, r_out=0.95, r_in=0.72, n=10):
    pts = []
    for k in range(n * 2):
        ang = math.pi * k / n
        r = r_out if k % 2 == 0 else r_in
        for d in (-0.4, 0.4):
            pts.append((r * math.cos(ang + d * math.pi / n), r * math.sin(ang + d * math.pi / n)))
    p.poly(pts, fill=mix(col["bg0"], col["a"], 0.55), outline=col["a"])
    p.ell(0, 0, r_in * 0.55, fill=col["bg0"], outline=col["a"], width=4)
    p.ell(0, 0, 0.12, fill=col["a"])


def bolt(p, col):
    pts = [(0.25, -1.0), (-0.45, 0.1), (0.0, 0.1), (-0.25, 1.0), (0.5, -0.2), (0.05, -0.2)]
    p.poly(pts, fill=col["b"], outline=col["a"])


def conveyor(p, col, with_cards=True):
    p.rect(-1.0, 0.1, 2.0, 0.45, fill=mix(col["bg0"], col["a"], 0.35), outline=col["a"], width=3, r=0.2)
    for x in (-0.7, -0.25, 0.2, 0.65):
        p.ell(x, 0.33, 0.12, fill=col["a"])
    if with_cards:
        for x in (-0.55, 0.0, 0.55):
            p.rect(x - 0.18, -0.35, 0.36, 0.5, fill=col["b"], outline=rgb("1a1a22"), width=2, r=0.04)
    p.line([(-0.8, 0.85), (0.8, 0.85)], with_alpha(col["a"], 200), 4)
    p.line([(0.8, 0.85), (0.55, 0.7)], with_alpha(col["a"], 200), 4)
    p.line([(0.8, 0.85), (0.55, 1.0)], with_alpha(col["a"], 200), 4)


def fork(p, col):
    p.line([(-1.0, 0.0), (-0.1, 0.0)], col["a"], 8)
    p.line([(-0.1, 0.0), (0.9, -0.6)], col["a"], 8)
    p.line([(-0.1, 0.0), (0.9, 0.6)], col["a"], 8)
    p.ell(-0.95, 0.0, 0.14, fill=col["b"])
    p.rect(0.8, -0.78, 0.35, 0.34, fill=col["b"], outline=rgb("1a1a22"), width=2, r=0.04)
    p.rect(0.8, 0.44, 0.35, 0.34, fill=col["b"], outline=rgb("1a1a22"), width=2, r=0.04)


def box(p, col, band=True, x=0.0, y=0.05, s=0.75):
    c = math.cos(math.radians(30)) * s
    top = [(x, y - s), (x + c, y - s * 0.5), (x, y), (x - c, y - s * 0.5)]
    left = [(x - c, y - s * 0.5), (x, y), (x, y + s), (x - c, y + s * 0.5)]
    right = [(x + c, y - s * 0.5), (x, y), (x, y + s), (x + c, y + s * 0.5)]
    ink = rgb("2a1c0c")
    p.poly(top, fill=rgb("e9c58e"), outline=ink)
    p.poly(left, fill=rgb("c49a60"), outline=ink)
    p.poly(right, fill=rgb("a87d46"), outline=ink)
    if band:
        p.poly([(x - c, y - s * 0.1), (x, y + s * 0.4), (x, y + s * 0.62), (x - c, y + s * 0.12)], fill=rgb("e04b4b"), outline=ink)
        p.poly([(x + c, y - s * 0.1), (x, y + s * 0.4), (x, y + s * 0.62), (x + c, y + s * 0.12)], fill=rgb("b83030"), outline=ink)


def funnel(p, col):
    p.poly([(-0.9, -0.7), (0.9, -0.7), (0.22, 0.25), (-0.22, 0.25)], fill=mix(col["bg0"], col["a"], 0.5), outline=col["a"])
    p.rect(-0.22, 0.25, 0.44, 0.6, fill=mix(col["bg0"], col["a"], 0.4), outline=col["a"], width=3)
    for k, dx in enumerate((-0.5, 0.0, 0.5)):
        p.rect(dx - 0.14, -1.0 - k * 0.0, 0.28, 0.38, fill=col["b"], outline=rgb("1a1a22"), width=2, r=0.03)


def wind(p, col):
    for k, yy in enumerate((-0.55, 0.0, 0.55)):
        p.line([(-1.0, yy), (0.35 + 0.15 * (k % 2), yy)], col["a"], 9)
        p.line([(0.35 + 0.15 * (k % 2), yy), (0.15 + 0.15 * (k % 2), yy - 0.2)], col["a"], 9)
    for (x, y, r) in [(0.7, -0.65, 28), (0.95, 0.05, -35), (0.75, 0.65, 15)]:
        card(p, col, x, y, r, "", None, 0.4)


def drone(p, col):
    p.line([(-0.6, -0.6), (0.6, 0.6)], col["a"], 8)
    p.line([(0.6, -0.6), (-0.6, 0.6)], col["a"], 8)
    for (x, y) in [(-0.7, -0.7), (0.7, -0.7), (-0.7, 0.7), (0.7, 0.7)]:
        p.ell(x, y, 0.3, fill=mix(col["bg0"], col["a"], 0.3), outline=col["a"], width=4)
    p.rect(-0.22, -0.22, 0.44, 0.44, fill=col["b"], outline=col["a"], width=3, r=0.08)


def clock(p, col, label=""):
    p.ell(0, 0, 0.9, fill=mix(col["bg0"], col["a"], 0.25), outline=col["a"], width=6)
    for k in range(12):
        a = math.pi * 2 * k / 12
        p.line([(0.78 * math.sin(a), -0.78 * math.cos(a)), (0.68 * math.sin(a), -0.68 * math.cos(a))], col["b"], 5)
    p.line([(0, 0), (0, -0.55)], col["b"], 9)
    p.line([(0, 0), (0.4, 0.2)], col["b"], 9)
    p.ell(0, 0, 0.07, fill=col["a"])


def pile(p, col, big=False):
    """カードの山: 段ごとに、小さなカードを並べる"""
    rows = 7 if not big else 9
    for r in range(rows):
        t = r / (rows - 1)
        y = 0.85 - r * (1.7 / rows)
        n = max(1, int(round(1 + (1 - t) * (rows + 1) * 0.9)))
        wspan = 0.18 + (1 - t) * 0.82
        for k in range(n):
            x = 0.0 if n == 1 else -wspan + 2 * wspan * k / (n - 1)
            colr = col["b"] if (k + r) % 3 else rgb("e0505e")
            p.rect(x - 0.1, y - 0.1, 0.2, 0.17, fill=colr, outline=rgb("1a1a22"), width=2, r=0.03)


def tree(p, col):
    nodes = [(-0.8, 0.0), (-0.1, -0.6), (-0.1, 0.0), (-0.1, 0.6), (0.7, -0.6), (0.7, 0.3)]
    links = [(0, 1), (0, 2), (0, 3), (1, 4), (3, 5)]
    for a, b in links:
        p.line([nodes[a], (nodes[a][0] / 2 + nodes[b][0] / 2, nodes[a][1]), (nodes[a][0] / 2 + nodes[b][0] / 2, nodes[b][1]), nodes[b]], col["a"], 5)
    for i, (x, y) in enumerate(nodes):
        p.rect(x - 0.22, y - 0.17, 0.44, 0.34, fill=col["b"] if i == 0 else mix(col["bg0"], col["a"], 0.4), outline=col["a"], width=3, r=0.08)


def clipboard(p, col):
    p.rect(-0.7, -0.85, 1.4, 1.7, fill=col["b"], outline=rgb("1a1a22"), width=3, r=0.1)
    p.rect(-0.3, -1.0, 0.6, 0.25, fill=mix(col["bg0"], col["a"], 0.6), outline=rgb("1a1a22"), width=3, r=0.06)
    for k, yy in enumerate((-0.45, 0.0, 0.45)):
        p.line([(-0.5, yy), (-0.38, yy + 0.12), (-0.2, yy - 0.12)], rgb("1fa65a"), 7)
        p.line([(0.0, yy), (0.5, yy)], rgb("5a5a66"), 6)


def house(p, col):
    p.poly([(-0.95, -0.05), (0.0, -0.9), (0.95, -0.05)], fill=col["a"], outline=rgb("1a1a22"))
    p.rect(-0.7, -0.05, 1.4, 0.95, fill=col["b"], outline=rgb("1a1a22"), width=3)
    p.rect(-0.18, 0.3, 0.36, 0.6, fill=mix(col["bg0"], col["a"], 0.6), outline=rgb("1a1a22"), width=3)
    p.text("♥", -0.42, 0.35, 0.4, rgb("c0182c"), "DejaVuSans.ttf")
    p.text("♠", 0.42, 0.35, 0.4, rgb("1a1a22"), "DejaVuSans.ttf")


def room(p, col):
    p.rect(-0.45, -0.45, 0.9, 0.9, fill=mix(col["bg0"], col["a"], 0.3), outline=col["a"], width=5, r=0.05)
    for (dx, dy) in [(-1, -1), (1, -1), (-1, 1), (1, 1)]:
        p.line([(dx * 0.55, dy * 0.55), (dx * 0.95, dy * 0.95)], col["b"], 7)
        p.line([(dx * 0.95, dy * 0.95), (dx * 0.95 - dx * 0.3, dy * 0.95)], col["b"], 7)
        p.line([(dx * 0.95, dy * 0.95), (dx * 0.95, dy * 0.95 - dy * 0.3)], col["b"], 7)


def crown(p, col, s=1.0, y=0.0):
    def c(x, yy):
        return (x * s, yy * s + y)
    pts = [c(-0.8, 0.5), c(-0.9, -0.5), c(-0.45, -0.1), c(0.0, -0.75), c(0.45, -0.1), c(0.9, -0.5), c(0.8, 0.5)]
    p.poly(pts, fill=GOLD, outline=rgb("3a2a05"))
    p.rect(-0.82 * s, 0.4 * s + y, 1.64 * s, 0.24 * s, fill=mix(GOLD, rgb("000000"), 0.2), outline=rgb("3a2a05"), width=3, r=0.04)
    for (jx, col2) in [(-0.45, rgb("ff4d5e")), (0.0, rgb("4de0ff")), (0.45, rgb("ff4d5e"))]:
        p.ell(jx * s, 0.52 * s + y, 0.09 * s, fill=col2, outline=rgb("3a2a05"))
    for (tx, ty) in [(-0.9, -0.5), (0.0, -0.75), (0.9, -0.5)]:
        p.ell(tx * s, ty * s + y, 0.1 * s, fill=col["b"], outline=rgb("3a2a05"))


def cap(p, col, s=1.0):
    jester_cap(p, 0.0, -0.1, 1.0 * s, col["a"], col["b"], rgb("1a1a22"))


def ring_dots(p, col, filled):
    for k in range(10):
        a = math.pi * 2 * k / 10 - math.pi / 2
        x, y = 0.9 * math.cos(a), 0.9 * math.sin(a)
        p.ell(x, y, 0.12, fill=col["b"] if k < filled else mix(col["bg0"], col["a"], 0.25), outline=col["a"], width=2)


def mag(p, col):
    p.ell(-0.1, -0.1, 0.55, fill=None, outline=col["b"], width=9)
    p.line([(0.3, 0.3), (0.85, 0.85)], col["b"], 13)


def hand_icon(p, col, kind):
    H, S, D, C = "♥", "♠", "♦", "♣"
    sets = {
        "flush": [("A", H, True), ("J", H, True), ("8", H, True), ("5", H, True), ("3", H, True)],
        "four": [("A", H, True), ("A", S, False), ("A", D, True), ("A", C, False)],
        "royal": [("10", H, True), ("J", H, True), ("Q", H, True), ("K", H, True), ("A", H, True)],
        "sf": [("5", H, True), ("6", H, True), ("7", H, True), ("8", H, True), ("9", H, True)],
    }
    fan(p, col, sets[kind], spread=17 if kind != "four" else 22, scale=0.78 if kind != "four" else 0.9)


def bat_slash(p, col):
    pass


# ------------------------------------------------------------------ 実績ごとの絵
def lock_text(p, col, s):
    p.text(s, 0, 0, 0.5, col["b"])


SPECS = {
    # 実績の順番は JIPAchievements.cpp と同じ (ApiName で結ぶ)
    "ACH_FIRST_CARD": ("start", lambda p, c: (card(p, c, 0, 0, -8, "A", "♠", 1.15), sparkle(p, 0.75, -0.75, 0.2, c["b"])), ""),
    "ACH_FIRST_SALE": ("start", lambda p, c: (card(p, c, -0.3, 0.1, -12, "", None, 0.85), coin(p, c, "$", 0.55) if False else child(p, 0.55, 0.3, 0.6) and coin(child(p, 0.55, 0.3, 0.6), c, "$")), ""),
    "ACH_FIRST_SKILL": ("start", lambda p, c: tree(p, c), ""),
    "ACH_BLOWER": ("tool", lambda p, c: wind(p, c), ""),
    "ACH_FIRST_MACHINE": ("factory", lambda p, c: gear(p, c), ""),
    "ACH_CONVEYOR": ("factory", lambda p, c: conveyor(p, c), ""),
    "ACH_SORTER": ("factory", lambda p, c: fork(p, c), ""),
    "ACH_DRONE": ("factory", lambda p, c: drone(p, c), ""),
    "ACH_BOX_PACKER": ("factory", lambda p, c: box(p, c), ""),
    "ACH_FIRST_JOKER": ("joker", lambda p, c: (cap(p, c), mag(child(p, 0.45, 0.35, 0.65), c)), ""),
    "ACH_JOKERS_5": ("joker", lambda p, c: (ring_dots(p, c, 5), cap(child(p, 0, 0.05, 0.6), c)), "5/10"),
    "ACH_JOKERS_ALL": ("joker", lambda p, c: (ring_dots(p, c, 10), cap(child(p, 0, 0.05, 0.6), c)), "10/10"),
    "ACH_FLUSH": ("poker", lambda p, c: hand_icon(p, c, "flush"), ""),
    "ACH_FULL_HOUSE": ("poker", lambda p, c: house(p, c), ""),
    "ACH_FOUR_KIND": ("poker", lambda p, c: hand_icon(p, c, "four"), ""),
    "ACH_ROYAL": ("poker", lambda p, c: (hand_icon(child(p, 0, 0.18, 1.0), c, "royal"), crown(child(p, 0, -0.62, 0.55), c)), ""),
    "ACH_CHIPS_1K": ("money", lambda p, c: coin(p, c, "$"), "$1K"),
    "ACH_CHIPS_100K": ("money", lambda p, c: coin_stack(p, c, 4), "$100K"),
    "ACH_CHIPS_1M": ("money", lambda p, c: (coin_stack(p, c, 5, -0.5, 0.0, 0.7), coin_stack(p, c, 5, 0.5, 0.0, 0.7), coin(child(p, 0, -0.35, 0.6), c, "$")), "$1M"),
    "ACH_ALL_MISSIONS": ("green", lambda p, c: clipboard(p, c), ""),
    "ACH_CARDS_100K": ("money", lambda p, c: pile(p, c), "100K"),
    "ACH_PLAY_1H": ("time", lambda p, c: clock(p, c), "1H"),
    "ACH_PLAY_10H": ("time", lambda p, c: clock(p, c), "10H"),
    "ACH_PLAY_100H": ("time", lambda p, c: (clock(p, c), sparkle(p, 0.85, -0.85, 0.22, c["b"]), sparkle(p, -0.9, -0.7, 0.14, c["b"])), "100H"),
    "ACH_CLEAR_2M": ("joker", lambda p, c: (pile(child(p, 0, 0.1, 0.8), c), cap(child(p, 0.0, -0.55, 0.5), c)), "2M"),
    "ACH_CLEAR_20M": ("joker", lambda p, c: (pile(child(p, 0, 0.1, 0.9), c), cap(child(p, 0.0, -0.6, 0.55), c)), "20M"),
    "ACH_CLEAR_200M": ("joker", lambda p, c: (pile(child(p, 0, 0.1, 1.0), c, True), cap(child(p, 0.0, -0.65, 0.6), c), sparkle(p, 0.8, -0.8, 0.2, c["b"])), "200M"),
    "ACH_FAST_CLEAR": ("joker", lambda p, c: (clock(child(p, -0.25, 0.0, 0.75), c), cap(child(p, 0.5, 0.0, 0.5), c), bolt(child(p, 0.75, 0.55, 0.35), c)), "30min"),
    "ACH_STRAIGHT_FLUSH": ("poker", lambda p, c: hand_icon(p, c, "sf"), ""),
    "ACH_HANDS_100": ("poker", lambda p, c: fan(p, c, [("A", "♥", True), ("K", "♥", True), ("Q", "♥", True)], 22, 0.95), "x100"),
    "ACH_HANDS_1000": ("poker", lambda p, c: (fan(p, c, [("A", "♥", True), ("K", "♥", True), ("Q", "♥", True)], 22, 0.95), sparkle(p, 0.85, -0.8, 0.22, c["b"])), "x1000"),
    "ACH_ALL_HANDS": ("poker", lambda p, c: (clipboard(child(p, 0, 0, 0.9), c), card(child(p, 0.55, 0.45, 0.6), c, 0, 0, 12, "♥", None, 0.8)), "8/8"),
    "ACH_DEALER": ("joker", lambda p, c: (fan(child(p, 0, 0.1, 0.9), c, [("10", "♥", True), ("J", "♥", True), ("Q", "♥", True), ("K", "♥", True), ("A", "♥", True)], 17, 0.7), crown(child(p, 0, 0.35, 0.8), c)), ""),
    "ACH_LUCKY_START": ("joker", lambda p, c: (cap(child(p, 0, 0.1, 0.9), c), sparkle(p, 0.8, -0.8, 0.22, c["b"]), sparkle(p, -0.85, -0.5, 0.15, c["b"]), sparkle(p, 0.9, 0.2, 0.12, c["b"])), "3min"),
    "ACH_FAKE_JOKER": ("joker", lambda p, c: (card(p, c, 0, 0, -6, "", None, 1.15), J_text(p, "?", 0, 0.0, 0.95, rgb("5a5a66")), J_text(p, "AD", 0.0, 0.6, 0.3, rgb("c0182c"))), ""),
    "ACH_JOKER_COLLECTOR": ("joker", lambda p, c: (ring_dots(p, c, 10), cap(child(p, 0, 0.05, 0.6), c), sparkle(p, 0.85, -0.85, 0.2, c["b"])), "ALL"),
    "ACH_MACHINES_10": ("factory", lambda p, c: (gear(child(p, -0.35, 0.0, 0.75), c), gear(child(p, 0.55, 0.3, 0.5), c, n=8)), "x10"),
    "ACH_GENERATOR": ("tool", lambda p, c: bolt(p, c), ""),
    "ACH_COLLECTOR": ("tool", lambda p, c: (p.ell(0, 0.15, 0.75, fill=mix(c["bg0"], c["a"], 0.3), outline=c["a"], width=5), card(child(p, 0, -0.5, 0.5), c, 0, 0, 0, "", None, 0.8), p.line([(0, -0.2), (0, 0.55)], c["b"], 8)), ""),
    "ACH_VACUUM": ("tool", lambda p, c: funnel(p, c), ""),
    "ACH_ROOM_MAX": ("factory", lambda p, c: room(p, c), ""),
    "ACH_BELT_100": ("factory", lambda p, c: conveyor(p, c), "100"),
    "ACH_CARDS_1M": ("money", lambda p, c: (pile(p, c, True), sparkle(p, 0.85, -0.8, 0.22, c["b"])), "1M"),
    "ACH_CHIPS_10M": ("money", lambda p, c: (crown(child(p, 0, -0.55, 0.6), c), coin_stack(child(p, 0, 0.35, 1.0), c, 5)), "$10M"),
    "ACH_CPM_10K": ("money", lambda p, c: (coin(child(p, -0.2, 0.0, 0.8), c, "$"), bolt(child(p, 0.7, 0.0, 0.5), c)), "$10K/min"),
    "ACH_BOX_SOLD": ("money", lambda p, c: (box(p, c), sparkle(p, 0.85, -0.8, 0.2, c["b"])), ""),
}


def J_text(p, s, x, y, size, color):
    p.text(s, x, y, size, color, "DejaVuSerif-Bold.ttf")


# ------------------------------------------------------------------ 組み立て
def make_icon(api):
    cat, fn, badge = SPECS[api]
    C = CATS[cat]
    w = h = SIZE
    P = Painter(w, h)
    base = J.radial(w, h, w / 2, h * 0.45, h * 0.75, C["bg1"], C["bg0"]).convert("RGBA")
    P.img = base
    # 背景の模様 (系統ごとに少し変える)
    L = P.layer()
    d = ImageDraw.Draw(L)
    for k in range(-6, 14):
        d.line([(k * w * 0.12, 0), (k * w * 0.12 + h * 0.6, h)], fill=with_alpha(C["a"], 18), width=3)
    P.put(L)
    # 円
    cx, cy, R = w / 2, h * 0.45, w * 0.36
    L = P.layer()
    d = ImageDraw.Draw(L)
    d.ellipse([cx - R, cy - R, cx + R, cy + R], fill=with_alpha(C["bg0"], 130))
    d.ellipse([cx - R, cy - R, cx + R, cy + R], outline=with_alpha(C["a"], 255), width=7)
    d.ellipse([cx - R * 0.9, cy - R * 0.9, cx + R * 0.9, cy + R * 0.9], outline=with_alpha(C["a"], 110), width=3)
    P.put(L, glow=C["glow"], glow_r=14, glow_amt=1.0)
    # 絵
    pen = Pen(P, cx, cy, R * 0.72)
    fn(pen, C)
    pen.commit(C["glow"], 10, 0.9)
    # バッジ
    if badge:
        f = font("DejaVuSans-Bold.ttf", h * (0.115 if len(badge) <= 5 else 0.09))
        bb = f.getbbox(badge)
        bw, bh = bb[2] - bb[0], bb[3] - bb[1]
        px, py = w / 2, h * 0.865
        L = P.layer()
        d = ImageDraw.Draw(L)
        d.rounded_rectangle([px - bw / 2 - 28, py - bh / 2 - 22, px + bw / 2 + 28, py + bh / 2 + 22], radius=30, fill=with_alpha(C["bg0"], 235), outline=C["a"] + (255,), width=5)
        d.text((px - bw / 2 - bb[0], py - bh / 2 - bb[1] - 3), badge, font=f, fill=C["b"] + (255,))
        P.put(L, glow=C["glow"], glow_r=8, glow_amt=0.7)
    # 枠 (角丸の四角)
    L = P.layer()
    d = ImageDraw.Draw(L)
    d.rounded_rectangle([6, 6, w - 7, h - 7], radius=56, outline=with_alpha(C["a"], 255), width=10)
    d.rounded_rectangle([22, 22, w - 23, h - 23], radius=44, outline=with_alpha(GOLD, 150), width=3)
    P.put(L, glow=C["glow"], glow_r=10, glow_amt=0.8)
    img = P.img
    # 角を丸く切り抜く
    mask = Image.new("L", (w, h), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, w - 1, h - 1], radius=62, fill=255)
    img.putalpha(mask)
    return img.resize((256, 256), Image.LANCZOS)


def make_locked(icon):
    rgb_img = icon.convert("RGB")
    a = icon.split()[3]
    g = ImageOps.grayscale(rgb_img)
    g = ImageEnhance.Brightness(g).enhance(0.62)
    g = ImageEnhance.Contrast(g).enhance(0.85)
    out = Image.merge("RGB", (g, g, g)).convert("RGBA")
    out.putalpha(a)
    return out


def main():
    os.makedirs(OUT, exist_ok=True)
    cpp = open(os.path.join(ROOT, "Source", "JokerInThePack", "Game", "JIPAchievements.cpp"), encoding="utf-8").read()
    apis = re.findall(r'\{ TEXT\("(ACH_[A-Z0-9_]+)"\)', cpp)
    missing = [a for a in apis if a not in SPECS]
    if missing:
        raise SystemExit("icon spec missing: %s" % missing)
    icons = []
    for api in apis:
        ic = make_icon(api)
        ic.save(os.path.join(OUT, api + ".png"), optimize=True)
        lk = make_locked(ic)
        lk.save(os.path.join(OUT, api + "_locked.png"), optimize=True)
        icons.append((api, ic, lk))
        print(api)
    # 確認用
    cols = 8
    rows = (len(icons) + cols - 1) // cols
    sheet = Image.new("RGB", (cols * 266 + 10, rows * 2 * 266 + 10), (18, 18, 22))
    for i, (api, ic, lk) in enumerate(icons):
        x, y = 10 + (i % cols) * 266, 10 + (i // cols) * 2 * 266
        sheet.paste(ic, (x, y), ic)
        sheet.paste(lk, (x, y + 266), lk)
    sheet.save(os.path.join(OUT, "_preview.png"))
    print("wrote", len(icons) * 2, "icons")


if __name__ == "__main__":
    main()
