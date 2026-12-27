#!/usr/bin/env python3
"""Listening parts: the owner's DED2.wav dry, through 1.0.3 and through 1.1.0 at the same settings. Writes build/ses/*.wav (24 bit); the listening file itself is made by the dinleme skill."""
import os, subprocess, tempfile
import numpy as np, soundfile as sf
H = os.path.dirname(os.path.abspath(__file__)); B = os.path.join(H, '..', 'build'); O = os.path.join(B, 'ses')
x, sr = sf.read(os.path.expanduser('~/Desktop/DED2.wav'), dtype='float32', always_2d=True)
a = 8 * sr; x = x[a:a + 14 * sr]; pk = 20 * np.log10(abs(x).max()); thr = round(pk - 14)
base = dict(voicing=1, threshold=thr, ratio=4, attack=10, auto=1)
def run(raw, **k):
    with tempfile.TemporaryDirectory() as t:
        x.tofile(t + '/i'); subprocess.run([os.path.join(B, raw), t + '/i', t + '/o', str(sr), '--gr', t + '/g'] + [f'{a}={b}' for a, b in k.items()], check=True)
        return np.fromfile(t + '/o', np.float32).reshape(-1, 2), np.fromfile(t + '/g', np.float32)
print(f'peak {pk:.1f} dBFS, THRESHOLD {thr}'); out = {'kuru': (x, None), 'eski': run('tutkalraw_103', **base), 'yeni': run('tutkalraw', gen=2, **base)}
for n, (y, g) in out.items():
    w = y[2 * sr:]; print(n, f'peak {20*np.log10(abs(w).max()):.1f}', '' if g is None else f'GR median {np.median(g[2*sr:]):.1f} max {g[2*sr:].max():.1f}'); assert np.isfinite(w).all()
    sf.write(f'{O}/{n}.wav', w, sr, 'PCM_24' if abs(w).max() < 1 else 'FLOAT')
