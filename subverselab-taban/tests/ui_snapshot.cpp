/*  Draws the TABAN editor into a PNG without a screen, and checks the interface signature.

        ui_snapshot --out x.png [--target dB] [--lift dB] [--cut dB] [--speed ms] [--output dB] [--in 0|1]
                    [--signal dBFS] [--hz 1000] [--scale 2] [--help 1] [--hover target|lift|cut|speed|output|in|gain|help|mark]
                    [--legacy-floor dB] [--notice crash|update]

    --signal runs two seconds of a tone at that RMS level through the processor first, so the bars and the GAIN
    read-out show what they would in a host. --legacy-floor loads a TABAN 1.x session holding that FLOOR.
    Checks (exit code = failures): the icon link (signature 3), a value set by the product glides and settles
    (signature 1), double-click goes to the default (2), help does not resize the window (4), the hover line (5),
    and a 1.x session opens as it sounded.
*/
#include <JuceHeader.h>
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"

namespace
{
int fails = 0;
void report (bool ok, const char* name, const juce::String& why)
{
    std::printf ("%s %s: %s\n", ok ? "PASS" : "FAIL", name, why.toRawUTF8());
    fails += ok ? 0 : 1;
}
float value (TabanAudioProcessor& p, const char* id) { return p.apvts.getRawParameterValue (id)->load(); }
}

int main (int argc, char** argv)
{
    juce::String out, hover, notice;
    float scale = 1.0f, signalDb = -200.0f, hz = 1000.0f, legacyFloor = 999.0f;
    bool help = false;
    std::vector<std::pair<juce::String, float>> params;
    for (int i = 1; i < argc; ++i)
    {
        const juce::String a (argv[i]);
        auto next = [&] { return i + 1 < argc ? juce::String (argv[++i]) : juce::String(); };
        if (a == "--out") out = next();
        else if (a == "--scale") scale = next().getFloatValue();
        else if (a == "--signal") signalDb = next().getFloatValue();
        else if (a == "--hz") hz = next().getFloatValue();
        else if (a == "--help") help = next().getIntValue() != 0;
        else if (a == "--hover") hover = next();
        else if (a == "--legacy-floor") legacyFloor = next().getFloatValue();
        else if (a == "--notice") notice = next();
        else if (a.startsWith ("--")) params.push_back ({ a.substring (2), next().getFloatValue() });
    }
    if (out.isEmpty())
    {
        std::printf ("usage: ui_snapshot --out x.png [--target dB] [--lift dB] [--cut dB] [--speed ms] [--output dB] [--in 0|1]\n"
                     "                   [--signal dBFS] [--hz 1000] [--scale 2] [--help 1] [--hover name] [--legacy-floor dB]\n");
        return 1;
    }

    juce::ScopedJuceInitialiser_GUI init;
    TabanAudioProcessor processor;
    processor.prepareToPlay (48000.0, 512);

    // A TABAN 1.x session: <Parameters><PARAM id="floor" value=".."/><PARAM id="output" ../><PARAM id="in" ../></Parameters>
    auto legacy = [&] (float floorDb)
    {
        juce::XmlElement x ("Parameters");
        for (auto [id, v] : { std::pair<const char*, float> { "floor", floorDb }, { "output", 0.0f }, { "in", 1.0f } })
        {
            auto* c = x.createNewChildElement ("PARAM");
            c->setAttribute ("id", id);
            c->setAttribute ("value", v);
        }
        juce::MemoryBlock mb;
        juce::AudioProcessor::copyXmlToBinary (x, mb);
        processor.setStateInformation (mb.getData(), (int) mb.getSize());
    };
    {
        legacy (-60.0f);
        const bool offOk = value (processor, "lift") == 0.0f && value (processor, "cut") == 0.0f;
        legacy (-12.0f);
        const bool onOk = std::abs (value (processor, "target") + 15.0f) < 0.05f && value (processor, "lift") == 24.0f
                       && value (processor, "cut") == 0.0f && std::abs (value (processor, "speed") - 60.0f) < 0.5f;
        report (offOk && onOk, "legacy 1.x session",
                juce::String::formatted ("FLOOR OFF -> ranges 0 %s; FLOOR -12 -> TARGET %.1f LIFT %.1f CUT %.1f SPEED %.0f",
                                         offOk ? "ok" : "WRONG", value (processor, "target"), value (processor, "lift"),
                                         value (processor, "cut"), value (processor, "speed")));
        // back to a fresh state
        for (auto* p : processor.getParameters())
            if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p)) r->setValueNotifyingHost (r->getDefaultValue());
    }
    if (legacyFloor < 900.0f) legacy (legacyFloor);

    for (const auto& [id, v] : params)
        if (auto* p = processor.apvts.getParameter (id))
            p->setValueNotifyingHost (p->convertTo0to1 (v));

    std::unique_ptr<juce::AudioProcessorEditor> ed (processor.createEditor());
    auto* e = static_cast<TabanAudioProcessorEditor*> (ed.get());
    e->advance (0.0f);

    // Signature 1: a value the product sets glides (one tick between, then settles); signature 2: double-click default.
    {
        auto* s = e->sliderFor ("lift");
        auto* p = processor.apvts.getParameter ("lift");
        const float before = value (processor, "lift"), goal = before > 12.0f ? 2.0f : 22.0f;
        p->setValueNotifyingHost (p->convertTo0to1 (goal));
        e->advance (1.0f / 30.0f);
        const double one = s->shownValue();
        int ticks = 1;
        while (ticks < 60 && std::abs (s->shownValue() - goal) > 1.0e-6) { e->advance (1.0f / 30.0f); ++ticks; }
        const bool between = (one - before) * (goal - one) > 0.0;
        report (between && ticks <= 20, "glide", juce::String::formatted ("%.1f -> %.1f: after one tick %.2f, settled in %d ticks (%.2f s)",
                                                                          before, goal, one, ticks, ticks / 30.0));
        p->setValueNotifyingHost (p->convertTo0to1 (before));
        for (int i = 0; i < 30; ++i) e->advance (1.0f / 30.0f);
        bool dc = true; juce::String why;
        for (auto id : { "target", "lift", "cut", "speed", "output" })
        {
            auto* sl = e->sliderFor (id);
            auto* pp = processor.apvts.getParameter (id);
            const double def = pp->convertFrom0to1 (pp->getDefaultValue());
            dc = dc && sl->isDoubleClickReturnEnabled() && std::abs (sl->getDoubleClickReturnValue() - def) < 1.0e-6;
            why << id << " " << sl->getDoubleClickReturnValue() << "  ";
        }
        report (dc, "double-click default", why);
    }

    // Typed values go through the parameter's own reader.
    {
        auto* p = processor.apvts.getParameter ("speed");
        const bool ok = std::abs (p->convertFrom0to1 (p->getValueForText ("0.4 s")) - 400.0f) < 0.6f
                     && std::abs (p->convertFrom0to1 (p->getValueForText ("150")) - 150.0f) < 0.6f;
        auto* t = processor.apvts.getParameter ("target");
        const bool ok2 = std::abs (t->convertFrom0to1 (t->getValueForText (juce::String (juce::CharPointer_UTF8 ("\xe2\x88\x92" "12.5 dBFS")))) + 12.5f) < 0.05f;
        report (ok && ok2, "type-in", "\"0.4 s\" -> 400 ms, \"150\" -> 150 ms, \"-12.5 dBFS\" (U+2212) -> -12.5");
    }

    // Signature 4 and 5.
    {
        const int w = e->getWidth(), h = e->getHeight();
        e->showHelp (true);
        const bool same = e->getWidth() == w && e->getHeight() == h && e->helpShown();
        e->showHelp (false);
        report (same, "help in place", juce::String::formatted ("%d x %d with help open", w, h));
        juce::String all; bool ok = true;
        for (auto n : { "target", "lift", "cut", "speed", "output", "in", "gain", "help", "mark" })
        {
            const auto t = e->hoverText (n);
            ok = ok && t.isNotEmpty();
            all << t << " | ";
        }
        report (ok, "hover lines", all);
    }

    // The RIDE's stops: with both at 0 they meet on one line; just above it takes LIFT, just below CUT, and the
    // moving fader cap between them takes no click.
    {
        auto* pl = processor.apvts.getParameter ("lift");
        auto* pc = processor.apvts.getParameter ("cut");
        const float l0 = pl->getValue(), c0 = pc->getValue();
        pl->setValueNotifyingHost (0.0f); pc->setValueNotifyingHost (0.0f);
        e->setVisible (true);   // hit tests need a visible root, as in a host window
        for (int i = 0; i < 40; ++i) e->advance (1.0f / 30.0f);
        auto* ls = e->sliderFor ("lift"); auto* cs = e->sliderFor ("cut");
        const auto line = ls->getBounds().getX() + ls->getWidth() / 2;
        const int y0 = ls->getY() + (int) std::lround (ls->getPositionOfValue (0.0));
        auto* above = e->getComponentAt (line + 20, y0 - 4);
        auto* below = e->getComponentAt (line + 20, y0 + 4);
        pl->setValueNotifyingHost (pl->convertTo0to1 (12.0f)); pc->setValueNotifyingHost (pc->convertTo0to1 (12.0f));
        for (int i = 0; i < 40; ++i) e->advance (1.0f / 30.0f);
        const int yl = ls->getY() + (int) std::lround (ls->getPositionOfValue (12.0));
        const int yc = cs->getY() + (int) std::lround (cs->getPositionOfValue (12.0));
        auto* onLift = e->getComponentAt (line + 20, yl);
        auto* onCut  = e->getComponentAt (line + 20, yc);
        auto* middle = e->getComponentAt (line, (yl + yc) / 2);
        const bool ok = above == ls && below == cs && onLift == ls && onCut == cs && middle != ls && middle != cs;
        report (ok, "ride stops", juce::String::formatted ("at 0/0: above %s, below %s; at 12/12: lift y %d %s, cut y %d %s, centre %s",
                above == ls ? "LIFT" : "other", below == cs ? "CUT" : "other", yl, onLift == ls ? "LIFT" : "other",
                yc, onCut == cs ? "CUT" : "other", (middle != ls && middle != cs) ? "free" : "TAKEN"));
        pl->setValueNotifyingHost (l0); pc->setValueNotifyingHost (c0);
        for (int i = 0; i < 40; ++i) e->advance (1.0f / 30.0f);
    }

    if (signalDb > -150.0f)
    {
        juce::AudioBuffer<float> buf (2, 512);
        juce::MidiBuffer midi;
        const float a = juce::Decibels::decibelsToGain (signalDb + 3.0103f);
        for (int b = 0, n = 0; b < 188; ++b)
        {
            for (int i = 0; i < 512; ++i, ++n)
                for (int c = 0; c < 2; ++c)
                    buf.setSample (c, i, a * std::sin (2.0f * juce::MathConstants<float>::pi * hz * (float) n / 48000.0f));
            processor.processBlock (buf, midi);
            e->advance (512.0f / 48000.0f);
        }
    }
    else
        e->advance (0.0f);
    if (help) e->showHelp (true);
    if (hover.isNotEmpty()) e->forceHover (hover);
    if (notice == "crash") e->forceNotice (svl::connect::Connect::Line::crash);
    if (notice == "update") e->forceNotice (svl::connect::Connect::Line::update, "2.1.1");

    const auto img = e->createComponentSnapshot (e->getLocalBounds(), true, scale);
    juce::File f (juce::File::getCurrentWorkingDirectory().getChildFile (out));
    f.deleteFile();
    juce::FileOutputStream os (f);
    if (! os.openedOk() || ! juce::PNGImageFormat().writeImageToStream (img, os))
    {
        std::printf ("could not write %s\n", out.toRawUTF8());
        return 99;
    }
    std::printf ("wrote %s (%d x %d)  gain %.2f dB, in %.2f, out %.2f dBFS\n", f.getFullPathName().toRawUTF8(), img.getWidth(), img.getHeight(),
                 processor.getGainDb(), processor.getInputDb(), processor.getOutputDb());
    // UI signature 3 (14 Nov 2026): the icon bottom right opens the manual, and nothing covers it.
    juce::String why;
    e->showHelp (false);
    const bool linkOk = svl::markLinkReachable (*e, "https://subverselab.com/plugins/taban/manual", why);
    report (linkOk, "marklink", why);
    return fails;
}
