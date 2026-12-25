/*  Draws the editor into PNGs without a screen, and checks the panel: its signature, SAVE, the list, the slots, the keys.

        ui_snapshot <folder> [state ...]      states: idle play gentle cheerful search near list save replace help   (all when none is named)
        PRESET=<name> for play, gentle, cheerful and --window, HAVOC=0..100 for gentle and cheerful, HOVER=x,y for the hover line, SCALE=2
        ui_snapshot --checks                  the checks alone
        ui_snapshot --window                  a real window for a few seconds: what the panel costs on this screen, at rest and with a chord held
        ui_snapshot --film <folder>           16 seconds of the panel as it moves, gentle, cheerful, furious and gentle again: 0000.jpg ... at 30 a second, sound.f32 (48 kHz stereo). Then:
            ffmpeg -framerate 30 -i %04d.jpg -f f32le -ar 48000 -ac 2 -i sound.f32 -c:v libx264 -crf 18 -pix_fmt yuv420p -c:a aac -b:a 256k film.mp4
*/
#include <JuceHeader.h>
#include <ctime>
#include <thread>
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"

namespace
{
int bad = 0;
juce::String env (const char* n, const char* def) { const char* v = std::getenv (n); return juce::String::fromUTF8 (v != nullptr ? v : def); }
juce::String dot() { return juce::String::fromUTF8 ("  \xc2\xb7  "); }
void check (bool ok, const juce::String& what) { std::printf ("%s %s\n", ok ? "PASS" : "FAIL", what.toRawUTF8()); bad += ok ? 0 : 1; }

struct Stage
{
    TemasProcessor p;
    std::unique_ptr<TemasEditor> panel;
    juce::AudioBuffer<float> audio { 2, 400 };
    juce::MidiBuffer next;

    Stage() { p.prepareToPlay (48000.0, 400); panel.reset (static_cast<TemasEditor*> (p.createEditor())); run (0.2); }
    ~Stage() { panel.reset(); }
    void load (const char* name) { p.loadPreset (TemasProcessor::presetIndex (name)); }
    void set (const char* id, float v) { auto* q = p.apvts.getParameter (id); q->setValueNotifyingHost (q->convertTo0to1 (v)); }
    float get (const char* id) const { return p.apvts.getRawParameterValue (id)->load(); }
    void run (double seconds)       // the sound and the panel side by side, 30 pictures a second
    {
        for (int f = 0; f < (int) (seconds * 30); ++f)
        {
            for (int b = 0; b < 4; ++b) { audio.clear(); p.processBlock (audio, next); next.clear(); p.pumpForTest(); }
            panel->tickForSnapshot();
        }
    }
    void key (int note, bool down) { next.addEvent (down ? juce::MidiMessage::noteOn (1, note, (juce::uint8) 110) : juce::MidiMessage::noteOff (1, note), 0); }
    void click (juce::Component& c, juce::Point<int> at, int count = 1)
    {
        const auto t = juce::Time::getCurrentTime();
        const juce::MouseEvent e (juce::Desktop::getInstance().getMainMouseSource(), at.toFloat(), juce::ModifierKeys::leftButtonModifier, 1.0f, 0, 0, 0, 0, &c, &c, t, at.toFloat(), t, count, false);
        if (count == 2) c.mouseDoubleClick (e); else { c.mouseDown (e); c.mouseUp (e); }
    }
    void picture (const juce::File& out, float scale)
    {
        out.deleteFile();
        const auto image = panel->createComponentSnapshot (panel->getLocalBounds(), true, scale);
        juce::FileOutputStream stream (out);
        juce::PNGImageFormat().writeImageToStream (image, stream);
        std::printf ("wrote %s (%d x %d), \"%s\", %s, brows %d, jaw %.2f, fire %.2f, eyes %.2f %.2f %.2f %.2f %.2f\n", out.getFullPathName().toRawUTF8(), image.getWidth(), image.getHeight(), panel->display().status().toRawUTF8(),
                     panel->display().temper().toRawUTF8(), panel->display().browPose(),
                     panel->display().jawOpen(), panel->display().heatNow(), panel->display().eyeOpen (0), panel->display().eyeOpen (1), panel->display().eyeOpen (2), panel->display().eyeOpen (3), panel->display().eyeOpen (4));
    }
};

/** The user's presets of a test live in a folder of its own. */
struct Folder
{
    Folder() { TemasProcessor::folderOverrideForTests() = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("temas-ui-test", ""); }
    ~Folder() { auto& f = TemasProcessor::folderOverrideForTests(); if (f.getFileName().startsWith ("temas-ui-test")) f.deleteRecursively(); f = juce::File(); }
};

void draw (const juce::File& folder, const juce::String& state)
{
    Folder own;
    Stage s;
    if (state == "play")
    {
        s.p.loadPreset (juce::jmax (0, TemasProcessor::presetIndex (env ("PRESET", "Root canal"))));
        s.run (0.4);
        for (int n : { 38, 45, 50 }) s.key (n, true);
        s.run (0.9);
    }
    else if (state == "gentle" || state == "cheerful")
    {
        s.p.loadPreset (juce::jmax (0, TemasProcessor::presetIndex (env ("PRESET", "Stretched lock"))));
        s.set ("havoc", env ("HAVOC", "0").getFloatValue());
        s.run (2.0);
        if (state == "cheerful") { for (int n : { 50, 57, 62 }) s.key (n, true); s.run (0.9); }
    }
    else if (state == "search" || state == "near")
    {
        s.p.loadPreset (TemasProcessor::presetIndex ("Blank plug"));
        s.run (0.3);
        s.set ("listen", 1.0f);
        const auto& t = s.p.spots().t[0];
        const float off = state == "near" ? 8.5f : 26.0f;
        const char* ids[] { "depth", "angle", "pressure", "hum" };
        for (int d = 0; d < 4; ++d) { const float at = (float) (t.p[d] * 100); s.set (ids[d], at > 50 ? at - off : at + off); }
        s.run (0.8);
    }
    else if (state == "list" || state == "save" || state == "replace")
    {
        for (const char* n : { "Di\xc5\x9f a\xc4\x9fr\xc4\xb1s\xc4\xb1", "Gece vardiyas\xc4\xb1", "K\xc4\xb1r\xc4\xb1k kablo 2", "K\xc4\xb1r\xc4\xb1k kablo 10", "Mezbaha" }) s.p.savePreset (juce::String::fromUTF8 (n), true);
        s.load ("Bone saw");
        s.set ("tail", 71.0f);
        s.run (0.3);
        if (state == "list") { s.panel->showList (true); s.click (s.panel->presetList(), PresetList::rowArea (PresetList::yours, 2).getCentre().withX (PresetList::rowArea (PresetList::yours, 2).getRight() - 8)); }
        else { s.panel->nameScreen().save(); s.panel->nameScreen().line().setText (state == "save" ? "Mezbaha II" : "Mezbaha"); if (state == "replace") s.panel->nameScreen().save(); }
        s.run (0.1);
    }
    else s.run (1.0);
    if (state == "help") s.panel->showHelp (true);
    if (state == "update") s.panel->forceNoticeForSnapshot (svl::connect::Connect::Line::update, "0.9.1");
    if (state == "crash") s.panel->forceNoticeForSnapshot (svl::connect::Connect::Line::crash);
    if (const auto h = juce::StringArray::fromTokens (env ("HOVER", ""), ",", ""); h.size() == 2) { s.panel->setVisible (true); s.panel->forceHoverForSnapshot ({ h[0].getIntValue(), h[1].getIntValue() }); }
    s.picture (folder.getChildFile ("panel_" + state + ".png"), env ("SCALE", "2").getFloatValue());
}

void checks()
{
    Folder own;
    Stage s;
    auto& panel = *s.panel;
    auto& p = s.p;

    // Signature 3: the icon bottom right opens the manual, and nothing covers it.
    juce::String why;
    check (svl::markLinkReachable (panel, "https://subverselab.com/plugins/temas/manual", why), "marklink: " + why);

    // Signature 1: a value the product sets is glided to; the parameter itself is there at once.
    auto& tail = *panel.knobFor ("tail");
    s.set ("tail", 0.0f); tail.tick (false);
    s.set ("tail", 100.0f); tail.tick (true);
    const float first = tail.drawn();
    int ticks = 1;
    while (tail.drawn() < 1.0f && ticks < 100) { tail.tick (true); ++ticks; }
    check (first > 0.05f && first < 0.95f && ticks >= 8 && ticks <= 16, "knob glide: after one tick " + juce::String (first, 2) + ", settled after " + juce::String (ticks) + " ticks (" + juce::String (ticks / 30.0, 2) + " s)");

    // Signature 2: a double-click returns to the loaded preset's value, not the factory one.
    p.loadPreset (TemasProcessor::presetIndex ("Stretched lock"));      // TAIL 55 (factory 40)
    s.set ("tail", 3.0f);
    s.click (tail, { 5, 5 }, 2);
    check (juce::approximatelyEqual (s.get ("tail"), 55.0f), "double-click with \"Stretched lock\" loaded: TAIL back to " + juce::String (s.get ("tail"), 1) + " (preset 55, factory 40)");

    // Signature 5: everything that can be touched or read has its line, and the line fits the strip.
    int lines = 0; float widest = 0.0f; juce::String longest, missing;
    panel.setVisible (true);
    for (auto* c : panel.getChildren())
        if (c->isVisible() && dynamic_cast<svl::connect::NoticeLine*> (c) == nullptr)
        {
            const auto l = panel.hoverAt (c->getBounds().getCentre());
            if (l.isEmpty()) { missing << c->getTitle() << c->getName() << " at " << c->getBounds().getCentre().toString() << "; "; continue; }
            ++lines;
            if (const float w = juce::GlyphArrangement::getStringWidth (Theme::regular (13.0f), l); w > widest) { widest = w; longest = l; }
        }
    check (missing.isEmpty() && lines == 54 && widest < 1100.0f, "hover lines: " + juce::String (lines) + ", widest " + juce::String (widest, 0) + " of 1100 px (" + longest + ")" + (missing.isEmpty() ? juce::String() : ", missing: " + missing));

    // The print: no name or end of a scale runs into its neighbour or the knob next to it.
    juce::String tight;
    for (const auto& a : TemasProcessor::controls())
    {
        const parts::Spot* sa = nullptr;
        for (const auto& k : parts::knobs) if (juce::String (k.id) == a.id) sa = &k;
        const float ends = juce::GlyphArrangement::getStringWidth (Theme::bold (sa->d == 144 ? 12.0f : 10.0f), juce::String (a.lo) + a.hi), room = TemasEditor::scaleHalf (*sa) * 2.0f;
        if (ends > room - 5.0f) tight << a.name << " ends " << juce::String (ends, 0) << "/" << room << "; ";
        const float name = juce::GlyphArrangement::getStringWidth (Theme::bold (sa->d == 144 ? 26.0f : sa->d == 84 ? 14.0f : 12.5f), a.name);
        for (const auto& k : parts::knobs)
            if (&k != sa && k.y == sa->y)
            {
                const float nb = juce::GlyphArrangement::getStringWidth (Theme::bold (12.5f), [&] { for (const auto& c : TemasProcessor::controls()) if (juce::String (c.id) == k.id) return juce::String (c.name); return juce::String(); }());
                if (std::abs (k.x - sa->x) < (name + nb) * 0.5f + 5.0f) tight << a.name << " | " << k.id << "; ";
            }
    }
    check (tight.isEmpty(), "print: names and scale ends keep their distance" + (tight.isEmpty() ? juce::String() : ": " + tight));

    // SAVE: a name typed in place, the same name asks first, Esc leaves it, the list has it.
    auto& screen = panel.nameScreen();
    p.loadPreset (0); s.set ("cutoff", 33.0f);
    screen.save();
    check (screen.mode() == PresetScreen::Mode::typing && screen.line().isVisible() && screen.line().getText().isEmpty(), "SAVE opens a line to type in");
    screen.save();
    check (screen.mode() == PresetScreen::Mode::typing && p.userPresets().isEmpty(), "SAVE without a name keeps waiting");
    screen.line().setText ("Kendi sesim");
    screen.line().onReturnKey();      // JUCE sends it from a key press by message
    check (screen.mode() == PresetScreen::Mode::note && p.userPresets().size() == 1 && p.presetName() == "Kendi sesim" && p.presetIsUser() && ! p.edited(), "Enter saves it under that name");
    s.set ("cutoff", 60.0f);
    screen.cancel(); screen.save();
    check (screen.line().getText() == "Kendi sesim", "SAVE on a preset of one's own offers its name");
    screen.save();
    check (screen.mode() == PresetScreen::Mode::replace, "the same name asks before it writes over");
    panel.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
    p.loadPreset (3); p.loadUserPreset (p.userPresets()[0]);
    check (screen.mode() == PresetScreen::Mode::name && std::abs (s.get ("cutoff") - 33.0f) < 0.01f, "Esc leaves the old one as it was");
    s.set ("cutoff", 60.0f); screen.save(); screen.save(); screen.save();
    p.loadPreset (3); p.loadUserPreset (p.userPresets()[0]);
    check (std::abs (s.get ("cutoff") - 60.0f) < 0.01f && p.userPresets().size() == 1, "saying yes writes over it");

    // A Turkish name, typed: kept letter by letter, found again in the list.
    {
        const auto name = juce::String::fromUTF8 ("Di\xc5\x9f a\xc4\x9fr\xc4\xb1s\xc4\xb1 \xc3\x87\xc4\xb0\xc5\x9e");
        p.loadPreset (2); screen.save(); screen.line().setText (name); screen.line().onReturnKey();
        const auto all = p.userPresets();
        const int at = all.indexOf (TemasProcessor::folderOverrideForTests().getChildFile (name + ".temas"));
        p.loadPreset (0);
        const bool found = at >= 0 && p.loadUserPreset (all[at]) && p.presetName() == name;
        check (found && p.deletePreset (all[at]) && p.userPresets().size() == 1, "a name with Turkish letters is kept, found and loaded");
    }

    // The list: a click loads, the cross asks, NO keeps, YES deletes.
    auto& list = panel.presetList();
    s.click (screen, { 100, 16 });
    check (list.isVisible(), "a click on the name opens the list");
    s.click (list, PresetList::factoryArea (8).getCentre());
    check (p.presetName() == TemasProcessor::presets()[8].name && list.isVisible(), "a click on a factory preset loads it, the list stays");
    {   // every factory row loads its own preset, and no row lies on another
        int wrong = 0;
        const int n = (int) TemasProcessor::presets().size();
        for (int i = 0; i < n; ++i)
        {
            s.click (list, PresetList::factoryArea (i).getCentre());
            wrong += p.presetName() == TemasProcessor::presets()[(size_t) i].name && list.getLocalBounds().contains (PresetList::factoryArea (i)) ? 0 : 1;
            for (int k = 0; k < i; ++k) wrong += PresetList::factoryArea (i).intersects (PresetList::factoryArea (k)) ? 1 : 0;
        }
        check (wrong == 0, "the list: " + juce::String (TemasProcessor::cleanOnes) + " clean ones and " + juce::String (n - TemasProcessor::cleanOnes) + " more, every row loads its own");
    }
    s.click (list, PresetList::rowArea (PresetList::yours, 0).getCentre());
    check (p.presetName() == "Kendi sesim" && p.presetIsUser(), "a click on one's own preset loads it");
    const auto row = PresetList::rowArea (PresetList::yours, 0);
    s.click (list, { row.getRight() - 8, row.getCentreY() });
    s.click (list, { row.getRight() - 12, row.getCentreY() });      // NO
    check (p.userPresets().size() == 1, "the cross asks first, NO keeps it");
    s.click (list, { row.getRight() - 8, row.getCentreY() });
    s.click (list, { row.getRight() - 60, row.getCentreY() });      // YES
    check (p.userPresets().isEmpty(), "YES deletes it");
    panel.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
    check (! list.isVisible(), "Esc closes the list");

    // The levers: a click on a legend goes there, a click on the lever itself one further, from the last back to the first.
    {
        juce::String wrong; int seen = 0;
        for (auto* c : panel.getChildren())
            if (auto* lever = dynamic_cast<Lever*> (c))
            {
                const int ways = lever->id == "system" ? 4 : 3;
                ++seen;
                for (int i = ways; --i >= 0;)
                {
                    s.click (*lever, { 60, ways == 4 ? 15 * i + 8 : 17 * i + 13 });
                    if (lever->value() != i) wrong << lever->id << " legend " << i << " gives " << lever->value() << "; ";
                }
                for (int i = 1; i <= ways; ++i)
                {
                    s.click (*lever, { 18, 30 });
                    if (lever->value() != i % ways) wrong << lever->id << " step " << i << " gives " << lever->value() << "; ";
                }
            }
        check (seen == 3 && wrong.isEmpty(), "the levers: PITCH and SHAPE three ways, SYSTEM four, by legend and by lever " + wrong);
    }

    // The slots: a click selects, a double-click on the plug pulls it out, Cmd+Z puts it back.
    p.loadPreset (0); s.run (0.1);
    auto* slotB = panel.getComponentAt ((int) parts::slots[1].x + 80, (int) parts::slots[1].y + 20);
    s.click (*slotB, { 80, 20 });
    check (p.selectedSlot() == 1, "a click on slot B selects it");
    s.click (*slotB, { 80, 20 }, 2);
    check (p.slotFull (1), "a double-click on the tape changes nothing");
    s.click (*slotB, { 20, 20 }, 2);
    check (! p.slotFull (1) && p.edited(), "a double-click on the plug empties the slot");
    panel.keyPressed (juce::KeyPress ('z', juce::ModifierKeys::commandModifier, 0));
    check (p.slotFull (1), "Cmd+Z plugs it in again");

    // The keys: the picture and the notes agree, octave by octave.
    auto* keys = dynamic_cast<BoneKeys*> (panel.getComponentAt ((int) parts::keys.x + 10, (int) parts::keys.y + 70));
    juce::String wrong;
    for (int oct = 0; oct < 2 && keys != nullptr; ++oct)
    {
        for (int i = 0; i < 29; ++i)
        {
            const int note = 36 + 12 * oct + 12 * (i / 7) + juce::Array<int> { 0, 2, 4, 5, 7, 9, 11 }[i % 7];
            if (const auto r = keys->getRectangleForKey (note); std::abs (r.getCentreX() - parts::keyWidth * ((float) i + 0.5f)) > 0.01f) wrong << note << " at " << r.getCentreX() << "; ";
            if (const auto r = keys->getRectangleForKey (note + 1); i == 1 && (std::abs (r.getX() - parts::keyWidth * (2.0f - 0.4f * parts::blackWidth)) > 0.01f || std::abs (r.getHeight() - parts::keys.h * parts::blackLength) > 1.0f)) wrong << "black " << r.toString() << "; ";
        }
        keys->shift (1);
    }
    check (keys != nullptr && wrong.isEmpty(), "keys: 29 white ones from C2, an octave higher from C3 " + wrong);

    // The face: shut and calm in silence, open and burning on a chord, one eye per speaker.
    s.load ("Root canal"); s.run (1.5);
    const float calm = panel.display().jawOpen(), cold = panel.display().heatNow();
    for (int n : { 38, 45, 50 }) s.key (n, true);
    float wide = 0, hot = 0;
    for (int i = 0; i < 12; ++i) { s.run (0.1); wide = juce::jmax (wide, panel.display().jawOpen()); hot = juce::jmax (hot, panel.display().heatNow()); }
    for (int n : { 38, 45, 50 }) s.key (n, false);
    check (calm < 0.12f && wide > 0.55f && hot > cold + 0.3f, "the jaw: " + juce::String (calm, 2) + " in silence, " + juce::String (wide, 2) + " on a chord; the fire " + juce::String (cold, 2) + " -> " + juce::String (hot, 2));
    juce::String eyes;
    for (int sys = 0; sys < (int) std::size (temas::kSystems); ++sys)
    {
        s.set ("system", (float) sys);
        int best[5] {};
        for (int k = 0; k < 8; ++k) { s.run (0.2); for (int i = 0; i < 5; ++i) best[i] |= panel.display().eyeOpen (i) > 0.45f ? 1 : 0; }
        for (int b : best) eyes << b;
        eyes << " ";
    }
    check (eyes.trim() == "10000 01100 11111 00011", "the eyes: GUITAR, PHONES, PA, HI-FI open " + eyes);

    // The temper: gentle in silence and cheerful on a chord while HAVOC is at 0, for all the tame presets; furious with it open, and by the mod wheel too.
    {
        auto& d = panel.display();
        juce::String tame;
        int off = 0;
        auto settle = [&] { for (int k = 0; k < 24 && d.browPose() != parts::gentle; ++k) s.run (0.5); s.run (0.5); };        // until the last sound has died away
        int meant = 0;
        for (int i = 0; i < (int) TemasProcessor::presets().size(); ++i)
        {
            p.loadPreset (i);
            if (s.get ("havoc") > 0.0f) continue;
            ++meant; settle();
            const int mild = d.browPose(); float half = 0; for (int e = 0; e < 5; ++e) half = juce::jmax (half, d.eyeOpen (e));
            for (int n : { 50, 57, 62 }) s.key (n, true);
            s.run (0.7);
            const int glad = d.browPose(); const auto mood = d.temper();
            for (int n : { 50, 57, 62 }) s.key (n, false);
            const bool good = mild == parts::gentle && half < 0.6f && std::abs (glad - parts::cheerful) <= 2 && mood == "cheerful";
            off += good ? 0 : 1;
            if (! good) tame << TemasProcessor::presets()[(size_t) i].name << ": brows " << mild << " -> " << glad << ", eyes " << juce::String (half, 2) << ", " << mood << "; ";
        }
        check (off == 0 && meant == TemasProcessor::cleanOnes + 8, "the temper: gentle in silence, cheerful on a chord, for the " + juce::String (meant) + " tame presets " + tame);
        settle();
        const auto quiet = d.temper();
        s.set ("havoc", 50.0f); s.run (1.5); const int between = d.browPose();
        juce::String said;
        auto points = [&] { for (auto q : { juce::Point<int> (450, 74), { 750, 74 }, { 504, 130 }, { 786, 120 }, { 600, 90 } }) said << panel.hoverAt (q).initialSectionNotContaining (" ") << " "; said << panel.hoverAt ({ 450, 74 }).fromLastOccurrenceOf (dot(), false, false) << "; "; };
        s.set ("havoc", 100.0f); s.run (1.5); const int mad = d.browPose(); const auto word = d.temper(); points();
        s.set ("havoc", 0.0f); s.run (2.5); const int back = d.browPose(); points();
        check (said == "FACE FACE EYES EYES EYES furious; FACE FACE EYES EYES EYES gentle; ", "the brows and the eyes have their lines, furious and gentle: " + said);
        s.next.addEvent (juce::MidiMessage::controllerEvent (1, 1, 127), 0); s.run (1.5); const int wheel = d.browPose();
        s.next.addEvent (juce::MidiMessage::controllerEvent (1, 1, 0), 0); s.run (2.5);
        check (quiet == "gentle" && between > 1 && between < 10 && mad == parts::furious && word == "furious" && back == parts::gentle && wheel == parts::furious && d.browPose() == parts::gentle,
               "the temper: brows " + juce::String (between) + " at HAVOC 50, " + juce::String (mad) + " at 100, " + juce::String (back) + " back at 0, " + juce::String (wheel) + " with the mod wheel up");
    }

    // The eyes and the mouth are drawn each for itself when only one of them moves: together they must be the whole picture.
    {
        auto& d = panel.display();
        const juce::Rectangle<int> all (0, 0, (int) parts::face.w, (int) parts::face.h);
        const int split = (int) (parts::brows.y + parts::brows.h - parts::face.y);
        int worst = 0; juce::Point<int> where; juce::String when;
        auto compare = [&] (const juce::String& mood, int pictures)
        {
            for (int k = 0; k < pictures; ++k)
            {
                s.run (1.0 / 30.0);
                for (int px : { 1, 2 })
                {
                    juce::Image one (juce::Image::ARGB, all.getWidth() * px, all.getHeight() * px, true, juce::SoftwareImageType()), two (one.createCopy());
                    { juce::Graphics g (one); g.addTransform (juce::AffineTransform::scale ((float) px)); d.paint (g); }
                    for (auto half : { all.withHeight (split), all.withTop (split) }) { juce::Graphics g (two); g.addTransform (juce::AffineTransform::scale ((float) px)); g.reduceClipRegion (half); d.paint (g); }
                    const juce::Image::BitmapData A (one, juce::Image::BitmapData::readOnly), B (two, juce::Image::BitmapData::readOnly);
                    for (int y = 0; y < A.height; ++y)
                        for (int x = 0; x < A.width * 4; ++x)
                            if (const int diff = std::abs ((int) A.getLinePointer (y)[x] - (int) B.getLinePointer (y)[x]); diff > worst) { worst = diff; where = { x / 4 / px, y / px }; when = mood; }
                }
            }
        };
        s.load ("Blank plug"); s.run (3.0); compare ("gentle", 2);
        s.load ("PA unplug"); for (int n : { 38, 50, 57 }) s.key (n, true); s.run (0.4); compare ("cheerful", 6);
        s.load ("Root canal"); s.run (0.6); compare ("furious", 6);
        for (int n : { 38, 50, 57 }) s.key (n, false);
        s.run (1.0); compare ("fading", 3);
        check (worst <= 2, "the eyes and the mouth drawn apart are the whole picture: largest difference " + juce::String (worst) + " of 255" + (worst > 0 ? " at " + where.toString() + ", " + when : juce::String()));
    }

    // What a moving face costs: 30 pictures a second, the loudest preset held, on a screen with 1 and with 2 pixels per unit.
    s.load ("Root canal");
    for (int n : { 38, 45, 50 }) s.key (n, true);
    s.run (0.5);
    for (int px : { 1, 2 })
    {
        juce::Image canvas (juce::Image::ARGB, (int) parts::face.w * px, (int) parts::face.h * px, true);
        double ms = 0;
        for (int i = 0; i < 65; ++i)
        {
            s.run (1.0 / 30.0);
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            { juce::Graphics g (canvas); g.addTransform (juce::AffineTransform::scale ((float) px)); panel.display().paint (g); }
            if (i >= 5) ms += (juce::Time::getMillisecondCounterHiRes() - t0) / 60.0;        // the first ones cut the pictures
        }
        check (ms < 8.0, "one picture of the face at " + juce::String (px) + "x: " + juce::String (ms, 1) + " ms, " + juce::String (juce::roundToInt (ms * 3.0)) + " % of one core at 30 a second");
    }
}
} // namespace

namespace
{
void film (const juce::File& folder)
{
    Folder own;
    Stage s;
    folder.createDirectory();
    s.p.loadPreset (TemasProcessor::presetIndex ("Locked keys"));
    s.set ("system", 2.0f); s.set ("havoc", 0.0f); s.set ("level", s.get ("level") * 0.85f);        // five speakers at once: a little room above
    s.run (2.5);
    folder.getChildFile ("sound.f32").deleteFile();
    juce::FileOutputStream sound (folder.getChildFile ("sound.f32"));
    const juce::Array<int> riff { 50, 57, 62, 66, 69, 66, 62, 57 };
    int held = 0;
    for (int f = 0; f < 480; ++f)
    {
        auto play = [&] (int note) { if (held > 0) s.key (held, false); held = note; if (note > 0) s.key (note, true); };
        if (f >= 90 && f < 300 && (f - 90) % 8 == 0) play (riff[(f - 90) / 8 % 8] - (f >= 218 ? 12 : 0));
        if (f == 300) { play (38); s.key (45, true); s.key (50, true); }
        if (f == 390) { play (0); s.key (45, false); s.key (50, false); }
        if (f >= 210 && f <= 290) s.set ("havoc", (float) (f - 210) * 1.25f);
        if (f >= 390 && f <= 420) s.set ("havoc", 100.0f - (float) (f - 390) * 100.0f / 30.0f);
        for (int b = 0; b < 4; ++b)
        {
            s.audio.clear(); s.p.processBlock (s.audio, s.next); s.next.clear(); s.p.pumpForTest();
            for (int i = 0; i < s.audio.getNumSamples(); ++i) for (int c = 0; c < 2; ++c) sound.writeFloat (s.audio.getSample (c, i));
        }
        s.panel->tickForSnapshot();
        const auto out = folder.getChildFile (juce::String (f).paddedLeft ('0', 4) + ".jpg");
        out.deleteFile();
        juce::FileOutputStream stream (out);
        juce::JPEGImageFormat jpeg; jpeg.setQuality (0.95f);
        jpeg.writeImageToStream (s.panel->createComponentSnapshot (s.panel->getLocalBounds(), true, 1.0f), stream);
        if (f % 60 == 0) std::printf ("%d: %s, brows %d\n", f, s.panel->display().temper().toRawUTF8(), s.panel->display().browPose());
    }
}

#if JUCE_WINDOWS
void window() { std::printf ("--window measures with the clocks of macOS\n"); }
#else
double spent (clockid_t c) { timespec t {}; clock_gettime (c, &t); return (double) t.tv_sec + 1.0e-9 * (double) t.tv_nsec; }

/** The pictures drawn into memory say nothing of what the system adds on its way to the screen; only a window does. */
void window()
{
    Folder own;
    Stage s;
    s.p.loadPreset (juce::jmax (0, TemasProcessor::presetIndex (env ("PRESET", "Root canal"))));
    std::atomic<bool> go { true };
    std::atomic<double> sound { 0.0 };
    std::thread audio ([&]
    {
        juce::AudioBuffer<float> b (2, 128); juce::MidiBuffer m;
        for (double at = juce::Time::getMillisecondCounterHiRes(); go; at += 1000.0 * 128 / 48000)
        {
            b.clear(); m.clear(); s.p.processBlock (b, m);
            sound = spent (CLOCK_THREAD_CPUTIME_ID);
            const double wait = at - juce::Time::getMillisecondCounterHiRes();
            if (wait > 0) std::this_thread::sleep_for (std::chrono::microseconds ((int) (wait * 1000)));
        }
    });
    s.panel->setTopLeftPosition (80, 80);
    s.panel->addToDesktop (juce::ComponentPeer::windowHasTitleBar);
    s.panel->setVisible (true);

    struct Mark { double ui, all, snd, at; };
    auto mark = [&] { return Mark { spent (CLOCK_THREAD_CPUTIME_ID), spent (CLOCK_PROCESS_CPUTIME_ID), sound.load(), juce::Time::getMillisecondCounterHiRes() * 0.001 }; };
    Mark from {};
    auto tell = [&] (const char* what, double most)
    {
        const auto m = mark();
        const double f = 100.0 / (m.at - from.at), ui = (m.ui - from.ui) * f, all = (m.all - from.all - (m.snd - from.snd)) * f, snd = (m.snd - from.snd) * f;
        check (all < most, juce::String (what) + ": the panel " + juce::String (juce::roundToInt (all)) + " % of one core (" + juce::String (juce::roundToInt (ui)) + " % in its own thread), the sound at 128 samples " + juce::String (juce::roundToInt (snd)) + " %");
    };
    juce::Timer::callAfterDelay (1500, [&] { from = mark(); });
    juce::Timer::callAfterDelay (4500, [&] { tell ("window at rest", 5.0); for (int n : { 38, 45, 50 }) s.p.keyboardState.noteOn (1, n, 0.9f); });
    juce::Timer::callAfterDelay (5000, [&] { from = mark(); });
    juce::Timer::callAfterDelay (8000, [&] { tell ("window with a chord held", 40.0); juce::MessageManager::getInstance()->stopDispatchLoop(); });
    juce::MessageManager::getInstance()->runDispatchLoop();
    go = false; audio.join();
    s.panel->removeFromDesktop();
}
#endif
}

int main (int argc, char** argv)
{
    if (argc < 2) return 1;
    juce::ScopedJuceInitialiser_GUI init;
    const juce::String a (argv[1]);
    if (a == "--checks") { checks(); std::printf ("%s\n", bad == 0 ? "ALL PASSED" : "FAILED"); return bad == 0 ? 0 : 3; }
    if (a == "--window") { window(); return bad == 0 ? 0 : 3; }
    if (a == "--film") { if (argc < 3) return 1; film (juce::File::getCurrentWorkingDirectory().getChildFile (argv[2])); return 0; }
    const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile (a);
    folder.createDirectory();
    juce::StringArray states;
    for (int i = 2; i < argc; ++i) states.add (argv[i]);
    if (states.isEmpty()) states = { "idle", "play", "gentle", "cheerful", "search", "near", "list", "save", "replace", "help" };
    for (const auto& s : states) draw (folder, s);
    return 0;
}
