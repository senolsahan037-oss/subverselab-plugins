#!/usr/bin/env python3
"""The three sounds the measuring scripts use (voice, synth, drums; the ones SEDA 2.0 was approved on): python3 tests/make_sounds.py <folder>
48 kHz stereo float, a 50 ms fade at the end, -20 LUFS. Needs ffmpeg. The recipe is the one of tools/make_listen2.py."""
import os, re, subprocess, sys
import numpy as np
from scipy.io import wavfile
P = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
JOGGER = f"{P}/../subverselab-joggernoise/reference/preset_in"
SOUNDS = {"vokal": (f"{P}/../../Infrastructure/CloudRun/subverselab-v2/public/plugins/yanki/audio/yanki_dry.m4a", 20), "synth": (f"{JOGGER}/SYNTH.wav", 12), "davul": (f"{JOGGER}/DRUMS.wav", 10)}


def ffmpeg(*args):
    r = subprocess.run(["ffmpeg", "-y", "-hide_banner", "-loglevel", "info", *args], capture_output=True, text=True, stdin=subprocess.DEVNULL)
    if r.returncode: sys.exit(r.stderr[-2000:])
    return r.stderr


def make(folder):
    os.makedirs(folder, exist_ok=True)
    for name, (source, seconds) in SOUNDS.items():
        out = f"{folder}/{name}.wav"
        if os.path.exists(out): continue
        ffmpeg("-i", source, "-t", str(seconds), "-af", f"afade=t=out:st={seconds - .05}:d=0.05,volume=-0dB", "-ar", "48000", "-ac", "2", "-c:a", "pcm_f32le", out + ".part.wav")
        loudness = float(re.findall(r"I:\s+(-?[\d.]+) LUFS", ffmpeg("-i", out + ".part.wav", "-af", "ebur128", "-f", "null", "-"))[-1])
        rate, x = wavfile.read(out + ".part.wav")
        wavfile.write(out, rate, (x * 10 ** ((-20 - loudness) / 20)).astype(np.float32)); os.remove(out + ".part.wav")
        print(f"{name}: {len(x) / rate:.1f} s, {loudness:.1f} -> -20 LUFS, peak {np.abs(x).max() * 10 ** ((-20 - loudness) / 20):.2f}")


if __name__ == "__main__":
    if len(sys.argv) != 2: sys.exit(__doc__)
    make(sys.argv[1])
