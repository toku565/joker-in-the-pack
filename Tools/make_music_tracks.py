"""
ゲーム中の BGM の2曲目以降を合成して WAV を作る (1曲目は make_music.py の S_Music)。
ゲーム中は S_Music → S_Music2 → S_Music3 → S_Music4 → S_Music … と順番に流す (曲の間に少し間をあける)。
  python Tools/make_music_tracks.py            (3曲とも)
  python Tools/make_music_tracks.py 2 4        (2曲目と4曲目だけ)
出力: RawAssets/Sounds/S_Music2.wav (ボサノバ) / S_Music3.wav (夜のバラード) / S_Music4.wav (オルガンのブルース)
曲はループさせず、頭から終わりまで1回流す (終わりは最後の和音が自然に消える)。

メロディ (テーマ) は手で書いた音符。アドリブの部分だけ、和音の音を拍の頭に置く決まりで乱数から作る。
"""
import os
import sys

import numpy as np
from scipy import ndimage, signal

from make_music import SR, add, bass, midi, save, sos

# ---------------------------------------------------------------------------
# 楽器
# ---------------------------------------------------------------------------


def _t(dur):
    return np.arange(int(SR * dur)) / SR


def vibes(freq, dur, vel, motor=5.2):
    """ビブラフォン (金属の板: 1 : 4 : 10 倍の倍音。モーターでゆれる)"""
    t = _t(dur + 1.2)
    y = np.sin(2 * np.pi * freq * t) * np.exp(-t * 0.9)
    y += 0.22 * np.sin(2 * np.pi * freq * 3.99 * t) * np.exp(-t * 3.5)
    if freq * 9.9 < 15000:
        y += 0.05 * np.sin(2 * np.pi * freq * 9.9 * t) * np.exp(-t * 9.0)
    y += 0.12 * np.sin(2 * np.pi * freq * 6.1 * t) * np.exp(-t * 160)   # マレットの当たる音
    trem = 1 - 0.26 * (0.5 + 0.5 * np.sin(2 * np.pi * motor * t))
    damp = np.where(t < dur, 1.0, np.exp(-(t - dur) * 5.0))            # 足のダンパーを上げると止まる
    return y * trem * damp * np.clip(t / 0.002, 0, 1) * vel


def piano(freq, dur, vel, hard=0.5):
    """ピアノ (少しずれた倍音・弦2本のうなり・2段の減衰。dur で鍵盤を離す)"""
    t = _t(dur + 0.5)
    y = np.zeros(len(t))
    b = 0.00035
    for k in range(1, 14):
        fk = k * freq * np.sqrt(1 + b * k * k)
        if fk > 15000:
            break
        a = 1.0 / k ** (1.6 - hard * 0.6)
        dec = 0.5 + 0.32 * k + freq / 700.0
        env = 0.72 * np.exp(-t * dec) + 0.28 * np.exp(-t * dec * 0.22)
        y += a * env * (np.sin(2 * np.pi * fk * t + k) + 0.6 * np.sin(2 * np.pi * fk * 1.0007 * t + 2 * k))
    rng = np.random.default_rng(int(freq * 10) % 9973)
    ham = sos(rng.standard_normal(len(t)), "bandpass", [min(freq * 2, 9000), min(freq * 9, 14000)], 1) * np.exp(-t * 110) * 0.05 * (0.5 + hard)
    rel = np.where(t < dur, 1.0, np.exp(-(t - dur) * 14.0))
    return (y / 2.2 + ham) * rel * np.clip(t / 0.002, 0, 1) * vel


def guitar(freq, dur, vel, nylon=True, tone=0.5):
    """ギター (弦をはじいた位置で決まる倍音。高い倍音ほど早く消える)"""
    t = _t(dur + 0.25)
    p = 0.19 if nylon else 0.14
    y = np.zeros(len(t))
    for k in range(1, 16):
        fk = k * freq * (1 + 0.00008 * k * k)
        if fk > 14000:
            break
        a = abs(np.sin(np.pi * k * p)) / k ** (1.15 if nylon else 1.3)
        dec = 1.1 + 0.5 * k * (1.4 - tone) + freq / 900.0
        y += a * np.exp(-t * dec) * np.sin(2 * np.pi * fk * t + 0.7 * k)
    rng = np.random.default_rng(int(freq * 7) % 7919)
    pick = sos(rng.standard_normal(len(t)), "bandpass", [1500, 6000], 1) * np.exp(-t * 300) * (0.04 if nylon else 0.07)
    rel = np.where(t < dur, 1.0, np.exp(-(t - dur) * 25.0))
    return (y + pick) * rel * np.clip(t / 0.0015, 0, 1) * vel


# ハモンドオルガンのドローバー: 16' 5 1/3' 8' 4' 2 2/3' 2' 1 3/5' 1 1/3' 1'
_DRAW_RATIOS = (0.5, 1.5, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 8.0)


def organ(freq, dur, vel, draw=(8, 8, 8, 0, 0, 0, 0, 0, 0), perc=True, leslie=6.4):
    """オルガン (ドローバーの足し算・パーカッション・回るスピーカーのゆれ)"""
    t = _t(dur + 0.08)
    y = np.zeros(len(t))
    lfo = np.sin(2 * np.pi * leslie * t)
    for i, (d, r) in enumerate(zip(draw, _DRAW_RATIOS)):
        f = freq * r
        if d == 0 or f > 12000:
            continue
        ph = 2 * np.pi * f * t + (f * 0.0028 / leslie) * np.sin(2 * np.pi * leslie * t + i)
        y += (d / 8.0) * np.sin(ph)
    if perc:
        y += 0.7 * np.sin(2 * np.pi * freq * 3.0 * t) * np.exp(-t * 7.0)
    y *= 1 + 0.10 * lfo
    rng = np.random.default_rng(int(freq * 3) % 6007)
    click = sos(rng.standard_normal(len(t)), "highpass", 2500, 1) * np.exp(-t * 400) * 0.08
    env = np.clip(t / 0.004, 0, 1) * np.where(t < dur, 1.0, np.exp(-(t - dur) * 60.0))
    return (y / 3.0 + click) * env * vel


# ---- 打楽器 (乱数を渡す) ----

def kick(rng, vel):
    t = _t(0.35)
    f = 48 + 70 * np.exp(-t * 30)
    return np.sin(2 * np.pi * np.cumsum(f) / SR) * np.exp(-t * 11) * vel


def rim(rng, vel):
    t = _t(0.12)
    n = sos(rng.standard_normal(len(t)), "bandpass", [1500, 3500], 2) * np.exp(-t * 90)
    return (n * 0.8 + np.sin(2 * np.pi * 1750 * t) * np.exp(-t * 120)) * vel


def shaker(rng, vel):
    t = _t(0.09)
    n = sos(rng.standard_normal(len(t)), "bandpass", [4000, 9000], 2)
    return n * np.clip(t / 0.012, 0, 1) * np.exp(-t * 45) * vel


def ride(rng, vel):
    t = _t(1.4)
    n = sos(rng.standard_normal(len(t)), "bandpass", [3000, 8500], 1) * np.exp(-t * 3.2)
    ping_ = sum(np.sin(2 * np.pi * f * t + p) for f, p in ((3150, 0.2), (4390, 1.1), (5480, 2.3), (6920, 0.6))) * np.exp(-t * 4.5) * 0.12
    stick = sos(rng.standard_normal(len(t)), "highpass", 6000, 1) * np.exp(-t * 200) * 0.6
    return (n * 0.5 + ping_ + stick) * vel


def hat(rng, vel, open_=False):
    t = _t(0.3 if open_ else 0.08)
    n = sos(rng.standard_normal(len(t)), "bandpass", [6000, 10000], 2)
    return n * np.exp(-t * (12 if open_ else 70)) * vel


def snare(rng, vel):
    t = _t(0.25)
    n = sos(rng.standard_normal(len(t)), "bandpass", [1200, 6000], 1) * np.exp(-t * 22)
    body = np.sin(2 * np.pi * 190 * t) * np.exp(-t * 30) * 0.5
    return (n + body) * vel


def brush(rng, vel, dur=0.35):
    """ブラシで太鼓をこする音 (ゆっくり立ち上がるノイズ)"""
    t = _t(dur)
    n = sos(rng.standard_normal(len(t)), "bandpass", [1800, 7000], 1)
    env = np.sin(np.pi * np.clip(t / dur, 0, 1)) ** 1.5
    return n * env * vel


def brush_tap(rng, vel):
    t = _t(0.18)
    n = sos(rng.standard_normal(len(t)), "bandpass", [2000, 8000], 1)
    return n * np.clip(t / 0.004, 0, 1) * np.exp(-t * 35) * vel


# ---------------------------------------------------------------------------
# 曲の土台: 拍 → 秒 (スウィング)、パートごとのバッファ、自動のミックス
# ---------------------------------------------------------------------------

class Song:
    def __init__(self, bpm, bars, swing, seed, tail=6.0):
        self.beat = 60.0 / bpm
        self.swing = swing   # 8分音符の裏を何拍目に置くか (0.5 = まっすぐ / 0.62 くらい = スウィング)
        self.rng = np.random.default_rng(seed)
        self.length = bars * 4 * self.beat + tail
        self.n = int(self.length * SR)
        self.parts = {}

    def sec(self, b):
        whole = np.floor(b)
        frac = b - whole
        s = self.swing
        if frac < 0.5:
            f = frac / 0.5 * s
        else:
            f = s + (frac - 0.5) / 0.5 * (1 - s)
        return (whole + f) * self.beat

    def part(self, name):
        if name not in self.parts:
            self.parts[name] = np.zeros((self.n, 2))
        return self.parts[name]

    def put(self, name, sig, beat, pan=0.5, jitter=0.006):
        t = self.sec(beat) + (self.rng.uniform(-jitter, jitter) if jitter > 0 else 0.0)
        add(self.part(name), sig, max(0.0, t), pan)

    def dur(self, beat, length):
        return max(0.03, self.sec(beat + length) - self.sec(beat))

    def mix(self, levels, reverb=0.5, dry_parts=("bass", "kick")):
        """パートごとに、鳴っている所の音の大きさ (RMS) を levels (dB) にそろえてから混ぜる"""
        out = np.zeros((self.n, 2))
        wet_in = np.zeros((self.n, 2))
        for name, buf in self.parts.items():
            mono = np.abs(buf).sum(axis=1)
            frame = SR // 10
            m = mono[: len(mono) // frame * frame].reshape(-1, frame).mean(axis=1)
            active = m > m.max() * 0.05
            if not active.any():
                continue
            rms = np.sqrt(np.mean(buf[: len(m) * frame].reshape(len(m), frame, 2)[active] ** 2))
            g = 10 ** (levels.get(name, -12.0) / 20.0) / (rms + 1e-9)
            out += buf * g
            if name not in dry_parts:
                wet_in += buf * g
        ir_n = int(1.6 * SR)
        ir = self.rng.standard_normal(ir_n) * np.exp(-np.arange(ir_n) / SR * 2.8)
        ir = sos(ir, "lowpass", 5500, 1)
        ir[0] = 0
        ir = ir / np.sqrt(np.sum(ir ** 2)) * 0.5
        for c in range(2):
            out[:, c] += signal.fftconvolve(wet_in[:, c], ir)[: self.n] * reverb
        # 高すぎる音を少し丸める (長く聴いても耳が疲れないように)
        out = sos(out, "lowpass", 9000, 1) if out.ndim == 1 else np.stack([sos(out[:, c], "lowpass", 9000, 1) for c in range(2)], axis=1)
        # 最後はなめらかに消す
        fade = int(3.0 * SR)
        out[-fade:] *= np.linspace(1, 0, fade)[:, None] ** 2
        return master(out)


TARGET_RMS_DB = -18.5   # 1曲目 (S_Music) と同じ大きさに聞こえるように
PEAK = 0.6


def master(x):
    """音の大きさ (RMS) を1曲目にそろえ、飛び出た山だけを軽く抑える (リミッター)"""
    x = x / (np.sqrt(np.mean(x ** 2)) + 1e-12) * 10 ** (TARGET_RMS_DB / 20.0)
    env = ndimage.maximum_filter1d(np.abs(x).max(axis=1), size=int(0.006 * SR))
    gain = np.minimum(1.0, PEAK / np.maximum(env, 1e-9))
    gain = ndimage.minimum_filter1d(gain, size=int(0.02 * SR))
    gain = ndimage.uniform_filter1d(gain, size=int(0.02 * SR))
    return x * gain[:, None]


# ---------------------------------------------------------------------------
# アドリブ: 拍の頭は和音の音、あいだは音階の音を、なるべく近い音で順に動く
# ---------------------------------------------------------------------------

def improvise(rng, bars, chord_at, scale_at, lo, hi, start_beat, density=0.6, blues=False):
    """bars 小節のアドリブ。chord_at(b) / scale_at(b) = 拍 b の和音の音名 (0-11) の集合。返り値: [(音, 拍, 長さ)]"""
    notes = []
    cur = (lo + hi) // 2
    direction = 1
    b = 0.0
    total = bars * 4.0
    while b < total - 1.0:
        # フレーズ: 2〜7拍弾いて、少し休む
        b += float(rng.choice([0.0, 0.5, 1.0, 0.5]))
        plen = float(rng.choice([3.0, 4.0, 5.0, 6.0, 7.0]))
        end = min(total - 0.5, b + plen)
        while b < end:
            on_beat = abs(b - round(b)) < 1e-6
            r = rng.random()
            if r < density:
                d = 0.5
            elif r < density + 0.25:
                d = 1.0
            else:
                d = 1.5
            d = min(d, end - b) if end - b >= 0.5 else 0.5
            pcs = chord_at(start_beat + b) if on_beat else scale_at(start_beat + b)
            cands = [p for p in range(lo, hi + 1) if p % 12 in pcs]
            if not cands:
                b += d
                continue
            if cur >= hi - 2:
                direction = -1
            elif cur <= lo + 2:
                direction = 1
            elif rng.random() < 0.2:
                direction = -direction
            ahead = [p for p in cands if (p - cur) * direction > 0 and abs(p - cur) <= 5]
            if ahead and rng.random() < 0.85:
                ahead.sort(key=lambda p: abs(p - cur))
                pick = ahead[0] if rng.random() < 0.65 or len(ahead) == 1 else ahead[1]
            else:
                near = sorted(cands, key=lambda p: abs(p - cur))[:3]
                pick = near[int(rng.integers(0, len(near)))]
            if blues and rng.random() < 0.12 and d == 0.5:
                # ブルーノート: 半音下から滑り込む
                notes.append((pick - 1, b, 0.25))
                notes.append((pick, b + 0.25, d - 0.25))
            else:
                notes.append((pick, b, d))
            cur = pick
            b += d
        # フレーズの終わりは和音の音を長めに
        if notes:
            p, nb, nd = notes[-1]
            pcs = chord_at(start_beat + nb)
            if p % 12 not in pcs:
                cands = [q for q in range(lo, hi + 1) if q % 12 in pcs]
                if cands:
                    p = min(cands, key=lambda q: abs(q - p))
            notes[-1] = (p, nb, nd + float(rng.choice([0.5, 1.0, 1.5])))
            b += notes[-1][2] - nd
        b += float(rng.choice([1.0, 1.5, 2.0, 2.5]))
    return [(p, s + start_beat, d) for p, s, d in notes if s < total]


def pcs_of(notes):
    return {n % 12 for n in notes}


def walking_bass(rng, roots, chords, scale_pcs, start_beat, lo=33, hi=52):
    """ウォーキングベース: 1拍目は根音、2・3拍目は和音・音階の音、4拍目は次の根音へ半音か全音で近づく"""
    notes = []
    prev = None
    for i, (root, ch) in enumerate(zip(roots, chords)):
        nxt = roots[(i + 1) % len(roots)]
        r = root
        while r < lo:
            r += 12
        while r > hi:
            r -= 12
        if prev is not None and abs(r - prev) > 7:
            r = r - 12 if r - prev > 0 and r - 12 >= lo else (r + 12 if r + 12 <= hi else r)
        line = [r]
        tones = sorted({p for p in range(lo, hi + 1) if p % 12 in pcs_of(ch) | {root % 12}})
        sc = sorted({p for p in range(lo, hi + 1) if p % 12 in scale_pcs})
        cur = r
        nr = nxt
        while nr < lo:
            nr += 12
        while nr > hi:
            nr -= 12
        if abs(nr - r) > 7:
            nr = nr - 12 if nr - 12 >= lo and nr > r else (nr + 12 if nr + 12 <= hi else nr)
        up = nr >= r
        for k in (1, 2):
            pool = tones if k == 1 else sc
            cands = [p for p in pool if p != cur and (p > cur) == up and abs(p - cur) <= 5] or [p for p in pool if p != cur and abs(p - cur) <= 5]
            cur = cands[int(rng.integers(0, len(cands)))] if cands else cur
            line.append(cur)
        app = nr + (-1 if up else 1) if rng.random() < 0.6 else nr + (-2 if up else 2)
        line.append(int(np.clip(app, lo, hi)))
        for k, p in enumerate(line):
            notes.append((p, start_beat + i * 4 + k, 1.0))
        prev = line[-1]
    return notes


def put_notes(song, part, instr, notes, vel, pan, **kw):
    for p, b, d in notes:
        v = vel * song.rng.uniform(0.85, 1.1)
        song.put(part, instr(midi(p), song.dur(b, d), v, **kw), b, pan)


# ---------------------------------------------------------------------------
# 2曲目: ボサノバ (イ短調・ナイロン弦ギター・ビブラフォン・シェイカー)
# ---------------------------------------------------------------------------

BOSSA = {
    # 名前: (ベースの根音, ギターの和音)
    "Am9": (45, [55, 60, 64, 71]), "Dm9": (38, [53, 57, 60, 64]), "G13": (43, [53, 59, 64, 69]),
    "Cmaj9": (48, [52, 55, 59, 62]), "Fmaj7": (41, [57, 60, 64, 67]), "Bm7b5": (47, [57, 62, 65, 71]),
    "E7b9": (40, [56, 62, 65, 71]), "Em7": (40, [55, 59, 62, 66]), "A7b9": (45, [55, 61, 64, 70]),
    "Cmaj7": (48, [52, 55, 59, 64]), "E7#9": (40, [56, 62, 67, 71]),
}
BOSSA_SCALE = {
    "E7b9": {4, 5, 8, 9, 11, 0, 2}, "A7b9": {9, 10, 1, 2, 4, 5, 7}, "E7#9": {4, 5, 7, 8, 11, 0, 2},
}
A_MINOR = {9, 11, 0, 2, 4, 5, 7}
BOSSA_A = ["Am9", "Am9", "Dm9", "G13", "Cmaj9", "Fmaj7", "Bm7b5", "E7b9"]
BOSSA_B = ["Fmaj7", "Fmaj7", "Em7", "A7b9", "Dm9", "G13", "Cmaj7", "E7#9"]
BOSSA_MEL_A = [
    [(76, 0, 1.5), (74, 1.5, 0.5), (72, 2, 2)],
    [(71, 0, 0.5), (72, 0.5, 1), (76, 1.5, 2.5)],
    [(77, 0, 1.5), (76, 1.5, 0.5), (74, 2, 1), (72, 3, 1)],
    [(71, 0, 1.5), (69, 1.5, 0.5), (71, 2, 2)],
    [(79, 0, 1.5), (76, 1.5, 0.5), (74, 2, 0.5), (76, 2.5, 1.5)],
    [(72, 0, 2), (69, 2, 2)],
    [(74, 0, 1.5), (72, 1.5, 0.5), (69, 2, 1), (65, 3, 1)],
    [(68, 0, 2), (71, 2, 1), (74, 3, 1)],
]
BOSSA_MEL_B = [
    [(69, 0, 1), (72, 1, 1), (76, 2, 2)],
    [(74, 0, 1.5), (72, 1.5, 2.5)],
    [(71, 0, 1), (74, 1, 1), (78, 2, 2)],
    [(76, 0, 1.5), (73, 1.5, 0.5), (70, 2, 2)],
    [(77, 0, 1), (76, 1, 0.5), (74, 1.5, 0.5), (72, 2, 2)],
    [(71, 0, 1), (74, 1, 1), (77, 2, 2)],
    [(76, 0, 3), (74, 3, 1)],
    [(68, 0, 1.5), (71, 1.5, 0.5), (74, 2, 2)],
]


def make_bossa():
    form = [("intro", ["Am9", "Dm9", "Am9", "E7b9"])]
    form += [("A", BOSSA_A), ("A", BOSSA_A), ("B", BOSSA_B), ("A", BOSSA_A), ("SA", BOSSA_A), ("SB", BOSSA_B), ("A2", BOSSA_A)]
    form += [("outro", ["Am9", "Dm9", "Am9", "Am9"])]
    bars = sum(len(c) for _, c in form)
    s = Song(124.0, bars, 0.5, seed=31)
    chords = [c for _, cs in form for c in cs]

    def chord_at(b):
        return pcs_of(BOSSA[chords[min(int(b // 4), bars - 1)]][1]) | {BOSSA[chords[min(int(b // 4), bars - 1)]][0] % 12}

    def scale_at(b):
        return BOSSA_SCALE.get(chords[min(int(b // 4), bars - 1)], A_MINOR)

    bar = 0
    for sec, cs in form:
        for i, name in enumerate(cs):
            b0 = bar * 4
            root, ch = BOSSA[name]
            last = sec == "outro" and i >= 2
            # ギター: 2小節で1まわりのリズム (8分音符の位置)
            if last:
                if i == 2:
                    for k, n in enumerate(ch + [ch[0] + 12]):
                        s.put("guitar", guitar(midi(n), 6.0, 0.30), b0 + k * 0.08, 0.35 + 0.08 * k, 0)
            else:
                hits = (0, 3, 6) if bar % 2 == 0 else (2, 4, 7)
                for h in hits:
                    for k, n in enumerate(ch):
                        s.put("guitar", guitar(midi(n), s.dur(b0 + h * 0.5, 0.8), 0.24 * s.rng.uniform(0.85, 1.05)), b0 + h * 0.5 + k * 0.012, 0.32 + 0.07 * k, 0.004)
            # ベース: 1拍目 根音 → 2拍目の裏 5度 → 3拍目 5度 → 4拍目の裏 根音
            if sec != "intro" or i >= 2:
                if last:
                    if i == 2:
                        s.put("bass", bass(midi(root), 5.0, 0.55), b0, 0.5, 0)
                else:
                    for off, iv, d in ((0, 0, 1.5), (1.5, 7, 0.5), (2, 7, 1.5), (3.5, 0, 0.5)):
                        s.put("bass", bass(midi(root + iv), s.dur(b0 + off, d) * 0.95, 0.5), b0 + off, 0.5)
            # 打楽器: シェイカー (16分)・リムのクラーベ・小さなキック
            if not last:
                for k in range(16):
                    s.put("perc", shaker(s.rng, (0.5 if k % 4 == 0 else 0.3 if k % 2 == 0 else 0.22)), b0 + k * 0.25, 0.7, 0.003)
                if sec != "intro":
                    clave = (0, 3, 6) if bar % 2 == 0 else (2, 5)
                    for h in clave:
                        s.put("perc", rim(s.rng, 0.35), b0 + h * 0.5, 0.42)
                    s.put("kick", kick(s.rng, 0.5), b0, 0.5)
                    s.put("kick", kick(s.rng, 0.35), b0 + 2, 0.5)
            # メロディ
            if sec in ("A", "A2", "B"):
                mel = (BOSSA_MEL_B if sec == "B" else BOSSA_MEL_A)[i]
                if sec == "A2" and i == 6:
                    mel = [(74, 0, 1.5), (72, 1.5, 0.5), (71, 2, 2)]
                if sec == "A2" and i == 7:
                    mel = [(68, 0, 2), (71, 2, 2)]
                put_notes(s, "lead", vibes, [(p, b0 + st, d) for p, st, d in mel], 0.5, 0.6)
            if sec == "outro" and i == 2:
                s.put("lead", vibes(midi(81), 5.5, 0.45), b0 + 0.5, 0.6, 0)
            bar += 1
    # ソロ (ビブラフォンのアドリブ。A と B の16小節)
    solo_start = (4 + 8 * 4) * 4
    put_notes(s, "lead", vibes, improvise(s.rng, 16, chord_at, scale_at, 64, 84, solo_start, density=0.55), 0.42, 0.6)
    return s.mix({"lead": -14.0, "guitar": -19.0, "bass": -16.0, "perc": -30.0, "kick": -24.0}, reverb=0.5)


# ---------------------------------------------------------------------------
# 3曲目: 夜のバラード (変ホ長調・ゆっくり・ピアノ・ブラシ・ウッドベース)
# ---------------------------------------------------------------------------

BALLAD = {
    "Ebmaj7": (39, [55, 58, 62, 65]), "Cm7": (36, [58, 62, 63, 67]), "Fm7": (41, [56, 60, 63, 67]),
    "Bb7": (34, [56, 60, 62, 67]), "Gm7": (43, [53, 58, 62, 67]), "C7": (36, [52, 57, 58, 62]),
    "C7b9": (36, [52, 55, 58, 61]), "Ab7": (44, [54, 60, 63, 65]), "Abmaj7": (44, [55, 60, 63, 70]),
    "Db9": (37, [53, 59, 63, 68]), "Bb7sus": (34, [56, 60, 63, 65]), "Ebmaj9": (39, [55, 58, 62, 65]),
}
EB_MAJOR = {3, 5, 7, 8, 10, 0, 2}
BALLAD_SCALE = {"C7": {0, 2, 4, 5, 7, 9, 10}, "C7b9": {0, 1, 3, 4, 7, 8, 10}, "Db9": {1, 3, 5, 6, 8, 10, 11}, "Ab7": {8, 10, 0, 2, 3, 5, 6}}
# 1小節に2つの和音のときは (拍, 名前)
BALLAD_A = [[(0, "Ebmaj7")], [(0, "Cm7")], [(0, "Fm7")], [(0, "Bb7")], [(0, "Gm7"), (2, "C7")], [(0, "Fm7"), (2, "Bb7")], [(0, "Ebmaj7"), (2, "Ab7")], [(0, "Gm7"), (2, "C7b9")]]
BALLAD_B = [[(0, "Abmaj7")], [(0, "Db9")], [(0, "Gm7")], [(0, "C7b9")], [(0, "Fm7")], [(0, "Bb7sus"), (2, "Bb7")], [(0, "Ebmaj7")], [(0, "Fm7"), (2, "Bb7")]]
BALLAD_MEL_A = [
    [(67, 0, 1), (70, 1, 1), (74, 2, 2)],
    [(72, 0, 1.5), (70, 1.5, 0.5), (67, 2, 2)],
    [(68, 0, 1), (72, 1, 1), (75, 2, 1.5), (74, 3.5, 0.5)],
    [(70, 0, 3), (68, 3, 1)],
    [(70, 0, 1.5), (67, 1.5, 0.5), (64, 2, 1), (67, 3, 1)],
    [(68, 0, 1.5), (65, 1.5, 0.5), (62, 2, 1), (65, 3, 1)],
    [(67, 0, 2), (66, 2, 2)],
    [(65, 0, 1), (67, 1, 1), (70, 2, 1), (73, 3, 1)],
]
BALLAD_MEL_B = [
    [(72, 0, 1), (75, 1, 1), (79, 2, 2)],
    [(77, 0, 1.5), (75, 1.5, 0.5), (71, 2, 2)],
    [(70, 0, 1), (74, 1, 1), (77, 2, 2)],
    [(76, 0, 1.5), (73, 1.5, 0.5), (70, 2, 2)],
    [(72, 0, 1), (68, 1, 1), (65, 2, 2)],
    [(63, 0, 1), (65, 1, 1), (68, 2, 1), (74, 3, 1)],
    [(75, 0, 3), (74, 3, 1)],
    [(72, 0, 2), (70, 2, 2)],
]


def make_ballad():
    form = [("intro", [[(0, "Abmaj7")], [(0, "Bb7sus")]])]
    form += [("A", BALLAD_A), ("A", BALLAD_A), ("B", BALLAD_B), ("A", BALLAD_A), ("SA", BALLAD_A), ("A2", BALLAD_A)]
    form += [("end", [[(0, "Ebmaj9")], [(0, "Ebmaj9")]])]
    bars = sum(len(c) for _, c in form)
    s = Song(66.0, bars, 0.62, seed=47, tail=8.0)
    flat = [cs for _, sec in form for cs in sec]

    def name_at(b):
        bar = flat[min(int(b // 4), bars - 1)]
        within = b - (b // 4) * 4
        cur = bar[0][1]
        for st, nm in bar:
            if within >= st:
                cur = nm
        return cur

    def chord_at(b):
        r, ch = BALLAD[name_at(b)]
        return pcs_of(ch) | {r % 12}

    def scale_at(b):
        return BALLAD_SCALE.get(name_at(b), EB_MAJOR)

    bar = 0
    for sec, cs in form:
        for i, chs in enumerate(cs):
            b0 = bar * 4
            # ピアノの左手: 和音の頭に (2つあるときはそれぞれ)。少し遅れて重ねる
            for st, nm in chs:
                root, ch = BALLAD[nm]
                d = 4.0 - st if len(chs) == 1 or st > 0 else 2.0
                if sec == "end":
                    if i == 0:
                        for k, n in enumerate(ch + [70, 74]):
                            s.put("piano", piano(midi(n), 7.0, 0.30, 0.3), b0 + k * 0.1, 0.35 + 0.05 * k, 0)
                        s.put("bass", bass(midi(root), 6.0, 0.5), b0, 0.5, 0)
                    continue
                for k, n in enumerate(ch):
                    s.put("piano", piano(midi(n), s.dur(b0 + st, d * 0.9), 0.26, 0.3), b0 + st + k * 0.02, 0.38 + 0.04 * k, 0.005)
                if sec in ("A", "B", "SA", "A2") and len(chs) == 1 and s.rng.random() < 0.5:
                    # 3拍目の裏で、もう一度軽く
                    for k, n in enumerate(ch[1:]):
                        s.put("piano", piano(midi(n), s.dur(b0 + 2.5, 1.2), 0.16, 0.2), b0 + 2.5 + k * 0.02, 0.4 + 0.04 * k)
            if sec == "end":
                if i == 0:
                    s.put("lead", vibes(midi(79), 6.0, 0.35), b0 + 0.6, 0.62, 0)
                bar += 1
                continue
            # ベース: 2分音符 (根音・5度)。最後の A は4分で歩く
            if sec not in ("intro",):
                if sec in ("SA", "A2"):
                    pass
                else:
                    for st, nm in chs:
                        root, _ = BALLAD[nm]
                        if len(chs) == 1:
                            s.put("bass", bass(midi(root), s.dur(b0, 1.9), 0.5), b0, 0.5)
                            s.put("bass", bass(midi(root + 7), s.dur(b0 + 2, 1.9), 0.42), b0 + 2, 0.5)
                        else:
                            s.put("bass", bass(midi(root), s.dur(b0 + st, 1.9), 0.5), b0 + st, 0.5)
            # ブラシ: 1拍ごとにこする、2・4拍目に軽くたたく
            if sec != "intro":
                for k in range(4):
                    s.put("drums", brush(s.rng, 0.25, s.dur(b0 + k, 0.9)), b0 + k, 0.62, 0.004)
                    if k % 2 == 1:
                        s.put("drums", brush_tap(s.rng, 0.35), b0 + k, 0.45)
                s.put("drums", ride(s.rng, 0.10), b0, 0.7)
            # メロディ: ビブラフォン (ソロはピアノの右手)
            if sec in ("A", "B", "A2"):
                mel = (BALLAD_MEL_B if sec == "B" else BALLAD_MEL_A)[i]
                if sec == "A2" and i == 7:
                    mel = [(70, 0, 2), (67, 2, 2)]
                put_notes(s, "lead", vibes, [(p + 12, b0 + st, d) for p, st, d in mel], 0.5, 0.62)
            bar += 1
    # 最後の2つの A のベースは、4分で歩く
    roots, chords_ = [], []
    for chs in BALLAD_A + BALLAD_A:
        root, ch = BALLAD[chs[0][1]]
        roots.append(root)
        chords_.append(ch)
    walk_start = (2 + 8 * 4) * 4
    put_notes(s, "bass", bass, walking_bass(s.rng, roots, chords_, EB_MAJOR, walk_start, lo=34, hi=50), 0.45, 0.5)
    # ピアノのソロ (8小節)
    put_notes(s, "lead", piano, improvise(s.rng, 8, chord_at, scale_at, 67, 86, walk_start, density=0.5), 0.45, 0.58, hard=0.6)
    return s.mix({"lead": -14.0, "piano": -20.0, "bass": -17.0, "drums": -28.0}, reverb=0.75)


# ---------------------------------------------------------------------------
# 4曲目: オルガンのブルース (ヘ長調の12小節・ミディアムのスウィング・ギターのテーマ)
# ---------------------------------------------------------------------------

BLUES = {
    "F7": (41, [57, 62, 63, 67]), "Bb7": (46, [56, 60, 62, 67]), "D7": (38, [54, 59, 60, 64]),
    "Gm7": (43, [53, 58, 62, 65]), "C7": (36, [52, 57, 58, 62]),
}
BLUES_FORM = ["F7", "Bb7", "F7", "F7", "Bb7", "Bb7", "F7", "D7", "Gm7", "C7", "F7", "C7"]
F_BLUES = {5, 8, 10, 11, 0, 3}          # F のブルース音階
F_MIXO = {5, 7, 9, 10, 0, 2, 3}
BLUES_SCALE = {"Bb7": {10, 0, 2, 3, 5, 7, 8}, "D7": {2, 4, 6, 7, 9, 11, 0}, "Gm7": {7, 9, 10, 0, 2, 3, 5}, "C7": {0, 2, 4, 5, 7, 9, 10}}
# テーマ: 2小節のリフ → 2小節休み → 同じリフ → 休み → 答えの4小節
RIFF = [(72, 0, 0.5), (75, 0.5, 0.5), (72, 1, 0.5), (70, 1.5, 0.5), (68, 2, 0.5), (69, 2.5, 1), (65, 3.5, 0.5),
        (72, 4.5, 0.5), (70, 5, 0.5), (65, 5.5, 1.5)]
ANSWER = [(74, 0, 0.5), (72, 0.5, 0.5), (70, 1, 0.5), (69, 1.5, 0.5), (67, 2, 1), (70, 3, 1),
          (69, 4, 0.5), (67, 4.5, 0.5), (64, 5, 1), (67, 6, 2),
          (65, 8, 2), (72, 11, 0.5), (75, 11.5, 0.5)]


def make_blues():
    # 前奏4小節 + 12小節 x 6 (テーマ2回・ギターのソロ2回・オルガンのソロ1回・テーマ) + 後奏2小節
    choruses = ["head", "head", "gtr", "gtr", "org", "head"]
    bars = 4 + 12 * len(choruses) + 2
    s = Song(116.0, bars, 0.64, seed=59)
    chords = ["F7", "F7", "C7", "C7"] + BLUES_FORM * len(choruses) + ["F7", "F7"]

    def chord_at(b):
        r, ch = BLUES[chords[min(int(b // 4), bars - 1)]]
        return pcs_of(ch) | {r % 12}

    def scale_gtr(b):
        nm = chords[min(int(b // 4), bars - 1)]
        return F_BLUES | (BLUES_SCALE.get(nm, F_MIXO) if s.rng.random() < 0.4 else set())

    for bar, nm in enumerate(chords):
        b0 = bar * 4
        root, ch = BLUES[nm]
        final = bar >= bars - 2
        # オルガンの伴奏: チャールストンのリズム (1拍目・2拍目の裏)。ときどき長く伸ばす
        if final:
            if bar == bars - 2:
                for k, n in enumerate(ch + [ch[0] + 12]):
                    s.put("organ", organ(midi(n), 6.0, 0.3, draw=(8, 0, 8, 6, 0, 0, 0, 0, 0), perc=False), b0 + k * 0.03, 0.45, 0)
                s.put("bass", bass(midi(root), 5.0, 0.55), b0, 0.5, 0)
                s.put("drums", ride(s.rng, 0.35), b0, 0.7, 0)
                s.put("kick", kick(s.rng, 0.55), b0, 0.5, 0)
            continue
        pattern = [(0, 0.6), (1.5, 1.2)] if s.rng.random() < 0.7 else [(0, 3.5)]
        if bar < 4 and bar % 2 == 1:
            pattern = [(0.5, 0.4), (1.5, 0.4), (2.5, 1.2)]
        for st, d in pattern:
            for n in ch:
                s.put("organ", organ(midi(n), s.dur(b0 + st, d), 0.28, draw=(8, 0, 8, 6, 0, 0, 0, 0, 0), perc=False), b0 + st, 0.45, 0.004)
        # ドラム: ライドのスウィング・2と4のハイハット・弱いキック・ときどきスネアの合いの手
        for k, v in ((0, 0.32), (1, 0.38), (1.5, 0.22), (2, 0.32), (3, 0.38), (3.5, 0.22)):
            s.put("drums", ride(s.rng, v), b0 + k, 0.7, 0.003)
        s.put("drums", hat(s.rng, 0.3), b0 + 1, 0.6)
        s.put("drums", hat(s.rng, 0.3), b0 + 3, 0.6)
        for k in range(4):
            s.put("kick", kick(s.rng, 0.22), b0 + k, 0.5)
        if s.rng.random() < 0.45:
            s.put("drums", snare(s.rng, 0.12), b0 + float(s.rng.choice([1.5, 2.5, 3.5])), 0.45)
        if bar % 12 == 3 and bar > 4:
            s.put("drums", snare(s.rng, 0.3), b0 + 3.5, 0.45)
    # ベース: 前奏の後半からウォーキング
    roots = [BLUES[c][0] for c in chords[2:-2]]
    chs = [BLUES[c][1] for c in chords[2:-2]]
    put_notes(s, "bass", bass, walking_bass(s.rng, roots, chs, F_MIXO, 8), 0.5, 0.5)
    # テーマ (ジャズギター) とソロ
    for ci, kind in enumerate(choruses):
        cb = (4 + ci * 12) * 4
        if kind == "head":
            mel = [(p, cb + st, d) for p, st, d in RIFF] + [(p, cb + 16 + st, d) for p, st, d in RIFF] + [(p, cb + 32 + st, d) for p, st, d in ANSWER]
            if ci == len(choruses) - 1:
                mel = mel[:-3] + [(65, cb + 40, 6.0)]   # 最後は F を長く (つなぎの2音は弾かない)
            put_notes(s, "lead", guitar, mel, 0.55, 0.6, nylon=False, tone=0.35)
        elif kind == "gtr" and (ci == 0 or choruses[ci - 1] != "gtr"):
            put_notes(s, "lead", guitar, improvise(s.rng, 24, chord_at, scale_gtr, 60, 79, cb, density=0.62, blues=True), 0.5, 0.6, nylon=False, tone=0.35)
        elif kind == "org":
            put_notes(s, "lead", organ, improvise(s.rng, 12, chord_at, scale_gtr, 65, 84, cb, density=0.68, blues=True), 0.34, 0.55, draw=(8, 8, 8, 0, 0, 0, 0, 0, 8), perc=True)
    return s.mix({"lead": -14.0, "organ": -20.0, "bass": -16.0, "drums": -27.0, "kick": -28.0}, reverb=0.4)


TRACKS = {"2": ("S_Music2.wav", make_bossa), "3": ("S_Music3.wav", make_ballad), "4": ("S_Music4.wav", make_blues)}

if __name__ == "__main__":
    which = sys.argv[1:] or list(TRACKS)
    for k in which:
        name, fn = TRACKS[k]
        data = fn()
        save(name, data, float(np.max(np.abs(data))))
