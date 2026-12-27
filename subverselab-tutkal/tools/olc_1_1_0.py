#!/usr/bin/env python3
"""1.1.0 against 1.0.3 on the synthetic drum bus. olc_1_1_0.py [old raw]: GR, per-hit shadow, bit-exactness of gen 1, static curve, AUTO GAIN, PUMP clock.
The engine runs side by side (3 at a time); the drum bus is made once and kept in build/."""
import os, sys, subprocess, tempfile
from concurrent.futures import ThreadPoolExecutor
import numpy as np
H = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, H); B = os.path.join(H, '..', 'build'); SR = 48000; LAT = 63
import measure as m
NEW, OLD = os.path.join(B, 'tutkalraw'), sys.argv[1] if len(sys.argv) > 1 else os.path.join(B, 'tutkalraw_103')
def bus():
    f = os.path.join(B, 'drumbus.npz')
    if not os.path.exists(f): x, ev = m.drums(); np.savez(f, x=x[:20 * SR], h=np.array([h for h in m.hits_of(ev) if h[1] < 19.5]))
    d = np.load(f); return d['x'], [tuple(h) for h in d['h']]
def run(job):
    raw, x, kw = job
    with tempfile.TemporaryDirectory() as t:
        x.astype(np.float32).tofile(t + '/i'); subprocess.run([raw, t + '/i', t + '/o', str(SR), '--gr', t + '/g'] + [f'{k}={v}' for k, v in kw.items()], check=True)
        y = np.fromfile(t + '/o', np.float32).reshape(-1, 2); return np.concatenate([y[LAT:], np.zeros((LAT, 2), np.float32)]), np.fromfile(t + '/g', np.float32)
def many(jobs):
    with ThreadPoolExecutor(3) as p: return list(p.map(run, jobs))
fail = 0
def ok(c, t):
    global fail; fail += not c; print('GECTI' if c else 'KALDI', t)
if __name__ == '__main__':
    x, hits = bus(); base = dict(voicing=1, ratio=4, attack=10)
    T = [('1.0.3 AUTO', OLD, dict(auto=1)), ('1.1.0 AUTO', NEW, dict(auto=1, gen=2)), ('tepe komp AUTO', NEW, dict(voicing=0, auto=1)), ('1.0.3 0.3 s', OLD, dict(release=300)), ('1.1.0 0.3 s', NEW, dict(release=300, gen=2)),
         ('1.0.3 0.1 s', OLD, dict(release=100)), ('1.1.0 0.1 s', NEW, dict(release=100, gen=2)), ('tepe komp 0.1 s', NEW, dict(voicing=0, release=100))]
    J = [(n, t, r, {**base, **k, 'threshold': t}) for t in (-12, -18, -24) for n, r, k in T]
    for (n, t, _, _), (y, g) in zip(J, many([(r, x, k) for _, _, r, k in J])):
        d, h = m.shadow_stats(x, y, hits); q = g[3 * SR:]
        print(f'{t:4d} {n:16s} GR p10 {np.percentile(q, 10):5.1f}  orta {np.median(q):5.1f}  p90 {np.percentile(q, 90):5.1f}  tepe {q.max():5.1f} | golge ort {d.mean():4.1f} p95 {np.percentile(d, 95):4.1f} ikinci kabarma {h.max():4.1f}')
    s = x[:8 * SR]; P = [dict(voicing=v, threshold=-20, auto=a, release=200, drive=.3, attack=3) for v in range(4) for a in (0, 1)]
    A, C = many([(OLD, s, k) for k in P]), many([(NEW, s, k) for k in P]); ok(all(np.array_equal(a[0], c[0]) and np.array_equal(a[1], c[1]) for a, c in zip(A, C)), 'eski ses (gen 1): 1.0.3 ile bit bit ayni, 4 karakter x AUTO/elle')
    S = [(r, l) for r in (2, 4, 10) for l in (-12, -6, 0)]; q = [g[-SR:].mean() for _, g in many([(NEW, np.repeat(m.sine(1000, l, 4)[:, None], 2, 1), dict(voicing=1, gen=2, threshold=-20, ratio=r, auto=0, release=600, attack=10)) for r, l in S])]
    w = max(abs(a - (l + 20) * (1 - 1 / r)) for a, (r, l) in zip(q, S)); ok(w < .3, f'RATIO yazdigini yapar (surekli ton): en buyuk fark {w:.2f} dB (< 0.3)')
    # TUTKAL'in tutmasi. Karsilastirma sayilari ayni davulda Ableton Glue'nun olculen devresi (26 Ara): -18'de orta 1.6, cukur p95 2.5; durunca 2 sn sonra 1.0 dB.
    z = np.concatenate([x[:12 * SR], np.zeros((4 * SR, 2), np.float32)]); base = dict(voicing=1, gen=2, threshold=-18, attack=10, auto=1)
    J = many([(NEW, x, dict(base, ratio=r)) for r in (2, 4, 10)] + [(NEW, z, dict(base, ratio=4))]); y, g = J[1]; d, _ = m.shadow_stats(x, y, hits)
    ok(np.median(g[3 * SR:]) >= 2.4 and np.percentile(d, 95) <= 2.5, f'tutma, davul -18 4:1 AUTO: orta {np.median(g[3 * SR:]):.1f} dB (>= 2.4), vurus cukuru p95 {np.percentile(d, 95):.1f} dB (<= 2.5)')
    e = [m.shadow_stats(x, y, [a for a in hits if lo < a[1] < hi])[0].mean() for lo, hi in ((0, 6), (13, 99))]; ok(e[1] < e[0], f'ritim surdukce cukur kuculur: {e[0]:.2f} -> {e[1]:.2f} dB')
    t = J[3][1][14 * SR - 100]; ok(t < .2, f'muzik durunca birakir: 2 sn sonra {t:.2f} dB (< 0.2)')
    r3 = [v[1][3 * SR:].mean() for v in J[:3]]; ok(r3[1] > r3[0] + .8 and r3[2] > r3[1] + .8, 'RATIO buyudukce daha cok bastirir (davul, 2 / 4 / 10): ' + ' / '.join(f'{v:.1f}' for v in r3) + ' dB')
    a, b = [y for y, _ in many([(NEW, x, {**base, 'gen': 2, 'auto': 1, 'threshold': -24, 'again': k}) for k in (0, 1)])]; import pyloudnorm as pl; L = lambda v: pl.Meter(SR).integrated_loudness(v[4 * SR:].astype(float))
    ok(abs(L(b) - L(x)) < 1, f'AUTO GAIN: kuru {L(x):.1f}, sikismis {L(a):.1f}, AUTO GAIN ile {L(b):.1f} LUFS (fark < 1)')
    pad = np.repeat(m.sine(220, -12, 4)[:, None], 2, 1); _, g = run((NEW, pad, dict(voicing=3, clock=1, bpm=120, depth=12, note=.125))); on = [i for i in range(1, len(g)) if g[i] > 6 and g[i - 1] <= 6]
    ok(len(on) in (7, 8) and max(abs(np.diff(on) - SR / 2)) <= 1, f'PUMP CLOCK: 4 sn 120 BPM, {len(on)} vurus, aralik {np.diff(on).min()}-{np.diff(on).max()} ornek, derinlik {g.max():.1f} dB')
    r1, r2 = many([(NEW, x[:6 * SR], {**base, 'gen': 2, 'auto': 1, 'threshold': -20, 'again': 1})] * 2); ok(np.isfinite(r1[0]).all() and np.array_equal(r1[0], r2[0]), 'tekrarlanabilir, sonlu')
    print('HEPSI GECTI' if not fail else f'{fail} KALDI'); sys.exit(fail)
