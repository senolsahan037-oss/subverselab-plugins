#include "ScoreSheet.h"
#include "../Ui.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace svlscore::ui
{
// ---------------------------------------------------------------------------------------------------------- glyphs
namespace
{
juce::Font font (bool isBold, float height) { return jfui::heros (height, isBold); }

juce::Path smooth (const std::vector<juce::Point<float>>& p)       // Catmull-Rom through points as cubic Beziers
{
    juce::Path path;
    if (p.size() < 2) return path;
    path.startNewSubPath (p[0]);
    for (size_t i = 0; i + 1 < p.size(); ++i)
    {
        auto p0 = p[i == 0 ? 0 : i - 1], p1 = p[i], p2 = p[i + 1], p3 = p[i + 2 < p.size() ? i + 2 : i + 1];
        path.cubicTo (p1 + (p2 - p0) / 6.0f, p2 - (p3 - p1) / 6.0f, p2);
    }
    return path;
}

void stroke (juce::Graphics& g, const juce::Path& p, float w)
{
    g.strokePath (p, juce::PathStrokeType (w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void head (juce::Graphics& g, float x, float y, float sp, bool hollow, bool whole)
{
    const float w = (whole ? 1.5f : 1.18f) * sp, h = (whole ? 0.95f : 0.88f) * sp;
    const float cx = x + w * 0.5f;
    juce::Path p;
    p.addEllipse (cx - w * 0.5f, y - h * 0.5f, w, h);
    if (! whole) p.applyTransform (juce::AffineTransform::rotation (-0.33f, cx, y));
    if (hollow)
    {
        juce::Path in;
        const float iw = whole ? w * 0.42f : w * 0.72f, ih = whole ? h * 0.62f : h * 0.42f;
        in.addEllipse (cx - iw * 0.5f, y - ih * 0.5f, iw, ih);
        in.applyTransform (juce::AffineTransform::rotation (whole ? 0.9f : -0.55f, cx, y));
        p.addPath (in);
        p.setUsingNonZeroWinding (false);
    }
    g.fillPath (p);
}

void bar (juce::Graphics& g, float x0, float y0, float x1, float y1, float t)     // parallelogram, thickness t downwards
{
    juce::Path p;
    p.startNewSubPath (x0, y0); p.lineTo (x1, y1); p.lineTo (x1, y1 + t); p.lineTo (x0, y0 + t); p.closeSubPath();
    g.fillPath (p);
}

// sharp family: `stems` 1 or 2 vertical strokes crossed by `bars` 1 or 2 slanted bars
void sharpLike (juce::Graphics& g, float cx, float y, float sp, int stems, int bars, float scale)
{
    const float s = sp * scale;
    float half;
    if (stems == 2)
    {
        g.fillRect (cx - 0.28f * s, y - 1.25f * s, 0.11f * s, 2.4f * s);
        g.fillRect (cx + 0.17f * s, y - 1.4f * s, 0.11f * s, 2.4f * s);
        half = 0.55f * s;
    }
    else
    {
        g.fillRect (cx - 0.055f * s, y - 1.3f * s, 0.11f * s, 2.6f * s);
        half = 0.45f * s;
    }
    if (bars == 2)
    {
        bar (g, cx - half, y - 0.38f * s, cx + half, y - 0.62f * s, 0.22f * s);
        bar (g, cx - half, y + 0.42f * s, cx + half, y + 0.18f * s, 0.22f * s);
    }
    else
        bar (g, cx - half, y + 0.05f * s, cx + half, y - 0.25f * s, 0.24f * s);
}

// the body of a flat: stem and bowl; returns the stem's x
float flatBody (juce::Graphics& g, float cx, float y, float sp, float scale)
{
    const float s = sp * scale, x = cx - 0.32f * s;
    g.fillRect (x - 0.06f * s, y - 2.0f * s, 0.12f * s, 2.55f * s);
    juce::Path b;
    b.startNewSubPath (x, y + 0.5f * s);
    b.cubicTo (x + 0.75f * s, y + 0.0f * s, x + 0.85f * s, y - 0.75f * s, x + 0.25f * s, y - 0.55f * s);
    b.cubicTo (x + 0.05f * s, y - 0.48f * s, x, y - 0.3f * s, x, y - 0.2f * s);
    stroke (g, b, 0.2f * s);
    return x;
}

void naturalSign (juce::Graphics& g, float cx, float y, float sp)
{
    g.fillRect (cx - 0.3f * sp, y - 1.35f * sp, 0.11f * sp, 2.0f * sp);
    g.fillRect (cx + 0.2f * sp, y - 0.65f * sp, 0.11f * sp, 2.0f * sp);
    bar (g, cx - 0.3f * sp, y - 0.25f * sp, cx + 0.3f * sp, y - 0.45f * sp, 0.22f * sp);
    bar (g, cx - 0.3f * sp, y + 0.45f * sp, cx + 0.3f * sp, y + 0.25f * sp, 0.22f * sp);
}

float glyphWidth (int kind, int residual)
{
    return (std::abs (kind) == 9 ? 1.9f : 1.35f) + (residual != 0 ? 0.55f : 0.0f);
}

// treble clef around the G line (gy), left edge x
void gClef (juce::Graphics& g, float x, float gy, float sp)
{
    auto P = [&] (float a, float b) { return juce::Point<float> (x + a * sp, gy + b * sp); };
    auto curl = smooth ({ P (1.25f, 0.55f), P (0.75f, 0.6f), P (0.55f, 0.05f), P (0.95f, -0.6f), P (1.7f, -0.55f), P (2.05f, 0.25f),
                          P (1.6f, 1.05f), P (0.7f, 1.1f), P (0.0f, 0.35f), P (0.15f, -0.9f), P (1.0f, -2.0f), P (1.75f, -3.2f),
                          P (1.6f, -4.35f), P (1.15f, -4.55f), P (0.85f, -3.7f), P (0.95f, -2.0f), P (1.3f, 0.6f), P (1.45f, 2.0f),
                          P (1.15f, 2.65f), P (0.6f, 2.5f) });
    stroke (g, curl, 0.2f * sp);
    stroke (g, smooth ({ P (1.0f, -2.2f), P (1.15f, -0.6f), P (1.32f, 0.9f) }), 0.3f * sp);
    g.fillEllipse (P (0.25f, 2.0f).x, P (0.25f, 2.0f).y, 0.7f * sp, 0.7f * sp);
}

// bass clef around the F line (fy)
void fClef (juce::Graphics& g, float x, float fy, float sp)
{
    auto P = [&] (float a, float b) { return juce::Point<float> (x + a * sp, fy + b * sp); };
    g.fillEllipse (P (0.15f, -0.4f).x, P (0.15f, -0.4f).y, 0.75f * sp, 0.75f * sp);
    stroke (g, smooth ({ P (0.4f, -0.35f), P (1.0f, -0.95f), P (1.9f, -0.75f), P (2.25f, 0.2f), P (1.85f, 1.4f), P (0.9f, 2.45f), P (0.1f, 2.95f) }), 0.28f * sp);
    g.fillEllipse (P (2.6f, -0.65f).x, P (2.6f, -0.65f).y, 0.36f * sp, 0.36f * sp);
    g.fillEllipse (P (2.6f, 0.3f).x, P (2.6f, 0.3f).y, 0.36f * sp, 0.36f * sp);
}

void flag (juce::Graphics& g, float sx, float sy, bool up, int n, float sp)
{
    const float d = up ? 1.0f : -1.0f;
    for (int i = 0; i < n; ++i)
    {
        const float y = sy + d * (float) i * 0.85f * sp, L = (i + 1 == n ? 3.0f : 2.2f) * sp;
        juce::Path p;
        p.startNewSubPath (sx, y);
        p.cubicTo (sx + 0.15f * sp, y + d * 1.0f * sp, sx + 1.3f * sp, y + d * 1.35f * sp, sx + 0.95f * sp, y + d * L);
        p.cubicTo (sx + 1.05f * sp, y + d * (L - 1.1f * sp), sx + 0.25f * sp, y + d * 1.55f * sp, sx, y + d * 1.25f * sp);
        p.closeSubPath();
        g.fillPath (p);
    }
}

void rest (juce::Graphics& g, const Value& v, float x, float mid, float sp)     // mid = y of the middle line
{
    const std::string t = v.type;
    if (t == "whole") g.fillRect (x, mid - 1.0f * sp, 1.25f * sp, 0.5f * sp);
    else if (t == "half") g.fillRect (x, mid - 0.5f * sp, 1.25f * sp, 0.5f * sp);
    else if (t == "quarter")
    {
        const float cx = x + 0.45f * sp;
        juce::Path p;
        p.startNewSubPath (cx - 0.25f * sp, mid - 1.5f * sp);
        p.lineTo (cx + 0.4f * sp, mid - 0.75f * sp);
        p.lineTo (cx - 0.25f * sp, mid - 0.05f * sp);
        p.lineTo (cx + 0.4f * sp, mid + 0.7f * sp);
        p.cubicTo (cx - 0.4f * sp, mid + 0.35f * sp, cx - 0.5f * sp, mid + 1.0f * sp, cx - 0.05f * sp, mid + 1.4f * sp);
        g.strokePath (p, juce::PathStrokeType (0.3f * sp, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
    }
    else
    {
        const int n = t == "eighth" ? 1 : t == "16th" ? 2 : 3;
        const float top = mid - 0.6f * sp;
        const float x1 = x + 1.0f * sp, x0 = x1 - 0.35f * sp * (float) n - 0.45f * sp;
        g.drawLine (x1, top - 0.1f * sp, x0, top + (0.9f + (float) n) * sp, 0.14f * sp);
        for (int i = 0; i < n; ++i)
        {
            const float yy = top + (float) i * sp, xs = x1 - 0.3f * sp * (float) i;
            g.fillEllipse (xs - 0.95f * sp, yy - 0.12f * sp, 0.5f * sp, 0.5f * sp);
            juce::Path hook;
            hook.startNewSubPath (xs - 0.7f * sp, yy + 0.3f * sp);
            hook.quadraticTo (xs - 0.3f * sp, yy + 0.4f * sp, xs, yy - 0.05f * sp);
            stroke (g, hook, 0.14f * sp);
        }
    }
}

int levelOf (const Value& v)
{
    const std::string t = v.type;
    return t == "eighth" ? 1 : t == "16th" ? 2 : t == "32nd" ? 3 : 0;
}

const int kSharpOrder[7] = { 3, 0, 4, 1, 5, 2, 6 };       // F C G D A E B as letter index C=0
const int kFlatOrder[7] = { 6, 2, 5, 1, 4, 0, 3 };        // B E A D G C F
} // namespace

// The accidentals. 12-equal: sharp = kind +8, flat = kind -8 (the big mucenneb signs ARE the ordinary sharp and flat). The komas:
//   +1 koma sharp: one stem, one slanted bar (small)       -1 koma flat: small flat struck by a slash
//   +4 bakiye sharp: one stem, two bars                    -4 bakiye flat: flat, a slash through the stem
//   +5 kucuk mucenneb sharp: two stems, one bar            -5 kucuk mucenneb flat: flat with a tick left of the stem
//   +8 buyuk mucenneb sharp: the ordinary sharp            -8 buyuk mucenneb flat: the ordinary flat
//   +9 tanini sharp: double sharp (an x)                   -9 tanini flat: two flats
// A step the AEU set has no sign for (2, 3, 6, 7 commas) is drawn with the nearest sign and a small + or - (one comma more / less).
void Sheet::drawAccidental (juce::Graphics& g, int kind, int residual, float cx, float y, float sp)
{
    const float gw = glyphWidth (kind, residual) * sp;
    const float c = residual != 0 ? cx - 0.2f * sp : cx;       // the sign slides left to make room for the residual mark
    (void) gw;
    switch (kind)
    {
        case 0: naturalSign (g, c, y, sp); break;
        case 8: sharpLike (g, c, y, sp, 2, 2, 1.0f); break;
        case 5: sharpLike (g, c, y, sp, 2, 1, 1.0f); break;
        case 4: sharpLike (g, c, y, sp, 1, 2, 1.0f); break;
        case 1: sharpLike (g, c, y, sp, 1, 1, 0.85f); break;
        case 9:
        {
            const float r = 0.45f * sp;
            g.drawLine (c - r, y - r, c + r, y + r, 0.24f * sp);
            g.drawLine (c - r, y + r, c + r, y - r, 0.24f * sp);
            for (float sx : { -1.0f, 1.0f })
                for (float sy : { -1.0f, 1.0f })
                    g.fillRect (c + sx * r - 0.15f * sp, y + sy * r - 0.15f * sp, 0.3f * sp, 0.3f * sp);
            break;
        }
        case -8: flatBody (g, c, y, sp, 1.0f); break;
        case -4:
        {
            const float x = flatBody (g, c, y, sp, 1.0f);
            g.drawLine (x - 0.4f * sp, y - 0.05f * sp, x + 0.45f * sp, y - 0.95f * sp, 0.13f * sp);
            break;
        }
        case -5:
        {
            const float x = flatBody (g, c, y, sp, 1.0f);
            g.fillRect (x - 0.55f * sp, y - 1.7f * sp, 0.5f * sp, 0.12f * sp);
            break;
        }
        case -1:
        {
            const float x = flatBody (g, c, y, sp, 0.82f);
            g.drawLine (x - 0.35f * sp, y - 0.05f * sp, x + 0.4f * sp, y - 0.8f * sp, 0.12f * sp);
            break;
        }
        case -9:
            flatBody (g, c - 0.42f * sp, y, sp, 0.9f);
            flatBody (g, c + 0.4f * sp, y, sp, 0.9f);
            break;
        default: break;
    }
    if (residual != 0)
    {
        const float mx = c + 0.82f * sp, my = y - 1.35f * sp, r = 0.26f * sp;
        g.drawLine (mx - r, my, mx + r, my, 0.12f * sp);
        if (residual > 0) g.drawLine (mx, my - r, mx, my + r, 0.12f * sp);
    }
}

// ---------------------------------------------------------------------------------------------------------- build
float Sheet::Measure::natural (float s) const
{
    float w = 1.4f * s + 0.8f * s;
    for (size_t i = 0; i < slotW.size(); ++i) w += slotW[i] + slotPad[i];
    return w;
}

Sheet::Sheet (const Piece& p) : piece (p), L (p.layout), bass (p.bass)
{
    refIndex = bass ? diatonicIndex ('G', 2) : diatonicIndex ('E', 4);
    buildEvents();
}

void Sheet::buildEvents()
{
    const bool e53 = L.edo == Edo::E53;
    const int nM = L.nMeasures;
    measures.assign ((size_t) nM, {});
    voicesIn.assign ((size_t) nM, 0);
    for (size_t vi = 0; vi < L.voices.size(); ++vi)
        for (int m = 0; m < nM; ++m)
            for (auto& e : L.voices[vi][(size_t) m])
                if (! e.pitches.empty()) voicesIn[(size_t) m] = std::max (voicesIn[(size_t) m], (int) vi + 1);

    int keyAlt[7] = { 0, 0, 0, 0, 0, 0, 0 };
    for (int i = 0; i < std::abs (L.fifths); ++i) keyAlt[L.fifths > 0 ? kSharpOrder[i] : kFlatOrder[i]] = L.fifths > 0 ? 1 : -1;
    minPos = 0; maxPos = 8;

    for (int m = 0; m < nM; ++m)
    {
        const int nv = std::max (1, voicesIn[(size_t) m]);
        for (size_t vi = 0; vi < L.voices.size(); ++vi)
        {
            const auto& list = L.voices[vi][(size_t) m];
            const bool hasNotes = std::any_of (list.begin(), list.end(), [] (const Event& e) { return ! e.pitches.empty(); });
            if ((int) vi > 0 && ! hasNotes) continue;
            for (auto& e : list)
            {
                Ev v; v.e = e; v.voice = (int) vi; v.measure = m;
                for (int id : e.pitches)
                {
                    const auto sp = spell (id, L.edo, L.flats);
                    Head h; h.pos = diatonicIndex (sp.step, sp.octave) - refIndex; h.id = id; h.acc = sp.acc;
                    v.heads.push_back (h);
                    minPos = std::min (minPos, h.pos); maxPos = std::max (maxPos, h.pos);
                }
                std::sort (v.heads.begin(), v.heads.end(), [] (const Head& a, const Head& b) { return a.pos < b.pos; });
                v.level = v.note() ? levelOf (*e.v) : 0;
                if (v.note())
                {
                    if (nv > 1) v.stemUp = vi == 0;
                    else v.stemUp = (v.heads.back().pos - 4) <= (4 - v.heads.front().pos);
                }
                measures[(size_t) m].evs.push_back ((int) evs.size());
                evs.push_back (v);
            }
        }
        // accidentals, in time order across voices: a sign where the pitch differs from what this letter / octave last was in the bar
        auto& me = measures[(size_t) m].evs;
        std::vector<int> order (me.begin(), me.end());
        std::stable_sort (order.begin(), order.end(), [&] (int a, int b) { return evs[(size_t) a].e.t < evs[(size_t) b].e.t; });
        std::map<int, int> state;
        for (int i : order)
        {
            auto& v = evs[(size_t) i];
            for (auto& h : v.heads)
            {
                const int d = h.pos + refIndex;
                const int cur = state.count (d) ? state[d] : (e53 ? 0 : keyAlt[((d % 7) + 7) % 7]);
                if (! v.e.tieStop && h.acc != cur) h.accShown = h.acc;
                state[d] = h.acc;
            }
            for (size_t k = 1; k < v.heads.size(); ++k) v.heads[k].shifted = false;
            if (v.stemUp)
                for (size_t k = 1; k < v.heads.size(); ++k)
                    v.heads[k].shifted = v.heads[k].pos - v.heads[k - 1].pos == 1 && ! v.heads[k - 1].shifted;
            else
                for (size_t k = v.heads.size(); k-- > 1;)
                    v.heads[k - 1].shifted = v.heads[k].pos - v.heads[k - 1].pos == 1 && ! v.heads[k].shifted;
        }
        auto& M = measures[(size_t) m];
        for (int i : M.evs) M.slotT.push_back (evs[(size_t) i].e.t);
        std::sort (M.slotT.begin(), M.slotT.end());
        M.slotT.erase (std::unique (M.slotT.begin(), M.slotT.end()), M.slotT.end());
        const int mEnd = (m + 1) * kMeasure;
        for (size_t s = 0; s < M.slotT.size(); ++s)
        {
            const int d = (s + 1 < M.slotT.size() ? M.slotT[s + 1] : mEnd) - M.slotT[s];
            float w = 1.15f + 1.05f * std::log2 (1.0f + (float) d / 3.0f), pad = 0.0f;
            for (int i : M.evs)
            {
                auto& v = evs[(size_t) i];
                if (v.e.t != M.slotT[s]) continue;
                v.slot = (int) s;
                if (v.e.v->dots) w += 0.5f;
                if (std::any_of (v.heads.begin(), v.heads.end(), [] (const Head& h) { return h.shifted; })) w += 0.9f;
                float need = 0.0f; int nAcc = 0;
                for (auto& h : v.heads)
                    if (h.accShown != 99)
                    {
                        ++nAcc;
                        const auto gl = e53 ? accGlyph (h.accShown) : AccGlyph { h.accShown > 0 ? 8 : (h.accShown < 0 ? -8 : 0), 0 };
                        need = std::max (need, glyphWidth (e53 && h.accShown == 0 ? 0 : gl.kind, gl.residual));
                    }
                pad = std::max (pad, nAcc == 0 ? 0.0f : nAcc == 1 ? need + 0.35f : 2.0f * need + 0.5f);
            }
            M.slotW.push_back (w);
            M.slotPad.push_back (pad);
        }
    }

    for (size_t vi = 0; vi < L.voices.size(); ++vi)
    {
        int last = -1;
        for (int i = 0; i < (int) evs.size(); ++i)
            if (evs[(size_t) i].voice == (int) vi)
            {
                if (last >= 0 && evs[(size_t) last].e.t + evs[(size_t) last].e.v->units == evs[(size_t) i].e.t)
                { evs[(size_t) last].next = i; evs[(size_t) i].prev = last; }
                last = i;
            }
    }

    // beams: notes of an 8th or shorter inside one beat, per voice and measure
    for (int m = 0; m < nM; ++m)
        for (size_t vi = 0; vi < L.voices.size(); ++vi)
        {
            std::vector<int> group; int beat = -1;
            auto close = [&]
            {
                if (group.size() >= 2)
                {
                    Beam b; b.evs = group;
                    if (voicesIn[(size_t) m] > 1) b.up = vi == 0;
                    else
                    {
                        int hi = -100, lo = 100;
                        for (int i : group) { hi = std::max (hi, evs[(size_t) i].heads.back().pos); lo = std::min (lo, evs[(size_t) i].heads.front().pos); }
                        b.up = (hi - 4) <= (4 - lo);
                    }
                    for (int i : group) { evs[(size_t) i].beam = (int) beams.size(); evs[(size_t) i].stemUp = b.up; b.triplet |= evs[(size_t) i].e.v->triplet; }
                    beams.push_back (b);
                }
                group.clear(); beat = -1;
            };
            for (int i : measures[(size_t) m].evs)
            {
                auto& v = evs[(size_t) i];
                if (v.voice != (int) vi) continue;
                const int inBar = v.e.t % kMeasure, b = inBar / kUnitsPerQuarter;
                const bool ok = v.note() && v.level >= 1 && inBar + v.e.v->units <= (b + 1) * kUnitsPerQuarter;
                if (! ok) { close(); continue; }
                if (b != beat) close();
                group.push_back (i); beat = b;
            }
            close();
        }
}

Sheet::Stats Sheet::stats() const
{
    Stats s;
    std::set<int> kinds;
    const bool e53 = L.edo == Edo::E53;
    for (auto& v : evs)
    {
        if (! v.note()) { ++s.rests; continue; }
        if (v.e.tieStart) ++s.ties;
        for (auto& h : v.heads)
        {
            ++s.heads;
            if (h.accShown == 99) continue;
            if (h.accShown == 0) { ++s.naturals; continue; }
            ++s.accidentals;
            const auto gl = e53 ? accGlyph (h.accShown) : AccGlyph { h.accShown > 0 ? 8 : -8, 0 };
            kinds.insert (gl.kind);
            if (gl.residual != 0) ++s.residuals;
        }
    }
    s.beams = (int) beams.size();
    s.glyphKinds.assign (kinds.begin(), kinds.end());
    return s;
}

// ---------------------------------------------------------------------------------------------------------- layout
float Sheet::layout (float width, float s)
{
    sp = s;
    staffTop = (5.4f + (float) std::max (0, (maxPos - 8 + 1) / 2)) * sp;
    const float below = (3.4f + (float) std::max (0, (-minPos + 1) / 2)) * sp;
    systemH = staffTop + 4.0f * sp + below;

    systems.clear();
    systemOf.assign (measures.size(), 0);
    const float keyW = (float) std::abs (L.fifths) * 1.0f * sp;
    int m = 0;
    while (m < (int) measures.size())
    {
        System sy; sy.first = m; sy.showTime = systems.empty();
        sy.header = 0.8f * sp + 3.2f * sp + keyW + 0.6f * sp + (sy.showTime ? 2.6f * sp : 0.0f) + 0.4f * sp;
        float used = sy.header;
        int last = m;
        for (int k = m; k < (int) measures.size(); ++k)
        {
            const float w = measures[(size_t) k].natural (1.0f) * sp;
            if (k > m && used + w > width) break;
            used += w; last = k;
        }
        sy.last = last;
        sy.top = (float) systems.size() * systemH;
        for (int k = sy.first; k <= sy.last; ++k) systemOf[(size_t) k] = (int) systems.size();
        systems.push_back (sy);
        m = last + 1;
    }
    for (size_t i = 0; i < systems.size(); ++i) placeSystem (systems[i], width, i + 1 == systems.size());
    totalHeight = (float) systems.size() * systemH;
    return totalHeight;
}

void Sheet::placeSystem (System& s, float width, bool lastSystem)
{
    float flex = 0, fixed = 0;
    for (int k = s.first; k <= s.last; ++k)
    {
        auto& M = measures[(size_t) k];
        fixed += 2.2f * sp;
        for (size_t i = 0; i < M.slotW.size(); ++i) { flex += M.slotW[i] * sp; fixed += M.slotPad[i] * sp; }
    }
    float f = flex > 0 ? (width - s.header - fixed) / flex : 1.0f;
    if (lastSystem) f = std::min (f, 1.15f);
    f = std::max (f, 0.6f);
    float x = s.header;
    for (int k = s.first; k <= s.last; ++k)
    {
        auto& M = measures[(size_t) k];
        M.x = x;
        float cx = x + 1.4f * sp;
        std::vector<float> slotX;
        for (size_t i = 0; i < M.slotW.size(); ++i)
        {
            cx += M.slotPad[i] * sp;
            slotX.push_back (cx);
            cx += M.slotW[i] * sp * f;
        }
        M.w = cx + 0.8f * sp - x;
        for (int i : M.evs)
        {
            auto& v = evs[(size_t) i];
            v.x = slotX[(size_t) v.slot];
            if (! v.note() && v.e.v->units == kMeasure) v.x = x + M.w * 0.5f - 0.62f * sp;     // a whole-bar rest sits in the middle
        }
        x += M.w;
    }
    s.width = x;
    computeStems (s.first, s.last);
}

void Sheet::computeStems (int firstMeasure, int lastMeasure)
{
    for (int k = firstMeasure; k <= lastMeasure; ++k)
        for (int i : measures[(size_t) k].evs)
        {
            auto& v = evs[(size_t) i];
            if (! v.note() || v.beam >= 0) continue;
            const float len = (3.5f + 0.5f * (float) std::max (0, v.level - 1)) * sp;
            if (v.stemUp) v.stemEnd = std::min (staffY (v.heads.back().pos) - len, staffY (4));
            else v.stemEnd = std::max (staffY (v.heads.front().pos) + len, staffY (4));
        }
    for (auto& b : beams)
    {
        const int m0 = evs[(size_t) b.evs.front()].measure;
        if (m0 < firstMeasure || m0 > lastMeasure) continue;
        auto& a = evs[(size_t) b.evs.front()];
        auto& z = evs[(size_t) b.evs.back()];
        int maxLevel = 1;
        for (int i : b.evs) maxLevel = std::max (maxLevel, evs[(size_t) i].level);
        // The shortest stem of a group: 3 spaces for one beam, a quarter space more per extra beam (kShortestStem; checked by
        // score_check "beams"). Fixed 13 Dec 2026: the port started the beam at the FIRST note's ideal end and only pushed it
        // outwards, with a minimum (3.75 spaces for 16ths) longer than a normal stem, so a group whose nearest note was not the
        // first one hung ~1 space too far from its heads (score_seq@2x, the last 16th group below the staff). Now the beam is
        // laid at the slope and then brought as close as the shortest stem allows, measured on every note of the group.
        const float minLen = shortestStem (maxLevel) * sp;
        auto ideal = [&] (const Ev& v) { return b.up ? staffY (v.heads.back().pos) - 3.5f * sp : staffY (v.heads.front().pos) + 3.5f * sp; };
        const float xa = stemX (a), xz = stemX (z);
        const float dy = juce::jlimit (-1.0f * sp, 1.0f * sp, ideal (z) - ideal (a));
        b.x0 = xa;
        b.slope = xz > xa ? dy / (xz - xa) : 0.0f;
        b.y0 = b.up ? 1.0e9f : -1.0e9f;
        for (int i : b.evs)
        {
            auto& v = evs[(size_t) i];
            const float dx = stemX (v) - xa;
            // the stem side head + the shortest stem, and every stem reaches the middle line (notes on ledger lines)
            const float need = b.up ? std::min (staffY (v.heads.back().pos) - minLen, staffY (4))
                                    : std::max (staffY (v.heads.front().pos) + minLen, staffY (4));
            b.y0 = b.up ? std::min (b.y0, need - b.slope * dx) : std::max (b.y0, need - b.slope * dx);
        }
        for (int i : b.evs) evs[(size_t) i].stemEnd = b.y0 + b.slope * (stemX (evs[(size_t) i]) - xa);
    }
}

std::vector<Sheet::BeamInfo> Sheet::beamInfo() const
{
    std::vector<BeamInfo> out;
    for (const auto& b : beams)
    {
        BeamInfo bi; bi.up = b.up;
        bi.shortest = 1.0e9f; bi.longest = 0;
        for (int i : b.evs)
        {
            const auto& v = evs[(size_t) i];
            bi.levels = std::max (bi.levels, v.level);
            const float head = b.up ? staffY (v.heads.back().pos) : staffY (v.heads.front().pos);
            const float len = std::abs (v.stemEnd - head) / sp;
            bi.shortest = std::min (bi.shortest, len);
            bi.longest = std::max (bi.longest, len);
        }
        bi.yFirst = evs[(size_t) b.evs.front()].stemEnd / sp;
        bi.yLast = evs[(size_t) b.evs.back()].stemEnd / sp;
        out.push_back (bi);
    }
    return out;
}

// ---------------------------------------------------------------------------------------------------------- drawing
void Sheet::draw (juce::Graphics& g, juce::Point<float> o, const SheetStyle& st, juce::Rectangle<float> clip) const
{
    for (size_t i = 0; i < systems.size(); ++i)
    {
        const auto& s = systems[i];
        juce::Rectangle<float> box (o.x, o.y + s.top, s.width, systemH);
        if (! clip.isEmpty() && ! clip.intersects (box)) continue;
        drawSystem (g, s, { o.x, o.y + s.top }, st, i == 0);
    }
}

void Sheet::drawSystem (juce::Graphics& g, const System& s, juce::Point<float> o, const SheetStyle& st, bool firstOfPiece) const
{
    const bool e53 = L.edo == Edo::E53;
    const float lw = std::max (0.8f, 0.1f * sp);
    const float nT = o.y + staffTop;
    auto Y = [&] (int pos) { return nT + staffY (pos); };
    const float right = o.x + s.width;
    (void) right;
    g.setColour (st.line);
    for (int i = 0; i < 5; ++i) g.fillRect (o.x, nT + (float) i * sp - lw * 0.5f, s.width, lw);
    g.fillRect (o.x, nT, lw * 1.4f, 4.0f * sp);
    g.setColour (st.ink);

    float x = o.x + 0.8f * sp;
    if (bass) fClef (g, x, Y (6), sp); else gClef (g, x, Y (2), sp);
    x += 3.2f * sp;
    if (! e53)
    {
        static const int sharpPos[7] = { 8, 5, 9, 6, 3, 7, 4 }, flatPos[7] = { 4, 7, 3, 6, 2, 5, 1 };   // treble staff positions
        for (int i = 0; i < std::abs (L.fifths); ++i)
        {
            int p = L.fifths > 0 ? sharpPos[i] : flatPos[i];
            if (bass) p -= 2;
            drawAccidental (g, L.fifths > 0 ? 8 : -8, 0, x + 0.5f * sp, Y (p), sp);
            x += 1.0f * sp;
        }
    }
    x += 0.6f * sp;
    if (s.showTime)
    {
        g.setFont (font (true, 2.6f * sp));                    // two spaces each, a gap between them
        g.drawText ("4", juce::Rectangle<float> (x, Y (8) - 0.1f * sp, 2.2f * sp, 2.0f * sp), juce::Justification::centred, false);
        g.drawText ("4", juce::Rectangle<float> (x, Y (4) - 0.1f * sp, 2.2f * sp, 2.0f * sp), juce::Justification::centred, false);
    }

    if (firstOfPiece)
    {
        const float tx = o.x + 1.0f * sp, ty = o.y + 1.35f * sp;     // from the system's top: its stem is whole, high notes stay clear of it
        {
            juce::Graphics::ScopedSaveState ss (g);
            const float k = 0.72f;
            head (g, tx, ty + 1.6f * sp * k, sp * k, false, false);
            g.fillRect (tx + headW() * k - 0.1f * sp * k, ty - 1.6f * sp * k, 0.12f * sp, 3.2f * sp * k);
        }
        g.setFont (font (true, 1.6f * sp));
        g.drawText ("= " + juce::String ((int) std::lround (piece.bpm)), juce::Rectangle<float> (tx + 1.3f * sp, ty, 6.0f * sp, 1.8f * sp), juce::Justification::centredLeft, false);
        if (e53 || ! piece.tuningName.empty())
        {
            g.setColour (st.faint);
            const juce::String label = juce::String (piece.tuningName).upToFirstOccurrenceOf (" (", false, false).toUpperCase();
            jfui::drawTracked (g, label.isEmpty() ? juce::String ("53-EDO") : label, juce::Rectangle<float> (tx + 7.5f * sp, ty, 24.0f * sp, 1.8f * sp),
                               font (true, 1.25f * sp), 0.14f, juce::Justification::centredLeft);
            g.setColour (st.ink);
        }
    }
    else
    {
        g.setColour (st.faint);
        g.setFont (font (false, 1.35f * sp));
        g.drawText (juce::String (s.first + 1), juce::Rectangle<float> (o.x, nT - 3.5f * sp, 6.0f * sp, 1.5f * sp), juce::Justification::centredLeft, false);   // clear of the clef's top (1.6 sp over the staff)
        g.setColour (st.ink);
    }

    g.setColour (st.line);
    for (int k = s.first; k <= s.last; ++k)
    {
        const auto& M = measures[(size_t) k];
        const float bx = o.x + M.x + M.w;
        const bool fin = k + 1 == (int) measures.size();
        if (fin)
        {
            g.fillRect (bx - 0.55f * sp, nT, 0.5f * sp, 4.0f * sp);
            g.fillRect (bx - 1.25f * sp, nT, lw * 1.3f, 4.0f * sp);
        }
        else g.fillRect (bx - lw * 0.65f, nT, lw * 1.3f, 4.0f * sp);
    }
    g.setColour (st.ink);

    const float stemW = 0.12f * sp;
    auto tie = [&] (float x1, float x2, float y, bool below)
    {
        if (x2 - x1 < 0.6f * sp) return;
        const float d = below ? 1.0f : -1.0f, h = std::min (1.4f * sp, 0.45f * sp + 0.06f * (x2 - x1)), t = 0.2f * sp;
        juce::Path p;
        p.startNewSubPath (x1, y);
        p.cubicTo (x1 + (x2 - x1) * 0.2f, y + d * h, x2 - (x2 - x1) * 0.2f, y + d * h, x2, y);
        p.cubicTo (x2 - (x2 - x1) * 0.2f, y + d * (h - t), x1 + (x2 - x1) * 0.2f, y + d * (h - t), x1, y);
        p.closeSubPath();
        g.fillPath (p);
    };

    for (int k = s.first; k <= s.last; ++k)
        for (int i : measures[(size_t) k].evs)
        {
            const auto& v = evs[(size_t) i];
            const float ex = o.x + v.x;
            const auto& val = *v.e.v;
            const bool multi = voicesIn[(size_t) k] > 1;
            if (! v.note())
            {
                const float mid = Y (4) + (multi ? (v.voice == 0 ? -1.0f : 1.5f) * sp : 0.0f);
                rest (g, val, ex, mid, sp);
                for (int d = 0; d < val.dots; ++d) g.fillEllipse (ex + (1.55f + 0.5f * (float) d) * sp, mid - 0.75f * sp, 0.4f * sp, 0.4f * sp);
                continue;
            }
            const bool whole = std::string (val.type) == "whole", hollow = whole || std::string (val.type) == "half";
            const int lo = v.heads.front().pos, hi = v.heads.back().pos;
            float lx0 = ex - 0.45f * sp, lx1 = ex + headW() + 0.45f * sp;
            for (auto& h : v.heads) if (h.shifted) { lx0 = std::min (lx0, o.x + headX (v, h) - 0.45f * sp); lx1 = std::max (lx1, o.x + headX (v, h) + headW() + 0.45f * sp); }
            g.setColour (st.line);
            for (int p = -2; p >= lo; p -= 2) g.fillRect (lx0, Y (p) - lw * 0.6f, lx1 - lx0, lw * 1.2f);
            for (int p = 10; p <= hi; p += 2) g.fillRect (lx0, Y (p) - lw * 0.6f, lx1 - lx0, lw * 1.2f);
            g.setColour (st.ink);
            int accCol = 0;
            float dotX = ex + headW() + 0.5f * sp;
            for (auto& h : v.heads) if (h.shifted && v.stemUp) dotX = std::max (dotX, o.x + headX (v, h) + headW() + 0.5f * sp);
            for (int hi2 = (int) v.heads.size() - 1; hi2 >= 0; --hi2)
            {
                const auto& h = v.heads[(size_t) hi2];
                head (g, o.x + headX (v, h), Y (h.pos), sp, hollow, whole);
                if (h.accShown != 99)
                {
                    const float leftEdge = std::min (ex, o.x + headX (v, h));
                    AccGlyph gl { 0, 0 };
                    if (h.accShown != 0) gl = e53 ? accGlyph (h.accShown) : AccGlyph { h.accShown > 0 ? 8 : -8, 0 };
                    const float gw = glyphWidth (gl.kind, gl.residual);
                    const float col = (float) (accCol % 2);
                    g.setColour (st.accent);
                    drawAccidental (g, gl.kind, gl.residual, leftEdge - (0.35f + gw * 0.5f + (gw + 0.2f) * col) * sp, Y (h.pos), sp);
                    g.setColour (st.ink);
                    ++accCol;
                }
                for (int d = 0; d < val.dots; ++d)
                {
                    const float dy = (h.pos % 2 == 0) ? -0.5f * sp : 0.0f;
                    g.fillEllipse (dotX + 0.5f * (float) d * sp - 0.2f * sp, Y (h.pos) + dy - 0.2f * sp, 0.4f * sp, 0.4f * sp);
                }
            }
            if (! whole)
            {
                const float sx = o.x + stemX (v);
                const float yHead = v.stemUp ? Y (lo) : Y (hi);
                const float yEnd = nT + v.stemEnd;
                g.fillRect (sx - stemW * 0.5f, std::min (yHead, yEnd), stemW, std::abs (yEnd - yHead));
                if (v.beam < 0 && v.level > 0) flag (g, sx, yEnd, v.stemUp, v.level, sp);
                if (v.beam < 0 && val.triplet)
                {
                    g.setFont (font (true, 1.4f * sp));
                    g.drawText ("3", juce::Rectangle<float> (sx - 1.0f * sp, v.stemUp ? yEnd - 1.9f * sp : yEnd + 0.4f * sp, 2.0f * sp, 1.5f * sp), juce::Justification::centred, false);
                }
            }
            if (v.e.tieStart)
            {
                const bool below = v.stemUp;
                const int nx = v.next;
                for (auto& h : v.heads)
                {
                    const float y = Y (h.pos) + (below ? 0.55f : -0.55f) * sp;
                    const float x1 = o.x + headX (v, h) + headW() * 0.8f;
                    if (nx >= 0 && systemOf[(size_t) evs[(size_t) nx].measure] == systemOf[(size_t) k])
                        tie (x1, o.x + evs[(size_t) nx].x + headW() * 0.2f, y, below);
                    else
                        tie (x1, right - 0.3f * sp, y, below);
                }
            }
            if (v.e.tieStop && v.prev >= 0 && systemOf[(size_t) evs[(size_t) v.prev].measure] != systemOf[(size_t) k])
                for (auto& h : v.heads)
                    tie (o.x + s.header - 0.4f * sp, o.x + headX (v, h) + headW() * 0.2f, Y (h.pos) + (v.stemUp ? 0.55f : -0.55f) * sp, v.stemUp);
        }

    for (const auto& b : beams)
    {
        const int m0 = evs[(size_t) b.evs.front()].measure;
        if (m0 < s.first || m0 > s.last) continue;
        const float t = 0.5f * sp, gap = 0.75f * sp, d = b.up ? 1.0f : -1.0f;
        auto yAt = [&] (float xs) { return nT + b.y0 + b.slope * (xs - b.x0); };
        auto seg = [&] (float xa, float xb, int lvl)
        {
            const float off = d * gap * (float) (lvl - 1);
            const float ya = yAt (xa) + off, yb = yAt (xb) + off;
            bar (g, o.x + xa, b.up ? ya : ya - t, o.x + xb, b.up ? yb : yb - t, t);
        };
        const auto& first = evs[(size_t) b.evs.front()];
        const auto& last = evs[(size_t) b.evs.back()];
        seg (stemX (first) - stemW * 0.5f, stemX (last) + stemW * 0.5f, 1);
        for (int lvl = 2; lvl <= 3; ++lvl)
            for (size_t j = 0; j < b.evs.size(); ++j)
            {
                const auto& v = evs[(size_t) b.evs[j]];
                if (v.level < lvl) continue;
                const bool prevHas = j > 0 && evs[(size_t) b.evs[j - 1]].level >= lvl;
                const bool nextHas = j + 1 < b.evs.size() && evs[(size_t) b.evs[j + 1]].level >= lvl;
                if (nextHas) seg (stemX (v) - stemW * 0.5f, stemX (evs[(size_t) b.evs[j + 1]]) + stemW * 0.5f, lvl);
                else if (! prevHas)
                {
                    const bool toRight = j + 1 < b.evs.size();
                    const float xs = stemX (v);
                    if (toRight) seg (xs - stemW * 0.5f, xs + 1.1f * sp, lvl);
                    else seg (xs - 1.1f * sp, xs + stemW * 0.5f, lvl);
                }
            }
        if (b.triplet)
        {
            const float xm = (stemX (first) + stemX (last)) * 0.5f;
            g.setFont (font (true, 1.4f * sp));
            const float ym = yAt (xm) + (b.up ? -1.8f * sp : 0.6f * sp);
            g.drawText ("3", juce::Rectangle<float> (o.x + xm - 1.0f * sp, ym, 2.0f * sp, 1.4f * sp), juce::Justification::centred, false);
        }
    }
}
} // namespace svlscore::ui
