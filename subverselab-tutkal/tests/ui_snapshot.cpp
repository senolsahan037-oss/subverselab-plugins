/*  ui_snapshot <out dir>      Draws the real panel at 2x after real processing, no screen needed, and checks the panel and the shell:
    glue / la / pump (key) / clock / help / notice .png, then undo, type-in, saved size, old projects, dim controls. Exit code = failed checks.  */
#include <JuceHeader.h>
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "BinaryData.h"
#include <cstdio>

namespace
{
int bad = 0;
void check (bool ok, const juce::String& t) { std::printf ("[%s] %s\n", ok ? "PASS" : "FAIL", t.toRawUTF8()); if (! ok) ++bad; }

struct Head : juce::AudioPlayHead
{
    double bpm = 100.0, ppq = 0.0; bool playing = true;
    juce::Optional<PositionInfo> getPosition() const override { PositionInfo i; i.setBpm (bpm); i.setPpqPosition (ppq); i.setIsPlaying (playing); return i; }
};
using Settings = std::vector<std::pair<const char*, float>>;
void set (TutkalAudioProcessor& p, const char* id, float v) { auto* q = p.apvts.getParameter (id); q->setValueNotifyingHost (q->convertTo0to1 (v)); }
float get (TutkalAudioProcessor& p, const char* id) { return p.apvts.getRawParameterValue (id)->load(); }
TutkalEditor& editorOf (std::unique_ptr<juce::AudioProcessorEditor>& e) { return *static_cast<TutkalEditor*> (e.get()); }

/** 100 bpm: kick, snare and hats, or a held chord. */
float beat (double t, bool kickOnly)
{
    const double q = t / 0.6, k = std::fmod (q, 1.0) * 0.6; const int n = (int) q;
    float x = (float) (0.8 * std::exp (-k * 11.0) * std::sin (juce::MathConstants<double>::twoPi * (48.0 * k + 2.2 * (1.0 - std::exp (-k * 45.0)))));
    if (kickOnly) return x;
    static juce::Random r (5); const float noise = r.nextFloat() * 2.0f - 1.0f; const double h = std::fmod (q, 0.5) * 0.6;
    if (n % 2 == 1) x = 0.3f * x + 0.62f * noise * (float) std::exp (-k * 18.0);
    return x + 0.09f * noise * (float) std::exp (-h * 60.0);
}
float chord (double t) { float x = 0; for (double f : { 110.0, 164.81, 220.0, 277.18 }) x += (float) (0.075 * std::sin (juce::MathConstants<double>::twoPi * f * t)); return x; }

void play (TutkalAudioProcessor& p, TutkalEditor* ed, bool drums, bool keyed, Head* head, double seconds)
{
    auto l = p.getBusesLayout(); l.inputBuses.set (1, keyed ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::disabled()); p.setBusesLayout (l);
    p.setRateAndBufferSizeDetails (48000.0, 480); p.prepareToPlay (48000.0, 480); p.setPlayHead (head);
    juce::MidiBuffer m; const int ch = juce::jmax (p.getTotalNumInputChannels(), p.getTotalNumOutputChannels());
    for (int b = 0; b < (int) (seconds * 100); ++b)
    {
        juce::AudioBuffer<float> a (ch, 480);
        if (head != nullptr) head->ppq = b * 0.01 * head->bpm / 60.0;
        for (int i = 0; i < 480; ++i)
        {
            const double t = b * 0.01 + i / 48000.0; const float x = drums ? beat (t, false) : chord (t), k = beat (t, true);
            for (int c = 0; c < ch; ++c) a.setSample (c, i, c < 2 ? x : k);
        }
        p.processBlock (a, m);
        if (ed != nullptr && b % 3 == 2) { ed->face().dialView().setSnapshotClock (b * 10.0); ed->tickForSnapshot(); }
    }
}
void save (TutkalEditor& ed, const juce::File& f)
{
    const auto im = ed.createComponentSnapshot (ed.getLocalBounds(), true, 2240.0f / (float) ed.getWidth());
    f.deleteFile(); juce::FileOutputStream s (f); check (s.openedOk() && juce::PNGImageFormat().writeImageToStream (im, s), "drew " + f.getFileName());
}
}

#include "demo.h"

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc > 3 && juce::String (argv[1]) == "--demo") return demo (argv[2], argv[3], argc > 4 ? juce::String (argv[4]).getDoubleValue() : 0.0);
    const juce::File dir (argc > 1 ? juce::String (argv[1]) : juce::File::getCurrentWorkingDirectory().getChildFile ("build/ui").getFullPathName());
    dir.createDirectory();
    struct Shot { const char* name; bool drums, key, clock; Settings s; };
    const Shot shots[] { { "glue", true, false, false, { { "threshold", -20.0f }, { "autoGain", 1 } } },
                         { "la", false, false, false, { { "voicing", 1 }, { "peakReduction", 0.6f }, { "limit", 1 } } },
                         { "pump", false, true, false, { { "voicing", 2 }, { "threshold", -30.0f }, { "pumpNote", 2 } } },
                         { "clock", false, false, true, { { "voicing", 2 }, { "pumpClock", 1 }, { "pumpNote", 2 }, { "depth", 14.0f } } } };
    for (auto& s : shots)
    {
        TutkalAudioProcessor p; for (auto& [id, v] : s.s) set (p, id, v);
        std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor()); auto& ed = editorOf (e); Head h;
        play (p, &ed, s.drums, s.key, &h, 6.15);
        ed.face().settle(); ed.face().hover (ed.face().findKnob (s.drums ? "threshold" : "mix")); save (ed, dir.getChildFile (juce::String (s.name) + ".png"));
        std::printf ("       needle %.1f dB, petal %.1f dB\n", (double) ed.face().dialView().needleDb(), (double) ed.face().dialView().peakDb());
        check (ed.face().dialView().peakDb() > 2.0f, juce::String (s.name) + ": the dial moved");
        if (juce::String (s.name) == "glue")
        {
            ed.face().setHelp (true); save (ed, dir.getChildFile ("help.png")); ed.face().setHelp (false);
            auto& n = ed.face().noticeLine(); n.forceForSnapshot (svl::connect::Connect::Line::update, "1.2.0"); save (ed, dir.getChildFile ("notice.png"));
            bool clear = n.isVisible(); for (auto* c : ed.face().getChildren()) if (c != &n && c->isVisible() && c->getBounds().intersects (n.getBounds())) clear = false;
            check (clear, "the notice line covers no control"); n.forceForSnapshot (svl::connect::Connect::Line::none);
            juce::String why; check (svl::markLinkReachable (ed, "https://subverselab.com/plugins/tutkal/manual", why), "the icon opens the manual " + why);
        }
        ed.setSize (800, 314); for (int i = 0; i < 3; ++i) ed.tickForSnapshot(); check (! ed.face().schemeView().open(), juce::String (s.name) + ": the screen rests in a small window"); save (ed, dir.getChildFile (juce::String (s.name) + "_800.png")); ed.setSize (1280, 503);
        for (auto* c : ed.face().getChildren()) if (c->isVisible() && ! ed.face().getLocalBounds().contains (c->getBounds())) check (false, "outside the panel: " + c->getName());
    }
    {   // keys, switches, undo
        TutkalAudioProcessor p; std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor()); auto& ed = editorOf (e); auto& f = ed.face();
        const auto z = juce::KeyPress ('z', juce::ModifierKeys::commandModifier, 0); const int s0 = p.undo.undoSteps();
        f.voicingKey (2).onClick(); check (juce::exactlyEqual (get (p, "voicing"), 2.0f) && p.undo.undoSteps() == s0 + 1, "PUMP key: one undo step");
        check (ed.keyPressed (z) && juce::exactlyEqual (get (p, "voicing"), 0.0f), "Cmd+Z: back to GLUE"); ed.tickForSnapshot();
        const char* ids[3][4] { { "autoRelease", "autoGain", "ext", "in" }, { "limit", "autoGain", "ext", "in" }, { "pumpClock", "autoGain", "ext", "in" } };
        bool all = true;
        for (int v = 0; v < 3; ++v) { f.voicingKey (v).onClick(); ed.tickForSnapshot(); for (int i = 0; i < 4; ++i) { const float was = get (p, ids[v][i]); f.switchAt (i).onClick(); all &= ! juce::exactlyEqual (was, get (p, ids[v][i])); f.switchAt (i).onClick(); all &= juce::exactlyEqual (was, get (p, ids[v][i])); } }
        check (all, "every switch turns its own parameter on and off in all three voicings");
        f.voicingKey (0).onClick(); set (p, "autoRelease", 1); ed.tickForSnapshot(); check (! f.findKnob ("release")->isEnabled(), "AUTO RELEASE on: RELEASE stands dim"); set (p, "autoRelease", 0); ed.tickForSnapshot(); check (f.findKnob ("release")->isEnabled(), "AUTO RELEASE off: RELEASE works");
        f.voicingKey (1).onClick(); ed.tickForSnapshot(); check (! f.findKnob ("ratio")->isEnabled() && f.findKnob ("peakReduction")->isEnabled(), "LA: RATIO dim, REDUCTION works");
        // type-in
        f.voicingKey (0).onClick(); ed.tickForSnapshot(); auto* b = f.findBox ("threshold"); const int s1 = p.undo.undoSteps();
        check (b->commitText ("-22 dB") && std::abs (get (p, "threshold") + 22.0f) < 1e-3f && p.undo.undoSteps() == s1 + 1, "type -22 dB: exact, one undo step");
        check (! b->commitText ("banana") && ! b->commitText ("12 apples") && ! b->commitText ("") && std::abs (get (p, "threshold") + 22.0f) < 1e-3f, "text it cannot read changes nothing");
        check (b->commitText ("-99") && std::abs (get (p, "threshold") + 40.0f) < 1e-3f, "type -99: stops at -40");
        f.findKnob ("threshold")->resetToDefault(); check (std::abs (get (p, "threshold") + 18.0f) < 1e-3f, "back to the default, -18 dB");
    }
    {   // state: size, engine, an old project
        TutkalAudioProcessor p; { std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor()); check (e->getWidth() == 1280 && e->getHeight() == 503, "opens at " + e->getLocalBounds().toString()); e->setSize (1000, 393); }
        juce::MemoryBlock m; p.getStateInformation (m); TutkalAudioProcessor q; q.setStateInformation (m.getData(), (int) m.getSize());
        std::unique_ptr<juce::AudioProcessorEditor> e (q.createEditor()); check (e->getWidth() == 1000 && q.secondEngine(), "size and new engine come back with the project");
        auto xml = juce::AudioProcessor::getXmlFromBinary (m.getData(), (int) m.getSize()); xml->removeAttribute ("engine");
        for (const char* id : { "autoGain", "pumpClock" }) if (auto* c = xml->getChildByAttribute ("id", id)) xml->removeChildElement (c, true);
        juce::MemoryBlock old; juce::AudioProcessor::copyXmlToBinary (*xml, old); TutkalAudioProcessor o; set (o, "autoGain", 1); o.setStateInformation (old.getData(), (int) old.getSize());
        check (! o.secondEngine() && get (o, "autoGain") < 0.5f, "a 1.0.3 project: the old engine, AUTO GAIN off");
        juce::MemoryBlock again; o.getStateInformation (again); TutkalAudioProcessor r; r.setStateInformation (again.getData(), (int) again.getSize()); check (! r.secondEngine(), "... and still the old engine after it is saved again");
    }
    {   // the screen: whatever moves is drawn, then it goes back to rest; a click opens the whole circuit
        TutkalAudioProcessor p; std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor()); auto& ed = editorOf (e); auto& f = ed.face(); auto& s = f.schemeView(); using S = Scheme;
        auto run = [&] (int n) { for (int i = 0; i < n; ++i) ed.tickForSnapshot(); }; run (3); check (! s.open(), "the screen is at rest when the window opens");
        struct Row { int voicing; const char* id; float v; int cell; };
        const Row rows[] { { 0, "threshold", -25, S::cCurve }, { 0, "ratio", 8, S::cCurve }, { 0, "scHpf", 90, S::cLowCut }, { 0, "attack", 2, S::cAttack }, { 0, "autoRelease", 0, S::cRelease }, { 0, "release", 700, S::cRelease }, { 0, "drive", 40, S::cDrive },
            { 0, "makeup", 5, S::cMakeup }, { 0, "autoGain", 1, S::cMakeup }, { 0, "mix", 60, S::cMix }, { 0, "in", 0, S::cMix }, { 0, "ext", 1, S::cKey }, { 1, "peakReduction", 0.8f, S::cCurve }, { 1, "limit", 1, S::cCurve },
            { 2, "depth", 18, S::cAttack }, { 2, "pumpNote", 3, S::cRelease }, { 2, "pumpShape", 2, S::cRelease }, { 2, "pumpClock", 1, S::cKey } };
        bool all = true;
        for (auto& r : rows)
        {
            set (p, "voicing", (float) r.voicing); run (1); set (p, r.id, r.v); run (14); const bool shown = s.open() && s.focusId() == r.id && s.cell() == r.cell && s.eye().getDistanceFrom (S::at (r.cell)) < 25.0f;
            if (! shown) check (false, juce::String ("screen follows ") + r.id + ", shows " + s.focusId()); all &= shown;
        }
        check (all, "every knob and switch brings its own part of the circuit to the screen within half a second, even right after another one");
        run (80); check (! s.open(), "2.5 s after the last move the screen is at rest again"); set (p, "threshold", -9); run (3); check (! s.open(), "a value that does nothing in this voicing stays off the screen");
        {   // what it costs to draw while a knob turns
            f.voicingKey (0).onClick(); set (p, "autoRelease", 0); juce::Image im (juce::Image::ARGB, 2560, 1006, true); double part = 0, whole = 0;
            for (int pass = 0; pass < 2; ++pass)
            {
                f.showCircuit (pass == 1); const auto t0 = juce::Time::getMillisecondCounterHiRes();
                for (int i = 0; i < 30; ++i) { set (p, "release", 200.0f + 20.0f * (float) i); run (1); juce::Graphics g (im); g.addTransform (juce::AffineTransform::scale (2.0f)); g.reduceClipRegion (pass == 0 ? juce::Rectangle<int> (915, 37, 291, 81) : juce::Rectangle<int> (50, 16, 1180, 261)); ed.paintEntireComponent (g, false); }
                if (pass == 1) check (! f.dialView().isVisible(), "nothing is drawn under the open circuit");
                (pass == 0 ? part : whole) = (juce::Time::getMillisecondCounterHiRes() - t0) / 30.0;
            }
            f.showCircuit (false); std::printf ("drawing while RELEASE turns: screen %.1f ms, whole circuit %.1f ms a frame\n", part, whole); check (part < 16.0 && whole < 33.0, "the drawing keeps up with 30 frames a second");
        }
        f.screenKey().onClick(); check (f.circuitOpen(), "a click on the screen opens the circuit"); check (ed.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)) && ! f.circuitOpen(), "Escape closes it");
        // A small window writes only names and values, larger; the full size keeps the small words of the drawings.
        play (p, &ed, true, false, nullptr, 2.0); f.showCircuit (true); run (2);
        for (int w : { 1280, 800 }) { ed.setSize (w, juce::roundToInt ((float) w * 503.0f / 1280.0f)); run (2); save (ed, dir.getChildFile ("sema_" + juce::String (w) + ".png")); check (s.plain == (w < 1120), "window " + juce::String (w) + (w < 1120 ? ": names and values only" : ": every word")); }
        f.showCircuit (false); set (p, "attack", 9); run (3); save (ed, dir.getChildFile ("ekran_800.png")); check (s.plain, "the screen of a small window: no small words either");
        // The whole panel as a Retina screen shows it (2 pixels a point), smallest, opening and largest window.
        for (auto [w, px] : { std::pair<int, float> { 800, 2.0f }, { 1280, 2.0f }, { 2400, 2.0f } })
        {
            ed.setSize (w, juce::roundToInt ((float) w * 503.0f / 1280.0f)); check (ed.getWidth() == w, "the window takes " + juce::String (w) + " wide");
            f.hover (f.findKnob ("threshold")); run (3);
            const auto im = ed.createComponentSnapshot (ed.getLocalBounds(), true, px); auto out = dir.getChildFile ("boy_" + juce::String (w) + ".png");
            out.deleteFile(); juce::FileOutputStream st (out); check (st.openedOk() && juce::PNGImageFormat().writeImageToStream (im, st), "drew " + out.getFileName());
        }
        ed.setSize (1280, 503);
    }
    {   // CLOCK follows the song and rests when it stops
        TutkalAudioProcessor p; set (p, "voicing", 2); set (p, "pumpClock", 1); Head h; play (p, nullptr, false, false, &h, 0.05); const float on = p.getGainReductionDb();
        h.playing = false; play (p, nullptr, false, false, &h, 1.0); check (on > 5.0f && p.getGainReductionDb() < 0.01f, "CLOCK: ducks on the beat (" + juce::String (on, 1) + " dB), nothing while the song stands still");
    }
    std::printf ("%s\n", bad == 0 ? "ALL PASS" : (juce::String (bad) + " FAILED").toRawUTF8());
    return bad;
}
