#include "PluginEditor.h"
#include "Theme.h"
#include "BinaryData.h"

namespace
{
constexpr int kW = 1120, kH = 440, kEar = 36;
constexpr float kKnobY = 326.0f, kNameY = 383.0f, kValueY = 398.0f, kFootY = 424.0f;   // the same places as 3d/panel.py
constexpr float kStart = juce::MathConstants<float>::pi * 1.25f, kEnd = juce::MathConstants<float>::pi * 2.75f;

juce::Point<float> polar (juce::Point<float> c, float r, float angle)
{
    return { c.x + std::sin (angle) * r, c.y - std::cos (angle) * r };
}

/** Silkscreen text with letter spacing, as panel legends were set. */
void tracked (juce::Graphics& g, const juce::String& s, juce::Font f, juce::Rectangle<float> r,
              juce::Justification j, float tracking)
{
    g.setFont (f.withExtraKerningFactor (tracking));
    g.drawText (s, r, j, false);
}

/** The product name in the squared, extended letterforms of late-70s rack
    gear (the Microgramma look), drawn as strokes so no font is shipped.
    Only the letters the name needs. Returns the width drawn. */
float drawProductName (juce::Graphics& g, const juce::String& name, float x, float y, float h)
{
    const float w = 1.34f * h, t = 0.19f * h, r = 0.30f * h, gap = 0.30f * h;
    const float in = t * 0.5f;
    juce::Path all;
    float cx = x;
    for (auto ch : name)
    {
        juce::Path p;
        const float L = cx + in, R = cx + w - in, T = y + in, B = y + h - in, M = y + h * 0.5f;
        switch (ch)
        {
            case 'K':
                p.startNewSubPath (L, T); p.lineTo (L, B);
                p.startNewSubPath (L, M + t * 0.2f); p.lineTo (R, T);
                p.startNewSubPath (L + (R - L) * 0.36f, M - h * 0.12f); p.lineTo (R, B);
                break;
            case 'U':
                p.startNewSubPath (L, T); p.lineTo (L, B - r);
                p.quadraticTo (L, B, L + r, B); p.lineTo (R - r, B);
                p.quadraticTo (R, B, R, B - r); p.lineTo (R, T);
                break;
            case 'B':
            {
                const float rb = r * 0.75f, Rt = R - (R - L) * 0.06f;
                p.startNewSubPath (L, T); p.lineTo (Rt - rb, T); p.quadraticTo (Rt, T, Rt, T + rb);
                p.lineTo (Rt, M - rb * 0.6f); p.quadraticTo (Rt, M, Rt - rb * 0.6f, M); p.lineTo (L, M);
                p.startNewSubPath (L, M); p.lineTo (R - rb, M); p.quadraticTo (R, M, R, M + rb);
                p.lineTo (R, B - rb); p.quadraticTo (R, B, R - rb, B); p.lineTo (L, B); p.closeSubPath();
                p.startNewSubPath (L, T); p.lineTo (L, B);
                break;
            }
            case 'E':
                p.startNewSubPath (R, T); p.lineTo (L + r, T); p.quadraticTo (L, T, L, T + r);
                p.lineTo (L, B - r); p.quadraticTo (L, B, L + r, B); p.lineTo (R, B);
                p.startNewSubPath (L, M); p.lineTo (L + (R - L) * 0.82f, M);
                break;
            default: break;
        }
        all.addPath (p);
        cx += w + gap;
    }
    // The strokes are turned into an outline here and filled, instead of being
    // handed to the renderer to stroke: Direct2D on Windows joins these corners
    // differently and drew spurs on the letters.
    juce::Path outline;
    juce::PathStrokeType (t, juce::PathStrokeType::mitered, juce::PathStrokeType::butt).createStrokedPath (outline, all);
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillPath (outline, juce::AffineTransform::translation (0.0f, 1.2f));
    g.setColour (Theme::ink);
    g.fillPath (outline);
    return cx - gap - x;
}

void glow (juce::Graphics& g, juce::Point<float> c, float radius, juce::Colour col, float alpha)
{
    juce::ColourGradient grad (col.withAlpha (alpha), c.x, c.y, col.withAlpha (0.0f), c.x + radius, c.y, true);
    g.setGradientFill (grad);
    g.fillEllipse (c.x - radius, c.y - radius, radius * 2.0f, radius * 2.0f);
}
#if SVL_LICENSING
/** The activation card wears the panel's own palette and its embedded typefaces. */
svl::LicenseOverlay::Style licenseStyle()
{
    svl::LicenseOverlay::Style s;
    s.panel = Theme::panel;       s.panelDeep = Theme::panelDeep;  s.ink = Theme::ink;
    s.capCream = Theme::capCream; s.gold = Theme::gold;            s.goldDark = Theme::goldDark;
    s.screen = Theme::screen;     s.vfd = Theme::vfd;              s.danger = Theme::danger;
    s.legend = [] (float size) { return Theme::legend (size); };
    s.fine   = [] (float size) { return Theme::fine (size); };
    s.mono   = [] (float size) { return Theme::mono (size); };
    return s;
}
#endif

} // namespace

//==============================================================================
KubbeLookAndFeel::KubbeLookAndFeel()
{
    // Menus and tooltips too: nothing on the panel asks the system for a font.
    setDefaultSansSerifTypeface (faces->regular);
    setColour (juce::PopupMenu::backgroundColourId, Theme::panelDeep);
    setColour (juce::PopupMenu::textColourId, Theme::ink);
    setColour (juce::TooltipWindow::backgroundColourId, Theme::panelDeep);
}

//==============================================================================
Knob::Knob (KubbeProcessor& p, const char* paramId, const char* n, const char* w, float x)
    : id (paramId), name (n), what (w), cx (x), stepped (id == "predelaySync"), proc (p)
{
    setSliderStyle (RotaryVerticalDrag);
    setTextBoxStyle (NoTextBox, false, 0, 0);
    setRotaryParameters (kStart, kEnd, true);
    setTitle (name);
    attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, *this);
    setDoubleClickReturnValue (false, 0.0);   // the attachment sets one; ours goes through a gesture, so it can be undone
    settle();
}

float Knob::angleOf (double p) const { return kStart + (kEnd - kStart) * (float) p; }

void Knob::mouseDoubleClick (const juce::MouseEvent&)
{
    auto* q = proc.apvts.getParameter (id);
    if (isEnabled()) svl::setParamAsGesture (q, q->convertFrom0to1 (q->getDefaultValue()));
}

void Knob::settle() { shown = valueToProportionOfLength (getValue()); repaint(); }

void Knob::glide()
{
    const double to = valueToProportionOfLength (getValue());
    if (shown == to) return;
    if (isMouseButtonDown() || ! (isShowing() || glideHidden)) shown = to;
    else
    {
        const double step = juce::jmax (0.004, std::abs (to - shown) * 0.3);
        shown = std::abs (to - shown) <= step ? to : shown + (to > shown ? step : -step);
    }
    repaint();
}

void Knob::paint (juce::Graphics& g)
{
    const auto c = getLocalBounds().toFloat().getCentre();
    const float a = angleOf (shown), alpha = isEnabled() ? 1.0f : 0.35f;
    if (stepped)
    {
        g.setColour (Theme::ink.withAlpha (alpha));
        g.drawLine ({ polar (c, 5.0f, a), polar (c, 22.0f, a) }, 2.4f);
        return;
    }
    // Gold index, engraved into the cap and run onto the skirt.
    g.setColour (juce::Colours::black.withAlpha (0.55f * alpha));
    g.drawLine ({ polar (c, 8.0f, a).translated (0.0f, 0.8f), polar (c, 33.5f, a).translated (0.0f, 0.8f) }, 4.2f);
    g.setGradientFill (juce::ColourGradient (Theme::goldLight.withMultipliedAlpha (alpha), polar (c, 33.0f, a), Theme::gold.withMultipliedAlpha (alpha), polar (c, 8.0f, a), false));
    g.drawLine ({ polar (c, 8.0f, a), polar (c, 33.5f, a) }, 2.6f);
}

//==============================================================================
CrtDisplay::Curve CrtDisplay::measure (int place, svrb::Controls ctl, bool second)
{
    ctl.freeze = false;                   // Freeze is shown as what it is: no decay
    const double sr = 16000.0;
    const float seconds = juce::jlimit (3.0f, 22.0f, svrb::characterAt (place).rt60 * ctl.decay * 1.6f + 1.5f + ctl.predelayMs * 0.001f);
    const int total = (int) (seconds * sr);
    std::vector<float> l ((size_t) total, 0.0f), r ((size_t) total, 0.0f);
    l[0] = r[0] = 1.0f;
    auto run = [&] (auto& engine)
    {
        engine.prepare (sr, svrb::characterAt (place));
        engine.update (ctl);
        engine.process (l.data(), r.data(), l.data(), r.data(), total);
    };
    if (second) run (*std::make_unique<svrb::ReverbEngine2>()); else run (*std::make_unique<svrb::ReverbEngine>());

    Curve c;
    const int binLen = (int) (binSeconds * sr), bins = total / binLen;
    c.envDb.assign ((size_t) bins, -120.0f);
    c.edcDb.assign ((size_t) bins, -120.0f);
    std::vector<double> energy ((size_t) bins, 0.0), edc ((size_t) bins);
    for (int b = 0; b < bins; ++b)
        for (int i = b * binLen; i < (b + 1) * binLen; ++i)
            energy[(size_t) b] += (double) l[(size_t) i] * l[(size_t) i] + (double) r[(size_t) i] * r[(size_t) i];

    const double peak = *std::max_element (energy.begin(), energy.end()) + 1.0e-30;
    double tail = 1.0e-30;
    for (int b = bins - 1; b >= 0; --b)
        edc[(size_t) b] = (tail += energy[(size_t) b]);
    for (int b = 0; b < bins; ++b)
    {
        c.envDb[(size_t) b] = (float) (10.0 * std::log10 (energy[(size_t) b] / peak + 1.0e-12));
        c.edcDb[(size_t) b] = (float) (10.0 * std::log10 (edc[(size_t) b] / edc[0] + 1.0e-12));
    }

    // T30, extrapolated to 60 dB.
    auto crossing = [&c] (float db)
    {
        for (size_t b = 0; b < c.edcDb.size(); ++b)
            if (c.edcDb[b] < db) return (float) b * binSeconds;
        return (float) c.edcDb.size() * binSeconds;
    };
    c.t60 = (crossing (-35.0f) - crossing (-5.0f)) * 2.0f;
    return c;
}

void CrtDisplay::refresh (bool wait)
{
    {
        const juce::ScopedLock sl (lock);
        if (fresh) { shown = std::move (ready); fresh = false; repaint(); }
    }
    if (busy.load()) return;              // one at a time; the newest setting is picked up when this one is done

    const auto ctl = proc.controlsFor (proc.uiBpm.load());
    const int place = (int) proc.apvts.getRawParameterValue ("place")->load();
    const bool second = proc.secondEngine();
    const juce::String key = juce::String (place) + "|" + juce::String (ctl.decay) + "|" + juce::String (ctl.predelayMs)
                           + "|" + juce::String (ctl.distance) + "|" + juce::String (ctl.lowCutHz) + "|" + juce::String (ctl.highCutHz)
                           + "|" + juce::String ((int) ctl.freeze) + "|" + juce::String (ctl.bpm) + "|" + juce::String ((int) second);
    if (key == lastKey)
        return;
    lastKey = key;

    if (wait) { shown = measure (place, ctl, second); repaint(); return; }
    busy = true;
    pool.addJob ([this, place, ctl, second]
    {
        auto c = measure (place, ctl, second);
        const juce::ScopedLock sl (lock);
        ready = std::move (c); fresh = true;
        busy = false;
    });
}

void CrtDisplay::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();

    const auto screen = b;
    juce::Path tube;
    tube.addRoundedRectangle (screen, 20.0f);
    g.saveState();
    g.reduceClipRegion (tube);

    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff083B33), screen.getCentreX(), screen.getCentreY(),
                                             Theme::screen, screen.getX(), screen.getY(), true));
    g.fillRect (screen);

    const auto plot = screen.reduced (20.0f, 0.0f).withTrimmedTop (30.0f).withTrimmedBottom (22.0f);

    // Graticule: 10 by 6, centre axis with minor ticks, as on a scope.
    g.setColour (Theme::phosphor.withAlpha (0.13f));
    for (int i = 0; i <= 10; ++i)
        g.drawVerticalLine ((int) (plot.getX() + plot.getWidth() * (float) i / 10.0f), plot.getY(), plot.getBottom());
    for (int i = 0; i <= 6; ++i)
        g.drawHorizontalLine ((int) (plot.getY() + plot.getHeight() * (float) i / 6.0f), plot.getX(), plot.getRight());
    g.setColour (Theme::phosphor.withAlpha (0.22f));
    for (int i = 0; i <= 50; ++i)
    {
        const float x = plot.getX() + plot.getWidth() * (float) i / 50.0f;
        g.drawLine (x, plot.getCentreY() - 2.5f, x, plot.getCentreY() + 2.5f, 1.0f);
    }

    if (! shown.envDb.empty())
    {
        // The time axis ends a little after the sound does, so the curve fills the tube at any DECAY.
        size_t end = 0;
        while (end < shown.edcDb.size() && shown.edcDb[end] > -72.0f) ++end;
        const float totalSec = juce::jlimit (0.8f, (float) shown.envDb.size() * binSeconds, (float) end * binSeconds * 1.06f);
        auto xOf = [&] (float sec) { return plot.getX() + sec / totalSec * plot.getWidth(); };
        auto yOf = [&] (float db) { return plot.getY() + juce::jlimit (0.0f, 1.0f, -db / 72.0f) * plot.getHeight(); };

        // Energy per 20 ms as a haze of phosphor; reflections and echoes show as spikes.
        g.setColour (Theme::phosphor.withAlpha (juce::jlimit (0.06f, 0.30f, 1.0f / (0.6f + 0.05f * (float) end))));
        for (size_t i = 0; i < shown.envDb.size(); ++i)
        {
            const float x = xOf ((float) i * binSeconds);
            if (x > plot.getRight()) break;
            g.drawLine (x, yOf (shown.envDb[i]), x, plot.getBottom(), 1.6f);
        }

        g.setColour (Theme::gold.withAlpha (0.8f));
        const float y60 = yOf (-60.0f);
        for (float x = plot.getX(); x < plot.getRight(); x += 8.0f)
            g.drawLine (x, y60, juce::jmin (x + 4.0f, plot.getRight()), y60, 1.0f);
        g.setFont (Theme::mono (9.0f));
        g.drawText ("-60 dB", juce::Rectangle<float> (plot.getRight() - 50.0f, y60 - 13.0f, 50.0f, 12.0f), juce::Justification::right);

        juce::Path edc;
        for (size_t i = 0; i < shown.edcDb.size(); ++i)
        {
            const juce::Point<float> pt (xOf ((float) i * binSeconds), yOf (shown.edcDb[i]));
            if (i == 0) edc.startNewSubPath (pt); else if (pt.x <= plot.getRight()) edc.lineTo (pt);
        }
        const std::pair<float, float> halo[] { { 9.0f, 0.06f }, { 5.0f, 0.14f }, { 2.8f, 0.35f } };
        for (auto [w, a] : halo)
        {
            g.setColour (Theme::phosphor.withAlpha (a));
            g.strokePath (edc, juce::PathStrokeType (w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        g.setColour (Theme::phosphor);
        g.strokePath (edc, juce::PathStrokeType (1.4f));

        g.setColour (Theme::phosphor.withAlpha (0.8f));
        g.setFont (Theme::mono (10.0f));
        const float every = totalSec > 10.0f ? 2.0f : totalSec > 2.5f ? 1.0f : 0.5f;
        for (float t = 0.0f; t <= totalSec; t += every)
            g.drawText (juce::String (t, every < 1.0f ? 1 : 0) + "s", juce::Rectangle<float> (xOf (t) - 16.0f, plot.getBottom() + 4.0f, 32.0f, 12.0f),
                        juce::Justification::centred);
    }

    const int place = (int) proc.apvts.getRawParameterValue ("place")->load();
    const bool frozen = proc.apvts.getRawParameterValue ("freeze")->load() > 0.5f;
    g.setColour (Theme::phosphor.withAlpha (0.85f));
    g.setFont (Theme::mono (10.5f));
    const auto head = screen.reduced (20.0f, 9.0f).removeFromTop (14.0f);
    g.drawText ("HOW THE SOUND DIES AWAY", head, juce::Justification::left);
    g.drawText (frozen ? "HELD" : KubbeProcessor::placeNames[place].toUpperCase(),
                head, juce::Justification::right);

    // Scanlines, curvature shading, glass.
    g.setColour (juce::Colours::black.withAlpha (0.13f));
    for (float y = screen.getY(); y < screen.getBottom(); y += 3.0f)
        g.fillRect (screen.getX(), y, screen.getWidth(), 1.0f);
    g.setGradientFill (juce::ColourGradient (juce::Colours::transparentBlack, screen.getCentreX(), screen.getCentreY(),
                                             juce::Colours::black.withAlpha (0.42f), screen.getX() - 10.0f, screen.getY() - 10.0f, true));
    g.fillRect (screen);
    g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.035f), screen.getX() + 40.0f, screen.getY() + 10.0f,
                                             juce::Colours::white.withAlpha (0.0f), screen.getX() + 40.0f, screen.getY() + screen.getHeight() * 0.45f, false));
    g.fillEllipse (screen.getX() + 10.0f, screen.getY() - 30.0f, screen.getWidth() * 0.7f, screen.getHeight() * 0.6f);
    g.restoreState();

    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.drawRoundedRectangle (screen, 20.0f, 2.0f);
}

//==============================================================================
void VfdReadout::show (const juce::String& d, const juce::String& c)
{
    if (d != digits || c != caption)
    {
        digits = d;
        caption = c;
        repaint();
    }
}

void VfdReadout::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff041A18), b.getCentreX(), b.getY(), juce::Colour (0xff010807), b.getCentreX(), b.getBottom(), false));
    g.fillRoundedRectangle (b, 5.0f);

    // Cells: each char is a digit, '-', '/' or ' '; a '.' lights the previous cell's point.
    struct Cell { char ch = ' '; bool dp = false; };
    std::vector<Cell> cells;
    for (auto ch : digits)
    {
        if (ch == '.' && ! cells.empty()) cells.back().dp = true;
        else cells.push_back ({ (char) ch, false });
    }
    const int numCells = 5;
    while ((int) cells.size() < numCells) cells.insert (cells.begin(), Cell {});
    while ((int) cells.size() > numCells) cells.erase (cells.begin());

    static const uint8_t seg[10] = { 0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f };  // gfedcba
    const float cw = 23.0f, ch = 36.0f, t = 4.6f, slant = 0.12f, gap = 14.0f;
    const float x0 = b.getRight() - 20.0f - (float) numCells * (cw + gap) + gap, y0 = b.getY() + 10.0f;

    auto segment = [&] (float cx, int s)
    {
        juce::Point<float> p1, p2;
        const float hh = ch * 0.5f;
        switch (s)
        {
            case 0: p1 = { 0, 0 };   p2 = { cw, 0 };   break;   // a
            case 1: p1 = { cw, 0 };  p2 = { cw, hh };  break;   // b
            case 2: p1 = { cw, hh }; p2 = { cw, ch };  break;   // c
            case 3: p1 = { 0, ch };  p2 = { cw, ch };  break;   // d
            case 4: p1 = { 0, hh };  p2 = { 0, ch };   break;   // e
            case 5: p1 = { 0, 0 };   p2 = { 0, hh };   break;   // f
            default: p1 = { 0, hh }; p2 = { cw, hh };  break;   // g
        }
        auto map = [&] (juce::Point<float> p) { return juce::Point<float> (cx + p.x + (ch - p.y) * slant, y0 + p.y); };
        const auto a = map (p1), z = map (p2);
        const auto dir = (z - a) / a.getDistanceFrom (z);
        const juce::Point<float> n (-dir.y, dir.x);
        const auto a2 = a + dir * (t * 0.9f), z2 = z - dir * (t * 0.9f);
        juce::Path path;
        path.startNewSubPath (a2 - dir * (t * 0.5f));
        path.lineTo (a2 + n * (t * 0.5f));
        path.lineTo (z2 + n * (t * 0.5f));
        path.lineTo (z2 + dir * (t * 0.5f));
        path.lineTo (z2 - n * (t * 0.5f));
        path.lineTo (a2 - n * (t * 0.5f));
        path.closeSubPath();
        return path;
    };

    for (int i = 0; i < numCells; ++i)
    {
        const float cx = x0 + (float) i * (cw + gap);
        const Cell& cell = cells[(size_t) i];
        uint8_t lit = 0;
        if (cell.ch >= '0' && cell.ch <= '9') lit = seg[cell.ch - '0'];
        else if (cell.ch == '-') lit = 0x40;

        for (int s = 0; s < 7; ++s)
        {
            const bool on = (lit >> s) & 1;
            const auto path = segment (cx, s);
            if (on)
            {
                g.setColour (Theme::vfd.withAlpha (0.18f));
                g.strokePath (path, juce::PathStrokeType (4.0f));
            }
            g.setColour (on ? Theme::vfd : Theme::vfdOff);
            g.fillPath (path);
        }
        if (cell.ch == '/')
        {
            g.setColour (Theme::vfd.withAlpha (0.18f));
            g.drawLine (cx + cw + ch * slant * 0.1f, y0 + 3.0f, cx + ch * slant * 0.9f, y0 + ch - 3.0f, t + 4.0f);
            g.setColour (Theme::vfd);
            g.drawLine (cx + cw + ch * slant * 0.1f, y0 + 3.0f, cx + ch * slant * 0.9f, y0 + ch - 3.0f, t);
        }
        const juce::Point<float> dp (cx + cw + 7.0f, y0 + ch);
        g.setColour (cell.dp ? Theme::vfd : Theme::vfdOff);
        g.fillEllipse (dp.x - 3.0f, dp.y - 3.0f, 6.0f, 6.0f);
    }

    g.setColour (Theme::vfd.withAlpha (0.9f));
    g.setFont (Theme::mono (10.0f));
    g.drawText (caption, b.reduced (14.0f, 5.0f).removeFromBottom (13.0f), juce::Justification::centredLeft);

    // Blue-green filter glass.
    g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.07f), b.getX(), b.getY(), juce::Colours::white.withAlpha (0.0f), b.getX(), b.getCentreY(), false));
    g.fillRoundedRectangle (b, 5.0f);
}

//==============================================================================
void DuckMeter::setDb (float db)
{
    // Needle ballistics: quick down, slower back, like a VU.
    const float target = juce::jlimit (-24.0f, 0.0f, db);
    const float next = needleDb + (target - needleDb) * (target < needleDb ? 0.45f : 0.12f);
    if (std::abs (next - needleDb) > 0.01f)
    {
        needleDb = next;
        repaint();
    }
}

void DuckMeter::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    const auto face = b;
    g.saveState();
    g.reduceClipRegion (face.toNearestInt());
    // Backlit card, warm like the bulb behind it.
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xffFBF5E3), face.getCentreX(), face.getBottom(),
                                             juce::Colour (0xffD9CBA4), face.getX(), face.getY(), true));
    g.fillRect (face);

    const float R = 80.0f;
    const juce::Point<float> pivot (face.getCentreX(), face.getY() + 27.0f + R);
    auto angleOf = [] (float db) { return juce::jmap (db, -24.0f, 0.0f, -0.6f, 0.6f); };

    juce::Path zone;
    zone.addCentredArc (pivot.x, pivot.y, R - 3.0f, R - 3.0f, 0.0f, angleOf (-24.0f), angleOf (-12.0f), true);
    g.setColour (Theme::gold);
    g.strokePath (zone, juce::PathStrokeType (4.0f));
    juce::Path arc;
    arc.addCentredArc (pivot.x, pivot.y, R, R, 0.0f, angleOf (-24.0f), angleOf (0.0f), true);
    g.setColour (Theme::panel);
    g.strokePath (arc, juce::PathStrokeType (1.2f));

    g.setFont (Theme::legend (8.5f));
    for (float db : { 0.0f, -3.0f, -6.0f, -12.0f, -18.0f, -24.0f })
    {
        const float a = angleOf (db);
        g.drawLine ({ polar (pivot, R, a), polar (pivot, R + 6.0f, a) }, 1.2f);
        const auto p = polar (pivot, R + 12.5f, a);
        g.drawText (juce::String ((int) db), juce::Rectangle<float> (p.x - 12.0f, p.y - 6.0f, 24.0f, 12.0f), juce::Justification::centred);
    }
    for (float db = -24.0f; db <= 0.0f; db += 1.5f)
        g.drawLine ({ polar (pivot, R, angleOf (db)), polar (pivot, R + 3.0f, angleOf (db)) }, 0.7f);

    g.setFont (Theme::legend (9.0f).withExtraKerningFactor (0.2f));
    g.drawText ("DUCK   dB", juce::Rectangle<float> (face.getX(), face.getY() + 42.0f, face.getWidth(), 14.0f), juce::Justification::centred);

    const float a = angleOf (needleDb);
    g.setColour (juce::Colours::black.withAlpha (0.18f));
    g.drawLine ({ pivot.translated (2.0f, 2.0f), polar (pivot, R + 8.0f, a).translated (2.0f, 2.0f) }, 1.6f);
    g.setColour (juce::Colour (0xff111413));
    g.drawLine ({ pivot, polar (pivot, R + 8.0f, a) }, 1.4f);

    g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.35f), face.getX(), face.getY(), juce::Colours::white.withAlpha (0.0f), face.getX(), face.getCentreY(), false));
    g.fillRect (face.withHeight (face.getHeight() * 0.45f));
    g.restoreState();
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.drawRect (face, 1.0f);
}

//==============================================================================
namespace
{
struct KnobSpec { const char *id, *name, *what; float x; };
const KnobSpec kKnobs[] {
    { "mix",          "MIX",       "The dry sound alone at 0 %, the place alone at 100 %.",                       113.0f },
    { "decay",        "DECAY",     "How long the place keeps ringing. The seconds are measured, not calculated.", 239.0f },
    { "predelay",     "PRE-DELAY", "Holds the place back so the source stays in front.",                          341.0f },
    { "predelaySync", "SYNC",      "Sets PRE-DELAY to a note length of the song. OFF hands it back to the knob.",  443.0f },
    { "distance",     "DISTANCE",  "Near: the first reflections up front. Far: the whole room, darker.",          569.0f },
    { "width",        "WIDTH",     "From one point in the middle to wider than the place itself.",                671.0f },
    { "lowCut",       "LOW CUT",   "Takes the low end out of the reverb. The dry sound is untouched.",            797.0f },
    { "highCut",      "HIGH CUT",  "Takes the top off the reverb. The dry sound is untouched.",                   899.0f },
    { "duck",         "DUCK",      "The reverb steps back while the source plays and returns after it.",         1025.0f },
};
constexpr float kPlaceX[] { 100.0f, 190.0f, 280.0f }, kFreezeX = 972.0f, kSyncX = 1034.0f, kHelpX = 1020.0f;

/** The values printed round each knob, where they really are on its travel. */
std::vector<std::pair<float, const char*>> scaleOf (const juce::String& id)
{
    if (id == "decay")    return { { 0.25f, "x\xc2\xbc" }, { 1.0f, "x1" }, { 3.0f, "x3" } };
    if (id == "predelay") return { { 0.0f, "0" }, { 50.0f, "50" }, { 250.0f, "250" } };
    if (id == "distance") return { { 0.0f, "NEAR" }, { 0.5f, "" }, { 1.0f, "FAR" } };
    if (id == "width")    return { { 0.0f, "MONO" }, { 1.0f, "100" }, { 1.5f, "150" } };
    if (id == "lowCut")   return { { 20.0f, "20" }, { 150.0f, "150" }, { 1000.0f, "1k" } };
    if (id == "highCut")  return { { 1000.0f, "1k" }, { 6000.0f, "6k" }, { 20000.0f, "20k" } };
    return { { 0.0f, "0" }, { 0.5f, "50" }, { 1.0f, "100" } };
}
} // namespace

KubbeEditor::KubbeEditor (KubbeProcessor& p)
    : AudioProcessorEditor (&p), proc (p), crt (p)
#if SVL_LICENSING
    , licenseOverlay (p.license, licenseStyle())
#endif
{
    setLookAndFeel (&lnf);
    setWantsKeyboardFocus (true);
    setOpaque (true);
    panel = juce::ImageCache::getFromMemory (BinaryData::panel_jpg, BinaryData::panel_jpgSize);
    panelOn = juce::ImageCache::getFromMemory (BinaryData::panel_on_jpg, BinaryData::panel_on_jpgSize);
    mark = juce::ImageCache::getFromMemory (BinaryData::mark_cream_png, BinaryData::mark_cream_pngSize);

    addAndMakeVisible (crt);
    addAndMakeVisible (vfd);
    addAndMakeVisible (meter);
    for (auto* c : { (juce::Component*) &crt, (juce::Component*) &vfd, (juce::Component*) &meter }) c->setInterceptsMouseClicks (false, false);

    for (int i = 0; i < svrb::kNumCharacters; ++i)
    {
        auto b = std::make_unique<Spot> (KubbeProcessor::placeNames[i].toUpperCase(), KubbeProcessor::placeLines[i]);
        b->onClick = [this, i] { svl::setParamAsGesture (proc.apvts.getParameter ("place"), (float) i); };   // one click = one undo step
        addAndMakeVisible (*b);
        places.push_back (std::move (b));
    }
    for (auto& k : kKnobs)
    {
        knobs.push_back (std::make_unique<Knob> (proc, k.id, k.name, k.what, k.x));
        addAndMakeVisible (*knobs.back());
        lastValues.push_back ((float) knobs.back()->getValue());
    }
    auto flip = [this] (const char* id) { return [this, id] { svl::setParamAsGesture (proc.apvts.getParameter (id), param (id) > 0.5f ? 0.0f : 1.0f); }; };
    freeze.onClick = flip ("freeze");
    echoSync.onClick = flip ("echoSync");
    helpSpot.onClick = [this] { setHelp (! help); };
    for (auto* b : { &freeze, &echoSync, &helpSpot }) addAndMakeVisible (*b);
    addAndMakeVisible (markLink);

    // SvlConnect line in the panel's own faces and colours; it shows itself only when there is something to say.
    svl::connect::NoticeLine::Style ns;
    ns.font = Theme::legend (8.5f); ns.text = Theme::ink; ns.action = Theme::gold; ns.back = Theme::panelDeep; ns.edge = Theme::gold.withAlpha (0.4f);
    ns.tracking = 1.0f; ns.padding = 10.0f;
    notice.setStyle (ns);
    addChildComponent (notice);

    addMouseListener (this, true);
    setSize (kW, kH);
    crt.refresh (true);
    timerCallback();
#if SVL_LICENSING
    // Licence: the card covers the panel until the plugin is activated; LICENSE reopens it.
    licenseButton.setColour (juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
    licenseButton.setColour (juce::TextButton::textColourOffId, Theme::ink.withAlpha (0.6f));
    licenseButton.onClick = [this] { licenseOverlay.refresh(); licenseOverlay.setVisible (true); licenseOverlay.toFront (true); };
    addAndMakeVisible (licenseButton);
    addChildComponent (licenseOverlay);
    licenseOverlay.setVisible (! proc.license.isLicensed());
#endif
    startTimerHz (30);
}

KubbeEditor::~KubbeEditor() { setLookAndFeel (nullptr); }

bool KubbeEditor::keyPressed (const juce::KeyPress& key)
{
#if SVL_LICENSING
    if (licenseOverlay.isVisible())
        return false;
#endif
    if (help && key == juce::KeyPress::escapeKey) { setHelp (false); return true; }
    return svl::handleUndoKey (proc.undo, key);
}

void KubbeEditor::mouseDown (const juce::MouseEvent& e)
{
#if SVL_LICENSING
    if (licenseOverlay.isVisible())
        return;
#endif
    if (help && e.eventComponent != &helpSpot) setHelp (false);
    svl::takeFocusOnClick (*this, e);
}

void KubbeEditor::hover (juce::Component* c)
{
    if (c == this) c = nullptr;
    if (c != hovered) { hovered = c; repaint (kEar, (int) kFootY - 10, kW - 2 * kEar, 20); }
}

void KubbeEditor::paintScale (juce::Graphics& g, const Knob& k) const
{
    const juce::Point<float> c (k.cx, kKnobY);
    const float r = k.stepped ? 24.0f : 35.0f, alpha = k.isEnabled() ? 0.9f : 0.35f;
    auto word = [&] (float angle, const juce::String& text)
    {
        const auto p = polar (c, r + 15.0f, angle);
        g.drawText (text, juce::Rectangle<float> (p.x - 20.0f, p.y - 6.0f, 40.0f, 12.0f), juce::Justification::centred);
    };
    g.setColour (Theme::ink.withAlpha (alpha));
    g.setFont (Theme::legend (9.0f));
    if (k.stepped)
    {
        const int n = KubbeProcessor::noteNames.size(), at = juce::roundToInt (k.getValue());
        for (int i = 0; i < n; ++i)
        {
            const float a = k.angleOf ((double) i / (double) (n - 1));
            g.setColour (i == at ? Theme::goldLight : Theme::ink.withAlpha (alpha));
            g.drawLine ({ polar (c, r + 2.0f, a), polar (c, r + 6.0f, a) }, 1.2f);
            word (a, i == 0 ? juce::String ("OFF") : KubbeProcessor::noteNames[i]);
        }
        return;
    }
    const auto scale = scaleOf (k.id);
    for (int i = 0; i <= 10; ++i)
    {
        const float a = k.angleOf (i / 10.0);
        g.drawLine ({ polar (c, r + 3.0f, a), polar (c, r + 6.0f, a) }, 0.9f);
    }
    auto& slider = const_cast<Knob&> (k);
    for (auto& [value, text] : scale)
    {
        const float a = k.angleOf (slider.valueToProportionOfLength (value));
        g.drawLine ({ polar (c, r + 3.0f, a), polar (c, r + 8.5f, a) }, 1.6f);
        word (a, juce::String::fromUTF8 (text));
    }
}

juce::String KubbeEditor::valueText (const Knob& k) const
{
    if (k.id == "decay")
        return param ("freeze") > 0.5f ? juce::String ("HELD") : juce::String (crt.measuredT60(), crt.measuredT60() < 10.0f ? 2 : 1) + " s";
    if (k.id == "predelay")
        if (const double beats = KubbeProcessor::noteBeats (juce::roundToInt (param ("predelaySync"))); beats > 0.0)
            return juce::String (juce::roundToInt (beats * 60000.0 / proc.uiBpm.load())) + " ms";
    if (k.id == "predelaySync" && param ("predelaySync") < 0.5f) return "OFF";
    return proc.apvts.getParameter (k.id)->getCurrentValueAsText();
}

void KubbeEditor::paint (juce::Graphics& g)
{
    // The pictures are brought to the size of this screen once and copied from then on.
    const float scale = juce::jlimit (0.5f, 4.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    if (scale != scaledFor)
    {
        scaledFor = scale;
        const int w = juce::roundToInt ((float) kW * scale), h = juce::roundToInt ((float) kH * scale);
        auto fit = [&] (const juce::Image& i) { return (i.getWidth() == w ? i : i.rescaled (w, h, juce::Graphics::highResamplingQuality)).convertedToFormat (juce::Image::RGB); };
        scaledOff = fit (panel); scaledOn = fit (panelOn);
    }
    const auto toPanel = juce::AffineTransform::scale ((float) kW / (float) scaledOff.getWidth(), (float) kH / (float) scaledOff.getHeight());
    g.drawImageTransformed (scaledOff, toPanel);
    const int place = juce::jlimit (0, svrb::kNumCharacters - 1, juce::roundToInt (param ("place")));
    const bool frozen = param ("freeze") > 0.5f, valley = place == 2, sync = param ("echoSync") > 0.5f;

    // What is on comes from the second picture: the same hardware with its lamps lit and its levers up.
    auto lit = [&] (juce::Rectangle<int> r)
    {
        const juce::Graphics::ScopedSaveState keep (g);
        if (g.reduceClipRegion (r)) g.drawImageTransformed (scaledOn, toPanel);
    };
    glow (g, { kPlaceX[place], 150.0f }, 66.0f, Theme::lamp, 0.20f);
    lit ({ (int) kPlaceX[place] - 41, 116, 82, 68 });
    if (frozen) { lit ({ (int) kFreezeX - 20, 124, 40, 94 }); glow (g, { kFreezeX, 136.0f }, 19.0f, Theme::lamp, 0.50f); }
    if (sync)   { lit ({ (int) kSyncX - 20, 124, 40, 94 });   if (valley) glow (g, { kSyncX, 136.0f }, 19.0f, Theme::lamp, 0.50f); }

    drawProductName (g, "KUBBE", 60.0f, 38.0f, 32.0f);

    // Section legends: a label with bracket lines, as silkscreened on consoles.
    auto bracket = [&] (float x1, float x2, float y, const juce::String& text)
    {
        const auto f = Theme::legend (9.5f).withExtraKerningFactor (0.24f);
        const float tw = juce::GlyphArrangement::getStringWidth (f, text) + 14.0f, mid = (x1 + x2) * 0.5f;
        g.setColour (Theme::ink.withAlpha (0.6f));
        g.drawLine (x1, y, mid - tw * 0.5f, y, 1.0f);
        g.drawLine (mid + tw * 0.5f, y, x2, y, 1.0f);
        g.drawLine (x1, y, x1, y + 5.0f, 1.0f);
        g.drawLine (x2, y, x2, y + 5.0f, 1.0f);
        g.setColour (Theme::ink);
        tracked (g, text, Theme::legend (9.5f), { mid - tw * 0.5f, y - 7.0f, tw, 14.0f }, juce::Justification::centred, 0.24f);
    };
    bracket (60.0f, 320.0f, 101.0f, "PLACE");
    for (int i = 0; i < svrb::kNumCharacters; ++i)
    {
        g.setColour (Theme::panelDeep.withAlpha (i == place ? 1.0f : 0.85f));
        tracked (g, KubbeProcessor::placeNames[i].toUpperCase(), Theme::legend (11.5f), { kPlaceX[i] - 36.0f, 143.0f, 72.0f, 14.0f }, juce::Justification::centred, 0.10f);
    }
    g.setColour (Theme::ink.withAlpha (0.85f));
    g.setFont (Theme::fine (11.5f));
    g.drawFittedText (KubbeProcessor::placeLines[place], 60, 193, 262, 32, juce::Justification::topLeft, 2, 1.0f);

    const std::tuple<int, int, const char*> groups[] { { 0, 0, "LEVEL" }, { 1, 3, "TIME" }, { 4, 5, "SPACE" }, { 6, 7, "TONE" }, { 8, 8, "DYNAMICS" } };
    for (auto [a, z, name] : groups)
        bracket (kKnobs[a].x - 51.0f, kKnobs[z].x + 51.0f, 266.0f, name);

    for (auto& k : knobs)
    {
        const float alpha = k->isEnabled() ? 1.0f : 0.4f;
        paintScale (g, *k);
        g.setColour (Theme::ink.withAlpha (alpha));
        tracked (g, k->name, Theme::legend (10.5f), { k->cx - 51.0f, kNameY - 7.0f, 102.0f, 14.0f }, juce::Justification::centred, 0.18f);
        g.setColour (Theme::goldLight.withAlpha (alpha));
        tracked (g, valueText (*k), Theme::legend (11.0f), { k->cx - 51.0f, kValueY - 7.0f, 102.0f, 14.0f }, juce::Justification::centred, 0.04f);
    }

    // Switch legends. ECHO SYNC belongs to the Valley; elsewhere it stands dim.
    for (auto [x, name, on] : { std::tuple (kFreezeX, "FREEZE", true), std::tuple (kSyncX, "ECHO SYNC", valley) })
    {
        g.setColour (Theme::ink.withAlpha (on ? 1.0f : 0.4f));
        tracked (g, name, Theme::legend (9.0f), { x - 34.0f, 219.0f, 68.0f, 12.0f }, juce::Justification::centred, 0.08f);
        g.setFont (Theme::legend (8.0f));
        g.setColour (Theme::ink.withAlpha (on ? 0.75f : 0.3f));
        g.drawText ("ON",  juce::Rectangle<float> (x + 14.0f, 150.0f, 20.0f, 10.0f), juce::Justification::left);
        g.drawText ("OFF", juce::Rectangle<float> (x + 14.0f, 196.0f, 20.0f, 10.0f), juce::Justification::left);
    }

    // Bottom left: what the pointer rests on.
    juce::String head, text;
    if (auto* k = dynamic_cast<Knob*> (hovered)) { head = k->name + "  " + valueText (*k); text = k->what; }
    else if (auto* b = dynamic_cast<Spot*> (hovered)) { head = b->getName(); text = b->what; }
    if (head.isNotEmpty())
    {
        const auto f = Theme::legend (10.5f).withExtraKerningFactor (0.06f);
        const float w = juce::GlyphArrangement::getStringWidth (f, head) + 12.0f;
        g.setColour (Theme::goldLight);
        g.setFont (f);
        g.drawText (head, juce::Rectangle<float> (60.0f, kFootY - 7.0f, w, 14.0f), juce::Justification::centredLeft);
        g.setColour (Theme::ink);
        g.setFont (Theme::fine (11.0f));
        g.drawText (text, juce::Rectangle<float> (60.0f + w, kFootY - 7.0f, 520.0f - w, 14.0f), juce::Justification::centredLeft);
    }

    const juce::Rectangle<float> q (kHelpX - 8.0f, 414.0f, 16.0f, 16.0f);
    g.setColour (help ? Theme::goldLight : Theme::ink.withAlpha (0.8f));
    g.drawEllipse (q, 1.1f);
    g.setFont (Theme::legend (11.0f));
    g.drawText ("?", q.translated (0.3f, 0.3f), juce::Justification::centred);

    // Maker's badge: the SubverseLab icon only (owner 14 Nov 2026); markLink lies over it and opens the manual.
    g.setOpacity (0.8f);
    g.drawImage (mark, markArea(), juce::RectanglePlacement::centred);
    g.setOpacity (1.0f);
}

void KubbeEditor::paintOverChildren (juce::Graphics& g)
{
    if (! help) return;
    g.fillAll (juce::Colours::black.withAlpha (0.5f));
    auto note = [&g] (float x, float y, float w, const juce::String& head, const juce::String& text)
    {
        juce::AttributedString a;
        a.append (head + "\n", Theme::legend (12.0f), Theme::goldLight);
        a.append (text, Theme::fine (12.0f), Theme::ink);
        juce::TextLayout t;
        t.createLayout (a, w - 24.0f);
        const juce::Rectangle<float> box (x, y, w, t.getHeight() + 18.0f);
        g.setColour (Theme::panelDeep); g.fillRoundedRectangle (box, 5.0f);
        g.setColour (Theme::gold); g.drawRoundedRectangle (box, 5.0f, 1.0f);
        t.draw (g, box.reduced (12.0f, 9.0f));
    };
    note (56, 122, 268, "PLACE", "Three spaces. When you change the place, the old one rings out by itself.");
    note (400, 84, 310, "THE SCREEN", "How the reverb dies away with the knobs as they stand, measured each time you turn one. The gold line is -60 dB.");
    note (786, 40, 284, "THE DISPLAY", "The control you touched last; at rest, how many seconds the place rings.");
    note (786, 134, 284, "FREEZE, ECHO SYNC", "FREEZE holds what is ringing now. ECHO SYNC puts the answers of the Valley on the beat.");
    note (62, 288, 210, "MIX, DECAY", "Double-click any knob to put it back where it started.");
    note (286, 288, 212, "PRE-DELAY, SYNC", "A gap before the place answers, in ms or as a note.");
    note (512, 288, 222, "DISTANCE, WIDTH", "How far away the source stands and how wide the place is.");
    note (748, 288, 322, "LOW CUT, HIGH CUT, DUCK", "They work on the reverb only; the dry sound passes untouched. The needle shows how far DUCK pulls it down.");
}

juce::Rectangle<float> KubbeEditor::markArea()
{
    const float badgeRight = (float) kW - (float) kEar - 20.0f;
    return { badgeRight - 26.0f, (float) kH - 28.0f, 26.0f, 20.0f };
}

void KubbeEditor::resized()
{
    markLink.setBounds (markArea().toNearestInt());
    notice.setBounds (600, kH - 27, 336, 20);   // right of the hover line, clear of "?" and the icon
#if SVL_LICENSING
    licenseOverlay.setBounds (getLocalBounds());
    licenseButton.setBounds (938, kH - 26, 70, 20);
#endif
    for (int i = 0; i < (int) places.size(); ++i)
        places[(size_t) i]->setBounds ((int) kPlaceX[i] - 41, 116, 82, 68);
    crt.setBounds (354, 36, 402, 186);
    vfd.setBounds (801, 33, 254, 70);
    meter.setBounds (801, 135, 120, 90);
    freeze.setBounds ((int) kFreezeX - 26, 124, 52, 108);
    echoSync.setBounds ((int) kSyncX - 32, 124, 64, 108);
    helpSpot.setBounds ((int) kHelpX - 11, 411, 22, 22);
    for (auto& k : knobs)
        k->setBounds (juce::Rectangle<int> (76, 76).withCentre ({ (int) k->cx, (int) kKnobY }));
}

std::pair<juce::String, juce::String> KubbeEditor::readout (const Knob& k) const
{
    if (k.id == "decay")
        return { juce::String (crt.measuredT60(), crt.measuredT60() < 10.0f ? 2 : 1), "DECAY  SECONDS" };
    if (k.id == "predelay" || k.id == "predelaySync")
    {
        const int sync = juce::roundToInt (param ("predelaySync"));
        if (sync > 0) return { KubbeProcessor::noteNames[sync], "PRE-DELAY  NOTE" };
        return { juce::String (juce::roundToInt (param ("predelay"))), "PRE-DELAY  MS" };
    }
    const auto text = proc.apvts.getParameter (k.id)->getCurrentValueAsText();
    return { text.upToFirstOccurrenceOf (" ", false, false), k.name + "  " + text.fromFirstOccurrenceOf (" ", false, false).toUpperCase() };
}

void KubbeEditor::settle() { crt.refresh (true); for (auto& k : knobs) k->settle(); timerCallback(); repaint(); }

void KubbeEditor::timerCallback()
{
#if SVL_LICENSING
    if (! proc.license.isLicensed() && ! licenseOverlay.isVisible())
    {
        licenseOverlay.refresh();
        licenseOverlay.setVisible (true);
    }
#endif
    const int place = juce::roundToInt (param ("place"));
    for (auto& k : knobs) k->glide();
    echoSync.setEnabled (place == 2);
    knob ("predelay")->setEnabled (param ("predelaySync") < 0.5f);

    // The last control that moved takes the VFD for two seconds.
    const double now = juce::Time::getMillisecondCounterHiRes();
    for (size_t i = 0; i < knobs.size(); ++i)
        if (const float v = (float) knobs[i]->getValue(); v != lastValues[i])
        {
            lastValues[i] = v;
            touched = (int) i;
            touchedAt = now;
        }
    crt.refresh();

    const bool frozen = param ("freeze") > 0.5f;
    if (touched >= 0 && now - touchedAt < 2000.0)
    {
        const auto [digits, caption] = readout (*knobs[(size_t) touched]);
        vfd.show (digits, caption);
    }
    else if (frozen)
        vfd.show ("----", "HELD BY FREEZE");
    else
        vfd.show (juce::String (crt.measuredT60(), crt.measuredT60() < 10.0f ? 2 : 1), KubbeProcessor::placeNames[place].toUpperCase() + " DECAY, SECONDS");

    meter.setDb (juce::Decibels::gainToDecibels (1.0f - proc.uiDuck.load(), -24.0f));

    // The panel itself is drawn again only where something printed on it changed.
    juce::String look (place), values;
    look << ' ' << (int) frozen << ' ' << param ("echoSync") << ' ' << param ("predelaySync");
    for (auto& k : knobs) values << ' ' << valueText (*k);
    if (look != lastLook) repaint();
    else if (values != lastValuesText) { repaint (kEar, (int) kValueY - 8, kW - 2 * kEar, 16); if (hovered != nullptr) repaint (kEar, (int) kFootY - 10, 600, 20); }
    lastLook = look; lastValuesText = values;
}
