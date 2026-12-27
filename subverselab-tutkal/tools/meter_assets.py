#!/usr/bin/env python3
"""Assets/Panel/meter.jpg (what lies behind the needle), meter_over.png (what lies in front of it: shade of the frame, the black shield, the glass),
screen_over.png (the same for the small screen). 3 px a panel unit. Light as in the 3D drawing of the panel: a long window above, a little from the left.
The screws and the black plastic are cut from that drawing (Assets/Panel/panel.jpg)."""
import os, sys
import numpy as np
from PIL import Image
from scipy.ndimage import gaussian_filter as G, map_coordinates
#   meter_assets.py [out dir] [px a unit for dial and screen = 3] [px a unit for the large tube = 2]   reads panel.jpg from the out dir; its own scale from its width
A = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'Assets', 'Panel'); S = int(sys.argv[2]) if len(sys.argv) > 2 else 3; ST = int(sys.argv[3]) if len(sys.argv) > 3 else 2
rng = np.random.default_rng(7)
P = np.asarray(Image.open(A + '/panel.jpg').convert('RGB')).astype(float) / 255; KP = P.shape[1] / 1120          # panel.jpg: px a panel unit
def grid(w, h): y, x = np.mgrid[0:h * S, 0:w * S]; return (x + .5) / S, (y + .5) / S
def rr(x, y, x0, y0, x1, y1, r):                                             # signed distance to a rounded rectangle, in units; < 0 inside
    qx, qy = np.abs(x - (x0 + x1) / 2) - (x1 - x0) / 2 + r, np.abs(y - (y0 + y1) / 2) - (y1 - y0) / 2 + r
    return np.hypot(np.maximum(qx, 0), np.maximum(qy, 0)) + np.minimum(np.maximum(qx, qy), 0) - r
cov = lambda d: np.clip(.5 - d * S, 0, 1)                                    # its antialiased mask
mix = lambda a, b, m: a * (1 - m[..., None]) + np.asarray(b) * m[..., None]
class Over:                                                                  # layers put on top of one another, kept as colour x alpha + alpha
    def __init__(s, w, h): s.c, s.a = np.zeros((h * S, w * S, 3)), np.zeros((h * S, w * S))
    def put(s, col, a): a = np.clip(a, 0, 1); s.c = s.c * (1 - a[..., None]) + np.asarray(col) * a[..., None]; s.a = s.a * (1 - a) + a
    def save(s, name):
        c = s.c / np.maximum(s.a, 1e-4)[..., None]; q = np.dstack([c, s.a]) * 255 + rng.uniform(-.5, .5, s.a.shape + (1,))   # a little dither: no bands
        Image.fromarray(np.clip(np.round(q), 0, 255).astype(np.uint8), 'RGBA').save(f'{A}/{name}.png', optimize=True)
def screw(size):                                                             # the panel's own screw, cut out round
    n = int(size * S); t = (np.arange(n) + .5) / n * 2 - 1; X, Y = np.meshgrid(t, t); cy, cx, r = 47.0 * KP, 18.0 * KP, 9.15 * KP
    im = np.dstack([map_coordinates(P[..., k], [cy + Y * r, cx + X * r], order=1) for k in range(3)]); return im, np.clip((1 - np.hypot(X, Y)) * n / 2, 0, 1)
def stamp(shape, im, m, cx, cy):
    c, a = np.zeros(shape + (3,)), np.zeros(shape); n = im.shape[0]; x, y = int(cx * S - n / 2), int(cy * S - n / 2); c[y:y + n, x:x + n] = im; a[y:y + n, x:x + n] = m; return c, a

# ---- the dial, 402 x 186
W, H = 402, 186; x, y = grid(W, H)
IN = (11, 12, W - 11, H + 30, 12)                                            # the card's opening; it runs on behind the shield
wall = np.zeros(x.shape + (3,)) + np.array([.030, .032, .031])
d = rr(x, y, *IN)                                                            # the walls of the well: the top one in the dark, the right one sees the window
wall += (np.clip((x - (W - 11)) / 11, 0, 1) * np.clip(y / 60, 0, 1) * .085)[..., None]
wall += (np.clip((11 - x) / 11, 0, 1) * np.clip(y / 90, 0, 1) * .030)[..., None]
wall += (np.exp(-((d - .6) / .55) ** 2) * np.where(y > 14, .16, .03) * (.5 + .5 * x / W))[..., None]                                # the lip round the card catches a line of light
# card: old cream paper, two bulbs behind the shield
paper = np.array([.955, .885, .735]); f = lambda s: (lambda n: n / n.std())(G(rng.standard_normal(x.shape), np.multiply(s, S / 3)))      # grain sizes written for 3 px a unit
tone = 1 + .010 * f(.7) + .008 * f(2.2) + .012 * f(60) + .006 * f((.6, 9))
lamp = sum(np.exp(-(np.hypot((x - cx) / 1.25, y - 176) / 92) ** 1.7) for cx in (92, W - 92)) + .40 * np.exp(-(np.hypot((x - W / 2) / 1.7, y - 150) / 90) ** 2)
light = .66 + .36 * np.clip(lamp, 0, 1.1); warm = np.clip(1 - lamp, 0, 1)
card = paper * (tone * light)[..., None] * (1 + warm[..., None] * np.array([.02, -.035, -.15]))
edge = np.exp(-np.maximum(-d, 0) / 9); card *= (1 - .30 * edge)[..., None] * (1 + edge[..., None] * np.array([0, -.03, -.10]))                                                # darker and browner to the edges
im, m = screw(9.5)
for cx in (27, W - 27):
    card *= (1 - .5 * np.exp(-((x - cx - 1.2) ** 2 + (y - 139.5) ** 2) / 26))[..., None]; c, a = stamp(x.shape, im * [1.0, .84, .56] * .92, m, cx, 138); card = mix(card, 0, a) + c * a[..., None]
out = mix(wall, 0, cov(d)) + card * cov(d)[..., None]
Image.fromarray(np.clip(out * 255 + rng.uniform(-.5, .5, out.shape), 0, 255).astype(np.uint8)).save(A + '/meter.jpg', quality=93, subsampling=0)

o = Over(W, H)
# the frame stands high over the card: a deep soft shade from above, a thinner one from the left
inside = cov(rr(x, y, 0, 0, W, H, 20)); hole = cov(d)
sh = lambda dx, dy, s: G(1 - np.roll(cov(rr(x, y, *IN)), (int(dy * S), int(dx * S)), (0, 1)), s * S, mode='nearest')
o.put((.05, .03, .01), (.55 * sh(3, 6, 4) + .26 * sh(6, 16, 11)) * hole)
# the shield: black moulded plastic with a hump over the pivot
top = 158 - 15 * np.exp(-((x - W / 2) / 34) ** 4); dy = top - y; body = cov(dy)
o.put((.04, .02, .01), .62 * G(cov(dy - 1.5), 3.2 * S) * (1 - body) * hole)
grain = .5 * f(.8) + .5 * f(1.6); base = .088 + .030 * np.clip(1 - (y - top) / 26, 0, 1) + .012 * (1 - x / W) + .0045 * grain
rim = np.exp(-((y - top - 1.1) / .8) ** 2); base = base + rim * (.36 * (.45 + .55 * np.exp(-((x - 150) / 150) ** 2)))
base -= .05 * np.exp(-((y - top - 3.4) / 1.4) ** 2)
o.put(np.dstack([base, base * 1.01, base * .99]), body * cov(rr(x, y, 1.5, 0, W - 1.5, H, 19)))
im, m = screw(15); cx, cy = W / 2, 163
o.put((0, 0, 0), .75 * np.exp(-(((x - cx - .8) ** 2 + (y - cy - 1.8) ** 2) / 72) ** 2)); c, a = stamp(x.shape, im, m, cx, cy); o.put(c, a)
# the glass, slightly domed: the window above lies in it as one bright, bent sheet with a glazing bar; a faint second one low right
u, v = (x - W / 2) / (W / 2), (y - H / 2) / (H / 2); low = -.10 - .26 * u ** 2 + .16 * u; sheet = np.clip((low - v) * 60, 0, 1) * np.clip((v + .93 - .05 * u ** 2) * 60, 0, 1)
side = np.clip((u + .93) * 90, 0, 1) * np.clip((.62 - .10 * v - u) * 90, 0, 1); bar = 1 - .75 * np.exp(-((u - .05 * v + .16) / .010) ** 2)
sheet = G(sheet * side * bar, .5 * S); o.put((1, .99, .96), sheet * (.105 + .10 * np.clip((low - v) / .9, 0, 1) ** 1.2 + .05 * np.exp(-((u + .75) / .3) ** 2)))
o.put((.90, .97, 1), .11 * np.exp(-((u - .84 + .22 * v) / .035) ** 2) * np.clip((v + .55) * 3, 0, 1) * np.clip((.6 - v) * 3, 0, 1))
g = rr(x, y, 0, 0, W, H, 20); o.put((1, 1, 1), .30 * np.exp(-((g + 1.7) / .7) ** 2) * np.clip(u * .6 + v * .8, 0, 1)); o.put((0, 0, 0), .70 * np.exp(-((g + .2) / 1.0) ** 2) + .30 * np.exp(np.minimum(g, 0) / 4))
dust = G((rng.random(x.shape) > .99994).astype(float), .8); o.put((1, 1, 1), .16 * dust / dust.max())
o.a *= inside; o.c *= inside[..., None]; o.save('meter_over')

# ---- the small screen, 254 x 70: a tube deep in its frame
W, H = 254, 70; x, y = grid(W, H); o = Over(W, H); g = rr(x, y, 0, 0, W, H, 5); q = rr(x, y, 5, 5, W - 5, H - 4, 5)
o.put((.028, .031, .030), 1 - cov(q)); o.put((1, 1, 1), .10 * np.exp(-((q - .3) / .5) ** 2) * np.clip((x / W + y / H) / 1.5, .15, 1)); o.put((.8, 1, .95), .07 * np.clip((x - W + 5) / 5, 0, 1))
sh = G(1 - np.roll(cov(q), (int(4 * S), int(2 * S)), (0, 1)), 3 * S, mode='nearest'); o.put((0, 0, 0), .75 * sh * cov(q)); o.put((0, 0, 0), .45 * np.exp(np.minimum(q, 0) / 7) * cov(q))
u, v = (x - W / 2) / (W / 2), (y - H / 2) / (H / 2); low = -.22 - .20 * u ** 2 + .22 * u; sheet = np.clip((low - v) * 26, 0, 1) * np.clip((v + .86) * 26, 0, 1) * np.clip((u + .95) * 120, 0, 1) * np.clip((.5 - .06 * v - u) * 120, 0, 1)
o.put((.88, 1, .97), G(sheet * (1 - .75 * np.exp(-((u + .22) / .008) ** 2)), .5 * S) * (.055 + .07 * np.clip((low - v) / .6, 0, 1)))
o.put((1, 1, 1), .22 * np.exp(-((q + 1.2) / .5) ** 2) * np.clip(u * .5 + v * .9 - .2, 0, 1)); o.put((0, 0, 0), .7 * np.exp(-((g + .2) / .8) ** 2)); inside = cov(g); o.a *= inside; o.c *= inside[..., None]; o.save('screen_over')
# ---- the large tube for the whole circuit, 1032 x 228 at 2 px: the panel's own drawn frame, its straight stretches made longer
W, H = 1032, 228; S = ST; x, y = grid(W, H); cov = lambda d: np.clip(.5 - d * S, 0, 1); o = Over(W, H)
def run(n, a, b, k):                                                         # n places to a source stretch a..b: the first and last k units as they are, the middle spread
    t = (np.arange(n * S) + .5) / S; return np.where(t < k, a + t, np.where(t > n - k, b - (n - t), a + k + (t - k) / (n - 2 * k) * (b - a - 2 * k)))
sx, sy = run(W, 340, 770, 40), run(H, 22, 236, 40); yy, xx = np.meshgrid(sy * KP - .5, sx * KP - .5, indexing='ij')
fr = np.dstack([map_coordinates(P[..., k], [yy, xx], order=1) for k in range(3)]); outer, inner = rr(x, y, 0, 0, W, H, 14), rr(x, y, 13, 13, W - 13, H - 13, 19); g = rr(x, y, 19, 19, W - 19, H - 18, 14)
o.put((.026, .029, .028), 1 - cov(g)); o.put((1, 1, 1), .10 * np.exp(-((g - .4) / .5) ** 2) * np.clip((x / W + y / H) / 1.5, .15, 1))
o.put((0, 0, 0), (.55 * G(1 - np.roll(cov(g), (6 * ST, 3 * ST), (0, 1)), 4.5 * ST, mode='nearest') + .30 * np.exp(np.minimum(g, 0) / 12)) * cov(g))
u, v = (x - W / 2) / (W / 2), (y - H / 2) / (H / 2); low = -.34 - .16 * u ** 2 + .14 * u; sheet = np.clip((low - v) * 60, 0, 1) * np.clip((v + .80) * 60, 0, 1) * np.clip((u + .955) * 300, 0, 1) * np.clip((.55 - .03 * v - u) * 300, 0, 1)
o.put((.88, 1, .97), G(sheet * (1 - .75 * np.exp(-((u + .20) / .004) ** 2)), ST / 2) * (.030 + .055 * np.clip((low - v) / .5, 0, 1))); o.put((1, 1, 1), .20 * np.exp(-((g + 1.4) / .6) ** 2) * np.clip(u * .5 + v * .9 - .2, 0, 1))
o.put(fr, 1 - cov(inner)); m = cov(outer); o.a *= m; o.c *= m[..., None]; o.save('tube_over')
for n in ('meter.jpg', 'meter_over.png', 'screen_over.png', 'tube_over.png'): print(n, os.path.getsize(f'{A}/{n}') // 1000, 'kB')
