"""
足音 (革靴で硬い床を歩くコツコツという音) を合成して WAV を作る。4種 (S_Step1-4) をランダムに鳴らす。
  python Tools/make_footsteps.py
出力: RawAssets/Sounds/S_Step1.wav - S_Step4.wav (48kHz モノラル 16bit)

木琴のように聞こえないよう、正弦波 (音程のある成分) は使わず、帯域を絞ったノイズだけで作る。
部屋の響きも、等間隔の反射 (くし形フィルタになり音程が付く) ではなく、減衰するノイズで付ける。
"""
import os
import wave

import numpy as np
from scipy import signal

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT_DIR = os.path.join(ROOT, "RawAssets", "Sounds")
SR = 48000


def bp(x, lo, hi, order=1):
    return signal.sosfilt(signal.butter(order, [lo, hi], btype="bandpass", fs=SR, output="sos"), x)


def lp(x, f, order=2):
    return signal.sosfilt(signal.butter(order, f, btype="lowpass", fs=SR, output="sos"), x)


def hp(x, f, order=2):
    return signal.sosfilt(signal.butter(order, f, btype="highpass", fs=SR, output="sos"), x)


def burst(rng, sec, attack, decay):
    t = np.arange(int(SR * sec)) / SR
    env = np.clip(t / attack, 0, 1) * np.exp(-np.maximum(t - attack, 0) / decay)
    return rng.standard_normal(len(t)) * env


def contact(rng, gain, body_lo, body_hi, click_lo, click_hi, click_decay, body_decay):
    """かかと (または靴底) が床に当たる1回分"""
    sec = 0.12
    click = bp(burst(rng, sec, 0.0003, click_decay), click_lo, click_hi, 2)          # カツッという硬い成分
    snap = hp(burst(rng, sec, 0.0002, 0.0012), 5000) * 0.35                           # 一瞬の高い成分
    body = bp(burst(rng, sec, 0.0008, body_decay), body_lo, body_hi, 1) * 1.6         # 床と靴の鈍い成分 (広い帯域)
    return (click + snap + body) * gain


def room_ir(rng):
    """乾いた室内の短い響き (減衰するノイズ)"""
    n = int(0.12 * SR)
    t = np.arange(n) / SR
    ir = rng.standard_normal(n) * np.exp(-t / 0.025)
    ir = lp(ir, 3500)
    ir[: int(0.004 * SR)] = 0.0  # 直接音と少し離す
    ir[0] = 1.0
    ir[1:] *= 0.06 / (np.sqrt(np.sum(ir[1:] ** 2)) + 1e-9)
    return ir


def make(seed):
    rng = np.random.default_rng(seed)
    total = int(0.3 * SR)
    buf = np.zeros(total)
    # かかと: 硬くて短い
    heel = contact(rng, 1.0,
                   rng.uniform(140, 200), rng.uniform(900, 1300),
                   rng.uniform(1800, 2600), rng.uniform(5000, 7000),
                   rng.uniform(0.0025, 0.0045), rng.uniform(0.006, 0.010))
    i = int(0.004 * SR)
    buf[i:i + len(heel)] += heel
    # 靴底 (つま先側): 少し遅れて、柔らかく小さい
    sole = contact(rng, rng.uniform(0.18, 0.28),
                   rng.uniform(120, 170), rng.uniform(700, 1000),
                   rng.uniform(1200, 1800), rng.uniform(3500, 4500),
                   0.004, 0.012)
    j = i + int(rng.uniform(0.045, 0.07) * SR)
    buf[j:j + len(sole)] += sole[: total - j]
    # わずかなこすれ
    scuff = bp(burst(rng, 0.06, 0.01, 0.02), 2500, 6000, 1) * 0.04
    k = j + int(0.005 * SR)
    buf[k:k + len(scuff)] += scuff[: total - k]

    buf = signal.fftconvolve(buf, room_ir(rng))[:total]
    buf = hp(buf, 90)
    buf = buf / (np.max(np.abs(buf)) + 1e-9) * 10 ** (-4.0 / 20)
    fade = int(0.03 * SR)
    buf[-fade:] *= np.linspace(1, 0, fade) ** 2
    return buf


def save(name, x):
    os.makedirs(OUT_DIR, exist_ok=True)
    path = os.path.join(OUT_DIR, name + ".wav")
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes((np.clip(x, -1, 1) * 32767).astype("<i2").tobytes())
    print("wrote", path)


if __name__ == "__main__":
    for i, seed in enumerate((111, 222, 333, 444), start=1):
        save("S_Step%d" % i, make(seed))
