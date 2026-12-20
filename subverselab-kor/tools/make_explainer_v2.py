#!/usr/bin/env python3
"""ALEV 2.0 explainer, stage 3: frames (tests/ui_video.cpp over the whole song) + narration -> one 16:9 film for YouTube.
  python3 tools/make_explainer_v2.py demos/explainer_v2_2026-12-05
Reads <dir>/timing.json (tools/explainer_layout.py), <dir>/ses/*.wav, <dir>/work/frames/{f*.jpg, alev_out.wav}.
Writes <dir>/ALEV_2_explainer_1920x1080.mp4, .srt and YOUTUBE.txt.
The song plays from its first second under the whole narration, live through ALEV; it is ducked 10 dB while the voice
speaks and comes up to full level in every listening window, where the controls move (no talking over a demo).
Camera: eases (0.6 s) onto the control the voice names, at 2.4x; "full" goes back to the whole panel.
"""
import os, sys, json, glob, subprocess
import numpy as np, soundfile as sf, pyloudnorm as pyln
from scipy.signal import resample_poly
from PIL import Image, ImageDraw
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
sys.argv_saved = list(sys.argv); D = sys.argv[1]
sys.argv = [sys.argv[0], D, D]                     # make_film_v2 reads argv at import
import make_film_v2 as F

T = json.load(open(os.path.join(D, "timing.json")))
W, H, FPS = 1920, 1080, 30
TOP, BOT = 100, 950
STAGE = (0, TOP, W, BOT - TOP)
FULL = (F.PW / 2, F.PH / 2, (BOT - TOP) / F.PH)
CLOSE = 2.4
END = T["end"]; END_CARD = END - 3.0

def cam_target(ctl):
    c = T["cam"].get(ctl, "full")
    if c == "full": return FULL
    vw, vh = STAGE[2] / CLOSE, STAGE[3] / CLOSE
    return (min(max(c[0], vw / 2), F.PW - vw / 2), min(max(c[1], vh / 2), F.PH - vh / 2), CLOSE)

MOVES = [(0.0, FULL)] + [(m["t"], cam_target(m["ctl"])) for m in T["marks"]] + [(END_CARD - 0.6, FULL)]
def camera(t):
    cur, prev, t0 = FULL, FULL, 0.0
    for k, (tm, c) in enumerate(MOVES):
        if t >= tm: prev, cur, t0 = (MOVES[k - 1][1] if k else FULL), c, tm
    # prev must be where the camera actually was: settle chains by evaluating at the move start
    u = F.ease((t - t0) / 0.6)
    return tuple(p + (c - p) * u for p, c in zip(prev, cur))

def text_at(items, t, key="t"):
    cur = None
    for it in items:
        if t >= it[key]: cur = it
    return cur

def frame(panel, t):
    img = Image.new("RGB", (W, H), F.BG)
    F.place(img, panel, STAGE, camera(t))
    d = ImageDraw.Draw(img)
    if 2.6 <= t < END_CARD:
        ch = text_at(T["chapters"], t)
        if ch: F.tracked(d, W / 2, 26, ch["title"].upper(), F.font(F.OSW, 40), F.GOLD, 6)
        sub = next((s for s in T["subs"] if s["t0"] <= t < s["t1"]), None)
        if sub: F.tracked(d, W / 2, BOT + 36, sub["text"], F.font(F.OSW, 44), F.INK, 1)
    if t < 2.6:
        a = 1.0 if t < 2.1 else (2.6 - t) / 0.5
        img, _, _ = F.card(img, a, 1.0)
    elif t >= END_CARD:
        a = F.ease((t - END_CARD) / 0.6)
        img, _, aa = F.card(img, a, 1.0)
        over = Image.new("RGBA", img.size, (0, 0, 0, 0)); d3 = ImageDraw.Draw(over)
        F.tracked(d3, W / 2, H * 0.42 + 230, "FREE", F.font(F.OSW, 72), F.INK + (aa,), 12)
        F.tracked(d3, W / 2, H * 0.42 + 330, "subverselab.com/plugins/alev", F.font(F.OSW, 40), F.DIM + (aa,), 2)
        img = Image.alpha_composite(img.convert("RGBA"), over).convert("RGB")
    return img

def mix(out_wav):
    music, sr = sf.read(os.path.join(D, "work", "frames", "alev_out.wav"), always_2d=True, dtype="float64")
    n = int(END * sr); music = music[:n].copy()
    meter = pyln.Meter(sr)
    duck = np.ones(n); r = int(0.2 * sr)
    voice = np.zeros(n)
    for v in T["voice"]:
        x, vsr = sf.read(os.path.join(D, "ses", v["file"]), dtype="float64")
        if x.ndim > 1: x = x.mean(1)
        x = resample_poly(x, sr, vsr) if vsr != sr else x
        x *= 10 ** ((-16.0 - pyln.Meter(sr).integrated_loudness(x)) / 20)
        a = int(v["at"] * sr); k = min(len(x), n - a); voice[a:a + k] += x[:k]
        d0, d1 = max(0, a - r), min(n, a + k + int(0.25 * sr))
        duck[d0:d1] = np.minimum(duck[d0:d1], 10 ** (-10 / 20))
    # smooth the duck edges (200 ms)
    duck = np.convolve(duck, np.ones(r) / r, mode="same")
    y = music * duck[:, None] + voice[:, None]
    fi, fo = int(0.05 * sr), int(1.5 * sr)
    y[:fi] *= np.linspace(0, 1, fi)[:, None]; y[n - fo:] *= np.linspace(1, 0, fo)[:, None] ** 1.5
    sf.write(out_wav, y.astype(np.float32), sr, subtype="FLOAT")
    mus = [meter.integrated_loudness(music[int(w["t0"] * sr):int(w["t1"] * sr)]) for w in T["windows"]]
    return mus

def srt(path):
    def ts(s): h, s = divmod(s, 3600); m, s = divmod(s, 60); return f"{int(h):02d}:{int(m):02d}:{int(s):02d},{int(round((s % 1) * 1000)):03d}"
    with open(path, "w") as f:
        for i, s in enumerate(T["subs"], 1): f.write(f"{i}\n{ts(s['t0'])} --> {ts(s['t1'])}\n{s['text']}\n\n")

def youtube(path):
    lines = ["ALEV 2: free three-band console saturator (every control, on a full track)", "",
             "ALEV puts a 1970s-style console channel on your mix, in three bands: transformer and class-A heat that grows with level "
             "and low notes, the original ALEV sound one click away, LINK and GANG, DYNAMICS, movable crossovers, BLEND and LEVEL per band, "
             "and AUTO GAIN so you judge the heat, not the volume.", "",
             "ALEV (free, Mac and Windows, VST3 / AU): https://subverselab.com/plugins/alev", "", "Chapters"]
    for i, c in enumerate(T["chapters"]):
        t = 0 if i == 0 else c["t"]; lines.append(f"{int(t // 60)}:{int(t % 60):02d} {c['title']}")
    lines += ["", 'Music: "al senin olsun".', "#saturation #freeplugin #mixing #musicproduction #plugin"]
    open(path, "w").write("\n".join(lines) + "\n")

if __name__ == "__main__":
    work = os.path.join(D, "work"); raw = os.path.join(work, "explainer_mix.wav"); lim = os.path.join(work, "explainer_lim.wav")
    mus = mix(raw)
    print("music in the listening windows (LUFS):", [round(x, 1) for x in mus])
    print(subprocess.run([sys.executable, os.path.join(HERE, "tp_limit.py"), raw, lim, "-14", "-2.0"], capture_output=True, text=True).stdout.strip())
    frames = sorted(glob.glob(os.path.join(work, "frames", "f*.jpg")))[: int(END * FPS)]
    out = os.path.join(D, "ALEV_2_explainer_1920x1080.mp4")
    p = subprocess.Popen(["ffmpeg", "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{W}x{H}", "-r", str(FPS),
                          "-i", "-", "-i", lim, "-map", "0:v", "-map", "1:a", "-c:v", "libx264", "-pix_fmt", "yuv420p", "-crf", "17",
                          "-preset", "medium", "-c:a", "aac", "-b:a", "256k", "-shortest", "-movflags", "+faststart", out], stdin=subprocess.PIPE)
    for k, f in enumerate(frames):
        p.stdin.write(frame(Image.open(f).convert("RGB"), k / FPS).tobytes())
        if k % 300 == 0: print("frame", k, "/", len(frames), flush=True)
    p.stdin.close(); p.wait()
    srt(os.path.join(D, "ALEV_2_explainer_1920x1080.srt")); youtube(os.path.join(D, "YOUTUBE.txt"))
    print("done", out)
