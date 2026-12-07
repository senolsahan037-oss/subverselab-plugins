"""TABAN 2 panel sketch v1 (owner 5 Dec 2026: "bu panelden vazgeçelim, daha güzel bir panel yapalım").
A proposal, not the product: nothing here is in the plug-in code until the owner says yes.

Idea: the ride IS a motorised fader (late-80s console automation, drawn as new): the big fader moves by itself to the gain
TABAN applies now. LIFT and CUT are two gold end stops on its track (drag them). TARGET is a gold arrow on the level meter:
the OUT bar is seen to settle at the arrow. SPEED and OUTPUT knobs and a VFD read-out on the right.
Shown state: a loud phrase, ride at -5.0 dB (cutting), pointer resting on CUT's stop.
Run: python3 tools/panel_sketch_v1.py -> docs/panel_sketch_v1.png
"""
import math, os, random
from PIL import Image, ImageDraw, ImageFont, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE)
PANEL, PANEL_DEEP = (3, 55, 51), (2, 37, 35)
INK, MUTED, GOLD, LAMP = (242, 239, 231), (143, 170, 165), (197, 160, 89), (246, 213, 142)
LED, LED_OFF, GLASS = (255, 64, 40), (70, 14, 10), (6, 10, 9)

S = 2; W, H = 760 * S, 500 * S
F = os.path.join(ROOT, "Assets", "Fonts")
def font(n, px): return ImageFont.truetype(os.path.join(F, n), int(px * S))
BOLD, REG, MONO = "texgyreherosbold.otf", "texgyreherosregular.otf", "DejaVuSansMonoBold.ttf"
for cand in os.listdir(F):
    lc = cand.lower()
    if "bold" in lc and "heros" in lc: BOLD = cand
    elif "regular" in lc and "heros" in lc: REG = cand
    elif "mono" in lc: MONO = cand

img = Image.new("RGB", (W, H), PANEL)
d = ImageDraw.Draw(img)
def r(*v): return [x * S for x in v]
def T(x, y, s, f, c, a="la", track=0):
    if track == 0: d.text((x * S, y * S), s, font=f, fill=c, anchor=a); return
    w = sum(d.textlength(ch, font=f) for ch in s) + track * S * (len(s) - 1)
    x0 = x * S - (w / 2 if a[0] == "m" else w if a[0] == "r" else 0)
    for ch in s:
        d.text((x0, y * S), ch, font=f, fill=c, anchor="l" + a[1]); x0 += d.textlength(ch, font=f) + track * S
def mix(a, b, t): return tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(3))

# Plate: vertical gradient + brushed lines.
for y in range(H):
    d.line([(0, y), (W, y)], fill=mix(PANEL, PANEL_DEEP, y / H))
rng = random.Random(83)
for _ in range(2400):
    x = rng.random() * W; y = rng.randrange(H); ln = 60 + rng.random() * 500
    c = (255, 255, 255) if rng.random() < 0.5 else (0, 0, 0)
    d.line([(x, y), (x + ln, y)], fill=mix(mix(PANEL, PANEL_DEEP, y / H), c, 0.03 + rng.random() * 0.03))
for x in (40, 720):
    d.line(r(x, 0, x, 500), fill=(1, 30, 28), width=2); d.line(r(x + 1.5, 0, x + 1.5, 500), fill=(40, 85, 80), width=1)
def screw(cx, cy, rad=7):
    d.ellipse(r(cx - rad + 1, cy - rad + 2, cx + rad + 1, cy + rad + 2), fill=(1, 20, 18))
    d.ellipse(r(cx - rad, cy - rad, cx + rad, cy + rad), fill=(190, 192, 188), outline=(90, 94, 92))
    for a in (45, 135):
        dx, dy = math.cos(math.radians(a)) * rad * .62, math.sin(math.radians(a)) * rad * .62
        d.line(r(cx - dx, cy - dy, cx + dx, cy + dy), fill=(40, 42, 41), width=2 * S)
for x in (20, 740):
    for y in (34, 466): screw(x, y)

def groove(y, x0=60, x1=700):
    d.line(r(x0, y, x1, y), fill=(1, 25, 23), width=S); d.line(r(x0, y + 1.2, x1, y + 1.2), fill=(45, 90, 85), width=1)
def bracket(x0, x1, y, title):
    f = font(BOLD, 10.5); tw = sum(d.textlength(c, font=f) for c in title) / S + 3 * (len(title) - 1); cx = (x0 + x1) / 2
    d.line(r(x0, y, cx - tw / 2 - 10, y), fill=INK, width=S); d.line(r(cx + tw / 2 + 10, y, x1, y), fill=INK, width=S)
    d.line(r(x0, y, x0, y + 7), fill=INK, width=S); d.line(r(x1, y, x1, y + 7), fill=INK, width=S)
    T(cx, y, title, f, INK, "mm", 3)

# Name: squared extended letters (as the family), no model line.
def name(x, y, h):
    w, t, gap = 1.34 * h, 0.19 * h, 0.30 * h
    def seg(pts): d.line([(px * S, py * S) for px, py in pts], fill=INK, width=int(t * S), joint="curve")
    cx = x
    for ch in "TABAN":
        L, R, Tt, B, M = cx + t / 2, cx + w - t / 2, y + t / 2, y + h - t / 2, y + h / 2
        if ch == "T": seg([(L - t / 2, Tt), (R + t / 2, Tt)]); seg([((L + R) / 2, Tt), ((L + R) / 2, B + t / 2)])
        if ch == "A": seg([(L, B + t / 2), (L, Tt), (R, Tt), (R, B + t / 2)]); seg([(L, M + h * .06), (R, M + h * .06)])
        if ch == "B":
            seg([(L, Tt), (R - w * .1, Tt), (R - w * .1, M), (L, M)]); seg([(L, M), (R, M), (R, B), (L, B)]); seg([(L, Tt - t / 2), (L, B + t / 2)])
        if ch == "N": seg([(L, B + t / 2), (L, Tt - t / 2)]); seg([(R, Tt - t / 2), (R, B + t / 2)]); seg([(L, Tt), (R, B)])
        cx += w + gap
name(70, 32, 30)
T(72, 84, "TWO-WAY LEVELLER", font(BOLD, 9.5), INK, "lm", 3)

# Help key + IN switch, top right.
d.ellipse(r(590, 50, 612, 72), fill=(200, 202, 198), outline=(90, 94, 92)); T(601, 61, "?", font(BOLD, 11), PANEL, "mm")
T(601, 84, "HELP", font(BOLD, 7.5), INK, "mm", 1.2)
d.ellipse(r(662, 62, 682, 82), fill=(190, 192, 188)); d.ellipse(r(666, 66, 678, 78), fill=(40, 43, 42))
d.polygon(r(669, 72, 675, 72, 674, 50, 670, 50), fill=(210, 212, 208)); d.ellipse(r(667.5, 45.5, 676.5, 54.5), fill=(240, 240, 236))
T(690, 50, "ON", font(BOLD, 7.5), INK, "lm", 1); T(690, 94, "OFF", font(BOLD, 7.5), INK, "lm", 1)
T(672, 108, "IN", font(BOLD, 10), INK, "mm", 3)
groove(124)

# ---------------- RIDE: the motor fader ----------------
bracket(72, 300, 146, "RIDE")
TOP, BOT = 172, 384                    # track, +24 .. -24 dB
def ry(db): return TOP + (24 - db) / 48 * (BOT - TOP)
TX = 196
lift, cut, gain = 12.0, 12.0, -5.0
# allowed window between the stops, faintly lit
d.rounded_rectangle(r(TX - 22, ry(lift), TX + 22, ry(-cut)), radius=4 * S, fill=mix(PANEL, GOLD, 0.10))
for db in range(-24, 25, 3):
    y = ry(db); major = db % 12 == 0
    ln = 9 if major else 5
    d.line(r(TX - 34 - ln, y, TX - 34, y), fill=INK if major else MUTED, width=S)
    d.line(r(TX + 34, y, TX + 34 + ln, y), fill=INK if major else MUTED, width=S)
    if major:
        s = "0" if db == 0 else (f"+{db}" if db > 0 else f"−{-db}")
        T(TX - 48, y, s, font(BOLD, 8.5), INK, "rm")
T(TX - 48, TOP - 14, "LIFT", font(BOLD, 7), MUTED, "rm", 1); T(TX - 48, BOT + 14, "CUT", font(BOLD, 7), MUTED, "rm", 1)
d.rounded_rectangle(r(TX - 5, TOP - 6, TX + 5, BOT + 6), radius=4 * S, fill=(6, 9, 8), outline=(0, 0, 0))
# gold end stops (draggable), with values
def stop(db, label, below, hover=False):
    y = ry(db)
    col = LAMP if hover else GOLD
    for sx in (-1, 1):
        x0 = TX + sx * 14; x1 = TX + sx * 30
        d.polygon(r(x0, y, x1, y - 6 if not below else y + 6, x1, y), fill=col) if False else None
        d.rectangle(r(min(x0, x1), y - 1.6, max(x0, x1), y + 1.6), fill=col)
        d.rectangle(r(min(x0, x1) if sx < 0 else x1 - 5, (y - 7) if not below else y, (min(x0, x1) + 5) if sx < 0 else x1, y if not below else (y + 7)), fill=col)
    T(TX + 48, y, label, font(BOLD, 8.5), col, "lm", 1)
stop(lift, "LIFT 12.0", False)
stop(-cut, "CUT 12.0", True, hover=True)
# the motor fader cap, at the ride gain now
cy = ry(gain); cw, ch = 52, 30
sh = Image.new("RGBA", (W, H), (0, 0, 0, 0)); ImageDraw.Draw(sh).rounded_rectangle(r(TX - cw / 2 + 2, cy - ch / 2 + 5, TX + cw / 2 + 2, cy + ch / 2 + 5), radius=3 * S, fill=(0, 0, 0, 150))
img.paste(sh.filter(ImageFilter.GaussianBlur(4 * S)), (0, 0), sh.filter(ImageFilter.GaussianBlur(4 * S))); d = ImageDraw.Draw(img)
for i in range(int(ch * S)):
    t = i / (ch * S); d.line([((TX - cw / 2) * S, (cy - ch / 2) * S + i), ((TX + cw / 2) * S, (cy - ch / 2) * S + i)], fill=mix((236, 238, 234), (128, 133, 130), t))
for k in range(4):
    for yy in (cy - ch / 2 + 4 + k * 2.4, cy + ch / 2 - 5 - k * 2.4):
        d.line(r(TX - cw / 2 + 4, yy, TX + cw / 2 - 4, yy), fill=(90, 94, 92), width=1)
d.rectangle(r(TX - cw / 2 + 2, cy - 1.6, TX + cw / 2 - 2, cy + 1.6), fill=(0, 0, 0)); d.rectangle(r(TX - cw / 2 + 2, cy - .7, TX + cw / 2 - 2, cy + .7), fill=GOLD)
# motion hint: ghost trail (the fader is moving down)
for k, a in ((1, .18), (2, .10)):
    yy = cy - k * 9
    d.line(r(TX - cw / 2 + 6, yy - ch / 2, TX + cw / 2 - 6, yy - ch / 2), fill=mix(PANEL, INK, a), width=S)
T(TX + 20, BOT + 34, "MOVES BY ITSELF  ·  DRAG THE GOLD STOPS", font(REG, 7), MUTED, "mm", 1.2)

# ---------------- LEVEL: IN / OUT with the TARGET arrow ----------------
bracket(330, 470, 146, "LEVEL")
LT, LB = 172, 384
def ly(db): return LT + (0 - db) / 40 * (LB - LT)
IX, OX = 372, 412
for db in range(0, -41, -5):
    y = ly(db); major = db % 10 == 0
    d.line(r(IX - 10 - (5 if major else 3), y, IX - 10, y), fill=INK if major else MUTED, width=S)
    if major: T(IX - 20, y, "0" if db == 0 else f"−{-db}", font(BOLD, 8), INK, "rm")
for x, lvl, col, lab in ((IX, -11.0, MUTED, "IN"), (OX, -18.3, LAMP, "OUT")):
    d.rounded_rectangle(r(x - 5, LT - 3, x + 5, LB + 3), radius=3 * S, fill=(6, 9, 8))
    d.rectangle(r(x - 3.5, ly(lvl), x + 3.5, LB), fill=col)
    T(x, LB + 13, lab, font(BOLD, 7.5), col, "mm", 1)
ty = ly(-18.0)
d.polygon(r(OX + 10, ty, OX + 24, ty - 8, OX + 24, ty + 8), fill=GOLD)
d.rectangle(r(OX + 24, ty - 8, OX + 44, ty + 8), fill=GOLD)
d.line(r(IX - 6, ty, OX + 8, ty), fill=GOLD, width=S)
T(392, LB + 30, "TARGET", font(BOLD, 9), INK, "mm", 2.4)
d.rounded_rectangle(r(344, LB + 40, 440, LB + 60), radius=3 * S, fill=(4, 18, 16), outline=(0, 0, 0))
T(392, LB + 50, "−18.0 dBFS", font(MONO, 11), INK, "mm")

# ---------------- right: VFD read-out, SPEED, OUTPUT ----------------
bracket(500, 700, 146, "GAIN  ·  SPEED")
vfd = (510, 170, 690, 230)
d.rounded_rectangle(r(vfd[0] - 3, vfd[1] - 3, vfd[2] + 3, vfd[3] + 3), radius=6 * S, fill=(8, 10, 9))
d.rounded_rectangle(r(*vfd), radius=4 * S, fill=(10, 16, 15))
for gx in range(vfd[0] + 4, vfd[2] - 2, 3):           # VFD mesh
    d.line(r(gx, vfd[1] + 2, gx, vfd[3] - 2), fill=(14, 22, 21), width=1)
glow = Image.new("RGBA", (W, H), (0, 0, 0, 0)); gd = ImageDraw.Draw(glow)
gd.text((600 * S, 194 * S), "−5.0 dB", font=font(MONO, 24), fill=LAMP + (255,), anchor="mm")
gd.text((600 * S, 218 * S), "▼  RIDING DOWN", font=font(MONO, 9), fill=LAMP + (255,), anchor="mm")
img.paste(glow.filter(ImageFilter.GaussianBlur(3 * S)), (0, 0), glow.filter(ImageFilter.GaussianBlur(3 * S)))
img.paste(glow, (0, 0), glow); d = ImageDraw.Draw(img)
lamps = (("LIFT", False, LAMP), ("CUT", True, LED), ("HOLD", False, (42, 157, 143)))
for i, (lab, on, col) in enumerate(lamps):
    x = 520 + i * 62; y = 248
    d.ellipse(r(x - 5, y - 5, x + 5, y + 5), fill=(12, 14, 13))
    d.ellipse(r(x - 3.5, y - 3.5, x + 3.5, y + 3.5), fill=col if on else mix(col, (0, 0, 0), .75))
    T(x + 10, y, lab, font(BOLD, 7.5), INK if on else MUTED, "lm", 1.4)

def knob(cx, cy, rad, frac, label, marks, value):
    T(cx, cy - rad - 16, label, font(BOLD, 9.5), INK, "mm", 2.4)
    for i in range(5):
        a = math.radians(-135 + 67.5 * i - 90)
        d.line(r(cx + math.cos(a) * rad * 1.1, cy + math.sin(a) * rad * 1.1, cx + math.cos(a) * rad * (1.3 if i % 2 == 0 else 1.2), cy + math.sin(a) * rad * (1.3 if i % 2 == 0 else 1.2)), fill=INK, width=S)
    for i, m in ((0, marks[0]), (4, marks[1])):
        a = math.radians(-135 + 67.5 * i - 90)
        T(cx + math.cos(a) * rad * 1.62, cy + math.sin(a) * rad * 1.62, m, font(BOLD, 7.5), INK, "mm")
    d.ellipse(r(cx - rad + 2, cy - rad + 4, cx + rad + 2, cy + rad + 4), fill=(1, 18, 16))
    d.ellipse(r(cx - rad, cy - rad, cx + rad, cy + rad), fill=(25, 29, 27))
    cr = rad * .74
    for i in range(int(cr * 2 * S)):
        t = i / (cr * 2 * S); yy = (cy - cr) * S + i; half = math.sqrt(max(0, (cr * S) ** 2 - (yy - cy * S) ** 2))
        d.line([(cx * S - half, yy), (cx * S + half, yy)], fill=mix((222, 223, 218), (110, 116, 113), t))
    a = math.radians(-135 + 270 * frac - 90)
    d.line(r(cx + math.cos(a) * cr * .28, cy + math.sin(a) * cr * .28, cx + math.cos(a) * rad * .97, cy + math.sin(a) * rad * .97), fill=GOLD, width=2 * S)
    d.rounded_rectangle(r(cx - 42, cy + rad + 12, cx + 42, cy + rad + 34), radius=3 * S, fill=(4, 18, 16), outline=(0, 0, 0))
    T(cx, cy + rad + 23, value, font(MONO, 10.5), INK, "mm")
knob(552, 330, 27, 0.55, "SPEED", ("20", "2s"), "250 ms")
knob(648, 330, 27, 0.5, "OUTPUT", ("−12", "+12"), "0.0 dB")

# ---------------- foot: hover line, icon ----------------
groove(448)
T(72, 474, "CUT 12.0 dB  ·  the most a loud passage is lowered; drag the stop, 0 = never cuts", font(REG, 8.5), INK, "lm", 0.6)
mark = Image.open(os.path.join(ROOT, "Assets", "mark_cream.png")).convert("RGBA")
mh = 20; mark = mark.resize((int(mh * mark.width / mark.height * S), mh * S), Image.LANCZOS)
img.paste(mark, (int((694 - mark.width / S) * S), int(464 * S)), mark)

out = os.path.join(ROOT, "docs", "panel_sketch_v1.png"); img.save(out); print("wrote", out, img.size)
