#!/usr/local/bin/python3
"""ALEV 2.0.0 engine gates (SPEC_V2.md sections 3 and 6). Runs build/korraw_mb (new) and build/korraw_mb_1.0.1 (frozen).

  measure_v2.py              every check; exit code = number of failures
  measure_v2.py G1 C1 A1     only those

  G1  CLASSIC null vs 1.0.1 (every 2.0 parameter at its default): corpus x heat/mix combos, block sizes, a heat glide,
      the 13_ALEV listening-pack settings on the drum loop and on the master (bag_asis.wav)   <= -120 dBFS
  C1..C4  CONSOLE stage alone (korraw_mb --stage), -18 dBFS = +4 dBu: C1 THD at -18 dBFS 1 kHz <= 0.025 %, 100 Hz
      <= 0.05 %; C2 at -2 dBFS THD(30) > THD(100) > THD(1k); C3 1 kHz 1 % THD at +4 dBFS +-2 dB; C4 H2 within 12 dB of H3
  C5  CONSOLE through the plug-in path (heat with 0 dB drive, AUTO off, MIX 100): 1 kHz THD at -18 dBFS <= 0.025 %
  A1  AUTO on, CONSOLE: one band 0 -> 100 within +-1.5 LU on pink AND on the drum loop (CLASSIC values for reference)
  A2  AUTO off: small-signal unity at heat 1 (-40 dBFS 1 kHz / 100 Hz), both types, +-0.2 dB
  F1  SOLO: the sum of the three single-band solos = the unsoloed output; SOLO LOW holds no MID/HIGH content
  F2  BYP all = crossover-summed dry (= MIX 0); BYP LOW changes only the LOW band
  F3  BMIX 0 all = dry; BMIX 0.5 sits between (output differs from BMIX 1 by a measurable amount)
  F4  LVL LOW +6 dB: below 100 Hz +6 dB, above 1 kHz unchanged
  F5  IN +6 dB at heat 0: +6 dB out; OUT -6 dB: -6 dB out
  F6  XLO / XHI move the band edges (SOLO LOW / SOLO HIGH -6 dB point at the set frequency +-5 %)
  F7  DYN changes the output: drums, CONSOLE heat .6 (at heat 1 everything is in the rails): crest factor dyn -1 > dyn 0 > dyn +1
  F8  crossover sweep during playback (xlo 60 -> 600, xhi 1500 -> 10000), both types: no click, the output above
      the test tones' harmonics stays <= -60 dBFS
  F9  TYPE switch mid-file and SOLO / BYP toggles: no NaN, no click (high-passed residual <= -60 dBFS)
  M1  meters: vuDb = band RMS entering the stage; driveReductionDb 0 when clean, > 3 dB at heat 1
  S1  speed: 60 s pink stereo 48 k, defaults, CONSOLE all bands vs the 1.0.1 binary in the same run, median of 3 <= 1.6 x
  B1  block-size invariance with every 2.0 parameter away from its default (mixed TYPE, BMIX, LVL, DYN, XLO/XHI,
      IN/OUT): blocks 1, 17, 64, 4096, random vs 512, max |diff| <= 1e-6
  B2  mono = the stereo path's left channel (bit-identical), latency 92 in mono too (1.0.1's mono ran 74)
  Z1  silence in -> exact silence out; +-10 FS -> no NaN/Inf; 1e-30 input no slower than 1.5 x (both types)
"""
import os, sys, subprocess, time
import numpy as np
import scipy.signal as ss
HERE = os.path.dirname(os.path.abspath(__file__))
NEW = os.path.join(HERE, "..", "build", "korraw_mb")
OLD = os.path.join(HERE, "..", "build", "korraw_mb_1.0.1")
os.environ["KORRAW"] = NEW
sys.path.insert(0, HERE)
import measure as m
m.RAW = NEW
SR = 48000
MASTER = os.path.join(HERE, "..", "..", "subverselab-mihenk", "tests", "corpus", "bag_asis.wav")

fails = 0
def report(tag, ok, measured, want):
    global fails
    print(f"{tag:<4} {measured} | want {want} | {'PASS' if ok else 'FAIL'}", flush=True)
    if not ok: fails += 1

GLUE_LAT = 57   # one kor::Engine latency: the GLUE stage (2026-12-20)

def run(x, raw=NEW, flags=(), **p):
    x = np.asarray(x, dtype=np.float32)
    if x.ndim == 1: x = np.stack([x, x], 1)
    fi, fo = os.path.join(m.TMP, "v2_in.f32"), os.path.join(m.TMP, "v2_out.f32")
    np.ascontiguousarray(x).tofile(fi)
    cmd = [raw, fi, fo, str(p.pop("sr", SR))] + [f"{k}={v}" for k, v in p.items()] + list(flags)
    r = subprocess.run(cmd, check=True, capture_output=True, text=True)
    run.stderr = r.stderr
    return np.fromfile(fo, dtype=np.float32).reshape(-1, 2)

def dbfs(a): return float(20 * np.log10(max(float(a), 1e-300)))
def rms(y): return float(np.sqrt(np.mean(np.asarray(y, np.float64) ** 2)))
def drums2(): d = m.drums(); return np.stack([d, d], 1).astype(np.float32)
def master():
    import soundfile as sf
    x, sr = sf.read(MASTER, dtype="float32", always_2d=True)
    if x.shape[1] == 1: x = np.repeat(x, 2, 1)
    return x, sr
def band_energy_db(y, lo, hi, sr=SR):
    f, P = ss.welch(np.asarray(y, np.float64), sr, nperseg=8192)
    k = (f >= lo) & (f < hi)
    return float(10 * np.log10(np.sum(P[k]) + 1e-30))
def hp(y, fc, sr=SR):
    sos = ss.butter(8, fc, "highpass", fs=sr, output="sos")
    return ss.sosfilt(sos, np.asarray(y, np.float64))

# --------------------------------------------------------------------------------------------- G1
def G1():
    x = m.corpus(); worst = -999.0; n = 0; ident = 0; where = ""
    cases = []
    # 2026-12-20: CLASSIC is 1.0.1 up to heat 0.7 (above it the top of DRIVE is new), one engine latency later
    # (GLUE's stage; GLUE 0 passes the 2.0 output through a delay of exactly Engine latency = 57 samples).
    for lo, mi, hi in ((0, 0, 0), (.3, .3, .2), (.5, 0, .7), (.7, .7, .7), (.7, .5, .6), (.12, .7, .35)):
        for mx in (1, .5, .25):
            cases.append((x, SR, dict(low=lo, mid=mi, high=hi, mix=mx), ()))
    cases.append((x, SR, dict(low="0:0.7", mid="0.7:0", high="0.2:0.7", mix="1:0.3"), ()))            # glide
    cases.append((x, SR, dict(low=.6, mid=.4, high=.7, mix=.7), ("--block", "64")))
    cases.append((x, SR, dict(low=.6, mid=.4, high=.7, mix=.7), ("--blocks", "random")))
    cases.append((m.pink(10.0, seed=9), 96000, dict(low=.5, mid=.5, high=.5), ()))
    d = drums2(); xm, srm = master()
    pk = lambda l, mi, h, mx=1.0: dict(low=l / 100, mid=mi / 100, high=h / 100, mix=mx)
    for pp in (pk(30, 30, 20), pk(70, 0, 0), pk(0, 70, 0), pk(0, 0, 70), pk(70, 70, 70), pk(60, 70, 50)):
        cases.append((d, SR, pp, ()))
    for pp in (pk(20, 20, 15), pk(30, 30, 20), pk(60, 40, 20), pk(20, 30, 70), pk(60, 60, 60)):
        cases.append((xm, srm, pp, ()))
    for sig, sr, p, fl in cases:
        a = run(sig, raw=OLD, flags=fl, sr=sr, **p)
        b = run(sig, raw=NEW, flags=fl, sr=sr, type=1, **p)
        a, b = a[: len(a) - GLUE_LAT], b[GLUE_LAT:]
        dmax = float(np.max(np.abs(a.astype(np.float64) - b)))
        n += 1; ident += bool(np.array_equal(a, b))
        if dbfs(dmax) > worst: worst, where = dbfs(dmax), str(p)
    lat_ok = int(subprocess.check_output([OLD, "--latency"])) + GLUE_LAT == int(subprocess.check_output([NEW, "--latency"]))
    report("G1", worst <= -120 and lat_ok, f"{n} renders, heat <= 0.7 (corpus, 13_ALEV settings on drums + master, glide, blocks, 96 k): bit-identical {ident}/{n} after {GLUE_LAT} samples, worst {worst:.1f} dBFS ({where}); latency 1.0.1 + {GLUE_LAT} {lat_ok}", "<= -120 dBFS, latency 92 + 57 = 149")

# --------------------------------------------------------------------------------------------- C
def stage(x, drive=0.0):
    fi, fo = os.path.join(m.TMP, "st_in.f32"), os.path.join(m.TMP, "st_out.f32")
    np.asarray(x, np.float32).tofile(fi)
    subprocess.run([NEW, "--stage", fi, fo, str(SR), f"drive={drive}"], check=True)
    return np.fromfile(fo, np.float32).astype(np.float64)
def stage_thd(f, lev, drive=0.0):
    y = stage(m.sine(f, lev, 4.0), drive)[2 * SR:]
    t, h = m.thd_db(y, f, SR)
    return 100 * 10 ** (t / 20), h
def pct(v): return f"{v:.4f} %"

def C1():
    a, _ = stage_thd(1000, -18); b, _ = stage_thd(100, -18)
    report("C1", a <= 0.025 and b <= 0.05, f"drive 0 dB, -18 dBFS (+4 dBu): THD 1 kHz {pct(a)}, 100 Hz {pct(b)}", "<= 0.025 %, <= 0.05 %")

def C2():
    t30, _ = stage_thd(30, -2); t100, _ = stage_thd(100, -2); t1k, _ = stage_thd(1000, -2)
    report("C2", t30 > t100 > t1k, f"-2 dBFS (+20 dBu): THD 30 Hz {pct(t30)}, 100 Hz {pct(t100)}, 1 kHz {pct(t1k)}", "30 > 100 > 1k")

def one_percent_point():
    lv = np.arange(-4.0, 10.0, 0.1); prev = None
    for l in lv:
        t, h = stage_thd(1000, l)
        if t >= 1.0:
            l0, t0 = prev
            li = l0 + (l - l0) * (np.log(1.0) - np.log(t0)) / (np.log(t) - np.log(t0))
            return li, h
        prev = (l, t)
    return None, None

def C3():
    l, _ = one_percent_point(); C3.l = l
    report("C3", l is not None and abs(l - 4.0) <= 2.0, f"1 kHz, drive 0 dB: 1 % THD at {l:+.2f} dBFS ({l + 22:+.1f} dBu)", "+4 dBFS (+26 dBu) +-2 dB")

def C4():
    l, h = one_percent_point()
    d = float(20 * np.log10(h[1] / h[2]))
    h2 = float(20 * np.log10(h[1] / h[0])); h3 = float(20 * np.log10(h[2] / h[0]))
    report("C4", abs(d) <= 12, f"at the 1 % point ({l:+.2f} dBFS): H2 {h2:.1f} dBc, H3 {h3:.1f} dBc (H2 - H3 {d:+.1f} dB)", "|H2 - H3| <= 12 dB")

def C5():
    # heat with consoleDriveDb = 0: -6 + 37 h^0.4 = 0 -> h = (6/37)^2.5
    h = (6.0 / 37.0) ** 2.5
    y = run(m.sine(1000, -18, 3.0), mid=h, low=0, high=0, auto=0)[SR:, 0].astype(np.float64)
    y = y[: (len(y) // SR) * SR]
    t, _ = m.thd_db(y, 1000, SR)
    report("C5", 100 * 10 ** (t / 20) <= 0.025, f"plug-in path, MID heat {h:.4f} (drive 0 dB), AUTO off: 1 kHz -18 dBFS THD {pct(100 * 10 ** (t / 20))}", "<= 0.025 %")

# --------------------------------------------------------------------------------------------- A
def A1():
    pink = m.pink(10.0, seed=5); dr = drums2()
    res = {}; worst = 0.0
    for tname, ty in (("CONSOLE", 0), ("CLASSIC", 1)):
        for sname, sig in (("pink", pink), ("drums", dr)):
            base = m.loudness(run(sig, type=ty, low=0, mid=0, high=0))
            row = []
            for b in ("low", "mid", "high"):
                p = dict(low=0, mid=0, high=0); p[b] = 1.0
                dl = m.loudness(run(sig, type=ty, **p)) - base
                row.append(dl)
                if ty == 0: worst = max(worst, abs(dl))
            res[(tname, sname)] = row
    txt = "; ".join(f"{t} {s}: " + " ".join(f"{v:+.2f}" for v in r) for (t, s), r in res.items())
    report("A1", worst <= 1.5, f"one band 0 -> 100 (low mid high), LU: {txt} (CLASSIC = 1.x, reference only)", "CONSOLE within +-1.5 LU on pink and drums")

def A2():
    out = []
    ok = True
    for ty in (0, 1):
        for f in (1000, 100):
            x = m.sine(f, -60, 2.0)   # heat 1 is +43 / +36 dB since the top of DRIVE (2026-12-20): -40 dBFS is no longer small
            y = run(x, type=ty, low=1, mid=1, high=1, auto=0)[SR:, 0]
            g = dbfs(rms(y)) - dbfs(rms(x[SR:]))
            out.append(f"{'CONSOLE' if ty == 0 else 'CLASSIC'} {f} Hz {g:+.3f}")
            ok &= abs(g) <= 0.2
    report("A2", ok, "AUTO off, heat 1, -60 dBFS: gain " + ", ".join(out) + " dB", "+-0.2 dB")

# --------------------------------------------------------------------------------------------- F
def F1():
    x = m.pink(6.0, seed=11); p = dict(low=.5, mid=.4, high=.6)
    full = run(x, **p)
    s = sum(run(x, **{**p, f"solo_{b}": 1}).astype(np.float64) for b in ("low", "mid", "high"))
    r = dbfs(rms(s[SR:] - full[SR:])) - dbfs(rms(full[SR:]))
    sl = run(x, **{**p, "solo_low": 1})[SR:, 0]
    hiE = band_energy_db(sl, 2000, 20000) - band_energy_db(sl, 20, 150)
    report("F1", r <= -80 and hiE <= -40, f"pink, heats .5/.4/.6: sum of solos vs unsoloed {r:.1f} dB; SOLO LOW energy 2-20 kHz vs 20-150 Hz {hiE:.1f} dB", "<= -80 dB, <= -40 dB")

def F2():
    x = m.pink(6.0, seed=12); out = []
    ok = True
    for ty in (0, 1):
        dry = run(x, type=ty, low=1, mid=1, high=1, mix=0)
        b = run(x, type=ty, low=1, mid=1, high=1, byp_low=1, byp_mid=1, byp_high=1)
        r = dbfs(rms(b[SR:] - dry[SR:])) - dbfs(rms(dry[SR:]))
        full = run(x, type=ty, low=1, mid=1, high=1)
        bl = run(x, type=ty, low=1, mid=1, high=1, byp_low=1)
        d = (bl - full)[SR:, 0]
        loC = band_energy_db(d, 20, 120); hiC = band_energy_db(d, 5000, 20000)
        out.append(f"{'CONSOLE' if ty == 0 else 'CLASSIC'}: BYP all vs dry {r:.1f} dB, BYP LOW change <120 Hz {loC:.1f} / >5 kHz {hiC:.1f} dB")
        ok &= r <= -100 and loC - hiC >= 30
    report("F2", ok, "; ".join(out), "BYP all <= -100 dB vs dry; BYP LOW changes the low band (>= 30 dB more than the top)")

def F3():
    x = m.pink(6.0, seed=13); out = []; ok = True
    for ty in (0, 1):
        dry = run(x, type=ty, low=1, mid=1, high=1, mix=0)
        z = run(x, type=ty, low=1, mid=1, high=1, bmix_low=0, bmix_mid=0, bmix_high=0)
        h = run(x, type=ty, low=1, mid=1, high=1, bmix_low=.5, bmix_mid=.5, bmix_high=.5)
        f = run(x, type=ty, low=1, mid=1, high=1)
        r0 = dbfs(rms(z[SR:] - dry[SR:])) - dbfs(rms(dry[SR:]))
        dh = dbfs(rms(h[SR:] - f[SR:])) - dbfs(rms(f[SR:]))
        dfz = dbfs(rms(f[SR:] - dry[SR:])) - dbfs(rms(dry[SR:]))
        out.append(f"{'CONSOLE' if ty == 0 else 'CLASSIC'}: BMIX 0 vs dry {r0:.1f} dB, BMIX .5 vs 1 {dh:.1f} dB (BMIX 1 vs dry {dfz:.1f})")
        ok &= r0 <= -100 and dh > -40 and abs((dh) - (dfz - 6.02)) <= 1.0
    report("F3", ok, "; ".join(out), "BMIX 0 <= -100 dB; BMIX .5 = half the change (-6 dB +-1)")

def F4():
    x = m.pink(6.0, seed=14); out = []; ok = True
    for ty in (0, 1):
        a = run(x, type=ty, low=.3, mid=.3, high=.2)[SR:, 0]; b = run(x, type=ty, low=.3, mid=.3, high=.2, lvl_low=6)[SR:, 0]
        lo = band_energy_db(b, 20, 80) - band_energy_db(a, 20, 80); hi = band_energy_db(b, 1500, 20000) - band_energy_db(a, 1500, 20000)
        out.append(f"{'CONSOLE' if ty == 0 else 'CLASSIC'}: <80 Hz {lo:+.2f} dB, >1.5 kHz {hi:+.2f} dB")
        ok &= abs(lo - 6) <= 0.3 and abs(hi) <= 0.15
    report("F4", ok, "LVL LOW +6: " + "; ".join(out), "+6 +-0.3 / 0 +-0.15 dB")

def F5():
    x = m.pink(6.0, rms_db=-26.0, seed=15); out = []; ok = True   # -26 dBFS RMS: +6 dB stays under the -1 dBTP ceiling
    for ty in (0, 1):
        a = run(x, type=ty, low=0, mid=0, high=0)[SR:]
        i6 = run(x, type=ty, low=0, mid=0, high=0, **{"in": 6})[SR:]
        o6 = run(x, type=ty, low=0, mid=0, high=0, out=-6)[SR:]
        gi = dbfs(rms(i6)) - dbfs(rms(a)); go = dbfs(rms(o6)) - dbfs(rms(a))
        out.append(f"{'CONSOLE' if ty == 0 else 'CLASSIC'}: IN +6 -> {gi:+.3f}, OUT -6 -> {go:+.3f} dB")
        ok &= abs(gi - 6) <= 0.1 and abs(go + 6) <= 0.05
    # IN drives the stages: at heat 1 the change vs dry grows with IN
    x2 = m.pink(6.0, seed=16)
    def change(**p):
        y = run(x2, low=.6, mid=.6, high=.6, **p)[SR:]; d0 = run(x2, low=.6, mid=.6, high=.6, mix=0, **p)[SR:]
        y = y * rms(d0) / rms(y); return dbfs(rms(y - d0)) - dbfs(rms(d0))
    c0, c6 = change(), change(**{"in": 6})
    ok &= c6 > c0 + 2
    report("F5", ok, "heat 0: " + "; ".join(out) + f"; CONSOLE heat .6 change vs dry IN 0 {c0:.1f} dB, IN +6 {c6:.1f} dB", "IN +6 +-0.1, OUT -6 +-0.05 dB; IN drives harder")

def edge_hz(y, lowpass):
    n = 1 << 15
    H = np.abs(np.fft.rfft(y[:n, 0].astype(np.float64))) / 0.1
    f = np.fft.rfftfreq(n, 1 / SR); Hd = 20 * np.log10(np.maximum(H, 1e-12))
    k = np.where(Hd <= -6.02)[0] if lowpass else np.where(Hd >= -6.02)[0]
    k = k[f[k] > 20]
    return float(f[k[0]])

def F6():
    x = np.zeros(1 << 16, np.float32); x[1000] = 0.1
    out = []; ok = True
    for xl in (80, 200, 500):
        e = edge_hz(run(x, low=0, mid=0, high=0, xlo=xl, solo_low=1), True)
        out.append(f"xlo {xl}: {e:.0f}"); ok &= abs(e / xl - 1) <= 0.05
    for xh in (2000, 3000, 8000):
        e = edge_hz(run(x, low=0, mid=0, high=0, xhi=xh, solo_high=1), False)
        out.append(f"xhi {xh}: {e:.0f}"); ok &= abs(e / xh - 1) <= 0.05
    e = edge_hz(run(x, low=0, mid=0, high=0, xlo=600, xhi=1500, solo_high=1), False)
    out.append(f"xlo 600 xhi 1500 (rule 2.5x): HIGH edge {e:.0f}"); ok &= abs(e / 1500 - 1) <= 0.05
    report("F6", ok, "-6 dB points (Hz), SOLO LOW / SOLO HIGH: " + ", ".join(out), "set frequency +-5 %")

def F7():
    dr = drums2(); cr = {}
    for dv in (-1, 0, 1):
        y = run(dr, low=.6, mid=.6, high=.6, dyn=dv, out=-12)[SR // 2:, 0].astype(np.float64)
        cr[dv] = dbfs(np.max(np.abs(y))) - dbfs(rms(y))
    ok = cr[-1] > cr[0] + 0.5 and cr[0] > cr[1] + 0.5
    report("F7", ok, f"drums, CONSOLE heat .6, OUT -12 (limiter idle): crest factor dyn -1 {cr[-1]:.2f}, 0 {cr[0]:.2f}, +1 {cr[1]:.2f} dB", "-1 > 0 > +1 (0.5 dB steps)")

def F8():
    t = np.arange(8 * SR) / SR
    sig_lo = (0.1 * np.sin(2 * np.pi * 50 * t) + 0.1 * np.sin(2 * np.pi * 330 * t) + 0.05 * np.sin(2 * np.pi * 1200 * t)).astype(np.float32)
    sig_hi = (0.1 * np.sin(2 * np.pi * 120 * t) + 0.1 * np.sin(2 * np.pi * 900 * t) + 0.05 * np.sin(2 * np.pi * 2500 * t)).astype(np.float32)
    out = []; worst = -999.0
    for ty in (0, 1):
        for name, sig, key, rng, fc in (("xlo 60->600", sig_lo, "xlo", "60:600", 8000), ("xhi 1500->10000", sig_hi, "xhi", "1500:10000", 14000)):
            for heat in (0.0, 0.3):
                y = run(sig, type=ty, low=heat, mid=heat, high=heat, **{key: rng})
                ref = run(sig, type=ty, low=heat, mid=heat, high=heat)
                r = hp(y[:, 0], fc)[SR // 2:]; r0 = hp(ref[:, 0], fc)[SR // 2:]
                v = dbfs(np.max(np.abs(r))); v0 = dbfs(np.max(np.abs(r0)))
                worst = max(worst, v)
                out.append(f"{'CON' if ty == 0 else 'CLS'} {name} heat {heat}: {v:.1f} (static {v0:.1f})")
    report("F8", worst <= -60, "peak above " + "8/14 kHz during the sweep, dBFS: " + "; ".join(out), "<= -60 dBFS")

def F9():
    t = np.arange(4 * SR) / SR
    sig = (0.2 * np.sin(2 * np.pi * 80 * t) + 0.1 * np.sin(2 * np.pi * 700 * t)).astype(np.float32)
    out = []; worst = -999.0; bad = False
    for name, p in (("type LOW CON->CLS heat .3", dict(type_low="0:1")), ("type LOW CLS->CON heat .3", dict(type_low="1:0")),
                    ("byp LOW on", dict(byp_low="0:1")), ("solo MID on", dict(solo_mid="0:1")), ("solo LOW off", dict(solo_low="1:0"))):
        y = run(sig, low=.3, mid=.3, high=.3, **p)
        ref = run(sig, low=.3, mid=.3, high=.3)
        bad |= bool(np.any(~np.isfinite(y)))
        v = dbfs(np.max(np.abs(hp(y[:, 0], 12000)[SR // 2:]))); v0 = dbfs(np.max(np.abs(hp(ref[:, 0], 12000)[SR // 2:])))
        worst = max(worst, v); out.append(f"{name}: {v:.1f} (static {v0:.1f})")
    report("F9", worst <= -60 and not bad, "switch at mid-file, peak above 12 kHz dBFS: " + "; ".join(out), "<= -60 dBFS, no NaN")

def M1():
    out = []; ok = True
    x = m.sine(1000, -18, 3.0)
    h0 = (6.0 / 37.0) ** 2.5          # CONSOLE drive 0 dB
    run(x, low=0, mid=h0, high=0, flags=("--meters",))
    met = {l.split()[1]: (float(l.split()[3]), float(l.split()[5])) for l in run.stderr.splitlines() if l.startswith("meter")}
    vu, dr0 = met["mid"]
    out.append(f"CONSOLE MID drive 0 dB, 1 kHz -18 dBFS: vu {vu:.2f} dBFS (sine RMS -21.03), DR {dr0:.2f} dB")
    ok &= abs(vu + 21.03) <= 0.3 and dr0 <= 0.1
    run(x, low=0, mid=1, high=0, flags=("--meters",))
    met = {l.split()[1]: (float(l.split()[3]), float(l.split()[5])) for l in run.stderr.splitlines() if l.startswith("meter")}
    vu1, dr1 = met["mid"]
    out.append(f"MID heat 1 (+43 dB): vu {vu1:.2f}, DR {dr1:.2f} dB")
    ok &= abs(vu1 - (-21.03 + 43.0)) <= 0.3 and dr1 > 3
    run(x, type=1, low=0, mid=1, high=0, flags=("--meters",))
    met = {l.split()[1]: (float(l.split()[3]), float(l.split()[5])) for l in run.stderr.splitlines() if l.startswith("meter")}
    out.append(f"CLASSIC MID heat 1 (+36 dB): vu {met['mid'][0]:.2f}, DR {met['mid'][1]:.2f} dB")
    ok &= abs(met["mid"][0] - (-21.03 + 36.0)) <= 0.3 and met["mid"][1] > 3
    report("M1", ok, "; ".join(out), "vu = band RMS + drive (+-0.3 dB); DR 0 clean, > 3 dB at heat 1")

def S1():
    x = m.pink(60.0, seed=6).astype(np.float32)
    fi, fo = os.path.join(m.TMP, "sp_in.f32"), os.path.join(m.TMP, "sp_out.f32"); x.tofile(fi)
    def t(raw, *extra):
        r = subprocess.run([raw, fi, fo, str(SR), "--bench", *extra], capture_output=True, text=True, check=True)
        return float(r.stderr.strip().split()[-1])
    a, b, c = [], [], []
    for _ in range(3):
        a.append(t(OLD)); b.append(t(NEW)); c.append(t(NEW, "type=1"))
    mo, mn, mc = sorted(a)[1], sorted(b)[1], sorted(c)[1]
    load = os.getloadavg()[0]
    report("S1", mn / mo <= 1.6, f"60 s pink 48 k stereo, defaults, median of 3: 1.0.1 {mo:.3f} s ({60 / mo:.0f}x), CONSOLE {mn:.3f} s ({60 / mn:.0f}x, ratio {mn / mo:.2f}), CLASSIC {mc:.3f} s (ratio {mc / mo:.2f}); load {load:.1f}", "CONSOLE <= 1.6 x 1.0.1")

def Z1():
    out = []; ok = True
    for ty in (0, 1):
        z = run(np.zeros(SR, np.float32), type=ty, low=1, mid=1, high=1, dyn=0.5)
        silent = bool(np.all(z == 0))
        big = run((10 * np.sin(np.arange(SR) * 0.05)).astype(np.float32), type=ty, low=1, mid=1, high=1, dyn=1)
        big2 = run((10 * np.sign(np.sin(np.arange(SR) * 0.003))).astype(np.float32), type=ty, low=1, mid=1, high=1, **{"in": 12})
        bad = bool(np.any(~np.isfinite(big)) or np.any(~np.isfinite(big2)))
        tiny = np.full(SR * 5, 1e-30, np.float32); norm = m.pink(5.0, seed=8)[:, 0].astype(np.float32)
        def tm(x):
            t0 = time.perf_counter(); run(x, type=ty, low=1, mid=1, high=1); return time.perf_counter() - t0
        ratio = tm(tiny) / tm(norm)
        out.append(f"{'CONSOLE' if ty == 0 else 'CLASSIC'}: silence exact {silent}, +-10 FS NaN/Inf {bad}, 1e-30 time ratio {ratio:.2f}")
        ok &= silent and not bad and ratio <= 1.5
    report("Z1", ok, "; ".join(out), "exact silence, no NaN/Inf, <= 1.5")

def B1():
    d = drums2()
    p = dict(low=.7, mid=.5, high=.6, mix=.8, bmix_mid=.6, lvl_low=3, dyn=.5, xlo=120, xhi=5000, out=-1, type_high=1, byp_low=0)
    p["in"] = 2
    ref = run(d, flags=("--block", "512"), **p); res = []
    for fl in (("--block", "1"), ("--block", "17"), ("--block", "64"), ("--block", "4096"), ("--blocks", "random")):
        y = run(d, flags=fl, **p); res.append((fl[1], float(np.max(np.abs(y.astype(np.float64) - ref)))))
    worst = max(v for _, v in res)
    report("B1", worst <= 1e-6, "drums, all 2.0 params set: max |diff| vs block 512: " + ", ".join(f"{k}: {v:.1e}" for k, v in res), "<= 1e-6")

def B2():
    out = []; ok = True
    x = m.pink(3.0, seed=17)[:, 0].copy()
    for ty in (0, 1):
        st = run(np.stack([x, x], 1), type=ty, low=.6, mid=.4, high=.5)[:, 0]
        fi, fo = os.path.join(m.TMP, "mo_in.f32"), os.path.join(m.TMP, "mo_out.f32"); x.astype(np.float32).tofile(fi)
        subprocess.run([NEW, fi, fo, str(SR), f"type={ty}", "low=.6", "mid=.4", "high=.5", "--mono"], check=True)
        mo = np.fromfile(fo, np.float32)
        imp = np.zeros(SR // 2, np.float32); imp[100] = 0.05; imp.tofile(fi)
        subprocess.run([NEW, fi, fo, str(SR), f"type={ty}", "low=0", "mid=0", "high=0", "--mono"], check=True)
        pk = int(np.argmax(np.abs(np.fromfile(fo, np.float32)))) - 100
        same = bool(np.array_equal(st, mo))
        out.append(f"{'CONSOLE' if ty == 0 else 'CLASSIC'}: mono = stereo L {same}, impulse peak {pk}")
        ok &= same and abs(pk - 149) <= 2
    report("B2", ok, "; ".join(out), "bit-identical, 149 +-2 (allpass smear; 92 + GLUE's 57)")

ALL = ["G1", "C1", "C2", "C3", "C4", "C5", "A1", "A2", "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "M1", "B1", "B2", "S1", "Z1"]
def main():
    which = [a for a in sys.argv[1:] if a in ALL] or ALL
    print(f"load average {os.getloadavg()[0]:.1f}", flush=True)
    for w in which: globals()[w]()
    print(f"failures: {fails}"); sys.exit(fails)

if __name__ == "__main__":
    main()
