#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "ParamText.h"
#include "Theme.h"

/*  The circuit of the compressor as one drawing, in the order the engine works (TutkalEngine.h, process()):

      sound     IN --------> GAIN -> MAKEUP -> DRIVE -> MIX -> out          (the untouched sound runs under it to MIX)
      control   KEY -> LOW CUT -> CURVE -> ATTACK -> RELEASE --> back up to GAIN

    The small tube is a window on this drawing: it slides to the part whose knob moves. A click opens the whole of it.
    ATTACK, RELEASE and the way back of PUMP are not sketches: a copy of the engine is given one push and its answer is drawn. */
class Scheme
{
public:
    enum Cell { cIn, cGain, cMakeup, cDrive, cMix, cKey, cLowCut, cCurve, cAttack, cRelease, numCells };
    static constexpr float kW = 152.0f, kH = 46.0f, kPitch = 186.0f, kRow = 102.0f, kSheetW = 4 * kPitch + kW, kSheetH = kRow + kH;
    static juce::Point<float> at (int cell) { return { (float) (cell % 5) * kPitch, (float) (cell / 5) * kRow }; }

    explicit Scheme (TutkalAudioProcessor& p) : proc (p)
    {
        probe.prepare (kProbeRate);
        for (auto* q : proc.getParameters()) if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (q)) { ids.add (r->paramID); last.push_back (r->getValue()); }
    }

    static int cellOf (const juce::String& id, int voicing)
    {
        if (id == "threshold" || id == "ratio" || id == "peakReduction" || id == "limit") return cCurve;
        if (id == "attack" || id == "depth") return cAttack;
        if (id == "release" || id == "autoRelease" || id == "pumpNote" || id == "pumpShape") return cRelease;
        if (id == "scHpf") return cLowCut;
        if (id == "ext" || id == "pumpClock") return cKey;
        if (id == "drive") return cDrive;
        if (id == "makeup" || id == "autoGain") return cMakeup;
        if (id == "voicing") return voicing == 2 ? cRelease : cCurve;
        return cMix;                                    // mix, in
    }

    /** Whether a value does anything in the voicing that is lit; the others move unseen. */
    bool counts (const juce::String& id) const
    {
        const int v = voicing(); const bool clock = v == 2 && on ("pumpClock");
        if (id == "peakReduction" || id == "limit") return v == 1;
        if (id == "depth" || id == "pumpNote" || id == "pumpShape" || id == "pumpClock") return v == 2;
        if (id == "ratio" || id == "attack" || id == "autoRelease") return v == 0 || v == 3;
        if (id == "release") return (v == 0 || v == 3) && ! on ("autoRelease");
        if (id == "threshold") return v != 1 && ! clock;
        return ! (clock && (id == "scHpf" || id == "ext"));
    }

    /** 30 times a second. `held`: the knob under the hand, or nothing. */
    void tick (const juce::String& held)
    {
        ++now; phase = std::fmod (phase + 0.045f, 1.0f);
        juce::StringArray moved;
        for (int i = 0; i < ids.size(); ++i)
        {
            const float v = proc.apvts.getParameter (ids[i])->getValue();
            if (std::abs (v - last[(size_t) i]) > 1.0e-5f) { if (counts (ids[i])) moved.add (ids[i]); last[(size_t) i] = v; }
        }
        juce::String next = held;
        if (next.isNotEmpty()) waiting = {};
        else
        {
            // The host moves it, or a switch: each stays long enough to be read, and one that moved meanwhile waits for its turn.
            if (moved.contains (focus)) lastMove = now;
            for (int i = 1; i <= moved.size(); ++i)
                if (const auto& m = moved[(moved.indexOf (focus) + i) % moved.size()]; m != focus) { waiting = m; break; }
            const bool busy = open() && now - lastMove < 4 && now - since < kDwell;
            if (waiting.isNotEmpty() && ! busy) { next = waiting; waiting = {}; }
            else if (moved.contains (focus)) next = focus;
        }
        if (next.isNotEmpty())
        {
            const bool was = open();
            if (next != focus || ! was) since = now;
            if (next != focus) lastMove = now;
            focus = next; until = now + kStay;
            if (! was) camera = at (cell());
        }
        camera += (at (cell()) - camera) * 0.4f;
        inDb  += (juce::Decibels::gainToDecibels (recentIn(), -60.0f) - inDb) * 0.5f;
        keyDb += (juce::Decibels::gainToDecibels (proc.live.key.load(), -60.0f) - keyDb) * 0.5f;
        outDb += (juce::Decibels::gainToDecibels (proc.live.out.load(), -60.0f) - outDb) * 0.5f;
        gr += (proc.getGainReductionDb() - gr) * 0.5f;
        const float hold = proc.getGainReductionDb();                              // PUMP at rest: each new push goes to the other beat of the drawing
        if (hold > duck + 1.0f && letGo) { half = 1 - half; letGo = false; } else if (hold < duck) letGo = true;
        duck = hold;
    }
    bool open() const { return focus.isNotEmpty() && now < until; }
    int cell() const { return cellOf (focus, voicing()); }
    juce::String focusId() const { return focus; }
    juce::String focusValue() const { return text (focus); }
    juce::Point<float> eye() const { return camera; }
    void rest() { until = 0; }

    juce::String nameOf (const juce::String& id) const
    {
        const std::pair<const char*, const char*> n[] { { "peakReduction", "REDUCTION" }, { "scHpf", "LOW CUT" }, { "autoRelease", "AUTO REL" }, { "autoGain", "AUTO GAIN" }, { "pumpNote", "NOTE" }, { "pumpShape", "SHAPE" }, { "pumpClock", "CLOCK" }, { "ext", "KEY" } };
        for (auto& [a, b] : n) if (id == a) return b;
        return id.toUpperCase();
    }
    juce::String text (const juce::String& id) const
    {
        const float v = param (id);
        if (id == "voicing") { const char* n[4] { "GLUE", "LA", "PUMP", "CORE" }; return n[voicing()]; }
        if (id == "ext") return v > 0.5f ? "ON" : "AUTO";
        if (id == "autoRelease" || id == "autoGain" || id == "pumpClock" || id == "limit" || id == "in") return v > 0.5f ? "ON" : "OFF";
        return tutkal::ptext::format (id, v);
    }

    /** One part, its corner at 0,0. Only the pictures every producer knows from other compressors: the square curve with its knee,
        the level with the gain reduction hanging from the top, the attack and release envelope, the duck on the beat, meters. */
    void paintCell (juce::Graphics& g, int c)
    {
        const juce::Rectangle<float> b (0, 0, kW, kH), sq (0, 0, kH, kH), side (kH + 8.0f, 0, kW - kH - 8.0f, kH);
        const int v = voicing();
        const bool clock = v == 2 && on ("pumpClock");
        auto X = [&] (float t) { return b.getX() + t * b.getWidth(); };
        auto level = [&] (float db) { return b.getBottom() - 2.0f - juce::jlimit (0.0f, 1.0f, (db + 48.0f) / 48.0f) * (b.getHeight() - 4.0f); };
        auto down = [&] (float db, float full) { return b.getY() + 3.0f + juce::jlimit (0.0f, 1.0f, db / full) * (b.getHeight() - 8.0f); };

        const float thr = threshold(), depth = v == 2 ? param ("depth") : 60.0f;
        const float ratio = v == 1 ? (on ("limit") ? tutkal::kLaLimitRatio : tutkal::kLaCompRatio) : v == 2 ? juce::jlimit (10.0f, 20.0f, param ("ratio")) : param ("ratio");
        const float knee = v == 1 ? (on ("limit") ? tutkal::kLaLimitKnee : tutkal::kLaCompKnee) : tutkal::kneeFor (ratio);
        auto cut = [&] (float in) { return clock ? 0.0f : juce::jmin (depth, tutkal::staticGr (in - thr, ratio, knee)); };                // the engine's own functions

        // The level of the last second and a half, the gain reduction hanging from the top.
        auto scope = [&] (juce::Rectangle<float> r, bool after, bool hang, bool line)
        {
            juce::Path haze, edge, gain; const int cols = juce::roundToInt (r.getWidth() * 0.5f); const auto n = proc.historyCount.load (std::memory_order_acquire);
            haze.startNewSubPath (r.getX(), r.getBottom() - 2.0f);
            for (int i = 0; i < cols; ++i)
            {
                const int64_t k = (int64_t) n - cols + i; float in = 0.0f, q = 0.0f;
                if (k >= 0) { auto& h = proc.history[(size_t) (k % TutkalAudioProcessor::kColumns)]; in = h.inPeak.load (std::memory_order_relaxed); q = h.grDb.load (std::memory_order_relaxed); }
                const float x = r.getX() + r.getWidth() * (float) i / (float) (cols - 1), y = level (juce::Decibels::gainToDecibels (in, -90.0f) - (after ? q : 0.0f)); haze.lineTo (x, y);
                if (i == 0) { edge.startNewSubPath (x, y); gain.startNewSubPath (x, down (q, 20.0f)); } else { edge.lineTo (x, y); gain.lineTo (x, down (q, 20.0f)); }
            }
            haze.lineTo (r.getRight(), r.getBottom() - 2.0f); haze.closeSubPath(); g.setColour (ink (0.25f)); g.fillPath (haze);
            if (line) dash (g, { r.getX(), level (thr) }, { r.getRight(), level (thr) }, 0.8f);
            if (hang) { juce::Path from (gain); from.lineTo (r.getRight(), r.getY()); from.lineTo (r.getX(), r.getY()); from.closeSubPath(); g.setColour (ink (0.12f)); g.fillPath (from); }
            trace (g, hang ? gain : edge);
        };
        // In across, out up: the square curve. `add` lifts it (MAKEUP).
        auto curve = [&] (float add, float top)
        {
            auto at1 = [&] (float in, float out) { auto k = [&] (float db) { return 1.0f + juce::jlimit (0.0f, 1.0f, (db + 48.0f) / (48.0f + top)) * (kH - 2.0f); }; return juce::Point<float> (k (in), kH - k (out)); };
            juce::Path p, taken; taken.startNewSubPath (at1 (-48, -48)); bool begun = false;
            for (int i = 0; i <= 96; ++i)
            {
                const float in = -48.0f + (float) i * (48.0f + top) / 96.0f, out = in - cut (in) + add; const auto q = at1 (in, out);
                if (out <= top) { if (begun) p.lineTo (q); else p.startNewSubPath (q); begun = true; } taken.lineTo (q);
            }
            taken.lineTo (at1 (top, top)); taken.closeSubPath(); g.setColour (ink (0.14f)); g.fillPath (taken);
            dash (g, at1 (-48, -48), at1 (top, top), 0.4f); if (add < 0.01f) dash (g, at1 (thr, -48), at1 (thr, thr), 0.8f);
            trace (g, p); const float in = clock ? inDb : keyDb; if (in > -48.0f) dot (g, at1 (in, juce::jmin (top, in - cut (in) + add)));
            label (g, "OUT", 5.2f, 3.0f, 6.0f, 0.65f, juce::Justification::centredLeft); label (g, "IN", 5.2f, kH - 2.0f, kH - 5.0f, 0.65f, juce::Justification::centredRight);
        };

        if (c == cIn || c == cGain) { grid (g, b, 6, 3); scope (b, c == cGain, c == cGain, false); }
        else if (c == cCurve) { grid (g, sq, 4, 4); grid (g, side, 4, 4); curve (0.0f, 0.0f); scope (side, false, true, ! clock); }      // the threshold runs on from the knee into the sound
        else if (c == cMakeup)
        {
            const float add = param ("makeup") + proc.live.autoDb.load(); grid (g, sq, 4, 4); curve (add, 12.0f);
            // IN, GR, OUT: three meters, the middle one from the top.
            const float lv[3] { inDb, gr, inDb - gr + add }, foot = kH - 9.0f; const char* n[3] { "IN", "GR", "OUT" };
            for (int i = 0; i < 3; ++i)
            {
                const juce::Rectangle<float> m (side.getX() + 12.0f + 30.0f * (float) i, 2.0f, 13.0f, foot - 2.0f); const float share = juce::jlimit (0.0f, 1.0f, i == 1 ? lv[i] / 20.0f : (lv[i] + 48.0f) / 48.0f);
                const int steps = 14, lit = juce::roundToInt (share * (float) steps);
                for (int s = 0; s < steps; ++s) { const bool isLit = i == 1 ? s < lit : s >= steps - lit; g.setColour (ink (isLit ? 0.95f : 0.13f)); g.fillRect (m.getX(), m.getY() + (float) s * m.getHeight() / (float) steps, m.getWidth(), 1.7f); }
                label (g, n[i], 5.8f, m.getCentreX(), kH - 4.0f, 0.85f);
            }
        }
        else if (c == cDrive)
        {
            const float k = param ("drive") * 0.015f, m = kH * 0.5f; auto f = [k] (float x) { return k > 1.0e-4f ? std::tanh (k * x) / k : x; };        // the engine's own curve: tanh (k x) / k
            grid (g, sq, 4, 4); grid (g, side, 4, 4); auto P = [&] (float x) { return juce::Point<float> (m + x * 21.0f, m - f (x) * 21.0f); };
            dash (g, { 2, kH - 2 }, { kH - 2, 2 }, 0.4f); juce::Path p; for (int i = 0; i <= 40; ++i) { const auto q = P (-1.0f + (float) i / 20.0f); if (i == 0) p.startNewSubPath (q); else p.lineTo (q); } trace (g, p);
            const float a = juce::jlimit (0.02f, 1.0f, juce::Decibels::decibelsToGain (outDb)); dot (g, P (a)); dot (g, P (-a));
            juce::Path clean, bent;                                                       // a sine, before and after
            for (int i = 0; i <= 80; ++i)
            {
                const float t = (float) i / 80.0f, s = std::sin (t * 2.0f * juce::MathConstants<float>::twoPi), x = side.getX() + t * side.getWidth();
                if (i == 0) { clean.startNewSubPath (x, m); bent.startNewSubPath (x, m); } else { clean.lineTo (x, m - s * 20.0f); bent.lineTo (x, m - f (s) * 20.0f); }
            }
            juce::Path dashed; const float d[2] { 2.5f, 2.5f }; juce::PathStrokeType (0.8f).createDashedStroke (dashed, clean, d, 2); g.setColour (ink (0.5f)); g.fillPath (dashed); trace (g, bent);
        }
        else if (c == cMix)
        {
            // Parallel compression: two wires into one, as bright as their share.
            const float m = on ("in") ? param ("mix") * 0.01f : 0.0f, y0 = 11.0f, y1 = kH - 11.0f, y = y1 + (y0 - y1) * m, xj = X (0.62f); grid (g, b, 6, 3);
            wire (g, { 0, y0 }, { xj, y0 }, 0.15f + 0.85f * m); wire (g, { 0, y1 }, { xj, y1 }, 0.15f + 0.85f * (1.0f - m));
            label (g, "WET", 7.0f, X (0.24f), y0 - 6.0f, 0.4f + 0.6f * m); label (g, "DRY", 7.0f, X (0.24f), y1 + 6.0f, 1.0f - 0.6f * m);
            g.setColour (ink (0.35f)); g.fillRect (xj - 0.5f, y0, 1.0f, y1 - y0);
            for (float t : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f }) g.fillRect (xj - 3.0f, y0 + (y1 - y0) * t - 0.4f, 6.0f, 0.8f);
            wire (g, { xj, y }, { b.getRight(), y }, 1.0f); bar (g, xj - 7.0f, xj + 7.0f, y);
            if (! on ("in")) label (g, "BYPASS", 7.0f, X (0.84f), y - 7.0f, 1.0f);
        }
        else if (c == cKey)
        {
            const bool ext = ! clock && proc.isSidechainConnected() && (on ("ext") || proc.isKeyHeard()); const int sel = clock ? 2 : ext ? 1 : 0, rows = v == 2 ? 3 : 2;
            const char* n[3] { "INT", "EXT SC", "CLOCK" }; const juce::Point<float> hub (X (0.70f), b.getCentreY()); grid (g, b, 6, 3);
            for (int i = 0; i < rows; ++i)
            {
                const float y = b.getHeight() * ((float) i + 0.5f) / (float) rows; const juce::Point<float> end (X (0.52f), y);
                label (g, n[i], 7.0f, X (0.17f), y, i == sel ? 1.0f : 0.4f);
                wire (g, { X (0.32f), y }, end, i == sel ? 1.0f : 0.2f); g.setColour (ink (i == sel ? 1.0f : 0.4f)); g.drawEllipse (end.x, y - 1.8f, 3.6f, 3.6f, 0.9f);
                if (i == sel) { juce::Path arm; arm.startNewSubPath (end.x + 3.6f, y); arm.lineTo (hub); trace (g, arm); }
            }
            dot (g, hub); wire (g, hub, { b.getRight(), hub.y }, 1.0f);
        }
        else if (c == cLowCut)
        {
            const float hz = param ("scHpf"); const bool cuts = hz >= 20.0f; juce::Path p, fill; grid (g, b, 6, 3);
            auto fx = [&] (float f) { return X (std::log (f / 20.0f) / std::log (100.0f)); };                                      // 20 Hz .. 2 kHz
            for (int i = 0; i <= 80; ++i)
            {
                const float f = 20.0f * std::pow (100.0f, (float) i / 80.0f), d = cuts ? 10.0f * std::log10 (1.0f + std::pow (hz / f, 4.0f)) : 0.0f; const juce::Point<float> q (fx (f), down (d, 36.0f) + 6.0f);
                if (i == 0) { p.startNewSubPath (q); fill.startNewSubPath (q.x, b.getBottom()); } else p.lineTo (q);
                fill.lineTo (q);
            }
            fill.lineTo (b.getRight(), b.getBottom()); fill.closeSubPath(); g.setColour (ink (0.06f + 0.24f * juce::jlimit (0.0f, 1.0f, (keyDb + 48.0f) / 48.0f))); g.fillPath (fill); trace (g, p);
            if (cuts) { dash (g, { fx (hz), b.getY() + 2 }, { fx (hz), b.getBottom() - 8 }, 0.8f); dot (g, { fx (hz), down (3.0f, 36.0f) + 6.0f }); }
            for (auto [f, t] : { std::pair<float, const char*> { 50.0f, "50" }, { 150.0f, "150" }, { 500.0f, "500" } }) label (g, t, 5.6f, fx (f), b.getBottom() - 4.0f, 0.6f);
        }
        else if (v == 2)
        {
            // DEPTH, NOTE, SHAPE: the volume over two beats, ducked and let go.
            push(); grid (g, b, 8, 4); const bool isDepth = c == cAttack; const float seconds = 120.0f / bpm(), scale = isDepth ? depth / 24.0f : 0.85f; float top = 0.01f; for (float s : answer) top = juce::jmax (top, s);
            auto value = [&] (float t) { return down (answer[(size_t) juce::jlimit (0, (int) answer.size() - 1, (int) (t * seconds * (float) kProbeRate))] / top * scale, 1.0f); };
            juce::Path p, fill; fill.startNewSubPath (0, kH);
            for (int i = 0; i <= 150; ++i) { const float t = (float) i / 150.0f; const juce::Point<float> q (X (t), value (t)); if (i == 0) p.startNewSubPath (q); else p.lineTo (q); fill.lineTo (q); }
            fill.lineTo (b.getRight(), kH); fill.closeSubPath(); g.setColour (ink (0.16f)); g.fillPath (fill); trace (g, p);
            if (isDepth) { dash (g, { 0, down (0, 1) }, { b.getRight(), down (0, 1) }, 0.4f); arrow (g, X (0.5f) + 5.0f, down (0, 1), X (0.5f) + 5.0f, down (scale, 1)); }
            if (clock) { const float t = std::fmod (juce::jmax (0.0f, proc.live.beat.load()), 2.0f) * 0.5f; dot (g, { X (t), value (t) }); }
        }
        else
        {
            // The envelope of the textbook: dashed what goes in, bright what comes out. The peak that ATTACK lets by, the way up that RELEASE takes.
            push(); grid (g, b, 8, 4); const bool isAttack = c == cAttack; const float x0 = 12.0f, x1 = 74.0f, x2 = 82.0f, loud = 3.0f, quiet = 19.0f; float top = 0.01f; for (float s : answer) top = juce::jmax (top, s);
            auto held = [&] (float t) { return 15.0f * answer[(size_t) juce::jlimit (0, (int) answer.size() - 1, (int) (t * (float) kProbeRate))] / top; };
            for (auto [p, q] : { std::pair<juce::Point<float>, juce::Point<float>> { { 0, quiet }, { x0, quiet } }, { { x0, quiet }, { x0, loud } }, { { x0, loud }, { x2, loud } }, { { x2, loud }, { x2, quiet } }, { { x2, quiet }, { kW, quiet } } }) dash (g, p, q, 0.5f);
            juce::Path in, out, body; in.startNewSubPath (0, quiet); in.lineTo (x0, quiet); in.lineTo (x0, loud);
            for (int i = 1; i <= 60; ++i) in.lineTo (x0 + (x1 - x0) * (float) i / 60.0f, loud + held (kAttackS * (float) i / 60.0f));
            const juce::Point<float> turn (x2, loud + held (kPushS - 0.001f)); in.lineTo (turn); out.startNewSubPath (turn); out.lineTo (x2, quiet + held (kPushS));
            for (int i = 1; i <= 70; ++i) out.lineTo (x2 + (kW - x2) * (float) i / 70.0f, quiet + held (kPushS + kTailS * (float) i / 70.0f));
            body = in; body.addPath (out); g.setColour (ink (0.4f)); g.strokePath (body, juce::PathStrokeType (1.0f)); trace (g, isAttack ? in : out);
            const float y = kH - 4.0f; const std::pair<float, float> part = isAttack ? std::pair<float, float> { x0, x1 } : std::pair<float, float> { x2, kW - 1.0f };
            if (! plain) { g.setColour (ink (0.7f)); g.fillRect (part.first, y - 6.0f, part.second - part.first, 0.7f); g.fillRect (part.first, y - 8.0f, 0.8f, 4.0f); g.fillRect (part.second - 0.8f, y - 8.0f, 0.8f, 4.0f); }      // the time ruler goes with its word
            label (g, isAttack ? "60 ms" : "1.5 s", 5.6f, (part.first + part.second) * 0.5f, y, 0.75f);
        }
    }

    /** The screen while nothing is turned: what this voicing does to the sound, in one look. `r` is the glass that can be written on.
        GLUE, LA, CORE: the square curve with the working point on it, then the last seconds with the gain reduction hanging from the top.
        PUMP: the duck over two beats, the point where it stands now. Below, the settings; a small window leaves them out. */
    void paintRest (juce::Graphics& g, juce::Rectangle<float> r)
    {
        const int v = voicing(); const bool in = on ("in"), clock = v == 2 && on ("pumpClock");
        const auto d = plain ? r.withTrimmedTop (2.0f).withHeight (48.0f) : r.withHeight (38.0f);       // where the drawing goes
        const juce::Colour set = Theme::gold.withAlpha (in ? 0.95f : 0.8f);                             // gold: the line a knob has set
        auto setLine = [&] (juce::Point<float> a, juce::Point<float> b) { const float l[2] { 3.0f, 3.0f }; g.setColour (set); g.drawDashedLine ({ a, b }, l, 2, 0.9f); };
        auto line = [&] (const juce::Path& p) { if (in) trace (g, p); else { g.setColour (ink (0.75f)); g.strokePath (p, juce::PathStrokeType (1.3f)); } };   // IN off: the curve still shows where it would cut
        auto strut = [&] (juce::Point<float> a, juce::Point<float> b) { g.setColour (ink (0.55f)); g.fillRect (juce::Rectangle<float> (a, b).expanded (0.5f, 0.0f)); };

        if (v == 2)
        {
            push(); const auto b = d.withWidth (152.0f); grid (g, b, 8, 4); g.setColour (ink (0.2f)); g.fillRect (b.getCentreX() - 0.4f, b.getY(), 0.8f, b.getHeight());
            const float depth = param ("depth"), seconds = 120.0f / bpm(); float top = 0.01f; for (float s : answer) top = juce::jmax (top, s);
            const float full = depth <= 12.0f ? 15.0f : 26.0f;                                            // a shallow duck stays large enough to be read
            auto y = [&] (float db) { return b.getY() + 3.0f + juce::jlimit (0.0f, 1.0f, db / full) * (b.getHeight() - 6.0f); };
            auto held = [&] (float t) { return depth / top * answer[(size_t) juce::jlimit (0, (int) answer.size() - 1, (int) (t * seconds * (float) kProbeRate))]; };
            auto X = [&] (float t) { return b.getX() + t * b.getWidth(); };
            // Where the duck stands: the place on the way back that holds as much as the engine holds now.
            const int beat = clock ? (int) std::fmod (juce::jmax (0.0f, proc.live.beat.load()), 2.0f) : half; float at1 = 0.02f; while (at1 < 0.995f && held (0.5f * at1) > duck) at1 += 0.01f;
            const float now1 = 0.5f * ((float) beat + juce::jmin (at1, 0.995f));
            juce::Path p, fill, played; fill.startNewSubPath (b.getBottomLeft()); played.startNewSubPath (X (0.5f * (float) beat), b.getBottom());
            for (int i = 0; i <= 300; ++i)
            {
                const float t = (float) i / 300.0f; const juce::Point<float> q (X (t), y (held (t)));
                if (i == 0) p.startNewSubPath (q); else p.lineTo (q);
                fill.lineTo (q); if (t >= 0.5f * (float) beat && t <= now1) played.lineTo (q);
            }
            fill.lineTo (b.getBottomRight()); fill.closeSubPath(); played.lineTo (X (now1), b.getBottom()); played.closeSubPath();
            g.setColour (ink (0.13f)); g.fillPath (fill); if (in && duck > 0.05f) { g.setColour (ink (0.2f)); g.fillPath (played); }
            dash (g, { b.getX(), y (0) }, { b.getRight(), y (0) }, 0.45f); setLine ({ b.getX(), y (depth) }, { b.getRight(), y (depth) }); line (p);
            if (in) { strut ({ X (now1), y (0) }, { X (now1), y (duck) }); dot (g, { X (now1), y (duck) }); }
        }
        else
        {
            const float thr = threshold(), ratio = v == 1 ? (on ("limit") ? tutkal::kLaLimitRatio : tutkal::kLaCompRatio) : param ("ratio"), knee = v == 1 ? (on ("limit") ? tutkal::kLaLimitKnee : tutkal::kLaCompKnee) : tutkal::kneeFor (ratio);
            const auto sq = d.withWidth (d.getHeight()), b = d.withLeft (sq.getRight() + 7.0f).withRight (d.getX() + 152.0f);
            auto cut = [&] (float x) { return tutkal::staticGr (x - thr, ratio, knee); };                  // the engine's own curve
            auto share = [] (float db) { return juce::jlimit (0.0f, 1.0f, (db + 48.0f) / 48.0f); };
            auto level = [&] (float db) { return sq.getBottom() - share (db) * sq.getHeight(); };          // one ruler for OUT and for the sound beside it
            auto at1 = [&] (float x, float out) { return juce::Point<float> (sq.getX() + share (x) * sq.getWidth(), level (out)); };
            grid (g, sq, 4, 4); grid (g, b, 5, 4);

            juce::Path p, taken; taken.startNewSubPath (at1 (-48, -48));
            for (int i = 0; i <= 96; ++i) { const float x = -48.0f + 0.5f * (float) i; const auto q = at1 (x, x - cut (x)); if (i == 0) p.startNewSubPath (q); else p.lineTo (q); taken.lineTo (q); }
            taken.lineTo (at1 (0, 0)); taken.closeSubPath(); g.setColour (ink (0.14f)); g.fillPath (taken); dash (g, at1 (-48, -48), at1 (0, 0), 0.45f);

            // The last five seconds: the sound as a haze, the gain reduction pressing down on it, on the scale of the dial.
            juce::Path haze, gain; const int cols = 250; const auto n = proc.historyCount.load (std::memory_order_acquire); haze.startNewSubPath (b.getBottomLeft());
            for (int i = 0; i < cols; ++i)
            {
                const int64_t k = (int64_t) n - cols + i; float x = 0.0f, q = 0.0f;
                if (k >= 0) { auto& h = proc.history[(size_t) (k % TutkalAudioProcessor::kColumns)]; x = h.inPeak.load (std::memory_order_relaxed); q = h.grDb.load (std::memory_order_relaxed); }
                const float px = b.getX() + b.getWidth() * (float) i / (float) (cols - 1), py = b.getY() + (q > 0.0f ? juce::jmin (1.0f, std::pow (q / 20.0f, 0.7f)) : 0.0f) * b.getHeight();
                haze.lineTo (px, level (juce::Decibels::gainToDecibels (x, -90.0f))); if (i == 0) gain.startNewSubPath (px, py); else gain.lineTo (px, py);
            }
            haze.lineTo (b.getBottomRight()); haze.closeSubPath(); g.setColour (ink (0.24f)); g.fillPath (haze);
            { juce::Path from (gain); from.lineTo (b.getTopRight()); from.lineTo (b.getTopLeft()); from.closeSubPath(); g.setColour (ink (0.12f)); g.fillPath (from); }
            if (v != 1) { setLine (at1 (thr, -48), at1 (thr, thr)); setLine ({ b.getX(), level (thr) }, { b.getRight(), level (thr) }); }      // THRESHOLD: the bend, and the same height in the sound
            line (gain); line (p);
            if (keyDb > -47.0f) { const float x = juce::jmin (0.0f, keyDb), out = in ? x - cut (x) : x; strut (at1 (x, x), at1 (x, out)); dot (g, at1 (x, out)); }
            label (g, "OUT", 7.0f, sq.getX() + 2.0f, sq.getY() + 5.0f, 0.7f, juce::Justification::centredLeft); const float end = -cut (0.0f);      // a curve that lies this low would run through the word
            label (g, "IN", 7.0f, sq.getRight() - 1.5f, end < -31.0f ? level (end) - 7.0f : sq.getBottom() - 4.5f, 0.7f, juce::Justification::centredRight);
        }
        if (plain) return;

        std::vector<std::pair<juce::String, juce::String>> row; auto bare = [] (const juce::String& s) { return s.removeCharacters (" ").replace (".0:1", ":1"); };
        if (! in) row = { { "BYPASS", "" } };
        else if (v == 1) row = { { "REDUCTION", text ("peakReduction") }, { on ("limit") ? "LIMIT" : "COMPRESS", juce::String (juce::roundToInt (on ("limit") ? tutkal::kLaLimitRatio : tutkal::kLaCompRatio)) + ":1" }, { "REL", "AUTO" } };
        else if (v == 2) row = { { "DEPTH", text ("depth").upToFirstOccurrenceOf (" ", false, false) }, { "NOTE", text ("pumpNote") }, { "SHAPE", text ("pumpShape") }, { "KEY", clock ? "CLOCK" : proc.isSidechainConnected() && (on ("ext") || proc.isKeyHeard()) ? "EXT" : "INT" } };
        else row = { { "THR", text ("threshold").upToFirstOccurrenceOf (" ", false, false) }, { "RATIO", bare (text ("ratio")) }, { "ATT", text ("attack") }, { "REL", on ("autoRelease") ? juce::String ("AUTO") : text ("release") } };
        const float em = 8.2f, adv = juce::GlyphArrangement::getStringWidth (Theme::monoEm (em), "0"); float used = 0.0f; for (auto& [a, b] : row) used += adv * ((float) (a.length() + b.length()) + (b.isEmpty() ? 0.0f : 0.7f));
        const float gap = row.size() > 1 ? (r.getWidth() - used) / (float) (row.size() - 1) : 0.0f, y = r.getBottom() - 4.5f; float x = r.getX();
        for (auto& [a, b] : row)
        {
            word (g, a, em, x, y, 0.7f, juce::Justification::centredLeft); x += adv * ((float) a.length() + (b.isEmpty() ? 0.0f : 0.7f));
            word (g, b, em, x, y, 1.0f, juce::Justification::centredLeft); x += adv * (float) b.length() + gap;
        }
    }
    /** What moves on it besides the columns of the history. */
    int restKey() const { return juce::roundToInt (keyDb * 4.0f) * 1000 + juce::roundToInt (duck * 10.0f); }

    /** Wires between the parts, in sheet units. */
    void paintWires (juce::Graphics& g)
    {
        const float my = kH * 0.5f; auto P = [] (int c, float x, float y) { return at (c) + juce::Point<float> (x, y); };
        for (int c : { cIn, cGain, cMakeup, cDrive }) wire (g, P (c, kW, my), P (c + 1, 0, my), 1.0f);
        for (int c : { cKey, cLowCut, cCurve, cAttack }) wire (g, P (c, kW, my), P (c + 1, 0, my), 0.8f);
        const float side = -12.0f, run = kH + 27.0f, dry = kH + 17.0f;
        path (g, { P (cIn, kW + 10.0f, my), P (cIn, kW + 10.0f, dry), P (cMix, side, dry), P (cMix, side, kH - 11.0f), P (cMix, 0, kH - 11.0f) }, 0.55f);                       // the untouched sound
        path (g, { P (cIn, kW + 10.0f, dry), P (cIn, kW + 10.0f, run + 6.0f), { side, run + 6.0f }, P (cKey, side, my), P (cKey, 0, my) }, 0.55f);                               // the sound listens to itself
        path (g, { P (cRelease, kW, my), P (cRelease, kW + 10.0f, my), P (cRelease, kW + 10.0f, run - kRow - 4.0f), P (cGain, kW * 0.5f, run - 4.0f), P (cGain, kW * 0.5f, kH + 1.0f) }, 0.9f);   // the hold goes up to the gain
        const auto tip = P (cGain, kW * 0.5f, kH + 1.0f); juce::Path h; h.addTriangle (tip.x, tip.y, tip.x - 3.0f, tip.y + 5.0f, tip.x + 3.0f, tip.y + 5.0f); g.setColour (ink (1.0f)); g.fillPath (h);
    }

    /** The whole drawing with every value on it. */
    void paintSheet (juce::Graphics& g)
    {
        const int v = voicing(); paintWires (g);
        const char* title[numCells] { "IN", "GAIN REDUCTION", "MAKEUP", "DRIVE", "MIX", "KEY", "SC LOW CUT", v == 1 ? "REDUCTION" : "THRESHOLD", v == 2 ? "DEPTH" : "ATTACK", "RELEASE" };
        for (int c = 0; c < numCells; ++c)
        {
            const auto o = at (c); const bool hot = open() && c == cell();
            const juce::Graphics::ScopedSaveState keep (g); g.addTransform (juce::AffineTransform::translation (o));
            const juce::Rectangle<float> b (0, 0, kW, kH); g.setColour (juce::Colour (0xff04211d)); g.fillRect (b);
            { const juce::Graphics::ScopedSaveState k2 (g); g.reduceClipRegion (b.toNearestInt()); paintCell (g, c); }
            g.setColour (ink (hot ? 1.0f : 0.45f)); g.drawRect (b.expanded (0.5f), hot ? 1.4f : 0.8f);
            juce::String s;
            switch (c)
            {
                case cIn: s = juce::String (inDb, 1) + " dB"; break;
                case cGain: s = "-" + juce::String (gr, 1) + " dB"; break;
                case cMakeup: s = text ("makeup") + (on ("autoGain") ? "  AUTO +" + juce::String (proc.live.autoDb.load(), 1) : juce::String()); break;
                case cDrive: s = text ("drive"); break;
                case cMix: s = text ("mix") + (on ("in") ? "" : "  BYPASS"); break;
                case cKey: s = v == 2 && on ("pumpClock") ? "CLOCK " + juce::String (bpm(), 1) + " BPM" : juce::String (keyDb, 1) + " dB"; break;
                case cLowCut: s = text ("scHpf"); break;
                case cCurve: s = v == 1 ? text ("peakReduction") + "  LIMIT " + text ("limit") : v == 2 ? text ("threshold") : text ("threshold") + "   " + text ("ratio"); break;
                case cAttack: s = v == 2 ? text ("depth") : v == 1 ? "AUTO" : text ("attack"); break;
                default: s = v == 2 ? text ("pumpNote") + "  " + text ("pumpShape") : v == 1 || on ("autoRelease") ? "AUTO" : text ("release"); break;
            }
            if (v == 2 && on ("pumpClock") && (c == cLowCut || c == cCurve)) { g.setColour (juce::Colour (0xff04211d).withAlpha (0.72f)); g.fillRect (b.expanded (1.5f)); s = "NOT USED"; }     // the clock needs neither
            if (! plain) { word (g, title[c], 8.0f, 0, -8.0f, hot ? 1.0f : 0.75f, juce::Justification::centredLeft); word (g, s, 8.0f, kW, -8.0f, 1.0f, juce::Justification::centredRight); continue; }
            if (c == cKey && s.endsWith (" dB")) { const bool ext = proc.isSidechainConnected() && (on ("ext") || proc.isKeyHeard()); s = ext ? "EXT SC" : "INT"; }     // the switch's own words are gone
            word (g, title[c], 11.0f, 0, -10.0f, hot ? 1.0f : 0.8f, juce::Justification::centredLeft);
            g.setColour (juce::Colour (0xff04211d).withAlpha (0.62f)); g.fillRect (b.reduced (1.0f));
            const float em = juce::jmin (17.0f, (kW - 10.0f) / (0.55f * (float) juce::jmax (1, s.length())));
            for (float a : { 0.18f, 1.0f }) word (g, s, em, kW * 0.5f + (a < 1.0f ? 0.6f : 0.0f), kH * 0.5f, a);
        }
    }

    /** A word inside a drawing (an axis, a meter, a switch). In a small window it would be a few pixels high, so it is left out there. */
    void label (juce::Graphics& g, const juce::String& s, float em, float x, float y, float a, juce::Justification j = juce::Justification::centred) const { if (! plain) word (g, s, em, x, y, a, j); }

    /** Set before each drawing: true when the panel is drawn smaller than its own size (window under kPanelW wide).
        Then only the names and the values are written, larger; the drawings stay, without their small words. */
    bool plain = false;
    static constexpr float kPlainBelow = 1.0f;

    static void word (juce::Graphics& g, const juce::String& s, float em, float x, float y, float a, juce::Justification j = juce::Justification::centred)
    {
        g.setColour (ink (a)); g.setFont (Theme::monoEm (em)); const float w = 200.0f, x0 = j.testFlags (juce::Justification::left) ? x : j.testFlags (juce::Justification::right) ? x - w : x - w * 0.5f;
        g.drawText (s, juce::Rectangle<float> (x0, y - em, w, em * 2.0f), j, false);
    }

private:
    static constexpr int kStay = 75, kDwell = 40, kProbeRate = 8000;      // 2.5 s after the last move; at least 1.3 s on each
    static constexpr float kPushS = 0.4f, kTailS = 1.5f, kAttackS = 0.06f;
    static juce::Colour ink (float a) { return Theme::phosphor.withAlpha (juce::jlimit (0.0f, 1.0f, a)); }
    int voicing() const { return juce::jlimit (0, 3, juce::roundToInt (param ("voicing"))); }
    float param (const juce::String& id) const { auto* q = proc.apvts.getRawParameterValue (id); return q != nullptr ? q->load() : 0.0f; }
    bool on (const char* id) const { return param (id) > 0.5f; }
    float threshold() const { return voicing() == 1 ? -tutkal::kLaPeakRedDb * param ("peakReduction") : param ("threshold"); }
    float bpm() const { const float b = proc.getHostBpm(); return b > 0.0f ? juce::jlimit (40.0f, 300.0f, b) : 120.0f; }
    float recentIn() const { const auto n = proc.historyCount.load (std::memory_order_acquire); return n > 0 ? proc.history[(n - 1) % (uint32_t) TutkalAudioProcessor::kColumns].inPeak.load() : 0.0f; }

    static void grid (juce::Graphics& g, juce::Rectangle<float> b, int across, int up)
    {
        g.setColour (ink (0.09f));
        for (int i = 0; i <= across; ++i) g.fillRect (b.getX() + b.getWidth() * (float) i / (float) across - 0.3f, b.getY(), 0.6f, b.getHeight());
        for (int i = 0; i <= up; ++i) g.fillRect (b.getX(), b.getY() + b.getHeight() * (float) i / (float) up - 0.3f, b.getWidth(), 0.6f);
    }
    static void trace (juce::Graphics& g, const juce::Path& p)
    {
        const std::pair<float, float> halo[] { { 5.6f, 0.10f }, { 2.8f, 0.30f } };
        for (auto [w, a] : halo) { g.setColour (ink (a)); g.strokePath (p, juce::PathStrokeType (w, juce::PathStrokeType::beveled)); }
        g.setColour (ink (1.0f)); g.strokePath (p, juce::PathStrokeType (1.2f, juce::PathStrokeType::beveled));
    }
    static void bar (juce::Graphics& g, float x0, float x1, float y) { juce::Path p; p.startNewSubPath (x0, y); p.lineTo (x1, y); trace (g, p); }
    static void dot (juce::Graphics& g, juce::Point<float> c)
    {
        for (auto [r, a] : { std::pair<float, float> { 5.0f, 0.12f }, { 3.4f, 0.3f } }) { g.setColour (ink (a)); g.fillEllipse (c.x - r, c.y - r, 2 * r, 2 * r); }
        g.setColour (juce::Colour (0xffeafff8)); g.fillEllipse (c.x - 2.0f, c.y - 2.0f, 4.0f, 4.0f);
    }
    static void dash (juce::Graphics& g, juce::Point<float> a, juce::Point<float> b, float alpha)
    {
        const float d[2] { 3.0f, 3.0f }; g.setColour (ink (alpha)); g.drawDashedLine ({ a, b }, d, 2, 0.8f);
    }
    static void arrow (juce::Graphics& g, float x0, float y0, float x1, float y1)
    {
        g.setColour (ink (0.9f)); if (std::abs (y1 - y0) > 4.0f) g.drawArrow ({ x0, y0, x1, y1 }, 0.9f, 4.0f, 3.5f);
    }
    void path (juce::Graphics& g, std::initializer_list<juce::Point<float>> l, float a)
    {
        const std::vector<juce::Point<float>> p (l);
        for (size_t i = 1; i < p.size(); ++i) wire (g, p[i - 1], p[i], a);
    }
    /** A wire with the signal running along it. */
    void wire (juce::Graphics& g, juce::Point<float> a, juce::Point<float> b, float alpha)
    {
        g.setColour (ink (0.55f * alpha)); g.fillRect (juce::Rectangle<float> (a, b).expanded (0.45f));      // every wire runs level or upright
        const float len = a.getDistanceFrom (b), loud = juce::jlimit (0.0f, 1.0f, (inDb + 50.0f) / 50.0f);
        g.setColour (ink (alpha * loud));
        if (loud > 0.02f) for (float d = phase * 16.0f; d < len; d += 16.0f)
        {
            const auto q = a + (b - a) * (d / len); g.fillRect (q.x - 1.3f, q.y - 0.8f, 2.6f, 1.6f); g.fillRect (q.x - 0.8f, q.y - 1.3f, 1.6f, 2.6f);
        }
    }

    /** One push, 18 dB over the threshold, given to a copy of the engine at the settings of the panel; for PUMP two beats of its clock. */
    void push()
    {
        const int v = voicing(); juce::String key; key << v << ' ' << param ("ratio") << ' ' << param ("attack") << ' ' << param ("release") << ' ' << param ("autoRelease") << ' ' << param ("limit") << ' ' << param ("pumpNote") << ' '
            << param ("pumpShape") << ' ' << (v == 2 ? bpm() : 0.0f) << ' ' << (proc.secondEngine() ? 2 : 1) << ' ' << (v == 1 ? param ("peakReduction") : 0.0f);
        if (key == answered) return;
        answered = key;
        const float seconds = v == 2 ? 120.0f / bpm() : kPushS + kTailS; const int n = (int) (seconds * (float) kProbeRate), pressed = v == 2 ? n : (int) (kPushS * (float) kProbeRate);
        tutkal::Params p; p.voicing = v == 0 ? tutkal::kGlue : v == 1 ? tutkal::kLa : v == 2 ? tutkal::kPump : tutkal::kCore; p.gen = proc.secondEngine() ? 2 : 1;
        p.thresholdDb = -30.0f; p.ratio = param ("ratio"); p.attackMs = param ("attack"); p.releaseMs = param ("release"); p.autoRelease = on ("autoRelease"); p.limit = on ("limit"); p.peakReduction = juce::jmax (0.05f, param ("peakReduction"));
        p.pumpClock = true; p.beat = v == 2 ? 0.0 : -1.0; p.bpm = bpm(); p.pumpNote = 0.0625f * std::exp2 (std::round (param ("pumpNote"))); p.pumpShape = juce::roundToInt (param ("pumpShape")); p.depthDb = 12.0f;
        const float x = v == 2 ? 0.0f : juce::Decibels::decibelsToGain ((v == 1 ? -tutkal::kLaPeakRedDb * p.peakReduction : p.thresholdDb) + 18.0f);
        std::vector<float> io ((size_t) n, 0.0f); std::fill (io.begin(), io.begin() + pressed, x); answer.assign ((size_t) n, 0.0f);
        probe.reset(); float* ch[1] { io.data() }; probe.process (ch, 1, nullptr, 0, n, p, answer.data());
    }

    TutkalAudioProcessor& proc;
    tutkal::Engine probe;
    std::vector<float> answer, last;
    juce::String answered, focus, waiting;
    juce::StringArray ids;
    juce::Point<float> camera;
    int now = 0, since = -1000, until = 0, lastMove = -1000;
    int half = 0; bool letGo = true; float duck = 0.0f;                    // PUMP at rest
    float phase = 0.0f, inDb = -60.0f, keyDb = -60.0f, outDb = -60.0f, gr = 0.0f;
};
