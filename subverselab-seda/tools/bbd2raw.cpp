// bbd2raw in.wav out.wav [--mode echo|chorus|vibrato|flange] [--time ms] [--fb 0..1.2] [--mix] [--level 0..10] [--tone] [--comp] [--rate] [--depth] [--shape sine|tri] [--age new|old] [--stereo mono|wide|pingpong] [--width ms] [--tail s] [--block n] [--time-to ms --at s --over s] [--info]
#include "../Source/Bbd2Engine.h"
#include "wavio.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
int main (int c, char** v)
{
    if (c<3) return 2; seda2::Params p; int block=512; double tail=0, to=-1, at=0, over=1; bool info=false;
    for (int i=3;i<c;++i) { std::string a=v[i]; if (a=="--info") { info=true; continue; } if (a=="--bypass") { p.bypass=true; continue; } if (i+1>=c) { std::fprintf (stderr,"%s?\n",v[i]); return 2; } std::string s=v[++i]; const float f=(float) std::atof (s.c_str());
        if (a=="--mode") p.mode = s=="chorus"?1:s=="vibrato"?2:s=="flange"?3:0; else if (a=="--time") p.timeMs=f; else if (a=="--fb") p.feedback=f; else if (a=="--mix") p.mix=f; else if (a=="--level") p.level=f; else if (a=="--tone") p.tone=f; else if (a=="--comp") p.comp=f;
        else if (a=="--rate") p.rateHz=f; else if (a=="--depth") p.depth=f; else if (a=="--shape") p.shape=s=="sine"?0:1; else if (a=="--age") p.age=s=="old"; else if (a=="--stereo") p.stereo=s=="wide"?1:s=="pingpong"?2:0; else if (a=="--width") p.widthMs=f; else if (a=="--tail") tail=f; else if (a=="--block") block=(int)f; else if (a=="--time-to") to=f; else if (a=="--at") at=f; else if (a=="--over") over=f; else { std::fprintf (stderr,"unknown %s\n",a.c_str()); return 2; } }
    Wav w=readWav (v[1]); const size_t n=w.l.size()+(size_t)(tail*w.sr); w.l.resize (n,0.f); w.r.resize (n,0.f);
    static seda2::Engine e; e.setParams (p); e.prepare (w.sr); const float t0=p.timeMs; size_t lamp=0, blocks=0; auto s0=std::chrono::steady_clock::now();
    for (size_t q=0;q<n;q+=(size_t)block) { const int m=(int) std::min ((size_t)block,n-q); if (to>0) { double u=((double)q/w.sr-at)/over; u=u<0?0:u>1?1:u; p.timeMs=(float)(t0*std::pow (to/t0,u)); e.setParams (p); } e.process (&w.l[q],&w.r[q],&w.l[q],&w.r[q],m); lamp+=e.overloaded(); ++blocks; }
    const double d=std::chrono::duration<double>(std::chrono::steady_clock::now()-s0).count();
    if (info) std::printf ("stages %d clock %.0f Hz lamp %.0f %% realtime %.0fx\n", e.stages(), e.clockHz(), 100.0*lamp/std::max<size_t> (1,blocks), n/(double)w.sr/d);
    writeWav (v[2], w.sr, to>=0||true?2:2, w.l, w.r); return 0;
}
