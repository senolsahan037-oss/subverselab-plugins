/*  JOGGERNOISE: draws the editor into a PNG without a screen (no screen capture: root CLAUDE.md), checks the interface
    signature, measures the sound, and renders files through the processor as a host would.

        ui_snapshot --out x.png [--scale 2] [--hover ID] [--help] [--list] [--notice crash|update] [--beats B] [--feed in.wav] [--bpm B] [--film N] [--meter] [id=value ...]
                           --settle N: play N frames on from that beat, then the one picture
                           --slow N: the tube as a slow machine shows it, N steps down (1 or 2)
                           --film N: N frames at 30 a second from that beat on, x_0001.png ...
        ui_snapshot --check        interface signature
        ui_snapshot --selftest     sound: no input no dirt, pass-through, TRACE / PINCH / GRIT / CRUSH / CRACKLE, gate timing, block size
        ui_snapshot --render in.wav out.wav [--seconds S] [--bpm B] [id=value ...]   (no in.wav: use "-" for silence)
*/
#include <JuceHeader.h>
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"

namespace
{
constexpr double kFs = 48000.0;

/** The time this thread itself has spent on the processor, so that other programs running on the Mac do not count. */
double threadMs()
{
   #if JUCE_WINDOWS
    return juce::Time::getMillisecondCounterHiRes();
   #else
    timespec t {}; clock_gettime (CLOCK_THREAD_CPUTIME_ID, &t);
    return (double) t.tv_sec * 1000.0 + (double) t.tv_nsec * 1.0e-6;
   #endif
}

void setParams (JoggerProcessor& p, const std::vector<std::pair<juce::String, float>>& params)
{
    for (const auto& [id, v] : params) if (id == "preset") p.loadPreset ((int) v);      // preset=N first, then the single values over it
    for (const auto& [id, v] : params)
        if (auto* prm = p.apvts.getParameter (id)) prm->setValueNotifyingHost (prm->convertTo0to1 (v));
}

/** A host play head: playing at bpm from beat 0. */
struct Head : juce::AudioPlayHead
{
    double bpm = 120.0, ppq = 0.0; bool playing = false;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo i; i.setBpm (bpm); i.setPpqPosition (ppq); i.setIsPlaying (playing);
        return i;
    }
};

/** Runs 'in' (stereo; empty = silence) through a fresh processor. */
juce::AudioBuffer<float> run (const std::vector<std::pair<juce::String, float>>& params, int total, int block = 512,
                              const juce::AudioBuffer<float>* in = nullptr, double bpm = 120.0, bool hostPlaying = false)
{
    JoggerProcessor p;
    Head head; head.bpm = bpm; head.playing = hostPlaying;
    p.setPlayHead (&head);
    p.setRateAndBufferSizeDetails (kFs, block);
    p.prepareToPlay (kFs, block);
    setParams (p, params);
    const int lat = p.getLatencySamples(), all = total + lat;   // delay compensation, as a host does it
    juce::AudioBuffer<float> buf (2, block), out (2, total);
    juce::MidiBuffer midi;
    for (int done = 0; done < all; done += block)
    {
        const int n = std::min (block, all - done);
        buf.setSize (2, n, false, false, true);
        buf.clear();
        if (in != nullptr && done < total) for (int c = 0; c < 2; ++c) buf.copyFrom (c, 0, *in, c, done, std::min (n, total - done));
        head.ppq = (double) done / kFs * bpm / 60.0;
        p.processBlock (buf, midi);
        for (int i = std::max (0, lat - done); i < n; ++i) for (int c = 0; c < 2; ++c) out.setSample (c, done + i - lat, buf.getSample (c, i));
    }
    return out;
}

double rmsDb (const juce::AudioBuffer<float>& b, int ch, int from, int len)
{
    double s = 0.0;
    for (int i = from; i < from + len; ++i) s += (double) b.getSample (ch, i) * b.getSample (ch, i);
    return 10.0 * std::log10 (s / len + 1e-30);
}

/** Energy in a band through a 4th-order band-pass (two RBJ biquads), dB. */
double bandDb (const juce::AudioBuffer<float>& b, double lo, double hi)
{
    const double f0 = std::sqrt (lo * hi), bw = std::log2 (hi / lo);
    const double w0 = 2.0 * juce::MathConstants<double>::pi * f0 / kFs;
    const double alpha = std::sin (w0) * std::sinh (std::log (2.0) / 2.0 * bw * w0 / std::sin (w0));
    const double a0 = 1 + alpha, b0 = alpha / a0, b2 = -alpha / a0, a1 = -2 * std::cos (w0) / a0, a2 = (1 - alpha) / a0;
    double x1 = 0, x2 = 0, y1 = 0, y2 = 0, u1 = 0, u2 = 0, v1 = 0, v2 = 0, s = 0;
    const int n = b.getNumSamples();
    for (int i = 0; i < n; ++i)
    {
        const double x = b.getSample (0, i);
        const double y = b0 * x + b2 * x2 - a1 * y1 - a2 * y2; x2 = x1; x1 = x; y2 = y1; y1 = y;
        const double v = b0 * y + b2 * u2 - a1 * v1 - a2 * v2; u2 = u1; u1 = y; v2 = v1; v1 = v;
        if (i > 4800) s += v * v;
    }
    return 10.0 * std::log10 (s + 1e-30);
}

double correlation (const juce::AudioBuffer<float>& b)
{
    double lr = 0, ll = 0, rr = 0;
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const double l = b.getSample (0, i), r = b.getSample (1, i);
        lr += l * r; ll += l * l; rr += r * r;
    }
    return lr / std::sqrt (ll * rr + 1e-30);
}

/** Gate onsets: 1 ms frames, a frame much louder than the one 4 ms before it. Returned in samples. */
std::vector<int> onsets (const juce::AudioBuffer<float>& b)
{
    const int fr = 48;
    std::vector<double> e;
    for (int i = 0; i + fr <= b.getNumSamples(); i += fr) e.push_back (rmsDb (b, 0, i, fr));
    std::vector<int> on;
    for (size_t k = 4; k < e.size(); ++k)
        if (e[k] - e[k - 4] > 12.0 && (on.empty() || (int) k * fr - on.back() > 2400)) on.push_back ((int) k * fr);
    return on;
}

/** Amplitude of one frequency (Goertzel over the buffer from 'from'), dBFS for a sine of that amplitude. */
double toneDb (const juce::AudioBuffer<float>& b, int ch, double hz, int from = 4800)
{
    const int n = b.getNumSamples() - from;
    const double w = 2.0 * juce::MathConstants<double>::pi * hz / kFs, cw = 2.0 * std::cos (w);
    double s1 = 0, s2 = 0;
    for (int i = 0; i < n; ++i)
    {
        const double win = 0.5 - 0.5 * std::cos (2.0 * juce::MathConstants<double>::pi * i / (n - 1));   // Hann
        const double s0 = b.getSample (ch, from + i) * win + cw * s1 - s2; s2 = s1; s1 = s0;
    }
    const double p = s1 * s1 + s2 * s2 - cw * s1 * s2;
    return 20.0 * std::log10 (std::sqrt (std::max (p, 1e-30)) * 4.0 / n);
}

juce::AudioBuffer<float> sine (double hz, double db, int n, double onSec = 0.0, double offSec = 0.0)
{
    juce::AudioBuffer<float> b (2, n);
    const double a = std::pow (10.0, db / 20.0);
    for (int i = 0; i < n; ++i)
    {
        double v = a * std::sin (2.0 * juce::MathConstants<double>::pi * hz * i / kFs);
        if (onSec > 0.0 && std::fmod (i / kFs, onSec + offSec) >= onSec) v = 0.0;
        b.setSample (0, i, (float) v); b.setSample (1, i, (float) v);
    }
    return b;
}

juce::AudioBuffer<float> diff (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
{
    juce::AudioBuffer<float> d (2, a.getNumSamples());
    for (int c = 0; c < 2; ++c) for (int i = 0; i < a.getNumSamples(); ++i) d.setSample (c, i, a.getSample (c, i) - b.getSample (c, i));
    return d;
}

float maxAbs (const juce::AudioBuffer<float>& b) { float m = 0; for (int c = 0; c < 2; ++c) for (int i = 0; i < b.getNumSamples(); ++i) m = std::max (m, std::abs (b.getSample (c, i))); return m; }

using P = std::vector<std::pair<juce::String, float>>;
/** Everything off but what is named (jog 0, mix 100). */
P only (P extra)
{
    P p { { "drive", 0 }, { "trace", 0 }, { "pinch", 0 }, { "crackle", 0 }, { "grit", 0 }, { "crush", 0 }, { "jog", 0 }, { "mix", 100 } };
    for (auto& e : extra) p.push_back (e);
    return p;
}

int selftest()
{
    int fails = 0;
    auto say = [&] (bool ok, const juce::String& line) { std::printf ("%s  %s\n", ok ? "PASS" : "FAIL", line.toRawUTF8()); fails += ok ? 0 : 1; };
    const int sec = (int) kFs;
    const char* modes[3] = { "NOISE", "WIDE", "SINE" };

    // 1. no input, no dirt: silence in -> exactly silence out, every engine at full, every GRIT mode
    for (int m = 0; m < 3; ++m)
    {
        const auto o = run ({ { "drive", 100 }, { "bias", 100 }, { "trace", 100 }, { "pinch", 100 }, { "crackle", 100 }, { "grit", 100 }, { "mode", (float) m }, { "crush", 100 },
                              { "down", 2000 }, { "bits", 3 }, { "jitter", 100 }, { "jog", 0 } }, 2 * sec);
        say (maxAbs (o) == 0.0f, juce::String ("silence in, all engines at full, GRIT ") + modes[m] + ": max out " + juce::String (maxAbs (o)) + " | want 0");
    }
    // ... and the dirt stops with the input: 1 kHz bursts 0.5 s on / 0.5 s off, the default settings
    {
        const auto in = sine (1000, -12, 2 * sec, 0.5, 0.5);
        const auto d = diff (run ({ { "crackle", 60 } }, 2 * sec, 512, &in), in);
        const double on = rmsDb (d, 0, 4800, 19200), off = rmsDb (d, 0, (int) (0.75 * kFs), (int) (0.2 * kFs));
        say (on > -50 && off < -100, "bursts: dirt while the tone plays " + juce::String (on, 1) + " dBFS, 250 ms after it stops " + juce::String (off, 1) + " dBFS | want > -50 / < -100");
    }
    // 2. MIX 0 / IN off (OUT at -6 dB: it must not reach a switched-off unit): the input back bit for bit
    {
        juce::AudioBuffer<float> tone (2, 24000);
        for (int i = 0; i < 24000; ++i) { tone.setSample (0, i, 0.3f * (float) std::sin (i * 0.05)); tone.setSample (1, i, -0.2f * (float) std::sin (i * 0.031)); }
        for (auto pr : { std::pair<const char*, float> { "in", 0.0f }, { "mix", 0.0f } })
        {
            const auto o = run ({ { pr.first, pr.second }, { "out", pr.first[0] == 'i' ? -6.0f : 0.0f }, { "trace", 100 }, { "grit", 100 }, { "crush", 100 } }, 24000, 512, &tone);
            say (maxAbs (diff (o, tone)) == 0.0f, juce::String (pr.first) + " " + juce::String (pr.second, 0) + ": output = input, max difference " + juce::String (maxAbs (diff (o, tone))));
        }
    }
    // 3. TRACE: dirt grows faster than the input; a full, falling harmonic series (reference: Vinyl preset, -8 / -17 / -23 / -28 dB)
    {
        const P pr = only ({ { "trace", 70 }, { "tone", 5079 }, { "pinch", 75 } });
        const auto lo = sine (1000, -24, sec), hi = sine (1000, -6, sec);
        double h[6] = {}, q[6] = {};
        const auto oh = run (pr, sec, 512, &hi), ol = run (pr, sec, 512, &lo);
        for (int k = 1; k <= 5; ++k) { h[k] = toneDb (oh, 0, 1000.0 * k); q[k] = toneDb (ol, 0, 1000.0 * k); }
        const double ref[6] = { 0, 0, -8.0, -17.1, -22.6, -27.6 };
        bool near = true; juce::String l;
        for (int k = 2; k <= 5; ++k) { near &= std::abs (h[k] - h[1] - ref[k]) < 6.0; l << juce::String (h[k] - h[1], 1) << (k < 5 ? " / " : ""); }
        say (near, "TRACE 70 + PINCH 75, 1 kHz at -6 dBFS: H2..H5 " + l + " dB | want within 6 dB of the reference -8.0 / -17.1 / -22.6 / -27.6");
        say ((h[2] - h[1]) - (q[2] - q[1]) > 12, "... H2 at -6 dBFS " + juce::String (h[2] - h[1], 1) + " dB, at -24 dBFS " + juce::String (q[2] - q[1], 1) + " dB | want > 12 dB apart");
    }
    // 4. PINCH: the dirt leans opposite ways left and right; mono in with PINCH 0 and GRIT NOISE stays mono
    {
        const auto hi = sine (700, -6, sec);
        const auto d = diff (run (only ({ { "pinch", 100 }, { "tone", 1000 } }), sec, 512, &hi), hi);
        const double cr = correlation (d);
        say (cr < 0.3, "PINCH 100: L/R correlation of the dirt " + juce::String (cr, 3) + " | want < 0.3 (wide)");
        const auto m = run ({ { "pinch", 0 }, { "mode", 0 } }, sec, 512, &hi);
        float md = 0; for (int i = 0; i < sec; ++i) md = std::max (md, std::abs (m.getSample (0, i) - m.getSample (1, i)));
        say (md == 0.0f, "defaults, PINCH 0, GRIT NOISE, mono in: L - R max " + juce::String (md) + " | want 0");
        const auto w = diff (run (only ({ { "grit", 80 }, { "mode", 1 } }), sec, 512, &hi), hi);
        say (correlation (w) < 0.3, "GRIT WIDE, mono in: L/R correlation of the dirt " + juce::String (correlation (w), 3) + " | want < 0.3");
    }
    // 5. GRIT: grows with the control; noise made of the signal (follows the input's level 1:1)
    {
        const auto in = sine (1000, -12, sec), in2 = sine (1000, -32, sec);
        const double g30 = rmsDb (diff (run (only ({ { "grit", 30 } }), sec, 512, &in), in), 0, 4800, sec - 4800);
        const double g100 = rmsDb (diff (run (only ({ { "grit", 100 } }), sec, 512, &in), in), 0, 4800, sec - 4800);
        const double g100q = rmsDb (diff (run (only ({ { "grit", 100 } }), sec, 512, &in2), in2), 0, 4800, sec - 4800);
        say (g100 - g30 > 10, "GRIT 30 -> 100: dirt " + juce::String (g30, 1) + " -> " + juce::String (g100, 1) + " dBFS | want > 10 dB more");
        const auto gl = run (only ({ { "grit", 100 } }), sec, 512, &in);
        const double lev = rmsDb (gl, 0, 4800, sec - 4800) - rmsDb (in, 0, 4800, sec - 4800);
        say (std::abs (lev) < 0.3, "GRIT 100: output level re the input " + juce::String (lev, 2) + " dB | want 0 +-0.3 (a time shake, nothing laid on top)");
        const double g53 = rmsDb (diff (run (only ({ { "grit", 53 }, { "freq", 4422 } }), sec, 512, &in), in), 0, 4800, sec - 4800) + 12.0 + 3.01;
        say (std::abs (g53 + 6.2) < 1.5, "GRIT 53 at 4.4 kHz: dirt " + juce::String (g53, 1) + " dB re a 1 kHz tone | want -6.2 +-1.5 (reference 78 us rms of shake)");
        say (std::abs ((g100 - g100q) - 20.0) < 2.0, "GRIT 100, input -12 -> -32 dBFS: dirt falls " + juce::String (g100 - g100q, 1) + " dB | want 20 +-2 (made of the signal)");
        // SINE mode: sidebands at 1 kHz +- FREQ
        const auto s = run (only ({ { "grit", 100 }, { "mode", 2 }, { "freq", 300 } }), sec, 512, &in);
        const double sb = toneDb (s, 0, 1300) - toneDb (s, 0, 1000), off = toneDb (s, 0, 1170) - toneDb (s, 0, 1000);
        say (sb > -40 && sb - off > 20, "GRIT SINE 300 Hz on 1 kHz: sideband at 1.3 kHz " + juce::String (sb, 1) + " dB, at 1.17 kHz " + juce::String (off, 1) + " dB | want a clear sideband");
    }
    // 6. CRUSH: aliasing at |DOWN - f|, quantisation noise from BITS
    {
        const auto in = sine (5000, -6, sec);
        const auto o = run (only ({ { "crush", 100 }, { "down", 8000 }, { "bits", 16 } }), sec, 512, &in);
        const double al = toneDb (o, 0, 3000) - toneDb (in, 0, 5000);
        say (al > -12, "CRUSH 100, DOWN 8 kHz, 5 kHz tone: alias at 3 kHz " + juce::String (al, 1) + " dB re the tone | want > -12");
        const auto lo = sine (440, -6, sec);
        const double b4 = rmsDb (diff (run (only ({ { "crush", 100 }, { "down", 48000 }, { "bits", 4 } }), sec, 512, &lo), lo), 0, 4800, sec - 4800);
        const double b12 = rmsDb (diff (run (only ({ { "crush", 100 }, { "down", 48000 }, { "bits", 12 } }), sec, 512, &lo), lo), 0, 4800, sec - 4800);
        say (b4 - b12 > 40, "CRUSH BITS 4 vs 12: error " + juce::String (b4, 1) + " vs " + juce::String (b12, 1) + " dBFS | want ~48 dB apart (> 40)");
    }
    // 7. CRACKLE: ticks only while the input plays, their size follows it
    {
        const auto in = sine (200, -12, 2 * sec), q = sine (200, -36, 2 * sec);
        const auto d = diff (run (only ({ { "crackle", 100 } }), 2 * sec, 512, &in), in), dq = diff (run (only ({ { "crackle", 100 } }), 2 * sec, 512, &q), q);
        const double pk = 20 * std::log10 (maxAbs (d) + 1e-12), pkq = 20 * std::log10 (maxAbs (dq) + 1e-12);
        say (pk > -40 && pk < -9 && pk - pkq > 12, "CRACKLE 100: tick peak " + juce::String (pk, 1) + " dBFS on a -12 dBFS tone, " + juce::String (pkq, 1) + " on -36 | want louder with the input, never > 3 dB above it");
    }
    // 8. JOG: the dirt steps on the 1/8 grid at 120 BPM, deep cut, swing, host sync
    {
        const auto in = sine (1000, -6, 4 * sec);
        const P pr { { "drive", 0 }, { "jog", 100 }, { "shape", 0 }, { "rate", 2 }, { "trace", 100 }, { "tone", 1000 }, { "grit", 0 }, { "crush", 0 } };
        const auto d = diff (run (pr, 4 * sec, 512, &in), in);
        const auto on = onsets (d);
        int bad = 0; for (size_t k = 1; k < on.size(); ++k) bad += std::abs (on[k] - on[k - 1] - 12000) > 96 ? 1 : 0;
        say (on.size() >= 15 && bad == 0, "JOG 100, 1/8 at 120 BPM: " + juce::String ((int) on.size()) + " dirt onsets, " + juce::String (bad) + " off the 250 ms grid by > 2 ms");
        const double head = rmsDb (d, 0, 12000, 600), tail = rmsDb (d, 0, 12000 + 7000, 4000);
        say (head - tail > 30, "JOG 100: dirt at the step head vs its tail " + juce::String (head - tail, 1) + " dB | want > 30");
        P sw = pr; sw.push_back ({ "swing", 100 });
        const auto ds = diff (run (sw, 4 * sec, 512, &in), in);
        const auto os = onsets (ds);
        int bs = 0; for (auto o : os) { const int ph = o % 24000; bs += std::min (std::abs (ph - 18000), std::min (ph, 24000 - ph)) > 96 ? 1 : 0; }
        say (os.size() >= 15 && bs == 0, "SWING 100: " + juce::String ((int) os.size()) + " onsets, " + juce::String (bs) + " not at 0 or 375 ms of each 500 ms pair");

        JoggerProcessor p; Head head2; head2.playing = true; p.setPlayHead (&head2);
        p.prepareToPlay (kFs, 480);
        setParams (p, pr);
        const int lat2 = p.getLatencySamples();
        juce::AudioBuffer<float> buf (2, 480), out (2, sec); juce::MidiBuffer midi;
        for (int dd = 0; dd < sec; dd += 480)
        {
            head2.ppq = 0.25 + (double) dd / kFs * 2.0;
            for (int c = 0; c < 2; ++c) buf.copyFrom (c, 0, in, c, dd, 480);
            p.processBlock (buf, midi);
            for (int c = 0; c < 2; ++c) for (int i = 0; i < 480; ++i)
                out.setSample (c, dd + i, buf.getSample (c, i) - (dd + i >= lat2 ? in.getSample (c, dd + i - lat2) : 0.0f));
        }
        auto oh = onsets (out);
        while (! oh.empty() && oh[0] < 1000) oh.erase (oh.begin());   // the input itself starting after the latency is not a gate step
        say (! oh.empty() && std::abs (oh[0] - lat2 - 6000) <= 96, "host at beat 0.25: first dirt onset at " + juce::String (oh.empty() ? -1 : oh[0]) + " samples | want 6000 (beat 0.5) + the latency");
    }
    // 9. block size: 37 and 512 give the same samples, every GRIT mode, jitter on
    for (int m = 0; m < 3; ++m)
    {
        const auto in = sine (330, -10, sec);
        const P pr { { "mode", (float) m }, { "jitter", 50 }, { "crackle", 40 }, { "pinch", 30 }, { "swing", 30 }, { "down", 6000 } };
        const auto a = run (pr, sec, 37, &in), b = run (pr, sec, 512, &in);
        say (maxAbs (diff (a, b)) == 0.0f, juce::String ("GRIT ") + modes[m] + " block 37 vs 512: max difference " + juce::String (maxAbs (diff (a, b))));
    }
    // 10. safety: full-scale white noise through everything at full: finite, bounded
    {
        juce::AudioBuffer<float> wn (2, 4 * sec); juce::Random r (3);
        for (int c = 0; c < 2; ++c) for (int i = 0; i < 4 * sec; ++i) wn.setSample (c, i, r.nextFloat() * 2.0f - 1.0f);
        const auto o = run ({ { "drive", 100 }, { "trace", 100 }, { "pinch", 100 }, { "crackle", 100 }, { "grit", 100 }, { "crush", 100 }, { "down", 500 }, { "bits", 1 }, { "jitter", 100 }, { "out", 6 } }, 4 * sec, 512, &wn);
        bool finite = true; for (int c = 0; c < 2; ++c) for (int i = 0; i < 4 * sec; ++i) finite &= std::isfinite (o.getSample (c, i));
        const double pk = 20 * std::log10 (maxAbs (o));
        say (finite && pk < 24, "full-scale noise, all at full, OUT +6: finite " + juce::String (finite ? "yes" : "NO") + ", peak " + juce::String (pk, 1) + " dBFS | want < +24");
    }
    // 11. DRIVE: the references are Overdrive Distort and Saturator Hot Tubes (reference/measure_drive.py)
    {
        const auto hi = sine (1000, -6, sec), lo = sine (1000, -30, sec);
        auto lev = [&] (const P& pr, const juce::AudioBuffer<float>& in) { return rmsDb (run (pr, sec, 512, &in), 0, 4800, sec - 4800) - rmsDb (in, 0, 4800, sec - 4800); };
        const P d60 = only ({ { "drive", 60 }, { "bias", 0 } });
        const double up = lev (d60, lo), held = lev (d60, hi);
        say (up > 3 && held < 0.5, "DRIVE 60: a -30 dBFS tone moves " + juce::String (up, 1) + " dB, a -6 dBFS tone " + juce::String (held, 1) + " dB | want quiet up > 3, loud not up");
        auto harm = [&] (P e, int k) { e.insert (e.begin(), { "drive", 60 }); const auto o = run (only (e), sec, 512, &hi); return toneDb (o, 0, 1000.0 * k) - toneDb (o, 0, 1000); };
        const double round7 = harm ({ { "bias", 0 } }, 7), hard7 = harm ({ { "bias", 0 }, { "crush", 100 }, { "down", 48000 }, { "bits", 16 } }, 7);
        say (hard7 - round7 > 2, "DRIVE 60 takes its character from the engines: H7 alone " + juce::String (round7, 1) + " dB, with CRUSH " + juce::String (hard7, 1) + " dB | want harder with CRUSH");
        const double e0 = harm ({ { "bias", 0 } }, 2), e1 = harm ({ { "bias", 80 } }, 2);
        say (e0 < -80 && e1 > -35, "BIAS 0 / 80: H2 " + juce::String (e0, 1) + " / " + juce::String (e1, 1) + " dB | want none / clear");
        // what is left beside the harmonics (aliasing), on 997 Hz so that folded parts miss them. Overdrive Distort in Live: -34.8 dB
        const auto od = sine (997, -6, 2 * sec);
        const auto a = run (only ({ { "drive", 100 }, { "bias", 0 } }), 2 * sec, 512, &od);
        double total = 0, inHarm = 0, first = 0;
        for (int i = sec; i < 2 * sec; ++i) total += (double) a.getSample (0, i) * a.getSample (0, i);
        for (int k = 1; k * 997 < 24000; ++k)
        {
            double re = 0, im = 0;
            for (int i = sec; i < 2 * sec; ++i) { const double w = 2.0 * juce::MathConstants<double>::pi * std::fmod (997.0 * k * i / kFs, 1.0); re += a.getSample (0, i) * std::cos (w); im += a.getSample (0, i) * std::sin (w); }
            const double pw = 2.0 * (re * re + im * im) / sec; inHarm += pw; if (k == 1) first = pw;
        }
        const double al = 10.0 * std::log10 (std::max (1e-20, total - inHarm) / first);
        say (al < -34.8, "DRIVE 100 on 997 Hz: everything beside the harmonics " + juce::String (al, 1) + " dB | want cleaner than Overdrive Distort, -34.8");
        // the noise and the saturation move together: GRIT's dirt sits on the harmonics DRIVE makes
        const auto g = run (only ({ { "drive", 60 }, { "grit", 40 }, { "freq", 600 } }), sec, 512, &hi), g0 = run (only ({ { "grit", 40 }, { "freq", 600 } }), sec, 512, &hi);
        const double around = (bandDb (g, 3400, 3900) - rmsDb (g, 0, 4800, sec - 4800)) - (bandDb (g0, 3400, 3900) - rmsDb (g0, 0, 4800, sec - 4800));
        say (around > 6, "GRIT 40 at 600 Hz on a 1 kHz tone, noise beside the third harmonic (3.4-3.9 kHz) re the output, DRIVE 0 -> 60: " + juce::String (around, 1) + " dB more | want > 6");
        // turning DRIVE while a low tone plays: no click (largest sample-to-sample jump against the steady setting)
        JoggerProcessor p; p.prepareToPlay (kFs, 64); setParams (p, only ({ { "drive", 20 }, { "bias", 50 } }));
        const auto low = sine (80, -12, sec); juce::AudioBuffer<float> buf (2, 64); juce::MidiBuffer midi; float last = 0, jump = 0, steady = 0;
        for (int d = 0; d + 64 <= sec; d += 64)
        {
            if (d == 64 * 300) setParams (p, { { "drive", 80 } });
            buf.copyFrom (0, 0, low, 0, d, 64); buf.copyFrom (1, 0, low, 1, d, 64); p.processBlock (buf, midi);
            for (int i = 0; i < 64; ++i) { const float v = buf.getSample (0, i), j = std::abs (v - last); last = v; if (d > 64 * 450) steady = std::max (steady, j); else if (d >= 64 * 298) jump = std::max (jump, j); }
        }
        say (jump < steady * 1.5f, "DRIVE 20 -> 80 in one step on 80 Hz: largest sample step " + juce::String (jump, 4) + ", steady at 80 " + juce::String (steady, 4) + " | want < 1.5 x");
    }
    // 12. CPU: 10 s of everything on, stereo
    {
        const auto in = sine (220, -12, 10 * sec);
        const auto t0 = threadMs();                    // this thread's own time: a busy machine is not the plug-in's fault
        run ({ { "trace", 60 }, { "pinch", 40 }, { "crackle", 50 }, { "grit", 60 }, { "mode", 1 }, { "crush", 50 }, { "jitter", 30 } }, 10 * sec, 512, &in);
        const double ms = threadMs() - t0;
       #if defined (__x86_64__) || defined (_M_X64)
        const double most = 1000;                             // an Intel Mac of 2012 takes 520
       #else
        const double most = 400;
       #endif
        say (ms < most, "CPU: 10 s rendered in " + juce::String (ms, 0) + " ms (" + juce::String (ms / 100.0, 2) + " % of real time, incl. prepare)");
    }
    {   // presets: silence stays silence in every one; a change of preset under a tone does not click
        const int n = (int) svl::jogger::presets().size();
        float loudest = 0.0f;
        for (int i = 0; i < n; ++i) { const auto o = run ({ { "preset", (float) i } }, 24000); loudest = std::max (loudest, o.getMagnitude (0, o.getNumSamples())); }
        say (juce::exactlyEqual (loudest, 0.0f), "all " + juce::String (n) + " presets: silence in -> largest sample out " + juce::String (loudest, 8));
        float worst = 0.0f; juce::String where;
        for (int i = 0; i < n; ++i)
        {
            const int to = (i + 1) % n;
            JoggerProcessor p; p.setRateAndBufferSizeDetails (kFs, 256); p.prepareToPlay (kFs, 256); p.loadPreset (i);
            juce::AudioBuffer<float> b (2, 256); juce::MidiBuffer midi; float last = 0.0f, before = 0.0f, at = 0.0f, after = 0.0f;
            for (int k = 0; k < 750; ++k)                                   // 2 s, the change, 2 s
            {
                if (k == 375) p.loadPreset (to);
                for (int j = 0; j < 256; ++j) for (int c = 0; c < 2; ++c) b.setSample (c, j, 0.35f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 80.0 * (k * 256 + j) / kFs));
                p.processBlock (b, midi);
                for (int j = 0; j < 256; ++j)
                {
                    const float v = b.getSample (0, j), d = std::abs (v - last); last = v;
                    if (k > 20 && k < 375) before = std::max (before, d); else if (k >= 375 && k < 395) at = std::max (at, d); else if (k >= 395) after = std::max (after, d);
                }
            }
            const float q = at / std::max (before, after);
            if (q > worst) { worst = q; where = juce::String (svl::jogger::presets()[(size_t) i].name) + " -> " + svl::jogger::presets()[(size_t) to].name; }
        }
        say (worst < 1.5f, "changing the preset on 80 Hz: largest step at the change is " + juce::String (worst, 2) + " x the larger of the two sounds' own (" + where + ") | want < 1.5");
    }
    std::printf ("%d fail(s)\n", fails);
    return fails;
}
}

int main (int argc, char** argv)
{
    juce::String out, hover, renderIn, renderOut, feed, notice;
    float scale = 1.0f, seconds = 8.0f, bpm = 120.0f, beats = -1.0f;
    bool helpOpen = false, list = false, meter = false, check = false, self = false;
    int film = 0, settle = 0, slow = 0;
    std::vector<std::pair<juce::String, float>> params;
    for (int i = 1; i < argc; ++i)
    {
        const juce::String a (argv[i]);
        auto next = [&] { return i + 1 < argc ? juce::String (argv[++i]) : juce::String(); };
        if (a == "--out") out = next();
        else if (a == "--scale") scale = next().getFloatValue();
        else if (a == "--hover") hover = next();
        else if (a == "--notice") notice = next();
        else if (a == "--seconds") seconds = next().getFloatValue();
        else if (a == "--bpm") bpm = next().getFloatValue();
        else if (a == "--beats") beats = next().getFloatValue();
        else if (a == "--help") helpOpen = true;
        else if (a == "--list") list = true;
        else if (a == "--feed") feed = next();
        else if (a == "--meter") meter = true;
        else if (a == "--slow") slow = next().getIntValue();
        else if (a == "--settle") settle = next().getIntValue();
        else if (a == "--film") film = next().getIntValue();
        else if (a == "--check") check = true;
        else if (a == "--selftest") self = true;
        else if (a == "--render") { renderIn = next(); renderOut = next(); }
        else if (a.contains ("=")) params.push_back ({ a.upToFirstOccurrenceOf ("=", false, false), a.fromFirstOccurrenceOf ("=", false, false).getFloatValue() });
    }
    juce::ScopedJuceInitialiser_GUI init;

    if (self) return selftest();

    if (renderIn.isNotEmpty())
    {
        juce::AudioBuffer<float> in;
        int total = (int) (seconds * kFs);
        if (renderIn != "-")
        {
            juce::AudioFormatManager fm; fm.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (juce::File::getCurrentWorkingDirectory().getChildFile (renderIn)));
            if (rd == nullptr) { std::printf ("cannot read %s\n", renderIn.toRawUTF8()); return 2; }
            total = (int) rd->lengthInSamples;
            in.setSize (2, total);
            rd->read (&in, 0, total, 0, true, true);
            if (rd->numChannels == 1) in.copyFrom (1, 0, in, 0, 0, total);
        }
        const auto o = run (params, total, 512, renderIn != "-" ? &in : nullptr, bpm);
        juce::File f (juce::File::getCurrentWorkingDirectory().getChildFile (renderOut));
        f.deleteFile();
        juce::WavAudioFormat wf;
        std::unique_ptr<juce::AudioFormatWriter> w (wf.createWriterFor (new juce::FileOutputStream (f), kFs, 2, 24, {}, 0));
        w->writeFromAudioSampleBuffer (o, 0, o.getNumSamples());
        std::printf ("wrote %s\n", f.getFullPathName().toRawUTF8());
        return 0;
    }

    if (out.isEmpty() && ! check && ! meter) { std::printf ("usage: see the header of tests/ui_snapshot.cpp\n"); return 1; }

    JoggerProcessor processor;
    processor.setRateAndBufferSizeDetails (kFs, 512);
    processor.prepareToPlay (kFs, 512);
    setParams (processor, params);
    // plays the processor on from where it was, as a host would (with --feed: that file looped as the input)
    juce::AudioBuffer<float> src;
    if (feed.isNotEmpty())
    {
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (juce::File::getCurrentWorkingDirectory().getChildFile (feed)));
        if (rd == nullptr) { std::printf ("cannot read %s\n", feed.toRawUTF8()); return 2; }
        src.setSize (2, (int) rd->lengthInSamples);
        rd->read (&src, 0, (int) rd->lengthInSamples, 0, true, true);
    }
    Head head; head.bpm = bpm; head.playing = true;
    int played = 0;
    auto playTo = [&] (int end)
    {
        juce::AudioBuffer<float> buf (2, 400); juce::MidiBuffer midi;
        for (; played < end; played += 400)
        {
            head.ppq = (double) played / kFs * bpm / 60.0;
            buf.clear();
            if (src.getNumSamples() > 0)
                for (int c = 0; c < 2; ++c) for (int i = 0; i < 400; ++i) buf.setSample (c, i, src.getSample (c, (played + i) % src.getNumSamples()));
            processor.processBlock (buf, midi);
        }
    };
    const int target = beats >= 0.0f ? (int) (beats * 60.0 / bpm * kFs) / 1600 * 1600 : 0;
    if (beats >= 0.0f) { processor.setPlayHead (&head); playTo (std::max (0, target - 30 * 1600)); }
    std::unique_ptr<juce::AudioProcessorEditor> ed (processor.createEditor());
    auto* e = static_cast<JoggerEditor*> (ed.get());

    if (check)
    {
        int fails = 0;
        auto say = [&] (bool ok, const juce::String& line) { std::printf ("%s  %s\n", ok ? "PASS" : "FAIL", line.toRawUTF8()); fails += ok ? 0 : 1; };
        auto get = [&] (const char* id) { auto* p = processor.apvts.getParameter (id); return p->convertFrom0to1 (p->getValue()); };
        e->settleForSnapshot();

        // 1. glide (signature 1)
        auto* jp = processor.apvts.getParameter ("jog");
        const double from = e->drawnValue ("jog");
        jp->setValueNotifyingHost (jp->convertTo0to1 (5.0f));
        e->advance (1.0f / 30.0f);
        const double one = e->drawnValue ("jog");
        say (one < from && one > 5.0, "glide: JOG " + juce::String (from, 0) + " -> 5, after one tick drawn " + juce::String (one, 1) + " (between)");
        int ticks = 1;
        while (e->drawnValue ("jog") > 5.0 && ticks < 100) { e->advance (1.0f / 30.0f); ++ticks; }
        say (ticks >= 9 && ticks <= 15, "glide settles after " + juce::String (ticks) + " ticks (" + juce::String (ticks / 30.0, 2) + " s) | want 0.3-0.5 s");
        say (std::abs (get ("jog") - 5.0f) < 1e-3f, "the parameter itself changed at once");
        // 2. double-click = the default (signature 2)
        for (auto [id, v, d] : { std::tuple<const char*, float, float> { "drive", 90.0f, 40.0f }, { "bias", 80.0f, 25.0f }, { "trace", 90.0f, 40.0f }, { "tone", 600.0f, 2500.0f }, { "pinch", 70.0f, 0.0f },
                                 { "crackle", 70.0f, 0.0f }, { "grit", 90.0f, 35.0f }, { "freq", 200.0f, 3000.0f }, { "crush", 90.0f, 30.0f },
                                 { "down", 2000.0f, 11025.0f }, { "bits", 3.0f, 10.0f }, { "jitter", 60.0f, 0.0f }, { "jog", 5.0f, 50.0f },
                                 { "shape", 90.0f, 30.0f }, { "swing", 40.0f, 0.0f }, { "mix", 20.0f, 100.0f }, { "out", -9.0f, 0.0f } })
        {
            auto* p = processor.apvts.getParameter (id);
            p->setValueNotifyingHost (p->convertTo0to1 (v));
            e->doubleClick (id);
            say (std::abs (get (id) - d) < 1e-3f, juce::String ("double-click ") + id + " " + juce::String (v, 0) + " -> " + juce::String (get (id), 1) + " (default " + juce::String (d, 0) + ")");
        }
        e->settleForSnapshot();
        // 3. words: every type and rate by click
        juce::String seen;
        for (int t = 0; t < 3; ++t) { e->clickAt (e->wordCentre ("mode" + juce::String (t))); seen << (int) get ("mode"); }
        say (seen == "012", "mode words select NOISE..SINE (saw " + seen + ")");
        seen = {};
        for (int r = 0; r < 7; ++r) { e->clickAt (e->wordCentre ("rate" + juce::String (r))); seen << (int) get ("rate"); }
        say (seen == "0123456", "rate words select 1/2..1/16T (saw " + seen + ")");
        // 4. IN toggles
        const bool in0 = get ("in") > 0.5f;
        e->clickAt (e->wordCentre ("in")); const bool in1 = get ("in") > 0.5f;
        e->clickAt (e->wordCentre ("in"));
        say (in0 && ! in1 && get ("in") > 0.5f, "IN toggles (on -> off -> on)");
        // 5. undo: one step back
        e->clickAt (e->wordCentre ("mode0"));
        processor.undo.undo();
        say ((int) get ("mode") == 2, "Cmd+Z undoes the last mode click (NOISE -> back to SINE): mode " + juce::String ((int) get ("mode")));
        // 6. help in place, window size unchanged; hover lines exist
        const auto sz = e->getBounds();
        e->clickAt (e->wordCentre ("help")); e->advance (0.0f);
        say (e->getBounds() == sz && sz.getWidth() == JoggerEditor::kW && sz.getHeight() == JoggerEditor::kH, "help opens in place, window stays 1000 x 560");
        e->setHelpOpen (false);
        int lines = 0, total = 0;
        juce::StringArray ids (JoggerEditor::knobIds());
        ids.addArray ({ "in", "track", "prev", "next", "name", "station0", "station7", "station24", "help", "icon", "mode0", "mode1", "mode2", "rate0", "rate1", "rate2", "rate3", "rate4", "rate5", "rate6" });
        for (const auto& id : ids)
        { ++total; lines += e->hoverText (id).isNotEmpty(); }
        say (lines == total, "hover summary text for " + juce::String (lines) + " / " + juce::String (total) + " controls and areas");
        say (processor.getLatencySamples() == 144, "latency reported to the host: " + juce::String (processor.getLatencySamples()) + " samples at 48 kHz | want 144 (3 ms)");
        // 6b. presets: every station by click, its values land, one undo step, double-click returns to the preset's value, the state keeps it
        {
            int landed = 0; const int n = (int) svl::jogger::presets().size();
            for (int i = n - 1; i >= 0; --i) { e->clickAt (e->wordCentre ("name")); const bool was = e->isListOpen(); e->clickAt (e->wordCentre ("station" + juce::String (i))); landed += was && ! e->isListOpen() && processor.preset() == i && processor.matches (i); }
            say (landed == n, "presets load from the list, which closes: " + juce::String (landed) + " / " + juce::String (n));
            juce::StringArray names; for (const auto& q : svl::jogger::presets()) names.addIfNotAlreadyThere (q.name);
            say (names.size() == n, "preset names are all different");
            int dial = 0;
            for (int i = 0; i < n; ++i)
            {
                e->clickAt (e->wordCentre ("station" + juce::String (i)));
                for (int k = 0; k < 40; ++k) e->advance (1.0f / 30.0f);
                dial += processor.preset() == i && processor.matches (i) && std::abs (e->needleX() - JoggerEditor::stationX (i)) < 0.01f;
            }
            say (dial == n, "presets load from the dial and the needle stands on them: " + juce::String (dial) + " / " + juce::String (n));
            for (int k = 0; k < 40; ++k) e->advance (1.0f / 30.0f);
            e->clickAt (e->wordCentre ("name")); e->clickAt (e->wordCentre ("station2")); e->advance (1.0f / 30.0f);
            const double mid = e->drawnValue ("drive");
            say (mid > 40.0 && mid < 80.0 && std::abs (get ("drive") - 80.0f) < 0.01f, "Concrete: DRIVE is 80 at once, the knob glides (drawn " + juce::String (mid, 1) + " after one tick)");
            e->clickAt (e->wordCentre ("name")); e->clickAt ({ 900.0f, 540.0f });
            say (! e->isListOpen() && processor.preset() == 2, "a click elsewhere closes the list and changes nothing");
            auto* dp = processor.apvts.getParameter ("drive");
            svl::setParamAsGesture (dp, 33.0f); e->advance (1.0f / 30.0f);
            say (e->shownPreset() == "CONCRETE *", "a moved knob stars the name: " + e->shownPreset());
            e->doubleClick ("drive"); e->advance (1.0f / 30.0f);
            say (std::abs (get ("drive") - 80.0f) < 0.01f && e->shownPreset() == "CONCRETE", "double-click returns to the preset's value (80), the star goes");
            e->clickAt (e->wordCentre ("next")); const bool nx = processor.preset() == 3;
            processor.undo.undo(); processor.followUndo();
            say (nx && processor.preset() == 2 && processor.matches (2), "next goes to preset 3; one undo brings preset 2 back");
            juce::MemoryBlock m; processor.getStateInformation (m);
            processor.loadPreset (9); processor.setStateInformation (m.getData(), (int) m.getSize());
            say (processor.preset() == 2 && processor.matches (2), "the session keeps the preset");
            svl::setParamAsGesture (processor.apvts.getParameter ("in"), 0.0f); processor.loadPreset (5);
            say (get ("in") < 0.5f, "a preset does not touch IN");
            processor.loadPreset (0); e->settleForSnapshot();
        }
        // 6c. the programmes on the tube answer the right sounds, at every sample rate in use
        for (double fs : { 44100.0, 48000.0, 96000.0 })
        {
            const int N = TubeShow::kNeed, hop = (int) (fs / 30.0);
            // plays 'gen (seconds)' into a fresh picture for a number of frames
            auto play = [&] (TubeShow& t, TubeShow::Kind kind, int frames, auto gen)
            {
                std::vector<float> b ((size_t) N);
                for (int f = 1; f <= frames; ++f) { for (int i = 0; i < N; ++i) { const double at = (f * hop - N + i) / fs; b[(size_t) i] = at < 0 ? 0.0f : (float) gen (at); } t.frame (b.data(), fs, kind); }
            };
            auto sine = [] (double f, double at) { return 0.2 * std::sin (6.283185307179586 * f * at); };
            juce::Random rnd (7);
            TubeShow v; play (v, TubeShow::kVoice, 20, [&] (double at) { return sine (220, at); }); const float loud = v.mouth();
            play (v, TubeShow::kVoice, 20, [] (double) { return 0.0; }); const float shut = v.mouth();
            TubeShow k, h; play (k, TubeShow::kDrums, 1, [&] (double at) { return sine (60, at); }); play (h, TubeShow::kDrums, 1, [&] (double at) { return sine (9000, at); });
            int strings = 0, keys = 0, wrong = 0;
            const double open[4] = { 41.2034, 55.0, 73.4162, 97.9989 };
            for (int i = 0; i < 4; ++i) { TubeShow b; play (b, TubeShow::kBass, 20, [&] (double at) { return sine (open[i], at); }); strings += b.string() == i; }
            TubeShow c; play (c, TubeShow::kSynth, 20, [&] (double at) { return sine (261.6256, at) + sine (329.6276, at) + sine (391.9954, at); });
            for (int i = 12; i < 24; ++i) { const bool want = i == 12 || i == 16 || i == 19; keys += want && c.keyDown (i); wrong += ! want && c.keyDown (i); }
            say (loud > 0.8f && shut < 0.05f && k.kick() > 0.9f && k.hat() < 0.5f && h.hat() > 0.9f && h.kick() < 0.5f && strings == 4 && keys == 3 && wrong == 0,
                 "tube at " + juce::String (fs / 1000.0, 1) + " kHz: mouth " + juce::String (loud, 2) + " on a tone, " + juce::String (shut, 2) + " in silence; 60 Hz kick " + juce::String (k.kick(), 2) + " hat " + juce::String (k.hat(), 2)
                 + "; 9 kHz kick " + juce::String (h.kick(), 2) + " hat " + juce::String (h.hat(), 2) + "; open strings " + juce::String (strings) + " / 4; C E G keys " + juce::String (keys) + " / 3, wrong keys " + juce::String (wrong));
        }
        // 7. the CRT shows the dirt, not the input: dark with nothing, dark with a clean signal (MIX 0), lit with dirt
        {
            auto play = [&] (float mixPct, bool sound)
            {
                setParams (processor, { { "mix", mixPct }, { "in", 1 } });
                juce::AudioBuffer<float> b (2, 512); juce::MidiBuffer midi; juce::Random r (5);
                for (int k = 0; k < 94; ++k)
                { for (int c = 0; c < 2; ++c) for (int i = 0; i < 512; ++i) b.setSample (c, i, sound ? 0.4f * (r.nextFloat() - 0.5f) : 0.0f); processor.processBlock (b, midi); }
                for (int k = 0; k < 12; ++k) e->advance (1.0f / 30.0f);
                return e->crt().brightness();
            };
            processor.loadPreset (0);
            const float none = play (100, false), lit = play (100, true), clean = play (0, true);
            say (lit > 5.0f * none && clean < 1.2f * none, "CRT mean light: no input " + juce::String (none, 4) + ", dirt " + juce::String (lit, 4) + ", same input at MIX 0 " + juce::String (clean, 4) + " | want lit only by dirt");
            // the snow: none without dirt (and the programme still plays), more with every step of DRIVE, for every kind of sound level
            processor.loadPreset (13);
            float picture = play (0, true); for (int k = 0; k < 40; ++k) e->advance (1.0f / 30.0f);
            picture = e->crt().brightness(); const float at0 = e->snowNow();
            say (at0 < 0.001f && picture > 5.0f * none, "no dirt: snow " + juce::String (at0, 4) + ", the programme still shows (mean light " + juce::String (picture, 3) + ")");
            setParams (processor, { { "trace", 0 }, { "grit", 0 }, { "crush", 0 }, { "jog", 0 }, { "crackle", 0 }, { "pinch", 0 }, { "bias", 0 }, { "out", 0 } });
            juce::String climb; bool up = true; float before = -1.0f;
            for (int d = 0; d <= 100; d += 10) { setParams (processor, { { "drive", (float) d } }); (void) play (100, true); const float q = e->snowNow(); up = up && q > before; before = q; climb += " " + juce::String (q, 2); }
            say (up, "snow at DRIVE 0, 10 .. 100:" + climb + " | want every step higher");
            // every control open: the picture is lost in the snow; the dirtiest presets keep it
            setParams (processor, { { "drive", 100 }, { "bias", 100 }, { "trace", 100 }, { "pinch", 100 }, { "crackle", 100 }, { "grit", 100 }, { "crush", 100 }, { "down", 500 }, { "bits", 1 }, { "jitter", 100 }, { "mix", 100 } });
            // a played note (110 Hz with its harmonics, -14 dBFS), as music comes in; white noise is the hardest case and not what a preset is made for
            auto note = [&]
            {
                juce::AudioBuffer<float> b (2, 512); juce::MidiBuffer midi; double ph = 0.0;
                for (int k = 0; k < 376; ++k)
                {
                    for (int i = 0; i < 512; ++i) { ph += 110.0 / processor.getSampleRate(); float v = 0.0f; for (int h = 1; h <= 8; ++h) v += (float) std::sin (6.283185307179586 * ph * h) / (float) h; for (int c = 0; c < 2; ++c) b.setSample (c, i, 0.2f * v); }
                    processor.processBlock (b, midi);
                    if (k % 6 == 5) e->advance (1.0f / 30.0f);
                }
                return e->goneNow();
            };
            const float lostAll = note();
            juce::String kept; float keptMost = 0.0f;
            for (int p : { 2, 6, 14, 16, 17 }) { processor.loadPreset (p); const float g = note(); keptMost = std::max (keptMost, g); kept += " " + juce::String (g, 2); }
            processor.loadPreset (13);
            setParams (processor, { { "trace", 0 }, { "grit", 0 }, { "crush", 0 }, { "jog", 0 }, { "crackle", 0 }, { "pinch", 0 }, { "bias", 0 }, { "out", 0 }, { "drive", 100 } });
            // every engine marks the tube its own way: each knob alone moves the picture away from the clean one
            {
                auto shot = [&] (const std::vector<std::pair<juce::String, float>>& q)
                {
                    processor.loadPreset (13);
                    setParams (processor, { { "drive", 0 }, { "trace", 0 }, { "grit", 0 }, { "crush", 0 }, { "pinch", 0 }, { "crackle", 0 }, { "jog", 0 }, { "bias", 0 }, { "out", 0 }, { "mix", 100 } });
                    for (auto& [id, val] : q) setParams (processor, { { id, val } });
                    (void) note();
                    return e->crt().picture().createCopy();
                };
                auto apart = [] (const juce::Image& a, const juce::Image& b)
                {
                    const juce::Image::BitmapData da (a, juce::Image::BitmapData::readOnly), db (b, juce::Image::BitmapData::readOnly);
                    double sum = 0.0; int n = 0;
                    for (int y = 0; y < a.getHeight(); y += 3) for (int x = 0; x < a.getWidth(); x += 3) { sum += std::abs (da.getPixelColour (x, y).getBrightness() - db.getPixelColour (x, y).getBrightness()); ++n; }
                    return (float) (sum / std::max (1, n));
                };
                const auto clean = shot (std::vector<std::pair<juce::String, float>> {});
                juce::String each; float least = 1.0f;
                const std::vector<std::pair<juce::String, std::vector<std::pair<juce::String, float>>>> knobs = {
                    { "DRIVE", { { "drive", 60 } } }, { "TRACE", { { "trace", 60 } } }, { "PINCH", { { "pinch", 80 } } }, { "CRACKLE", { { "crackle", 80 } } },
                    { "GRIT", { { "grit", 60 } } }, { "CRUSH", { { "crush", 80 }, { "down", 3000 } } }, { "JOG", { { "jog", 100 }, { "drive", 40 } } }, { "OUT", { { "out", -12 } } } };
                for (auto& [name, q] : knobs) { const float d = apart (clean, shot (q)); least = std::min (least, d); each += " " + juce::String (name) + " " + juce::String (d, 3); }
                say (least > 0.02f, "each engine marks the tube (mean change of light against no dirt):" + each + " | want > 0.02 each");
                processor.loadPreset (13);
                setParams (processor, { { "trace", 0 }, { "grit", 0 }, { "crush", 0 }, { "jog", 0 }, { "crackle", 0 }, { "pinch", 0 }, { "bias", 0 }, { "out", 0 }, { "drive", 100 } });
            }
            say (lostAll > 0.9f && keptMost < 0.05f, "picture lost: every control open " + juce::String (lostAll, 2) + "; dirtiest presets" + kept + " | want > 0.9 open, < 0.05 presets");
            bool rises = true; for (double q = -53.5; q < 24.0; q += 0.5) rises = rises && CrtScreen::snowFor (q) > CrtScreen::snowFor (q - 0.5);
            say (rises && CrtScreen::snowFor (-54.0) <= 0.0f, "the scale starts at 0 and rises with every half dB from -54 to +24 dB");
            // the figure is what is heard: a bass note with a little DRIVE has its harmonics some 43 dB down, not the 14 dB of a turned phase
            {
                setParams (processor, { { "drive", 10 } });
                juce::AudioBuffer<float> b (2, 480); juce::MidiBuffer midi; std::vector<float> a (4800), d (4800); int at = 0;
                for (int k = 0; k < 100; ++k) { for (int i = 0; i < 480; ++i, ++at) for (int c = 0; c < 2; ++c) b.setSample (c, i, 0.126f * (float) std::sin (6.283185307179586 * 60.0 * at / 48000.0)); processor.processBlock (b, midi); }
                processor.copyInput (a.data(), 4800); processor.copyDirt (d.data(), 4800); double x = 0, y = 0; for (int i = 0; i < 4800; ++i) { x += a[(size_t) i] * a[(size_t) i]; y += d[(size_t) i] * d[(size_t) i]; }
                const double r = 10.0 * std::log10 (y / x);
                say (std::abs (r + 43.0) < 2.0, "dirt of 60 Hz at DRIVE 10: " + juce::String (r, 1) + " dB re the input | want -43 +-2 (its harmonics)");
            }
            double ms = 0.0; juce::String each;
            for (int p : { 0, 1, 7, 13, 19 })                     // the slowest of the plain picture and the four programmes
            {
                processor.loadPreset (p); play (100, true);
                double one = 1.0e9;                               // the best of six runs of ten: what the frame costs, not what else the Mac is doing
                for (int run = 0; run < 6; ++run)
                {
                    const double t0 = threadMs();
                    for (int k = 0; k < 10; ++k) e->advance (1.0f / 30.0f);
                    one = std::min (one, (threadMs() - t0) / 10.0);
                }
                ms = std::max (ms, one); each += " " + juce::String (one, 1);
            }
           #if defined (__x86_64__) || defined (_M_X64)
            const double want = 33.0;                         // an old Intel Mac draws it at full sharpness for 3 s at most, then easeTube() takes over (next check)
           #else
            const double want = 12.0;                         // the limit the product itself acts on (slowMs); a quiet M2 needs 5.5-6.4
           #endif
            say (ms < want, "CRT frame " + juce::String (ms, 2) + " ms of the 33 ms between frames (plain, drums, bass, voice, synth:" + each + ") | want < " + juce::String (want, 0));
            // a slow machine: the tube steps down to 1.5 and then to 1.0, each after 3 s, and a fast one is left alone
            {
                const int full = e->tubeWidth();
                e->slowMs = 1.0e6; e->tubeMs = 20.0; for (int k = 0; k < 200; ++k) e->easeTube();
                const bool kept = e->tubeWidth() == full;
                e->slowMs = 12.0; juce::String steps; int w[3] {};
                for (int st = 0; st < 3; ++st)
                {
                    e->tubeMs = 20.0; for (int k = 0; k < 90; ++k) e->easeTube();
                    w[st] = e->tubeWidth(); play (40, true);
                    double one = 1.0e9;
                    for (int run = 0; run < 6; ++run) { const double t0 = threadMs(); for (int k = 0; k < 10; ++k) e->advance (1.0f / 30.0f); one = std::min (one, (threadMs() - t0) / 10.0); }
                    steps += " " + juce::String (w[st]) + " px " + juce::String (one, 1) + " ms,";
                }
                say (kept && w[0] < full && w[1] < w[0] && w[2] == w[1], "slow machine: the tube goes from " + juce::String (full) + " px to" + steps + " a fast one keeps it");
            }
        }
        std::printf ("%d fail(s)\n", fails);
        return fails;
    }

    if (meter)
    {   // six seconds: the dirt against the input (dB, over all of it) and the snow the screen shows for it
        double ei = 1e-12, eo = 0.0, sum = 0.0, mi = 0, md = 0, mc = 0; float most = 0.0f; std::vector<float> a (1600), b (1600);
        for (int k = 0; k < 180; ++k)
        {
            playTo (played + 1600); e->advance (1.0f / 30.0f);
            processor.copyInput (a.data(), 1600); processor.copyDirt (b.data(), 1600);
            for (int i = 0; i < 1600; ++i) { ei += juce::square ((double) a[(size_t) i]); eo += juce::square ((double) b[(size_t) i]); }
            sum += e->snowNow(); most = std::max (most, e->snowNow()); { double i0, d0, c0; e->energies (i0, d0, c0); mi += i0; md += d0; mc += c0; }
        }
        std::printf ("%-16s dirt / input %6.1f dB   damage %6.1f dB   snow mean %.3f  most %.3f  gone %.2f\n", e->shownPreset().toRawUTF8(), 10.0 * std::log10 (eo / ei + 1e-12), [&] { const double w = std::clamp (mc / std::max (mc + md, mi), 1.0e-9, 1.0); return 10.0 * std::log10 ((1.0 - w + 1.0e-9) / w); }(), sum / 180.0, most, e->goneNow());
        return 0;
    }

    e->settleForSnapshot();
    for (int k = 29; k >= 0; --k) { if (beats >= 0.0f) playTo (target - k * 1600); e->advance (1.0f / 30.0f); }   // a second of the screen's life
    if (hover.isNotEmpty()) e->setHoverForSnapshot (hover);
    if (notice.isNotEmpty()) e->forceNoticeForSnapshot (notice == "crash" ? svl::connect::Connect::Line::crash : svl::connect::Connect::Line::update, "1.0.0");
    e->setHelpOpen (helpOpen);
    if (list) e->clickAt (e->wordCentre ("name"));
    const juce::File f (juce::File::getCurrentWorkingDirectory().getChildFile (out));
    (void) e->createComponentSnapshot (e->getLocalBounds(), true, scale);      // tells the screen its scale; the next frame is drawn at it
    if (slow > 0) { juce::ignoreUnused (e->createComponentSnapshot (e->getLocalBounds(), false, scale)); e->tubeMs = 20.0; for (int k = 0; k < 90 * slow; ++k) e->easeTube(); }
    for (int k = 0; k < settle; ++k) { if (beats >= 0.0f) playTo (target + (k + 1) * 1600); e->advance (1.0f / 30.0f); }
    for (int k = 0; k < std::max (1, film); ++k)
    {
        if (film > 0 || k == 0) { if (beats >= 0.0f && film > 0) playTo (target + (k + 1) * 1600); e->advance (1.0f / 30.0f); }
        const auto img = e->createComponentSnapshot (e->getLocalBounds(), true, scale);
        const auto to = film > 0 ? f.getSiblingFile (f.getFileNameWithoutExtension() + "_" + juce::String (k + 1).paddedLeft ('0', 4) + ".png") : f;
        to.deleteFile();
        juce::FileOutputStream os (to);
        if (! os.openedOk() || ! juce::PNGImageFormat().writeImageToStream (img, os)) { std::printf ("could not write %s\n", out.toRawUTF8()); return 2; }
        if (k == 0) std::printf ("wrote %s (%d x %d)\n", to.getFullPathName().toRawUTF8(), img.getWidth(), img.getHeight());
    }
    processor.setPlayHead (nullptr);
    return 0;
}
