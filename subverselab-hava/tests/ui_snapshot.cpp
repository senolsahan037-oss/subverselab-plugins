/*  Draws the editor into PNGs without a screen (no Screen Recording permission
    needed). Program material runs through the real processor first, so the
    meters in the label window show measured values, not drawn ones.

        ui_snapshot [out_dir] [scale]      default docs/ui, scale 1 (1600 x 640)

    Writes front_default.png (AIR FULL, the state the plugin opens in),
    front_hover.png (the pointer on AIR: the hover line), front_help.png and
    rear_help.png (the "?" notes), front_master_air.png (mood MASTER AIR:
    MASTER SAFE on), rear.png, and front_notice_crash.png /
    front_notice_update.png (the SvlConnect line, forced). It also checks that
    a knob's double-click opens a value box in the panel and a typed value
    lands on the parameter (front_value_entry.png shows the box).
*/
#include <JuceHeader.h>
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"

namespace
{
/** Noise bursts every 250 ms over a low sine; stops 30 ms after a burst, so the sheen is lit. */
void feed (HavaProcessor& p, double sr, double seconds)
{
    const int block = 480;
    const int total = (int) (sr * seconds);
    juce::AudioBuffer<float> buf (2, block);
    juce::MidiBuffer midi;
    juce::Random rng (72);
    for (int pos = 0; pos < total; pos += block)
    {
        for (int i = 0; i < block; ++i)
        {
            const double t = (double) (pos + i) / sr;
            const float burst = (float) std::exp (-std::fmod (t, 0.25) / 0.04) * 0.4f;
            const float s = 0.2f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 110.0 * t);
            buf.setSample (0, i, s + burst * (rng.nextFloat() * 2.0f - 1.0f));
            buf.setSample (1, i, 0.9f * s + burst * (rng.nextFloat() * 2.0f - 1.0f));
        }
        p.processBlock (buf, midi);
    }
}

bool snap (HavaEditor& editor, const juce::File& file, float scale)
{
    editor.settleForSnapshot();
    const auto image = editor.createComponentSnapshot (editor.getLocalBounds(), true, scale);
    file.deleteFile();
    juce::FileOutputStream stream (file);
    const bool ok = stream.openedOk() && juce::PNGImageFormat().writeImageToStream (image, stream);
    std::printf ("%s %s (%d x %d)\n", ok ? "wrote" : "FAILED", file.getFullPathName().toRawUTF8(), image.getWidth(), image.getHeight());
    return ok;
}
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    const juce::File dir = juce::File::getCurrentWorkingDirectory().getChildFile (argc > 1 ? argv[1] : "docs/ui");
    const float scale = argc > 2 ? (float) std::atof (argv[2]) : 1.0f;
    dir.createDirectory();
    const double sr = 48000.0;
    bool ok = true;

    {
        HavaProcessor p;
#if SVL_LICENSING
        p.license.setLicensedForTesting (true);
#endif
        p.setRateAndBufferSizeDetails (sr, 480);
        p.prepareToPlay (sr, 480);
        feed (p, sr, 2.28);
        std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
        auto& editor = *static_cast<HavaEditor*> (ed.get());
        editor.setSize (HavaEditor::kW, HavaEditor::kH);
        ok = snap (editor, dir.getChildFile ("front_default.png"), scale) && ok;
        {   // UI signature 3 (14 Nov 2026): the icon bottom right opens the manual, and nothing covers it.
            juce::String why;
            const bool linkOk = svl::markLinkReachable (editor, "https://subverselab.com/plugins/hava/manual", why);
            std::printf ("%s marklink: %s\n", linkOk ? "PASS" : "FAIL", why.toRawUTF8());
            ok = linkOk && ok;
        }
        editor.hover (editor.frontPanel().air);
        ok = snap (editor, dir.getChildFile ("front_hover.png"), scale) && ok;
        editor.hover (nullptr);
        editor.setHelp (true);
        ok = snap (editor, dir.getChildFile ("front_help.png"), scale) && ok;
        editor.setHelp (false);
        {   // UI signature 2 (owner 29 Dec 2026): double-click opens a value box in the panel; a typed value lands on the parameter.
            auto dbl = [] (Knob* k)
            {
                k->mouseDoubleClick (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), {}, {}, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                                       k, k, {}, {}, {}, 2, false));
            };
            auto type = [] (Knob* k, const juce::String& t, const juce::KeyPress& key)
            {
                auto* box = k->entryBox();
                box->setText (t, juce::dontSendNotification);
                box->keyPressed (key);
                // The TextEditor posts Return / Escape to itself as a command message (juce_TextEditor.cpp, TextEditorDefs);
                // this console tool runs no message loop, so the message is delivered here, as the loop would.
                if (key.isKeyCode (juce::KeyPress::returnKey))  static_cast<juce::Component*> (box)->handleCommandMessage (0x10003002);
                if (key.isKeyCode (juce::KeyPress::escapeKey))  static_cast<juce::Component*> (box)->handleCommandMessage (0x10003003);
            };
            auto* air = editor.frontPanel().air;
            auto* q = p.apvts.getParameter ("air");
            const float before = q->convertFrom0to1 (q->getValue());
            dbl (air);
            const bool opened = air->entryOpen() && air->entryBox()->getParentComponent() == &editor.frontPanel()
                                && editor.frontPanel().getLocalBounds().contains (air->entryBox()->getBounds());
            const juce::String shown = opened ? air->entryBox()->getText() : juce::String();
            ok = snap (editor, dir.getChildFile ("front_value_entry.png"), scale) && ok;
            type (air, "3.5", juce::KeyPress (juce::KeyPress::returnKey));
            const float gotAir = q->convertFrom0to1 (q->getValue());
            const bool airOk = opened && shown == "8.0" && std::abs (before - 0.8f) < 1.0e-4f && std::abs (gotAir - 0.35f) < 1.0e-4f && ! air->entryOpen();
            std::printf ("%s value_entry_air: box opened in the panel showing \"%s\", typed 3.5 + Enter -> AIR %.3f, box closed %s\n",
                         airOk ? "PASS" : "FAIL", shown.toRawUTF8(), (double) gotAir, air->entryOpen() ? "no" : "yes");
            ok = airOk && ok;

            dbl (air);
            type (air, "9", juce::KeyPress (juce::KeyPress::escapeKey));
            const float afterEsc = q->convertFrom0to1 (q->getValue());
            const bool escOk = std::abs (afterEsc - 0.35f) < 1.0e-4f && ! air->entryOpen();
            std::printf ("%s value_entry_escape: typed 9 + Esc -> AIR %.3f (unchanged)\n", escOk ? "PASS" : "FAIL", (double) afterEsc);
            ok = escOk && ok;

            auto* out = editor.frontPanel().output;
            auto* qo = p.apvts.getParameter ("output");
            dbl (out);
            type (out, "-4.5 dB", juce::KeyPress (juce::KeyPress::returnKey));
            const float gotOut = qo->convertFrom0to1 (qo->getValue());
            const bool outOk = std::abs (gotOut + 4.5f) < 1.0e-3f;
            std::printf ("%s value_entry_output: typed \"-4.5 dB\" -> OUTPUT %.2f dB\n", outOk ? "PASS" : "FAIL", (double) gotOut);
            ok = outOk && ok;

            Knob* lc = nullptr;
            for (auto& k : editor.rearPanel().knobs)
                if (k->id == "lowCut") lc = k.get();
            auto* ql = p.apvts.getParameter ("lowCut");
            bool lcOk = false;
            float gotLc = -1.0f;
            if (lc != nullptr && ql != nullptr)
            {
                dbl (lc);
                const bool lcOpened = lc->entryOpen() && lc->entryBox()->getParentComponent() == &editor.rearPanel();
                type (lc, "120 Hz", juce::KeyPress (juce::KeyPress::returnKey));
                gotLc = ql->convertFrom0to1 (ql->getValue());
                lcOk = lcOpened && std::abs (gotLc - 120.0f) < 0.6f;
            }
            std::printf ("%s value_entry_rear_lowcut: typed \"120 Hz\" on the rear -> LOW CUT %.1f Hz\n", lcOk ? "PASS" : "FAIL", (double) gotLc);
            ok = lcOk && ok;

            // Back to the state the pictures below expect (AIR FULL as loaded).
            q->setValueNotifyingHost (q->convertTo0to1 (before));
            qo->setValueNotifyingHost (qo->convertTo0to1 (0.0f));
            p.selectMood ((int) p.apvts.getRawParameterValue ("mood")->load());
        }
        // CONNECT.md: both bottom-centre lines, forced (the tool is built offline), to be checked by eye.
        editor.forceNoticeForSnapshot (svl::connect::Connect::Line::crash);
        ok = snap (editor, dir.getChildFile ("front_notice_crash.png"), scale) && ok;
        editor.forceNoticeForSnapshot (svl::connect::Connect::Line::update, "1.0.2");
        ok = snap (editor, dir.getChildFile ("front_notice_update.png"), scale) && ok;
        editor.showRear (true);
        ok = snap (editor, dir.getChildFile ("rear.png"), scale) && ok;
        {   // Owner 28 Dec 2026: the icon and "?" stand in the same place on every face; the rear's icon opens the manual too.
            juce::String why;
            const bool linkOk = svl::markLinkReachable (editor.rearPanel(), "https://subverselab.com/plugins/hava/manual", why);
            std::printf ("%s rear_marklink: %s\n", linkOk ? "PASS" : "FAIL", why.toRawUTF8());
            ok = linkOk && ok;
            const auto onScreen = [&] (juce::Component& c) { return editor.getLocalArea (&c, c.getLocalBounds()).toFloat(); };
            const auto fm = onScreen (*svl::findMarkLink (editor.frontPanel())), rm = onScreen (editor.rearPanel().markLink);
            const auto fh = onScreen (editor.frontPanel().help), rh = onScreen (editor.rearPanel().help);
            const float d = juce::jmax (fm.getPosition().getDistanceFrom (rm.getPosition()), fh.getCentre().getDistanceFrom (rh.getCentre()),
                                        std::abs (fm.getWidth() - rm.getWidth()), std::abs (fh.getWidth() - rh.getWidth()));
            std::printf ("%s same_place_every_face: icon %s / %s, ? %s / %s (largest gap %.1f px)\n", d <= 2.0f ? "PASS" : "FAIL",
                         fm.toString().toRawUTF8(), rm.toString().toRawUTF8(), fh.toString().toRawUTF8(), rh.toString().toRawUTF8(), (double) d);
            ok = d <= 2.0f && ok;
            const bool fixed = ! editor.isResizable();
            std::printf ("%s fixed_size: resizable %s\n", fixed ? "PASS" : "FAIL", fixed ? "no" : "yes");
            ok = fixed && ok;
        }
        editor.setHelp (true);
        ok = snap (editor, dir.getChildFile ("rear_help.png"), scale) && ok;
    }
    {
        HavaProcessor p;
#if SVL_LICENSING
        p.license.setLicensedForTesting (true);
#endif
        p.setRateAndBufferSizeDetails (sr, 480);
        p.prepareToPlay (sr, 480);
        p.selectMood (4);   // MASTER AIR
        feed (p, sr, 4.28);  // long enough for the 1.5 s auto-gain window
        std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
        auto& editor = *static_cast<HavaEditor*> (ed.get());
        editor.setSize (HavaEditor::kW, HavaEditor::kH);
        ok = snap (editor, dir.getChildFile ("front_master_air.png"), scale) && ok;
        editor.showRear (true);   // SHEEN is 0 in MASTER AIR: the four spring knobs are drawn dimmed
        ok = snap (editor, dir.getChildFile ("rear_sheen0.png"), scale) && ok;
    }
    if (argc > 3 && juce::String (argv[3]) == "--moods")   // one shot per MOOD: ui_snapshot <dir> <scale> --moods
    {
        for (int m = 0; m < HavaProcessor::moodNames.size(); ++m)
        {
            HavaProcessor p;
#if SVL_LICENSING
            p.license.setLicensedForTesting (true);
#endif
            p.setRateAndBufferSizeDetails (sr, 480);
            p.prepareToPlay (sr, 480);
            p.selectMood (m);
            feed (p, sr, 4.28);
            std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
            auto& editor = *static_cast<HavaEditor*> (ed.get());
            editor.setSize (HavaEditor::kW, HavaEditor::kH);
            ok = snap (editor, dir.getChildFile (juce::String ("hava_mood_") + juce::String (m) + "_" + HavaProcessor::moodNames[m].removeCharacters (" +") + ".png"), scale) && ok;
        }
    }
    return ok ? 0 : 1;
}
