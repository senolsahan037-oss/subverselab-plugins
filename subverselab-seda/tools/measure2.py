"""SEDA 2.0 core against the documented circuit numbers (docs/V2_ENGINE.md). Exit code 1 if a gate fails. Measures build-connect/bbd2raw (the present code); 1.0 beside it is build-v2/sedaraw, the released engine."""
import itertools, numpy as np, subprocess, tempfile, os, sys
from concurrent.futures import ThreadPoolExecutor
from scipy.io import wavfile
from scipy.signal import welch
R=os.path.dirname(os.path.dirname(os.path.abspath(__file__))); SR=48000; T=tempfile.mkdtemp(); K=itertools.count(1); bad=[]
def run(x,*a,exe="bbd2raw",sr=SR):
    k=next(K); i,o=f"{T}/{k}i.wav",f"{T}/{k}o.wav"; wavfile.write(i,sr,np.stack([x,x],1).astype(np.float32))
    t=subprocess.run([f"{R}/build-connect/bbd2raw" if exe=="bbd2raw" else f"{R}/build-v2/{exe}",i,o,*map(str,a)],capture_output=True,text=True,check=True).stdout; y=wavfile.read(o)[1][:,0].astype(float); os.remove(i); os.remove(o); return y,t
def gate(n,ok,t): print(("PASS " if ok else "FAIL ")+n+": "+t,flush=True); bad.extend([] if ok else [n])
db=lambda v:20*np.log10(np.maximum(np.abs(v),1e-12)); t=np.arange(SR*2)/SR
def amp(y,f,s=SR,n=SR//2): y=y[s:s+n]; w=np.hanning(len(y)); return 2*np.abs(np.sum(y*w*np.exp(-2j*np.pi*f*np.arange(len(y))/SR)))/w.sum()
def sine(f,a): return a*np.sin(2*np.pi*f*t)
# 1 delay (400 Hz burst: a bare pulse sits at 20 Hz, inside the coupling high-passes)
for ms in (60,375,1000):
    x=np.zeros(SR*3); n=2400; x[4800:4800+n]=.05*np.hanning(n)*np.sin(2*np.pi*400*np.arange(n)/SR);  y,_=run(x,"--time",ms,"--fb",0,"--mix",1,"--comp",0)
    s0=int(4800+ms*48-1200); q=y[s0:s0+4800]; d=(s0+np.sum(np.arange(4800)*q**2)/np.sum(q**2)-(4800+(n-1)/2))/48; gate(f"delay {ms} ms",abs(d-ms)<max(1,.004*ms),f"{d:.2f} ms")
# 2 frequency response at the expander input, service procedure
f=np.array([250,500,900,1500,2000,2500,3000,3200,3500,3800,4500,6000.])
def H(ms):
    r=np.array([amp(run(sine(q,.02),"--time",ms,"--fb",0,"--mix",1,"--comp",0)[0],q)/.02 for q in f]); s=2j*np.pi*f; tz=1.2e-4
    em=np.abs((1+s*tz)/(1+s*tz/2)); Ra,Rb,Ca,Cb=180e3,330e3,150e-12,120e-12; de=np.abs((1+s*Rb*Cb)/(1+s*(Ra*Ca+Rb*Cb+Ra*Cb)+s*s*Ra*Ca*Rb*Cb)); h=db(r/np.sqrt(em)/de); return h-h[0]
a,b=H(53),H(490)
print("   Hz      ",*[f"{int(q):6d}" for q in f]); print("   53 ms  dB",*[f"{q:6.1f}" for q in a]); print("   490 ms dB",*[f"{q:6.1f}" for q in b])
gate("short delay: about +3 dB at 2.5 kHz",1.5<a[5]<4.5,f"{a[5]:+.1f} dB"); gate("short delay: falls sharply above 3.5 kHz",a[10]-a[8]<-5,f"3.5 to 4.5 kHz {a[10]-a[8]:+.1f} dB")
gate("long delay: flat at 2.5 kHz",abs(b[5])<1.5,f"{b[5]:+.1f} dB"); gate("long delay: about -3 dB at 3.2 kHz",-5<b[7]<-1.5,f"{b[7]:+.1f} dB")
# 3 clock range, distortion
c1=run(sine(250,.1),"--time",53,"--info")[1].split(); c2=run(sine(250,.1),"--time",488,"--info")[1].split(); gate("clock 77 .. 8.35 kHz",74e3<float(c1[3])<82e3 and 8.2e3<float(c2[3])<8.8e3 and c2[1]=="8192",f"{c1[3]} Hz at 53 ms, {c2[3]} Hz at 488 ms, {c2[1]} stages")
for lv,lo,hi in ((-30,.2,6),(-18,1,8),(-6,3,30)):
    A=10**(lv/20)*2**.5; y,_=run(sine(250,min(A,.99)),"--time",300,"--fb",0,"--mix",1); h=[amp(y,250*m) for m in range(1,8)]; d=100*np.sqrt(sum(q*q for q in h[1:]))/h[0]
    gate(f"distortion at {lv} dBFS rms",lo<d<hi,f"{d:.1f} % (2nd {db(h[1]/h[0]):.0f}, 3rd {db(h[2]/h[0]):.0f} dB), level {db(h[0]/min(A,.99)):+.1f} dB")
# 4 loop
b=np.zeros(SR*20); b[:4800]=.2*np.sin(2*np.pi*400*np.arange(4800)/SR)*np.hanning(4800)
L=lambda y,s:db(np.sqrt(np.mean(y[int(s*SR):int((s+1)*SR)]**2)))
def loop(a): return a,run(b,"--time",300,"--mix",1,"--fb",*a)[0]
with ThreadPoolExecutor(2) as ex: res=list(ex.map(loop,[(.6,),(.9,),(1.1,),(1.2,"--level",8)]))
for a,y in res:
    s=f"rms {L(y,2):.0f} {L(y,8):.0f} {L(y,18):.0f} dB at 2 / 8 / 18 s, peak {np.max(np.abs(y)):.2f}"
    gate(f"loop {a[0]}",np.isfinite(y).all() and np.max(np.abs(y))<1 and ((L(y,18)<-60) if a[0]<1 else (L(y,18)>-30 and abs(L(y,18)-L(y,16))<2)),s)
# 5 hiss, identity, speed
y,_=run(np.zeros(SR*3),"--time",400,"--mix",1,"--fb",0); gate("silence in",L(y,2)<-90,f"{L(y,2):.0f} dBFS")
y,_=run(np.zeros(SR*3),"--time",400,"--mix",1,"--fb",0,"--comp",0); sn=db(1.34/1.36/2.5)-L(y,2); gate("signal to noise of the two chips, compander off, 72 dB",abs(sn-72)<2.5,f"{sn:.1f} dB")
r=np.random.default_rng(1).normal(0,.1,SR*3); q=("--time",430,"--depth",.6,"--fb",.7,"--stereo","wide")
gate("same output at any block size",np.array_equal(run(r,*q,"--block",512)[0],run(r,*q,"--block",37)[0]),"512 vs 37"); y,_=run(r,"--mix",0); gate("MIX 0 is the input",np.array_equal(y,r.astype(np.float32)),"bit for bit")
gate("speed",(v:=float(run(np.tile(r,5),*q,"--info")[1].split()[-1][:-1]))>60,f"{v:.0f} x real time")
for sr in (44100,96000): 
    y,_=run(r[:sr],"--time",200,"--fb",1.1,sr=sr); gate(f"{sr} Hz",np.isfinite(y).all() and np.max(np.abs(y))<2,f"peak {np.max(np.abs(y)):.2f}")
for m in ("chorus","vibrato","flange"):
    y,_=run(r,"--mode",m,"--depth",.5,"--fb",.5 if m=="flange" else 0,"--mix",.5); gate(m,np.isfinite(y).all() and np.max(np.abs(y))<1.2,f"rms {L(y,1):.1f} dB in {L(r,1):.1f}")
# 6 brightness of each repeat, 1.0 next to 2.0
print("   centroid of each repeat, Hz (noise burst, feedback 70 %)")
nb=np.zeros(SR*5); nb[:2400]=.2*np.random.default_rng(2).normal(0,1,2400)*np.hanning(2400)
for ms in (120,375):
    for exe,n in (("sedaraw","1.0"),("bbd2raw","2.0")):
        y,_=run(nb,"--time",ms,"--fb",.7,"--mix",1,exe=exe); o=[]
        for i in range(1,7):
            s=int(i*ms/1000*SR); g=y[s:s+4800]*np.hanning(4800); F=np.abs(np.fft.rfft(g))**2; o.append(np.sum(F*np.fft.rfftfreq(4800,1/SR))/F.sum())
        print(f"   {ms} ms, {n}:",*[f"{v:5.0f}" for v in o])
os.rmdir(T); print("ALL PASS" if not bad else "FAILED: "+", ".join(bad)); sys.exit(bool(bad))
