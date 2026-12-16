#!/usr/bin/env python3
"""Renders every preset on its own material and measures it. Run from the project folder.
  python3 tools/preset_levels.py [--out folder]
Material: reference/preset_in/{DRUMS,BASS,VOICE,SYNTH}.wav, all at -18 LUFS. Prints: loudness against the dry input (LU),
sample peak, dynamics (crest), how far the sound is from the dry one and from its nearest sibling (dB, third-octave spectrum + crest)."""
import re, subprocess, sys, os, numpy as np, tempfile
T = 'build/ui_snapshot_artefacts/Release/ui_snapshot'
src = open('Source/Presets.h').read()
P = re.findall(r'\{ "([^"]+)",\s*"([A-Z]*)",\s*"([^"]+)"', src)
out = sys.argv[sys.argv.index('--out') + 1] if '--out' in sys.argv else tempfile.mkdtemp()
os.makedirs(out, exist_ok=True)
def lufs(f): return float(re.findall(r'I:\s+(-?[\d.]+) LUFS', subprocess.run(['ffmpeg','-i',f,'-af','ebur128','-f','null','-'],capture_output=True,text=True).stderr)[-1])
def load(f): return np.frombuffer(subprocess.run(['ffmpeg','-v','error','-i',f,'-f','f32le','-ac','2','-ar','48000','-'],capture_output=True).stdout,np.float32).reshape(-1,2)
C = 1000*2**(np.arange(-14,13)/3)
def spec(x):
    n=8192; w=np.hanning(n); m=x.mean(1); s=x[:,0]-x[:,1]
    r=[]
    for y in (m,s):
        f=[np.abs(np.fft.rfft(y[i:i+n]*w))**2 for i in range(0,len(y)-n,n//2)]; a=np.mean(f,0); fr=np.fft.rfftfreq(n,1/48000)
        r.append([a[(fr>=c/2**(1/6))&(fr<c*2**(1/6))].sum()+1e-9 for c in C])
    r=10*np.log10(np.array(r)); return r-10*np.log10((10**(r[0]/10)).sum())
def fp(x):
    s=spec(x); e=np.sqrt(np.convolve((x**2).mean(1),np.ones(480)/480)[::480]+1e-12); e=20*np.log10(e/e.max()+1e-3)
    return np.maximum(s,-60), e
rows=[]
for i,(name,group,note) in enumerate(P):
    g=group or 'DRUMS'; a=f'reference/preset_in/{g}.wav'; f=f'{out}/{i:02d}_{g}_{name.replace(" ","_")}.wav'
    subprocess.run([T,'--render',a,f,'--bpm','128' if g=='DRUMS' else '120',f'preset={i}'],check=True,capture_output=True)
    x=load(f); d=load(a); rows.append((i,name,g,lufs(f)-lufs(a),20*np.log10(np.abs(x).max()),20*np.log10(np.abs(d).max()),fp(x),fp(d)))
def dist(a,b): n=min(len(a[1]),len(b[1])); return float(np.abs(a[0][0]-b[0][0]).mean()+0.25*np.abs(a[0][1]-b[0][1]).mean()+0.5*np.abs(a[1][:n]-b[1][:n]).mean())
for i,name,g,dl,pk,dp,f,d in rows:
    near=min(((dist(f,r[6]),r[1]) for r in rows if r[2]==g and r[0]!=i))
    print(f'{i:2d} {g:5s} {name:14s} loud {dl:+5.1f} LU  peak {pk:6.1f} (dry {dp:5.1f})  from dry {dist(f,d):5.1f}  nearest {near[0]:5.1f} {near[1]}')
