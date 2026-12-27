#include "Keyboard.h"

namespace jfui
{
namespace
{
const char* kPcNames[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
constexpr int kWhitePc[] = { 0, 2, 4, 5, 7, 9, 11 };
// Live's computer MIDI keys: A row whites, Q row blacks, C..D# of the next octave
const std::pair<char, int> kNormalKeys[] = { { 'a', 0 }, { 'w', 1 }, { 's', 2 }, { 'e', 3 }, { 'd', 4 }, { 'f', 5 }, { 't', 6 }, { 'g', 7 },
                                             { 'y', 8 }, { 'h', 9 }, { 'u', 10 }, { 'j', 11 }, { 'k', 12 }, { 'o', 13 }, { 'l', 14 }, { 'p', 15 } };
// micro: three letter rows, seven white keys each
const char* kMicroRows[3] = { "zxcvbnm", "asdfghj", "qwertyu" };
}

#if JUCE_MAC
} // namespace jfui
// CoreGraphics / HIToolbox / CoreFoundation, declared here because their headers collide with juce::Point
extern "C" bool CGEventSourceKeyState (int32_t stateID, uint16_t key);
extern "C" void* TISCopyCurrentKeyboardLayoutInputSource();
extern "C" void* TISGetInputSourceProperty (void* source, const void* key);
extern "C" const void* const kTISPropertyInputSourceID;
extern "C" bool CFStringGetCString (const void* s, char* buffer, long size, uint32_t encoding);
extern "C" void CFRelease (const void* cf);
namespace jfui
{
namespace
{
// a held letter as the OS sees it (JUCE clears its own key-down set on every Shift / Caps Lock change, which made a held
// chord drop when Shift was pressed for a sharp). Virtual key codes of the ANSI positions (Turkish Q has the same positions).
int macKeyCode (int c)
{
    static const std::pair<char, int> map[] = { { 'a', 0x00 }, { 's', 0x01 }, { 'd', 0x02 }, { 'f', 0x03 }, { 'h', 0x04 }, { 'g', 0x05 },
        { 'z', 0x06 }, { 'x', 0x07 }, { 'c', 0x08 }, { 'v', 0x09 }, { 'b', 0x0B }, { 'q', 0x0C }, { 'w', 0x0D }, { 'e', 0x0E },
        { 'r', 0x0F }, { 'y', 0x10 }, { 't', 0x11 }, { 'o', 0x1F }, { 'u', 0x20 }, { 'i', 0x22 }, { 'p', 0x23 }, { 'l', 0x25 },
        { 'j', 0x26 }, { 'k', 0x28 }, { 'n', 0x2D }, { 'm', 0x2E } };
    for (auto& [ch, kc] : map) if (ch == c) return kc;
    return -1;
}
} // namespace
#endif

#if JUCE_MAC
// the OS key state is read by key position (ANSI); only layouts whose letters sit on those positions may use it (round 2 of
// the bug sweep: on QWERTZ / AZERTY a held "y" / "a" was released at once). Others fall back to JUCE's own state.
static bool lettersOnAnsiPositions()
{
    static juce::uint32 checkedAt = 0;
    static bool ok = false;
    const auto now = juce::Time::getMillisecondCounter();
    if (checkedAt != 0 && now - checkedAt < 2000) return ok;   // the user may switch layouts: look again every 2 s
    checkedAt = now == 0 ? 1 : now;
    ok = false;
    if (void* src = TISCopyCurrentKeyboardLayoutInputSource())
    {
        char id[256] = {};
        if (const void* str = TISGetInputSourceProperty (src, kTISPropertyInputSourceID))
            if (CFStringGetCString (str, id, sizeof (id), 0x08000100 /* kCFStringEncodingUTF8 */))
            {
                const juce::String s (id);
                for (auto* l : { ".US", ".ABC", "British", "Australian", "Canadian", "Irish", "Turkish-QWERTY", "Dvorak-Left" })
                    if (s.contains (l) && ! s.contains ("Dvorak")) ok = true;
            }
        CFRelease (src);
    }
    return ok;
}
#endif

static bool keyIsDown (int c)
{
   #if JUCE_MAC
    const int kc = macKeyCode (c);
    if (kc >= 0 && lettersOnAnsiPositions()) return CGEventSourceKeyState (0 /* kCGEventSourceStateCombinedSessionState */, (uint16_t) kc);
   #endif
    return juce::KeyPress::isKeyCurrentlyDown (c);
}

Keyboard3::Keyboard3 (JingFangProcessor& p) : proc (p)
{
    startTimerHz (60);
    setWantsKeyboardFocus (false);   // the editor holds the focus and forwards the keys
}

bool Keyboard3::micro() const { return proc.exactValue (svl::TUNE_MODE) > 0.5f; }
int Keyboard3::rowOf (int pc) const { return juce::jlimit (0, 2, juce::roundToInt (proc.exactValue (svl::TUNE_ROW0 + pc))); }
float Keyboard3::stepCents() const { return 1200.0f / juce::jmax (1.0f, proc.exactValue (svl::TUNE_EDO)); }

int Keyboard3::whiteIndex (int key)
{
    const int oct = key / 12, pc = key % 12;
    int w = 0;
    for (int i = 0; i < 7; ++i) if (kWhitePc[i] <= pc) w = i;
    return oct * 7 + w;
}

juce::Rectangle<float> Keyboard3::manualRect (int row) const
{
    const float h = ((float) getHeight() - kStripH - 2.0f * kGap - 2.0f) / 3.0f;
    const int slot = 2 - row;                       // high on top
    return { kLabelW, kStripH + 2.0f + (float) slot * (h + kGap), (float) getWidth() - kLabelW, h };
}

juce::Rectangle<float> Keyboard3::keyRect (int row, int key) const
{
    const auto m = manualRect (row);
    const int whites = whiteIndex (kHi) - whiteIndex (kLo) + 1;
    const float ww = m.getWidth() / (float) whites;
    if (! isBlack (key))
        return { m.getX() + ww * (float) (whiteIndex (key) - whiteIndex (kLo)), m.getY(), ww, m.getHeight() };
    const float bw = ww * 0.62f;
    const float x = m.getX() + ww * (float) (whiteIndex (key) - whiteIndex (kLo) + 1) - bw * 0.5f;
    return { x, m.getY(), bw, m.getHeight() * 0.6f };
}

juce::Rectangle<float> Keyboard3::stripCell (int pc) const
{
    const float w = ((float) getWidth() - kLabelW) / 12.0f;
    return { kLabelW + w * (float) pc, 0.0f, w, kStripH };
}

std::pair<int, int> Keyboard3::hit (juce::Point<float> p) const
{
    for (int row = 0; row < 3; ++row)
    {
        if (! manualRect (row).contains (p)) continue;
        for (int k = kLo; k <= kHi; ++k) if (isBlack (k) && keyRect (row, k).contains (p)) return { row, k };
        for (int k = kLo; k <= kHi; ++k) if (! isBlack (k) && keyRect (row, k).contains (p)) return { row, k };
    }
    return { -1, -1 };
}

juce::String Keyboard3::hoverText (juce::Point<int> at) const
{
    static const char* const rows[] = { "LOW ROW", "MIDDLE ROW", "HIGH ROW" };
    static const char* const names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const auto p = at.toFloat();
    for (int pc = 0; pc < 12; ++pc)
        if (stripCell (pc).contains (p))
            return juce::String (names[pc]) + ": every " + juce::String (names[pc]) + " key plays its piano pitch; the high and low rows below play it a grid step away";   // no MICRO since 27 Dec 2026
    const auto [row, key] = hit (p);
    if (key < 0) return {};
    const juce::String name = juce::String (names[key % 12]) + juce::String (key / 12 - 1) + "  " + rows[row];
    juce::String guide;                                   // the Lab's maqam as a guide: the key keeps its piano pitch, the wheel's STEP reaches the comma
    if (proc.labActive())
    {
        const int mask = proc.labKeyMask();
        const int ct = juce::roundToInt (proc.labKeyCents (key));
        const auto nm = juce::String (proc.labState().a.name).upToFirstOccurrenceOf (" (", false, false);
        if (mask != 0 && ((mask >> (key % 12)) & 1) == 0) guide = "; not a note of " + nm;
        else if (ct != 0) guide = "; in " + nm + " it sits " + juce::String (std::abs (ct)) + " ct " + (ct < 0 ? "lower" : "higher") + ": bend (STEP) to reach it";
    }
    if (row == 1) return name + (micro() ? ": the key as it is; a right-click moves its row" : ": the key as it is, piano pitch") + guide;
    const int steps = juce::roundToInt (proc.exactValue (row == 2 ? svl::ROW_UP : svl::ROW_DOWN));
    return name + ": " + juce::String (steps) + (steps == 1 ? " grid step (" : " grid steps (") + juce::String ((float) steps * stepCents(), 1) + " ct) " + (row == 2 ? "above" : "below") + " the key";
}

void Keyboard3::press (int row, int key, bool moveRow)
{
    release();
    if (row < 0 || key < 0) return;
    if (micro() && moveRow)
    {   // right-click / Alt + click: move the pitch class one row on: low -> mid -> high -> low
        cycleRow (key % 12);
        mouseRow = row; mouseKey = key; mousePlayRow = -2;
        return;
    }
    // a click plays (owner 18 Oct: in MICRO a click moved the row instead, so nothing sounded - not even the drum machine).
    // Normal mode: the middle manual plays the key as a MIDI key, the outer manuals one row away. Micro: the manual the pitch
    // class sits on plays it as a MIDI key (its row, the tuning, the drum transport); another manual plays that row.
    if (micro()) mousePlayRow = row == rowOf (key % 12) ? -1 : row;
    else mousePlayRow = row == 1 ? -1 : row;
    mouseRow = row; mouseKey = key;
    proc.uiNoteOn (key, mousePlayRow, 100.0f / 127.0f);
    repaint();
}

void Keyboard3::cycleRow (int pc)
{
    setParamGesture (proc.apvts.getParameter (svl::paramDefs()[(size_t) (svl::TUNE_ROW0 + pc)].id), (float) ((rowOf (pc) + 1) % 3));
    repaint();
}

void Keyboard3::release()
{
    if (mouseKey >= 0 && mousePlayRow != -2) proc.uiNoteOff (mouseKey, mousePlayRow);
    mouseRow = mouseKey = -1; mousePlayRow = -2;
}

void Keyboard3::mouseDown (const juce::MouseEvent& e)
{
    if (e.position.y < kStripH)
    {   // the pitch-class strip: a click moves that pitch class one row on
        return;   // the names only since 27 Dec 2026: no MICRO, so no row to move (every MIDI key plays its piano pitch)
    }
    const auto [row, key] = hit (e.position);
    press (row, key, e.mods.isAltDown() || e.mods.isPopupMenu());
}

void Keyboard3::mouseDrag (const juce::MouseEvent& e)
{
    if (mousePlayRow == -2) return;                  // a row click in micro mode does not slide
    const auto [row, key] = hit (e.position);
    if (row == mouseRow && key == mouseKey) return;
    if (row < 0) { release(); return; }
    press (row, key, false);
}

void Keyboard3::mouseUp (const juce::MouseEvent&) { release(); repaint(); }

//==============================================================================
bool Keyboard3::keyPressed (const juce::KeyPress& k)
{
    const int code = k.getKeyCode();
    if (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey)
    {
        releaseAllComputerKeys();
        octave = juce::jlimit (0, 8, octave + (code == juce::KeyPress::rightKey ? 1 : -1));
        repaint();
        return true;
    }
    if (k.getModifiers().isCommandDown() || k.getModifiers().isCtrlDown()) return false;   // Cmd+Q, Cmd+S ... stay shortcuts
    const int c = (int) juce::CharacterFunctions::toLowerCase ((juce::juce_wchar) code);
    if (heldKeys.count (c) > 0 || octaveKeys.count (c) > 0) return true;   // key repeat
    const int base = (octave + 1) * 12;
    if (! micro())
    {
        if (c == 'z' || c == 'x')
        {   // one octave per press (holding the key does not keep shifting)
            releaseAllComputerKeys(); octaveKeys.insert (c);
            octave = juce::jlimit (0, 8, octave + (c == 'x' ? 1 : -1)); repaint(); return true;
        }
        for (const auto& [ch, off] : kNormalKeys)
            if (c == ch)
            {
                const int note = base + off;
                if (note > 127) return true;
                heldKeys[c] = { note, -1 };
                if (k.getModifiers().isShiftDown() && onShiftNote) onShiftNote();
                proc.uiNoteOn (note, -1, 100.0f / 127.0f);
                return true;
            }
        return false;
    }
    for (int row = 0; row < 3; ++row)
        for (int i = 0; i < 7; ++i)
            if (c == kMicroRows[row][i])
            {
                const int note = base + kWhitePc[i] + (k.getModifiers().isShiftDown() && i != 2 && i != 6 ? 1 : 0);
                if (note > 127) return true;
                heldKeys[c] = { note, row };
                if (k.getModifiers().isShiftDown() && onShiftNote) onShiftNote();
                proc.uiNoteOn (note, row, 100.0f / 127.0f);
                return true;
            }
    return false;
}

bool Keyboard3::keyStateChanged (bool)
{
    bool any = false;
    for (auto it = octaveKeys.begin(); it != octaveKeys.end();) { if (! keyIsDown (*it)) it = octaveKeys.erase (it); else ++it; }
    for (auto it = heldKeys.begin(); it != heldKeys.end();)
    {
        if (! keyIsDown (it->first))
        {
            proc.uiNoteOff (it->second.first, it->second.second);
            it = heldKeys.erase (it);
            any = true;
        }
        else ++it;
    }
    return any;
}

void Keyboard3::releaseAllComputerKeys()
{
    for (const auto& h : heldKeys) proc.uiNoteOff (h.second.first, h.second.second);
    heldKeys.clear();
}

//==============================================================================
juce::String Keyboard3::stateKey() const
{
    juce::String s;
    s << (micro() ? "m" : "n") << octave << ":" << proc.exactValue (svl::TUNE_EDO) << ":" << proc.exactValue (svl::ROW_UP) << ":"
      << proc.exactValue (svl::ROW_DOWN) << ":" << proc.exactValue (svl::KSW_MODE) << proc.exactValue (svl::KSW_LOW) << ":";
    for (int pc = 0; pc < 12; ++pc) s << rowOf (pc);
    s << ":g" << proc.labKeyMask() << ":";
    for (int row = 0; row < 3; ++row)
        for (int k = kLo; k <= kHi; ++k) if (proc.keyLit (row, k)) s << row << "." << k << ",";
    return s;   // the sounding notes repaint from the 60 Hz timer
}

void Keyboard3::timerCallback() { pollSounding (juce::Time::getMillisecondCounter()); }

void Keyboard3::pollSounding (juce::uint32 now)
{
    const juce::uint32 before = nowMs;
    nowMs = now;
    bool changed = false;
    for (int row = 0; row < 3; ++row)
        for (int k = kLo; k <= kHi; ++k)
        {
            auto& until = soundingUntil[(size_t) row][(size_t) k];
            const bool was = until > before;                         // lit in the last frame
            // a light goes out on the first frame after its sound stops; a new one stays at least 45 ms so a short arp / seq
            // note is still seen (owner 19 Oct: "arpejin notalarını gösteren taraf hâlâ gecikmeli": the old 90 ms hold after the
            // sound measured 142 ms average / 476 ms max from sound off to light off, so the lights trailed a fast arp)
            if (proc.keySounding (row, k)) until = was ? juce::jmax (until, nowMs + 1) : nowMs + 45;
            if (was != (until > nowMs)) changed = true;
        }
    // a short click on a beat or a sequence waits for its step (2.0): its key glows until it sounds
    if (const int w = proc.waitingKey(); w != waiting) { waiting = w; changed = true; }
    if (changed) repaint (juce::Rectangle<int> (0, (int) kStripH, getWidth(), getHeight() - (int) kStripH));
    const double t = juce::Time::getMillisecondCounterHiRes();
    for (int k = kLo; k <= kHi; ++k)
    {
        bool shown = false;
        for (int row = 0; row < 3; ++row) shown |= soundingUntil[(size_t) row][(size_t) k] > nowMs;
        if (shown && ! shownAny[(size_t) k]) { const double d = t - proc.keySoundOnMs (k); if (d >= 0 && d < 2000) { delayStats.onSum += d; delayStats.onMax = juce::jmax (delayStats.onMax, d); ++delayStats.on; } }
        if (! shown && shownAny[(size_t) k]) { const double d = t - proc.keySoundOffMs (k); if (d >= 0 && d < 2000) { delayStats.offSum += d; delayStats.offMax = juce::jmax (delayStats.offMax, d); ++delayStats.off; } }
        shownAny[(size_t) k] = shown;
    }
}

void Keyboard3::tick()
{
    auto s = stateKey();
    if (s != lastState) { lastState = s; repaint(); }
}

void Keyboard3::paint (juce::Graphics& g)
{
    const double paintStart = juce::Time::getMillisecondCounterHiRes();
    struct PaintTimer { DelayStats& st; double t0; ~PaintTimer() { const double d = juce::Time::getMillisecondCounterHiRes() - t0; st.paintSum += d; st.paintMax = juce::jmax (st.paintMax, d); ++st.paints; } } paintTimer { delayStats, paintStart };
    const bool mic = micro();
    const int guide = proc.labKeyMask();

    // row-state strip: pitch class + arrow of the row it sits on
    for (int pc = 0; pc < 12; ++pc)
    {
        const auto r = stripCell (pc).reduced (2.0f, 2.0f);
        const int row = rowOf (pc);
        const bool moved = mic && row != 1;
        keyFace (g, r, moved, false, false, false);
        if (moved) { g.setColour (kLed.withAlpha (0.8f)); g.drawRoundedRectangle (r, 3.0f, 1.2f); }
        const juce::Colour fg = moved ? kLed : (mic ? kKeyText : kKeyTextDim);
        g.setColour (fg);
        g.setFont (heros (10.5f, true));
        const juce::String name (kPcNames[pc]);
        if (moved)
        {
            // the name and the row's arrow, no cent figure (owner 8 Dec)
            const float tw = 30.0f, x0 = r.getCentreX() - tw * 0.5f;
            g.drawText (name, juce::Rectangle<float> (x0, r.getY(), 18.0f, r.getHeight()), juce::Justification::centredRight, false);
            drawArrow (g, { x0 + 25.0f, r.getCentreY() }, 8.0f, row == 2, Pal::gold);
        }
        else g.drawText (name, r, juce::Justification::centred, false);
    }

    // housing
    const auto all = juce::Rectangle<float> (0.0f, kStripH + 0.0f, (float) getWidth(), (float) getHeight() - kStripH);
    g.setColour (juce::Colour (0xff141313)); g.fillRoundedRectangle (all, 5.0f);

    const int ksLo = juce::roundToInt (proc.exactValue (svl::KSW_LOW));
    const bool ksOn = mic && proc.exactValue (svl::KSW_MODE) > 0.5f;
    for (int row = 2; row >= 0; --row)
    {
        const auto m = manualRect (row);
        // the left column holds the pitch bend strip (owner 8 Dec: no row arrows, no cent figures there)

        auto paintKey = [&] (int k)
        {
            const auto r = keyRect (row, k).reduced (0.6f, 0.0f);
            const bool black = isBlack (k);
            const bool active = mic ? rowOf (k % 12) == row : row == 1;
            const bool held = proc.keyLit (row, k), sounds = shownSounding (row, k), on = held || sounds, waits = active && ! on && k == waiting;
            juce::Colour face = black ? juce::Colour (0xff121415) : juce::Colour (0xffF4F0E6);
            if (held) face = kLed;                                         // the key you hold
            else if (sounds) face = kLed.withMultipliedBrightness (0.62f); // a note the arp / sequencer / chord plays
            g.setColour (face);
            g.fillRoundedRectangle (r.withTrimmedTop (-2.0f), 2.0f);
            if (! black && ! on)
            {
                g.setColour (Pal::capLo); g.fillRect (r.withTop (r.getBottom() - 4.0f));
            }
            if (! black) { g.setColour (Pal::ground.withAlpha (0.55f)); g.drawVerticalLine ((int) r.getRight(), r.getY(), r.getBottom()); }
            if (! active)
            {
                g.setColour (juce::Colour (0xff1d1c1b).withAlpha (black ? 0.35f : (mic ? 0.62f : 0.56f)));
                g.fillRoundedRectangle (r.withTrimmedTop (-2.0f), 2.0f);
            }
            else if (guide != 0 && ! on && ((guide >> (k % 12)) & 1) == 0)
            {   // the Lab's maqam as a guide (27 Dec 2026): a key that is not one of its notes is pale; it still plays its piano pitch
                g.setColour (black ? Pal::cream.withAlpha (0.30f) : juce::Colour (0xff1d1c1b).withAlpha (0.30f));
                g.fillRoundedRectangle (r.withTrimmedTop (-2.0f), 2.0f);
            }
            else if (mic && row != 1)
            {   // the key its pitch class plays on: a gold bar and the row's arrow
                g.setColour (Pal::gold);
                g.fillRect (r.withTop (r.getBottom() - (black ? 3.0f : 4.0f)).reduced (black ? 1.0f : 2.0f, 0.0f));
                drawArrow (g, { r.getCentreX(), r.getBottom() - (black ? 9.0f : 11.0f) }, black ? 6.0f : 7.0f, row == 2, black ? Pal::cream : Pal::ink);
            }
            if (waits)
            {   // clicked, not yet heard: the green light around the key and a breath of it on the face
                const auto w = r.withTrimmedTop (-2.0f);
                g.setColour (kLed.withAlpha (black ? 0.30f : 0.22f)); g.fillRoundedRectangle (w, 2.0f);
                g.setColour (kLed.withMultipliedBrightness (black ? 1.0f : 0.8f)); g.drawRoundedRectangle (w.reduced (1.0f), 2.0f, 2.0f);
            }
            if (row == 1 && ksOn && k >= ksLo && k < ksLo + 24)
            {   // keyswitch keys: first octave = to low, second = to high; they never sound
                g.setColour (Pal::inkSoft.withAlpha (0.55f)); g.fillRect (r.withHeight (4.0f));
                drawArrow (g, { r.getCentreX(), black ? r.getY() + 10.0f : r.getBottom() - 26.0f }, 6.0f, k >= ksLo + 12, black ? Pal::gold : Pal::inkSoft);
            }
            if (! black && k % 12 == 0 && row == 1)
            {
                g.setColour (on ? Pal::ink : Pal::inkSoft);
                g.setFont (heros (8.4f, true));
                g.drawText ("C" + juce::String (k / 12 - 1), r.withTop (r.getBottom() - 16.0f), juce::Justification::centred, false);
            }
        };
        for (int k = kLo; k <= kHi; ++k) if (! isBlack (k)) paintKey (k);
        for (int k = kLo; k <= kHi; ++k) if (isBlack (k)) paintKey (k);
    }
}
//==============================================================================
BendStrip::BendStrip (JingFangProcessor& p) : proc (p)
{
}

juce::String BendStrip::hoverText (juce::Point<int> at) const
{
    if (modeRect().contains (at.toFloat())) return stepMode() ? "BENDER  STEP: bends to the next key; a click: by BEND's semitones" : "BENDER  SEMI: bends by BEND's semitones; a click: to the next key";
    return "BENDER: left and right bend the held notes, forward adds vibrato";
}

bool BendStrip::stepMode() const { return proc.exactValue (svl::V_BEND_MODE) > 0.5f; }

juce::Rectangle<float> BendStrip::modeRect() const { return getLocalBounds().toFloat().removeFromBottom (14.0f); }

// The lever is one picture for every position it can be in: 31 from left to right (15 = the middle) by 7 forward, a unit modelled after Roland's own lever
// (no brand) and rendered by tools/panel_v5/bender/bender3d.py. bender.pack (pack.py beside it) holds them as small picture files behind a table;
// only those that were on the screen lately are unpacked.
namespace
{
constexpr float kUnitW = 74.0f, kUnitH = 96.0f;                    // the unit's picture on the panel
constexpr float kArcY = 64.0f, kArcR = 49.0f, kArcDeg = 30.0f;     // the arc over it: its centre, radius and end
constexpr float kLampY = 75.0f;                                    // VIB and its lamp, on the shield in front of the lever

const juce::Image& benderPicture (float bend, float forward)
{
    const auto* pack = reinterpret_cast<const char*> (BinaryData::bender_pack);
    const auto word = [pack] (int byte) { return (int) juce::ByteOrder::littleEndianInt (pack + byte); };
    const int bends = word (4), forwards = word (8);               // after the four letters "BNDR"
    const int b = juce::jlimit (0, bends - 1, juce::roundToInt ((bend + 1.0f) * 0.5f * (float) (bends - 1)));
    const int f = juce::jlimit (0, forwards - 1, juce::roundToInt (forward * (float) (forwards - 1)));
    const int n = f * bends + b;
    static std::map<int, juce::Image> seen;                        // message thread only
    if (const auto it = seen.find (n); it != seen.end()) return it->second;
    if (seen.size() > 32) seen.clear();
    const int from = word (12 + 4 * n), to = word (16 + 4 * n);
    return seen[n] = juce::ImageFileFormat::loadFrom (pack + from, (size_t) (to - from));
}
} // namespace
juce::Rectangle<float> BendStrip::leverRect() const { return { 0.0f, 0.0f, kUnitW, kUnitH }; }
juce::Point<float> BendStrip::pivot() const { return { kUnitW * 0.5f, kArcY }; }
float BendStrip::travel() const { return 21.0f; }
float BendStrip::reach() const { return 22.0f; }

void BendStrip::send (float bend, float vib)
{
    uiVal = juce::jlimit (-1.0f, 1.0f, bend);
    vib = juce::jlimit (0.0f, 1.0f, vib);
    if (uiVal != shown || vib != vibShown) { shown = uiVal; vibShown = vib; repaint(); }
    proc.uiSetBend (uiVal);
    proc.uiSetVibrato (vibShown);
}

void BendStrip::setKeys (bool up, bool down, bool forward)
{
    if (! up) shiftBlocked = false;
    keyUp = up && ! shiftBlocked; keyDown = down; keyFwd = forward;
    if (! isTimerRunning()) startTimerHz (60);
}

void BendStrip::step (float ms)
{
    if (dragging) { stopTimer(); return; }
    const float target = (keyUp ? 1.0f : 0.0f) - (keyDown ? 1.0f : 0.0f), vTarget = keyFwd ? 1.0f : 0.0f;
    // to full in 150 ms, back to the centre in 100 ms (a hand on a lever, not a jump)
    auto glide = [ms] (float v, float to) { const float r = ms / (to == 0.0f ? 100.0f : 150.0f); return v < to ? juce::jmin (to, v + r) : juce::jmax (to, v - r); };
    const float b = glide (uiVal, target), v = glide (vibShown, vTarget);
    send (b, v);
    if (b == 0.0f && v == 0.0f && target == 0.0f && vTarget == 0.0f) stopTimer();
}

void BendStrip::advanceForTest (int ms) { for (int t = 0; t < ms; t += 16) step (16.0f); }

void BendStrip::tick()
{
    const float m = proc.midiBendValue();
    if (m != lastMidi)
    {   // the MIDI wheel moved: show it (the wheel already reached the engine)
        lastMidi = m;
        if (! dragging && ! isTimerRunning()) { shown = m; uiVal = m; repaint(); }
    }
}

void BendStrip::mouseDown (const juce::MouseEvent& e)
{
    if (modeRect().contains (e.position)) { modeClick = true; return; }
    dragging = true; stopTimer();
    dragStart = e.position; dragBend0 = uiVal; dragVib0 = vibShown;
}

void BendStrip::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging) return;
    const auto d = e.position - dragStart;
    send (dragBend0 + d.x / travel(), dragVib0 - d.y / reach());
}

void BendStrip::mouseUp (const juce::MouseEvent& e)
{
    if (modeClick)
    {
        modeClick = false;
        if (modeRect().contains (e.position))
            if (auto* prm = proc.apvts.getParameter ("voice.bend_mode"))
            {
                prm->beginChangeGesture(); prm->setValueNotifyingHost (stepMode() ? 0.0f : 1.0f); prm->endChangeGesture();
                repaint();
            }
        return;
    }
    dragging = false;
    startTimerHz (60);   // the spring
}

void BendStrip::paint (juce::Graphics& g)
{
    // the lever's unit is set into the panel and seen from above, like the knobs and keys around it (owner 22 Dec: "doğru düzgün
    // bir kol yap buna", then "gövdesi siyah kafası yeşil olsun"). The light is the knobs': an arc over the lever from the centre to where it leans, and a
    // VIB lamp on the shield in front of it.
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.drawImage (benderPicture (shown, vibShown), leverRect(), juce::RectanglePlacement::stretchToFit);
    }
    const auto pv = pivot();
    {   // the arc
        const float maxA = juce::degreesToRadians (kArcDeg), ang = shown * maxA;
        juce::Path track; track.addCentredArc (pv.x, pv.y, kArcR, kArcR, 0.0f, -maxA, maxA, true);
        g.setColour (juce::Colour (0xff1d2a22)); g.strokePath (track, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        if (std::abs (shown) > 0.002f)
        {
            juce::Path lit; lit.addCentredArc (pv.x, pv.y, kArcR, kArcR, 0.0f, juce::jmin (0.0f, ang), juce::jmax (0.0f, ang), true);
            g.setColour (kLed.withAlpha (0.22f)); g.strokePath (lit, juce::PathStrokeType (10.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour (kLed); g.strokePath (lit, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        g.setColour (Pal::cream.withAlpha (0.55f));
        g.fillRect (juce::Rectangle<float> (1.0f, 4.0f).withCentre ({ pv.x, pv.y - kArcR - 5.0f }));
        drawArrow (g, pv.getPointOnCircumference (kArcR + 1.0f, -maxA - 0.14f), 4.5f, false, Pal::gold);
        drawArrow (g, pv.getPointOnCircumference (kArcR + 1.0f, maxA + 0.14f), 4.5f, true, Pal::gold);
    }
    // the vibrato lamp
    const auto lamp = juce::Rectangle<float> (6.0f, 6.0f).withCentre ({ pv.x + 8.0f, kLampY });
    if (vibShown > 0.002f) { g.setColour (kLed.withAlpha (0.3f * vibShown)); g.fillEllipse (lamp.expanded (4.0f)); }
    g.setColour (vibShown > 0.002f ? kLed.withAlpha (0.35f + 0.65f * vibShown) : juce::Colour (0xff1d2a22)); g.fillEllipse (lamp);
    g.setColour (Pal::cream.withAlpha (0.6f)); g.setFont (heros (7.0f, true));
    g.drawText ("VIB", juce::Rectangle<float> (24.0f, 8.0f).withCentre ({ lamp.getCentreX() - 19.0f, lamp.getCentreY() }), juce::Justification::centredRight, false);
    // the mode label (click: STEP / SEMI)
    g.setColour (Pal::cream.withAlpha (0.8f));
    g.setFont (heros (8.4f, true));
    g.drawText (stepMode() ? "STEP" : "SEMI", modeRect(), juce::Justification::centred, false);
}
} // namespace jfui
