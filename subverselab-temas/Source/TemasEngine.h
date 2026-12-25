// TemasEngine.h: the sound of TEMAS, ported line by line from the web prototype (prototype/js: state, wavetables, targets,
// voices, effects, search, engine). Plain C++, no JUCE, no allocation on the audio thread after prepare().
//
// Units follow the prototype: every control is 0..100 (S.* in state.js), system / pitch / shape are 0..2. The formulas are the
// prototype's own, except the contact (struct Chatter), which follows measured jack recordings since 24 Dec 2026, and two things
// the prototype did not have: HAVOC (TemasHavoc.h), which leaves the sound alone at 0, and the clean system HI-FI (TemasSmall.h,
// smallVoice below), which has its own way through and changes nothing in the other three. What the browser did outside its
// ScriptProcessor (the high pass, the spring, the lock sound, the compressor) lives in the processor.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include "TemasHavoc.h"
#include "TemasSmall.h"

namespace temas
{
constexpr double TAU = 6.283185307179586;

/** Math.random() of the prototype: a fast xorshift, one per engine (seeded, so tests repeat). */
struct Rand
{
    uint32_t s = 0x2545F491u;
    double operator()() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (double) (s >> 8) * (1.0 / 16777216.0); }
};

//==============================================================================
// Wavetables: odd-heavy mains buzz (A) and full-harmonic buzz (B), band-limited by harmonic count (wavetables.js)
constexpr int N = 2048;
struct Tables
{
    static constexpr int KS[7] { 120, 60, 30, 16, 8, 4, 2 };
    std::array<std::vector<float>, 7> A, B, C;   // C: the round hum of a small set
    std::vector<float> HW;   // Hann window, 1025 points

    /** One set for every instance (first made by an Engine's constructor, never on the audio thread). */
    static const Tables& shared() { static const Tables t; return t; }

    Tables()
    {
        for (int i = 0; i < 7; ++i) { A[(size_t) i] = mk (KS[i], 0.35); B[(size_t) i] = mk (KS[i], 1.0); C[(size_t) i] = mk (KS[i], 0.6, 1.7); }
        HW.resize (1025);
        for (int i = 0; i <= 1024; ++i) HW[(size_t) i] = (float) (0.5 - 0.5 * std::cos (TAU * i / 1024.0));
    }
    static std::vector<float> mk (int K, double ev, double fall = 0.85)
    {
        std::vector<double> t ((size_t) N + 1, 0.0);
        for (int k = 1; k <= K; ++k)
        {
            const double a = ((k % 2) ? 1.0 : ev) / std::pow ((double) k, fall), p = std::fmod ((double) k * k * 0.731, TAU);
            for (int i = 0; i < N; ++i) t[(size_t) i] += a * std::sin (TAU * k * i / N + p);
        }
        double pk = 0.0;
        for (int i = 0; i < N; ++i) pk = std::max (pk, std::abs (t[(size_t) i]));
        std::vector<float> out ((size_t) N + 1);
        for (int i = 0; i < N; ++i) out[(size_t) i] = (float) (t[(size_t) i] / pk);
        out[(size_t) N] = out[0];
        return out;
    }
    const float* pick (bool full, double f, double sr) const { return pick (full ? B : A, f, sr); }
    static const float* pick (const std::array<std::vector<float>, 7>& set, double f, double sr)
    {
        for (int i = 0; i < 7; ++i) if (f * KS[i] < sr * 0.45) return set[(size_t) i].data();
        return set[6].data();
    }
    static double look (const float* t, double ph)
    {
        const double x = ph * N;
        const int k = std::clamp ((int) x, 0, N - 1);
        return t[k] + (t[k + 1] - t[k]) * (x - k);
    }
};

//==============================================================================
// Sweet spots, from a seeded random generator (targets.js). Same seed = same spots as the prototype.
struct Mulberry
{
    uint32_t a;
    double operator()()
    {
        a += 0x6D2B79F5u;
        uint32_t t = a;
        t = (t ^ (t >> 15)) * (t | 1u);
        t = (t + (t ^ (t >> 7)) * (t | 61u)) ^ t;
        return (double) (t ^ (t >> 14)) / 4294967296.0;
    }
};

inline const char* const kNames[14] { "VIZ", "ZIRR", "\xc3\x87IT", "HIRR", "DIRR", "CIZ", "TIK", "FIRR", "PIT", "KLAK", "ZONK", "VINN", "TIRR", "GIRR" };

struct Target
{
    double p[4] {};
    int name = 0;           // index into kNames
    double h = 0, q = 0, razor = 0, sub = 0, rhd = 0, gd = 0;
    int rh = 0;
    int ng = 0;
    double grit[10][2] {};
};

struct Targets
{
    std::array<Target, 5> t;
    int count = 0;
    int seed = 0;

    void make (int s)
    {
        seed = s;
        Mulberry r { (uint32_t) (s * 7919 + 13) };
        int nm[14];
        for (int i = 0; i < 14; ++i) nm[i] = i;
        for (int i = 13; i > 0; --i) { const int j = (int) std::floor (r() * (i + 1)); std::swap (nm[i], nm[j]); }
        count = 0;
        int guard = 0;
        while (count < 5 && guard++ < 500)
        {
            double p[4];
            for (auto& v : p) v = 0.1 + 0.8 * r();
            bool near = false;
            for (int k = 0; k < count && ! near; ++k)
            {
                double s2 = 0.0;
                for (int d = 0; d < 4; ++d) s2 += (t[(size_t) k].p[d] - p[d]) * (t[(size_t) k].p[d] - p[d]);
                near = std::sqrt (s2) < 0.35;
            }
            if (near) continue;
            Target x;
            for (int d = 0; d < 4; ++d) x.p[d] = p[d];
            x.ng = (int) std::floor (r() * 10);
            for (int k = 0; k < x.ng; ++k) { x.grit[k][0] = r(); x.grit[k][1] = 0.001 + r() * 0.008; }
            x.name = nm[count];
            x.h = 2 + std::floor (r() * 14);
            x.q = 2 + r() * 10;
            x.razor = r() * 0.8;
            x.sub = r() * 0.6;
            x.rh = (int) std::floor (r() * 4) * 2;
            x.rhd = 0.25 + 0.5 * r();
            x.gd = 0.4 + 0.6 * r();
            t[(size_t) count++] = x;
        }
    }
};

//==============================================================================
/** One rubbing contact as a renewal process: it stays closed for a while, opens for a while, and so on. Durations come from
    the recordings in reference/jack (24 Dec 2026): closed pieces of 7-18 ms in bursts with longer holds between them, gaps of
    2-6 ms, one gap in ten 16-90 ms; how often it opens was set by measuring both with reference/analysis/gate.py. The prototype tossed a coin per sample, which gave neither the bursts nor the long gaps. */
struct Chatter
{
    static constexpr double shortOn = 0.012, shortGap = 0.0042, longGap = 0.043;   // means in seconds
    /** How a contact behaves here. cuts: openings per second at rest; burst: share of short closed pieces; tail: share of long gaps. */
    struct Feel
    {
        double hazard = 0, burst = 0, tail = 0;
        Feel (double cuts, double burstShare, double tailShare) : burst (burstShare), tail (tailShare)
        {
            const double fixed = burst * shortOn + (1 - tail) * shortGap + tail * longGap;
            hazard = cuts <= 0 ? 0.0 : (1 - burst) * cuts / std::max (0.1, 1 - cuts * fixed);
        }
    };

    bool on = false, brief = false;
    double left = -1;   // open or brief: seconds; a long hold: units of an exponential, so a turned knob acts at once

    /** One sample. motion: extra openings per second while the plug moves; heal: how much faster a gap closes. True = it changed. */
    template <typename R> bool step (bool inside, const Feel& f, double motion, double heal, double dt, R& rnd)
    {
        if (! inside) { const bool was = on; on = false; left = -1; return was; }
        if (! on)
        {
            if (left < 0) left = 0.0006 * expo (rnd);   // just arrived
            left -= dt * heal;
            if (left > 0) return false;
            on = true;
            brief = rnd() < f.burst;
            left = brief ? 0.010 * spread (rnd, 0.6) : expo (rnd);
            return true;
        }
        left -= brief ? dt : f.hazard * dt;
        if (left > 0 && (motion < 0.01 || rnd() >= motion * dt)) return false;
        on = false;
        left = rnd() < f.tail / heal ? 0.016 * std::pow (90.0 / 16.0, rnd()) : 0.0035 * spread (rnd, 0.6);
        return true;
    }
    /** Seats the contact: no more brief pieces, an open gap closes now. */
    void seat() { if (on) brief = false; else left = std::min (left, 0.0005); }

private:
    template <typename R> static double expo (R& rnd) { return -std::log (1.0 - rnd() * 0.999999); }
    /** Log-normal around 1 (sigma in natural log units). */
    template <typename R> static double spread (R& rnd, double sigma)
    {
        const double a = std::sqrt (2 * expo (rnd)), b = std::cos (TAU * rnd());
        return std::exp (sigma * a * b);
    }
};

constexpr double RL = 0.1, RR = 0.34;
inline double dist (const double* a, const double* b)
{
    return std::sqrt ((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]) + 0.5 * (a[3] - b[3]) * (a[3] - b[3]));
}

//==============================================================================
// Speakers of each system (state.js). off: contact offset in mm, tail: tail length factor, dl: distance delay in ms
struct Speaker { const char* id; double pan, lp, hp, dl, off, tail, g; };
struct System { const char* name; int count; Speaker sp[5]; };
inline const System kSystems[4] {
    { "GUITAR", 1, { { "AMP", 0, 4500, 90, 0, 0, 1, 1.2 } } },
    { "PHONES", 2, { { "L", -1, 12000, 30, 0, 0, 1, 1 }, { "R", 1, 12000, 30, 0, 3.5, 1.6, 1 } } },
    { "PA", 5, { { "SUB", 0, 140, 28, 4, .8, 2, 1.3 }, { "L", -.85, 9000, 70, 0, 0, 1, .85 }, { "R", .85, 9000, 70, .6, -.6, .8, .85 },
                 { "MON L", -.4, 5000, 250, 9, 1.6, .4, .75 }, { "MON R", .45, 5000, 250, 12, -1.2, 1.4, .75 } } },
    { "HI-FI", 2, { { "L", -.8, 16000, 20, 0, 0, 1, 1 }, { "R", .8, 16000, 20, 0, 1.2, 1.3, 1 } } }   // the boxes themselves: struct Cone
};
constexpr int kHiFi = 3;

/** Every control, in the prototype's units. */
struct Params
{
    double depth = 50, angle = 50, pressure = 50, hum = 50;
    double cutoff = 70, reso = 25, env = 40, decay = 35;
    int system = 1;
    double contact = 95, attack = 6, release = 20, oxide = 20, body = 60, ground = 5;
    int pitch = 0;
    double spread = 50, tail = 40, razor = 60, vary = 40;
    double stretch = 0, grain = 45, dirt = 10, orbit = 20, rate = 25;
    int shape = 0;
    double drive = 35;
    double havoc = 0, slam = 60, growl = 50, swarm = 45, howl = 30, starve = 25;
    bool listen = false;
};

/** A locked sound, as the voices read it. Written by the message thread without a lock: len is set to 0 first and published
    last, the buffer never moves, so a reader can at worst hear one torn block, never read outside it. */
struct SlotData
{
    static constexpr int capacity = 160002;   // 0.812 s at 192 kHz + the wrap sample
    std::vector<float> data = std::vector<float> ((size_t) capacity, 0.0f);
    std::atomic<int> len { 0 };
    std::atomic<double> f0 { 50.0 }, sr { 44100.0 };
    std::atomic<int> key { -1 };              // seed * 8 + spot, -1 = empty
    std::array<std::vector<float>, Layers::count> layer;    // for HI-FI: 1 .. count - 1, the loop for higher keys
    std::array<std::atomic<int>, Layers::count> layerLen {};

    SlotData() { for (int k = 1; k < Layers::count; ++k) layer[(size_t) k].assign ((size_t) Layers::sizeOf (k, capacity), 0.0f); }
    /** Message thread, before len is published: the layers of the loop that lies in data. */
    void makeLayers (int n)
    {
        layerLen[0] = n;
        for (int k = 1; k < Layers::count; ++k)
        {
            const int size = Layers::sizeOf (k, n);
            Layers::make (k == 1 ? data.data() : layer[(size_t) k - 1].data(), layerLen[(size_t) k - 1], k, layer[(size_t) k].data(), size);
            layerLen[(size_t) k] = size;
        }
    }
    const float* loop (int k) const { return k == 0 ? data.data() : layer[(size_t) k].data(); }
};

//==============================================================================
class Engine
{
public:
    // Events for the message thread.
    std::atomic<int> lockCount { 0 };        // bumped at every lock
    std::atomic<int> lockSpot { -1 };        // the spot of the last lock
    std::atomic<int> selectRequest { -1 };   // the spot was already in this slot: select it
    std::atomic<bool> captureReady { false };
    std::atomic<int> seedRequest { 1 };      // SHUFFLE: the message thread asks, the audio thread regenerates
    // Read by the panel.
    std::atomic<bool> uiLocked { false }, uiCapturing { false };
    std::atomic<int> uiSpot { -1 }, uiNearest { 0 }, uiSeed { 1 };
    std::atomic<float> uiBest { 1.0f }, uiEnv { 0.0f };
    std::atomic<float> uiMeter[5] {};
    std::atomic<float> uiVoiceD[4] {};
    std::atomic<bool> uiVoiceOn[4] {};
    std::atomic<int> arcCount { 0 };
    std::atomic<int> uiSystem { 1 };
    /** The search knobs are being moved by the product (a preset, a session, an undo), not by a hand: no search sound.
        holdMoves counts while it lasts, resyncPv covers the first block after it. */
    std::atomic<int> holdMoves { 0 };
    std::atomic<bool> resyncPv { true };
    std::atomic<bool> dropCapture { false };   // the sound being taken belongs to a state that is gone
    std::atomic<int> placeRequest { -1 };    // seed * 8 + spot: the search knobs were put on this spot: locked, without a sound
    std::atomic<bool> slotsChanged { false };   // the slots hold other sounds now: playing notes take their pitch from them
    std::atomic<float> uiSupply { 1.0f }, uiHavoc { 0.0f };
    std::atomic<float> tidy { 0.0f };         // 1: HI-FI, and HAVOC leaves it alone: the output stage must not bend it either
    std::atomic<int> slamCount { 0 };

    /** The finished capture, waiting for the message thread (valid while captureReady). */
    std::vector<float> captured;
    int capturedLen = 0, capturedSpot = 0, capturedSeed = 0;
    double capturedF0 = 50.0, capturedSr = 44100.0;

    const Tables& tables() const { return tb; }
    const Targets& targets() const { return TG; }

    Engine() { TG.make (1); }
    void setSlots (SlotData* s) { slots = s; }
    /** Any thread: the audio thread makes the new spots at its next block (not during a capture). */
    void setSeed (int s) { seedRequest = s; }

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        capBuf.assign ((size_t) (0.85 * sr) + 64, 0.0f);
        captured.assign ((size_t) (0.85 * sr) + 64, 0.0f);
        havoc.prepare (sr);
        cone[0].set (sr, 1.0); cone[1].set (sr, 1.04); ear.set (sr / skip, 1.0);
        reset();
    }

    void reset()
    {
        for (auto& v : V) v = Voice {};
        SR = Search {};
        std::fill (std::begin (SS), std::end (SS), 0.0);
        std::fill (std::begin (PLP), std::end (PLP), 0.0);
        std::fill (std::begin (PHP), std::end (PHP), 0.0);
        std::fill (std::begin (MET), std::end (MET), 0.0);
        for (auto& b : DLB) b.fill (0.0f);
        dw = 0;
        for (auto& c : cone) c.clear();
        std::fill (RBL.begin(), RBL.end(), 0.0f);
        std::fill (RBR.begin(), RBR.end(), 0.0f);
        for (auto& g : G) g = Grain {};
        w = 0; P = 0; gT = 0; lfoPh = 0; rnd = 0; rndP = 0; hold = 0; hL = 0; hR = 0;
        grainReset = false;
        touchLeft = 0;
        resyncPv = true;
        sysCur = -1;
        havoc.reset();
        wild = 0; lastKey = 110; coming = 0;
        std::fill (std::begin (lateL), std::end (lateL), 0.0); std::fill (std::begin (lateR), std::end (lateR), 0.0);
        lateW = 0;
    }

    // MIDI ----------------------------------------------------------------------------------------------------------------
    void noteOn (int n, double vel, int slot, const Params& S)
    {
        applySystem (S.system);
        const bool soft = sysCur == kHiFi;
        const int reach = soft ? (int) V.size() : 4;      // HI-FI lets sounds die away: it needs more of them
        Voice* v = nullptr;
        for (int i = 0; i < reach && v == nullptr; ++i) if (! V[(size_t) i].on) v = &V[(size_t) i];
        if (v == nullptr)
        {
            auto rank = [soft] (const Voice& x) { return x.age + (soft && x.gate ? (int64_t) 1 << 40 : 0); };     // the oldest, in HI-FI one that was let go first
            v = &V[0];
            for (int i = 1; i < reach; ++i) if (rank (V[(size_t) i]) < rank (*v)) v = &V[(size_t) i];
        }
        const double cut[2] { v->on ? v->sp[0].was : 0.0, v->on ? v->sp[1].was : 0.0 };    // HI-FI: the note that has to go does not break off
        const System& sy = kSystems[sysCur];
        const int M = sy.count;
        const double spr = S.spread / 100.0, vr = S.vary / 100.0;
        const int ling = (int) std::floor (rnd01() * M);
        for (int i = 0; i < M; ++i)
        {
            const Speaker& c = sy.sp[i];
            Contact s;
            s.off = c.off * spr * 1.6 + (rnd01() - 0.5) * vr * 3;
            s.oxf = 1 + (rnd01() - 0.5) * vr;
            s.tf = std::max (0.05, (1 + (c.tail - 1) * spr * 1.5) * (M > 1 ? (i == ling ? 1 + 3 * vr : 1 - 0.6 * vr) : 1.0) * std::pow (2.0, (rnd01() - 0.5) * vr));
            s.tph = rnd01();
            v->sp[(size_t) i] = s;
        }
        v->sl = (slots != nullptr && slot >= 0 && slot < 4 && slots[slot].len.load() > 2) ? &slots[slot] : nullptr;
        v->on = true; v->gate = true; v->n = n; v->vel = vel; v->d = 0; v->tfP = -4; v->vs = 0; v->age = ++age; v->ph = rnd01();
        v->pos = v->sl ? rnd01() * v->sl->len.load() : 0.0;
        v->fe = 1; v->ic1 = 0; v->ic2 = 0; v->ic3 = 0; v->ic4 = 0;
        v->slammed = false; v->pulled = true; v->feed = 0;
        for (auto& h : v->head) h = v->sl ? wildRnd() * v->sl->len.load() : 0.0;
        for (auto& s : v->sp) s.bph = v->ph;
        if (soft)
        {
            v->head[0] = v->head[1] = v->pos;      // both boxes begin together, then drift apart
            v->fe = 0.35 + 0.65 * vel;             // a light touch sounds rounder
            for (size_t i = 0; i < 2; ++i) v->sp[i].left = cut[i];
        }
        setPitch (*v, S.pitch);
        if (soft) coming += foretell (*v, S);
        lastKey = v->key;
        grainReset = true;
    }
    void noteOff (int n) { for (auto& v : V) if (v.on && v.gate && v.n == n) v.gate = false; }
    void allNotesOff() { for (auto& v : V) if (v.on) v.gate = false; }
    void updatePitch (int pitch) { for (auto& v : V) if (v.on) setPitch (v, pitch); }

    /** HI-FI: the power that the notes struck since the last call are going to have at the louder box, for the hand on the volume. */
    double takeComing() { return std::exchange (coming, 0.0); }

    // Audio ---------------------------------------------------------------------------------------------------------------
    /** Renders n samples into L and R (overwrites). The prototype's proc(), with the block-level search done per call. */
    void process (float* OL, float* OR, int n, const Params& S, float* OLow = nullptr)
    {
        if (dropCapture.exchange (false)) SR.cap = false;
        // SHUFFLE asked by the message thread (not during a capture, as in the prototype)
        if (const int sq = seedRequest.load(); sq != TG.seed && ! SR.cap)
        {
            TG.make (sq);
            SR.locked = false; SR.acc = 0;
            uiSeed = sq;
        }
        if (slotsChanged.exchange (false)) for (auto& v : V) if (v.on) setPitch (v, S.pitch);
        applySystem (S.system);
        const System& sy = kSystems[sysCur];
        const int M = sy.count;
        const double ox = S.oxide / 100, gnd = S.ground / 100, body = S.body / 100, g = 1 + S.drive / 100 * 24, gN = 0.5 / std::tanh (0.5 * g);
        const double edge = 120, dt = 1 / sr, tC = S.contact / 100;
        const double aT = (5 + 800 * std::pow (S.attack / 100, 2)) / 1000 * sr, rT = (5 + 800 * std::pow (S.release / 100, 2)) / 1000 * sr;
        const double tailLen = 0.03 * std::pow (267.0, S.tail / 100), rz = S.razor / 100, aRz = std::min (1.0, TAU * 500 / sr);
        const double cut = 40 * std::pow (450.0, S.cutoff / 100), kq = 2 - 1.92 * (S.reso / 100), eAmt = S.env / 100 * 6,
                     feD = std::exp (-1 / ((0.02 * std::pow (150.0, S.decay / 100)) * sr));
        const double st = S.stretch / 100, wet = std::min (1.0, st * 1.4), spd = 1 - 0.97 * st, gk = S.grain / 100;
        const int glen = (int) std::lround ((0.02 + 0.23 * gk) * sr), hop = std::max (64, glen >> 2), lagMin = (int) std::lround (glen * 1.4 + 0.035 * sr);
        const double dirt = S.dirt / 100, orb = S.orbit / 100, rate = 0.05 * std::pow (240.0, S.rate / 100);
        const int shp = S.shape;
        const bool soft = sysCur == kHiFi;
        const Small quiet (S, sr);
        const SmallAmp smallAmp (S.drive / 100);
        double cLP[5], cHP[5], gL[5], gR[5];
        int dS[5];
        for (int m = 0; m < M; ++m)
        {
            const Speaker& c = sy.sp[m];
            const double pa = (c.pan + 1) * TAU / 8;
            cLP[m] = 1 - std::exp (-TAU * c.lp / sr); cHP[m] = 1 - std::exp (-TAU * c.hp / sr); dS[m] = (int) std::lround (c.dl * sr / 1000);
            gL[m] = std::cos (pa) * c.g; gR[m] = std::sin (pa) * c.g;
        }
        for (auto& v : V) if (v.on) for (int m = 0; m < M; ++m) { auto& s = v.sp[(size_t) m]; s.a = std::min (1.0, TAU * 250 * std::pow (36.0, s.br) / sr);
            // OXIDE: a tip that is only touched opens 18 times a second at 20, 38 at 100 (gate.py hears about
            // a third of them: 10 at OXIDE 50, as on the faulty jack and the broken cable); a seated plug stays playable
            const double oxs = std::min (1.0, ox * s.oxf);
            s.rub = Chatter::Feel (40 * (1 - std::exp (-3 * oxs)), 0.7 * std::min (1.0, oxs * 10), 0.1);
            s.seat = Chatter::Feel (3 * oxs, 0.7 * oxs, 0.1 * oxs);
            if (soft) s.fall = std::exp (-dt / (quiet.fade + quiet.ring * std::clamp (s.tf, 0.6, 1.8)));
        }
        if (grainReset) { P = (double) w - std::round (0.004 * sr); grainReset = false; }

        // search: nearest sweet spot and lock detection, once per call
        const double pv[4] { S.depth / 100, S.angle / 100, S.pressure / 100, S.hum / 100 };
        bool moved = false;
        for (int d = 0; d < 4; ++d) { moved = moved || std::abs (pv[d] - lastPv[d]) > 1e-9; lastPv[d] = pv[d]; }
        // The prototype: a search knob touched in the last 1.5 s. A session or preset being opened is not a touch.
        if (resyncPv.exchange (false) || holdMoves.load() > 0) touchLeft = 0;
        else if (moved) touchLeft = (int64_t) (1.5 * sr);
        if (const int at = placeRequest.exchange (-1); at >= 0 && at / 8 == TG.seed && at % 8 < TG.count && ! SR.cap) { SR.locked = true; SR.j = at % 8; SR.s = 1; SR.acc = 0; }
        double best = 1e9; int bj = 0;
        for (int j = 0; j < TG.count; ++j) { const double d = dist (pv, TG.t[(size_t) j].p); if (d < best) { best = d; bj = j; } }
        SR.best = best;
        const bool audible = S.listen || touchLeft > 0 || SR.cap;
        touchLeft = std::max<int64_t> (0, touchLeft - n);
        if (SR.locked && ! SR.cap && dist (pv, TG.t[(size_t) SR.j].p) > RL * 1.6) SR.locked = false;
        const double sT = SR.locked ? 1.0 : std::max (0.0, std::min (1.0, 1 - (best - RL) / (RR - RL)));
        if (! SR.locked && audible && sT >= 0.97) { SR.acc += n / sr; if (SR.acc >= 0.25) doLock (bj); }
        else SR.acc = 0;
        const int jj = SR.locked ? SR.j : bj;
        const Target& lt = TG.t[(size_t) jj];
        const double lf = 40 * std::pow (2.0, lt.p[3]);
        const int loopLen = std::max (1, (int) std::lround (std::max (1.0, (double) std::lround (0.8 * lf)) * sr / lf));
        const double envT = audible ? 1 : 0;
        const bool doSearch = audible || SR.env > 1e-4;

        // HAVOC: one hand on SLAM, GROWL, SWARM, HOWL and STARVE, and on the amp
        const double hv = S.havoc / 100, glide = 1 - std::exp (-1 / (0.012 * sr));
        if (hv <= 0 && wild < 1e-4) { if (wild > 0) { wild = 0; havoc.reset(); } }
        const bool rage = hv > 0 || wild > 0;
        if (rage)
        {
            bool in = audible;   // a plug that is in, or the search: the rig can howl
            for (auto& v : V) in = in || (v.on && v.d > 0);
            havoc.block (n, { wild, S.drive / 100, wild * S.growl / 100, wild * S.howl / 100, wild * S.starve / 100, activeVoices() > 0 ? lastKey : lf, in, sysCur });
        }
        const double kSlam = S.slam / 100, kSwarm = S.swarm / 100;
        const double cents[6] { -11, 11, -21, 21, -38, 38 };
        double tune[6], buzzTune[5];
        for (int k = 0; k < 6; ++k) tune[k] = std::pow (2.0, cents[k] * kSwarm * hv / 1200);
        for (int m = 0; m < 5; ++m) buzzTune[m] = std::pow (2.0, cents[(m * 3 + 1) % 6] * kSwarm * hv / 1200);

        for (int i = 0; i < n; ++i)
        {
            if (rage) wild += (hv - wild) * glide;
            const double sw = rage ? wild * kSwarm : 0.0;
            double thump = 0, crack = 0, mouth = 0;
            lfoPh += rate / sr;
            bool wrapped = false;
            if (lfoPh >= 1) { lfoPh -= 1; wrapped = true; }
            double l;
            if (shp == 0) l = std::sin (TAU * lfoPh);
            else if (shp == 1) l = 1 - 4 * std::abs (lfoPh - 0.5);
            else { if (wrapped) { rndP = rnd; rnd = rnd01() * 2 - 1; } l = rndP + (rnd - rndP) * std::min (1.0, lfoPh * 4); }

            double srch = 0;
            if (doSearch)
            {
                SR.s += (sT - SR.s) * (SR.locked ? 0.01 : 0.0006);
                SR.env += (envT - SR.env) * 0.0008;
                const double raw = searchSample (jj, loopLen, S);
                if (SR.cap)
                {
                    if (SR.capDelay > 0) SR.capDelay--;
                    else { capBuf[(size_t) SR.capI++] = (float) raw; if (SR.capI >= SR.capL + SR.capX) finishCapture(); }
                }
                srch = raw * SR.env;
            }

            for (int m = 0; m < M; ++m) SS[m] = 0;
            // HI-FI: what goes round the listener (ORBIT) comes nearer and goes away, so its pitch moves too, a quarter turn apart in the two boxes
            const double sway[2] { soft ? 1 + 0.0081 * orb * std::sin (TAU * lfoPh) : 1.0, soft ? 1 + 0.0081 * orb * std::cos (TAU * lfoPh) : 1.0 };
            for (auto& v : V)
            {
                if (! v.on) continue;
                const double vg = 0.4 + 0.6 * v.vel;
                double feed = 0;
                bool alive = false;
                if (soft) alive = smallVoice (v, quiet, sway, sw, tune, buzzTune, feed);
                else
                {
                    const double tg = v.gate ? tC : 0, step = v.gate ? (1.6 - v.vel) / aT : 1 / rT;
                    if (v.d < tg) v.d = std::min (tg, v.d + step); else if (v.d > tg) v.d = std::max (tg, v.d - step);
                    const double tf = -4 + 35 * v.d, vv = std::abs (tf - v.tfP) * sr;
                    v.tfP = tf; v.vs += (vv - v.vs) * 0.003;
                    v.ph += v.f / sr; if (v.ph >= 1) v.ph -= 1;
                    const float* tb2 = v.tab;
                    const double wv = Tables::look (tb2, v.ph);
                    // signal: the locked sound (or a plain tone), through the voice filter
                    double raw;
                    const int slen = v.sl ? std::min (v.sl->len.load (std::memory_order_acquire), SlotData::capacity - 2) : 0;
                    if (slen > 2)
                    {
                        v.pos += v.rate;
                        if (v.pos >= slen) v.pos = std::fmod (v.pos, (double) slen);
                        const int ip = (int) v.pos;
                        const double fr = v.pos - ip;
                        const float* d = v.sl->data.data();
                        raw = d[ip] + (d[ip + 1] - d[ip]) * fr;
                    }
                    else raw = std::sin (TAU * v.ph) * 0.55 + std::sin (2 * TAU * v.ph) * 0.15;
                    double other = raw;   // SWARM: every second speaker hears other copies
                    if (sw > 0 && slen > 2)
                    {
                        double side[2] { 0, 0 };
                        const float* d = v.sl->data.data();
                        for (int k = 0; k < 6; ++k)
                        {
                            double& at = v.head[(size_t) k];
                            at += v.rate * tune[k];
                            if (at >= slen) at = std::fmod (at, (double) slen);
                            const int ip = (int) at;
                            side[k & 1] += d[ip] + (d[ip + 1] - d[ip]) * (at - ip);
                        }
                        const double own = 1 - 0.4 * sw;
                        other = raw * own + side[1] * 0.5 * sw;
                        raw = raw * own + side[0] * 0.5 * sw;
                    }
                    v.fe *= feD;
                    const double fc = std::min (sr * 0.45, cut * std::pow (2.0, eAmt * v.fe)), fg = std::tan (TAU / 2 * fc / sr),
                                 b1 = 1 / (1 + fg * (fg + kq)), b2 = fg * b1, b3 = fg * b2;
                    const double u3 = raw - v.ic2, u1 = b1 * v.ic1 + b2 * u3, u2 = v.ic2 + b2 * v.ic1 + b3 * u3;
                    v.ic1 = 2 * u1 - v.ic1; v.ic2 = 2 * u2 - v.ic2;
                    double sigB = u2;
                    if (sw > 0)
                    {
                        const double w3 = other - v.ic4, w1 = b1 * v.ic3 + b2 * w3, w2 = v.ic4 + b2 * v.ic3 + b3 * w3;
                        v.ic3 = 2 * w1 - v.ic3; v.ic4 = 2 * w2 - v.ic4;
                        sigB = w2;
                    }
                    else { v.ic3 = v.ic1; v.ic4 = v.ic2; }
                    const double sigA = u2;
                    alive = v.gate || v.d > 0;
                    for (int m = 0; m < M; ++m)
                    {
                        Contact& s = v.sp[(size_t) m];
                        const double t = (v.gate || v.d > 0) ? tf + s.off : -4.0,   // let go: the plug is out, whatever SPREAD says (else the note never ends)
                                     oxs = std::min (1.0, ox * s.oxf);
                        const double move = v.vs * (0.6 + 4 * oxs), heal = 1 + v.vs / 100;   // a moving plug scrapes: many openings, short ones
                        const bool gBT = t > 0 && t < 15, gBS = t > 13, gST = t >= 27;
                        const auto& rub = s.rub; const auto& seat = s.seat;
                        if (s.bt.step (gBT, rub, move + ((t < 0.6 || t > 14.4) ? edge : 0), heal, dt, random))
                        { s.pop += (rnd01() * 2 - 1) * 0.22 * (0.5 + oxs); s.crk = 0.25 + 0.5 * rnd01(); arcCount.fetch_add (1, std::memory_order_relaxed); }
                        if (s.bs.step (gBS, seat, move + (t < 13.6 ? edge : 0), heal, dt, random))
                        { s.pop += (rnd01() * 2 - 1) * 0.18 * (0.5 + oxs); s.crk = 0.25 + 0.5 * rnd01(); arcCount.fetch_add (1, std::memory_order_relaxed); }
                        if (s.st.step (gST, seat, move + (t < 27.6 ? edge : 0), heal, dt, random))
                        { s.pop += (rnd01() * 2 - 1) * 0.2 * (0.5 + oxs); if (s.st.on && s.bs.on) s.th += 0.45; s.crk = 0.25 + 0.5 * rnd01(); arcCount.fetch_add (1, std::memory_order_relaxed); }
                        double h = 0, b = 0.3, sg = 0;
                        if (s.bt.on && s.bs.on) h = 0;
                        else if (s.bt.on) { h = 0.45 + 0.4 * body; b = 0.55 + 0.45 * body; }
                        else if (s.st.on) { sg = 1; if (s.bs.on) { h = gnd * 0.3; b = 0.35; } else { h = 0.5 + 0.3 * body; b = 1; } }
                        else if (s.bs.on) { h = 0.006 + gnd * 0.05; b = 0.2; }
                        else if (gBT) { h = 0.008 * (0.45 + 0.4 * body); b = 0.55 + 0.45 * body; }   // open: a little hum leaks through; DRIVE lifts it to about -25 dB
                        s.hl += (h - s.hl) * 0.2; s.sg += (sg - s.sg) * 0.2; s.br += (b - s.br) * 0.004;
                        double wvm = wv;
                        if (sw > 0)
                        {
                            s.bph += v.f * buzzTune[m] / sr; if (s.bph >= 1) s.bph -= 1;
                            wvm = wv * (1 - 0.45 * sw) + Tables::look (tb2, s.bph) * 0.8 * sw;
                        }
                        s.lpv += (wvm - s.lpv) * s.a;
                        const double sig = M == 1 ? (sw > 0 ? 0.5 * (sigA + sigB) * (1 + 0.4 * sw) : sigA) : m == 0 && M == 5 ? 0.5 * (sigA + sigB) : ((M == 5 ? m - 1 : m) & 1) != (m > 2) ? sigB : sigA;
                        s.pop *= 0.994; s.th *= 0.9992; s.crk *= 0.92;
                        double o = (s.hl * s.lpv + s.sg * sig) * vg + s.pop + s.th + s.crk * (rnd01() * 2 - 1);
                        // tail: when a speaker loses its feed after release, it may keep a flat razor buzz
                        const double tgt = h + sg;
                        const bool isA = tgt > 0.06;
                        if (isA) s.last = tgt;
                        else if (s.act && ! v.gate)
                        {
                            const double L0 = std::min (0.9, s.last) * vg;
                            if (L0 > s.tl) { s.tl = L0; s.tl0 = L0; }
                            const double T = std::max (0.01, tailLen * s.tf);
                            s.hold = (int64_t) std::lround (T * 0.7 * sr); s.rel = std::exp (-1 / (T * 0.3 * sr));
                        }
                        s.act = isA;
                        if (s.tl > 1e-4)
                        {
                            const double fT = v.f * (s.hold > 0 ? 1 : 0.85 + 0.15 * s.tl / s.tl0);
                            s.tph += fT / sr; if (s.tph >= 1) s.tph -= 1;
                            const double tw = Tables::look (tb2, s.tph), cl = std::tanh (tw * 6);
                            s.hpz += (cl - s.hpz) * aRz;
                            o += s.tl * ((1 - rz) * tw * 0.7 + rz * (cl - s.hpz) * 1.2);
                            if (s.hold > 0) s.hold--; else s.tl *= s.rel;
                            alive = true;
                        }
                        if (s.hl > 1e-4 || s.sg > 1e-4 || std::abs (s.pop) + std::abs (s.th) + s.crk > 1e-4) alive = true;
                        SS[m] += o;
                        feed += std::min (1.0, s.hl + s.sg);
                    }
                }
                if (rage)
                {
                    v.feed += (feed / M - v.feed) * std::min (1.0, 500 / sr);   // GROWL opens and closes with the contacts
                    mouth = std::max (mouth, v.feed * vg);
                    // SLAM: when the plug arrives, and a smaller one when it is torn out
                    if (v.gate && ! v.slammed && v.d >= tC * 0.8) { v.slammed = true; v.pulled = false; havoc.struck(); v.slam.hit ((0.35 + 0.65 * v.vel) * kSlam, wildRnd(), wildRnd(), sr); slamCount.fetch_add (1, std::memory_order_relaxed); }
                    if (! v.gate && ! v.pulled && v.d <= tC * 0.45) { v.pulled = true; v.slam.hit (0.42 * (0.35 + 0.65 * v.vel) * kSlam, wildRnd(), wildRnd(), sr); }
                    double low = 0, knock = 0;
                    v.slam.step (dt, low, knock);
                    thump += low * 1.3 * wild; crack += knock * 0.55 * wild;
                    if (v.slam.t >= 0 && v.slam.t < 0.5) alive = true;
                }
                if (! alive) v.on = false;
            }

            double xl = srch * 0.7, xr = srch * 0.7;
            if (soft) { xl = xr = 0; SS[0] += srch; SS[1] += srch; }      // here the search too comes out of the boxes
            for (int m = 0; m < M; ++m)
            {
                PLP[m] += (SS[m] * 0.6 - PLP[m]) * cLP[m]; PHP[m] += (PLP[m] - PHP[m]) * cHP[m];
                double y = PLP[m] - PHP[m];
                if (soft) y = cone[m].run (y);
                auto& db = DLB[(size_t) m];
                db[(size_t) (dw & 4095)] = (float) y;
                const double yd = db[(size_t) ((dw - dS[m]) & 4095)], a = std::abs (yd);
                if (a > MET[m]) MET[m] = a;
                xl += yd * gL[m]; xr += yd * gR[m];
            }
            dw++;

            RBL[(size_t) (w & RBM)] = (float) xl; RBR[(size_t) (w & RBM)] = (float) xr; w++;
            double yl = xl, yr = xr;
            if (st > 0)
            {
                P += spd;
                if (P > (double) (w - lagMin) || (double) w - P > RBN - sr * 0.1 - glen * 2) P = (double) (w - lagMin);
                if (--gT <= 0)
                {
                    gT = hop;
                    for (auto& q : G)
                        if (! q.a)
                        {
                            q.a = true; q.i = 0; q.len = glen;
                            q.s = (int64_t) std::floor (P + (rnd01() - 0.5) * glen * 0.6 * gk + l * st * 0.03 * sr);
                            q.pn = (rnd01() * 2 - 1) * 0.8 * orb;
                            break;
                        }
                }
                double gl = 0, gr = 0;
                for (auto& q : G)
                {
                    if (! q.a) continue;
                    const double wn = tb.HW[(size_t) std::min (1024, (int) ((double) q.i / q.len * 1024))];
                    const auto ix = (size_t) ((q.s + q.i) & RBM);
                    const double mo = (RBL[ix] + RBR[ix]) * 0.5 * wn, sd = (RBL[ix] - RBR[ix]) * 0.5 * wn;
                    gl += mo * (1 - q.pn) + sd; gr += mo * (1 + q.pn) - sd;
                    if (++q.i >= q.len) q.a = false;
                }
                const double dk = 1 - wet * 0.85;
                yl = xl * dk + gl * 0.5 * wet; yr = xr * dk + gr * 0.5 * wet;
            }

            const double de = dirt * (0.7 + 0.3 * l);
            if (de > 0.001)
            {
                const double kf = 2 + 12 * de;
                yl = yl * (1 - de) + std::sin (yl * kf) * de; yr = yr * (1 - de) + std::sin (yr * kf) * de;
                if (++hold >= 1 + (int) std::floor (de * de * 24))
                {
                    hold = 0;
                    const double qz = std::pow (2.0, 14 - de * 11);
                    hL = std::round (yl * qz) / qz; hR = std::round (yr * qz) / qz;
                }
                yl = hL; yr = hR;
            }
            // the amp: the prototype's, kDelay samples late, and the one that gives up
            if (soft) { lateL[lateW] = smallAmp.run (yl); lateR[lateW] = smallAmp.run (yr); }
            else { lateL[lateW] = std::tanh (g * yl) * gN; lateR[lateW] = std::tanh (g * yr) * gN; }
            const int out = (lateW + 1) % kLate;
            double low = 0;
            if (rage)
            {
                double hl = 0, hr = 0;
                havoc.run (yl, yr, thump, crack, std::max (mouth, SR.env * 0.7), hl, hr, low);
                const double q = std::min (1.0, wild * 1.6) * TAU / 4, clean = std::cos (q), torn = std::sin (q);
                yl = lateL[out] * clean + hl * torn; yr = lateR[out] * clean + hr * torn;
                low *= torn;
            }
            else { yl = lateL[out]; yr = lateR[out]; }
            lateW = out;
            if (OLow != nullptr) OLow[i] = (float) low;
            else { yl += low; yr += low; }
            const double pa = ((soft ? 0.4 : 1) * orb * l + 1) * TAU / 8;      // HI-FI: it sways, it does not run from box to box
            OL[i] = (float) (yl * std::cos (pa) * 1.414);
            OR[i] = (float) (yr * std::sin (pa) * 1.414);
        }

        // For the panel
        uiLocked = SR.locked; uiCapturing = SR.cap; uiSpot = SR.locked ? SR.j : -1; uiNearest = bj;
        uiBest = (float) SR.best; uiEnv = (float) SR.env; uiSystem = sysCur;
        uiHavoc = (float) wild; uiSupply = rage ? (float) havoc.supply() : 1.0f;
        for (int m = 0; m < 5; ++m) { const float was = uiMeter[m].load(); uiMeter[m] = std::max (was, (float) (m < M ? MET[m] : 0.0)); MET[m] = 0; }
        for (size_t vi = 0; vi < 4; ++vi) { const auto& v = V[vi].on ? V[vi] : V[vi + 4]; uiVoiceOn[vi] = v.on; uiVoiceD[vi] = (float) v.d; }
        tidy = soft ? (float) (1 - std::min (1.0, wild * 1.6)) : 0.0f;
    }

    /** Message thread: the sound of a spot, as locking on it would take it (for presets that come with sounds). */
    static bool renderLock (int seed, int spot, double rate, std::vector<float>& out, int& len, double& f0)
    {
        const auto own = std::make_unique<Engine>();   // too big for a small thread's stack
        Engine& e = *own;
        e.prepare (rate);
        e.TG.make (seed);
        e.seedRequest = seed;
        if (spot < 0 || spot >= e.TG.count) return false;
        e.SR.s = 1;
        e.doLock (spot);
        const Target& t = e.TG.t[(size_t) spot];
        const double lf = 40 * std::pow (2.0, t.p[3]);
        const int loopLen = std::max (1, (int) std::lround (std::max (1.0, (double) std::lround (0.8 * lf)) * rate / lf));
        const Params S;
        while (e.SR.cap)
        {
            const double raw = e.searchSample (spot, loopLen, S);
            if (e.SR.capDelay > 0) e.SR.capDelay--;
            else { e.capBuf[(size_t) e.SR.capI++] = (float) raw; if (e.SR.capI >= e.SR.capL + e.SR.capX) e.finishCapture(); }
        }
        len = e.capturedLen; f0 = e.capturedF0;
        out.assign (e.captured.begin(), e.captured.begin() + len);
        return true;
    }

    /** Tests: is the search drone sounding, how far is the nearest spot. */
    bool locked() const { return SR.locked; }
    bool capturing() const { return SR.cap; }
    int activeVoices() const { int c = 0; for (auto& v : V) c += v.on ? 1 : 0; return c; }

private:
    struct Contact
    {
        double off = 0, oxf = 1, tf = 1;
        Chatter bt, bs, st;
        Chatter::Feel rub { 0, 0, 0 }, seat { 0, 0, 0 };
        double hl = 0, sg = 0, br = 0.5, a = 0.5, lpv = 0, pop = 0, th = 0, crk = 0;
        bool act = false;
        double last = 0, tl = 0, tl0 = 1;
        int64_t hold = 0;
        double rel = 1, tph = 0, hpz = 0;
        double bph = 0;   // SWARM: this speaker's own buzz
        double swell = 0, fall = 0, ck = 0, ck2 = 0, left = 0, was = 0;   // HI-FI: the note's own level, its ticks, what a cut-off note left behind
    };
    struct Voice
    {
        bool on = false, gate = false;
        int n = 0;
        double f = 50, vel = 1, d = 0, tfP = -4, vs = 0, ph = 0;
        const float* tab = nullptr;
        int64_t age = 0;
        std::array<Contact, 5> sp {};
        SlotData* sl = nullptr;
        double pos = 0, rate = 1, fe = 0, ic1 = 0, ic2 = 0;
        // HAVOC
        double key = 110, ic3 = 0, ic4 = 0, feed = 0;
        std::array<double, 6> head {};
        bool slammed = false, pulled = true;
        Slam slam;
        // HI-FI
        const float* round = nullptr;
        int layer = 0;
        double track = 1;
    };
    struct Search
    {
        double env = 0, s = 0, ph1 = 0, ph2 = 0, sub = 0, drift = 0, lp = 0, b1 = 0, b2 = 0;
        Chatter c;
        double pop = 0, crk = 0, hp = 0;
        int clk = 0;
        bool locked = false;
        int j = -1;
        double acc = 0;
        bool cap = false;
        int capI = 0, capL = 0, capX = 0, capDelay = 0, capSpot = 0, capSeed = 0;
        double capF0 = 50;
        double best = 1;
    };
    struct Grain { bool a = false; int64_t s = 0; int i = 0, len = 1; double pn = 0; };

    /** HI-FI: what the knobs make of one block. */
    struct Small
    {
        double dt, contact, in, out, rise, quick, fade, ring, cut, kq, sweep, close, gnd, body, rz, tick, ox, apart[2];
        Small (const Params& S, double fs) : dt (1 / fs)
        {
            const double a = S.attack / 100, r = S.release / 100, wide = S.spread / 100;
            contact = S.contact / 100;
            in = 1 / ((0.005 + 0.06 * a * a) * fs); out = 1 / ((0.005 + 0.06 * r * r) * fs);      // the plug itself is quick: a slow ATTACK is a slow swell
            rise = 1 - std::exp (-dt / (0.0015 + 0.45 * a * a)); quick = 1 - std::exp (-dt / 0.0012);
            fade = 0.004 + 0.25 * r * r; ring = 1.1 * std::pow (S.tail / 100, 2.5);
            cut = 40 * std::pow (450.0, S.cutoff / 100); kq = 2 - 1.92 * (S.reso / 100); sweep = S.env / 100 * 6;
            close = std::exp (-dt / (0.02 * std::pow (150.0, S.decay / 100)));
            gnd = S.ground / 100; body = S.body / 100; rz = S.razor / 100; ox = S.oxide / 100;
            tick = 1 - std::exp (-TAU * 1500 * std::pow (5.0, rz) * dt);
            apart[0] = std::pow (2.0, -7 * wide / 1200); apart[1] = std::pow (2.0, 7 * wide / 1200);
        }
    };

    /** HI-FI: one sample of a voice. The contacts are the ones of every system, but nothing is bent or torn: the sound swells
        (ATTACK), and when the plug is out it dies away by itself (TAIL), with a buzz in it only as far as RAZOR asks for one. */
    bool smallVoice (Voice& v, const Small& q, const double* sway, double sw, const double* tune, const double* buzzTune, double& feed)
    {
        const double tg = v.gate ? q.contact : 0, step = v.gate ? (1.6 - v.vel) * q.in : q.out;
        if (v.d < tg) v.d = std::min (tg, v.d + step); else if (v.d > tg) v.d = std::max (tg, v.d - step);
        const double tf = -4 + 35 * v.d, vv = std::abs (tf - v.tfP) * sr;
        v.tfP = tf; v.vs += (vv - v.vs) * 0.003;
        v.ph += v.f * q.dt; if (v.ph >= 1) v.ph -= 1;
        const double hum = Tables::look (v.round, v.ph);

        // what is locked in the slot, once for each box, a few cents apart (SPREAD); an empty slot gives a plain tone
        double side[2];
        const int len = v.sl ? std::min (v.sl->len.load (std::memory_order_acquire), SlotData::capacity - 2) : 0;
        const int size = len > 8 ? v.sl->layerLen[(size_t) v.layer].load (std::memory_order_relaxed) : 0;
        if (size > 7)
        {
            const float* d = v.sl->loop (v.layer);
            const double to = (double) size / len;
            auto head = [&] (size_t k, double pace)
            {
                double& at = v.head[k];
                at += v.rate * pace;
                if (at >= len) at = std::fmod (at, (double) len);
                return Layers::read (d, size, at * to);
            };
            side[0] = head (0, q.apart[0] * sway[0]); side[1] = head (1, q.apart[1] * sway[1]);
            if (sw > 0) for (size_t k = 0; k < 2; ++k) side[k] = side[k] * (1 - 0.4 * sw) + (head (k + 2, tune[k + 2]) + head (k + 4, tune[k + 4])) * 0.5 * sw;
        }
        else side[0] = side[1] = std::sin (TAU * v.ph) * 0.55 + std::sin (2 * TAU * v.ph) * 0.15;

        v.fe *= q.close;
        const double fc = std::min (sr * 0.45, q.cut * v.track * std::pow (2.0, q.sweep * v.fe)), fg = std::tan (TAU / 2 * fc / sr),
                     b1 = 1 / (1 + fg * (fg + q.kq)), b2 = fg * b1, b3 = fg * b2;
        auto filter = [&] (double x, double& c1, double& c2)
        {
            const double w3 = x - c2, w1 = b1 * c1 + b2 * w3, w2 = c2 + b2 * c1 + b3 * w3;
            c1 = 2 * w1 - c1; c2 = 2 * w2 - c2;
            return w2;
        };
        side[0] = filter (side[0], v.ic1, v.ic2); side[1] = filter (side[1], v.ic3, v.ic4);

        const double vg = 0.25 + 0.75 * v.vel;
        bool alive = v.gate || v.d > 0;
        for (size_t m = 0; m < 2; ++m)
        {
            Contact& s = v.sp[m];
            const double t = v.gate || v.d > 0 ? tf + s.off : -4.0, oxs = std::min (1.0, q.ox * s.oxf);
            const double move = v.vs * (0.1 + 2 * oxs), heal = 1 + v.vs / 100;
            auto tick = [&] (double loud)
            {
                s.pop += (rnd01() < 0.5 ? -1 : 1) * (0.5 + 0.5 * rnd01()) * loud * (0.5 + oxs) * vg; s.crk = (0.3 + 0.4 * oxs) * vg;
                arcCount.fetch_add (1, std::memory_order_relaxed);
            };
            if (s.bt.step (t > 0 && t < 15, s.rub, move, heal, q.dt, random)) tick (0.25);
            if (s.bs.step (t > 13, s.seat, move, heal, q.dt, random)) tick (0.15);
            if (s.st.step (t >= 27, s.seat, move, heal, q.dt, random)) { tick (0.25); if (s.st.on) s.th += 0.2 * vg; }
            if (v.gate)
            {
                double h = 0, sg = 0, b = 0.2;
                if (s.bt.on && s.bs.on) h = 0;
                else if (s.bt.on) { h = 0.9 * q.body; b = 0.15 + 0.55 * q.body; }
                else if (s.st.on) { sg = 1; h = q.gnd * 0.35 + (s.bs.on ? 0.0 : 0.2 * q.body); }
                else if (s.bs.on) h = q.gnd * 0.05;
                s.hl += (h - s.hl) * q.quick; s.sg += (sg - s.sg) * q.quick; s.br += (b - s.br) * 0.004;
                s.swell += (1 - s.swell) * q.rise;
            }
            else s.swell *= s.fall;       // let go: what sounded stays as it was and dies away
            double hm = hum;
            if (sw > 0)
            {
                s.bph += v.f * buzzTune[m] * q.dt; if (s.bph >= 1) s.bph -= 1;
                hm = hum * (1 - 0.45 * sw) + Tables::look (v.tab, s.bph) * 0.8 * sw;
            }
            s.lpv += (hm - s.lpv) * s.a;
            double sound = s.hl * s.lpv + s.sg * side[m];
            if (! v.gate && q.rz > 0) sound += q.rz * 0.35 * std::max (s.sg, s.hl) * Tables::look (v.tab, v.ph) * (1 - s.swell);
            s.pop *= 0.994; s.th *= 0.9985; s.crk *= 0.94; s.left *= 0.993;
            const double noise = s.pop + s.th + s.crk * (rnd01() * 2 - 1);
            s.ck += (noise - s.ck) * q.tick; s.ck2 += (s.ck - s.ck2) * q.tick;
            const double o = sound * s.swell * vg + s.ck2 + s.left;
            s.was = o;
            SS[m] += o;
            feed += std::min (1.0, (s.hl + s.sg) * s.swell);
            if ((s.hl + s.sg) * s.swell > 1e-4 || std::abs (s.pop) + std::abs (s.th) + s.crk + std::abs (s.left) > 1e-4) alive = true;
        }
        return alive;
    }

    /** HI-FI: how loud a note is going to be, before its plug is in: one swing of its loop through its filter and a box, every fourth sample. */
    double foretell (const Voice& v, const Params& S)
    {
        const Small q (S, sr);
        const double rest = -4 + 35 * q.contact, sg = rest >= 27 ? 1.0 : 0.0, hl = rest >= 27 ? 0.35 * q.gnd : rest > 13 ? 0.05 * q.gnd : rest > 0 ? 0.9 * q.body : 0.0;
        const double slow = sr / skip, fg = std::tan (TAU / 2 * std::min (slow * 0.45, q.cut * v.track * std::pow (2.0, q.sweep * v.fe)) / slow),
                     b1 = 1 / (1 + fg * (fg + q.kq)), b2 = fg * b1, b3 = fg * b2;
        const int len = v.sl ? std::min (v.sl->len.load (std::memory_order_acquire), SlotData::capacity - 2) : 0, lay = Layers::levelFor (v.rate * skip);
        const int size = len > 8 ? v.sl->layerLen[(size_t) lay].load (std::memory_order_relaxed) : 0;
        const int before = (int) (0.003 * slow), swing = (int) (slow * std::min (0.04, 1 / std::max (20.0, std::min (v.f, v.key))));
        double at = v.pos, ph = v.ph, c1 = 0, c2 = 0, sum = 0;
        ear.clear();
        for (int i = 0; i < before + swing; ++i)
        {
            ph += v.f / slow; ph -= std::floor (ph);
            double x = std::sin (TAU * ph) * 0.55 + std::sin (2 * TAU * ph) * 0.15;
            if (size > 7)
            {
                at += v.rate * skip;
                if (at >= len) at = std::fmod (at, (double) len);
                x = Layers::read (v.sl->loop (lay), size, at * size / len);
            }
            const double w3 = x - c2, w1 = b1 * c1 + b2 * w3, w2 = c2 + b2 * c1 + b3 * w3;
            c1 = 2 * w1 - c1; c2 = 2 * w2 - c2;
            const double y = ear.run (sg * w2 + hl * Tables::look (v.round, ph));
            if (i >= before) sum += y * y;
        }
        const double out = 0.6 * (0.25 + 0.75 * v.vel) * SmallAmp (S.drive / 100).level, up = 1 - std::exp (-0.02 / (0.0015 + 0.45 * std::pow (S.attack / 100, 2.0)));    // a slow swell is no surprise
        return std::min (0.25, sum / std::max (1, swing) * out * out) * up * up;
    }

    double rnd01() { return random(); }
    double wildRnd() { return randomWild(); }   // its own generator: HAVOC never changes the prototype's order of events

    void applySystem (int s)
    {
        s = std::clamp (s, 0, 3);
        if (s == sysCur) return;
        // The prototype's setSystem(): every voice stops, the speaker stage starts empty.
        if (sysCur >= 0) for (auto& v : V) v.on = false;
        std::fill (std::begin (PLP), std::end (PLP), 0.0);
        std::fill (std::begin (PHP), std::end (PHP), 0.0);
        std::fill (std::begin (MET), std::end (MET), 0.0);
        for (auto& b : DLB) b.fill (0.0f);
        for (auto& c : cone) c.clear();
        sysCur = s;
    }

    void setPitch (Voice& v, int pitch)
    {
        const double fk = 440 * std::pow (2.0, (v.n - 69) / 12.0);
        v.key = fk;
        v.f = pitch == 0 ? fk : (pitch == 1 ? 50 : 60);
        v.tab = tb.pick (false, v.f, sr);
        if (v.sl) v.rate = fk / v.sl->f0.load() * v.sl->sr.load() / sr;
        v.round = Tables::pick (tb.C, v.f, sr);
        v.layer = v.sl ? Layers::levelFor (v.rate) : 0;
        v.track = std::sqrt (fk / 130.81);       // the filter follows the key half the way
    }

    void doLock (int j)
    {
        SR.locked = true; SR.j = j; SR.acc = 0;
        lockSpot = j;
        lockCount.fetch_add (1);
        const int key = TG.seed * 8 + j;
        if (slots != nullptr)
            for (int i = 0; i < 4; ++i)
                if (slots[i].len.load() > 2 && slots[i].key.load() == key) { selectRequest = i; return; }
        if (captureReady.load() || capBuf.empty()) return;   // the last capture has not been taken yet
        const Target& t = TG.t[(size_t) j];
        const double f0 = 40 * std::pow (2.0, t.p[3]);
        const int Mp = std::max (1, (int) std::lround (0.8 * f0));
        int L = (int) std::lround (Mp * sr / f0);
        const int X = (int) std::lround (0.03 * sr);
        L = std::min ({ L, (int) capBuf.size() - X - 1, SlotData::capacity - 2 });
        SR.cap = true; SR.capI = 0; SR.capL = L; SR.capX = X; SR.capF0 = f0; SR.capSpot = j; SR.capSeed = TG.seed;
        SR.capDelay = (int) std::lround (0.15 * sr);
        SR.clk = 0;
    }

    void finishCapture()
    {
        const int L = SR.capL, X = SR.capX;
        for (int i = 0; i < L; ++i)
            captured[(size_t) i] = i < X ? (float) ((double) capBuf[(size_t) i] * ((double) i / X) + (double) capBuf[(size_t) (L + i)] * (1.0 - (double) i / X)) : capBuf[(size_t) i];
        float pk = 0;
        for (int i = 0; i < L; ++i) pk = std::max (pk, std::abs (captured[(size_t) i]));
        if (pk > 0) for (int i = 0; i < L; ++i) captured[(size_t) i] *= 0.8f / pk;
        captured[(size_t) L] = captured[0];
        capturedLen = L; capturedF0 = SR.capF0; capturedSr = sr; capturedSpot = SR.capSpot; capturedSeed = SR.capSeed;
        SR.cap = false;
        captureReady.store (true, std::memory_order_release);
    }

    /* Search drone: one sample. Returns mono. (search.js) */
    double searchSample (int j, int loopLen, const Params& S)
    {
        const Target& t = TG.t[(size_t) j];
        const bool lk = SR.locked;
        const double cur[4] { S.depth / 100, S.angle / 100, S.pressure / 100, S.hum / 100 };
        const double* pv = lk ? t.p : cur;
        const double s = SR.s;
        const double f0 = 40 * std::pow (2.0, pv[3]);
        SR.drift += (rnd01() - 0.5) * 0.004; SR.drift *= 0.9995;
        const double f = f0 * (1 + SR.drift * (1 - s) * 0.08), beat = lk ? 0 : 0.3 + 5 * (1 - s);
        SR.ph1 += f / sr; if (SR.ph1 >= 1) SR.ph1 -= 1;
        if (lk) SR.ph2 = SR.ph1; else { SR.ph2 += (f + beat) / sr; if (SR.ph2 >= 1) SR.ph2 -= 1; }
        SR.sub += f / (2 * sr); if (SR.sub >= 1) SR.sub -= 1;
        const float* ta = tb.pick (false, f, sr);
        const float* tbb = tb.pick (true, f, sr);
        const double an = pv[1];
        double o = 0.5 * ((1 - an) * (Tables::look (ta, SR.ph1) + Tables::look (ta, SR.ph2)) + an * (Tables::look (tbb, SR.ph1) + Tables::look (tbb, SR.ph2)));
        const double fc = 300 * std::pow (30.0, pv[0]);
        SR.lp += (o - SR.lp) * std::min (1.0, TAU * fc / sr); o = SR.lp;
        // formant of the nearest sweet spot, stronger as it gets closer
        const double ff = std::min (sr * 0.45, f * t.h), g = std::tan (TAU / 2 * ff / sr), k = 1 / t.q, a1 = 1 / (1 + g * (g + k)), a2 = g * a1, a3 = g * a2;
        const double v3 = o - SR.b2, v1 = a1 * SR.b1 + a2 * v3, v2 = SR.b2 + a2 * SR.b1 + a3 * v3;
        SR.b1 = 2 * v1 - SR.b1; SR.b2 = 2 * v2 - SR.b2;
        o = o * (1 - 0.6 * s) + v1 * k * 2.2 * s;
        o += std::sin (TAU * SR.sub) * t.sub * s;
        const double cl = std::tanh (o * 6);
        SR.hp += (cl - SR.hp) * std::min (1.0, TAU * 500 / sr);
        o += (cl - SR.hp) * t.razor * s * 0.8;
        // contact: random chatter far away, a fixed loop-periodic grit pattern near the spot
        // (40 openings a second far away with a light hand, 14 with a firm one, none on the spot)
        if (lk) SR.c.seat();
        const double loose = lk ? 0.0 : 1 - s;
        const Chatter::Feel feel (loose * (40 - 26 * pv[2]), 0.7 * std::min (1.0, loose * 3), 0.1);
        if (SR.c.step (true, feel, 0, 1, 1 / sr, random))
        { SR.pop += (rnd01() * 2 - 1) * 0.25 * (1 - s); SR.crk = 0.4 * (1 - s); arcCount.fetch_add (1, std::memory_order_relaxed); }
        SR.clk = (SR.clk + 1) % loopLen;
        const double u = (double) SR.clk / loopLen;
        double gate = SR.c.on ? 1 : 0.01;   // DRIVE lifts this to about -25 dB
        for (int k2 = 0; k2 < t.ng; ++k2)
        {
            const double dd = u - t.grit[k2][0];
            if (dd >= 0 && dd < t.grit[k2][1] * sr / loopLen) { gate *= 1 - t.gd * s; break; }
        }
        if (t.rh) gate *= 1 - t.rhd * s * (std::fmod (u * t.rh, 1.0) < 0.5 ? 0 : 1);
        SR.pop *= 0.993; SR.crk *= 0.9;
        return o * gate * 0.7 + SR.pop + SR.crk * (rnd01() * 2 - 1);
    }

    const Tables& tb = Tables::shared();
    Targets TG;
    Rand random, randomWild { 0x9E3779B9u };
    Havoc havoc;
    static constexpr int kLate = Havoc::kDelay + 1;
    double lateL[kLate] {}, lateR[kLate] {};
    int lateW = 0;
    double wild = 0, lastKey = 110;   // HAVOC as it glides; the last key, for HOWL
    double sr = 44100.0;
    SlotData* slots = nullptr;
    std::array<Voice, 8> V {};      // four for the prototype's systems, all eight for HI-FI
    Cone cone[2], ear;           // ear: foretell's own box
    static constexpr int skip = 4;
    double coming = 0;
    int64_t age = 0;
    bool grainReset = false;
    Search SR;
    std::vector<float> capBuf;
    double lastPv[4] { -1, -1, -1, -1 };
    int64_t touchLeft = 0;
    int sysCur = -1;

    // Per-speaker output stage (effects.js)
    double SS[5] {}, PLP[5] {}, PHP[5] {}, MET[5] {};
    std::array<std::array<float, 4096>, 5> DLB {};
    int64_t dw = 0;
    // Granular stretch buffers
    static constexpr int RBN = 131072, RBM = RBN - 1;
    std::vector<float> RBL = std::vector<float> ((size_t) RBN, 0.0f), RBR = std::vector<float> ((size_t) RBN, 0.0f);
    std::array<Grain, 8> G {};
    int64_t w = 0;
    double P = 0;
    int gT = 0;
    double lfoPh = 0, rnd = 0, rndP = 0;
    int hold = 0;
    double hL = 0, hR = 0;
};
} // namespace temas
