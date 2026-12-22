/*  Draws the 2.0 panel into PNGs without a screen, after real programme has gone through the real processor, so the lamps, names and read-outs show what the engine measured.
        ui_snapshot [outdir [pictures|checks]]        (default docs/ui, both; the two parts can run side by side)     files v2_*.png (1x) and v2_*_2x.png; v2_size60 / 75 / 100 as the window draws them at that SIZE, plain and retina (_2x)
    It also checks what a picture cannot show: that the regions the 30 Hz timer repaints cover everything that changed (no cut or stale text in the live window), that no value or hint is wider
    than its place, and that a part repainted alone looks as it does in a full repaint.
    Exit code 0 only if the panel also said what the engine did. */
#include <JuceHeader.h>
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include <cmath>
#include <set>
#include <cstdio>
#include <functional>

namespace
{
using Audio = std::vector<std::vector<float>>;
int gFail = 0;
void check (bool ok, const juce::String& what) { std::printf ("[%s] %s\n", ok ? "PASS" : "FAIL", what.toRawUTF8()); if (! ok) ++gFail; }

void setParam (juce::AudioProcessorValueTreeState& s, const char* id, float v)
{
    auto* p = s.getParameter (id);
    p->setValueNotifyingHost (p->convertTo0to1 (v));
}

Audio vocal (double sr, double seconds)
{
    Audio a (2, std::vector<float> ((size_t) (seconds * sr), 0.0f));
    double t0 = 0.2; int note = 0;
    while (t0 < seconds - 0.4)
    {
        for (int w = 0; w < 3; ++w)
        {
            const double f0 = 220.0 * std::pow (2.0, (double) ((note++ * 5) % 12) / 12.0), len = 0.30;
            for (int i = 0; i < (int) (len * sr); ++i)
            {
                const int k = (int) (t0 * sr) + i; if (k >= (int) a[0].size()) break;
                const double t = (double) i / sr, env = std::min (1.0, t / 0.02) * std::min (1.0, (len - t) / 0.04);
                double v = 0.0; for (int h = 1; h <= 4; ++h) v += std::sin (2.0 * M_PI * f0 * h * t) / h;
                a[0][(size_t) k] += (float) (0.06 * env * v); a[1][(size_t) k] += (float) (0.05 * env * v);
            }
            t0 += len + 0.05;
        }
        t0 += 1.3;
    }
    return a;
}

Audio plucks (double sr, double seconds, double rate)
{
    Audio a (2, std::vector<float> ((size_t) (seconds * sr), 0.0f));
    for (double t0 = 0.1; t0 < seconds - 0.2; t0 += 1.0 / rate)
        for (int i = 0; i < (int) (0.12 * sr); ++i)
        {
            const int k = (int) (t0 * sr) + i; if (k >= (int) a[0].size()) break;
            const double t = (double) i / sr, v = 0.2 * std::exp (-t * 30.0) * std::sin (2.0 * M_PI * 440.0 * t);
            a[0][(size_t) k] += (float) v; a[1][(size_t) k] += (float) (0.8 * v);
        }
    return a;
}

Audio tone (double sr, double seconds, double amp)
{
    Audio a (2, std::vector<float> ((size_t) (seconds * sr), 0.0f));
    for (size_t i = 0; i < a[0].size(); ++i) a[0][i] = a[1][i] = (float) (amp * std::sin (2.0 * M_PI * 220.0 * (double) i / sr));
    return a;
}

juce::MouseEvent mouseOn (juce::Component& c)
{
    const auto now = juce::Time::getCurrentTime(); const auto pos = c.getLocalBounds().getCentre().toFloat();
    return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), pos, juce::ModifierKeys::leftButtonModifier, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, pos, now, 1, false);
}

/** Notes every region the editor asks to have repainted, as a window would. */
struct Dirty : juce::CachedComponentImage
{
    explicit Dirty (juce::RectangleList<int>& r, juce::Rectangle<int> a) : list (r), all (a) {}
    void paint (juce::Graphics&) override {}
    bool invalidateAll() override { list.add (all); return false; }
    bool invalidate (const juce::Rectangle<int>& r) override { list.add (r.getIntersection (all)); return false; }
    void releaseResources() override {}
    juce::RectangleList<int>& list; const juce::Rectangle<int> all;
};

int channelDistance (juce::Colour a, juce::Colour b) { return juce::jmax (std::abs ((int) a.getRed() - (int) b.getRed()), std::abs ((int) a.getGreen() - (int) b.getGreen()), std::abs ((int) a.getBlue() - (int) b.getBlue())); }

/** Where two pictures of the same size differ by more than `tol` of 255, in the coordinates of the picture. */
juce::Rectangle<int> changed (const juce::Image& a, const juce::Image& b, int tol, int* worst = nullptr)
{
    const juce::Image::BitmapData da (a, juce::Image::BitmapData::readOnly), db (b, juce::Image::BitmapData::readOnly);
    int x0 = a.getWidth(), y0 = a.getHeight(), x1 = -1, y1 = -1, w = 0;
    for (int y = 0; y < a.getHeight(); ++y)
        for (int x = 0; x < a.getWidth(); ++x)
            if (const int d = channelDistance (da.getPixelColour (x, y), db.getPixelColour (x, y)); d > 0)
            {
                w = juce::jmax (w, d);
                if (d > tol) { x0 = juce::jmin (x0, x); x1 = juce::jmax (x1, x); y0 = juce::jmin (y0, y); y1 = juce::jmax (y1, y); }
            }
    if (worst != nullptr) *worst = w;
    return x1 < 0 ? juce::Rectangle<int>() : juce::Rectangle<int>::leftTopRightBottom (x0, y0, x1 + 1, y1 + 1);
}

// the programme goes through the real processor in 512-sample blocks; the editor's tick runs every 1600 samples. `watch` sees every block.
struct Seen { bool duck = false, thr = false, guard = false; float deepestDuck = 0.0f, maxIn = 0.0f; std::set<int> notes; };
Seen play (SedaAudioProcessor& proc, SedaEditor& ed, const Audio& in)
{
    Seen seen;
    const int n = (int) in[0].size();
    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;
    int sinceTick = 0;
    for (int pos = 0; pos < n; pos += 512)
    {
        const int len = juce::jmin (512, n - pos);
        buf.setSize (2, len, false, false, true);
        for (int c = 0; c < 2; ++c) std::copy (in[(size_t) c].begin() + pos, in[(size_t) c].begin() + pos + len, buf.getWritePointer (c));
        proc.processBlock (buf, midi);
        const auto r = proc.getReadouts();
        seen.duck = seen.duck || r.duckDb < -3.0f; seen.thr = seen.thr || r.throwOn; seen.guard = seen.guard || r.guardOn;
        seen.deepestDuck = std::min (seen.deepestDuck, r.duckDb); seen.notes.insert (r.chosenNote);
        sinceTick += len;
        if (sinceTick >= 1600) { ed.tickForSnapshot(); sinceTick = 0; for (float v : ed.shown().lamps) seen.maxIn = std::max (seen.maxIn, v); }
    }
    ed.tickForSnapshot();
    return seen;
}

bool save (SedaEditor& ed, const juce::File& dir, const juce::String& name, std::vector<std::pair<const char*, float>> pictures = { { "", 1.0f }, { "_2x", 2.0f } })
{
    bool ok = true;
    for (auto& [suffix, scale] : pictures)
    {
        const auto file = dir.getChildFile (name + suffix + ".png");
        file.deleteFile();
        juce::FileOutputStream stream (file);
        const auto image = ed.createComponentSnapshot (ed.getLocalBounds(), true, scale);
        ok = ok && stream.openedOk() && juce::PNGImageFormat().writeImageToStream (image, stream);
        std::printf ("  %s  %dx%d\n", file.getFullPathName().toRawUTF8(), image.getWidth(), image.getHeight());
    }
    return ok;
}

// play until the duck is deeper than `dbLimit` at the end of a block (the picture then shows the duck moving), at most to the end of `in`
bool playUntilDuck (SedaAudioProcessor& proc, SedaEditor& ed, const Audio& in, float dbLimit, int startBlock)
{
    const int n = (int) in[0].size();
    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;
    int sinceTick = 0, block = 0;
    for (int pos = 0; pos < n; pos += 512, ++block)
    {
        const int len = juce::jmin (512, n - pos);
        buf.setSize (2, len, false, false, true);
        for (int c = 0; c < 2; ++c) std::copy (in[(size_t) c].begin() + pos, in[(size_t) c].begin() + pos + len, buf.getWritePointer (c));
        proc.processBlock (buf, midi);
        sinceTick += len;
        if (sinceTick >= 1600) { ed.tickForSnapshot(); sinceTick = 0; }
        if (block >= startBlock && proc.getReadouts().duckDb < dbLimit) { ed.tickForSnapshot(); return true; }
    }
    return false;
}
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init; std::setvbuf (stdout, nullptr, _IOLBF, 0);
    const juce::String part = argc > 2 ? argv[2] : ""; const bool pictures = part != "checks", checks = part != "pictures";
    const auto cwd = juce::File::getCurrentWorkingDirectory();
    const juce::File out = argc > 1 ? juce::File (argv[1]) : cwd.getChildFile ("docs/ui");
    out.createDirectory();
    const double sr = 48000.0;
    bool good = true;
    struct Head : juce::AudioPlayHead { double bpm = 120.0; juce::Optional<PositionInfo> getPosition() const override { PositionInfo i; i.setBpm (bpm); i.setIsPlaying (true); return i; } } head;

    auto rig = [&] (const char* name, std::vector<std::pair<const char*, float>> st, const Audio& in, std::function<void (SedaAudioProcessor&, SedaEditor&, const Seen&)> then, float duckTo = 0.0f)
    {
        SedaAudioProcessor proc; proc.setRateAndBufferSizeDetails (sr, 512); proc.prepareToPlay (sr, 512); proc.setPlayHead (&head);
        for (auto& p : st) setParam (proc.apvts, p.first, p.second);
        SedaEditor ed (proc); ed.setBufferedToImage (false);
        Seen seen; if (duckTo < 0.0f) { check (playUntilDuck (proc, ed, in, duckTo, 150), juce::String (name) + ": found a moment with the duck in"); seen.deepestDuck = proc.getReadouts().duckDb; } else seen = play (proc, ed, in);
        then (proc, ed, seen);
        for (int i = 0; i < 20; ++i) ed.tickForSnapshot();
        good &= save (ed, out, juce::String ("v2_") + name);
    };
    if (pictures) {
    rig ("default", {}, vocal (sr, 4.2), [] (auto& p, auto& ed, const Seen& s)
    {
        check (! s.duck && ! s.thr && ed.shownDuckDb() == 0.0f && ! ed.throwLampLit(), "LISTEN off: no duck and no throw shown");
        check (s.maxIn > 0.3f, "the DELAY LINE lamps moved with the programme (brightest " + juce::String (s.maxIn, 2) + ")");
        ed.sw ("sync")->press(); const bool on = p.apvts.getRawParameterValue ("sync")->load() > 0.5f; ed.keyPressed (juce::KeyPress ('z', juce::ModifierKeys::commandModifier, 'z'));
        check (on && p.apvts.getRawParameterValue ("sync")->load() < 0.5f, "SYNC lever, then Cmd+Z: on and off again");
    });
    rig ("listen", { { "listen", 1 }, { "feedback", 60 }, { "sync", 1 }, { "note", 11 }, { "duck", 80 }, { "stereo", 2 }, { "source", 1 } }, vocal (sr, 8.0), [] (auto&, auto& ed, const Seen&)
    { check (ed.shown().listenLine.startsWith ("DUCK"), "the duck is written next to LISTEN: " + ed.shown().listenLine); ed.hoverForTest ("duck"); }, -4.0f);
    rig ("chorus", { { "mode", 1 }, { "depth", 60 }, { "rate", 1.2f }, { "age", 1 }, { "shape", 1 }, { "level", 8 }, { "time", 700 } }, tone (sr, 1.0, 0.2), [] (auto&, auto& ed, const Seen&) { check (ed.dimmed ("comp") && ed.dimmed ("sync"), "CHORUS: COMPANDER and SYNC are dimmed"); ed.hoverForTest ("sync"); });
    rig ("runaway", { { "level", 10 }, { "runaway", 100 }, { "chaos", 30 }, { "feedback", 80 }, { "mix", 60 }, { "time", 500 } }, vocal (sr, 6.0), [] (auto&, auto& ed, const Seen&) { check (ed.runawayLampLit(), "RUNAWAY past the edge: its name is red"); ed.hoverForTest ("runaway"); });
    rig ("circuit1", { { "circuit", 0 }, { "time", 375 } }, vocal (sr, 3.0), [] (auto&, auto& ed, const Seen&) { check (ed.dimmed ("level") && ed.dimmed ("mode"), "CIRCUIT 1.0: LEVEL and MODE are dimmed"); ed.hoverForTest ("circuit"); });
    rig ("help", {}, vocal (sr, 1.0), [] (auto&, auto& ed, const Seen&) { ed.footKey ("?")->press(); });
    rig ("knob_held", { { "time", 433 } }, vocal (sr, 1.0), [] (auto&, auto& ed, const Seen&) { ed.knob ("time")->onHold (true); ed.knob ("tone")->onHold (true); ed.hoverForTest ("time"); });
    // the settings of the approved picture (docs/v2_concept/layout.py) with short notes, so that the sounds on their way through the line are apart
    rig ("approved", { { "level", 5.5f }, { "mix", 45 }, { "feedback", 46 }, { "time", 375 }, { "depth", 30 }, { "comp", 80 }, { "wetHp", 5 }, { "note", 11 }, { "rate", 0.4f }, { "width", 10 },
                       { "duck", 60 }, { "throw", 6 }, { "source", 1 }, { "stereo", 1 }, { "listen", 1 } }, plucks (sr, 3.0, 9.5), [&] (auto&, auto& ed, const Seen&)
    {
        const auto& l = ed.shown().lamps; float hi = 0.0f, lo = 1.0f; int peaks = 0;
        for (size_t i = 0; i < l.size(); ++i) { hi = juce::jmax (hi, l[i]); lo = juce::jmin (lo, l[i]); if (i > 0 && i + 1 < l.size() && l[i] > l[i - 1] && l[i] >= l[i + 1]) ++peaks; }
        check (peaks >= 3 && hi - lo > 0.3f, "short notes are apart in the DELAY LINE: " + juce::String (peaks) + " lit places, brightest " + juce::String (hi, 2) + ", darkest " + juce::String (lo, 2));
        ed.hoverForTest ("time");
        for (int i = 0; i < 20; ++i) ed.tickForSnapshot();
        for (int size : { 60, 100, 75 }) { ed.setScalePercent (size); good &= save (ed, out, "v2_size" + juce::String (size), { { "", (float) size / 100.0f }, { "_2x", (float) size / 50.0f } }); }
    });
    rig ("vibrato", { { "mode", 2 }, { "depth", 45 }, { "rate", 5.5f }, { "time", 500 }, { "shape", 1 } }, tone (sr, 1.0, 0.35), [] (auto&, auto& ed, const Seen&) { check (ed.dimmed ("mix") && ed.dimmed ("comp"), "VIBRATO: MIX and COMPANDER are dimmed"); ed.hoverForTest ("mix"); });
    rig ("flange", { { "mode", 3 }, { "depth", 70 }, { "rate", 0.2f }, { "feedback", 75 }, { "age", 1 } }, tone (sr, 1.0, 0.35), [] (auto&, auto& ed, const Seen&) { check (! ed.dimmed ("mix") && ed.dimmed ("sync"), "FLANGE: MIX works, SYNC is dimmed"); ed.hoverForTest ("mode"); });
    rig ("overload", { { "level", 10 }, { "time", 375 } }, tone (sr, 1.0, 0.7), [] (auto&, auto& ed, const Seen&) { check (ed.shown().over > 0.99f, "LEVEL 10 with a loud tone: the OVERLOAD lamp is lit"); ed.hoverForTest ("level"); });
    rig ("sync_auto", { { "sync", 1 }, { "listen", 1 }, { "noteAuto", 1 }, { "stereo", 1 }, { "width", 20 } }, vocal (sr, 6.0), [] (auto&, auto& ed, const Seen&) { check (ed.timeWindowText().startsWith (ed.shownNoteText().toUpperCase()) && ! ed.dimmed ("note"), "SYNC and AUTO: the note in force is under the window: " + ed.timeWindowText()); ed.knob ("note")->onHold (true); ed.hoverForTest ("noteAuto"); });
    rig ("foot_pressed", {}, vocal (sr, 1.0), [] (auto&, auto& ed, const Seen&) { ed.sw ("listen")->mouseDown (mouseOn (*ed.sw ("listen"))); ed.hoverForTest ("listen"); });
    rig ("typing", {}, vocal (sr, 1.0), [] (auto&, auto& ed, const Seen&) { for (auto* c : ed.controls()) if (auto* v = dynamic_cast<sedaui::ValueBox*> (c)) if (v->paramId() == "time" || v->paramId() == "chaos") v->beginEdit(); });
    rig ("notice", {}, vocal (sr, 1.0), [] (auto&, auto& ed, const Seen&) { ed.noticeLine().forceForSnapshot (svl::connect::Connect::Line::update, "2.0.1"); ed.hoverForTest ("runaway"); });
    {   // just opened, nothing played: what the real window shows after a start without a sound device (tests/real_window.py compares the two)
        SedaAudioProcessor proc; SedaEditor ed (proc); for (int i = 0; i < 40; ++i) ed.tickForSnapshot();
        for (int size : { 60, 75, 100 }) { ed.setScalePercent (size); good &= save (ed, out, "v2_opened" + juce::String (size), { { "", (float) size / 100.0f } }); }
    }
    {   // a mono track
        SedaAudioProcessor proc; juce::AudioProcessor::BusesLayout l; l.inputBuses.add (juce::AudioChannelSet::mono()); l.outputBuses.add (juce::AudioChannelSet::mono());
        const bool set = proc.setBusesLayout (l); proc.setRateAndBufferSizeDetails (sr, 512); proc.prepareToPlay (sr, 512);
        SedaEditor ed (proc); ed.tickForSnapshot(); check (set && ed.monoBus() && ed.dimmed ("stereo"), "mono track: said on the panel, STEREO dimmed"); good &= save (ed, out, "v2_mono");
    }
    }
    if (checks) {
    {   // a lever must not change with a dimmed name drawn before it (its alpha once leaked into the lever: a double image)
        SedaAudioProcessor proc; SedaEditor ed (proc); ed.tickForSnapshot(); int worst = 0;
        const auto full = ed.createComponentSnapshot (ed.getLocalBounds(), true, 1.0f);
        for (auto& p : sedaui::layout::kParts)
        {
            const juce::String id (p.id); if (ed.sw (id) == nullptr) continue;
            const juce::Rectangle<int> r (p.x, p.y, p.w, p.h); const auto alone = ed.createComponentSnapshot (r, true, 1.0f);   // only this part is repainted
            for (int y = 0; y < p.h; ++y) for (int x = 0; x < p.w; ++x) worst = juce::jmax (worst, std::abs ((int) full.getPixelAt (p.x + x, p.y + y).getGreen() - (int) alone.getPixelAt (x, y).getGreen()));
        }
        check (worst <= 2, "levers, switches and selectors: full repaint = repaint of the part alone (largest difference " + juce::String (worst) + " of 255)");
    }
    {   // turning a knob changes nothing around it, in no size: its picture brings a strip of the plate along, and a number in that strip once showed twice (60 and 75 % on a 1x display)
        SedaAudioProcessor proc; SedaEditor ed (proc); juce::StringArray moved; juce::String each;
        auto look = [&] (float value, float k)
        {
            for (auto& n : sedaui::layout::kKnobs) proc.apvts.getParameter (n.id)->setValueNotifyingHost (value);
            for (int i = 0; i < 40; ++i) ed.tickForSnapshot();
            return ed.createComponentSnapshot (ed.getLocalBounds(), true, k);
        };
        for (float k : { 0.6f, 0.75f, 0.9f, 1.0f, 1.2f, 1.5f, 2.0f })
        {
            const auto a = look (0.0f, k), b = look (4.0f * 1.5f / 270.0f, k); int worst = 0, seen = 0; juce::String at;
            for (auto& n : sedaui::layout::kKnobs)
                for (auto& p : sedaui::layout::kParts)
                    if (juce::String (p.id) == n.id)
                        for (int y = juce::roundToInt ((float) p.y * k); y < juce::roundToInt ((float) (p.y + p.h) * k); ++y)
                            for (int x = juce::roundToInt ((float) p.x * k); x < juce::roundToInt ((float) (p.x + p.w) * k); ++x)
                                if (std::hypot (((float) x + 0.5f) / k - n.x, ((float) y + 0.5f) / k - n.y) > n.r + 5.0f)
                                { ++seen; if (const int d = channelDistance (a.getPixelAt (x, y), b.getPixelAt (x, y)); d > worst) { worst = d; at = n.id; } }
            each << " " << juce::String (k, 2) << ": " << worst << " (" << at << ")";
            if (worst > 24 || seen < 1000) moved.add (juce::String (k, 2));
        }
        check (moved.isEmpty(), "the print beside the knobs stays as it is while they turn; largest difference of 255 at each size:" + each);
    }
    {   // values and hints are never wider than their place
        SedaAudioProcessor proc; proc.setRateAndBufferSizeDetails (sr, 512); proc.prepareToPlay (sr, 512);
        SedaEditor ed (proc);
        auto look = [&] { for (int i = 0; i < 20; ++i) ed.tickForSnapshot(); return ed.createComponentSnapshot (ed.getLocalBounds(), true, 1.0f); };
        juce::StringArray wide; int values = 0, hints = 0; float roomLeft = 1000.0f;
        for (auto* c : ed.controls())
            if (auto* box = dynamic_cast<sedaui::ValueBox*> (c))
            {
                const auto id = box->paramId(); const auto place = ed.getLocalArea (box, box->getLocalBounds());
                if (id == "note") { setParam (proc.apvts, "sync", 1); setParam (proc.apvts, "listen", 1); setParam (proc.apvts, "noteAuto", 1); }
                for (float v : { 0.0f, 0.37f, 0.73f, 0.999f, 1.0f })
                {
                    proc.apvts.getParameter (id)->setValueNotifyingHost (v);
                    const auto rest = look(); ed.knob (id)->onHold (true); const auto held = look(); ed.knob (id)->onHold (false);
                    const auto r = changed (rest, held, 6); ++values;
                    roomLeft = juce::jmin (roomLeft, (float) juce::jmin (r.getX() - place.getX(), place.getRight() - r.getRight()));
                    if (r.isEmpty() || ! place.contains (r)) wide.add (id + " \"" + ed.knobLabelText (id) + "\" " + r.toString() + " in " + place.toString());
                }
            }
        check (wide.isEmpty(), "held knobs: " + juce::String (values) + " values inside the place of the name, the tightest with " + juce::String (roomLeft, 0) + " px to spare " + wide.joinIntoString ("; "));
        wide.clear(); int right = 0; juce::String longest;
        for (int state = 0; state < 4; ++state)
        {
            setParam (proc.apvts, "circuit", state & 1 ? 0.0f : 1.0f); setParam (proc.apvts, "listen", state & 2 ? 1.0f : 0.0f); setParam (proc.apvts, "sync", state & 2 ? 1.0f : 0.0f); setParam (proc.apvts, "mode", state == 2 ? 2.0f : 0.0f);
            ed.hoverForTest ({}); const auto none = look();
            for (auto& p : proc.getParameters())
            {
                const auto id = dynamic_cast<juce::AudioProcessorParameterWithID*> (p)->paramID; if (id == "voice") continue;
                ed.hoverForTest (id); const auto r = changed (none, look(), 6); ++hints;
                if (r.getRight() > right) { right = r.getRight(); longest = ed.hoverText (id); }
                if (r.isEmpty() || r.getX() < 56 || r.getRight() > 1100 || r.getY() < 790 || r.getBottom() > 822) wide.add (id + " " + r.toString());
            }
        }
        check (wide.isEmpty(), "hover lines: " + juce::String (hints) + " shown bottom left, clear of the CIRCUIT key at 1114; the longest ends at " + juce::String (right) + " (" + longest + ") " + wide.joinIntoString ("; "));
        // with the notice line up, the longest hint and the notice do not run into each other
        for (auto line : { svl::connect::Connect::Line::update, svl::connect::Connect::Line::crash })
        {
            setParam (proc.apvts, "circuit", 1.0f); setParam (proc.apvts, "runaway", 100.0f);
            ed.hoverForTest ({}); ed.noticeLine().forceForSnapshot (svl::connect::Connect::Line::none); const auto bare = look();
            ed.noticeLine().forceForSnapshot (line, "2.0.1"); const auto noticed = look(); const auto box = changed (bare, noticed, 6);
            ed.hoverForTest ("runaway"); const auto hint = changed (noticed, look(), 6);
            check (! box.isEmpty() && ! hint.isEmpty() && ! box.intersects (hint), juce::String (line == svl::connect::Connect::Line::update ? "update" : "crash") + " notice " + box.toString() + " and the longest hint " + hint.toString() + " are apart");
        }
    }
    {   // the live window: only the regions the editor asks to have repainted are redrawn, step by step, and the result must equal a full repaint: nothing cut, nothing stale, no double image
        SedaAudioProcessor proc; proc.setRateAndBufferSizeDetails (sr, 512); proc.prepareToPlay (sr, 512); proc.setPlayHead (&head);
        juce::RectangleList<int> dirty;   // before the editor: closing it asks for repaints as well
        SedaEditor ed (proc); ed.setVisible (true);
        const auto all = ed.getLocalBounds(); ed.setCachedComponentImage (new Dirty (dirty, all));
        auto window = ed.createComponentSnapshot (all, true, 1.0f);
        const auto in = plucks (sr, 12.0, 5.0); int pos = 0, stale = 0, worst = 0, steps = 0; double area = 0.0; juce::StringArray where;
        juce::Random rnd (20261222); juce::Array<juce::AudioProcessorParameterWithID*> ps; for (auto* p : proc.getParameters()) ps.add (dynamic_cast<juce::AudioProcessorParameterWithID*> (p));
        juce::AudioBuffer<float> buf (2, 533); juce::MidiBuffer midi; juce::String heldId; bool pressed = false;
        for (; steps < 260; ++steps)
        {
            juce::String what;
            switch (rnd.nextInt (8))
            {
                case 0: case 1: case 2: { auto* p = ps[rnd.nextInt (ps.size())]; const float v = rnd.nextInt (4) == 0 ? (float) rnd.nextInt (2) : rnd.nextFloat(); p->setValueNotifyingHost (v); what = p->paramID + " " + juce::String (v, 2); break; }
                case 3: { const auto id = rnd.nextInt (4) == 0 ? juce::String() : ps[rnd.nextInt (ps.size())]->paramID; ed.hoverForTest (id); what = "hover " + id; break; }
                case 4: { if (heldId.isNotEmpty()) { ed.knob (heldId)->onHold (false); what = "release " + heldId; heldId = {}; } else { heldId = sedaui::layout::kKnobs[rnd.nextInt ((int) std::size (sedaui::layout::kKnobs))].id; ed.knob (heldId)->onHold (true); what = "hold " + heldId; } break; }
                case 5: { auto* f = ed.sw (rnd.nextBool() ? "listen" : "bypass"); if (pressed) for (auto* id : { "listen", "bypass" }) { if (ed.sw (id)->isDown()) ed.sw (id)->mouseUp (mouseOn (*ed.sw (id))); } else f->mouseDown (mouseOn (*f)); pressed = ! pressed; what = "footswitch"; break; }
                case 6: { const int k = rnd.nextInt (3); ed.noticeLine().forceForSnapshot (k == 0 ? svl::connect::Connect::Line::none : k == 1 ? svl::connect::Connect::Line::update : svl::connect::Connect::Line::crash, "2.0.1"); what = "notice " + juce::String (k); break; }
                default: if (rnd.nextInt (4) == 0) { if (ed.helpOpen()) ed.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)); else ed.footKey ("?")->press(); what = "help"; } break;
            }
            for (int b = 0; b < 3; ++b) { for (int c = 0; c < 2; ++c) for (int i = 0; i < 533; ++i) buf.setSample (c, i, in[(size_t) c][(size_t) ((pos + i) % (int) in[0].size())]); pos += 533; proc.processBlock (buf, midi); }
            ed.tickForSnapshot();
            for (auto& r : dirty)
            {
                const auto piece = ed.createComponentSnapshot (r, true, 1.0f); area += (double) r.getWidth() * r.getHeight();
                const juce::Image::BitmapData from (piece, juce::Image::BitmapData::readOnly); juce::Image::BitmapData to (window, juce::Image::BitmapData::readWrite);
                for (int y = 0; y < r.getHeight(); ++y) for (int x = 0; x < r.getWidth(); ++x) to.setPixelColour (r.getX() + x, r.getY() + y, from.getPixelColour (x, y));
            }
            dirty.clear(); int w = 0;
            const auto full = ed.createComponentSnapshot (all, true, 1.0f); const auto r = changed (window, full, 2, &w); worst = juce::jmax (worst, w);
            if (! r.isEmpty()) { ++stale; if (where.size() < 8) where.add ("step " + juce::String (steps) + " (" + what + ") " + r.toString()); window = full.createCopy(); }
        }
        check (stale == 0, "live window: " + juce::String (steps) + " steps repainted by region equal the full repaint (largest difference " + juce::String (worst) + " of 255, " + juce::String (100.0 * area / steps / (all.getWidth() * all.getHeight()), 1) + " % of the panel per step) " + where.joinIntoString ("; "));
        if (ed.helpOpen()) ed.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
        for (int i = 0; i < 40; ++i) ed.tickForSnapshot();
        dirty.clear(); for (int i = 0; i < 30; ++i) ed.tickForSnapshot();
        check (dirty.isEmpty(), "a panel at rest asks for no repaint (30 ticks)");
    }
    }
    if (pictures) check (good, "all pictures written");
    std::printf ("ui_snapshot: %d failed\n", gFail);
    return gFail == 0 ? 0 : 1;
}
