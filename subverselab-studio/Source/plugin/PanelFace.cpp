// The front of JING FANG 2.0 (owner's go 22 Dec 2026): the gold drawing, the grille and the rails come from one 2x picture
// (tools/panel_v5/make_bg.py); everything that stands on it - the preset unit, the modules with their titles, the labels, the
// small screens - is drawn here from Assets/Panel/layout_v5.json in the rooms' warm graphite. The controls are components on top.
#include "PluginEditor.h"
#include "Analog.h"
#include "BinaryData.h"

using namespace jfui;

namespace jfui
{
void frontPlate (juce::Graphics& g, juce::Rectangle<float> r, float radius)
{   // a module: warm graphite, standing a little above the grille (soft shadow, lit upper edge)
    for (int i = 5; i >= 1; --i)
    {
        g.setColour (juce::Colours::black.withAlpha (0.16f));
        g.fillRoundedRectangle (r.expanded ((float) i * 0.8f).translated (0.0f, 0.8f + (float) i * 0.35f), radius + (float) i * 0.8f);
    }
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2d2b2a), 0.0f, r.getY(), juce::Colour (0xff232221), 0.0f, r.getBottom(), false));
    g.fillRoundedRectangle (r, radius);
    g.setColour (Modern::line); g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
    g.setColour (juce::Colours::white.withAlpha (0.07f)); g.fillRect (r.getX() + radius, r.getY() + 1.0f, r.getWidth() - 2.0f * radius, 1.0f);
}

void frontWell (juce::Graphics& g, juce::Rectangle<float> r, float radius)
{
    g.setColour (juce::Colour (0xff100f0f)); g.fillRoundedRectangle (r, radius);
    g.setColour (Modern::line); g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
}

juce::Rectangle<float> layoutRect (const juce::var& a) { return { (float) (double) a[0], (float) (double) a[1], (float) (double) a[2], (float) (double) a[3] }; }
} // namespace jfui

namespace
{
constexpr float kShadow = 6.0f;                      // how far a plate's shadow reaches past it
constexpr float kTitlePx = 12.4f, kTitleTrack = 0.14f;

/** the parts of the layout with their numbers, read once (paint runs many times a second while knobs glide) */
struct Face
{
    struct Title { juce::String text; juce::Rectangle<float> r; };
    struct Group { juce::String text; float x0, x1, y; };
    struct Label { juce::String text; juce::Rectangle<float> r; float px; int osc; };   // osc: 0..2, -1 = not an oscillator's
    std::vector<Title> sections;
    std::vector<Group> groups;
    std::vector<juce::Rectangle<float>> seps, slots;
    std::vector<Label> labels;
    juce::Rectangle<float> unit, synthLcd, bpmLcd, title, deck, tuning, lockup;

    Face()
    {
        const auto& L = panelLayout();
        auto list = [&L] (const char* k) -> const juce::Array<juce::var>& { static const juce::Array<juce::var> none; auto* a = L[k].getArray(); return a != nullptr ? *a : none; };
        for (auto& s : list ("sections")) sections.push_back ({ s["title"].toString(), layoutRect (s["rect"]) });
        for (auto& s : list ("groups")) groups.push_back ({ s["label"].toString(), (float) (double) s["x0"], (float) (double) s["x1"], (float) (double) s["y"] });
        for (auto& s : list ("seps")) seps.push_back ({ (float) (double) s[0], (float) (double) s[1], 1.0f, (float) ((double) s[2] - (double) s[1]) });
        for (auto& s : list ("slots")) slots.push_back (layoutRect (s));
        for (auto& k : list ("knobs"))
        {
            const auto id = k["id"].toString();
            labels.push_back ({ k["label"].toString(), juce::Rectangle<float> (90.0f, 14.0f).withCentre ({ (float) (double) k["c"][0], (float) (double) k["ly"] }),
                                (float) (double) k["px"], id.startsWith ("osc") ? id.substring (3, 4).getIntValue() - 1 : -1 });
        }
        unit = layoutRect (L["synth"]); synthLcd = layoutRect (L["synth_lcd"]); bpmLcd = layoutRect (L["bpm_lcd"]);
        title = layoutRect (L["title"]); deck = layoutRect (L["deck"]); tuning = layoutRect (L["tuning_lcd"]); lockup = layoutRect (L["lockup"]);
    }
    static const Face& get() { static const Face f; return f; }
};

bool seen (const juce::Graphics& g, juce::Rectangle<float> r) { return g.clipRegionIntersects (r.getSmallestIntegerContainer()); }

void plateIfSeen (juce::Graphics& g, juce::Rectangle<float> r, float radius = 8.0f) { if (seen (g, r.expanded (kShadow))) frontPlate (g, r, radius); }

void drawLabel (juce::Graphics& g, const Face::Label& l, juce::Colour c)
{
    if (! seen (g, l.r)) return;
    g.setColour (c);
    drawTracked (g, l.text, l.r, heros (l.px, true), 0.05f, juce::Justification::centred);
}

void drawGroup (juce::Graphics& g, const Face::Group& p)
{   // a bracket over knobs that belong together, its name in the middle of the line
    if (! seen (g, { p.x0, p.y - 7.0f, p.x1 - p.x0, 14.0f })) return;
    const auto f = heros (8.4f, true);
    const float w = trackedWidth (p.text, f, 0.10f) + 12.0f, cx = (p.x0 + p.x1) * 0.5f;
    g.setColour (Modern::lineHi);
    g.fillRect (p.x0, p.y, cx - w * 0.5f - p.x0, 1.0f); g.fillRect (cx + w * 0.5f, p.y, p.x1 - cx - w * 0.5f, 1.0f);
    g.fillRect (p.x0, p.y, 1.0f, 5.0f); g.fillRect (p.x1 - 1.0f, p.y, 1.0f, 5.0f);
    g.setColour (Modern::label.withAlpha (0.75f));
    drawTracked (g, p.text, { cx - w * 0.5f, p.y - 6.0f, w, 12.0f }, f, 0.10f, juce::Justification::centred);
}

/** all that stays as it is while the window keeps its size. The oscillators' labels are not here: they step back with an
    oscillator that is off */
void drawStill (juce::Graphics& g, juce::Rectangle<float> all)
{
    const auto& F = Face::get();
    drawScaledCached (g, panelImage(), all);

    // the preset unit: two plates of the same graphite, its screens as wells
    plateIfSeen (g, F.unit.withHeight (74.0f));
    plateIfSeen (g, F.unit.withTrimmedTop (78.0f).withTrimmedBottom (3.0f));
    frontWell (g, F.synthLcd.expanded (0.0f, 1.0f));
    frontWell (g, F.bpmLcd.expanded (0.0f, 1.0f));
    if (! F.slots.empty())
    {
        const auto strip = F.slots.front().getUnion (F.slots.back()).expanded (3.0f, 0.0f);
        frontWell (g, strip);
        g.setColour (Modern::line.withAlpha (0.7f));
        for (size_t i = 1; i < F.slots.size(); ++i) g.fillRect (F.slots[i].getX() - 2.5f, strip.getY() + 8.0f, 1.0f, strip.getHeight() - 16.0f);
    }
    // the name, on its own
    if (seen (g, F.title))
    {
        g.setColour (juce::Colour (0xffDC3A26));
        drawTracked (g, "JING FANG", F.title, heros (30.0f, true), 0.20f, juce::Justification::centred);
    }
    // the keyboard's deck, then the modules
    plateIfSeen (g, F.deck);
    for (auto& s : F.sections)
    {
        plateIfSeen (g, s.r);
        const juce::Rectangle<float> t (s.r.getX() + 14.0f, s.r.getY() + 5.5f, 240.0f, 15.0f);
        if (! seen (g, t)) continue;
        g.setColour (Pal::cream);
        drawTracked (g, s.text, t, heros (kTitlePx, true), kTitleTrack, juce::Justification::centredLeft);
    }
    for (auto& p : F.groups) drawGroup (g, p);
    g.setColour (Modern::line);
    for (auto& s : F.seps) g.fillRect (s);
    for (auto& l : F.labels) if (l.osc < 0) drawLabel (g, l, Modern::label);
    frontWell (g, F.tuning);
    // bottom right: the icon stands bare on the mesh, as on every plug-in of the family (Ui.cpp draws it). Here only its own soft shade, in its own
    // shape: it keeps the red dots out of the icon's thin lines
    static constexpr float room = 11.0f;   // static: MSVC will not use a local constexpr in a capture-less lambda
    if (seen (g, F.lockup.expanded (room)))
    {
        static const juce::Image shade = [w = F.lockup.getWidth(), h = F.lockup.getHeight()]
        {
            constexpr float fine = 2.0f, soft = 3.5f * fine;                     // the picture's pixels per unit, the blur
            juce::Image mark (juce::Image::ARGB, juce::roundToInt ((w + 2.0f * room) * fine), juce::roundToInt ((h + 2.0f * room) * fine), true, juce::SoftwareImageType());
            {
                juce::Graphics ig (mark);
                ig.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
                ig.drawImage (juce::ImageFileFormat::loadFrom (BinaryData::mark_cream_png, (size_t) BinaryData::mark_cream_pngSize),
                              juce::Rectangle<float> (room * fine, room * fine, w * fine, h * fine), juce::RectanglePlacement::stretchToFit);
            }
            juce::Image blurred (juce::Image::ARGB, mark.getWidth(), mark.getHeight(), true, juce::SoftwareImageType());
            juce::ImageConvolutionKernel kernel (2 * juce::roundToInt (2.2f * soft) + 1);
            kernel.createGaussianBlur (soft);
            kernel.applyToImage (blurred, mark, mark.getBounds());
            for (int y = 0; y < blurred.getHeight(); ++y)
                for (int x = 0; x < blurred.getWidth(); ++x)
                    blurred.setPixelAt (x, y, juce::Colour (0xff0c0404).withAlpha (0.92f * juce::jmin (1.0f, 5.0f * blurred.getPixelAt (x, y).getFloatAlpha())));
            return blurred;
        }();
        const juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (F.lockup.expanded (room).withTop (F.deck.getBottom() + 1.0f).withBottom (F.lockup.getBottom() + 2.5f).toNearestInt());
        g.drawImage (shade, F.lockup.expanded (room), juce::RectanglePlacement::stretchToFit);
    }
}
} // namespace

void JingFangEditor::Panel::paint (juce::Graphics& g)
{
    const auto all = getLocalBounds().toFloat();
    const float scale = g.getInternalContext().getPhysicalPixelScaleFactor();
    const int w = juce::roundToInt (all.getWidth() * scale), h = juce::roundToInt (all.getHeight() * scale);
    if (fastDraw() || w <= 0 || h <= 0 || (juce::int64) w * (juce::int64) h > 4000000)
        drawStill (g, all);                          // the camera glides or stands close: straight through the clip, nothing is kept
    else
    {   // one picture per window size (a second one while the camera records)
        auto it = std::find_if (stills.begin(), stills.end(), [&] (const juce::Image& i) { return i.getWidth() == w && i.getHeight() == h; });
        if (it == stills.end())
        {
            if (stills.size() >= 3) stills.erase (stills.begin());
            juce::Image img (juce::Image::RGB, w, h, false);
            {
                juce::Graphics ig (img);
                ig.addTransform (juce::AffineTransform::scale ((float) w / all.getWidth(), (float) h / all.getHeight()));
                drawStill (ig, all);
            }
            stills.push_back (img);
            it = std::prev (stills.end());
        }
        g.setOpacity (1.0f);
        g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);
        g.drawImage (*it, all);
    }

    const auto& F = Face::get();
    for (auto& l : F.labels)
        if (l.osc >= 0) drawLabel (g, l, kLed.withAlpha (ed.oscOn (l.osc) ? 0.9f : 0.60f));

    // the tuning grid in numbers on its small screen (live)
    if (seen (g, F.tuning))
    {
        const float edo = ed.proc.exactValue (svl::TUNE_EDO), step = 1200.0f / edo;
        const float up = ed.proc.exactValue (svl::ROW_UP) * step, dn = ed.proc.exactValue (svl::ROW_DOWN) * step;
        g.setColour (kLed);
        g.setFont (mono (9.6f));
        const auto t = F.tuning.reduced (7.0f, 6.0f);
        const float lh = t.getHeight() / 3.0f;
        g.drawText ("step " + juce::String (step, 3) + " ct /" + juce::String (juce::roundToInt (edo)), t.withHeight (lh), juce::Justification::centredLeft, false);
        g.drawText ("high +" + juce::String (up, 2) + " ct", t.withTrimmedTop (lh).withHeight (lh), juce::Justification::centredLeft, false);
        g.drawText ("low  -" + juce::String (dn, 2) + " ct", t.withTrimmedTop (2.0f * lh).withHeight (lh), juce::Justification::centredLeft, false);
    }
}
