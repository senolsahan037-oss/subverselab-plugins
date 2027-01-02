"""kiyas.py <dir> <in.wav> <a-prefix> <b-prefix> <name>...: wet level (a/b, dB), dry projection, first-0.7 s correlation."""
import sys, wave, numpy as np
def rd(f):
    w = wave.open(f); n = w.getnframes(); sw = w.getsampwidth(); d = w.readframes(n)
    if sw == 2: a = np.frombuffer(d, '<i2').astype(float) / 32768
    else:
        b = np.frombuffer(d, np.uint8).reshape(-1, 3)
        a = ((b[:, 0].astype(np.int32) | (b[:, 1].astype(np.int32) << 8) | (b[:, 2].astype(np.int32) << 16)) << 8 >> 8) / 8388608
    return a.reshape(-1, w.getnchannels())
d, inp, A, B = sys.argv[1:5]
x = rd(f'{d}/{inp}'); r = lambda v: np.sqrt(np.mean(v ** 2)) + 1e-15
bad = 0
for nm in sys.argv[5:]:
    a = rd(f'{d}/{A}{nm}.wav'); b = rd(f'{d}/{B}{nm}.wav'); n = min(len(a), len(b), len(x)); a, b, xx = a[:n], b[:n], x[:n]
    da = np.sum(a * xx) / np.sum(xx * xx); db = np.sum(b * xx) / np.sum(xx * xx)
    wa, wb = a - round(da) * xx, b - round(db) * xx
    lvl = 20 * np.log10(r(wa) / r(wb)); cor = np.corrcoef(wa[:33600].ravel(), wb[:33600].ravel())[0, 1]
    ok = abs(da - db) < 0.02 and abs(lvl) < 0.5 and cor > 0.98
    bad += not ok
    print(f"{nm:14s} dry {da:6.3f} / {db:6.3f}   wet {lvl:+5.2f} dB   corr {cor:.3f}   {'OK' if ok else 'FARK'}")
sys.exit(1 if bad else 0)
