#include "ScoreRoom.h"
#include "../Analog.h"

namespace svlscore::ui
{
using namespace jfui;

namespace
{
const juce::Colour kRecRed (0xffE0241A);                        // the camera's REC
constexpr float kStaff = 12.0f;                                 // the staff's space

juce::String shortPath (const juce::File& f)
{
    const auto home = juce::File::getSpecialLocation (juce::File::userHomeDirectory);
    return f.isAChildOf (home) ? "~/" + f.getRelativePathFrom (home).replaceCharacter ('\\', '/') : f.getFullPathName();
}

/** MUSICXML / MIDI: a click saves the file, a drag hands it over */
struct FileKey : PanelKey
{
    FileKey (const juce::String& t, std::function<void()> drag) : PanelKey (t), onDrag (std::move (drag)) { setMouseCursor (juce::MouseCursor::DraggingHandCursor); }
    void mouseDown (const juce::MouseEvent& e) override { dragged = false; PanelKey::mouseDown (e); }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragged || e.getDistanceFromDragStart() < 6) return;
        dragged = true;
        onDrag();
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (dragged) { dragged = false; PanelKey::mouseUp (e.withNewPosition (juce::Point<float> (-10.0f, -10.0f))); return; }   // no click after a drag
        PanelKey::mouseUp (e);
    }
    std::function<void()> onDrag;
    bool dragged = false;
};
} // namespace

juce::File& ScoreRoom::exportFolderOverrideForTests() { static juce::File f; return f; }

ScoreRoom::ScoreRoom (JingFangProcessor& p, juce::Rectangle<int> area) : proc (p), full (area)
{
    setInterceptsMouseClicks (true, true);
    // on the other rooms' grid: 8 in from the edge, 8 between the modules
    const float W = (float) area.getWidth(), H = (float) area.getHeight(), m = 8.0f;
    source = { m, m, W - 2.0f * m, 54.0f };
    legend = { m, H - m - 76.0f, 716.0f, 76.0f };
    out = { legend.getRight() + m, legend.getY(), W - 2.0f * m - legend.getRight(), 76.0f };
    score = { m, source.getBottom() + m, W - 2.0f * m, legend.getY() - source.getBottom() - 2.0f * m };
    well = { score.getX() + 14.0f, score.getY() + 42.0f, score.getWidth() - 28.0f, score.getHeight() - 56.0f };

    auto add = [this] (PanelKey* k, juce::Rectangle<float> r, const char* tip, std::function<void()> click)
    {
        keys.emplace_back (k); addAndMakeVisible (k); k->setBounds (r.toNearestInt());
        k->fontPx = 10.0f; k->setTooltip (tip); k->onClick = std::move (click);
        return k;
    };
    const float y = source.getY() + 14.0f, h = 26.0f;
    int i = 0;
    for (auto [x, w, tip] : { std::tuple<float, float, const char*> { 116.0f, 72.0f, "LIVE: what you play while REC is on, as a staff" },
                              { 194.0f, 72.0f, "SEQ: the pattern of the sequencer or the arp, as a staff" },
                              { 272.0f, 104.0f, "GENERATE: what the last ROLL, RHYTHM or NOTES wrote, as a staff" } })
    {
        const auto k = (Kind) i++;
        add (new PanelKey (sourceName (k)), { x, y, w, h }, tip, [this, k] { show (k); })->isOn = [this, k] { return shownKind == k; };
    }
    add (new PanelKey ("FOLLOW"), { 396.0f, y, 92.0f, h }, "FOLLOW: the page shows what you touched last; a source key keeps it on that source",
         [this] { setFollow (! follow); })->isOn = [this] { return follow; };
    auto* rec = add (new PanelKey ("REC"), { 512.0f, y, 76.0f, h }, "REC: writes what you play into LIVE; each REC starts a new take; PLAY is never written", [this] { record(); });
    rec->isOn = [this] { return proc.scoreArmed(); };
    rec->lit = kRecRed;
    add (new PanelKey ("OVERDUB"), { 594.0f, y, 104.0f, h }, "OVERDUB: the next REC writes on top of the take instead of starting a new one",
         [this] { proc.scoreMemory.overdub = ! proc.scoreMemory.overdub; if (auto* k = key ("OVERDUB")) k->repaint(); })->isOn = [this] { return proc.scoreMemory.overdub; };
    add (new PanelKey ("CLEAR"), { 704.0f, y, 76.0f, h }, "CLEAR: empties the LIVE page", [this] { proc.scoreClear(); stick = true; say ("LIVE is empty."); });

    auto file = [this, add] (const char* word, bool midi, juce::Rectangle<float> r, const char* tip)
    {
        add (new FileKey (word, [this, midi]
             {
                 const auto f = exportFile (midi, true);
                 if (f == juce::File()) fileText = "Nothing to drag: this source has no notes.";
                 else
                 {
                     const juce::StringArray files { f.getFullPathName() };
                     const bool taken = handOver ? handOver (files) : juce::DragAndDropContainer::performExternalDragDropOfFiles (files, false, this);
                     fileText = taken ? "Drop it where you want it:\n" + f.getFileName() : juce::String ("The drag did not start: a click saves the file instead.");
                 }
                 repaint (out.toNearestInt());
             }), r, tip,
             [this, midi]
             {
                 const auto f = exportFile (midi, false);
                 fileText = f != juce::File() ? "Saved in " + shortPath (f.getParentDirectory()) + "\n" + f.getFileName() : juce::String ("Nothing to save: this source has no notes.");
                 repaint (out.toNearestInt());
             });
    };
    file ("MUSICXML", false, { out.getX() + 104.0f, out.getY() + 9.0f, 112.0f, h }, "MUSICXML: a click saves the staff for a notation program, a drag hands it over");
    file ("MIDI", true, { out.getX() + 222.0f, out.getY() + 9.0f, 84.0f, h }, "MIDI: a click saves the notes as a clip, a drag hands it to the DAW; commas go as bends");

    addAndMakeVisible (page);
    page.setBounds (well.reduced (2.0f).toNearestInt());
    page.setTooltip ("SCORE: the gold sign beside a note shows how many commas it is raised or lowered; the wheel scrolls");

    const auto& defs = svl::paramDefs();
    for (int k = 0; k < svl::kNumParams; ++k)
    {
        const auto& id = defs[(size_t) k].id;
        if (id.rfind ("seq.", 0) == 0 || id.rfind ("arp.", 0) == 0) patternParams.push_back (k);
        else if (id.rfind ("tuning.", 0) == 0) scaleParams.push_back (k);
    }
    // as the last window left it; a first look goes to the pattern when there is one and nothing was recorded
    const auto& keep = proc.scoreMemory;
    follow = keep.follow;
    shownKind = (Kind) juce::jlimit (0, 2, keep.shown);
    if (follow && shownKind == Kind::live && proc.scoreLive.empty() && (proc.exactValue (svl::SEQ_ON) > 0.5f || proc.exactValue (svl::ARP_ON) > 0.5f)) shownKind = Kind::seq;
    patternSeen = patternNow = hashOf (patternParams);
    scaleSeen = hashOf (scaleParams);
    liveSeen = proc.scoreLiveVersion();
    generateSeen = proc.scoreGenerateVersion();
    recSeen = proc.scoreArmed();
    layoutDoor();
}

PanelKey* ScoreRoom::key (const juce::String& word) const
{
    for (auto& k : keys) if (k->text == word) return k.get();
    return nullptr;
}

void ScoreRoom::layoutDoor()
{
    setBounds (full.withHeight (juce::jmax (1, juce::roundToInt ((float) full.getHeight() * amount))));
    setVisible (amount > 0.001f);
}

// ---------------------------------------------------------------------------------------------------------- what the page shows
void ScoreRoom::tick()
{
    watch();
    if (amount != target)
    {
        const float d = target - amount;
        amount = std::abs (d) < 0.02f ? target : amount + d * 0.42f;   // ~6 frames at 30 Hz, as the other doors
        layoutDoor();
    }
    if (recSeen != proc.scoreArmed()) { recSeen = proc.scoreArmed(); repaint(); }
    if (passingTicks > 0 && --passingTicks == 0) { passing.clear(); repaint (source.toNearestInt()); }
    if (isVisible()) build (shownKind);
}

juce::uint64 ScoreRoom::hashOf (const std::vector<int>& params) const
{
    juce::uint64 h = 0xcbf29ce484222325ull;
    auto mix = [&h] (juce::uint32 v) { h = (h ^ v) * 0x100000001b3ull; };
    for (int i : params) { const float v = proc.exactValue (i); juce::uint32 b; std::memcpy (&b, &v, sizeof (b)); mix (b); }
    if (&params == &scaleParams) { mix (proc.labActive() ? 1u : 0u); mix ((juce::uint32) proc.labTableVersion()); mix ((juce::uint32) juce::roundToInt (proc.tempoBpm() * 10.0f)); }
    return h;
}

void ScoreRoom::watch()
{
    auto& live = slots[(size_t) Kind::live]; auto& seq = slots[(size_t) Kind::seq]; auto& gen = slots[(size_t) Kind::generate];
    if (proc.scoreLiveVersion() != liveSeen)
    {
        liveSeen = proc.scoreLiveVersion();
        live.dirty = true;
        if (follow && proc.scoreArmed() && ! proc.scoreLive.empty()) turnTo (Kind::live);
    }
    // the grid, the tuning or the tempo: the pattern is written differently, but nobody touched it
    if (const auto h = hashOf (scaleParams); h != scaleSeen) { scaleSeen = h; seq.dirty = true; }
    // the pattern: a change counts once it has stood for two ticks (the audio thread confirms a written value one block later)
    ++sinceGenerate;
    if (const auto h = hashOf (patternParams); h != patternNow) { patternNow = h; patternAge = 0; }
    else if (patternAge < 2 && ++patternAge == 2 && h != patternSeen)
    {
        patternSeen = h;
        seq.dirty = true;
        const bool on = proc.exactValue (svl::SEQ_ON) > 0.5f || proc.exactValue (svl::ARP_ON) > 0.5f;
        if (follow && on && sinceGenerate > 10) turnTo (Kind::seq);
    }
    if (proc.scoreGenerateVersion() != generateSeen)
    {   // GENERATE writes the pattern too: the page goes to GENERATE, and what it changed in SEQ is no touch of its own
        generateSeen = proc.scoreGenerateVersion();
        sinceGenerate = 0;
        gen.dirty = true;
        if (follow) turnTo (Kind::generate);
    }
}

void ScoreRoom::turnTo (Kind k)
{
    if (k == shownKind) return;
    shownKind = k;
    proc.scoreMemory.shown = (int) k;                          // the next window opens on this page
    scrollY = 0; stick = true;
    slots[(size_t) k].dirty = true;                             // the page is engraved again for this source
    sheet.reset();
    repaint();
}

void ScoreRoom::show (Kind k)
{
    setFollow (false);
    turnTo (k);
}

void ScoreRoom::setFollow (bool f) { follow = proc.scoreMemory.follow = f; passing.clear(); repaint(); }

void ScoreRoom::record()
{
    const bool on = ! proc.scoreArmed();
    proc.scoreArm (on, proc.scoreMemory.overdub);
    if (on) { show (Kind::live); stick = true; }
    say (on ? juce::String() : "REC off: the take is kept.");
}

void ScoreRoom::say (const juce::String& line) { passing = line; passingTicks = line.isEmpty() ? 0 : 150; repaint(); }

void ScoreRoom::build (Kind k, bool now)
{
    auto& s = slots[(size_t) k];
    if (! s.dirty) return;
    const double t0 = juce::Time::getMillisecondCounterHiRes();
    if (! now && writing() && t0 < nextLive) return;            // a long take: the staff costs at most a tenth of the time
    s.dirty = false;
    const auto& keep = proc.scoreMemory;
    feed::Feed f;
    feed::Scale scale;
    if (k == Kind::live)
    {
        f = proc.scoreLive.snapshot (proc.scoreNowBeat(), proc.tempoBpm());
        f.referenceHz = keep.liveReference; scale = keep.liveScale; s.name = keep.liveName;
    }
    else if (k == Kind::generate) { f = keep.generated; scale = keep.generatedScale; s.name = keep.generatedName; }
    else
    {
        const auto ps = proc.exactValues();
        scale = proc.scoreScale(); s.name = proc.currentName();
        if (ps[svl::SEQ_ON] > 0.5f || ps[svl::ARP_ON] > 0.5f) f = feed::fromParams (ps, scale, proc.tempoBpm(), Kind::seq);
    }
    s.piece.reset();
    if (! f.notes.empty())
    {
        s.piece = std::make_unique<Piece> (makePiece (f.notes, f.bpm, feed::chooseEdo (f.notes, scale), title (k).toStdString(), scale.name));
        s.piece->referenceHz = f.referenceHz;
    }
    if (k == shownKind)
    {
        sheet.reset();
        if (s.piece != nullptr && s.piece->numNotes > 0)
        {
            sheet = std::make_unique<Sheet> (*s.piece);
            sheet->layout ((float) page.getWidth() - 34.0f, kStaff);
        }
        // while REC writes the page stays with the newest notes; a new roll starts at its top; anything else keeps its place
        scrollY = writing() && stick ? maxScroll() : k == Kind::generate ? 0.0f : juce::jmin (scrollY, maxScroll());
        repaint();
    }
    const double t1 = juce::Time::getMillisecondCounterHiRes();
    buildMs = t1 - t0;
    if (k == Kind::live) nextLive = t1 + 9.0 * buildMs;
}

// ---------------------------------------------------------------------------------------------------------- drawing
juce::String ScoreRoom::stripText() const
{
    if (proc.scoreArmed()) return proc.scoreMemory.onTop ? "REC is on: playing on top of the take." : "REC is on: a new take.";
    if (passing.isNotEmpty()) return passing;
    return follow ? juce::String ("The page shows what you touched last.") : "The page stays on " + sourceName (shownKind) + ".";
}

juce::String ScoreRoom::emptyText() const
{
    if (shownKind == Kind::live)
        return proc.scoreArmed() ? "REC is on: play, and the notes appear here." : "Press REC, then play. Only what you play while REC is on is written here.";
    if (shownKind == Kind::generate) return "Press ROLL, RHYTHM or NOTES in the SEQ room: what GENERATE writes appears here.";
    const bool on = proc.exactValue (svl::SEQ_ON) > 0.5f || proc.exactValue (svl::ARP_ON) > 0.5f;
    return on ? "The pattern is empty: add a step in the SEQ room and it appears here." : "SEQ and ARP are off: switch one on in the SEQ room and its pattern appears here.";
}

void ScoreRoom::paint (juce::Graphics& g)
{
    const juce::Rectangle<float> plate (0.0f, 0.0f, (float) full.getWidth(), (float) full.getHeight());
    roomGround (g, plate);
    roomModule (g, source, "SOURCE");
    roomModule (g, score, "SCORE");
    roomModule (g, legend, "ACCIDENTALS");
    roomModule (g, out, "EXPORT");
    roomFrame (g, plate);
    auto line = [&g] (const juce::String& t, juce::Rectangle<float> r, juce::Justification j, juce::Colour c = Modern::label)
    { g.setColour (c); g.setFont (heros (11.5f)); g.drawText (t, r, j, true); };

    line (stripText(), { 800.0f, source.getY() + 14.0f, source.getRight() - 814.0f, 26.0f }, juce::Justification::centredRight);

    roomWell (g, well);
    if (const auto* p = slots[(size_t) shownKind].piece.get(); p != nullptr && p->numNotes > 0)
    {
        const juce::String dot = " " + juce::String::charToString (0x00B7) + " ";
        juce::String info;
        info << p->numNotes << (p->numNotes == 1 ? " note" : " notes") << dot << p->layout.nMeasures << (p->layout.nMeasures == 1 ? " bar" : " bars") << dot
             << juce::roundToInt (p->bpm) << " BPM" << dot << (p->edo == Edo::E53 ? "written in commas (53 to the octave)" : "12-equal");
        if (std::abs (p->referenceHz - 440.0) > 1.0e-6) info << dot << "A4 = " << juce::String (p->referenceHz, 1) << " Hz";
        line (info, { score.getX() + 200.0f, score.getY() + 9.0f, score.getWidth() - 214.0f, 22.0f }, juce::Justification::centredRight);
    }

    // the comma signs: raised and lowered side by side, on a piece of staff line
    line ("raised, lowered; a small + or - beside a sign: one comma more or less", { legend.getX() + 160.0f, legend.getY() + 6.0f, legend.getWidth() - 174.0f, 20.0f }, juce::Justification::centredRight);
    {
        static const int commas[5] = { 1, 4, 5, 8, 9 };
        const SheetStyle st;
        float x = legend.getX() + 24.0f;
        const float yy = legend.getY() + 53.0f;
        for (int c : commas)
        {
            g.setColour (st.line); g.fillRect (x - 6.0f, yy - 0.5f, 48.0f, 1.0f);
            g.setColour (st.accent);
            Sheet::drawAccidental (g, c, 0, x + 5.0f, yy, 8.0f);
            Sheet::drawAccidental (g, -c, 0, x + 31.0f, yy, 8.0f);
            line (juce::String (c) + (c == 1 ? " comma" : " commas") + (c == 9 ? ", a whole tone" : ""), { x + 46.0f, yy - 10.0f, 160.0f, 20.0f }, juce::Justification::centredLeft);
            x += c == 1 ? 118.0f : 127.0f;
        }
    }

    auto lines = juce::StringArray::fromLines (fileText.isEmpty() ? juce::String ("A click saves the file, a drag hands it over.") : fileText);
    for (int i = 0; i < juce::jmin (2, lines.size()); ++i)
        line (lines[i], { out.getX() + 14.0f, out.getY() + 40.0f + 15.0f * (float) i, out.getWidth() - 28.0f, 15.0f }, juce::Justification::centredLeft, i == 1 ? Pal::cream : Modern::label);
}

void ScoreRoom::Page::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    if (room.sheet == nullptr)
    {
        g.setColour (Modern::label); g.setFont (heros (13.0f));
        g.drawText (room.emptyText(), b, juce::Justification::centred, false);
        return;
    }
    room.sheet->draw (g, { 10.0f, -room.scrollY }, SheetStyle(), b);
    if (const auto t = thumb(); ! t.isEmpty()) { g.setColour (held ? Modern::label : Modern::lineHi); g.fillRoundedRectangle (t, 3.0f); }
}

// ---------------------------------------------------------------------------------------------------------- scrolling
juce::Rectangle<float> ScoreRoom::Page::thumb() const
{
    if (room.maxScroll() <= 0.0f) return {};
    const float h = (float) getHeight() - 8.0f, len = juce::jmax (36.0f, h * (float) getHeight() / room.sheet->height());
    return { (float) getWidth() - 11.0f, 4.0f + (h - len) * room.scrollY / room.maxScroll(), 6.0f, len };
}

void ScoreRoom::scrollTo (float y)
{
    scrollY = juce::jlimit (0.0f, maxScroll(), y);
    stick = scrollY >= maxScroll() - 2.0f;
    page.repaint();
}

void ScoreRoom::Page::mouseDown (const juce::MouseEvent& e)
{
    const auto t = thumb();
    held = ! t.isEmpty() && e.position.x >= t.getX() - 8.0f;
    if (! held) return;
    if (e.position.y < t.getY() || e.position.y > t.getBottom())   // beside the handle: it comes there first
        room.scrollTo ((e.position.y - 4.0f - t.getHeight() * 0.5f) / juce::jmax (1.0f, (float) getHeight() - 8.0f - t.getHeight()) * room.maxScroll());
    from = room.scrollY;
    repaint();
}

void ScoreRoom::Page::mouseDrag (const juce::MouseEvent& e)
{
    if (held) room.scrollTo (from + (float) e.getDistanceFromDragStartY() / juce::jmax (1.0f, (float) getHeight() - 8.0f - thumb().getHeight()) * room.maxScroll());
}

// ---------------------------------------------------------------------------------------------------------- export
juce::String ScoreRoom::title (Kind k) const { return "JING FANG " + slots[(size_t) k].name + " " + sourceName (k); }

juce::File ScoreRoom::exportFile (bool midi, bool temporary)
{
    const auto* p = piece();
    if (p == nullptr || p->numNotes == 0) return {};
    juce::MemoryBlock data;
    if (midi) { const auto b = midiFile (*p); data.append (b.data(), b.size()); }
    else { const auto x = musicXml (*p); data.append (x.data(), x.size()); }
    const auto base = juce::File::createLegalFileName (title (shownKind));
    const juce::String ext = midi ? ".mid" : ".musicxml";
    const auto dir = temporary ? juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("JING FANG")
                   : exportFolderOverrideForTests() != juce::File() ? exportFolderOverrideForTests()
                   : juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("JING FANG").getChildFile ("Score");
    auto f = dir.getChildFile (base + ext);
    if (! temporary) for (int i = 2; f.exists(); ++i) f = dir.getChildFile (base + " " + juce::String (i) + ext);
    dir.createDirectory();
    return f.replaceWithData (data.getData(), data.getSize()) ? f : juce::File();
}
} // namespace svlscore::ui
