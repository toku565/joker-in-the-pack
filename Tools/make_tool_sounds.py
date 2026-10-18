"""
道具の効果音を合成して WAV を作る。
  python Tools/make_tool_sounds.py
出力: RawAssets/Sounds/S_Throw.wav (カードを投げるヒュッという音)
      RawAssets/Sounds/S_Blower.wav (カードブロワーの風。0.2秒おきに重ねて鳴らすので前後をなだらかにしてある)
"""
import os
import wave

import numpy as np
from scipy import signal

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT_DIR = os.path.join(ROOT, "RawAssets", "Sounds")
SR = 48000
rng = np.random.default_rng(777)


def save(name, x, peak_db):
    x = x / (np.max(np.abs(x)) + 1e-9) * 10 ** (peak_db / 20)
    os.makedirs(OUT_DIR, exist_ok=True)
    path = os.path.join(OUT_DIR, name + ".wav")
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes((np.clip(x, -1, 1) * 32767).astype("<i2").tobytes())
    print("wrote", path)


def throw():
    sec = 0.26
    n = int(SR * sec)
    t = np.arange(n) / SR
    noise = rng.standard_normal(n)
    # 帯域を低い方から高い方へ動かす (風を切る音)。短い区間ごとにフィルタを掛けてつなぐ
    out = np.zeros(n)
    hop = int(0.01 * SR)
    win = np.hanning(hop * 2)
    for i in range(0, n - hop * 2, hop):
        f = 1200 + 3800 * (i / n) ** 0.7
        sos = signal.butter(2, [f * 0.6, min(f * 1.6, 20000)], btype="bandpass", fs=SR, output="sos")
        seg = signal.sosfilt(sos, noise[i:i + hop * 2]) * win
        out[i:i + hop * 2] += seg
    env = np.clip(t / 0.05, 0, 1) ** 1.5 * np.exp(-np.maximum(t - 0.07, 0) / 0.06)
    out *= env
    # 指から離れる瞬間の小さなパチッ
    click = signal.sosfilt(signal.butter(2, [2000, 7000], btype="bandpass", fs=SR, output="sos"), rng.standard_normal(n)) * np.exp(-t / 0.003) * 0.6
    return out + click


def blower():
    sec = 0.45
    n = int(SR * sec)
    t = np.arange(n) / SR
    white = rng.standard_normal(n)
    # ピンク寄りのノイズ (風) + こもった低い成分 + ほんの少しのモーターのうなり
    pink = signal.lfilter([0.049922, -0.095993, 0.050612, -0.004408], [1, -2.494956, 2.017265, -0.522189], white)
    air = signal.sosfilt(signal.butter(2, [250, 5000], btype="bandpass", fs=SR, output="sos"), pink)
    low = signal.sosfilt(signal.butter(2, 400, btype="lowpass", fs=SR, output="sos"), white) * 0.5
    hum = (np.sin(2 * np.pi * 160 * t) + 0.5 * np.sin(2 * np.pi * 320 * t)) * 0.03
    x = air / (np.std(air) + 1e-9) + low / (np.std(low) + 1e-9) * 0.4 + hum
    env = np.clip(t / 0.1, 0, 1) * np.clip((sec - t) / 0.15, 0, 1)
    return x * env


def vacuum():
    sec = 0.45
    n = int(SR * sec)
    t = np.arange(n) / SR
    white = rng.standard_normal(n)
    # 高めのモーターのうなり (掃除機らしいキーン) + 細い管を吸う風 (高めの帯域のノイズ) + 低いゴー
    motor = (np.sin(2 * np.pi * 520 * t) + 0.45 * np.sin(2 * np.pi * 1040 * t) + 0.2 * np.sin(2 * np.pi * 1560 * t)) * 0.07
    hiss = signal.sosfilt(signal.butter(2, [1800, 9000], btype="bandpass", fs=SR, output="sos"), white)
    rumble = signal.sosfilt(signal.butter(2, 300, btype="lowpass", fs=SR, output="sos"), white)
    x = hiss / (np.std(hiss) + 1e-9) * 0.55 + rumble / (np.std(rumble) + 1e-9) * 0.5 + motor / 0.07 * 0.12
    env = np.clip(t / 0.1, 0, 1) * np.clip((sec - t) / 0.15, 0, 1)
    return x * env


if __name__ == "__main__":
    save("S_Throw", throw(), -5.0)
    save("S_Blower", blower(), -6.0)
    save("S_Vacuum", vacuum(), -7.0)
