// Reads the finished drawing of a component: every text with every letter's place, which letters are painted over, which are cut off by the edge
// of their own room. Written for FARABI's panel check (22 Dec 2026), copied here for JING FANG's.
#pragma once
#include <JuceHeader.h>
#include <map>
#include <vector>

namespace textwatch
{
//==============================================================================
/** draws like the window does and remembers every letter: which of them the finished picture still shows, which texts touch, which letters the
    edge of their own room cuts off. No control has to announce its texts for this */
class TextWatch : public juce::LowLevelGraphicsSoftwareRenderer
{
    using Base = juce::LowLevelGraphicsSoftwareRenderer;
public:
    struct Letter { juce::Rectangle<float> r; bool covered = false; };
    struct Text { juce::String words, face; std::vector<Letter> letters; juce::Rectangle<float> box; bool cut = false; };
    std::vector<Text> texts;
    explicit TextWatch (const juce::Image& im) : Base (im) {}

    void setOrigin (juce::Point<int> o) override { now.at = juce::AffineTransform::translation (o.toFloat()).followedBy (now.at); Base::setOrigin (o); }
    void addTransform (const juce::AffineTransform& t) override { now.at = t.followedBy (now.at); Base::addTransform (t); }
    void saveState() override { kept.push_back (now); Base::saveState(); }
    void restoreState() override { now = kept.back(); kept.pop_back(); Base::restoreState(); }
    void beginTransparencyLayer (float o) override { kept.push_back (now); now.layer = true; Base::beginTransparencyLayer (o); }
    void endTransparencyLayer() override { now = kept.back(); kept.pop_back(); Base::endTransparencyLayer(); }
    void setFill (const juce::FillType& f) override { now.solid = f.isColour() && f.colour.isOpaque(); now.unseen = f.isColour() && f.colour.isTransparent(); Base::setFill (f); }
    void setOpacity (float o) override { now.solid = now.solid && o >= 1.0f; Base::setOpacity (o); }
    void fillRect (const juce::Rectangle<int>& r, bool replace) override { cover (r.toFloat()); Base::fillRect (r, replace); }
    void fillRect (const juce::Rectangle<float>& r) override { cover (r); Base::fillRect (r); }
    void fillRectList (const juce::RectangleList<float>& l) override { for (auto& r : l) cover (r); Base::fillRectList (l); }
    void fillPath (const juce::Path& p, const juce::AffineTransform& t) override
    {
        if (now.solid && ! now.layer) { const auto full = t.followedBy (now.at); hide (p.getBoundsTransformed (full).getIntersection (room()), &p, full.inverted()); }
        Base::fillPath (p, t);
    }
    void drawGlyphs (juce::Span<const uint16_t> ids, juce::Span<const juce::Point<float>> places, const juce::AffineTransform& t) override
    {
        Base::drawGlyphs (ids, places, t);
        if (now.unseen) return;                                                                // a transparent label for screen readers
        const auto face = getFont().getTypefacePtr();
        const float h = getFont().getHeightInPoints(), w = h * getFont().getHorizontalScale();
        const auto inside = room();
        Text x; x.face = getFont().getTypefaceName();
        for (size_t i = 0; i < ids.size(); ++i)
        {
            x.words << letterOf (*face, ids[i]);
            const auto g = face->getGlyphBounds (ids[i]);
            if (g.isEmpty()) continue;                                                         // a space
            const auto r = g.transformedBy (juce::AffineTransform::scale (w, h).translated (places[i]).followedBy (t).followedBy (now.at));
            x.cut = x.cut || ! inside.expanded (0.6f).contains (r);
            if (! r.intersects (inside)) continue;
            x.box = x.letters.empty() ? r : x.box.getUnion (r);
            x.letters.push_back ({ r });
        }
        if (! x.letters.empty()) texts.push_back (std::move (x));
    }

private:
    struct Now { juce::AffineTransform at; bool solid = true, layer = false, unseen = false; } now;
    std::vector<Now> kept;
    juce::Rectangle<float> room() const { return getClipBounds().toFloat().transformedBy (now.at); }
    void cover (const juce::Rectangle<float>& r) { if (now.solid && ! now.layer) hide (r.transformedBy (now.at).getIntersection (room()), nullptr, {}); }
    void hide (juce::Rectangle<float> where, const juce::Path* p, const juce::AffineTransform& back)
    {
        if (where.isEmpty()) return;
        for (auto& t : texts)
            if (t.box.intersects (where))
                for (auto& l : t.letters)
                    if (! l.covered && where.contains (l.r))
                    {
                        const auto in = [&] (juce::Point<float> c) { return p == nullptr || p->contains (c.transformedBy (back)); };
                        l.covered = in (l.r.getTopLeft()) && in (l.r.getTopRight()) && in (l.r.getBottomLeft()) && in (l.r.getBottomRight());
                    }
    }
    // The letters a glyph stands for. A ligature (Windows' shaper draws "fi" in "file" as one glyph, the Mac's does not) gives
    // back its letters, so the words read the same on both systems.
    static juce::String letterOf (const juce::Typeface& f, int glyph)
    {
        static std::map<juce::String, std::map<int, juce::String>> known;
        auto& m = known[f.getName() + f.getStyle()];
        if (m.empty())
        {
            const std::pair<juce::juce_wchar, const char*> ligatures[] { { 0xFB00, "ff" }, { 0xFB01, "fi" }, { 0xFB02, "fl" }, { 0xFB03, "ffi" }, { 0xFB04, "ffl" } };
            for (auto& [c, letters] : ligatures) if (const auto g = f.getNominalGlyphForCodepoint (c)) m[(int) *g] = letters;
            for (juce::juce_wchar c = 0x2300; c >= 32; --c) if (const auto g = f.getNominalGlyphForCodepoint (c)) m[(int) *g] = juce::String::charToString (c);
        }
        const auto i = m.find (glyph);
        return i != m.end() ? i->second : juce::String ("?");
    }
};

inline std::vector<TextWatch::Text> textsOf (juce::Component& c, juce::Rectangle<int> only = {})
{
    const juce::Image im (juce::Image::ARGB, c.getWidth(), c.getHeight(), true, juce::SoftwareImageType());
    TextWatch w (im);
    juce::Graphics g (w);
    if (! only.isEmpty()) g.reduceClipRegion (only);
    c.paintEntireComponent (g, true);
    return std::move (w.texts);
}

/** the pairs of texts whose letters touch in the finished picture */
inline juce::StringArray touching (const std::vector<TextWatch::Text>& ts)
{
    juce::StringArray out;
    for (size_t i = 0; i < ts.size(); ++i)
        for (size_t j = i + 1; j < ts.size(); ++j)
        {
            if (! ts[i].box.intersects (ts[j].box)) continue;
            bool hit = false;
            for (auto& a : ts[i].letters) for (auto& b : ts[j].letters)
                if (! a.covered && ! b.covered) { const auto c = a.r.getIntersection (b.r); hit = hit || (c.getWidth() > 0.4f && c.getHeight() > 0.4f); }
            if (hit) out.add ("'" + ts[i].words + "' and '" + ts[j].words + "'");
        }
    return out;
}

/** a number with three or more places after its point ("261.626") */
inline bool tooLongNumber (const juce::String& s)
{
    for (int i = s.indexOfChar ('.'); i >= 0; i = s.indexOfChar (i + 1, '.'))
        if (i > 0 && juce::CharacterFunctions::isDigit (s[i - 1]) && s.substring (i + 1, i + 4).length() == 3 && s.substring (i + 1, i + 4).containsOnly ("0123456789")) return true;
    return false;
}
} // namespace textwatch
