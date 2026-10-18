"""
BGM (S_Music: ゲーム中の夜のカジノのラウンジ風ジャズ / S_MusicTitle: タイトル用のゆっくりした曲) と環境音 (S_Ambient: 遠くの人の声・スロットマシン・チップの音) を合成して WAV を作る。どちらもループ再生用。
  python Tools/make_music.py
出力: RawAssets/Sounds/S_Music.wav, S_Ambient.wav (48kHz ステレオ 16bit)
"""
import os
import wave

import numpy as np
from scipy import signal

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT_DIR = os.path.join(ROOT, "RawAssets", "Sounds")
SR = 48000


def sos(x, kind, f, order=2):
    return signal.sosfilt(signal.butter(order, f, btype=kind, fs=SR, output="sos"), x)


def midi(n):
    return 440.0 * 2 ** ((n - 69) / 12.0)


def epiano(freq, dur, vel):
    """エレピ風 (FM。かすかなベル成分が早く消える)"""
    n = int(SR * dur)
    t = np.arange(n) / SR
    env = np.exp(-t * 2.6) * np.clip(t / 0.004, 0, 1)
    bell = np.exp(-t * 9.0)
    mod = np.sin(2 * np.pi * freq * 1.0 * t) * (0.9 * bell + 0.25)
    y = np.sin(2 * np.pi * freq * t + mod * 1.6) * env
    y += 0.12 * np.sin(2 * np.pi * freq * 4.0 * t) * bell * env
    rel = np.clip((dur - t) / 0.08, 0, 1)
    return y * rel * vel


def bass(freq, dur, vel):
    n = int(SR * dur)
    t = np.arange(n) / SR
    env = np.exp(-t * 3.4) * np.clip(t / 0.006, 0, 1)
    y = np.sin(2 * np.pi * freq * t) + 0.45 * np.sin(2 * np.pi * freq * 2 * t) * np.exp(-t * 6) + 0.2 * np.sin(2 * np.pi * freq * 3 * t) * np.exp(-t * 9)
    rel = np.clip((dur - t) / 0.05, 0, 1)
    return y * env * rel * vel


def pad(freq, dur, vel):
    n = int(SR * dur)
    t = np.arange(n) / SR
    env = np.clip(t / 0.8, 0, 1) * np.clip((dur - t) / 1.0, 0, 1)
    y = sum(np.sin(2 * np.pi * freq * (1 + d) * t + p) for d, p in ((0.0, 0.0), (0.003, 1.3), (-0.004, 2.1)))
    return y * env * vel / 3


def add(buf, sig, start, pan=0.5):
    i = int(start * SR)
    if i >= buf.shape[0]:
        return
    j = min(buf.shape[0], i + len(sig))
    seg = sig[: j - i]
    buf[i:j, 0] += seg * (1 - pan) * 1.4
    buf[i:j, 1] += seg * pan * 1.4


PROG_A = [
    (38, [50, 53, 57, 60, 64]), (43, [53, 57, 59, 62, 64]), (36, [52, 55, 59, 62, 64]), (33, [49, 55, 58, 62, 63]),
    (41, [48, 52, 57, 60, 64]), (46, [50, 53, 56, 60, 63]), (40, [52, 55, 59, 62, 66]), (33, [49, 52, 55, 59, 64]),
]
PROG_B = [
    (43, [53, 58, 62, 65, 69]), (36, [52, 58, 62, 69]), (41, [48, 52, 57, 60, 64]), (38, [53, 57, 60, 64]),
    (35, [50, 53, 57, 62]), (40, [50, 56, 59, 64]), (33, [52, 55, 60, 64]), (38, [53, 57, 60, 64]),
]


def make_music(kind="game"):
    """kind = "game" (ゲーム中。ジャズの4ビート。A と B の2つの部分) / "title" (タイトル。ゆっくりで、ドラム無し)"""
    rng = np.random.default_rng(7 if kind == "game" else 21)
    title = kind == "title"
    bpm = 62.0 if title else 84.0
    beat = 60.0 / bpm
    bars = 16 if title else 32
    length = bars * 4 * beat
    tail = 3.0
    buf = np.zeros((int((length + tail) * SR), 2))
    scale = [62, 64, 65, 67, 69, 71, 72, 74, 76]
    for bar in range(bars):
        if title:
            root, ch = PROG_A[(bar // 2) % 8]
        else:
            root, ch = (PROG_A if bar < 16 else PROG_B)[(bar // 2) % 8] if False else (PROG_A if bar < 16 else PROG_B)[bar % 8]
        t0 = bar * 4 * beat
        if title:
            # 長い根音と、ゆっくり広がるパッド。ときどきエレピのアルペジオ
            if bar % 2 == 0:
                add(buf, bass(midi(root), beat * 7.5, 0.45), t0, 0.5)
                for n in ch:
                    add(buf, pad(midi(n - 12), beat * 9, 0.06), t0, 0.5)
                for i, n in enumerate(ch):
                    add(buf, epiano(midi(n + 12), beat * 2.5, 0.07), t0 + (0.5 + i * 0.75) * beat, 0.3 + 0.1 * i)
            if bar % 4 == 3:
                n = scale[rng.integers(2, len(scale))]
                add(buf, epiano(midi(n + 12), beat * 3.0, 0.08), t0 + 1.0 * beat, 0.7)
            continue
        # ベース (ウォーキング。部分 B は少し動きを変える)
        walk = [root, root + 7, root + 12, root + 7]
        if bar % 4 == 3:
            walk = [root, root + 4, root + 7, root + 10]
        if bar >= 16 and bar % 2 == 0:
            walk = [root, root + 3, root + 7, root + 5]
        for k in range(4):
            add(buf, bass(midi(walk[k]), beat * 0.95, 0.5), t0 + k * beat, 0.5)
        # コード (2・4拍目の裏にスタブ)
        for k, off in enumerate((1.5 * beat, 3.0 * beat + 0.5 * beat)):
            if bar % 2 == 1 and k == 1:
                continue
            for i, n in enumerate(ch):
                add(buf, epiano(midi(n), beat * 1.6, 0.11), t0 + off + i * 0.012, 0.35 + 0.06 * i)
        # パッド
        if bar % 4 == 0:
            for n in ch[:4]:
                add(buf, pad(midi(n - 12), beat * 16, 0.05), t0, 0.5)
        # ブラシ (ライド代わりのノイズ)
        for k in range(8):
            h = sos(rng.standard_normal(int(0.09 * SR)), "bandpass", [5000, 9500], 1) * np.exp(-np.arange(int(0.09 * SR)) / SR * 40)
            add(buf, h * (0.05 if k % 2 == 0 else 0.03), t0 + k * beat * 0.5 + (0.02 if k % 2 else 0), 0.6)
        sn = sos(rng.standard_normal(int(0.12 * SR)), "bandpass", [1500, 4500], 1) * np.exp(-np.arange(int(0.12 * SR)) / SR * 28)
        add(buf, sn * 0.05, t0 + 1 * beat, 0.45)
        add(buf, sn * 0.05, t0 + 3 * beat, 0.45)
        # メロディ (まばらに。部分 B は少し多め)
        if bar % 2 == 1 or bar % 4 == 2 or (bar >= 16 and bar % 4 == 0):
            pos = 0.0
            for _ in range(rng.integers(2, 5 if bar >= 16 else 4)):
                n = scale[rng.integers(0, len(scale))]
                d = beat * float(rng.choice([0.5, 1.0, 1.5]))
                add(buf, epiano(midi(n + 12), d * 1.2, 0.09), t0 + (1 + pos) * beat, 0.65)
                pos += d / beat
                if pos > 2.5:
                    break
    # 簡易リバーブ (減衰するノイズ)
    ir = rng.standard_normal(int(1.4 * SR)) * np.exp(-np.arange(int(1.4 * SR)) / SR * 3.2)
    ir = sos(ir, "lowpass", 5000, 1)
    ir[0] = 0
    ir = ir / np.sqrt(np.sum(ir ** 2)) * 0.5
    out = np.zeros_like(buf)
    for c in range(2):
        wet = signal.fftconvolve(buf[:, c], ir)[: len(buf)]
        out[:, c] = buf[:, c] + wet * (0.9 if title else 0.55)
    # ループのつなぎ目: 末尾の余韻を先頭に重ねる
    n = int(length * SR)
    loop = out[:n].copy()
    ex = out[n:]
    loop[: len(ex)] += ex
    return loop


def voice(rng, dur):
    """遠くの人の声っぽい音 (母音のような山。ノイズではなく、高さのある音をフォルマントで整える)"""
    n = int(dur * SR)
    t = np.arange(n) / SR
    f0 = rng.uniform(95, 230)
    glide = f0 * (1 + rng.uniform(-0.12, 0.12) * np.sin(np.pi * t / dur))
    phase = 2 * np.pi * np.cumsum(glide) / SR
    src = sum(np.sin(phase * k) / k for k in range(1, 14))
    F1 = rng.uniform(380, 800)
    F2 = rng.uniform(900, 2300)
    y = sos(src, "bandpass", [F1 * 0.85, F1 * 1.15], 2) + 0.6 * sos(src, "bandpass", [F2 * 0.88, F2 * 1.12], 2)
    env = np.sin(np.pi * np.clip(t / dur, 0, 1)) ** 1.5
    return y * env


def ping(freq, dur=0.35):
    n = int(dur * SR)
    t = np.arange(n) / SR
    return (np.sin(2 * np.pi * freq * t) + 0.5 * np.sin(2 * np.pi * freq * 2.76 * t) * np.exp(-t * 20)) * np.exp(-t * 14)


def make_ambient():
    rng = np.random.default_rng(11)
    length = 40.0
    n = int(length * SR)
    t = np.arange(n) / SR
    out = np.zeros((n, 2))

    def put(sig, at, pan, gain):
        i = int(at * SR)
        j = min(n, i + len(sig))
        if i >= n:
            return
        out[i:j, 0] += sig[: j - i] * gain * (1 - pan) * 1.4
        out[i:j, 1] += sig[: j - i] * gain * pan * 1.4

    # 空調の低い響き (音程のあるハム + ごく控えめなゆっくりの風)
    hum = sum(a * np.sin(2 * np.pi * f * t + p) for f, a, p in ((50, 1.0, 0.3), (100, 0.5, 1.1), (150, 0.18, 2.0), (225, 0.06, 0.7)))
    hum *= 1 + 0.06 * np.sin(2 * np.pi * t / 8.0)
    air = sos(rng.standard_normal(n), "lowpass", 420, 2) * (0.5 + 0.3 * np.sin(2 * np.pi * t / 10.0 + 1.0))
    for c in range(2):
        out[:, c] += hum * 0.035 + air * 0.05

    # 遠くのざわめき (人の声のかたまりを、あちこちに散らす)
    for _ in range(170):
        at = rng.uniform(0, length - 1.0)
        v = voice(rng, rng.uniform(0.12, 0.45))
        put(v, at, rng.uniform(0.1, 0.9), rng.uniform(0.010, 0.026))
    # 遠くのスロットマシン (高い電子音のアルペジオ)
    scale = [784, 880, 988, 1175, 1319, 1568]
    for _ in range(5):
        at = rng.uniform(1.0, length - 3.0)
        pan = rng.uniform(0.1, 0.9)
        notes = rng.integers(0, len(scale), size=int(rng.integers(5, 9)))
        for k, nt in enumerate(notes):
            tt = np.arange(int(0.09 * SR)) / SR
            tone = np.sign(np.sin(2 * np.pi * scale[nt] * tt)) * np.exp(-tt * 18)
            put(sos(tone, "lowpass", 3200, 2), at + k * 0.075, pan, 0.012)
    # チップ・コインの音 (金属の短い音と、ぶつかる小さな音)
    for _ in range(40):
        at = rng.uniform(0.3, length - 1.0)
        pan = rng.uniform(0.1, 0.9)
        base = rng.uniform(2400, 4800)
        put(ping(base), at, pan, rng.uniform(0.008, 0.02))
        if rng.random() < 0.6:
            put(ping(base * rng.uniform(1.1, 1.5)), at + rng.uniform(0.03, 0.09), pan, rng.uniform(0.006, 0.014))
    # 遠くに聞こえるように、響きを足して、高い音を丸める
    ir = rng.standard_normal(int(1.8 * SR)) * np.exp(-np.arange(int(1.8 * SR)) / SR * 2.4)
    ir = sos(ir, "lowpass", 3500, 1)
    ir[0] = 0
    ir = ir / np.sqrt(np.sum(ir ** 2)) * 0.5
    wet = np.zeros_like(out)
    for c in range(2):
        wet[:, c] = signal.fftconvolve(out[:, c], ir)[:n]
        out[:, c] = sos(out[:, c] * 0.6 + wet[:, c] * 0.8, "lowpass", 7000, 1)
    # ループ: 端をクロスフェード
    x = int(2.5 * SR)
    fade = np.linspace(0, 1, x)[:, None]
    head = out[:x] * fade + out[-x:] * (1 - fade)
    return np.concatenate([head, out[x:-x]])


def save(name, data, peak):
    data = signal.sosfiltfilt(signal.butter(1, 25, btype="highpass", fs=SR, output="sos"), data, axis=0)
    data = data / (np.max(np.abs(data)) + 1e-9) * peak
    pcm = (np.clip(data, -1, 1) * 32767).astype("<i2")
    os.makedirs(OUT_DIR, exist_ok=True)
    with wave.open(os.path.join(OUT_DIR, name), "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes(pcm.tobytes())
    print(name, data.shape[0] / SR, "sec")


if __name__ == "__main__":
    save("S_Music.wav", make_music("game"), 0.6)
    save("S_MusicTitle.wav", make_music("title"), 0.6)
    save("S_Ambient.wav", make_ambient(), 0.5)
