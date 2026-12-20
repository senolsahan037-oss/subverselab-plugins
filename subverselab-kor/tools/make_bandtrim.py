#!/usr/local/bin/python3
"""Per-band loudness trim for KorMultiband.h. Pink -18 dBFS RMS, 20 s, seed 1; one band at heat h, the others 0;
trim = loudness(all 0) - loudness(band at h), on top of the table already compiled in (run twice to converge).

  make_bandtrim.py                 CLASSIC table kBandTrimDb (1.x; frozen: CLASSIC must stay bit-identical to 1.0.1)
  make_bandtrim.py --console       CONSOLE static table kConsoleTrimDb (programme correction off: --noprog)
  add --write to put the table into Source/KorMultiband.h (rebuild with tools/build_mb.sh afterwards)
  add --top to recompute only heat 0.8 .. 1.0 (the top of DRIVE, 2026-12-20); 0 .. 0.7 are kept as compiled in
"""
import os, sys, re, subprocess
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__))
os.environ["KORRAW"] = os.path.join(HERE, "..", "build", "korraw_mb")
sys.path.insert(0, HERE)
import measure as m
m.RAW = os.environ["KORRAW"]
CONSOLE = "--console" in sys.argv
TOP = "--top" in sys.argv
NAME = "kConsoleTrimDb" if CONSOLE else "kBandTrimDb"
HDR = os.path.join(HERE, "..", "Source", "KorMultiband.h")
src = open(HDR).read()
block = src.split(NAME + "[3][kTrimN] = {")[1].split("};")[0]
cur = [[float(v.strip().rstrip("f")) for v in row.split(",") if v.strip()] for row in re.findall(r"\{ ([^{}]*) \}", block)]

def run(x, **p):
    fi, fo = os.path.join(m.TMP, "bt_in.f32"), os.path.join(m.TMP, "bt_out.f32")
    np.ascontiguousarray(x, dtype=np.float32).tofile(fi)
    cmd = [m.RAW, fi, fo, "48000", f"type={0 if CONSOLE else 1}"] + [f"{k}={v}" for k, v in p.items()]
    if CONSOLE: cmd.append("--noprog")
    subprocess.run(cmd, check=True)
    return np.fromfile(fo, dtype=np.float32).reshape(-1, 2)

x = m.pink(20.0, seed=1)
base = m.loudness(run(x, low=0, mid=0, high=0))
rows = []
for b, name in enumerate(("low", "mid", "high")):
    row = []
    # CONSOLE: the band alone (SOLO), so a dB of trim is a dB of the band's loudness and one pass converges
    # (on the full mix a band's trim moves the total by its share only: the iteration crawled, 2026-12-05).
    solo = {f"solo_{name}": 1} if CONSOLE else {}
    bref = m.loudness(run(x, low=0, mid=0, high=0, **solo)) if CONSOLE else base
    for i in range(11):
        if TOP and i <= 7: row.append(cur[b][i]); continue
        p = dict(low=0, mid=0, high=0); p[name] = i / 10
        row.append(cur[b][i] + (bref - m.loudness(run(x, **p, **solo))))
    rows.append(row if TOP else [r - row[0] for r in row])   # heat 0 = 0 dB by definition
text = f"static constexpr float {NAME}[3][kTrimN] = {{\n" + "".join("    { " + ", ".join(f"{v:.3f}f" for v in r) + " },\n" for r in rows) + "};"
print(text)
if "--write" in sys.argv:
    start = src.index(f"static constexpr float {NAME}[3][kTrimN] = {{")
    end = src.index("};", start) + 2
    open(HDR, "w").write(src[:start] + text + src[end:])
    print("written to", HDR)
