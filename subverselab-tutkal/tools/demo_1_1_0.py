#!/usr/bin/env python3
"""The sound in which every value of TUTKAL moves: the owner's DED2.wav through the plug-in itself (tests/demo.h). demo_1_1_0.py <out.wav>"""
import os, sys, subprocess, numpy as np, soundfile as sf
B = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'build'); O = B + '/demo'; os.makedirs(O, exist_ok=True)
x, sr = sf.read(os.path.expanduser('~/Desktop/DED2.wav'), dtype='float32', always_2d=True); m = x.mean(1); h = sr // 200
e = np.sqrt(np.add.reduceat(m ** 2, np.arange(0, len(m) - h, h))); d = np.maximum(np.diff(np.log(e + 1e-3)), 0); T = 60 / 88.5                        # where the beats fall
ph = np.arange(0, T, .005); s = [d[np.round((8 + p + np.arange(0, 44 / T) * T) * 200).astype(int) % len(d)].sum() for p in ph]; one = float(ph[int(np.argmax(s))])
x = x[8 * sr:]; x.tofile(O + '/in.f32'); print('ilk vurus', round(one, 3)); r = subprocess.run([B + '/ui_snapshot_artefacts/Release/ui_snapshot', '--demo', O + '/in.f32', O, str(one)]); assert r.returncode == 0
y = np.fromfile(O + '/demo.f32', np.float32).reshape(-1, 2); assert np.isfinite(y).all(); pk = abs(y).max(); g = min(1, .89 / pk); y = y * g; n = int(.8 * sr); y[-n:] *= np.linspace(1, 0, n)[:, None]
sf.write(sys.argv[1], y, sr, 'PCM_24'); print(f'{len(y)/sr:.1f} sn, tepe {20*np.log10(pk):.1f} dBFS, uygulanan {20*np.log10(g):.1f} dB')
