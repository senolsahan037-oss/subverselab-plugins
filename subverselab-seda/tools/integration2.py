"""The 2.0 line inside SedaEngine.h: (1) the 1.0 line is bit-identical to the released engine, (2) the 2.0 line gives the approved sound (bare core, bbd2raw), (3) LISTEN, WET HP,
RUNAWAY, CHAOS, NOTE AUTO and mode / AGE changes behave on it.
    python3 tools/integration2.py <folder with vokal.wav synth.wav davul.wav>     (tests/run_all.py makes the sounds and calls this)
References that are never rebuilt: build-v2/sedaraw = the released 1.0 engine (22 Dec 2026 04:31), build-v2/bbd2raw = the 2.0 core the owner approved by ear (05:06).
The present engine: build-connect/sedaraw and build-connect/bbd2raw (cmake targets)."""
import subprocess, os, sys, shutil, tempfile, numpy as np
from concurrent.futures import ThreadPoolExecutor
from scipy.io import wavfile
R=os.path.dirname(os.path.dirname(os.path.abspath(__file__))); T=sys.argv[1]; W=tempfile.mkdtemp(prefix="seda_int_"); EXE={"released":R+"/build-v2/sedaraw","approved":R+"/build-v2/bbd2raw","engine":R+"/build-connect/sedaraw","core":R+"/build-connect/bbd2raw"}; bad=0
def run(e,src,*a):
    o=f"{W}/i_{abs(hash((e,src,a)))}.wav"; q=subprocess.run([EXE[e],f"{T}/{src}.wav",o,*map(str,a)],capture_output=True,text=True)
    assert q.returncode==0,q.stderr; sr,x=wavfile.read(o); os.remove(o); return x.astype(float)
def chk(ok,t):
    global bad; bad+=not ok; print("PASS" if ok else "FAIL",t)
db=lambda v:20*np.log10(max(v,1e-12)); rms=lambda x:db(np.sqrt(np.mean(x**2)))
C1=[("vokal","--time",375,"--fb",.5),("synth","--time",430,"--fb",.6,"--depth",.6,"--rate",.95,"--shape","tri","--stereo","wide","--width",9),("davul","--time",130,"--fb",1.08,"--age","old","--tone",.4),
("vokal","--listen","--duck",.8,"--throw",9,"--note","1/8","--bpm",100,"--wethp",250),("davul","--listen","--note","auto","--bpm",120,"--stereo","pingpong"),("synth","--runaway",.8,"--chaos",.9,"--time",240),
("vokal","--time",300,"--time-to",80,"--at",3,"--over",2000,"--comp",.3)]
C2=[("vokal","--time",375,"--fb",.5,"--mix",.4),("synth","--time",430,"--fb",.6,"--mix",.45,"--depth",.6,"--rate",.95,"--shape","tri"),("davul","--time",130,"--fb",.55,"--mix",.4),("vokal","--time",375,"--fb",.5,"--mix",.4,"--level",8.5),
("davul","--time",300,"--fb",1.1,"--mix",.45,"--stereo","pingpong"),("synth","--shape","tri","--mode","chorus","--time",150,"--fb",0,"--mix",.5,"--depth",.5,"--rate",.8,"--stereo","wide"),("synth","--shape","tri","--mode","vibrato","--time",150,"--fb",0,"--depth",.4,"--rate",4.4),
("synth","--shape","tri","--mode","flange","--time",120,"--fb",.7,"--mix",.5,"--depth",.6,"--rate",.2),("davul","--time",500,"--fb",.7,"--mix",.5,"--age","old","--tone",-.5,"--comp",.4)]
with ThreadPoolExecutor(2) as ex:
    r=list(ex.map(lambda c:(run("released",*c),run("engine",*c)),C1))
    for c,(a,b) in zip(C1,r): chk(np.array_equal(a,b),"1.0 bit-identical: "+" ".join(map(str,c)))
    r=list(ex.map(lambda c:(run("approved",*c),run("engine",*c,"--circuit",2),run("core",*c)),C2))
    for c,(a,b,n) in zip(C2,r): chk(np.array_equal(a,n),"2.0 core bit-identical to the approved one: "+" ".join(map(str,c)))
    for c,(a,b,n) in zip(C2,r): d=rms(a-b)-rms(a); chk(d<-60,"2.0 = approved core, difference %.0f dB: %s"%(d," ".join(map(str,c))))
two=lambda src,*a:run("engine",src,*a,"--circuit",2)
V=("--time",300,"--fb",.5,"--mix",1); p=two("vokal",*V); d=two("vokal",*V,"--listen","--duck",1); x=wavfile.read(f"{T}/vokal.wav")[1].astype(float); n=4800
act=[i for i in range(20,len(x)//n) if rms(x[i*n-4*n:i*n+n])>-24]; g=np.median([rms(d[i*n:i*n+n])-rms(p[i*n:i*n+n]) for i in act]); chk(-12.5<g<-9,"DUCK 100 %% while the voice sounds: %.1f dB"%g)
a=two("davul",*V,"--fb",.7); b=two("davul",*V,"--fb",.7,"--listen","--duck",0,"--wethp",400); 
def band(x,lo,hi): f=np.fft.rfftfreq(len(x),1/48000); s=np.abs(np.fft.rfft(x[:,0]))**2; return 10*np.log10(s[(f>lo)&(f<hi)].sum()+1e-20)
chk(band(b,40,90)-band(a,40,90)<-12,"WET HP 400 Hz: %.1f dB at 40-90 Hz, %.1f dB at 1-2 kHz"%(band(b,40,90)-band(a,40,90),band(b,1000,2000)-band(a,1000,2000)))
for ru in (0,.5,.8,1): y=two("davul","--time",250,"--fb",.3,"--mix",1,"--runaway",ru,"--tail",12); t=rms(y[-96000:]); print("     RUNAWAY %3d %%: last 2 s of a 12 s tail %.1f dBFS, peak %.1f"%(ru*100,t,db(np.abs(y).max()))); last=t if ru==1 else 0
chk(-30<last<-6,"RUNAWAY 100 % keeps going and stays bounded")
y=two("synth","--time",250,"--fb",1.05,"--mix",1,"--chaos",1,"--runaway",1,"--stereo","wide","--tail",10); chk(np.isfinite(y).all() and np.abs(y).max()<1,"CHAOS 100 %% + RUNAWAY 100 %%: peak %.1f dBFS, rms %.1f"%(db(np.abs(y).max()),rms(y)))
for bl in (37,512): 
    q=two("davul","--listen","--note","auto","--bpm",120,"--duck",.6,"--throw",8,"--chaos",.8,"--block",bl); 
    if bl==37: k=q
chk(np.array_equal(k,q),"LISTEN + NOTE AUTO + CHAOS: block 37 = block 512, bit for bit")
q=subprocess.run([EXE["engine"],f"{T}/vokal.wav",f"{W}/z.wav","--circuit","2","--listen","--stereo","wide","--chaos","1","--runaway",".5","--time-it"],capture_output=True,text=True).stdout.strip(); print("    ",q)
shutil.rmtree(W); print("ALL PASS" if not bad else "%d FAILED"%bad); sys.exit(bad>0)
