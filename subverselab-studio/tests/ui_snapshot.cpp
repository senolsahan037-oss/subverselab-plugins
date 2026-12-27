/*  ui_snapshot: draws the JING FANG panel to PNGs without a screen and runs the panel checks.

        ui_snapshot [outdir]          (default: out/ui under the current folder)

    Pictures: front_init.png (Init, 100 %), front_pad.png (a preset with notes held), front_micro.png (micro mode, rows moved,
    keyswitch on, notes held), front_200.png (200 %), help_tuning.png / help_keys.png (help open on a popover).
    Checks: 1 glide (a preset load glides; one tick lands between start and target; settles), 2 double-click (the loaded preset's
    value, not the factory default), 3 help never resizes and every popover is inside the panel, 4 lockup link, 5 layout (every
    control inside its section, none overlapping), 6 every engine parameter has a control, 7 micro click plays, right-click / the strip cycles the pitch class
    low / mid / high, 8 normal click plays the MIDI note and lights the key, 9 computer keys (normal: Live layout; micro: rows).
    2.0 (22 Dec 2026): the distances on the front (every ring, label, title, screen and key), the texts of every page as they are drawn (none
    touches another, none is cut, no number with long decimals), the hover line on every control (hover_lines.txt), what every parameter
    prints (values.txt), the SCORE door and REC's red key.
*/
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "MidiClip.h"
#include "GenPanel.h"
#include "Analog.h"
#include "text_watch.h"
#include <cstdio>
#include <set>
#include <typeinfo>

namespace
{
int gPass = 0, gFail = 0;
juce::File gOut;
void check (bool ok, const juce::String& what)
{
    std::printf ("[%s] %s\n", ok ? "PASS" : "FAIL", what.toRawUTF8());
    std::fflush (stdout);
    ok ? ++gPass : ++gFail;
}

void snap (juce::Component& c, const juce::String& name, float scale = 1.0f)
{
    const auto img = c.createComponentSnapshot (c.getLocalBounds(), true, scale);
    const auto f = gOut.getChildFile (name);
    f.deleteFile();
    juce::FileOutputStream os (f);
    juce::PNGImageFormat png;
    png.writeImageToStream (img, os);
    std::printf ("  wrote %s (%d x %d)\n", f.getFullPathName().toRawUTF8(), img.getWidth(), img.getHeight());
}

void snapToFile (const juce::Image& img, const juce::String& name)
{
    const auto f = gOut.getChildFile (name); f.deleteFile();
    juce::FileOutputStream os (f); juce::PNGImageFormat().writeImageToStream (img, os);
}

int presetIndex (JingFangProcessor& p, const juce::String& family, const juce::String& name)
{
    for (size_t i = 0; i < p.presets().size(); ++i)
        if (p.presets()[i].family == family && p.presets()[i].name == name) return (int) i;
    return -1;
}

void play (JingFangProcessor& p, std::initializer_list<int> keys, int blocks = 6)
{
    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer m;
    for (int k : keys) m.addEvent (juce::MidiMessage::noteOn (1, k, (juce::uint8) 100), 0);
    p.processBlock (buf, m);
    juce::MidiBuffer none;
    for (int b = 1; b < blocks; ++b) p.processBlock (buf, none);
}

// ---- the front's drawn things against each other, with the real font's widths: rings, labels, titles, screens, keys
struct Distances { int items = 0, bad = 0; juce::String nearest, edge; };
Distances frontDistances()
{
    const auto& L = jfui::panelLayout();
    auto rf = [] (const juce::var& a) { return juce::Rectangle<float> ((float) (double) a[0], (float) (double) a[1], (float) (double) a[2], (float) (double) a[3]); };
    struct It { juce::String n; juce::Rectangle<float> r; int kind; float rad; };   // kind 0 label, 1 ring, 2 screen / key
    std::vector<It> v; std::vector<std::pair<juce::String, juce::Rectangle<float>>> mods;
    for (auto& s : *L["sections"].getArray()) mods.push_back ({ s["title"].toString(), rf (s["rect"]) });
    for (auto& k : *L["knobs"].getArray())
    {
        const float px = (float) (double) k["px"], w = jfui::trackedWidth (k["label"].toString(), jfui::heros (px, true), 0.05f), h = px * 0.72f;
        const juce::Point<float> c ((float) (double) k["c"][0], (float) (double) k["c"][1]);
        v.push_back ({ k["id"].toString() + " label", juce::Rectangle<float> (w, h).withCentre ({ c.x, (float) (double) k["ly"] }), 0, 0 });
        const float rr = ((float) (double) k["d"] + 4.0f) * 0.5f; v.push_back ({ k["id"].toString() + " ring", juce::Rectangle<float> (rr * 2, rr * 2).withCentre (c), 1, rr });
    }
    for (auto* key : { "scopes", "segments", "steppers", "buttons" }) for (auto& x : *L[key].getArray()) v.push_back ({ x["id"].toString() + " " + key, rf (x["rect"]), 2, 0 });
    for (auto* key : { "tuning_lcd", "synth_lcd", "bpm_lcd" }) v.push_back ({ juce::String (key) + " screen", rf (L[key]), 2, 0 });
    for (auto& m : mods) { const float w = jfui::trackedWidth (m.first, jfui::heros (12.4f, true), 0.14f); v.push_back ({ m.first + " title", { m.second.getX() + 14.0f, m.second.getY() + 8.5f, w, 9.0f }, 0, 0 }); }
    auto gap = [] (const It& a, const It& b)
    {
        if (a.kind == 1 && b.kind == 1) return a.r.getCentre().getDistanceFrom (b.r.getCentre()) - a.rad - b.rad;
        const It& c = a.kind == 1 ? a : b; const It& r = a.kind == 1 ? b : a;
        const float dx = juce::jmax (a.r.getX() - b.r.getRight(), b.r.getX() - a.r.getRight()), dy = juce::jmax (a.r.getY() - b.r.getBottom(), b.r.getY() - a.r.getBottom());
        if (a.kind == 1 || b.kind == 1) return r.r.getConstrainedPoint (c.r.getCentre()).getDistanceFrom (c.r.getCentre()) - c.rad;
        return dx > 0 && dy > 0 ? std::hypot (dx, dy) : juce::jmax (dx, dy);
    };
    Distances d; d.items = (int) v.size();
    float nearest = 1e9f, edge = 1e9f;
    for (size_t i = 0; i < v.size(); ++i) for (size_t j = i + 1; j < v.size(); ++j)
    {
        if (v[i].n.upToLastOccurrenceOf (" ", false, false) == v[j].n.upToLastOccurrenceOf (" ", false, false)) continue;   // a knob and its own label
        const float x = gap (v[i], v[j]);
        if (x < 0.0f) { ++d.bad; std::printf ("  overlap %.1f  %s  /  %s\n", x, v[i].n.toRawUTF8(), v[j].n.toRawUTF8()); }
        if (x < nearest) { nearest = x; d.nearest = juce::String (x, 1) + " px (" + v[i].n + " / " + v[j].n + ")"; }
    }
    for (auto& it : v) for (auto& m : mods) if (m.second.contains (it.r.getCentre()))
    {
        const float e = juce::jmin (juce::jmin (it.r.getX() - m.second.getX(), m.second.getRight() - it.r.getRight()), juce::jmin (it.r.getY() - m.second.getY(), m.second.getBottom() - it.r.getBottom()));
        if (e < 3.0f) { ++d.bad; std::printf ("  edge %.1f  %s in %s\n", e, it.n.toRawUTF8(), m.first.toRawUTF8()); }
        if (e < edge) { edge = e; d.edge = juce::String (e, 1) + " px (" + it.n + ")"; }
    }
    return d;
}

/** the panel's one number that is meant to have three decimals: the size of one step of the tuning, "step 22.642 ct /53" (1200 / 53) */
bool isStepSize (const juce::String& s)
{
    const int edo = s.fromLastOccurrenceOf ("/", false, false).getIntValue();
    return edo > 0 && s == "step " + juce::String (1200.0 / edo, 3) + " ct /" + juce::String (edo);
}

// ---- the texts of a page as they are drawn (atLeast: fewer than that and the check has not seen the page)
void texts (juce::Component& c, const juce::String& page, int atLeast = 21)
{
    const auto ts = textwatch::textsOf (c);
    const auto pairs = textwatch::touching (ts);
    juce::StringArray cut, odd;
    int seen = 0;
    for (auto& t : ts)
    {
        bool any = false; for (auto& l : t.letters) any = any || ! l.covered;
        if (! any) continue;                                    // painted over: a door lies on it
        ++seen;
        if (t.cut) cut.add ("'" + t.words + "'");
        if (textwatch::tooLongNumber (t.words) && ! isStepSize (t.words)) odd.add ("'" + t.words + "'");
    }
    for (auto& x : pairs) std::printf ("  touching: %s\n", x.toRawUTF8());
    for (auto& x : cut) std::printf ("  cut: %s\n", x.toRawUTF8());
    for (auto& x : odd) std::printf ("  long number: %s\n", x.toRawUTF8());
    check (seen >= atLeast && pairs.isEmpty() && cut.isEmpty() && odd.isEmpty(), "texts on " + page + ": " + juce::String (seen) + " drawn, " + juce::String (pairs.size())
           + " touching, " + juce::String (cut.size()) + " cut, " + juce::String (odd.size()) + " numbers with long decimals");
}

// ---- the hover line: every part the pointer can rest on gives a line that fits its place
juce::StringArray gHoverLines;
void hoverLines (juce::Component& root, const juce::String& page, float room)
{
    int parts = 0; juce::StringArray silent, wide, seenHere, dull;
    std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
    {
        if (! c.isVisible() || c.getWidth() < 2 || c.getHeight() < 2) return;
        bool self = false, kids = false; c.getInterceptsMouseClicks (self, kids);
        const bool zones = dynamic_cast<jfui::HoverZones*> (&c) != nullptr;
        const bool control = zones || dynamic_cast<juce::TooltipClient*> (&c) != nullptr || dynamic_cast<jfui::Segments*> (&c) != nullptr;
        if (self && control)
        {
            ++parts;
            int found = 0;
            const int step = zones ? 6 : 100000;
            for (int y = zones ? 3 : c.getHeight() / 2; y < c.getHeight(); y += step)
                for (int x = zones ? 3 : c.getWidth() / 2; x < c.getWidth(); x += step)
                {
                    const auto t = jfui::HoverLine::of (c, { x, y });
                    if (t.empty()) continue;
                    ++found;
                    const float w = jfui::HoverLine::widthOf (t);
                    const auto line = page + " | " + (t.head.isEmpty() ? juce::String ("(no name)") : t.head) + " | " + t.text;
                    if (! gHoverLines.contains (line)) gHoverLines.add (line);
                    if (w > room && ! wide.contains (line)) { wide.add (line); std::printf ("  too wide (%.0f of %.0f): %s\n", w, room, line.toRawUTF8()); }
                    if (t.head.isEmpty() || t.text.isEmpty()) dull.addIfNotAlreadyThere (line);
                }
            if (found == 0) silent.add (juce::String (typeid (c).name()) + " " + c.getBounds().toString());
        }
        else if (self && c.getNumChildComponents() == 0 && c.isEnabled()) seenHere.addIfNotAlreadyThere (typeid (c).name());
        // a component that takes clicks itself always hands them to its children first; JUCE's "kids" flag only speaks for one that does not
        if (self || kids) for (auto* k : c.getChildren()) walk (*k);
    };
    walk (root);
    for (auto& s : silent) std::printf ("  no line: %s\n", s.toRawUTF8());
    for (auto& s : dull) std::printf ("  without a name or a text: %s\n", s.toRawUTF8());
    if (! seenHere.isEmpty()) std::printf ("  parts that take the mouse and have no line of their own: %s\n", seenHere.joinIntoString (", ").toRawUTF8());
    check (parts > 0 && silent.isEmpty() && wide.isEmpty() && dull.isEmpty(), "hover line, " + page + ": " + juce::String (parts) + " controls, " + juce::String (silent.size()) + " without a line, "
           + juce::String (wide.size()) + " too wide, " + juce::String (dull.size()) + " without a name or a meaning");
}
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    gOut = argc > 1 ? juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]) : juce::File::getCurrentWorkingDirectory().getChildFile ("out/ui");
    gOut.createDirectory();

    std::printf ("ui_snapshot: sizeof (JingFangProcessor) = %zu bytes (built on this stack below)\n", sizeof (JingFangProcessor)); std::fflush (stdout);
    JingFangProcessor proc;
    proc.setRateAndBufferSizeDetails (44100, 512);
    proc.prepareToPlay (44100, 512);
    std::unique_ptr<JingFangEditor> ed (static_cast<JingFangEditor*> (proc.createEditor()));
    ed->setSize (jfui::kW, jfui::kH);   // snapshots at the logical size, whatever screen this runs on (the fit is checked below)
    ed->setVisible (true);
    auto pump = [&] { proc.runMessageWorkForTest(); ed->tickForTest(); juce::MessageManager::getInstance()->runDispatchLoopUntil (5); };
    pump();

    // Site pictures only (7 Dec 2026, JING FANG listening room): JF_LISTEN_SNAP="key|Family|Preset|n1,n2,..;..." loads each preset,
    // holds the given MIDI keys, writes listen_<key>.png at 200 % (the size of marketing/site/cut_mask.png) and exits (no checks run).
    if (const char* ls = std::getenv ("JF_LISTEN_SNAP"))
    {
        for (auto item : juce::StringArray::fromTokens (ls, ";", ""))
        {
            auto f = juce::StringArray::fromTokens (item, "|", "");
            if (f.size() < 4) continue;
            const int idx = presetIndex (proc, f[1], f[2]);
            if (idx < 0) { std::printf ("preset %s / %s not found\n", f[1].toRawUTF8(), f[2].toRawUTF8()); return 1; }
            proc.loadPresetIndex (idx);
            for (int i = 0; i < 40; ++i) ed->tickForTest();
            juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer m;
            for (auto k : juce::StringArray::fromTokens (f[3], ",", "")) m.addEvent (juce::MidiMessage::noteOn (1, k.getIntValue(), (juce::uint8) 100), 0);
            proc.processBlock (buf, m);
            juce::MidiBuffer none; for (int b = 1; b < 6; ++b) proc.processBlock (buf, none);
            pump();
            snap (*ed, "listen_" + f[0] + ".png", 2.0f);
            juce::MidiBuffer off; off.addEvent (juce::MidiMessage::allNotesOff (1), 0);
            for (int b = 0; b < 400; ++b) proc.processBlock (buf, b == 0 ? off : none);
            pump();
        }
        return 0;
    }
    std::printf ("panel %d x %d (logical size; the fit on the owner's screen is checked next)\n", ed->getWidth(), ed->getHeight());
    {   // the owner's screen, measured 18 Oct: 1920 x 1080, menu bar 30 px, dock at the left (about 64 px)
        const float f = jfui::fitScale (1920 - 64, 1080 - 30);
        const int h = juce::roundToInt (jfui::kH * f), w = juce::roundToInt (jfui::kW * f);
        check (30 + 28 + h <= 1080 && 64 + w <= 1920 && f >= 0.95f,
               "on 1920 x 1080 (menu 30, dock 64) the window opens at " + juce::String (w) + " x " + juce::String (h) + " (scale " + juce::String (f, 3)
               + "), its bottom at " + juce::String (30 + 28 + h) + " <= 1080");
    }
    snap (*ed, "front_init.png");

    // ---- 1. glide on a preset load
    {
        const int idx = presetIndex (proc, "Pad", "Warm Pad");
        check (idx >= 0, "preset Pad / Warm Pad found");
        auto* k = ed->knob ("filter.cutoff");
        const float start = k->drawn();
        proc.loadPresetIndex (idx);
        const float target = k->parameter()->getValue();
        check (k->gliding() && std::abs (k->drawn() - start) < 1.0e-6f, "preset load: the cutoff knob starts gliding (drawn " + juce::String (start, 4) + ", target " + juce::String (target, 4) + ")");
        ed->tickForTest();
        const float one = k->drawn();
        check ((one - start) * (target - one) > 0.0f, "after one 30 Hz tick the drawing is between start and target (" + juce::String (one, 4) + ")");
        int ticks = 1;
        while (k->gliding() && ticks < 100) { ed->tickForTest(); ++ticks; }
        check (! k->gliding() && std::abs (k->drawn() - target) < 1.0e-6f, "settles on the target after " + juce::String (ticks) + " ticks (" + juce::String (ticks * 1000 / 30) + " ms)");
        check (ticks >= 6 && ticks <= 20, "glide time inside 0.2 .. 0.67 s");
        // a move by hand never glides
        auto* reso = ed->knob ("filter.reso");
        reso->parameter()->setValueNotifyingHost (0.9f);
        check (! reso->gliding() && std::abs (reso->drawn() - 0.9f) < 1.0e-5f, "a value set by hand / host does not glide");
    }
    // ---- 2. double-click = the loaded preset's value
    {
        auto* k = ed->knob ("filter.cutoff");
        const float loaded = proc.loadedValue ("filter.cutoff");
        const float factory = svl::paramDefs()[svl::FLT_CUTOFF].def;
        k->parameter()->setValueNotifyingHost (0.95f);
        k->resetToLoaded();   // what mouseDoubleClick calls
        pump();
        juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer m; proc.processBlock (buf, m);
        const float now = k->parameter()->convertFrom0to1 (k->parameter()->getValue());
        check (std::abs (now - loaded) < 0.5f && std::abs (loaded - factory) > 1.0f,
               "double-click: cutoff back to the loaded preset's " + juce::String (loaded) + " Hz (factory default " + juce::String (factory) + ", now " + juce::String (now, 1) + ")");
        check (k->gliding(), "double-click glides");
        for (int i = 0; i < 40; ++i) ed->tickForTest();
    }
    proc.loadPresetIndex (presetIndex (proc, "Pad", "Warm Pad"));
    for (int i = 0; i < 40; ++i) ed->tickForTest();
    play (proc, { 48, 55, 60, 64 });
    pump();
    snap (*ed, "front_pad.png");

    // ---- 3. help
    {
        auto& h = ed->helpOverlay();
        const auto before = ed->getBounds();
        ed->helpKey().onClick();
        check (h.isOpen(), "the ? key opens help");
        bool inside = true, same = true; int hidden = 0;
        for (int i = 0; i < h.count(); ++i)
        {
            h.openTip (i);
            if (h.tipBounds().intersects (h.markerBounds (i))) { ++hidden; std::printf ("  the tip of %s lies on its own number\n", h.entry (i).title.toRawUTF8()); }
            inside = inside && juce::Rectangle<int> (0, 0, jfui::kW, jfui::kH).contains (h.tipBounds()) && ! h.tipBounds().isEmpty();
            same = same && ed->getBounds() == before;
        }
        int covered = 0;
        for (int i = 0; i < h.count(); ++i)
            for (auto* c : ed->panelView().getChildren())
                if (c != &h && c->getComponentID() != "dragon" && c->isVisible() && c->getBounds().intersects (h.markerBounds (i)))
                {
                    if (c == &ed->keyboardView())
                    {   // the keyboard's top-left corner is empty: its strip starts after the label column, its keys under the strip
                        const auto m = h.markerBounds (i) - c->getPosition();
                        const juce::Rectangle<float> strip (jfui::Keyboard3::kLabelW, 0.0f, (float) c->getWidth(), jfui::Keyboard3::kStripH),
                            keys (0.0f, jfui::Keyboard3::kStripH, (float) c->getWidth(), (float) c->getHeight());
                        if (! strip.intersects (m.toFloat()) && ! keys.intersects (m.toFloat())) continue;
                    }
                    ++covered; std::printf ("  marker %d covers %s\n", i + 1, c->getBounds().toString().toRawUTF8());
                }
        check (covered == 0, "no help marker lies on a control (" + juce::String (h.count()) + " markers)");
        check (inside && hidden == 0, "every popover (" + juce::String (h.count()) + ") lies inside the panel, " + juce::String (hidden) + " on its own number");
        {   // the texts name the controls as they are printed today, and SCORE is there
            juce::String all; int score = -1;
            for (int i = 0; i < h.count(); ++i) { all << h.entry (i).text << "\n"; if (h.entry (i).title == "Score") score = i; }
            juce::StringArray old;
            for (auto* w : { "P DEC", "C TONE", "D KEY", "THRESH,", "THRESH)", "FDBK" }) if (all.contains (w)) old.add (w);
            check (old.isEmpty() && score >= 0 && h.entry (score).text.contains ("REC") && h.entry (score).text.contains ("OVERDUB") && h.entry (score).text.contains ("is not saved with your project"),
                   "help: no old control name (" + (old.isEmpty() ? juce::String ("none") : old.joinIntoString (", ")) + "), SCORE is explained with REC and OVERDUB");
            h.openTip (score);
            snap (*ed, "help_score.png");
            texts (*ed, "the front with the help on SCORE");
        }
        {   // the lever has a number of its own; its text has everything the lever does and the word printed under it (SEMI / STEP)
            int lever = -1, rows = -1;
            for (int i = 0; i < h.count(); ++i) { if (h.entry (i).title == "Bender") lever = i; if (h.entry (i).title == "The three rows") rows = i; }
            juce::StringArray missing;
            for (auto* w : { "up", "down", "vibrato", "STEP", "SEMI", "BEND knob", "pitch wheel", "Shift", "Ctrl", "Alt" }) if (lever < 0 || ! h.entry (lever).text.contains (w)) missing.add (w);
            const auto at = ed->bendStripView().getBounds() + ed->keyboardView().getPosition();
            check (lever >= 0 && rows == lever + 1 && missing.isEmpty() && h.entry (lever).target == at && ! h.markerBounds (lever).expanded (2).intersects (h.markerBounds (rows)),
                   "help: the lever has its own number beside the rows' (" + juce::String (lever + 1) + " and " + juce::String (rows + 1) + "), missing in its text: " + (missing.isEmpty() ? juce::String ("nothing") : missing.joinIntoString (", ")));
            if (lever >= 0) { h.openTip (lever); snap (*ed, "help_lever.png"); texts (*ed, "the front with the help on the lever"); }
            h.openTip (rows); snap (*ed, "help_rows.png");
        }
        check (same && ed->getBounds() == before, "help never changes the window size");
        h.openTip (7);
        snap (*ed, "help_tuning.png");
        h.openTip (9);
        snap (*ed, "help_keys.png");
        ed->keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
        check (! h.isOpen(), "Escape closes help");
        // a door open: the modules under it have no numbers (owner 19 Oct: LAB's "?" explained the hidden PITCH CLICK DRUM)
        for (auto* k : { &ed->labKey(), &ed->seqKey() })
        {
            k->onClick(); for (int t = 0; t < 40; ++t) ed->tickForTest();
            ed->helpKey().onClick();
            bool none = true;
            for (int i = 0; i < h.count(); ++i)
                if (h.shown (i)) none = none && ! ed->labDoorView()->getBounds().expanded (8).contains (h.markerBounds (i).getCentre());
            const int n = h.shownCount();
            ed->keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
            k->onClick(); for (int t = 0; t < 40; ++t) ed->tickForTest();
            check (none && n > 0 && n < h.count(), "help over an open door: " + juce::String (n) + " of " + juce::String (h.count())
                   + " numbers, none on the door");
        }
        ed->helpKey().onClick();
        check (h.shownCount() == h.count(), "doors closed: every help number is back (" + juce::String (h.shownCount()) + ")");
        ed->keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
    }
    {   // every preset's name in a slot of the unit: read to its end, and how small its letters get
        JingFangProcessor p2; std::unique_ptr<juce::AudioProcessorEditor> e2 (p2.createEditor());
        auto* cell = dynamic_cast<JingFangEditor&> (*e2).slotCell (0);
        juce::Path capital; { juce::GlyphArrangement ga; ga.addLineOfText (jfui::heros (100.0f, true), "H", 0.0f, 0.0f); ga.createPath (capital); }
        const float cap = capital.getBounds().getHeight() / 100.0f;                     // a capital's height, as a share of the letter size
        int shortened = 0; float smallest = 99.0f; juce::StringArray bad, small; std::map<int, int> sizes;
        for (int i = 0; i < (int) p2.presets().size(); ++i)
        {
            p2.loadPresetIndex (i);
            const auto name = p2.presets()[(size_t) i].name; juce::String drawn; float px = 0;
            for (auto& t : textwatch::textsOf (*cell)) if (t.words != "OSC 1") { drawn << t.words; for (auto& l : t.letters) px = juce::jmax (px, l.r.getHeight() / cap); }
            auto joined = name.removeCharacters (" "); for (auto* two : { "ffl", "ffi", "ff", "fl", "fi" }) joined = joined.replace (two, "?");   // the font draws these as one letter
            if (drawn.removeCharacters (" ") != name.removeCharacters (" ") && drawn.removeCharacters (" ") != joined) { ++shortened; bad.add (name + " > " + drawn); }
            if (px < smallest) smallest = px;
            if (px < 8.0f) small.add (name);
            ++sizes[juce::roundToInt (px)];
        }
        for (auto& [px, n] : sizes) std::printf ("  slot names at about %d px: %d\n", px, n);
        for (int i = 0; i < juce::jmin (12, bad.size()); ++i) std::printf ("  shortened: %s\n", bad[i].toRawUTF8());
        for (int i = 0; i < juce::jmin (12, small.size()); ++i) std::printf ("  small: %s\n", small[i].toRawUTF8());
        check (shortened == 0 && smallest >= 8.0f, "the preset names in the slots: " + juce::String ((int) p2.presets().size()) + " names, " + juce::String (shortened) + " shortened, the smallest letters " + juce::String (smallest, 1) + " px, "
               + juce::String (small.size()) + " under 8 px");
    }
    // ---- 4. lockup
    {
        auto& l = ed->lockupLink();
        check (jfui::Lockup::url().toString (false) == "https://subverselab.com/plugins/jingfang/manual", "lockup links to https://subverselab.com/plugins/jingfang/manual");
        // 2.0 (the front approved 22 Dec 2026): under the deck's right end, on the hover line's row
        const auto& Lp = jfui::panelLayout()["lockup"]; const auto& deck = jfui::panelLayout()["deck"]; const auto& hv = jfui::panelLayout()["hover"];
        const float deckRight = (float) (double) deck[0] + (float) (double) deck[2], rowY = (float) (double) hv[1] + (float) (double) hv[3] * 0.5f;
        check (l.getX() == juce::roundToInt ((double) Lp[0]) && (float) l.getRight() <= deckRight && (float) l.getRight() > deckRight - 20.0f
                   && std::abs ((float) l.getBounds().getCentreY() - rowY) <= 1.5f && l.getY() > (int) ((double) deck[1] + (double) deck[3]),
               "lockup at the bottom right, under the deck's right end and on the hover line's row (" + l.getBounds().toString() + ")");
        // icon only (owner 7 Nov 2026, from 1.4.0): the component is the icon, nothing empty beside it takes a click
        const auto m = l.markRect();
        check (std::abs (m.getWidth() - (float) l.getHeight() * 1.41f) < 0.5f && std::abs (m.getWidth() - (float) l.getWidth()) < 1.0f
                   && l.hitTest (juce::roundToInt (m.getCentreX()), juce::roundToInt (m.getCentreY())),
               "the mark is the icon only, " + juce::String (m.getWidth(), 1) + " x " + juce::String (m.getHeight(), 1) + ", and fills its place: nothing empty beside it takes a click");
        juce::Image crop (juce::Image::ARGB, l.getWidth() * 4, l.getHeight() * 4, true);
        {
            juce::Graphics g (crop); g.fillAll (jfui::Pal::ground); g.addTransform (juce::AffineTransform::scale (4.0f)); l.paintEntireComponent (g, false);
        }
        snapToFile (crop, "lockup_icon_4x.png");
    }
    // ---- 5. layout
    {
        const auto secs = ed->sectionsForTest();
        int outside = 0, overlaps = 0;
        std::vector<juce::Rectangle<int>> rects;
        for (auto* c : ed->panelView().getChildren())
        {
            if (c == &ed->helpOverlay() || c->getComponentID() == "dragon" || ! c->isVisible()) continue;   // the dragon is a click-through layer drawn above on purpose
            rects.push_back (c->getBounds());
            if (! juce::Rectangle<int> (0, 0, jfui::kW, jfui::kH).contains (c->getBounds())) ++outside;
        }
        for (size_t i = 0; i < rects.size(); ++i)
            for (size_t j = i + 1; j < rects.size(); ++j) if (rects[i].intersects (rects[j])) { ++overlaps; std::printf ("  overlap %s / %s\n", rects[i].toString().toRawUTF8(), rects[j].toString().toRawUTF8()); }
        int knobsOut = 0;
        for (auto& k : ed->allKnobs())
        {
            if (k->getParentComponent() != &ed->panelView()) continue;   // the cable compartment's knobs: checked in 10
            bool in = false;
            for (auto& s : secs) if (s.second.contains (k->getBounds())) in = true;
            if (! in) { ++knobsOut; std::printf ("  knob outside its section: %s %s\n", k->paramId().toRawUTF8(), k->getBounds().toString().toRawUTF8()); }
        }
        int secOverlap = 0;
        for (size_t i = 0; i < secs.size(); ++i) for (size_t j = i + 1; j < secs.size(); ++j) if (secs[i].second.intersects (secs[j].second)) ++secOverlap;
        check (outside == 0 && overlaps == 0, "controls: " + juce::String ((int) rects.size()) + " inside the panel, " + juce::String (overlaps) + " overlapping");
        const auto d = frontDistances();
        check (d.items > 200 && d.bad == 0, "distances: " + juce::String (d.items) + " drawn things, " + juce::String (d.bad) + " overlapping or under 3 px from a module's edge; nearest pair " + d.nearest + ", nearest to an edge " + d.edge);
        check (knobsOut == 0 && secOverlap == 0, "every knob inside a section (" + juce::String ((int) ed->allKnobs().size()) + " knobs, " + juce::String ((int) secs.size()) + " sections, " + juce::String (secOverlap) + " overlapping)");
    }
    // ---- 6. every engine parameter has a control
    {
        juce::StringArray covered;
        for (auto& k : ed->allKnobs()) covered.add (k->paramId());
        for (int o = 1; o <= 3; ++o) covered.add ("osc" + juce::String (o) + ".type");           // TypeStepper
        covered.add ("fx.echo.time");                                                              // TypeStepper
        covered.add ("fx.mod.type"); covered.add ("fx.echo.type");                                 // FX door TypeSteppers
        covered.add ("seq.direction");                                                             // SEQ door TypeStepper
        covered.add ("gen.scale");                                                                 // SEQ door GENERATE TypeStepper
        for (int st = 1; st <= 16; ++st) for (int c = 1; c <= 3; ++c) covered.add ("seq.s" + juce::String (st) + ".c" + juce::String (c));   // piano roll: shift-click
        for (auto id : { "filter.mode", "drum.mode", "drum.one_shot", "voice.mode", "tuning.keyswitch", "tuning.mode" }) covered.add (id);   // segments, NORMAL / MICRO
        for (int pc = 0; pc < 12; ++pc) covered.add (juce::String ("tuning.row.") + svl::kPitchClassIds[pc]);   // keyboard click / keyswitches
        covered.add ("fm.target");                                                                                 // segments
        covered.add ("tuning.keyswitch_low"); covered.add ("gen.micro");                                           // no control since 27 Dec 2026 (no MICRO), kept for old projects
        covered.add ("voice.bend_mode");                                                                           // bend strip: STEP / SEMI label
        for (auto id : { "arp.on", "arp.mode", "arp.chord", "arp.rate", "arp.latch", "seq.on", "seq.mode", "seq.rate" }) covered.add (id);   // SEQ door switches / selectors
        for (auto id : { "drums.on", "drums.rate", "drums.octave", "drums.keys", "drums.mode" }) covered.add (id);                               // DRUM door switches / selector
        for (int t = 1; t <= 8; ++t)
        {
            covered.add ("drums.t" + juce::String (t) + ".mute");                                                  // DRUM door switches
            for (int st = 1; st <= 16; ++st) covered.add ("drums.t" + juce::String (t) + ".s" + juce::String (st)); // DRUM door step keys
        }
        for (int st = 1; st <= 16; ++st)                                                                           // SEQ door step lanes
            for (auto f : { ".on", ".row", ".slide", ".accent" }) covered.add ("seq.s" + juce::String (st) + f);   // step key + switches (NOTE / VEL / GATE are knobs)
        for (int l = 1; l <= 3; ++l) for (auto f : { ".shape", ".sync", ".retrigger" }) covered.add ("lfo" + juce::String (l) + f);   // compartment steppers
        for (int m = 1; m <= 16; ++m) { covered.add ("mod" + juce::String (m) + ".source"); covered.add ("mod" + juce::String (m) + ".destination"); }   // cables
        for (auto id : { "daw.seq", "daw.drums" }) covered.add (id);                                               // PATTERN / MIDI keys on the doors
        covered.add ("gen.drum_style");                                                                            // DRUM door STYLE key
        if (ed->drumDoorView() != nullptr && ed->drumDoorView()->drumLaneView() != nullptr)                        // 2.0 DRUM room edit lane
            for (int t = 1; t <= 8; ++t) for (int st = 1; st <= 16; ++st) for (auto f : { ".roll", ".note", ".slide" })
                covered.add ("drums.t" + juce::String (t) + ".s" + juce::String (st) + f);
        juce::StringArray missing;
        // the wind, bowed and plucked voices and the snare's wires came into the engine with FARABI; JING FANG's panel has no knobs for them
        int hidden = 0;
        for (const auto& id : JingFangProcessor::paramIds())
        {
            const auto field = id.startsWith ("osc") ? id.fromFirstOccurrenceOf (".", false, false) : juce::String();
            if (field.startsWith ("wind_") || field.startsWith ("bow_") || field.startsWith ("pluck_") || id.startsWith ("wires.")) ++hidden;
            else if (! covered.contains (id)) missing.add (id);
        }
        check (missing.isEmpty() && hidden == 43, "every engine parameter (" + juce::String (svl::kNumParams) + ") has a control but the " + juce::String (hidden)
               + " of the wind, bowed, plucked and wire voices (43, left out on purpose)" + (missing.isEmpty() ? juce::String() : ": missing " + missing.joinIntoString (", ")));
        // what each of them prints, for the eye: at both ends, at its default and in between
        juce::StringArray lines, odd;
        for (const auto& id : JingFangProcessor::paramIds())
        {
            auto* p = proc.apvts.getParameter (id);
            for (int i = 0; i <= 97; ++i) if (const auto t = p->getText ((float) i / 97.0f, 0); textwatch::tooLongNumber (t)) { odd.add (id + " " + t); break; }
            if (! id.contains (".s") || id.startsWith ("seq.s1.") || id.startsWith ("drums.t1.s1"))
                lines.add (id + " | " + p->getText (0.0f, 0) + " | " + p->getText (p->getDefaultValue(), 0) + " | " + p->getText (0.31f, 0) + " | " + p->getText (1.0f, 0));
        }
        gOut.getChildFile ("values.txt").replaceWithText (lines.joinIntoString ("\n") + "\n");
        for (auto& o : odd) std::printf ("  long number: %s\n", o.toRawUTF8());
        check (odd.isEmpty(), "what the parameters print: no value with long decimals (" + juce::String (odd.size()) + ")");
    }
    // ---- 6b. BPM and KEY in the preset screen; PATTERN / MIDI and the MIDI clip keys on the doors (owner 19 Oct)
    {
        auto setP = [&] (const char* id, float v) { if (auto* hp = proc.apvts.getParameter (id)) jfui::setParamGesture (hp, v); juce::AudioBuffer<float> b (2, 512); juce::MidiBuffer m; proc.processBlock (b, m); ed->tickForTest(); };
        auto& bpm = ed->bpmReadout();
        // owner 19 Oct: "ok tuşları bunların dışında kalmış": SAVE ? [BPM] < preset > PATCH: the arrows hug the preset screen (no KEY)
        juce::Rectangle<int> preset, prevR, nextR;
        for (auto* c : ed->panelView().getChildren())
        {
            if (auto* k = dynamic_cast<jfui::PanelKey*> (c)) { if (k->arrow < 0) prevR = k->getBounds(); if (k->arrow > 0) nextR = k->getBounds(); }
            if (c->getMouseCursor() == juce::MouseCursor::PointingHandCursor && c->getWidth() > 200 && c->getY() < 80) preset = c->getBounds();
        }
        const bool order = bpm.getRight() < prevR.getX() && prevR.getRight() < preset.getX() && preset.getRight() < nextR.getX()
                        && bpm.getParentComponent() == &ed->panelView()
                        // 2.0: the preset screen stands on the unit's centre line, SAVE and SCORE (the row's ends) the same way from it
                        && std::abs (preset.getX() + preset.getRight() - 2 * 789) <= 2 && std::abs (ed->saveKey().getX() + ed->scoreKey().getRight() - 2 * 789) <= 2
                        && nextR.getRight() < ed->patchKey().getX() && ed->patchKey().getRight() < ed->seqKey().getX() && ed->seqKey().getRight() < ed->drumKey().getX() && ed->drumKey().getRight() < ed->scoreKey().getX();
        check (order && ed->readoutText() == "120",
               "top bar SAVE ? BPM < preset > PATCH SEQ DRUM SCORE, the screen on the centre line, both ends even: 120 (BPM " + bpm.getBounds().toString() + ", < " + prevR.toString() + ", preset " + preset.toString() + ", > " + nextR.toString() + ")");
        {
            auto src = juce::Desktop::getInstance().getMainMouseSource();
            const auto now = juce::Time::getCurrentTime();
            const juce::Point<float> a (40, 30), b (40, 0);
            bpm.mouseDown (juce::MouseEvent (src, a, {}, 1.0f, 0, 0, 0, 0, &bpm, &bpm, now, a, now, 1, false));
            bpm.mouseDrag (juce::MouseEvent (src, b, {}, 1.0f, 0, 0, 0, 0, &bpm, &bpm, now, a, now, 1, true));
            const float dragged = proc.userTempo();
            bpm.mouseDoubleClick (juce::MouseEvent (src, a, {}, 1.0f, 0, 0, 0, 0, &bpm, &bpm, now, a, now, 2, false));
            check (std::abs (dragged - 130.0f) < 0.5f && std::abs (proc.userTempo() - 120.0f) < 0.5f, "BPM: a drag up of 30 px = +10 BPM (" + juce::String (dragged, 0) + "), a double-click 120");
        }
        snap (*ed, "front_bpm.png");
        // the doors' PATTERN / MIDI keys and the clips
        auto findKey = [] (juce::Component* door, const juce::String& t) -> jfui::PanelKey*
        {
            for (auto* c : door->getChildren()) if (auto* k = dynamic_cast<jfui::PanelKey*> (c)) if (k->text == t) return k;
            return nullptr;
        };
        bool keysOk = true;
        for (auto* door : { (juce::Component*) ed->seqDoorView(), (juce::Component*) ed->drumDoorView() })
            keysOk &= findKey (door, "PATTERN") != nullptr && findKey (door, "CLIP") != nullptr && findKey (door, "PLAY") != nullptr;
        check (keysOk, "SEQ and DRUM doors carry PATTERN / MIDI and the CLIP key beside PLAY");
        if (keysOk)
        {
            findKey (ed->seqDoorView(), "PATTERN")->onClick(); ed->tickForTest();
            const bool midi = proc.apvts.getRawParameterValue ("daw.seq")->load() > 0.5f;
            ed->seqDoorView()->setOpen (true); for (int i = 0; i < 20; ++i) ed->tickForTest();
            const bool shown = findKey (ed->seqDoorView(), "PATTERN") == nullptr && findKey (ed->seqDoorView(), "MIDI") != nullptr;   // the source key reads MIDI
            for (auto* c : ed->seqDoorView()->getChildren()) if (auto* k = dynamic_cast<jfui::PanelKey*> (c)) if (k->getTooltip().startsWith ("SOURCE:")) k->onClick();
            ed->tickForTest();
            proc.armClip (1); ed->drumDoorView()->setOpen (true); for (int i = 0; i < 20; ++i) ed->tickForTest();
            const bool armedShown = findKey (ed->drumDoorView(), "ARMED") != nullptr;
            proc.disarmClip (1); ed->drumDoorView()->setOpen (false); ed->seqDoorView()->setOpen (false); for (int i = 0; i < 20; ++i) ed->tickForTest();
            check (midi && shown && armedShown && proc.apvts.getRawParameterValue ("daw.seq")->load() < 0.5f,
                   "PATTERN / MIDI: a click switches daw.seq and the key reads MIDI; a dragged clip shows ARMED; a click back to PATTERN");
        }
        // the clips: Boom Bap's beat and Climbing Acid's sequence
        auto notesOf = [] (const juce::MidiFile& f, std::set<int>& keys, double& endTick, int& count)
        {
            count = 0; endTick = 0;
            if (f.getNumTracks() < 1) return;
            const auto* t = f.getTrack (0);
            for (int i = 0; i < t->getNumEvents(); ++i)
            {
                const auto& m = t->getEventPointer (i)->message;
                if (m.isNoteOn()) { ++count; keys.insert (m.getNoteNumber()); }
                if (m.isEndOfTrackMetaEvent()) endTick = m.getTimeStamp();
            }
        };
        int idx = 0;
        for (size_t i = 0; i < proc.presets().size(); ++i) if (proc.presets()[i].family == "Drum Machine" && proc.presets()[i].name == "Boom Bap") idx = (int) i;
        proc.loadPresetIndex (idx); setP ("seq.on", 0);
        int onSteps = 0;
        for (int t = 1; t <= 8; ++t) for (int st = 1; st <= 16; ++st) if (proc.apvts.getRawParameterValue ("drums.t" + juce::String (t) + ".s" + juce::String (st))->load() > 0.5f
                                                                          && proc.apvts.getRawParameterValue ("drums.t" + juce::String (t) + ".mute")->load() < 0.5f) ++onSteps;
        std::set<int> dk; double dEnd = 0; int dn = 0;
        notesOf (jfclip::make (proc, 1), dk, dEnd, dn);
        const int bars = jfclip::bars (proc, 1);
        check (dn == onSteps * bars * 16 / juce::roundToInt (proc.exactValue (svl::DRUMS_LEN)) && ! dk.empty() && *dk.begin() >= 36 && *dk.rbegin() <= 43
               && std::abs (dEnd - bars * 4 * 96) < 0.5,
               "DRUM clip of Boom Bap: " + juce::String (dn) + " hits on notes 36..43 over " + juce::String (bars) + " bar(s) = every step that is on (" + juce::String (onSteps) + " per cycle)");
        for (size_t i = 0; i < proc.presets().size(); ++i) if (proc.presets()[i].family.startsWith ("Sequence") && proc.presets()[i].name == "Climbing Acid") idx = (int) i;
        proc.loadPresetIndex (idx);
        { juce::AudioBuffer<float> b (2, 512); juce::MidiBuffer m; proc.processBlock (b, m); }
        int seqOn = 0;
        const int len = juce::roundToInt (proc.exactValue (svl::SEQ_LEN));
        for (int st = 1; st <= len; ++st) if (proc.apvts.getRawParameterValue ("seq.s" + juce::String (st) + ".on")->load() > 0.5f) ++seqOn;
        std::set<int> sk; double sEnd = 0; int sn = 0;
        notesOf (jfclip::make (proc, 0), sk, sEnd, sn);
        const int sb = jfclip::bars (proc, 0);
        const double cyc = len * svl::kStepRateBeats[(int) proc.exactValue (svl::SEQ_RATE)];
        check (sn == juce::roundToInt (seqOn * sb * 4 / cyc) && std::abs (sEnd - sb * 4 * 96) < 0.5,
               "SEQ clip of Climbing Acid: " + juce::String (sn) + " notes over " + juce::String (sb) + " bar(s) = every step that is on (" + juce::String (seqOn) + " of " + juce::String (len) + ")");
        // a step's ROW: no micro step = plain notes, no pitch bend; with one = MPE (MCM, a member channel per note, its own bend at
        // 48 st), so a chord keeps each note's cents (GENERATE_PLAN §7a); the arp's octaves go into the keys
        {
            auto bendsOf = [] (const juce::MidiFile& f, int& bends, int& mcm, int& firstBend, std::set<int>& chans)
            {
                bends = mcm = 0; firstBend = -1;
                const auto* t = f.getTrack (0);
                for (int i = 0; i < t->getNumEvents(); ++i)
                {
                    const auto& m = t->getEventPointer (i)->message;
                    if (m.isPitchWheel()) { ++bends; if (firstBend < 0 && m.getPitchWheelValue() != 8192) firstBend = m.getPitchWheelValue(); }
                    if (m.isController() && m.getChannel() == 1 && m.getControllerNumber() == 6 && m.getControllerValue() == 15) ++mcm;
                    if (m.isNoteOn()) chans.insert (m.getChannel());
                }
            };
            int b0, m0, f0; std::set<int> c0;
            bendsOf (jfclip::make (proc, 0), b0, m0, f0, c0);
            check (b0 == 0 && m0 == 0 && c0 == std::set<int> { 1 }, "no micro step: plain notes on channel 1, " + juce::String (b0) + " pitch bends");
            setP ("seq.s1.row", 2.0f);
            int b1, m1, f1; std::set<int> c1;
            bendsOf (jfclip::make (proc, 0), b1, m1, f1, c1);
            const int want = 8192 + juce::roundToInt ((12.0f / proc.exactValue (svl::TUNE_EDO) * proc.exactValue (svl::ROW_UP)) / 48.0f * 8192.0f);
            setP ("seq.s1.row", 1.0f);
            check (m1 == 1 && f1 == want && c1.count (1) == 0 && c1.size() > 1,
                   "a step on the high row: MPE clip (MCM " + juce::String (m1) + ", member channels " + juce::String ((int) c1.size()) + ", bend " + juce::String (f1) + ", want " + juce::String (want) + ")");
            for (size_t i = 0; i < proc.presets().size(); ++i) if (proc.presets()[i].family == "Arp - Classic" && proc.presets()[i].name == "Up Down Two Octaves") idx = (int) i;
            proc.loadPresetIndex (idx);
            { juce::AudioBuffer<float> b (2, 512); juce::MidiBuffer m; proc.processBlock (b, m); }
            std::set<int> ak; double aEnd = 0; int an = 0;
            notesOf (jfclip::make (proc, 0), ak, aEnd, an);
            check (an > 0 && ! ak.empty() && *ak.rbegin() - *ak.begin() >= 12, "an arp over two octaves: the clip spans " + juce::String (ak.empty() ? 0 : *ak.rbegin() - *ak.begin()) + " keys, " + juce::String (an) + " notes");
        }
        // a click on the clip key saves the .mid (here into a temp folder, never the user's Music folder)
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("jf_clip_test");
        dir.deleteRecursively();
        jfclip::saveFolderOverrideForTests() = dir;
        if (keysOk) { findKey (ed->seqDoorView(), "CLIP")->onClick(); findKey (ed->seqDoorView(), "CLIP")->onClick(); }
        const auto files = dir.findChildFiles (juce::File::findFiles, false, "*.mid");
        check (files.size() == 2, "a click on CLIP saves the clip, a second click a second file (" + juce::String (files.size()) + " .mid)");
        dir.deleteRecursively();
        jfclip::saveFolderOverrideForTests() = juce::File();
        proc.loadPresetIndex (0);
    }
    // ---- 6c. keyboard lights follow the sound (owner 19 Oct: "arpejin notalarını gösteren taraf hâlâ gecikmeli"): a light goes out
    //      on the first 60 Hz frame after its sound stops; a short note still shows for at least 45 ms
    {
        auto& kb = ed->keyboardView();
        juce::AudioBuffer<float> b (2, 64);
        auto block = [&] (juce::MidiBuffer m) { proc.processBlock (b, m); };
        juce::uint32 t = juce::Time::getMillisecondCounter() + 60000;   // ahead of the keyboard's own 60 Hz clock (it may have run before)
        { juce::MidiBuffer m; m.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100), 0); block (m); }
        kb.pollSounding (t);
        const bool onAtOnce = kb.lightShown (1, 64);
        t += 100; kb.pollSounding (t);
        const bool heldOn = kb.lightShown (1, 64);
        { juce::MidiBuffer m; m.addEvent (juce::MidiMessage::noteOff (1, 64), 0); block (m); }
        for (int i = 0; i < 40; ++i) block ({});                     // the release: the gate is closed at once
        t += 17; kb.pollSounding (t);
        const bool offNextFrame = ! kb.lightShown (1, 64);
        // a 1-block note: lit at the frame that sees it, still lit 30 ms later, out by 50 ms
        { juce::MidiBuffer m; m.addEvent (juce::MidiMessage::noteOn (1, 67, (juce::uint8) 100), 0); block (m); }
        t += 17; kb.pollSounding (t);
        { juce::MidiBuffer m; m.addEvent (juce::MidiMessage::noteOff (1, 67), 0); block (m); }
        const bool shortOn = kb.lightShown (1, 67);
        t += 30; kb.pollSounding (t);
        const bool shortStill = kb.lightShown (1, 67);
        t += 20; kb.pollSounding (t);
        const bool shortOff = ! kb.lightShown (1, 67);
        check (onAtOnce && heldOn && offNextFrame && shortOn && shortStill && shortOff,
               "keyboard lights: on at the first frame, off on the first frame after the sound stops, a short note shown >= 45 ms ("
               + juce::String ((int) onAtOnce) + juce::String ((int) heldOn) + juce::String ((int) offNextFrame) + juce::String ((int) shortOn) + juce::String ((int) shortStill) + juce::String ((int) shortOff)
               + ", preset " + proc.currentFamily() + " / " + proc.currentName() + ")");
    }
    // ---- 7. no MICRO (owner 27 Dec 2026, "2"): NORMAL and MICRO are gone from PLAY, LAB sits in the middle; a project or host that sets
    // tuning.mode to MICRO with rows moved still plays every MIDI key on the middle row at piano pitch; the outer rows on the screen give the steps
    {
        auto& kb = ed->keyboardView();
        const auto labAt = ed->labKey().getBounds();
        check (! ed->microKey().isVisible() && ! ed->normalKey().isVisible() && ed->labKey().isVisible() && labAt == ed->microKey().getBounds(),
               "PLAY: no NORMAL, no MICRO; LAB in the middle place (" + juce::String (labAt.getX()) + "," + juce::String (labAt.getY()) + ")");
        auto set = [&] (const char* id, float v) { jfui::setParamGesture (proc.apvts.getParameter (id), v); };
        set ("tuning.mode", 1); set ("tuning.row.e", 0); set ("tuning.row.b", 0); set ("tuning.row.gb", 2); set ("tuning.keyswitch", 1);
        juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer m; proc.processBlock (buf, m);
        float worst = 0; for (int k : { 52, 59, 64, 66 }) worst = std::max (worst, std::abs (proc.engineForTest().keyPitch (k) - (float) k) * 100.0f);
        check (! kb.micro() && worst == 0.0f, "tuning.mode set to MICRO with E, B low and F# high: the keyboard stays plain, E3 B3 E4 F#4 at " + juce::String (worst, 2) + " ct off a piano");
        const int r0 = juce::roundToInt (proc.apvts.getRawParameterValue ("tuning.row.e")->load());
        kb.press (1, 64, true); kb.release(); proc.processBlock (buf, m);
        kb.cycleRow (4); proc.processBlock (buf, m);
        const auto strip = kb.hoverText (kb.stripCell (4).getCentre().toInt());
        check (r0 == 0 && proc.apvts.getRawParameterValue ("tuning.row.e") != nullptr && ! strip.contains ("MICRO") && strip.contains ("piano pitch"),
               "the strip above the keys only names them: " + strip);
        set ("tuning.row.e", 0);
        play (proc, { 52, 59, 64, 66 });
        pump();
        snap (*ed, "front_micro.png");
        check (proc.keyLit (1, 52) && proc.keyLit (1, 59) && proc.keyLit (1, 64) && proc.keyLit (1, 66) && ! proc.keyLit (0, 64) && ! proc.keyLit (2, 66),
               "MIDI E3, B3, E4, F#4 light on the middle row (their piano pitch), none on an outer row");
        {
            juce::MidiBuffer offs;
            for (int k : { 52, 59, 64, 66 }) offs.addEvent (juce::MidiMessage::noteOff (1, k), 0);
            proc.processBlock (buf, offs);
            check (! proc.keyLit (1, 52) && ! proc.keyLit (1, 59) && ! proc.keyLit (1, 64) && ! proc.keyLit (1, 66), "MIDI note-off unlights the key");
        }
        kb.press (2, 64, false); proc.processBlock (buf, m);
        check (proc.keyLit (2, 64), "a click on the high row plays E4 a grid step up (lit on the high row)");
        kb.release(); proc.uiAllNotesOff(); proc.processBlock (buf, m);
        const bool aDown = ed->keyPressed (juce::KeyPress ('a', {}, 'a'));
        check (aDown && proc.keyLit (1, 60), "computer key A plays C4 on the middle row");
        ed->keyboardView().releaseAllComputerKeys();
        check (! proc.keyLit (1, 60), "computer keys released");
        set ("tuning.mode", 0); set ("tuning.row.e", 1); set ("tuning.row.b", 1); set ("tuning.row.gb", 1); set ("tuning.keyswitch", 0);
        proc.processBlock (buf, m);
    }
    // ---- 8. normal click plays the MIDI note
    {
        auto& kb = ed->keyboardView();
        proc.uiAllNotesOff();
        juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer m; proc.processBlock (buf, m);
        kb.press (1, 69, false);
        proc.processBlock (buf, m);
        float peak = 0; for (int b = 0; b < 8; ++b) { proc.processBlock (buf, m); peak = std::max (peak, buf.getMagnitude (0, 0, 512)); }
        check (proc.keyLit (1, 69) && peak > 0.001f, "normal: a click on A4 lights it and sounds (peak " + juce::String (juce::Decibels::gainToDecibels (peak), 1) + " dBFS)");
        kb.release();
        check (! proc.keyLit (1, 69), "release unlights it");
        // ---- 9a. computer keys in normal mode: Live's layout
        const bool w = ed->keyPressed (juce::KeyPress ('w', {}, 'w'));
        check (w && proc.keyLit (1, 61), "normal: W plays C#4 (Live's computer keys)");
        ed->keyboardView().releaseAllComputerKeys();
        ed->keyPressed (juce::KeyPress ('x', {}, 'x'));
        check (ed->keyboardView().computerOctave() == 5, "X moves the computer keys one octave up");
        ed->keyPressed (juce::KeyPress ('z', {}, 'z'));
    }

    // ---- 10. the cable compartment
    {
        auto& bay = ed->patchBay();
        check (! bay.isVisible(), "the compartment is closed at start");
        ed->patchKey().onClick();
        int frames = 0;
        while (bay.openAmount() < 1.0f && frames < 60) { ed->tickForTest(); ++frames; }
        check (bay.isVisible() && bay.getHeight() == jfui::PatchBay::kFullH && frames >= 3 && frames <= 12,
               "PATCH rolls the door down in " + juce::String (frames) + " frames (" + juce::String (frames * 1000 / 30) + " ms)");
        int inside = 0, total = 0;
        for (auto& k : ed->allKnobs())
            if (k->getParentComponent() == &bay) { ++total; if (bay.getLocalBounds().contains (k->getBounds())) ++inside; }
        check (total == 22 && inside == total, "compartment: " + juce::String (inside) + " of " + juce::String (total) + " knobs inside (16 amounts + 3 x rate / fade)");
        proc.loadPresetIndex (presetIndex (proc, "Init", "Init"));
        for (int i = 0; i < 40; ++i) ed->tickForTest();
        juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer none; proc.processBlock (buf, none);
        const int before = bay.cableCount();
        bay.connect ((int) svl::ModSrc::lfo1, (int) svl::ModDst::cutoff);
        bay.connect ((int) svl::ModSrc::velocity, (int) svl::ModDst::fm);
        bay.connect ((int) svl::ModSrc::modWheel, (int) svl::ModDst::osc1Pw);
        proc.processBlock (buf, none);
        const float s1 = proc.apvts.getRawParameterValue ("mod1.source")->load(), d1 = proc.apvts.getRawParameterValue ("mod1.destination")->load(),
                    a1 = proc.apvts.getRawParameterValue ("mod1.amount")->load();
        check (before == 0 && bay.cableCount() == 3 && juce::roundToInt (s1) == (int) svl::ModSrc::lfo1 && juce::roundToInt (d1) == (int) svl::ModDst::cutoff
               && std::abs (a1 - 0.5f) < 1e-6f, "a cable sets a matrix slot (mod1: lfo1 -> cutoff, amount 0.5); 3 cables");
        // drag a cable out of its destination and drop it on another
        {
            const auto from = bay.jack (false, (int) svl::ModDst::cutoff - 1), to = bay.jack (false, (int) svl::ModDst::reso - 1);
            const auto t0 = juce::Time::getCurrentTime();
            juce::MouseInputSource src = juce::Desktop::getInstance().getMainMouseSource();
            bay.mouseDown (juce::MouseEvent (src, from, {}, 1.0f, 0, 0, 0, 0, &bay, &bay, t0, from, t0, 1, false));
            bay.mouseDrag (juce::MouseEvent (src, to, {}, 1.0f, 0, 0, 0, 0, &bay, &bay, t0, from, t0, 1, false));
            bay.mouseUp (juce::MouseEvent (src, to, {}, 1.0f, 0, 0, 0, 0, &bay, &bay, t0, from, t0, 1, false));
            proc.processBlock (buf, none);
            bool reso = false, cut = false;
            for (int m = 1; m <= 16; ++m)
            {
                const int sv = juce::roundToInt (proc.apvts.getRawParameterValue ("mod" + juce::String (m) + ".source")->load());
                const int dv = juce::roundToInt (proc.apvts.getRawParameterValue ("mod" + juce::String (m) + ".destination")->load());
                reso |= sv == (int) svl::ModSrc::lfo1 && dv == (int) svl::ModDst::reso;
                cut |= sv == (int) svl::ModSrc::lfo1 && dv == (int) svl::ModDst::cutoff;
            }
            check (reso && ! cut && bay.cableCount() == 3, "dragging the cable from CUTOFF to RESO moves it");
        }
        for (int i = 0; i < 4; ++i) ed->tickForTest();
        snap (*ed, "front_patch.png");
        ed->patchKey().onClick();
        frames = 0;
        while (bay.isVisible() && frames < 60) { ed->tickForTest(); ++frames; }
        check (! bay.isVisible(), "PATCH again rolls the door up (" + juce::String (frames) + " frames)");
        proc.loadPresetIndex (presetIndex (proc, "Init", "Init"));
        for (int i = 0; i < 40; ++i) ed->tickForTest();
    }

    // ---- the FX rack door (work order 20 Oct, item 4): its key in the REVERB title bar, 16 knobs, 3 selectors, the EQ curve,
    //      the gain reduction, double-click back to the loaded value
    {
        auto* fx = ed->fxDoorView();
        check (fx != nullptr && ! fx->isVisible(), "the FX door is closed at start");
        ed->openDoorForTest (5);
        int frames = 0;
        while (fx != nullptr && fx->openAmount() < 1.0f && frames < 60) { ed->tickForTest(); ++frames; }
        int knobsIn = 0, knobs = 0, steppers = 0;
        for (auto& k : ed->allKnobs()) if (k->getParentComponent() == fx) { ++knobs; if (fx->getLocalBounds().contains (k->getBounds())) ++knobsIn; }
        for (auto* c : fx->getChildren()) if (dynamic_cast<jfui::TypeStepper*> (c) != nullptr) ++steppers;
        check (fx->isVisible() && frames >= 3 && frames <= 12 && knobs == 16 && knobsIn == 16 && steppers == 3 && (int) fx->labelsForTest().size() == 16,
               "FX RACK rolls the door down in " + juce::String (frames) + " frames: " + juce::String (knobsIn) + " / " + juce::String (knobs)
                   + " knobs inside, " + juce::String (steppers) + " selectors (mod type, echo type, echo time), " + juce::String ((int) fx->labelsForTest().size()) + " labels");
        // a sound through EQ + COMP + phaser, then the snapshot
        proc.loadPresetIndex (presetIndex (proc, "Init", "Init"));
        for (auto [id, v] : { std::pair<const char*, float> { "fx.eq.low", 6.0f }, { "fx.eq.mid", -5.0f }, { "fx.eq.mid_freq", 2500.0f }, { "fx.eq.high", 4.0f },
                              { "fx.comp.ratio", 6.0f }, { "fx.comp.threshold", -30.0f }, { "fx.comp.makeup", 6.0f }, { "fx.mod.type", 3.0f }, { "fx.mod.mix", 0.7f },
                              { "fx.echo.type", 3.0f }, { "fx.echo.mix", 0.25f } })
            jfui::setParamGesture (proc.apvts.getParameter (id), v);
        juce::AudioBuffer<float> buf (2, 512);
        { juce::MidiBuffer m; m.addEvent (juce::MidiMessage::noteOn (1, 48, (juce::uint8) 110), 0); proc.processBlock (buf, m); }
        juce::MidiBuffer none;
        for (int b = 0; b < 40; ++b) proc.processBlock (buf, none);
        for (int i = 0; i < 20; ++i) ed->tickForTest();
        const float gr = proc.fxReductionDb();
        check (gr > 3.0f, "COMP's gain reduction reaches the door (" + juce::String (gr, 1) + " dB on a held saw at -30 dB threshold, 6:1)");
        snap (*ed, "front_fx.png");
        // double-click a door knob: back to the loaded preset's value (Init: 0 dB)
        jfui::Knob* mid = nullptr;
        for (auto& k : ed->allKnobs()) if (k->getParentComponent() == fx && k->paramId() == "fx.eq.mid") mid = k.get();
        if (mid != nullptr) mid->resetToLoaded();
        proc.processBlock (buf, none);
        check (mid != nullptr && std::abs (proc.exactValue (svl::FXQ_MID)) < 1.0e-4f && mid->gliding(),
               "double-click on EQ MID: back to the loaded 0 dB, the knob glides (" + juce::String (proc.exactValue (svl::FXQ_MID), 2) + " dB)");
        proc.loadPresetIndex (presetIndex (proc, "Init", "Init"));
        { juce::MidiBuffer m; m.addEvent (juce::MidiMessage::allNotesOff (1), 0); proc.processBlock (buf, m); }
        ed->openDoorForTest (0);
        frames = 0;
        while (fx->isVisible() && frames < 60) { ed->tickForTest(); ++frames; }
        check (! fx->isVisible(), "the FX door rolls up again (" + juce::String (frames) + " frames)");
        for (int i = 0; i < 40; ++i) ed->tickForTest();
    }

    // ---- SEQ and LAB doors: one door at a time, both roll down over the modules
    {
        auto settle = [&] { for (int i = 0; i < 40; ++i) ed->tickForTest(); pump(); };
        ed->seqKey().onClick(); settle();
        check (ed->seqDoorView() != nullptr && ed->seqDoorView()->isVisible() && ed->seqDoorView()->stepKeyCount() == 16 && ed->seqDoorView()->controlCount() >= 16 * 7 + 9,
               "SEQ opens its analog door: 16 step columns (key, NOTE / VEL / GATE knobs, ROW / SLIDE / ACCENT switches) + the arp and seq controls ("
               + juce::String (ed->seqDoorView() ? ed->seqDoorView()->controlCount() : 0) + " controls)");
        check (ed->closeKey().isVisible() && ed->seqDoorView()->getBounds().contains (ed->closeKey().getBounds().getCentre()),
               "an open door shows its CLOSE key on its bottom edge");
        snap (*ed, "front_seq.png");
        {   // GENERATE (GENERATE_PLAN §8): the piano roll + strip replace the knob field; the selected step's controls in its column
            auto* sd = ed->seqDoorView();
            auto* gp = sd->genPanelView();
            check (gp != nullptr && gp->isVisible() && gp->roll().isVisible(), "SEQ door: the GENERATE panel and the piano roll are there");
            auto visibleStepKnobs = [&] (int step)
            {
                int mine = 0, others = 0;
                for (auto& k : ed->allKnobs())
                    if (k->getParentComponent() == sd && k->paramId().startsWith ("seq.s") && juce::CharacterFunctions::isDigit (k->paramId()[5]) && k->isVisible())
                        (k->paramId().startsWith ("seq.s" + juce::String (step + 1) + ".") ? mine : others)++;
                return std::make_pair (mine, others);
            };
            gp->selectStep (4); for (int i = 0; i < 3; ++i) ed->tickForTest();
            const auto [mine, others] = visibleStepKnobs (4);
            check (mine == 5 && others == 0, "the selected step's column: step 5's NOTE / VEL / GATE / PROB / RATCH knobs shown (" + juce::String (mine) + "), no other step's (" + juce::String (others) + ")");
            gp->selectStep (0);
            auto pump2 = [&] { juce::AudioBuffer<float> b (2, 512); juce::MidiBuffer m; proc.processBlock (b, m); proc.runMessageWorkForTest(); for (int i = 0; i < 3; ++i) ed->tickForTest(); };
            auto steps = [&]
            {
                int on = 0, chordSteps = 0, micro = 0;
                for (int st = 1; st <= 16; ++st)
                {
                    const juce::String p = "seq.s" + juce::String (st) + ".";
                    if (proc.apvts.getRawParameterValue (p + "on")->load() < 0.5f) continue;
                    ++on;
                    if (proc.apvts.getRawParameterValue (p + "c1")->load() > 0.5f) ++chordSteps;
                    if (juce::roundToInt (proc.apvts.getRawParameterValue (p + "row")->load()) != 1) ++micro;
                }
                return std::array<int, 3> { on, chordSteps, micro };
            };
            proc.genSeedRandomForTest (2026);
            proc.loadPresetIndex (presetIndex (proc, "Lead", "Bright Saw Lead")); pump2();
            gp->key ("ROLL")->onClick(); pump2();
            const auto lead = steps();
            const auto first = proc.genCurrentSeq();
            check (lead[0] >= 3 && lead[1] == 0 && lead[2] == 0 && proc.genWrites (0).startsWith ("MELODY"),
                   "a Lead preset writes a melody: " + juce::String (lead[0]) + " notes, " + juce::String (lead[1]) + " chord steps, " + juce::String (lead[2]) + " micro steps (NORMAL), " + proc.genWrites (0));
            snap (*ed, "front_seq.png");
            gp->key ("ROLL")->onClick(); pump2();
            const auto second = proc.genCurrentSeq();
            const float d = svl::gen::distance (first, second);
            check (d >= svl::gen::kMinDistance, "two rolls in a row differ: distance " + juce::String (d, 2) + " (want >= " + juce::String (svl::gen::kMinDistance, 2) + ")");
            proc.genHistory (0, -1); pump2();
            check (proc.genCurrentSeq() == first, "< brings the roll before back exactly");
            const int r0 = proc.genUnit (0).r, n0 = proc.genUnit (0).n;
            gp->key ("NOTES")->onClick(); pump2();
            check (proc.genUnit (0).r == r0 && proc.genUnit (0).n != n0, "NOTES: the RHYTHM seed stays (" + juce::String (r0) + "), the NOTES seed changes");
            {   // DENSITY after a roll: the same pattern, more notes
                const auto before = proc.genCurrentSeq();
                jfui::setParamGesture (proc.apvts.getParameter ("gen.density"), 0.9f); pump2(); pump2();
                const auto after = proc.genCurrentSeq();
                int kept = 0, was = 0, now = 0;
                for (int st = 0; st < 16; ++st) { was += before.s[(size_t) st].on; now += after.s[(size_t) st].on; kept += before.s[(size_t) st].on && after.s[(size_t) st].on; }
                jfui::setParamGesture (proc.apvts.getParameter ("gen.density"), 0.5f); pump2();
                check (now > was && kept == was, "DENSITY 0.5 -> 0.9 after a roll: " + juce::String (was) + " -> " + juce::String (now) + " notes, every earlier one kept (" + juce::String (kept) + ")");
            }
            proc.loadPresetIndex (presetIndex (proc, "Pad", "Warm Pad")); pump2();
            gp->key ("ROLL")->onClick(); pump2();
            const auto pad = steps();
            check (pad[0] >= 2 && pad[1] == pad[0] && proc.genWrites (0).startsWith ("CHORDS"),
                   "a Pad preset writes chords: " + juce::String (pad[0]) + " steps, " + juce::String (pad[1]) + " with chord notes, " + proc.genWrites (0));
            snap (*ed, "front_seq_pad.png");
            {   // the chords sound: one cycle through the engine has 3+ notes at once
                int most = 0;
                juce::AudioBuffer<float> b (2, 512); juce::MidiBuffer m;
                m.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
                for (int i = 0; i < 200; ++i) { proc.processBlock (b, m); m.clear(); most = juce::jmax (most, proc.live().voices); }
                m.addEvent (juce::MidiMessage::noteOff (1, 60), 0); proc.processBlock (b, m);
                check (most >= 3, "the written chords play: up to " + juce::String (most) + " voices at once with one key held");
            }
            auto* micro = proc.apvts.getParameter ("tuning.mode");
            proc.loadPresetIndex (presetIndex (proc, "Lead", "Bright Saw Lead")); pump2();
            jfui::setParamGesture (micro, 1.0f); jfui::setParamGesture (proc.apvts.getParameter ("gen.micro"), 1.0f); pump2();
            int microSteps = 0;
            for (int i = 0; i < 6; ++i) { gp->key ("ROLL")->onClick(); pump2(); microSteps += steps()[2]; }
            check (microSteps == 0 && ! proc.genMicroAllowed(), "no MICRO mode (27 Dec 2026): GENERATE writes whole keys, even with tuning.mode set and gen.micro up (" + juce::String (microSteps) + " raised / lowered in 6 rolls)");
            snap (*ed, "front_seq_micro.png");
            jfui::setParamGesture (micro, 0.0f); pump2();
            proc.loadPresetIndex (presetIndex (proc, "Init", "Init")); pump2();
        }
        {   // CLEAR: a changed step goes back to its default
            auto* note = proc.apvts.getParameter ("seq.s3.note");
            jfui::setParamGesture (note, 7.0f);
            juce::Component* clear = nullptr;
            for (auto* c : ed->seqDoorView()->getChildren()) if (auto* k = dynamic_cast<jfui::PanelKey*> (c)) if (k->text == "CLEAR") clear = k;
            if (clear) static_cast<jfui::PanelKey*> (clear)->onClick();
            check (clear != nullptr && std::abs (note->getValue() - note->getDefaultValue()) < 1.0e-6f, "SEQ's CLEAR puts the steps back to their defaults");
        }
        {   // PLAY: seq on + free; again: hold
            jfui::PanelKey* play = nullptr;
            for (auto* c : ed->seqDoorView()->getChildren()) if (auto* k = dynamic_cast<jfui::PanelKey*> (c)) if (k->text == "PLAY") play = k;
            const bool ok = play != nullptr && (play->onClick(), proc.apvts.getRawParameterValue ("seq.on")->load() > 0.5f && proc.apvts.getRawParameterValue ("seq.mode")->load() > 0.5f)
                            && play->isOn() && (play->onClick(), proc.apvts.getRawParameterValue ("seq.mode")->load() < 0.5f);
            check (ok, "SEQ's PLAY runs the sequence without a key (free), again stops it (hold)");
        }
        ed->closeKey().onClick(); settle();
        check (! ed->seqDoorView()->isVisible() && ! ed->closeKey().isVisible(), "CLOSE rolls the door up and hides itself");
        ed->seqKey().onClick(); settle();
        ed->keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)); settle();
        check (! ed->seqDoorView()->isVisible(), "Esc rolls an open door up");
        {   // Esc on the panel stops a sequence / beat that runs on its own
            jfui::setParamGesture (proc.apvts.getParameter ("seq.mode"), 1.0f);
            jfui::setParamGesture (proc.apvts.getParameter ("drums.mode"), 1.0f);
            ed->keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
            check (proc.apvts.getRawParameterValue ("seq.mode")->load() < 0.5f && proc.apvts.getRawParameterValue ("drums.mode")->load() < 0.5f,
                   "Esc on the panel stops a free-running sequence and beat (back to waiting for a key)");
        }
        ed->drumKey().onClick(); settle();
        check (ed->drumDoorView() != nullptr && ed->drumDoorView()->isVisible() && ! ed->seqDoorView()->isVisible(), "DRUM opens its door and closes SEQ");
        if (proc.apvts.getParameter ("drums.on") != nullptr)
            check (ed->drumDoorView()->stepKeyCount() == 8 * 16, "the drum door has 8 tracks x 16 step keys (" + juce::String (ed->drumDoorView()->stepKeyCount()) + ")");
        {   // OCT: the selector's 5 positions are -2..+2
            auto* oct = proc.apvts.getParameter ("drums.octave");
            jfui::ChickenSelector* sel = nullptr;
            for (auto* c : ed->drumDoorView()->getChildren()) if (auto* cs = dynamic_cast<jfui::ChickenSelector*> (c)) if (cs->parameter() != nullptr && cs->parameter()->getParameterID() == "drums.octave") sel = cs;
            bool ok = oct != nullptr && sel != nullptr && sel->index() == 2;
            if (ok) { jfui::setParamGesture (oct, 1.0f); ok = sel->index() == 3; jfui::setParamGesture (oct, -2.0f); ok = ok && sel->index() == 0; jfui::setParamGesture (oct, 0.0f); }
            check (ok, "the drum OCT selector shows -2..+2 at its five positions");
        }
        if (auto* dg = ed->drumDoorView()->drumGenView())
        {   // GENERATE on the DRUM door: ROLL writes a beat for the kit (the kick on step 1), right-click ROLL = the beat before
            auto pumpD = [&] { juce::AudioBuffer<float> b (2, 512); juce::MidiBuffer m; proc.processBlock (b, m); proc.runMessageWorkForTest(); for (int i = 0; i < 3; ++i) ed->tickForTest(); };
            auto hits = [&]
            {
                int n = 0; for (int t = 1; t <= 8; ++t) for (int st = 1; st <= 16; ++st) n += proc.apvts.getRawParameterValue ("drums.t" + juce::String (t) + ".s" + juce::String (st))->load() > 0.5f;
                return n;
            };
            dg->rollKey()->onClick(); pumpD();
            const int h1 = hits(); const bool kick = proc.apvts.getRawParameterValue ("drums.t1.s1")->load() > 0.5f;
            const auto w1 = proc.genWrites (1);
            dg->rollKey()->onClick(); pumpD();
            proc.genHistory (1, -1); pumpD();
            check (h1 >= 6 && kick && hits() == h1 && w1.startsWith ("BEAT") && w1.length() > 8, "DRUM ROLL: " + juce::String (h1) + " hits, kick on step 1, " + w1 + "; the beat before comes back (" + juce::String (hits()) + ")");
            if (dg->styleKey() != nullptr && dg->styleKey()->isVisible())
            {   // STYLE: a measured genre sets gen.drum_style, its tempo and its swing (owner 8 Dec)
                auto plainOf = [&] (const char* id) { auto* q = proc.apvts.getParameter (id); return q->convertFrom0to1 (q->getValue()); };
                dg->pickStyle (9); pumpD();   // boom bap
                const float st = plainOf ("gen.drum_style"), sw = plainOf ("drums.swing"), bpm = proc.tempoBpm();
                const auto shown = dg->styleKey()->text;
                dg->rollKey()->onClick(); pumpD();
                const auto w2 = proc.genWrites (1);
                dg->pickStyle (0); pumpD();
                proc.setUserBpm (120.0f); jfui::setParamGesture (proc.apvts.getParameter ("drums.swing"), 0.0f);
                check (juce::roundToInt (st) == 9 && std::abs (sw - 0.18f) < 0.005f && std::abs (bpm - 90.0f) < 0.01f && shown == "STYLE  BOOM BAP"
                           && w2.containsIgnoreCase ("boom bap") && dg->styleKey()->text == "STYLE  AUTO",
                       "STYLE boom bap: style " + juce::String (st) + ", swing " + juce::String (sw, 2) + ", " + juce::String (bpm, 1) + " BPM, key " + shown
                           + ", ROLL writes " + w2 + "; AUTO again");
            }
        }
        if (auto* lane = ed->drumDoorView()->drumLaneView())
        {   // 2.0 DRUM room: the edit lane edits one track's VEL / ROLL / NOTE / SLIDE; a press on a step key picks its track
            auto pv = [&] (const juce::String& id) { auto* q = proc.apvts.getParameter (id); return juce::roundToInt (q->convertFrom0to1 (q->getValue())); };
            auto ev = [&] (juce::Point<float> at, int clicks = 1)
            { return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, {}, 1.0f, 0, 0, 0, 0, lane, lane, juce::Time::getCurrentTime(), at, juce::Time::getCurrentTime(), clicks, false); };
            jfui::StepKey* k36 = nullptr;
            for (auto* c : ed->drumDoorView()->getChildren()) if (auto* sk = dynamic_cast<jfui::StepKey*> (c); sk != nullptr && sk->paramId() == "drums.t3.s6") k36 = sk;
            if (k36 != nullptr) { k36->mouseDown (ev ({ 1.0f, 1.0f })); k36->mouseDown (ev ({ 1.0f, 1.0f })); k36->mouseDown (ev ({ 1.0f, 1.0f })); }   // on, accent, off
            const bool picked = lane->track() == 2;
            auto top = [&] (int st) { return juce::Point<float> (lane->cellRect (st).getCentreX(), lane->cellRect (st).getY() + 2.0f); };
            auto mid = [&] (int st) { return lane->cellRect (st).getCentre(); };
            lane->setLane (jfui::DrumEditLane::vel);
            lane->mouseDown (ev (top (3))); lane->mouseDrag (ev (top (5))); lane->mouseUp (ev (top (5)));
            const int v4 = pv ("drums.t3.s4"), v5 = pv ("drums.t3.s5"), v6 = pv ("drums.t3.s6");
            lane->setLane (jfui::DrumEditLane::roll);
            lane->mouseDown (ev (top (3))); lane->mouseUp (ev (top (3)));
            const int r4 = pv ("drums.t3.s4.roll");
            lane->setLane (jfui::DrumEditLane::note);
            lane->mouseDown (ev (mid (3))); lane->mouseDrag (ev (mid (3) - juce::Point<float> (0.0f, 28.0f))); lane->mouseUp (ev (mid (3)));
            const int n4 = pv ("drums.t3.s4.note");
            lane->setLane (jfui::DrumEditLane::slide);
            lane->mouseDown (ev (mid (4))); lane->mouseUp (ev (mid (4)));
            const int s5 = pv ("drums.t3.s5.slide");
            lane->setLane (jfui::DrumEditLane::note);
            lane->mouseDoubleClick (ev (mid (3), 2));
            const int n4b = pv ("drums.t3.s4.note");
            for (int i = 0; i < 3; ++i) ed->tickForTest();
            snap (*ed, "front_drum_lane.png");
            for (auto id : { "drums.t3.s4", "drums.t3.s5", "drums.t3.s6", "drums.t3.s4.roll", "drums.t3.s5.slide" })
                if (auto* q = proc.apvts.getParameter (id)) { q->beginChangeGesture(); q->setValueNotifyingHost (q->getDefaultValue()); q->endChangeGesture(); }
            check (picked && v4 == 2 && v5 == 2 && v6 == 2 && r4 == 4 && n4 == 7 && s5 == 1 && n4b == 0,
                   "edit lane: a step key picks track " + juce::String (lane->track() + 1) + "; VEL drag paints accent on steps 4-6 (" + juce::String (v4) + juce::String (v5) + juce::String (v6)
                       + "), ROLL top = triplet (" + juce::String (r4) + "), NOTE drag 28 px up = +" + juce::String (n4) + ", SLIDE click on (" + juce::String (s5)
                       + "), double-click resets NOTE (" + juce::String (n4b) + ")");
        }
        snap (*ed, "front_drum.png");
        ed->labKey().onClick(); settle();
        check (ed->labDoorView() != nullptr && ed->labDoorView()->isVisible() && ! ed->seqDoorView()->isVisible(), "LAB opens its door and closes SEQ");
        check (ed->labDoorView()->locked() == ! jflab::Lab::kUnlockedByDefault && ! proc.labActive(),
               juce::String ("the Tuning Lab is ") + (jflab::Lab::kUnlockedByDefault ? "unlocked" : "locked") + " in this build and off until LAB ON");
        jflab::Lab::setUnlockedForTests (false);
        ed->labKey().onClick(); settle(); ed->labKey().onClick(); settle();
        snap (*ed, "front_lab_locked.png");
        // the same door unlocked, a learned-looking directional tuning in A and a chord held (a picture of what it shows)
        jflab::Lab::setUnlockedForTests (true);
        proc.setLabState ({}); settle();
        snap (*ed, "front_lab_off.png");
        texts (*ed, "LAB as a buyer first sees it (the Lab off)");
        {   // JUCE shortens a line that does not fit to "...": texts() sees nothing wrong in that
            juce::StringArray all, dots; for (auto& t : textwatch::textsOf (*ed)) { all.add (t.words); if (t.words.trim().endsWith ("...") || t.words.trim().endsWithChar (0x2026)) dots.add (t.words); }
            const auto page = all.joinIntoString (" ");
            check (dots.isEmpty() && page.contains ("Switch the Lab on") && page.contains ("hold two or more notes."), "LAB, WHAT SOUNDS says to its end what to do while the Lab is off (" + (dots.isEmpty() ? juce::String ("no line shortened") : "shortened: " + dots.joinIntoString (" | ")) + ")");
        }
        JingFangProcessor::LabState ls; ls.on = true;
        ls.a.name = "Learned line";
        ls.a.cents = { 180, 290, 500, 700, 830, 1000, 1200 };
        ls.a.fall = { 180, 270, 500, 700, 830, 1000, 1200 };
        ls.a.confidence = { 1, 0.9f, 0.8f, 0.9f, 1, 0.7f, 0.8f };
        proc.setLabState (ls);
        proc.uiNoteOn (60, -1, 0.8f); proc.uiNoteOn (64, -1, 0.8f); proc.uiNoteOn (67, -1, 0.8f);
        { juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer m; proc.processBlock (buf, m); }
        settle();
        check (proc.labSounding().size() == 3, "unlocked Lab reports the 3 sounding notes for the interval view (" + juce::String ((int) proc.labSounding().size()) + ")");
        snap (*ed, "front_lab_unlocked.png");
        texts (*ed, "LAB with a chord held");
        {   // WHAT SOUNDS is read to its end: the keys, the cents, the ratio, how far off it is, how fast it beats (22 Dec: the end of every line was cut off, 1.4.0 too)
            auto lines = [&] { juce::StringArray l; for (auto& t : textwatch::textsOf (*ed->labDoorView())) l.add (t.words); return l; };
            auto count = [] (const juce::StringArray& l, auto&& is) { int k = 0; for (auto& x : l) k += is (x) ? 1 : 0; return k; };
            auto beats = [] (const juce::String& x) { return x.startsWith ("beats ") && x.endsWith (" Hz"); };
            const auto l = lines(); juce::StringArray shown;
            for (auto& i : jflab::intervals (proc.labSounding()))
                for (auto x : { juce::String (i.cents, 1) + " ct", juce::String (i.ratio.p) + "/" + juce::String (i.ratio.q) }) if (! l.contains (x)) shown.add (x);
            check (shown.isEmpty() && count (l, beats) == 3 && l.contains ("C4 > E4") && l.contains ("C4 > G4") && l.contains ("E4 > G4"),
                   "WHAT SOUNDS, 3 notes: 3 intervals, each with its cents, ratio and beats to the end (" + juce::String (count (l, beats)) + " beats, missing: " + (shown.isEmpty() ? juce::String ("nothing") : shown.joinIntoString (", ")) + ")");
            for (int k : { 62, 65, 69, 71, 72 }) proc.uiNoteOn (k, -1, 0.8f);
            { juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer m; proc.processBlock (buf, m); }
            settle();
            const auto many = lines(); int more = 0;
            for (auto& x : many) if (x.startsWith ("and ") && x.endsWith (" more")) more = x.fromFirstOccurrenceOf ("and ", false, false).getIntValue();
            check (proc.labSounding().size() == 8 && more > 0 && count (many, beats) + more == 28, "WHAT SOUNDS, 8 notes: " + juce::String (count (many, beats)) + " intervals and '" + juce::String (more) + " more' of 28");
            texts (*ed, "LAB with 8 notes held");
            snap (*ed, "lab_eight_notes.png");
        }
        proc.uiAllNotesOff();
        { juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer m; proc.processBlock (buf, m); }
        {   // the Lab as a guide (owner 27 Dec 2026, "jing fang'a da aynısını uygula"): USSAK on, the keys keep piano pitch (B4 0.00 ct), an E minor and a
            // D chord from the MIDI input sound on the piano's pitches, C# is pale, the hover reads the comma, STEP from A bends to USSAK's B (-19 ct)
            auto st = proc.labState(); jflab::builtin::find ("ussak", st.a); st.on = true; st.morph = 0; proc.setLabState (st); settle();
            float worst = 0; int heard = 0;
            for (auto chord : { std::vector<int> { 64, 67, 71 }, std::vector<int> { 71, 67, 64 }, std::vector<int> { 62, 65, 69 } })
            {
                juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer m;
                for (int k : chord) m.addEvent (juce::MidiMessage::noteOn (1, k, (juce::uint8) 100), 0);
                proc.processBlock (buf, m);
                for (auto& [k, pitch] : proc.labSounding()) { worst = std::max (worst, std::abs (pitch - (float) k) * 100.0f); ++heard; }
                juce::MidiBuffer offs; for (int k : chord) offs.addEvent (juce::MidiMessage::noteOff (1, k), 0);
                proc.processBlock (buf, offs);
            }
            const int mask = proc.labKeyMask();
            const float up = proc.engineForTest().stepUp (69);
            const auto tip = ed->keyboardView().hoverText (ed->keyboardView().keyRect (1, 71).getCentre().toInt());
            snap (*ed, "lab_guide.png");
            check (proc.labActive() && heard == 9 && worst < 0.001f && mask != 0 && ((mask >> 1) & 1) == 0 && ((mask >> 11) & 1) == 1
                       && up > 1.7f && up < 1.9f && tip.contains ("it sits 19 ct lower"),
                   "the Lab as a guide: USSAK on, 3 chords " + juce::String (heard) + " notes, the furthest " + juce::String (worst, 3) + " ct off a piano; C# pale, B a note; STEP up from A "
                       + juce::String (up * 100.0f, 1) + " ct; hover: " + tip);
            st.on = false; proc.setLabState (st); settle();
        }
        proc.setLabState ({});
        // LEARN works on its own page (owner 19 Oct): while it listens no other page opens (keys, Esc), the page keys are dimmed;
        // when it is done the learned tuning plays (Lab on) and the keys work again
        {
            const auto wav = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("jf_learn_line.wav");
            {
                const double sr = 44100;
                const int notes[] = { 62, 64, 66, 67, 69, 67, 66, 64 };
                juce::AudioBuffer<float> b (1, (int) (sr * 0.4) * 8 * 4);
                for (int i = 0; i < b.getNumSamples(); ++i)
                {
                    const int n = notes[(i / (int) (sr * 0.4)) % 8];
                    b.setSample (0, i, 0.4f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * std::pow (2.0, (n - 69) / 12.0) * i / sr));
                }
                wav.deleteFile();
                if (auto os = std::unique_ptr<juce::OutputStream> (wav.createOutputStream()))
                {
                    juce::WavAudioFormat fmt;
                    if (auto* w = fmt.createWriterFor (os.get(), sr, 1, 24, {}, 0)) { os.release(); std::unique_ptr<juce::AudioFormatWriter> wr (w); wr->writeFromAudioSampleBuffer (b, 0, b.getNumSamples()); }
                }
            }
            ed->labDoorView()->loadFileForTest (wav, 0);                // what a drop or the LEARN chooser does
            ed->tickForTest();                                          // no message loop yet: LEARN is still listening
            const bool open = ed->labDoorView()->learnOpen();
            ed->seqKey().onClick(); ed->drumKey().onClick(); ed->patchKey().onClick(); ed->closeKey().onClick(); ed->labKey().onClick();
            ed->keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
            const bool stayed = ed->labDoorView()->isOpenOrOpening() && ! ed->seqDoorView()->isOpenOrOpening() && ! ed->drumDoorView()->isOpenOrOpening()
                             && ! ed->patchBay().isOpenOrOpening();
            const bool dimmed = ! ed->seqKey().isEnabled() && ed->seqKey().getAlpha() < 0.5f && ! ed->closeKey().isEnabled();
            texts (*ed, "LAB while LEARN is open");
            hoverLines (*ed->labDoorView(), "LEARN", (float) (double) jfui::panelLayout()["hover"][2]);
            check (open && stayed && dimmed, "while LEARN listens no other page opens (SEQ / DRUM / PATCH / CLOSE / LAB / Esc) and the page keys are dimmed");
            const auto t0 = juce::Time::getMillisecondCounter();
            while (ed->labDoorView()->learnOpen() && juce::Time::getMillisecondCounter() - t0 < 30000) juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
            ed->tickForTest();
            check (! ed->labDoorView()->learnOpen() && ed->labDoorView()->statusText().contains ("learned") && proc.labActive() && ed->seqKey().isEnabled()
                   && ed->seqKey().getAlpha() > 0.99f,
                   "after LEARN the learned tuning plays (Lab on) and the page keys work again (" + ed->labDoorView()->statusText() + ")");
            wav.deleteFile();
            proc.setLabState ({});
        }
        {   // LOAD's built-in list (what a pick in the menu does): card B gets the tuning, the Lab plays it
            ed->labDoorView()->loadBuiltinForTest (1, 2);
            settle();
            const auto& ls = proc.labState();
            check (ls.on && ls.b.name == jflab::builtin::entries()[2].name && ed->labDoorView()->statusText().contains (ls.b.name)
                   && ! proc.labFromPreset(),
                   "LOAD built-in: card B = " + juce::String (ls.b.name) + ", Lab on (" + ed->labDoorView()->statusText() + ")");
            snap (*ed, "lab_builtin.png");
            proc.setLabState ({});
        }
        jflab::Lab::setUnlockedForTests (jflab::Lab::kUnlockedByDefault);   // as shipped, for the editors made after this
        ed->labKey().onClick(); settle();
        check (! ed->labDoorView()->isVisible(), "LAB again rolls the door up");
        {   // the thin green rule stands under every title of every room (22 Dec: three of LAB's screens left no room for it)
            int titles = 0; juce::StringArray without;
            for (const char* room : { "seq", "lab", "drum", "patch" })
            {
                const auto& D = jfui::doorsLayout()[juce::Identifier (room)];
                juce::Image im (juce::Image::RGB, 1162, 575, true);
                { juce::Graphics g (im); jfui::drawModernRoom (g, room, im.getBounds().toFloat()); }
                auto rule = [&] (const juce::String& t, double x, double y)
                {   ++titles;
                    for (int dx : { 2, 11, 20 }) if (const auto c = im.getPixelAt ((int) x + dx, (int) y); c.getGreen() < 120 || c.getGreen() < 2 * c.getRed()) { without.addIfNotAlreadyThere (juce::String (room) + " " + t); break; }
                };
                for (auto& m : *D["modules"].getArray()) if (m["title"].toString().isNotEmpty()) rule (m["title"].toString(), (double) m["rect"][0] + 14.0, (double) m["rect"][1] + 30.0);
                for (auto& p : *D["prints"].getArray()) if ((bool) p["title"]) rule (p["text"].toString(), (double) p["x"], (double) p["y"] + 14.0);
            }
            check (titles == 14 && without.isEmpty(), "every title of SEQ, LAB, DRUM and PATCH has its green rule: " + juce::String (titles) + " titles, without: " + (without.isEmpty() ? juce::String ("none") : without.joinIntoString (", ")));
        }
    }

    // ---- no ghost of a door after it rolls up (18 Oct: buffering the whole panel left the PATCH door's image on the face)
    {
        auto settle = [&] { for (int i = 0; i < 40; ++i) ed->tickForTest(); pump(); };
        proc.loadPresetIndex (presetIndex (proc, "Init", "Init")); settle();
        const auto before = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        for (auto open : { std::function<void()> ([&] { ed->patchKey().onClick(); }), std::function<void()> ([&] { ed->seqKey().onClick(); }),
                           std::function<void()> ([&] { ed->drumKey().onClick(); }), std::function<void()> ([&] { ed->labKey().onClick(); }) })
        { open(); settle(); ed->closeKey().onClick(); settle(); }
        const auto after = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        int diff = 0;
        for (int y = 0; y < before.getHeight(); y += 2)
            for (int x = 0; x < before.getWidth(); x += 2)
            {
                const auto a = before.getPixelAt (x, y), b = after.getPixelAt (x, y);
                auto trace = [] (juce::Colour c) { return c.getGreen() > c.getRed() + 40 && c.getGreen() > c.getBlue() + 30; };
                if (trace (a) || trace (b)) continue;   // the screens' live traces move on their own
                if (std::abs (a.getRed() - b.getRed()) + std::abs (a.getGreen() - b.getGreen()) + std::abs (a.getBlue() - b.getBlue()) > 60) ++diff;
            }
        if (diff >= 200) { snapToFile (before, "ghost_before.png"); snapToFile (after, "ghost_after.png"); }
        check (diff < 200, "after opening and closing every door the panel looks as before (" + juce::String (diff) + " sampled pixels differ)");
    }

    // ---- SEQ: an instrument preset opens an empty grid, a Sequence preset opens its own pattern to edit (owner 18 Oct)
    {
        auto settle = [&] { for (int i = 0; i < 40; ++i) ed->tickForTest(); pump(); };
        auto stepsOn = [&] { int n = 0; for (int st = 1; st <= 16; ++st) n += proc.apvts.getRawParameterValue ("seq.s" + juce::String (st) + ".on")->load() > 0.5f; return n; };
        proc.loadPresetIndex (presetIndex (proc, "Pluck", "Saw Pluck")); settle();
        ed->seqKey().onClick(); settle();
        const int fromScratch = stepsOn();
        ed->closeKey().onClick(); settle();
        int seqIdx = -1;
        for (size_t i = 0; i < proc.presets().size(); ++i) if (proc.presets()[i].family.startsWith ("Sequence")) { seqIdx = (int) i; break; }
        proc.loadPresetIndex (seqIdx); settle();
        const int inPreset = stepsOn();
        ed->seqKey().onClick(); settle();
        const int editing = stepsOn();
        check (fromScratch == 0 && inPreset > 0 && editing == inPreset, "SEQ on an instrument: empty grid (" + juce::String (fromScratch) + " steps on); on a Sequence preset: its pattern ("
               + juce::String (editing) + " of " + juce::String (inPreset) + " steps kept)");
        ed->closeKey().onClick(); settle();
        proc.loadPresetIndex (presetIndex (proc, "Init", "Init")); settle();
    }

    // ---- every control on the doors answers a real click (owner 18 Oct: "buralardaki birçok buton tuş işlevsiz")
    {
        auto settle = [&] { for (int i = 0; i < 40; ++i) ed->tickForTest(); pump(); };
        auto click = [] (juce::Component& c, juce::Point<int> at, bool right = false)
        {
            auto src = juce::Desktop::getInstance().getMainMouseSource();
            const auto now = juce::Time::getCurrentTime();
            const juce::ModifierKeys mods (right ? juce::ModifierKeys::rightButtonModifier : juce::ModifierKeys::leftButtonModifier);
            juce::MouseEvent down (src, at.toFloat(), mods, juce::MouseInputSource::defaultPressure, 0, 0, 0, 0, &c, &c, now, at.toFloat(), now, 1, false);
            c.mouseDown (down);
            juce::MouseEvent up (src, at.toFloat(), mods.withoutMouseButtons(), juce::MouseInputSource::defaultPressure, 0, 0, 0, 0, &c, &c, now, at.toFloat(), now, 1, false);
            c.mouseUp (up);
        };
        struct Door { juce::String name; juce::Component* door; std::function<void()> open; };
        std::vector<Door> doors { { "SEQ", ed->seqDoorView(), [&] { ed->seqKey().onClick(); } },
                                  { "DRUM", ed->drumDoorView(), [&] { ed->drumKey().onClick(); } } };
        for (auto& d : doors)
        {
            d.open(); settle();
            juce::StringArray dead;
            int tried = 0;
            for (auto* c : d.door->getChildren())
            {
                if (auto* sw = dynamic_cast<jfui::BatSwitch*> (c))
                {
                    ++tried;
                    // a click anywhere on the switch (here: on the lever, the upper part, where the old rule did nothing) moves it
                    const int before = sw->position();
                    click (*sw, juce::Point<int> (sw->getWidth() / 2, 4));
                    if (sw->position() == before) dead.add ("switch " + (sw->parameter() != nullptr ? sw->parameter()->getParameterID() : sw->getTooltip()));
                    for (int i = 0; i < 2 && sw->position() != before; ++i) click (*sw, juce::Point<int> (sw->getWidth() / 2, 4));   // back to where it was
                }
                else if (auto* cs = dynamic_cast<jfui::ChickenSelector*> (c))
                {
                    ++tried;
                    const int before = cs->index();
                    click (*cs, cs->getLocalBounds().getCentre());
                    if (cs->index() == before) dead.add ("selector " + (cs->parameter() != nullptr ? cs->parameter()->getParameterID() : juce::String()));
                }
                else if (auto* sk = dynamic_cast<jfui::StepKey*> (c))
                {
                    ++tried;
                    const int before = sk->state();
                    click (*sk, sk->getLocalBounds().getCentre());
                    if (sk->state() == before) dead.add ("step key");
                    click (*sk, sk->getLocalBounds().getCentre(), true);   // right-click: off
                }
            }
            for (auto& n : dead) std::printf ("  dead on %s: %s\n", d.name.toRawUTF8(), n.toRawUTF8());
            check (tried > 0 && dead.isEmpty(), d.name + ": every switch, selector and step key answers a click (" + juce::String (tried) + " tried, "
                   + juce::String (dead.size()) + " dead)");
            ed->closeKey().onClick(); settle();
        }
    }

    // ---- the camera (owner 31 Oct: "kamera kontrol paneli"): the window shows a part of the panel, closer; the controls float
    //      over the panel outside the camera; the glide is the knobs' glide; FOLLOW frames the open door, else the touched module
    {
        auto& cam = ed->cameraForTest();
        auto& cp = ed->cameraPanelView();
        auto& key = ed->cameraKey();
        auto& panel = ed->panelView();
        const juce::Rectangle<int> window (0, 0, jfui::kW, jfui::kH);
        auto settle = [&] { int n = 0; while (cam.gliding() && n < 90) { ++n; ed->tickForTest(); } pump(); return n; };
        auto shownRect = [&] (juce::Rectangle<int> r) { return r.toFloat().transformedBy (panel.getTransform()); };   // where r is drawn in the window
        auto press = [] (juce::Component& c, juce::Point<float> at, bool up = true)
        {
            auto src = juce::Desktop::getInstance().getMainMouseSource();
            const auto now = juce::Time::getCurrentTime();
            const juce::ModifierKeys mods (juce::ModifierKeys::leftButtonModifier);
            c.mouseDown (juce::MouseEvent (src, at, mods, juce::MouseInputSource::defaultPressure, 0, 0, 0, 0, &c, &c, now, at, now, 1, false));
            if (up) c.mouseUp (juce::MouseEvent (src, at, mods.withoutMouseButtons(), juce::MouseInputSource::defaultPressure, 0, 0, 0, 0, &c, &c, now, at, now, 1, false));
        };
        check (! cp.isVisible() && cam.isWhole() && panel.getTransform().isIdentity(), "camera: at the start the controls are hidden, the view is the whole panel, the panel's transform is the identity");
        key.onClick(); pump();
        check (cp.isVisible() && key.isOn() && window.contains (cp.getBounds()) && cp.getParentComponent() == ed.get(),
               "CAMERA shows the controls inside the window, outside the panel (" + cp.getBounds().toString() + ")");
        snap (*ed, "front_camera.png");
        // a click on OSC 1 on the map: the camera glides there, as close as it may (4 x), and OSC 1 fills the window
        juce::Rectangle<int> osc1, filter;
        for (auto& s : ed->sectionsForTest()) { if (s.first == "OSC 1") osc1 = s.second; if (s.first == "FILTER") filter = s.second; }
        press (cp, cp.toMap (osc1.getCentre().toFloat()));
        check (cam.gliding() && cam.mode() == jfui::Camera::Mode::free && cam.targetZoom() > 3.5f && cam.targetZoom() <= 4.0001f,
               "a click on OSC 1 on the map: the camera starts gliding to zoom " + juce::String (cam.targetZoom(), 2) + " (OSC 1 with its air, under the 4 x ceiling)");
        const int n1 = settle();
        check (n1 >= 6 && n1 <= 20, "the glide settles in " + juce::String (n1) + " ticks (0.2 .. 0.67 s)");
        check (window.toFloat().contains (shownRect (osc1)) && shownRect (osc1).getWidth() > 0.6f * (float) jfui::kW,
               "OSC 1 is drawn inside the window at " + juce::String (shownRect (osc1).getWidth() / (float) osc1.getWidth(), 2) + " x (" + shownRect (osc1).toNearestInt().toString() + ")");
        check (cp.getTransform().isIdentity() && window.contains (cp.getBounds()), "the controls did not move or zoom with the camera");
        snap (*ed, "front_camera_osc1.png");
        {   // a frame at this zoom is drawn through the clip, not by scaling the whole 2x render up: it must stay cheap
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            for (int i = 0; i < 5; ++i) ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
            const double ms = (juce::Time::getMillisecondCounterHiRes() - t0) / 5.0;
            check (ms < 150.0, "a frame at " + juce::String (cam.zoom(), 2) + " x paints in " + juce::String (ms, 1) + " ms (whole-panel frame measured below)");
            jfui::setFastDraw (true);
            const double t1 = juce::Time::getMillisecondCounterHiRes();
            for (int i = 0; i < 5; ++i) ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
            const double msFast = (juce::Time::getMillisecondCounterHiRes() - t1) / 5.0;
            jfui::setFastDraw (false);
            check (msFast < 150.0, "a frame while the camera glides (nothing cached) paints in " + juce::String (msFast, 1) + " ms");
        }
        // wheel on the map: further away around the point under the cursor, never past the panel's edge
        {
            const auto before = cam.targetZoom();
            cp.mouseWheelMove (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), cp.toMap (osc1.getCentre().toFloat()), {}, 1.0f, 0, 0, 0, 0, &cp, &cp,
                                                 juce::Time::getCurrentTime(), cp.toMap (osc1.getCentre().toFloat()), juce::Time::getCurrentTime(), 0, false),
                               juce::MouseWheelDetails { 0.0f, -1.0f, false, false, false });
            settle();
            check (cam.zoom() < before - 0.3f && window.toFloat().contains (cam.view()) && cam.view().getX() >= -0.01f && cam.view().getY() >= -0.01f,
                   "the wheel zooms out (" + juce::String (before, 2) + " -> " + juce::String (cam.zoom(), 2) + ") and the view stays on the panel");
        }
        // FOLLOW: the SEQ door opens, the camera frames the door; the door closes, the view goes back to the whole panel
        cp.followKey().onClick();
        ed->openDoorForTest (2);
        for (int i = 0; i < 40; ++i) ed->tickForTest();
        settle();
        const auto doorR = ed->openDoorRect();
        check (cam.mode() == jfui::Camera::Mode::follow && ! doorR.isEmpty() && window.toFloat().contains (shownRect (doorR)) && cam.zoom() > 1.1f,
               "FOLLOW with the SEQ door open frames the door at " + juce::String (cam.zoom(), 2) + " x");
        snap (*ed, "front_camera_seq.png");
        ed->openDoorForTest (0);
        for (int i = 0; i < 40; ++i) ed->tickForTest();
        settle();
        check (cam.view() == juce::Rectangle<float> (0, 0, (float) jfui::kW, (float) jfui::kH), "the door closed: FOLLOW shows the whole panel again");
        // FOLLOW: a press on the FILTER module (what the panel's mouse watcher reports) frames FILTER
        ed->touchAt (filter.getCentre());
        for (int i = 0; i < 3; ++i) ed->tickForTest();
        settle();
        check (window.toFloat().contains (shownRect (filter)) && shownRect (filter).getWidth() > 0.6f * (float) jfui::kW, "FOLLOW: a press on FILTER frames FILTER (" + juce::String (cam.zoom(), 2) + " x)");
        // WHOLE glides back; the panel's transform is the identity again
        cp.wholeKey().onClick();
        const int n2 = settle();
        check (n2 >= 6 && n2 <= 20 && cam.isWhole() && panel.getTransform().isIdentity(), "WHOLE: back to the whole panel in " + juce::String (n2) + " ticks, identity transform");
        // - / + step the zoom; x hides the controls but keeps the view, and CAMERA stays lit
        cp.inKey().onClick(); cp.inKey().onClick(); settle();
        const auto zoomed = cam.view();
        check (std::abs (cam.zoom() - 1.5625f) < 0.01f, "+ twice: 1.25 x 1.25 = " + juce::String (cam.zoom(), 3) + " x");
        cp.outKey().onClick(); settle();
        check (std::abs (cam.zoom() - 1.25f) < 0.01f, "- once: " + juce::String (cam.zoom(), 3) + " x");
        cp.inKey().onClick(); settle();
        cp.closeKey().onClick(); pump();
        check (! cp.isVisible() && key.isOn() && cam.view() == zoomed && ! panel.getTransform().isIdentity(), "x hides the controls, the view stays, CAMERA stays lit");
        // the controls can be dragged by their title, never past the window's edge
        key.onClick(); pump();
        {
            auto src = juce::Desktop::getInstance().getMainMouseSource();
            const auto now = juce::Time::getCurrentTime();
            const juce::Point<float> a (40.0f, 10.0f), b (40.0f + 5000.0f, 10.0f + 5000.0f);
            const juce::ModifierKeys mods (juce::ModifierKeys::leftButtonModifier);
            cp.mouseDown (juce::MouseEvent (src, a, mods, 1.0f, 0, 0, 0, 0, &cp, &cp, now, a, now, 1, false));
            cp.mouseDrag (juce::MouseEvent (src, b, mods, 1.0f, 0, 0, 0, 0, &cp, &cp, now, a, now, 1, true));
            cp.mouseUp (juce::MouseEvent (src, b, mods.withoutMouseButtons(), 1.0f, 0, 0, 0, 0, &cp, &cp, now, a, now, 1, true));
            pump();
            check (window.contains (cp.getBounds()) && cp.getRight() == jfui::kW && cp.getBottom() == jfui::kH, "dragged far past the corner, the controls stop at the window's edge (" + cp.getBounds().toString() + ")");
            cp.setTopLeftPosition (jfui::kW - jfui::CameraPanel::kPanelW - 6, 14);
        }
        // back to the start for the pictures below
        cp.wholeKey().onClick(); settle();
        cp.closeKey().onClick(); pump();
        check (! cp.isVisible() && ! key.isOn() && panel.getTransform().isIdentity(), "camera: whole and hidden again");
        {
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            for (int i = 0; i < 5; ++i) ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
            std::printf ("  whole-panel frame: %.1f ms\n", (juce::Time::getMillisecondCounterHiRes() - t0) / 5.0);
        }

        // ---- variations (31 Oct, second pass)
        // the mouse finds the controls under the camera: at 3.9 x the window's centre lands on OSC 1's parts
        press (cp, cp.toMap (osc1.getCentre().toFloat())); settle();
        {
            auto* level = ed->knob ("osc1.level");
            const auto where = level->getBounds().getCentre().toFloat().transformedBy (panel.getTransform()).toInt();   // the knob's centre in the window
            auto* c = ed->getComponentAt (where);
            check (level != nullptr && c == level && ed->getLocalBounds().contains (where),
                   "under the camera the mouse finds OSC 1's LEVEL knob at its drawn place " + where.toString() + " (hit: " + juce::String (c != nullptr ? typeid (*c).name() : "nothing") + ")");
        }
        // the window at 70 % and 160 %: the framed module still fills the window, the controls scale with the window only
        for (float sc : { 0.7f, 1.6f })
        {
            ed->setSize (juce::roundToInt (jfui::kW * sc), juce::roundToInt (jfui::kH * sc)); pump();
            const auto win = ed->getLocalBounds().toFloat();
            const auto r = shownRect (osc1);
            const auto cpScale = cp.getTransform().getScaleFactor();
            check (win.contains (r) && r.getWidth() > 0.6f * win.getWidth() && std::abs (cpScale - sc) < 0.01f && window.contains (cp.getBounds()),
                   "window at " + juce::String (juce::roundToInt (sc * 100)) + " %: OSC 1 fills " + juce::String (r.getWidth() / win.getWidth() * 100.0f, 0) + " % of the width, controls at scale " + juce::String (cpScale, 2));
        }
        ed->setSize (jfui::kW, jfui::kH); pump();
        // "?" while the camera is close: the help lays its popovers out on the whole panel, so the camera goes back to the whole first
        ed->helpKey().onClick(); settle(); pump();
        check (ed->helpOverlay().isOpen() && cam.isWhole() && panel.getTransform().isIdentity(), "? under the camera: help opens on the whole panel (identity transform)");
        ed->helpOverlay().close(); pump();
        // FOLLOW defers to the release: a knob held on FILTER does not move the camera until it is let go; a glide in progress waits too
        cp.followKey().onClick(); cp.wholeKey().onClick(); cp.followKey().onClick(); settle();
        {
            auto* k = ed->knob ("filter.cutoff");
            check (k != nullptr, "filter.cutoff knob exists");
            auto src = juce::Desktop::getInstance().getMainMouseSource();
            const auto now = juce::Time::getCurrentTime();
            const auto at = k->getLocalBounds().getCentre().toFloat();
            const juce::ModifierKeys mods (juce::ModifierKeys::leftButtonModifier);
            juce::MouseEvent down (src, at, mods, 1.0f, 0, 0, 0, 0, k, k, now, at, now, 1, false), up (src, at, mods.withoutMouseButtons(), 1.0f, 0, 0, 0, 0, k, k, now, at, now, 1, false);
            const auto before = cam.view();
            ed->touchWatcherForTest().mouseDown (down);
            for (int i = 0; i < 10; ++i) ed->tickForTest();
            const bool heldStill = ed->touchHeldForTest() && cam.view() == before;
            ed->touchWatcherForTest().mouseUp (up);
            for (int i = 0; i < 3; ++i) ed->tickForTest();
            const bool movesAfter = cam.gliding() || cam.view() != before;
            settle();
            check (heldStill && movesAfter && window.toFloat().contains (shownRect (filter)) && shownRect (filter).getWidth() > 0.6f * (float) jfui::kW,
                   "FOLLOW: a held knob on FILTER keeps the camera still; on the release it frames FILTER (" + juce::String (cam.zoom(), 2) + " x)");
            // a glide already running stops under a held knob and goes on after the release
            cp.wholeKey().onClick(); ed->tickForTest(); ed->tickForTest();
            const auto mid = cam.view();
            ed->touchWatcherForTest().mouseDown (down);
            for (int i = 0; i < 10; ++i) ed->tickForTest();
            const bool froze = cam.view() == mid && cam.gliding();
            ed->touchWatcherForTest().mouseUp (up);
            settle();
            check (froze && cam.isWhole(), "a glide in progress freezes under a held knob and finishes after the release");
        }
        // the window closes and opens again (a DAW does this): the view, the mode and the controls come back as they were
        {
            cp.followKey().onClick();                            // FOLLOW off -> free
            if (! cp.isVisible()) key.onClick();                 // the controls showing (x hid them above)
            press (cp, cp.toMap (osc1.getCentre().toFloat())); settle();
            cp.setTopLeftPosition (300, 400);
            const auto view = cam.view(); const auto mode = cam.mode(); const auto pos = cp.getPosition();
            ed = nullptr;
            ed.reset (static_cast<JingFangEditor*> (proc.createEditor()));
            ed->setSize (jfui::kW, jfui::kH); ed->setVisible (true); pump();
            auto& cam2 = ed->cameraForTest(); auto& cp2 = ed->cameraPanelView();
            const bool sameView = std::abs (cam2.view().getX() - view.getX()) < 0.01f && std::abs (cam2.view().getY() - view.getY()) < 0.01f && std::abs (cam2.view().getWidth() - view.getWidth()) < 0.01f;
            check (sameView && cam2.mode() == mode && cp2.isVisible() && cp2.getPosition() == pos && ! ed->panelView().getTransform().isIdentity(),
                   "a new editor window keeps the camera: view " + cam2.view().toString() + " (was " + view.toString() + ", same " + juce::String ((int) sameView) + "), mode " + juce::String ((int) cam2.mode()) + " (was " + juce::String ((int) mode)
                   + "), controls " + (cp2.isVisible() ? "shown" : "hidden") + " at " + cp2.getPosition().toString() + ", transform identity " + juce::String ((int) ed->panelView().getTransform().isIdentity()));
            cp2.wholeKey().onClick();
            while (cam2.gliding()) ed->tickForTest();
            cp2.closeKey().onClick(); cp2.setTopLeftPosition (jfui::kW - jfui::CameraPanel::kPanelW - 6, 14); pump();
            check (! cp2.isVisible() && cam2.isWhole() && ed->panelView().getTransform().isIdentity(), "camera: whole and hidden again (new window)");
        }
    }

    // ---- 2.0: the SCORE door and REC's red key; then every page: its texts as drawn, the hover line of every control, what CLOSE covers
    {
        auto settle = [&] { for (int i = 0; i < 40; ++i) ed->tickForTest(); pump(); };
        juce::AudioBuffer<float> buf (2, 512);
        auto blocks = [&] (int n) { juce::MidiBuffer m; for (int i = 0; i < n; ++i) proc.processBlock (buf, m); };
        auto key = [&] (int k)
        {
            juce::MidiBuffer on; on.addEvent (juce::MidiMessage::noteOn (1, k, (juce::uint8) 96), 0); proc.processBlock (buf, on); blocks (18);
            juce::MidiBuffer off; off.addEvent (juce::MidiMessage::noteOff (1, k), 0); proc.processBlock (buf, off); blocks (3);
        };
        const juce::Colour red (0xffE0241A);
        const juce::Rectangle<int> area (208, 249, 1162, 575);     // where every door rolls down
        auto* room = ed->scoreRoomView();
        proc.loadPresetIndex (presetIndex (proc, "Pad", "Warm Pad")); settle();
        ed->seqKey().onClick(); settle();
        const bool seqOpen = ed->seqDoorView()->isVisible();
        ed->scoreKey().onClick(); settle();
        check (seqOpen && room != nullptr && room->isVisible() && ! ed->seqDoorView()->isVisible() && ed->openDoorRect() == area && room->getBounds() == area && ed->scoreKey().isOn() && ed->scoreKey().lit == jfui::kLed
                   && ed->closeKey().isVisible() && ed->closeKey().getBounds().getCentre().getDistanceFrom ({ area.getCentreX(), area.getBottom() - 1 }) <= 1,
               "SCORE opens its door where the others open and closes SEQ; its key is lit green, CLOSE sits on the door's edge");
        room->press ("REC"); settle();
        const bool redOpen = ed->scoreKey().lit == red && ed->scoreKey().isOn();
        for (int k : { 69, 71, 72, 74, 76, 74, 72, 71, 69 }) key (k);
        settle();
        const auto* take = room->piece (svlscore::feed::Kind::live);
        check (redOpen && take != nullptr && take->numNotes == 9, "REC: the SCORE key is red, nine keys played are nine notes on the staff (" + juce::String (take != nullptr ? take->numNotes : 0) + ")");
        snap (*ed, "front_score.png");
        snap (*ed, "front_score_200.png", 2.0f);
        ed->closeKey().onClick(); settle();
        const bool redClosed = ! room->isVisible() && ed->scoreKey().lit == red && ed->scoreKey().isOn();
        snap (*ed, "front_rec_on.png");
        ed->scoreKey().onClick(); settle(); room->press ("REC"); ed->scoreKey().onClick(); settle();
        check (redClosed && ! proc.scoreArmed() && ! ed->scoreKey().isOn() && ed->scoreKey().lit == jfui::kLed && proc.scoreLive.snapshot (proc.scoreNowBeat(), 120).notes.size() == 9,
               "the door closed while REC is on: the key on the front stays red; REC off: dark again, the take is kept");

        {   // the preset list and SAVE's windows in the front's look (owner 22 Dec: "yalnız preset listesi ve save penceresi grafit olsun"): the
            // product's own windows, the list opened inside the panel instead of over the desktop so that nothing flashes on the screen
            juce::MemoryBlock kept; proc.getStateInformation (kept);
            proc.loadPresetIndex (presetIndex (proc, "Pad", "Warm Pad")); settle();
            struct Seen { bool corners = false; int shots = 0; juce::StringArray faces, words, wrong; } list, save;
            save.corners = true;                                    // in a list the lit row may reach into a corner
            auto look = [&] (juce::Component& c, const juce::String& file, Seen& into)
            {
                for (auto& t : textwatch::textsOf (c)) { into.words.add (t.words); into.faces.addIfNotAlreadyThere (t.face); if (t.cut || t.words.trim().endsWithChar (0x2026)) into.wrong.add (file + ": cut " + t.words); }
                const auto im = c.createComponentSnapshot (c.getLocalBounds(), true, 2.0f); snapToFile (im, file); ++into.shots;
                // its ground is the panel's graphite, its edge one even line all round, corners included (JUCE's box leaves light specks there)
                const int w = im.getWidth(), h = im.getHeight(); int odd = 0, bluish = 0, ground = 0;
                for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x)
                {
                    const auto px = im.getPixelAt (x, y); const int e = juce::jmin (juce::jmin (x, y), juce::jmin (w - 1 - x, h - 1 - y));
                    if (px.getAlpha() != 255 || (e < 2 && px != jfui::Modern::lineHi) || (into.corners && juce::jmin (x, w - 1 - x) < 12 && juce::jmin (y, h - 1 - y) < 12 && e >= 2 && px != jfui::Modern::panel)) ++odd;
                    if (px.getBlue() > px.getRed() + 4) ++bluish;
                    if (px == jfui::Modern::panel) ++ground;
                }
                if (odd > 0) into.wrong.add (file + ": " + juce::String (odd) + " odd pixels on the edge");
                if (bluish > 0) into.wrong.add (file + ": " + juce::String (bluish) + " bluish pixels");
                if (ground < w * h / 3) into.wrong.add (file + ": ground " + im.getPixelAt (w / 2, 8).toString());
            };
            auto openList = [&] (juce::PopupMenu m, juce::Rectangle<int> under, const juce::String& name)
            {
                const int before = ed->getNumChildComponents();
                auto newest = [&] { return ed->getNumChildComponents() > before ? ed->getChildComponent (ed->getNumChildComponents() - 1) : nullptr; };
                m.showMenuAsync (juce::PopupMenu::Options().withParentComponent (ed.get()).withTargetScreenArea (ed->localAreaToGlobal (under)), [] (int) {});
                for (int i = 0; i <= proc.categories().indexOf ("Pads"); ++i) if (auto* c = newest()) c->keyPressed (juce::KeyPress (juce::KeyPress::downKey));
                for (int i = 0; i < 2; ++i) if (auto* c = newest()) c->keyPressed (juce::KeyPress (juce::KeyPress::rightKey));
                const int n = ed->getNumChildComponents() - before;
                snap (*ed, "front_" + name + ".png");
                for (int i = 0; i < n; ++i) look (*ed->getChildComponent (before + i), name + "_" + juce::String (i + 1) + ".png", list);
                juce::PopupMenu::dismissAllActiveMenus(); pump();
                return n;
            };
            const int cols = openList (ed->presetListForTest(), { 629, 36, 320, 50 }, "preset_list"), slotCols = openList (ed->slotListForTest (0), { 362, 110, 61, 58 }, "slot_list");
            auto report = [] (const Seen& s) { return juce::String (s.shots) + " windows, " + juce::String (s.words.size()) + " texts, font " + s.faces.joinIntoString (" + ") + (s.wrong.isEmpty() ? juce::String (", nothing odd") : "; " + s.wrong.joinIntoString (" | ")); };
            const auto listWords = list.words.joinIntoString (" | ");
            check (cols == 3 && slotCols == 3 && listWords.contains ("Warm Pad") && listWords.contains ("Strings") && listWords.contains ("Sequences"), "the preset list and a slot's list open: categories, families, presets (" + juce::String (cols) + " and " + juce::String (slotCols) + " columns)");
            check (list.faces == juce::StringArray { "TeX Gyre Heros" } && list.wrong.isEmpty(), "the preset list is graphite and in the embedded font: " + report (list));
            {   // FARABI is another product: its ten instruments stand under Wind, Bowed and Plucked, its name is nowhere on the panel or in SAVE (22 Dec)
                JingFangProcessor fp; fp.prepareToPlay (48000.0, 512);
                std::unique_ptr<juce::AudioProcessorEditor> made (fp.createEditor());
                auto* fe = dynamic_cast<JingFangEditor*> (made.get());
                juce::StringArray under, odd; int tried = 0;
                for (int i = 0; fe != nullptr && i < (int) fp.presets().size(); ++i)
                {
                    const auto e = fp.presets()[(size_t) i];
                    if (e.family != "FARABI") continue;
                    fp.loadPresetIndex (i); ++tried;
                    juce::String drawn; for (auto& t : textwatch::textsOf (*fe)) drawn << t.words;
                    auto w = fe->saveDialogForTest ({});
                    const auto family = w->getTextEditorContents ("family"), name = w->getTextEditorContents ("name");
                    if (drawn.containsIgnoreCase ("farabi") || ! drawn.contains (e.group.toUpperCase()) || family != e.group || name != e.name + " 2") odd.add (e.name + " (" + family + "/" + name + ")");
                    under.addIfNotAlreadyThere (e.group);
                }
                check (tried == 10 && odd.isEmpty(), "the ten world instruments stand under " + under.joinIntoString (", ") + " on the panel and in SAVE, no other product's name" + (odd.isEmpty() ? juce::String() : ": " + odd.joinIntoString (", ")));
            }
            { auto w = ed->saveDialogForTest ("My Pad"); look (*w, "save_window.png", save); }
            { auto w = ed->replaceDialogForTest ("Pad", "My Pad"); look (*w, "save_replace.png", save); }
            const auto saveWords = save.words.joinIntoString (" | ");
            check (saveWords.contains ("Save preset") && saveWords.contains ("Family") && saveWords.contains ("My Pad") && saveWords.contains ("Cancel") && saveWords.contains ("Replace"), "SAVE's window and its question before replacing: title, both fields, both keys");
            check (save.faces == juce::StringArray { "TeX Gyre Heros" } && save.wrong.isEmpty(), "SAVE is graphite and in the embedded font: " + report (save));

            // the rest of the device's lists and windows in the same look (lead 22 Dec: the whole device speaks it): "Delete preset?", a drum
            // track's sounds, STYLE, Lab LOAD, an oscillator's type; and the Lab's question before it replaces a tuning's files
            Seen more, ask; ask.corners = true;
            auto openOne = [&] (juce::PopupMenu m, juce::Rectangle<int> under, const juce::String& name, int downs, int rights)
            {
                const int before = ed->getNumChildComponents();
                auto newest = [&] { return ed->getNumChildComponents() > before ? ed->getChildComponent (ed->getNumChildComponents() - 1) : nullptr; };
                m.showMenuAsync (juce::PopupMenu::Options().withParentComponent (ed.get()).withTargetScreenArea (ed->localAreaToGlobal (under)), [] (int) {});
                for (int i = 0; i < downs; ++i) if (auto* c = newest()) c->keyPressed (juce::KeyPress (juce::KeyPress::downKey));
                for (int i = 0; i < rights; ++i) if (auto* c = newest()) c->keyPressed (juce::KeyPress (juce::KeyPress::rightKey));
                const int n = ed->getNumChildComponents() - before;
                for (int i = 0; i < n; ++i) look (*ed->getChildComponent (before + i), name + "_" + juce::String (i + 1) + ".png", more);
                juce::PopupMenu::dismissAllActiveMenus(); pump();
                return n;
            };
            std::function<juce::Component* (juce::Component&, std::function<bool (juce::Component&)>)> find = [&] (juce::Component& in, std::function<bool (juce::Component&)> is) -> juce::Component*
            {
                for (auto* c : in.getChildren()) { if (is (*c)) return c; if (auto* f = find (*c, is)) return f; }
                return nullptr;
            };
            int menus = 0, wanted = 0;
            if (auto* d = ed->drumDoorView())
            {
                if (auto* tp = dynamic_cast<jfui::AnalogDoor::TrackPicker*> (find (*d, [] (juce::Component& c) { return dynamic_cast<jfui::AnalogDoor::TrackPicker*> (&c) != nullptr; })))
                    { ++wanted; menus += openOne (tp->list(), { 400, 300, 120, 22 }, "drum_sounds", 1, 1) == 2; }
                if (auto* g = d->drumGenView()) { ++wanted; menus += openOne (g->styleList(), { 632, 300, 128, 22 }, "style_list", 0, 0) == 1; }
            }
            if (auto* lab = ed->labDoorView()) { ++wanted; menus += openOne (lab->loadList (0), { 300, 300, 80, 22 }, "lab_load", 0, 0) == 1; }
            if (auto* st = dynamic_cast<jfui::TypeStepper*> (find (*ed, [] (juce::Component& c) { auto* t = dynamic_cast<jfui::TypeStepper*> (&c); return t != nullptr && t->parameter() != nullptr && t->parameter()->paramID == "osc1.type"; })))
                { ++wanted; menus += openOne (st->list(), { 300, 400, 120, 22 }, "osc_type_list", 0, 0) == 1; }
            { auto w = ed->deleteDialogForTest ("Warm Pad", true); look (*w, "delete_question.png", ask); }
            { auto w = ed->deleteDialogForTest ("My Pad", false); look (*w, "delete_question_own.png", ask); }
            if (auto* lab = ed->labDoorView()) { auto w = lab->replaceQuestion(); look (*w, "lab_replace.png", ask); }
            const auto moreWords = more.words.joinIntoString (" | "), askWords = ask.words.joinIntoString (" | ");
            check (wanted == 4 && menus == 4 && moreWords.contains ("From a file") && moreWords.contains ("GENRES") && moreWords.contains ("SAW"),
                   "drum sounds, STYLE, Lab LOAD and an oscillator's type open (" + juce::String (menus) + " of " + juce::String (wanted) + ")"
                   + (moreWords.contains ("From a file") && moreWords.contains ("GENRES") && moreWords.contains ("SAW") ? juce::String() : "; words: " + moreWords.substring (0, 600)));
            check (more.faces == juce::StringArray { "TeX Gyre Heros" } && more.wrong.isEmpty(), "the other lists are graphite and in the embedded font: " + report (more));
            check (askWords.contains ("Delete \"Warm Pad\"?") && askWords.contains ("bin") && askWords.contains ("Replace the files beside it?") && ask.shots == 3,
                   "\"Delete preset?\" (factory and own) and the Lab's replace question: title, text, keys"
                   + (askWords.contains ("Delete \"Warm Pad\"?") && askWords.contains ("bin") && askWords.contains ("Replace the files beside it?") && ask.shots == 3 ? juce::String() : "; " + juce::String (ask.shots) + " windows, words: " + askWords.substring (0, 600)));
            check (ask.faces == juce::StringArray { "TeX Gyre Heros" } && ask.wrong.isEmpty(), "the questions are graphite and in the embedded font: " + report (ask));
            proc.setStateInformation (kept.getData(), (int) kept.getSize()); settle();
        }

        // two cables, so PATCH shows what it shows in use
        for (auto [id, v] : { std::pair<const char*, float> { "mod1.source", 1.0f }, { "mod1.destination", 11.0f }, { "mod1.amount", 0.4f }, { "mod2.source", 4.0f }, { "mod2.destination", 14.0f }, { "mod2.amount", -0.3f } })
            jfui::setParamGesture (proc.apvts.getParameter (id), v);
        blocks (2); settle();
        const float place = (float) (double) jfui::panelLayout()["hover"][2];
        texts (*ed, "the front");
        hoverLines (ed->panelView(), "FRONT", place);
        struct Page { int which; const char* name; juce::Component* door; };
        juce::StringArray underClose;
        for (auto& p : { Page { 1, "PATCH", &ed->patchBay() }, { 2, "SEQ", ed->seqDoorView() }, { 3, "LAB", ed->labDoorView() }, { 4, "DRUM", ed->drumDoorView() }, { 5, "FX", ed->fxDoorView() }, { 6, "SCORE", room } })
        {
            ed->openDoorForTest (p.which); settle();
            texts (*ed, juce::String (p.name));
            hoverLines (*p.door, p.name, place);
            const auto close = (ed->closeKey().getBounds() - p.door->getPosition()).toFloat();
            for (auto& x : textwatch::textsOf (*p.door)) if (x.box.intersects (close)) underClose.add (juce::String (p.name) + " '" + x.words + "'");
            for (auto* c : p.door->getChildren()) if (c->isVisible() && c->getNumChildComponents() == 0 && c->getBounds().toFloat().intersects (close)) underClose.add (juce::String (p.name) + " " + c->getBounds().toString());
        }
        ed->openDoorForTest (0); settle();
        for (auto& u : underClose) std::printf ("  under CLOSE: %s\n", u.toRawUTF8());
        check (underClose.isEmpty(), "CLOSE covers nothing on any page (" + juce::String (underClose.size()) + ")");
        ed->cameraKey().onClick(); settle();
        texts (*ed, "the front with the camera's controls");
        hoverLines (ed->cameraPanelView(), "CAMERA", place);
        ed->cameraKey().onClick(); settle();
        gHoverLines.sort (false);
        gOut.getChildFile ("hover_lines.txt").replaceWithText (gHoverLines.joinIntoString ("\n") + "\n");

        // the line itself: the value follows, it goes away, nothing floats and the window keeps its size
        auto& h = ed->hoverView();
        auto* k = ed->knob ("filter.cutoff");
        const auto window = ed->getBounds();
        jfui::setParamGesture (k->parameter(), 2000.0f);         // Warm Pad's own cutoff is 750 Hz: start somewhere else
        ed->pointForTest (nullptr); ed->tickForTest();
        const bool gone = ! h.isVisible();
        ed->pointForTest (k, k->getLocalBounds().getCentre());
        const auto first = h.shown();
        jfui::setParamGesture (k->parameter(), 750.0f); ed->tickForTest();
        const auto then = h.shown();
        check (gone && h.isVisible() && first.head == "CUTOFF  2.00 kHz" && then.head == "CUTOFF  750 Hz" && then.text == "the filter's corner: turn it down for a darker sound",
               "hover: CUTOFF's line says its value and follows it (" + first.head + " -> " + then.head + ": " + then.text + ")");
        int under = 0;
        for (auto* c : ed->panelView().getChildren()) if (c != &h && c != &ed->helpOverlay() && c->getComponentID() != "dragon" && c->isVisible() && c->getBounds().intersects (h.getBounds().reduced (jfui::HoverLine::kShadow))) ++under;
        snap (*ed, "front_hover_200.png", 2.0f);
        int floating = 0;
        std::function<void (juce::Component&)> look = [&] (juce::Component& c) { if (dynamic_cast<juce::TooltipWindow*> (&c) != nullptr) ++floating; for (auto* x : c.getChildren()) look (*x); };
        look (*ed);
        for (int i = 0; i < juce::Desktop::getInstance().getNumComponents(); ++i) look (*juce::Desktop::getInstance().getComponent (i));
        ed->pointForTest (nullptr); ed->tickForTest();
        check (under == 0 && floating == 0 && ! h.isVisible() && ed->getBounds() == window && h.getX() < 220 && h.getBottom() > jfui::kH - 40,
               "hover: at the panel's bottom left " + h.getBounds().toString() + ", over no control (" + juce::String (under) + "), no floating tooltip window (" + juce::String (floating) + "), gone with the pointer, the window's size unchanged");
        proc.loadPresetIndex (presetIndex (proc, "Init", "Init")); settle();
    }

    // ---- the layout, for the Blender scene (tools/blender/)
    {
        const auto f = gOut.getChildFile ("layout.json");
        f.replaceWithText (ed->layoutJson());
        const auto masks = jfui::dragonMasksScaled (2.0f);
        for (auto [name, img] : { std::pair<const char*, juce::Image> ("dragon_body_2x.png", masks.first), { "dragon_lines_2x.png", masks.second } })
        {
            juce::Image grey (juce::Image::RGB, img.getWidth(), img.getHeight(), false);
            for (int y = 0; y < img.getHeight(); ++y)
                for (int x = 0; x < img.getWidth(); ++x) { const auto a = img.getPixelAt (x, y).getAlpha(); grey.setPixelAt (x, y, juce::Colour (a, a, a)); }
            const auto mf = gOut.getChildFile (name); mf.deleteFile();
            juce::FileOutputStream os (mf); juce::PNGImageFormat().writeImageToStream (grey, os);
        }
        std::printf ("  wrote %s\n", f.getFullPathName().toRawUTF8());
    }

    // ---- the dragon alone (for review): body and line work on the chassis colour
    {
        juce::Image img (juce::Image::ARGB, jfui::kW, jfui::kH, true);
        juce::Graphics g (img);
        g.fillAll (jfui::Pal::ground);
        g.setColour (jfui::Pal::inkSoft); g.drawImageAt (jfui::dragonMask(), 0, 0, true);
        g.setColour (jfui::Pal::gold); g.drawImageAt (jfui::dragonLines(), 0, 0, true);
        const auto f = gOut.getChildFile ("dragon_alone.png");
        f.deleteFile();
        juce::FileOutputStream os (f);
        juce::PNGImageFormat().writeImageToStream (img, os);
    }

    // ---- 200 %
    {
        proc.loadPresetIndex (presetIndex (proc, "Keys - E-Piano", "Tine EP"));
        for (int i = 0; i < 40; ++i) ed->tickForTest();
        play (proc, { 60, 64, 67, 71 });
        pump();
        {
            const auto lv = proc.live();
            float sc[JingFangProcessor::kScopeLen]; proc.copyScope (sc);
            float pk = 0.0f; for (float v : sc) pk = juce::jmax (pk, std::abs (v));
            check (lv.voices >= 4 && lv.level > 0.01f && pk > 0.001f, "live view while playing: " + juce::String (lv.voices) + " voices, level "
                   + juce::String (lv.level, 3) + ", output peak " + juce::String (pk, 3) + " (the screens move)");
        }
        snap (*ed, "front_200.png", 2.0f);
        // the preset synthesizer: OSC 1 from preset 5, OSC 2 from 9, the amp envelope from 17
        proc.loadSection (0, 4); proc.loadSection (1, 8); proc.loadSection (4, 16);
        for (int i = 0; i < 40; ++i) ed->tickForTest();
        pump();
        check (proc.sectionSlot (0) == 4 && proc.sectionSlot (1) == 8 && proc.sectionSlot (4) == 16 && ed->slotCell (JingFangProcessor::kNumSections - 1) != nullptr,
               "the slots show 005 / 009 / 017 and every slot cell exists");
        snap (*ed, "front_mix_200.png", 2.0f);
    }

    // ---- SvlConnect's line in the bottom row (CONNECT.md), forced for the eye: the crash line and the update line at 200 %
    {
        auto& n = ed->noticeLine();
        const auto before = ed->getBounds();
        n.forceForSnapshot (svl::connect::Connect::Line::crash);
        int under = 0;
        for (auto* c : ed->panelView().getChildren())
            if (c != &n && c != &ed->helpOverlay() && c->getComponentID() != "dragon" && c->isVisible() && c->getBounds().intersects (n.getBounds())) ++under;
        // 2.0: on the row under the device, between the hover line's place and the icon, over neither
        const auto hoverR = ed->hoverView().getBounds().reduced (jfui::HoverLine::kShadow);
        check (n.isVisible() && under == 0 && n.getX() >= hoverR.getRight() && n.getRight() <= ed->lockupLink().getX() && std::abs (n.getBounds().getCentreY() - ed->lockupLink().getBounds().getCentreY()) <= 1 && n.getBottom() <= jfui::kH,
               "notice line " + n.getBounds().toString() + ": right of the hover line's place (" + hoverR.toString() + "), left of the icon, over no control (" + juce::String (under) + ")");
        ed->pointForTest (ed->knob ("filter.cutoff"), { 10, 10 });      // both at once
        texts (*ed, "the front with the crash line and the hover line");
        snap (*ed, "notice_crash.png", 2.0f);
        n.forceForSnapshot (svl::connect::Connect::Line::update, "2.0.1");
        snap (*ed, "notice_update.png", 2.0f);
        texts (*ed, "the front with the update line and the hover line");
        ed->pointForTest (nullptr);
        n.forceForSnapshot (svl::connect::Connect::Line::none);
        check (! n.isVisible() && ed->getBounds() == before, "notice line: hidden again with nothing to say (offline), the window size unchanged");
    }

    // ---- the licence gate (1.4.0, owner 7 Nov 2026: only buyers play it). A computer without an owned grant: the sign-in screen
    //      over the whole window, the panel underneath kept; an owned grant: the panel as before.
    {
        using Phase = jf::rights::Rights::SignIn::Phase;
        const auto fx = juce::JSON::parse (juce::File::getCurrentWorkingDirectory().getChildFile ("tests/fixtures/grant_fixture_jingfang.json").loadFileAsString());
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("jf_gate_ui");
        dir.deleteRecursively();
        jf::rights::Rights::Config c;
        c.publicKey = fx.getProperty ("publicKeyJuce", {}).toString(); c.folder = dir; c.machine = fx.getProperty ("machine", {}).toString(); c.network = false;
        const juce::int64 t0 = (juce::int64) fx.getProperty ("now", 0);
        c.clock = [t0] { return t0; };
        juce::StringArray opened;
        c.openUrl = [&opened] (const juce::String& u) { opened.add (u); };
        auto rights = std::make_shared<jf::rights::Rights> (c);
        JingFangProcessor::rightsForNewProcessorsForTest() = rights;
        {
            JingFangProcessor lp;
            lp.setRateAndBufferSizeDetails (44100, 512); lp.prepareToPlay (44100, 512);
            lp.loadPresetIndex (presetIndex (lp, "Lead", "VA Lead"));
            std::unique_ptr<JingFangEditor> le (static_cast<JingFangEditor*> (lp.createEditor()));
            le->setSize (jfui::kW, jfui::kH); le->setVisible (true);
            for (int i = 0; i < 12; ++i) { lp.runMessageWorkForTest(); le->tickForTest(); }
            auto& sv = le->signInView();
            int above = 0;                                          // the window's resize corner stays on top (JUCE's own, 18 px): a locked window can still be resized
            for (int i = le->getIndexOfChildComponent (&sv) + 1; i < le->getNumChildComponents(); ++i)
                if (dynamic_cast<juce::ResizableCornerComponent*> (le->getChildComponent (i)) == nullptr) ++above;
            check (le->signInShown() && sv.getBounds() == juce::Rectangle<int> (0, 0, jfui::kW, jfui::kH) && above == 0,
                   "locked: the sign-in screen covers the whole window, above every child but the resize corner (" + juce::String (above) + " above it)");
            check (le->getComponentAt (jfui::kW / 2, jfui::kH / 2) != nullptr && (le->getComponentAt (jfui::kW / 2, jfui::kH / 2) == &sv || sv.isParentOf (le->getComponentAt (jfui::kW / 2, jfui::kH / 2)))
                       && le->getComponentAt (60, 400) == &sv,
                   "locked: a click anywhere lands on the sign-in screen, never on the panel underneath");
            check (sv.signInKey().isVisible() && sv.signInKey().text == "SIGN IN WITH SUBVERSELAB" && sv.buyLink().isVisible() && ! sv.againLink().isVisible() && sv.shownCode().isEmpty(),
                   "idle: SIGN IN WITH SUBVERSELAB and the buy link; no code, no OPEN THE PAGE AGAIN");
            sv.buyLink().onClick();
            check (opened.size() == 1 && opened[0] == "https://subverselab.com/plugins/jingfang", "the buy link opens " + opened.joinIntoString (", "));
            check (! le->keyPressed (juce::KeyPress ('a')) && ! lp.keyLit (1, 60), "locked: the computer keys are left to the host / app (no note)");
            snap (*le, "signin_idle.png");
            const auto lk = sv.lockupLink().getBounds();
            check (lk == ed->lockupLink().getBounds() && sv.lockupLink().markRect().getWidth() < 30.0f,
                   "the sign-in screen: the SubverseLab icon where the panel has it, at the bottom right (" + lk.toString() + "), the name top left");
            texts (*le, "the sign-in screen", 6);
            jf::rights::Rights::SignIn w; w.phase = Phase::waiting; w.userCode = "ABCD-2345"; w.verifyUrl = "https://subverselab.com/activate?code=ABCD-2345";
            rights->setSignInForTest (w);
            for (int i = 0; i < 4; ++i) le->tickForTest();
            check (sv.shownCode() == "ABCD-2345" && sv.signInKey().text == "CANCEL" && sv.againLink().isVisible() && sv.codeBounds().getBottom() < sv.signInKey().getY()
                       && sv.cardBounds().contains (sv.signInKey().getBounds()) && sv.cardBounds().contains (sv.buyLink().getBounds()),
                   "waiting: the code ABCD-2345, CANCEL, OPEN THE PAGE AGAIN, everything inside the card, nothing overlapping");
            snap (*le, "signin_code.png");
            jf::rights::Rights::SignIn f; f.phase = Phase::failed; f.message = "NO CONNECTION TO SUBVERSELAB.COM. TRY AGAIN LATER.";
            rights->setSignInForTest (f);
            for (int i = 0; i < 4; ++i) le->tickForTest();
            check (sv.shownMessage() == f.message && sv.signInKey().text == "SIGN IN WITH SUBVERSELAB" && ! sv.againLink().isVisible(), "failed: the reason, and SIGN IN again");
            snap (*le, "signin_failed.png");
            // the window at 70 %: the screen scales with the window like the panel
            le->setSize (juce::roundToInt (jfui::kW * 0.7), juce::roundToInt (jfui::kH * 0.7));
            const auto onScreen = sv.getBoundsInParent().toFloat();   // already through the screen's transform
            check (std::abs (onScreen.getWidth() - (float) le->getWidth()) <= 1.0f && std::abs (onScreen.getHeight() - (float) le->getHeight()) <= 1.0f,
                   "window at 70 %: the sign-in screen fills it (" + onScreen.toString() + ")");
            snap (*le, "signin_70.png");
            le->setSize (jfui::kW, jfui::kH);
            // signed in: the owned grant arrives (as the device flow's poll hands it over); the panel comes back by itself
            rights->setSignInForTest ({});
            check (rights->adopt (juce::JSON::toString (fx.getProperty ("ownedActive", {}), true)), "the owned grant is taken");
            for (int i = 0; i < 12; ++i) { lp.runMessageWorkForTest(); le->tickForTest(); }
            check (! le->signInShown() && lp.unlocked() && lp.currentName() == "VA Lead", "owned: the sign-in screen goes, the panel is back with the preset it had (" + lp.currentName() + ")");
            snap (*le, "signin_after_owned.png");
            rights->forgetOwned();                                  // a refund
            for (int i = 0; i < 12; ++i) { lp.runMessageWorkForTest(); le->tickForTest(); }
            check (le->signInShown() && ! lp.unlocked(), "refund: the sign-in screen comes back");
            le = nullptr;
        }
        JingFangProcessor::rightsForNewProcessorsForTest() = nullptr;
        dir.deleteRecursively();
    }
    std::printf ("\nui_snapshot: %d passed, %d failed\n", gPass, gFail);
    ed = nullptr;
    return gFail == 0 ? 0 : 1;
}
