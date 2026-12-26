#include "Ui.h"
#include "BinaryData.h"
#include <unordered_map>

namespace jfui
{
Faces::Faces()
{
    bold = juce::Typeface::createSystemTypefaceFor (BinaryData::texgyreherosbold_otf, (size_t) BinaryData::texgyreherosbold_otfSize);
    regular = juce::Typeface::createSystemTypefaceFor (BinaryData::texgyreherosregular_otf, (size_t) BinaryData::texgyreherosregular_otfSize);
    mono = juce::Typeface::createSystemTypefaceFor (BinaryData::DejaVuSansMonoBold_ttf, (size_t) BinaryData::DejaVuSansMonoBold_ttfSize);
}

juce::Font heros (float px, bool bold)
{
    juce::SharedResourcePointer<Faces> f;
    return juce::Font (juce::FontOptions (bold ? f->bold : f->regular).withPointHeight (px));
}

juce::Font mono (float px)
{
    juce::SharedResourcePointer<Faces> f;
    return juce::Font (juce::FontOptions (f->mono).withPointHeight (px));
}

void drawTracked (juce::Graphics& g, const juce::String& s, juce::Rectangle<float> area, juce::Font f, float trackEm, juce::Justification j)
{
    if (trackEm != 0.0f) f = f.withExtraKerningFactor (trackEm);
    g.setFont (f);
    const float shift = trackEm * f.getHeight();
    if (j.testFlags (juce::Justification::horizontallyCentred)) area = area.translated (shift * 0.5f, 0.0f);
    else if (j.testFlags (juce::Justification::right)) area = area.translated (shift, 0.0f);
    g.drawText (s, area, j, false);
}

float trackedWidth (const juce::String& s, juce::Font f, float trackEm)
{
    if (trackEm != 0.0f) f = f.withExtraKerningFactor (trackEm);
    juce::GlyphArrangement ga;
    ga.addLineOfText (f, s, 0.0f, 0.0f);
    return ga.getBoundingBox (0, -1, true).getWidth();
}

void drawArrow (juce::Graphics& g, juce::Point<float> c, float s, bool up, juce::Colour col)
{
    juce::Path p;
    const float h = s * 0.5f;
    if (up) p.addTriangle (c.x - h, c.y + h * 0.8f, c.x + h, c.y + h * 0.8f, c.x, c.y - h * 0.8f);
    else p.addTriangle (c.x - h, c.y - h * 0.8f, c.x + h, c.y - h * 0.8f, c.x, c.y + h * 0.8f);
    g.setColour (col);
    g.fillPath (p);
}

juce::Image tinted (const juce::Image& src, juce::Colour c)
{
    juce::Image out (juce::Image::ARGB, src.getWidth(), src.getHeight(), true);
    const juce::Image::BitmapData in (src, juce::Image::BitmapData::readOnly), o (out, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < src.getHeight(); ++y)
        for (int x = 0; x < src.getWidth(); ++x)
            o.setPixelColour (x, y, c.withAlpha (in.getPixelColour (x, y).getFloatAlpha()));
    return out;
}

const juce::Image& panelImage()
{
    static const juce::Image img = juce::ImageFileFormat::loadFrom (BinaryData::panel_v5_2x_png, (size_t) BinaryData::panel_v5_2x_pngSize);
    return img;
}

const juce::var& panelLayout()
{
    static const juce::var v = juce::JSON::parse (juce::String::fromUTF8 (BinaryData::layout_v5_json, BinaryData::layout_v5_jsonSize));
    return v;
}

static bool gFastDraw = false;
void setFastDraw (bool fast) { gFastDraw = fast; }
bool fastDraw() noexcept { return gFastDraw; }

void drawScaledCached (juce::Graphics& g, const juce::Image& src, juce::Rectangle<float> dst)
{
    if (! src.isValid() || dst.isEmpty()) return;
    const float scale = g.getInternalContext().getPhysicalPixelScaleFactor();
    const int w = juce::jmax (1, juce::roundToInt (dst.getWidth() * scale)), h = juce::jmax (1, juce::roundToInt (dst.getHeight() * scale));
    // the camera (31 Oct): under it the target can be larger than the 2x render (at 4 x: 6272 x 4096, ~100 MB a copy, and a new
    // size on every tick of the glide). Enlarging, a big target, or a glide in progress draws the render straight through the clip
    // (the cost follows the visible pixels, not the whole target); the cache keeps serving the reduced sizes, where it pays
    if (gFastDraw || w >= src.getWidth() || (juce::int64) w * (juce::int64) h > 4000000)
    {
        g.setImageResamplingQuality (w >= src.getWidth() ? juce::Graphics::lowResamplingQuality : juce::Graphics::mediumResamplingQuality);
        g.drawImage (src, dst);
        return;
    }
    struct Entry { const void* src; int w, h; juce::Image img; };
    static std::vector<Entry> cache;                     // message thread only
    const void* key = src.getPixelData();
    for (auto& e : cache)
        if (e.src == key && e.w == w && e.h == h)
        {
            g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);
            g.drawImage (e.img, dst);
            return;
        }
    if (cache.size() > 12) cache.erase (cache.begin());
    cache.push_back ({ key, w, h, src.rescaled (w, h, juce::Graphics::highResamplingQuality) });
    g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);
    g.drawImage (cache.back().img, dst);
}

const juce::Image& knobImage()
{
    static const juce::Image img = juce::ImageFileFormat::loadFrom (BinaryData::knob_green_png, (size_t) BinaryData::knob_green_pngSize);
    return img;
}

static void litKnobBody (juce::Graphics& g, juce::Rectangle<float> box, float nn, bool bipolar, bool enabled)
{
    const float d = juce::jmin (box.getWidth(), box.getHeight()) - 4.0f, r = d * 0.5f;
    const auto c = box.getCentre();
    const float a0 = juce::degreesToRadians (-135.0f), a1 = juce::degreesToRadians (135.0f), a = juce::degreesToRadians (-135.0f + nn * 270.0f);
    const float aw = juce::jmax (2.2f, r * 0.10f), ar = r - aw * 0.5f - 1.0f;
    const auto stroke = [] (float w) { return juce::PathStrokeType (w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded); };
    juce::Path track; track.addCentredArc (c.x, c.y, ar, ar, 0.0f, a0, a1, true);
    g.setColour (juce::Colour (0xff0b0b0b)); g.strokePath (track, stroke (aw + 1.5f));
    g.setColour (juce::Colour (0xff1d2a22)); g.strokePath (track, stroke (aw * 0.55f));          // unlit LEDs
    const float from = bipolar ? 0.0f : a0;
    if (std::abs (a - from) > 0.01f)
    {
        juce::Path val; val.addCentredArc (c.x, c.y, ar, ar, 0.0f, juce::jmin (from, a), juce::jmax (from, a), true);
        const auto led = enabled ? kLed : kLed.withAlpha (0.45f);
        g.setColour (led.withAlpha (0.22f)); g.strokePath (val, stroke (aw * 2.4f));               // glow
        g.setColour (led); g.strokePath (val, stroke (aw * 0.7f));
    }
    // the photoreal cap inside the ring
    const auto& img = knobImage();
    const float kd = (ar - aw - 2.0f) * 2.0f, kr = kd * 0.5f;
    g.setColour (juce::Colours::black.withAlpha (0.45f)); g.fillEllipse (juce::Rectangle<float> (kd * 1.02f, kd * 1.02f).withCentre (c.translated (kr * 0.05f, kr * 0.10f)));
    if (img.isValid())
    {
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.setOpacity (enabled ? 1.0f : 0.55f);
        g.drawImage (img, juce::Rectangle<float> (kd, kd).withCentre (c));
        g.setOpacity (1.0f);
    }
    else { g.setColour (juce::Colour (0xff2a2a2a)); g.fillEllipse (juce::Rectangle<float> (kd, kd).withCentre (c)); }
    const float rp = kr * 0.84f, tw = juce::jmax (2.4f, kr * 0.13f), tl = juce::jmax (3.6f, kr * 0.2f);
    juce::Path t;
    t.addTriangle (0.0f, -rp - tl * 0.5f, -tw, -rp + tl * 0.5f, tw, -rp + tl * 0.5f);
    t.applyTransform (juce::AffineTransform::rotation (a).translated (c.x, c.y));
    g.setColour (juce::Colours::black.withAlpha (0.45f)); g.fillPath (t, juce::AffineTransform::translation (0.0f, 0.8f));
    g.setColour (juce::Colour (0xffEEF3F1)); g.fillPath (t);
}

void litKnob (juce::Graphics& g, juce::Rectangle<float> box, float nn, bool bipolar, bool hover, bool held, const juce::String& text, bool enabled)
{
    nn = juce::jlimit (0.0f, 1.0f, nn);
    // the body (ring, glow, cap, pointer) is drawn once per size / value / pixel scale and kept: a panel of ~100 lit knobs
    // repaints (and the camera's REC captures) without stroking every ring again (message thread only)
    const float scale = juce::jmax (0.25f, g.getInternalContext().getPhysicalPixelScaleFactor());
    const int pw = juce::roundToInt (box.getWidth() * scale), ph = juce::roundToInt (box.getHeight() * scale);
    if (pw > 0 && ph > 0 && pw <= 512 && ph <= 512)
    {
        const juce::uint64 key = (juce::uint64) pw | ((juce::uint64) ph << 10) | ((juce::uint64) juce::roundToInt (nn * 2000.0f) << 20)
                               | ((juce::uint64) (bipolar ? 1 : 0) << 32) | ((juce::uint64) (enabled ? 1 : 0) << 33)
                               | ((juce::uint64) juce::roundToInt (box.getWidth() * 8.0f) << 34) | ((juce::uint64) juce::roundToInt (box.getHeight() * 8.0f) << 46);
        static std::unordered_map<juce::uint64, juce::Image> cache;
        auto it = cache.find (key);
        if (it == cache.end())
        {
            if (cache.size() > 1500) cache.clear();
            juce::Image img (juce::Image::ARGB, pw, ph, true);
            {
                juce::Graphics ig (img);
                ig.addTransform (juce::AffineTransform::scale ((float) pw / box.getWidth(), (float) ph / box.getHeight()));
                litKnobBody (ig, box.withZeroOrigin(), nn, bipolar, enabled);
            }
            it = cache.emplace (key, img).first;
        }
        g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);
        g.drawImage (it->second, box);
    }
    else litKnobBody (g, box, nn, bipolar, enabled);
    if ((hover || held) && text.isNotEmpty())
    {
        const float d = juce::jmin (box.getWidth(), box.getHeight()) - 4.0f, r = d * 0.5f;
        const float aw = juce::jmax (2.2f, r * 0.10f), ar = r - aw * 0.5f - 1.0f, kr = ar - aw - 2.0f;
        const auto c = box.getCentre();
        const float cr = kr * 0.62f;
        g.setColour (juce::Colour (0xe6101213)); g.fillEllipse (juce::Rectangle<float> (cr * 2.0f, cr * 2.0f).withCentre (c));
        g.setColour (held ? kLed : kKeyText);
        g.setFont (heros (juce::jlimit (7.0f, 11.0f, cr * 0.42f), true));
        g.drawFittedText (text, juce::Rectangle<int> ((int) (c.x - cr), (int) (c.y - cr), (int) (cr * 2.0f), (int) (cr * 2.0f)), juce::Justification::centred, 2);
    }
}

void keyFace (juce::Graphics& g, juce::Rectangle<float> b, bool on, bool hover, bool down, bool led, juce::Colour lit)
{
    // a machined key standing on the module: its shadow, a graphite face lit from the top, a hairline highlight, a green LED
    if (! down) { g.setColour (juce::Colours::black.withAlpha (0.55f)); g.fillRoundedRectangle (b.translated (0.0f, 1.6f), 3.0f); }
    else b = b.translated (0.0f, 1.0f);
    juce::ColourGradient face (juce::Colour (hover ? 0xff454240 : 0xff3a3735), b.getX(), b.getY(), juce::Colour (0xff201e1d), b.getX(), b.getBottom(), false);
    g.setGradientFill (face); g.fillRoundedRectangle (b, 3.0f);
    g.setColour (juce::Colours::white.withAlpha (0.10f)); g.drawHorizontalLine ((int) b.getY() + 1, b.getX() + 3.0f, b.getRight() - 3.0f);
    g.setColour (juce::Colours::black.withAlpha (0.7f)); g.drawRoundedRectangle (b, 3.0f, 1.0f);
    if (led)
    {
        const auto c = juce::Point<float> (b.getX() + 7.0f, b.getCentreY());
        if (on)
        {
            g.setColour (lit.withAlpha (0.25f)); g.fillEllipse (juce::Rectangle<float> (9.0f, 9.0f).withCentre (c));
            g.setColour (lit); g.fillEllipse (juce::Rectangle<float> (4.2f, 4.2f).withCentre (c));
        }
        else { g.setColour (lit == kLed ? juce::Colour (0xff0E2A22) : lit.withMultipliedBrightness (0.4f)); g.fillEllipse (juce::Rectangle<float> (4.2f, 4.2f).withCentre (c)); }
    }
    if (on)
    {   // the lit key glows along its edge
        g.setColour (lit.withAlpha (0.20f)); g.drawRoundedRectangle (b.expanded (1.0f), 4.0f, 2.5f);
        g.setColour (lit.withAlpha (0.85f)); g.drawRoundedRectangle (b.reduced (0.5f), 3.0f, 1.0f);
    }
}

bool chainVisible (const juce::Component* c)
{
    for (; c != nullptr; c = c->getParentComponent()) if (! c->isVisible()) return false;
    return true;
}

void setParamGesture (juce::RangedAudioParameter* p, float plain)
{
    if (p == nullptr) return;
    p->beginChangeGesture();
    p->setValueNotifyingHost (p->convertTo0to1 (plain));
    p->endChangeGesture();
}

//==============================================================================
Knob::Knob (JingFangProcessor& p, const juce::String& paramId, const juce::String& l) : proc (p), id (paramId), label (l)
{
    param = proc.apvts.getParameter (id);
    jassert (param != nullptr);
    setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    bipolar = param->getNormalisableRange().start < 0.0f && std::abs (param->convertTo0to1 (0.0f) - 0.5f) < 0.03f;
    attachment = std::make_unique<juce::ParameterAttachment> (*param, [this] (float v) { onParam (v); }, nullptr);
    drawnNorm = targetNorm = param->getValue();
}

Knob::~Knob() { attachment.reset(); }

float Knob::gridStep() const
{
    const auto& r = param->getNormalisableRange();
    const float span = r.end - r.start;
    return r.interval > 0.0f && span > 0.0f ? juce::jmax (1.0e-4f, r.interval / span) : 0.005f;
}

void Knob::glideTo (float n)
{
    targetNorm = n;
    if (held || ! chainVisible (this) || std::abs (n - drawnNorm) < 1.0e-6f) { drawnNorm = n; isGliding = false; }
    else isGliding = true;
    repaint();
}

void Knob::onParam (float plain)
{
    const float n = param->convertTo0to1 (plain);
    if (held) { drawnNorm = targetNorm = n; isGliding = false; repaint(); return; }
    if (forceGlide || proc.glideArmed()) glideTo (n);
    else { drawnNorm = targetNorm = n; isGliding = false; repaint(); }
}

void Knob::tick()
{
    if (! isGliding) return;
    if (held) { drawnNorm = targetNorm; isGliding = false; repaint(); return; }
    const float step = gridStep(), t = targetNorm, v = drawnNorm;
    float move = (t - v) * 0.3f;
    if (std::abs (move) < step) move = t > v ? step : -step;
    float next = v + move;
    if (std::abs (t - v) <= step * 1.01f || (t - next) * (t - v) <= 0.0f) { next = t; isGliding = false; }
    drawnNorm = next;
    repaint();
}

void Knob::setByHand (float n)
{
    n = juce::jlimit (0.0f, 1.0f, n);
    const float plain = param->getNormalisableRange().snapToLegalValue (param->convertFrom0to1 (n));
    if (! gestureOpen) { attachment->beginGesture(); gestureOpen = true; }
    attachment->setValueAsPartOfGesture (plain);
    drawnNorm = targetNorm = param->convertTo0to1 (plain);
    isGliding = false;
    repaint();
}

void Knob::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) return;
    held = true; isGliding = false;
    drawnNorm = targetNorm = param->getValue();
    startNorm = drawnNorm; startY = e.position.y;
}

void Knob::mouseDrag (const juce::MouseEvent& e)
{
    if (! held) return;
    const float scale = juce::jmax (0.25f, juce::Component::getApproximateScaleFactorForComponent (this));
    const float sens = (e.mods.isShiftDown() ? 700.0f : 200.0f) / scale;
    setByHand (startNorm + (startY - e.position.y) / sens);
}

void Knob::mouseUp (const juce::MouseEvent&)
{
    held = false;
    if (gestureOpen) attachment->endGesture();
    gestureOpen = false;
}

void Knob::resetToLoaded()
{
    held = false;
    if (gestureOpen) { attachment->endGesture(); gestureOpen = false; }
    const auto& r = param->getNormalisableRange();
    const float plain = juce::jlimit (r.start, r.end, proc.loadedValue (id));   // asked now: the loaded preset's value
    forceGlide = true;
    setParamGesture (param, plain);
    forceGlide = false;
    const float n = param->getValue();
    if (std::abs (n - targetNorm) > 1.0e-6f) glideTo (n);
}

void Knob::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    if (w.deltaY == 0.0f) return;
    held = true;
    setByHand (param->getValue() + (w.deltaY > 0.0f ? 0.02f : -0.02f));
    held = false;
    if (gestureOpen) attachment->endGesture();
    gestureOpen = false;
}

void Knob::paint (juce::Graphics& g)
{
    // the cap inside its lit value ring; the label is on the panel. The knobs of an oscillator that is off step back with their labels
    bool live = true;
    if (id.startsWith ("osc") && ! id.endsWith (".type"))
        if (auto* type = proc.apvts.getRawParameterValue (id.upToFirstOccurrenceOf (".", true, false) + "type")) live = type->load() > 0.5f;
    const float n = juce::jlimit (0.0f, 1.0f, drawnNorm);
    litKnob (g, getLocalBounds().toFloat(), n, bipolar, hover, held, param->getText (n, 0), live);
}

//==============================================================================
Segments::Segments (JingFangProcessor& p, const juce::String& paramId, juce::StringArray l) : labels (std::move (l))
{
    param = p.apvts.getParameter (paramId);
    attachment = std::make_unique<juce::ParameterAttachment> (*param, [this] (float) { repaint(); }, nullptr);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

int Segments::value() const { return juce::roundToInt (param->convertFrom0to1 (param->getValue())); }

static constexpr float kSegmentPx = 8.6f, kSegmentTrack = 0.04f;

juce::Rectangle<float> Segments::cell (int i) const
{   // the words share the row by their own width, so a long one (LEGATO, KEYSWITCH, NOTCH) is not squeezed beside a short one
    const auto b = getLocalBounds().toFloat().reduced (0.5f, 0.5f).withTrimmedBottom (1.5f);
    const int n = labels.size();
    float total = 0.0f, before = 0.0f, mine = 0.0f;
    for (int k = 0; k < n; ++k)
    {
        const float w = trackedWidth (labels[k], heros (kSegmentPx, true), kSegmentTrack);
        total += w; if (k < i) before += w; if (k == i) mine = w;
    }
    const float pad = (b.getWidth() - total) / (float) juce::jmax (1, n);
    return { b.getX() + before + pad * (float) i, b.getY(), mine + pad, b.getHeight() };
}

void Segments::paint (juce::Graphics& g)
{
    for (int i = 0; i < labels.size(); ++i)
    {
        const auto r = cell (i).reduced (1.5f, 0.0f);
        const bool on = i == value();                              // the lit edge says which one is on
        keyFace (g, r, on, false, false, false);
        g.setColour (on ? Pal::cream : kKeyTextDim.brighter (0.15f));
        drawTracked (g, labels[i], r, heros (kSegmentPx, true), kSegmentTrack, juce::Justification::centred);
    }
}

void Segments::mouseUp (const juce::MouseEvent& e)
{
    if (! contains (e.getPosition())) return;
    for (int i = 0; i < labels.size(); ++i)
        if (const auto r = cell (i); e.position.x >= r.getX() && e.position.x < r.getRight()) { attachment->setValueAsCompleteGesture ((float) i); return; }
}

//==============================================================================
TypeStepper::TypeStepper (JingFangProcessor& p, const juce::String& paramId) : proc (p)
{
    param = p.apvts.getParameter (paramId);
    attachment = std::make_unique<juce::ParameterAttachment> (*param, [this] (float) { repaint(); }, nullptr);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

int TypeStepper::value() const { return juce::roundToInt (param->convertFrom0to1 (param->getValue())); }

static int choiceCount (juce::RangedAudioParameter* p)
{
    const int i = svl::findParam (p->paramID.toStdString());
    return i >= 0 ? svl::paramDefs()[(size_t) i].numNames : 1;
}

static bool isOscType (const juce::RangedAudioParameter* p) { return p->paramID.startsWith ("osc") && p->paramID.endsWith (".type"); }

std::vector<int> TypeStepper::offered() const
{
    std::vector<int> v;
    const int last = isOscType (param) ? (int) svl::OscType::string : choiceCount (param) - 1;
    for (int i = 0; i <= last; ++i) v.push_back (i);
    if (isOscType (param))
        for (int extra : { juce::roundToInt (proc.loadedValue (param->paramID)), value() })
            if (extra > v.back()) v.push_back (extra);
            else if (extra > last && std::find (v.begin(), v.end(), extra) == v.end()) v.insert (v.end() - 1, extra);
    return v;
}

void TypeStepper::step (int d)
{
    const auto v = offered();
    const int n = (int) v.size(), at = (int) (std::find (v.begin(), v.end(), value()) - v.begin());
    attachment->setValueAsCompleteGesture ((float) v[(size_t) (((juce::jmin (at, n - 1) + d) % n + n) % n)]);
}

void TypeStepper::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat().reduced (0.5f);
    keyFace (g, b, false, false, false, false);
    const float h = b.getHeight();
    {
        juce::Path l, r;
        const float cy = b.getCentreY();
        l.addTriangle (b.getX() + h * 0.35f, cy, b.getX() + h * 0.65f, cy - 4.5f, b.getX() + h * 0.65f, cy + 4.5f);
        r.addTriangle (b.getRight() - h * 0.35f, cy, b.getRight() - h * 0.65f, cy - 4.5f, b.getRight() - h * 0.65f, cy + 4.5f);
        g.setColour (kKeyTextDim); g.fillPath (l); g.fillPath (r);
    }
    const int t = value();
    if (! isOscType (param))
    {   // any other choice: just its name
        g.setColour (kKeyText);
        drawTracked (g, param->getCurrentValueAsText().replace ("_", " ").toUpperCase(), b.reduced (h, 0.0f), heros (9.4f, true), 0.08f,
                     juce::Justification::centred);
        return;
    }
    // the wave
    const auto w = juce::Rectangle<float> (b.getX() + h + 4.0f, b.getY() + 5.0f, 26.0f, h - 10.0f);
    juce::Path p;
    const float x0 = w.getX(), x1 = w.getRight(), yT = w.getY(), yB = w.getBottom(), yM = w.getCentreY();
    switch ((svl::OscType) t)
    {
        case svl::OscType::off: p.startNewSubPath (x0, yM); p.lineTo (x1, yM); break;
        case svl::OscType::saw: p.startNewSubPath (x0, yB); p.lineTo (w.getCentreX(), yT); p.lineTo (w.getCentreX(), yB); p.lineTo (x1, yT); break;
        case svl::OscType::square: p.startNewSubPath (x0, yB); p.lineTo (x0, yT); p.lineTo (w.getCentreX(), yT); p.lineTo (w.getCentreX(), yB); p.lineTo (x1, yB); p.lineTo (x1, yT); break;
        case svl::OscType::triangle: p.startNewSubPath (x0, yM); p.lineTo (x0 + w.getWidth() * 0.25f, yT); p.lineTo (x0 + w.getWidth() * 0.75f, yB); p.lineTo (x1, yM); break;
        case svl::OscType::sine:
            p.startNewSubPath (x0, yM);
            for (int i = 1; i <= 24; ++i) p.lineTo (x0 + w.getWidth() * (float) i / 24.0f, yM - std::sin ((float) i / 24.0f * juce::MathConstants<float>::twoPi) * w.getHeight() * 0.5f);
            break;
        case svl::OscType::noiseWhite: case svl::OscType::noisePink:
        {
            juce::Random rnd (t == (int) svl::OscType::noiseWhite ? 7 : 11);
            p.startNewSubPath (x0, yM);
            for (int i = 1; i <= 16; ++i) p.lineTo (x0 + w.getWidth() * (float) i / 16.0f, yM + (rnd.nextFloat() - 0.5f) * w.getHeight() * (t == (int) svl::OscType::noiseWhite ? 1.0f : 0.6f));
            break;
        }
        case svl::OscType::string: case svl::OscType::plucked:
            p.startNewSubPath (x0, yM);
            for (int i = 1; i <= 24; ++i)
            {
                const float f = (float) i / 24.0f;
                p.lineTo (x0 + w.getWidth() * f, yM - std::sin (f * 18.0f) * std::exp (-3.0f * f) * w.getHeight() * 0.5f);
            }
            break;
        case svl::OscType::wind: case svl::OscType::bowed:   // a blown tone: a sine with its octave; a bowed string: a slanted, rounded saw
            p.startNewSubPath (x0, yM);
            for (int i = 1; i <= 24; ++i)
            {
                const float f = (float) i / 24.0f, w1 = f * juce::MathConstants<float>::twoPi;
                const float y = t == (int) svl::OscType::wind ? 0.72f * std::sin (w1) + 0.32f * std::sin (2.0f * w1) : 0.62f * std::sin (2.0f * w1) + 0.31f * std::sin (4.0f * w1) + 0.18f * std::sin (6.0f * w1);
                p.lineTo (x0 + w.getWidth() * f, yM - y * w.getHeight() * 0.5f);
            }
            break;
        default: break;
    }
    g.setColour (kLed);
    g.strokePath (p, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (kKeyText);
    drawTracked (g, param->getCurrentValueAsText().toUpperCase(), { w.getRight() + 6.0f, b.getY(), b.getRight() - h - w.getRight() - 6.0f, h },
                 heros (9.4f, true), 0.08f, juce::Justification::centredLeft);
}

juce::PopupMenu TypeStepper::list() const
{
    juce::PopupMenu m;
    const auto& d = svl::paramDefs()[(size_t) svl::findParam (param->paramID.toStdString())];
    for (int i : offered()) m.addItem (i + 1, juce::String (d.names[i]).replace ("_", " ").toUpperCase(), true, i == value());
    graphite (m);
    return m;
}

void TypeStepper::mouseUp (const juce::MouseEvent& e)
{
    if (! contains (e.getPosition())) return;
    const int h = getHeight();
    if (e.x < h) { step (-1); return; }
    if (e.x > getWidth() - h) { step (1); return; }
    juce::Component::SafePointer<TypeStepper> safe (this);
    list().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [safe] (int r)
    {
        if (safe != nullptr && r > 0) safe->attachment->setValueAsCompleteGesture ((float) (r - 1));
    });
}

//==============================================================================
Lockup::Lockup()
{
    mark = tinted (juce::ImageFileFormat::loadFrom (BinaryData::mark_cream_png, (size_t) BinaryData::mark_cream_pngSize), Pal::cream);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setTooltip ("MANUAL: opens JING FANG's manual in your browser");
}

void Lockup::paint (juce::Graphics& g)
{
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
    g.setOpacity (hover ? 0.75f : 1.0f);
    // icon only (owner 7 Nov 2026), at the right edge where the lockup used to end; the wordmark is no longer drawn
    g.drawImage (mark, markRect(), juce::RectanglePlacement::stretchToFit);
}

//==============================================================================
void Help::open() { opened = true; at = -1; setVisible (true); toFront (false); repaint(); }
void Help::close() { opened = false; at = -1; setVisible (false); if (onClosed) onClosed(); }

juce::Rectangle<int> Help::markerBounds (int i) const
{
    return juce::Rectangle<int> (20, 20).withCentre (entries[(size_t) i].marker);
}

void Help::openTip (int i)
{
    if (i < 0 || i >= count() || ! shown (i)) { at = -1; repaint(); return; }
    at = i;
    layoutTip();
    repaint();
}

void Help::layoutTip()
{
    const auto& e = entries[(size_t) at];
    juce::AttributedString s;
    s.append (e.title + "\n", heros (12.5f, true), Pal::cream);
    s.append (e.text, heros (11.0f), Pal::cream);
    s.setLineSpacing (2.0f);
    const float w = 300.0f;
    layout.createLayout (s, w - 24.0f);
    const int h = (int) std::ceil (layout.getHeight()) + 22;
    // beside the section: below it if there is room inside the panel, else above, else over its lower part
    const auto t = entries[(size_t) at].target;
    juce::Rectangle<int> r (0, 0, (int) w, h);
    r.setX (juce::jlimit (8, getWidth() - (int) w - 8, t.getRight() - (int) w - 20));
    if (t.getBottom() + 8 + h < getHeight() - 8) r.setY (t.getBottom() + 8);
    else if (const int top = juce::jmin (t.getY(), markerBounds (at).getY()); top - 8 - h > 8) r.setY (top - 8 - h);   // its own number stays in sight
    else r.setY (juce::jlimit (8, getHeight() - h - 8, t.getBottom() - h - 8));
    tip = r;
}

void Help::paint (juce::Graphics& g)
{
    if (! opened) return;
    g.fillAll (Pal::ground.withAlpha (0.12f));
    int number = 0;
    for (int i = 0; i < count(); ++i)
    {
        if (! shown (i)) continue;
        const auto m = markerBounds (i).toFloat();
        g.setColour (i == at ? Pal::gold : Pal::ink); g.fillEllipse (m);
        g.setColour (i == at ? Pal::ink : Pal::cream);
        g.setFont (heros (11.0f, true));
        g.drawText (juce::String (++number), m, juce::Justification::centred, false);
    }
    if (at >= 0)
    {
        const auto r = tip.toFloat();
        g.setColour (Pal::ground.withAlpha (0.3f)); g.fillRoundedRectangle (r.translated (2.0f, 3.0f), 5.0f);
        g.setColour (Pal::ink); g.fillRoundedRectangle (r, 5.0f);
        g.setColour (Pal::gold); g.drawRoundedRectangle (r.reduced (0.5f), 5.0f, 1.0f);
        layout.draw (g, r.reduced (12.0f, 11.0f));
    }
}

void Help::mouseDown (const juce::MouseEvent& e)
{
    for (int i = 0; i < count(); ++i)
        if (shown (i) && markerBounds (i).expanded (3).contains (e.getPosition())) { openTip (i == at ? -1 : i); return; }
    if (at >= 0 && tip.contains (e.getPosition())) { openTip (-1); return; }
    close();
}

//==============================================================================
void PanelKey::paint (juce::Graphics& g)
{
    const bool on = isOn && isOn();
    auto b = getLocalBounds().toFloat().reduced (0.5f).withTrimmedBottom (1.5f);
    const bool led = isOn != nullptr && arrow == 0;
    // the word sits in the middle of the key; the lamp only where the key has room for it beside the word
    const bool lamp = led && (b.getWidth() - trackedWidth (text, heros (fontPx, true), 0.08f)) * 0.5f >= 15.0f;
    keyFace (g, b, on, hover, down, lamp, lit);
    if (down) b = b.translated (0.0f, 1.0f);
    g.setColour (on ? Pal::cream : (arrow != 0 ? kKeyText : kKeyText.withAlpha (0.86f)));
    if (arrow != 0)
    {
        juce::Path t;
        const float cx = b.getCentreX(), cy = b.getCentreY(), a = (float) arrow;
        t.addTriangle (cx + 4.0f * a, cy, cx - 3.5f * a, cy - 5.0f, cx - 3.5f * a, cy + 5.0f);
        g.fillPath (t);
        return;
    }
    drawTracked (g, text, b, heros (fontPx, true), 0.08f, juce::Justification::centred);
}
} // namespace jfui
