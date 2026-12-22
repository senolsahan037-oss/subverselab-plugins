// SEDA 2.0 delay core: plain C++17, no JUCE, header-only, nothing allocated in process(). SedaEngine.h (1.0) is untouched and stays for old sessions.
//
// Built from the circuit of a 1978 two-chip bucket-brigade echo (2 x 4096 stages, NE570 compander), in volts, stage by stage. Sources: docs/V2_ENGINE.md.
//   LEVEL preamp (clips at +-7 V) -> input / feedback node (R6 100k || C4 1n2, R46 100k: treble lift for the input, treble loss for the feedback)
//   -> NE570 compressor (feedback type, average of |x|, 10 ms) -> 2nd-order low-pass 3.65 kHz Q 1 -> RC 4.8 kHz
//   -> bucket-brigade line (sampled at the clock; aliasing, charge-transfer loss, distortion, hiss, clipping at 1.9 V)
//   -> 2nd-order low-pass 3.68 kHz Q 1.58 -> RC 7.2 kHz -> 2nd-order low-pass 3.8 kHz Q 0.61 -> NE570 expander
//   -> output de-emphasis = wet;  feedback is taken BEFORE the de-emphasis (RC 3.4 kHz, two coupling high-passes).
// The filters are fixed parts: they do not follow the clock. The loop is limited by the line's own clipping, there is no level servo.
// All per sample, independent of the host block size.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace seda2
{
enum Mode : int { kEcho = 0, kChorus, kVibrato, kFlange, kNumModes };
enum Stereo : int { kMono = 0, kWide, kPingPong };

struct Params
{
    int   mode = kEcho; float timeMs = 375.0f, feedback = 0.35f, mix = 0.45f;
    float level = 5.0f;                 // 0 .. 10, 5 = 0 dB: drive into the line; the wet level is compensated
    float tone = 0.0f, comp = 1.0f;     // feedback tilt -1 .. 1; COMPANDER 0 .. 1
    float rateHz = 0.95f, depth = 0.0f; int shape = 1; // 0 sine, 1 triangle
    int   age = 0, stereo = kMono; float widthMs = 0.0f;   // age 1 = one chip (4096 stages), darker, more hiss and distortion
    bool  bypass = false;
};

constexpr double kPi = 3.14159265358979323846;
constexpr double kVolt = 2.5;           // digital full scale in volts at LEVEL 5: a tone of -18 dBFS RMS then makes 0.95 V peak in the line, half of where it clips
constexpr double kRef = 0.698;          // NE570 unity: 0.775 V rms sine = 0.698 V average
constexpr double kLineClip = 1.9;       // 3.8 V p-p before clipping (service procedure): the OVERLOAD lamp
constexpr double kMinClock = 8350.0;    // slowest clock measured on the build: longer times add chips instead of slowing it further
constexpr double kLoss = 0.075;         // charge-transfer loss per tick filter: 1 - 2 * kLoss * (1 - cos w)
constexpr double kMaxGain = 31.6;       // compressor gain limit, +30 dB

inline double levelGain (double l) { l = std::max (0.0, std::min (10.0, l)); return std::pow (10.0, (l < 5.0 ? (l - 5.0) * 2.4 : (l - 5.0) * 4.0) / 20.0); }   // -12 .. +20 dB

struct Sec   // analog 2nd-order section (b0 + b1 s + b2 s^2) / (a0 + a1 s + a2 s^2), bilinear, exact at 3 kHz
{
    double b0=1,b1=0,b2=0,a1=0,a2=0,z1=0,z2=0;
    void set (double B0,double B1,double B2,double A0,double A1,double A2,double sr)
    {
        const double w = 2*kPi*3000.0, k = w / std::tan (0.5*w/sr), kk = k*k, n = 1.0/(A0 + A1*k + A2*kk);
        b0=(B0+B1*k+B2*kk)*n; b1=2*(B0-B2*kk)*n; b2=(B0-B1*k+B2*kk)*n; a1=2*(A0-A2*kk)*n; a2=(A0-A1*k+A2*kk)*n;
    }
    inline double tick (double x) { const double y=b0*x+z1; z1=b1*x-a1*y+z2; z2=b2*x-a2*y; return y; }
    void clear() { z1=z2=0; }
};

constexpr int kBuf = 16384;

// One channel of the circuit, in volts. SedaEngine.h runs it inside the plug-in; the Engine below is the bare echo for the measurements.
struct Chan
{
    // Every bucket carries the drive (LEVEL) it was filled at; gOut is the drive of what comes out now. A LEVEL move then never changes the loudness of the repeats already in the line.
    std::vector<float> drv; double gNow=1.0, gOut=1.0;
    std::vector<double> buf, tmp; int M=4096, unit=4096, idx=0; double ph=0, held=0, t1=0, t2=0;
    Sec inEm, fbLp, hp1, aa, aaRC, r1, rRC, r2, hp2, deem, fbRC, fbHp; double toneS=0, avC=0, avE=0, y1=0, a[4]={0,0,0,0}, fbOut=0, lfo=0, fclk=0, peakIn=0, gd=0, avK=0; uint64_t rng=1;
    void alloc() { buf.assign (kBuf, 0.0); tmp.assign (kBuf, 0.0); drv.assign (kBuf, 0.0f); }
    void clear() { std::fill (buf.begin(), buf.end(), 0.0); std::fill (drv.begin(), drv.end(), 0.0f); gOut=0.0; for (Sec* s : { &inEm,&fbLp,&hp1,&aa,&aaRC,&r1,&rRC,&r2,&hp2,&deem,&fbRC,&fbHp }) s->clear(); idx=0; ph=held=t1=t2=toneS=avC=avE=y1=fbOut=peakIn=0; for (double& v : a) v=0; }
    double rnd() { rng^=rng>>12; rng^=rng<<25; rng^=rng>>27; return (double)(int64_t)(rng*0x2545F4914F6CDD1Dull)*(1.0/9223372036854775808.0); }
    void rechain (int Mn)
    {   // more or fewer chips at the same delay: the history is resampled, the repeats go on
        const int Mo=M; for (int i=0;i<Mo;++i) tmp[(size_t)i]=buf[(size_t)((idx+i)%Mo)];
        const double r=(double)Mo/Mn;
        for (int j=0;j<Mn;++j) { const double q=j*r; const int i0=(int)q, i1=std::min (i0+1,Mo-1); buf[(size_t)j]=tmp[(size_t)i0]+(q-i0)*(tmp[(size_t)i1]-tmp[(size_t)i0]); }
        for (int i=0;i<Mo;++i) tmp[(size_t)i]=drv[(size_t)((idx+i)%Mo)];
        for (int j=0;j<Mn;++j) drv[(size_t)j]=(float)tmp[(size_t)(int)(j*r)];
        M=Mn; idx=0;
    }
    static double line (double v, double bend)
    {   // one pass through the chips: even-order bend (bias), a little odd order, then the clipping of the buckets
        const double u=v/kLineClip, q=std::max (-1.0, std::min (1.0, u)), s=u-bend*q*q-0.5*bend*q*q*q, s2=s*s;
        return kLineClip*s/std::sqrt (std::sqrt (std::sqrt (1.0+s2*s2*s2*s2)));
    }
    double run (double x, double f, double T, double base, double sr, double ck, double hiss, bool echo, int age, double tLo, double tHi)
    {
        x = 7.0*std::tanh (x/7.0);                                    // preamp swing
        double v = inEm.tick (x) + fbLp.tick (f);                     // the node where input and feedback meet
        v = hp1.tick (v);
        // compressor: gain = ref / average (|its own output|); COMPANDER sets how much of it
        double gc = 1.0;
        if (ck>0.0) { avC += (std::fabs (y1)-avC)*avK; gc = std::min (kMaxGain, kRef/std::max (1e-9, avC)); if (ck<1.0) gc=std::pow (gc, ck); }
        double y = v*gc; y = 6.5*std::tanh (y/6.5); y1 = y;
        y = aaRC.tick (aa.tick (y));                                  // 1.36 at low frequencies, as in the circuit
        peakIn = std::fabs (y);
        a[3]=a[2]; a[2]=a[1]; a[1]=a[0]; a[0]=y;
        if (echo)
        {
            const double need = (base-gd)*kMinClock*(age ? 0.82 : 1.0)/unit;      // OLD: one chip down to 6.85 kHz (300 ms)
            const int cur=M/unit, up=(int) std::ceil (need*0.985), dn=(int) std::ceil (need*1.015); int want=cur; if (cur<up) want=up; else if (cur>std::max (1,dn)) want=dn;
            want=std::max (1, std::min (kBuf/unit, want)); if (want!=cur) rechain (want*unit);
        }
        fclk = std::max (500.0, std::min (600000.0, (M+1.5)/std::max (2e-5, T-gd-1.0/sr)));
        const double dt=fclk/sr; double rem=1.0, acc=0.0; const double bend = age ? 0.16 : echo ? 0.09 : 0.02;
        for (;;)
        {
            const double to=(1.0-ph)/dt;
            if (to>rem) { acc+=held*rem; ph+=rem*dt; break; }
            acc+=held*to; rem-=to; ph=0.0; const double q=1.0-rem;
            const double s=a[2]+0.5*q*(a[1]-a[3]+q*(2*a[3]-5*a[2]+4*a[1]-a[0]+q*(3*(a[2]-a[1])+a[0]-a[3])));
            const double o=buf[(size_t)idx]; buf[(size_t)idx]=line (s, bend); if (drv[(size_t)idx]>0.0f) gOut=drv[(size_t)idx]; drv[(size_t)idx]=(float)gNow; if (++idx>=M) idx=0;
            held = t1 + kLoss*(o-2*t1+t2) + hiss*1.732*rnd(); t2=t1; t1=o;    // charge left behind in the buckets, and the hiss
        }
        v = acc*(1.0/1.36);                                            // GAIN trims: unity from compressor output to expander input
        v = hp2.tick (r2.tick (rRC.tick (r1.tick (v))));
        // expander: gain = average (|its input|) / ref
        double ge = 1.0;
        if (ck>0.0) { avE += (std::fabs (v)-avE)*avK; ge = std::min (12.0, avE/kRef); if (ck<1.0) ge=std::pow (ge, ck); }
        v *= ge; v = 7.0*std::tanh (v/7.0);
        double b = fbHp.tick (fbRC.tick (v));
        toneS += (b-toneS)*toneK; b = toneS*tLo+(b-toneS)*tHi;
        fbOut = std::fabs (b)<1e-18 ? 0.0 : b;
        return deem.tick (v);
    }
    double toneK=0.1;
    /** Component values of the circuit for one mode and AGE, all states cleared. `c` 0 / 1 = left / right, `line` 1 = the second line of NOTE AUTO (its own hiss). */
    void configure (int mode, int age, double sr, int c, int line = 0)
    {
        const bool echo=mode==kEcho;
        const double sc = echo ? (age ? 0.76 : 1.0) : (age ? 2.2 : 3.2);          // same parts, scaled: OLD darker; the short modes reach about 11 kHz
        auto rc = [] (double hz) { return 1.0/(2*kPi*hz); };
        Chan& h=*this; const double C=2.7e-9;
    auto sk = [&] (Sec& s, double R1, double R2, double K, double dc) { const double q=sc; s.set (dc,0,0, 1.0, (C*(R1+R2)+C*R1*(1.0-K))/q, R1*R2*C*C/(q*q), sr); return C*(R1+R2)+C*R1*(1.0-K); };
    auto lp = [&] (Sec& s, double t) { s.set (1,0,0, 1,t,0, sr); return t; };
    auto hp = [&] (Sec& s, double hz) { const double t=rc (hz); s.set (0,t,0, 1,t,0, sr); };
    const double tz=100e3*1.2e-9; h.inEm.set (1,tz/sc,0, 1,0.5*tz/sc,0, sr); lp (h.fbLp, 0.5*tz/sc); hp (h.hp1, 36.0);
    double gd = sk (h.aa, 16.32e3,16e3,2.0,1.36) + sk (h.r1,16e3,16e3,1.0+33.2/24.3,1.0) + sk (h.r2,15e3,16e3,1.0+15.0/39.0,1.0);
    gd = gd/sc + lp (h.aaRC,1e3*33e-9/sc) + lp (h.rRC,470.0*47e-9/sc); hp (h.hp2, 24.0);
    lp (h.fbRC,1e3*47e-9/sc); hp (h.fbHp, 34.0);
    const double Ra=180e3/sc, Rb=330e3/sc, Ca=150e-12, Cb=120e-12;         // output de-emphasis (R43 || C28 || R44 + C29), unity at low frequencies
    h.deem.set (1,Rb*Cb,0, 1, Ra*Ca+Rb*Cb+Ra*Cb, Ra*Ca*Rb*Cb, sr); 
    gd += (Ra*Ca+Ra*Cb) - 0.5*tz/sc; h.gd = gd;                            // whole wet path at low frequencies
    h.unit = echo ? (age ? 2048 : 4096) : mode==kFlange ? 256 : 512; h.M=h.unit; h.clear(); h.lfo=0; h.rng=0x9E3779B97F4A7C15ull*(uint64_t)(c+1)|1; 
    h.avK=1.0-std::exp (-1.0/(0.010*sr)); h.toneK=1.0-std::exp (-2*kPi*1000.0/sr);
        if (line) h.rng^=0xC2B2AE3D27D4EB4Full;
    }
};
inline double minEchoSec (int age) { return 0.053*(age ? 0.55 : 1.0); }
inline double timeFor (int mode, int age, double ms)
{   // ECHO: 53 .. 1200 ms. The short modes sweep their own range with the same knob.
    const double u = std::log (std::max (20.0, std::min (1200.0, ms))/20.0)/std::log (60.0);
    if (mode==kChorus)  return 0.005*std::pow (5.0, u);        // 5 .. 25 ms
    if (mode==kVibrato) return 0.003*std::pow (4.0, u);        // 3 .. 12 ms
    if (mode==kFlange)  return 0.0010*std::pow (8.0, u);       // 1 .. 8 ms
    return std::max (minEchoSec (age), std::min (1.2, ms*0.001));
}
inline double modSpan (int mode) { return mode==kEcho ? 0.045 : mode==kChorus ? 0.35 : mode==kVibrato ? 0.45 : 0.80; }   // +- share of the delay at DEPTH 100 %
inline double hissVolts (int age) { return age ? 8.5e-4 : 4.8e-4; }     // volts rms at the line output, before the filters: two chips of 75 dB each leave about 72 dB in the band (NEW)
inline double lim (double x) { const double c=0.98, k=0.7, a=std::fabs (x); if (a<=k) return x; const double y=k+(c-k)*std::tanh ((a-k)/(c-k)); return x<0?-y:y; }
/** `lim` for the short modes (CHORUS, VIBRATO, FLANGE). Their oscillating loop is lopsided and loud, and limiting a lopsided wave leaves a constant offset (up to 0.04, 22 Dec 2026).
    The limiter's working point moves until what it adds has no mean. Below the limiter's knee `s` is 0 and the sound passes bit for bit. ECHO stays on `lim`: no offset there, sound approved. */
struct LimNoDc
{
    double s = 0.0;
    double tick (double x, double k) { const double y = lim (x-s); s += k*(y-x); if (std::fabs (s) < 1e-8) s = 0.0; return y; }
};

class Engine
{
public:
    void prepare (double s) { sr = s; for (auto& c : ch) { c.alloc(); } reset(); }
    void setParams (const Params& q) { p = q; }
    void reset() { mode = -1; configure(); snap = true; phase = 0; overload = 0; n = 0; }
    bool  overloaded() const { return overload > kLineClip; }
    double clockHz()   const { return clk; }
    int    stages()    const { return ch[0].M * 2; }

    void process (const float* inL, const float* inR, float* outL, float* outR, int num)
    {
        if (p.bypass) { for (int i=0;i<num;++i) { const float l=inL[i], r=inR[i]; outL[i]=l; outR[i]=r; } return; }
        if (p.mode != mode || p.age != age) { if (fade <= 0.0 || snap) { configure(); fadeDir = 1; } else fadeDir = -1; } else if (fadeDir < 0) fadeDir = 1;
        const bool echo = mode == kEcho, ping = p.stereo == kPingPong && echo, wide = p.stereo != kMono;
        const double tT = std::log (timeFor (mode, age, p.timeMs)), sm = 1.0 - std::exp (-1.0/(0.02*sr)), glide = std::log (2.0) * 10.0 / sr;
        const double tFb = std::max (0.0f, std::min (1.2f, p.feedback)), tMix = mode == kVibrato ? 1.0 : (double) p.mix;
        const double tG = levelGain (p.level), dep = std::max (0.0f, std::min (1.0f, p.depth));
        const double span = modSpan (mode);
        const double compK = echo ? std::max (0.0f, std::min (1.0f, p.comp)) : 0.0;
        const double hiss = hissVolts (age);
        if (snap) { lnT=tT; fb=tFb; mix=tMix; g=tG; tone=p.tone; width=p.widthMs; snap=false; fade=1.0; fadeDir=0; }
        for (int i=0;i<num;++i)
        {
            const double dl=inL[i], dr=inR[i];
            lnT += std::max (-glide, std::min (glide, tT-lnT)); fb+=(tFb-fb)*sm; mix+=(tMix-mix)*sm; g+=(tG-g)*sm; tone+=(p.tone-tone)*sm; width+=(p.widthMs-width)*sm;
            if (tMix==0.0 && mix<1e-7) mix=0.0;
            fade = std::max (0.0, std::min (1.0, fade + fadeDir/(0.008*sr))); const double fd = 0.5-0.5*std::cos (kPi*fade);
            phase += p.rateHz/sr; phase -= std::floor (phase);
            const double base = std::exp (lnT), kv = kVolt*g;
            double w[2];
            double x[2] = { dl*fd*kv, dr*fd*kv }, f[2] = { ch[0].fbOut, ch[1].fbOut };
            if (ping) { x[0]=0.5*(x[0]+x[1]); x[1]=0.0; std::swap (f[0], f[1]); }
            const double tl = std::pow (10.0, tone*0.3), lo = tone>0 ? 1.0/(tl*tl) : 1.0, hi = tone<0 ? tl*tl : 1.0;
            for (int c=0;c<2;++c)
            {
                Chan& h = ch[c]; double ph = phase + (wide && c ? 0.25 : 0.0); ph -= std::floor (ph);
                double l = p.shape==0 ? std::sin (2*kPi*ph) : 4.0*std::fabs (ph-0.5)-1.0;
                h.lfo += (l-h.lfo)*lfoK;                          // C37: the LFO's corner is rounded, fast rates get shallower
                double T = base;
                if (mode==kFlange) T = base*std::exp (h.lfo*dep*1.25); else T = base*(1.0+h.lfo*dep*span);
                if (p.stereo==kWide && c) T += width*0.001*(echo ? 1.0 : 0.1);
                w[c] = h.run (x[c], f[c]*fb, T, base, sr, compK, hiss, echo, age, lo, hi);
                if (c==0) clk = h.fclk;
                overload = std::max (overload, h.peakIn);
            }
            overload *= ovK;
            const double back = fd/kv;
            const double wl = lim (w[0]*back), wr = lim (w[1]*back);
            if (mix==0.0) { outL[i]=inL[i]; outR[i]=inR[i]; }
            else { outL[i]=(float)(dl*(1.0-mix)+wl*mix); outR[i]=(float)(dr*(1.0-mix)+wr*mix); }
        }
    }

private:
    void configure()
    {
        mode=p.mode; age=p.age; for (int c=0;c<2;++c) ch[c].configure (mode, age, sr, c);
        lfoK=1.0-std::exp (-2*kPi*9.0/sr); ovK=std::exp (-1.0/(0.060*sr)); snap = true;
    }

    Params p; Chan ch[2]; double sr=48000, lnT=0, fb=0, mix=0, g=1, tone=0, width=0, phase=0, fade=1, overload=0, clk=0, lfoK=1, ovK=1; int mode=-1, age=0, fadeDir=0; bool snap=true; int64_t n=0;
};
}
