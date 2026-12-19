// SENSEI panel (P1c-2): the prototype's panel (proto2/index.html + app.js) in JUCE at 1240 x 760.
// Parts: VFD, GENRE selector (+ the 4 x 4 grid in place), STYLE fader (blends neighbours), TYPE stepper, pattern window (lamps, rows, kit browser in place),
// generator knobs, state keys, note map, hover line, "?" popovers. The pattern, the sounds and every roll come from the processor (the C++ engine and sound system).
#include "PluginEditor.h"
#include "Identity.h"
#include <cmath>

using namespace panel;

namespace sensei_panel
{
static juce::String u8 (const std::string& s) { return juce::String::fromUTF8 (s.c_str(), (int) s.size()); }
static const juce::String kDot = juce::String::fromUTF8 (" \xC2\xB7 ");

double snapPos (double x, double maxPos)
{
    x = juce::jlimit (0.0, maxPos, x);
    const double n = std::floor (x + 0.5);
    return std::abs (x - n) <= 0.12 + 1e-9 ? n : std::floor (x * 1000.0 + 0.5) / 1000.0;
}

static bool sameGrid (int a, int b)
{
    const auto& da = sensei::styleDna (a);
    const auto& db = sensei::styleDna (b);
    return da.stepsPerBar == db.stepsPerBar && da.barTicks == db.barTicks && da.cellBars == db.cellBars;
}

juce::String posLabel (int g, double p)
{
    const int first = sensei::genreFirstStyle (g), n = sensei::genreStyleCount (g) - 1;
    const int i = (int) std::floor (p);
    const double f = p - i;
    auto name = [&] (int k) { return u8 (sensei::styleEntry (first + k).displayName); };
    if (f == 0 || i >= n) return name (juce::jmin (i, n));
    if (! sameGrid (first + i, first + i + 1)) return name (f < 0.5 ? i : i + 1);
    const int b = (int) std::floor (f * 100 + 0.5), a = 100 - b;
    return name (i) + " " + juce::String (a) + kDot + name (i + 1) + " " + juce::String (b);
}

FaderGeometry faderGeometry (int g)
{
    FaderGeometry o;
    const int first = sensei::genreFirstStyle (g), n = sensei::genreStyleCount (g);
    for (int i = 0; i < n; ++i) o.names.add (u8 (sensei::styleEntry (first + i).displayName));
    auto edge = [] (const juce::String& t) { return juce::jmax (48.0f, ((float) t.length() * 9.0f * 0.62f + 10.0f) / 2.0f + 6.0f); };
    const float W = 697.0f;
    o.xl = juce::jmax (88.0f, edge (o.names[0]));
    o.xr = W - edge (o.names[n - 1]);
    o.pitch = (o.xr - o.xl) / (float) (n - 1);
    return o;
}
}

namespace
{
using sensei_panel::u8;
using sensei_panel::kDot;
constexpr const char* kRowName[sensei::sound::kRows] = { "KICK", "SNARE", "CLAP", "HAT CLOSED", "HAT OPEN", "PERC", "TOM", "CYMBAL" };
const char* const kVoiceTag[sensei::kNumVoices] = { "KICK", "SNARE", "CLAP", "RIM", "CLOSED", "OPEN", "RIDE", "CRASH", "LOW", "MID", "HIGH", "PRC", "SHK" };

juce::Rectangle<int> rectOf (juce::Component& c, juce::Component& root) { return root.getLocalArea (&c, c.getLocalBounds()); }

std::string styleKeyOf (int genre, double pos)
{
    const int n = sensei::genreStyleCount (genre);
    const int i = juce::jlimit (0, n - 1, (int) std::floor (pos + 0.5));
    return sensei::styleEntry (sensei::genreFirstStyle (genre) + i).style;
}
}

// ================================================================================================ the parts

namespace
{
/** STYLE fader: one stop per style of the genre; between two stops SENSEI blends the neighbours. Let go and the same seed is written again in the new style. */
class StyleFader : public Ctl
{
public:
    StyleFader (SenseiEditor& e) : Ctl (e, "fader"), ed (e)
    {
        setWantsKeyboardFocus (true);
        hoverStatic = "STYLE - slide to pick a style of this genre; between two styles SENSEI blends them";
        genre = -1;
    }
    double shownPos() const { return shown; }
    double procPos() const { return ed.processor().stylePos(); }
    int maxPos() const { return sensei::genreStyleCount (ed.processor().genreIndex()) - 1; }
    bool isDragging() const { return dragging; }
    const sensei_panel::FaderGeometry& geometry() const { return geo; }

    void applyPos (double p, bool glideTo)
    {
        auto& pr = ed.processor();
        glide = glideTo;
        if (! glideTo) shown = p;
        pr.commitStyle (pr.genreIndex(), p);
        pr.rebuildIfNeeded();
        repaint();
    }
    void stepPos (int dir)
    {
        const double p = procPos();
        const int n = dir > 0 ? (int) std::floor (p + 1e-9) + 1 : (int) std::ceil (p - 1e-9) - 1;
        applyPos (juce::jlimit (0.0, (double) maxPos(), (double) n), true);
    }
    void tick()
    {
        const int g = ed.processor().genreIndex();
        if (g != genre) { genre = g; geo = sensei_panel::faderGeometry (g); shown = juce::jmin (shown, (double) maxPos()); glide = true; repaint(); }
        if (dragging) return;
        const double t = procPos();
        if (shown == t) return;
        if (! glide) { shown = t; repaint(); return; }
        const double d = t - shown, step = std::max (std::abs (d) * 0.3, 0.02);
        shown = std::abs (d) <= step ? t : shown + (d > 0 ? step : -step);
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto plate = juce::Rectangle<float> (0.0f, 0.0f, 700.0f, 28.0f).reduced (0.75f);
        g.setColour (ink); g.fillRoundedRectangle (plate.translated (0, 2.0f), 7.0f);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xffFBF9F3), 0, 0, juce::Colour (0xffEAE5D8), 0, 28.0f, false));
        g.fillRoundedRectangle (plate, 7.0f);
        g.setColour (ink); g.drawRoundedRectangle (plate, 7.0f, 1.5f);
        if (hasKeyboardFocus (false)) { g.setColour (gold); g.drawRoundedRectangle (plate.expanded (2.0f), 8.0f, 2.0f); }
        const float o = 1.5f;
        drawT (g, "STYLE", { o + 9.0f, o + 9.0f, 60.0f, 11.0f }, juce::Justification::centredLeft, Face::HeroBold, 9.0f, soft, 0.24f);
        const int n = geo.names.size();
        if (n < 2) return;
        auto slot = juce::Rectangle<float> (o + geo.xl - 14.0f, o + 16.0f, geo.xr - geo.xl + 28.0f, 7.0f);
        g.setColour (juce::Colours::white); g.fillRoundedRectangle (slot.translated (0, 1.0f), 4.0f);
        g.setColour (ground); g.fillRoundedRectangle (slot, 4.0f);
        g.setColour (juce::Colours::black.withAlpha (0.5f)); g.fillRect (slot.getX() + 3, slot.getY(), slot.getWidth() - 6, 1.5f);
        const double p = dragging ? live : shown;
        const int fi = (int) std::floor (p);
        const double ff = p - fi;
        for (int i = 0; i < n; ++i)
        {
            const float x = o + geo.xl + (float) i * geo.pitch;
            g.setColour (std::abs ((double) i - p) < 0.5 ? gold : vfdEdge);
            g.fillEllipse (x - 1.5f, o + 18.0f, 3.0f, 3.0f);
            const double w = i == fi ? 1.0 - ff : i == fi + 1 ? ff : 0.0;
            const bool on = w >= 0.5 || (ff == 0 && i == fi);
            const auto f = font (Face::HeroBold, 9.0f, 0.04f);
            const float tw = textWidth (f, geo.names[i]);
            auto box = juce::Rectangle<float> (tw + 8.0f, 12.0f).withCentre ({ x, o + 1.0f + 6.0f });
            if (on) { g.setColour (ground); g.fillRoundedRectangle (box, 3.0f); }
            drawT (g, geo.names[i], box.withTrimmedLeft (4.0f).withWidth (tw + 1.0f), juce::Justification::centredLeft, Face::HeroBold, 9.0f, on ? cream : soft, 0.04f);
        }
        // cap
        const float cx = o + geo.xl + (float) p * geo.pitch;
        auto cap = juce::Rectangle<float> (18.0f, 13.0f).withCentre ({ cx, o + 11.0f + 6.5f });
        g.setColour (ink); g.fillRoundedRectangle (cap.translated (0, 1.0f), 4.0f);
        juce::ColourGradient cg (goldDeep, cap.getX(), 0, goldDeep, cap.getRight(), 0, false);
        cg.addColour (0.35, juce::Colour (0xffE2C27A)); cg.addColour (0.65, gold);
        g.setGradientFill (cg); g.fillRoundedRectangle (cap, 4.0f);
        g.setColour (ink); g.drawRoundedRectangle (cap.reduced (0.75f), 4.0f, 1.5f);
        g.setColour (ink.withAlpha (0.75f)); g.fillRect (cap.getCentreX() - 1.0f, cap.getY() + 3.5f, 2.0f, cap.getHeight() - 7.0f);
    }

    int nameAt (juce::Point<float> pt) const
    {
        const float o = 1.5f;
        if (pt.y > o + 14.0f) return -1;
        for (int i = 0; i < geo.names.size(); ++i)
        {
            const float tw = textWidth (font (Face::HeroBold, 9.0f, 0.04f), geo.names[i]) + 8.0f, x = o + geo.xl + (float) i * geo.pitch;
            if (pt.x >= x - tw / 2 && pt.x <= x + tw / 2) return i;
        }
        return -1;
    }
    double posAt (float x) const { return ((double) x - 1.5 - geo.xl) / geo.pitch; }

    void mouseDown (const juce::MouseEvent& e) override
    {
        grabKeyboardFocus();
        pressedName = nameAt (e.position);
        if (pressedName >= 0) return;
        dragging = true; glide = false;
        shown = live = sensei_panel::snapPos (posAt (e.position.x), (double) maxPos());
        ed.processor().holdRebuild (true);
        repaint();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! dragging) return;
        shown = live = sensei_panel::snapPos (posAt (e.position.x), (double) maxPos());
        repaint();
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (pressedName >= 0)
        {
            const int i = pressedName; pressedName = -1;
            if (e.mouseWasClicked()) applyPos ((double) i, true);
            return;
        }
        if (! dragging) return;
        dragging = false;
        ed.processor().holdRebuild (false);
        if (live != procPos()) applyPos (live, false); else { shown = procPos(); repaint(); }
    }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (nameAt (e.position) >= 0) return;
        applyPos (std::floor (procPos() + 0.5), true);
    }
    bool keyPressed (const juce::KeyPress& k) override
    {
        const auto c = k.getKeyCode();
        if (c == juce::KeyPress::leftKey || c == juce::KeyPress::downKey) { stepPos (-1); return true; }
        if (c == juce::KeyPress::rightKey || c == juce::KeyPress::upKey) { stepPos (1); return true; }
        if (c == juce::KeyPress::homeKey) { applyPos (0, true); return true; }
        if (c == juce::KeyPress::endKey) { applyPos ((double) maxPos(), true); return true; }
        return false;
    }
    void focusGained (FocusChangeType) override { repaint(); }
    void focusLost (FocusChangeType) override { repaint(); }

private:
    SenseiEditor& ed;
    sensei_panel::FaderGeometry geo;
    int genre = -1, pressedName = -1;
    double shown = 0, live = 0;
    bool glide = true, dragging = false;
};

/** GENRE selector: ◀ name ▶; a click on the name opens the 4 x 4 list of the 16 genres in place. */
class GenreBar : public Ctl
{
public:
    GenreBar (SenseiEditor& e) : Ctl (e, "genrebar"), ed (e), prev (e, "key:genre-prev", "", KeyBtn::Style::Gb, KeyBtn::Icon::Left, false),
                                  next (e, "key:genre-next", "", KeyBtn::Style::Gb, KeyBtn::Icon::Right, false), nameBox (e, "genre-name", *this)
    {
        isControl = false;
        prev.hoverStatic = "Previous genre - the STYLE fader then offers that genre's styles";
        next.hoverStatic = "Next genre - the STYLE fader then offers that genre's styles";
        prev.onClick = [this] () { setGenre (ed.processor().genreIndex() - 1); };
        next.onClick = [this] () { setGenre (ed.processor().genreIndex() + 1); };
        for (auto* c : { (juce::Component*) &prev, (juce::Component*) &next, (juce::Component*) &nameBox }) addAndMakeVisible (c);
        prev.setFace ({ 91, 5, 30, 23 }); next.setFace ({ 633, 5, 30, 23 });
        nameBox.setBounds (127, 4, 500, 25);
        setBounds (340, 71, 700, 35);
    }
    void setGenre (int g)
    {
        auto& pr = ed.processor();
        g = juce::jlimit (0, sensei::genreCount() - 1, g);
        if (g == pr.genreIndex() && pr.stylePos() == 0.0) return;
        pr.commitStyle (g, 0.0);
        pr.rebuildIfNeeded();
    }
    void paint (juce::Graphics& g) override
    {
        auto plate = juce::Rectangle<float> (0.0f, 0.0f, 700.0f, 33.0f).reduced (0.75f);
        g.setColour (ink); g.fillRoundedRectangle (plate.translated (0, 2.0f), 7.0f);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xffFBF9F3), 0, 0, juce::Colour (0xffEAE5D8), 0, 33.0f, false));
        g.fillRoundedRectangle (plate, 7.0f);
        g.setColour (ink); g.drawRoundedRectangle (plate, 7.0f, 1.5f);
        drawT (g, "GENRE", { 10.5f, 12.5f, 70.0f, 11.0f }, juce::Justification::centredLeft, Face::HeroBold, 9.0f, soft, 0.24f);
    }
    struct NameBox : Ctl
    {
        NameBox (SenseiEditor& e, const juce::String& n, GenreBar& o) : Ctl (e, n), owner (o), ed (e)
        {
            hoverStatic = "GENRE - click for the list of all 16 genres; the arrows step one by one";
            setMouseCursor (juce::MouseCursor::PointingHandCursor);
        }
        void paint (juce::Graphics& g) override
        {
            g.setColour (ground); g.fillRoundedRectangle (getLocalBounds().toFloat(), 5.0f);
            drawGlow (g, u8 (sensei::genreName (ed.processor().genreIndex())), getLocalBounds().toFloat(), juce::Justification::centred, 14.0f, cream, 0.08f);
        }
        void mouseUp (const juce::MouseEvent& e) override { if (e.mouseWasClicked()) ed.showGenreGrid (! ed.genreGridOpen()); }
        GenreBar& owner; SenseiEditor& ed;
    };
    KeyBtn prev, next;
    NameBox nameBox;
private:
    SenseiEditor& ed;
};

/** TYPE stepper + ANY key + the hint line. */
class TypeBox : public juce::Component
{
public:
    TypeBox (SenseiEditor& e) : ed (e), prev (e, "key:type-prev", "", KeyBtn::Style::Key, KeyBtn::Icon::Left, false), next (e, "key:type-next", "", KeyBtn::Style::Key, KeyBtn::Icon::Right, false),
                                any (e, "key:type-any", "ANY", KeyBtn::Style::KeySm)
    {
        prev.hoverStatic = "Previous TYPE of this style"; next.hoverStatic = "Next TYPE of this style";
        any.hoverStatic = "TYPE ANY - no narrowing: GENERATE rolls any sound of the source. A lit lamp means the key is on";
        any.px = 9.5f; any.tracking = 0.14f;
        prev.onClick = [this] () { step (-1); };
        next.onClick = [this] () { step (1); };
        any.onClick = [this] () { setType ("ANY"); };
        for (auto* c : { (juce::Component*) &prev, (juce::Component*) &next, (juce::Component*) &any }) addAndMakeVisible (c);
        prev.setFace ({ 0, 14, 26, 22 }); next.setFace ({ 140, 14, 26, 22 }); any.setFace ({ 0, 42, 60, 20 });
        setBounds (1052, 72, 166, 66);
        setName ("typebox");
    }
    juce::StringArray offered() const
    {
        juce::StringArray l; l.add ("ANY");
        if (auto bank = ed.processor().getBank())
        {
            auto& pr = ed.processor();
            const int si = bank->styleIndex (styleKeyOf (pr.genreIndex(), pr.stylePos()));
            if (si >= 0) for (auto& t : bank->styles()[(size_t) si].offered) if (t != "ANY") l.add (u8 (t));
        }
        return l;
    }
    juce::String current() const
    {
        const int ti = (int) std::lround (ed.processor().apvts.getRawParameterValue ("type")->load());
        return ti <= 0 ? juce::String ("ANY") : juce::String (sensei_plugin::kTypeNames[ti - 1]);
    }
    void setType (const juce::String& t)
    {
        auto l = offered();
        if (! l.contains (t)) return;
        int idx = 0;
        if (t != "ANY") for (int i = 0; i < 13; ++i) if (t == sensei_plugin::kTypeNames[i]) idx = i + 1;
        auto* p = ed.processor().apvts.getParameter ("type");
        p->beginChangeGesture(); p->setValueNotifyingHost (p->convertTo0to1 ((float) idx)); p->endChangeGesture();
        ed.processor().rebuildIfNeeded();
        repaint();
    }
    void step (int d)
    {
        auto l = offered();
        const int i = juce::jmax (0, l.indexOf (current()));
        setType (l[(i + d + l.size()) % l.size()]);
    }
    juce::String hintText() const
    {
        const auto t = current();
        if (t == "ANY") return "NO NARROWING";
        // NUDGE_TXT of the prototype
        struct N { const char* t; const char* txt; };
        static const N n[] = { { "DUSTY", "VEL -8% HUM +10" }, { "PUNCHY", "VEL +8%" }, { "LIVE", "HUM +15" }, { "WARM", "VEL -5% HUM +5" }, { "HEAVY", "VEL +10%" }, { "TIGHT", "HUM -10" } };
        for (auto& x : n) if (t == x.t) return x.txt;
        return "SOUNDS ONLY";
    }
    void refresh()
    {
        const auto sig = current() + "|" + offered().joinIntoString (",");
        any.setOn (current() == "ANY");
        if (sig != lastSig) { lastSig = sig; repaint(); }
    }
    void paint (juce::Graphics& g) override
    {
        auto l = offered();
        drawT (g, "TYPE", { 0, 0, 60, 11 }, juce::Justification::centredLeft, Face::HeroBold, 9.0f, soft, 0.24f);
        drawT (g, juce::String (juce::jmax (0, l.indexOf (current())) + 1) + "/" + juce::String (l.size()), { 106, 0, 60, 11 }, juce::Justification::centredRight, Face::Mono, 9.0f, soft, 0.06f);
        auto v = juce::Rectangle<float> (30.0f, 13.0f, 106.0f, 24.0f);
        g.setColour (ink); g.fillRoundedRectangle (v, 5.0f);
        g.setColour (ground); g.fillRoundedRectangle (v.reduced (1.5f), 4.0f);
        drawGlow (g, current(), v, juce::Justification::centred, 11.0f, cream, 0.04f);
        drawT (g, hintText(), { 68.0f, 46.0f, 98.0f, 11.0f }, juce::Justification::centredLeft, Face::Hero, 9.0f, soft, 0.06f);
    }
    KeyBtn prev, next, any;
private:
    SenseiEditor& ed;
    juce::String lastSig;
};

/** The VFD plate: frame, cell rules, labels and the lit text. Its controls (kit keys, kit name, BPM cell and lock) sit over it as siblings. */
class VfdView : public juce::Component
{
public:
    VfdView (SenseiEditor& e, StyleFader& f) : ed (e), fader (f) { setBounds (340, 5, 740, 66); setName ("vfd"); }

    juce::String styleLine() const
    {
        auto& pr = ed.processor();
        const int g = pr.genreIndex();
        juce::String s = u8 (sensei::genreName (g)) + kDot + sensei_panel::posLabel (g, fader.shownPos());
        const int ti = (int) std::lround (pr.apvts.getRawParameterValue ("type")->load());
        if (ti > 0) s << kDot << sensei_plugin::kTypeNames[ti - 1];
        if (auto* c = pr.getCompiled())
            if (pr.hostMode() && c->pattern.meta.hasTempoFit && ! c->pattern.meta.tempoLabel.empty()) s << kDot << u8 (c->pattern.meta.tempoLabel);
        return s;
    }
    juce::String bpmText() const { return juce::String (ed.processor().bpmShown()); }
    juce::String barsText() const { const auto* c = ed.processor().getCompiled(); const int b = c ? c->bars : 1 << (int) std::lround (ed.processor().apvts.getRawParameterValue ("bars")->load()); return juce::String (b) + (b == 1 ? " BAR" : " BARS"); }
    juce::String seedText() const { return juce::String::toHexString ((int) ed.processor().shownSeed()).toUpperCase().paddedLeft ('0', 6); }
    juce::String hitsText() const { const auto* c = ed.processor().getCompiled(); return juce::String (c ? (int) c->pattern.events.size() : 0).paddedLeft ('0', 3); }
    bool designed() const { const auto* c = ed.processor().getCompiled(); return c != nullptr && c->dna.designed; }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (ink); g.fillRoundedRectangle (r, 8.0f);
        auto in = r.reduced (3.0f);
        g.setColour (ground); g.fillRoundedRectangle (in, 5.0f);
        g.setColour (juce::Colour (0xff0a3f3a)); g.drawRoundedRectangle (in.reduced (1.0f), 4.0f, 2.0f);
        g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.55f), 0, in.getY(), juce::Colours::transparentBlack, 0, in.getY() + 14.0f, false));
        g.fillRoundedRectangle (in.reduced (2.0f), 4.0f);
        // cells: style 343..715, BPM ..834, LENGTH ..924, SEED ..1013, HITS
        for (float x : { 375.0f, 494.0f, 584.0f, 673.0f }) { g.setColour (vfdLine); g.fillRect (x - 1.0f, 3.0f, 1.0f, 60.0f); }
        drawT (g, "GENRE" + kDot + "STYLE" + kDot + "TYPE", { 15.0f, 5.0f, 200.0f, 11.0f }, juce::Justification::centredLeft, Face::Hero, 9.0f, vfdLabel, 0.2f);
        drawT (g, "LENGTH", { 504.0f, 8.0f, 70.0f, 11.0f }, juce::Justification::centredLeft, Face::Hero, 9.5f, vfdLabel, 0.2f);
        drawT (g, "SEED", { 584.0f + 10.0f - 0.0f, 8.0f, 70.0f, 11.0f }, juce::Justification::centredLeft, Face::Hero, 9.5f, vfdLabel, 0.2f);
        drawT (g, "HITS", { 673.0f + 10.0f, 8.0f, 60.0f, 11.0f }, juce::Justification::centredLeft, Face::Hero, 9.5f, vfdLabel, 0.2f);
        drawGlow (g, barsText(), { 504.0f, 32.0f, 78.0f, 22.0f }, juce::Justification::centredLeft, 19.0f, cream);
        drawGlow (g, seedText(), { 594.0f, 32.0f, 78.0f, 22.0f }, juce::Justification::centredLeft, 19.0f, cream);
        drawGlow (g, hitsText(), { 683.0f, 32.0f, 54.0f, 22.0f }, juce::Justification::centredLeft, 19.0f, cream);
        // the style line: size as the prototype (min (21, floor (320 / (chars * 0.602))))
        const auto line = styleLine();
        const float fs = (float) juce::jmin (21, (int) std::floor (320.0 / ((double) line.length() * 0.602)));
        drawGlow (g, line, { 11.0f, 21.0f, 342.0f, 18.0f }, juce::Justification::centredLeft, fs, cream, 0.04f);
        if (designed())
        {
            const auto f = font (Face::HeroBold, 9.0f, 0.16f);
            const float w = textWidth (f, "DESIGNED") + 10.0f;
            auto tag = juce::Rectangle<float> (w, 11.0f).withRightX (365.0f).withY (6.0f);
            g.setColour (gold); g.drawRoundedRectangle (tag, 3.0f, 1.0f);
            drawT (g, "DESIGNED", tag.withTrimmedLeft (5.0f).withTrimmedRight (-2.0f), juce::Justification::centredLeft, Face::HeroBold, 9.0f, gold, 0.16f);
        }
        drawT (g, "KIT", { 15.0f, 41.0f, 24.0f, 22.0f }, juce::Justification::centredLeft, Face::Hero, 9.0f, vfdLabel, 0.2f);
        // the cell labels of BPM sit in the BPM control
    }
private:
    SenseiEditor& ed;
    StyleFader& fader;
};

/** KIT line: the kit's name (fits its box, never an ellipsis) and "from <PACK>". Click: the kit browser over the pattern window. */
class KitBox : public Ctl
{
public:
    KitBox (SenseiEditor& e) : Ctl (e, "kitbox"), ed (e) { setBounds (400, 44, 255, 24); setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    juce::String name() const { return u8 (ed.processor().kitNameText()); }
    juce::String fromText() const
    {
        auto b = ed.processor().getBank();
        const auto info = ed.processor().soundInfo();
        if (b == nullptr || ! info.ready) return {};
        const auto& K = b->sources()[(size_t) info.src];
        return K.kind == sensei::sound::Kind::Kit ? "from " + u8 (K.packTitle) : juce::String ("sounds from every pack");
    }
    juce::String hoverText() const override
    {
        auto b = ed.processor().getBank();
        const auto info = ed.processor().soundInfo();
        if (b == nullptr || ! info.ready) return "KIT - no sound bank";
        const auto& K = b->sources()[(size_t) info.src];
        int k = 0; for (size_t i = 0; i < b->visible().size(); ++i) if (b->visible()[i] == info.src) k = (int) i + 1;
        return "KIT - " + (K.kind == sensei::sound::Kind::Kit ? u8 (K.kitName) + ", from " + u8 (K.packTitle) : juce::String ("MIX, sounds from every pack")) + " (kit " + juce::String (k) + " of " + juce::String ((int) b->visible().size())
             + "). GENERATE and SOUNDS roll a kit that fits the style unless the lock is on; click to browse the kits";
    }
    void paint (juce::Graphics& g) override
    {
        const auto n = name();
        float px = 13.0f;
        while (px > 9.0f && textWidth (font (Face::Mono, px, 0.04f), n) > 246.0f) px -= 0.5f;
        drawGlow (g, n, { 8.0f, 0.0f, 247.0f, 14.0f }, juce::Justification::centredLeft, px, gold, 0.04f);
        drawT (g, fromText(), { 8.0f, 14.0f, 247.0f, 10.0f }, juce::Justification::centredLeft, Face::Mono, 9.0f, vfdLabel, 0.0f);
    }
    void mouseUp (const juce::MouseEvent& e) override { if (e.mouseWasClicked()) ed.showKitBrowser (! ed.kitBrowserOpen()); }
private:
    SenseiEditor& ed;
};

/** BPM cell: drag or wheel sets the tempo by hand and locks it, double-click = the style's median and unlocks. With a host it shows the host's tempo (label HOST) and does nothing. */
class BpmCtl : public Ctl
{
public:
    BpmCtl (SenseiEditor& e) : Ctl (e, "bpm"), ed (e) { setBounds (716, 9, 80, 58); setMouseCursor (juce::MouseCursor::UpDownResizeCursor); }
    juce::String hoverText() const override
    {
        const auto d = ed.processor().dnaInfo();
        const int bl = (int) std::floor (d.tempoMin + 0.5), bh = (int) std::floor (d.tempoMax + 0.5);
        auto& pr = ed.processor();
        if (pr.hostMode())
        {
            juce::String s = "HOST " + juce::String (pr.bpmShown()) + " - the DAW's tempo wins; style range " + juce::String (bl) + "-" + juce::String (bh);
            if (auto* c = pr.getCompiled()) if (c->pattern.meta.hasTempoFit && ! c->pattern.meta.tempoLabel.empty()) s << ", so it plays in " << u8 (c->pattern.meta.tempoLabel).toLowerCase() << " time";
            return s;
        }
        return bl == bh ? "BPM - this style has one tempo, " + juce::String (bl) + "; GENERATE keeps it. Drag to set, lock to keep."
                        : "BPM - GENERATE picks a tempo in the style's range (" + juce::String (bl) + "-" + juce::String (bh) + "). Drag to set, lock to keep.";
    }
    void paint (juce::Graphics& g) override
    {
        drawT (g, ed.processor().hostMode() ? "HOST" : "BPM", { 9.0f, 4.0f, 60.0f, 11.0f }, juce::Justification::centredLeft, Face::Hero, 9.5f, vfdLabel, 0.2f);
        drawGlow (g, juce::String (ed.processor().bpmShown()), { 9.0f, 28.0f, 62.0f, 22.0f }, juce::Justification::centredLeft, 19.0f, cream);
    }
    void mouseDown (const juce::MouseEvent& e) override { down = ! ed.processor().hostMode(); v0 = ed.processor().bpmShown(); y0 = e.position.y; }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! down) return;
        ed.processor().setBpmByHand ((int) std::floor ((double) v0 + (y0 - e.position.y) / 3.0 + 0.5));
        refreshHover(); repaint();
    }
    void mouseUp (const juce::MouseEvent&) override { down = false; }
    void mouseDoubleClick (const juce::MouseEvent&) override { ed.processor().resetBpm(); refreshHover(); repaint(); }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
    {
        if (ed.processor().hostMode() || w.deltaY == 0.0f) return;
        ed.processor().setBpmByHand (ed.processor().bpmShown() + (w.deltaY > 0 ? 1 : -1));
        refreshHover(); repaint();
    }
private:
    SenseiEditor& ed;
    bool down = false; int v0 = 0; float y0 = 0;
};

/** GENERATE: the big cream dome. */
class Dome : public Ctl
{
public:
    Dome (SenseiEditor& e) : Ctl (e, "key:generate"), ed (e)
    {
        setBounds (98, 170, 160, 172);
        hoverStatic = "GENERATE - One stroke. A new pattern, a tempo inside the style, a fresh sound for every voice. Locks hold. AUTO lets the knobs follow";
    }
    std::function<void()> onGenerate;
    void paint (juce::Graphics& g) override
    {
        const float dy = down ? 5.0f : 0.0f;
        auto c = juce::Rectangle<float> (0.0f, dy, 160.0f, 160.0f);
        g.setColour (juce::Colour (0x40033733)); g.fillEllipse (c.translated (0, down ? 3.0f : 12.0f).reduced (4.0f));
        g.setColour (ink); g.fillEllipse (c.translated (0, down ? 1.0f : 6.0f));
        juce::ColourGradient grad (juce::Colour (0xffFFFEFA), c.getX() + 160.0f * 0.38f, c.getY() + 160.0f * 0.30f, juce::Colour (0xffD9D3C2), c.getX() + 160.0f * 0.38f + 130.0f, c.getY() + 160.0f * 0.30f + 130.0f, true);
        grad.addColour (0.45, cream);
        g.setGradientFill (grad); g.fillEllipse (c);
        g.setColour (ink); g.drawEllipse (c.reduced (2.0f), 4.0f);
        // icon: the brush circle with the gold strike (identity B)
        sensei_identity::drawDiscIcon (g, juce::Rectangle<float> (44.0f, 44.0f).withCentre ({ 80.0f, dy + 53.0f }), ink);
        drawT (g, "GENERATE", { 0.0f, dy + 88.0f, 160.0f, 24.0f }, juce::Justification::centred, Face::HeroBold, 19.0f, ink, 0.2f);
        drawT (g, "PATTERN + SOUNDS", { 0.0f, dy + 112.0f, 160.0f, 12.0f }, juce::Justification::centred, Face::HeroBold, 9.0f, soft, 0.2f);
    }
    bool hitTest (int x, int y) override { const float dx = (float) x - 80.0f, dy = (float) y - 80.0f; return dx * dx + dy * dy <= 80.0f * 80.0f; }
    void mouseDown (const juce::MouseEvent&) override { down = true; repaint(); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        const bool was = down; down = false; repaint();
        if (was && e.mouseWasClicked() && onGenerate) onGenerate();
    }
private:
    SenseiEditor& ed;
    bool down = false;
};

} // namespace (the parts)

// ================================================================================================ pattern window, rows, overlays

namespace
{
int keyW (const juce::String& t, float px, float tracking, int pad)
{
    return (int) std::ceil (textWidth (font (Face::HeroBold, px, tracking), t)) + 2 * pad + 3;
}

int rowOfVoiceIdx (int voice)
{
    for (int r = 0; r < sensei::sound::kRows; ++r)
        for (int v : sensei::sound::rowVoices (r)) if (v == voice) return r;
    return -1;
}

const char* const kNoteNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
juce::String noteText (int n) { return juce::String (kNoteNames[n % 12]) + juce::String (n / 12 - 2) + " " + juce::String (n); }

juce::String fitText (const juce::Font& f, const juce::String& s, float w)   // clipped with an ellipsis (sound lines only)
{
    if (textWidth (f, s) <= w) return s;
    juce::String t = s;
    while (t.length() > 1 && textWidth (f, t + "...") > w) t = t.dropLastCharacters (1);
    return t + "...";
}

/** The pattern window: frame, ruler, pulse dividers, row names and the lamps. Its row keys, knobs and sound boxes are children; the lamps' mouse is the LampView child. */
class BankView : public juce::Component
{
public:
    static constexpr int kRowTop = 30, kRowH = 38, kLampX = 214, kPad = 3;
    struct Cell { int vel = 0; bool roll = false; };
    explicit BankView (SenseiEditor& e) : ed (e)
    {
        setBounds (338, 138, 880, 348); setName ("bank");
        for (auto& c : cells) c.clear();
    }

    // ---- layout of the pattern on show (JS layout()) ----
    int sp = 16, bars = 2, view = 32, page = 0, lw = 19, gp = 6, step = -1;
    std::vector<int> groups { 4, 4, 4, 4 };
    int nSteps() const { return bars * sp; }
    int bpp() const { return sp == 18 ? 2 : juce::jmax (1, 32 / sp); }
    int pages() const { return juce::jmax (1, (nSteps() + view - 1) / view); }
    int groupIndex (int t) const { int a = 0, k = 0; for (size_t j = 0; j < groups.size(); ++j) { if (a <= t) k = (int) j; a += groups[j]; } return k; }
    bool isGroupStart (int t) const { int a = 0; for (int g : groups) { if (a == t) return true; a += g; } return false; }
    int xOf (int i) const { const int b = i / sp, t = i % sp; return i * lw + (b * (int) groups.size() + groupIndex (t)) * gp; }

    bool audible (int r) const { return ed.processor().audibleRow (r); }
    int vel (int r, int idx) const { return r >= 0 && r < 8 && idx >= 0 && idx < (int) cells[(size_t) r].size() ? cells[(size_t) r][(size_t) idx].vel : 0; }

    /** Reads the pattern on show (message thread). `force` = rebuild whatever the pointer says. Returns true when something changed. */
    bool update (bool force)
    {
        auto& proc = ed.processor();
        const auto* c = proc.getCompiled();
        bool changed = false;
        if (c != nullptr && (c != lastC || force))
        {
            const bool newPattern = c != lastC && lastC != nullptr;
            const auto prevCells = cells;
            const bool sameGrid = prevCells[0].size() == (size_t) (c->pattern.bars * c->pattern.stepsPerBar);
            lastC = c;
            sp = c->pattern.stepsPerBar; bars = c->pattern.bars;
            groups = c->pattern.meter.groups; if (groups.empty()) groups = { 4, 4, 4, 4 };
            view = bpp() * sp; lw = view > 32 ? 17 : 19; gp = view > 32 ? 5 : 6;
            if (page >= pages()) page = 0;
            for (auto& v : cells) v.assign ((size_t) nSteps(), Cell {});
            for (const auto& ev : c->pattern.events)
            {
                const int r = rowOfVoiceIdx (ev.voice), idx = ev.bar * sp + ev.step;
                if (r < 0 || idx < 0 || idx >= nSteps()) continue;
                auto& cell = cells[(size_t) r][(size_t) idx];
                cell.vel = juce::jmax (cell.vel, ev.velocity);
                if (ev.kind == 'r') cell.roll = true;
            }
            if (newPattern) startAnimation (prevCells, sameGrid);
            changed = true;
        }
        if (animating)
        {
            if (nowMs() >= animEnd) animating = false;
            changed = true;
        }
        int st = -1;
        const double q = proc.playQuarterNow();
        if (c != nullptr && q >= 0.0 && sp > 0)
        {
            const double qPerStep = ((double) c->pattern.barTicks / (double) c->pattern.ppq) / (double) sp;
            st = (int) std::floor (q / qPerStep) % juce::jmax (1, nSteps());
            if (followPlay && view > 0 && st / view != page && pages() > 1) { page = st / view; changed = true; }
        }
        if (st != step) { step = st; changed = true; }
        unsigned sig = 0; for (int r2 = 0; r2 < 8; ++r2) sig = sig * 5u + (proc.muted (r2) ? 1u : 0u) + (proc.soloed (r2) ? 2u : 0u);
        if (sig != lastSig) { lastSig = sig; changed = true; }
        if (changed) repaint();
        return changed;
    }
    void setPage (int p) { page = juce::jlimit (0, pages() - 1, p); followPlay = false; repaint(); }

    // ---- the landing animation (proto2 install() / cell()): after GENERATE / PATTERN the lamps flicker at random and land one after the other, ~0.25 s in all;
    //      after MUTATE / EVOLVE / HISTORY / a knob only the hits that changed flicker in. The sound is already the new pattern: nothing waits for the lamps. ----
    static double nowMs() { return juce::Time::getMillisecondCounterHiRes(); }
    bool animationActive() const { return animating; }
    double animationSpanMs() const { return animEnd - animStart; }
    void settleAnimation() { animating = false; animEnd = 0; for (auto& r : land) std::fill (r.begin(), r.end(), 0.0); }
    void startAnimation (const std::array<std::vector<Cell>, 8>& prev, bool sameGrid)
    {
        auto& proc = ed.processor();
        const unsigned rc = proc.rollCount.load();
        const bool rolled = rc != seenRoll;
        const bool full = rolled && proc.rollKind.load() == 1;
        seenRoll = rc;
        const int n = nSteps();
        static juce::Random rnd (0x5E15E1);
        animStart = nowMs(); animEnd = animStart;
        for (int r = 0; r < 8; ++r)
        {
            land[(size_t) r].assign ((size_t) n, 0.0); scr[(size_t) r].assign ((size_t) n, 0);
            const bool locked = proc.rowLocked (r);
            for (int i = 0; i < n; ++i)
            {
                double t = 0;
                if (full) { if (! locked) { t = animStart + (double) i / (double) n * 130.0 + (double) r * 12.0 + rnd.nextDouble() * 30.0; scr[(size_t) r][(size_t) i] = 1; } }
                else if (sameGrid && prev[(size_t) r][(size_t) i].vel != cells[(size_t) r][(size_t) i].vel) t = animStart + 30.0 + rnd.nextDouble() * 100.0;
                land[(size_t) r][(size_t) i] = t;
                animEnd = std::max (animEnd, t + (t > 0 ? 150.0 : 0.0));
            }
        }
        animating = animEnd > animStart;
    }
    /** What lamp (r, idx) shows now: a flicker while it has not landed, then its hit with a flash that fades in 150 ms. */
    int shownVel (int r, int idx, float& flash) const
    {
        flash = 0.0f;
        const int fin = vel (r, idx);
        if (! animating || land[(size_t) r].size() <= (size_t) idx) return fin;
        const double L = land[(size_t) r][(size_t) idx], now = nowMs();
        if (L <= 0) return fin;
        if (now < L && scr[(size_t) r][(size_t) idx])
        {
            const unsigned h = ((unsigned) idx * 73856093u) ^ ((unsigned) r * 19349663u) ^ ((unsigned) (now / 70.0) * 83492791u);
            return (h % 100u) < 38u ? 30 + (int) ((h >> 8) % 90u) : 0;
        }
        if (now >= L) flash = juce::jlimit (0.0f, 1.0f, 1.0f - (float) ((now - L) / 150.0));
        return fin;
    }
    bool followPlay = true;
    std::array<std::vector<double>, 8> land;
    std::array<std::vector<char>, 8> scr;
    double animStart = 0, animEnd = 0;
    bool animating = false;
    unsigned seenRoll = 0;

    /** The lamp under a point (bank coordinates): row, step on the page, or -1. */
    bool cellAt (juce::Point<int> p, int& row, int& s) const
    {
        const int y = p.y - kPad - kRowTop;
        if (y < 0 || y >= 8 * kRowH) return false;
        row = y / kRowH;
        const int x = p.x - kPad - kLampX;
        for (int i = 0; i < view; ++i)
            if (x >= xOf (i) && x < xOf (i) + lw) { s = i; return true; }
        return false;
    }
    juce::Rectangle<float> lampBox (int row, int s) const
    {
        return { (float) (kPad + kLampX + xOf (s)), (float) (kPad + kRowTop + row * kRowH), (float) lw, (float) kRowH };
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (ink); g.fillRoundedRectangle (r, 10.0f);
        auto in = r.reduced ((float) kPad);
        g.setColour (ground); g.fillRoundedRectangle (in, 7.0f);
        g.setColour (juce::Colour (0xff0a3f3a)); g.drawRoundedRectangle (in.reduced (1.0f), 6.0f, 2.0f);
        g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.6f), 0, in.getY(), juce::Colours::transparentBlack, 0, in.getY() + 18.0f, false));
        g.fillRoundedRectangle (in.reduced (2.0f), 6.0f);
        {   // ink wash (identity B): a faint large ensō and two pools behind the lamps
            juce::Graphics::ScopedSaveState ss (g);
            juce::Path clip; clip.addRoundedRectangle (in.reduced (2.0f), 6.0f);
            g.reduceClipRegion (clip);
            sensei_identity::drawInkWash (g, in);
        }
        drawT (g, "PATTERN", { (float) kPad + 14.0f, (float) kPad + 8.0f, 120.0f, 12.0f }, juce::Justification::centredLeft, Face::Hero, 9.5f, vfdLabel, 0.24f);
        // pulse dividers
        for (int i = 1; i < view; ++i)
        {
            const int t = i % sp;
            if (! isGroupStart (t)) continue;
            g.setColour (t == 0 ? juce::Colour (0xff2c625d) : vfdLine);
            g.fillRect ((float) (kPad + kLampX + xOf (i) - (int) std::round (gp / 2.0)), (float) (kPad + 30), 1.0f, 306.0f);
        }
        // ruler
        const bool odd = sp != 16;
        for (int s = 0; s < view; ++s)
        {
            const int b = s / sp, t = s % sp, ab = page * bpp() + b + 1;
            juce::String tx = juce::CharPointer_UTF8 ("\xC2\xB7");
            if (! odd) { if (t % 4 == 0) tx = t == 0 ? juce::String (ab) + "." : juce::String (t / 4 + 1); }
            else if (t % 2 == 0) tx = t == 0 ? juce::String (ab) + "." : juce::String (t / 2 + 1);
            const bool ph = page * view + s == step;
            drawT (g, tx, { (float) (kPad + kLampX + xOf (s)), (float) kPad + 8.0f, (float) lw + 12.0f, 18.0f }, juce::Justification::centredLeft, Face::Mono, 9.0f, ph ? gold : vfdLabel);
        }
        // row names (the tags and sound lines are their own components)
        for (int r2 = 0; r2 < 8; ++r2)
        {
            const bool muted = ed.processor().muted (r2), dim = ! muted && ! audible (r2);
            const float a = muted || dim ? 0.4f : 1.0f;
            const float y = (float) (kPad + kRowTop + r2 * kRowH + 3);
            auto box = juce::Rectangle<float> ((float) kPad + 14.0f, y, 76.0f, 13.0f);
            drawT (g, kRowName[r2], box, juce::Justification::centredLeft, Face::HeroBold, 10.0f, cream.withAlpha (a), 0.08f);
            if (muted)
            {
                const float w = textWidth (font (Face::HeroBold, 10.0f, 0.08f), kRowName[r2]);
                g.setColour (cream.withAlpha (a)); g.fillRect (box.getX(), box.getCentreY(), w, 1.0f);
            }
        }
        // lamps
        const int off = page * view;
        for (int r2 = 0; r2 < 8; ++r2)
        {
            const bool aud = audible (r2);
            for (int s = 0; s < view; ++s)
            {
                const int idx = off + s;
                auto lb = lampBox (r2, s);
                const auto c = lb.getCentre();
                if (idx >= nSteps()) { g.setColour (juce::Colour (0xff0f4b46).withAlpha (0.25f)); g.fillEllipse (juce::Rectangle<float> (5.0f, 5.0f).withCentre (c)); continue; }
                float flash = 0.0f;
                const int v = shownVel (r2, idx, flash);
                const bool on = v > 0, isStep = idx == step;
                if (on)
                {
                    const float vv = (float) v / 127.0f, d = 7.0f + vv * ((float) lw - 7.0f), b = 0.45f + vv * 0.55f;
                    const float alpha = aud ? juce::jmin (1.0f, b + 0.1f) : 0.4f;
                    auto cr = juce::Rectangle<float> (d, d).withCentre (c);
                    if (aud)
                    {
                        const float blur = 4.0f + vv * 10.0f;
                        g.setColour (gold.withAlpha (alpha * (0.25f + vv * 0.5f) * 0.35f)); g.fillEllipse (cr.expanded (blur * 0.5f + 1.0f));
                        g.setColour (gold.withAlpha (alpha * (0.25f + vv * 0.5f) * 0.55f)); g.fillEllipse (cr.expanded (blur * 0.25f + 1.0f));
                    }
                    juce::ColourGradient grad (juce::Colour (0xffFFF3CF), cr.getX() + d * 0.38f, cr.getY() + d * 0.32f, juce::Colour (0xffA9853F), cr.getX() + d * 0.38f + d * 0.8f, cr.getY() + d * 0.32f + d * 0.8f, true);
                    grad.addColour (0.38, juce::Colour (0xffE2C27A)); grad.addColour (0.72, gold);
                    if (! aud) { grad = juce::ColourGradient (juce::Colour (0xff9a9078), cr.getX(), cr.getY(), juce::Colour (0xff6d6650), cr.getRight(), cr.getBottom(), true); }
                    g.setGradientFill (grad); g.setOpacity (alpha); g.fillEllipse (cr);
                    if (flash > 0.0f) { g.setColour (cream.withAlpha (0.55f * flash)); g.fillEllipse (cr.expanded (1.0f + 2.0f * flash)); }
                    if (isStep) { g.setColour (cream.withAlpha (0.9f)); g.drawEllipse (cr.expanded (1.0f), 2.0f); }
                    if (cells[(size_t) r2][(size_t) idx].roll)
                    {
                        g.setColour (gold.withAlpha (alpha));
                        g.fillEllipse (lb.getRight() - 3.0f, lb.getY() + 17.0f, 3.0f, 3.0f); g.fillEllipse (lb.getRight() - 7.0f, lb.getY() + 17.0f, 3.0f, 3.0f);
                    }
                }
                else
                {
                    const float d = isStep ? 8.0f : 5.0f;
                    auto cr = juce::Rectangle<float> (d, d).withCentre (c);
                    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff0f4b46), cr.getX() + d * 0.4f, cr.getY() + d * 0.35f, juce::Colour (0xff093d39), cr.getRight(), cr.getBottom(), true));
                    g.fillEllipse (cr);
                    if (isStep) { g.setColour (cream.withAlpha (0.9f)); g.drawEllipse (cr.expanded (1.0f), 2.0f); }
                }
            }
        }
    }

private:
    SenseiEditor& ed;
    std::array<std::vector<Cell>, 8> cells;
    const sensei_plugin::Compiled* lastC = nullptr;
    unsigned lastSig = 0xffffffffu;
    friend class LampView;
};

/** The lamps' mouse: click = add / remove a hit, drag up / down on a hit = velocity, shift-click = ghost (D28). Every edit turns the row's pattern lock on. */
class LampView : public Ctl
{
public:
    LampView (SenseiEditor& e, BankView& b) : Ctl (e, "lamps"), ed (e), bv (b)
    {
        setBounds (BankView::kPad + BankView::kLampX, BankView::kPad + BankView::kRowTop, 640, 8 * BankView::kRowH);
        hoverStatic = "PATTERN - click an empty lamp to add a hit, a hit to remove it; drag up or down on a hit for its velocity; shift-click makes a ghost";
    }
    juce::String hoverText() const override { return hoverNow.isNotEmpty() ? hoverNow : hoverStatic; }

    static juce::String cellHover (SenseiProcessor& proc, int row, int idx)
    {
        const auto* c = proc.getCompiled();
        if (c == nullptr) return {};
        const int sp = c->pattern.stepsPerBar;
        juce::String evs;
        for (const auto& e : c->pattern.events)
            if (rowOfVoiceIdx (e.voice) == row && e.bar * sp + e.step == idx)
            {
                juce::String vn (sensei::sound::kVoiceNames[e.voice]); vn = vn.replaceCharacter ('_', ' ');
                evs << (evs.isEmpty() ? "" : ", ") << vn << " vel " << e.velocity << (e.kind == 'g' ? " ghost" : e.kind == 'r' ? " roll" : e.kind == 'f' ? " fill" : "");
            }
        const juce::String head = juce::String (kRowName[row]) + "  bar " + juce::String (idx / sp + 1) + " step " + juce::String (idx % sp + 1) + "  ";
        if (evs.isEmpty()) return head + "empty - click adds a hit, shift-click a ghost";
        return head + evs + " - click removes it, drag up / down sets the velocity, shift-click makes it a ghost (an edit locks the pattern of the row)";
    }

    bool lampClick (int row, int idx, bool shift)
    {
        auto& proc = ed.processor();
        if (idx >= bv.nSteps()) return false;
        const bool had = bv.vel (row, idx) > 0;
        std::vector<std::pair<int, int>> heard;
        if (had)
            if (const auto* c = proc.getCompiled())
                for (const auto& e : c->pattern.events)
                    if (rowOfVoiceIdx (e.voice) == row && e.bar * c->pattern.stepsPerBar + e.step == idx) heard.push_back ({ e.voice, e.velocity });
        bool ok;
        if (shift) ok = proc.editHit (row, idx, SenseiProcessor::Edit::Ghost);
        else if (had) { ok = proc.editHit (row, idx, SenseiProcessor::Edit::Remove); for (auto& h : heard) proc.audition (h.first, h.second); }
        else ok = proc.editHit (row, idx, SenseiProcessor::Edit::Add, 100);
        bv.update (true);
        return ok;
    }
    bool lampVelocity (int row, int idx, int v)
    {
        const bool ok = ed.processor().editHit (row, idx, SenseiProcessor::Edit::Velocity, juce::jlimit (1, 127, v));
        bv.update (true);
        return ok;
    }

    void paint (juce::Graphics&) override {}
    void mouseMove (const juce::MouseEvent& e) override
    {
        int r, s;
        const auto p = e.getEventRelativeTo (&bv).getPosition();
        hoverNow = bv.cellAt (p, r, s) ? cellHover (ed.processor(), r, bv.page * bv.view + s) : juce::String();
        refreshHover();
    }
    void mouseExit (const juce::MouseEvent& e) override { hoverNow = {}; Ctl::mouseExit (e); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        int r, s;
        down = bv.cellAt (e.getEventRelativeTo (&bv).getPosition(), r, s);
        if (! down) return;
        row = r; idx = bv.page * bv.view + s; moved = false;
        had = idx < bv.nSteps() && bv.vel (row, idx) > 0; v0 = bv.vel (row, idx);
        if (idx >= bv.nSteps()) down = false;
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! down || ! had) return;
        const int dy = -e.getDistanceFromDragStartY();
        if (moved || std::abs (dy) > 3)
        {
            moved = true;
            lampVelocity (row, idx, (int) std::lround (v0 + dy * 1.2));
            hoverNow = juce::String (kRowName[row]) + " hit velocity " + juce::String (bv.vel (row, idx));
            refreshHover();
        }
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! down) return;
        down = false;
        if (moved) return;
        lampClick (row, idx, e.mods.isShiftDown());
        hoverNow = cellHover (ed.processor(), row, idx); refreshHover();
    }
private:
    SenseiEditor& ed; BankView& bv;
    juce::String hoverNow;
    bool down = false, moved = false, had = false;
    int row = 0, idx = 0, v0 = 0;
};

/** The sound under a row's name: its own name, "from <PACK>" when borrowed. Click = next sound of the pool, shift-click = previous; arrows appear on hover. */
class SoundBox : public Ctl
{
public:
    SoundBox (SenseiEditor& e, int r) : Ctl (e, "sound:" + juce::String (r)), ed (e), row (r)
    {
        setBounds (BankView::kPad + 14, BankView::kPad + BankView::kRowTop + r * BankView::kRowH + 16, 74, 20);
    }
    juce::String hoverText() const override
    {
        if (zone < 0) return "Previous sound of the pool";
        if (zone > 0) return "Next sound of the pool";
        return u8 (ed.processor().soundLabel (row).help);
    }
    void paint (juce::Graphics& g) override
    {
        const auto L = ed.processor().soundLabel (row);
        const bool dim = ed.processor().muted (row) || ! ed.processor().audibleRow (row);
        const float a = dim ? 0.4f : 1.0f;
        if (entered) { g.setColour (vfdLine); g.fillRoundedRectangle (getLocalBounds().toFloat(), 3.0f); }
        drawT (g, fitText (font (Face::Mono, 9.0f), u8 (L.text), entered ? 50.0f : 74.0f), { 0.0f, 0.0f, 74.0f, 10.0f }, juce::Justification::centredLeft, Face::Mono, 9.0f, gold.withAlpha (a));
        if (L.from.size() > 0)
            drawT (g, fitText (font (Face::Hero, 9.0f), u8 (L.from), 74.0f), { 0.0f, 10.0f, 74.0f, 10.0f }, juce::Justification::centredLeft, Face::Hero, 9.0f, vfdFrom.withAlpha (a));
        if (entered)
            for (int k = 0; k < 2; ++k)
            {
                auto ar = juce::Rectangle<float> (k == 0 ? 52.0f : 63.0f, 0.0f, 11.0f, 11.0f);
                g.setColour (vfdLine); g.fillRect (ar);
                drawT (g, k == 0 ? "<" : ">", ar, juce::Justification::centred, Face::Mono, 9.0f, cream);
            }
    }
    void mouseMove (const juce::MouseEvent& e) override { const int z = zoneAt (e.position); if (z != zone) { zone = z; refreshHover(); } }
    void mouseEnter (const juce::MouseEvent& e) override { zone = zoneAt (e.position); Ctl::mouseEnter (e); repaint(); }
    void mouseExit (const juce::MouseEvent& e) override { Ctl::mouseExit (e); repaint(); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! e.mouseWasClicked()) return;
        const int z = zoneAt (e.position);
        stepBy (z < 0 ? -1 : z > 0 ? 1 : e.mods.isShiftDown() ? -1 : 1);
    }
    void stepBy (int dir)
    {
        auto& p = ed.processor();
        p.stepSound (p.rowVoice (row), dir);
        refreshHover(); repaint();
    }
private:
    int zoneAt (juce::Point<float> p) const { return p.y > 11.0f ? 0 : p.x >= 52.0f && p.x < 63.0f ? -1 : p.x >= 63.0f ? 1 : 0; }
    SenseiEditor& ed; int row; int zone = 0;
};

/** The small voice tag of a multi-voice row (PRC, LOW, RIDE): click switches which voice the sound line shows and steps. */
class VoiceTag : public Ctl
{
public:
    VoiceTag (SenseiEditor& e, int r) : Ctl (e, "vsel:" + juce::String (r)), ed (e), row (r)
    {
        const float nw = textWidth (font (Face::HeroBold, 10.0f, 0.08f), kRowName[r]);
        setBounds (BankView::kPad + 14 + (int) std::ceil (nw) + 3, BankView::kPad + BankView::kRowTop + r * BankView::kRowH + 3, 40, 13);
        juce::String all;
        for (int v : sensei::sound::rowVoices (r)) all << (all.isEmpty() ? "" : ", ") << juce::String (sensei::sound::kVoiceNames[v]).replaceCharacter ('_', ' ');
        hoverStatic = "Which voice of this row the sound name shows and steps: click to switch (" + all + ")";
    }
    juce::String tag() const { return kVoiceTag[ed.processor().rowVoice (row)]; }
    void paint (juce::Graphics& g) override
    {
        const bool dim = ed.processor().muted (row) || ! ed.processor().audibleRow (row);
        drawT (g, tag(), getLocalBounds().toFloat(), juce::Justification::centredLeft, Face::Mono, 9.0f, gold.withAlpha (dim ? 0.4f : 1.0f), 0.0f);
    }
    void mouseUp (const juce::MouseEvent& e) override { if (e.mouseWasClicked()) { ed.processor().cycleRowSel (row); repaint(); } }
private:
    SenseiEditor& ed; int row;
};

/** Page buttons of the pattern window (4 and 8 bar loops show as pages). */
class PageBtn : public Ctl
{
public:
    PageBtn (SenseiEditor& e, BankView& b, int i) : Ctl (e, "page:" + juce::String (i)), bv (b), index (i) {}
    juce::String label() const
    {
        const int pages = bv.pages();
        if (pages == 1) return "1";
        const int a0 = index * bv.bpp() + 1, b0 = juce::jmin (bv.bars, (index + 1) * bv.bpp());
        return a0 == b0 ? juce::String (a0) : juce::String (a0) + "-" + juce::String (b0);
    }
    juce::String hoverText() const override { return "Show bars " + label(); }
    void paint (juce::Graphics& g) override
    {
        const bool on = bv.page == index;
        g.setColour (on || entered ? gold : vfdEdge); g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.75f), 5.0f, 1.5f);
        drawT (g, label(), getLocalBounds().toFloat(), juce::Justification::centred, Face::Mono, 10.0f, on ? gold : vfdLabel);
    }
    void mouseUp (const juce::MouseEvent& e) override { if (e.mouseWasClicked()) bv.setPage (index); }
private:
    BankView& bv; int index;
};

/** A drag tile of the MIDI OUT strip: DRAG TO DAW (the MIDI clip), AUDIO (the loop as one WAV), STEMS (a ZIP with one WAV per audible row).
    Drag = a file goes out (performExternalDragDropOfFiles); click = a save dialog (async). AUDIO and STEMS are rendered on a background thread while the pointer rests on
    the tile; the tile shows the progress and the drag works once the files are ready. */
class Tile : public Ctl
{
public:
    enum class Kind { Midi, Audio, Stems };
    Tile (SenseiEditor& e, Kind k, juce::Rectangle<int> b, const juce::String& title, const juce::String& sub)
        : Ctl (e, k == Kind::Midi ? "tile:midi" : k == Kind::Audio ? "tile:audio" : "tile:stems"), ed (e), kind (k), tt (title), st (sub) { setBounds (b); }

    /** Called every tick by the editor with the export state of what is on screen. */
    void setStatus (const SenseiProcessor::ExportStatus& s)
    {
        if (kind == Kind::Midi)
        {
            const bool none = s.state == SenseiProcessor::ExportStatus::State::NoRow;
            if (none != noRow) { noRow = none; repaint(); }
            refreshHover();
            return;
        }
        const bool changed = s.state != status.state || std::abs (s.progress - status.progress) > 0.004f || s.rows != status.rows || s.base != status.base;
        status = s;
        noRow = s.state == SenseiProcessor::ExportStatus::State::NoRow;
        if (changed) { repaint(); refreshHover(); }
        if (pendingSave && s.state == SenseiProcessor::ExportStatus::State::Ready) { pendingSave = false; saveDialog(); }
    }
    const SenseiProcessor::ExportStatus& exportState() const { return status; }

    juce::String subText() const
    {
        using S = SenseiProcessor::ExportStatus::State;
        const juce::String dot = juce::String (juce::CharPointer_UTF8 (" \xC2\xB7 "));
        if (kind == Kind::Midi) return noRow ? "NO AUDIBLE ROW" : "MIDI CLIP";
        if (noRow) return "NO AUDIBLE ROW";
        if (status.state == S::Rendering) return "RENDERING " + juce::String ((int) std::lround (status.progress * 100.0f)) + " %";
        const int n = status.rows > 0 ? status.rows : 0;
        if (kind == Kind::Audio) return status.state == S::Ready ? "READY" + dot + "24 BIT" : "WAV" + dot + "24 BIT";
        return status.state == S::Ready ? "READY" + dot + juce::String (n) + " WAVS" : n > 0 ? "ZIP" + dot + juce::String (n) + " WAVS" : "ZIP";
    }

    juce::String hoverText() const override
    {
        using S = SenseiProcessor::ExportStatus::State;
        auto& pr = ed.processor();
        if (kind == Kind::Midi)
            return noRow ? "DRAG TO DAW - no audible row: every row is muted or has no hit"
                         : "DRAG TO DAW - drag into a DAW track or click to save: " + pr.midiFileName() + ", the pattern as a MIDI clip on channel 10; muted rows are left out, with a solo only the soloed rows go in";
        const bool a = kind == Kind::Audio;
        if (noRow) return juce::String (a ? "AUDIO" : "STEMS") + " - no audible row: every row is muted or has no hit";
        const juce::String gx = status.state == S::Ready ? ", gain " + juce::String (status.gainDb >= 0 ? "+" : "") + juce::String (status.gainDb, 1) + " dB" : juce::String();
        const juce::String base = status.base.isNotEmpty() ? status.base : pr.exportBaseName();
        if (status.state == S::Rendering) return juce::String (a ? "AUDIO" : "STEMS") + " - rendering the loop (48 kHz, 24 bit) in the background, " + juce::String ((int) std::lround (status.progress * 100.0f)) + " %; then drag or click";
        if (a) return "AUDIO - drag into a DAW or click to save: " + base + ".wav, the " + juce::String (1 << (int) std::lround (pr.apvts.getRawParameterValue ("bars")->load())) + "-bar loop, 48 kHz 24 bit mono, peak -1 dBFS" + gx;
        return "STEMS - drag into a DAW or click to save: " + base + "_stems.zip, " + juce::String (status.rows) + " WAVs that add up to AUDIO" + gx;
    }

    /** The file a drag offers now: the clip, or the rendered WAV / ZIP; none while rendering. */
    juce::File dragFile() const
    {
        using S = SenseiProcessor::ExportStatus::State;
        if (kind == Kind::Midi) return ed.processor().writeMidiTempFile();
        return status.state == S::Ready ? (kind == Kind::Audio ? status.wav : status.zip) : juce::File();
    }
    /** What a click saves: the same file; the dialog's default name is the file's name. */
    void saveDialog()
    {
        const auto src = dragFile();
        if (! src.existsAsFile()) return;
        const auto ext = src.getFileExtension();
        chooser = std::make_unique<juce::FileChooser> (kind == Kind::Midi ? "Save the MIDI clip" : kind == Kind::Audio ? "Save the audio loop" : "Save the stems",
                                                       juce::File::getSpecialLocation (juce::File::userDesktopDirectory).getChildFile (src.getFileName()), "*" + ext);
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                              [src] (const juce::FileChooser& fc) { const auto r = fc.getResult(); if (r != juce::File()) src.copyFileTo (r.withFileExtension (src.getFileExtension())); });
    }
    void render() { if (kind != Kind::Midi) ed.processor().requestExport(); }

    void paint (juce::Graphics& g) override
    {
        using S = SenseiProcessor::ExportStatus::State;
        auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) getWidth(), 46.0f).reduced (1.0f);
        const bool ready = kind != Kind::Midi && status.state == S::Ready, busy = kind != Kind::Midi && status.state == S::Rendering;
        g.setColour (ink); g.fillRoundedRectangle (r.translated (0, 3.0f), 8.0f);
        g.setColour (cream); g.fillRoundedRectangle (r, 8.0f);
        g.setColour (shade); for (float x = r.getX() + 6.0f; x < r.getRight() - 2.0f; x += 7.0f) g.fillRect (x, r.getY() + 1.0f, 1.0f, r.getHeight() - 2.0f);
        if (busy)   // the render's progress runs along the foot of the tile
        {
            auto bar = juce::Rectangle<float> (r.getX() + 6.0f, r.getBottom() - 6.0f, r.getWidth() - 12.0f, 3.0f);
            g.setColour (ink.withAlpha (0.18f)); g.fillRoundedRectangle (bar, 1.5f);
            g.setColour (gold); g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, status.progress)), 1.5f);
        }
        g.setColour (ink); g.drawRoundedRectangle (r, 8.0f, 2.0f);
        auto ic = juce::Rectangle<float> (28.0f, 28.0f).withCentre ({ 9.0f + 14.0f + 1.0f, 23.0f });
        const float s = 28.0f / 24.0f;
        g.setColour (ink); g.drawRoundedRectangle (ic.getX() + 3 * s, ic.getY() + 3 * s, 18 * s, 18 * s, 2 * s, 1.6f * s);
        juce::Path p;
        auto P = [&] (float x, float y) { return juce::Point<float> (ic.getX() + x * s, ic.getY() + y * s); };
        if (kind == Kind::Midi) { p.startNewSubPath (P (8, 12)); p.lineTo (P (16, 12)); p.startNewSubPath (P (13, 9)); p.lineTo (P (16, 12)); p.lineTo (P (13, 15)); }
        else if (kind == Kind::Audio) { p.startNewSubPath (P (6, 12)); p.lineTo (P (8, 12)); p.lineTo (P (9.5f, 8)); p.lineTo (P (12.5f, 16)); p.lineTo (P (14, 12)); p.lineTo (P (18, 12)); }
        else { for (float y : { 8.0f, 12.0f, 16.0f }) { p.startNewSubPath (P (6, y)); p.lineTo (P (18, y)); } }
        g.strokePath (p, juce::PathStrokeType (1.6f * s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (gold); g.fillEllipse (P (7, 7).x - 0.8f * s, P (7, 7).y - 0.8f * s, 1.6f * s, 1.6f * s);
        drawT (g, tt, { 47.0f, 9.0f, (float) getWidth() - 52.0f, 15.0f }, juce::Justification::centredLeft, Face::HeroBold, 12.0f, ink, 0.16f);
        drawT (g, subText(), { 47.0f, 25.0f, (float) getWidth() - 52.0f, 12.0f }, juce::Justification::centredLeft, Face::HeroBold, 9.0f, ready ? goldDeep : soft, 0.1f);
        if (ready)   // a gold lamp: the files are there
        {
            auto lr = juce::Rectangle<float> (6.0f, 6.0f).withCentre ({ r.getRight() - 12.0f, r.getY() + 12.0f });
            g.setColour (gold.withAlpha (0.35f)); g.fillEllipse (lr.expanded (3.0f)); g.setColour (gold); g.fillEllipse (lr); g.setColour (ink); g.drawEllipse (lr, 1.0f);
        }
        if (noRow) { g.setColour (cream.withAlpha (0.5f)); g.fillRoundedRectangle (r, 8.0f); }
    }

    void mouseEnter (const juce::MouseEvent& e) override { Ctl::mouseEnter (e); if (kind != Kind::Midi) { ed.processor().wantExport (true); render(); } }
    void mouseExit (const juce::MouseEvent& e) override { if (kind != Kind::Midi && ! pendingSave) ed.processor().wantExport (false); Ctl::mouseExit (e); }
    void mouseDown (const juce::MouseEvent&) override { dragged = false; render(); }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragged || e.getDistanceFromDragStart() < 6 || noRow) return;
        const auto f = dragFile();
        if (! f.existsAsFile()) { render(); hub.hover (hoverText()); return; }   // still rendering: hold on, then drag again
        dragged = true;
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ f.getFullPathName() }, false, this);
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (dragged || ! e.mouseWasClicked() || noRow) return;
        if (kind == Kind::Midi || status.state == SenseiProcessor::ExportStatus::State::Ready) { saveDialog(); return; }
        pendingSave = true; ed.processor().wantExport (true); render();   // the dialog opens when the render is ready
    }
    juce::String st;
    bool pendingSave = false;
private:
    SenseiEditor& ed;
    Kind kind; juce::String tt;
    SenseiProcessor::ExportStatus status;
    bool noRow = false, dragged = false;
    std::unique_ptr<juce::FileChooser> chooser;
};

/** The note list under NOTE MAP. With CUSTOM on it is an editor: each voice's note by a left / right arrow (name + number; shift = an octave), saved with the session (D39). */
class NoteGrid : public Ctl
{
public:
    explicit NoteGrid (SenseiEditor& e) : Ctl (e, "notegrid"), ed (e)
    {
        setBounds (722, 606, 492, 92);
        hoverStatic = "NOTE LIST - the MIDI note each voice sends with the chosen map; pick CUSTOM to change them";
    }
    bool custom() const { return ed.processor().noteMapIsCustom(); }
    juce::String sig() const
    {
        juce::String s; const auto nm = ed.processor().currentNoteMap();
        for (int n : nm.note) s << n << ",";
        return s << (int) custom();
    }
    // layout: 4 x 4 read-only; 3 x 5 with arrows in CUSTOM
    juce::Rectangle<float> cell (int v) const
    {
        if (! custom()) { const float cw = ((float) getWidth() - 30.0f) / 4.0f; return { (float) (v % 4) * (cw + 10.0f), (float) (v / 4) * 22.0f, cw, 19.0f }; }
        const float cw = ((float) getWidth() - 20.0f) / 3.0f;
        return { (float) (v % 3) * (cw + 10.0f), (float) (v / 3) * 18.0f, cw, 17.0f };
    }
    juce::Rectangle<float> arrowRect (int v, int dir) const { auto c = cell (v); return dir < 0 ? juce::Rectangle<float> (c.getX() + 72.0f, c.getY(), 15.0f, c.getHeight()) : juce::Rectangle<float> (c.getRight() - 17.0f, c.getY(), 15.0f, c.getHeight()); }
    int arrowAt (juce::Point<float> p, int& dir) const
    {
        if (! custom()) return -1;
        for (int v = 0; v < sensei::kNumVoices; ++v) for (int d : { -1, 1 }) if (arrowRect (v, d).contains (p)) { dir = d; return v; }
        return -1;
    }
    void step (int v, int dir, bool octave)
    {
        auto& pr = ed.processor();
        pr.setCustomNote (v, pr.customNote (v) + dir * (octave ? 12 : 1));
        repaint(); refreshHover();
    }
    juce::String hoverText() const override
    {
        if (hotV < 0) return custom() ? "NOTE LIST - your own note per voice: the arrows beside a voice move it by one, shift by an octave; the clip and the MIDI out send it" : hoverStatic;
        const int n = ed.processor().customNote (hotV);
        juce::String nm = juce::String (sensei::kVoiceNames[hotV]).replaceCharacter ('_', ' ').toUpperCase(), other;
        for (int u = 0; u < sensei::kNumVoices; ++u) if (u != hotV && ed.processor().customNote (u) == n) other = "; another voice has this note";
        return nm + " note " + noteText (n) + " - this arrow sets it " + (hotDir < 0 ? "lower" : "higher") + " by one (shift: an octave); the clip sends it" + other;
    }
    void paint (juce::Graphics& g) override
    {
        const auto nm = ed.processor().currentNoteMap();
        const auto gm = sensei::noteMap (sensei::NOTEMAP_GM);
        const bool cu = custom();
        for (int v = 0; v < sensei::kNumVoices; ++v)
        {
            const auto c = cell (v);
            juce::String name = juce::String (sensei::kVoiceNames[v]).replaceCharacter ('_', ' ').toUpperCase();
            const int n = nm.note[(size_t) v] >= 0 ? nm.note[(size_t) v] : gm.note[(size_t) v];
            if (! cu)
            {
                drawT (g, name, c.withTrimmedLeft (2.0f).withTrimmedRight (2.0f), juce::Justification::centredLeft, Face::Hero, 10.0f, ink, 0.08f);
                drawT (g, noteText (n), c.withTrimmedLeft (2.0f).withTrimmedRight (2.0f), juce::Justification::centredRight, Face::Mono, 10.0f, ink);
            }
            else
            {
                drawT (g, name, { c.getX() + 2.0f, c.getY(), 70.0f, c.getHeight() }, juce::Justification::centredLeft, Face::Hero, 10.0f, ink, 0.04f);
                for (int d : { -1, 1 })
                {
                    auto ar = arrowRect (v, d);
                    const bool hot = hotV == v && hotDir == d;
                    g.setColour (hot ? gold : ink);
                    g.fillPath (trianglePath (juce::Rectangle<float> (7.0f, 8.0f).withCentre (ar.getCentre()), d > 0));
                }
                const bool clash = [&] { for (int u = 0; u < sensei::kNumVoices; ++u) if (u != v && nm.note[(size_t) u] == n) return true; return false; }();
                drawT (g, noteText (n), { c.getX() + 88.0f, c.getY(), c.getWidth() - 88.0f - 18.0f, c.getHeight() }, juce::Justification::centred, Face::Mono, 10.0f, clash ? goldDeep : ink);
            }
            g.setColour (rule); g.fillRect (c.getX(), c.getBottom(), c.getWidth(), 1.0f);
        }
    }
    void mouseMove (const juce::MouseEvent& e) override
    {
        int d = 0; const int v = arrowAt (e.position, d);
        if (v != hotV || d != hotDir) { hotV = v; hotDir = d; repaint(); }
        refreshHover();
    }
    void mouseExit (const juce::MouseEvent& e) override { hotV = -1; Ctl::mouseExit (e); repaint(); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! e.mouseWasClicked()) return;
        int d = 0; const int v = arrowAt (e.position, d);
        if (v >= 0) step (v, d, e.mods.isShiftDown());
    }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        int d = 0; const int v = arrowAt (e.position, d);
        if (v >= 0 && w.deltaY != 0.0f) step (v, w.deltaY > 0 ? 1 : -1, e.mods.isShiftDown());
    }
private:
    SenseiEditor& ed;
    int hotV = -1, hotDir = 0;
};

/** The 4 x 4 list of the 16 genres, in place over the pattern window. */
class GenreGrid : public Ctl
{
public:
    GenreGrid (SenseiEditor& e) : Ctl (e, "genregrid"), ed (e)
    {
        setBounds (338 + 3, 138 + 3, 874, 342);
        setWantsKeyboardFocus (true);
        setVisible (false);
        hoverStatic = "GENRE - pick one of the 16 genres";
    }
    juce::Rectangle<float> cellRect (int i) const
    {
        const float gw = (float) getWidth() - 40.0f, gh = (float) getHeight() - 82.0f, cw = (gw - 24.0f) / 4.0f, ch = (gh - 24.0f) / 4.0f;
        return { 20.0f + (float) (i % 4) * (cw + 8.0f), 42.0f + (float) (i / 4) * (ch + 8.0f), cw, ch };
    }
    juce::Rectangle<float> closeRect() const { return { (float) getWidth() - 12.0f - 26.0f, 5.0f, 26.0f, 20.0f }; }
    int cellAt (juce::Point<float> p) const { for (int i = 0; i < sensei::genreCount(); ++i) if (cellRect (i).contains (p)) return i; return -1; }
    juce::String hoverText() const override
    {
        if (hot < 0) return hoverStatic;
        const int g = hot, first = sensei::genreFirstStyle (g), n = sensei::genreStyleCount (g);
        juce::String s = u8 (sensei::genreName (g)) + " - ";
        for (int i = 0; i < n; ++i) s << (i ? ", " : "") << u8 (sensei::styleEntry (first + i).displayName);
        return s;
    }
    void open() { focus = ed.processor().genreIndex(); hot = -1; setVisible (true); toFront (false); grabKeyboardFocus(); repaint(); }
    void pick (int g)
    {
        ed.showGenreGrid (false);
        auto& pr = ed.processor();
        g = juce::jlimit (0, sensei::genreCount() - 1, g);
        if (g == pr.genreIndex() && pr.stylePos() == 0.0) return;
        pr.commitStyle (g, 0.0);
        pr.rebuildIfNeeded();
    }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (ground); g.fillRoundedRectangle (r, 7.0f);
        g.setColour (vfdLine); g.fillRect (0.0f, 30.0f, r.getWidth(), 1.0f);
        drawT (g, "GENRE", { 20.0f, 9.0f, 120.0f, 12.0f }, juce::Justification::centredLeft, Face::Hero, 9.5f, vfdLabel, 0.24f);
        auto x = closeRect();
        g.setColour (hot == -2 ? gold : vfdEdge); g.drawRoundedRectangle (x, 5.0f, 1.5f);
        juce::Path p; auto ic = juce::Rectangle<float> (9.0f, 9.0f).withCentre (x.getCentre());
        p.startNewSubPath (ic.getX(), ic.getY()); p.lineTo (ic.getRight(), ic.getBottom()); p.startNewSubPath (ic.getRight(), ic.getY()); p.lineTo (ic.getX(), ic.getBottom());
        g.setColour (gold); g.strokePath (p, juce::PathStrokeType (1.6f));
        for (int i = 0; i < sensei::genreCount(); ++i)
        {
            auto c = cellRect (i);
            const bool on = i == ed.processor().genreIndex(), hl = i == hot || i == focus;
            if (hl) { g.setColour (vfdLine); g.fillRoundedRectangle (c, 7.0f); }
            g.setColour (on || hl ? gold : vfdEdge); g.drawRoundedRectangle (c.reduced (0.75f), 7.0f, 1.5f);
            drawT (g, u8 (sensei::genreName (i)), c.withTrimmedBottom (c.getHeight() * 0.5f - 2.0f).withTop (c.getY() + c.getHeight() * 0.5f - 22.0f), juce::Justification::centred, Face::Mono, 14.0f, on ? gold : cream, 0.06f);
            drawT (g, juce::String (sensei::genreStyleCount (i)) + " STYLES", c.withTop (c.getY() + c.getHeight() * 0.5f + 2.0f).withHeight (14.0f), juce::Justification::centred, Face::Mono, 9.5f, vfdLabel, 0.14f);
        }
        g.setColour (vfdLine); g.fillRect (0.0f, r.getHeight() - 27.0f, r.getWidth(), 1.0f);
        drawT (g, juce::String ("ARROWS MOVE ") + kDot + "ENTER OR A CLICK PICKS " + kDot + "ESC CLOSES " + kDot + "PLAYBACK KEEPS RUNNING", { 20.0f, r.getHeight() - 26.0f, r.getWidth() - 30.0f, 26.0f }, juce::Justification::centredLeft, Face::Hero, 9.5f, vfdLabel, 0.18f);
    }
    void mouseMove (const juce::MouseEvent& e) override
    {
        const int h = closeRect().contains (e.position) ? -2 : cellAt (e.position);
        if (h != hot) { hot = h; refreshHover(); repaint(); }
    }
    void mouseExit (const juce::MouseEvent& e) override { hot = -1; Ctl::mouseExit (e); repaint(); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! e.mouseWasClicked()) return;
        if (closeRect().contains (e.position)) { ed.showGenreGrid (false); return; }
        const int i = cellAt (e.position);
        if (i >= 0) pick (i);
    }
    bool keyPressed (const juce::KeyPress& k) override
    {
        const auto c = k.getKeyCode();
        const int mv = c == juce::KeyPress::leftKey ? -1 : c == juce::KeyPress::rightKey ? 1 : c == juce::KeyPress::upKey ? -4 : c == juce::KeyPress::downKey ? 4 : 0;
        if (mv != 0) { focus = juce::jlimit (0, sensei::genreCount() - 1, focus + mv); repaint(); return true; }
        if (c == juce::KeyPress::returnKey || c == juce::KeyPress::spaceKey) { pick (focus); return true; }
        return false;
    }
private:
    SenseiEditor& ed; int hot = -1, focus = 0;
};

/** The kits, grouped under their pack, in place over the pattern window; scrolls inside. */
class KitBrowser : public Ctl
{
public:
    KitBrowser (SenseiEditor& e) : Ctl (e, "kitbrowser"), ed (e)
    {
        setBounds (338 + 3, 138 + 3, 874, 342);
        setVisible (false);
        hoverStatic = "KITS - pick a kit; the sounds roll from it and the pattern stays";
    }
    struct Pack { juce::String title; std::vector<int> ids; };
    std::vector<Pack> packs;
    static constexpr float kColX = 20.0f, kColW = 874.0f - 36.0f, kTop = 37.0f;
    float scroll = 0.0f, contentH = 0.0f;
    int hot = -1;

    void build()
    {
        packs.clear();
        auto bank = ed.processor().getBank();
        if (bank == nullptr) return;
        for (int i : bank->visible())
        {
            const auto& K = bank->sources()[(size_t) i];
            const auto t = K.packTitle.empty() ? juce::String ("ALL PACKS") : u8 (K.packTitle);
            Pack* at = nullptr;
            for (auto& p : packs) if (p.title == t) at = &p;
            if (at == nullptr) { packs.push_back ({ t, {} }); at = &packs.back(); }
            at->ids.push_back (i);
        }
        float y = 0.0f;
        for (auto& p : packs) y += 20.0f + 2.0f + (float) ((p.ids.size() + 3) / 4) * 20.0f + 6.0f;
        contentH = y + 8.0f;
        const float viewH = (float) getHeight() - 31.0f - 27.0f - 6.0f;
        scroll = juce::jlimit (0.0f, juce::jmax (0.0f, contentH - viewH), scroll);
    }
    void open()
    {
        build();
        hot = -1; setVisible (true); toFront (false); grabKeyboardFocus();
        // scroll the current kit into view
        auto bank = ed.processor().getBank();
        const int cur = ed.processor().soundInfo().src;
        float y = 0.0f;
        for (auto& p : packs)
        {
            for (size_t k = 0; k < p.ids.size(); ++k) if (p.ids[k] == cur) { const float ky = y + 22.0f + (float) (k / 4) * 20.0f; const float viewH = (float) getHeight() - 64.0f; if (ky < scroll || ky + 20.0f > scroll + viewH) scroll = juce::jmax (0.0f, ky - viewH * 0.4f); }
            y += 20.0f + 2.0f + (float) ((p.ids.size() + 3) / 4) * 20.0f + 6.0f;
        }
        (void) bank;
        build();
        repaint();
    }
    /** The rectangle of kit item `k` of pack `pi` in component coordinates (scrolled). */
    juce::Rectangle<float> itemRect (size_t pi, size_t k) const
    {
        float y = 0.0f;
        for (size_t i = 0; i < pi; ++i) y += 20.0f + 2.0f + (float) ((packs[i].ids.size() + 3) / 4) * 20.0f + 6.0f;
        const float colw = (kColW - 24.0f) / 4.0f;
        return { kColX + (float) (k % 4) * (colw + 8.0f), 31.0f + kTop - 31.0f + y + 22.0f + (float) (k / 4) * 20.0f - scroll, colw, 20.0f };
    }
    juce::Rectangle<float> packRect (size_t pi) const
    {
        float y = 0.0f;
        for (size_t i = 0; i < pi; ++i) y += 20.0f + 2.0f + (float) ((packs[i].ids.size() + 3) / 4) * 20.0f + 6.0f;
        return { kColX, kTop + y - scroll, kColW, 20.0f };
    }
    juce::Rectangle<float> closeRect() const { return { (float) getWidth() - 12.0f - 26.0f, 5.0f, 26.0f, 20.0f }; }
    int itemAt (juce::Point<float> p) const
    {
        if (p.y < 31.0f || p.y > (float) getHeight() - 27.0f) return -1;
        for (size_t i = 0; i < packs.size(); ++i)
            for (size_t k = 0; k < packs[i].ids.size(); ++k) if (itemRect (i, k).contains (p)) return packs[i].ids[k];
        return -1;
    }
    juce::String hoverText() const override
    {
        auto bank = ed.processor().getBank();
        if (hot >= 0 && bank != nullptr)
        {
            const auto& K = bank->sources()[(size_t) hot];
            return "Roll the sounds from the kit " + u8 (K.name) + (K.kind == sensei::sound::Kind::Kit ? " (" + u8 (K.packTitle) + ")" : juce::String()) + "; the pattern stays";
        }
        return hoverStatic;
    }
    void paint (juce::Graphics& g) override
    {
        auto bank = ed.processor().getBank();
        auto r = getLocalBounds().toFloat();
        g.setColour (ground); g.fillRoundedRectangle (r, 7.0f);
        g.setColour (vfdLine); g.fillRect (0.0f, 30.0f, r.getWidth(), 1.0f);
        drawT (g, "KITS", { 20.0f, 9.0f, 120.0f, 12.0f }, juce::Justification::centredLeft, Face::Hero, 9.5f, vfdLabel, 0.24f);
        auto x = closeRect();
        g.setColour (hot == -2 ? gold : vfdEdge); g.drawRoundedRectangle (x, 5.0f, 1.5f);
        juce::Path p; auto ic = juce::Rectangle<float> (9.0f, 9.0f).withCentre (x.getCentre());
        p.startNewSubPath (ic.getX(), ic.getY()); p.lineTo (ic.getRight(), ic.getBottom()); p.startNewSubPath (ic.getRight(), ic.getY()); p.lineTo (ic.getX(), ic.getBottom());
        g.setColour (gold); g.strokePath (p, juce::PathStrokeType (1.6f));
        if (bank == nullptr) return;
        const int cur = ed.processor().soundInfo().src;
        g.saveState();
        g.reduceClipRegion (0, 31, getWidth(), getHeight() - 58);
        for (size_t i = 0; i < packs.size(); ++i)
        {
            auto pr = packRect (i);
            if (pr.getBottom() < 31.0f) { }
            drawT (g, packs[i].title, pr.withTrimmedRight (60.0f), juce::Justification::centredLeft, Face::HeroBold, 10.0f, vfdLabel, 0.2f);
            if (packs[i].title != "ALL PACKS") drawT (g, juce::String ((int) packs[i].ids.size()) + " KITS", pr, juce::Justification::centredRight, Face::Mono, 10.0f, vfdLabel);
            g.setColour (vfdLine); g.fillRect (pr.getX(), pr.getBottom() - 1.0f, pr.getWidth(), 1.0f);
            for (size_t k = 0; k < packs[i].ids.size(); ++k)
            {
                const int id = packs[i].ids[k];
                auto ir = itemRect (i, k);
                if (ir.getBottom() < 31.0f || ir.getY() > (float) getHeight() - 27.0f) continue;
                const auto& K = bank->sources()[(size_t) id];
                if (id == hot) { g.setColour (vfdLine); g.fillRoundedRectangle (ir, 4.0f); }
                int cnt = 0; for (auto& pl : K.pools) cnt += (int) pl.size();
                const auto nm = u8 (K.kitName.empty() ? K.name : K.kitName);
                drawT (g, nm, ir.reduced (8.0f, 0.0f).withTrimmedRight (30.0f), juce::Justification::centredLeft, Face::Mono, 12.0f, id == cur ? gold : cream);
                drawT (g, juce::String (cnt), ir.reduced (8.0f, 0.0f), juce::Justification::centredRight, Face::Mono, 10.0f, vfdLabel);
            }
        }
        g.restoreState();
        // scrollbar
        const float viewH = (float) getHeight() - 58.0f;
        if (contentH > viewH)
        {
            const float th = juce::jmax (24.0f, viewH * viewH / contentH), ty = 31.0f + (viewH - th) * (scroll / (contentH - viewH));
            g.setColour (vfdEdge); g.fillRoundedRectangle ((float) getWidth() - 10.0f, ty, 6.0f, th, 3.0f);
        }
        g.setColour (vfdLine); g.fillRect (0.0f, r.getHeight() - 27.0f, r.getWidth(), 1.0f);
        g.setColour (ground); g.fillRect (0.0f, r.getHeight() - 26.0f, r.getWidth(), 26.0f);
        drawT (g, juce::String ("ESC OR A PICK CLOSES THE LIST ") + kDot + "PLAYBACK KEEPS RUNNING", { 20.0f, r.getHeight() - 26.0f, r.getWidth() - 30.0f, 26.0f }, juce::Justification::centredLeft, Face::Hero, 9.5f, vfdLabel, 0.18f);
    }
    void mouseMove (const juce::MouseEvent& e) override
    {
        const int h = closeRect().contains (e.position) ? -2 : itemAt (e.position);
        if (h != hot) { hot = h; refreshHover(); repaint(); }
    }
    void mouseExit (const juce::MouseEvent& e) override { hot = -1; Ctl::mouseExit (e); repaint(); }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
    {
        const float viewH = (float) getHeight() - 58.0f;
        scroll = juce::jlimit (0.0f, juce::jmax (0.0f, contentH - viewH), scroll - w.deltaY * 220.0f);
        repaint();
    }
    void pick (int id)
    {
        auto& pr = ed.processor();
        const int cur = pr.soundInfo().src;
        ed.showKitBrowser (false);
        if (id != cur) pr.pickSource (id); else pr.setSourceLock (true);
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! e.mouseWasClicked()) return;
        if (closeRect().contains (e.position)) { ed.showKitBrowser (false); return; }
        const int id = itemAt (e.position);
        if (id >= 0) pick (id);
    }
private:
    SenseiEditor& ed;
};

/** Where the "?" notes go (editor coordinates), what they say and on which side of their control. */
struct HelpItem { juce::Rectangle<int> r; const char* text; char pos; bool small; };

/** The "?" popovers, drawn over the panel; they take no mouse. */
class HelpLayer : public juce::Component
{
public:
    HelpLayer() { setInterceptsMouseClicks (false, false); setVisible (false); setName ("help"); }
    std::vector<juce::Rectangle<int>> boxes;
    struct Note { juce::Rectangle<int> box; juce::AttributedString text; juce::String plain; };
    std::vector<Note> notes;

    static juce::TextLayout layoutOf (const juce::String& s, float maxW)
    {
        juce::AttributedString a;
        a.append (s, font (Face::Hero, 12.0f), ink);
        a.setWordWrap (juce::AttributedString::byWord);
        juce::TextLayout tl; tl.createLayout (a, maxW);
        return tl;
    }
    void build (const std::vector<HelpItem>& items, int W, int H)
    {
        notes.clear(); boxes.clear();
        struct Sz { int idx, w, h; };
        std::vector<int> order (items.size());
        for (size_t i = 0; i < items.size(); ++i) order[i] = (int) i;
        std::stable_sort (order.begin(), order.end(), [&] (int a, int b) { return std::strlen (items[(size_t) a].text) > std::strlen (items[(size_t) b].text); });
        auto hit = [] (juce::Rectangle<int> a, juce::Rectangle<int> b) { return ! (a.getRight() + 6 < b.getX() || b.getRight() + 6 < a.getX() || a.getBottom() + 6 < b.getY() || b.getBottom() + 6 < a.getY()); };
        std::vector<juce::Rectangle<int>> smalls;
        for (auto& it : items) if (it.small) smalls.push_back (it.r);
        std::vector<juce::Rectangle<int>> placed;
        for (int oi : order)
        {
            const auto& it = items[(size_t) oi];
            const auto tl = layoutOf (juce::String (it.text), 202.0f);
            const int w = juce::jmin (230, (int) std::ceil (tl.getWidth()) + 28 + 2), h = (int) std::ceil (tl.getHeight()) + 14 + 4;
            int x, y;
            const auto r = it.r;
            if (it.pos == 't') { x = r.getCentreX() - w / 2; y = r.getY() - h - 10; }
            else if (it.pos == 'b') { x = r.getCentreX() - w / 2; y = r.getBottom() + 10; }
            else if (it.pos == 'r') { x = r.getRight() + 10; y = r.getCentreY() - h / 2; }
            else { x = r.getX() - w - 10; y = r.getCentreY() - h / 2; }
            const bool smallAnchor = r.getWidth() * r.getHeight() < 60000;
            auto cl = [&] (int cx, int cy) { return juce::Point<int> (juce::jlimit (6, W - w - 6, cx), juce::jlimit (6, H - h - 36, cy)); };
            auto ok = [&] (int cx, int cy, bool strict)
            {
                if (cx < 6 || cy < 6 || cx + w > W - 6 || cy + h > H - 36) return false;
                const juce::Rectangle<int> b (cx, cy, w, h);
                for (auto& q : placed) if (hit (b, q)) return false;
                if (smallAnchor && hit (b, r)) return false;
                if (strict) for (auto& s : smalls) if (s != r && hit (b, s)) return false;
                return true;
            };
            juce::Point<int> best; bool found = false;
            for (bool strict : { true, false })
            {
                auto c0 = cl (x, y);
                if (ok (c0.x, c0.y, strict)) { best = c0; found = true; break; }
                for (int d = 1; d < 60 && ! found; ++d)
                    for (auto dd : { std::pair<int, int> { 0, 1 }, { 0, -1 }, { 1, 0 }, { -1, 0 }, { 1, 1 }, { -1, 1 }, { 1, -1 }, { -1, -1 } })
                    {
                        auto c = cl (x + dd.first * d * 16, y + dd.second * d * 16);
                        if (ok (c.x, c.y, strict)) { best = c; found = true; break; }
                    }
                if (found) break;
            }
            if (! found) best = cl (x, y);
            placed.push_back ({ best.x, best.y, w, h });
            Note n; n.box = { best.x, best.y, w, h }; n.plain = juce::String (it.text);
            notes.push_back (n);
        }
        for (auto& n : notes) boxes.push_back (n.box);
    }
    void paint (juce::Graphics& g) override
    {
        for (auto& n : notes)
        {
            auto b = n.box.toFloat();
            g.setColour (ink.withAlpha (0.3f)); g.fillRoundedRectangle (b.translated (0, 4.0f), 6.0f);
            g.setColour (cream); g.fillRoundedRectangle (b, 6.0f);
            g.setColour (gold);
            { juce::Graphics::ScopedSaveState ss (g); g.reduceClipRegion (n.box.getX(), n.box.getY(), 6, n.box.getHeight()); g.fillRoundedRectangle (b, 6.0f); }
            g.setColour (ink); g.drawRoundedRectangle (b.reduced (1.0f), 6.0f, 2.0f);
            const auto tl = layoutOf (n.plain, 202.0f);
            if (auto* sink = probeSink()) sink->push_back ({ n.plain, b, 12.0f, (float) tl.getWidth(), false, "help" });
            tl.draw (g, juce::Rectangle<float> ((float) n.box.getX() + 16.0f, (float) n.box.getY() + 9.0f, 202.0f, (float) n.box.getHeight() - 14.0f));
        }
    }
};
} // namespace

// ================================================================================================ the editor

namespace
{
const char* const kHelpVfd = "The STYLE line shows genre, style (or a blend of two) and type as set below. The KIT line shows the named kit the sounds come from and the pack it belongs to (MIX = sounds from every pack): GENERATE and SOUNDS roll a kit that fits the style unless the lock key is on; click the name to browse the kits over the pattern window, the arrows step through them; picking one locks it. BPM: GENERATE and PATTERN roll a tempo inside the style's range; drag or wheel sets it by hand and locks it, the lock key keeps it through the rolls, double-click returns to the style's median. With a host the DAW's tempo shows and wins: outside the style's range SENSEI plays half or double time.";
const char* const kHelpPlay = "PLAY / STOP: PLAY starts the pattern from bar 1 with the rolled sounds and the key then reads STOP. STOP cuts the sound at once and sends the playhead back to bar 1. The space bar does the same. A lit lamp means the key is on.";
const char* const kHelpGenre = "GENRE selector: the arrows step from one genre to the next, a click on the name opens the list of all 16 genres over the pattern window (arrow keys move, Enter or a click picks, Esc closes). Pick a genre and the STYLE fader below jumps to its first style.";
const char* const kHelpStyle = "STYLE fader: one stop per style of the chosen genre. On a stop the style is pure; between two stops SENSEI blends the two neighbours, and the STYLE line shows how much of each. Let go and the same seed is written again in the new style. Arrow keys step stop to stop; double-click returns to the nearest stop.";
const char* const kHelpType = "TYPE narrows GENERATE to one sound character of the style (ANY = no narrowing) and bends the feel a little. A lit lamp means the key is on.";
const char* const kHelpGenerate = "One stroke. A new pattern, a tempo inside the style, a fresh sound for every voice. Locks hold. AUTO lets the knobs follow.";
const char* const kHelpPattern = "PATTERN rolls a new pattern and keeps the sounds you hear.";
const char* const kHelpSounds = "SOUNDS rolls a new sound for every voice and keeps the pattern.";
const char* const kHelpMutate = "A small correction, not a new painting. Part of the pattern changes, the rest stays. The knob sets how much.";
const char* const kHelpEvolve = "EVOLVE: while the loop plays, every 4 bars the pattern changes a little (MUTATE knob = how much). Locked rows and the kit stay. A lit lamp means the key is on.";
const char* const kHelpBank = "The pattern the engine wrote: 8 rows over the loop. Under each voice name is its rolled sound: click it for the next sound of the pool. Left key = pattern lock, right key = sound lock; a lit lamp means the key is on. Brighter, bigger lamp = harder hit; a lamp with dots holds a roll. PERC holds rim, perc and shaker; TOM the three toms; CYMBAL ride and crash. Click an empty lamp to add a hit, a hit to remove it; drag up or down on a hit for its velocity; shift-click makes a ghost. An edit turns that row's pattern lock on; unlock the row to hand it back to the generator. S = solo (only soloed rows play and go into the MIDI clip).";
const char* const kHelpKnobs = "Seven generator knobs. They glide when a style or GENERATE sets them. Drag to turn: on release the same seed is written again with the new value. Double-click returns to the style's own value.";
const char* const kHelpBars = "Loop length in bars; the same seed is written again at the new length. 4 and 8 bars show as pages. A lit lamp means the key is on.";
const char* const kHelpMidi = "Drag this handle into your DAW to drop the pattern as a MIDI clip, or click it to save the file. Muted voices are left out.";
const char* const kHelpAudio = "AUDIO and STEMS: drag them into your DAW. AUDIO = the loop as one 48 kHz 24-bit WAV, STEMS = one WAV per audible row in a ZIP (they add up to AUDIO); peak at or below -1 dBFS.";
const char* const kHelpNotes = "NOTE MAP picks the MIDI note of each voice: GM, Drum Rack, FPC or CUSTOM, where the list becomes an editor. A lit lamp means the key is on.";
}

struct SenseiEditor::Parts
{
    std::vector<std::unique_ptr<juce::Component>> owned;
    StyleFader* fader = nullptr; GenreBar* genre = nullptr; TypeBox* types = nullptr; VfdView* vfd = nullptr; KitBox* kit = nullptr; BpmCtl* bpm = nullptr; Dome* dome = nullptr;
    KeyBtn *kitPrev = nullptr, *kitNext = nullptr, *kitLock = nullptr, *bpmLock = nullptr, *help = nullptr, *play = nullptr;
    KeyBtn *histPrev = nullptr, *histNext = nullptr, *patternKey = nullptr, *soundsKey = nullptr, *mutateKey = nullptr, *autoKey = nullptr, *evolveKey = nullptr;
    std::vector<KeyBtn*> barsKeys, nmKeys;
    BankView* bank = nullptr; LampView* lamps = nullptr; std::vector<PageBtn*> pageBtns;
    std::array<KeyBtn*, 8> lockK {}, waveK {}, muteK {}, soloK {};
    std::array<Knob*, 8> lvl {};
    std::vector<Knob*> knobs;   // the 7 generator knobs then the 8 level knobs
    std::vector<SoundBox*> sounds; std::vector<VoiceTag*> tags;
    NoteGrid* notes = nullptr; GenreGrid* grid = nullptr; KitBrowser* browser = nullptr; HelpLayer* helpLayer = nullptr;
    std::vector<Tile*> tiles;
    juce::String lastSig;
    juce::Rectangle<int> barsRow, kneRect;
};

void SenseiEditor::buildPanel()
{
    auto& P = *parts;
    auto& pr = proc;
    auto add = [&] (auto* c, juce::Component* parent = nullptr) { P.owned.emplace_back (c); (parent ? parent : this)->addAndMakeVisible (c); return c; };
    auto param = [&pr] (const char* id) { return pr.apvts.getParameter (id); };
    auto setParam = [param] (const char* id, double real)
    {
        auto* p = param (id);
        p->beginChangeGesture(); p->setValueNotifyingHost (p->convertTo0to1 ((float) real)); p->endChangeGesture();
    };

    P.fader = add (new StyleFader (*this));
    P.fader->setBounds (340, 107, 700, 28);
    P.vfd = add (new VfdView (*this, *P.fader));
    // the VFD sits under its controls: move it to the back
    P.vfd->toBack();
    P.genre = add (new GenreBar (*this));
    P.types = add (new TypeBox (*this));
    P.kit = add (new KitBox (*this));
    P.bpm = add (new BpmCtl (*this));
    P.dome = add (new Dome (*this));
    P.dome->onGenerate = [this] { proc.generateNew(); };

    // ---- VFD keys ----
    auto lockHover = [] (const char* s) { return juce::String (s); };
    P.kitPrev = add (new KeyBtn (*this, "key:kit-prev", "", KeyBtn::Style::Flat, KeyBtn::Icon::Left, false));
    P.kitNext = add (new KeyBtn (*this, "key:kit-next", "", KeyBtn::Style::Flat, KeyBtn::Icon::Right, false));
    P.kitLock = add (new KeyBtn (*this, "key:kit-lock", "", KeyBtn::Style::KeySm, KeyBtn::Icon::Lock, true));
    P.bpmLock = add (new KeyBtn (*this, "key:bpm-lock", "", KeyBtn::Style::KeySm, KeyBtn::Icon::Lock, true));
    P.kitPrev->setFace ({ 379, 46, 22, 20 }); P.kitNext->setFace ({ 654, 46, 22, 20 });
    P.kitLock->setFace ({ 684, 48, 24, 18 }); P.bpmLock->setFace ({ 772, 40, 24, 18 });
    P.kitPrev->hoverStatic = "Previous kit - rolls new sounds from it, the pattern stays; locks the kit";
    P.kitNext->hoverStatic = "Next kit - rolls new sounds from it, the pattern stays; locks the kit";
    P.kitLock->hoverStatic = lockHover ("KIT LOCK - keep this kit when you press GENERATE or SOUNDS. Picking a kit yourself locks it. A lit lamp means the key is on");
    P.bpmLock->hoverStatic = lockHover ("BPM LOCK - GENERATE and PATTERN keep the current tempo instead of rolling one. A lit lamp means the key is on");
    auto stepKit = [this] (int d)
    {
        auto bank = proc.getBank(); if (bank == nullptr) return;
        const auto& vis = bank->visible(); if (vis.empty()) return;
        const int cur = proc.soundInfo().src;
        int k = 0; for (size_t i = 0; i < vis.size(); ++i) if (vis[i] == cur) k = (int) i;
        proc.pickSource (vis[(size_t) ((k + d + (int) vis.size()) % (int) vis.size())]);
    };
    P.kitPrev->onClick = [stepKit] { stepKit (-1); };
    P.kitNext->onClick = [stepKit] { stepKit (1); };
    P.kitLock->onClick = [this] { proc.setSourceLock (! proc.soundInfo().srcLock); };
    P.bpmLock->onClick = [this] { proc.setBpmLock (! proc.bpmLocked()); };

    // ---- transport ----
    {
        const int pw = keyW ("PLAY", 11.0f, 0.14f, 14);
        P.play = add (new KeyBtn (*this, "key:play", "PLAY", KeyBtn::Style::Key));
        P.play->setFace ({ 1096, 21, pw, 30 });
        P.play->hoverStatic = "PLAY - starts the pattern from bar 1 with the rolled sounds; the space bar does the same. A lit lamp means the key is on";
        P.play->onClick = [this] { play (! proc.internalPlaying.load()); };
        const bool host = proc.wrapperType != juce::AudioProcessor::wrapperType_Standalone && proc.wrapperType != juce::AudioProcessor::wrapperType_Undefined;
        P.play->setVisible (! host);
        if (! host) playKey = P.play;
        P.help = add (new KeyBtn (*this, "key:help", "?", KeyBtn::Style::Key));
        P.help->setFace ({ 1096 + pw + 14, 21, 30, 30 });
        P.help->hoverStatic = "HELP - short notes on the main controls, shown over the panel; lit while they are open. A lit lamp means the key is on";
        P.help->onClick = [this] { showHelp (! helpOn); };
    }

    // ---- generator keys (left column) ----
    {
        auto histBtn = [&] (const char* name, KeyBtn::Icon ic, int x, const char* hov)
        {
            auto* k = add (new KeyBtn (*this, name, "", KeyBtn::Style::Key, ic, false));
            k->setFace ({ x, 350, 40, 26 }); k->hoverStatic = hov; return k;
        };
        P.histPrev = histBtn ("key:hist-prev", KeyBtn::Icon::Left, 80, "HISTORY BACK - returns to the previous roll (Cmd-Z): pattern, sounds, style and tempo come back as they were; the last 32 rolls are kept");
        P.histNext = histBtn ("key:hist-next", KeyBtn::Icon::Right, 236, "HISTORY FORWARD - steps to the next roll after going back (Shift-Cmd-Z)");
        auto genKey = [&] (const char* name, const char* text, int fh, bool lamp, const char* hov)
        {
            auto* k = add (new KeyBtn (*this, name, text, KeyBtn::Style::Key, KeyBtn::Icon::None, lamp));
            k->hoverStatic = hov; (void) fh; return k;
        };
        P.patternKey = genKey ("key:pattern", "PATTERN", 32, false, "PATTERN - rolls a new pattern only; the sounds stay");
        P.soundsKey = genKey ("key:sounds", "SOUNDS", 32, false, "SOUNDS - rolls new sounds from the kit only; the pattern stays");
        P.mutateKey = genKey ("key:mutate", "MUTATE", 30, false, "MUTATE - A small correction, not a new painting. Part of the pattern changes, the rest stays. The MUTATE knob sets how much");
        P.autoKey = genKey ("key:auto", "AUTO", 30, true, "AUTO - GENERATE also moves the knobs to fresh values near the style's own; releasing a knob rewrites the pattern with the same seed. A lit lamp means the key is on");
        P.evolveKey = genKey ("key:evolve", "EVOLVE", 30, true, "EVOLVE - every 4 bars while playing the pattern changes a little (MUTATE sets how much); locked rows and the kit stay. A lit lamp means the key is on");
        auto centre = [&] (std::vector<KeyBtn*> ks, int y, int h)
        {
            int total = 0; std::vector<int> w;
            for (auto* k : ks) { w.push_back (keyW (k->text, 11.0f, 0.14f, 14)); total += w.back(); }
            total += 14 * ((int) ks.size() - 1);
            int x = 30 + (296 - total) / 2;
            for (size_t i = 0; i < ks.size(); ++i) { ks[i]->setFace ({ x, y, w[i], h }); x += w[i] + 14; }
        };
        centre ({ P.patternKey, P.soundsKey }, 388, 32);
        centre ({ P.mutateKey, P.autoKey }, 428, 30);
        centre ({ P.evolveKey }, 468, 30);
        P.patternKey->onClick = [this] { proc.patternNew(); };
        P.soundsKey->onClick = [this] { proc.soundsNow(); };
        P.mutateKey->onClick = [this] { proc.mutateNow(); };
        P.autoKey->onClick = [this, setParam] { setParam ("auto", proc.autoOn() ? 0.0 : 1.0); };
        P.evolveKey->onClick = [this] { proc.setEvolve (! proc.evolveOn()); };
        P.histPrev->onClick = [this] { proc.historyGo (-1); };
        P.histNext->onClick = [this] { proc.historyGo (1); };
    }

    // ---- pattern window ----
    P.bank = add (new BankView (*this));
    P.lamps = add (new LampView (*this, *P.bank), P.bank);
    for (int i = 0; i < 4; ++i)
    {
        auto* b = add (new PageBtn (*this, *P.bank, i), P.bank);
        P.pageBtns.push_back (b);
    }
    static const char* const rowHelp[8] = { "KICK", "SNARE", "CLAP", "HAT CLOSED", "HAT OPEN", "PERC", "TOM", "CYMBAL" };
    for (int r = 0; r < 8; ++r)
    {
        const int top = BankView::kPad + BankView::kRowTop + r * BankView::kRowH;
        P.sounds.push_back (add (new SoundBox (*this, r), P.bank));
        if (sensei::sound::rowVoices (r).size() > 1) P.tags.push_back (add (new VoiceTag (*this, r), P.bank));
        auto key = [&] (const char* nm, const char* label, KeyBtn::Icon ic, int x, const juce::String& hov)
        {
            auto* k = add (new KeyBtn (*this, juce::String (nm) + juce::String (r), label, KeyBtn::Style::KeySm, ic, true), P.bank);
            k->setFace ({ BankView::kPad + x, top + 9, 21, 20 }); k->px = 9.0f; k->tracking = 0.0f; k->hoverStatic = hov; return k;
        };
        const juce::String rn (rowHelp[r]);
        P.lockK[(size_t) r] = key ("key:lock", "", KeyBtn::Icon::Lock, 88, "PATTERN LOCK " + rn + " - GENERATE, PATTERN and MUTATE leave this voice's hits alone. A lit lamp means the key is on");
        P.waveK[(size_t) r] = key ("key:slock", "", KeyBtn::Icon::Wave, 111, "SOUND LOCK " + rn + " - GENERATE, SOUNDS and a new kit keep this voice's sound. A lit lamp means the key is on");
        P.muteK[(size_t) r] = key ("key:mute", "M", KeyBtn::Icon::None, 134, "MUTE " + rn + " - silent in playback and in the MIDI clip. A lit lamp means the key is on");
        P.soloK[(size_t) r] = key ("key:solo", "S", KeyBtn::Icon::None, 157, "SOLO " + rn + " - only the soloed rows play and go into the MIDI clip; several rows may solo; double-click solos this row alone. A lit lamp means the key is on");
        P.lockK[(size_t) r]->onClick = [this, r] { proc.setRowLock (r, ! proc.rowLocked (r)); };
        P.waveK[(size_t) r]->onClick = [this, r] { proc.setSoundLock (r, ! proc.soundInfo().rowLock[(size_t) r]); };
        P.muteK[(size_t) r]->onClick = [this, r] { proc.setMute (r, ! proc.muted (r)); };
        P.soloK[(size_t) r]->onClick = [this, r] { proc.setSolo (r, ! proc.soloed (r)); };
        P.soloK[(size_t) r]->onDoubleClick = [this, r] { proc.soloOnly (r); };
    }

    // ---- knobs ----
    struct KDef { const char* id; const char* name; double lo, hi; const char* help; };
    static const KDef kd[7] = {
        { "density", "DENSITY", 0, 100, "how many hits the engine writes; 50 is as measured in the style" },
        { "complexity", "COMPLEXITY", 0, 100, "ghost notes, offbeat hits, rolls and bar-to-bar variation" },
        { "swing", "SWING", 50, 75, "let the brush linger. Every second 16th lands later. 50 is straight; the style's own is the double-click value" },
        { "humanize", "HUMANIZE", 0, 100, "velocity and micro-timing spread taken from the style's feel profile" },
        { "fill", "FILL", 0, 100, "size of the fill at the end of each phrase; low = no fill, no crash" },
        { "energy", "ENERGY", 0, 100, "adds or removes whole voices and lifts velocity; low = a break, high = full" },
        { "mutate", "MUTATE", 0, 100, "a small correction, not a new painting: the share of hits the MUTATE key changes; the rest stays" } };
    auto gestureFlags = std::make_shared<std::array<bool, 16>>();
    auto makeModel = [&] (int slot, const char* id, const juce::String& name, double lo, double hi, const juce::String& help, bool isSwing, bool isLvl, double defv) -> Knob::Model
    {
        Knob::Model m;
        m.name = name; m.unit = isLvl ? juce::String() : juce::String ("%"); m.help = help; m.lo = lo; m.hi = hi; m.grid = 1;
        m.fmt = [] (double v) { return juce::String ((int) std::lround (v)); };
        auto* raw = pr.apvts.getRawParameterValue (id);
        auto* prm = param (id);
        m.get = [this, raw, isSwing, isLvl] () -> double
        {
            const double v = raw->load();
            if (isSwing) return (double) std::lround (sensei_plugin::swingEngineToPct (v, proc.dnaInfo().swing));
            return (double) (isLvl ? std::lround (v) : std::lround (v * 100.0));
        };
        m.def = [this, isSwing, defv] () -> double { return isSwing ? juce::jlimit (50.0, 75.0, std::floor (proc.dnaInfo().swing + 0.5)) : defv; };
        m.set = [this, prm, isSwing, isLvl, gestureFlags, slot] (double v)
        {
            const double real = isSwing ? sensei_plugin::swingPctToEngine (v, proc.dnaInfo().swing) : isLvl ? v : v / 100.0;
            const bool open = (*gestureFlags)[(size_t) slot];
            if (! open) prm->beginChangeGesture();
            prm->setValueNotifyingHost (prm->convertTo0to1 ((float) real));
            if (! open) prm->endChangeGesture();
        };
        m.gesture = [this, prm, gestureFlags, slot] (bool begin)
        {
            (*gestureFlags)[(size_t) slot] = begin;
            if (begin) { proc.holdRebuild (true); prm->beginChangeGesture(); }
            else { prm->endChangeGesture(); proc.holdRebuild (false); }
        };
        return m;
    };
    for (int i = 0; i < 7; ++i)
    {
        const double defv = i == 6 ? 25.0 : i == 5 ? 75.0 : 50.0;
        auto* k = add (new Knob (*this, juce::String ("knob:") + kd[i].id, false, makeModel (i, kd[i].id, kd[i].name, kd[i].lo, kd[i].hi, kd[i].help, i == 2, false, defv), kd[i].name));
        k->setBounds (30 + i * 92 - 2, 534, 92, 122);
        k->labelTracking = 0.16; k->labelPx = 11.0f;
        P.knobs.push_back (k);
    }
    for (int r = 0; r < 8; ++r)
    {
        const int top = BankView::kPad + BankView::kRowTop + r * BankView::kRowH;
        auto* k = add (new Knob (*this, "knob:lvl" + juce::String (r), true,
                                 makeModel (7 + r, ("lvl" + juce::String (r)).toRawUTF8(), juce::String (rowHelp[r]) + " LEVEL", 0, 100, "output level of this row; 80 is unity", false, true, 80.0), {}), P.bank);
        k->setBounds (BankView::kPad + 182, top + 5, 28, 28);
        P.lvl[(size_t) r] = k; P.knobs.push_back (k);
    }

    // ---- loop bars, note map ----
    {
        const char* bl[4] = { "1", "2", "4", "8" };
        int x = 121;
        for (int i = 0; i < 4; ++i)
        {
            auto* k = add (new KeyBtn (*this, "key:bars" + juce::String (bl[i]), bl[i], KeyBtn::Style::Key));
            k->useMono = true; k->px = 11.0f;
            const int w = (int) std::ceil (textWidth (font (Face::Mono, 11.0f, 0.14f), bl[i])) + 26 + 3;
            k->setFace ({ x, 677, w, 26 }); x += w + 10;
            k->hoverStatic = juce::String (bl[i]) + (i < 2 ? " bar loop. A lit lamp means the key is on" : " bar loop with phrase fill. A lit lamp means the key is on");
            k->onClick = [this, setParam, i] { setParam ("bars", i); proc.rebuildIfNeeded(); };
            P.barsKeys.push_back (k);
        }
        const char* nl[4] = { "GM", "DRUM RACK", "FPC", "CUSTOM" };
        const char* nh[4] = { "Note map: General MIDI drum notes. A lit lamp means the key is on", "Note map: Drum Rack pads, notes 36 up. A lit lamp means the key is on",
                              "Note map: FPC pad layout. A lit lamp means the key is on", "Note map: your own note per voice; the list below turns into an editor. A lit lamp means the key is on" };
        int nx = 854;
        for (int i = 0; i < 4; ++i)
        {
            auto* k = add (new KeyBtn (*this, juce::String ("key:nm-") + nl[i], nl[i], KeyBtn::Style::Key));
            k->px = 10.0f;
            const int w = keyW (nl[i], 10.0f, 0.14f, 8);
            k->setFace ({ nx, 577, w, 24 }); nx += w + 7;
            k->hoverStatic = nh[i];
            k->onClick = [this, setParam, i] { setParam ("notemap", i); proc.rebuildIfNeeded(); };
            P.nmKeys.push_back (k);
        }
    }
    P.notes = add (new NoteGrid (*this));
    P.tiles.push_back (add (new Tile (*this, Tile::Kind::Midi, { 722, 524, 176, 50 }, "DRAG TO DAW", "MIDI CLIP")));
    P.tiles.push_back (add (new Tile (*this, Tile::Kind::Audio, { 906, 524, 150, 50 }, "AUDIO", "WAV 24 BIT")));
    P.tiles.push_back (add (new Tile (*this, Tile::Kind::Stems, { 1064, 524, 150, 50 }, "STEMS", "ZIP")));

    P.grid = add (new GenreGrid (*this));
    P.browser = add (new KitBrowser (*this));
    P.helpLayer = add (new HelpLayer());
    P.helpLayer->setBounds (0, 0, kW, kH);
    P.grid->setVisible (false); P.browser->setVisible (false); P.helpLayer->setVisible (false);
    P.kneRect = { 30, 504, 640, 1 };
}

SenseiEditor::SenseiEditor (SenseiProcessor& p) : AudioProcessorEditor (&p), proc (p)
{
    mark = juce::ImageFileFormat::loadFrom (BinaryData::mark_ink_png, (size_t) BinaryData::mark_ink_pngSize);
    setSize (kW, kH);
    setResizable (false, false);
    setWantsKeyboardFocus (true);
    parts = std::make_unique<Parts>();
    buildPanel();
    addAndMakeVisible (markLink);
    {
        svl::connect::NoticeLine::Style st;
        st.font = font (Face::HeroBold, 11.0f);
        st.text = cream; st.action = gold; st.back = ink; st.edge = gold.withAlpha (0.6f); st.tracking = 1.2f;
        notice.setStyle (st);
        addAndMakeVisible (notice);
    }
    resized();
    addMouseListener (this, true);
    startTimerHz (30);
    tickForTest();
}

SenseiEditor::~SenseiEditor() { removeMouseListener (this); stopTimer(); }

void SenseiEditor::resized()
{
    markArea = svl::markRect (mark, (float) kW - 36.0f, (float) kH - 21.0f, 34.0f);
    markLink.setBounds (markArea.getSmallestIntegerContainer());
    notice.setBounds (480, kH - 40, 280, 34);
    if (parts && parts->helpLayer) parts->helpLayer->setBounds (0, 0, kW, kH);
}

void SenseiEditor::hover (const juce::String& t)
{
    if (t == hoverText) return;
    hoverText = t;
    repaint (0, kH - 42, kW, 42);
}

void SenseiEditor::paint (juce::Graphics& g)
{
    g.fillAll (cream);
    // end cheeks
    for (int side = 0; side < 2; ++side)
    {
        const int x = side == 0 ? 0 : kW - 20;
        g.setColour (ink); g.fillRect (x, 0, 20, kH);
        g.setColour (gold); g.fillRect (side == 0 ? x + 15 : x + 3, 0, 2, kH);
    }
    // brush ring round the GENERATE disc (identity B; the disc is the Dome child, centre 178, 250)
    sensei_identity::drawDiscRing (g, 178.0f, 250.0f, ink);
    // brand
    {
        sensei_identity::drawMark (g, juce::Rectangle<float> (46.0f, 46.0f).withPosition (46.0f, 20.0f), ink);
        drawT (g, "SENSEI", { 102.0f, 14.0f, 240.0f, 52.0f }, juce::Justification::centredLeft, Face::HeroBold, 46.0f, ink, 0.16f);
        g.setColour (gold); g.fillPath (sensei_identity::brushRule (0.0f, 1.0f, 190.0f, 5.0f), juce::AffineTransform::translation (104.0f, 64.0f));
        drawT (g, "DRUM GENERATOR", { 106.0f, 73.0f, 240.0f, 14.0f }, juce::Justification::centredLeft, Face::Hero, 10.5f, soft, 0.34f);
    }
    // section labels with their rules
    auto section = [&] (const juce::String& t, int x, int y, int endX)
    {
        const auto f = font (Face::Hero, 9.5f, 0.26f);
        const float w = textWidth (f, t);
        drawT (g, t, { (float) x, (float) y, w + 6.0f, 13.0f }, juce::Justification::centredLeft, Face::Hero, 9.5f, soft, 0.26f);
        const float x0 = (float) x + w + 10.0f + 6.0f;   // dry-brush rule (identity B), thick at the label, thin at the end
        g.setColour (ink.withAlpha (0.8f)); g.fillPath (sensei_identity::brushRule (0.0f, 1.0f, (float) endX - x0, 5.0f), juce::AffineTransform::translation (x0, (float) y + 4.5f));
    };
    section ("GENERATOR", 30, 504, 647);
    section ("MIDI OUT", 722, 504, 1214);
    drawT (g, "LOOP BARS", { 30.0f, 677.0f, 90.0f, 26.0f }, juce::Justification::centredLeft, Face::Hero, 10.0f, soft, 0.2f);
    drawT (g, "NOTE MAP", { 722.0f, 579.0f, 128.0f, 18.0f }, juce::Justification::centredLeft, Face::Hero, 10.0f, soft, 0.12f);
    drawT (g, juce::String ("MUTED ROWS ARE LEFT OUT OF THE CLIP ") + kDot.trim() + " THE SOUNDS STAY IN SENSEI", { 722.0f, 698.0f, 480.0f, 14.0f }, juce::Justification::centredLeft, Face::Hero, 9.5f, soft, 0.14f);
    // history readout: which of the last rolls is on show
    drawT (g, "HISTORY", { 130.0f, 349.0f, 96.0f, 12.0f }, juce::Justification::centred, Face::HeroBold, 9.0f, soft, 0.22f);
    drawT (g, proc.historySize() > 0 ? juce::String (proc.historyIndex() + 1) + "/" + juce::String (proc.historySize()) : juce::String ("-"), { 130.0f, 362.0f, 96.0f, 14.0f }, juce::Justification::centred, Face::Mono, 11.0f, ink);
    // bottom strip: hover line, mark
    g.setColour (cream); g.fillRect (0, kH - 42, kW, 42);
    g.setColour (rule); g.fillRect (0, kH - 42, kW, 1);
    drawT (g, hoverText, { 44.0f, (float) kH - 42.0f, 900.0f, 42.0f }, juce::Justification::centredLeft, Face::Hero, 13.0f, ink, 0.03f);
    if (! mark.isNull()) g.drawImage (mark, markArea, juce::RectanglePlacement::centred, false);
}

void SenseiEditor::refreshAll (bool full)
{
    auto& P = *parts;
    auto info = proc.soundInfo();
    for (int r = 0; r < 8; ++r)
    {
        P.lockK[(size_t) r]->setOn (proc.rowLocked (r));
        P.waveK[(size_t) r]->setOn (info.rowLock[(size_t) r]);
        P.muteK[(size_t) r]->setOn (proc.muted (r));
        P.soloK[(size_t) r]->setOn (proc.soloed (r));
    }
    P.kitLock->setOn (info.srcLock);
    P.bpmLock->setOn (proc.bpmLocked());
    P.bpmLock->setVisible (! proc.hostMode());
    P.autoKey->setOn (proc.autoOn());
    P.evolveKey->setOn (proc.evolveOn());
    P.histPrev->setDisabled (! proc.historyCan (-1)); P.histNext->setDisabled (! proc.historyCan (1));
    P.help->setOn (helpOn);
    P.play->setOn (proc.internalPlaying.load()); P.play->setText (proc.internalPlaying.load() ? "STOP" : "PLAY");
    const int bars = (int) std::lround (proc.apvts.getRawParameterValue ("bars")->load());
    for (int i = 0; i < 4; ++i) P.barsKeys[(size_t) i]->setOn (i == bars);
    const int nm = (int) std::lround (proc.apvts.getRawParameterValue ("notemap")->load());
    for (int i = 0; i < 4; ++i) P.nmKeys[(size_t) i]->setOn (i == nm);
    {
        const auto es = proc.exportStatus();
        for (auto* t : P.tiles) t->setStatus (es);
        P.notes->refreshHover();
    }
    P.types->refresh();
    P.bank->update (full);
    // pages
    for (size_t i = 0; i < P.pageBtns.size(); ++i)
    {
        const bool vis = P.bank->pages() > 1 && (int) i < P.bank->pages();
        if (P.pageBtns[i]->isVisible() != vis) P.pageBtns[i]->setVisible (vis);
    }
    {
        const int n = P.bank->pages();
        // the page keys sit in the header's free space between the PATTERN label and the ruler (they used to cover the ruler's last beats)
        int x = 3 + 14 + 62;
        for (int i = 0; i < n; ++i)
        {
            const int w = (int) std::ceil (textWidth (font (Face::Mono, 10.0f), P.pageBtns[(size_t) i]->label())) + 10;
            P.pageBtns[(size_t) i]->setBounds (x, 3 + 4, w, 19); x += w + 3;
            jassert (x <= kPad + 214 - 6); // four keys (8 bars) still end before the ruler
        }
    }
    // repaint everything when what the panel says changed
    juce::String sig;
    sig << proc.genreIndex() << "|" << proc.stylePos() << "|" << proc.bpmShown() << "|" << (int) proc.shownSeed() << "|" << proc.kitNameText() << "|" << info.src << "|" << info.type
        << "|" << bars << "|" << nm << "|" << proc.historyIndex() << "/" << proc.historySize() << "|" << (int) proc.evolveOn() << "|" << P.notes->sig() << "|" << (int) proc.hostMode() << "|" << (int) helpOn << "|" << (int) proc.internalPlaying.load();
    if (auto* c = proc.getCompiled()) sig << "|" << (int) c->pattern.events.size() << "|" << c->label;
    for (int r = 0; r < 8; ++r) { const auto L = proc.soundLabel (r); sig << "|" << L.text << L.from << proc.rowVoice (r) << (int) proc.muted (r) << (int) proc.soloed (r) << (int) proc.audibleRow (r); }
    for (auto& k : { P.fader->shownPos() }) sig << "|" << k;
    for (auto* k : P.knobs) sig << "|" << k->shownValue();
    if (sig != P.lastSig) { P.lastSig = sig; repaint(); }
    if (full) { P.fader->tick(); }
}

void SenseiEditor::timerCallback()
{
    ++tickCount;
    auto& P = *parts;
    P.fader->tick();
    for (auto* k : P.knobs) k->tick();
    refreshAll (false);
}

void SenseiEditor::tickForTest()
{
    auto& P = *parts;
    P.fader->tick();
    for (auto* k : P.knobs) k->tickForced();
    refreshAll (true);
}

void SenseiEditor::play (bool on)
{
    if (on == proc.internalPlaying.load()) return;
    proc.internalPlaying.store (on);
    parts->play->setOn (on);
}

bool SenseiEditor::genreGridOpen() const { return parts->grid->isVisible(); }
bool SenseiEditor::kitBrowserOpen() const { return parts->browser->isVisible(); }

void SenseiEditor::showGenreGrid (bool on)
{
    if (on) { showKitBrowser (false); parts->grid->open(); }
    else { parts->grid->setVisible (false); parts->fader->grabKeyboardFocus(); }
}
void SenseiEditor::showKitBrowser (bool on)
{
    if (on) { showGenreGrid (false); parts->browser->open(); }
    else { parts->browser->setVisible (false); parts->fader->grabKeyboardFocus(); }
}

std::vector<panel::Ctl*> SenseiEditor::controls()
{
    std::vector<panel::Ctl*> out;
    std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
    {
        for (auto* ch : c.getChildren())
        {
            if (! ch->isVisible()) continue;
            if (auto* k = dynamic_cast<panel::Ctl*> (ch)) if (k->isControl) out.push_back (k);
            walk (*ch);
        }
    };
    walk (*this);
    return out;
}

juce::Component* SenseiEditor::find (const juce::String& name)
{
    std::function<juce::Component* (juce::Component&)> walk = [&] (juce::Component& c) -> juce::Component*
    {
        for (auto* ch : c.getChildren())
        {
            if (ch->getName() == name) return ch;
            if (auto* f = walk (*ch)) return f;
        }
        return nullptr;
    };
    return walk (*this);
}

static std::vector<HelpItem> helpItemsFor (const juce::Rectangle<int>& playFace, bool showPlay, const juce::Rectangle<int>& barsRow, const std::function<juce::Rectangle<int> (const char*)>& rectOfName)
{
    std::vector<HelpItem> it;
    it.push_back ({ { 340, 5, 740, 66 }, kHelpVfd, 'b', true });
    if (showPlay) it.push_back ({ playFace, kHelpPlay, 'b', false });
    it.push_back ({ { 340, 71, 700, 33 }, kHelpGenre, 'b', true });
    it.push_back ({ { 340, 107, 700, 28 }, kHelpStyle, 'b', true });
    it.push_back ({ { 1052, 72, 166, 64 }, kHelpType, 'b', true });
    it.push_back ({ { 98, 170, 160, 160 }, kHelpGenerate, 'r', false });
    it.push_back ({ rectOfName ("key:pattern"), kHelpPattern, 'l', false });
    it.push_back ({ rectOfName ("key:sounds"), kHelpSounds, 'r', false });
    it.push_back ({ rectOfName ("key:mutate"), kHelpMutate, 'r', false });
    it.push_back ({ rectOfName ("key:evolve"), kHelpEvolve, 'r', false });
    it.push_back ({ { 338, 138, 880, 348 }, kHelpBank, 't', false });
    it.push_back ({ { 30, 504, 640, 1 }, kHelpKnobs, 't', false });
    it.push_back ({ barsRow, kHelpBars, 't', false });
    it.push_back ({ { 722, 524, 176, 46 }, kHelpMidi, 't', false });
    it.push_back ({ { 906, 524, 308, 46 }, kHelpAudio, 't', false });
    it.push_back ({ { 722, 581, 128, 15 }, kHelpNotes, 't', false });
    return it;
}

void SenseiEditor::showHelp (bool on)
{
    helpOn = on;
    auto& P = *parts;
    P.help->setOn (on);
    if (on)
    {
        auto rectOfName = [this] (const char* n) { auto* c = find (n); return c ? getLocalArea (c->getParentComponent(), c->getBounds()) : juce::Rectangle<int>(); };
        const auto playFace = P.play->faceInParent();
        juce::Rectangle<int> barsRow = P.barsKeys.front()->getBounds().getUnion (P.barsKeys.back()->getBounds()).withLeft (30);
        P.helpLayer->build (helpItemsFor (playFace, P.play->isVisible(), barsRow, rectOfName), kW, kH);
    }
    P.helpLayer->setVisible (on);
    P.helpLayer->toFront (false);
    repaint();
}

std::vector<juce::Rectangle<int>> SenseiEditor::helpBoxes() const { return parts->helpLayer->boxes; }

bool SenseiEditor::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::escapeKey)
    {
        if (helpOn) showHelp (false);
        if (kitBrowserOpen()) showKitBrowser (false);
        if (genreGridOpen()) showGenreGrid (false);
        return true;
    }
    if (k.getModifiers().isCommandDown() && (k.getKeyCode() == 'Z' || k.getKeyCode() == 'z'))   // Cmd-Z back, Shift-Cmd-Z forward (D29)
    {
        proc.historyGo (k.getModifiers().isShiftDown() ? 1 : -1);
        return true;
    }
    if (k == juce::KeyPress::spaceKey && playKey != nullptr && ! genreGridOpen()) { play (! proc.internalPlaying.load()); return true; }
    return false;
}

void SenseiEditor::mouseDown (const juce::MouseEvent& e)
{
    auto& P = *parts;
    auto inside = [&] (juce::Component* root) { for (auto* c = e.originalComponent; c != nullptr; c = c->getParentComponent()) if (c == root) return true; return false; };
    if (helpOn && ! inside (P.help)) showHelp (false);
    if (kitBrowserOpen() && ! inside (P.browser) && ! inside (P.kit) && ! inside (P.kitPrev) && ! inside (P.kitNext)) showKitBrowser (false);
    if (genreGridOpen() && ! inside (P.grid) && ! inside (&P.genre->nameBox)) showGenreGrid (false);
}

// ---- checks ----
juce::StringArray SenseiEditor::faderNames() const { return parts->fader->geometry().names; }
double SenseiEditor::faderShown() const { return parts->fader->shownPos(); }
bool SenseiEditor::testLampClick (int row, int idx, bool shift) { return parts->lamps->lampClick (row, idx, shift); }
bool SenseiEditor::testLampVelocity (int row, int idx, int v) { return parts->lamps->lampVelocity (row, idx, v); }
int SenseiEditor::lampVelocity (int row, int idx) const { return parts->bank->vel (row, idx); }
juce::String SenseiEditor::lampHover (int row, int idx) const { return LampView::cellHover (proc, row, idx); }
int SenseiEditor::pageCount() const { return parts->bank->pages(); }
juce::String SenseiEditor::soundBoxHover (int row) const { return parts->sounds[(size_t) row]->hoverText(); }
void SenseiEditor::clickSoundBox (int row, int dir) { parts->sounds[(size_t) row]->stepBy (dir); }

bool SenseiEditor::lampAnimationActive() const { return parts->bank->animationActive(); }
double SenseiEditor::lampAnimationSpanMs() const { return parts->bank->animationSpanMs(); }
void SenseiEditor::settleLampAnimation() { parts->bank->settleAnimation(); }
juce::File SenseiEditor::tileDragFile (int kind) { return parts->tiles[(size_t) kind]->dragFile(); }
juce::String SenseiEditor::tileSubText (int kind) const { return parts->tiles[(size_t) kind]->subText(); }
juce::String SenseiEditor::tileHoverText (int kind) const { return parts->tiles[(size_t) kind]->hoverText(); }
void SenseiEditor::tileRender (int kind) { proc.wantExport (true); parts->tiles[(size_t) kind]->render(); }
void SenseiEditor::clickNoteArrow (int voice, int dir, bool shift) { parts->notes->step (voice, dir, shift); }
