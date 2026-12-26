#include "AnalogDoor.h"
#include "MidiClip.h"
#include "GenPanel.h"

namespace jfui
{
namespace
{
/** a sequencer step's own parameter ("seq.s7.note"), not a unit setting such as "seq.swing" */
int plainIndexOf (juce::RangedAudioParameter* p) { return p == nullptr ? 0 : juce::roundToInt (p->convertFrom0to1 (p->getValue())); }
bool isStepId (const juce::String& id) { return id.startsWith ("seq.s") && id.length() > 5 && juce::CharacterFunctions::isDigit (id[5]); }
/** the CLIP key: drag it onto a DAW track = the pattern as a clip (and arms the PATTERN / MIDI switch, RU-8 rule 3);
    a click without a drag saves the clip to Music/JING FANG/MIDI */
struct ClipKey : PanelKey
{
    ClipKey (JingFangProcessor& p, int u) : PanelKey ("CLIP"), proc (p), unit (u) { setMouseCursor (juce::MouseCursor::DraggingHandCursor); }
    void mouseDown (const juce::MouseEvent& e) override { dragged = false; PanelKey::mouseDown (e); }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragged || e.getDistanceFromDragStart() < 6) return;
        dragged = true;
        const auto f = jfclip::writeTemp (proc, unit);
        if (f == juce::File()) return;
        proc.armClip (unit);
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ f.getFullPathName() }, false, this);
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (dragged) { dragged = false; PanelKey::mouseUp (e.withNewPosition (juce::Point<float> (-10.0f, -10.0f))); return; }   // no click after a drag
        PanelKey::mouseUp (e);
    }
    JingFangProcessor& proc;
    int unit;
    bool dragged = false;
};
} // namespace

AnalogDoor::AnalogDoor (JingFangProcessor& p, KnobMaker makeKnob, juce::Rectangle<int> fullBounds, juce::String n, std::function<int()> current)
    : proc (p), full (fullBounds), name (std::move (n)), stepNow (std::move (current))
{
    setInterceptsMouseClicks (true, true);
    const auto& D = doorsLayout()[juce::Identifier (name)];
    auto has = [this] (const juce::String& id) { return proc.apvts.getParameter (id) != nullptr; };
    auto add = [this] (juce::Component* c, juce::Rectangle<int> b) { owned.emplace_back (c); addAndMakeVisible (c); c->setBounds (b); return c; };
    auto list = [&D] (const char* k) -> const juce::Array<juce::var>& { static const juce::Array<juce::var> none; auto* a = D[k].getArray(); return a ? *a : none; };

    for (auto& k : list ("knobs"))
    {
        const auto id = k["id"].toString();
        if (! has (id)) continue;
        auto& kn = makeKnob (id, "", partBox (k["c"], (float) (double) k["d"]), this);
        ++knobCount;
        if (name == "seq" && isStepId (id)) stepCtl[id] = &kn;
        if (name == "seq" && id.endsWith (".vel"))
        {   // the VEL row is a lane (work order 20 Oct, item 5): the same places carry PROB and RATCH knobs, one lane shown at a time
            const auto pre = id.upToLastOccurrenceOf (".", true, false);
            lanes[0].push_back (&kn);
            for (int l = 1; l <= 2; ++l)
            {
                const auto lid = pre + (l == 1 ? "prob" : "ratchet");
                if (! has (lid)) continue;
                auto& lk = makeKnob (lid, "", kn.getBounds(), this);
                lk.setVisible (false);
                lanes[(size_t) l].push_back (&lk);
                stepCtl[lid] = &lk;
                ++knobCount;
            }
        }
    }
    for (auto& s : list ("switches"))
    {
        const auto id = s["id"].toString();
        if (! has (id)) continue;
        auto* sw = add (new BatSwitch (proc, id, (int) s["positions"], (int) s["up"], (int) s["down"], s.hasProperty ("mid") ? (int) s["mid"] : -1),
                        partBox (s["c"], (float) (double) s["d"]));
        if (name == "seq" && isStepId (id)) stepCtl[id] = sw;
    }
    for (auto& s : list ("selectors"))
    {
        const auto id = s["id"].toString();
        if (! has (id)) continue;
        add (new ChickenSelector (proc, id, (int) s["count"]), partBox (s["c"], (float) (double) s["d"]));
    }
    // step keys: the column is the step number in the id (".s<N>" for the sequencer, ".s<N>" after the track for the drums)
    for (auto& s : list ("steps"))
    {
        const auto id = s["id"].toString();
        if (! has (id)) continue;
        auto* k = static_cast<StepKey*> (add (new StepKey (proc, id, (int) s["states"]), partBox (s["c"], (float) (double) s["d"])));
        {   // lighting a step switches its unit on (a pattern written from scratch plays with the next key / PLAY)
            const juce::String unitOn = id.startsWith ("drums.") ? "drums.on" : "seq.on";
            k->onLit = [this, unitOn]
            {
                if (auto* u = proc.apvts.getParameter (unitOn); u != nullptr && u->getValue() < 0.5f) setParamGesture (u, 1.0f);
            };
        }
        const auto tail = id.fromLastOccurrenceOf (".s", false, false);
        keys.push_back ({ tail.getIntValue() - 1, k });
        if (name == "drum" && has (id + ".roll"))
        {   // 2.0 DRUM room: a lit pad; a press picks its track for the edit lane
            k->rollP = proc.apvts.getParameter (id + ".roll");
            k->noteP = proc.apvts.getParameter (id + ".note");
            k->slideP = proc.apvts.getParameter (id + ".slide");
            const int t = id.fromFirstOccurrenceOf ("drums.t", false, false).getIntValue() - 1;
            pads.push_back ({ t, tail.getIntValue() - 1, k });
            k->onPress = [this, t] { if (drumLane != nullptr) drumLane->setTrack (t); };
        }
    }
    if (! keys.empty() || name == "seq")
        for (auto& l : list ("leds"))
        {
            auto* led = static_cast<StepLed*> (add (new StepLed(), partBox (l["c"], (float) (double) l["d"])));
            leds.push_back ({ (int) l["step"], led });
        }
    // keys on the plate: CLEAR puts its parameters back to their defaults as one gesture each
    for (auto& k : list ("keys"))
    {
        const auto& r = k["rect"];
        auto* key = static_cast<PanelKey*> (add (new PanelKey (k["label"].toString()), { (int) r[0], (int) r[1], (int) r[2], (int) r[3] }));
        key->fontPx = (int) r[3] > 40 ? 15.0f : 10.0f;              // 2.0 DRUM room: the big PLAY
        key->setTooltip (k["tip"].toString());
        if (k.hasProperty ("source"))
        {   // PATTERN / MIDI (daw.seq / daw.drums): the label says which plays; a dragged clip shows ARMED until its first note
            auto* p = proc.apvts.getParameter (k["source"]["param"].toString());
            const int unit = (int) k["source"]["unit"];
            if (p == nullptr) { key->setVisible (false); continue; }
            key->isOn = [p] { return p->getValue() > 0.5f; };
            key->onClick = [this, p, unit, key]
            {
                setParamGesture (p, p->getValue() > 0.5f ? 0.0f : 1.0f);
                proc.disarmClip (unit);                                // a click decides: no armed switch left behind
                key->repaint();
            };
            sourceKeys.push_back ({ key, unit });
            continue;
        }
        if (k.hasProperty ("clip"))
        {   // replace the plain key by a ClipKey in the same place
            const int unit = (int) k["clip"];
            const auto b = key->getBounds();
            removeChildComponent (key);
            owned.pop_back();
            auto* ck = static_cast<ClipKey*> (add (new ClipKey (proc, unit), b));
            ck->fontPx = 10.0f;
            ck->setTooltip (k["tip"].toString());
            ck->onClick = [this, unit, ck]
            {
                const auto f = jfclip::saveToMusic (proc, unit);
                ck->setTooltip (f == juce::File() ? juce::String ("CLIP: it could not be saved") : "CLIP: saved as " + f.getFileName());
            };
            continue;
        }
        if (k.hasProperty ("play"))
        {   // PLAY: on + free mode (runs on its own clock); lit while it runs; again: back to hold (waits for a key)
            const auto& pl = k["play"];
            auto* onP = proc.apvts.getParameter (pl["on"].toString());
            auto* modeP = proc.apvts.getParameter (pl["mode"].toString());
            const float freeV = (float) (double) pl["free"], holdV = (float) (double) pl["hold"];
            if (onP == nullptr || modeP == nullptr) { key->setVisible (false); continue; }
            auto plain = [] (juce::RangedAudioParameter* p) { return p->convertFrom0to1 (p->getValue()); };
            const int unit = pl["on"].toString().startsWith ("drums") ? 1 : 0;
            // in a playing host PLAY mirrors the host: lit while the unit runs on the host's grid (the DAW's notes drive it)
            key->isOn = [this, onP, modeP, freeV, plain, unit]
            {
                if (proc.inHost() && proc.hostPlaying()) return (unit == 0 ? proc.live().seqStep : proc.drumStep()) >= 0;
                return plain (onP) > 0.5f && std::abs (plain (modeP) - freeV) < 0.5f;
            };
            key->onClick = [this, onP, modeP, freeV, holdV, plain, key, unit]
            {
                if (proc.inHost() && proc.hostPlaying()) return;   // the DAW plays: no second playback inside the plug-in (owner 20 Oct)
                const bool playing = plain (onP) > 0.5f && std::abs (plain (modeP) - freeV) < 0.5f;
                if (playing) setParamGesture (modeP, holdV);
                else { setParamGesture (onP, 1.0f); setParamGesture (modeP, freeV); }
                // in a stopped host PLAY previews; the host's start carries it on, its stop ends it (RU-8 rule 2)
                if (proc.inHost()) proc.requestPreview (unit, ! playing && ! proc.hostPlaying());
                key->repaint();
            };
            if (! proc.isStandalone())
                key->setTooltip ("PLAY: a preview while your host is stopped; a playing host drives it");
            playKeys.push_back (key);
            continue;
        }
        juce::StringArray ids;
        if (auto* a = k["clear"].getArray()) for (auto& id : *a) ids.add (id.toString());
        if (name == "seq")   // the lanes and chord notes added after the plate's list (PROB / RATCH, GENERATE's chords)
            for (int st = 1; st <= 16; ++st) for (auto f : { "prob", "ratchet", "c1", "c2", "c3" }) ids.add ("seq.s" + juce::String (st) + "." + f);
        key->onClick = [this, ids]
        {
            proc.armGlide();                                   // product-set values glide (interface signature)
            for (auto& id : ids)
                if (auto* p = proc.apvts.getParameter (id))
                {   // every field back to its default, and every step off (an empty grid)
                    const bool stepOn = id.startsWith ("seq.s") && id.endsWith (".on");
                    p->beginChangeGesture();
                    p->setValueNotifyingHost (stepOn ? 0.0f : p->getDefaultValue());
                    p->endChangeGesture();
                }
        };
    }
    // TEMPO: the panel's tempo (both doors share it); with a host tempo it shows that and does not move
    for (auto& t : list ("tempo"))
    {
        auto* k = static_cast<ValueKnob*> (add (new ValueKnob(), partBox (t["c"], (float) (double) t["d"])));
        k->lo = 40; k->hi = 240; k->def = 120; k->value = proc.userTempo();
        k->onChange = [this] (float v) { proc.setUserBpm (std::round (v)); };
        k->setTooltip ("TEMPO: beats per minute; the host's own when it has one");
        tempoKnobs.push_back ({ k, juce::Point<float> ((float) (double) t["c"][0], (float) (double) t["c"][1] + (float) (double) t["d"] * 0.5f + 11.0f) });
    }
    for (auto& pk : list ("pickers"))
    {
        if (! has ("drums.on")) break;
        const auto& r = pk["rect"];
        add (new TrackPicker (proc, (int) pk["track"]), { (int) r[0], (int) r[1], (int) r[2], (int) r[3] });
    }
    if (name == "seq" && has ("gen.density"))
    {   // GENERATE (GENERATE_PLAN §8.5): the step field becomes the piano roll; the step keys and LEDs give way to it, each step's
        // knobs and switches move to the selected step's column
        for (auto& [i, k] : keys) k->setVisible (false);
        for (auto& [i, l] : leds) l->setVisible (false);
        const juce::Rectangle<int> field (8, 166, 1146, 401);   // doors.json seq module 3
        auto* gp = new SeqGenPanel (proc, makeKnob, stepNow, stepCtl, field.getPosition());
        add (gp, field);
        gp->selectStep (0);
        genPanel = gp;
    }
    if (name == "drum" && has ("gen.drum_density"))
    {
        // the line between the step numbers and the step keys; the step LEDs there give way (the keys light the playing step)
        for (auto& [i, l] : leds) l->setVisible (false);
        auto* dg = new DrumGenBlock (proc, makeKnob);
        add (dg, { 342, 113, 804, 24 });
        drumGen = dg;
    }
    if (! pads.empty())
    {   // 2.0 DRUM room: the edit lane in the space the closer rows freed (doors.json drum module 2 ends at 567)
        auto* lane = new DrumEditLane (proc);
        add (lane, { 8, 474, 1146, 88 });
        drumLane = lane;
        for (auto& c : owned)
            if (auto* tp = dynamic_cast<TrackPicker*> (c.get())) tp->renderWave();
    }
    layoutDoor();
}

void AnalogDoor::layoutDoor()
{
    const int h = juce::roundToInt ((float) full.getHeight() * amount);
    setBounds (full.withHeight (juce::jmax (1, h)));
    setVisible (amount > 0.001f);
}

void AnalogDoor::tick()
{
    if (amount != target)
    {
        const float d = target - amount;
        amount = std::abs (d) < 0.02f ? target : amount + d * 0.42f;
        layoutDoor();
    }
    if (! isVisible()) return;
    for (auto& [k, unit] : sourceKeys)
    {   // PATTERN / MIDI / ARMED
        const auto want = proc.clipArmed (unit) ? juce::String ("ARMED") : (k->isOn && k->isOn() ? juce::String ("MIDI") : juce::String ("PATTERN"));
        if (k->text != want) { k->text = want; k->repaint(); }
    }
    {   // the PLAY light follows the switches (and the host); repaint only when it changes
        int sig = 0;
        for (auto* k : playKeys) sig = sig * 2 + (k->isOn && k->isOn() ? 1 : 0);
        if (sig != playSig) { playSig = sig; for (auto* k : playKeys) k->repaint(); }
        const float a = proc.inHost() && proc.hostPlaying() ? 0.5f : 1.0f;   // faint while the host plays: it follows the host
        for (auto* k : playKeys) if (k->getAlpha() != a) k->setAlpha (a);
    }
    {   // steps past the pattern's length are dim, so a 7/8 or 9/8 preset shows its own length (owner 18 Oct)
        auto* lenP = proc.apvts.getParameter (name == "drum" ? "drums.length" : "seq.length");
        const int len = lenP != nullptr ? juce::roundToInt (lenP->convertFrom0to1 (lenP->getValue())) : 16;
        if (len != shownLength)
        {
            shownLength = len;
            for (auto& [i, k] : keys) k->setAlpha (i < len ? 1.0f : 0.35f);
            for (auto& [i, l] : leds) l->setAlpha (i < len ? 1.0f : 0.35f);
        }
    }
    for (auto& [k, at] : tempoKnobs)
    {
        const float bpm = proc.tempoBpm();
        const bool host = proc.tempoFromHost();
        if (k->isEnabled() == host) k->setEnabled (! host);
        if (std::abs (k->value - bpm) > 0.01f || host != tempoHostShown)
        {
            k->value = bpm; k->repaint();
            repaint (juce::Rectangle<int> (90, 14).withCentre (at.toInt()));
        }
    }
    tempoHostShown = proc.tempoFromHost();
    // ---- 7: the track windows follow the kit (preset arrows, the DRUMS slot, a host restore)
    for (auto& c : owned)
        if (auto* tp = dynamic_cast<TrackPicker*> (c.get()))
            if (const auto n = proc.drumTrackName (tp->track); n != tp->shown) { tp->shown = n; if (drumLane != nullptr) tp->renderWave(); tp->repaint(); if (drumLane != nullptr) drumLane->repaint(); }
    if (genPanel != nullptr) genPanel->tick();
    if (drumGen != nullptr) drumGen->tick();
    const int s = stepNow ? stepNow() : -1;
    if (! pads.empty())
    {   // the pads redraw when a step's state, roll, pitch or slide changes (a roll of GENERATE, the lane, a preset)
        int sig = 0;
        for (auto& pd : pads)
            sig = sig * 31 + pd.key->state() * 125 + plainIndexOf (pd.key->rollP) * 25 + plainIndexOf (pd.key->noteP) + 24 + plainIndexOf (pd.key->slideP) * 7;
        if (sig != padSig) { padSig = sig; for (auto& pd : pads) pd.key->repaint(); repaint(); }
        if (drumLane != nullptr)
        {
            drumLane->tick (s);
            if (drumLane->track() != laneTrackShown) { laneTrackShown = drumLane->track(); repaint(); }
        }
    }
    if (s == lastStep) return;
    if (! pads.empty()) { repaint (columnRect (lastStep)); repaint (columnRect (s)); }
    lastStep = s;
    for (auto& [i, l] : leds) { const bool lit = i == s; if (l->lit != lit) { l->lit = lit; l->repaint(); } }
    for (auto& [i, k] : keys) { const bool on = i == s; if (k->playing != on) { k->playing = on; k->repaint(); } }
}

//==============================================================================
void roomGround (juce::Graphics& g, juce::Rectangle<float> b)
{
    juce::Path plate; plate.addRoundedRectangle (b, 6.0f);
    g.setColour (Modern::bg); g.fillPath (plate);
}

void roomFrame (juce::Graphics& g, juce::Rectangle<float> b)
{
    g.setColour (juce::Colours::black.withAlpha (0.8f)); g.drawRoundedRectangle (b.reduced (0.5f), 6.0f, 1.2f);
}

void roomModule (juce::Graphics& g, juce::Rectangle<float> mr, const juce::String& title, bool rule)
{
    g.setColour (Modern::panel); g.fillRoundedRectangle (mr, 8.0f);
    g.setColour (Modern::line); g.drawRoundedRectangle (mr.reduced (0.5f), 8.0f, 1.0f);
    if (title.isNotEmpty()) roomPrint (g, title, mr.getX() + 14.0f, mr.getY() + 16.0f, RoomPrint::title, 12.5f, juce::Justification::left);
    if (rule) { g.setColour (kLed.withAlpha (0.8f)); g.fillRect (mr.getX() + 14.0f, mr.getY() + 30.0f, 22.0f, 2.0f); }   // the room's one accent
}

void roomWell (juce::Graphics& g, juce::Rectangle<float> wr)
{
    g.setColour (Modern::well); g.fillRoundedRectangle (wr, 6.0f);
    g.setColour (Modern::line); g.drawRoundedRectangle (wr.reduced (0.5f), 6.0f, 1.0f);
}

void roomPrint (juce::Graphics& g, const juce::String& text, float x, float y, RoomPrint kind, float size, juce::Justification j)
{   // a module's title is the big spaced cream one; heads (columns, step numbers) are cream at label size, the rest are dim labels
    const bool title = kind == RoomPrint::title;
    g.setColour (title ? Pal::cream : (kind == RoomPrint::head ? Pal::cream.withAlpha (0.88f) : Modern::label.withAlpha (0.8f)));
    g.setFont (heros (title ? size * 0.96f : size * 0.80f, true).withExtraKerningFactor (title ? 0.16f : 0.04f));
    g.drawSingleLineText (text, juce::roundToInt (x), juce::roundToInt (y) + 4, j);
}

void drawModernRoom (juce::Graphics& g, const juce::String& name, juce::Rectangle<float> b)
{   // JING FANG 2.0 room: warm graphite, flat modules with hairline borders, flat screens, the plate's printing drawn in code
    const auto& D = doorsLayout()[juce::Identifier (name)];
    auto rectOf = [] (const juce::var& r) { return juce::Rectangle<float> ((float) (double) r[0], (float) (double) r[1], (float) (double) r[2], (float) (double) r[3]); };
    g.setColour (Modern::bg); g.fillRect (b);
    if (auto* mods = D["modules"].getArray())
        for (auto& m : *mods)
        {
            const auto mr = rectOf (m["rect"]);
            bool rule = m["title"].toString().isNotEmpty();
            // the thin green rule under the title is left out where a screen starts right under it
            if (auto* ws = D["windows"].getArray(); ws != nullptr && rule)
                for (auto& w : *ws)
                    if (juce::Rectangle<float> (mr.getX() + 14.0f, mr.getY() + 30.0f, 22.0f, 2.0f).intersects (rectOf (w).translated (0.0f, -2.0f))) rule = false;
            roomModule (g, mr, {}, rule);
        }
    if (auto* ws = D["windows"].getArray()) for (auto& w : *ws) roomWell (g, rectOf (w));
    if (auto* rs = D["round_windows"].getArray())
        for (auto& rw : *rs)
        {
            const float r = (float) (double) rw["r"];
            const auto c = juce::Point<float> ((float) (double) rw["c"][0], (float) (double) rw["c"][1]);
            g.setColour (Modern::well); g.fillEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c));
            g.setColour (Modern::line); g.drawEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c).reduced (0.5f), 1.0f);
        }
    if (auto* pr = D["prints"].getArray())
        for (auto& p : *pr)
        {   // a module title is a print whose text names a module, or one marked as a title (DESTINATIONS, the second title of its module)
            const bool gold = p["ink"].toString() == "gold", second = (bool) p["title"];
            bool title = second;
            if (gold)
                if (auto* mods = D["modules"].getArray())
                    for (auto& m : *mods) if (m["title"].toString() == p["text"].toString()) title = true;
            if (second) { g.setColour (kLed.withAlpha (0.8f)); g.fillRect ((float) (double) p["x"], (float) (double) p["y"] + 14.0f, 22.0f, 2.0f); }
            const auto al = p["align"].toString();
            roomPrint (g, p["text"].toString(), (float) (double) p["x"], (float) (double) p["y"], title ? RoomPrint::title : (gold ? RoomPrint::head : RoomPrint::label),
                       (float) (double) p["size"], al == "CENTER" ? juce::Justification::horizontallyCentred : (al == "RIGHT" ? juce::Justification::right : juce::Justification::left));
        }
}

void AnalogDoor::paint (juce::Graphics& g)
{
    const auto b = juce::Rectangle<float> (0.0f, 0.0f, (float) full.getWidth(), (float) full.getHeight());
    juce::Path clip; clip.addRoundedRectangle (b, 6.0f);
    g.saveState();
    g.reduceClipRegion (clip);
    drawModernRoom (g, name, b);       // every room (owner 8 Dec: one language across the device)
    if (! pads.empty() && lastStep >= 0)
    {   // the playing column lit from the first row to the last
        g.setColour (kLed.withAlpha (0.07f)); g.fillRoundedRectangle (columnRect (lastStep).toFloat(), 5.0f);
    }
    g.restoreState();
    g.setColour (juce::Colours::black.withAlpha (0.8f)); g.drawRoundedRectangle (b.reduced (0.5f), 6.0f, 1.2f);
    for (auto& [k, at] : tempoKnobs)
    {   // the tempo, always readable
        g.setColour (proc.tempoFromHost() ? Pal::gold : kKeyText);
        g.setFont (heros (9.0f, true));
        g.drawText ((proc.tempoFromHost() ? "HOST " : "") + juce::String (juce::roundToInt (proc.tempoBpm())) + " BPM",
                    juce::Rectangle<float> (90.0f, 14.0f).withCentre (at), juce::Justification::centred, false);
    }
    if (name == "drum" && proc.apvts.getParameter ("drums.on") == nullptr)
    {   // the drum engine's parameters are not in this build yet: say so on the glass
        g.setColour (kKeyTextDim);
        g.setFont (heros (12.0f, true));
        g.drawText ("The drum machine arrives with the engine's drums.* parameters.", b.withTop (b.getHeight() * 0.5f - 10.0f).withHeight (20.0f),
                    juce::Justification::centred, false);
    }
}

juce::Rectangle<int> AnalogDoor::columnRect (int step) const
{
    juce::Rectangle<int> r;
    for (auto& pd : pads) if (pd.step == step) r = r.isEmpty() ? pd.key->getBounds() : r.getUnion (pd.key->getBounds());
    return r.expanded (2, 4);
}

void AnalogDoor::paintOverChildren (juce::Graphics& g)
{
    if (pads.empty()) return;
    // a slide is a link into its step from the one before (the note glides there without a new hit)
    g.setColour (kLed.withAlpha (0.9f));
    for (auto& pd : pads)
    {
        if (pd.step == 0 || pd.key->slideP == nullptr || pd.key->slideP->getValue() < 0.5f) continue;
        for (auto& q : pads)
            if (q.track == pd.track && q.step == pd.step - 1)
            {
                const auto a = q.key->getBounds().toFloat(), c = pd.key->getBounds().toFloat();
                const float y = c.getCentreY(), x0 = a.getRight() - a.getWidth() * 0.18f, x1 = c.getX() + c.getWidth() * 0.18f;
                g.fillRoundedRectangle (x0, y - 1.5f, x1 - x0, 3.0f, 1.5f);
                juce::Path ar; ar.addTriangle (x1 - 6.0f, y - 4.0f, x1 - 6.0f, y + 4.0f, x1 + 1.0f, y);
                g.fillPath (ar);
            }
    }
    if (drumLane != nullptr)
        for (auto& c : owned)
            if (auto* tp = dynamic_cast<TrackPicker*> (c.get()); tp != nullptr && tp->track == drumLane->track())
            {   // the track the edit lane shows: a green mark beside its window
                const auto r = tp->getBounds().toFloat();
                g.setColour (kLed); g.fillRoundedRectangle (r.getX() - 8.0f, r.getY() + 5.0f, 3.0f, r.getHeight() - 10.0f, 1.5f);
            }
}

//==============================================================================
void AnalogDoor::TrackPicker::renderWave()
{
    // the sound once, offline: note 60 at velocity 0.7 held for its family's gate, as the drum machine plays it; 64 peak bins
    wave.clear();
    const auto full = proc.drumTrackName (track, true);
    for (int i : proc.drumPresetIndices())
    {
        const auto& pe = proc.presetEntry (i);
        if (pe.family + "/" + pe.name != full) continue;
        svl::Preset d;
        if (! svl::presetFromXml (pe.xml.toStdString(), d)) return;
        constexpr double sr = 22050.0;
        auto e = std::make_unique<svl::Engine>();
        e->prepareTrack (sr);
        e->setParams (d.params, true);
        const int total = (int) (sr * 0.6), gate = (int) (sr * svl::drumGateSeconds (d.meta.family));
        std::vector<float> l ((size_t) total), r ((size_t) total);
        e->noteOn (60, 0.7f, 0);
        for (int at = 0; at < total; at += 256)
        {
            const int n = juce::jmin (256, total - at);
            if (at <= gate && gate < at + n) e->noteOff (60, gate - at);
            e->process (l.data() + at, r.data() + at, n);
        }
        constexpr int bins = 64;
        wave.assign (bins, 0.0f);
        float mx = 1.0e-6f;
        for (int b = 0; b < bins; ++b)
        {
            for (int k = b * total / bins; k < (b + 1) * total / bins; ++k) wave[(size_t) b] = std::fmax (wave[(size_t) b], std::fabs (l[(size_t) k]) + std::fabs (r[(size_t) k]));
            mx = std::fmax (mx, wave[(size_t) b]);
        }
        for (auto& w : wave) w /= mx;
        return;
    }
}

void AnalogDoor::TrackPicker::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    if (! wave.empty())
    {   // the sound's shape, faint, behind the name
        juce::Path p;
        const float x0 = 4.0f, w = b.getWidth() - 22.0f, mid = b.getCentreY(), h = b.getHeight() * 0.42f;
        p.startNewSubPath (x0, mid);
        for (size_t i = 0; i < wave.size(); ++i) p.lineTo (x0 + w * (float) i / (float) (wave.size() - 1), mid - h * wave[i]);
        for (size_t i = wave.size(); i-- > 0;) p.lineTo (x0 + w * (float) i / (float) (wave.size() - 1), mid + h * wave[i]);
        p.closeSubPath();
        g.setColour (kLed.withAlpha (0.16f)); g.fillPath (p);
    }
    const auto n = proc.drumTrackName (track);
    g.setColour (n.isEmpty() ? kKeyTextDim : kLed);
    g.setFont (heros (10.5f, true));
    g.drawFittedText (n.isEmpty() ? juce::String ("-") : n, getLocalBounds().reduced (6, 2), juce::Justification::centredLeft, 1);
    g.setColour (kKeyTextDim);
    juce::Path t; t.addTriangle (b.getRight() - 12.0f, b.getCentreY() - 2.0f, b.getRight() - 6.0f, b.getCentreY() - 2.0f, b.getRight() - 9.0f, b.getCentreY() + 2.5f);
    g.fillPath (t);
}

void AnalogDoor::TrackPicker::mouseUp (const juce::MouseEvent& e)
{
    if (! contains (e.getPosition())) return;
    juce::Component::SafePointer<TrackPicker> self (this);
    list().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this),
                          [self] (int r) { if (self != nullptr && r > 0) { self->proc.setDrumTrack (self->track, r - 1); self->repaint(); } });
}

juce::PopupMenu AnalogDoor::TrackPicker::list() const
{
    juce::PopupMenu menu;
    const auto idx = proc.drumPresetIndices();
    juce::String fam;
    juce::PopupMenu sub;
    for (int i : idx)
    {
        const auto& pe = proc.presetEntry (i);
        if (pe.family != fam) { if (fam.isNotEmpty()) menu.addSubMenu (fam.fromFirstOccurrenceOf ("Drums - ", false, false), sub); sub = juce::PopupMenu(); fam = pe.family; }
        sub.addItem (i + 1, pe.name, true, pe.family + "/" + pe.name == proc.drumTrackName (track, true));
    }
    if (fam.isNotEmpty()) menu.addSubMenu (fam.fromFirstOccurrenceOf ("Drums - ", false, false), sub);
    graphite (menu);
    return menu;
}
} // namespace jfui
