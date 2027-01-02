"""wow.py <wav> [in=sin1k]: delay(t) of the echo of a steady 1 kHz sine (wet = out - dry), fit
   d(t) = base + A1 sin(2pi f1 t + p1) + A2 sin(2pi f2 t + p2) and print it."""
import sys, wave, numpy as np
from scipy.signal import hilbert
from scipy.optimize import least_squares
def rd(f):
    w = wave.open(f); n = w.getnframes(); sw = w.getsampwidth(); d = w.readframes(n)
    if sw == 2: a = np.frombuffer(d, '<i2').astype(float) / 32768
    else:
        b = np.frombuffer(d, np.uint8).reshape(-1, 3)
        a = ((b[:, 0].astype(np.int32) | (b[:, 1].astype(np.int32) << 8) | (b[:, 2].astype(np.int32) << 16)) << 8 >> 8) / 8388608
    return a.reshape(-1, w.getnchannels())
sr = 48000; f0 = 1000.0
y = rd(sys.argv[1]); x = rd(sys.argv[2] if len(sys.argv) > 2 else 'sin1k.wav')
n = min(len(x), len(y)); t = np.arange(n) / sr
wet = (y[:n, 0] + y[:n, 1]) * 0.5 - (x[:n, 0] + x[:n, 1]) * 0.5   # dry is unity in 1.1.0 law
a = hilbert(wet); ph = np.unwrap(np.angle(a)); ref = 2 * np.pi * f0 * t
s0, s1 = int(1.0 * sr), int(7.5 * sr)            # skip the first second (head not filled yet)
dl = -(ph - ref)[s0:s1] / (2 * np.pi * f0)      # delay in s, up to whole periods
tt = t[s0:s1]; dec = 48; tt = tt[::dec]; dl = dl[::dec]
def model(p, tt): return p[0] + p[1] * np.sin(2*np.pi*p[2]*tt + p[3]) + p[4] * np.sin(2*np.pi*p[5]*tt + p[6])
best = None
for ph0 in np.linspace(0, 2*np.pi, 6, endpoint=False):
    for ph1 in np.linspace(0, 2*np.pi, 6, endpoint=False):
        r = least_squares(lambda p: model(p, tt) - dl, [np.mean(dl), np.std(dl)*1.2, 0.5, ph0, np.std(dl)*0.4, 6.0, ph1])
        if best is None or r.cost < best.cost: best = r
p = best.x
if p[1] < 0: p[1] = -p[1]; p[3] += np.pi
if p[4] < 0: p[4] = -p[4]; p[6] += np.pi
res = np.sqrt(np.mean((model(p, tt) - dl) ** 2))
print(f"{sys.argv[1]}: wow {p[2]:.4f} Hz {p[1]*sr:.2f} smp ph {np.mod(p[3],2*np.pi):.3f} | flutter {p[5]:.4f} Hz {p[4]*sr:.2f} smp ph {np.mod(p[6],2*np.pi):.3f} | resid {res*sr:.3f} smp | level {20*np.log10(np.abs(a[s0:s1]).mean()+1e-12):.1f} dB")
