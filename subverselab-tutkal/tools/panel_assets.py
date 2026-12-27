#!/usr/bin/env python3
"""Makes Assets/Panel (panel.jpg, panel_on.jpg) for TUTKAL from KUBBE's two 3D drawings: the same family hardware, moved to TUTKAL's places. No render.
Every part keeps its row (light and plate shade change from top to bottom), it only moves sideways.   panel_assets.py [dir with panel_off.png, panel_on.png] [out dir]
The scale follows the drawing: 2240 wide = 2 px a panel unit (as shipped), 4480 = 4. Distances in pixels below are written for 2 and scaled."""
import os, sys
import numpy as np
from PIL import Image
from scipy.ndimage import gaussian_filter
S = sys.argv[1] if len(sys.argv) > 1 else os.path.expanduser('~/SubverseLab/KUBBE_yeni_arayuz/cizim')
O = sys.argv[2] if len(sys.argv) > 2 else os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'Assets', 'Panel')
K = Image.open(f'{S}/panel_off.png').size[0] // 1120; assert K in (2, 3, 4), K; F = K // 2 if K % 2 == 0 else K / 2   # px a panel unit; F: against the 2 px drawing
KNOBS_FROM, KNOBS_TO = (113, 239, 341, 569, 671, 797, 899, 1025), (113, 231, 349, 503, 621, 775, 893, 1011)       # PluginEditor.cpp kKnobX
SW_FROM, SW_TO = (972, 1034, 972, 1034), (826, 894, 962, 1030)                                                     # kSwitchX
def clean(a, y0, y1, holes):
    """Brushed metal runs sideways: a hole is filled row by row from the metal on both sides, streaks and all."""
    r = a[y0:y1].copy()
    for x0, x1 in holes:                                                                  # the streaks are in the rows themselves
        a_, b_ = round(10 * F), round(2 * F); l, h = r[:, x0 - a_:x0 - b_].mean(1), r[:, x1 + b_:x1 + a_].mean(1); t = np.linspace(0, 1, x1 - x0)[None, :, None]
        r[:, x0:x1] = l[:, None] * (1 - t) + h[:, None] * t
    return r
def move(a, bare_from, bare_to, out, cx, tx, w, y0, y1):
    """Part + its shadow = what differs from the bare metal; faded at the edge of the patch."""
    s, d = slice((cx - w) * K, (cx + w) * K), slice((tx - w) * K, (tx + w) * K); n = 2 * w * K
    e = np.clip(np.minimum(np.arange(n), np.arange(n)[::-1]) / (10 * F), 0, 1)[None, :, None]
    q = a[y0:y1, s] - bare_from[:, s]; part = np.clip(gaussian_filter(np.abs(q).max(-1), 4 * F) / 4 - .75, 0, 1)[..., None]   # metal grain stays behind
    out[y0:y1, d] += q * e * part
for name, dst in (('panel_off', 'panel'), ('panel_on', 'panel_on')):
    a = np.asarray(Image.open(f'{S}/{name}.png').convert('RGB')).astype(float); o = a.copy()
    y0, y1 = 282 * K, 374 * K; bare = clean(a, y0, y1, [((x - (30 if x == 443 else 47)) * K, (x + (30 if x == 443 else 47)) * K) for x in sorted(KNOBS_FROM + (443,))])
    o[y0:y1] = bare
    for f, t in zip(KNOBS_FROM, KNOBS_TO): move(a, bare, bare, o, f, t, 46, y0, y1)
    y0, y1 = 122 * K, 244 * K; b = clean(a, y0, y1, [(781 * K, 1077 * K)]); o[y0:y1, 779 * K:1080 * K] = b[:, 779 * K:1080 * K]
    loc = clean(a, y0, y1, [(945 * K, 1062 * K)])
    for f, t in zip(SW_FROM, SW_TO): move(a, loc, b, o, f, t, 26, y0, y1)
    Image.fromarray(np.clip(o, 0, 255).astype(np.uint8)).save(f'{O}/{dst}.jpg', quality=92, subsampling=0); print(dst, os.path.getsize(f'{O}/{dst}.jpg') // 1000, 'kB')
