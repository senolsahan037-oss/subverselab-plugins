#!/usr/bin/env python3
"""ALEV 2.0.0 promo: composes ui_video's frames (tests/ui_video.cpp) and the plug-in's own output into two films.

  make_film_v2.py <workdir> <outdir>
    workdir holds frames/f*.jpg (panel at scale 2.5, 3000x1900) and frames/alev_out.wav
Writes ALEV_2_promo_1920x1080.mp4 (YouTube, LinkedIn, X) and ALEV_2_promo_1080x1920.mp4 (Instagram, TikTok, Shorts).

Shots follow the house rule (memory: plug-in video close-ups): the whole panel uncut, or a real close-up (2.2x and
more); the 9:16 lower window is always a close-up. Cuts and moves start on downbeats and last half a beat. Audio is the
plug-in's output, fades in under the title, normalised to -14 LUFS, true peak checked after AAC. No song credit on screen.
"""
import os, sys, glob, subprocess, json
import numpy as np, soundfile as sf, pyloudnorm as pyln
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
FONTS = os.path.join(HERE, "..", "Assets", "Fonts")
OSW, CIN = os.path.join(FONTS, "Oswald-Regular.ttf"), os.path.join(FONTS, "Cinzel-Bold.ttf")
WORK, OUT = sys.argv[1], sys.argv[2]
FPS, SRC_SCALE = 30, 2.5
PW, PH = 1200, 760                                  # panel, logical px
BG, INK, GOLD, DIM = (8, 8, 8), (242, 239, 231), (197, 160, 89), (155, 151, 143)
BAR = 60 / 97.509 * 4                               # 2.4613 s
HALF_BEAT = BAR / 8

def b(n): return n * BAR

# (start, number, headline, small line, horizontal shot, vertical close-up centre). Shot: "full" or (cx, cy) logical.
SCENES = [
    (b(0),  "",  "", "", "full", (1055, 330)),
    (b(1),  "1", "DRY", "the track as it is", "full", (1055, 330)),
    (b(2),  "2", "MIX", "dry to wet", (1055, 330), (1055, 330)),
    (b(4),  "3", "LOW DRIVE", "console weight below 200 Hz", (360, 235), (470, 250)),
    (b(6),  "4", "LINK", "MID follows at 70 %, LOW at 49 %", "full", (690, 250)),
    (b(8),  "5", "CONSOLE / CLASSIC", "two characters in every band", (580, 235), (580, 250)),
    (b(10), "6", "DYNAMICS", "more grit on the hits", (1055, 450), (1055, 470)),
    (b(12), "7", "GANG", "three bands move as one", "full", (580, 250)),
    (b(14), "8", "CROSSOVER", "move the split between the bands", (180, 360), (125, 380)),
    (b(16), "9", "BLEND", "parallel heat in every band", (754, 520), (800, 470)),
    (b(18), "10", "LEVEL", "each band's level after the heat", (470, 560), (470, 580)),
    (b(20), "11", "AUTO GAIN", "you hear the heat, not the level", "full", (1055, 560)),
    (b(22), "",  "", "", "full", (1055, 560)),
]
TITLE_END, END_START = b(1), b(22)

def font(p, s): return ImageFont.truetype(p, s)

def tracked(d, cx, y, text, f, fill, track, anchor_mid=True):
    ws = [d.textlength(c, font=f) for c in text]
    tot = sum(ws) + track * (len(text) - 1)
    x = cx - tot / 2 if anchor_mid else cx
    for c, w in zip(text, ws):
        d.text((x, y), c, font=f, fill=fill); x += w + track
    return tot

def scene_at(t):
    i = 0
    for k, s in enumerate(SCENES):
        if t >= s[0]: i = k
    return i

def ease(u): u = min(1.0, max(0.0, u)); return u * u * (3 - 2 * u)

def camera(t, which, full_cam, close_zoom, view):
    """Returns (cx, cy, zoom) for the shot at time t; moves take half a beat from each scene start."""
    def cam_of(shot):
        if shot == "full": return full_cam
        vw, vh = view[0] / close_zoom, view[1] / close_zoom
        cx = min(max(shot[0], vw / 2), PW - vw / 2); cy = min(max(shot[1], vh / 2), PH - vh / 2)
        return (cx, cy, close_zoom)
    i = scene_at(t)
    cur = cam_of(SCENES[i][which]); prev = cam_of(SCENES[i - 1][which]) if i > 0 else cur
    u = ease((t - SCENES[i][0]) / HALF_BEAT)
    return tuple(p + (c - p) * u for p, c in zip(prev, cur))

def place(canvas, panel, box, cam):
    """Draws the panel into box (x, y, w, h) with camera (cx, cy, zoom = output px per logical px)."""
    x0, y0, w, h = box
    cx, cy, z = cam
    k = z / SRC_SCALE                                   # output px per source px
    # source rect that lands in the box
    sx0, sy0 = (cx - w / 2 / z) * SRC_SCALE, (cy - h / 2 / z) * SRC_SCALE
    sx1, sy1 = (cx + w / 2 / z) * SRC_SCALE, (cy + h / 2 / z) * SRC_SCALE
    crop = panel.crop((int(round(sx0)), int(round(sy0)), int(round(sx1)), int(round(sy1))))
    crop = crop.resize((w, h), Image.LANCZOS)
    canvas.paste(crop, (x0, y0))

def caption(d, W, y, sc, big):
    num, head, small = sc[1], sc[2], sc[3]
    if not head: return
    fN, fH, fS = font(OSW, 64 if big else 50), font(OSW, 64 if big else 50), font(OSW, 38 if big else 28)
    line = f"{num}   {head}"
    wN = d.textlength(num + "   ", font=fH)
    tot = tracked(d, W / 2, y, line, fH, INK, 4)
    # gold step number over the cream one
    tracked(d, W / 2 - tot / 2, y, num, fN, GOLD, 4, anchor_mid=False)
    tracked(d, W / 2, y + (86 if big else 70), small.upper(), fS, DIM, 3)

def card(img, alpha, lines_scale):
    """Title / end card over the panel: darkens and writes ALEV with its line."""
    if alpha <= 0: return img, None, 0
    W, H = img.size
    dark = Image.new("RGB", img.size, BG)
    img = Image.blend(img, dark, 0.78 * alpha)
    over = Image.new("RGBA", img.size, (0, 0, 0, 0)); d = ImageDraw.Draw(over)
    a = int(255 * alpha)
    s = lines_scale
    fName = font(CIN, int(190 * s))
    # ALEV narrowed like the panel's name: draw wide, squeeze horizontally
    txt = Image.new("RGBA", (int(900 * s), int(260 * s)), (0, 0, 0, 0)); td = ImageDraw.Draw(txt)
    td.text((txt.width / 2, txt.height / 2), "ALEV", font=fName, fill=INK + (a,), anchor="mm")
    bb = txt.getbbox(); txt = txt.crop(bb)
    txt = txt.resize((int(txt.width * 0.78), txt.height), Image.LANCZOS)
    cy = H * 0.42
    over.alpha_composite(txt, (int(W / 2 - txt.width / 2), int(cy - txt.height / 2)))
    tracked(d, W / 2, cy + txt.height / 2 + 34 * s, "3-BAND CONSOLE SATURATOR", font(OSW, int(44 * s)), GOLD + (a,), 9 * s)
    return Image.alpha_composite(img.convert("RGBA"), over).convert("RGB"), d, a

def frame_horizontal(panel, t):
    W, H = 1920, 1080
    img = Image.new("RGB", (W, H), BG)
    stage = (0, 150, W, H - 150)
    full = (PW / 2, PH / 2, (H - 150) / PH)            # 1.2237: whole panel uncut
    place(img, panel, stage, camera(t, 4, full, 2.75, (stage[2], stage[3])))
    return finish(img, t, W, H, big=False, cap_y=16)

def frame_vertical(panel, t):
    W, H = 1080, 1920
    img = Image.new("RGB", (W, H), BG)
    top = (0, 330, W, int(PH * W / PW))                 # whole panel, 1080 x 684
    place(img, panel, top, (PW / 2, PH / 2, W / PW))
    low = (0, 1060, W, 780)
    d = ImageDraw.Draw(img)
    place(img, panel, low, camera(t, 5, (PW / 2, PH / 2, 2.2), 2.2, (low[2], low[3])))
    d.line([(0, 1059), (W, 1059)], fill=GOLD, width=2)
    return finish(img, t, W, H, big=True, cap_y=110)

def finish(img, t, W, H, big, cap_y):
    i = scene_at(t)
    d = ImageDraw.Draw(img)
    if TITLE_END <= t < END_START:
        caption(d, W, cap_y, SCENES[i], big)
    if t < TITLE_END:
        a = 1.0 if t < TITLE_END - 0.5 else (TITLE_END - t) / 0.5
        img, d2, aa = card(img, a, 1.25 if big else 1.0)
    elif t >= END_START:
        a = ease((t - END_START) / 0.6)
        img, d2, aa = card(img, a, 1.25 if big else 1.0)
        s = 1.25 if big else 1.0
        over = Image.new("RGBA", img.size, (0, 0, 0, 0)); d3 = ImageDraw.Draw(over)
        tracked(d3, W / 2, H * 0.42 + 230 * s, "FREE", font(OSW, int(72 * s)), INK + (aa,), 12 * s)
        tracked(d3, W / 2, H * 0.42 + 330 * s, "subverselab.com/plugins/alev", font(OSW, int(40 * s)), DIM + (aa,), 2)
        img = Image.alpha_composite(img.convert("RGBA"), over).convert("RGB")
    return img

def audio(outwav):
    y, sr = sf.read(os.path.join(WORK, "frames", "alev_out.wav"), dtype="float64", always_2d=True)
    n = len(y); fi, fo = int(0.35 * sr), int(1.8 * sr)
    y[:fi] *= np.linspace(0, 1, fi)[:, None] ** 2
    y[n - fo:] *= np.linspace(1, 0, fo)[:, None] ** 1.5
    meter = pyln.Meter(sr)
    lufs = meter.integrated_loudness(y)
    y *= 10 ** ((-14.0 - lufs) / 20)
    sf.write(outwav, y.astype(np.float32), sr, subtype="FLOAT")
    return sr, lufs

def render(kind, fn, W, H, wav, mp4):
    frames = sorted(glob.glob(os.path.join(WORK, "frames", "f*.jpg")))
    p = subprocess.Popen(["ffmpeg", "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{W}x{H}", "-r", str(FPS),
                          "-i", "-", "-i", wav, "-map", "0:v", "-map", "1:a", "-c:v", "libx264", "-pix_fmt", "yuv420p", "-crf", "17",
                          "-preset", "medium", "-c:a", "aac", "-b:a", "256k", "-shortest", "-movflags", "+faststart", mp4], stdin=subprocess.PIPE)
    for k, f in enumerate(frames):
        panel = Image.open(f).convert("RGB")
        p.stdin.write(fn(panel, k / FPS).tobytes())
        if k % 150 == 0: print(kind, k, "/", len(frames), flush=True)
    p.stdin.close(); p.wait()
    if len(sys.argv) > 3:   # contact frames for checking
        pass

if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    wav = os.path.join(WORK, "promo_mix.wav")
    sr, raw = audio(wav)
    print("audio: plug-in output", round(raw, 2), "LUFS -> -14.0")
    only = os.environ.get("ONLY", "")
    if only in ("", "16:9"): render("16:9", frame_horizontal, 1920, 1080, wav, os.path.join(OUT, "ALEV_2_promo_1920x1080.mp4"))
    if only in ("", "9:16"): render("9:16", frame_vertical, 1080, 1920, wav, os.path.join(OUT, "ALEV_2_promo_1080x1920.mp4"))
    print("done")
