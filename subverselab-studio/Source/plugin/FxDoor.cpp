#include "FxDoor.h"
#include "Analog.h"
#include "Scopes.h"
#include <complex>

namespace jfui
{
namespace
{
constexpr float kKnobD = 46.0f;

/** the EQ's magnitude (dB) at f: the same RBJ shelves and peak the engine runs (SvlFx.h), evaluated on the message thread */
float eqDbAt (float f, float gl, float gm, float fm, float gh, float sr = 48000.0f)
{
    struct C { double b0, b1, b2, a0, a1, a2; };
    auto shelf = [sr] (double fc, double db, bool high)
    {
        const double A = std::pow (10.0, db / 40.0), w0 = 2.0 * juce::MathConstants<double>::pi * fc / sr, c = std::cos (w0);
        const double al = std::sin (w0) * 0.5 * std::sqrt (2.0), sa = 2.0 * std::sqrt (A) * al;
        if (! high) return C { A * ((A + 1) - (A - 1) * c + sa), 2 * A * ((A - 1) - (A + 1) * c), A * ((A + 1) - (A - 1) * c - sa),
                               (A + 1) + (A - 1) * c + sa, -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - sa };
        return C { A * ((A + 1) + (A - 1) * c + sa), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - sa),
                   (A + 1) - (A - 1) * c + sa, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - sa };
    };
    auto peak = [sr] (double fc, double db)
    {
        const double A = std::pow (10.0, db / 40.0), w0 = 2.0 * juce::MathConstants<double>::pi * fc / sr, c = std::cos (w0), al = std::sin (w0) / 1.8;
        return C { 1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A };
    };
    auto mag = [f, sr] (const C& k)
    {
        const std::complex<double> z = std::polar (1.0, -2.0 * juce::MathConstants<double>::pi * f / sr);
        return std::abs ((k.b0 + k.b1 * z + k.b2 * z * z) / (k.a0 + k.a1 * z + k.a2 * z * z));
    };
    return (float) (20.0 * std::log10 (mag (shelf (120, gl, false)) * mag (peak (fm, gm)) * mag (shelf (6000, gh, true)) + 1e-12));
}
} // namespace

FxDoor::FxDoor (JingFangProcessor& p, std::function<Knob& (const juce::String&, const juce::String&, juce::Rectangle<int>, juce::Component*)> makeKnob,
                juce::Rectangle<int> area)
    : proc (p), full (area)
{
    setInterceptsMouseClicks (true, true);
    // on the other rooms' grid: 8 in from the edge, 8 between the modules. The top row carries the two screens (EQ curve, COMP
    // transfer + gain reduction), the bottom row only selectors and knobs
    const float W = (float) area.getWidth(), H = (float) area.getHeight(), m = 8.0f;
    const float mw = (W - 3 * m) * 0.5f, top = std::round ((H - 3 * m) * 0.6f), bottom = (H - 3 * m) - top;
    auto cell = [&] (int col, int row) { return juce::Rectangle<float> (m + col * (mw + m), row == 0 ? m : 2 * m + top, mw, row == 0 ? top : bottom); };
    modules = { { "EQ", cell (0, 0) }, { "COMP", cell (1, 0) }, { "MOD", cell (0, 1) }, { "ECHO", cell (1, 1) } };

    auto knobRow = [&] (const Module& mod, std::initializer_list<std::pair<const char*, const char*>> ks, float firstX = -1.0f)
    {
        const int n = (int) ks.size();
        const float y = mod.r.getBottom() - 62.0f;
        const float x0 = firstX >= 0 ? firstX : mod.r.getX() + 40.0f, x1 = mod.r.getRight() - 40.0f;
        int i = 0;
        for (auto& [id, text] : ks)
        {
            const float x = n == 1 ? 0.5f * (x0 + x1) : x0 + (x1 - x0) * (float) i / (float) (n - 1);
            const int box = juce::roundToInt (kKnobD + 8.0f);
            if (proc.apvts.getParameter (id) != nullptr)
                makeKnob (id, text, juce::Rectangle<int> (box, box).withCentre ({ juce::roundToInt (x), juce::roundToInt (y) }), this);
            labels.push_back ({ text, { x, y + kKnobD * 0.5f + 13.0f } });
            ++i;
        }
    };
    auto stepper = [&] (const char* id, juce::Rectangle<float> r)
    {
        auto* st = new TypeStepper (proc, id);
        owned.emplace_back (st); addAndMakeVisible (st); st->setBounds (r.toNearestInt());
    };
    const auto& eq = modules[0]; const auto& comp = modules[1]; const auto& mod = modules[2]; const auto& echo = modules[3];
    constexpr float under = 104.0f;                            // from a module's bottom edge to its screen: the knobs, their names and air
    auto view = [] (const Module& md, float below) { return juce::Rectangle<float> (md.r.getX() + 14.0f, md.r.getY() + 42.0f, md.r.getWidth() - 28.0f, md.r.getHeight() - 42.0f - below); };
    eqView = view (eq, under);
    knobRow (eq, { { "fx.eq.low", "LOW" }, { "fx.eq.mid", "MID" }, { "fx.eq.mid_freq", "FREQ" }, { "fx.eq.high", "HIGH" } });
    compView = view (comp, under + 30.0f);
    grView = juce::Rectangle<float> (compView.getX(), compView.getBottom() + 8.0f, compView.getWidth(), 22.0f);
    knobRow (comp, { { "fx.comp.threshold", "THRESHOLD" }, { "fx.comp.ratio", "RATIO" }, { "fx.comp.attack", "ATTACK" }, { "fx.comp.release", "RELEASE" }, { "fx.comp.makeup", "MAKEUP" } });
    stepper ("fx.mod.type", { mod.r.getX() + 14.0f, mod.r.getY() + 46.0f, 160.0f, 22.0f });
    knobRow (mod, { { "fx.mod.rate", "RATE" }, { "fx.mod.depth", "DEPTH" }, { "fx.mod.feedback", "FEEDBACK" }, { "fx.mod.mix", "MIX" } });
    stepper ("fx.echo.type", { echo.r.getX() + 14.0f, echo.r.getY() + 46.0f, 160.0f, 22.0f });
    stepper ("fx.echo.time", { echo.r.getX() + 184.0f, echo.r.getY() + 46.0f, 140.0f, 22.0f });
    knobRow (echo, { { "fx.echo.feedback", "FEEDBACK" }, { "fx.echo.damp", "DAMP" }, { "fx.echo.mix", "MIX" } });
    layoutDoor();
}

void FxDoor::layoutDoor()
{
    setBounds (full.withHeight (juce::jmax (1, juce::roundToInt ((float) full.getHeight() * amount))));
    setVisible (amount > 0.001f);
}

void FxDoor::tick()
{
    if (amount != target)
    {
        const float d = target - amount;
        amount = std::abs (d) < 0.02f ? target : amount + d * 0.42f;   // ~6 frames at 30 Hz, as the other doors
        layoutDoor();
    }
    if (! isVisible()) return;
    juce::String e;
    e << proc.exactValue (svl::FXQ_LOW) << ":" << proc.exactValue (svl::FXQ_MID) << ":" << proc.exactValue (svl::FXQ_MIDF) << ":" << proc.exactValue (svl::FXQ_HIGH);
    if (e != lastEq) { lastEq = e; repaint (eqView.expanded (2.0f).toNearestInt()); }
    juce::String c;
    c << proc.exactValue (svl::FXC_THRESH) << ":" << proc.exactValue (svl::FXC_RATIO) << ":" << proc.exactValue (svl::FXC_MAKEUP);
    if (c != lastComp) { lastComp = c; repaint (compView.expanded (2.0f).toNearestInt()); }
    const float gr = juce::jlimit (0.0f, 24.0f, proc.fxReductionDb());
    if (std::abs (gr - shownGr) > 0.05f) { shownGr = gr; repaint (grView.expanded (2.0f).toNearestInt()); }
}

void FxDoor::paint (juce::Graphics& g)
{
    const auto plate = juce::Rectangle<float> (0.0f, 0.0f, (float) full.getWidth(), (float) full.getHeight());
    roomGround (g, plate);
    for (const auto& mod : modules) roomModule (g, mod.r, mod.title);
    roomFrame (g, plate);
    for (const auto& l : labels) roomPrint (g, l.text, l.at.x, l.at.y, RoomPrint::label, 11.2f, juce::Justification::horizontallyCentred);

    auto screen = [&g] (juce::Rectangle<float> v, std::initializer_list<float> xs, std::initializer_list<float> ys)
    {   // the panel's glass, its lines at the values they stand for
        scopeGlass (g, v, false);
        g.setColour (kLed.withAlpha (0.10f));
        for (float x : xs) g.drawVerticalLine (juce::roundToInt (x), v.getY() + 2.0f, v.getBottom() - 2.0f);
        for (float y : ys) g.drawHorizontalLine (juce::roundToInt (y), v.getX() + 2.0f, v.getRight() - 2.0f);
    };
    auto curve = [&g] (juce::Rectangle<float> v, const juce::Path& p)
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (v.reduced (1.5f).toNearestInt());
        scopeTrace (g, p);
    };
    // the EQ's curve: 20 Hz .. 20 kHz, +-12 dB
    {
        const auto v = eqView;
        auto px = [&] (float f) { return v.getX() + v.getWidth() * std::log10 (f / 20.0f) / 3.0f; };
        auto py = [&] (float db) { return v.getCentreY() - db / 12.0f * v.getHeight() * 0.45f; };
        screen (v, { px (100.0f), px (1000.0f), px (10000.0f) }, { py (-6.0f), py (0.0f), py (6.0f) });
        const float gl = proc.exactValue (svl::FXQ_LOW), gm = proc.exactValue (svl::FXQ_MID), fm = proc.exactValue (svl::FXQ_MIDF), gh = proc.exactValue (svl::FXQ_HIGH);
        juce::Path p;
        for (int i = 0; i <= 160; ++i)
        {
            const float t = (float) i / 160.0f, f = 20.0f * std::pow (1000.0f, t), x = v.getX() + v.getWidth() * t;
            const float y = py (juce::jlimit (-13.0f, 13.0f, eqDbAt (f, gl, gm, fm, gh)));
            if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
        }
        curve (v, p);
    }
    // COMP: the transfer curve (input -48 .. 0 dB across, output down), the threshold, the same soft knee the engine runs
    {
        const auto v = compView;
        auto px = [&] (float db) { return v.getX() + v.getWidth() * (db + 48.0f) / 48.0f; };
        auto py = [&] (float db) { return v.getBottom() - v.getHeight() * (juce::jlimit (-48.0f, 12.0f, db) + 48.0f) / 60.0f; };
        screen (v, { px (-36.0f), px (-24.0f), px (-12.0f) }, { py (-36.0f), py (-24.0f), py (-12.0f) });
        const float T = proc.exactValue (svl::FXC_THRESH), Rt = juce::jmax (1.0f, proc.exactValue (svl::FXC_RATIO)), mk = proc.exactValue (svl::FXC_MAKEUP), Wk = 6.0f;
        g.setColour (Modern::label.withAlpha (0.45f)); g.drawVerticalLine (juce::roundToInt (px (T)), v.getY() + 2.0f, v.getBottom() - 2.0f);
        juce::Path p;
        for (int i = 0; i <= 96; ++i)
        {
            const float x = -48.0f + 48.0f * (float) i / 96.0f;
            float y = x;
            if (2.0f * (x - T) > Wk) y = T + (x - T) / Rt;
            else if (2.0f * (x - T) > -Wk) { const float d = x - T + 0.5f * Wk; y = x + (1.0f / Rt - 1.0f) * d * d / (2.0f * Wk); }
            if (i == 0) p.startNewSubPath (px (x), py (y + mk)); else p.lineTo (px (x), py (y + mk));
        }
        curve (v, p);
    }
    // COMP: gain reduction, 0 .. 24 dB from the right
    {
        const auto v = grView;
        roomWell (g, v);
        const float gr = juce::jmax (0.0f, shownGr), w = (v.getWidth() - 8.0f) * gr / 24.0f;
        g.setColour (kLed); g.fillRoundedRectangle (juce::Rectangle<float> (v.getRight() - 4.0f - w, v.getY() + 5.0f, w, v.getHeight() - 10.0f), 2.0f);
        roomPrint (g, "GR " + juce::String (gr, 1) + " dB", v.getX() + 10.0f, v.getCentreY() - 1.0f, RoomPrint::head, 11.2f, juce::Justification::left);
    }
}
} // namespace jfui
