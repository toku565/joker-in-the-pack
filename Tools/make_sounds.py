"""
効果音を合成して WAV を作る (仮の音。あとで本番の素材に差し替えられるよう、名前は役割で付ける)。
  python Tools/make_sounds.py              (録音に差し替えた S_Pickup/Flip/Dig/Deposit はそのまま)
  python Tools/make_sounds.py --synth-all  (全部を合成音で作り直す)
  足音は Tools/make_footsteps.py
出力: RawAssets/Sounds/S_*.wav (44.1kHz モノラル 16bit)
エディタ起動時に Content/Python/jip_setup.py が /Game/JokerInThePack/Sounds に取り込む。
"""
import os
import wave

import numpy as np
from scipy import signal

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT_DIR = os.path.join(ROOT, "RawAssets", "Sounds")
SR = 44100
rng = np.random.default_rng(20261007)


def t_of(sec):
    return np.arange(int(SR * sec)) / SR


def band(x, lo, hi, order=2):
    sos = signal.butter(order, [lo, hi], btype="bandpass", fs=SR, output="sos")
    return signal.sosfilt(sos, x)


def lowpass(x, f, order=2):
    sos = signal.butter(order, f, btype="lowpass", fs=SR, output="sos")
    return signal.sosfilt(sos, x)


def highpass(x, f, order=2):
    sos = signal.butter(order, f, btype="highpass", fs=SR, output="sos")
    return signal.sosfilt(sos, x)


def env_ad(n, attack, decay):
    t = np.arange(n) / SR
    a = np.clip(t / max(attack, 1e-4), 0, 1)
    d = np.exp(-np.maximum(t - attack, 0) / decay)
    return a * d


def place(buf, x, at):
    i = int(at * SR)
    j = min(len(buf), i + len(x))
    if i < len(buf):
        buf[i:j] += x[: j - i]


def noise(sec):
    return rng.standard_normal(int(SR * sec))


def bell(freq, sec, partials=((1.0, 1.0, 1.0), (2.0, 0.5, 0.6), (2.76, 0.35, 0.45), (5.4, 0.18, 0.25)), decay=0.5):
    t = t_of(sec)
    out = np.zeros_like(t)
    for ratio, amp, dk in partials:
        out += amp * np.sin(2 * np.pi * freq * ratio * t) * np.exp(-t / (decay * dk))
    out *= np.clip(t / 0.002, 0, 1)
    return out


def chip(pitch=1.0, sec=0.16):
    # カジノチップがぶつかる音 (不協和な高い倍音 + 短いノイズ)
    t = t_of(sec)
    out = np.zeros_like(t)
    for f, a, d in ((2860, 1.0, 0.035), (4310, 0.7, 0.025), (6020, 0.45, 0.018), (7900, 0.25, 0.012)):
        out += a * np.sin(2 * np.pi * f * pitch * t + rng.uniform(0, 6.28)) * np.exp(-t / d)
    click = highpass(noise(sec), 3000) * np.exp(-t / 0.004) * 0.6
    return out + click


def card_snap(sec=0.12, lo=1800, hi=8000, decay=0.03, pitch_click=1700):
    t = t_of(sec)
    n = band(noise(sec), lo, hi) * env_ad(len(t), 0.002, decay)
    c = np.sin(2 * np.pi * pitch_click * t) * np.exp(-t / 0.012) * 0.35
    thump = np.sin(2 * np.pi * 180 * t) * np.exp(-t / 0.02) * 0.25
    return n + c + thump


def note(name):
    names = {"C": -9, "D": -7, "E": -5, "F": -4, "G": -2, "A": 0, "B": 2}
    base = names[name[0]]
    octave = int(name[-1])
    semis = base + (octave - 4) * 12 + (1 if "#" in name else 0)
    return 440.0 * 2 ** (semis / 12)


def brass(freq, sec, bright=1.0):
    t = t_of(sec)
    saw = signal.sawtooth(2 * np.pi * freq * t) + 0.5 * signal.sawtooth(2 * np.pi * freq * 1.003 * t)
    env = np.clip(t / 0.03, 0, 1) * np.exp(-np.maximum(t - 0.05, 0) / (sec * 0.6))
    # 立ち上がりで明るく、だんだん暗く
    out = lowpass(saw * env, 1800 * bright)
    return out


def normalize(x, peak_db=-3.0):
    p = np.max(np.abs(x)) + 1e-9
    x = x / p * (10 ** (peak_db / 20))
    # 最後を短くフェードアウト
    fade = min(len(x), int(0.01 * SR))
    x[-fade:] *= np.linspace(1, 0, fade)
    return x


# 本物の録音に差し替えた音 (Source/CardSFX から)。--synth-all を付けたときだけ合成音で上書きする
RECORDED = {"S_Pickup", "S_Flip", "S_Dig", "S_Deposit"}


def save(name, x, peak_db=-3.0):
    import sys
    if name in RECORDED and "--synth-all" not in sys.argv and os.path.exists(os.path.join(OUT_DIR, name + ".wav")):
        print("skip (recorded)", name)
        return
    x = normalize(np.asarray(x, dtype=np.float64), peak_db)
    os.makedirs(OUT_DIR, exist_ok=True)
    path = os.path.join(OUT_DIR, name + ".wav")
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes((np.clip(x, -1, 1) * 32767).astype("<i2").tobytes())
    print("wrote", path, "%.2fs" % (len(x) / SR))


def main():
    # 拾う: カードをつまみ上げる「パチッ」
    save("S_Pickup", card_snap(0.12), -5)

    # めくる: 2回の「ペラッ」
    buf = np.zeros(int(SR * 0.18))
    place(buf, card_snap(0.08, 1500, 6000, 0.018, 1400), 0.0)
    place(buf, card_snap(0.08, 2000, 7000, 0.015, 2100) * 0.7, 0.045)
    save("S_Flip", buf, -6)

    # 掘る: カードが擦れるガサッ
    sec = 0.28
    t = t_of(sec)
    rustle = band(noise(sec), 900, 6500) * env_ad(len(t), 0.03, 0.09)
    rustle *= 0.6 + 0.4 * np.abs(np.sin(2 * np.pi * 23 * t))
    for _ in range(9):
        place(rustle, card_snap(0.05, 2500, 8000, 0.008, rng.uniform(1300, 2400)) * rng.uniform(0.2, 0.6), rng.uniform(0.0, 0.2))
    save("S_Dig", rustle, -8)

    # 納品: カードを流し込むリフル (パラパラパラ…)
    sec = 0.95
    buf = np.zeros(int(SR * sec))
    t = t_of(sec)
    whoosh = lowpass(highpass(noise(sec), 300), 2500) * np.sin(np.pi * np.clip(t / 0.85, 0, 1)) ** 2 * 0.25
    buf += whoosh
    pos = 0.02
    while pos < 0.82:
        u = pos / 0.82
        gap = 0.012 + 0.03 * (1 - np.sin(np.pi * u))  # 真ん中で速く
        place(buf, card_snap(0.04, 2200, 8500, 0.006, rng.uniform(1500, 2600)) * rng.uniform(0.35, 0.8), pos)
        pos += gap
    place(buf, card_snap(0.1, 800, 4000, 0.04, 900) * 0.8, 0.84)  # トレイに落ちきる「トン」
    save("S_Deposit", buf, -4)

    # チップの数字が増えるときのカチッ
    save("S_Chip", chip(1.0), -8)

    # 役 (4段階)
    def arpeggio(notes, step, tail, decay=0.45, gain=1.0):
        total = step * len(notes) + tail
        buf = np.zeros(int(SR * total))
        for i, n in enumerate(notes):
            place(buf, bell(note(n), tail + 0.2, decay=decay) * gain, i * step)
        return buf

    save("S_Hand1", arpeggio(["E6", "B6"], 0.07, 0.5), -6)
    h2 = arpeggio(["C6", "E6", "G6"], 0.065, 0.7)
    place(h2, chip(1.1) * 0.5, 0.2)
    save("S_Hand2", h2, -5)
    h3 = arpeggio(["C6", "E6", "G6", "C7", "E7"], 0.055, 1.0, decay=0.6)
    for i in range(6):
        place(h3, chip(rng.uniform(0.9, 1.2)) * 0.45, 0.3 + i * 0.07)
    save("S_Hand3", h3, -4)
    sec = 2.6
    h4 = np.zeros(int(SR * sec))
    place(h4, arpeggio(["C6", "E6", "G6", "C7", "E7", "G7", "C8"], 0.045, 1.6, decay=0.8), 0.0)
    for f in ("C5", "E5", "G5", "C6"):
        place(h4, brass(note(f), 1.8, 1.4) * 0.25, 0.32)
    for i in range(22):
        place(h4, chip(rng.uniform(0.85, 1.25)) * rng.uniform(0.25, 0.55), 0.35 + i * 0.075 + rng.uniform(0, 0.03))
    save("S_Hand4", h4, -3)

    # ジョーカー発見のファンファーレ
    sec = 2.4
    j = np.zeros(int(SR * sec))
    seq = [("G4", 0.0, 0.16), ("C5", 0.16, 0.16), ("E5", 0.32, 0.16), ("G5", 0.48, 1.6)]
    for n, at, dur in seq:
        place(j, brass(note(n), dur + 0.1, 1.2) * 0.5, at)
        place(j, brass(note(n) / 2, dur + 0.1, 0.9) * 0.25, at)
    for f in ("C6", "E6", "G6"):
        place(j, bell(note(f), 1.6, decay=0.7) * 0.3, 0.5)
    shimmer = highpass(noise(1.6), 6000) * np.exp(-t_of(1.6) / 0.5) * 0.08
    place(j, shimmer, 0.5)
    save("S_Joker", j, -3)

    # スキル開放: 「チーン」+ チップのジャラッ
    sec = 0.9
    b = np.zeros(int(SR * sec))
    place(b, bell(note("A6"), 0.8, decay=0.4), 0.0)
    place(b, bell(note("E7"), 0.7, decay=0.35) * 0.6, 0.06)
    for i in range(5):
        place(b, chip(rng.uniform(0.9, 1.15)) * 0.4, 0.12 + i * 0.045)
    save("S_Buy", b, -4)

    # UI
    t = t_of(0.04)
    save("S_UIMove", np.sin(2 * np.pi * 1400 * t) * np.exp(-t / 0.008) + band(noise(0.04), 2000, 6000) * np.exp(-t / 0.004) * 0.3, -14)
    sec = 0.22
    t = t_of(sec)
    save("S_UIOpen", band(noise(sec), 400, 3000) * np.sin(np.pi * t / sec) ** 2 + bell(note("E5"), sec, decay=0.15) * 0.3, -10)
    sec = 0.3
    t = t_of(sec)
    buzz = signal.square(2 * np.pi * 110 * t) * ((t < 0.11) | ((t > 0.16) & (t < 0.27)))
    save("S_Error", lowpass(buzz, 900), -12)


if __name__ == "__main__":
    main()
