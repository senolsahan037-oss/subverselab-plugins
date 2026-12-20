/*  ALEV 2.0.0: draws the console panel into PNGs without a screen, after real programme has gone through the real
    processor (the VUs and the ember show what the engine measured), and checks the panel.

        ui_snapshot [outdir] [scale]   (default docs/ui/v2; scale > 1 also writes <name>_<scale>x.png)

      alev2_default.png  : factory settings, drum loop
      alev2_hot.png      : DRIVE 90 / 70 / 100, INPUT +6 dB, DYNAMICS +50 %
      alev2_cold.png     : no audio, all DRIVE 0, MIX 0 (dark ember)
      alev2_bands.png    : MID SOLO, HIGH BYPASS, LOW CLASSIC, BLEND 60, LEVEL -6 / +4, crossovers 120 Hz / 5 kHz
      alev2_legacy.png   : a 1.x session loaded (bands open in CLASSIC)
      alev2_hover.png    : the pointer on LOW DRIVE (hover summary bottom left)
      alev2_help.png     : "?" open (help popovers)
      alev2_notice_crash.png / alev2_notice_update.png : the SvlConnect line bottom centre (forced)

    The programme: a 4 s drum-like loop generated here (55 Hz kick, noise snare, hats, peak -3 dBFS), 512-sample blocks
    at 48 kHz; the editor's 30 Hz timer is called every 1600 samples. Prints [PASS]/[FAIL]; exit code = failures.
*/
#include <JuceHeader.h>
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "../Source/Theme.h"
#include <cstdio>
#include <functional>

namespace
{
int gFail = 0;
void check (bool ok, const juce::String& what)
{
    std::printf ("[%s] %s\n", ok ? "PASS" : "FAIL", what.toRawUTF8());
    if (! ok) ++gFail;
}

constexpr double kRate = 48000.0;
constexpr int kBlock = 512, kTickEvery = 1600;
const juce::String kUrl = "https://subverselab.com/plugins/alev/manual";

juce::AudioBuffer<float> drumLoop()
{
    const int n = (int) (4.0 * kRate);
    juce::AudioBuffer<float> b (2, n);
    b.clear();
    uint32_t seed = 0x12345678u;
    auto noise = [&seed] { seed = seed * 1664525u + 1013904223u; return (float) ((double) seed / 4294967296.0) * 2.0f - 1.0f; };
    const int beat = (int) (0.5 * kRate), eighth = beat / 2;
    float prevNoise = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        const int inBeat = i % beat, beatIdx = i / beat, inEighth = i % eighth;
        const float tb = (float) inBeat / (float) kRate, te = (float) inEighth / (float) kRate;
        const float f0 = 55.0f, drop = 1.5f, tau = 0.03f;
        const float phase = 2.0f * juce::MathConstants<float>::pi * f0 * (tb + drop * tau * (1.0f - std::exp (-tb / tau)));
        float s = 0.9f * std::sin (phase) * std::exp (-tb / 0.25f);
        const float nz = noise();
        if (beatIdx % 2 == 1)
            s += 0.45f * nz * std::exp (-tb / 0.12f) + 0.25f * std::sin (2.0f * juce::MathConstants<float>::pi * 185.0f * tb) * std::exp (-tb / 0.08f);
        const float hp = nz - prevNoise;
        prevNoise = nz;
        s += 0.12f * hp * std::exp (-te / 0.03f);
        b.setSample (0, i, s);
        b.setSample (1, i, s);
    }
    const float peak = b.getMagnitude (0, n);
    if (peak > 0.0f) b.applyGain (std::pow (10.0f, -3.0f / 20.0f) / peak);
    return b;
}

void setParam (KorAudioProcessor& p, const juce::String& id, float v)
{
    auto* prm = p.apvts.getParameter (id);
    prm->setValueNotifyingHost (prm->convertTo0to1 (v));
}
float raw (KorAudioProcessor& p, const juce::String& id) { return p.apvts.getRawParameterValue (id)->load(); }

juce::MouseEvent mouseAt (juce::Component& c, juce::Point<float> pos, juce::Point<float> downPos, juce::ModifierKeys m, int clicks)
{
    const auto now = juce::Time::getCurrentTime();
    return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), pos, m,
                             juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation, juce::MouseInputSource::defaultRotation,
                             juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY, &c, &c, now, downPos, now, clicks, pos != downPos);
}

void drag (KorEditor& ed, juce::Point<float> at, float dy)
{
    const juce::ModifierKeys btn (juce::ModifierKeys::leftButtonModifier);
    ed.mouseDown (mouseAt (ed, at, at, btn, 1));
    ed.mouseDrag (mouseAt (ed, at.translated (0.0f, dy * 0.5f), at, btn, 1));
    ed.mouseDrag (mouseAt (ed, at.translated (0.0f, dy), at, btn, 1));
    ed.mouseUp (mouseAt (ed, at.translated (0.0f, dy), at, juce::ModifierKeys(), 1));
}
void click (KorEditor& ed, juce::Point<float> at)
{
    ed.mouseDown (mouseAt (ed, at, at, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier), 1));
    ed.mouseUp (mouseAt (ed, at, at, juce::ModifierKeys(), 1));
}

/** Where a user grabs a control: knob centre, fader cap, button centre. */
juce::Point<float> grab (const KorEditor& ed, const juce::String& id, KorAudioProcessor& proc)
{
    const auto* c = ed.find (id);
    if (c == nullptr) return {};
    if (c->kind == KorEditor::Kind::fader)
    {
        const float v = proc.apvts.getParameter (c->paramId)->getValue();
        return { c->centre.x, 668.0f - v * (668.0f - 528.0f) };
    }
    return c->centre;
}

bool save (const juce::Image& img, const juce::File& f)
{
    f.deleteFile();
    juce::FileOutputStream out (f);
    juce::PNGImageFormat png;
    return out.openedOk() && png.writeImageToStream (img, out);
}

juce::String legacyStateXml()
{
    // What ALEV 1.0.1 saved (apvts state "ALEV", 1.x ids only).
    return "<ALEV><PARAM id=\"high\" value=\"0.55\"/><PARAM id=\"link\" value=\"1.0\"/><PARAM id=\"low\" value=\"0.7\"/>"
           "<PARAM id=\"mid\" value=\"0.4\"/><PARAM id=\"mix\" value=\"0.8\"/></ALEV>";
}

void loadXml (KorAudioProcessor& p, const juce::String& xml)
{
    juce::MemoryBlock mb;
    if (auto e = juce::parseXML (xml)) juce::AudioProcessor::copyXmlToBinary (*e, mb);
    p.setStateInformation (mb.getData(), (int) mb.getSize());
}

void run (const juce::AudioBuffer<float>& loop, const std::function<void (KorAudioProcessor&)>& setup,
          const std::function<void (KorAudioProcessor&, KorEditor&)>& done, bool silent = false)
{
    KorAudioProcessor proc;
    proc.setRateAndBufferSizeDetails (kRate, kBlock);
    proc.prepareToPlay (kRate, kBlock);
    setup (proc);
    std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
    auto& editor = *static_cast<KorEditor*> (ed.get());
    editor.settle();
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> buf (2, kBlock);
    int sinceTick = 0;
    for (int pass = 0; pass < 2; ++pass)
        for (int off = 0; off + kBlock <= loop.getNumSamples(); off += kBlock)
        {
            for (int c = 0; c < 2; ++c)
                if (silent) buf.clear (c, 0, kBlock); else buf.copyFrom (c, 0, loop, c, off, kBlock);
            proc.processBlock (buf, midi);
            if ((sinceTick += kBlock) >= kTickEvery) { sinceTick -= kTickEvery; editor.timerCallback(); }
        }
    done (proc, editor);
}

int greenPixels (const juce::Image& img)
{
    // "Yeşil arka plan gitsin": count clearly green pixels (G well above R and B).
    int n = 0;
    juce::Image::BitmapData d (img, juce::Image::BitmapData::readOnly);
    for (int y = 0; y < img.getHeight(); y += 2)
        for (int x = 0; x < img.getWidth(); x += 2)
        {
            const auto c = d.getPixelColour (x, y);
            if (c.getGreen() > c.getRed() + 14 && c.getGreen() > c.getBlue() + 14) ++n;
        }
    return n;
}
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File dir (argc > 1 ? juce::File::getCurrentWorkingDirectory().getChildFile (argv[1])
                                   : juce::File::getCurrentWorkingDirectory().getChildFile ("docs/ui/v2"));
    const float hiScale = argc > 2 ? (float) std::atof (argv[2]) : 1.0f;
    dir.createDirectory();
    const auto loop = drumLoop();

    struct Shot { const char* file; std::function<void (KorAudioProcessor&)> setup; bool silent = false; juce::String hover; bool help = false;
                  svl::connect::Connect::Line notice = svl::connect::Connect::Line::none; };
    const std::vector<Shot> shots {
        { "alev2_default.png", [] (KorAudioProcessor&) {} },
        { "alev2_hot.png", [] (KorAudioProcessor& p) { setParam (p, "low", 0.9f); setParam (p, "mid", 0.7f); setParam (p, "high", 1.0f);
                                                        setParam (p, "in", 6.0f); setParam (p, "dyn", 0.5f); } },
        { "alev2_cold.png", [] (KorAudioProcessor& p) { setParam (p, "low", 0.0f); setParam (p, "mid", 0.0f); setParam (p, "high", 0.0f); setParam (p, "mix", 0.0f); }, true },
        { "alev2_bands.png", [] (KorAudioProcessor& p) { setParam (p, "solo_mid", 1.0f); setParam (p, "byp_high", 1.0f); setParam (p, "type_low", 1.0f);
                                                          setParam (p, "bmix_low", 0.6f); setParam (p, "lvl_low", -6.0f); setParam (p, "lvl_mid", 4.0f);
                                                          setParam (p, "xlo", 120.0f); setParam (p, "xhi", 5000.0f); } },
        { "alev2_legacy.png", [] (KorAudioProcessor& p) { loadXml (p, legacyStateXml()); } },
        // Site room "heat" moods (owner 2026-12-07: "altlar / ortalar / üstler ısınmış"): one band driven, the other two at DRIVE 0.
        { "alev2_heat_low.png",  [] (KorAudioProcessor& p) { setParam (p, "low", 0.9f); setParam (p, "mid", 0.0f); setParam (p, "high", 0.0f); } },
        { "alev2_heat_mid.png",  [] (KorAudioProcessor& p) { setParam (p, "low", 0.0f); setParam (p, "mid", 0.9f); setParam (p, "high", 0.0f); } },
        { "alev2_heat_high.png", [] (KorAudioProcessor& p) { setParam (p, "low", 0.0f); setParam (p, "mid", 0.0f); setParam (p, "high", 0.9f); } },
        { "alev2_hover.png", [] (KorAudioProcessor&) {}, false, "low" },
        { "alev2_glue.png", [] (KorAudioProcessor& p) { setParam (p, "glue", 0.6f); }, false, "glue" },
        { "alev2_help.png", [] (KorAudioProcessor&) {}, false, {}, true },
        { "alev2_notice_crash.png", [] (KorAudioProcessor&) {}, false, {}, false, svl::connect::Connect::Line::crash },
        { "alev2_notice_update.png", [] (KorAudioProcessor&) {}, false, {}, false, svl::connect::Connect::Line::update },
    };
    for (const auto& shot : shots)
    {
        run (loop, shot.setup, [&] (KorAudioProcessor& proc, KorEditor& editor)
        {
            if (shot.hover.isNotEmpty()) editor.setHoverForSnapshot (shot.hover);
            if (shot.help) editor.setHelpOpen (true);
            if (shot.notice != svl::connect::Connect::Line::none) editor.forceNoticeForSnapshot (shot.notice, "2.4.4");
            const auto image = editor.createComponentSnapshot (editor.getLocalBounds(), true, 1.0f);
            check (save (image, dir.getChildFile (shot.file)), juce::String ("write ") + shot.file);
            std::printf ("       %s: VU %.1f / %.1f / %.1f dBFS into the stages, glow %.2f / %.2f / %.2f\n", shot.file,
                         (double) proc.vuDb (0), (double) proc.vuDb (1), (double) proc.vuDb (2), (double) proc.glow (0), (double) proc.glow (1), (double) proc.glow (2));
            if (hiScale > 1.0f)
            {
                const auto hi = editor.createComponentSnapshot (editor.getLocalBounds(), true, hiScale);
                check (save (hi, dir.getChildFile (juce::String (shot.file).replace (".png", "_" + juce::String ((int) hiScale) + "x.png"))), "write hi-res");
            }
            const int greens = greenPixels (image);
            check (greens == 0, juce::String (shot.file) + ": clearly green pixels " + juce::String (greens) + " (want 0)");
            juce::String why;
            check (svl::markLinkReachable (editor, kUrl, why), "marklink: " + why);
            if (shot.hover.isNotEmpty())
                check (editor.hoverText (shot.hover).startsWith (shot.hover == "glue" ? "GLUE 60 %" : "LOW DRIVE 30 %"), "hover line: " + editor.hoverText (shot.hover));
        }, shot.silent);
    }

    // Size, every control: hit at its centre, a drag moves only it (with one gesture), double-click returns its default.
    {
        KorAudioProcessor proc;
        proc.prepareToPlay (kRate, kBlock);
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
        auto& editor = *static_cast<KorEditor*> (ed.get());
        check (editor.getWidth() == KorEditor::kW && editor.getHeight() == KorEditor::kH && ! editor.isResizable(),
               "editor " + juce::String (editor.getWidth()) + " x " + juce::String (editor.getHeight()) + " fixed (want 1200 x 760, fits 1920 x 1080 with the dock)");
        int knobs = 0, toggles = 0;
        for (const auto& c0 : editor.controls())
        {
            const auto c = c0;   // copy: the vector is not changed, but keep the test independent of it
            const auto at = grab (editor, c.id, proc);
            const int hit = editor.controlIndexAt (at);
            const bool hitOk = hit >= 0 && editor.controls()[(size_t) hit].id == c.id;
            check (hitOk, c.id + ": a click at (" + juce::String (at.x, 0) + "," + juce::String (at.y, 0) + ") reaches it");
            check (editor.hoverText (c.id).isNotEmpty() && juce::GlyphArrangement::getStringWidth (Theme::textEm (12.0f), editor.hoverText (c.id)) < 1060.0f,
                   c.id + ": hover line fits the rail: \"" + editor.hoverText (c.id) + "\"");
            auto* prm = proc.apvts.getParameter (c.paramId);
            if (c.kind == KorEditor::Kind::bigKnob || c.kind == KorEditor::Kind::smallKnob || c.kind == KorEditor::Kind::fader)
            {
                ++knobs;
                const float before = prm->getValue();
                const float dir = before > 0.5f ? 1.0f : -1.0f;   // down from the top half, up from the bottom half
                drag (editor, at, 40.0f * dir);
                const float moved = prm->getValue() - before;
                check (std::abs (moved) > 0.05f && (moved > 0) == (dir < 0), c.id + ": a 40 px drag moves it " + juce::String (moved * 100.0f, 1) + " %");
                editor.mouseDoubleClick (mouseAt (editor, grab (editor, c.id, proc), grab (editor, c.id, proc), juce::ModifierKeys(), 2));
                check (std::abs (prm->getValue() - prm->getDefaultValue()) < 1.0e-6f, c.id + ": double-click returns the default (" + prm->getCurrentValueAsText() + ")");
            }
            else if (c.kind == KorEditor::Kind::toggle && c.choiceIndex < 0)
            {
                ++toggles;
                const float before = prm->getValue();
                click (editor, at);
                check (prm->getValue() != before, c.id + ": a click switches it (" + prm->getCurrentValueAsText() + ")");
                click (editor, at);
                check (prm->getValue() == before, c.id + ": a second click switches it back");
            }
            else
            {
                click (editor, at);
                check (juce::roundToInt (prm->convertFrom0to1 (prm->getValue())) == c.choiceIndex, c.id + ": a click chooses it (" + prm->getCurrentValueAsText() + ")");
            }
        }
        check (knobs == 16 && toggles == 7, "controls: " + juce::String (knobs) + " knobs/faders (want 16, GLUE since 2026-12-20), " + juce::String (toggles) + " buttons (want 7)");
        // Leave everything at defaults for the next block.
        for (auto* p : proc.getParameters()) p->setValueNotifyingHost (p->getDefaultValue());
    }

    // LINK and GANG on the DRIVE knobs.
    {
        KorAudioProcessor proc;
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
        auto& editor = *static_cast<KorEditor*> (ed.get());
        click (editor, editor.find ("link:1")->centre);
        check (juce::roundToInt (raw (proc, "link")) == 1, "LINK chosen");
        drag (editor, editor.find ("low")->centre, -48.0f);   // 48 / 240 = +20 %
        check (std::abs (raw (proc, "low") - 0.50f) < 0.003f && std::abs (raw (proc, "mid") - 0.44f) < 0.003f && std::abs (raw (proc, "high") - 0.298f) < 0.003f,
               "LINK drag on LOW +20 %: " + juce::String (raw (proc, "low") * 100.0f, 1) + " / " + juce::String (raw (proc, "mid") * 100.0f, 1) + " / "
                   + juce::String (raw (proc, "high") * 100.0f, 1) + " % (want 50 / 44 / 29.8)");
        click (editor, editor.find ("link:2")->centre);
        for (auto id : { "low", "mid", "high" }) setParam (proc, id, 0.30f);
        drag (editor, editor.find ("mid")->centre, 48.0f);
        check (std::abs (raw (proc, "low") - 0.10f) < 0.003f && std::abs (raw (proc, "mid") - 0.10f) < 0.003f && std::abs (raw (proc, "high") - 0.10f) < 0.003f,
               "GANG drag on MID -20 %: all three at " + juce::String (raw (proc, "low") * 100.0f, 1) + " / " + juce::String (raw (proc, "mid") * 100.0f, 1) + " / "
                   + juce::String (raw (proc, "high") * 100.0f, 1) + " % (want 10)");
        const float lvBefore = raw (proc, "lvl_low");
        drag (editor, grab (editor, "bmix_low", proc), 40.0f);
        check (raw (proc, "lvl_low") == lvBefore && std::abs (raw (proc, "low") - 0.10f) < 0.003f, "GANG moves only the DRIVE knobs");
    }

    // UI signature 1: a value the host sets glides (30 % of the way per tick, settles), a held knob does not.
    {
        KorAudioProcessor proc;
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
        auto& editor = *static_cast<KorEditor*> (ed.get());
        editor.setGlideWhenHidden (true);
        editor.settle();
        setParam (proc, "mix", 0.0f);
        editor.timerCallback();
        const double after1 = editor.drawnValue ("mix");
        int ticks = 1;
        while (editor.drawnValue ("mix") > 1.0e-6 && ticks < 100) { editor.timerCallback(); ++ticks; }
        check (after1 > 0.65 && after1 < 0.75 && ticks >= 9 && ticks <= 16,
               "glide: MIX 100 -> 0 drawn at " + juce::String (after1 * 100.0, 1) + " % after one tick (want 70), settled after " + juce::String (ticks) + " ticks (want ~0.3-0.5 s)");
    }

    // State: 1.x session -> CLASSIC; 2.0 round trip keeps every parameter.
    {
        KorAudioProcessor p;
        loadXml (p, legacyStateXml());
        check (p.loadedLegacyState() && juce::roundToInt (raw (p, "type_low")) == 1 && juce::roundToInt (raw (p, "type_mid")) == 1 && juce::roundToInt (raw (p, "type_high")) == 1
                   && std::abs (raw (p, "low") - 0.7f) < 1e-6f && std::abs (raw (p, "mix") - 0.8f) < 1e-6f && std::abs (raw (p, "bmix_low") - 1.0f) < 1e-6f && std::abs (raw (p, "xlo") - 200.0f) < 0.01f,
               "1.x session opens with all bands CLASSIC, its DRIVE / MIX kept, new controls at defaults");
        KorAudioProcessor a;
        juce::Random rng (3);
        for (auto* prm : a.getParameters())
        {
            // A host sends discrete parameters on their steps (JUCE keeps an off-step value for a bool until it is saved).
            float v = rng.nextFloat();
            const int steps = prm->getNumSteps();
            if (prm->isBoolean() || steps < 16) v = (float) juce::roundToInt (v * (float) (steps - 1)) / (float) (steps - 1);
            prm->setValueNotifyingHost (v);
        }
        juce::MemoryBlock mb;
        a.getStateInformation (mb);
        KorAudioProcessor b;
        b.setStateInformation (mb.getData(), (int) mb.getSize());
        int lost = 0;
        for (int i = 0; i < a.getParameters().size(); ++i)
            if (std::abs (a.getParameters()[i]->getValue() - b.getParameters()[i]->getValue()) > 1.0e-6f) ++lost;
        check (lost == 0 && ! b.loadedLegacyState(), "2.0 state round trip: " + juce::String (a.getParameters().size()) + " parameters, " + juce::String (lost) + " lost");
        // A 2.0 session saved before GLUE existed (no "glue" in it) opens with GLUE 0 = the sound it was mixed with.
        KorAudioProcessor c;
        setParam (c, "glue", 0.8f);
        loadXml (c, "<ALEV alevVersion=\"2\"><PARAM id=\"type_low\" value=\"0.0\"/><PARAM id=\"low\" value=\"0.5\"/></ALEV>");
        check (raw (c, "glue") == 0.0f && std::abs (raw (c, "low") - 0.5f) < 1e-6f, "2.0 session from before GLUE opens with GLUE 0 (was 80 % before loading)");

    }

    // Host bypass: the input delayed by exactly the reported latency once settled.
    {
        KorAudioProcessor proc;
        proc.setRateAndBufferSizeDetails (kRate, kBlock);
        proc.prepareToPlay (kRate, kBlock);
        for (auto id : { "low", "mid", "high" }) setParam (proc, id, 1.0f);
        const int lat = proc.getLatencySamples();
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> buf (2, kBlock);
        juce::Random rng (7);
        std::vector<float> in, out;
        for (int blk = 0; blk < 40; ++blk)
        {
            for (int i = 0; i < kBlock; ++i) { const float v = 0.5f * (rng.nextFloat() * 2.0f - 1.0f); buf.setSample (0, i, v); buf.setSample (1, i, v); in.push_back (v); }
            proc.processBlockBypassed (buf, midi);
            for (int i = 0; i < kBlock; ++i) out.push_back (buf.getSample (0, i));
        }
        float err = 0.0f;
        for (size_t i = (size_t) lat; i < out.size(); ++i) err = juce::jmax (err, std::abs (out[i] - in[i - (size_t) lat]));
        check (err == 0.0f, "host bypass = input delayed by " + juce::String (lat) + " samples, max error " + juce::String (err, 9));
    }

    std::printf ("failures: %d\n", gFail);
    return gFail;
}
