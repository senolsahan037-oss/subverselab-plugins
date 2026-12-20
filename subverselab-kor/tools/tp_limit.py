#!/usr/bin/env python3
"""Lookahead true-peak limiter for video audio: tp_limit.py <in.wav> <out.wav> <target LUFS> <ceiling dBTP>.
Gain to the target, then gain reduction wherever the 4x-oversampled peak would pass the ceiling (5 ms lookahead,
attack = lookahead, 80 ms release). Loudness is re-trimmed once after limiting."""
import sys, numpy as np, soundfile as sf, scipy.signal as ss, scipy.ndimage as nd, pyloudnorm as pyln
src, dst, target, ceil_db = sys.argv[1], sys.argv[2], float(sys.argv[3]), float(sys.argv[4])
y, sr = sf.read(src, always_2d=True, dtype="float64")
meter = pyln.Meter(sr)
def limit(x):
    ceil = 10 ** (ceil_db / 20)
    up = np.abs(ss.resample_poly(x, 4, 1, axis=0)).max(1).reshape(-1, 4).max(1)[:len(x)]
    need = np.minimum(1.0, ceil / np.maximum(up, 1e-12))
    la = int(0.005 * sr)
    g = nd.minimum_filter1d(need, 2 * la + 1, origin=0)          # look both ways over the lookahead window
    rel = np.exp(-1.0 / (0.08 * sr)); out = np.empty_like(g); cur = 1.0
    for i, v in enumerate(g):
        cur = v if v < cur else v + (cur - v) * rel
        out[i] = cur
    out = np.convolve(out, np.ones(la) / la, mode="same")       # smooth the attack edge
    return x * np.minimum(out, g)[:, None]
for _ in range(2):
    y *= 10 ** ((target - meter.integrated_loudness(y)) / 20)
    y = limit(y)
sf.write(dst, y.astype(np.float32), sr, subtype="FLOAT")
up = ss.resample_poly(y, 4, 1, axis=0)
print(f"{meter.integrated_loudness(y):.2f} LUFS, TP {20*np.log10(np.abs(up).max()):.2f} dBTP")
