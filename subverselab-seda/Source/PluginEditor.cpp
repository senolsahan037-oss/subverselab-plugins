#include "PluginEditor.h"
#include "ParamText.h"

using namespace sedaui;

namespace
{
using Pt = juce::Point<float>;
constexpr float kPi = juce::MathConstants<float>::pi;
const juce::Colour kInk { 0xff020202 }, kCream { 0xfff0e6d0 }, kPrint { 0xffc2bdb3 }, kRed { 0xffa3121c };   // kPrint: the cream lettering on the enamel as the light in the picture shows it (SOURCE, ECHO, LISTEN)
juce::Colour inkAt (float y) { return y > layout::kPlateBottom ? kPrint : kInk; }
const layout::Part* findPart (const juce::String& id) { for (auto& p : layout::kParts) if (id == p.id) return &p; jassertfalse; return nullptr; }
juce::Rectangle<float> areaOf (const layout::Part& p) { return { (float) p.x, (float) p.y, (float) p.w, (float) p.h }; }
juce::Rectangle<float> lampCell (int i) { const float x = layout::kWinX0 + 26.0f + (float) i * (layout::kWinX1 - layout::kWinX0 - 52.0f) / (float) (layout::kNumLamps - 1); return { x - 10.0f, layout::kWinY0 + 10.0f, 20.0f, layout::kWinY1 - layout::kWinY0 - 20.0f }; }
const juce::Rectangle<float> kTimeArea { 900.0f, 161.0f, 366.0f, 24.0f }, kStagesArea { 1400.0f, 161.0f, 132.0f, 22.0f }, kHoverArea { 56.0f, 794.0f, 1040.0f, 24.0f }, kListenLine { 1352.0f, 736.0f, 190.0f, 22.0f }, kMonoArea { 1400.0f, 382.0f, 120.0f, 20.0f };

/** Text anchored 'l', 'm' or 'r' on x, vertically centred on y, `track` px between the letters. It is made the way the lettering on the plate picture came about: two dots to a unit,
    the edge of a letter mixed with what is under it in linear light. Mixed as JUCE does it, a dark name comes out a fifth heavier than the printed ones beside it (measured, V2_ENGINE.md),
    and text drawn by the system differs between macOS and Windows. */
void silk (juce::Graphics& g, const juce::String& s, juce::Font f, float x, float y, char h, float track, juce::Colour c, juce::Point<int> at = {})   // at: where the component that paints sits on the panel
{
    if (track > 0.0f) f = f.withExtraKerningFactor (track / f.getHeight());
    const float w = juce::GlyphArrangement::getStringWidth (f, s) - track;
    juce::GlyphArrangement ga; ga.addLineOfText (f, s, h == 'l' ? x : h == 'm' ? x - w * 0.5f : x - w, y - f.getHeight() * 0.5f + f.getAscent());
    juce::Path p; ga.createPath (p);
    if (p.isEmpty()) return;
    const auto b = p.getBounds().getSmallestIntegerContainer().expanded (1);
    const int W = 2 * b.getWidth(), H = 2 * b.getHeight();
    juce::Image cover (juce::Image::SingleChannel, W, H, true, juce::SoftwareImageType());
    {
        juce::Graphics cg (cover); cg.setColour (juce::Colours::white);
        cg.fillPath (p, juce::AffineTransform::translation ((float) -b.getX(), (float) -b.getY()).scaled (2.0f));
    }
    std::vector<float> dots ((size_t) (W * H), 0.0f);   // ink on each dot, 0 .. 1
    {
        const float e = 1.0f / 2.2f; const bool dark = c.getPerceivedBrightness() < 0.5f;   // light letters on a dark ground or dark ones on a light ground
        const juce::Image::BitmapData in (cover, juce::Image::BitmapData::readOnly);
        for (int j = 1; j < H - 1; ++j)
            for (int i = 1; i < W - 1; ++i)
            {
                auto row = [&] (int n) { const auto* q = in.getPixelPointer (i, n); return 0.1065f * (float) (q[-in.pixelStride] + q[in.pixelStride]) + 0.787f * (float) q[0]; };   // the softness of the picture
                if (const float a = juce::jmin (1.0f, (0.1065f * (row (j - 1) + row (j + 1)) + 0.787f * row (j)) / 255.0f); a > 0.002f)
                    dots[(size_t) (j * W + i)] = dark ? 1.0f - std::pow (1.0f - a, e) : std::pow (a, e);
            }
    }
    // onto the pixels of the display: the mean of the dots under each. Left to the system, a small picture with alpha comes out paler and softer than the plate beside it (60 and 75 % on a 1x display)
    const float k = juce::jmin (2.0f, g.getInternalContext().getPhysicalPixelScaleFactor()), d = 2.0f / k;
    const auto place = (b + at).toFloat();
    const int X = (int) std::floor (place.getX() * k), Y = (int) std::floor (place.getY() * k);
    juce::Image ink (juce::Image::ARGB, (int) std::ceil (place.getRight() * k) - X, (int) std::ceil (place.getBottom() * k) - Y, true, juce::SoftwareImageType());
    {
        juce::Image::BitmapData out (ink, juce::Image::BitmapData::writeOnly);
        for (int y2 = 0; y2 < ink.getHeight(); ++y2)
            for (int x2 = 0; x2 < ink.getWidth(); ++x2)
            {
                const float u = (float) (X + x2) * d - 2.0f * place.getX(), v = (float) (Y + y2) * d - 2.0f * place.getY();
                float sum = 0.0f;
                for (int j = juce::jmax (0, (int) v); j < juce::jmin (H, (int) std::ceil (v + d)); ++j)
                    for (int i = juce::jmax (0, (int) u); i < juce::jmin (W, (int) std::ceil (u + d)); ++i)
                        sum += dots[(size_t) (j * W + i)] * (juce::jmin (u + d, (float) i + 1.0f) - juce::jmax (u, (float) i)) * (juce::jmin (v + d, (float) j + 1.0f) - juce::jmax (v, (float) j));
                if (sum > 0.0f) out.setPixelColour (x2, y2, c.withMultipliedAlpha (juce::jmin (1.0f, sum / (d * d))));
            }
    }
    g.setOpacity (1.0f);
    g.setImageResamplingQuality (k < 2.0f ? juce::Graphics::lowResamplingQuality : juce::Graphics::highResamplingQuality);   // pixel on pixel
    g.drawImageTransformed (ink, juce::AffineTransform::scale (1.0f / k).translated ((float) X / k - (float) at.x, (float) Y / k - (float) at.y));
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
}

/** The SubverseLab icon in one colour, made on the pixels of the display: the mean of the mark's dots under each, mixed with the enamel in linear light as the approved picture has it. The system
    reduces a mask without smoothing when it draws into a window (into a picture in memory it does smooth): the lines were ragged and at SIZE 75 on a 1x display the cross inside was gone. */
void stamp (juce::Graphics& g, const juce::Image& mark, juce::Rectangle<float> place, juce::Colour c)
{
    if (mark.isNull()) return;
    const float k = g.getInternalContext().getPhysicalPixelScaleFactor();
    const auto p = place * k; const auto out = p.getSmallestIntegerContainer();
    const float dx = (float) mark.getWidth() / p.getWidth(), dy = (float) mark.getHeight() / p.getHeight();   // dots to a pixel
    juce::Image ink (juce::Image::ARGB, out.getWidth(), out.getHeight(), true, juce::SoftwareImageType());
    {
        const juce::Image::BitmapData in (mark, juce::Image::BitmapData::readOnly); juce::Image::BitmapData to (ink, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < out.getHeight(); ++y)
            for (int x = 0; x < out.getWidth(); ++x)
            {
                const float u = ((float) (out.getX() + x) - p.getX()) * dx, v = ((float) (out.getY() + y) - p.getY()) * dy;
                float sum = 0.0f;
                for (int j = juce::jmax (0, (int) v); j < juce::jmin (mark.getHeight(), (int) std::ceil (v + dy)); ++j)
                    for (int i = juce::jmax (0, (int) u); i < juce::jmin (mark.getWidth(), (int) std::ceil (u + dx)); ++i)
                        sum += (float) in.getPixelColour (i, j).getAlpha() * (juce::jmin (u + dx, (float) i + 1.0f) - juce::jmax (u, (float) i)) * (juce::jmin (v + dy, (float) j + 1.0f) - juce::jmax (v, (float) j));
                if (sum > 0.0f) to.setPixelColour (x, y, c.withAlpha (std::pow (juce::jmin (1.0f, sum / (255.0f * dx * dy)), 1.0f / 2.2f)));
            }
    }
    g.setOpacity (1.0f);
    g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);   // pixel on pixel
    g.drawImageTransformed (ink, juce::AffineTransform::scale (1.0f / k).translated ((float) out.getX() / k, (float) out.getY() / k));
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
}

struct Hint { const char *id, *text, *off; };   // off: shown instead while the control does nothing
const Hint kHints[] = {
    { "level", "HOW HARD THE SIGNAL DRIVES THE CHIPS; 5 IS NEUTRAL", "ONLY IN CIRCUIT 2.0" },
    { "mix", "DRY AGAINST REPEATS", "VIBRATO IS ALWAYS FULLY WET" },
    { "feedback", "HOW MANY REPEATS; OVER 100 % THEY BUILD UP ON THEIR OWN", "" },
    { "time", "THE GAP BETWEEN REPEATS; LONGER TIMES SOUND DARKER", "SET BY NOTE WHILE SYNC IS ON" },
    { "depth", "HOW FAR THE PITCH SWAYS", "" },
    { "tone", "LEFT DARKENS EVERY REPEAT A LITTLE MORE, RIGHT THINS IT", "" },
    { "comp", "THE NOISE REDUCTION AROUND THE CHIPS; IT MAKES THE REPEATS BREATHE", "ONLY IN ECHO MODE" },
    { "wetHp", "TAKES THE LOW END OUT OF THE REPEATS", "NEEDS LISTEN IN CIRCUIT 1.0" },
    { "runaway", "GIVE IT A SOUND AND THE LOOP FEEDS ITSELF; THE NAME TURNS RED PAST THE EDGE", "" },
    { "chaos", "THE CLOCK WANDERS; PAST HALF WAY IT JUMPS IN PITCH ON THE BEAT", "" },
    { "note", "THE GAP AS A NOTE VALUE", "TURN IT TO SWITCH SYNC ON" },
    { "rate", "SPEED OF THE SWAY", "" },
    { "width", "HOLDS THE RIGHT SIDE BACK A LITTLE", "ONLY WITH STEREO ON WIDE" },
    { "duck", "TURNS THE REPEATS DOWN WHILE YOU PLAY OR SING", "NEEDS LISTEN" },
    { "throw", "LIFTS THE REPEATS AT THE END OF A PHRASE", "NEEDS LISTEN" },
    { "mode", "ECHO, OR THE SAME CHIPS WITH A FEW MILLISECONDS OF DELAY", "ONLY IN CIRCUIT 2.0" },
    { "source", "SETS THE KNOBS FOR A VOICE, DRUMS, BASS OR KEYS", "NEEDS LISTEN" },
    { "sync", "LOCKS THE GAP TO THE TEMPO OF THE SONG", "ONLY IN ECHO MODE" },
    { "noteAuto", "PICKS THE NOTE FROM HOW BUSY THE PLAYING IS", "NEEDS SYNC AND LISTEN" },
    { "age", "NEW: TWO CHIPS. OLD: ONE WORN CHIP, DARKER AND NOISIER", "" },
    { "shape", "SHAPE OF THE SWAY", "" },
    { "stereo", "ONE SIDE, TWO SIDES, OR REPEATS THAT CROSS OVER", "THIS TRACK IS MONO" },
    { "bypass", "ECHO IN OR OUT", "" },
    { "listen", "THE ECHO MAKES ROOM FOR THE PHRASE AND ANSWERS AT ITS END", "" },
    { "circuit", "2.0: THE NEW CIRCUIT. 1.0: THE SOUND OF YOUR OLDER SESSIONS", "" } };
const Hint* hintOf (const juce::String& id) { for (auto& h : kHints) if (id == h.id) return &h; return nullptr; }

struct Card { float x, y, w, h; const char *title, *text; };   // each card covers its section whole: no half letter shows between two of them, and none reaches the icon (1492, 772)
const Card kCards[] = {
    { 66, 206, 524, 214, "ECHO", "LEVEL drives the chips: the lamp shows when they start to distort. FEEDBACK sets the number of repeats, MIX how loud they are." },
    { 614, 206, 328, 214, "TIME", "Milliseconds, or note values with SYNC on. NOTE picks the value; AUTO lets the playing pick it. Longer times add chips and get darker." },
    { 966, 206, 568, 214, "MODE AND STEREO", "CHORUS, VIBRATO and FLANGE run the same chips at a few milliseconds; TIME then sweeps that short range. DEPTH, RATE and SHAPE move the pitch." },
    { 66, 440, 448, 152, "COLOUR", "TONE and WET HP shape every repeat. COMPANDER is the noise reduction that makes the echo breathe. AGE OLD is a single worn chip." },
    { 536, 440, 380, 152, "LOSING CONTROL", "RUNAWAY pushes the loop until it feeds itself. CHAOS bends the clock, then throws it around on the beat." },
    { 938, 440, 596, 152, "KNOBS", "Shift-drag for fine moves. Double-click a knob to return it to the loaded setting, double-click its name to type a value. Cmd+Z takes a move back." },
    { 66, 628, 510, 146, "DELAY LINE", "The lamps are the inside of the echo: each sound enters on the left and leaves on the right one repeat later." },
    { 600, 628, 524, 146, "LISTEN", "The repeats step back while you play and come forward when a phrase ends. SOURCE loads a starting point for a voice, drums, bass or keys." },
    { 1148, 628, 334, 146, "CIRCUIT", "Sessions made with 1.0 open on circuit 1.0 and sound as they did. Click CIRCUIT to hear them through the new one." } };

juce::String msText (float ms) { return (ms >= 99.95f ? juce::String (juce::roundToInt (ms)) : seda::ptext::fixed (ms, 1)) + " MS"; }
} // namespace

//==============================================================================
namespace sedaui
{
PanelPictures::PanelPictures()
    : plate (juce::ImageFileFormat::loadFrom (BinaryData::panel_plate_jpg, (size_t) BinaryData::panel_plate_jpgSize)),
      parts (juce::ImageFileFormat::loadFrom (BinaryData::panel_parts_jpg, (size_t) BinaryData::panel_parts_jpgSize)) {}

namespace
{
struct Taps { int first = 0; std::vector<float> w; };

/** Which source dots make the pixels from .. to - 1, and how much of each: Lanczos over three lobes, d dots to a pixel. */
std::vector<Taps> tapsFor (int from, int to, double d, int size)
{
    std::vector<Taps> all ((size_t) (to - from));
    for (int o = from; o < to; ++o)
    {
        auto& t = all[(size_t) (o - from)];
        const double c = ((double) o + 0.5) * d;
        t.first = juce::jlimit (0, size - 1, (int) (c - 3.0 * d + 0.5));
        const int end = juce::jlimit (t.first + 1, size, (int) (c + 3.0 * d + 0.5));
        double sum = 0.0;
        for (int i = t.first; i < end; ++i)
        {
            const double u = juce::MathConstants<double>::pi * ((double) i + 0.5 - c) / d;
            const double w = std::abs (u) < 1.0e-9 ? 1.0 : std::abs (u) >= 3.0 * juce::MathConstants<double>::pi ? 0.0 : 3.0 * std::sin (u) * std::sin (u / 3.0) / (u * u);
            t.w.push_back ((float) w); sum += w;
        }
        for (auto& w : t.w) w = (float) (w / sum);
    }
    return all;
}

template <int stride> void addRun (float* to, const juce::uint8* from, int count, float w)
{
    for (int i = 0; i < count; ++i) for (int c = 0; c < 3; ++c) to[3 * i + c] += w * (float) from[stride * i + c];
}

/** The pixels `out` of the panel with d plate dots to a pixel, while the picture at `at` in the sheet lies on the plate at `cell` (both in dots; an empty cell: the bare plate). */
juce::Image reduced (const juce::Image& plate, const juce::Image& sheet, juce::Rectangle<int> cell, juce::Point<int> at, juce::Rectangle<int> out, double d)
{
    const auto cols = tapsFor (out.getX(), out.getRight(), d, plate.getWidth()), rows = tapsFor (out.getY(), out.getBottom(), d, plate.getHeight());
    const int x0 = cols.front().first, x1 = cols.back().first + (int) cols.back().w.size();
    const int cx0 = juce::jlimit (x0, x1, cell.getX()), cx1 = juce::jlimit (x0, x1, cell.getRight());
    juce::Image image (juce::Image::RGB, out.getWidth(), out.getHeight(), false);
    const juce::Image::BitmapData under (plate, juce::Image::BitmapData::readOnly), part (sheet, juce::Image::BitmapData::readOnly);
    juce::Image::BitmapData to (image, juce::Image::BitmapData::writeOnly);
    std::vector<float> line ((size_t) (3 * (x1 - x0)));
    auto add = [&] (const juce::Image::BitmapData& src, int sx, int sy, int first, int end, float w)
    {
        if (end <= first) return;
        auto* t = line.data() + 3 * (first - x0); const auto* p = src.getPixelPointer (sx, sy);
        if (src.pixelStride == 4) addRun<4> (t, p, end - first, w); else addRun<3> (t, p, end - first, w);
    };
    for (int j = 0; j < out.getHeight(); ++j)
    {
        std::fill (line.begin(), line.end(), 0.0f);
        const auto& r = rows[(size_t) j];
        for (int n = 0; n < (int) r.w.size(); ++n)
        {
            const int y = r.first + n; const float w = r.w[(size_t) n];
            if (y < cell.getY() || y >= cell.getBottom()) { add (under, x0, y, x0, x1, w); continue; }
            add (under, x0, y, x0, cx0, w);
            add (part, at.x + cx0 - cell.getX(), at.y + y - cell.getY(), cx0, cx1, w);
            if (cx1 < x1) add (under, cx1, y, cx1, x1, w);
        }
        for (int i = 0; i < out.getWidth(); ++i)
        {
            const auto& c = cols[(size_t) i]; const float* s = line.data() + 3 * (c.first - x0);
            float v[3] {};
            for (const float w : c.w) { v[0] += w * s[0]; v[1] += w * s[1]; v[2] += w * s[2]; s += 3; }
            auto* o = to.getPixelPointer (i, j);
            for (int n = 0; n < 3; ++n) o[n] = (juce::uint8) juce::jlimit (0, 255, (int) (v[n] + 0.5f));
            if (to.pixelStride == 4) o[juce::PixelARGB::indexA] = 255;   // the system keeps an RGB picture with an alpha byte
        }
    }
    return image;
}
} // namespace

PanelPictures::Fitted::Fitted (const PanelPictures& source, float dotsPerUnit) : k (dotsPerUnit), from (source)
{
    const juce::Rectangle<int> all { juce::jmax (1, (int) std::ceil ((float) layout::kW * k - 0.01f)), juce::jmax (1, (int) std::ceil ((float) layout::kH * k - 0.01f)) };
    plate.image = reduced (from.plate, from.parts, {}, {}, all, 2.0 / (double) k);
}

void PanelPictures::Fitted::put (juce::Graphics& g, const Picture& p, float alpha) const
{
    g.setOpacity (alpha);
    g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);   // pixel on pixel
    g.drawImageTransformed (p.image, juce::AffineTransform::scale (1.0f / k).translated ((float) p.x / k, (float) p.y / k));
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
}

void PanelPictures::Fitted::drawPart (juce::Graphics& g, juce::Rectangle<int> place, juce::Point<int> inSheet, float alpha)
{
    auto& p = made[inSheet.y * 4096 + inSheet.x];   // the sheet is 3200 dots wide
    if (! p.image.isValid())
    {   // the pixels whose middle lies on the part
        auto edge = [this] (int units) { return (int) std::ceil ((float) units * k - 0.5f); };
        p.x = edge (place.getX()); p.y = edge (place.getY());
        const juce::Rectangle<int> out { p.x, p.y, juce::jmax (1, edge (place.getRight()) - p.x), juce::jmax (1, edge (place.getBottom()) - p.y) };
        p.image = reduced (from.plate, from.parts, { 2 * place.getX(), 2 * place.getY(), 2 * place.getWidth(), 2 * place.getHeight() }, inSheet, out, 2.0 / (double) k);
    }
    put (g, p, alpha);
}

std::shared_ptr<PanelPictures::Fitted> PanelPictures::fitted (float dotsPerUnit)
{
    sizes.erase (std::remove_if (sizes.begin(), sizes.end(), [] (auto& s) { return s.expired(); }), sizes.end());
    for (auto& s : sizes) if (auto p = s.lock(); p != nullptr && std::abs (p->k - dotsPerUnit) < 1.0e-4f) return p;
    auto p = std::make_shared<Fitted> (*this, dotsPerUnit);
    sizes.push_back (p);
    return p;
}

SedaLookAndFeel::SedaLookAndFeel()
{
    setDefaultSansSerifTypeface (faces->oswald);   // menus too: nothing on the panel asks the system for a font
    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff1a0b0e));
    setColour (juce::PopupMenu::textColourId, kCream);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xff6a1820));
    setColour (juce::PopupMenu::highlightedTextColourId, kCream);
}

void KnobSlider::mouseDown (const juce::MouseEvent& e)
{
    swallow = false;
    const auto m = e.mods;
    if (! m.isPopupMenu() && (m.isAltDown() || m.isCommandDown())) { swallow = true; if (onDoubleClick) onDoubleClick(); return; }
    setMouseDragSensitivity (m.isShiftDown() ? 1250 : 250);
    if (onHold) onHold (true);
    juce::Slider::mouseDown (e);
}
void KnobSlider::mouseDrag (const juce::MouseEvent& e) { if (! swallow) juce::Slider::mouseDrag (e); }
void KnobSlider::mouseUp (const juce::MouseEvent& e)
{
    if (swallow) { swallow = false; return; }
    juce::Slider::mouseUp (e);
    if (onHold) onHold (false);
}

//==============================================================================
ValueBox::ValueBox (juce::AudioProcessorValueTreeState& a, const juce::String& paramId, std::function<juce::String()> t) : apvts (a), id (paramId), textFn (std::move (t)) {}
void ValueBox::resized() { if (field != nullptr) field->setBounds (getLocalBounds()); }

void ValueBox::beginEdit()
{
    if (isEditing()) return;
    const auto f = Theme::oswaldEm ((float) getHeight() * 0.62f);
    if (field == nullptr)
    {
        field = std::make_unique<juce::TextEditor>();
        field->setMultiLine (false); field->setReturnKeyStartsNewLine (false); field->setScrollbarsShown (false);
        field->setJustification (juce::Justification::centred); field->setInputRestrictions (18); field->setSelectAllWhenFocused (true);
        field->setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff120a0b));
        field->setColour (juce::TextEditor::textColourId, juce::Colour (0xffff6a55));
        field->setColour (juce::TextEditor::highlightColourId, juce::Colour (0xff6a1820));
        field->setColour (juce::TextEditor::highlightedTextColourId, kCream);
        field->setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
        field->setColour (juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
        field->setColour (juce::CaretComponent::caretColourId, juce::Colour (0xffff6a55));
        field->onReturnKey = [this] { endEdit (true); };
        field->onEscapeKey = [this] { endEdit (false); };
        field->onFocusLost = [this] { endEdit (false); };
        addChildComponent (*field);
    }
    field->setFont (f);
    field->setText (text(), false);
    field->applyFontToAllText (f);
    field->setBounds (getLocalBounds());
    field->setVisible (true);
    field->grabKeyboardFocus();
    field->selectAll();
}

bool ValueBox::commitText (const juce::String& typed)
{
    auto* p = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (id));
    float plain = 0.0f;
    if (p == nullptr || ! seda::ptext::parse (id, typed, plain)) return false;
    const auto r = p->getNormalisableRange();
    svl::setParamAsGesture (p, juce::jlimit (r.start, r.end, plain));   // clamped to the range; one gesture, one undo step
    return true;
}

void ValueBox::endEdit (bool commit)
{
    if (! isEditing() || closing) return;
    closing = true;
    const auto typed = field->getText();
    field->setVisible (false);   // hidden, not deleted: this runs inside the field's own key callback
    if (commit) commitText (typed);
    closing = false;
    if (auto* ed = findParentComponentOfClass<SedaEditor>()) ed->grabKeyboardFocus();   // Cmd+Z works again at once
}

//==============================================================================
int SwitchArea::position() const
{
    const int v = currentFn();
    for (size_t i = 0; i < positions.size(); ++i) if (positions[i] == v) return (int) i;
    return 0;
}

void SwitchArea::step (int dir)
{
    const int n = (int) positions.size();
    choose (positions[(size_t) ((position() + dir + n) % n)]);
}

bool SwitchArea::hitTest (int x, int y)
{
    if (kind != selector) return true;
    const auto d = Pt ((float) x, (float) y) - centre;   // the knob, and the printed names in the upper half
    return d.getDistanceFromOrigin() <= selectorRadius + 6.0f || d.y < selectorRadius * 0.7f;
}

void SwitchArea::mouseUp (const juce::MouseEvent& e)
{
    down = false; if (onLook) onLook();
    if (! getLocalBounds().toFloat().contains (e.position)) return;
    const int n = (int) positions.size();
    const bool back = e.mods.isShiftDown() || e.mods.isPopupMenu();
    if (kind == selector)
    {
        const auto d = e.position - centre;
        if (d.getDistanceFromOrigin() <= selectorRadius) { step (back ? -1 : 1); return; }
        const float a = juce::radiansToDegrees (std::atan2 (d.x, -d.y));   // 0 = up
        choose (positions[(size_t) juce::jlimit (0, n - 1, juce::roundToInt ((a + spreadDeg * 0.5f) / (spreadDeg / (float) (n - 1))))]);
        return;
    }
    if (n == 3) { choose (positions[(size_t) juce::jlimit (0, 2, 2 - (int) (3.0f * e.position.y / (float) getHeight()))]); return; }   // three-way lever: where it is clicked
    step (1);
}

void SwitchArea::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (kind != selector || std::abs (w.deltaY) < 0.01f || now - lastWheel < 160.0) return;   // one notch, one position
    lastWheel = now;
    const int to = position() + (w.deltaY > 0.0f ? 1 : -1);
    if (to >= 0 && to < (int) positions.size()) choose (positions[(size_t) to]);
}

//==============================================================================
void FootKey::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat().reduced (1.0f);
    const bool over = isMouseOver();
    if (over) { g.setColour (kCream.withAlpha (0.10f)); g.fillRoundedRectangle (b, 4.0f); }
    g.setColour (kPrint.withAlpha (over ? 0.95f : 0.55f));
    g.drawRoundedRectangle (b, 4.0f, 1.2f);
    silk (g, text(), Theme::oswaldEm (11.5f), b.getCentreX(), b.getCentreY(), 'm', 1.0f, over ? kCream : kPrint, getPosition());
}

void HelpLayer::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black.withAlpha (0.55f));
    for (auto& c : kCards)
    {
        const juce::Rectangle<float> r (c.x, c.y, c.w, c.h);
        g.setColour (juce::Colour (0xff1a0b0e)); g.fillRoundedRectangle (r, 6.0f);
        g.setColour (kCream.withAlpha (0.55f)); g.drawRoundedRectangle (r, 6.0f, 1.3f);
        silk (g, c.title, Theme::oswaldEm (17.0f), r.getX() + 18.0f, r.getY() + 25.0f, 'l', 1.6f, juce::Colour (0xffff6a55));
        juce::AttributedString s; s.setText (c.text); s.setFont (Theme::fineEm (15.5f)); s.setColour (kCream); s.setLineSpacing (3.0f); s.setWordWrap (juce::AttributedString::byWord);
        s.draw (g, r.reduced (18.0f, 0.0f).withTrimmedTop (44.0f));
    }
}

//==============================================================================
using SignPhase = svl::signin::SignIn::Phase;

juce::String SignInCard::text() const
{
    const auto p = in.progress();
    if (p.phase == SignPhase::starting) return "Asking subverselab.com for a code ...";
    if (p.phase == SignPhase::waiting)  return "Finish in the browser: check that the page shows this code, sign in with the account you bought SEDA with and press Activate this computer.";
    if (p.phase == SignPhase::failed)   return p.message;
    const auto s = in.state();
    if (s == svl::signin::SignIn::State::owned) return "This computer is signed in. Thank you.";
    const juce::String how ("Sign in once on this computer with the subverselab.com account you bought SEDA with. There is no key to type.");
    if (s == svl::signin::SignIn::State::closed) return how + "\n\nUntil then new SEDAs pass the sound through unchanged. Your settings are kept.";
    const int d = in.graceDaysLeft();
    return how + "\n\nEverything works meanwhile: " + juce::String (d) + (d == 1 ? " day left." : " days left.");
}

juce::String SignInCard::keyText (int key) const
{
    const auto p = in.progress().phase;
    const bool busy = p == SignPhase::starting || p == SignPhase::waiting;
    if (key == 1) return busy ? "CANCEL" : "CLOSE";
    if (in.state() == svl::signin::SignIn::State::owned || p == SignPhase::starting) return {};
    return p == SignPhase::waiting ? "OPEN THE PAGE AGAIN" : p == SignPhase::failed ? "TRY AGAIN" : "SIGN IN WITH SUBVERSELAB";
}

juce::Rectangle<float> SignInCard::keyArea (int key) const
{
    const auto a = area();
    return key == 0 ? juce::Rectangle<float> (a.getX() + 18.0f, a.getBottom() - 50.0f, 250.0f, 32.0f) : juce::Rectangle<float> (a.getRight() - 118.0f, a.getBottom() - 50.0f, 100.0f, 32.0f);
}

void SignInCard::press (int key)
{
    const auto p = in.progress();
    if (key == 1) { if (p.phase == SignPhase::starting || p.phase == SignPhase::waiting) in.cancel(); else { in.cancel(); setVisible (false); } }
    else if (keyText (0).isEmpty()) return;
    else if (p.phase == SignPhase::waiting) { if (openUrl) openUrl (p.url); }
    else in.start();
    repaint();
}

void SignInCard::mouseMove (const juce::MouseEvent& e)
{
    const int now = keyArea (1).contains (e.position) ? 1 : keyText (0).isNotEmpty() && keyArea (0).contains (e.position) ? 0 : -1;
    setMouseCursor (now >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    if (now != over) { over = now; repaint(); }
}

void SignInCard::mouseUp (const juce::MouseEvent& e)
{
    for (int k : { 0, 1 }) if (keyArea (k).contains (e.position)) { press (k); return; }
    if (! area().contains (e.position)) setVisible (false);   // a sign-in under way goes on
}

void SignInCard::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black.withAlpha (0.55f));
    const auto r = area(); const auto p = in.progress();
    g.setColour (juce::Colour (0xff1a0b0e)); g.fillRoundedRectangle (r, 6.0f);
    g.setColour (kCream.withAlpha (0.55f)); g.drawRoundedRectangle (r, 6.0f, 1.3f);
    silk (g, "SIGN IN", Theme::oswaldEm (17.0f), r.getX() + 18.0f, r.getY() + 25.0f, 'l', 1.6f, juce::Colour (0xffff6a55));
    juce::AttributedString s; s.setText (text()); s.setFont (Theme::fineEm (15.5f)); s.setColour (kCream); s.setLineSpacing (3.0f); s.setWordWrap (juce::AttributedString::byWord);
    s.draw (g, r.reduced (18.0f, 0.0f).withTrimmedTop (44.0f));
    if (p.phase == SignPhase::waiting) silk (g, p.code, Theme::oswaldEm (38.0f), r.getCentreX(), r.getY() + 150.0f, 'm', 5.0f, kCream);
    for (int k : { 0, 1 })
    {
        const auto t = keyText (k); if (t.isEmpty()) continue;
        const auto b = keyArea (k);
        if (over == k) { g.setColour (kCream.withAlpha (0.10f)); g.fillRoundedRectangle (b, 4.0f); }
        g.setColour (kCream.withAlpha (over == k ? 0.95f : 0.55f)); g.drawRoundedRectangle (b, 4.0f, 1.2f);
        silk (g, t, Theme::oswaldEm (13.0f), b.getCentreX(), b.getCentreY(), 'm', 1.2f, kCream);
    }
}
} // namespace sedaui

//==============================================================================
juce::Rectangle<float> SedaEditor::KnobSpec::labelArea() const { return juce::Rectangle<float> (big() ? 170.0f : 112.0f, big() ? 28.0f : 22.0f).withCentre ({ k->x, k->y + k->r + (big() ? 34.0f : 26.0f) }); }

SedaEditor::SedaEditor (SedaAudioProcessor& p) : AudioProcessorEditor (p), proc (p), signCard (*p.signIn)
{
    setLookAndFeel (&lnf);
    mark = juce::SoftwareImageType().convert (juce::ImageCache::getFromMemory (BinaryData::mark_cream_png, BinaryData::mark_cream_pngSize));   // only read, dot by dot (stamp), never drawn

    for (auto& k : layout::kKnobs)
    {
        knobs.push_back (std::make_unique<KnobSpec>());
        auto& s = *knobs.back(); s.k = &k; s.part = findPart (k.id);
        const juce::String id (k.id);
        s.slider = std::make_unique<KnobSlider> (id);
        s.slider->setName (id);
        s.slider->setSliderStyle (juce::Slider::RotaryVerticalDrag);
        s.slider->setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s.slider->setRotaryParameters (kPi * 1.25f, kPi * 2.75f, true);
        s.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, *s.slider);
        s.slider->setDoubleClickReturnValue (false, 0.0);
        s.slider->onDoubleClick = [this, id] { resetKnob (id); };
        s.slider->setBounds (juce::Rectangle<float> (2.0f * k.r + 6.0f, 2.0f * k.r + 6.0f).withCentre ({ k.x, k.y }).toNearestInt());
        KnobSpec* sp = &s;
        s.slider->onHold = [this, sp, id] (bool held)
        {
            sp->held = held; repaintF (sp->labelArea());
            if (id != "note") return;
            if (held) noteGroup = std::make_unique<svl::ParamUndo::Group> (proc.undo, "NOTE");   // AUTO off / SYNC on / the new note: one step
            else noteGroup.reset();
        };
        if (id == "note") s.slider->onValueChange = [this] { if (noteGroup != nullptr) noteGrabbed(); };
        s.box = std::make_unique<ValueBox> (proc.apvts, id, [this, id] { return ptextOf (id); });
        s.box->setBounds (s.labelArea().toNearestInt());
        addAndMakeVisible (*s.slider); addAndMakeVisible (*s.box);
    }
    for (auto& t : layout::kToggles)
    {   // pictures: down, middle, up
        const juce::String id (t.id);
        const std::vector<int> values = id == "stereo" ? std::vector<int> { 2, 0, 1 } : id == "age" || id == "shape" ? std::vector<int> { 1, 0 } : std::vector<int> { 0, 1 };
        addSwitch (SwitchArea::lever, id, values, { t.x - 34.0f, t.y - 56.0f, id == "stereo" ? 94.0f : 68.0f, 112.0f }, [this, id] { return choiceOf (id); },
                   [this, id] (int v) { svl::ParamUndo::Group one (proc.undo, id.toUpperCase()); setGesture (id, (float) v); });
    }
    for (auto& t : layout::kFeet)
    {
        const juce::String id (t.id);
        addSwitch (SwitchArea::foot, id, { 0, 1 }, { t.x - 50.0f, t.y - 50.0f, 100.0f, 100.0f }, [this, id] { return choiceOf (id); }, [this, id] (int v) { setGesture (id, (float) v); });
    }
    for (auto& s : layout::kSelectors)
    {
        const juce::String id (s.id); std::vector<int> v; for (int i = 0; i < s.n; ++i) v.push_back (i);
        const juce::Rectangle<float> b (s.x - s.r - 66.0f, s.y - s.r - 36.0f, 2.0f * s.r + 132.0f, 2.0f * s.r + 44.0f);
        addSwitch (SwitchArea::selector, id, v, b, [this, id] { return choiceOf (id); },
                   [this, id] (int i) { if (id == "source") chooseSource (i); else { svl::ParamUndo::Group one (proc.undo, "MODE"); setGesture (id, (float) i); } });
        auto& a = *switches.back()->area; a.centre = Pt (s.x, s.y) - b.getPosition(); a.selectorRadius = s.r; a.spreadDeg = s.spreadDeg;
    }

    auto footKeyAt = [this] (float x, float w, const juce::String& param, std::function<juce::String()> text, std::function<void()> press)
    {
        footKeys.push_back (std::make_unique<FootKey> (param, std::move (text), std::move (press)));
        footKeys.back()->setBounds (juce::Rectangle<float> (x, 793.0f, w, 26.0f).toNearestInt());
        addAndMakeVisible (*footKeys.back());
    };
    footKeyAt (1114.0f, 96.0f, "circuit", [this] { return "CIRCUIT " + juce::String (circuit2() ? "2.0" : "1.0"); },
               [this] { svl::ParamUndo::Group one (proc.undo, "CIRCUIT"); setGesture ("circuit", circuit2() ? 0.0f : 1.0f); });
    footKeyAt (1220.0f, 88.0f, {}, [this] { return "SIZE " + juce::String (scalePercent()) + " %"; },
               [this, safe = juce::Component::SafePointer<SedaEditor> (this)]   // captured here: MSVC reads `this` inside the nested lambda as the closure
    {
        juce::PopupMenu m; m.setLookAndFeel (&lnf);
        for (int q : { 60, 75, 100 }) m.addItem (q, juce::String (q) + " %", true, q == scalePercent());
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (footKey ("SIZE")), [safe] (int r) { if (safe != nullptr && r > 0) safe->setScalePercent (r); });
    });
    footKeyAt (1318.0f, 78.0f, {}, [] { return juce::String ("SIGN IN"); }, [this] { signCard.setVisible (true); signCard.toFront (false); });
    signKey = footKeys.back().get();
    footKeyAt (1406.0f, 30.0f, {}, [] { return juce::String ("?"); }, [this] { help.setVisible (true); help.toFront (false); });

    {
        svl::connect::NoticeLine::Style st;
        st.font = Theme::oswaldEm (11.5f); st.text = kCream; st.action = juce::Colour (0xffff6a55); st.back = juce::Colour (0xff1a0b0e); st.edge = kCream.withAlpha (0.4f); st.tracking = 1.0f;
        notice.setStyle (st);
    }
    notice.setBounds (500, 791, 600, 30);
    addChildComponent (notice);
    help.setBounds (0, 0, kW, kH);
    addChildComponent (help);
    signCard.setBounds (0, 0, kW, kH);
    signCard.openUrl = [] (const juce::String& u) { juce::URL (u).launchInDefaultBrowser(); };
    addChildComponent (signCard);
    signCard.setVisible (! proc.isOpen());   // by itself only when the grace is over

    addMouseListener (this, true);
    setWantsKeyboardFocus (true);
    setResizable (false, false);
    setSize (kW, kH);
    setScaleFactor ((float) proc.editorScalePct.load() / 100.0f);
    refresh();
    startTimerHz (30);
}

SedaEditor::~SedaEditor() { stopTimer(); setLookAndFeel (nullptr); }

void SedaEditor::addSwitch (SwitchArea::Kind kind, const juce::String& id, std::vector<int> values, juce::Rectangle<float> bounds, std::function<int()> current, std::function<void (int)> set)
{
    switches.push_back (std::make_unique<SwitchSpec>());
    auto& s = *switches.back(); s.part = findPart (id);
    s.area = std::make_unique<SwitchArea> (kind, id, std::move (values), std::move (current), std::move (set));
    s.area->setBounds (bounds.toNearestInt());
    const auto look = areaOf (*s.part);
    s.area->onLook = [this, look] { repaintF (look); };
    addAndMakeVisible (*s.area);
}

//==============================================================================
int SedaEditor::shownNote() const { const auto r = proc.getReadouts(); return r.published && effAuto() ? r.chosenNote : choiceOf ("note"); }

float SedaEditor::shownTimeMs() const
{
    if (! effSync()) return proc.effectiveTimeMs();
    const float bpm = proc.getHostBpm() > 0.0f ? proc.getHostBpm() : 120.0f;
    return juce::jlimit (circuit2() ? 1000.0f * (float) seda2::minEchoSec (choiceOf ("age")) : (float) (1000.0 * seda::Engine::shortestTimeSec (choiceOf ("age"), 48000.0)), 1200.0f, (float) (seda::noteBeats (shownNote()) * 60000.0 / bpm));
}

juce::String SedaEditor::ptextOf (const juce::String& id) const
{
    if (id == "note") return (effAuto() ? juce::String ("AUTO ") : juce::String()) + seda::noteName (shownNote());
    if (id == "time") return seda::ptext::format (id, proc.effectiveTimeMs());   // the delay the line really makes
    return seda::ptext::format (id, rawOf (id));
}

juce::String SedaEditor::knobLabelText (const juce::String& id) const
{
    for (auto& k : knobs) if (id == k->k->id) return k->held ? ptextOf (id).toUpperCase() : juce::String (k->k->name);
    return {};
}

float SedaEditor::shownKnobPos (const juce::String& id) const { for (auto& k : knobs) if (id == k->k->id) return k->shown; return -1.0f; }

bool SedaEditor::dimmed (const juce::String& id) const
{
    const bool listen = onOf ("listen"), two = circuit2(), brief = shortMode();
    if (id == "level" || id == "mode") return ! two;
    if (id == "mix")      return two && choiceOf ("mode") == 2;
    if (id == "time")     return effSync();
    if (id == "note")     return ! effSync();
    if (id == "sync")     return brief;
    if (id == "noteAuto") return ! effSync() || ! listen;
    if (id == "comp")     return brief;
    if (id == "wetHp")    return ! two && ! listen;
    if (id == "width")    return choiceOf ("stereo") != 1 || monoBus();
    if (id == "stereo")   return monoBus();
    if (id == "duck" || id == "throw" || id == "source") return ! listen;
    return false;
}

juce::String SedaEditor::hoverText (const juce::String& id) const
{
    const auto* h = hintOf (id);
    if (h == nullptr) return {};
    juce::String name = id == "circuit" ? "CIRCUIT" : id == "bypass" ? "ECHO" : id == "listen" ? "LISTEN" : id == "noteAuto" ? "AUTO" : juce::String();
    for (auto& k : layout::kKnobs) if (id == k.id) name = juce::String (k.name) + " " + ptextOf (id).toUpperCase();
    for (auto& s : layout::kSelectors) if (id == s.id) name = s.name;
    for (auto& t : layout::kToggles) if (id == t.id) name = t.name;
    if (id == "tone" && ! circuit2()) return name + " - IN CIRCUIT 1.0 RIGHT DARKENS EVERY REPEAT, LEFT THINS IT";
    return name + " - " + (dimmed (id) && h->off[0] != 0 ? h->off : h->text);
}

void SedaEditor::setGesture (const juce::String& id, float plain) { svl::setParamAsGesture (dynamic_cast<juce::RangedAudioParameter*> (proc.apvts.getParameter (id)), plain); }

void SedaEditor::noteGrabbed()
{   // a note only means something with SYNC on, and AUTO would override it, so the knob takes the choice over
    if (onOf ("noteAuto")) setGesture ("noteAuto", 0.0f);
    if (! onOf ("sync")) setGesture ("sync", 1.0f);
}

void SedaEditor::resetKnob (const juce::String& id) { svl::setParamAsGesture (dynamic_cast<juce::RangedAudioParameter*> (proc.apvts.getParameter (id)), proc.knobDefault (id)); }   // asked now; the drawing glides there (refresh)

void SedaEditor::chooseSource (int index) { proc.applyProgram (juce::jlimit (0, 4, index)); }   // written into the real parameters, one undo step; the knobs glide

//==============================================================================
juce::Rectangle<float> SedaEditor::hoverArea() const { return kHoverArea.translated (0.0f, hoverUp ? -26.0f : 0.0f); }   // one row up while the update line stands bottom centre: a long hint would run under it

juce::Rectangle<float> SedaEditor::lockupArea() const { return fam::logoArea (mark, kLogoRight, kLogoY, kLogoMarkH); }

void SedaEditor::mouseMove (const juce::MouseEvent& e)
{
    const auto pos = e.getEventRelativeTo (this).position;
    setMouseCursor (lockupArea().expanded (4.0f).contains (pos) ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    juce::String now;
    for (auto* c = e.eventComponent; c != nullptr && c != this; c = c->getParentComponent())
        if (auto* pc = dynamic_cast<PanelControl*> (c)) { now = pc->paramId(); break; }
    hovered = now;
}

void SedaEditor::mouseUp (const juce::MouseEvent& e)
{
    if (e.eventComponent == this && ! e.mouseWasDraggedSinceMouseDown() && lockupArea().expanded (4.0f).contains (e.position)) openLockupLink();
}

void SedaEditor::openLockupLink()
{
    if (openLockupLink_forTest) { openLockupLink_forTest(); return; }
    juce::URL (kLockupUrl).launchInDefaultBrowser();
}

void SedaEditor::mouseDown (const juce::MouseEvent& e)
{
    svl::takeFocusOnClick (*this, e);
}

bool SedaEditor::keyPressed (const juce::KeyPress& k)
{
    if (signCard.isVisible() && k == juce::KeyPress::escapeKey) { signCard.setVisible (false); return true; }
    if (help.isVisible() && k == juce::KeyPress::escapeKey) { help.setVisible (false); return true; }
    return svl::handleUndoKey (proc.undo, k);
}

std::vector<PanelControl*> SedaEditor::controls()
{
    std::vector<PanelControl*> out;
    for (auto* c : getChildren()) if (c->isVisible()) if (auto* pc = dynamic_cast<PanelControl*> (c)) out.push_back (pc);
    return out;
}
KnobSlider* SedaEditor::knob (const juce::String& id) { for (auto& k : knobs) if (id == k->k->id) return k->slider.get(); return nullptr; }
SwitchArea* SedaEditor::sw (const juce::String& id) { for (auto& s : switches) if (s->area->paramId() == id) return s->area.get(); return nullptr; }
FootKey* SedaEditor::footKey (const juce::String& w) { for (auto& k : footKeys) if (k->text().startsWith (w)) return k.get(); return nullptr; }

void SedaEditor::setScalePercent (int pct)
{
    pct = pct == 60 || pct == 100 ? pct : 75;
    proc.editorScalePct = pct;
    setScaleFactor ((float) pct / 100.0f);
    for (auto& k : footKeys) k->repaint();
}

//==============================================================================
void SedaEditor::timerCallback()
{
    refresh();
}

void SedaEditor::refreshSignIn()
{
    auto& in = *proc.signIn;
    signKey->setVisible (in.state() != svl::signin::SignIn::State::owned);
    if (const auto url = in.takeUrl(); url.isNotEmpty() && signCard.openUrl) signCard.openUrl (url);
    if (const auto t = signCard.text() + signCard.keyText (0) + signCard.keyText (1) + in.progress().code; t != signShown) { signShown = t; signCard.repaint(); }
}

void SedaEditor::refresh()
{
    refreshSignIn();
    const auto r = proc.getReadouts();
    const auto old = ds;
    ds.listen = onOf ("listen"); ds.sync = effSync(); ds.noteAuto = effAuto(); ds.in = ! onOf ("bypass");
    ds.duckDb = ds.listen ? juce::jmin (0.0f, r.duckDb) : 0.0f;
    if (r.throwOn && ! lastThrowOn) flashTicks = 14;
    lastThrowOn = r.throwOn;
    ds.throwLamp = ds.listen ? juce::jmax (r.throwOn ? 0.45f + 0.55f * r.throwAmount : 0.0f, (float) flashTicks / 14.0f) : 0.0f;
    if (flashTicks > 0) --flashTicks;
    ds.guard = ds.listen && r.guardOn; ds.guardDb = r.guardDb;
    ds.runaway = r.published && ds.in && r.loopGain > 1.0f;
    ds.over = r.overload && ds.in ? 1.0f : juce::jmax (0.0f, ds.over - 0.25f);
    ds.note = ds.sync ? juce::String (seda::noteName (shownNote())) : juce::String ("FREE");
    ds.time = (ds.sync ? ds.note.toUpperCase() + "   " : juce::String()) + msText (shownTimeMs());
    ds.stages = juce::String (r.stages) + " STAGES";
    ds.listenLine = ds.guard ? juce::String ("LOOP HELD BACK") : ds.throwLamp > 0.05f ? juce::String ("THROW") : ds.duckDb < -0.05f ? "DUCK " + seda::ptext::fixed (ds.duckDb, 1) + " DB" : juce::String();

    // the line: lamp i shows what went in that long ago, from 20 dB under the OVERLOAD level up to it. The compander has halved the range by then: 20 dB in the line are 40 dB of playing
    const float T = r.timeMs > 0.0f ? r.timeMs : 375.0f;
    for (int i = 0; i < layout::kNumLamps; ++i)
    {
        const float a = T * (float) i / (float) layout::kNumLamps, b = T * (float) (i + 1) / (float) layout::kNumLamps;
        const float lv = ds.in ? proc.lineLevel ((int) a, juce::jmax ((int) a, (int) b - 1)) : 0.0f;
        const float v = lv > 1.0e-4f ? juce::jlimit (0.0f, 1.0f, 1.0f + std::log10 (lv)) : 0.0f;
        ds.lamps[(size_t) i] = v * v < 0.004f ? 0.0f : v * v;
        if (std::abs (ds.lamps[(size_t) i] - old.lamps[(size_t) i]) > 0.004f) repaintF (lampCell (i)); else ds.lamps[(size_t) i] = old.lamps[(size_t) i];
    }

    // knobs: a held knob follows the hand, any other move glides 30 % of the way per tick, at least 1 % of the travel
    for (auto& k : knobs)
    {
        const juce::String id (k->k->id);
        auto* p = proc.apvts.getParameter (id);
        const float to = id == "note" && ds.noteAuto ? p->convertTo0to1 ((float) shownNote()) : p->getValue(), d = to - k->shown;
        const float was = k->shown;
        if (k->held || firstRefresh || std::abs (d) <= 0.01f) k->shown = to;
        else k->shown += (d > 0.0f ? 1.0f : -1.0f) * juce::jmin (std::abs (d), juce::jmax (0.01f, 0.3f * std::abs (d)));
        if (k->shown != was) repaintF (areaOf (*k->part));
        const auto sig = knobLabelText (id) + (dimmed (id) ? "|d" : "") + (id == "runaway" && ds.runaway ? "|r" : "");
        if (sig != k->lastSig) { k->lastSig = sig; repaintF (k->labelArea()); }
    }
    unsigned bits = 0;
    for (auto& s : switches)
    {
        const int pos = s->area->position();
        if (pos != s->lastPos) { s->lastPos = pos; repaintF (areaOf (*s->part)); }
        bits = bits * 2u + (dimmed (s->area->paramId()) ? 1u : 0u);
    }
    if (bits != dimBits) { dimBits = bits; for (auto& s : layout::kSelectors) repaintF ({ s.x - 80.0f, s.y + s.r, 160.0f, 70.0f }); }
    if (old.in != ds.in) repaintF (areaOf (*findPart ("lamp_bypass")));
    if (old.listen != ds.listen) repaintF (areaOf (*findPart ("lamp_listen")));
    if (old.over != ds.over) repaintF (areaOf (*findPart ("lamp_over")));
    if (old.time != ds.time) repaintF (kTimeArea);
    if (old.stages != ds.stages) repaintF (kStagesArea);
    if (old.listenLine != ds.listenLine) repaintF (kListenLine);
    if (const bool up = notice.isVisible(); up != hoverUp) { repaintF (hoverArea()); hoverUp = up; repaintF (hoverArea()); }
    if (const auto h = hoverText (hovered); h != hoverLine) { hoverLine = h; repaintF (hoverArea()); }
    for (auto& k : footKeys) if (k->paramId().isNotEmpty() && k->getProperties()["t"].toString() != k->text()) { k->getProperties().set ("t", k->text()); k->repaint(); }
    firstRefresh = false;
}

//==============================================================================
void SedaEditor::drawPart (juce::Graphics& g, juce::Rectangle<int> place, juce::Point<int> inSheet, float alpha) const
{
    if (fit != nullptr) { fit->drawPart (g, place, inSheet, alpha); return; }
    g.setOpacity (alpha);
    g.drawImage (parts, place.getX(), place.getY(), place.getWidth(), place.getHeight(), inSheet.x, inSheet.y, 2 * place.getWidth(), 2 * place.getHeight());
}

void SedaEditor::paint (juce::Graphics& g)
{
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
    if (const float k = g.getInternalContext().getPhysicalPixelScaleFactor(); k > 1.999f) fit = nullptr;
    else if (fit == nullptr || std::abs (fit->k - k) > 1.0e-4f) fit = pictures->fitted (k);
    if (fit != nullptr) fit->drawPlate (g); else g.drawImage (plate, getLocalBounds().toFloat(), juce::RectanglePlacement::stretchToFit);
    const auto clipR = g.getClipBounds().toFloat();
    auto vis = [&] (juce::Rectangle<float> r) { return clipR.intersects (r); };   // the 30 Hz timer repaints small regions: only what touches them is drawn

    for (auto& k : knobs)
    {
        const float x = k->k->x, y = k->k->y, r = k->k->r;
        if (vis (areaOf (*k->part)))
        {
            const float deg = 135.0f + 270.0f * k->shown;
            // the body has 30 flutes: turned by any angle it looks as it does within 12 degrees, eight pictures 1.5 degrees apart
            if (const int f = ((juce::roundToInt ((deg - 135.0f) / 1.5f) % 8) + 8) % 8; f != 0) drawPart (g, *k->part, f);
            // The pointers as in the approved picture: a light mark on the rim, a dark bar over the cap. Both stand above the panel, and the camera is 11000 units away from it:
            // they lean outwards from the middle of the panel, as the caps in the pictures do.
            const bool onPlate = y < layout::kPlateBottom;
            auto bar = [&] (float from, float to, float w, float height, juce::uint32 colour)
            {
                const float lean = height / (11000.0f - height);
                juce::Path p; p.addRoundedRectangle (r * from, -0.5f * w, r * (to - from), w, 0.8f);
                g.setColour (juce::Colour (colour));
                g.fillPath (p, juce::AffineTransform::rotation (juce::degreesToRadians (deg)).translated (x + (x - 0.5f * (float) kW) * lean, y + (y - 0.5f * (float) kH) * lean));
            };
            const float ground = onPlate ? 5.0f : 0.0f;
            bar (0.895f, 0.985f, juce::jmax (3.0f, r * 0.075f), ground + 11.7f, y < 400.0f ? 0xffcdcac6 : onPlate ? 0xffc2bfbb : 0xffbebbb7);
            bar (0.18f, 0.77f, juce::jmax (2.6f, r * 0.06f), ground + 0.95f * r + 4.2f, 0xff282828);
        }
        if (vis (k->labelArea()) && ! k->box->isEditing())
        {
            const juce::String id (k->k->id);
            const auto col = k->held ? (y > layout::kPlateBottom ? juce::Colour (0xffff8a78) : kRed) : id == "runaway" && ds.runaway ? kRed : inkAt (y).withAlpha (! dimmed (id) ? 1.0f : y > layout::kPlateBottom ? 0.55f : 0.42f);
            silk (g, knobLabelText (id), Theme::oswaldEm (k->big() ? 17.0f : 13.0f), x, k->labelArea().getCentreY(), 'm', 1.6f, col);
        }
    }
    for (auto& s : switches)
    {
        if (! vis (areaOf (*s->part))) continue;
        const int pos = s->area->position();
        if (s->area->kind == SwitchArea::foot) { if (s->area->isDown()) drawPart (g, *s->part, 1); }
        else if (s->area->kind == SwitchArea::selector) { if (pos != 0) drawPart (g, *s->part, pos); }
        else if (const int f = s->part->frames == 3 && s->area->paramId() != "stereo" ? pos * 2 : pos; f != 0) drawPart (g, *s->part, f);   // two-way levers use the lower and the upper picture
    }
    auto lamp = [&] (const char* id, float v) { const auto* p = findPart (id); if (v > 0.0f && vis (areaOf (*p))) drawPart (g, *p, 0, v); };
    lamp ("lamp_bypass", ds.in ? 1.0f : 0.0f); lamp ("lamp_listen", ds.listen ? 1.0f : 0.0f); lamp ("lamp_over", ds.over);
    for (int i = 0; i < layout::kNumLamps; ++i)
        if (const float v = ds.lamps[(size_t) i]; v > 0.0f && vis (lampCell (i)))
        {   // pictures at 20, 40 .. 100 %, the plate is 0 %: the two nearest are mixed. Fading the full picture alone made half-lit lamps pale pink instead of deep red
            const auto c = lampCell (i).toNearestInt();
            auto cell = [&] (int level, float alpha)
            {
                const int n = level * layout::kNumLamps + i;
                drawPart (g, c, { (n % layout::kLampsPerRow) * 2 * c.getWidth(), layout::kLampSheetY + (n / layout::kLampsPerRow) * 2 * c.getHeight() }, alpha);
            };
            const float f = v * (float) layout::kLampLevels; const int k = juce::jmin (layout::kLampLevels - 1, (int) f);
            if (k > 0) cell (k - 1, 1.0f);
            if (f > (float) k) cell (k, f - (float) k);
            g.setOpacity (1.0f);
        }

    if (vis (kTimeArea)) silk (g, ds.time, Theme::oswaldEm (16.0f), kTimeArea.getCentreX(), kTimeArea.getCentreY(), 'm', 1.6f, kInk);
    if (vis (kStagesArea)) silk (g, ds.stages, Theme::oswaldEm (11.5f), layout::kWinX1, 172.0f, 'r', 2.0f, kInk);
    if (vis (kListenLine) && ds.listenLine.isNotEmpty()) silk (g, ds.listenLine, Theme::oswaldEm (12.0f), 1356.0f, kListenLine.getCentreY(), 'l', 1.2f, juce::Colour (0xffff8a78));
    if (const auto a = hoverArea(); vis (a) && hoverLine.isNotEmpty()) silk (g, hoverLine, Theme::oswaldRegularEm (11.33f), 60.0f, a.getCentreY(), 'l', 1.0f, kPrint);
    if (monoBus() && vis (kMonoArea)) silk (g, "MONO TRACK", Theme::oswaldEm (11.0f), kMonoArea.getCentreX(), kMonoArea.getCentreY() + 1.0f, 'm', 1.0f, kRed);
    if (vis (lockupArea())) stamp (g, mark, lockupArea(), kPrint);   // the icon in the tone of the lettering
}
