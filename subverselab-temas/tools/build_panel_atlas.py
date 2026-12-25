#!/usr/bin/env python3
"""Cuts what the plug-in carries out of the layers tools/render_panel.sh made:
Assets/panel_base.jpg (all that stands still), panel_keys.jpg (the keys held down), panel_parts.png (all that moves or lights up),
panel_brows.jpg (the forehead with the brows in every position, one below the other), panel_eyes.jpg (what the five lit eyes throw on each of them), at 2 pixels per panel unit,
and Source/PanelParts.h (where each part sits).
A layer that is not in the folder keeps what was cut from it before, so after a change only what it touches has to be rendered again.
What glows is not a picture but a map (panel_eyes.jpg, and the alpha channel in panel_parts.png): how hot each pixel is at full fire. The plug-in turns it into light, dark red to white, at any level.
    python3 tools/build_panel_atlas.py <folder with the layers>"""
import os
import re
import sys

import numpy as np
from PIL import Image, ImageFilter

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, 'blender'))
import layout as L   # noqa: E402

SRC, ROOT = sys.argv[1], os.path.join(HERE, '..')
S = 2


def layer(name, i=0):
    """One rendered box as floats (h, w, 4) and its place on the panel."""
    box = L.LAYERS[name][i]
    im = Image.open(f'{SRC}/{name}_{i}.png').convert('RGBA')
    want = ((box[2] - box[0]) * S, (box[3] - box[1]) * S)
    assert im.width == want[0] and im.height - want[1] in (0, 1), (name, im.size, want)      # Blender rounds the border down: a row too many stands below
    return np.asarray(im.crop((0, 0, *want))).astype(np.float32) / 255, box


def have(*names):
    """Whether these layers were rendered."""
    return all(os.path.exists(f'{SRC}/{n}_{len(L.LAYERS[n]) - 1}.png') for n in names)


OLD = open(f'{ROOT}/Source/PanelParts.h').read()
SHEET = np.asarray(Image.open(f'{ROOT}/Assets/panel_parts.png').convert('RGBA')).astype(np.float32) / 255


def keep(*names):
    """These parts as they are in the plug-in now."""
    for name in names:
        found = re.search(rf'constexpr Part {name}(\[\d+\])? (.*);', OLD)
        for i, v in enumerate(re.findall(r'\{ ([-\d., ]+) \}', found[2])):
            x, y, w, h, ax, ay = (float(n) for n in v.split(','))
            parts[f'{name}[{i}]' if found[1] else name] = (SHEET[int(ay):int(ay + h * S), int(ax):int(ax + w * S)].copy(), x, y)
    print('kept:', *names)


def base():
    whole, n = np.zeros((L.H * S, L.W * S, 3), np.float32), 4
    for i in range(n):
        im = np.asarray(Image.open(f'{SRC}/base_band{i}.png').convert('RGB')).astype(np.float32) / 255
        y0, y1 = L.H * i // n, L.H * (i + 1) // n
        top = max(0, y0 - 12)
        im = np.concatenate([im[:1]] * ((min(L.H, y1 + 12) - top) * S - len(im)) + [im])          # and a row too few is missing above
        whole[y0 * S:y1 * S] = im[(y0 - top) * S:(y1 - top) * S]
    return whole


def turned(a):
    """The dark a knob leaves on the plate has the shape of its rim in one position. Averaged over one step of the rim it fits every position."""
    for x, y, d in L.KNOBS.values():
        m, n = d // 2 + 4, 16
        x0, y0 = int((x - m) * S), int((y - m) * S)
        X, Y = np.meshgrid(np.arange(2 * m * S) + x0, np.arange(2 * m * S) + y0)
        cx, cy = x * S - 0.5, y * S - 0.5
        r = np.hypot(X - cx, Y - cy) / S
        out = np.zeros((*X.shape, 3), np.float32)
        for k in range(n):
            t = np.radians(15 if d == 144 else 30) * ((k + 0.5) / n - 0.5)
            u, v = cx + (X - cx) * np.cos(t) - (Y - cy) * np.sin(t), cy + (X - cx) * np.sin(t) + (Y - cy) * np.cos(t)
            iu, iv = np.floor(u).astype(int), np.floor(v).astype(int)
            fu, fv = (u - iu)[..., None], (v - iv)[..., None]
            out += ((a[iv, iu] * (1 - fu) + a[iv, iu + 1] * fu) * (1 - fv) + (a[iv + 1, iu] * (1 - fu) + a[iv + 1, iu + 1] * fu) * fv) / n
        w = (1 - step(r, d / 2, d / 2 + 2.5))[..., None]
        a[y0:y0 + X.shape[0], x0:x0 + X.shape[1]] = out * w + a[y0:y0 + X.shape[0], x0:x0 + X.shape[1]] * (1 - w)
    return a


parts, strips = {}, {}

RAMP = np.array(L.HEAT, np.float32)
LUM = np.array([.2126, .7152, .0722], np.float32)


def heat_map(hot, cold=None, alpha=1.0):
    """How hot a pixel is: the step of L.HEAT that is as bright as the light the hot picture has more than the cold one (all of its light without a cold one)."""
    e = hot[..., :3] if cold is None else np.clip((hot[..., :3] - cold[..., :3]) / (1.001 - cold[..., :3]), 0, 1)
    bright = np.clip(e @ LUM - 0.012, 0, 1) / 0.988
    t = np.interp(bright, RAMP[:, 1:] @ LUM, RAMP[:, 0])
    glows = np.maximum(step(e[..., 0] - e[..., 2], 0.04, 0.16), step(bright, 0.6, 0.8))      # red light, or white-hot: grey is only a reflection
    q = np.zeros((*t.shape, 4), np.float32)
    q[..., 3] = t * glows * alpha
    q[..., 3][q[..., 3] < 0.012] = 0
    return q


def cut(a, box, x0, y0, x1, y1):
    return a[int((y0 - box[1]) * S):int((y1 - box[1]) * S), int((x0 - box[0]) * S):int((x1 - box[0]) * S)].copy()


def grid(x0, y0, x1, y1):
    """Panel coordinates of the pixels of a box."""
    return np.meshgrid(x0 + (np.arange(int((x1 - x0) * S)) + 0.5) / S, y0 + (np.arange(int((y1 - y0) * S)) + 0.5) / S)


def step(v, a, b):
    t = np.clip((v - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


NEW_BASE = all(os.path.exists(f'{SRC}/base_band{i}.png') for i in range(4))
BASE = turned(base()) if NEW_BASE else np.asarray(Image.open(f'{ROOT}/Assets/panel_base.jpg').convert('RGB')).astype(np.float32) / 255


def add(name, rgba, x, y):
    """Trimmed to what can be seen, on whole panel units."""
    a = rgba[..., 3] > 0.004
    ys, xs = np.where(a.any(1))[0], np.where(a.any(0))[0]
    y0, y1, x0, x1 = ys[0] // S * S, -(-(ys[-1] + 1) // S) * S, xs[0] // S * S, -(-(xs[-1] + 1) // S) * S
    q = rgba[y0:y1, x0:x1].copy()
    q[..., :3][q[..., 3] <= 0.004] = 0
    parts[name] = (q, x + x0 / S, y + y0 / S)


# the forehead in every pose of the brows with the case beside it, and the light of the eyes on it; they run out into what lies round them
brows, eyes = [], []
if have('brows', 'browslit', 'browside'):
    if not NEW_BASE:        # the furious brows as they are now
        for name in ('browside', 'brows'):
            a, box = layer(name)
            X, Y = grid(*box)
            w = (1 - step(Y, box[3] - 12, box[3] - 1)) * (step(X, box[0], box[0] + 4) if name == 'brows' else 1 - step(X, box[2] - 8, box[2] - 1))
            y0, x0 = box[1] * S, box[0] * S
            at = BASE[y0:y0 + X.shape[0], x0:x0 + X.shape[1]]
            at[:] = at * (1 - w[..., None]) + a[..., :3] * w[..., None]
    X, Y = grid(L.BROW_STRIP[0], L.BROW_STRIP[1], L.SIDE_STRIP[2], L.BROW_STRIP[3])
    under = cut(BASE, (0, 0), L.BROW_STRIP[0], L.BROW_STRIP[1], L.SIDE_STRIP[2], L.BROW_STRIP[3])
    end = np.maximum(step(Y, L.BROW_STRIP[3] - 12, L.BROW_STRIP[3] - 1), step(X, L.SIDE_STRIP[2] - 8, L.SIDE_STRIP[2] - 1))[..., None]
    for k in range(len(L.BROWS)):
        a, box = layer('brows', k)
        q = np.concatenate([cut(a, box, *L.BROW_STRIP), cut(*layer('browside', k), *L.SIDE_STRIP)], 1)[..., :3]
        brows.append(q * (1 - end) + under * end)
        eyes.append(cut(heat_map(layer('browslit', k)[0], a), box, *L.BROW_STRIP)[..., 3] * (1 - end[:, :(L.BROW_STRIP[2] - L.BROW_STRIP[0]) * S, 0]))

# the lids, shut
for i, (x, y, r) in enumerate(L.EYES if have('shut') else ()):
    a, box = layer('shut')
    m = int(r * 1.04) + 2
    b = (max(box[0], x - m), max(box[1], y - m), min(box[2], x + m), min(box[3], y + m))
    q = cut(a, box, *b)
    X, Y = grid(*b)
    q[..., 3] = 1 - step(np.hypot(X - x, Y - y), r * 1.0, r * 1.03)
    add(f'eyeLid[{i}]', q, b[0], b[1])
if not have('shut'):
    keep('eyeLid')

# the fire in the throat; the lip and the upper teeth, and what the fire lights of them; every tooth red-hot by itself
if have('heat') and NEW_BASE:
    a, box = layer('heat')
    add('fire', heat_map(a, cut(BASE, (0, 0), *box)), box[0], box[1])
else:
    keep('fire')
if have('mouth', 'mouthheat'):
    cold, box = layer('mouth')
    add('lip', cold, box[0], box[1])
    add('lipHeat', heat_map(layer('mouthheat')[0], cold, cold[..., 3]), box[0], box[1])
else:
    keep('lip', 'lipHeat')


def teeth(name, src, xs, y0, y1, shift):
    if not have(src):
        return keep(name)
    a, box = layer(src)
    a = heat_map(a, None, a[..., 3])
    for i, x in enumerate(xs):
        gaps = [abs(x - o) for o in xs if o != x]
        half = min(gaps) / 2 if gaps else 26
        b = (int(max(box[0], x - 38)), y0, int(min(box[2], x + 38)), y1)
        q = cut(a, box, *b)
        X, Y = grid(*b)
        w = np.ones_like(X)
        for o in xs:
            if o != x and abs(o - x) < 70:      # shares the ground between two teeth with its neighbour
                w *= 1 - step((X - x) * np.sign(o - x), abs(o - x) / 2 - 5, abs(o - x) / 2 + 5)
        q[..., 3] *= w * step(Y, y0, y0 + 6) * (1 - step(Y, y1 - 6, y1))
        q[..., 3][q[..., 3] < 0.01] = 0
        add(f'{name}[{i}]', q, b[0], b[1] - shift)


up = sorted([600 + s * d for d, _ in L.UPPER for s in (-1, 1)])
low = sorted([600 + s * d for d, _ in L.LOWER for s in (-1, 1)])
teeth('toothUp', 'mouthteeth', up, L.MOUTH_BOX[1], L.MOUTH_BOX[3], 0)

# the jaw, moved back to where it stands when the mouth is shut
d = L.JAW_DRAWN
if have('jaw', 'jawheat'):
    jaw, box = layer('jaw')
    add('jaw', jaw, box[0], box[1] - d)
    add('jawHeat', heat_map(layer('jawheat')[0], jaw, jaw[..., 3]), box[0], box[1] - d)
    pad = 24
    A = np.pad(jaw[..., 3], pad * S)
    blur = np.asarray(Image.fromarray((A * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(11))).astype(np.float32) / 255
    shadow = np.zeros((*A.shape, 4), np.float32)
    shadow[..., 3] = np.clip(blur * 0.80, 0, 1) * np.clip((np.arange(A.shape[0])[:, None] / A.shape[0] - 0.35) * 5, 0, 1)      # below the teeth only: the throat has its own dark
    add('jawShadow', shadow, box[0] - pad + 5, box[1] - d - pad + 9)
else:
    keep('jaw', 'jawHeat', 'jawShadow')
teeth('toothLow', 'jawteeth', low, L.JAW_BOX[1], 268 + d + 14, d)
if have('rods'):
    for i in (0, 1):
        a, b = layer('rods', i)
        add(f'rod[{i}]', a, b[0], b[1] - d)
else:
    keep('rod')


# a plug in every socket: what differs from the empty panel
def matte(q, b, lo=0.012, hi=0.07):
    e = np.abs(q[..., :3] - cut(BASE, (0, 0), *b)).max(-1)
    m = Image.fromarray((step(e, lo, hi) * 255).astype(np.uint8)).filter(ImageFilter.MaxFilter(5)).filter(ImageFilter.GaussianBlur(1.2))
    return np.asarray(m).astype(np.float32) / 255


for i, (x, y, w, h) in enumerate(L.SLOTS if have('plugs') and NEW_BASE else ()):
    a, box = layer('plugs')
    b = (max(box[0], x - 12), box[1], min(box[2], x + 124), min(box[3], y + h + 6))
    q = cut(a, box, *b)
    X, _ = grid(*b)
    q[..., 3] = matte(q, b) * step(X, b[0], b[0] + 8) * (1 - step(X, b[2] - 34, b[2] - 2))      # its shadow runs out to the right
    add(f'plug[{i}]', q, b[0], b[1])
if not any(k.startswith('plug') for k in parts):
    keep('plug')

# buttons held down, whole boxes
for name, (x, y, w, h) in L.BUTTONS.items():
    if not have('down'):
        keep(f'{name}Down')
        continue
    for i, box in enumerate(L.LAYERS['down']):
        if box[0] <= x - 5 and box[2] >= x + w + 5 and box[1] <= y - 5 and box[3] >= y + h + 5:
            add(f'{name}Down', cut(layer('down', i)[0], box, x - 4, y - 4, x + w + 4, y + h + 4), x - 4, y - 4)
for name, (x, y) in L.LAMPS.items():
    if not (have('lamps') and NEW_BASE):
        keep(f'{name}Lit')
        continue
    a, box = layer('lamps')
    b = (x - 28, box[1], x + 28, box[3])
    q = cut(heat_map(a, cut(BASE, (0, 0), *box)), box, *b)
    X, Y = grid(*b)
    q[..., 3] *= 1 - step(np.hypot(X - x, Y - y), 15, 27)
    add(f'{name}Lit', q, b[0], b[1])
if os.path.exists(f'{SRC}/bat_{len(L.LEVER) - 1}.png'):
    for i in range(len(L.LEVER)):
        im = np.asarray(Image.open(f'{SRC}/bat_{i}.png').convert('RGBA')).astype(np.float32) / 255
        add(f'bat[{i}]', im, -18, -30)
else:
    keep('bat')

# the knobs, step by step
for d_, n, tag in ((84, 10, ''), (58, 10, ''), (50, 10, ''), (144, 8, ''), (144, 8, 'hot')):
    if os.path.exists(f'{SRC}/knob144hot_7.png'):
        f = [np.asarray(Image.open(f'{SRC}/knob{d_}{tag}_{i}.png').convert('RGBA')).astype(np.float32) / 255 for i in range(n)]
        if tag:
            f = [heat_map(q, None, q[..., 3]) for q in f]
    else:
        size, corners = re.search(rf'constexpr int knob{d_}{tag}Size = (\d+);\s+constexpr Frame knob{d_}{tag}\[\d+\] (.*);', OLD).groups()
        f = [SHEET[int(ay):int(ay) + int(size) * S, int(ax):int(ax) + int(size) * S].copy() for ax, ay in re.findall(r'\{ (\d+), (\d+) \}', corners)]
        print('kept:', f'knob{d_}{tag}', len(f))
    strips[f'knob{d_}{tag}'] = (f, d_)

# packing: shelves, 2 px apart
W = 2400
jobs = [(k, q) for k, (q, _, _) in parts.items()] + [(f'{k}#{i}', f) for k, (fs, _) in strips.items() for i, f in enumerate(fs)]
jobs.sort(key=lambda j: (-j[1].shape[0], j[0]))
x = y = row = 0
at = {}
for k, q in jobs:
    h, w = q.shape[:2]
    if x + w > W:
        x, y, row = 0, y + row + 2, 0
    at[k] = (x, y)
    x += w + 2
    x += x % 2
    row = max(row, h + h % 2)
sheet = np.zeros((y + row, W, 4), np.float32)
for k, q in jobs:
    ax, ay = at[k]
    sheet[ay:ay + q.shape[0], ax:ax + q.shape[1]] = q


def save(a, name, **kw):
    im = Image.fromarray((np.clip(a, 0, 1) * 255 + 0.5).astype(np.uint8))
    im.save(f'{ROOT}/Assets/{name}', **kw)
    print(name, im.size, os.path.getsize(f'{ROOT}/Assets/{name}') // 1024, 'KB')


save(sheet, 'panel_parts.png', optimize=True)
if NEW_BASE or brows:
    save(BASE, 'panel_base.jpg', quality=95, subsampling=0)
if brows:
    save(np.concatenate(brows), 'panel_brows.jpg', quality=92, subsampling=0)
    save(np.repeat(np.concatenate(eyes)[..., None], 3, -1), 'panel_eyes.jpg', quality=90)       # grey, but in three channels: a Mac would bend the tones of a real grey picture
if have('white', 'black'):
    save(np.concatenate([cut(*layer(n), *L.LAYERS['white'][0])[..., :3] for n in ('white', 'black')]), 'panel_keys.jpg', quality=93, subsampling=0)

# the header
num = lambda v: f'{v:g}'
box = lambda b: f'{{ {num(b[0])}, {num(b[1])}, {num(b[2] - b[0])}, {num(b[3] - b[1])} }}'
o = ['#pragma once', '// Written by tools/build_panel_atlas.py from tools/blender/layout.py and the rendered layers: do not edit.', '', 'namespace parts', '{',
     'struct Box { float x, y, w, h; };                    // panel units', 'struct Part { float x, y, w, h; int ax, ay; };       // its place on the panel, and its corner in panel_parts.png (2 pixels per unit)',
     'struct Spot { const char* id; int x, y, d; };        // centre and diameter', 'struct Eye { float x, y, r; };', 'struct Frame { int ax, ay; };', '']
names = {}
for k in parts:
    names.setdefault(k.split('[')[0], []).append(k)


def part(k):
    q, px, py = parts[k]
    return f'{{ {num(px)}, {num(py)}, {num(q.shape[1] / S)}, {num(q.shape[0] / S)}, {at[k][0]}, {at[k][1]} }}'


for n, ks in names.items():
    o.append(f'constexpr Part {n} {part(ks[0])};' if ks[0] == n else f'constexpr Part {n}[{len(ks)}] {{ ' + ', '.join(part(k) for k in ks) + ' };')
o += ['', f'constexpr float heat[{len(L.HEAT)}][4] {{ ' + ', '.join('{ ' + ', '.join(num(v) + ('f' if v % 1 else '') for v in h) + ' }' for h in L.HEAT) + ' };   // iron as it heats up: how hot, red, green, blue', '']
for k, (fs, d_) in strips.items():
    o.append(f'constexpr int {k}Size = {fs[0].shape[1] // S};   constexpr Frame {k}[{len(fs)}] {{ ' + ', '.join(f'{{ {at[f"{k}#{i}"][0]}, {at[f"{k}#{i}"][1]} }}' for i in range(len(fs))) + ' };')
o += ['', f'constexpr Spot knobs[{len(L.KNOBS)}] {{ ' + ', '.join(f'{{ "{k}", {x}, {y}, {d_} }}' for k, (x, y, d_) in L.KNOBS.items()) + ' };',
      f'constexpr Spot switches[{len(L.SWITCHES)}] {{ ' + ', '.join(f'{{ "{k}", {x}, {y}, 0 }}' for k, (x, y) in L.SWITCHES.items()) + ' };',
      f'constexpr Eye eyes[5] {{ ' + ', '.join(f'{{ {x}, {y}, {r} }}' for x, y, r in L.EYES) + ' };',
      f'constexpr float brow[{len(L.BROW)}][2] {{ ' + ', '.join(f'{{ {x}, {y} }}' for x, y in L.BROW) + f' }}, browPivot[2] {{ {L.BROW_PIVOT[0]}, {L.BROW_PIVOT[1]} }};   // lower edge of the right one when furious',
      f'constexpr int furious = 0, cheerful = {L.BROW_CHEERFUL}, gentle = {len(L.BROWS) - 1};',
      f'constexpr float browPose[{len(L.BROWS)}][4] {{ ' + ', '.join('{ ' + ', '.join(num(round(v, 3) + 0.0) + ('f' if round(v, 3) % 1 else '') for v in q) + ' }' for q in L.BROWS) + ' };   // degrees the inner end is raised, moved outwards, lifted, arched',
      f'constexpr float upperX[8] {{ ' + ', '.join(num(v) for v in up) + f' }}, lowerX[8] {{ ' + ', '.join(num(v) for v in low) + ' };',
      f'constexpr float upperTip[8] {{ ' + ', '.join(num(208 + (4 if abs(v - 600) > 150 else 0) + dict(L.UPPER)[abs(v - 600)]) for v in up) + ' };',
      f'constexpr float lowerTip[8] {{ ' + ', '.join(num((262 if abs(v - 600) > 200 else 264 if abs(v - 600) > 150 else 270) - dict(L.LOWER)[abs(v - 600)]) for v in low) + ' };   // mouth shut',
      f'constexpr float jawTravel = {L.JAW_TRAVEL}, lidSeam = {L.SEAM}f, lidLean = {L.LEAN}f;', '',
      f'constexpr Box face {box(L.FACE)}, brows {box(L.BROW_STRIP)}, beside {box(L.SIDE_STRIP)}, status {box(L.STATUS)}, screen {box(L.SCREEN)}, zones {box(L.ZONES)}, keys {box(L.KEYS)}, keysDown {box(L.LAYERS["white"][0])};',
      f'constexpr float keyWidth = {L.KEY_W}, blackWidth = {L.KEY_WIDE}f, blackLength = {L.KEY_LONG}f;',
      f'constexpr Box slots[4] {{ ' + ', '.join(f'{{ {x}, {y}, {w}, {h} }}' for x, y, w, h in L.SLOTS) + ' };',
      'constexpr Box ' + ', '.join(f'{k}Key {{ {x}, {y}, {w}, {h} }}' for k, (x, y, w, h) in L.BUTTONS.items()) + ';',
      'constexpr Spot ' + ', '.join(f'{k}Lamp {{ "{k}", {x}, {y}, 20 }}' for k, (x, y) in L.LAMPS.items()) + ';', '} // namespace parts', '']
open(f'{ROOT}/Source/PanelParts.h', 'w').write('\n'.join(o))
print(len(parts), 'parts,', sum(len(f) for f, _ in strips.values()), 'knob frames, sheet', sheet.shape[1], 'x', sheet.shape[0])
