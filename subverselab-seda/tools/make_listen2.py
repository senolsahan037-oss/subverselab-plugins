"""SEDA 1.0 against the 2.0 core, same settings, same loudness. Output: ../prototypes/DINLE/27_SEDA2"""
import subprocess, os, json, re, numpy as np
from concurrent.futures import ThreadPoolExecutor
from scipy.io import wavfile
R=os.path.dirname(os.path.dirname(os.path.abspath(__file__))); O=R+"/../prototypes/DINLE/27_SEDA2"; os.makedirs(O,exist_ok=True); W="/private/tmp/claude-501/s/433521465190/scratchpad"
J=R+"/../subverselab-joggernoise/reference/preset_in/"; S={"vokal":(R+"/../../Infrastructure/CloudRun/subverselab-v2/public/plugins/yanki/audio/yanki_dry.m4a",20),"synth":(J+"SYNTH.wav",12),"davul":(J+"DRUMS.wav",10)}
def ff(*a): return subprocess.run(["ffmpeg","-y","-hide_banner","-loglevel","info",*a],capture_output=True,text=True)
def lufs(f): return float(re.findall(r"I:\s+(-?[\d.]+) LUFS",ff("-i",f,"-af","ebur128","-f","null","-").stderr)[-1])
for n,(f,d) in S.items(): 
    r=ff("-i",f,"-t",str(d),"-af","afade=t=out:st=%s:d=0.05,volume=-0dB"%(d-.05),"-ar","48000","-ac","2","-c:a","pcm_f32le",f"{W}/{n}.wav"); g=-20-lufs(f"{W}/{n}.wav"); sr,x=wavfile.read(f"{W}/{n}.wav"); wavfile.write(f"{W}/{n}.wav",sr,(x*10**(g/20)).astype(np.float32))
V=["--time",375,"--fb",.5,"--mix",.4]; Y=["--time",430,"--fb",.6,"--mix",.45,"--depth",.6,"--rate",.95,"--shape","tri"]; D=["--time",130,"--fb",.55,"--mix",.4]
JOBS=[("A1_vokal_kuru","vokal",None,[]),("A2_vokal_SEDA_1.0","vokal","sedaraw",V),("A3_vokal_SEDA_2.0","vokal","bbd2raw",V),
("A4_vokal_sadece_yanki_1.0","vokal","sedaraw",["--time",120,"--fb",.6,"--mix",1]),("A5_vokal_sadece_yanki_2.0","vokal","bbd2raw",["--time",120,"--fb",.6,"--mix",1]),
("B1_synth_SEDA_1.0","synth","sedaraw",Y),("B2_synth_SEDA_2.0","synth","bbd2raw",Y),("C1_davul_SEDA_1.0","davul","sedaraw",D),("C2_davul_SEDA_2.0","davul","bbd2raw",D),
("D1_vokal_2.0_LEVEL_yuksek","vokal","bbd2raw",V+["--level",8.5]),("D2_davul_2.0_kendi_kendine_otme","davul","bbd2raw",["--time",300,"--fb",1.15,"--mix",.45,"--time-to",90,"--at",9,"--over",4]),
("E1_synth_2.0_CHORUS","synth","bbd2raw",["--mode","chorus","--time",150,"--fb",0,"--mix",.5,"--depth",.5,"--rate",.8,"--stereo","wide"]),("E2_synth_2.0_VIBRATO","synth","bbd2raw",["--mode","vibrato","--time",150,"--fb",0,"--depth",.4,"--rate",4.4]),("E3_synth_2.0_FLANGE","synth","bbd2raw",["--mode","flange","--time",150,"--fb",.65,"--mix",.5,"--depth",.7,"--rate",.15,"--stereo","wide"])]
def job(j):
    n,s,e,a=j; t=f"{W}/r_{n}.wav"
    if e: i=subprocess.run([f"{R}/build-v2/{e}",f"{W}/{s}.wav",t,*map(str,a),"--tail","5"]+(["--info"] if e=="bbd2raw" else []),capture_output=True,text=True,check=True).stdout.strip()
    else: i=""; t=f"{W}/{s}.wav"
    g=-20-lufs(t); sr,x=wavfile.read(t); x=x*10**(g/20); pk=20*np.log10(np.abs(x).max()); extra=min(0,-1-pk); x*=10**(extra/20); N=sr//10; x[-N:]*=np.linspace(1,0,N)[:,None]
    wavfile.write(f"{O}/{n}.wav",sr,(np.clip(x,-1,1)*32767).round().astype(np.int16)); return dict(file=n,lufs=round(float(-20+extra),1),peak_db=round(float(pk+extra),1),args=" ".join(map(str,a)),info=i)
with ThreadPoolExecutor(4) as ex: r=list(ex.map(job,JOBS))
json.dump(r,open(O+"/olcum.json","w"),indent=1)
for q in r: print(q["file"],q["lufs"],"LUFS peak",q["peak_db"],q["info"])
