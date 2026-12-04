/*  Draws the editor into a PNG without a screen, deterministically, so the layout can be checked without
    Screen Recording permission.

        ui_snapshot --out x.png [--crank 0..1] [--t seconds] [--fake-audio] [--glitch v] [--brutal v] [--mix v]
                    [--spin] [--scale 1.0] [--hover glitch|brutal|...|mark] [--crop x,y,w,h] [--bench] [--preset N] [--trip]

    --t steps the animation in 1/60 s frames from a fresh editor; --fake-audio feeds a synthetic signal into the
    visual FIFO (and counts as audio passing); --spin turns the crank's own visual spin on (off by default so a
    crank angle in a PNG is the parameter's angle). A bare first argument is taken as the output path.
*/
#include <BinaryData.h>
#include <JuceHeader.h>
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"

int main (int argc, char** argv)
{
    juce::String out;
    double t = 0.0, scale = 1.0;
    bool fake = false, spin = false, bench = false;
    juce::String crop;
    bool benchLive = false, checkAssets = false;
    int preset = -1;
    bool trip = false, checkV2 = false;
    int helpAt = -1;
    juce::String hover;
    std::vector<std::pair<const char*, float>> params;
    for (int i = 1; i < argc; ++i)
    {
        const juce::String a (argv[i]);
        auto next = [&] { return i + 1 < argc ? juce::String (argv[++i]) : juce::String(); };
        if (a == "--out") out = next();
        else if (a == "--t") t = next().getDoubleValue();
        else if (a == "--scale") scale = next().getDoubleValue();
        else if (a == "--fake-audio") fake = true;
        else if (a == "--spin") spin = true;
        else if (a == "--hover") hover = next();
        else if (a == "--crop") crop = next();
        else if (a == "--bench") bench = true;
        else if (a == "--bench-live") benchLive = true;
        else if (a == "--check-assets") checkAssets = true;
        else if (a == "--preset") preset = next().getIntValue();
        else if (a == "--trip") trip = true;
        else if (a == "--check-v2") checkV2 = true;
        else if (a == "--help") helpAt = next().getIntValue();
        else if (a == "--crank") params.push_back ({ kiymaIds::crank, next().getFloatValue() });
        else if (a == "--glitch") params.push_back ({ kiymaIds::glitch, next().getFloatValue() });
        else if (a == "--brutal") params.push_back ({ kiymaIds::brutal, next().getFloatValue() });
        else if (a == "--mix") params.push_back ({ kiymaIds::mix, next().getFloatValue() });
        else if (a == "--hold") params.push_back ({ kiymaIds::hold, 1.0f });
        else if (a == "--rev") params.push_back ({ kiymaIds::rev, 1.0f });
        else if (a == "--roll") params.push_back ({ kiymaIds::roll, 1.0f });
        else if (! a.startsWith ("--") && out.isEmpty()) out = a;
    }
    if (out.isEmpty() && ! bench && ! benchLive && ! checkAssets && ! checkV2)
        return 1;

    juce::ScopedJuceInitialiser_GUI init;
    KiymaProcessor processor;
    processor.prepareToPlay (48000.0, 512);
    for (const auto& p : params)
    {
        auto* par = processor.apvts.getParameter (p.first);
        par->setValueNotifyingHost (par->convertTo0to1 (p.second));
    }
    if (preset >= 0)
        processor.recallPreset (preset);   // raises the switch and writes its values
    if (checkAssets)
    {
        // the SubverseLab icon (14 Nov 2026, replaces the seal): brass pixels where the icon is drawn, and its link reachable
        KiymaProcessor proc;
        proc.prepareToPlay (48000.0, 512);
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
        auto* e = static_cast<KiymaEditor*> (ed.get());
        e->advance (0.0);
        const auto snap = e->createComponentSnapshot (e->getLocalBounds(), true, 2.0f);
        int fails = 0;
        long brass = 0;
        for (int y = 2 * 750; y < 2 * (750 + 34); ++y)       // 2.0: bottom right (kMarkRect 986, 750, 48 x 34)
            for (int x = 2 * 986; x < 2 * (986 + 48); ++x)
            {
                const auto c = snap.getPixelAt (x, y);
                if (c.getRed() > 150 && c.getGreen() > 110 && c.getBlue() < 120 && c.getRed() > c.getBlue() + 60) ++brass;
            }
        const bool brassOk = brass > 300;
        std::printf ("%s icon: %ld brass pixels in its 96 x 68 px area at 2x, bottom right (want > 300)\n", brassOk ? "PASS" : "FAIL", brass);
        fails += brassOk ? 0 : 1;
        std::function<juce::Component* (juce::Component&)> find = [&] (juce::Component& c) -> juce::Component*
        {
            if (c.getTitle() == "SubverseLab manual") return &c;
            for (auto* ch : c.getChildren()) if (auto* f = find (*ch)) return f;
            return nullptr;
        };
        auto* link = find (*e);
        e->setVisible (true);   // an editor made in a test is not on screen; a host shows it
        const auto centre = link != nullptr ? e->getLocalPoint (link, link->getLocalBounds().getCentre()) : juce::Point<int>();
        const bool linkOk = link != nullptr && e->getComponentAt (centre) == link && link->getBoundsInParent().getX() >= 900 && link->getBoundsInParent().getY() >= 700;
        std::printf ("%s icon link: %s, a click at its centre %s reaches it\n", linkOk ? "PASS" : "FAIL",
                     link != nullptr ? (link->getBoundsInParent().toString()).toRawUTF8() : "missing", linkOk ? "" : "NOT");
        fails += linkOk ? 0 : 1;
        int crestHits = 0;
        std::function<void (juce::Component&)> count = [&] (juce::Component& c) { if (c.getTitle() == "SubverseLab") ++crestHits; for (auto* ch : c.getChildren()) count (*ch); };
        count (*e);
        std::printf ("%s no seal link left (%d components titled \"SubverseLab\")\n", crestHits == 0 ? "PASS" : "FAIL", crestHits);
        fails += crestHits == 0 ? 0 : 1;
        return fails == 0 ? 0 : 1;
    }
    if (checkV2)
    {
        // 2.0 (UI signature 1, 2, 4, 5): knob glide on a recall, double-click to the loaded preset, help over the panel, hover summary
        int fails = 0;
        auto report = [&] (bool ok, const juce::String& what) { std::printf ("%s %s\n", ok ? "PASS" : "FAIL", what.toRawUTF8()); fails += ok ? 0 : 1; };
        KiymaProcessor proc;
        proc.prepareToPlay (48000.0, 512);
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
        auto* e = static_cast<KiymaEditor*> (ed.get());
        e->glideTicks (1);
        // DENSITY is continuous: default 0.40, GRISTLE (preset 3) sets 0.60. LENGTH is stepped (4 positions): one detent per tick.
        const float start = e->knobShown (0);
        const float lenStart = e->knobShown (3);
        proc.recallPreset (3);
        const float target = proc.apvts.getParameter (kiymaIds::glitch)->getValue();
        e->glideTicks (1);
        const float one = e->knobShown (0);
        const float lenOne = e->knobShown (3);
        int ticks = 1;
        while (e->knobShown (0) != target && ticks < 100) { e->glideTicks (1); ++ticks; }
        report (one > start && one < target, "glide: DENSITY after one tick " + juce::String (one, 3) + " (from " + juce::String (start, 3) + " to " + juce::String (target, 3) + "; the parameter is already there)");
        report (ticks <= 16, "glide: DENSITY settles at the target in " + juce::String (ticks) + " ticks (" + juce::String (ticks / 30.0, 2) + " s at 30 Hz, want <= 0.53 s)");
        report (lenOne > lenStart, "glide: LENGTH (stepped) moves one detent per tick: " + juce::String (lenStart, 3) + " -> " + juce::String (lenOne, 3));
        // a hand move does not glide
        auto* g = proc.apvts.getParameter (kiymaIds::glitch);
        g->setValueNotifyingHost (0.9f);
        e->glideTicks (1);
        report (std::abs (e->knobShown (0) - 0.9f) < 1.0e-6f, "a move that is not a recall (host or hand) is drawn at once: " + juce::String (e->knobShown (0), 3));
        // double-click: the loaded preset's value, even after the switch tripped; the factory value once the switch is dropped
        const float dc = e->doubleClickValue (0);
        report (proc.getActivePreset() == -1 && std::abs (dc - kiyma::kPresets[3].v[0]) < 1.0e-6f, "double-click after a trip: DENSITY returns to GRISTLE's " + juce::String (dc, 2) + " (factory 0.40)");
        proc.clearPreset();
        report (std::abs (e->doubleClickValue (0) - 0.40f) < 1.0e-6f && std::abs (e->doubleClickValue (7) - 0.0f) < 1.0e-6f, "switch dropped: double-click returns to the factory values (DENSITY 0.40, OUTPUT 0 dB)");
        proc.recallPreset (4);
        report (std::abs (e->doubleClickValue (7) - kiyma::kPresets[4].v[7]) < 1.0e-6f, "BONE loaded: OUTPUT double-click = " + juce::String (e->doubleClickValue (7), 1) + " dB");
        // hover summary
        e->setHover (kiymaIds::glitch);
        const auto s1 = e->summary();
        e->setHover ("crank");
        const auto s2 = e->summary();
        e->setHover ("mark");
        const auto s3 = e->summary();
        e->setHover ("");
        const auto s4 = e->summary();
        report (s1.startsWith ("DENSITY ") && s1.contains ("%") && s2.startsWith ("SHUFFLE") && s3.startsWith ("MANUAL") && s4.isEmpty(),
                "hover summary: \"" + s1 + "\" / \"" + s2 + "\" / \"" + s3 + "\" / empty when nothing is under the pointer");
        // help: opens over the panel, the window keeps its size, every popover inside the panel, closes
        const auto size0 = e->getBounds();
        bool inside = true;
        for (int i = 0; i < 14; ++i)
        {
            e->openHelp (i);
            inside = inside && juce::Rectangle<int> (0, 0, 1200, 800).contains (e->helpTipBounds());
        }
        report (e->helpOpen() && inside && e->getBounds() == size0, "help: 14 popovers (HOLD, REV, ROLL added), each inside the 1200 x 800 panel; the window stays " + size0.toString());
        e->closeHelp();
        report (! e->helpOpen(), "help: closes");
        // HOLD, REV, ROLL (2.0, where the maker's plate was): reachable at their centres, a click toggles the parameter, a second click clears it
        e->setVisible (true);
        for (auto* id : { kiymaIds::hold, kiymaIds::rev, kiymaIds::roll })
        {
            auto* par = proc.apvts.getParameter (id);
            const juce::String sid (id), tag = sid == kiymaIds::hold ? "HOLD" : sid == kiymaIds::rev ? "REV" : "ROLL";
            juce::Component* btn = nullptr;
            std::function<void (juce::Component&)> findBtn = [&] (juce::Component& c) { if (c.getTitle() == tag) btn = &c; for (auto* ch : c.getChildren()) findBtn (*ch); };
            findBtn (*e);
            if (btn == nullptr) { report (false, tag + ": button missing"); continue; }
            const auto centre = e->getLocalPoint (btn, btn->getLocalBounds().getCentre());
            const bool reach = e->getComponentAt (centre) == btn;
            auto click = [&]
            {
                const auto pos = btn->getLocalBounds().getCentre().toFloat();
                const auto now = juce::Time::getCurrentTime();
                juce::MouseEvent me (juce::Desktop::getInstance().getMainMouseSource(), pos, {}, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, btn, btn, now, pos, now, 1, false);
                btn->mouseDown (me);
                btn->mouseUp (me);
            };
            const float v0 = par->getValue();
            click();
            const float v1 = par->getValue();
            e->setHover (id);
            const auto line = e->summary();
            click();
            const float v2 = par->getValue();
            e->setHover ("");
            report (reach && v0 < 0.5f && v1 > 0.5f && v2 < 0.5f && line.startsWith (tag + " ON"),
                    tag + ": at " + btn->getBoundsInParent().toString() + " a click turns it on, a second off; hover: \"" + line + "\"");
        }
        {   // the record label carries no letter any more, the plate under the decal is gone: the button strip shows HOLD, REV, ROLL instead
            int plate = 0;
            std::function<void (juce::Component&)> cnt = [&] (juce::Component& c) { if (c.getTitle().containsIgnoreCase ("edition")) ++plate; for (auto* ch : c.getChildren()) cnt (*ch); };
            cnt (*e);
            report (plate == 0, "no edition plate or seal component left");
        }
        return fails == 0 ? 0 : 1;
    }
    if (benchLive)
    {
        // the real tick loop (30 Hz cap, dirty regions only), 300 ticks, a fresh editor per run
        for (bool silent : { false, true })
            for (float scale : { 1.0f, 2.0f })
            {
                KiymaProcessor proc;
                proc.prepareToPlay (48000.0, 512);
                for (const auto& p : params)
                {
                    auto* par = proc.apvts.getParameter (p.first);
                    par->setValueNotifyingHost (par->convertTo0to1 (p.second));
                }
                std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
                const auto r = static_cast<KiymaEditor*> (ed.get())->benchLive (scale, 300, silent);
                std::printf ("bench-live %.0fx %s: %d ticks at 30 Hz, painted %d (%.1f frames/s), mean %.2f ms p95 %.2f ms per painted tick, main-thread share %.1f %%, painted after 0.5 s: %d, after 1.5 s: %d\n",
                             scale, silent ? "idle (silence)" : "animating (fake audio)", r.frames, r.painted, r.paintedPerSecond, r.meanMs, r.p95Ms, r.sharePercent, r.paintedAfter05, r.paintedAfter15);
            }
        return 0;
    }
    std::unique_ptr<juce::AudioProcessorEditor> base (processor.createEditor());
    auto* editor = static_cast<KiymaEditor*> (base.get());
    if (bench)
    {
        editor->setFakeAudio (true);
        for (float scale : { 1.0f, 2.0f })
        {
            double mean = 0, p95 = 0, build = 0;
            editor->bench (scale, 120, mean, p95, build);
            std::printf ("bench %.0fx: %d x %d px, 120 frames, mean %.2f ms, p95 %.2f ms per frame (animation step + paint); static layers built once in %.1f ms\n", scale, (int) (1200 * scale), (int) (800 * scale), mean, p95, build);
        }
        return 0;
    }
    editor->setFakeAudio (fake);
    editor->setSpinEnabled (spin);
    editor->setHover (hover);
    editor->advance (t);
    if (helpAt >= 0)
        editor->openHelp (helpAt);
    if (hover.isNotEmpty())
        editor->summary();   // one tick: the hover line is drawn
    if (trip)
    {
        // a breaker trip: move a preset parameter 0.1 away, then show the frame once the snap has finished (every switch down)
        auto* g = processor.apvts.getParameter (kiymaIds::glitch);
        g->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, g->getValue() + (g->getValue() > 0.5f ? -0.1f : 0.1f)));
        editor->advance (0.25);
    }

    auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, (float) scale);
    if (crop.isNotEmpty())
    {
        const auto v = juce::StringArray::fromTokens (crop, ",", "");
        image = image.getClippedImage (juce::Rectangle<int> (juce::roundToInt (v[0].getFloatValue() * (float) scale), juce::roundToInt (v[1].getFloatValue() * (float) scale),
                                                              juce::roundToInt (v[2].getFloatValue() * (float) scale), juce::roundToInt (v[3].getFloatValue() * (float) scale)));
    }
    juce::File file { out };
    file.deleteFile();
    juce::FileOutputStream stream (file);
    juce::PNGImageFormat().writeImageToStream (image, stream);
    std::printf ("editor %d x %d, t %.2f -> %s (%d x %d)\n", editor->getWidth(), editor->getHeight(), t, out.toRawUTF8(), image.getWidth(), image.getHeight());
    return 0;
}
