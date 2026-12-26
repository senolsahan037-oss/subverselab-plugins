/*  Draws the editor into a PNG without a screen, so the layout can be checked without Screen Recording permission,
    then walks the panel as a user would and proves the UI signature.

        ui_snapshot <out.png> [id=value ...] [hover=<knob id>] [help=1] [checks=1] [notices=1]
*/
#include <JuceHeader.h>
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"

int main (int argc, char** argv)
{
    if (argc < 2)
        return 1;

    juce::ScopedJuceInitialiser_GUI init;
    KubbeProcessor proc;
#if SVL_LICENSING
    // Licensed unless UNLICENSED is set in the environment, to draw the activation card.
    proc.license.setLicensedForTesting (std::getenv ("UNLICENSED") == nullptr);
#endif
    auto set = [&] (const juce::String& id, float v) { auto* p = proc.apvts.getParameter (id); p->setValueNotifyingHost (p->convertTo0to1 (v)); };
    auto get = [&] (const char* id) { return proc.apvts.getRawParameterValue (id)->load(); };
    juce::String hover;
    bool help = false, checks = false, notices = false;
    for (int i = 2; i < argc; ++i)
    {
        const juce::String a (argv[i]), id = a.upToFirstOccurrenceOf ("=", false, false), v = a.fromFirstOccurrenceOf ("=", false, false);
        if (id == "hover") hover = v; else if (id == "help") help = true; else if (id == "checks") checks = true; else if (id == "notices") notices = true;
        else if (proc.apvts.getParameter (id) != nullptr) set (id, v.getFloatValue());
        else { std::printf ("no parameter %s\n", argv[i]); return 1; }
    }
    proc.prepareToPlay (48000.0, 512);
    KubbeEditor ed (proc);
    ed.setVisible (true);
    ed.settle(); ed.setHelp (help);
    if (hover.isNotEmpty()) ed.hover (ed.knob (hover) != nullptr ? (juce::Component*) ed.knob (hover) : ed.spot (hover));

    const auto out = juce::File::getCurrentWorkingDirectory().getChildFile (juce::String (argv[1]));
    auto shoot = [&] (const juce::File& f)
    {
        f.deleteFile();
        juce::FileOutputStream s (f);
        juce::PNGImageFormat().writeImageToStream (ed.createComponentSnapshot (ed.getLocalBounds(), true, 2.0f), s);
    };
    shoot (out);

    if (notices)   // SvlConnect: both lines drawn, <out>_crash.png and <out>_update.png, to be opened at full size.
        for (auto* c : ed.getChildren())
            if (auto* notice = dynamic_cast<svl::connect::NoticeLine*> (c))
                for (auto [line, suffix] : { std::pair (svl::connect::Connect::Line::crash, "_crash"), std::pair (svl::connect::Connect::Line::update, "_update") })
                {
                    notice->forceForSnapshot (line, "1.1.1");
                    shoot (out.getSiblingFile (out.getFileNameWithoutExtension() + suffix + ".png"));
                }
    if (! checks) return 0;

    int bad = 0;
    auto check = [&bad] (bool ok, const juce::String& t) { std::printf ("%s  %s\n", ok ? "PASS" : "FAIL", t.toRawUTF8()); if (! ok) ++bad; };
    ed.hover (nullptr); ed.setHelp (false);

    // UI signature 3: the icon bottom right opens the manual, and nothing covers it.
    juce::String why;
    check (svl::markLinkReachable (ed, "https://subverselab.com/plugins/kubbe/manual", why), "icon: " + why);

    // Every control is the front thing at its own centre: nothing lies over it.
    auto front = [&] (juce::Component* c) { auto* at = ed.getComponentAt (c->getBounds().getCentre()); return at == c; };
    for (auto& k : ed.allKnobs()) check (front (k.get()), k->name + " can be reached");
    for (int i = 0; i < 3; ++i) check (front (ed.spot ("place", i)), KubbeProcessor::placeNames[i] + " button can be reached");
    for (auto* id : { "freeze", "echoSync", "help" }) check (front (ed.spot (id)), juce::String (id) + " can be reached");

    // Buttons do what they say.
    for (int i : { 1, 2, 0 }) { ed.spot ("place", i)->onClick(); check (juce::roundToInt (get ("place")) == i, "clicking " + KubbeProcessor::placeNames[i] + " chooses it"); }
    ed.spot ("freeze")->onClick(); const bool held = get ("freeze") > 0.5f; ed.spot ("freeze")->onClick();
    check (held && get ("freeze") < 0.5f, "FREEZE goes on and off");
    ed.tickForTest();
    const bool dimInHammam = ! ed.spot ("echoSync")->isEnabled();
    set ("place", 2.0f); ed.tickForTest();
    check (dimInHammam && ed.spot ("echoSync")->isEnabled(), "ECHO SYNC stands dim outside VALLEY and works in it");
    set ("predelaySync", 3.0f); ed.tickForTest();
    check (! ed.knob ("predelay")->isEnabled() && ed.valueText (*ed.knob ("predelay")) == "125 ms", "SYNC 1/16 at 120 BPM: PRE-DELAY steps aside and reads 125 ms");
    set ("predelaySync", 0.0f); ed.tickForTest();

    // Double-click: every knob back to its default. Glide: a value the product sets is travelled to.
    int home = 0, glided = 0;
    for (auto& k : ed.allKnobs())
    {
        auto* q = proc.apvts.getParameter (k->id);
        const float def = q->getDefaultValue(), away = def > 0.5f ? 0.1f : 0.9f;
        k->glideHidden = true; k->settle();
        q->setValueNotifyingHost (away); k->settle();
        const double from = k->shownPosition();
        k->mouseDoubleClick (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), {}, {}, 0, 0, 0, 0, 0, k.get(), k.get(), {}, {}, {}, 2, false));
        home += std::abs (q->getValue() - def) < 0.001f ? 1 : 0;
        const double to = k->valueToProportionOfLength (k->getValue());
        k->glide(); const double one = k->shownPosition();
        for (int i = 0; i < 24; ++i) k->glide();
        glided += one > juce::jmin (from, to) && one < juce::jmax (from, to) && k->shownPosition() == to ? 1 : 0;
    }
    const int all = (int) ed.allKnobs().size();
    check (home == all, "double-click returns " + juce::String (home) + " of " + juce::String (all) + " knobs to the default");
    check (glided == all, juce::String (glided) + " of " + juce::String (all) + " knobs travel to a value the product sets, and settle on it");

    // The curve is measured in the background and arrives.
    set ("place", 1.0f); set ("decay", 3.0f);
    for (int i = 0; i < 200 && juce::String (ed.valueText (*ed.knob ("decay"))).getFloatValue() < 15.0f; ++i) { ed.tickForTest(); juce::Thread::sleep (10); }
    check (ed.valueText (*ed.knob ("decay")).getFloatValue() > 15.0f, "Cistern at DECAY x3 reads " + ed.valueText (*ed.knob ("decay")));

    // What one repaint costs, as the software renderer draws it.
    juce::Image face (juce::Image::ARGB, 2240, 880, true);
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    for (int i = 0; i < 20; ++i) { juce::Graphics g (face); g.addTransform (juce::AffineTransform::scale (2.0f)); ed.paintEntireComponent (g, true); }
    const auto t1 = juce::Time::getMillisecondCounterHiRes();
    for (int i = 0; i < 20; ++i) { juce::Graphics g (face); g.addTransform (juce::AffineTransform::scale (2.0f)); g.reduceClipRegion (75, 288, 76, 116); ed.paintEntireComponent (g, true); }
    std::printf ("      at 2x a full repaint takes %.1f ms, one turning knob %.2f ms\n", (t1 - t0) / 20.0, (juce::Time::getMillisecondCounterHiRes() - t1) / 20.0);
    std::printf ("\n%s\n", bad == 0 ? "ALL PASS" : (juce::String (bad) + " FAILED").toRawUTF8());
    return bad == 0 ? 0 : 3;
}
