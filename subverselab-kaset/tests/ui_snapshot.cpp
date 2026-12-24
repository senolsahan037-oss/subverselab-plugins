#include <algorithm>
/*  Draws the editor into a PNG without a screen, so the layout can be checked
    without Screen Recording permission.

        ui_snapshot <out.png> [generation 0-4] [tape 0-2] [level] [tape in 0/1] [track 0/1] [notice 0 none / 1 crash / 2 update] [deck key: r / p / f / s / t]
*/
#include <JuceHeader.h>
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"

int main (int argc, char** argv)
{
    if (argc < 2)
        return 1;

    juce::ScopedJuceInitialiser_GUI init;
    KasetProcessor processor;
#if SVL_LICENSING
    // Licensed unless UNLICENSED is set in the environment, to draw the activation card.
    processor.license.setLicensedForTesting (std::getenv ("UNLICENSED") == nullptr);
#endif
    auto set = [&] (const char* id, float v)
    {
        auto* p = processor.apvts.getParameter (id);
        p->setValueNotifyingHost (p->convertTo0to1 (v));
    };
    if (argc > 2) set ("generation", (float) std::atof (argv[2]));
    if (argc > 3) set ("tape", (float) std::atof (argv[3]));
    if (argc > 5) set ("play", (float) std::atof (argv[5]));
    if (argc > 6) set ("track", (float) std::atof (argv[6]));
    // Pretend audio has been playing, so the meters and reels show life.
    const float level = argc > 4 ? (float) std::atof (argv[4]) : 0.12f;
    processor.uiLevel[0] = level; processor.uiLevel[1] = level * 0.85f;
    processor.uiRunning = true; processor.uiTapeSeconds = 431.4;
    processor.prepareToPlay (48000.0, 512);
    std::unique_ptr<juce::AudioProcessorEditor> editor (processor.createEditor());

    static_cast<KasetEditor*> (editor.get())->settleForSnapshot();
    if (argc > 7)   // SvlConnect's bottom-centre line, drawn whatever the state is (1.1.1 = a made-up newer version)
        static_cast<KasetEditor*> (editor.get())->forceNoticeForSnapshot ((svl::connect::Connect::Line) std::atoi (argv[7]), "1.1.1");
    if (argc > 8)   // press a deck key with the mouse and let half a second of tape pass
    {
        const juce::String k (argv[8]);
        auto& key = static_cast<KasetEditor*> (editor.get())->deckKey ((KasetProcessor::DeckKey) juce::jmax (0, juce::String ("rpfstlhc").indexOfChar (k[0])));
        const auto now = juce::Time::getCurrentTime();
        const juce::MouseEvent down (juce::Desktop::getInstance().getMainMouseSource(), { 5.0f, 5.0f }, juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                     &key, &key, now, { 5.0f, 5.0f }, now, 1, false);
        juce::AudioBuffer<float> audio (2, 512);
        juce::MidiBuffer midi;
        auto roll = [&] (int blocks) { for (int i = 0; i < blocks; ++i) { for (int c = 0; c < 2; ++c) for (int s = 0; s < 512; ++s) audio.setSample (c, s, 0.2f * std::sin (0.05f * (float) s)); processor.processBlock (audio, midi); } };
        roll (400);
        key.mouseDown (down);
        if (juce::String ("stlhc").indexOfChar (k[0]) < 0) key.mouseUp (down);   // the held keys stay down: s STOP, t TANGLE, l FLIP, h HALF, c CRINKLE
        roll (47);
        static_cast<KasetEditor*> (editor.get())->settleForSnapshot();
        std::printf ("after %s: winding %d, reel speed %.2f, stop %.0f, tangle %.0f, flip %.0f, half %.0f, crinkle %.0f\n", argv[8], processor.uiWind.load(),
                     (double) processor.uiReelSpeed.load(), (double) processor.apvts.getRawParameterValue ("stop")->load(),
                     (double) processor.apvts.getRawParameterValue ("tangle")->load(), (double) processor.apvts.getRawParameterValue ("flip")->load(),
                     (double) processor.apvts.getRawParameterValue ("half")->load(), (double) processor.apvts.getRawParameterValue ("crinkle")->load());
    }
    auto& panel = *static_cast<KasetEditor*> (editor.get());
    if (std::getenv ("PAINTBENCH") != nullptr)   // what drawing costs: the four turning cassettes (what repaints 30 times a second) and the whole window
    {
        processor.uiRunning = true; set ("generation", 0.0f);   // MASTER: all four turn
        panel.setVisible (true);
        auto ms = [] (auto&& draw)
        {
            std::vector<double> t;
            for (int f = 0; f < 90; ++f) { const auto a = juce::Time::getMillisecondCounterHiRes(); draw(); t.push_back (juce::Time::getMillisecondCounterHiRes() - a); }
            std::sort (t.begin(), t.end());
            return std::make_pair (t[t.size() / 2], t[t.size() * 9 / 10]);
        };
        for (float scale : { 1.0f, 2.0f })
        {
            const auto wells = ms ([&] { for (int i = 0; i < 4; ++i) { auto& w = panel.cassette (i); (void) w.createComponentSnapshot (w.getLocalBounds(), true, scale); } });
            const auto all = ms ([&] { (void) editor->createComponentSnapshot (editor->getLocalBounds(), true, scale); });
            const auto tick = ms ([&] { panel.settleForSnapshot(); });   // 30 timer ticks: reels, keys, meters
            std::printf ("PAINT scale %.0f: four cassettes %.2f ms (90th %.2f), whole window %.2f ms (90th %.2f), one timer tick %.3f ms; a frame at 30 fps has 33.3 ms\n",
                         (double) scale, wells.first, wells.second, all.first, all.second, tick.first / 30.0);
        }
        return 0;
    }
    if (const char* h = std::getenv ("HOVER")) { const auto xy = juce::StringArray::fromTokens (h, ",", ""); panel.setVisible (true); panel.forceHoverForSnapshot ({ xy[0].getIntValue(), xy[1].getIntValue() }); }
    if (std::getenv ("HELP") != nullptr) panel.showHelp (true);
    const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
    juce::File out { juce::String (argv[1]) };
    out.deleteFile();
    juce::FileOutputStream stream (out);
    juce::PNGImageFormat().writeImageToStream (image, stream);

    // UI signature 3 (14 Nov 2026): the icon bottom right opens the manual, and nothing covers it. Judged with the "?" notes
    // closed: while they are open, a click anywhere closes them.
    panel.showHelp (false);
    juce::String why;
    const bool linkOk = svl::markLinkReachable (*editor, "https://subverselab.com/plugins/kaset/manual", why);
    std::printf ("%s marklink: %s\n", linkOk ? "PASS" : "FAIL", why.toRawUTF8());
    int bad = linkOk ? 0 : 1;
    auto check = [&] (bool ok, const juce::String& what) { std::printf ("%s %s\n", ok ? "PASS" : "FAIL", what.toRawUTF8()); bad += ok ? 0 : 1; };
    // Signature 1: a value the product sets is glided to; the parameter itself is there at once.
    auto& wear = panel.knobFor (5);
    set ("wear", 0.0f); wear.tick (false);
    set ("wear", 1.0f); wear.tick (true);
    const float first = wear.drawn();
    int ticks = 1;
    while (wear.drawn() < 1.0f && ticks < 100) { wear.tick (true); ++ticks; }
    check (first > 0.05f && first < 0.95f && ticks >= 8 && ticks <= 16, "knob glide: after one tick " + juce::String (first, 2) + ", settled after " + juce::String (ticks) + " ticks (" + juce::String (ticks / 30.0, 2) + " s)");
    // Signature 5: every control has its line, and the line fits its place.
    int lines = 0; float widest = 0.0f; juce::String longest, missing;
    panel.setVisible (true);
    for (auto* c : panel.getChildren())
        if (c->isVisible() && dynamic_cast<svl::connect::NoticeLine*> (c) == nullptr)
        {
            std::vector<juce::Point<int>> spots;
            spots.push_back (c->getBounds().getCentre());
            for (auto at : spots)
            {
                const auto l = panel.hoverAt (at);
                if (l.isEmpty()) { missing << c->getName() << " at " << at.toString() << "; "; continue; }
                ++lines;
                const float w = juce::GlyphArrangement::getStringWidth (Theme::fine (9.6f).withExtraKerningFactor (0.05f), l);
                if (w > widest) { widest = w; longest = l; }
            }
        }
    check (missing.isEmpty() && lines >= 22 && widest < 352.0f, "hover lines: " + juce::String (lines) + ", widest " + juce::String (widest, 0) + " of 352 px (" + longest + ")" + (missing.isEmpty() ? juce::String() : ", missing: " + missing));
    // COPIES: a click sets the copies, a click on the last lit one takes it off.
    auto click = [&] (juce::Component& c, float x, float y)
    {
        const auto now = juce::Time::getCurrentTime();
        c.mouseDown ({ juce::Desktop::getInstance().getMainMouseSource(), { x, y }, juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, { x, y }, now, 1, false });
    };
    auto gen = [&] { return (int) processor.apvts.getRawParameterValue ("generation")->load(); };
    set ("generation", 2.0f);
    juce::String seen;
    for (int head : { 3, 0, 0, 1, 1 }) { click (panel.copyKeys(), 28.0f + 57.0f * (float) head, 30.0f); seen << gen(); }
    check (seen == "41021", "COPIES clicked 4,1,1,2,2 give " + seen + " copies (expected 41021)");
    // The cassettes in use turn with their heads on the tape, the others stand; STOP and winding lift every head.
    processor.uiRunning = true; processor.uiWind = 0; processor.uiReelSpeed = 1.0f; set ("stop", 0.0f);
    seen.clear(); juce::String onTape;
    for (int g = 0; g < 5; ++g)
    {
        set ("generation", (float) g);
        int turned = 0, down = 0; bool inOrder = true;
        for (int i = 0; i < 4; ++i)
        {
            auto& c = panel.cassette (i);
            const float before = c.reelAngle();
            c.advance (0.1f);
            const bool moved = ! juce::exactlyEqual (c.reelAngle(), before);
            inOrder = inOrder && moved == (i < KasetProcessor::cassettesPlaying (g));
            turned += moved ? 1 : 0; down += c.headOnTape() ? 1 : 0;
        }
        seen << (inOrder ? turned : 9); onTape << down;
    }
    check (seen == "41234" && onTape == "41234", "cassettes turning at MASTER..4TH DUB: " + seen + ", heads on the tape: " + onTape + " (expected 41234)");
    // Seen on the picture itself: the lamps over the cassettes in use are lit, the others dark.
    seen.clear();
    for (int g = 0; g < 5; ++g)
    {
        set ("generation", (float) g);
        const auto shot = panel.createComponentSnapshot (panel.getLocalBounds(), true, 1.0f);
        int lit = 0;
        static constexpr int lampX[4] { 252, 509, 767, 1024 };   // the cassette centres (decks_v15.py) + 88
        for (int i = 0; i < 4; ++i) lit += shot.getPixelAt (lampX[i], 400).getRed() > 150 ? 1 : 0;
        seen << lit;
    }
    check (seen == "41234", "lamps lit at MASTER..4TH DUB: " + seen + " (expected 41234)");
    set ("stop", 1.0f); const bool stopLifts = ! panel.cassette (0).headOnTape(); set ("stop", 0.0f);
    processor.uiWind = 1; const bool windLifts = ! panel.cassette (0).headOnTape(); processor.uiWind = 0;
    check (stopLifts && windLifts, "STOP and winding lift the head off the tape");
    seen.clear();
    for (float x : { 206.0f, 330.0f, 82.0f }) { click (panel.responseScreen(), x, 102.0f); seen << (int) processor.apvts.getRawParameterValue ("tape")->load(); }
    check (seen == "120", "screen tabs give tapes " + seen + " (expected 120)");
    return bad == 0 ? 0 : 3;
}

