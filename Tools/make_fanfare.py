"""
ジョーカー発見のファンファーレ (S_Joker.wav) を作る。RPG の勝利ファンファーレ風:
  トリプレットの連打 → 力強い3音 → 駆け上がって、長く伸ばす主和音 + ティンパニ + シンバル。
  python Tools/make_fanfare.py   → RawAssets/Sounds/S_Joker.wav
(エディタで取り込み直す: Tools/reimport_sounds.py)
"""
import numpy as np
from scipy import signal

import make_sounds as M

SR = M.SR
BEAT = 0.40   # 1拍 (秒)。1分間に150拍


def horn(freq, sec, bright=1.0, vib=True):
    """ホルン・トランペット風の持続音 (ノコギリ波を重ねて、ゆるいビブラート)"""
    t = M.t_of(sec)
    vibrato = 1.0 + (0.004 * np.sin(2 * np.pi * 5.5 * t) * np.clip((t - 0.15) / 0.3, 0, 1) if vib else 0.0)
    ph = 2 * np.pi * np.cumsum(freq * vibrato) / SR
    x = signal.sawtooth(ph) + 0.55 * signal.sawtooth(ph * 1.004 + 0.8) + 0.25 * signal.sawtooth(ph * 2.0)
    # 立ち上がりに少しだけ明るさ (ブラスの「パッ」)
    a = np.clip(t / 0.025, 0, 1)
    r = np.clip((sec - t) / 0.12, 0, 1)
    env = a * r * (0.85 + 0.15 * np.exp(-t / 0.2))
    swell = M.lowpass(x * env, 2600 * bright)
    return swell


def timpani(freq=110.0, sec=0.55, amp=1.0):
    t = M.t_of(sec)
    f = freq * (1.0 + 0.5 * np.exp(-t / 0.04))   # 叩いた瞬間に音程が下がる
    ph = 2 * np.pi * np.cumsum(f) / SR
    body = np.sin(ph) * np.exp(-t / 0.22)
    hit = M.lowpass(M.noise(sec), 700) * np.exp(-t / 0.03) * 0.6
    return (body + hit) * amp


def cymbal(sec=2.2, amp=0.5):
    n = M.highpass(M.noise(sec), 5500)
    t = M.t_of(sec)
    return n * np.exp(-t / 0.7) * amp * np.clip(t / 0.004, 0, 1)


def reverb(x, sec=1.4, mix=0.28):
    n = int(SR * sec)
    ir = M.rng.standard_normal(n) * np.exp(-np.arange(n) / (SR * 0.35))
    ir = M.lowpass(ir, 6000)
    wet = signal.fftconvolve(x, ir)[: len(x)]
    wet = wet / (np.max(np.abs(wet)) + 1e-9) * np.max(np.abs(x))
    return x * (1 - mix) + wet * mix


def main():
    total = 6.0
    buf = np.zeros(int(SR * total))
    n = M.note

    def put(freq, at_beats, dur_beats, amp=1.0, bright=1.0, octave_down=True, third=None):
        at = at_beats * BEAT
        sec = dur_beats * BEAT
        voice = horn(freq, sec + 0.1, bright) * amp
        M.place(buf, voice, at)
        if octave_down:
            M.place(buf, horn(freq / 2, sec + 0.1, 0.7) * amp * 0.45, at)   # 低い声部
        if third:
            M.place(buf, horn(third, sec + 0.1, 0.9) * amp * 0.5, at)       # 和音

    # --- 第1フレーズ: トリプレットの連打 → 3音 ---
    trip = BEAT / 3.0
    for k in range(3):
        put(n("G4"), k / 3.0, 0.3, 0.9, third=n("C5"))
        M.place(buf, timpani(98.0, 0.4, 0.55), k * trip)
    put(n("G4"), 1.0, 0.8, 1.0, third=n("C5"))
    M.place(buf, timpani(98.0, 0.5, 0.7), 1.0 * BEAT)
    put(n("E4"), 2.0, 0.3, 0.9, third=n("G4"))
    put(n("F4"), 2.34, 0.3, 0.9, third=n("A4"))
    put(n("G4"), 2.7, 0.9, 1.0, third=n("B4"))
    M.place(buf, timpani(98.0, 0.5, 0.7), 2.7 * BEAT)

    # --- 第2フレーズ: 駆け上がる ---
    put(n("A4"), 4.0, 0.3, 0.95, third=n("C5"))
    put(n("B4"), 4.34, 0.3, 0.95, third=n("D5"))
    put(n("C5"), 4.7, 0.3, 1.0, third=n("E5"))
    put(n("D5"), 5.04, 0.3, 1.0, third=n("F5"))
    # --- フィナーレ: 主和音を長く (C メジャー) ---
    t0 = 5.5
    for f, a in (("C5", 1.0), ("E5", 0.9), ("G5", 0.95), ("C6", 0.8)):
        put(n(f), t0, 5.0, a, bright=1.15, octave_down=(f == "C5"))
    put(n("C4"), t0, 5.0, 0.6, bright=0.7, octave_down=True)
    M.place(buf, timpani(82.0, 0.8, 0.9), t0 * BEAT)
    for k in range(10):   # ティンパニのロール
        M.place(buf, timpani(82.0, 0.25, 0.28 + 0.03 * k), (t0 - 1.0) * BEAT + k * 0.045)
    M.place(buf, cymbal(2.6, 0.55), t0 * BEAT)
    # きらめき (ベル)
    for i, f in enumerate(("C6", "E6", "G6", "C7", "E7")):
        M.place(buf, M.bell(n(f), 1.8, decay=0.8) * 0.22, t0 * BEAT + 0.05 * i)

    buf = reverb(buf)
    M.save("S_Joker", buf, -3)


if __name__ == "__main__":
    main()
