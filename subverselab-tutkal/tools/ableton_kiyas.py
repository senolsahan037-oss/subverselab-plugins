#!/usr/bin/env python3
"""For information, not a pass or fail: TUTKAL has its own RATIO and hold (owner, 26 Dec 2026). TUTKAL's engine against Live's Glue Compressor and Compressor on the same test sound (renders made in Live 12.4.17, 26 Dec 2026).
Exports, the Live set and the settings: ~/SubverseLab/TUTKAL_yeni_arayuz/olcum_ableton (kur.py builds the set, olc.py reads the exports)."""
import os, sys, subprocess, tempfile, numpy as np
sys.path.insert(0, os.path.expanduser('~/SubverseLab/TUTKAL_yeni_arayuz/olcum_ableton')); from olc import *
B = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'build')
ATT = {0: .1, 2: .3, 4: 3, 5: 10, 6: 30}; REL = {0: 100, 1: 200, 3: 600, 5: 1200}
def tut(raw, **k):
    with tempfile.TemporaryDirectory() as t:
        D.astype(np.float32).tofile(t + '/i'); subprocess.run([f'{B}/{raw}', t + '/i', t + '/o', str(SR), '--gr', t + '/g'] + [f'{a}={b}' for a, b in k.items()], check=True); g = np.fromfile(t + '/g', np.float32)
        return D * 10 ** (-g[:len(D), None] / 20)             # gain reduction only: the colour and the 63 samples stay out
if __name__ == '__main__':
    for n, k, o in J['cfg'][1:]:
        if k != 'g': continue
        kw = dict(voicing=1, threshold=o['Threshold'], ratio={0: 2, 1: 4, 2: 10}[o['Ratio']], attack=ATT[o['Attack']], **(dict(auto=1) if o['Release'] == 6 else dict(auto=0, release=REL[o['Release']])))
        L, T, E = rd(n), tut('tutkalraw', gen=2, **kw), tut('tutkalraw_103', **kw); r = []; w = 0
        for m in ('davul', 'ded2'):
            a, b, c = [music(x, m)[2000:] for x in (L, T, E)]; e = np.sqrt(np.nanmean((a - b) ** 2)); w = max(w, e)
            r.append(f'{m}: orta {np.nanmedian(a):.1f}/{np.nanmedian(b):.1f}/{np.nanmedian(c):.1f} tepe {np.nanpercentile(a,99.5):.1f}/{np.nanpercentile(b,99.5):.1f}/{np.nanpercentile(c,99.5):.1f} fark {e:.2f}')
        print(f'{n:18s}', ' | '.join(r))
    print('Ableton / TUTKAL 1.1.0 / TUTKAL 1.0.3, dB')
