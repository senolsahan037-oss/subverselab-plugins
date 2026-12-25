#include "PluginEditor.h"

namespace
{
constexpr float kPi = juce::MathConstants<float>::pi;
constexpr float kStart = kPi * 1.25f, kEnd = kPi * 2.75f;   // -135..+135 degrees
const juce::String dot = juce::String::fromUTF8 ("  \xc2\xb7  ");

juce::Rectangle<float> rect (const parts::Box& b) { return { b.x, b.y, b.w, b.h }; }
juce::Rectangle<int> whole (const parts::Box& b) { return rect (b).toNearestInt(); }
float textWidth (const juce::Font& f, const juce::String& s) { return juce::GlyphArrangement::getStringWidth (f, s); }

const parts::Spot& spotOf (const juce::String& id)
{
    for (const auto& s : parts::knobs) if (id == s.id) return s;
    jassertfalse;
    return parts::knobs[0];
}

// The teeth as the LOCK meter lights them, from the corners of the mouth inwards: row (0 above, 1 below), tooth.
constexpr int lockOrder[16][2] { { 1, 0 }, { 1, 7 }, { 0, 0 }, { 0, 7 }, { 1, 1 }, { 1, 6 }, { 0, 1 }, { 0, 6 }, { 1, 2 }, { 1, 5 }, { 0, 2 }, { 0, 5 }, { 1, 3 }, { 1, 4 }, { 0, 3 }, { 0, 4 } };

// The print on the plates: where a section's name stands and which knobs it holds.
struct Section { const char* name; int x, y, right; };
constexpr Section sections[] { { "SEARCH", 48, 84, 292 }, { "FILTER", 48, 468, 420 }, { "CONTACT", 454, 468, 0 }, { "SYSTEM", 48, 592, 434 }, { "MODULATION", 474, 592, 902 }, { "AMP", 936, 592, 1158 } };

/** A double-click on a knob writes the value as one gesture, so it is one undo step and the host sees it. */
int systemOf (TemasProcessor& p) { return juce::jlimit (0, (int) std::size (temas::kSystems) - 1, (int) p.apvts.getRawParameterValue ("system")->load()); }
/** Which eye a system's speaker m looks out of: the middle one, L and R under the brows, the two little outer ones. */
int eyeOf (int system, int m) { return system == 1 ? m + 1 : system == temas::kHiFi ? m + 3 : m; }

void setPlain (TemasProcessor& proc, const juce::String& id, float v) { svl::setParamAsGesture (proc.apvts.getParameter (id), v); }

// Pictures lit here, byte by byte, and drawn as one solid piece: a Mac takes about thirty times longer for a half-transparent one.
using Map = juce::Image::BitmapData;

/** The part `from` of a picture on an empty sheet of the given size, `at` its corner; plain memory, four bytes a pixel. */
juce::Image piece (const juce::Image& picture, juce::Rectangle<int> from, juce::Point<int> at, int w, int h)
{
    juce::Image out (juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
    const auto part = picture.getClippedImage (from).convertedToFormat (juce::Image::ARGB);
    const auto r = out.getBounds().getIntersection (part.getBounds() + at);
    if (r.isEmpty()) return out;
    const Map F (part, r - at, Map::readOnly);
    Map T (out, r, Map::writeOnly);
    for (int y = 0; y < r.getHeight(); ++y) std::memcpy (T.getLinePointer (y), F.getLinePointer (y), (size_t) r.getWidth() * 4);
    return out;
}

void copyOver (juce::Image& to, const juce::Image& from, int firstRow = 0)
{
    if (to.getBounds() != from.getBounds()) to = juce::Image (juce::Image::ARGB, from.getWidth(), from.getHeight(), false, juce::SoftwareImageType());
    const Map F (from, Map::readOnly);
    Map T (to, Map::writeOnly);
    for (int y = firstRow; y < T.height; ++y) std::memcpy (T.getLinePointer (y), F.getLinePointer (y), (size_t) T.width * 4);
}

using HeatColours = std::array<std::array<juce::uint8, 4>, 256>;       // in the order of a pixel in memory
const HeatColours& heatColours()
{
    static const HeatColours all = []
    {
        HeatColours t {};
        for (size_t i = 0; i < 256; ++i)
        {
            const float v = (float) i / 255.0f;
            size_t k = 1;
            while (k < std::size (parts::heat) - 1 && parts::heat[k][0] < v) ++k;
            const auto& a = parts::heat[k - 1]; const auto& b = parts::heat[k];
            auto c = [&, f = (v - a[0]) / (b[0] - a[0])] (int n) { return (juce::uint8) juce::roundToInt (255.0f * (a[n] + (b[n] - a[n]) * f)); };
            t[i][juce::PixelARGB::indexR] = c (1); t[i][juce::PixelARGB::indexG] = c (2); t[i][juce::PixelARGB::indexB] = c (3);
        }
        return t;
    }();
    return all;
}

juce::Colour heatColour (float how)
{
    const auto& c = heatColours()[(size_t) juce::roundToInt (juce::jlimit (0.0f, 1.0f, how) * 255.0f)];
    return juce::Colour (c[juce::PixelARGB::indexR], c[juce::PixelARGB::indexG], c[juce::PixelARGB::indexB]);
}

/** Half the size, every pixel the mean of four. */
juce::Image halved (const juce::Image& im)
{
    juce::Image out (im.getFormat(), im.getWidth() / 2, im.getHeight() / 2, true);
    const Map F (im, Map::readOnly);
    Map T (out, Map::writeOnly);
    for (int y = 0; y < T.height; ++y)
        for (int x = 0; x < T.width; ++x)
        {
            const auto* a = F.getPixelPointer (x * 2, y * 2); const auto* b = F.getPixelPointer (x * 2, y * 2 + 1);
            auto* d = T.getPixelPointer (x, y);
            for (int c = 0; c < F.pixelStride; ++c) d[c] = (juce::uint8) ((a[c] + a[c + F.pixelStride] + b[c] + b[c + F.pixelStride] + 2) >> 2);
        }
    return out;
}

/** A heat map that came as a grey picture: one byte a pixel. */
juce::Image heatOf (const juce::Image& grey)
{
    juce::Image out (juce::Image::SingleChannel, grey.getWidth(), grey.getHeight(), true, juce::SoftwareImageType());
    const Map F (grey, Map::readOnly);
    Map T (out, Map::writeOnly);
    for (int y = 0; y < T.height; ++y)
    {
        const auto* f = F.getLinePointer (y) + 1; auto* d = T.getLinePointer (y);
        for (int x = 0; x < T.width; ++x, f += F.pixelStride, d += T.pixelStride) *d = *f;
    }
    return out;
}

/** Where a point of the right brow (side 1) or of its mirror image (side -1) stands in a pose, and how far it is turned there: brows() in tools/blender/panel.py. */
struct OnBrow { juce::Point<float> at; float turn; };
OnBrow onBrow (int pose, float side, float x, float y)
{
    const auto& q = parts::browPose[pose];
    const float dx = x - parts::browPivot[0], t = dx / 128.0f, a = juce::degreesToRadians (q[0]), c = std::cos (a), s = std::sin (a);
    const float dy = y - parts::browPivot[1] - q[3] * (t < 0.6f ? 0.5f - t * t : 0.14f - 1.2f * (t - 0.6f));
    return { { 600.0f + side * (parts::browPivot[0] - 600.0f + dx * c - dy * s + q[1]), parts::browPivot[1] + dx * s + dy * c - q[2] }, side * (a + std::atan (q[3] * (t < 0.6f ? 2.0f * t : 1.2f) / 128.0f)) };
}

std::vector<juce::Point<float>> lowerEdge (int pose, float side)
{
    std::vector<juce::Point<float>> p;
    for (size_t k = 1; k < std::size (parts::brow); ++k)
        for (int i = k == 1 ? 0 : 1; i <= 4; ++i)
        {
            const auto& a = parts::brow[k - 1]; const auto& b = parts::brow[k];
            p.push_back (onBrow (pose, side, a[0] + (b[0] - a[0]) * (float) i * 0.25f, a[1] + (b[1] - a[1]) * (float) i * 0.25f).at);
        }
    return p;
}

void smallKey (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& s, bool over)      // YES and NO on the glass
{
    g.setColour (Theme::hot.withAlpha (over ? 0.55f : 0.30f)); g.fillRoundedRectangle (r, 3.0f);
    g.setColour (Theme::screenHi); g.setFont (Theme::bold (12.0f));
    g.drawText (s, r, juce::Justification::centred);
}
} // namespace

//==============================================================================
Skin::Skin() : mark (juce::ImageFileFormat::loadFrom (BinaryData::mark_cream_png, BinaryData::mark_cream_pngSize))
{
    sets[1] = { juce::ImageFileFormat::loadFrom (BinaryData::panel_base_jpg, BinaryData::panel_base_jpgSize),
                juce::ImageFileFormat::loadFrom (BinaryData::panel_keys_jpg, BinaryData::panel_keys_jpgSize), juce::ImageFileFormat::loadFrom (BinaryData::panel_parts_png, BinaryData::panel_parts_pngSize),
                juce::ImageFileFormat::loadFrom (BinaryData::panel_brows_jpg, BinaryData::panel_brows_jpgSize).convertedToFormat (juce::Image::ARGB), heatOf (juce::ImageFileFormat::loadFrom (BinaryData::panel_eyes_jpg, BinaryData::panel_eyes_jpgSize)) };
    const auto& s = sets[1];
    sets[0] = { halved (s.base), halved (s.keys), halved (s.sheet), halved (s.brows), halved (s.eyes) };
}

int Skin::pixels (const juce::Graphics& g) { return g.getInternalContext().getPhysicalPixelScaleFactor() > 1.01f ? 2 : 1; }

const Skin::Pieces& Skin::pieces (int px)
{
    auto& made = cuts[px - 1];
    if (made != nullptr) return *made;
    made = std::make_unique<Pieces>();
    auto cut = [&] (const parts::Part& p) { return piece (set (px).sheet, juce::Rectangle<int> (p.ax / 2, p.ay / 2, (int) p.w, (int) p.h) * px, {}, (int) p.w * px, (int) p.h * px); };
    const auto f = whole (parts::face);
    made->face = piece (set (px).base, f * px, {}, f.getWidth() * px, f.getHeight() * px);
    made->lip = cut (parts::lip);   made->lipHeat = cut (parts::lipHeat);
    made->jaw = cut (parts::jaw);   made->jawHeat = cut (parts::jawHeat);
    made->fire = cut (parts::fire);
    for (int i = 0; i < 8; ++i) { made->toothUp[i] = cut (parts::toothUp[i]); made->toothLow[i] = cut (parts::toothLow[i]); }
    return *made;
}

void Skin::glow (juce::Image& to, const juce::Image& map, juce::Point<int> at, float level, juce::Range<int> rows)
{
    static_assert (juce::PixelARGB::indexA == 3);
    const int lv = juce::roundToInt (juce::jlimit (0.0f, 1.0f, level) * 256.0f);
    const auto r = to.getBounds().getIntersection (map.getBounds() + at).getIntersection ({ 0, rows.getStart(), to.getWidth(), rows.getLength() });
    if (lv < 2 || r.isEmpty()) return;
    const auto& colours = heatColours();
    const Map M (map, r - at, Map::readOnly);
    Map T (to, r, Map::readWrite);
    const int width = r.getWidth();
    for (int y = 0; y < r.getHeight(); ++y)
    {
        const auto* m = M.getLinePointer (y); auto* d = T.getLinePointer (y);
        for (int x = 0; x < width; ++x, m += 4, d += 4)
        {
            const int t = (m[3] * lv) >> 8;
            if (t == 0) continue;
            const auto& e = colours[(size_t) t];
            for (size_t c = 0; c < 3; ++c) d[c] = (juce::uint8) juce::jmin ((int) d[3], d[c] + e[c] - (((d[c] * e[c] + 128) * 257) >> 16));      // light is added, and never brighter than white
        }
    }
}

void Skin::forehead (juce::Image& face, int px, int pose, const int* level) const
{
    const int w = (int) parts::brows.w * px, h = (int) parts::brows.h * px;
    const juce::Rectangle<int> from (0, pose * h, w, h), to ((int) (parts::brows.x - parts::face.x) * px, (int) (parts::brows.y - parts::face.y) * px, w, h);
    const Map P (set (px).brows, from, Map::readOnly), E (set (px).eyes, from, Map::readOnly);
    Map T (face, to, Map::writeOnly);
    const auto& colours = heatColours();
    for (int y = 0; y < h; ++y)
    {
        const auto* p = P.getLinePointer (y); const auto* e = E.getLinePointer (y); auto* d = T.getLinePointer (y);
        std::memcpy (d, p, (size_t) w * 4);
        for (int x = 0; x < w; ++x, d += 4)
        {
            const int t = (e[x] * level[x]) >> 8;
            if (t < 3) continue;         // less is only what the JPEG made of black
            const auto& c = colours[(size_t) t];
            for (size_t k = 0; k < 3; ++k) d[k] = (juce::uint8) (d[k] + c[k] - (((d[k] * c[k] + 128) * 257) >> 16));
        }
    }
}

void Skin::beside (juce::Graphics& g, int pose) const
{
    const auto r = whole (parts::beside);
    const int px = pixels (g), x = (r.getX() - (int) parts::brows.x) * px;
    if (g.getClipBounds().intersects (r)) g.drawImage (set (px).brows, r.getX(), r.getY(), r.getWidth(), r.getHeight(), x, pose * r.getHeight() * px, r.getWidth() * px, r.getHeight() * px);
}

void Skin::lamp (juce::Graphics& g, const parts::Part& p, float level, int pose) const
{
    if (level <= 0.004f) return;
    const int px = pixels (g), w = (int) p.w * px, h = (int) p.h * px;
    const juce::Rectangle<int> place ((int) p.x, (int) p.y, (int) p.w, (int) p.h), side = whole (parts::beside);
    auto im = piece (set (px).base, place * px, {}, w, h);
    if (const auto r = place.getIntersection (side); ! r.isEmpty())
    {
        juce::Graphics on (im);
        on.drawImageAt (set (px).brows.getClippedImage (r.translated (- (int) parts::brows.x, pose * side.getHeight() - side.getY()) * px), (r.getX() - place.getX()) * px, (r.getY() - place.getY()) * px);
    }
    glow (im, piece (set (px).sheet, { p.ax / 2 * px, p.ay / 2 * px, w, h }, {}, w, h), {}, level);
    g.setOpacity (1.0f);
    g.drawImage (im, juce::Rectangle<float> (p.x, p.y, p.w, p.h));
}

void Skin::blade (juce::Graphics& g, int step, float heat, juce::Point<float> c) const
{
    const int px = pixels (g), size = parts::knob144Size * px;
    auto cut = [&] (parts::Frame f) { return piece (set (px).sheet, { f.ax / 2 * px, f.ay / 2 * px, size, size }, {}, size, size); };
    auto im = cut (parts::knob144[step]);
    if (heat > 0.004f) glow (im, cut (parts::knob144hot[step]), {}, heat);
    g.setOpacity (1.0f);
    g.drawImage (im, juce::Rectangle<float> ((float) parts::knob144Size, (float) parts::knob144Size).withCentre (c));
}

void Skin::part (juce::Graphics& g, const parts::Part& p, float alpha, float dx, float dy) const
{
    if (alpha <= 0.004f) return;
    const int px = pixels (g);
    juce::Graphics::ScopedSaveState keep (g);
    if (! juce::exactlyEqual (dx, 0.0f) || ! juce::exactlyEqual (dy, 0.0f)) g.addTransform (juce::AffineTransform::translation (dx, dy));
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
    g.setOpacity (juce::jmin (1.0f, alpha));
    g.drawImage (set (px).sheet, (int) p.x, (int) p.y, (int) p.w, (int) p.h, p.ax / 2 * px, p.ay / 2 * px, (int) p.w * px, (int) p.h * px);
}

void Skin::frame (juce::Graphics& g, parts::Frame f, int size, juce::Point<float> c, float alpha) const
{
    part (g, { 0, 0, (float) size, (float) size, f.ax, f.ay }, alpha, c.x - (float) size * 0.5f, c.y - (float) size * 0.5f);
}

void Skin::region (juce::Graphics& g, const juce::Image& im, juce::Rectangle<int> r, juce::Point<int> corner)
{
    const int px = pixels (g);
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
    g.drawImage (im, r.getX(), r.getY(), r.getWidth(), r.getHeight(), (r.getX() - corner.x) * px, (r.getY() - corner.y) * px, r.getWidth() * px, r.getHeight() * px);
}

//==============================================================================
TemasLookAndFeel::TemasLookAndFeel()
{
    setDefaultSansSerifTypeface (faces->bold);
    setColour (juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    setColour (juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::TextEditor::shadowColourId, juce::Colours::transparentBlack);
    setColour (juce::TextEditor::textColourId, Theme::screenHi);
    setColour (juce::TextEditor::highlightColourId, Theme::hot.withAlpha (0.6f));
    setColour (juce::TextEditor::highlightedTextColourId, Theme::screenHi);
    setColour (juce::CaretComponent::caretColourId, Theme::hot);
}

void TemasLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float, float startAngle, float endAngle, juce::Slider& s)
{
    const auto* knob = dynamic_cast<GlideKnob*> (&s);
    const int d = knob ? knob->diameter() : 50;
    const float pos = knob ? juce::jmax (0.0f, knob->drawn()) : (float) s.valueToProportionOfLength (s.getValue());
    const juce::Point<float> c ((float) x + (float) w * 0.5f, (float) y + (float) h * 0.5f);
    const float a = startAngle + pos * (endAngle - startAngle);

    // The knob repeats itself every lobe (every tooth of HAVOC's blade): the picture of the nearest step within one.
    auto stepOf = [a] (int perTurn, int frames)
    {
        const float period = kPi * 2.0f / (float) perTurn, in = a - period * std::floor (a / period);
        return (int) std::lround (in / period * (float) frames) % frames;
    };
    float inner = 0.09f, outer = 0.415f, wide = 0.062f;
    if (d == 144)
    {
        skin->blade (g, stepOf (24, 8), knob ? knob->heatNow() : 0.0f, c);
        inner = 0.06f; outer = 0.262f; wide = 0.040f;
    }
    else if (d == 84) skin->frame (g, parts::knob84[stepOf (12, 10)], parts::knob84Size, c);
    else if (d == 58) skin->frame (g, parts::knob58[stepOf (12, 10)], parts::knob58Size, c);
    else              skin->frame (g, parts::knob50[stepOf (12, 10)], parts::knob50Size, c);

    // the pointer: a slot cut into the cap, with the heat of the machine in it
    const float D = (float) d, wd = juce::jmax (3.0f, D * wide);
    const auto turn = juce::AffineTransform::rotation (a).translated (c.x, c.y);
    auto bar = [&] (float grow, juce::Colour col)
    {
        juce::Path p;
        p.addRoundedRectangle (-wd * 0.5f - grow, -D * outer - grow, wd + grow * 2, D * (outer - inner) + grow * 2, (wd + grow * 2) * 0.5f);
        g.setColour (col); g.fillPath (p, turn);
    };
    bar (3.4f, Theme::hot.withAlpha (0.18f));
    bar (1.5f, juce::Colour (0xe6140805));
    bar (0.0f, Theme::hot);
    bar (-wd * 0.30f, Theme::hotCore.withAlpha (0.75f));
    if (s.hasKeyboardFocus (false))
    {
        g.setColour (Theme::hot.withAlpha (0.8f));
        const float r = (d == 144 ? D * 0.31f : D * 0.5f) + 1.5f;
        g.drawEllipse (c.x - r, c.y - r, r * 2, r * 2, 1.5f);
    }
}

//==============================================================================
void GlideKnob::tick (bool visible)
{
    const float to = target();
    if (juce::exactlyEqual (to, shown)) { returning = byHand = false; return; }
    const bool follow = ! visible || shown < 0.0f || byHand || (isMouseButtonDown() && ! returning);
    const float left = to - shown, step = 0.01f;   // one grid step: a hundredth of the travel
    if (follow || std::abs (left) <= step) shown = to;
    else shown += juce::jmax (step, std::abs (left) * 0.3f) * (left > 0.0f ? 1.0f : -1.0f);
    if (juce::exactlyEqual (to, shown)) returning = false;
    byHand = false;
    repaint();
}

void GlideKnob::mouseDoubleClick (const juce::MouseEvent&)
{
    returning = true;   // the product sets this value, so the pointer glides there although the button is down
    setPlain (proc, id, proc.defaultFor (id));
}

void GlideKnob::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    byHand = true;
    juce::Slider::mouseWheelMove (e, w);
}

double GlideKnob::snapValue (double attempted, DragMode mode)
{
    // The prototype's setK(): while a spot is locked, a SEARCH knob dragged within 6 of the spot stays on it.
    if (size == 84 && mode != notDragging && proc.engine.uiLocked.load())
    {
        static const juce::StringArray ids { "depth", "angle", "pressure", "hum" };
        const int d = ids.indexOf (id), j = proc.engine.uiSpot.load();
        if (d >= 0 && juce::isPositiveAndBelow (j, proc.spots().count))
        {
            const double at = proc.spots().t[(size_t) j].p[d] * 100.0;
            if (std::abs (attempted - at) < 6.0) return at;
        }
    }
    return attempted;
}

//==============================================================================
int Lever::value() const { return (int) proc.apvts.getRawParameterValue (id)->load(); }

/** Where a legend stands beside a lever of three or four ways: its top edge. */
static int legendTop (int i, int ways) { return ways == 4 ? 15 * i : 5 + 17 * i; }

void Lever::paint (juce::Graphics& g)
{
    const int ways = names.size(), v = juce::jlimit (0, ways - 1, value());
    skin->part (g, parts::bat[ways == 4 ? v + (v > 1 ? 1 : 0) : 2 * v], 1.0f, 18.0f, 30.0f);      // drawn round the lever's own middle
    g.setFont (Theme::bold (11.5f));
    for (int i = 0; i < names.size(); ++i)
    {
        g.setColour (i == v ? Theme::print : Theme::printMuted.withAlpha (0.62f));
        g.drawText (names[i], 41, legendTop (i, ways), getWidth() - 41, 16, juce::Justification::centredLeft);
        if (i == v) { g.setColour (Theme::hot); g.fillRect (37, legendTop (i, ways) + 4, 2, 8); }
    }
}

void Lever::mouseDown (const juce::MouseEvent& e)
{
    const int ways = names.size();
    int v = (value() + 1) % ways;
    if (e.x >= 37) v = juce::jlimit (0, ways - 1, (e.y - legendTop (0, ways)) / (ways == 4 ? 15 : 17));     // on a legend: that position
    setPlain (proc, id, (float) v);
    repaint();
}

//==============================================================================
void PlateButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    const bool on = getToggleState(), in = down || on;
    if (in) { juce::Graphics::ScopedSaveState keep (g); g.addTransform (juce::AffineTransform::translation (-pressed.x, -pressed.y)); skin->part (g, pressed); }
    const auto r = getLocalBounds().toFloat().translated (0.0f, in ? 1.0f : 0.0f);
    const auto legend = ! isEnabled() ? Theme::ink.withAlpha (0.28f) : light ? Theme::print : Theme::ink;
    if (over && ! in && isEnabled()) { g.setColour (juce::Colours::white.withAlpha (0.10f)); g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (6.0f), 4.0f); }
    if (on)     // LISTEN held down: hot from below
    {
        g.setGradientFill (juce::ColourGradient (Theme::hot.withAlpha (0.88f), r.getCentreX(), r.getBottom() - 6.0f, Theme::hot.withAlpha (0.50f), r.getCentreX(), r.getY() + 6.0f, false));
        g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (6.0f), 4.0f);
    }
    g.setColour (legend);
    if (sign == word)
    {
        g.setFont (Theme::bold (getName() == "?" ? 18.0f : 15.0f));
        g.drawText (getName(), r, juce::Justification::centred);
        return;
    }
    juce::Path p;
    p.addTriangle (-6.0f, 5.5f, 6.0f, 5.5f, 0.0f, -5.5f);
    const float turn = sign == toUp ? 0.0f : sign == toRight ? kPi * 0.5f : sign == toDown ? kPi : kPi * 1.5f;
    g.fillPath (p, juce::AffineTransform::rotation (turn).translated (r.getCentreX(), r.getCentreY()));
}

//==============================================================================
void SlotKey::tick()
{
    const bool f = proc.slotFull (index), o = proc.selectedSlot() == index;
    const auto s = proc.slotName (index);
    if (f != full || o != on || s != sound) { full = f; on = o; sound = s; repaint(); }
}

void SlotKey::paint (juce::Graphics& g)
{
    const juce::Rectangle<float> tape (48.0f, 9.0f, (float) getWidth() - 54.0f, (float) getHeight() - 18.0f);
    if (on)     // a stroke of marker over the tape
    {
        juce::Path p;
        p.addQuadrilateral (tape.getX() + 1, tape.getY() + 1.5f, tape.getRight() - 1, tape.getY() - 0.5f, tape.getRight(), tape.getBottom() - 1.5f, tape.getX() + 2, tape.getBottom() + 0.5f);
        g.setColour (Theme::hot.withAlpha (0.86f)); g.fillPath (p);
    }
    g.setColour (Theme::ink.withAlpha (on ? 0.85f : 0.62f));
    g.setFont (Theme::bold (12.0f));
    g.drawText (TemasProcessor::slotNames[index], tape.withTrimmedLeft (5.0f), juce::Justification::centredLeft);
    g.setColour (Theme::ink.withAlpha (full ? 1.0f : 0.45f));
    g.setFont (Theme::bold (full ? 15.0f : 11.5f));
    g.drawText (full ? sound : juce::String ("EMPTY"), tape.withTrimmedLeft (20.0f), juce::Justification::centredLeft);
}

//==============================================================================
Face::Face (TemasProcessor& p) : proc (p)
{
    setOpaque (true);
    // The gap between the lips, as far down as the jaw goes: the scope stays inside it.
    mouthHole.startNewSubPath (404, 214);
    for (auto [x, y] : { std::pair<float, float> { 450, 206 }, { 510, 202 }, { 560, 202 }, { 600, 207 }, { 640, 202 }, { 690, 202 }, { 750, 206 }, { 796, 214 }, { 806, 250 }, { 790, 300 }, { 740, 338 }, { 600, 344 }, { 460, 338 }, { 410, 300 }, { 394, 250 } }) mouthHole.lineTo (x, y);
    mouthHole.closeSubPath();
    lastArc = proc.engine.arcCount.load(); lastLock = proc.engine.lockCount.load(); lastSlam = proc.engine.slamCount.load();
}

juce::String Face::status() const
{
    auto& e = proc.engine;
    const int j = e.uiSpot.load();
    const auto name = [&] (int spot) { return juce::isPositiveAndBelow (spot, proc.spots().count) ? TemasProcessor::spotName (proc.spots().t[(size_t) spot].name) : juce::String(); };
    if (e.uiCapturing.load()) return "LOCKING" + dot + name (j);
    if (e.uiLocked.load()) return "LOCKED" + dot + name (j);
    if (e.uiEnv.load() > 0.02f) return "SEARCH";
    const float c = proc.apvts.getRawParameterValue ("contact")->load();
    const float tf = -4.0f + 35.0f * c / 100.0f;
    return tf <= 0 ? "OUT" : (tf > 13 && tf < 15) ? "SHORT" : tf < 15 ? "BUZZ" : tf >= 27 ? "SIGNAL" : "GROUND";
}

int Face::found() const
{
    int n = 0;
    for (int j = 0; j < 5; ++j) n += (proc.foundMask() >> j) & 1;
    return n;
}

Face::Part Face::partAt (juce::Point<int> p) const
{
    if (rect (parts::status).expanded (4.0f).contains (p.toFloat())) return readout;
    if (p.y < 166)
    {
        const auto& line = browEdge[p.x > 600 ? 1 : 0];
        for (size_t i = 1; i < line.size(); ++i)
        {
            const auto a = line[i - 1], b = line[i];
            if (std::abs ((float) p.x - (a.x + b.x) * 0.5f) <= std::abs (b.x - a.x) * 0.5f) return (float) p.y < juce::jmap ((float) p.x, a.x, b.x, a.y, b.y) + 2.0f ? brows : speakers;
        }
        return speakers;
    }
    if (p.y > 352 + (int) (open * parts::jawTravel)) return neck;
    return p.y < 236 || p.y > 264 + (int) (open * parts::jawTravel) ? lockMeter : scope;
}

int Face::lockSteps() const
{
    if (proc.engine.uiLocked.load()) return 16;
    const float best = proc.engine.uiBest.load();
    return juce::roundToInt (juce::jlimit (0.0f, 1.0f, 1.0f - (best - (float) temas::RL) / (float) (temas::RR - temas::RL)) * 16.0f);
}

void Face::tick (juce::Point<float> look)
{
    auto& e = proc.engine;
    ++frame;
    // scope: the last 2048 samples, triggered on a rising zero crossing
    const int start = proc.scopeWrite.load() - 2048;
    const auto& s = proc.scope;
    int trig = 0;
    for (int i = 1; i < 1024; ++i)
        if (s[(size_t) ((start + i - 1) & (TemasProcessor::scopeSize - 1))] < 0.0f && s[(size_t) ((start + i) & (TemasProcessor::scopeSize - 1))] >= 0.0f) { trig = i; break; }
    float heard = 0.0f;
    for (int i = 0; i < 1024; ++i) { wave[(size_t) i] = s[(size_t) ((start + trig + i) & (TemasProcessor::scopeSize - 1))]; heard = juce::jmax (heard, std::abs (wave[(size_t) i])); }

    const bool locked = e.uiLocked.load(), capturing = e.uiCapturing.load(), searching = ! locked && ! capturing && e.uiEnv.load() > 0.02f;
    if (const int now = proc.scopeWrite.load(); now != lastWrite) { lastWrite = now; idle = 0; } else ++idle;
    wild = idle < 15 ? e.uiHavoc.load() : proc.apvts.getRawParameterValue ("havoc")->load() * 0.01f;       // the host may have put the sound to sleep
    supply += (juce::jlimit (0.0f, 1.0f, e.uiSupply.load()) - supply) * 0.6f;

    // the eyes: one per speaker
    const int sys = systemOf (proc);
    const auto& sy = temas::kSystems[sys];
    const int arcsNow = e.arcCount.load(), sparks = arcsNow - lastArc;
    lastArc = arcsNow;
    float loud = 0.0f;
    float level[5] {}; bool alive[5] {};
    for (int m = 0; m < 5; ++m)
    {
        lv[m] = juce::jmax (e.uiMeter[m].exchange (0.0f), lv[m] * 0.78f);
        const int i = eyeOf (sys, m);
        if (m < sy.count) { alive[i] = true; level[i] = juce::jlimit (0.0f, 1.0f, lv[m] * 1.5f); loud = juce::jmax (loud, level[i]); }
    }

    // the temper: furious with HAVOC, else gentle, and cheerful as long as something plays
    const float rage = juce::jlimit (0.0f, 1.0f, (wild - 0.22f) / 0.48f);
    const bool glad = heard > 0.01f || flash > 0.3f;
    anger += (rage * rage * (3.0f - 2.0f * rage) - anger) * 0.22f;
    joy += ((glad ? 1.0f : 0.0f) - joy) * (glad ? 0.35f : 0.06f);
    const float soft = 1.0f - anger, smile = joy * soft;
    const float beat = juce::jlimit (0.0f, 1.0f, (heard - usual) * 4.0f) * smile;        // the raised brows bob with the beat
    usual += (heard - usual) * (heard > usual ? 0.25f : 0.12f);
    pose = juce::jlimit (0, parts::gentle, juce::roundToInt (soft * ((float) parts::gentle - (float) (parts::gentle - parts::cheerful) * joy) - 2.0f * beat));
    if (edgesOf != pose) { edgesOf = pose; browEdge[0] = lowerEdge (pose, -1.0f); browEdge[1] = lowerEdge (pose, 1.0f); }

    if (--nextBlink <= 0) { nextBlink = 80 + dice.nextInt (130); for (auto& y : eye) y.blink = 3 + juce::roundToInt (5.0f * soft * (1.0f - joy)); }       // slowly when it is gentle
    for (int k = 0; k < juce::jmin (sparks, 3); ++k) if (dice.nextFloat() < 0.35f - 0.25f * smile) eye[dice.nextInt (5)].blink = 2;     // a lost contact: a twitch, in a cheerful face a wink now and then
    for (int i = 0; i < 5; ++i)
    {
        auto& y = eye[i];
        const float rest = 0.40f + 0.02f * std::sin ((float) frame * 0.05f);        // gentle and nothing plays: half shut
        float want = ! alive[i] ? 0.0f : loud > 0.03f || searching ? 1.0f : rest + (0.95f - rest) * anger, low = ! alive[i] ? 0.0f : 1.0f - 0.62f * smile;        // a smile pushes the lower lid up
        if (y.blink > 0) { --y.blink; want *= 0.05f; low *= 0.05f; }
        const float quick = 0.55f - 0.27f * soft * (1.0f - joy);
        y.open += (want - y.open) * quick; y.low += (low - y.low) * quick;
        const float lit = alive[i] ? juce::jlimit (0.0f, 1.0f, 0.30f + 0.25f * wild + 0.18f * soft + level[i] * 0.9f) * (0.25f + 0.75f * supply) : 0.0f;
        y.lit += (lit - y.lit) * (lit > y.lit ? 0.8f : 0.3f);
        juce::Point<float> to (look.x - parts::eyes[i].x, look.y - parts::eyes[i].y);
        const float far = to.getDistanceFromOrigin(), reach = parts::eyes[i].r * (0.17f - 0.04f * soft) * juce::jmin (1.0f, far / 160.0f);
        if (far > 1.0f) to = to / far * reach;
        y.dx += (to.x - y.dx) * 0.35f; y.dy += (to.y - y.dy) * 0.35f;
    }

    // the jaw: shut when nothing sounds, chattering in the search and closing as a spot comes near, biting on the lock, open with the sound
    const float best = juce::jlimit (0.0f, 1.0f, (e.uiBest.load() - (float) temas::RL) / (float) (temas::RR - temas::RL));
    const float mouth = juce::jlimit (0.0f, 1.0f, heard * 1.05f);
    float want = 0.03f + 0.02f * std::sin ((float) frame * 0.07f);
    if (capturing) want = 0.0f;
    else if (searching) want = 0.16f + 0.52f * best + (dice.nextFloat() - 0.5f) * 0.34f * mouth;
    else if (mouth > 0.01f) want = juce::jmin (1.0f, 0.10f + (0.62f + 0.38f * wild + 0.24f * smile) * std::pow (mouth, 0.8f) + (dice.nextFloat() - 0.5f) * 0.22f * wild * mouth);
    want = juce::jlimit (0.0f, 1.0f, want);
    open += (want - open) * (want > open ? 0.62f : 0.30f);
    if (const int l = e.lockCount.load(); l != lastLock) { lastLock = l; open = 0.0f; flash = 1.0f; shake = 5.0f; }
    if (const int l = e.slamCount.load(); l != lastSlam) { lastSlam = l; shake = juce::jmax (shake, 1.0f + 4.0f * wild); }
    shakeX = (dice.nextFloat() - 0.5f) * 2.0f * shake; shakeY = (dice.nextFloat() - 0.5f) * 2.0f * shake;
    shake *= 0.62f; if (shake < 0.15f) shake = 0.0f;
    flash *= 0.90f; if (flash < 0.01f) flash = 0.0f;

    // the fire
    const float burn = juce::jlimit (0.0f, 1.0f, 0.06f + 0.22f * wild + mouth * (0.34f + 0.60f * wild) + 0.5f * flash) * (0.20f + 0.80f * supply);
    fire += (burn - fire) * (burn > fire ? 0.7f : 0.22f);

    // the teeth: the LOCK meter, from the corners of the mouth inwards; red-hot in the scream
    const int steps = lockSteps();
    for (int i = 0; i < 16; ++i)
    {
        const float glow = juce::jmax (searching || capturing ? (i < steps ? 1.0f : 0.0f) : 0.0f, flash, wild * mouth * 1.05f);
        tooth[i] += (glow - tooth[i]) * (glow > tooth[i] ? 0.6f : 0.25f);
    }
    for (auto& a : arcs) if (a.life > 0) --a.life;
    if (sparks > 0 && open > 0.12f)
        for (auto& a : arcs)
            if (a.life == 0) { a.from = dice.nextInt (8); a.to = juce::jlimit (0, 7, a.from + dice.nextInt (3) - 1); a.life = 2 + dice.nextInt (2); a.seed = dice.nextInt (10000); break; }

    // drawn again only where something has moved: the brows, the eyes under them, the mouth
    Look eyes {}, jaws {};
    size_t n = 0;
    auto put = [&n] (Look& l, float v, float fine) { l[n++] = juce::roundToInt (v * fine); };
    for (const auto& y : eye) { put (eyes, y.open, 40); put (eyes, y.low, 40); put (eyes, y.lit, 48); put (eyes, y.dx, 2); put (eyes, y.dy, 2); }
    put (eyes, soft, 24); put (eyes, smile, 24); put (eyes, fire, 128);
    jassert (n <= eyes.size());
    n = 0;
    put (jaws, jawY(), 2); put (jaws, shakeX, 2); put (jaws, shakeY, 2); put (jaws, fire, 128); put (jaws, heard > 0.0005f ? (float) frame : 0.0f, 1);
    for (float t : tooth) put (jaws, t, 48);
    for (const auto& a : arcs) put (jaws, (float) a.life, 1);
    int slots = proc.selectedSlot();
    for (int i = 0; i < 4; ++i) slots = slots * 2 + (proc.slotFull (i) ? 1 : 0);
    jaws[n++] = slots * 100 + found() * 10 + sys;
    jaws[n++] = status().hashCode();
    jassert (n <= jaws.size());
    const int brow = pose * 4 + sys;         // with the names on it
    // What lies above the eyes (the screen, SAVE) need not be drawn again for them.
    if (const int top = brow != drawnBrows ? 0 : 16; top == 0 || eyes != drawnEyes) repaint (0, top, getWidth(), split - top);
    if (jaws != drawnMouth) repaint (0, split, getWidth(), getHeight() - split);
    drawnBrows = brow; drawnEyes = eyes; drawnMouth = jaws;
}

void Face::light (int px, bool upper, bool lower)
{
    const auto& p = skin->pieces (px);
    const juce::Point<float> f (parts::face.x, parts::face.y), up (parts::lip.x, parts::lip.y), low (parts::jaw.x, parts::jaw.y);
    auto on = [px] (juce::Image& to, juce::Point<float> corner, const juce::Image& map, const parts::Part& at, float level) { Skin::glow (to, map, (juce::Point<float> (at.x, at.y) - corner).toInt() * px, level); };
    copyOver (faceNow, p.face, lower ? split * px : faceNow.getBounds() == p.face.getBounds() ? p.face.getHeight() : 0);
    if (upper)
    {
        static constexpr int across[5] { 3, 1, 0, 2, 4 };        // from left to right: every eye lights its own columns, with a soft border to the next
        std::array<int, (size_t) parts::brows.w * 2> level {};
        for (int x = 0; x < (int) parts::brows.w * px; ++x)
        {
            const float at = parts::brows.x + ((float) x + 0.5f) / (float) px;
            float v = eye[across[0]].lit;
            for (int k = 1; k < 5; ++k)
                v += (eye[across[k]].lit - v) * juce::jlimit (0.0f, 1.0f, (at - (parts::eyes[across[k - 1]].x + parts::eyes[across[k]].x) * 0.5f + 7.0f) / 14.0f);
            level[(size_t) x] = juce::roundToInt (v * 256.0f);
        }
        skin->forehead (faceNow, px, pose, level.data());
    }
    Skin::glow (faceNow, p.fire, (juce::Point<float> (parts::fire.x, parts::fire.y) - f).toInt() * px, fire, { upper ? 0 : split * px, lower ? p.face.getHeight() : split * px });
    if (! lower) return;
    copyOver (lipNow, p.lip);   on (lipNow, up, p.lipHeat, parts::lipHeat, fire);
    copyOver (jawNow, p.jaw);   on (jawNow, low, p.jawHeat, parts::jawHeat, fire);
    for (int i = 0; i < 16; ++i)
    {
        const int t = lockOrder[i][1];
        if (lockOrder[i][0] == 0) on (lipNow, up, p.toothUp[t], parts::toothUp[t], tooth[i]);
        else                      on (jawNow, low, p.toothLow[t], parts::toothLow[t], tooth[i]);
    }
}

void Face::paint (juce::Graphics& g)
{
    const auto clip = g.getClipBounds();
    const bool upper = clip.getY() < split, lower = clip.getBottom() > split;
    light (Skin::pixels (g), upper, lower);
    g.addTransform (juce::AffineTransform::translation ((float) -getX(), (float) -getY()));     // from here on in panel units
    const auto whole = getBounds();
    auto put = [&g] (const juce::Image& im, float x, float y, float w, float h) { g.setOpacity (1.0f); g.drawImage (im, juce::Rectangle<float> (x, y, w, h)); };
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
    put (faceNow, parts::face.x, parts::face.y, parts::face.w, parts::face.h);
    if (upper) { for (int i = 0; i < 5; ++i) paintEye (g, i); paintNames (g); }
    if (! lower) return;

    // the strip on the snout: what is going on, how many spots are found, what is played through what
    const auto st = rect (parts::status).reduced (8.0f, 0.0f);
    g.setFont (Theme::bold (13.0f));
    g.setColour (Theme::screenHi);
    g.drawText (status(), st, juce::Justification::centredLeft);
    g.setColour (Theme::screenText);
    g.drawText ("FOUND " + juce::String (found()) + "/" + juce::String (proc.spots().count), st, juce::Justification::centred);
    g.drawText (TemasProcessor::systemNames[systemOf (proc)] + dot + TemasProcessor::slotNames[proc.selectedSlot()], st, juce::Justification::centredRight);

    // the throat, the upper teeth
    paintScope (g);
    put (lipNow, parts::lip.x, parts::lip.y, parts::lip.w, parts::lip.h);

    for (int i = 0; i < 4; ++i) if (proc.slotFull (i)) skin->part (g, parts::plug[i]);

    // the jaw on its rods
    const float dy = jawY(), sx = std::round (shakeX * 2.0f) * 0.5f, sy = dy + std::round (shakeY * 2.0f) * 0.5f;
    {
        juce::Graphics::ScopedSaveState keep (g);
        g.reduceClipRegion (juce::Rectangle<int> (whole.getX(), 238, whole.getWidth(), 200));      // above this they are inside the cylinders
        for (const auto& r : parts::rod) skin->part (g, r, 1.0f, 0.0f, dy);
    }
    skin->part (g, parts::jawShadow, 1.0f, sx, sy);
    put (jawNow, parts::jaw.x + sx, parts::jaw.y + sy, parts::jaw.w, parts::jaw.h);
    paintArcs (g);
}

/** The names of the speakers that are on, stencilled on the brows: each over its eye, the middle one beside it. */
void Face::paintNames (juce::Graphics& g)
{
    const int sys = systemOf (proc);
    struct Stencil { float side, x, y, turn; };       // on the right brow or its mirror image, as it lies when furious
    static constexpr Stencil stencils[5] { { 1, 656, 101.5f, -0.24f }, { -1, 686, 92.5f, -0.23f }, { 1, 696, 90.0f, -0.23f }, { -1, 763, 75.0f, -0.19f }, { 1, 763, 75.0f, -0.19f } };
    g.setColour (Theme::ink.withAlpha (0.88f));
    for (int m = 0; m < temas::kSystems[sys].count; ++m)
    {
        const int i = eyeOf (sys, m);
        const auto& s = stencils[i];
        const auto q = onBrow (pose, s.side, s.x, s.y);
        juce::Graphics::ScopedSaveState keep (g);
        g.addTransform (juce::AffineTransform::rotation (q.turn + s.side * s.turn, q.at.x, q.at.y));
        g.setFont (Theme::bold (i == 0 ? 10.0f : 11.5f));
        g.drawText (temas::kSystems[sys].sp[m].id, juce::Rectangle<float> (60.0f, 14.0f).withCentre (q.at), juce::Justification::centred, false);
    }
}

void Face::paintEye (juce::Graphics& g, int i)
{
    const auto& at = parts::eyes[i];
    const auto& y = eye[i];
    const float soft = 1.0f - anger, side = at.x > 600.0f ? 1.0f : -1.0f;
    if (y.lit > 0.01f)
    {
        // the pupil: the hottest spot, turned towards the mouse; a slit in a furious eye, round and with a light in it in a friendly one
        const float r = at.r * (0.20f + 0.05f * y.lit + 0.16f * soft), x = at.x + y.dx, cy = at.y + y.dy, w = r * (0.25f + 0.39f * soft), h = r * (0.88f - 0.24f * soft);
        const auto edge = heatColour (0.20f + 0.45f * y.lit), core = heatColour (0.38f + 0.55f * y.lit);
        g.setGradientFill (juce::ColourGradient (core, x, cy, edge, x + r, cy, true)); g.fillEllipse (x - r, cy - r, r * 2, r * 2);
        g.setColour (juce::Colour (0xff120300)); g.fillEllipse (x - w, cy - h, w * 2, h * 2);
        const float q = r * 0.20f;
        g.setColour (Theme::screenHi.withAlpha (0.92f * soft)); g.fillEllipse (x - r * 0.28f - q, cy - r * 0.32f - q, q * 2, q * 2);
    }
    if (y.open > 0.985f && y.low > 0.985f) return;

    // The lids turn like the shells of a ball: the picture of the shut eye stays where it is and is seen as far as each lid's edge.
    juce::Graphics::ScopedSaveState keep (g);
    juce::Path hole; hole.addEllipse (at.x - at.r, at.y - at.r, at.r * 2, at.r * 2);
    g.reduceClipRegion (hole);
    juce::Path brow;
    if (i > 0)          // the brow stands before the upper edge
    {
        const auto& line = browEdge[side > 0 ? 1 : 0];
        for (const auto& p : line) if (brow.isEmpty()) brow.startNewSubPath (p.translated (0, 0.8f)); else brow.lineTo (p.translated (0, 0.8f));
        auto under = brow;
        under.lineTo (line.back().x, 260.0f); under.lineTo (line.front().x - side * 40.0f, 260.0f); under.lineTo (line.front().x - side * 40.0f, line.front().y + 9.0f); under.closeSubPath();
        g.reduceClipRegion (under);
    }
    const juce::Point<float> centre (at.x, at.y);
    const float drawn = i == 0 ? 0.0f : -side * parts::lidLean, lean = i == 0 ? 0.0f : -side * (parts::lidLean * anger - 0.13f * soft);      // the seam falls towards the nose in a furious face, a little outwards in a gentle one
    const juce::Point<float> along (std::cos (lean), std::sin (lean)), down (-along.y, along.x);
    auto edge = [&] (float offset, float bend)
    {
        juce::Path p;
        for (int k = -6; k <= 6; ++k)
        {
            const float t = (float) k / 5.5f;
            const auto q = centre + along * (t * at.r) + down * ((offset + bend * t * t) * at.r);
            if (k == -6) p.startNewSubPath (q); else p.lineTo (q);
        }
        return p;
    };
    const float smile = joy * soft * juce::jmin (1.0f, y.open * 2.0f);
    const float bendUp = 0.42f * y.open, bendLow = -0.42f * y.low * (1.0f - smile) + 0.34f * smile;
    auto lid = [&] (const juce::Path& rim, float way)
    {
        g.setColour (juce::Colours::black.withAlpha (0.20f));        // what it throws on the eye
        for (float w : { 0.55f, 0.36f, 0.20f }) g.strokePath (rim, juce::PathStrokeType (at.r * w));
        juce::Graphics::ScopedSaveState half (g);
        auto shell = rim;
        const auto far = down * (way * 90.0f);
        shell.lineTo (centre + along * 90.0f + far); shell.lineTo (centre - along * 90.0f + far); shell.closeSubPath();
        g.reduceClipRegion (shell);
        {
            juce::Graphics::ScopedSaveState turned (g);
            g.addTransform (juce::AffineTransform::rotation (lean - drawn, at.x, at.y));
            skin->part (g, parts::eyeLid[i]);
        }
        if (way > 0 && smile > 0.01f)        // pushed up it bulges: the bright top of the same shell, larger and lower
        {
            juce::Graphics::ScopedSaveState turned (g);
            g.addTransform (juce::AffineTransform::scale (1.4f, 1.4f, at.x, at.y).translated (down * (at.r * 1.5f)));
            skin->part (g, parts::eyeLid[i], smile);
        }
        if (way < 0 && anger > 0.1f && ! brow.isEmpty())       // a furious brow is close and throws its shadow on the lid
        {
            g.setColour (juce::Colours::black.withAlpha (0.20f * anger));
            for (float w : { 26.0f, 17.0f, 9.0f }) g.strokePath (brow, juce::PathStrokeType (w));
        }
        g.setColour (juce::Colour (0xff0b0705)); g.strokePath (rim, juce::PathStrokeType (at.r * 0.13f));
        g.setColour (heatColour (0.10f + 0.30f * y.lit).withAlpha (0.75f)); g.strokePath (rim, juce::PathStrokeType (at.r * 0.045f));      // its rim catches the glow
    };
    if (y.low < 0.985f)  lid (edge (parts::lidSeam + y.low * (1.03f - parts::lidSeam), bendLow), 1.0f);
    if (y.open < 0.985f) lid (edge (parts::lidSeam - y.open * (1.03f + parts::lidSeam), bendUp), -1.0f);
}

void Face::paintScope (juce::Graphics& g)
{
    juce::Graphics::ScopedSaveState keep (g);
    g.reduceClipRegion (mouthHole);
    const float dy = jawY(), mid = 239.0f + dy * 0.5f, tall = 20.0f + dy * 0.55f, x0 = 398.0f, x1 = 802.0f;
    // One shape from the lowest and the highest sample of every column, filled four times, thinner and hotter each time: far cheaper than stroking a line of a thousand points.
    constexpr int columns = 270;
    std::array<float, columns> x, up, down;
    for (int c = 0; c < columns; ++c)
    {
        const float t = (float) c / (float) (columns - 1), at = mid + (1.0f - 4.0f * (t - 0.5f) * (t - 0.5f)) * 5.0f;      // sags a little, as a cable between two hinges
        float lo = 1.1f, hi = -1.1f;
        for (int i = c * 1023 / columns; i <= (c + 1) * 1023 / columns; ++i) { lo = juce::jmin (lo, wave[(size_t) i]); hi = juce::jmax (hi, wave[(size_t) i]); }
        x[(size_t) c] = x0 + (x1 - x0) * t;
        up[(size_t) c] = at - juce::jlimit (-1.1f, 1.1f, hi) * tall;
        down[(size_t) c] = at - juce::jlimit (-1.1f, 1.1f, lo) * tall;
    }
    auto fill = [&] (float thick, juce::Colour colour)
    {
        juce::Path p;
        p.preallocateSpace (columns * 6 + 8);
        p.startNewSubPath (x[0], up[0] - thick);
        for (int c = 1; c < columns; ++c) p.lineTo (x[(size_t) c], up[(size_t) c] - thick);
        for (int c = columns; --c >= 0;) p.lineTo (x[(size_t) c], down[(size_t) c] + thick);
        p.closeSubPath();
        g.setColour (colour); g.fillPath (p);
    };
    fill (6.0f, Theme::hot.withAlpha (0.10f + 0.06f * fire));
    fill (3.6f, Theme::hot.withAlpha (0.22f + 0.10f * fire));
    fill (1.8f, Theme::hot.withAlpha (0.62f));
    fill (0.7f, juce::Colour (0xffffb070).interpolatedWith (juce::Colour (0xfffff3df), juce::jmin (1.0f, fire * 1.3f)));
}

void Face::paintArcs (juce::Graphics& g)
{
    const float dy = jawY();
    for (const auto& a : arcs)
    {
        if (a.life <= 0) continue;
        juce::Random r (a.seed + a.life);
        const juce::Point<float> p0 (parts::upperX[a.from], parts::upperTip[a.from]), p1 (parts::lowerX[a.to] + shakeX, parts::lowerTip[a.to] + dy + shakeY);
        juce::Path p;
        p.startNewSubPath (p0);
        for (int k = 1; k < 7; ++k)
        {
            const float t = (float) k / 7.0f;
            p.lineTo (p0.x + (p1.x - p0.x) * t + (r.nextFloat() - 0.5f) * 16.0f, p0.y + (p1.y - p0.y) * t + (r.nextFloat() - 0.5f) * 9.0f);
        }
        p.lineTo (p1);
        g.setColour (Theme::spark.withAlpha (0.16f)); g.strokePath (p, juce::PathStrokeType (8.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (Theme::spark.withAlpha (0.55f)); g.strokePath (p, juce::PathStrokeType (2.8f));
        g.setColour (juce::Colours::white); g.strokePath (p, juce::PathStrokeType (1.1f));
        for (auto q : { p0, p1 })
        {
            g.setGradientFill (juce::ColourGradient (Theme::spark.withAlpha (0.8f), q.x, q.y, Theme::spark.withAlpha (0.0f), q.x + 11.0f, q.y, true));
            g.fillEllipse (q.x - 11.0f, q.y - 11.0f, 22.0f, 22.0f);
        }
    }
}

//==============================================================================
void Zones::tick()
{
    // drawn again only when the knob or a note has moved by half a pixel
    std::array<int, 5> seen { juce::roundToInt (proc.apvts.getRawParameterValue ("contact")->load() * 0.02f * (float) getWidth()) };
    for (size_t v = 0; v < 4; ++v) seen[v + 1] = proc.engine.uiVoiceOn[v].load() ? 1 + juce::roundToInt (proc.engine.uiVoiceD[v].load() * 2.0f * (float) getWidth()) : 0;
    if (seen != drawnLook) { drawnLook = seen; repaint(); }
}

void Zones::paint (juce::Graphics& g)
{
    // OUT 0-4, BUZZ 4-17, short 17-19, GROUND 19-31, SIGNAL 31-35 (tip position + 4 mm, of 35)
    const auto r = getLocalBounds().toFloat();
    struct Z { const char* n; float a, b; juce::Colour bg, fg; };
    static const Z zs[] { { "OUT", 0, 4, juce::Colour (0xff2e2a27), Theme::printMuted }, { "BUZZ", 4, 17, juce::Colour (0xffd9481a), Theme::ink }, { "", 17, 19, juce::Colour (0xff060505), Theme::print },
                          { "GROUND", 19, 31, juce::Colour (0xff57534d), Theme::print }, { "SIGNAL", 31, 35, juce::Colour (0xffe3d8bd), Theme::ink } };
    g.setFont (Theme::bold (10.5f));
    for (const auto& z : zs)
    {
        const juce::Rectangle<float> q (r.getX() + r.getWidth() * z.a / 35.0f, r.getY(), r.getWidth() * (z.b - z.a) / 35.0f, r.getHeight());
        g.setColour (z.bg); g.fillRect (q);
        g.setColour (z.fg);
        if (z.b < 35) g.drawText (z.n, q, juce::Justification::centred, false);
        else { g.setFont (Theme::bold (9.5f)); g.drawText (z.n, q.withTrimmedLeft (3.0f), juce::Justification::centredLeft, false); }     // beside the plug, which mostly stands here
    }
    g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.45f), 0, 0, juce::Colours::transparentBlack, 0, 5.0f, false)); g.fillRect (r);
    const float cx = r.getWidth() * proc.apvts.getRawParameterValue ("contact")->load() / 100.0f;
    juce::Path tabs;
    tabs.addTriangle (cx - 4.5f, 0, cx + 4.5f, 0, cx, 5.0f);
    tabs.addTriangle (cx - 4.5f, r.getBottom(), cx + 4.5f, r.getBottom(), cx, r.getBottom() - 5.0f);
    g.setColour (juce::Colour (0xff0a0706)); g.fillRect (cx - 1.5f, 0.0f, 3.0f, r.getHeight()); g.fillPath (tabs, juce::AffineTransform::scale (1.25f, 1.0f, cx, 0));
    g.setColour (juce::Colour (0xffffffff)); g.fillRect (cx - 0.6f, 0.0f, 1.2f, r.getHeight());
    for (int v = 0; v < 4; ++v)
        if (proc.engine.uiVoiceOn[v].load())
        {
            const float vx = r.getWidth() * proc.engine.uiVoiceD[v].load(), cy = r.getCentreY();
            g.setColour (juce::Colour (0xff0a0706)); g.fillEllipse (vx - 4.8f, cy - 4.8f, 9.6f, 9.6f);
            g.setColour (juce::Colours::white); g.fillEllipse (vx - 3.3f, cy - 3.3f, 6.6f, 6.6f);
        }
}

//==============================================================================
PresetScreen::PresetScreen (TemasProcessor& p) : proc (p)
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setTitle ("Preset");
    addChildComponent (editor);
    editor.setTitle ("Preset name");
    editor.setInputRestrictions (32);
    editor.setFont (Theme::bold (17.0f));
    editor.setIndents (0, 0);
    editor.setBorder ({});
    editor.setJustification (juce::Justification::centredLeft);
    editor.setSelectAllWhenFocused (true);
    editor.setEscapeAndReturnKeysConsumed (true);
    editor.onReturnKey = [this] { confirm(); };
    editor.onEscapeKey = [this] { cancel(); };
}

void PresetScreen::resized() { editor.setBounds (12, 4, getWidth() - 124, getHeight() - 8); }

void PresetScreen::tick()
{
    if (state == Mode::note && juce::Time::getMillisecondCounterHiRes() > noteUntil) go (Mode::name);
    const auto n = proc.presetName();
    const bool e = proc.edited();
    if (n != shownName || e != shownEdited) { shownName = n; shownEdited = e; repaint(); }
}

void PresetScreen::save()
{
    if (state == Mode::typing) { confirm(); return; }
    if (state == Mode::replace) { finish (proc.savePreset (editor.getText(), true)); return; }
    editor.setText (proc.presetIsUser() ? proc.presetName() : juce::String(), false);
    editor.setTextToShowWhenEmpty ("NAME THIS SOUND", Theme::screenDim);
    go (Mode::typing);
    if (isShowing()) editor.grabKeyboardFocus();
    editor.selectAll();
}

void PresetScreen::confirm() { finish (proc.savePreset (editor.getText(), false)); }

void PresetScreen::finish (TemasProcessor::Saved r)
{
    if (r == TemasProcessor::Saved::noName) { repaint(); return; }                 // keeps waiting for a name
    if (r == TemasProcessor::Saved::nameTaken) { go (Mode::replace); if (onDone) onDone(); return; }
    note = r == TemasProcessor::Saved::done ? "SAVED" : "COULD NOT WRITE THE FILE";
    noteUntil = juce::Time::getMillisecondCounterHiRes() + (r == TemasProcessor::Saved::done ? 1200.0 : 4000.0);
    go (Mode::note);
    if (onDone) onDone();
}

void PresetScreen::cancel()
{
    if (! asking()) return;
    go (Mode::name);
    if (onDone) onDone();
}

void PresetScreen::mouseDown (const juce::MouseEvent& e)
{
    if (state == Mode::replace)
    {
        if (yes().contains (e.getPosition())) finish (proc.savePreset (editor.getText(), true));
        else if (no().contains (e.getPosition())) cancel();
        return;
    }
    if (state != Mode::typing && onList) onList();
}

void PresetScreen::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().reduced (12, 0);
    g.setFont (Theme::bold (17.0f));
    if (state == Mode::typing)
    {
        g.setFont (Theme::bold (11.0f)); g.setColour (Theme::screenDim);
        g.drawText ("ENTER SAVES", r, juce::Justification::centredRight);
        return;
    }
    if (state == Mode::replace)
    {
        g.setColour (Theme::screenHi);
        g.drawFittedText ("Replace " + TemasProcessor::cleanName (editor.getText()) + "?", r.withTrimmedRight (88), juce::Justification::centredLeft, 1, 0.7f);
        smallKey (g, yes().toFloat(), "YES", false); smallKey (g, no().toFloat(), "NO", false);
        return;
    }
    if (state == Mode::note)
    {
        g.setColour (Theme::screenHi); g.drawText (note, r, juce::Justification::centredLeft);
        return;
    }
    g.setColour (shownName.isEmpty() ? Theme::screenDim : Theme::screenText);
    g.drawText (shownName.isEmpty() ? juce::String ("NO PRESET") : shownName, r.withTrimmedRight (80), juce::Justification::centredLeft);
    if (shownEdited && shownName.isNotEmpty()) { g.setFont (Theme::bold (10.5f)); g.setColour (Theme::screenDim); g.drawText ("EDITED", r.withTrimmedRight (22), juce::Justification::centredRight); }
    juce::Path p; p.addTriangle (-5.0f, -3.0f, 5.0f, -3.0f, 0.0f, 4.0f);
    g.setColour (Theme::hot);
    g.fillPath (p, juce::AffineTransform::rotation (listOpen ? kPi : 0.0f).translated ((float) r.getRight() - 5.0f, (float) r.getCentreY()));
}

//==============================================================================
PresetList::PresetList (TemasProcessor& p) : proc (p) { setTitle ("Presets"); setOpaque (false); }

void PresetList::refresh()
{
    own = proc.userPresets();
    asked = -1;
    first = juce::jlimit (0, juce::jmax (0, own.size() - rows), first);
    if (proc.presetIsUser())      // the loaded one is in sight
        for (int i = 0; i < own.size(); ++i)
            if (own[i].getFileNameWithoutExtension() == proc.presetName()) first = juce::jlimit (juce::jmax (0, i - rows + 1), i, first);
    repaint();
}

juce::Rectangle<int> PresetList::rowArea (Column c, int row)
{
    static constexpr int x[3] { 10, 134, 296 }, w[3] { 120, 146, 234 };
    return { x[c], top + rowH * row, w[c], rowH };
}

PresetList::Hit PresetList::hit (juce::Point<int> p) const
{
    if (juce::Rectangle<int> (getWidth() - 72, 0, 72, top - 2).contains (p)) return { close, 0 };
    for (int i = 0; i < (int) TemasProcessor::presets().size(); ++i) if (factoryArea (i).contains (p)) return { factory, i };
    for (int i = 0; i < rows; ++i)
    {
        if (const auto r = rowArea (yours, i); first + i < own.size() && r.contains (p))
        {
            if (asked == first + i) return p.x >= r.getRight() - 34 ? Hit { no, first + i } : p.x >= r.getRight() - 74 ? Hit { yes, first + i } : Hit {};
            return { p.x >= r.getRight() - 24 ? remove : user, first + i };
        }
    }
    return {};
}

juce::String PresetList::hoverText (juce::Point<int> p) const
{
    const auto h = hit (p);
    switch (h.what)
    {
        case close:   return "CLOSE" + dot + "closes the list";
        case factory: return "PRESET" + dot + TemasProcessor::presets()[(size_t) h.row].name + dot + "sets every knob and all four slots";
        case user:    return "PRESET" + dot + own[h.row].getFileNameWithoutExtension() + dot + "yours: sets every knob and all four slots";
        case remove:  return "DELETE" + dot + own[h.row].getFileNameWithoutExtension() + dot + "moves it to the Trash, after asking";
        case yes:     return "YES" + dot + "moves " + own[h.row].getFileNameWithoutExtension() + " to the Trash";
        case no:      return "NO" + dot + "keeps it";
        case nothing: break;
    }
    return "PRESETS" + dot + "from sad to monster, the clean ones first; a click loads one, the list stays open";
}

void PresetList::mouseDown (const juce::MouseEvent& e)
{
    const auto h = hit (e.getPosition());
    if (h.what == close) { if (onClose) onClose(); return; }
    if (h.what == factory) proc.loadPreset (h.row);
    else if (h.what == user) proc.loadUserPreset (own[h.row]);
    else if (h.what == remove) { asked = h.row; repaint(); return; }
    else if (h.what == yes) { proc.deletePreset (own[h.row]); refresh(); return; }
    asked = -1;
    repaint();
}

void PresetList::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    const int was = first;
    first = juce::jlimit (0, juce::jmax (0, own.size() - rows), first - (w.deltaY > 0 ? 1 : w.deltaY < 0 ? -1 : 0));
    if (first != was) { over = {}; repaint(); }
}

void PresetList::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    g.setColour (juce::Colour (0xff000000)); g.fillRoundedRectangle (r, 7.0f);
    g.setColour (Theme::screen); g.fillRoundedRectangle (r.reduced (1.5f), 6.0f);
    g.setColour (Theme::hot.withAlpha (0.55f)); g.drawRoundedRectangle (r.reduced (1.0f), 6.5f, 1.2f);
    g.setFont (Theme::bold (11.5f));
    g.setColour (Theme::screenDim);
    for (auto [column, name] : { std::pair<Column, const char*> { clean, "CLEAN" }, { distorted, "DISTORTED" }, { yours, "YOURS" } })
        g.drawText (name, rowArea (column, 0).withY (6).withTrimmedLeft (8), juce::Justification::topLeft);
    g.setColour (over.what == close ? Theme::screenHi : Theme::screenText);
    g.drawText ("CLOSE", getWidth() - 62, 5, 48, 16, juce::Justification::centredRight);
    g.setColour (Theme::hot.withAlpha (0.25f)); for (auto c : { distorted, yours }) g.drawVerticalLine (rowArea (c, 0).getX() - (c == yours ? 8 : 2), 8.0f, r.getBottom() - 8.0f);

    const auto loaded = proc.presetName();
    const bool mineLoaded = proc.presetIsUser();
    auto row = [&] (juce::Rectangle<int> a, const juce::String& name, bool on, bool lit)
    {
        if (on) { g.setColour (Theme::hot.withAlpha (0.85f)); g.fillRoundedRectangle (a.toFloat().reduced (0, 1), 3.0f); }
        else if (lit) { g.setColour (Theme::screenRow); g.fillRoundedRectangle (a.toFloat().reduced (0, 1), 3.0f); }
        g.setFont (Theme::bold (14.0f));
        g.setColour (on ? Theme::ink : lit ? Theme::screenHi : Theme::screenText);
        g.drawText (name, a.withTrimmedLeft (8).withTrimmedRight (26), juce::Justification::centredLeft);
    };
    for (int i = 0; i < (int) TemasProcessor::presets().size(); ++i)
        row (factoryArea (i), TemasProcessor::presets()[(size_t) i].name, ! mineLoaded && loaded == TemasProcessor::presets()[(size_t) i].name, over.what == factory && over.row == i);
    if (own.isEmpty())
    {
        g.setFont (Theme::regular (13.5f)); g.setColour (Theme::screenDim);
        g.drawFittedText ("Nothing here yet.\nSAVE keeps the four sounds and every knob\nunder a name of yours.", rowArea (yours, 0).withHeight (rowH * 4).withTrimmedLeft (8), juce::Justification::topLeft, 3);
    }
    for (int i = 0; i < rows && first + i < own.size(); ++i)
    {
        const int k = first + i;
        const auto a = rowArea (yours, i);
        const auto name = own[k].getFileNameWithoutExtension();
        if (asked == k)
        {
            g.setColour (Theme::screenRow); g.fillRoundedRectangle (a.toFloat().reduced (0, 1), 3.0f);
            g.setFont (Theme::bold (13.0f)); g.setColour (Theme::screenHi);
            g.drawText ("Delete " + name + "?", a.withTrimmedLeft (8).withTrimmedRight (80), juce::Justification::centredLeft);
            smallKey (g, a.toFloat().removeFromRight (74.0f).removeFromLeft (38.0f).reduced (0, 2), "YES", over.what == yes);
            smallKey (g, a.toFloat().removeFromRight (33.0f).reduced (0, 2), "NO", over.what == no);
            continue;
        }
        const bool on = mineLoaded && loaded == name;
        row (a, name, on, over.row == k && (over.what == user || over.what == remove));
        const auto x = a.toFloat().removeFromRight (24.0f).getCentre();
        g.setColour (on ? Theme::ink : over.what == remove && over.row == k ? Theme::screenHi : Theme::screenDim);
        g.drawLine (x.x - 3.5f, x.y - 3.5f, x.x + 3.5f, x.y + 3.5f, 1.6f); g.drawLine (x.x - 3.5f, x.y + 3.5f, x.x + 3.5f, x.y - 3.5f, 1.6f);
    }
    if (own.size() > rows)
    {
        const float h = (float) (rowH * rows), part = h * (float) rows / (float) own.size();
        g.setColour (Theme::hot.withAlpha (0.5f));
        g.fillRoundedRectangle (r.getRight() - 6.0f, (float) top + (h - part) * (float) first / (float) (own.size() - rows), 3.0f, part, 1.5f);
    }
}

//==============================================================================
void HelpNotes::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black.withAlpha (0.62f));
    const juce::Rectangle<float> card (220.0f, 100.0f, 760.0f, 560.0f);
    g.setColour (Theme::screen); g.fillRoundedRectangle (card, 10.0f);
    g.setColour (Theme::hot); g.drawRoundedRectangle (card, 10.0f, 1.5f);
    static const std::pair<const char*, const char*> lines[] {
        { "SEARCH", "Turn DEPTH, ANGLE, PRESSURE and HUM. While you turn, the search sound plays; LISTEN keeps it on." },
        { "CLOSER", "Near a sweet spot the crackle thins, the beating slows, the jaw closes and the teeth heat up one by one." },
        { "LOCK", "Hold still on the spot: the jaw bites, the knobs settle, and the sound goes into the first free slot." },
        { "PLAY", "The keys play the selected slot; click A to D to switch, double-click a plug to pull it out. SHUFFLE deals five new sweet spots." },
        { "CONTACT", "A key pushes the jack in, letting go pulls it out. In SIGNAL the locked sound plays, in BUZZ a buzz at the note's pitch." },
        { "SYSTEM", "HI-FI is a small music set and stays clean; GUITAR, PHONES and PA drive an amp. Every speaker loses contact at its own moment; TAIL, RAZOR and VARY shape what is left." },
        { "MODULATION", "STRETCH draws the sound out, DIRT breaks it up, ORBIT moves it around; RATE and SHAPE move all three." },
        { "HAVOC", "Everything goes wrong at once. SLAM rams the plug in, GROWL shakes the sound, SWARM multiplies it, HOWL lets it scream, STARVE takes its power away. The mod wheel opens HAVOC too." },
        { "SAVE", "Keeps the four sounds and every knob under your own name. Click the name on top for the list." },
    };
    float y = card.getY() + 26.0f;
    for (auto [head, text] : lines)
    {
        g.setColour (Theme::screenText); g.setFont (Theme::bold (15.0f));
        g.drawText (head, juce::Rectangle<float> (card.getX() + 28.0f, y, 120.0f, 20.0f), juce::Justification::topLeft);
        g.setColour (Theme::screenHi); g.setFont (Theme::regular (16.0f));
        g.drawFittedText (text, juce::Rectangle<int> ((int) card.getX() + 150, (int) y - 1, 584, 56), juce::Justification::topLeft, 3);
        y += juce::String (head) == "HAVOC" ? 66.0f : 58.0f;
    }
}

//==============================================================================
BoneKeys::BoneKeys (juce::MidiKeyboardState& s) : juce::MidiKeyboardComponent (s, juce::MidiKeyboardComponent::horizontalKeyboard)
{
    for (int c : { (int) whiteNoteColourId, (int) keySeparatorLineColourId, (int) shadowColourId, (int) upDownButtonBackgroundColourId }) setColour (c, juce::Colours::transparentBlack);
    setOctaveForMiddleC (4);          // note 36 reads C2, as on the prototype's keys
    setScrollButtonsVisible (false);
    setKeyWidth (parts::keyWidth);
    setBlackNoteWidthProportion (parts::blackWidth);
    setBlackNoteLengthProportion (parts::blackLength);
    setVelocity (0.8f, true);         // lower on the key = harder, as the prototype
    setTitle ("Keys");
    shift (0);
}

void BoneKeys::shift (int octaves)
{
    if (! canShift (octaves)) return;
    lowest += 12 * octaves;
    setAvailableRange (lowest, lowest + 48);
    setLowestVisibleKey (lowest);
    setKeyPressBaseOctave (lowest / 12);        // A W S E D ... from the first C that is seen, as the prototype
    repaint();
}

void BoneKeys::held (juce::Graphics& g, juce::Rectangle<float> a, bool black, bool isDown)
{
    if (! isDown) { g.setColour (Theme::hot.withAlpha (0.16f)); g.fillRect (a.reduced (1.0f)); return; }      // under the pointer
    const auto r = a.getSmallestIntegerContainer();
    const auto at = r.translated (getX() - (int) parts::keysDown.x, getY() - (int) parts::keysDown.y + (black ? (int) parts::keysDown.h : 0));
    const int px = Skin::pixels (g);
    auto key = piece (skin->set (px).keys, at * px, {}, r.getWidth() * px, r.getHeight() * px);
    {
        // hot from the front edge; the ivory keeps its cracks and the shadows on it
        Map m (key, Map::readWrite);
        for (int y = 0; y < m.height; ++y)
        {
            const float f = ((float) y + 0.5f) / (float) m.height, body = juce::jlimit (0.0f, 1.0f, f / 0.62f), edge = juce::jlimit (0.0f, 1.0f, (f - 0.86f) / 0.10f);
            const float s = body * body * (3.0f - 2.0f * body), e = edge * edge;
            const float times[3] { 1.04f + 0.18f * s + 0.10f * e, 0.84f - 0.45f * s + 0.42f * e, 0.66f - 0.53f * s + 0.30f * e };
            const float glow[3] { 34.0f + 176.0f * f * f, 5.0f + 52.0f * f * f * f + 60.0f * e, 1.0f + 6.0f * f + 14.0f * e };        // a black key gives nothing back: it glows by itself
            auto* d = m.getLinePointer (y);
            for (int x = 0; x < m.width; ++x, d += 4)
            {
                const float bright = 0.0046f * (float) (d[0] + d[1] + d[2]);         // 1 at a black key's lit rim
                const size_t at3[3] { juce::PixelARGB::indexR, juce::PixelARGB::indexG, juce::PixelARGB::indexB };
                for (size_t c = 0; c < 3; ++c)
                {
                    const float v = (float) d[at3[c]];
                    d[at3[c]] = (juce::uint8) juce::jlimit (0, 255, juce::roundToInt (black ? v * 1.2f + glow[c] * (0.30f + 0.70f * juce::jmin (1.0f, bright)) : v * times[c]));
                }
            }
        }
    }
    g.setOpacity (1.0f);
    g.drawImage (key, r.toFloat());
}

void BoneKeys::drawWhiteNote (int note, juce::Graphics& g, juce::Rectangle<float> a, bool isDown, bool isOver, juce::Colour, juce::Colour)
{
    if (isDown || isOver)
    {
        juce::Graphics::ScopedSaveState keep (g);
        for (int n : { note - 1, note + 1 })        // not over the black neighbours
            if (juce::MidiMessage::isMidiNoteBlack (n) && n >= getRangeStart() && n <= getRangeEnd()) g.excludeClipRegion (getRectangleForKey (n).reduced (1.6f, 1.0f).getSmallestIntegerContainer());      // their edges catch the glow
        held (g, a, false, isDown);
    }
    if (note % 12 == 0)
    {
        g.setColour (Theme::ink.withAlpha (0.72f)); g.setFont (Theme::bold (10.5f));
        g.drawText ("C" + juce::String (note / 12 - 1), a.withTrimmedLeft (5.0f).withTrimmedBottom (4.0f), juce::Justification::bottomLeft, false);
    }
}

void BoneKeys::drawBlackNote (int, juce::Graphics& g, juce::Rectangle<float> a, bool isDown, bool isOver, juce::Colour)
{
    if (isDown || isOver) held (g, a, true, isDown);
}

//==============================================================================
TemasEditor::TemasEditor (TemasProcessor& p)
    : AudioProcessorEditor (&p), proc (p), face (p), zones (p),
      pitchSw (p, "pitch", TemasProcessor::pitchNames), systemSw (p, "system", TemasProcessor::systemNames), shapeSw (p, "shape", TemasProcessor::shapeNames),
      screen (p), keys (p.keyboardState), list (p)
{
    setLookAndFeel (&lnf);
    setOpaque (true);
    setWantsKeyboardFocus (true);
    addMouseListener (this, true);

    addAndMakeVisible (face);
    addAndMakeVisible (zones);
    for (const auto& c : TemasProcessor::controls())
    {
        auto k = std::make_unique<Knob>();
        k->c = &c;
        k->slider = std::make_unique<GlideKnob> (proc, c.id, spotOf (c.id).d);
        auto& s = *k->slider;
        s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s.setRotaryParameters (kStart, kEnd, true);
        s.setMouseDragSensitivity (333);   // the prototype: 0.3 of the range per pixel
        s.setTitle (c.name);
        k->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, c.id, s);
        s.setDoubleClickReturnValue (false, 0.0);   // GlideKnob asks the processor at click time
        addAndMakeVisible (s);
        knobs.push_back (std::move (k));
    }
    for (auto* sw : { &pitchSw, &systemSw, &shapeSw }) { sw->setMouseCursor (juce::MouseCursor::PointingHandCursor); addAndMakeVisible (*sw); }
    for (int i = 0; i < 4; ++i) { slotKeys[i] = std::make_unique<SlotKey> (proc, i); addAndMakeVisible (*slotKeys[i]); }

    for (auto* b : { &prevKey, &nextKey, &saveKey, &listenKey, &shuffleKey, &helpKey, &upKey, &downKey }) addAndMakeVisible (*b);
    addAndMakeVisible (screen);
    addAndMakeVisible (keys);
    prevKey.onClick = [this] { screen.cancel(); proc.stepPreset (-1); };
    nextKey.onClick = [this] { screen.cancel(); proc.stepPreset (1); };
    saveKey.onClick = [this] { showList (false); screen.save(); };
    listenKey.onClick = [this] { setPlain (proc, "listen", proc.apvts.getRawParameterValue ("listen")->load() > 0.5f ? 0.0f : 1.0f); sync(); };
    shuffleKey.onClick = [this] { proc.shuffle(); };
    helpKey.onClick = [this] { showList (false); screen.cancel(); help.setVisible (true); help.toFront (false); };
    upKey.onClick = [this] { keys.shift (1); sync(); };
    downKey.onClick = [this] { keys.shift (-1); sync(); };
    screen.onList = [this] { showList (! list.isVisible()); };
    screen.onDone = [this] { backToPanel(); if (list.isVisible()) list.refresh(); };
    list.onClose = [this] { showList (false); };

    lockLamp.setTitle ("LOCK lamp");
    arcLamp.setTitle ("ARC lamp");
    for (auto* c : { &lockLamp, &arcLamp }) addAndMakeVisible (*c);
    addAndMakeVisible (markLink);
    markLink.setTooltip ({});   // the hover line says it
    noticeLine.setStyle ({ Theme::bold (11.5f), Theme::print, Theme::screenText, Theme::screen, Theme::hot.withAlpha (0.45f), 0.8f, 0.0f, 14.0f });
    addChildComponent (noticeLine);   // shows itself only when there is something to say
    addChildComponent (list);
    addChildComponent (help);

    setSize (kW, kH);
    lastArc = proc.engine.arcCount.load();
    lastLock = proc.engine.lockCount.load();
    timerCallback();
    startTimerHz (30);
}

TemasEditor::~TemasEditor() { setLookAndFeel (nullptr); }

GlideKnob* TemasEditor::knobFor (const juce::String& id)
{
    for (auto& k : knobs) if (id == k->c->id) return k->slider.get();
    return nullptr;
}

void TemasEditor::showList (bool on)
{
    if (on) screen.cancel();
    list.setVisible (on);
    if (on) list.toFront (false);
    if (screen.listOpen != on) { screen.listOpen = on; screen.repaint(); }
}

void TemasEditor::backToPanel() { if (isShowing()) grabKeyboardFocus(); }

bool TemasEditor::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
    {
        if (help.isVisible()) { help.setVisible (false); return true; }
        if (screen.asking()) { screen.cancel(); return true; }
        if (list.isVisible()) { showList (false); return true; }
    }
    if (key == juce::KeyPress::returnKey && screen.mode() == PresetScreen::Mode::replace) { screen.save(); return true; }
    return proc.undoKey (key);
}

void TemasEditor::mouseDown (const juce::MouseEvent& e)
{
    auto* c = e.originalComponent;
    if (screen.asking() && c != &screen && ! screen.isParentOf (c) && c != &saveKey) screen.cancel();
    if (c == &keys || keys.isParentOf (c)) return;   // the keys keep the focus: A W S E D ... play
    if (screen.asking()) return;
    svl::takeFocusOnClick (*this, e);
}

juce::Rectangle<float> TemasEditor::markArea() { return { 1150.0f, 797.0f, 26.0f, 18.0f }; }

float TemasEditor::scaleHalf (const parts::Spot& s)
{
    if (s.d >= 84) return s.d == 144 ? 92.0f : 54.0f;
    float half = s.y < 456 ? juce::jmin (37.0f, (float) s.x - parts::face.x - parts::face.w - 3.0f) : 37.0f;     // less beside the head, and where the next knob is close
    for (const auto& k : parts::knobs) if (k.y == s.y && k.x != s.x) half = juce::jmin (half, (float) std::abs (k.x - s.x) * 0.5f - 4.0f);
    return half;
}

void TemasEditor::resized()
{
    face.setBounds (whole (parts::face));
    zones.setBounds (whole (parts::zones));
    for (auto& k : knobs)
    {
        const auto& s = spotOf (k->c->id);
        const int size = s.d + 6;
        k->slider->setBounds (s.x - size / 2, s.y - size / 2, size, size);
    }
    for (const auto& s : parts::switches)
    {
        auto& sw = juce::String (s.id) == "pitch" ? pitchSw : juce::String (s.id) == "system" ? systemSw : shapeSw;
        sw.setBounds (s.x - 18, s.y - 30, 92, 60);
    }
    for (int i = 0; i < 4; ++i) slotKeys[i]->setBounds (whole (parts::slots[i]));
    for (auto* b : { &prevKey, &nextKey, &saveKey, &listenKey, &shuffleKey, &helpKey, &upKey, &downKey }) b->place();
    screen.setBounds (whole (parts::screen));
    keys.setBounds (whole (parts::keys));
    lockLamp.setBounds (parts::lockLamp.x - 16, parts::lockLamp.y - 17, 74, 34);
    arcLamp.setBounds (parts::arcLamp.x - 16, parts::arcLamp.y - 17, 66, 34);
    markLink.setBounds (markArea().toNearestInt());
    noticeLine.setBounds (565, 796, 570, 20);   // right of the longest hover line, left of the icon
    list.setBounds (330, 60, 540, 340);
    help.setBounds (getLocalBounds());
}

void TemasEditor::paint (juce::Graphics& g)
{
    Skin::region (g, skin->set (g).base, g.getClipBounds().getIntersection (getLocalBounds()), {});
    skin->beside (g, face.browPose());

    // lamps
    skin->lamp (g, parts::lockLit, lockLit * 0.66f, face.browPose());
    skin->lamp (g, parts::arcLit, arcLit * 0.66f, face.browPose());
    g.setColour (Theme::print);
    g.setFont (Theme::bold (13.0f));
    g.drawText ("LOCK", parts::lockLamp.x + 19, parts::lockLamp.y - 8, 44, 16, juce::Justification::centredLeft);
    g.drawText ("ARC", parts::arcLamp.x + 19, parts::arcLamp.y - 8, 40, 16, juce::Justification::centredLeft);

    // the print: sections
    for (const auto& s : sections)
    {
        const auto f = Theme::bold (14.0f);
        g.setColour (Theme::print); g.setFont (f);
        g.drawText (s.name, s.x, s.y - 8, 160, 16, juce::Justification::centredLeft);
        if (s.right > 0) { g.setColour (Theme::print.withAlpha (0.22f)); const float x = (float) s.x + textWidth (f, s.name) + 10.0f; g.fillRect (x, (float) s.y, (float) s.right - x, 1.0f); }
    }
    // the print: a scale round every knob, its ends and its name
    const auto clip = g.getClipBounds();
    for (const auto& c : TemasProcessor::controls())
    {
        const auto& s = spotOf (c.id);
        const float cx = (float) s.x, cy = (float) s.y, D = (float) s.d;
        const bool big = s.d >= 84, havoc = s.d == 144;
        if (! clip.intersects (juce::Rectangle<int> (s.x, s.y, 0, 0).expanded (s.d / 2 + 36, s.d / 2 + 46))) continue;
        const float r0 = D * 0.5f + (havoc ? 6.0f : 4.0f), len = big ? 6.0f : 4.0f;
        for (int i = 0; i <= 10; ++i)
        {
            const float a = kStart + (kEnd - kStart) * (float) i / 10.0f, l = i % 5 == 0 ? len + 2.0f : len;
            g.setColour (havoc ? Theme::hot.interpolatedWith (Theme::print, 1.0f - (float) i / 10.0f).withAlpha (0.55f + 0.045f * (float) i) : Theme::print.withAlpha (i % 5 == 0 ? 0.75f : 0.38f));
            g.drawLine (cx + std::sin (a) * r0, cy - std::cos (a) * r0, cx + std::sin (a) * (r0 + l), cy - std::cos (a) * (r0 + l), havoc ? 2.0f : big ? 1.5f : 1.2f);
        }
        const float half = scaleHalf (s), ly = cy + (havoc ? 65.0f : big ? 40.0f : 28.0f);
        g.setColour (Theme::printMuted);
        g.setFont (Theme::bold (havoc ? 12.0f : 10.0f));
        g.drawText (c.lo, juce::Rectangle<float> (cx - half, ly, half, 12), juce::Justification::centredLeft);
        g.drawText (c.hi, juce::Rectangle<float> (cx, ly, half, 12), juce::Justification::centredRight);
        g.setColour (Theme::print);
        g.setFont (Theme::bold (havoc ? 26.0f : big ? 14.0f : 12.5f));
        g.drawText (c.name, juce::Rectangle<float> (cx - 70, cy + (havoc ? 75.0f : big ? 54.0f : 40.0f), 140, havoc ? 28.0f : 16.0f), juce::Justification::centred);
    }
    for (const auto& s : parts::switches)
    {
        g.setColour (Theme::print); g.setFont (Theme::bold (12.5f));
        g.drawText (juce::String (s.id).toUpperCase(), s.x - 40 + (juce::String (s.id) == "system" ? 6 : 0), s.y + 40, 80, 16, juce::Justification::centred);
    }

    // the bottom strip: the hover line on the left, the icon on the right
    g.setColour (Theme::print.withAlpha (0.9f));
    g.setFont (Theme::regular (13.0f));
    g.drawText (hoverLine, 26, 796, 1100, 20, juce::Justification::centredLeft);
    g.setOpacity (0.9f);
    g.drawImage (skin->mark, markArea(), juce::RectanglePlacement::centred);
    g.setOpacity (1.0f);
}

void TemasEditor::sync()
{
    for (auto& s : slotKeys) s->tick();
    for (auto* sw : { &pitchSw, &systemSw, &shapeSw }) sw->tick();
    listenKey.setToggleState (proc.apvts.getRawParameterValue ("listen")->load() > 0.5f, juce::dontSendNotification);
    upKey.setEnabled (keys.canShift (1));
    downKey.setEnabled (keys.canShift (-1));
    screen.tick();
}

juce::String TemasEditor::hoverAt (juce::Point<int> at)
{
    auto* c = getComponentAt (at);
    if (c == nullptr || c == this || c == &help) return {};
    for (auto& k : knobs)
        if (c == k->slider.get())
            return juce::String (k->c->name) + dot + k->c->what + dot + juce::String (juce::roundToInt (k->slider->getValue()));
    for (auto* sw : { &pitchSw, &systemSw, &shapeSw })
        if (c == sw)
        {
            static const std::map<juce::String, const char*> what {
                { "pitch", "the buzz follows the key, or the 50 / 60 Hz mains" },
                { "system", "what the plug feeds: a guitar amp, headphones, a PA of five, or HI-FI, the small music set that stays clean" },
                { "shape", "the shape of the movement" } };
            return sw->id.toUpperCase() + dot + what.at (sw->id) + dot + (sw->id == "pitch" ? TemasProcessor::pitchNames : sw->id == "system" ? TemasProcessor::systemNames : TemasProcessor::shapeNames)[sw->value()];
        }
    for (int i = 0; i < 4; ++i)
        if (c == slotKeys[i].get())
            return "SLOT " + TemasProcessor::slotNames[i] + dot + (proc.slotFull (i) ? "the keys play the selected slot; double-click the plug to pull it out" : "a locked sound goes into the first free slot")
                   + dot + (proc.slotFull (i) ? proc.slotName (i) : juce::String ("empty")) + (i == proc.selectedSlot() ? ", selected" : "");
    if (c == &listenKey)  return "LISTEN" + dot + "keeps the search sound on" + dot + (listenKey.getToggleState() ? "on" : "off");
    if (c == &shuffleKey) return "SHUFFLE" + dot + "deals five new sweet spots";
    if (c == &prevKey)    return "PREVIOUS" + dot + "loads the preset before this one";
    if (c == &nextKey)    return "NEXT" + dot + "loads the next preset";
    if (c == &saveKey)    return "SAVE" + dot + "keeps the four sounds and every knob under a name of yours";
    if (c == &screen || screen.isParentOf (c))
        return screen.mode() == PresetScreen::Mode::typing ? "NAME" + dot + "type it, Enter saves, Esc leaves it" : "PRESET" + dot + (proc.presetName().isEmpty() ? juce::String ("none loaded") : proc.presetName() + (proc.edited() ? " (edited)" : "")) + dot + "click for the list";
    if (c == &list) return list.hoverText (list.getLocalPoint (this, at));
    if (c == &zones) return "CONTACT ZONES" + dot + "where CONTACT puts the plug; dots are the notes";
    if (c == &face)
    {
        switch (face.partAt (at))
        {
            case Face::readout:   return "DISPLAY" + dot + face.status() + dot + "spots found, system, slot";
            case Face::scope:     return "SCOPE" + dot + "the sound going out; the jaw opens with it";
            case Face::lockMeter: return "TEETH" + dot + "heat up one by one as you get closer to a sweet spot";
            case Face::brows:     return "FACE" + dot + "gentle at TAME, cheerful while it plays, furious at SAVAGE" + dot + face.temper();
            case Face::speakers:  return "EYES" + dot + "every open eye is a speaker of the system, the light is its level";
            case Face::neck:      return "CABLES" + dot + "a plug in every slot that holds a sound";
        }
        return {};
    }
    if (c == &upKey)   return "OCTAVE UP" + dot + "moves the keys an octave up";
    if (c == &downKey) return "OCTAVE DOWN" + dot + "moves the keys an octave down";
    if (c == &keys || keys.isParentOf (c)) return "KEYS" + dot + "play the selected slot; A W S E D ... on the computer keyboard";
    if (c == &lockLamp) return "LOCK" + dot + "lights when a sweet spot is locked";
    if (c == &arcLamp)  return "ARC" + dot + "flashes at every contact spark";
    if (c == &helpKey)  return "?" + dot + "what everything here does";
    if (c == &markLink) return "SUBVERSELAB" + dot + "opens the manual";
    return {};
}

void TemasEditor::timerCallback()
{
    for (auto& k : knobs) k->slider->tick (isShowing());
    if (auto* h = knobFor ("havoc")) h->setHeat (face.havoc());
    const auto mouse = isShowing() ? getMouseXYRelative().toFloat() : juce::Point<float> (600.0f, 420.0f);
    const int brows = face.browPose();
    face.tick (mouse);
    if (face.browPose() != brows) repaint (whole (parts::beside));
    zones.tick();
    sync();

    const double now = juce::Time::getMillisecondCounterHiRes();
    if (const int a = proc.engine.arcCount.load(); a != lastArc) { lastArc = a; arcT = now; }
    if (const int l = proc.engine.lockCount.load(); l != lastLock) { lastLock = l; lockT = now; }
    const float lockWant = proc.engine.uiLocked.load() || now - lockT < 400.0 ? 1.0f : 0.0f, arcWant = now - arcT < 70.0 ? 1.0f : 0.0f;
    if (std::abs (lockWant - lockLit) > 0.01f) { lockLit += (lockWant - lockLit) * 0.7f; repaint (parts::lockLamp.x - 30, 4, 60, 58); }
    if (std::abs (arcWant - arcLit) > 0.01f) { arcLit = arcWant > arcLit ? 1.0f : arcLit * 0.4f; repaint (parts::arcLamp.x - 30, 4, 60, 58); }

    if (isShowing())
    {
        // While a control is held the line stays on it, wherever the pointer has gone.
        auto line = hoverLine;
        if (! isMouseButtonDown (true)) line = isMouseOver (true) ? hoverAt (getMouseXYRelative()) : juce::String();
        else line = hoverAt (getLocalPoint (nullptr, juce::Desktop::getInstance().getMainMouseSource().getLastMouseDownPosition()).roundToInt());
        if (line != hoverLine) { hoverLine = line; repaint (16, 794, 1126, 24); }
    }
}
