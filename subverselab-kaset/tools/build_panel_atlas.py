#!/usr/bin/env python3
"""Turns the four layers of docs/panel_v7/layers_v11.py into what the plug-in carries:
Assets/panel_base.jpg (the plate at 2x), Assets/panel_parts.png (keys, lamps, reel hub) and Source/PanelParts.h (where each part sits).
    python3 tools/build_panel_atlas.py <folder with layer_base/lit/down/downlit.png>"""
import sys
from PIL import Image
src = sys.argv[1]
L = {n: Image.open(f'{src}/layer_{n}.png').convert('RGB') for n in ('base', 'lit', 'down', 'downlit')}
assert all(i.size == (2200, 1280) for i in L.values())
R = {'tapeKey': (40, 88, 104, 80), 'bypassKey': (144, 88, 104, 80), 'autoKey': (254, 88, 104, 80), 'trackKey': (822, 140, 82, 50)}   # panel units: x y w h
for i, k in enumerate(('Rew', 'Play', 'Ffwd', 'Stop', 'Tangle', 'Flip', 'Half', 'Crinkle')): R[f'deck{k}'] = (294 + 64 * i, 528, 64, 54)   # the piano keys, 62 wide, 2 apart
for i in range(4): R[f'copy{i}'] = (828 + 57 * i, 78, 57, 62)
C = (164, 421, 679, 936)                       # the four cassettes (decks_v15.py: the bay across the lower panel)
lamps = {f'lamp{i}': (c + 78, 390, 20, 20) for i, c in enumerate(C)}
heads = {f'head{i}': (c - 58, 494, 116, 32) for i, c in enumerate(C)}      # "down" = on the tape
jobs = [(n, s, r) for n, r in R.items() for s in ('lit', 'down', 'downlit')] + [(n, 'lit', r) for n, r in lamps.items()] + [(n, 'down', r) for n, r in heads.items()] + [('hub', 'downlit', (C[0] - 42.5, 448, 20, 20))]
W, x, y, row, put = 1100, 0, 0, 0, []
for n, s, r in sorted(jobs, key=lambda j: -j[2][3]):
    w, h = r[2] * 2, r[3] * 2
    if x + w > W: x, y, row = 0, y + row, 0
    put.append((n, s, r, x, y)); x += w; row = max(row, h)
A = Image.new('RGB', (W, y + row))
for n, s, r, ax, ay in put: A.paste(L[s].crop(tuple(int(v * 2) for v in (r[0], r[1], r[0] + r[2], r[1] + r[3]))), (ax, ay))
A.save('Assets/panel_parts.png', optimize=True)
L['base'].save('Assets/panel_base.jpg', quality=96, subsampling=0)
f = ['#pragma once', '// Written by tools/build_panel_atlas.py. Place on the panel in panel units; position in panel_parts.png in its own pixels (2x).', 'namespace parts', '{', 'struct Part { int x, y, w, h, lit[2], down[2], downlit[2]; };   // -1 = the part has no such state']
for n in dict.fromkeys(p[0] for p in put):
    g = {s: (ax, ay) for m, s, _, ax, ay in put if m == n}; r = next(p[2] for p in put if p[0] == n)
    f.append('constexpr Part %s { %d, %d, %d, %d, %s };' % (n, *map(int, r), ', '.join('{ %d, %d }' % g.get(s, (-1, -1)) for s in ('lit', 'down', 'downlit'))))
open('Source/PanelParts.h', 'w').write('\n'.join(f + ['}', '']))
print(A.size, len(put), 'parts')
