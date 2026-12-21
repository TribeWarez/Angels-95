#!/usr/bin/env python3
"""Synthesises the Moonlit_Hill night ambience loop -> GameData/Worlds/Moonlit_Hill/Music/Main.mp3 (the world's own music slot).
Wind bed, A-minor drone pad, crickets, distant owl and a sparse echoing bell; the end is crossfaded into the start so it loops cleanly.
Deterministic (fixed seed).  Needs numpy + ffmpeg."""
import os, subprocess, sys, wave
import numpy as np

SR = 32000; T = 64.0; XF = 3.0
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
OUT = os.path.join(ROOT, "GameData", "Worlds", "Moonlit_Hill", "Music"); os.makedirs(OUT, exist_ok=True)
rng = np.random.RandomState(7)
N = int((T + XF) * SR); t = np.arange(N) / SR

def band_noise(lo, hi):
    spec = np.fft.rfft(rng.randn(N)); f = np.fft.rfftfreq(N, 1 / SR)
    g = np.exp(-((np.log(np.maximum(f, 1.0)) - np.log(np.sqrt(lo * hi))) / (0.5 * np.log(hi / lo))) ** 2)
    x = np.fft.irfft(spec * g, N); return x / np.max(np.abs(x))

def slow(period, phase=0.0, depth=0.5): return 1 - depth + depth * (0.5 + 0.5 * np.sin(2 * np.pi * t / period + phase))

L = np.zeros(N); R = np.zeros(N)
for ch, buf in enumerate((L, R)):                                         # wind: two layers, slow gusts, decorrelated per channel
    w = band_noise(90, 700) * slow(13.0 + 3 * ch, ch * 1.7, 0.75) * 0.30 + band_noise(600, 2600) * slow(7.0 + ch, 2.0 + ch, 0.85) * 0.07
    buf += w
for f, a, ph in ((55.0, 0.11, 0.0), (55.25, 0.08, 1.0), (82.4, 0.07, 2.0), (130.8, 0.035, 0.5), (164.8, 0.02, 1.3)):          # pad
    s = np.sin(2 * np.pi * f * t) * a * slow(19.0, ph, 0.6)
    L += s * 0.9; R += s * 1.0 + np.sin(2 * np.pi * (f * 1.002) * t) * a * 0.3 * slow(23.0, ph, 0.5)
def cricket(freq, rate, burst, gap, amp, pan, off):
    ph = ((t + off) % (burst + gap)); gate = (ph < burst) * (0.5 + 0.5 * np.sign(np.sin(2 * np.pi * rate * t)))
    env = np.minimum(1, ph / 0.03) * np.minimum(1, np.maximum(0, burst - ph) / 0.03)
    return np.sin(2 * np.pi * freq * t) * gate * env * amp * slow(31.0, off, 0.6)
for (fr, rt, bu, ga, am, pn, of) in ((4300, 36, 0.55, 0.9, 0.022, 0.8, 0.0), (4750, 41, 0.45, 1.3, 0.018, 0.2, 0.37), (3900, 33, 0.6, 1.7, 0.015, 0.5, 0.9)):
    c = cricket(fr, rt, bu, ga, am, pn, of); L += c * (1 - pn); R += c * pn
def add_at(buf, t0, sig):
    i = int(t0 * SR); n = min(len(sig), len(buf) - i)
    if n > 0: buf[i:i + n] += sig[:n]
def hoot(t0, f0, pan):
    d = 0.5; tt = np.arange(int(d * SR)) / SR; f = f0 * (1 - 0.12 * tt / d)
    s = np.sin(2 * np.pi * np.cumsum(f) / SR) * np.sin(np.pi * tt / d) ** 1.5 * 0.11
    for k, (dl, g) in enumerate(((0.0, 1.0), (0.23, 0.38), (0.51, 0.18))):                                                    # cheap echo
        add_at(L, t0 + dl, s * g * (1 - pan)); add_at(R, t0 + dl, s * g * pan)
for t0, p in ((14.0, 0.3), (14.75, 0.3), (36.5, 0.7), (37.25, 0.7), (51.0, 0.4)): hoot(t0, 430 if p < 0.5 else 390, p)
def bell(t0, f, pan, amp=0.05):
    tt = np.arange(int(5.0 * SR)) / SR; s = (np.sin(2 * np.pi * f * tt) + 0.4 * np.sin(2 * np.pi * f * 2.76 * tt) + 0.2 * np.sin(2 * np.pi * f * 5.4 * tt)) * np.exp(-tt * 1.1) * amp
    for dl, g in ((0.0, 1.0), (0.42, 0.45), (0.85, 0.2)): add_at(L, t0 + dl, s * g * (1 - pan)); add_at(R, t0 + dl, s * g * pan)
for t0, f, p in ((21.0, 440.0, 0.35), (24.5, 659.3, 0.6), (43.0, 523.3, 0.45), (58.0, 329.6, 0.55)): bell(t0, f, p)

def loopify(x):
    n = int(T * SR); xf = int(XF * SR); y = x[:n].copy(); fade = np.linspace(0, 1, xf)
    y[:xf] = y[:xf] * fade + x[n:n + xf] * (1 - fade); return y
st = np.stack([loopify(L), loopify(R)], 1); st = st / np.max(np.abs(st)) * 0.55
import tempfile
wav = os.path.join(tempfile.mkdtemp(), "ambience.wav")           # temp file outside the repo
with wave.open(wav, "wb") as w:
    w.setnchannels(2); w.setsampwidth(2); w.setframerate(SR); w.writeframes((st * 32767).astype("<i2").tobytes())
mp3 = os.path.join(OUT, "Main.mp3")
subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-i", wav, "-codec:a", "libmp3lame", "-b:a", "112k", mp3], check=True)
os.remove(wav); print("wrote", mp3, os.path.getsize(mp3) // 1024, "KiB")
