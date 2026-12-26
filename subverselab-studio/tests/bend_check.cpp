// bend_check (2.0, owner 8 Dec): the pitch bend moves a held note to the pitch of the key above / below in the tuning that plays,
// whatever that interval is. Measured on the output: the frequency of a plain sine before and after the bend (zero crossings,
// interpolated, over 0.4 s), in cents, against the tuning's own step.
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cstdio>

static int failures = 0, checks = 0;
static void check (bool ok, const juce::String& what)
{
    ++checks; if (! ok) ++failures;
    std::printf ("%s  %s\n", ok ? "ok  " : "FAIL", what.toRawUTF8());
}

static double freqOf (const std::vector<float>& x, double sr)
{
    double first = -1, last = -1; int n = 0;
    for (size_t i = 1; i < x.size(); ++i)
        if (x[i - 1] < 0.0f && x[i] >= 0.0f)
        {
            const double t = (double) (i - 1) + x[i - 1] / (x[i - 1] - x[i]);
            if (first < 0) first = t; else ++n;
            last = t;
        }
    return n > 0 ? sr * n / (last - first) : 0.0;
}

static void plainSine (svl::Engine& e)
{
    using namespace svl;
    for (int o = 0; o < kNumOsc; ++o) e.setParam (oscParam (o, O_TYPE), (float) OscType::off, true);
    e.setParam (oscParam (0, O_TYPE), (float) OscType::sine, true);
    e.setParam (oscParam (0, O_LEVEL), 1.0f, true);
    e.setParam (FLT_CUTOFF, 20000.0f, true); e.setParam (FLT_ENVAMT, 0.0f, true);
    e.setParam (DRIFT_CENTS, 0.0f, true); e.setParam (DRIFT_AMP, 0.0f, true); e.setParam (FLOOR_LEVEL, 0.0f, true);
    e.setParam (FXD_MIX, 0.0f, true); e.setParam (FXE_MIX, 0.0f, true); e.setParam (FXR_MIX, 0.0f, true);
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const double sr = 48000.0;
    using namespace svl;

    // ---- the engine: a held key, bent to +1 / -1
    auto run = [&] (std::function<void (Engine&)> setup, std::function<void (Engine&)> on, float bend) -> std::pair<double, double>
    {
        Engine e; ParamSet ps; ps.reset(); e.setParams (ps, true); plainSine (e); e.prepare (sr); setup (e);
        on (e);
        std::vector<float> L (512), R (512), a, b;
        for (int i = 0; i < 40; ++i) { e.process (L.data(), R.data(), 512); if (i >= 2) a.insert (a.end(), L.begin(), L.end()); }
        e.setPitchBend (bend);
        for (int i = 0; i < 20; ++i) e.process (L.data(), R.data(), 512);   // the glide of the smoother
        for (int i = 0; i < 40; ++i) { e.process (L.data(), R.data(), 512); b.insert (b.end(), L.begin(), L.end()); }
        return { freqOf (a, sr), freqOf (b, sr) };
    };
    auto cents = [] (std::pair<double, double> f) { return 1200.0 * std::log2 (f.second / f.first); };
    auto near = [] (double a, double b) { return std::abs (a - b) < 0.5; };   // half a cent

    {   // 12-TET, step mode (the default): the next key is a semitone
        const double up = cents (run ([] (Engine&) {}, [] (Engine& e) { e.noteOn (60, 0.8f, 0); }, 1.0f));
        const double dn = cents (run ([] (Engine&) {}, [] (Engine& e) { e.noteOn (60, 0.8f, 0); }, -1.0f));
        const double half = cents (run ([] (Engine&) {}, [] (Engine& e) { e.noteOn (60, 0.8f, 0); }, 0.5f));
        check (near (up, 100.0) && near (dn, -100.0) && near (half, 50.0),
               "12-TET C4 bent: up " + juce::String (up, 2) + " ct, down " + juce::String (dn, 2) + " ct, half up " + juce::String (half, 2) + " ct (100 / -100 / 50)");
    }
    {   // an uneven tuning table: C# 4 commas (90.57 ct) above C, B 5 commas (113.21 ct) below
        const double comma = 1200.0 / 53.0;
        auto setup = [&] (Engine& e)
        {
            float t[128]; for (int k = 0; k < 128; ++k) t[k] = (float) k;
            t[61] = (float) (60.0 + 4.0 * comma / 100.0); t[59] = (float) (60.0 - 5.0 * comma / 100.0);
            e.setTuning (t);
        };
        const double up = cents (run (setup, [] (Engine& e) { e.noteOn (60, 0.8f, 0); }, 1.0f));
        const double dn = cents (run (setup, [] (Engine& e) { e.noteOn (60, 0.8f, 0); }, -1.0f));
        check (near (up, 4.0 * comma) && near (dn, -5.0 * comma),
               "makam table C4 bent: up " + juce::String (up, 2) + " ct (4 commas " + juce::String (4.0 * comma, 2) + "), down " + juce::String (dn, 2)
               + " ct (5 commas " + juce::String (-5.0 * comma, 2) + ")");
    }
    {   // micro mode: C# sits on the high row (+1 step of 53): C4 bent up lands on that C#
        const double comma = 1200.0 / 53.0;
        auto setup = [&] (Engine& e) { e.setParam (TUNE_MODE, 1.0f, true); e.setParam (TUNE_EDO, 53.0f, true); e.setParam (ROW_UP, 1.0f, true); e.setParam (TUNE_ROW0 + 1, 2.0f, true); };
        const double up = cents (run (setup, [] (Engine& e) { e.noteOn (60, 0.8f, 0); }, 1.0f));
        check (near (up, 100.0 + comma), "micro, C# on the high row: C4 bent up " + juce::String (up, 2) + " ct (" + juce::String (100.0 + comma, 2) + ")");
    }
    {   // semitones mode keeps the bend range
        auto setup = [] (Engine& e) { e.setParam (V_BEND_MODE, 0.0f, true); e.setParam (V_BEND, 7.0f, true); };
        const double up = cents (run (setup, [] (Engine& e) { e.noteOn (60, 0.8f, 0); }, 1.0f));
        check (near (up, 700.0), "semitones mode, range 7: bent up " + juce::String (up, 2) + " ct (700)");
    }
    {   // mono legato: back to the earlier key, the bend takes that key's step
        auto setup = [] (Engine& e)
        {
            e.setParam (V_MODE, (float) VoiceMode::legato, true);
            float t[128]; for (int k = 0; k < 128; ++k) t[k] = (float) k; t[65] = 64.5f; e.setTuning (t);   // F a quarter tone low
        };
        auto on = [] (Engine& e)
        {
            e.noteOn (64, 0.8f, 0); e.noteOn (67, 0.8f, 10); e.noteOff (67, 20);   // E held, G pressed and let go: back to E
        };
        const double up = cents (run (setup, on, 1.0f));
        check (near (up, 50.0), "legato, back to E after G: bent up " + juce::String (up, 2) + " ct (F is 50 ct above E)");
    }

    {   // the lever pushed forward: vibrato on the held note, measured cycle by cycle
        Engine e; ParamSet ps; ps.reset(); e.setParams (ps, true); plainSine (e); e.prepare (sr);
        e.noteOn (69, 0.8f, 0);
        std::vector<float> L (512), R (512), x;
        for (int i = 0; i < 20; ++i) e.process (L.data(), R.data(), 512);
        e.setVibrato (1.0f);
        for (int i = 0; i < 20; ++i) e.process (L.data(), R.data(), 512);
        for (int i = 0; i < 188; ++i) { e.process (L.data(), R.data(), 512); x.insert (x.end(), L.begin(), L.end()); }   // ~2 s
        std::vector<double> zc;
        for (size_t i = 1; i < x.size(); ++i) if (x[i - 1] < 0.0f && x[i] >= 0.0f) zc.push_back ((double) (i - 1) + x[i - 1] / (x[i - 1] - x[i]));
        std::vector<double> c;   // cents against 440 Hz, one value per cycle
        for (size_t i = 1; i < zc.size(); ++i) c.push_back (1200.0 * std::log2 (sr / (zc[i] - zc[i - 1]) / 440.0));
        double lo = 1e9, hi = -1e9, mean = 0; for (double v : c) { lo = std::min (lo, v); hi = std::max (hi, v); mean += v; } mean /= (double) c.size();
        int ups = 0; for (size_t i = 1; i < c.size(); ++i) if (c[i - 1] < mean && c[i] >= mean) ++ups;
        const double secs = (zc.back() - zc.front()) / sr, rate = ups / secs;
        check (std::abs (hi - 40.0) < 2.0 && std::abs (lo + 40.0) < 2.0 && std::abs (rate - 5.5) < 0.6,
               "lever forward: vibrato " + juce::String (lo, 1) + " .. +" + juce::String (hi, 1) + " ct (+-40), " + juce::String (rate, 2) + " Hz (5.5)");
        e.setVibrato (0.0f);
        x.clear();
        for (int i = 0; i < 20; ++i) e.process (L.data(), R.data(), 512);
        for (int i = 0; i < 40; ++i) { e.process (L.data(), R.data(), 512); x.insert (x.end(), L.begin(), L.end()); }
        const double back = 1200.0 * std::log2 (freqOf (x, sr) / 440.0);
        check (std::abs (back) < 0.5, "lever back: no vibrato (" + juce::String (back, 2) + " ct from A4)");
    }

    // ---- through the processor: the strip (uiSetBend), the MIDI wheel, a panel row note
    {
        auto viaProc = [&] (int key, int row, std::function<void (JingFangProcessor&, juce::MidiBuffer&)> bend, const juce::String& song = {}) -> double
        {
            JingFangProcessor p;
            if (song.isNotEmpty()) p.setStateInformation (song.toRawUTF8(), (int) song.getNumBytesAsUTF8());
            p.setRateAndBufferSizeDetails (sr, 512); p.prepareToPlay (sr, 512);
            p.uiNoteOn (key, row, 0.8f);
            juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer m;
            std::vector<float> a, b;
            for (int i = 0; i < 40; ++i) { p.processBlock (buf, m); if (i >= 10) a.insert (a.end(), buf.getReadPointer (0), buf.getReadPointer (0) + 512); }
            bend (p, m);
            for (int i = 0; i < 20; ++i) { p.processBlock (buf, m); m.clear(); }
            for (int i = 0; i < 40; ++i) { p.processBlock (buf, m); b.insert (b.end(), buf.getReadPointer (0), buf.getReadPointer (0) + 512); }
            return 1200.0 * std::log2 (freqOf (b, sr) / freqOf (a, sr));
        };
        const double strip = viaProc (60, -1, [] (JingFangProcessor& p, juce::MidiBuffer&) { p.uiSetBend (1.0f); });
        check (near (strip, 100.0), "processor, strip full up on C4: " + juce::String (strip, 2) + " ct (100)");
        const double wheel = viaProc (60, -1, [] (JingFangProcessor&, juce::MidiBuffer& m) { m.addEvent (juce::MidiMessage::pitchWheel (1, 0), 0); });
        check (near (wheel, -100.0), "processor, MIDI wheel full down on C4: " + juce::String (wheel, 2) + " ct (-100)");
        const double row = viaProc (64, 2, [] (JingFangProcessor& p, juce::MidiBuffer&) { p.uiSetBend (1.0f); });
        check (near (row, 100.0), "processor, high-row E4 bent up to the high-row F4: " + juce::String (row, 2) + " ct (100: both one step up)");

        // a song saved before 2.0 does not know the bend switch: its wheel keeps bending by BEND's semitones (22 Dec: it had become one step)
        auto songWith = [&] (float mode)
        {
            JingFangProcessor p; p.apvts.getParameter ("voice.bend_mode")->setValueNotifyingHost (mode);
            p.setRateAndBufferSizeDetails (sr, 512); p.prepareToPlay (sr, 512);
            juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer m; p.processBlock (buf, m);
            juce::MemoryBlock st; p.getStateInformation (st); return st.toString();
        };
        const auto step = songWith (1.0f), semi = songWith (0.0f);
        juce::StringArray lines; lines.addLines (step); int gone = 0;
        for (int i = lines.size(); --i >= 0;) if (lines[i].contains ("\"voice.bend_mode\"")) { lines.remove (i); ++gone; }
        const auto old = lines.joinIntoString ("\n");
        auto wheelUp = [] (JingFangProcessor&, juce::MidiBuffer& m) { m.addEvent (juce::MidiMessage::pitchWheel (1, 16383), 0); };
        const double o = viaProc (60, -1, wheelUp, old), s1 = viaProc (60, -1, wheelUp, step), s0 = viaProc (60, -1, wheelUp, semi);
        check (gone == 2 && near (o, 200.0), "a song without the bend switch (1.x), BEND 2, wheel full up on C4: " + juce::String (o, 2) + " ct (200)");
        check (near (s1, 100.0) && near (s0, 200.0), "a 2.0 song keeps its switch: STEP " + juce::String (s1, 2) + " ct (100), SEMI " + juce::String (s0, 2) + " ct (200)");
        JingFangProcessor q; const bool fresh = q.exactValue (V_BEND_MODE) > 0.5f; q.setStateInformation (old.toRawUTF8(), (int) old.getNumBytesAsUTF8());
        const bool semiNow = q.exactValue (V_BEND_MODE) < 0.5f && q.loadedValue ("voice.bend_mode") < 0.5f; q.loadPresetIndex (0);
        check (fresh && semiNow && q.exactValue (V_BEND_MODE) > 0.5f, "a new unit opens on STEP, the old song on SEMI (its double-click value too), a preset picked after it on STEP");
    }

    // ---- the strip on the panel: Shift / Ctrl glide it, a sharp's Shift does not bend, the label switches the mode
    {
        JingFangProcessor p;
        p.setRateAndBufferSizeDetails (sr, 512); p.prepareToPlay (sr, 512);
        std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
        auto& s = static_cast<JingFangEditor*> (ed.get())->bendStripView();
        s.setKeys (true, false); s.advanceForTest (80);
        const float mid = s.value();
        s.advanceForTest (200);
        const float full = s.value();
        s.setKeys (false, false); s.advanceForTest (120);
        check (mid > 0.3f && mid < 0.8f && full == 1.0f && s.value() == 0.0f && p.uiBendValue() == 0.0f,
               "Shift glides the strip up (80 ms: " + juce::String (mid, 2) + ", 280 ms: " + juce::String (full, 2) + "), back to 0 after release");
        if (argc > 1)
        {   // the strip half up and full down, with the PLAY module around it (for the eye)
            const juce::File dir (argv[1]); dir.createDirectory();
            auto shot = [&] (const char* name)
            {
                auto* kb = s.getParentComponent();   // the keyboard: the strip in its left column
                auto img = kb->createComponentSnapshot ({ 0, 0, 240, kb->getHeight() }, true, 4.0f);
                juce::FileOutputStream fo (dir.getChildFile (name)); fo.setPosition (0); fo.truncate();
                juce::PNGImageFormat().writeImageToStream (img, fo);
            };
            shot ("strip_rest.png");
            s.setKeys (true, false); s.advanceForTest (80); shot ("strip_half_up.png");
            s.setKeys (false, false); s.advanceForTest (200);
            s.setKeys (false, true); s.advanceForTest (300); shot ("strip_full_down.png");
            s.setKeys (false, false); s.advanceForTest (200);
            s.setKeys (true, false, true); s.advanceForTest (300); shot ("strip_up_vibrato.png");
            s.setKeys (false, false); s.advanceForTest (200);
        }
        s.setKeys (false, true); s.advanceForTest (300);
        check (s.value() == -1.0f && p.uiBendValue() == -1.0f, "Ctrl bends down to -1 (" + juce::String (s.value(), 2) + ")");
        s.setKeys (false, false); s.advanceForTest (200);
        s.setKeys (true, false); s.sharpUsedShift(); s.setKeys (true, false); s.advanceForTest (300);
        check (s.value() == 0.0f, "Shift held for a sharp does not bend (" + juce::String (s.value(), 2) + ")");
        s.setKeys (false, false); s.setKeys (true, false); s.advanceForTest (300);
        check (s.value() == 1.0f, "after Shift is let go, it bends again (" + juce::String (s.value(), 2) + ")");
        s.setKeys (false, false); s.advanceForTest (200);
        s.setKeys (false, false, true); s.advanceForTest (300);
        const float fwd = s.vibrato(), fwdProc = p.uiVibratoValue();
        s.setKeys (false, false, false); s.advanceForTest (120);
        check (fwd == 1.0f && fwdProc == 1.0f && s.vibrato() == 0.0f && p.uiVibratoValue() == 0.0f, "Alt pushes the lever forward (vibrato 1), back to 0 on release");
        {   // the mouse: drag right a full travel and up a full reach, then let go
            const auto pv = s.pivot();
            auto ev = [&] (juce::Point<float> at) { return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, {}, 1.0f, 0, 0, 0, 0, &s, &s, juce::Time::getCurrentTime(), pv, juce::Time::getCurrentTime(), 1, true); };
            s.mouseDown (ev (pv)); s.mouseDrag (ev (pv + juce::Point<float> (s.travel(), -s.reach())));
            const float b = s.value(), v = s.vibrato();
            s.mouseUp (ev (pv)); s.advanceForTest (150);
            check (b > 0.999f && v > 0.999f && s.value() == 0.0f && s.vibrato() == 0.0f,
                   "drag right + forward: bend " + juce::String (b, 2) + ", vibrato " + juce::String (v, 2) + "; the spring brings both back");
        }
        const bool before = s.stepMode();
        std::printf ("strip bounds %s\n", s.getBounds().toString().toRawUTF8());
        const auto mr = s.modeRect().getCentre();
        const auto me = juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), mr, {}, 1.0f, 0, 0, 0, 0, &s, &s, juce::Time::getCurrentTime(), mr, juce::Time::getCurrentTime(), 1, false);
        s.mouseDown (me); s.mouseUp (me);
        { juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer m; p.processBlock (buf, m); }   // the engine takes the parameter at the next block
        check (before && ! s.stepMode(), juce::String ("the STEP label switches to SEMI (") + (s.stepMode() ? "step" : "semitones") + ")");
    }

    std::printf ("\n%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
